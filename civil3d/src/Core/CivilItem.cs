using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Xml.Linq;

namespace InfoModel3D.Core
{
    public enum CivilKind { Alignment, Surface, Points, FeatureLines, ProfileView, PipeNetwork, Parcels, Culvert, Styles, Other }

    public struct P2
    {
        public double X, Y; // Este, Norte
        public P2(double x, double y) { X = x; Y = y; }
        public double To(P2 o) { return Math.Sqrt((X - o.X) * (X - o.X) + (Y - o.Y) * (Y - o.Y)); }
    }

    public enum ElementKind { Line, Curve, Spiral }

    public sealed class Element
    {
        public ElementKind Kind;
        public P2 Start, End, Center, PI;
        public double Radius;                                   // curva
        public double RadiusStart = double.PositiveInfinity;    // espiral (infinito = tangente)
        public double RadiusEnd = double.PositiveInfinity;
        public double Length;
        public double StartZ = double.NaN, EndZ = double.NaN;   // feature lines
        public bool Clockwise;
        public string SpiralType = "clothoid";

        /// <summary>Ângulo da curva (rad, positivo).</summary>
        public double Sweep
        {
            get
            {
                double a0 = Math.Atan2(Start.Y - Center.Y, Start.X - Center.X), a1 = Math.Atan2(End.Y - Center.Y, End.X - Center.X);
                double d = Clockwise ? a0 - a1 : a1 - a0;
                while (d <= 1e-12) d += 2 * Math.PI;
                while (d > 2 * Math.PI) d -= 2 * Math.PI;
                return d;
            }
        }
        public P2 Middle
        {
            get
            {
                if (Kind != ElementKind.Curve)
                    return new P2((Start.X + End.X) / 2, (Start.Y + End.Y) / 2);
                double a = Math.Atan2(Start.Y - Center.Y, Start.X - Center.X) + (Clockwise ? -1 : 1) * Sweep / 2, r = Start.To(Center);
                return new P2(Center.X + r * Math.Cos(a), Center.Y + r * Math.Sin(a));
            }
        }
        public double Bulge { get { return Kind != ElementKind.Curve ? 0 : (Clockwise ? -1 : 1) * Math.Tan(Sweep / 4); } }
    }

    public enum VCurve { None, Parabola, Asymmetric, Circular }

    public sealed class Pvi
    {
        public double Sta, Z, Length, LengthOut, Radius;
        public VCurve Curve;
    }

    public sealed class ProfileData
    {
        public string Name, Surface;     // Surface: a superfície de um perfil do terreno, quando gravada
        public bool Existing;            // perfil do terreno (ProfSurf)
        public List<Pvi> Pvis = new List<Pvi>();

        /// <summary>Tira os pontos que não mudam o perfil mais que tol (Douglas-Peucker, só na cota): milhares viram centenas.</summary>
        public static List<Pvi> Simplify(List<Pvi> pvis, double tol)
        {
            var v = pvis.OrderBy(q => q.Sta).ToList();
            if (v.Count < 3)
                return v;
            var keep = new bool[v.Count];
            keep[0] = keep[v.Count - 1] = true;
            var todo = new Stack<KeyValuePair<int, int>>();
            todo.Push(new KeyValuePair<int, int>(0, v.Count - 1));
            while (todo.Count > 0)
            {
                var r = todo.Pop();
                int a = r.Key, b = r.Value, worst = -1;
                double most = tol, len = v[b].Sta - v[a].Sta;
                for (int i = a + 1; i < b; ++i)
                {
                    double t = len <= 0 ? 0 : (v[i].Sta - v[a].Sta) / len, d = Math.Abs(v[a].Z + (v[b].Z - v[a].Z) * t - v[i].Z);
                    if (d > most) { most = d; worst = i; }
                }
                if (worst < 0)
                    continue;
                keep[worst] = true;
                todo.Push(new KeyValuePair<int, int>(a, worst));
                todo.Push(new KeyValuePair<int, int>(worst, b));
            }
            return v.Where((q, i) => keep[i]).ToList();
        }
    }

    public sealed class StaEquation { public double Internal, Back, Ahead; public bool Increasing = true; }

    public sealed class AlignmentData
    {
        public string Name, Desc;
        public double StaStart, Length;
        public List<Element> Elements = new List<Element>();
        public List<StaEquation> Equations = new List<StaEquation>();
        public List<ProfileData> Profiles = new List<ProfileData>();
        public int CrossSections, Superelevations;
        public double ElementsLength { get { return Elements.Sum(e => e.Length); } }
    }

