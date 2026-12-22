using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Runtime.Serialization.Json;
using System.Xml;
using System.Xml.Linq;

namespace InfoModel3D.Core
{
    public struct P3
    {
        public double X, Y, Z;
        public P3(double x, double y, double z) { X = x; Y = y; Z = z; }
        public static P3 operator +(P3 a, P3 b) { return new P3(a.X + b.X, a.Y + b.Y, a.Z + b.Z); }
        public static P3 operator -(P3 a, P3 b) { return new P3(a.X - b.X, a.Y - b.Y, a.Z - b.Z); }
        public static P3 operator *(P3 a, double k) { return new P3(a.X * k, a.Y * k, a.Z * k); }
        public double Dot(P3 o) { return X * o.X + Y * o.Y + Z * o.Z; }
        public double Length { get { return Math.Sqrt(Dot(this)); } }
    }

    public sealed class Cylinder { public P3 A, B; public double Radius; }

    /// <summary>Corte por um plano vertical: fica o lado para onde Keep aponta.</summary>
    public sealed class Cut { public P3 Point, Keep; }

    /// <summary>
    /// Uma peça do bueiro, descrita para qualquer modelador de sólidos: um prisma (Section varrida por Sweep, com
    /// furos Holes no mesmo plano) ou um tubo (Outer menos Inner). Depois saem os cilindros Bores e o que passa dos Cuts.
    /// </summary>
    public sealed class CulvertPart
    {
        public bool Head;                                       // boca ou berço (layer das bocas); senão o corpo
        public List<P3> Section;
        public P3 Sweep;
        public List<List<P3>> Holes = new List<List<P3>>();
        public Cylinder Outer, Inner;
        public List<Cylinder> Bores = new List<Cylinder>();
        public List<Cut> Cuts = new List<Cut>();
    }

    /// <summary>Um dado do bueiro para as propriedades do objeto: Value é string, double ou int.</summary>
    public sealed class CulvertField
    {
        public string En, Pt;
        public object Value;
        public CulvertField(string en, string pt, object value) { En = en; Pt = pt; Value = value; }
    }

    /// <summary>O álbum do DNIT (IPR-736), o mesmo arquivo que o InfoModel 3D usa.</summary>
    static class Album
    {
        static readonly Lazy<XElement> s_root = new Lazy<XElement>(() => Read("dnit_ipr736_oac.json"));
        static readonly Lazy<XElement> s_deb = new Lazy<XElement>(() => Read("deb.json"));

        /// <summary>Dissipador DEB (desenho 1.20) para "BTTC 100" etc.; null se o álbum não tem.</summary>
        public static XElement Deb(string code) { return At(s_deb.Value, code); }

        static XElement Read(string resource)
        {
            using (var s = typeof(Album).Assembly.GetManifestResourceStream(resource))
            using (var r = JsonReaderWriterFactory.CreateJsonReader(Bytes(s), XmlDictionaryReaderQuotas.Max))
                return XElement.Load(r);
        }

        static byte[] Bytes(Stream s)
        {
            using (var m = new MemoryStream())
            {
                s.CopyTo(m);
                return m.ToArray();
            }
        }

        // Chaves que não servem de nome em XML ("200x150", "BNAR 01") vêm no atributo "item".
        public static string Key(XElement e) { var a = e.Attribute("item"); return a == null ? e.Name.LocalName : a.Value; }

        public static XElement At(XElement e, params string[] path)
        {
            foreach (var k in path)
                e = e == null ? null : e.Elements().FirstOrDefault(x => Key(x) == k);
            return e;
        }
        public static XElement At(params string[] path) { return At(s_root.Value, path); }

        public static double Num(XElement e, double otherwise = 0)
        {
            return e == null || (string)e.Attribute("type") != "number" ? otherwise : double.Parse(e.Value, CultureInfo.InvariantCulture);
        }
        public static double Cm(XElement e, string key) { return Num(At(e, key)) / 100; }
    }

