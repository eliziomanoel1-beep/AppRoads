using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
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

namespace InfoModel3D.Civil3D
{
    /// <summary>O desenho aberto no Civil 3D para um .im3d (o desenho em DXF e cada objeto em LandXML).</summary>
    sealed class Exporter
    {
        readonly Database m_db;
        readonly CivilDocument m_cd;
        readonly Editor m_ed;
        readonly Report m_rep = new Report();
        readonly Im3dPackage m_pack = new Im3dPackage();
        readonly CivilWriter m_w = new CivilWriter();
        readonly Dictionary<string, string> m_styles = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
        readonly Dictionary<string, Point3d> m_blocks = new Dictionary<string, Point3d>(StringComparer.OrdinalIgnoreCase); // bueiros: arquivo -> inserção
        readonly Dictionary<ObjectId, string> m_alignFiles = new Dictionary<ObjectId, string>();

        public Exporter(Database db, Editor ed)
        {
            m_db = db;
            m_ed = ed;
            m_cd = CivilDocument.GetCivilDocument(db);
        }

        public Report Run(string path)
        {
            var zone = m_cd.Settings.DrawingSettings.UnitZoneSettings;
            if (zone.DrawingUnits != DrawingUnitType.Meters)
                throw new InvalidOperationException(L.T("This drawing is in feet; InfoModel 3D works in meters.", "Este desenho está em pés; o InfoModel 3D trabalha em metros."));
            try { m_w.CoordinateSystem = zone.CoordinateSystemCode == "." ? null : zone.CoordinateSystemCode; }
            catch { /* sem sistema de coordenadas */ }
            m_w.AppVersion = System.Convert.ToString(Autodesk.AutoCAD.ApplicationServices.Core.Application.GetSystemVariable("ACADVER"));

            var stash = Stash.Read(m_db);
            byte[] map;
            if (stash.TryGetValue(Stash.StyleMap, out map))
                foreach (var line in Encoding.UTF8.GetString(map).Split('\n').Select(l => l.Split('\t')).Where(l => l.Length == 3))
                    m_styles[line[0] + "\t" + line[1]] = line[2];
            stash.Remove(Stash.StyleMap);

            Each(L.T("Surface", "Superfície"), m_cd.GetSurfaceIds(), Surface);
            Points();
            Each(L.T("Alignment", "Alinhamento"), m_cd.GetAlignmentIds(), Alignment);
            foreach (var a in m_alignFiles.Keys.ToList())
                Each(L.T("Profile view", "Vista de perfil"), ProfileViews(a), ProfileView);
            FeatureLines();
            Each(L.T("Pipe network", "Rede de tubulação"), m_cd.GetPipeNetworkIds(), Network);

            Say(L.T("2D drawing...", "Desenho 2D..."));
            var tags = Drawing();
            int back = 0;
            foreach (var s in stash)
            {
                // Bueiro ou lote apagado do desenho aqui no Civil 3D não volta.
                var item = CivilItem.Load(s.Key, s.Value);
                var kind = item.Kind;
                bool drawn = kind == CivilKind.Culvert || kind == CivilKind.Parcels || kind == CivilKind.PipeNetwork;
                if ((drawn && !tags.Contains(s.Key)) || m_pack.Civil.ContainsKey(s.Key))
                    continue;
                m_pack.Civil[s.Key] = s.Value;
                Point3d at;
                var culvert = m_blocks.TryGetValue(s.Key, out at) ? item.Culvert() : null;
                if (culvert != null && at.DistanceTo(new Point3d(culvert.Origin.X, culvert.Origin.Y, culvert.Origin.Z)) > 0.001)
                    m_rep.Note(string.Format(L.T("{0}: it was moved here in Civil 3D, but goes back at its original place. Move culverts in InfoModel 3D.",
                                                 "{0}: foi movido aqui no Civil 3D, mas volta no lugar original. Mova os bueiros no InfoModel 3D."), item.Name));
                if (drawn)
                    ++back;
            }
            if (back > 0)
                m_rep.Ok(string.Format(L.T("InfoModel 3D items kept in this DWG (culverts, parcels, networks): {0}", "Itens do InfoModel 3D guardados neste DWG (bueiros, lotes, redes): {0}"), back));
            Say(L.T("Saving ", "Gravando ") + Path.GetFileName(path) + "...");
            m_pack.Write(path);
            return m_rep;
        }

