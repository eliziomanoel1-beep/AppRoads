using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Runtime.CompilerServices;
using System.Text;
using Autodesk.AutoCAD.DatabaseServices;
using Autodesk.AutoCAD.EditorInput;
using Autodesk.AutoCAD.Geometry;
using Autodesk.Civil;
using Autodesk.Civil.ApplicationServices;
using Autodesk.Civil.DatabaseServices;
using Autodesk.Civil.Settings;
using InfoModel3D.Core;
using CoreElement = InfoModel3D.Core.Element;
using CivilSurface = Autodesk.Civil.DatabaseServices.Surface;

namespace InfoModel3D.Civil3D
{
    sealed class ImportOptions
    {
        public bool Drawing = true;             // o desenho 2D (DXF)
        public bool SkipExisting;               // nome repetido: pular (senão cria com outro nome)
        public HashSet<string> Files;           // itens escolhidos (null = todos)
    }

    /// <summary>.im3d para o desenho aberto no Civil 3D, com objetos de verdade (não linhas soltas).</summary>
    sealed class Importer
    {
        readonly Database m_db;
        readonly CivilDocument m_cd;
        readonly Editor m_ed;
        readonly Report m_rep = new Report();
        readonly Dictionary<string, ObjectId> m_created = new Dictionary<string, ObjectId>(StringComparer.OrdinalIgnoreCase); // arquivo -> objeto
        readonly HashSet<string> m_replaced = new HashSet<string>(StringComparer.OrdinalIgnoreCase); // o desenho destes não entra
        readonly Dictionary<string, ObjectId> m_surfaces = new Dictionary<string, ObjectId>(StringComparer.OrdinalIgnoreCase); // nome no .im3d -> superfície
        readonly StringBuilder m_styles = new StringBuilder();

        public Importer(Database db, Editor ed)
        {
            m_db = db;
            m_ed = ed;
            m_cd = CivilDocument.GetCivilDocument(db);
        }

        public static List<CivilItem> Items(Im3dPackage p, Report rep)
        {
            var o = new List<CivilItem>();
            foreach (var c in p.Civil)
            {
                try { o.Add(CivilItem.Load(c.Key, c.Value)); }
                catch (Exception e) { rep.Fail(c.Key, e); }
            }
            return o;
        }

        public Report Run(string path, ImportOptions opt)
        {
            if (m_cd.Settings.DrawingSettings.UnitZoneSettings.DrawingUnits != DrawingUnitType.Meters)
                throw new InvalidOperationException(L.T("This drawing is in feet. Start from a metric Civil 3D template and try again.",
                                                        "Este desenho está em pés. Comece por um modelo métrico do Civil 3D e tente de novo."));
            Say(L.T("Reading ", "Lendo ") + Path.GetFileName(path) + "...");
            var pack = Im3dPackage.Read(path);
            if (pack.Newer)
                m_rep.Note(L.T("The file was made by a newer InfoModel 3D: some data may be missing. Update this plugin.",
                               "O arquivo foi feito por um InfoModel 3D mais novo: pode faltar alguma coisa. Atualize este plugin."));
            var all = Items(pack, m_rep);
            Func<CivilItem, bool> chosen = i => opt.Files == null || opt.Files.Contains(i.File);
            var stash = new Dictionary<string, byte[]>();

            CoordinateSystem(all);
            string folder = SurfaceFolder(path);
            foreach (var i in all.Where(i => i.Kind == CivilKind.Surface && chosen(i)))
                Each(i, () => Surface(i, folder, opt));
            foreach (var i in all.Where(i => i.Kind == CivilKind.Points && chosen(i)))
                Each(i, () => Points(i, opt));
            foreach (var i in all.Where(i => i.Kind == CivilKind.Alignment && chosen(i)))
                Each(i, () => Alignment(i, opt));
            foreach (var i in all.Where(i => i.Kind == CivilKind.FeatureLines && chosen(i)))
                Each(i, () => FeatureLines(i));
            foreach (var i in all.Where(i => i.Kind == CivilKind.ProfileView && chosen(i)))
                Each(i, () => ProfileView(i));

            // O que a API do Civil 3D não cria (ou que só existe no InfoModel) entra como desenho e fica guardado no DWG.
            foreach (var i in all.Where(i => chosen(i) && !m_replaced.Contains(i.File)))
                switch (i.Kind)
                {
                    case CivilKind.Culvert: case CivilKind.Styles: case CivilKind.Other: case CivilKind.Parcels: case CivilKind.PipeNetwork:
                        stash[i.File] = i.Xml;
                        break;
                }
            var culverts = all.Where(i => i.Kind == CivilKind.Culvert && chosen(i)).ToList();
            var there = Tagged(culverts);
            if (opt.SkipExisting)
                foreach (var i in culverts.Where(i => there.ContainsKey(i.File)).ToList())
                {
                    m_replaced.Add(i.File);
                    stash.Remove(i.File);
                    culverts.Remove(i);
                    m_rep.Note(string.Format(L.T("{0}: already in the drawing, skipped.", "{0}: já existe no desenho, foi pulado."), i.Name));
                }
            foreach (var i in all.Where(i => !chosen(i)))
                m_replaced.Add(i.File); // não escolhido: nem o desenho dele

            if (opt.Drawing && pack.Drawing != null)
                try { Drawing(pack.Drawing, Path.GetDirectoryName(path)); }
                catch (Exception e) { m_rep.Fail(L.T("2D drawing", "Desenho 2D"), e); }
            Culverts(culverts, there);
            Kept(all.Where(i => stash.ContainsKey(i.File) && !m_created.ContainsKey(i.File)).ToList());
            if (m_styles.Length > 0)
            {
                byte[] old;
                string before = Stash.Read(m_db).TryGetValue(Stash.StyleMap, out old) ? Encoding.UTF8.GetString(old) : "";
                stash[Stash.StyleMap] = Encoding.UTF8.GetBytes(before + m_styles);
            }
            if (stash.Count > 0)
                Stash.Write(m_db, stash);
            return m_rep;
        }