    /// <summary>
    /// Bueiro do InfoModel 3D (um item "Culvert - *.xml"). A geometria repete a de src/Drainage.cpp (drainage::entities):
    /// ao mudar uma, mude a outra.
    /// </summary>
    public sealed class Culvert
    {
        public string Name, Alignment, Build, Bedding, Install, InletHead, OutletHead, Upstream;
        public bool Box, Dissipator;                            // Dissipator: DEB na saída (só tubos com boca BNAA ou BEAA)
        public int Lines, Dn, Width, Height, Soil;              // Dn, Width e Height em cm
        public double Station, Skew, LengthLeft, LengthRight, InvertLeft, InvertRight, AxisX, AxisY, AxisDirection;
        public double GradeZ = double.NaN, FlowDesign, FlowCheck, ManningN;

        public double Length { get { return LengthLeft + LengthRight; } }
        public bool LeftIsInlet { get { return Upstream != "right"; } }
        public double InletInvert { get { return LeftIsInlet ? InvertLeft : InvertRight; } }
        public double OutletInvert { get { return LeftIsInlet ? InvertRight : InvertLeft; } }
        public double Slope { get { return Math.Abs(InvertLeft - InvertRight) / Length; } }
        public double InvertAtAxis { get { return InvertLeft + (InvertRight - InvertLeft) * LengthLeft / Length; } }
        public string Code
        {
            get { return "B" + "SDT"[Lines - 1] + (Box ? "CC " + Width + "x" + Height : "TC " + Dn); }
        }

        /// <summary>O ponto de inserção: o cruzamento com o eixo, na cota do fundo. A geometria de Parts() é relativa a ele.</summary>
        public P3 Origin { get { return new P3(AxisX, AxisY, InvertAtAxis); } }

        internal static Culvert Load(XElement e)
        {
            Func<string, string, string> s = (k, d) => { var a = e.Attribute(k); return a == null ? d : a.Value; };
            Func<string, double, double> n = (k, d) =>
            {
                double v;
                return double.TryParse(s(k, ""), NumberStyles.Float, CultureInfo.InvariantCulture, out v) ? v : d;
            };
            var c = new Culvert
            {
                Box = e.Name.LocalName == "BoxCulvert", Name = s("name", ""), Alignment = s("alignment", ""),
                Lines = Math.Max(1, Math.Min(3, (int)n("lines", 1))), Dn = (int)n("dn", 100), Width = (int)n("width", 200), Height = (int)n("height", 200),
                Build = s("build", "precast"), Bedding = s("bedding", "concrete"), Install = s("install", "embankment"), Soil = (int)n("soil", 19),
                InletHead = s("inletHead", ""), OutletHead = s("outletHead", ""), Station = n("station", 0), Skew = n("skew", 0),
                LengthLeft = n("lengthLeft", 10), LengthRight = n("lengthRight", 10), InvertLeft = n("invertLeft", 0), InvertRight = n("invertRight", 0),
                AxisX = n("axisX", 0), AxisY = n("axisY", 0), AxisDirection = n("axisDirection", 0), GradeZ = n("gradeZ", double.NaN),
                FlowDesign = n("flowDesign", 0), FlowCheck = n("flowCheck", 0), ManningN = n("manningN", 0.015)
            };
            c.Dissipator = !c.Box && s("dissipator", "") == "DEB";
            c.Upstream = s("upstream", c.InvertLeft >= c.InvertRight ? "left" : "right"); // antes do campo, montante era a ponta mais alta
            if (c.Length <= 0)
                throw new InvalidDataException("Culvert without length.");
            return c;
        }

        // ---------------------------------------------------------------- medidas do álbum

        double Outer
        {
            get
            {
                double de = Album.Cm(Album.At("tubos_concreto", "DE_PA4_derivado_cm"), Dn.ToString());
                return de > 0 ? de : Dn / 100.0 * 1.25;
            }
        }
        double Wall { get { return (Outer - Dn / 100.0) / 2; } }

        XElement BoxRow(int type)
        {
            return Album.At("bueiros_celulares", "B" + "SDT"[Lines - 1] + "CC", Build == "cast" ? "in_loco" : "pre_moldado", "tabela", Width + "x" + Height,
                            Math.Max(1, Math.Min(7, type)).ToString());
        }

