using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Text;
using System.Xml;

namespace InfoModel3D.Core
{
    public sealed class NetworkData
    {
        public string Name;
        public List<StructData> Structs = new List<StructData>();
        public List<PipeData> Pipes = new List<PipeData>();
    }
    public sealed class StructData { public string Name, Desc; public double X, Y, Rim, Sump, Diameter, Length, Width; public bool Box; }
    public sealed class PipeData
    {
        public string Name, Start, End, Desc, Material;
        public double InvertStart, InvertEnd, Slope, Length, Diameter, Width, Height;
        public bool Box;
    }

    /// <summary>Escreve um LandXML por objeto, como o InfoModel 3D guarda na pasta civil/.</summary>
    public sealed class CivilWriter
    {
        const string Ns = "http://www.landxml.org/schema/LandXML-1.2";
        public string CoordinateSystem;
        public string AppVersion = "";

        byte[] Document(Action<XmlWriter> body)
        {
            using (var m = new MemoryStream())
            {
                var set = new XmlWriterSettings { Encoding = new UTF8Encoding(false), Indent = true, IndentChars = " ", CheckCharacters = false };
                using (var w = XmlWriter.Create(m, set))
                {
                    w.WriteStartDocument();
                    w.WriteStartElement("LandXML", Ns);
                    w.WriteAttributeString("version", "1.2");
                    w.WriteAttributeString("date", DateTime.Now.ToString("yyyy-MM-dd", CultureInfo.InvariantCulture));
                    w.WriteAttributeString("time", DateTime.Now.ToString("HH:mm:ss", CultureInfo.InvariantCulture));
                    w.WriteStartElement("Units", Ns);
                    w.WriteStartElement("Metric", Ns);
                    foreach (var u in new[] { "areaUnit", "squareMeter", "linearUnit", "meter", "volumeUnit", "cubicMeter", "temperatureUnit", "celsius",
                                              "pressureUnit", "milliBars", "diameterUnit", "millimeter", "angularUnit", "decimal degrees",
                                              "directionUnit", "decimal degrees" }.Select((v, i) => new { v, i }).GroupBy(x => x.i / 2, x => x.v))
                        w.WriteAttributeString(u.First(), u.Last());
                    w.WriteEndElement();
                    w.WriteEndElement();
                    if (!string.IsNullOrEmpty(CoordinateSystem))
                    {
                        w.WriteStartElement("CoordinateSystem", Ns);
                        w.WriteAttributeString("horizontalCoordinateSystemName", CoordinateSystem);
                        w.WriteAttributeString("fileLocation", "AutoCAD Map Zone Name");
                        w.WriteEndElement();
                    }
                    w.WriteStartElement("Application", Ns);
                    w.WriteAttributeString("name", "Autodesk Civil 3D");
                    w.WriteAttributeString("desc", "InfoModel 3D plugin");
                    w.WriteAttributeString("version", AppVersion);
                    w.WriteEndElement();
                    body(w);
                    w.WriteEndElement();
                }
                return m.ToArray();
            }
        }

        public byte[] Alignment(AlignmentData a, string style)
        {
            return Document(w =>
            {
                w.WriteStartElement("Alignments", Ns);
                w.WriteStartElement("Alignment", Ns);
                Text(w, "name", a.Name);
                w.WriteAttributeString("length", N(a.ElementsLength));
                w.WriteAttributeString("staStart", N(a.StaStart));
                Text(w, "desc", a.Desc);
                Geometry(w, a.Elements, false);
                foreach (var q in a.Equations)
                {
                    w.WriteStartElement("StaEquation", Ns);
                    w.WriteAttributeString("staBack", N(q.Back));
                    w.WriteAttributeString("staAhead", N(q.Ahead));
                    w.WriteAttributeString("staInternal", N(q.Internal));
                    w.WriteAttributeString("staIncrement", q.Increasing ? "increasing" : "decreasing");
                    w.WriteEndElement();
                }
                if (a.Profiles.Count > 0)
                {
                    w.WriteStartElement("Profile", Ns);
                    Text(w, "name", a.Name);
                    foreach (var p in a.Profiles.Where(p => p.Existing))
                    {
                        w.WriteStartElement("ProfSurf", Ns);
                        Text(w, "name", p.Name);
                        Text(w, "desc", p.Surface);
                        w.WriteElementString("PntList2D", Ns, string.Join(" ", p.Pvis.Select(v => N(v.Sta) + " " + N(v.Z))));
                        w.WriteEndElement();
                    }
                    foreach (var p in a.Profiles.Where(p => !p.Existing))
                    {
                        w.WriteStartElement("ProfAlign", Ns);
                        Text(w, "name", p.Name);
                        foreach (var v in p.Pvis)
                        {
                            w.WriteStartElement(v.Curve == VCurve.None ? "PVI" : v.Curve == VCurve.Parabola ? "ParaCurve"
                                                : v.Curve == VCurve.Asymmetric ? "UnsymParaCurve" : "CircCurve", Ns);
                            if (v.Curve == VCurve.Asymmetric)
                            {
                                w.WriteAttributeString("lengthIn", N(v.Length));
                                w.WriteAttributeString("lengthOut", N(v.LengthOut));
                            }
                            else if (v.Curve != VCurve.None)
                                w.WriteAttributeString("length", N(v.Length));
                            if (v.Curve == VCurve.Circular)
                                w.WriteAttributeString("radius", N(v.Radius));
                            w.WriteString(N(v.Sta) + " " + N(v.Z));
                            w.WriteEndElement();
                        }
                        w.WriteEndElement();
                    }
                    w.WriteEndElement();
                }
                Style(w, style);
                w.WriteEndElement();
                w.WriteEndElement();
            });
        }