    public sealed class PointData { public string Number, Desc; public double X, Y, Z; }
    public sealed class PointGroupData { public string Name; public List<PointData> Points = new List<PointData>(); }

    public sealed class FeatureLineData { public string Name; public List<Element> Elements = new List<Element>(); }

    public sealed class ProfileViewData
    {
        public string Name, AlignmentFile;
        public double X, Y, StaStart, StaEnd, ZBase, ZTop, Vexag = 10;
    }

    public sealed class SurfaceData
    {
        public string Name, Desc;
        public List<double[]> Points = new List<double[]>(); // x, y, z
        public List<int[]> Faces = new List<int[]>();        // índices em Points
    }

    /// <summary>Um item da pasta civil/ do .im3d (um LandXML por objeto).</summary>
    public sealed class CivilItem
    {
        static readonly HashSet<string> Header = new HashSet<string> { "Units", "CoordinateSystem", "Project", "Application", "Feature" };

        public string File;
        public CivilKind Kind;
        public string Name;
        public string Style;             // estilo do InfoModel (Feature InfoModelStyle)
        public byte[] Xml;
        XDocument m_doc;
        XElement m_col;

        public static CivilItem Load(string file, byte[] xml)
        {
            var it = new CivilItem { File = file, Xml = xml };
            using (var s = new MemoryStream(xml))
                it.m_doc = XDocument.Load(s);
            var root = it.m_doc.Root;
            if (root.Name.LocalName == "InfoModelStyles")
            {
                it.Kind = CivilKind.Styles;
                it.Name = "InfoModel Styles";
                return it;
            }
            var col = it.m_col = root.Elements().FirstOrDefault(e => !Header.Contains(e.Name.LocalName));
            string tag = col == null ? "" : col.Name.LocalName;
            XElement target = col;
            switch (tag)
            {
                case "Alignments": it.Kind = CivilKind.Alignment; target = Kids(col, "Alignment").FirstOrDefault(); break;
                case "Surfaces": it.Kind = CivilKind.Surface; target = Kids(col, "Surface").FirstOrDefault(); break;
                case "PipeNetworks": it.Kind = CivilKind.PipeNetwork; target = Kids(col, "PipeNetwork").FirstOrDefault(); break;
                case "CgPoints": it.Kind = CivilKind.Points; break;
                case "Parcels": it.Kind = CivilKind.Parcels; break;
                case "PlanFeatures": it.Kind = CivilKind.FeatureLines; break;
                case "InfoModelProfileViews": it.Kind = CivilKind.ProfileView; break;
                case "InfoModelDrainage": it.Kind = CivilKind.Culvert; target = col.Elements().FirstOrDefault(); break;
                default: it.Kind = CivilKind.Other; break;
            }
            it.Name = target == null ? null : Attr(target, "name");
            if (string.IsNullOrEmpty(it.Name))
                it.Name = Path.GetFileNameWithoutExtension(file);
            var style = root.Descendants().FirstOrDefault(e => e.Name.LocalName == "Feature" && Attr(e, "code") == "InfoModelStyle");
            if (style != null)
                it.Style = Kids(style, "Property").Where(p => Attr(p, "label") == "style").Select(p => Attr(p, "value")).FirstOrDefault();
            return it;
        }

        public bool LinearUnitIsMeter
        {
            get
            {
                var u = m_doc.Root.Elements().FirstOrDefault(e => e.Name.LocalName == "Units");
                var m = u == null ? null : u.Elements().FirstOrDefault();
                return m == null || (Attr(m, "linearUnit") ?? "meter") == "meter";
            }
        }

        /// <summary>Código do sistema de coordenadas do Map/Civil 3D ("SA-SIR-24S"), se o arquivo tem.</summary>
        public string CoordinateSystemCode
        {
            get
            {
                var c = m_doc.Root.Elements().FirstOrDefault(e => e.Name.LocalName == "CoordinateSystem");
                return c != null && (Attr(c, "fileLocation") ?? "").StartsWith("AutoCAD Map Zone Name", StringComparison.Ordinal)
                    ? Attr(c, "horizontalCoordinateSystemName") : null;
            }
        }

        // ---------------------------------------------------------------- bueiros

        /// <summary>O bueiro deste item; null nos outros itens de drenagem (estudo, seções).</summary>
        public Culvert Culvert()
        {
            var e = m_col == null ? null : m_col.Elements().FirstOrDefault(x => x.Name.LocalName == "PipeCulvert" || x.Name.LocalName == "BoxCulvert");
            return e == null ? null : Core.Culvert.Load(e);
        }

        // ---------------------------------------------------------------- alinhamentos