        /// <summary>Aterro no eixo (m; NaN sem greide), a espessura do celular e o tipo de aterro, ou a classe do tubo.</summary>
        void Check(out double fill, out int type, out double slab, out string pipeClass)
        {
            fill = double.NaN;
            type = 0;
            slab = 0;
            pipeClass = "";
            bool grade = !double.IsNaN(GradeZ);
            if (Box)
            {
                slab = Album.Cm(BoxRow(1), "e");
                for (int it = 0; grade && it < 4; ++it)
                {
                    fill = GradeZ - (InvertAtAxis + Height / 100.0 + slab);
                    type = FillType(fill);
                    double e = Album.Cm(BoxRow(type), "e"); // BoxRow leva o tipo para a faixa 1 a 7
                    if (e <= 0 || Math.Abs(e - slab) < 1e-9)
                        break;
                    slab = e;
                }
                type = grade ? Math.Max(1, Math.Min(7, type)) : 0;
                if (slab <= 0)
                    slab = 0.20;
                return;
            }
            if (!grade)
                return;
            fill = GradeZ - (InvertAtAxis + Dn / 100.0 + Wall);
            string cond = Install == "trench" ? "vala_talude_vertical" : "aterro", soil = Soil >= 21 ? "gamma<=21" : "gamma<=19";
            var pipes = Album.At("tubos_concreto");
            var row = Album.At(pipes, "tabela_classes").Elements().LastOrDefault(r => (string)Album.At(r, "assentamento") == cond
                && (string)Album.At(r, "solo") == soil && Album.Num(Album.At(r, "DN")) == Dn);
            var classes = row == null ? null : Album.At(row, Bedding == "granular" ? "berco_granular" : "berco_concreto").Elements().Select(x => x.Value).ToList();
            if (classes == null || classes.Count == 0)
                return;
            var heights = Album.At(pipes, "alturas_aterro_m").Elements().Select(x => Album.Num(x)).ToList();
            double f = fill;
            int k = f < 1.0 - 1e-9 ? 0 : heights.FindIndex(h => h >= f - 1e-9);
            if (k >= 0 && k < classes.Count)
                pipeClass = classes[k];
        }

        static int FillType(double fill)
        {
            if (fill < 0.5 - 1e-9)
                return 0;
            for (int t = 1; t <= 7; ++t)
                if (fill <= Album.Num(Album.At("bueiros_celulares", "tipos_aterro_m", t.ToString()).Elements().Last()) + 1e-9)
                    return t;
            return 8;
        }

        // A boca do álbum para este bueiro; null se não tem (ou se o álbum não traz).
        XElement HeadFor(string kind, out string family)
        {
            family = kind;
            if (string.IsNullOrEmpty(kind))
                return null;
            XElement rows;
            if (Box)
            {
                family = "BNAA_BOX"; // o álbum só tem a boca normal de alas abertas para os celulares
                rows = Album.At("bocas_celulares", "BNAA", "dados");
            }
            else
            {
                double s = Math.Abs(Skew);
                if (kind == "BEAA")
                    family = s < 7.5 ? "BNAA" : s < 22.5 ? "BEAA_15" : s < 37.5 ? "BEAA_30" : "BEAA_45";
                rows = Album.At("bocas_tubulares", family, "dados");
            }
            return rows == null ? null : rows.Elements().FirstOrDefault(r => string.Equals((string)Album.At(r, "adaptavel_em"), Code, StringComparison.OrdinalIgnoreCase));
        }

        // ---------------------------------------------------------------- dados para as propriedades

