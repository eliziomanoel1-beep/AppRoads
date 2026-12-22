using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text;
using InfoModel3D.Core;

static class CoreTests
{
    static int s_failed;
    static void Check(bool ok, string what)
    {
        Console.WriteLine((ok ? "ok    " : "FALHA ") + what);
        if (!ok) ++s_failed;
    }
    static bool Near(double a, double b, double tol = 1e-6) { return Math.Abs(a - b) <= tol; }

    static int Main(string[] args)
    {
        Generated();
        if (args.Length > 0)
            Sample(args[0], args.Length > 1 ? args[1] : Path.GetTempFileName());
        Console.WriteLine(s_failed == 0 ? "TUDO CERTO" : s_failed + " FALHA(S)");
        return s_failed == 0 ? 0 : 1;
    }

    // Dados feitos aqui: grava e lê de volta.
    static void Generated()
    {
        var w = new CivilWriter { CoordinateSystem = "SA-SIR-24S" };
        var a = new AlignmentData { Name = "Eixo <1> & \"A\"", Desc = "ação", StaStart = 100 };
        a.Elements.Add(new Element { Start = new P2(0, 0), End = new P2(100, 0), Length = 100 });
        a.Elements.Add(new Element { Kind = ElementKind.Curve, Start = new P2(100, 0), End = new P2(150, 50), Center = new P2(100, 50), Radius = 50, Length = 25 * Math.PI });
        a.Elements.Add(new Element { Kind = ElementKind.Spiral, Start = new P2(150, 50), PI = new P2(150, 70), End = new P2(151, 80), RadiusEnd = 200, Length = 30, Clockwise = true });
        a.Equations.Add(new StaEquation { Internal = 150, Back = 150, Ahead = 500, Increasing = false });
        a.Profiles.Add(new ProfileData { Name = "TN - Surface (1)", Surface = "TN", Existing = true, Pvis = { new Pvi { Sta = 100, Z = 5 }, new Pvi { Sta = 200, Z = 6 } } });
        a.Profiles.Add(new ProfileData { Name = "Greide", Pvis = {
            new Pvi { Sta = 100, Z = 5 }, new Pvi { Sta = 150, Z = 7, Curve = VCurve.Parabola, Length = 40 },
            new Pvi { Sta = 200, Z = 6, Curve = VCurve.Asymmetric, Length = 10, LengthOut = 20 },
            new Pvi { Sta = 250, Z = 8, Curve = VCurve.Circular, Length = 12, Radius = 900 }, new Pvi { Sta = 300, Z = 8 } } });
        var it = CivilItem.Load("x.xml", w.Alignment(a, "Meu estilo"));
        var b = it.Alignment();
        Check(it.Kind == CivilKind.Alignment && it.Name == a.Name && b.Desc == a.Desc && it.Style == "Meu estilo", "alinhamento: nome, descrição e estilo");
        Check(it.CoordinateSystemCode == "SA-SIR-24S" && it.LinearUnitIsMeter, "sistema de coordenadas e metros");
        Check(b.Elements.Select(e => e.Kind).SequenceEqual(a.Elements.Select(e => e.Kind)) && b.StaStart == 100, "elementos na ordem");
        Check(Near(b.Elements[1].Sweep, Math.PI / 2) && Near(b.Elements[1].Middle.X, 100 + 50 * Math.Sin(Math.PI / 4)), "curva: ângulo e meio");
        Check(double.IsInfinity(b.Elements[2].RadiusStart) && b.Elements[2].RadiusEnd == 200 && b.Elements[2].Clockwise, "espiral: raios e sentido");
        Check(b.Equations.Count == 1 && b.Equations[0].Ahead == 500 && !b.Equations[0].Increasing, "igualdade de estacas");
        var g = b.Profiles.Single(p => !p.Existing).Pvis;
        Check(g.Select(p => p.Curve).SequenceEqual(new[] { VCurve.None, VCurve.Parabola, VCurve.Asymmetric, VCurve.Circular, VCurve.None })
              && g[2].LengthOut == 20 && g[3].Radius == 900, "greide: PIVs e curvas verticais");
        Check(b.Profiles.Single(p => p.Existing).Surface == "TN", "perfil do terreno: superfície");

        var many = Enumerable.Range(0, 5001).Select(i => new Pvi { Sta = i, Z = Math.Abs(i - 2500) * 0.02 + (i % 2) * 0.001 }).ToList();
        var few = ProfileData.Simplify(many, 0.005);
        Check(few.Count >= 3 && few.Count < 10 && few.Any(q => q.Sta >= 2499 && q.Sta <= 2501), "perfil simplificado guarda o vértice (" + few.Count + " pontos)");

        var pts = CivilItem.Load("p.xml", w.Points(new PointGroupData { Name = "Levantamento", Points = { new PointData { Number = "7", Desc = "cerca", X = 1, Y = 2, Z = 3 } } }, null)).Points();
        Check(pts.Name == "Levantamento" && pts.Points[0].X == 1 && pts.Points[0].Y == 2 && pts.Points[0].Z == 3 && pts.Points[0].Desc == "cerca", "pontos");
        var v = CivilItem.Load("v.xml", w.ProfileView(new ProfileViewData { Name = "PV", AlignmentFile = "Alignment - A.xml", X = 1, Y = 2, StaEnd = 50, ZBase = 3, ZTop = 9 })).ProfileView();
        Check(v.AlignmentFile == "Alignment - A.xml" && v.ZTop == 9 && v.Vexag == 10, "vista de perfil");
        Check(Im3dPackage.FileName("Surface", "a/b:c") == "Surface - a_b_c.xml", "nome de arquivo sem caracteres proibidos");

        string dxf = "  0\r\nSECTION\r\n  2\r\nENTITIES\r\n  0\r\nLINE\r\n  8\r\nÁgua\r\n  0\r\nAECC_ALIGNMENT\r\n  1\r\nLINE\r\n  0\r\nCIRCLE\r\n  8\r\n0\r\n  0\r\nENDSEC\r\n  0\r\nEOF\r\n";
        var gone = new Dictionary<string, int>();
        string left = Encoding.UTF8.GetString(DxfTools.StripCivil(new MemoryStream(Encoding.UTF8.GetBytes(dxf)), gone));
        Check(left == dxf.Replace("  0\r\nAECC_ALIGNMENT\r\n  1\r\nLINE\r\n", "") && gone["AECC_ALIGNMENT"] == 1, "DXF sem os objetos do Civil 3D, resto igual");
        Check(DxfTools.FileOfTag("X;CV;Surface - TN.xml|TN") == "Surface - TN.xml" && DxfTools.FileOfTag("X;outro") == null, "marca do InfoModel");
    }