        void Say(string s) { m_ed.WriteMessage("\n" + s.Replace("{", "{{").Replace("}", "}}")); }

        string StyleOf(string kind, string name)
        {
            string s;
            return m_styles.TryGetValue(kind + "\t" + name, out s) ? s : null;
        }

        void Each(string what, ObjectIdCollection ids, Action<Transaction, ObjectId> one)
        {
            foreach (ObjectId id in ids)
                using (var tr = m_db.TransactionManager.StartTransaction())
                {
                    string name = "";
                    try
                    {
                        var e = tr.GetObject(id, OpenMode.ForRead) as Autodesk.Civil.DatabaseServices.Entity;
                        name = e == null ? "" : e.Name;
                        Say(what + " " + name + "...");
                        one(tr, id);
                    }
                    catch (Exception e) { m_rep.Fail(what + " " + name, e); }
                    tr.Commit();
                }
        }

        // ---------------------------------------------------------------- superfícies e pontos

        void Surface(Transaction tr, ObjectId id)
        {
            var s = tr.GetObject(id, OpenMode.ForRead) as TinSurface;
            if (s == null)
            {
                m_rep.Note(string.Format(L.T("{0}: only TIN surfaces are exported (this is a grid or volume surface).",
                                             "{0}: só superfícies TIN são exportadas (esta é de grade ou de volume)."),
                                         ((Autodesk.Civil.DatabaseServices.Entity)tr.GetObject(id, OpenMode.ForRead)).Name));
                return;
            }
            var d = new SurfaceData { Name = s.Name, Desc = s.Description };
            var index = new Dictionary<Point3d, int>();
            Func<TinSurfaceVertex, int> at = v =>
            {
                var p = v.Location;
                int i;
                if (!index.TryGetValue(p, out i))
                {
                    index[p] = i = d.Points.Count;
                    d.Points.Add(new[] { p.X, p.Y, p.Z });
                }
                return i;
            };
            foreach (TinSurfaceTriangle t in s.GetTriangles(false))
                using (t)
                    d.Faces.Add(new[] { at(t.Vertex1), at(t.Vertex2), at(t.Vertex3) });
            if (d.Faces.Count == 0)
            {
                m_rep.Note(string.Format(L.T("{0}: the surface is empty, not exported.", "{0}: a superfície está vazia, não foi exportada."), s.Name));
                return;
            }
            m_pack.AddCivil(Im3dPackage.FileName("Surface", s.Name), m_w.Surface(d, StyleOf("Surface", s.Name)));
            m_rep.Ok(string.Format(L.T("Surface {0}: {1} triangles", "Superfície {0}: {1} triângulos"), s.Name, d.Faces.Count));
        }

        void Points()
        {
            if (m_cd.CogoPoints.Count == 0)
                return;
            try
            {
                using (var tr = m_db.TransactionManager.StartTransaction())
                {
                    var rest = new Dictionary<uint, PointData>();
                    foreach (ObjectId id in m_cd.CogoPoints)
                    {
                        var c = (CogoPoint)tr.GetObject(id, OpenMode.ForRead);
                        rest[c.PointNumber] = new PointData { Number = c.PointNumber.ToString(), Desc = c.RawDescription, X = c.Easting, Y = c.Northing, Z = c.Elevation };
                    }
                    // Cada ponto vai uma vez só, no primeiro grupo que o contém; "todos os pontos" fica com o que sobrar.
                    var groups = new List<PointGroup>();
                    foreach (ObjectId id in m_cd.PointGroups)
                        groups.Add((PointGroup)tr.GetObject(id, OpenMode.ForRead));
                    var everything = m_cd.PointGroups.AllPointsPointGroupId;
                    foreach (var g in groups.OrderBy(g => g.ObjectId == everything ? 1 : 0))
                    {
                        var d = new PointGroupData { Name = g.ObjectId == everything ? L.T("Points", "Pontos") : g.Name };
                        foreach (uint n in g.GetPointNumbers())
                        {
                            PointData p;
                            if (rest.TryGetValue(n, out p))
                            {
                                d.Points.Add(p);
                                rest.Remove(n);
                            }
                        }
                        if (d.Points.Count == 0)
                            continue;
                        m_pack.AddCivil(Im3dPackage.FileName("Points", d.Name), m_w.Points(d, StyleOf("Points", d.Name)));
                        m_rep.Ok(string.Format(L.T("Point group {0}: {1} points", "Grupo de pontos {0}: {1} pontos"), d.Name, d.Points.Count));
                    }
                    tr.Commit();
                }
            }
            catch (Exception e) { m_rep.Fail(L.T("Points", "Pontos"), e); }
        }