        public AlignmentData Alignment()
        {
            var al = Kids(m_col, "Alignment").First();
            var a = new AlignmentData { Name = Name, Desc = Attr(al, "desc"), StaStart = Num(al, "staStart"), Length = Num(al, "length") };
            foreach (var cg in Kids(al, "CoordGeom"))
                a.Elements.AddRange(Geometry(cg));
            foreach (var q in Kids(al, "StaEquation"))
                a.Equations.Add(new StaEquation
                {
                    Internal = Num(q, "staInternal"), Back = Num(q, "staBack"), Ahead = Num(q, "staAhead"),
                    Increasing = Attr(q, "staIncrement") != "decreasing"
                });
            foreach (var pr in Kids(al, "Profile"))
                foreach (var e in pr.Elements())
                {
                    if (e.Name.LocalName == "ProfSurf")
                    {
                        var p = new ProfileData { Name = Attr(e, "name"), Surface = Attr(e, "desc"), Existing = true };
                        foreach (var list in Kids(e, "PntList2D"))
                        {
                            var v = Numbers(list.Value);
                            for (int i = 0; i + 1 < v.Count; i += 2)
                                p.Pvis.Add(new Pvi { Sta = v[i], Z = v[i + 1] });
                        }
                        a.Profiles.Add(p);
                    }
                    else if (e.Name.LocalName == "ProfAlign")
                    {
                        var p = new ProfileData { Name = Attr(e, "name") };
                        foreach (var c in e.Elements())
                        {
                            var v = Numbers(c.Value);
                            if (v.Count < 2)
                                continue;
                            var q = new Pvi { Sta = v[0], Z = v[1] };
                            switch (c.Name.LocalName)
                            {
                                case "PVI": break;
                                case "ParaCurve": q.Curve = VCurve.Parabola; q.Length = Num(c, "length"); break;
                                case "UnsymParaCurve": q.Curve = VCurve.Asymmetric; q.Length = Num(c, "lengthIn"); q.LengthOut = Num(c, "lengthOut"); break;
                                case "CircCurve": q.Curve = VCurve.Circular; q.Length = Num(c, "length"); q.Radius = Num(c, "radius"); break;
                                default: continue;
                            }
                            if (q.Curve != VCurve.None && q.Length <= 0 && q.Radius <= 0)
                                q.Curve = VCurve.None;
                            p.Pvis.Add(q);
                        }
                        a.Profiles.Add(p);
                    }
                }
            a.CrossSections = al.Descendants().Count(e => e.Name.LocalName == "CrossSect");
            a.Superelevations = Kids(al, "Superelevation").Count();
            return a;
        }

        static IEnumerable<Element> Geometry(XElement cg)
        {
            foreach (var c in cg.Elements())
            {
                var e = new Element { Length = Num(c, "length") };
                double z0, z1, zz;
                if (!Point(c, "Start", out e.Start, out z0) || !Point(c, "End", out e.End, out z1))
                    continue;
                e.StartZ = z0;
                e.EndZ = z1;
                e.Clockwise = string.Equals(Attr(c, "rot"), "cw", StringComparison.OrdinalIgnoreCase);
                switch (c.Name.LocalName)
                {
                    case "Line": e.Kind = ElementKind.Line; break;
                    case "Curve":
                        if (Point(c, "Center", out e.Center, out zz))
                        {
                            e.Kind = ElementKind.Curve;
                            e.Radius = Num(c, "radius");
                            if (e.Radius <= 0) e.Radius = e.Start.To(e.Center);
                        }
                        break;
                    case "Spiral":
                        if (Point(c, "PI", out e.PI, out zz))
                        {
                            e.Kind = ElementKind.Spiral;
                            e.RadiusStart = Radius(Attr(c, "radiusStart"));
                            e.RadiusEnd = Radius(Attr(c, "radiusEnd"));
                            e.SpiralType = Attr(c, "spiType") ?? "clothoid";
                        }
                        break;
                    default: continue;
                }
                if (e.Length <= 0)
                    e.Length = e.Kind == ElementKind.Curve ? e.Radius * e.Sweep : e.Start.To(e.End);
                if (e.Length > 1e-6) // o Civil 3D não aceita elemento sem comprimento
                    yield return e;
            }
        }

        static double Radius(string s)
        {
            double r;
            return double.TryParse(s, NumberStyles.Float, CultureInfo.InvariantCulture, out r) && r > 0 ? r : double.PositiveInfinity;
        }

        // ---------------------------------------------------------------- superfícies, pontos, feature lines, vistas