    // Arquivo de verdade: lê tudo, grava como o plugin grava e confere que nada mudou.
    static void Sample(string path, string output)
    {
        var p = Im3dPackage.Read(path);
        var q = new Im3dPackage();
        var w = new CivilWriter { CoordinateSystem = "SA-SIR-24S" };
        foreach (var c in p.Civil)
        {
            var it = CivilItem.Load(c.Key, c.Value);
            Console.WriteLine("----- " + it.Kind + ": " + it.Name);
            switch (it.Kind)
            {
                case CivilKind.Alignment:
                    var a = it.Alignment();
                    double gap = 0;
                    for (int i = 1; i < a.Elements.Count; ++i)
                        gap = Math.Max(gap, a.Elements[i - 1].End.To(a.Elements[i].Start));
                    Check(gap < 1e-3, "elementos encostados (maior vão " + gap.ToString("0.000000") + " m)");
                    Check(Near(a.ElementsLength, a.Length, 1e-3), "comprimento " + a.Length.ToString("0.000"));
                    foreach (var e in a.Elements.Where(e => e.Kind == ElementKind.Curve))
                        if (!Near(e.Radius * e.Sweep, e.Length, 1e-3)) Check(false, "curva com raio " + e.Radius);
                    q.AddCivil(c.Key, w.Alignment(a, it.Style));
                    var b = CivilItem.Load(c.Key, q.Civil[c.Key]).Alignment();
                    Check(a.Elements.Zip(b.Elements, (x, y) => x.Kind == y.Kind && x.Start.To(y.Start) < 1e-6 && x.End.To(y.End) < 1e-6 && Near(x.Length, y.Length)
                          && x.Clockwise == y.Clockwise && Near(x.Radius, y.Radius)).All(x => x) && a.Elements.Count == b.Elements.Count, a.Elements.Count + " elementos iguais depois de gravar");
                    foreach (var pr in a.Profiles)
                        Check(b.Profiles.Any(y => y.Name == pr.Name && y.Existing == pr.Existing && y.Pvis.Count == pr.Pvis.Count
                              && y.Pvis.Zip(pr.Pvis, (m, n) => Near(m.Sta, n.Sta) && Near(m.Z, n.Z) && Near(m.Length, n.Length) && m.Curve == n.Curve).All(x => x)),
                              "perfil " + pr.Name + ", " + pr.Pvis.Count + " pontos");
                    break;
                case CivilKind.Surface:
                    var s = it.Surface();
                    int np, nf;
                    it.SurfaceCounts(out np, out nf);
                    Check(np == s.Points.Count && nf == s.Faces.Count, np + " pontos e " + nf + " triângulos");
                    q.AddCivil(c.Key, w.Surface(s, it.Style));
                    var t = CivilItem.Load(c.Key, q.Civil[c.Key]).Surface();
                    Check(s.Points.Zip(t.Points, (x, y) => Near(x[0], y[0]) && Near(x[1], y[1]) && Near(x[2], y[2])).All(x => x)
                          && s.Faces.Zip(t.Faces, (x, y) => x.SequenceEqual(y)).All(x => x) && t.Faces.Count == nf, "superfície igual depois de gravar");
                    break;
                case CivilKind.FeatureLines:
                    var f = it.FeatureLines();
                    Check(f.Count > 0 && f.All(x => x.Elements.All(e => !double.IsNaN(e.StartZ))), f.Count + " feature line(s) com cota");
                    q.AddCivil(c.Key, w.FeatureLines(it.Name, f));
                    break;
                case CivilKind.ProfileView:
                    var v = it.ProfileView();
                    Check(p.Civil.ContainsKey(v.AlignmentFile) && v.ZTop > v.ZBase, "vista ligada ao alinhamento");
                    q.AddCivil(c.Key, w.ProfileView(v));
                    break;
                default:
                    q.AddCivil(c.Key, c.Value);
                    break;
            }
        }
        var gone = new Dictionary<string, int>();
        q.Drawing = DxfTools.StripCivil(new MemoryStream(p.Drawing), gone);
        Check(gone.Count == 0 && q.Drawing.Length > p.Drawing.Length / 2, "DXF passa inteiro");
        q.Write(output);
        q.Write(output); // por cima de um que já existe
        var r = Im3dPackage.Read(output);
        Check(r.Civil.Count == p.Civil.Count && r.Drawing.SequenceEqual(q.Drawing), "arquivo gravado abre de novo");
    }
}