        void Say(string s) { m_ed.WriteMessage("\n" + s.Replace("{", "{{").Replace("}", "}}")); }

        void Each(CivilItem i, Action what)
        {
            Say(i.Name + "...");
            try
            {
                if (!i.LinearUnitIsMeter)
                    throw new InvalidOperationException(L.T("not in meters", "não está em metros"));
                what();
            }
            catch (Exception e) { m_rep.Fail(i.Name, e); }
        }

        void CoordinateSystem(List<CivilItem> items)
        {
            try
            {
                string code = items.Where(i => i.Kind != CivilKind.Styles).Select(i => i.CoordinateSystemCode).FirstOrDefault(c => !string.IsNullOrEmpty(c));
                var zone = m_cd.Settings.DrawingSettings.UnitZoneSettings;
                string now = zone.CoordinateSystemCode;
                if (code == null || now == code)
                    return;
                if (string.IsNullOrEmpty(now) || now == ".")
                {
                    zone.CoordinateSystemCode = code;
                    m_rep.Ok(L.T("Coordinate system: ", "Sistema de coordenadas: ") + code);
                }
                else
                    m_rep.Note(string.Format(L.T("The drawing uses {0} and the file uses {1}: coordinates came in without conversion.",
                                                 "O desenho usa {0} e o arquivo usa {1}: as coordenadas entraram sem conversão."), now, code));
            }
            catch (Exception e) { m_rep.Fail(L.T("Coordinate system", "Sistema de coordenadas"), e); }
        }

        // Nome livre, ou null para pular.
        string NameFor(CivilItem i, ICollection<string> taken, ImportOptions opt)
        {
            string name = Civil.UniqueName(i.Name, taken);
            if (name == i.Name)
                return name;
            if (opt.SkipExisting)
            {
                m_replaced.Add(i.File);
                m_rep.Note(string.Format(L.T("{0}: already in the drawing, skipped.", "{0}: já existe no desenho, foi pulado."), i.Name));
                return null;
            }
            m_rep.Note(string.Format(L.T("{0}: already in the drawing, came in as \"{1}\".", "{0}: já existe no desenho, entrou como \"{1}\"."), i.Name, name));
            return name;
        }

        void Created(CivilItem i, string kind, string name, ObjectId id)
        {
            m_created[i.File] = id;
            m_replaced.Add(i.File);
            if (!string.IsNullOrEmpty(i.Style))
                m_styles.Append(kind).Append('\t').Append(name).Append('\t').Append(i.Style).Append('\n');
        }

        // ---------------------------------------------------------------- superfícies

        // O Civil 3D guarda o caminho do LandXML na superfície: fica numa pasta que não é apagada.
        static string SurfaceFolder(string path)
        {
            string f = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.MyDocuments), "InfoModel 3D", "Civil 3D",
                                    Path.GetFileNameWithoutExtension(path) + DateTime.Now.ToString(" yyyy-MM-dd HHmmss"));
            Directory.CreateDirectory(f);
            return f;
        }

        static ObjectId FromLandXml(Database db, string name, string xml, string nameInFile)
        {
#if !C3D2022
            try { return FromLandXml2023(db, name, xml, nameInFile); }
            catch (MissingMethodException) { /* Civil 3D 2022 */ }
#endif
#pragma warning disable 618 // antigo a partir do 2023, mas o único do 2022 (o arquivo tem uma superfície só)
            return TinSurface.CreateFromLandXML(db, name, xml);
#pragma warning restore 618
        }