        void Geometry(XmlWriter w, IEnumerable<Element> elements, bool z)
        {
            w.WriteStartElement("CoordGeom", Ns);
            foreach (var e in elements)
            {
                w.WriteStartElement(e.Kind.ToString(), Ns);
                w.WriteAttributeString("length", N(e.Length));
                if (e.Kind == ElementKind.Line)
                    w.WriteAttributeString("dir", N(Degrees(Math.Atan2(e.End.Y - e.Start.Y, e.End.X - e.Start.X))));
                else
                    w.WriteAttributeString("rot", e.Clockwise ? "cw" : "ccw");
                if (e.Kind == ElementKind.Curve)
                {
                    w.WriteAttributeString("crvType", "arc");
                    w.WriteAttributeString("radius", N(e.Radius));
                    w.WriteAttributeString("delta", N(e.Sweep * 180 / Math.PI));
                }
                else if (e.Kind == ElementKind.Spiral)
                {
                    w.WriteAttributeString("radiusStart", R(e.RadiusStart));
                    w.WriteAttributeString("radiusEnd", R(e.RadiusEnd));
                    w.WriteAttributeString("spiType", e.SpiralType);
                }
                Pt(w, "Start", e.Start, z ? e.StartZ : double.NaN);
                if (e.Kind == ElementKind.Curve)
                    Pt(w, "Center", e.Center, double.NaN);
                else if (e.Kind == ElementKind.Spiral)
                    Pt(w, "PI", e.PI, double.NaN);
                Pt(w, "End", e.End, z ? e.EndZ : double.NaN);
                w.WriteEndElement();
            }
            w.WriteEndElement();
        }

        public byte[] Surface(SurfaceData s, string style)
        {
            return Document(w =>
            {
                w.WriteStartElement("Surfaces", Ns);
                w.WriteStartElement("Surface", Ns);
                Text(w, "name", s.Name);
                Text(w, "desc", s.Desc);
                w.WriteStartElement("Definition", Ns);
                w.WriteAttributeString("surfType", "TIN");
                w.WriteAttributeString("elevMin", N(s.Points.Count == 0 ? 0 : s.Points.Min(p => p[2])));
                w.WriteAttributeString("elevMax", N(s.Points.Count == 0 ? 0 : s.Points.Max(p => p[2])));
                w.WriteStartElement("Pnts", Ns);
                for (int i = 0; i < s.Points.Count; ++i)
                {
                    w.WriteStartElement("P", Ns);
                    w.WriteAttributeString("id", (i + 1).ToString(CultureInfo.InvariantCulture));
                    w.WriteString(N(s.Points[i][1]) + " " + N(s.Points[i][0]) + " " + N(s.Points[i][2]));
                    w.WriteEndElement();
                }
                w.WriteEndElement();
                w.WriteStartElement("Faces", Ns);
                foreach (var f in s.Faces)
                    w.WriteElementString("F", Ns, string.Join(" ", f.Select(i => (i + 1).ToString(CultureInfo.InvariantCulture))));
                w.WriteEndElement();
                w.WriteEndElement();
                Style(w, style);
                w.WriteEndElement();
                w.WriteEndElement();
            });
        }

        public byte[] Points(PointGroupData g, string style)
        {
            return Document(w =>
            {
                w.WriteStartElement("CgPoints", Ns);
                Text(w, "name", g.Name);
                foreach (var p in g.Points)
                {
                    w.WriteStartElement("CgPoint", Ns);
                    Text(w, "name", p.Number);
                    Text(w, "desc", p.Desc);
                    w.WriteString(N(p.Y) + " " + N(p.X) + " " + N(p.Z));
                    w.WriteEndElement();
                }
                Style(w, style);
                w.WriteEndElement();
            });
        }

        public byte[] FeatureLines(string collection, IEnumerable<FeatureLineData> lines)
        {
            return Document(w =>
            {
                w.WriteStartElement("PlanFeatures", Ns);
                Text(w, "name", collection);
                foreach (var f in lines)
                {
                    w.WriteStartElement("PlanFeature", Ns);
                    Text(w, "name", f.Name);
                    Geometry(w, f.Elements, true);
                    w.WriteEndElement();
                }
                w.WriteEndElement();
            });
        }