        // ---------------------------------------------------------------- alinhamentos e perfis

        void Alignment(Transaction tr, ObjectId id)
        {
            var al = (Alignment)tr.GetObject(id, OpenMode.ForRead);
            var a = new AlignmentData { Name = al.Name, Desc = al.Description, StaStart = al.StartingStation, Length = al.Length };
            for (int i = 0; i < al.Entities.Count; ++i)
            {
                var e = al.Entities.GetEntityByOrder(i);
                for (int k = 0; k < e.SubEntityCount; ++k)
                    a.Elements.Add(Convert(e[k]));
            }
            if (a.Elements.Count == 0)
            {
                m_rep.Note(string.Format(L.T("{0}: the alignment is empty, not exported.", "{0}: o alinhamento está vazio, não foi exportado."), al.Name));
                return;
            }
            foreach (StationEquation q in al.StationEquations)
                a.Equations.Add(new StaEquation { Internal = q.RawStationBack, Back = q.StationBack, Ahead = q.StationAhead, Increasing = q.EquationType == StationEquationType.Increasing });
            foreach (ObjectId pid in al.GetProfileIds())
            {
                var p = (Profile)tr.GetObject(pid, OpenMode.ForRead);
                try { a.Profiles.Add(Convert(tr, p)); }
                catch (Exception e) { m_rep.Fail(al.Name + " / " + p.Name, e); }
            }
            a.Profiles.RemoveAll(p => p == null || p.Pvis.Count < 2);
            m_alignFiles[id] = m_pack.AddCivil(Im3dPackage.FileName("Alignment", al.Name), m_w.Alignment(a, StyleOf("Alignment", al.Name)));
            m_rep.Ok(string.Format(L.T("Alignment {0}: {1:0.00} m, {2} elements, {3} profile(s)", "Alinhamento {0}: {1:0.00} m, {2} elementos, {3} perfil(is)"),
                                   al.Name, al.Length, a.Elements.Count, a.Profiles.Count));
        }

        static P2 P(Point2d p) { return new P2(p.X, p.Y); }

        static CoreElement Convert(AlignmentSubEntity s)
        {
            var e = new CoreElement { Start = P(s.StartPoint), End = P(s.EndPoint), Length = s.Length };
            var arc = s as AlignmentSubEntityArc;
            var sp = s as AlignmentSubEntitySpiral;
            if (arc != null)
            {
                e.Kind = ElementKind.Curve;
                e.Center = P(arc.CenterPoint);
                e.Radius = arc.Radius;
                e.Clockwise = arc.Clockwise;
            }
            else if (sp != null)
            {
                e.Kind = ElementKind.Spiral;
                e.PI = P(sp.SPIPoint);
                e.RadiusStart = Radius(sp.RadiusIn);
                e.RadiusEnd = Radius(sp.RadiusOut);
                e.Clockwise = sp.Direction == SpiralDirectionType.DirectionRight;
                e.SpiralType = Spiral(sp.SpiralDefinition);
            }
            return e;
        }

        static double Radius(double r) { return double.IsNaN(r) || double.IsInfinity(r) || r <= 0 || r > 1e7 ? double.PositiveInfinity : r; }