        public List<CulvertField> Fields()
        {
            double fill, slab;
            int type;
            string pipeClass, family;
            Check(out fill, out type, out slab, out pipeClass);
            var o = new List<CulvertField>();
            Action<string, string, object> add = (en, pt, v) => o.Add(new CulvertField(en, pt, v));
            Func<double, int, double> r = (v, d) => Math.Round(v, d);
            Func<string, string> head = k => { var h = HeadFor(k, out family); return h == null ? "-" : Album.Key(h); };
            add("Name", "Nome", Name);
            add("Device", "Dispositivo", Code);
            add("Alignment", "Alinhamento", Alignment);
            add("Station", "Estaca", StationText(Station));
            add("Station (m)", "Estaca (m)", r(Station, 3));
            add("Lines", "Linhas", Lines);
            // Em texto: o que não vale para o tipo de bueiro ou não foi calculado fica "-", e não zero.
            add("DN (m)", "DN (m)", Box ? "-" : Text(Dn / 100.0, 2));
            add("Section B x H (m)", "Seção B x H (m)", Box ? Text(Width / 100.0, 2) + " x " + Text(Height / 100.0, 2) : "-");
            add("Wall thickness (m)", "Espessura da parede (m)", r(Box ? slab : Wall, 3));
            add("Pipe class", "Classe do tubo", pipeClass == "" ? "-" : pipeClass);
            add("Bedding", "Berço", Box ? "-" : Bedding == "granular" ? "Granular" : "Concreto fck 20 MPa");
            add("Construction", "Construção", !Box ? "-" : Build == "cast" ? "Moldado in loco" : "Pré-moldado");
            add("Inlet headwall", "Boca de montante", head(InletHead));
            add("Outlet headwall", "Boca de jusante", head(OutletHead));
            var outlet = HeadFor(OutletHead, out family);
            var deb = Dissipator && outlet != null && family != "BNAR" ? Album.Deb(Code) : null;
            add("Energy dissipator", "Dissipador de energia", deb == null ? "-" : (string)Album.At(deb, "codigo"));
            add("Skew (deg)", "Esconsidade (graus)", r(Skew, 2));
            add("Length (m)", "Comprimento (m)", r(Length, 2));
            add("Inlet invert", "Cota de montante", r(InletInvert, 3));
            add("Outlet invert", "Cota de jusante", r(OutletInvert, 3));
            add("Slope (percent)", "Declividade (por cento)", r(Slope * 100, 2));
            add("Grade at axis", "Greide no eixo", Text(GradeZ, 3));
            add("Cover at axis (m)", "Recobrimento no eixo (m)", Text(fill, 2));
            add("Design flow (m3/s)", "Vazão de projeto (m3/s)", FlowDesign > 0 ? Text(FlowDesign, 3) : "-");
            add("Check flow (m3/s)", "Vazão de verificação (m3/s)", FlowCheck > 0 ? Text(FlowCheck, 3) : "-");
            return o;
        }

        static string Text(double v, int decimals) { return double.IsNaN(v) ? "-" : v.ToString("F" + decimals, CultureInfo.InvariantCulture); }

        /// <summary>Estaca de 20 m: 4010 vira "200 + 10.00".</summary>
        public static string StationText(double s)
        {
            double a = Math.Abs(s), e = Math.Floor(a / 20 + 1e-9), m = Math.Max(0, a - e * 20);
            if (m >= 19.995) { ++e; m = 0; }
            return (s < 0 ? "-" : "") + e.ToString("0", CultureInfo.InvariantCulture) + " + " + m.ToString("0.00", CultureInfo.InvariantCulture);
        }

        // ---------------------------------------------------------------- geometria

        // Direção em planta.
        struct Dir
        {
            public double X, Y;
            public Dir(double x, double y) { X = x; Y = y; }
            public static Dir Of(double a) { return new Dir(Math.Cos(a), Math.Sin(a)); }
            public Dir Left { get { return new Dir(-Y, X); } }
            public Dir Neg { get { return new Dir(-X, -Y); } }
            public double Cross(Dir o) { return X * o.Y - Y * o.X; }
            public double Dot(Dir o) { return X * o.X + Y * o.Y; }
            public P3 At(double k) { return new P3(X * k, Y * k, 0); }
        }

        // Referencial de uma boca: origem no fundo interno da ponta, O para fora do bueiro, N à esquerda de O.
        sealed class Frame
        {
            public P3 Origin;
            public Dir O, N;
            public P3 Vec(double o, double n, double z) { return new P3(O.X * o + N.X * n, O.Y * o + N.Y * n, z); }
            public P3 At(double o, double n, double z) { return Origin + Vec(o, n, z); }
        }