        /// <summary>Quantos pontos e triângulos (visíveis) a superfície tem.</summary>
        public void SurfaceCounts(out int points, out int faces)
        {
            points = m_col.Descendants().Count(e => e.Name.LocalName == "P" && e.Parent.Name.LocalName == "Pnts");
            faces = m_col.Descendants().Count(e => e.Name.LocalName == "F" && Attr(e, "i") != "1");
        }

        public SurfaceData Surface()
        {
            var sf = Kids(m_col, "Surface").First();
            var s = new SurfaceData { Name = Name, Desc = Attr(sf, "desc") };
            var def = Kids(sf, "Definition").FirstOrDefault();
            if (def == null)
                return s;
            var index = new Dictionary<string, int>();
            foreach (var p in Kids(def, "Pnts").SelectMany(x => Kids(x, "P")))
            {
                var v = Numbers(p.Value);
                if (v.Count < 3)
                    continue;
                index[Attr(p, "id") ?? ""] = s.Points.Count;
                s.Points.Add(new[] { v[1], v[0], v[2] });
            }
            foreach (var f in Kids(def, "Faces").SelectMany(x => Kids(x, "F")))
            {
                if (Attr(f, "i") == "1")
                    continue;
                var ids = f.Value.Split((char[])null, StringSplitOptions.RemoveEmptyEntries);
                int a, b, c;
                if (ids.Length >= 3 && index.TryGetValue(ids[0], out a) && index.TryGetValue(ids[1], out b) && index.TryGetValue(ids[2], out c))
                    s.Faces.Add(new[] { a, b, c });
            }
            return s;
        }

        public PointGroupData Points()
        {
            var g = new PointGroupData { Name = Name };
            foreach (var e in m_col.Descendants().Where(e => e.Name.LocalName == "CgPoint"))
            {
                var v = Numbers(e.Value);
                if (v.Count >= 2)
                    g.Points.Add(new PointData { Number = Attr(e, "name"), Desc = Attr(e, "desc") ?? Attr(e, "code"), X = v[1], Y = v[0], Z = v.Count > 2 ? v[2] : 0 });
            }
            return g;
        }

        public List<FeatureLineData> FeatureLines()
        {
            var o = new List<FeatureLineData>();
            foreach (var f in Kids(m_col, "PlanFeature"))
            {
                var d = new FeatureLineData { Name = Attr(f, "name") };
                foreach (var cg in Kids(f, "CoordGeom"))
                    d.Elements.AddRange(Geometry(cg));
                if (d.Elements.Count > 0)
                    o.Add(d);
            }
            return o;
        }

        public ProfileViewData ProfileView()
        {
            var v = Kids(m_col, "ProfileView").First();
            return new ProfileViewData
            {
                Name = Name, AlignmentFile = Attr(v, "alignment"), X = Num(v, "x"), Y = Num(v, "y"),
                StaStart = Num(v, "staStart"), StaEnd = Num(v, "staEnd"), ZBase = Num(v, "zBase"), ZTop = Num(v, "zTop"), Vexag = Num(v, "vexag")
            };
        }

        /// <summary>O mesmo LandXML com outro nome de superfície (para importar sem repetir nome).</summary>
        public string SurfaceNameInFile { get { return Attr(Kids(m_col, "Surface").First(), "name"); } }

        // ---------------------------------------------------------------- ajudas

        static IEnumerable<XElement> Kids(XElement e, string tag) { return e == null ? Enumerable.Empty<XElement>() : e.Elements().Where(x => x.Name.LocalName == tag); }
        static string Attr(XElement e, string name) { var a = e.Attribute(name); return a == null ? null : a.Value; }

        static double Num(XElement e, string name)
        {
            double v;
            return double.TryParse(Attr(e, name), NumberStyles.Float, CultureInfo.InvariantCulture, out v) ? v : 0;
        }

        static List<double> Numbers(string s)
        {
            var o = new List<double>();
            foreach (var t in s.Split((char[])null, StringSplitOptions.RemoveEmptyEntries))
            {
                double v;
                if (double.TryParse(t, NumberStyles.Float, CultureInfo.InvariantCulture, out v))
                    o.Add(v);
            }
            return o;
        }

        static bool Point(XElement e, string tag, out P2 p, out double z)
        {
            var c = Kids(e, tag).FirstOrDefault();
            var v = c == null ? new List<double>() : Numbers(c.Value);
            p = v.Count >= 2 ? new P2(v[1], v[0]) : new P2(); // LandXML: Norte Este [Cota]
            z = v.Count >= 3 ? v[2] : double.NaN;
            return v.Count >= 2;
        }
    }
}