        static string Spiral(SpiralType t)
        {
            switch (t)
            {
                case SpiralType.Bloss: return "bloss";
                case SpiralType.BiQuadratic: return "biquadratic";
                case SpiralType.CubicParabola: return "cubicParabola";
                case SpiralType.JapaneseCubic: return "japaneseCubic";
                case SpiralType.Sinusoidal: return "sinusoid";
                case SpiralType.SineHalfWave: return "sineHalfWave";
                default: return "clothoid";
            }
        }

        ProfileData Convert(Transaction tr, Profile p)
        {
            if (p.ProfileType == ProfileType.Superimposed)
                return null; // é o perfil de outro alinhamento
            var d = new ProfileData { Name = p.Name, Existing = p.ProfileType == ProfileType.EG };
            if (d.Existing)
                try
                {
                    var s = p.DataSourceId.IsNull ? null : tr.GetObject(p.DataSourceId, OpenMode.ForRead) as Autodesk.Civil.DatabaseServices.Entity;
                    d.Surface = s == null ? null : s.Name;
                }
                catch { /* perfil do terreno sem superfície (referência) */ }
            foreach (ProfilePVI v in p.PVIs)
            {
                var q = new Pvi { Sta = Station(v), Z = v.Elevation };
                if (!d.Existing)
                {
                    var c = v.PVIType == ProfileEntityType.None || v.PVIType == ProfileEntityType.Tangent ? null : v.VerticalCurve;
                    var asym = c as ProfileParabolaAsymmetric;
                    var circ = c as ProfileCircular;
                    if (asym != null)
                    {
                        q.Curve = VCurve.Asymmetric;
                        q.Length = asym.AsymmetricLength1;
                        q.LengthOut = asym.AsymmetricLength2;
                    }
                    else if (circ != null)
                    {
                        q.Curve = VCurve.Circular;
                        q.Length = circ.Length;
                        q.Radius = circ.Radius;
                    }
                    else if (c is ProfileParabolaSymmetric)
                    {
                        q.Curve = VCurve.Parabola;
                        q.Length = c.Length;
                    }
                }
                d.Pvis.Add(q);
            }
            d.Pvis = d.Pvis.OrderBy(q => q.Sta).ToList();
            return d;
        }

        // Estaca sem as igualdades de estaca (RawStation só existe a partir do Civil 3D 2024).
#if NETFRAMEWORK
        static readonly System.Reflection.PropertyInfo s_raw = typeof(ProfilePVI).GetProperty("RawStation");
        static double Station(ProfilePVI v) { return s_raw != null ? (double)s_raw.GetValue(v, null) : v.Station; }
#else
        static double Station(ProfilePVI v) { return v.RawStation; }
#endif

        ObjectIdCollection ProfileViews(ObjectId alignment)
        {
            using (var tr = m_db.TransactionManager.StartTransaction())
            {
                var o = ((Alignment)tr.GetObject(alignment, OpenMode.ForRead)).GetProfileViewIds();
                tr.Commit();
                return o;
            }
        }

        void ProfileView(Transaction tr, ObjectId id)
        {
            var v = (ProfileView)tr.GetObject(id, OpenMode.ForRead);
            double x0 = 0, y0 = 0, x1 = 0, y1 = 0;
            v.FindXYAtStationAndElevation(v.StationStart, v.ElevationMin, ref x0, ref y0);
            v.FindXYAtStationAndElevation(v.StationEnd, v.ElevationMax, ref x1, ref y1);
            double dx = v.StationEnd - v.StationStart, dz = v.ElevationMax - v.ElevationMin;
            if (dx <= 0 || dz <= 0)
                return;
            if (x1 <= x0)
                throw new NotSupportedException(L.T("right-to-left profile views are not supported", "vista de perfil da direita para a esquerda não é aceita"));
            var d = new ProfileViewData
            {
                Name = v.Name, AlignmentFile = m_alignFiles[v.AlignmentId], X = x0, Y = y0, StaStart = v.StationStart, StaEnd = v.StationEnd,
                ZBase = v.ElevationMin, ZTop = v.ElevationMax, Vexag = Math.Round(((y1 - y0) / dz) / ((x1 - x0) / dx), 4)
            };
            m_pack.AddCivil(Im3dPackage.FileName("Profile View", v.Name), m_w.ProfileView(d));
            m_rep.Ok(L.T("Profile view ", "Vista de perfil ") + v.Name);
        }