        /// <summary>As peças do bueiro em 3D (tubos ou células, berço e bocas), relativas a Origin.</summary>
        public List<CulvertPart> Parts()
        {
            var parts = new List<CulvertPart>();
            Dir u = Dir.Of(AxisDirection - Math.PI / 2 + Skew * Math.PI / 180), nv = u.Left, road = Dir.Of(AxisDirection);
            double grad = (InvertRight - InvertLeft) / Length; // dz por metro da esquerda para a direita
            P3 slope = new P3(u.X, u.Y, grad), left = slope * -LengthLeft, right = slope * LengthRight;
            var bores = new List<Cylinder>();
            if (Box)
                Cells(parts, left, right - left, nv);
            else
                Pipes(parts, bores, left, right, slope, u, nv, road);

            foreach (bool atLeft in new[] { true, false })
            {
                string family;
                var d = HeadFor(atLeft == LeftIsInlet ? InletHead : OutletHead, out family);
                if (d == null)
                    continue;
                Dir pipeOut = atLeft ? u.Neg : u, o = pipeOut;
                if (family.StartsWith("BEAA", StringComparison.Ordinal))
                    o = atLeft ? road.Left : road.Left.Neg; // esconsa: a testa fica paralela à rodovia
                var f = new Frame { Origin = atLeft ? left : right, O = o, N = o.Left };
                // Na esconsa com caimento, os tubos cruzam a testa em cotas diferentes: o piso fica no fundo mais baixo, para
                // nunca aparecer dentro de um tubo.
                foreach (var c in bores)
                {
                    P3 a = c.A - f.Origin, b = c.B - f.Origin;
                    double da = a.X * o.X + a.Y * o.Y, db = b.X * o.X + b.Y * o.Y;
                    if (Math.Abs(db - da) > 1e-9)
                        f.Origin.Z += Math.Min(0, a.Z - da / (db - da) * (b.Z - a.Z) - Dn / 200.0);
                }
                if (Box)
                    HeadBox(parts, f, d);
                else
                {
                    var end = HeadPipe(parts, f, d, bores, family == "BNAR", o.Cross(pipeOut) < -1e-9);
                    var deb = Dissipator && end != null && atLeft != LeftIsInlet ? Album.Deb(Code) : null;
                    if (deb != null)
                        foreach (var p in Album.At(deb, "pecas").Elements())
                        {
                            // Encaixado no meio do fim da soleira. As pedras (ilustrativas) não entram.
                            var on = Album.At(p, "planta").Elements().SelectMany(q => q.Elements()).Select(q => Album.Num(q) / 100).ToArray();
                            var z = Album.At(p, "z").Elements().Select(q => Album.Num(q) / 100).ToArray();
                            parts.Add(Slab(end, z[0], z[1], on));
                        }
                }
            }
            return parts;
        }

        // Celular: aduelas separadas ou células moldadas juntas, com mísulas nos cantos.
        void Cells(List<CulvertPart> parts, P3 left, P3 sweep, Dir nv)
        {
            double fill, e, w = Width / 100.0, h = Height / 100.0;
            int type;
            string none;
            Check(out fill, out type, out e, out none);
            double mis = Math.Min(Album.Cm(BoxRow(type), "misula"), Math.Min(w, h) / 4);
            bool cast = Build == "cast";
            double gap = cast ? 0 : Album.Cm(Album.At("bueiros_celulares", "premissas"), "espacamento_aduelas_cm");
            double all = cast ? Lines * w + (Lines + 1) * e : Lines * (w + 2 * e) + (Lines - 1) * gap;
            Func<double, double, P3> at = (n, z) => left + nv.At(n) + new P3(0, 0, z);
            Func<double, double, List<P3>> rect = (a, b) => new List<P3> { at(a, -e), at(b, -e), at(b, h + e), at(a, h + e) };
            Func<double, List<P3>> cell = c =>
            {
                double l = c - w / 2, r = c + w / 2;
                return Clean(new[] { at(l + mis, 0), at(r - mis, 0), at(r, mis), at(r, h - mis), at(r - mis, h), at(l + mis, h), at(l, h - mis), at(l, mis) });
            };
            var centers = Enumerable.Range(0, Lines).Select(k => cast ? -all / 2 + e + w / 2 + k * (w + e) : -all / 2 + (w + 2 * e) / 2 + k * (w + 2 * e + gap)).ToList();
            if (cast)
                parts.Add(new CulvertPart { Section = rect(-all / 2, all / 2), Sweep = sweep, Holes = centers.Select(cell).ToList() });
            else
                foreach (double c in centers)
                    parts.Add(new CulvertPart { Section = rect(c - w / 2 - e, c + w / 2 + e), Sweep = sweep, Holes = { cell(c) } });
        }