#if !C3D2022
        // Num método à parte: no 2022 é esta chamada que falta, e o erro só aparece ao entrar aqui.
        [MethodImpl(MethodImplOptions.NoInlining)]
        static ObjectId FromLandXml2023(Database db, string name, string xml, string nameInFile)
        {
            return TinSurface.CreateFromLandXML(db, name, xml, nameInFile);
        }
#endif

        void Surface(CivilItem i, string folder, ImportOptions opt)
        {
            List<string> taken;
            using (var tr = m_db.TransactionManager.StartTransaction())
            {
                var ids = m_cd.GetSurfaceIds();
                taken = Civil.Names(tr, ids);
                foreach (ObjectId id in ids)
                    if (((CivilSurface)tr.GetObject(id, OpenMode.ForRead)).Name == i.Name)
                        m_surfaces[i.Name] = id; // já existe: serve para os perfis do terreno se este for pulado
                tr.Commit();
            }
            string name = NameFor(i, taken, opt);
            if (name == null)
                return;
            int points, faces;
            i.SurfaceCounts(out points, out faces);
            string xml = Path.Combine(folder, i.File);
            File.WriteAllBytes(xml, i.Xml);
            ObjectId sid;
            bool rebuilt = false;
            try { sid = FromLandXml(m_db, name, xml, i.SurfaceNameInFile); }
            catch (Exception first)
            {
                // Plano B: pelos pontos (o Civil 3D triangula de novo).
                m_ed.WriteMessage("\n" + first.Message);
                var data = i.Surface();
                sid = TinSurface.Create(m_db, name);
                using (var tr = m_db.TransactionManager.StartTransaction())
                using (var pts = new Point3dCollection(data.Points.Select(p => new Point3d(p[0], p[1], p[2])).ToArray()))
                {
                    ((TinSurface)tr.GetObject(sid, OpenMode.ForWrite)).AddVertices(pts);
                    tr.Commit();
                }
                rebuilt = true;
            }
            int got;
            using (var tr = m_db.TransactionManager.StartTransaction())
            {
                var s = (TinSurface)tr.GetObject(sid, OpenMode.ForWrite);
                s.StyleId = Civil.StyleOf(m_cd.Styles.SurfaceStyles, i.Style);
                got = s.GetTinProperties().NumberOfTriangles;
                // Com o snapshot, a superfície não depende mais do arquivo LandXML para se refazer.
                try { s.CreateSnapshot(); }
                catch { m_rep.Note(string.Format(L.T("{0}: keep the folder {1} (the surface is rebuilt from it).", "{0}: guarde a pasta {1} (a superfície se refaz a partir dela)."), name, folder)); }
                tr.Commit();
            }
            m_surfaces[i.Name] = sid;
            Created(i, "Surface", name, sid);
            m_rep.Ok(string.Format(L.T("Surface {0}: {1} triangles", "Superfície {0}: {1} triângulos"), name, got));
            if (rebuilt || got != faces)
                m_rep.Note(string.Format(L.T("{0}: the file has {1} triangles and Civil 3D made {2}. Check the borders.",
                                             "{0}: o arquivo tem {1} triângulos e o Civil 3D fez {2}. Confira as bordas."), name, faces, got));
        }

        // ---------------------------------------------------------------- pontos

        void Points(CivilItem i, ImportOptions opt)
        {
            var g = i.Points();
            if (g.Points.Count == 0)
                return;
            var taken = new List<string>();
            using (var tr = m_db.TransactionManager.StartTransaction())
            {
                foreach (ObjectId id in m_cd.PointGroups)
                    taken.Add(((PointGroup)tr.GetObject(id, OpenMode.ForRead)).Name);
                tr.Commit();
            }
            string name = NameFor(i, taken, opt);
            if (name == null)
                return;
            int renumbered = 0;
            using (var tr = m_db.TransactionManager.StartTransaction())
            {
                var numbers = new List<uint>();
                var used = new HashSet<uint>();
                foreach (ObjectId id in m_cd.CogoPoints)
                    used.Add(((CogoPoint)tr.GetObject(id, OpenMode.ForRead)).PointNumber);
                uint free = used.Count == 0 ? 1 : used.Max() + 1;
                uint most = 0;
                foreach (var p in g.Points)
                {
                    uint n;
                    if (uint.TryParse(p.Number, out n) && n > most)
                        most = n;
                }
                free = Math.Max(free, most + 1);
                foreach (var p in g.Points)
                {
                    uint want;
                    bool number = uint.TryParse(p.Number, out want) && want > 0;
                    if (!number || !used.Add(want))
                    {
                        want = free++;
                        used.Add(want);
                        ++renumbered;
                    }
                    var id = m_cd.CogoPoints.Add(new Point3d(p.X, p.Y, p.Z), p.Desc ?? "", true);
                    var c = (CogoPoint)tr.GetObject(id, OpenMode.ForWrite);
                    if (c.PointNumber != want)
                        c.PointNumber = want;
                    if (!number && !string.IsNullOrEmpty(p.Number))
                        try { c.PointName = p.Number; } catch { /* nome repetido: fica só o número */ }
                    numbers.Add(want);
                }
                var gid = m_cd.PointGroups.Add(name);
                var group = (PointGroup)tr.GetObject(gid, OpenMode.ForWrite);
                group.SetQuery(new StandardPointGroupQuery { IncludeNumbers = Ranges(numbers) });
                group.Update();
                Created(i, "Points", name, gid);
                tr.Commit();
            }
            m_rep.Ok(string.Format(L.T("Point group {0}: {1} points", "Grupo de pontos {0}: {1} pontos"), name, g.Points.Count));
            if (renumbered > 0)
                m_rep.Note(string.Format(L.T("{0}: {1} point(s) got a new number (the number was taken).", "{0}: {1} ponto(s) ganharam número novo (o número já estava em uso)."), name, renumbered));
        }

        // "1-250,300,302-310"
        static string Ranges(List<uint> numbers)
        {
            numbers.Sort();
            var b = new StringBuilder();
            for (int a = 0; a < numbers.Count;)
            {
                int z = a;
                while (z + 1 < numbers.Count && numbers[z + 1] == numbers[z] + 1)
                    ++z;
                if (b.Length > 0)
                    b.Append(',');
                b.Append(numbers[a]);
                if (z > a)
                    b.Append('-').Append(numbers[z]);
                a = z + 1;
            }
            return b.ToString();
        }

        // ---------------------------------------------------------------- alinhamentos e perfis

        void Alignment(CivilItem i, ImportOptions opt)
        {
            var a = i.Alignment();
            if (a.Elements.Count == 0)
                throw new InvalidDataException(L.T("the alignment has no geometry", "o alinhamento não tem geometria"));
            List<string> taken;
            using (var tr = m_db.TransactionManager.StartTransaction())
            {
                taken = Civil.Names(tr, m_cd.GetAlignmentIds());
                tr.Commit();
            }
            string name = NameFor(i, taken, opt);
            if (name == null)
                return;
            ObjectId aid;
            double worst;
            using (var tr = m_db.TransactionManager.StartTransaction())
            {
                aid = Autodesk.Civil.DatabaseServices.Alignment.Create(m_cd, name, ObjectId.Null, Civil.LayerOf(m_cd, m_db, SettingsObjectLayerType.Alignment),
                    Civil.StyleOf(m_cd.Styles.AlignmentStyles, i.Style), Civil.StyleOf(m_cd.Styles.LabelSetStyles.AlignmentLabelSetStyles));
                var al = (Alignment)tr.GetObject(aid, OpenMode.ForWrite);
                if (!string.IsNullOrEmpty(a.Desc))
                    al.Description = a.Desc;
                int prev = -1; // -1: sem elemento anterior
                foreach (var e in a.Elements)
                    prev = Add(al.Entities, prev, e);
                al.ReferencePoint = new Point2d(a.Elements[0].Start.X, a.Elements[0].Start.Y);
                al.ReferencePointStation = a.StaStart;
                worst = Deviation(al, a);
                foreach (var q in a.Equations)
                    al.StationEquations.Add(q.Internal, q.Ahead, q.Increasing ? StationEquationType.Increasing : StationEquationType.Decreasing);
                tr.Commit();
            }
            Created(i, "Alignment", name, aid);
            m_rep.Ok(string.Format(L.T("Alignment {0}: {1:0.00} m, {2} elements, largest difference {3:0.000} m",
                                       "Alinhamento {0}: {1:0.00} m, {2} elementos, maior diferença {3:0.000} m"), name, a.ElementsLength, a.Elements.Count, worst));
            if (worst > 0.005)
                m_rep.Note(string.Format(L.T("{0}: the geometry moved up to {1:0.000} m from the file. Check it before using.",
                                             "{0}: a geometria ficou até {1:0.000} m fora do arquivo. Confira antes de usar."), name, worst));
            if (a.CrossSections > 0 || a.Superelevations > 0)
                m_rep.Note(string.Format(L.T("{0}: {1} cross sections and {2} superelevation curves of the file did not come in (Civil 3D makes them from the corridor).",
                                             "{0}: {1} seções transversais e {2} curvas de superelevação do arquivo não entraram (o Civil 3D as cria pelo corredor)."),
                                         name, a.CrossSections, a.Superelevations));
            foreach (var p in a.Profiles.Where(p => p.Pvis.Count > 1))
                try { Profile(name, aid, p); }
                catch (Exception e) { m_rep.Fail(name + " / " + p.Name, e); }
        }

        static int Add(AlignmentEntityCollection to, int prev, CoreElement e)
        {
            var s = new Point3d(e.Start.X, e.Start.Y, 0);
            var t = new Point3d(e.End.X, e.End.Y, 0);
            switch (e.Kind)
            {
                case ElementKind.Curve:
                    return to.AddFixedCurve(prev, s, t, e.Radius, e.Clockwise, e.Sweep > Math.PI).EntityId;
                case ElementKind.Spiral:
                    return to.AddFixedSpiral(prev, s, new Point3d(e.PI.X, e.PI.Y, 0), e.RadiusStart, e.RadiusEnd, e.Length, e.Clockwise, Spiral(e.SpiralType)).EntityId;
                default:
                    return to.AddFixedLine(prev, s, t).EntityId;
            }
        }

        static SpiralType Spiral(string type)
        {
            switch ((type ?? "").ToLowerInvariant())
            {
                case "clothoid": return SpiralType.Clothoid;
                case "bloss": return SpiralType.Bloss;
                case "biquadratic": return SpiralType.BiQuadratic;
                case "cubicparabola": case "cubic": return SpiralType.CubicParabola;
                case "japanesecubic": return SpiralType.JapaneseCubic;
                case "sinusoid": return SpiralType.Sinusoidal;
                case "sinehalfwave": return SpiralType.SineHalfWave;
                default: throw new NotSupportedException(L.T("spiral type not supported: ", "tipo de espiral não aceito: ") + type);
            }
        }

        // Confere o resultado: a posição no fim de cada elemento (e no meio das curvas) contra a do arquivo.
        static double Deviation(Alignment al, AlignmentData a)
        {
            double sta = al.StartingStation, worst = Math.Abs(al.Length - a.ElementsLength);
            foreach (var e in a.Elements)
            {
                if (e.Kind == ElementKind.Curve)
                    worst = Math.Max(worst, Gap(al, sta + e.Length / 2, e.Middle));
                sta += e.Length;
                worst = Math.Max(worst, Gap(al, sta, e.End));
            }
            return worst;
        }

        static double Gap(Alignment al, double sta, P2 p)
        {
            double x = 0, y = 0;
            al.PointLocation(Math.Min(sta, al.EndingStation), 0, ref x, ref y);
            return p.To(new P2(x, y));
        }

        void Profile(string alignment, ObjectId aid, ProfileData p)
        {
            var layer = Civil.LayerOf(m_cd, m_db, SettingsObjectLayerType.Profile);
            var labels = Civil.StyleOf(m_cd.Styles.LabelSetStyles.ProfileLabelSetStyles);
            var style = Civil.StyleOf(m_cd.Styles.ProfileStyles, p.Existing ? "Existing Ground Profile" : "Design Profile");
            if (p.Existing)
            {
                // Perfil do terreno: ligado à superfície, para se atualizar com ela.
                var sid = SurfaceFor(p);
                if (!sid.IsNull)
                {
                    using (var tr = m_db.TransactionManager.StartTransaction())
                    {
                        Autodesk.Civil.DatabaseServices.Profile.CreateFromSurface(p.Name, aid, sid, layer, style, labels);
                        tr.Commit();
                    }
                    m_rep.Ok(string.Format(L.T("Surface profile {0} (follows the surface)", "Perfil do terreno {0} (acompanha a superfície)"), p.Name));
                    return;
                }
                m_rep.Note(string.Format(L.T("{0}: its surface is not in the drawing, so it came in as a fixed profile.",
                                             "{0}: a superfície dele não está no desenho, então entrou como perfil fixo."), p.Name));
            }
            double worst = 0;
            using (var tr = m_db.TransactionManager.StartTransaction())
            {
                var id = Autodesk.Civil.DatabaseServices.Profile.CreateByLayout(p.Name, aid, layer, style, labels);
                var pr = (Profile)tr.GetObject(id, OpenMode.ForWrite);
                var v = p.Existing ? ProfileData.Simplify(p.Pvis, 0.005) : p.Pvis.OrderBy(q => q.Sta).ToList();
                pr.Entities.AddFixedTangent(new Point2d(v[0].Sta, v[0].Z), new Point2d(v[v.Count - 1].Sta, v[v.Count - 1].Z));
                for (int k = 1; k + 1 < v.Count; ++k)
                    if (v[k].Sta - v[k - 1].Sta > 1e-6)
                        pr.PVIs.AddPVI(v[k].Sta, v[k].Z);
                // As curvas depois de todos os PVIs: assim cada uma já tem as duas tangentes certas.
                foreach (var q in v.Skip(1).Take(v.Count - 2).Where(q => q.Curve != VCurve.None))
                {
                    var pvi = pr.PVIs.GetPVIAt(q.Sta, q.Z);
                    if (q.Curve == VCurve.Parabola)
                        pr.Entities.AddFreeSymmetricParabolaByPVIAndCurveLength(pvi, q.Length);
                    else if (q.Curve == VCurve.Asymmetric)
                        pr.Entities.AddFreeAsymmetricParabolaByPVIAndLengths(pvi, q.Length, q.LengthOut);
                    else
                        pr.Entities.AddFreeCircularCurveByPVIAndRadius(pvi, q.Radius);
                }
                foreach (var q in v.Where(q => q.Curve == VCurve.None || q.Curve == VCurve.Parabola))
                    worst = Math.Max(worst, Math.Abs(pr.ElevationAt(Math.Max(pr.StartingStation, Math.Min(pr.EndingStation, q.Sta))) - Grade(v, q)));
                tr.Commit();
            }
            m_rep.Ok(string.Format(L.T("Profile {0}: {1} PVIs, largest difference {2:0.000} m", "Perfil {0}: {1} PIVs, maior diferença {2:0.000} m"), p.Name, p.Pvis.Count, worst));
            if (worst > 0.005)
                m_rep.Note(string.Format(L.T("{0}: elevations are up to {1:0.000} m off the file. Check it before using.",
                                             "{0}: as cotas ficaram até {1:0.000} m fora do arquivo. Confira antes de usar."), p.Name, worst));
        }

        // Cota do greide na estaca do PIV: no meio da parábola, a flecha (i2 - i1) L / 8.
        static double Grade(List<Pvi> v, Pvi q)
        {
            int k = v.IndexOf(q);
            if (q.Curve != VCurve.Parabola || k == 0 || k == v.Count - 1)
                return q.Z;
            double i1 = (q.Z - v[k - 1].Z) / (q.Sta - v[k - 1].Sta), i2 = (v[k + 1].Z - q.Z) / (v[k + 1].Sta - q.Sta);
            return q.Z + (i2 - i1) * q.Length / 8;
        }

        // A superfície de um perfil do terreno: a gravada nele, ou a que dá nome a ele
        // ("TN - Surface (1)" ou "EIXO - TN", os nomes que o Civil 3D sugere).
        ObjectId SurfaceFor(ProfileData p)
        {
            ObjectId id;
            if (!string.IsNullOrEmpty(p.Surface) && m_surfaces.TryGetValue(p.Surface, out id))
                return id;
            string best = m_surfaces.Keys.Where(n => p.Name != null && (p.Name == n || p.Name.StartsWith(n + " - ", StringComparison.OrdinalIgnoreCase)
                                                      || p.Name.EndsWith(" - " + n, StringComparison.OrdinalIgnoreCase)))
                                         .OrderByDescending(n => n.Length).FirstOrDefault();
            return best == null ? ObjectId.Null : m_surfaces[best];
        }

        void ProfileView(CivilItem i)
        {
            var v = i.ProfileView();
            ObjectId aid;
            if (!m_created.TryGetValue(v.AlignmentFile ?? "", out aid))
            {
                m_rep.Note(string.Format(L.T("{0}: its alignment did not come in, so the view stayed as plain drawing.",
                                             "{0}: o alinhamento dela não entrou, então a vista ficou só como desenho."), v.Name));
                return;
            }
            using (var tr = m_db.TransactionManager.StartTransaction())
            {
                var id = Autodesk.Civil.DatabaseServices.ProfileView.Create(aid, new Point3d(v.X, v.Y, 0));
                var pv = (ProfileView)tr.GetObject(id, OpenMode.ForWrite);
                try { pv.Name = v.Name; } catch { /* nome repetido: fica o do Civil 3D */ }
                if (v.ZTop > v.ZBase)
                {
                    pv.ElevationRangeMode = ElevationRangeType.UserSpecified;
                    pv.ElevationMax = v.ZTop;
                    pv.ElevationMin = v.ZBase;
                }
                Created(i, "ProfileView", pv.Name, id);
                m_rep.Ok(L.T("Profile view ", "Vista de perfil ") + pv.Name);
                tr.Commit();
            }
        }

        // ---------------------------------------------------------------- feature lines

        void FeatureLines(CivilItem i)
        {
            int n = 0;
            foreach (var f in i.FeatureLines())
                using (var tr = m_db.TransactionManager.StartTransaction())
                {
                    var ms = (BlockTableRecord)tr.GetObject(SymbolUtilityServices.GetBlockModelSpaceId(m_db), OpenMode.ForWrite);
                    ObjectId source;
                    using (var pts = new Point3dCollection())
                    {
                        var e0 = f.Elements[0];
                        pts.Add(new Point3d(e0.Start.X, e0.Start.Y, Z(e0.StartZ)));
                        foreach (var e in f.Elements)
                            pts.Add(new Point3d(e.End.X, e.End.Y, Z(e.EndZ)));
                        var pl = new Polyline3d(Poly3dType.SimplePoly, pts, false);
                        source = ms.AppendEntity(pl);
                        tr.AddNewlyCreatedDBObject(pl, true);
                    }
                    string name = Civil.UniqueName(string.IsNullOrEmpty(f.Name) ? "IM3D " + (n + 1) : f.Name, Civil.Names(tr, m_cd.GetSitelessFeatureLineIds()));
                    var id = FeatureLine.Create(name, source);
                    var fl = (FeatureLine)tr.GetObject(id, OpenMode.ForWrite);
                    for (int k = 0; k < f.Elements.Count; ++k)
                        if (f.Elements[k].Bulge != 0)
                            fl.SetBulge(k, f.Elements[k].Bulge);
                    var pl3 = tr.GetObject(source, OpenMode.ForWrite, true);
                    if (!pl3.IsErased)
                        pl3.Erase();
                    tr.Commit();
                    ++n;
                }
            m_replaced.Add(i.File);
            if (n > 0)
                m_rep.Ok(string.Format(L.T("Feature lines {0}: {1}", "Feature lines {0}: {1}"), i.Name, n));
        }

        static double Z(double z) { return double.IsNaN(z) ? 0 : z; }

        // ---------------------------------------------------------------- desenho 2D

        // ---------------------------------------------------------------- bueiros

        // O que já está no desenho com a marca de cada item (arquivo -> entidades).
        Dictionary<string, List<ObjectId>> Tagged(List<CivilItem> items)
        {
            var o = new Dictionary<string, List<ObjectId>>(StringComparer.OrdinalIgnoreCase);
            if (items.Count == 0)
                return o;
            var files = new HashSet<string>(items.Select(i => i.File), StringComparer.OrdinalIgnoreCase);
            using (var tr = m_db.TransactionManager.StartTransaction())
            {
                foreach (ObjectId id in (BlockTableRecord)tr.GetObject(SymbolUtilityServices.GetBlockModelSpaceId(m_db), OpenMode.ForRead))
                {
                    string tag = Civil.TagOf(tr.GetObject(id, OpenMode.ForRead));
                    if (tag == null || !files.Contains(tag))
                        continue;
                    if (!o.ContainsKey(tag))
                        o[tag] = new List<ObjectId>();
                    o[tag].Add(id);
                }
                tr.Commit();
            }
            return o;
        }

        // Cada bueiro vira um bloco com os sólidos e os dados. Das linhas dele no desenho 2D ficam o rótulo e a seta do
        // escoamento; o resto sai, e também o que uma importação anterior deixou deste bueiro (before).
        void Culverts(List<CivilItem> items, Dictionary<string, List<ObjectId>> before)
        {
            var now = Tagged(items);
            int made = 0, updated = 0;
            string noData = null;
            foreach (var i in items)
                Each(i, () =>
                {
                    var c = i.Culvert();
                    if (c == null)
                        return;
                    List<ObjectId> old, drawn;
                    if (!before.TryGetValue(i.File, out old))
                        old = new List<ObjectId>();
                    if (!now.TryGetValue(i.File, out drawn))
                        drawn = new List<ObjectId>();
                    ObjectId id;
                    using (var tr = m_db.TransactionManager.StartTransaction())
                    {
                        string body = "IM-DRAI-CULV", head = "IM-DRAI-CULV-HEAD";
                        foreach (var e in drawn.Select(d => (Autodesk.AutoCAD.DatabaseServices.Entity)tr.GetObject(d, OpenMode.ForWrite)).ToList())
                        {
                            bool stale = old.Contains(e.ObjectId), text = e is DBText || e is MText || e.Layer.IndexOf("TEXT", StringComparison.OrdinalIgnoreCase) >= 0;
                            // Os layers do arquivo valem (o estilo do bueiro pode ter trocado os de costume).
                            if (!stale && !text && e is Line)
                                body = e.Layer;
                            else if (!stale && !text && e.Layer.IndexOf("HEAD", StringComparison.OrdinalIgnoreCase) >= 0)
                                head = e.Layer;
                            if (stale || !text)
                                CulvertDrawer.Erase(tr, e);
                        }
                        id = CulvertDrawer.Draw(tr, m_db, i.File, c, Layer(tr, body), Layer(tr, head));
                        tr.Commit();
                    }
                    m_created[i.File] = id;
                    ++made;
                    if (old.Count > 0)
                        ++updated;
                    if (noData == null)
                        try
                        {
                            using (var tr = m_db.TransactionManager.StartTransaction())
                            {
                                CulvertDrawer.SetData(tr, m_db, id, c);
                                tr.Commit();
                            }
                        }
                        catch (Exception e) { noData = e.Message; } // o sólido fica; os dados continuam guardados no DWG
                });
            if (made > 0)
                m_rep.Ok(string.Format(noData == null ? L.T("Culverts in 3D, with their data in the properties: {0}", "Bueiros em 3D, com os dados nas propriedades: {0}")
                                                     : L.T("Culverts in 3D: {0}", "Bueiros em 3D: {0}"), made));
            if (updated > 0)
                m_rep.Note(string.Format(L.T("{0} culvert(s) were already in the drawing and were updated from the file.", "{0} bueiro(s) já estavam no desenho e foram atualizados pelo arquivo."), updated));
            if (noData != null)
                m_rep.Fail(L.T("Culvert data in the properties", "Dados dos bueiros nas propriedades"), new InvalidOperationException(noData));
        }

        ObjectId Layer(Transaction tr, string name)
        {
            var t = (LayerTable)tr.GetObject(m_db.LayerTableId, OpenMode.ForRead);
            if (t.Has(name))
                return t[name];
            t.UpgradeOpen();
            var l = new LayerTableRecord { Name = name };
            var id = t.Add(l);
            tr.AddNewlyCreatedDBObject(l, true);
            return id;
        }

        void Kept(List<CivilItem> items)
        {
            var names = new Dictionary<CivilKind, string>
            {
                { CivilKind.Culvert, L.T("culverts", "bueiros") }, { CivilKind.Parcels, L.T("parcels", "lotes") },
                { CivilKind.PipeNetwork, L.T("pipe networks", "redes de tubulação") }
            };
            foreach (var g in items.Where(i => names.ContainsKey(i.Kind)).GroupBy(i => i.Kind))
                m_rep.Note(string.Format(L.T("{0} ({1}): came in as plain drawing, not as Civil 3D objects. The original data is kept in this DWG and goes back when you export to .im3d.",
                                             "{0} ({1}): entraram como desenho, não como objetos do Civil 3D. Os dados originais ficam guardados neste DWG e voltam ao exportar para .im3d."),
                                         names[g.Key], g.Count()));
        }

        void Drawing(byte[] dxf, string baseFolder)
        {
            Say(L.T("2D drawing...", "Desenho 2D..."));
            string temp = Path.Combine(Path.GetTempPath(), "im3d-" + Guid.NewGuid().ToString("N"));
            Directory.CreateDirectory(temp);
            try
            {
                string file = Path.Combine(temp, "desenho.dxf");
                File.WriteAllBytes(file, dxf);
                using (var side = new Database(false, true))
                {
                    side.DxfIn(file, Path.Combine(temp, "dxf.log"));
                    int sheets = 0;
                    using (var ids = new ObjectIdCollection())
                    {
                        using (var tr = side.TransactionManager.StartTransaction())
                        {
                            foreach (ObjectId id in (BlockTableRecord)tr.GetObject(SymbolUtilityServices.GetBlockModelSpaceId(side), OpenMode.ForRead))
                            {
                                string tag = Civil.TagOf(tr.GetObject(id, OpenMode.ForRead));
                                if (tag == null || !m_replaced.Contains(tag))
                                    ids.Add(id);
                            }
                            foreach (DBDictionaryEntry d in (DBDictionary)tr.GetObject(side.LayoutDictionaryId, OpenMode.ForRead))
                            {
                                var lay = (Layout)tr.GetObject(d.Value, OpenMode.ForRead);
                                // Toda folha tem ao menos a viewport dela mesma.
                                if (!lay.ModelType && ((BlockTableRecord)tr.GetObject(lay.BlockTableRecordId, OpenMode.ForRead)).Cast<ObjectId>().Skip(1).Any())
                                    ++sheets;
                            }
                            tr.Commit();
                        }
                        if (ids.Count > 0)
                            using (var map = new IdMapping())
                                m_db.WblockCloneObjects(ids, SymbolUtilityServices.GetBlockModelSpaceId(m_db), map, DuplicateRecordCloning.Ignore, false);
                        m_rep.Ok(string.Format(L.T("2D drawing: {0} objects", "Desenho 2D: {0} objetos"), ids.Count));
                    }
                    if (sheets > 0)
                        m_rep.Note(string.Format(L.T("{0} layout sheet(s) did not come in, only model space.", "{0} folha(s) de layout não entraram, só o espaço do modelo."), sheets));
                }
            }
            finally
            {
                try { Directory.Delete(temp, true); } catch (IOException) { /* o Windows limpa a pasta temporária */ }
            }
        }
    }
}