        // ---------------------------------------------------------------- feature lines e redes

        void FeatureLines()
        {
            using (var tr = m_db.TransactionManager.StartTransaction())
            {
                var sets = new List<KeyValuePair<string, ObjectIdCollection>> { new KeyValuePair<string, ObjectIdCollection>("Siteless FeatureLines", m_cd.GetSitelessFeatureLineIds()) };
                foreach (ObjectId sid in m_cd.GetSiteIds())
                {
                    var site = (Site)tr.GetObject(sid, OpenMode.ForRead);
                    sets.Add(new KeyValuePair<string, ObjectIdCollection>(site.Name, site.GetFeatureLineIds()));
                }
                foreach (var set in sets)
                {
                    var lines = new List<FeatureLineData>();
                    foreach (ObjectId id in set.Value)
                        try
                        {
                            var f = tr.GetObject(id, OpenMode.ForRead) as FeatureLine;
                            if (f == null)
                                continue;
                            lines.Add(Convert(f));
                        }
                        catch (Exception e) { m_rep.Fail("Feature line", e); }
                    if (lines.Count == 0)
                        continue;
                    m_pack.AddCivil(Im3dPackage.FileName("PlanFeatures", set.Key), m_w.FeatureLines(set.Key, lines));
                    m_rep.Ok(string.Format("Feature lines {0}: {1}", set.Key, lines.Count));
                }
                tr.Commit();
            }
        }

        static FeatureLineData Convert(FeatureLine f)
        {
            var d = new FeatureLineData { Name = f.Name };
            var pts = f.GetPoints(FeatureLinePointType.AllPoints);
            for (int k = 0; k + 1 < pts.Count; ++k)
            {
                Point3d a = pts[k], b = pts[k + 1];
                var e = new CoreElement { Start = new P2(a.X, a.Y), End = new P2(b.X, b.Y), StartZ = a.Z, EndZ = b.Z };
                double bulge = f.GetBulge(k), chord = e.Start.To(e.End);
                if (Math.Abs(bulge) > 1e-9 && chord > 1e-9)
                {
                    // Centro do arco pela flecha: bulge = tan(ângulo / 4).
                    double h = chord * (1 - bulge * bulge) / (4 * bulge);
                    e.Kind = ElementKind.Curve;
                    e.Clockwise = bulge < 0;
                    e.Center = new P2((a.X + b.X) / 2 - (b.Y - a.Y) / chord * h, (a.Y + b.Y) / 2 + (b.X - a.X) / chord * h);
                    e.Radius = e.Start.To(e.Center);
                    e.Length = e.Radius * e.Sweep;
                }
                else
                    e.Length = chord;
                d.Elements.Add(e);
            }
            return d;
        }