        void Pipes(List<CulvertPart> parts, List<Cylinder> bores, P3 left, P3 right, P3 slope, Dir u, Dir nv, Dir road)
        {
            double r = Dn / 200.0, ro = Outer / 2, spacing = Outer + 0.30;
            // Boca esconsa: a testa é paralela à rodovia, então os tubos e o berço terminam no plano dela, e não no corte
            // reto. As peças saem mais compridas e são aparadas.
            var cuts = new List<Cut>();
            double reachL = 0, reachR = 0;
            foreach (bool atLeft in new[] { true, false })
            {
                string family;
                if (HeadFor(atLeft == LeftIsInlet ? InletHead : OutletHead, out family) == null || !family.StartsWith("BEAA", StringComparison.Ordinal)
                    || Math.Abs(u.Cross(road)) < 1e-6 || Math.Abs(nv.Cross(road)) < 1e-9)
                    continue;
                double reach = Math.Abs(nv.Cross(road) / u.Cross(road)) * (Outer + Lines * spacing + 1) + 0.5;
                if (atLeft) reachL = reach; else reachR = reach;
                Dir inward = atLeft ? u : u.Neg, keep = road.Left.Dot(inward) > 0 ? road.Left : road.Left.Neg;
                cuts.Add(new Cut { Point = atLeft ? left : right, Keep = keep.At(1) });
            }
            P3 a = left - slope * reachL, b = right + slope * reachR;
            for (int k = 0; k < Lines; ++k)
            {
                P3 move = nv.At((k - (Lines - 1) / 2.0) * spacing) + new P3(0, 0, r), more = slope * (2 + Math.Max(reachL, reachR));
                parts.Add(new CulvertPart
                {
                    Outer = new Cylinder { A = a + move, B = b + move, Radius = ro },
                    Inner = new Cylinder { A = a + move, B = b + move, Radius = r }, Cuts = cuts
                });
                bores.Add(new Cylinder { A = left - more + move, B = right + more + move, Radius = ro }); // passa das pontas: fura as testas
            }

            // Berço (desenhos 6.1 a e b).
            double ba, bb, bw;
            string wide = Lines >= 3 ? "g" : Lines == 2 ? "f" : "d", dn = Dn.ToString();
            if (Bedding == "granular")
            {
                var t = Album.At("bercos", "granular", "aterro", dn);
                ba = Album.Cm(t, "a");
                bb = Album.Cm(t, "b");
                bw = Album.Cm(Install == "trench" ? Album.At("bercos", "granular", "vala", dn) : t, wide);
            }
            else
            {
                var t = Album.At("bercos", "concreto", "tabela", dn);
                ba = Album.Cm(t, "a");
                bb = Album.Cm(t, "b");
                bw = Album.Cm(t, wide);
            }
            if (bw <= 0) bw = 2 * ro + 0.20 + (Lines - 1) * spacing;
            if (ba <= 0) ba = 0.15;
            if (bb <= 0) bb = r;
            Func<double, double, P3> at = (n, z) => a + nv.At(n) + new P3(0, 0, z - Wall);
            parts.Add(new CulvertPart
            {
                Head = true, Section = new List<P3> { at(-bw / 2, -ba), at(bw / 2, -ba), at(bw / 2, bb), at(-bw / 2, bb) },
                Sweep = b - a, Bores = bores, Cuts = cuts
            });
        }

        // ---------------------------------------------------------------- bocas

        // Pontos repetidos (medida zero na tabela) estragam o contorno.
        static List<P3> Clean(IEnumerable<P3> pts)
        {
            var o = new List<P3>();
            foreach (var p in pts)
                if (o.Count == 0 || (p - o[o.Count - 1]).Length > 1e-6)
                    o.Add(p);
            while (o.Count > 1 && (o[0] - o[o.Count - 1]).Length <= 1e-6)
                o.RemoveAt(o.Count - 1);
            return o;
        }

        // Prisma vertical de contorno (o, n) em planta, de z0 a z1.
        static CulvertPart Slab(Frame f, double z0, double z1, params double[] on)
        {
            return new CulvertPart { Head = true, Section = Clean(Enumerable.Range(0, on.Length / 2).Select(i => f.At(on[2 * i], on[2 * i + 1], z0))), Sweep = new P3(0, 0, z1 - z0) };
        }
        static CulvertPart Block(Frame f, double o0, double o1, double n0, double n1, double z0, double z1)
        {
            return Slab(f, z0, z1, o0, n0, o1, n0, o1, n1, o0, n1);
        }