        public byte[] ProfileView(ProfileViewData v)
        {
            return Document(w =>
            {
                w.WriteStartElement("InfoModelProfileViews", Ns);
                Text(w, "name", v.Name);
                w.WriteStartElement("ProfileView", Ns);
                Text(w, "name", v.Name);
                Text(w, "alignment", v.AlignmentFile);
                foreach (var kv in new Dictionary<string, double> { { "x", v.X }, { "y", v.Y }, { "staStart", v.StaStart }, { "staEnd", v.StaEnd },
                                                                    { "zBase", v.ZBase }, { "zTop", v.ZTop }, { "vexag", v.Vexag } })
                    w.WriteAttributeString(kv.Key, N(kv.Value));
                w.WriteEndElement();
                w.WriteEndElement();
            });
        }

        public byte[] Network(NetworkData n)
        {
            return Document(w =>
            {
                w.WriteStartElement("PipeNetworks", Ns);
                w.WriteStartElement("PipeNetwork", Ns);
                Text(w, "name", n.Name);
                w.WriteAttributeString("pipeNetType", "storm");
                w.WriteStartElement("Structs", Ns);
                foreach (var s in n.Structs)
                {
                    w.WriteStartElement("Struct", Ns);
                    Text(w, "name", s.Name);
                    Text(w, "desc", s.Desc);
                    w.WriteAttributeString("elevRim", N(s.Rim));
                    w.WriteAttributeString("elevSump", N(s.Sump));
                    Pt(w, "Center", new P2(s.X, s.Y), double.NaN);
                    w.WriteStartElement(s.Box ? "RectStruct" : "CircStruct", Ns);
                    if (s.Box)
                    {
                        w.WriteAttributeString("length", N(s.Length * 1000));
                        w.WriteAttributeString("width", N(s.Width * 1000));
                    }
                    else
                        w.WriteAttributeString("diameter", N(s.Diameter * 1000));
                    w.WriteEndElement();
                    foreach (var p in n.Pipes.Where(p => p.Start == s.Name || p.End == s.Name))
                    {
                        w.WriteStartElement("Invert", Ns);
                        w.WriteAttributeString("elev", N(p.Start == s.Name ? p.InvertStart : p.InvertEnd));
                        w.WriteAttributeString("flowDir", p.Start == s.Name ? "out" : "in");
                        Text(w, "refPipe", p.Name);
                        w.WriteEndElement();
                    }
                    w.WriteEndElement();
                }
                w.WriteEndElement();
                w.WriteStartElement("Pipes", Ns);
                foreach (var p in n.Pipes)
                {
                    w.WriteStartElement("Pipe", Ns);
                    Text(w, "name", p.Name);
                    Text(w, "refStart", p.Start);
                    Text(w, "refEnd", p.End);
                    Text(w, "desc", p.Desc);
                    Text(w, "material", p.Material);
                    w.WriteAttributeString("length", N(p.Length));
                    w.WriteAttributeString("slope", N(p.Slope));
                    w.WriteStartElement(p.Box ? "RectPipe" : "CircPipe", Ns);
                    if (p.Box)
                    {
                        w.WriteAttributeString("width", N(p.Width * 1000));
                        w.WriteAttributeString("height", N(p.Height * 1000));
                    }
                    else
                        w.WriteAttributeString("diameter", N(p.Diameter * 1000));
                    w.WriteEndElement();
                    w.WriteEndElement();
                }
                w.WriteEndElement();
                w.WriteEndElement();
                w.WriteEndElement();
            });
        }

        void Style(XmlWriter w, string style)
        {
            if (string.IsNullOrEmpty(style))
                return;
            w.WriteStartElement("Feature", Ns);
            w.WriteAttributeString("code", "InfoModelStyle");
            w.WriteAttributeString("source", "InfoModel 3D");
            w.WriteStartElement("Property", Ns);
            w.WriteAttributeString("label", "style");
            w.WriteAttributeString("value", style);
            w.WriteEndElement();
            w.WriteEndElement();
        }

        static void Text(XmlWriter w, string name, string value)
        {
            if (!string.IsNullOrEmpty(value))
                w.WriteAttributeString(name, new string(value.Where(XmlConvert.IsXmlChar).ToArray()));
        }

        static void Pt(XmlWriter w, string tag, P2 p, double z)
        {
            w.WriteElementString(tag, Ns, N(p.Y) + " " + N(p.X) + (double.IsNaN(z) ? "" : " " + N(z)));
        }

        static double Degrees(double rad) { double d = rad * 180 / Math.PI; return d < 0 ? d + 360 : d; }
        static string R(double r) { return double.IsInfinity(r) ? "INF" : N(r); }
        // 0,0000001 m é bem mais fino do que o Civil 3D mostra, e não deixa lixo de ponto flutuante no arquivo.
        static string N(double v) { return Math.Round(v, 8).ToString("0.########", CultureInfo.InvariantCulture); }
    }
}