        void Network(Transaction tr, ObjectId id)
        {
            var n = (Network)tr.GetObject(id, OpenMode.ForRead);
            var d = new NetworkData { Name = n.Name };
            foreach (ObjectId sid in n.GetStructureIds())
            {
                var s = (Structure)tr.GetObject(sid, OpenMode.ForRead);
                bool box = s.BoundingShape == BoundingShapeType.Box;
                d.Structs.Add(new StructData
                {
                    Name = s.Name, Desc = s.PartSizeName, X = s.Location.X, Y = s.Location.Y, Rim = s.RimElevation, Sump = s.SumpElevation,
                    Box = box, Diameter = box ? 0 : s.InnerDiameterOrWidth, Width = box ? s.InnerDiameterOrWidth : 0, Length = box ? s.InnerLength : 0
                });
            }
            int loose = 0;
            foreach (ObjectId pid in n.GetPipeIds())
            {
                var p = (Pipe)tr.GetObject(pid, OpenMode.ForRead);
                if (p.StartStructureId.IsNull || p.EndStructureId.IsNull)
                    ++loose; // o LandXML liga cada tubo a duas estruturas
                else
                    d.Pipes.Add(new PipeData
                    {
                        Name = p.Name, Desc = p.PartSizeName, Material = p.Material, Length = p.Length2DCenterToCenter, Slope = Math.Abs(p.Slope),
                        Start = ((Structure)tr.GetObject(p.StartStructureId, OpenMode.ForRead)).Name,
                        End = ((Structure)tr.GetObject(p.EndStructureId, OpenMode.ForRead)).Name,
                        InvertStart = p.StartPoint.Z - p.InnerHeight / 2, InvertEnd = p.EndPoint.Z - p.InnerHeight / 2,
                        Box = p.CrossSectionalShape == SweptShapeType.Rectangular,
                        Diameter = p.InnerDiameterOrWidth, Width = p.InnerDiameterOrWidth, Height = p.InnerHeight
                    });
            }
            m_pack.AddCivil(Im3dPackage.FileName("Pipe Network", n.Name), m_w.Network(d));
            m_rep.Ok(string.Format(L.T("Pipe network {0}: {1} pipes, {2} structures", "Rede {0}: {1} tubos, {2} estruturas"), n.Name, d.Pipes.Count, d.Structs.Count));
            if (loose > 0)
                m_rep.Note(string.Format(L.T("{0}: {1} pipe(s) without a structure at both ends were left out.", "{0}: {1} tubo(s) sem estrutura nas duas pontas ficaram de fora."), n.Name, loose));
        }

        // ---------------------------------------------------------------- desenho 2D

        // Grava o DXF sem os objetos do Civil 3D; devolve os itens do InfoModel que ainda têm desenho.
        HashSet<string> Drawing()
        {
            var tags = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
            using (var tr = m_db.TransactionManager.StartTransaction())
            {
                foreach (ObjectId id in (BlockTableRecord)tr.GetObject(SymbolUtilityServices.GetBlockModelSpaceId(m_db), OpenMode.ForRead))
                {
                    var o = tr.GetObject(id, OpenMode.ForRead);
                    string t = Civil.TagOf(o);
                    if (t == null)
                        continue;
                    tags.Add(t);
                    var block = o as BlockReference;
                    if (block != null)
                        m_blocks[t] = block.Position;
                }
                tr.Commit();
            }
            string temp = Path.Combine(Path.GetTempPath(), "im3d-" + Guid.NewGuid().ToString("N") + ".dxf");
            var removed = new SortedDictionary<string, int>();
            try
            {
                m_db.DxfOut(temp, 16, DwgVersion.AC1032);
                using (var s = File.OpenRead(temp))
                    m_pack.Drawing = DxfTools.StripCivil(s, removed);
            }
            finally
            {
                if (File.Exists(temp))
                    File.Delete(temp);
            }
            m_rep.Ok(L.T("2D drawing (with the layouts)", "Desenho 2D (com os layouts)"));
            // Corredores, etiquetas, seções... o InfoModel 3D ainda não tem: dizer o que ficou.
            var went = new[] { "AECC_TIN_SURFACE", "AECC_ALIGNMENT", "AECC_PROFILE", "AECC_PROFILE_VIEW", "AECC_COGO_POINT", "AECC_POINT_GROUP", "AECC_AUTO_FEATURE_LINE",
                               "AECC_FEATURE_LINE", "AECC_NETWORK", "AECC_PIPE", "AECC_STRUCTURE" };
            var left = removed.Where(r => !went.Contains(r.Key)).Select(r => r.Key + " (" + r.Value + ")").ToList();
            if (left.Count > 0)
                m_rep.Note(L.T("InfoModel 3D has no equivalent yet, left out: ", "O InfoModel 3D ainda não tem equivalente, ficaram de fora: ") + string.Join(", ", left));
            return tags;
        }
    }
}