        // Ala: começa em (0, n) e vai na direção (wo, wn), de altura h até e; a espessura t vai para o lado "side".
        static CulvertPart Wing(Frame f, double n, double wo, double wn, double len, double h, double e, double t, double side)
        {
            return new CulvertPart
            {
                Head = true, Section = Clean(new[] { f.At(0, n, 0), f.At(wo * len, n + wn * len, 0), f.At(wo * len, n + wn * len, e), f.At(0, n, h) }),
                Sweep = f.Vec(-wn * side * t, wo * side * t, 0)
            };
        }

        // Faces externas dos tubos de fora no plano da testa (o = 0), em n: a ala nunca entra na abertura dos tubos
        // (na esconsa o furo na testa é mais largo).
        static void PipeEdges(Frame f, List<Cylinder> bores, out double left, out double right)
        {
            left = -1e9;
            right = 1e9;
            foreach (var c in bores)
            {
                P3 d = c.B - c.A, a = c.A - f.Origin;
                double len = Math.Sqrt(d.X * d.X + d.Y * d.Y), dO = (d.X * f.O.X + d.Y * f.O.Y) / len, dN = (d.X * f.N.X + d.Y * f.N.Y) / len;
                if (Math.Abs(dO) < 1e-6)
                    continue;
                double at = a.X * f.N.X + a.Y * f.N.Y - dN * (a.X * f.O.X + a.Y * f.O.Y) / dO, half = c.Radius / Math.Abs(dO);
                left = Math.Max(left, at + half);
                right = Math.Min(right, at - half);
            }
        }

        // Bocas dos tubos: alas retas (BNAR, 6.4) ou abertas (BNAA, 6.5, e BEAA, 6.6 a 6.8).
        // swap: a ala maior (x) vai para a direita (o tubo sai desviado para a direita da testa).
        // Devolve o referencial no meio do fim da soleira, onde encaixa o dissipador (null nas alas retas).
        static Frame HeadPipe(List<CulvertPart> parts, Frame f, XElement d, List<Cylinder> bores, bool straight, bool swap)
        {
            Func<string, double> v = key => Album.Cm(d, key);
            double a = v("a"), b = v("b"), c = v("c"), e = v("e"), t = v("f"), h = v("h"), k = v("k"), m = v("m"), n = v("n"), p = v("p"), w = v("L");
            var wall = Block(f, -b, 0, -a / 2, a / 2, 0, h); // testa
            wall.Bores = bores;
            parts.Add(wall);
            double pipeLeft, pipeRight;
            PipeEdges(f, bores, out pipeLeft, out pipeRight);
            if (straight)
            {
                double wl = Math.Max(a / 2, pipeLeft + t), wr = Math.Min(-a / 2, pipeRight - t), hw = Math.Max(w / 2, Math.Max(wl, -wr) + k);
                parts.Add(Wing(f, wl, 1, 0, c, h, e, t, -1));
                parts.Add(Wing(f, wr, 1, 0, c, h, e, t, 1));
                parts.Add(Block(f, -b, c + k, -hw, hw, -p, 0));                       // soleira
                if (m > 0 && n > 0)
                    parts.Add(Block(f, c + k - m, c + k, -hw, hw, -p - n, -p));       // dente
                return null;
            }
            // A face interna de cada ala nasce na testa a d1 / d2 da borda e chega ao fim (c) afastada x / y; a espessura
            // fica do lado de fora.
            double x = v("x"), y = v("y"), d1 = v("d1") > 0 ? v("d1") : v("d"), d2 = v("d2") > 0 ? v("d2") : d1;
            if (swap)
            {
                double s = x; x = y; y = s;
                s = d1; d1 = d2; d2 = s;
            }
            double nl0 = Math.Max(a / 2 - d1, pipeLeft), nr0 = Math.Min(d2 - a / 2, pipeRight);
            double lenL = Math.Sqrt(c * c + x * x), lenR = Math.Sqrt(c * c + y * y);
            parts.Add(Wing(f, nl0, c / lenL, x / lenL, lenL, h, e, t, 1));
            parts.Add(Wing(f, nr0, c / lenR, -y / lenR, lenR, h, e, t, -1));
            // Soleira: largura L do álbum, centrada entre as pontas externas das alas, e nunca mais estreita que elas.
            double nlOut = nl0 + x + t * c / lenL, nrOut = nr0 - y - t * c / lenR, extra = Math.Max(0, (w - (nlOut - nrOut)) / 2);
            double side = a / 2 + k, nl = Math.Max(nlOut + extra, side), nr = Math.Min(nrOut - extra, -side), end = c + k;
            var apron = new List<double> { -b, -side, -b, side };
            apron.AddRange(ApronEdge(1, nl0, x, lenL, nl, side, c, t, end, end - Math.Max(m, k)));
            var right = ApronEdge(-1, nr0, y, lenR, -nr, side, c, t, end, end - Math.Max(m, k));
            for (int i = right.Count - 2; i >= 0; i -= 2)
                apron.AddRange(new[] { right[i], right[i + 1] });
            parts.Add(Slab(f, -p, 0, apron.ToArray()));
            if (m > 0 && n > 0)
                parts.Add(Slab(f, -p - n, -p, end - m, nl, end - m, nr, end, nr, end, nl));
            return new Frame { Origin = f.At(end, (nl + nr) / 2, 0), O = f.O, N = f.N };
        }

        // Borda da soleira de um lado (sign = 1 esquerda, -1 direita), da testa ao fim: reta ou, quando a ala abre mais
        // que essa reta, rente à face externa da ala. De full em diante vai com a largura toda (onde fica o dente).
        static List<double> ApronEdge(int sign, double n0, double open, double len, double nEnd, double side, double c, double t, double end, double full)
        {
            var o = new List<double> { 0, sign * side };
            double so = c / len, sn = open / len, tipO = c - t * sn, tipN = Math.Abs(n0) + open + t * so, baseN = Math.Abs(n0) + t * so, baseO = -t * sn;
            if (tipN > side + (nEnd - side) * tipO / end - 1e-9 && open > 1e-9)
            {
                double at = Math.Max(0, Math.Min(1, (side - baseN) / (tipN - baseN))); // onde a ala cruza a largura da testa
                o.AddRange(new[] { Math.Max(0, baseO + (tipO - baseO) * at), sign * side });
                if (tipO <= full) // senão a ponta da ala fica dentro da faixa do fim
                    o.AddRange(new[] { tipO, sign * tipN });
            }
            o.AddRange(new[] { full, sign * nEnd, end, sign * nEnd });
            return o;
        }

        // Boca dos celulares (BNAA 12 a 41, desenhos 7.99 a 7.114): viga sobre a abertura, alas a 30°, laje de fundo e
        // vigas de fundação.
        static void HeadBox(List<CulvertPart> parts, Frame f, XElement d)
        {
            Func<string, double> v = key => Album.Cm(d, key);
            double a = v("a"), b = v("b"), depth = b + v("c"), dd = v("d"), e = v("e"), g = v("g"), h = v("h"), w = v("L");
            double co = Math.Cos(Math.PI / 6), sn = 0.5;
            parts.Add(Block(f, 0, b, -a / 2, a / 2, h - 0.50, h));
            parts.Add(Wing(f, a / 2, co, sn, depth / co, h, 0.05, e, 1));
            parts.Add(Wing(f, -a / 2, co, -sn, depth / co, h, 0.05, e, -1));
            // A laje acompanha a face externa das alas, para a ala nunca sair dela.
            double n0 = Math.Max(dd / 2, a / 2 + e / co), end = Math.Max(n0 + depth * sn / co, w / 2 - 0.32), half = Math.Max(w / 2, end);
            parts.Add(Slab(f, -g, 0, 0, n0, depth, end, depth, half, depth + 0.20, half, depth + 0.20, -half, depth, -half, depth, -end, 0, -n0));
            parts.Add(Block(f, 0, 0.20, -dd / 2, dd / 2, -0.80, -g));
            parts.Add(Block(f, depth, depth + 0.20, -w / 2, w / 2, -0.80, -g));
        }
    }
}
