// Núcleo de sólidos 3D com o Open CASCADE. Veja Solid3D.h.
#include "Solid3D.h"

#include "Modify.h"

#include <BRepAdaptor_Curve.hxx>
#include <BRepAlgoAPI_Common.hxx>
#include <BRepAlgoAPI_Cut.hxx>
#include <BRepAlgoAPI_Fuse.hxx>
#include <BRepBuilderAPI_MakeEdge.hxx>
#include <BRepAdaptor_Surface.hxx>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepBuilderAPI_MakePolygon.hxx>
#include <BRepBuilderAPI_MakeVertex.hxx>
#include <BRepBuilderAPI_MakeWire.hxx>
#include <BRepBuilderAPI_Transform.hxx>
#include <BRepBuilderAPI_GTransform.hxx>
#include <BRepClass_FaceClassifier.hxx>
#include <BRepFilletAPI_MakeChamfer.hxx>
#include <BRepFilletAPI_MakeFillet.hxx>
#include <BRepGProp.hxx>
#include <BRepMesh_IncrementalMesh.hxx>
#include <BRepOffsetAPI_DraftAngle.hxx>
#include <BRepOffsetAPI_MakePipe.hxx>
#include <BRepOffsetAPI_MakeThickSolid.hxx>
#include <BRepOffsetAPI_ThruSections.hxx>
#include <BRepPrimAPI_MakeBox.hxx>
#include <BRepPrimAPI_MakeCone.hxx>
#include <BRepPrimAPI_MakeCylinder.hxx>
#include <BRepPrimAPI_MakeHalfSpace.hxx>
#include <BRepPrimAPI_MakePrism.hxx>
#include <BRepPrimAPI_MakeRevol.hxx>
#include <BRepPrimAPI_MakeSphere.hxx>
#include <BRepPrimAPI_MakeTorus.hxx>
#include <BRepPrimAPI_MakeWedge.hxx>
#include <BRepTools.hxx>
#include <BRep_Builder.hxx>
#include <BRep_Tool.hxx>
#include <GCPnts_TangentialDeflection.hxx>
#include <GC_MakeArcOfCircle.hxx>
#include <GProp_GProps.hxx>
#include <Geom2d_Line.hxx>
#include <Geom_Surface.hxx>
#include <Poly_Triangulation.hxx>
#include <Precision.hxx>
#include <Standard_Failure.hxx>
#include <TopExp.hxx>
#include <TopExp_Explorer.hxx>
#include <TopTools_IndexedMapOfShape.hxx>
#include <TopTools_ListOfShape.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Compound.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Solid.hxx>
#include <TopoDS_Wire.hxx>
#include <gp_Ax2.hxx>
#include <gp_Circ.hxx>
#include <gp_Pln.hxx>

#include <algorithm>
#include <cmath>
#include <map>
#include <sstream>

namespace solid3d {

namespace {

constexpr double kPiS = 3.14159265358979323846;

gp_Pnt P(const V3& v) { return gp_Pnt(v.x, v.y, v.z); }
V3 V(const gp_Pnt& p) { return V3{p.X(), p.Y(), p.Z()}; }

QByteArray toBrep(const TopoDS_Shape& s)
{
    std::ostringstream os;
    BRepTools::Write(s, os);
    return QByteArray::fromStdString(os.str());
}

TopoDS_Shape fromBrep(const QByteArray& data)
{
    TopoDS_Shape s;
    if (data.isEmpty())
        return s;
    std::istringstream is(data.toStdString());
    BRep_Builder b;
    try {
        BRepTools::Read(s, is, b);
    } catch (const Standard_Failure&) {
        return TopoDS_Shape();
    }
    return s;
}

// Transformação feita depois (2D do desenho + escala uniforme em Z).
TopoDS_Shape transformed(const TopoDS_Shape& s, const Affine& m, double dz)
{
    if (m.isIdentity() && dz == 0.0)
        return s;
    const double k = std::sqrt(std::abs(m.determinant()));
    if (k <= 0.0)
        return s;
    gp_Trsf t;
    // Similaridade: Q (ortonormal, com espelho se det < 0) vezes k.
    const bool reflect = m.determinant() < 0.0;
    if (!reflect) {
        t.SetValues(m.a, m.c, 0.0, m.tx, m.b, m.d, 0.0, m.ty, 0.0, 0.0, k, dz);
    } else {
        // Espelho em Y (det -1) depois de uma rotação/escala sem espelho.
        gp_Trsf mir;
        mir.SetMirror(gp_Ax2(gp_Pnt(0, 0, 0), gp_Dir(0, 1, 0)));
        // m = R * S_y  ->  R = m * S_y
        t.SetValues(m.a, -m.c, 0.0, m.tx, m.b, -m.d, 0.0, m.ty, 0.0, 0.0, k, dz);
        t.Multiply(mir);
    }
    try {
        BRepBuilderAPI_Transform tr(s, t, true);
        return tr.Shape();
    } catch (const Standard_Failure&) {
        return s;
    }
}

TopoDS_Shape shapeOf(const ModelerEntity& e) { return transformed(fromBrep(e.brep), e.moved, e.dz); }

// Tamanho do objeto (para a qualidade das curvas).
double extent(const TopoDS_Shape& s)
{
    TopTools_IndexedMapOfShape vs;
    TopExp::MapShapes(s, TopAbs_VERTEX, vs);
    double lo[3] = {1e300, 1e300, 1e300}, hi[3] = {-1e300, -1e300, -1e300};
    for (int i = 1; i <= vs.Extent(); ++i) {
        const gp_Pnt p = BRep_Tool::Pnt(TopoDS::Vertex(vs(i)));
        const double c[3] = {p.X(), p.Y(), p.Z()};
        for (int k = 0; k < 3; ++k) {
            lo[k] = std::min(lo[k], c[k]);
            hi[k] = std::max(hi[k], c[k]);
        }
    }
    double d = 0.0;
    for (int k = 0; k < 3; ++k)
        if (hi[k] >= lo[k])
            d = std::max(d, hi[k] - lo[k]);
    return d > 0.0 ? d : 1.0;
}

// Arestas (curvas discretizadas), isolinhas das faces curvas (ISOLINES = 4) e triângulos.
void fillDisplay(ModelerEntity& e, const TopoDS_Shape& s)
{
    e.verts.clear();
    e.edges.clear();
    e.fverts.clear();
    e.tris.clear();
    const double size = std::max(extent(s), 1e-6);
    std::map<std::tuple<long long, long long, long long>, int> index;
    const double q = size * 1e-9;
    auto vid = [&](const gp_Pnt& p) {
        const auto key = std::make_tuple((long long)std::llround(p.X() / q), (long long)std::llround(p.Y() / q), (long long)std::llround(p.Z() / q));
        const auto it = index.find(key);
        if (it != index.end())
            return it->second;
        const int id = int(e.verts.size());
        e.verts.push_back(V(p));
        index.emplace(key, id);
        return id;
    };
    auto addPolyline = [&](const std::vector<gp_Pnt>& pts) {
        for (size_t i = 1; i < pts.size(); ++i) {
            const int a = vid(pts[i - 1]), b = vid(pts[i]);
            if (a != b)
                e.edges.push_back({a, b});
        }
    };
    TopTools_IndexedMapOfShape edgeMap;
    TopExp::MapShapes(s, TopAbs_EDGE, edgeMap);
    for (int i = 1; i <= edgeMap.Extent(); ++i) {
        const TopoDS_Edge& edge = TopoDS::Edge(edgeMap(i));
        if (BRep_Tool::Degenerated(edge))
            continue;
        try {
            BRepAdaptor_Curve c(edge);
            GCPnts_TangentialDeflection d(c, 0.1, size * 0.002, 2);
            std::vector<gp_Pnt> pts;
            for (int k = 1; k <= d.NbPoints(); ++k)
                pts.push_back(d.Value(k));
            addPolyline(pts);
        } catch (const Standard_Failure&) {
        }
    }
    // Isolinhas: 4 em U e 4 em V nas faces que não são planas, cortadas pela borda da face.
    for (TopExp_Explorer ex(s, TopAbs_FACE); ex.More(); ex.Next()) {
        const TopoDS_Face& f = TopoDS::Face(ex.Current());
        BRepAdaptor_Surface surf(f, false);
        if (surf.GetType() == GeomAbs_Plane)
            continue;
        double u0, u1, v0, v1;
        BRepTools::UVBounds(f, u0, u1, v0, v1);
        BRepClass_FaceClassifier cls;
        const int n = 48;
        for (int dir = 0; dir < 2; ++dir) {
            for (int k = 1; k <= 4; ++k) {
                const double t = dir == 0 ? u0 + (u1 - u0) * k / 5.0 : v0 + (v1 - v0) * k / 5.0;
                // Superfície fechada (cilindro, esfera): uma das linhas cai na emenda; tudo bem.
                std::vector<gp_Pnt> run;
                for (int j = 0; j <= n; ++j) {
                    const double w = dir == 0 ? v0 + (v1 - v0) * j / n : u0 + (u1 - u0) * j / n;
                    const gp_Pnt2d uv = dir == 0 ? gp_Pnt2d(t, w) : gp_Pnt2d(w, t);
                    cls.Perform(f, uv, Precision::Confusion());
                    if (cls.State() == TopAbs_OUT) {
                        addPolyline(run);
                        run.clear();
                        continue;
                    }
                    run.push_back(surf.Value(uv.X(), uv.Y()));
                }
                addPolyline(run);
            }
        }
    }
    // Triângulos (para gravar como MESH e para os estilos sombreados).
    try {
        BRepMesh_IncrementalMesh mesh(s, size * 0.003, false, 0.35, true);
    } catch (const Standard_Failure&) {
    }
    for (TopExp_Explorer ex(s, TopAbs_FACE); ex.More(); ex.Next()) {
        const TopoDS_Face& f = TopoDS::Face(ex.Current());
        TopLoc_Location loc;
        const Handle(Poly_Triangulation) tri = BRep_Tool::Triangulation(f, loc);
        if (tri.IsNull())
            continue;
        const gp_Trsf tr = loc.Transformation();
        const int base = int(e.fverts.size());
        for (int k = 1; k <= tri->NbNodes(); ++k)
            e.fverts.push_back(V(tri->Node(k).Transformed(tr)));
        const bool reversed = f.Orientation() == TopAbs_REVERSED;
        for (int k = 1; k <= tri->NbTriangles(); ++k) {
            int a, b, c;
            tri->Triangle(k).Get(a, b, c);
            if (reversed)
                std::swap(b, c);
            e.tris.push_back({base + a - 1, base + b - 1, base + c - 1});
        }
    }
}

std::shared_ptr<ModelerEntity> make(const TopoDS_Shape& s, const QString& type = QStringLiteral("3DSOLID"))
{
    if (s.IsNull())
        return nullptr;
    auto e = std::make_shared<ModelerEntity>();
    e->dxfType = type;
    e->brep = toBrep(s);
    fillDisplay(*e, s);
    if (e->verts.empty())
        return nullptr;
    return e;
}

template <typename F>
std::shared_ptr<ModelerEntity> guarded(F f)
{
    try {
        return f();
    } catch (const Standard_Failure&) {
        return nullptr;
    } catch (...) {
        return nullptr;
    }
}

TopoDS_Wire wireOf(const Profile& p)
{
    if (p.circle) {
        gp_Circ c(gp_Ax2(gp_Pnt(p.points[0].x, p.points[0].y, p.z), gp_Dir(0, 0, 1)), p.radius);
        return BRepBuilderAPI_MakeWire(BRepBuilderAPI_MakeEdge(c).Edge()).Wire();
    }
    BRepBuilderAPI_MakeWire w;
    const size_t n = p.points.size();
    for (size_t i = 0; i < n; ++i) {
        const WorldPoint a = p.points[i], b = p.points[(i + 1) % n];
        if (std::hypot(b.x - a.x, b.y - a.y) < 1e-9)
            continue;
        const double bulge = i < p.bulges.size() ? p.bulges[i] : 0.0;
        const gp_Pnt pa(a.x, a.y, p.z), pb(b.x, b.y, p.z);
        if (std::abs(bulge) < 1e-9) {
            w.Add(BRepBuilderAPI_MakeEdge(pa, pb).Edge());
        } else {
            const double L = std::hypot(b.x - a.x, b.y - a.y);
            const WorldPoint m{(a.x + b.x) / 2, (a.y + b.y) / 2}, left{-(b.y - a.y) / L, (b.x - a.x) / L};
            const double s = bulge * L / 2.0;
            const gp_Pnt pm(m.x - left.x * s, m.y - left.y * s, p.z);
            w.Add(BRepBuilderAPI_MakeEdge(GC_MakeArcOfCircle(pa, pm, pb).Value()).Edge());
        }
    }
    return w.Wire();
}

TopoDS_Face faceOf(const Profile& p) { return BRepBuilderAPI_MakeFace(wireOf(p), true).Face(); }

TopoDS_Shape fuseAll(const std::vector<const ModelerEntity*>& list)
{
    TopoDS_Shape acc;
    for (const ModelerEntity* e : list) {
        const TopoDS_Shape s = shapeOf(*e);
        if (s.IsNull())
            continue;
        if (acc.IsNull()) {
            acc = s;
            continue;
        }
        BRepAlgoAPI_Fuse f(acc, s);
        if (!f.IsDone())
            throw Standard_Failure("fuse");
        f.SimplifyResult();
        acc = f.Shape();
    }
    return acc;
}

// Arestas perto dos pontos (na planta: distância em XY ao ponto mais perto da aresta).
std::vector<TopoDS_Edge> edgesNear(const TopoDS_Shape& s, const std::vector<V3>& pts, double tol)
{
    std::vector<TopoDS_Edge> out;
    TopTools_IndexedMapOfShape edgeMap;
    TopExp::MapShapes(s, TopAbs_EDGE, edgeMap);
    for (const V3& q : pts) {
        double best = tol;
        int bestIndex = 0;
        for (int i = 1; i <= edgeMap.Extent(); ++i) {
            const TopoDS_Edge& edge = TopoDS::Edge(edgeMap(i));
            if (BRep_Tool::Degenerated(edge))
                continue;
            BRepAdaptor_Curve c(edge);
            for (int k = 0; k <= 40; ++k) {
                const gp_Pnt p = c.Value(c.FirstParameter() + (c.LastParameter() - c.FirstParameter()) * k / 40.0);
                const double d = std::hypot(p.X() - q.x, p.Y() - q.y);
                if (d < best) {
                    best = d;
                    bestIndex = i;
                }
            }
        }
        if (bestIndex)
            out.push_back(TopoDS::Edge(edgeMap(bestIndex)));
    }
    return out;
}

} // namespace

bool available() { return true; }

std::shared_ptr<ModelerEntity> box(const V3& c, double dx, double dy, double dz)
{
    return guarded([&] {
        const gp_Pnt a(std::min(c.x, c.x + dx), std::min(c.y, c.y + dy), std::min(c.z, c.z + dz));
        return make(BRepPrimAPI_MakeBox(a, std::abs(dx), std::abs(dy), std::abs(dz)).Shape());
    });
}

std::shared_ptr<ModelerEntity> wedge(const V3& c, double dx, double dy, double dz)
{
    return guarded([&] {
        // Cunha do AutoCAD: a face inclinada desce do lado do primeiro canto ao longo de X.
        const gp_Pnt a(std::min(c.x, c.x + dx), std::min(c.y, c.y + dy), std::min(c.z, c.z + dz));
        BRepPrimAPI_MakeWedge w(gp_Ax2(a, gp_Dir(0, 0, 1), gp_Dir(1, 0, 0)), std::abs(dx), std::abs(dz), std::abs(dy), 0.0);
        // Eixos do MakeWedge: X, Y (altura), Z (profundidade). Gira para Z ser a altura.
        TopoDS_Shape s = w.Shape();
        gp_Trsf r;
        r.SetRotation(gp_Ax1(a, gp_Dir(1, 0, 0)), kPiS / 2.0);
        s = BRepBuilderAPI_Transform(s, r, true).Shape();
        gp_Trsf t;
        t.SetTranslation(gp_Vec(0, std::abs(dy), 0));
        s = BRepBuilderAPI_Transform(s, t, true).Shape();
        return make(s);
    });
}

std::shared_ptr<ModelerEntity> cylinder(const V3& b, double r, double h)
{
    return guarded([&] {
        const gp_Pnt base(b.x, b.y, h < 0 ? b.z + h : b.z);
        return make(BRepPrimAPI_MakeCylinder(gp_Ax2(base, gp_Dir(0, 0, 1)), std::abs(r), std::abs(h)).Shape());
    });
}

std::shared_ptr<ModelerEntity> cone(const V3& b, double r, double top, double h)
{
    return guarded([&] {
        if (h >= 0)
            return make(BRepPrimAPI_MakeCone(gp_Ax2(P(b), gp_Dir(0, 0, 1)), std::abs(r), std::abs(top), h).Shape());
        return make(BRepPrimAPI_MakeCone(gp_Ax2(P(b), gp_Dir(0, 0, -1)), std::abs(r), std::abs(top), -h).Shape());
    });
}

std::shared_ptr<ModelerEntity> sphere(const V3& c, double r)
{
    return guarded([&] { return make(BRepPrimAPI_MakeSphere(P(c), std::abs(r)).Shape()); });
}

std::shared_ptr<ModelerEntity> torus(const V3& c, double R, double r)
{
    return guarded([&] { return make(BRepPrimAPI_MakeTorus(gp_Ax2(P(c), gp_Dir(0, 0, 1)), std::abs(R), std::abs(r)).Shape()); });
}

std::shared_ptr<ModelerEntity> pyramid(const V3& b, int sides, double radius, double a0, double top, double h)
{
    return guarded([&]() -> std::shared_ptr<ModelerEntity> {
        sides = std::clamp(sides, 3, 32);
        auto polygon = [&](double r, double z) {
            BRepBuilderAPI_MakePolygon poly;
            for (int k = 0; k < sides; ++k) {
                const double a = a0 + 2.0 * kPiS * k / sides;
                poly.Add(gp_Pnt(b.x + r * std::cos(a), b.y + r * std::sin(a), z));
            }
            poly.Close();
            return poly.Wire();
        };
        BRepOffsetAPI_ThruSections loft(true, true);
        loft.AddWire(polygon(radius, b.z));
        if (top > 1e-9)
            loft.AddWire(polygon(top, b.z + h));
        else
            loft.AddVertex(BRepBuilderAPI_MakeVertex(gp_Pnt(b.x, b.y, b.z + h)).Vertex());
        loft.Build();
        return make(loft.Shape());
    });
}

bool profileOf(const Entity& e, Profile& out)
{
    out = Profile{};
    out.z = e.elevation;
    if (e.type() == EntityType::Circle) {
        const auto& c = static_cast<const CircleEntity&>(e);
        out.circle = true;
        out.points = {c.center};
        out.radius = c.radius;
        return c.radius > 0.0;
    }
    std::shared_ptr<PolylineEntity> pl;
    if (e.type() == EntityType::Polyline)
        pl = std::static_pointer_cast<PolylineEntity>(e.clone());
    else
        pl = modify::curveToPolyline(e);
    if (!pl || !pl->closed || pl->points.size() < 2 || !pl->zs.empty())
        return false;
    out.points = pl->points;
    for (size_t i = 0; i < pl->points.size(); ++i)
        out.bulges.push_back(pl->bulge(i));
    if (e.type() != EntityType::Polyline)
        out.z = e.elevation;
    return true;
}

std::shared_ptr<ModelerEntity> extrude(const Profile& p, double h, double taper)
{
    return guarded([&]() -> std::shared_ptr<ModelerEntity> {
        const TopoDS_Face f = faceOf(p);
        TopoDS_Shape s = BRepPrimAPI_MakePrism(f, gp_Vec(0, 0, h)).Shape();
        if (std::abs(taper) > 1e-9) {
            // Inclina as faces laterais (como o Taper angle do EXTRUDE): o topo fica menor.
            BRepOffsetAPI_DraftAngle draft(s);
            const gp_Dir dir(0, 0, h >= 0 ? 1 : -1);
            const gp_Pln neutral(gp_Pnt(0, 0, p.z), dir);
            for (TopExp_Explorer ex(s, TopAbs_FACE); ex.More(); ex.Next()) {
                const TopoDS_Face& face = TopoDS::Face(ex.Current());
                BRepAdaptor_Surface su(face, false);
                if (su.GetType() == GeomAbs_Plane && std::abs(su.Plane().Axis().Direction().Z()) > 0.999)
                    continue; // base e topo
                draft.Add(face, dir, taper * kPiS / 180.0, neutral);
                if (!draft.AddDone())
                    return nullptr;
            }
            draft.Build();
            if (!draft.IsDone())
                return nullptr;
            s = draft.Shape();
        }
        return make(s);
    });
}

namespace {

TopoDS_Wire pathWire(const Entity& path)
{
    BRepBuilderAPI_MakeWire w;
    if (path.type() == EntityType::Line) {
        const auto& l = static_cast<const LineEntity&>(path);
        w.Add(BRepBuilderAPI_MakeEdge(gp_Pnt(l.start.x, l.start.y, l.elevation), gp_Pnt(l.end.x, l.end.y, l.endZ)).Edge());
        return w.Wire();
    }
    if (path.type() == EntityType::Arc) {
        const auto& a = static_cast<const ArcEntity&>(path);
        auto at = [&](double t) {
            const double ang = a.startAngle + a.sweep * t;
            return gp_Pnt(a.center.x + a.radius * std::cos(ang), a.center.y + a.radius * std::sin(ang), a.elevation);
        };
        w.Add(BRepBuilderAPI_MakeEdge(GC_MakeArcOfCircle(at(0), at(0.5), at(1)).Value()).Edge());
        return w.Wire();
    }
    std::shared_ptr<PolylineEntity> pl;
    if (path.type() == EntityType::Polyline)
        pl = std::static_pointer_cast<PolylineEntity>(path.clone());
    else
        pl = modify::curveToPolyline(path);
    if (!pl || pl->points.size() < 2)
        throw Standard_Failure("path");
    const size_t segs = pl->segmentCount();
    auto z = [&](size_t i) { return pl->zs.empty() ? pl->elevation : pl->zs[i % pl->zs.size()]; };
    for (size_t i = 0; i < segs; ++i) {
        const size_t j = (i + 1) % pl->points.size();
        const gp_Pnt a(pl->points[i].x, pl->points[i].y, z(i)), b(pl->points[j].x, pl->points[j].y, z(j));
        if (a.Distance(b) < 1e-9)
            continue;
        const double bulge = pl->bulge(i);
        if (std::abs(bulge) < 1e-9 || !pl->zs.empty()) {
            w.Add(BRepBuilderAPI_MakeEdge(a, b).Edge());
        } else {
            const double L = std::hypot(b.X() - a.X(), b.Y() - a.Y());
            const double lx = -(b.Y() - a.Y()) / L, ly = (b.X() - a.X()) / L, s = bulge * L / 2.0;
            const gp_Pnt m((a.X() + b.X()) / 2 - lx * s, (a.Y() + b.Y()) / 2 - ly * s, a.Z());
            w.Add(BRepBuilderAPI_MakeEdge(GC_MakeArcOfCircle(a, m, b).Value()).Edge());
        }
    }
    return w.Wire();
}

} // namespace

std::shared_ptr<ModelerEntity> sweep(const Profile& p, const Entity& path)
{
    return guarded([&]() -> std::shared_ptr<ModelerEntity> {
        const TopoDS_Wire spine = pathWire(path);
        BRepOffsetAPI_MakePipe pipe(spine, faceOf(p));
        pipe.Build();
        if (!pipe.IsDone())
            return nullptr;
        return make(pipe.Shape());
    });
}

std::shared_ptr<ModelerEntity> revolve(const Profile& p, const V3& a, const V3& b, double angleDeg)
{
    return guarded([&]() -> std::shared_ptr<ModelerEntity> {
        const gp_Vec d(P(a), P(b));
        if (d.Magnitude() < 1e-12)
            return nullptr;
        const double ang = std::clamp(std::abs(angleDeg), 0.001, 360.0) * kPiS / 180.0 * (angleDeg < 0 ? -1 : 1);
        if (std::abs(std::abs(angleDeg) - 360.0) < 1e-9)
            return make(BRepPrimAPI_MakeRevol(faceOf(p), gp_Ax1(P(a), gp_Dir(d))).Shape());
        return make(BRepPrimAPI_MakeRevol(faceOf(p), gp_Ax1(P(a), gp_Dir(d)), ang).Shape());
    });
}

std::shared_ptr<ModelerEntity> loft(const std::vector<Profile>& sections)
{
    return guarded([&]() -> std::shared_ptr<ModelerEntity> {
        if (sections.size() < 2)
            return nullptr;
        BRepOffsetAPI_ThruSections t(true, false);
        for (const Profile& p : sections)
            t.AddWire(wireOf(p));
        t.Build();
        if (!t.IsDone())
            return nullptr;
        return make(t.Shape());
    });
}

std::shared_ptr<ModelerEntity> boolean(int op, const std::vector<const ModelerEntity*>& a, const std::vector<const ModelerEntity*>& b,
                                       QString* error)
{
    try {
        TopoDS_Shape sa = fuseAll(a);
        if (sa.IsNull())
            return nullptr;
        if (op == 0) {
            std::vector<const ModelerEntity*> all = a;
            all.insert(all.end(), b.begin(), b.end());
            return make(fuseAll(all));
        }
        const TopoDS_Shape sb = fuseAll(b);
        if (sb.IsNull())
            return make(sa);
        if (op == 1) {
            BRepAlgoAPI_Cut c(sa, sb);
            if (!c.IsDone())
                return nullptr;
            c.SimplifyResult();
            return make(c.Shape());
        }
        BRepAlgoAPI_Common c(sa, sb);
        if (!c.IsDone())
            return nullptr;
        c.SimplifyResult();
        const TopoDS_Shape r = c.Shape();
        TopExp_Explorer any(r, TopAbs_FACE);
        if (!any.More()) {
            if (error)
                *error = QStringLiteral("empty");
            return nullptr;
        }
        return make(r);
    } catch (const Standard_Failure& f) {
        if (error)
            *error = QString::fromLatin1(f.what());
        return nullptr;
    }
}

std::vector<std::shared_ptr<ModelerEntity>> slice(const ModelerEntity& e, const V3& pt, const V3& n, int keep)
{
    std::vector<std::shared_ptr<ModelerEntity>> out;
    try {
        const TopoDS_Shape s = shapeOf(e);
        const gp_Dir dir(n.x, n.y, n.z);
        const gp_Pln pln(P(pt), dir);
        const TopoDS_Face face = BRepBuilderAPI_MakeFace(pln).Face();
        for (int side = 1; side <= 2; ++side) {
            if (keep != 0 && keep != side)
                continue;
            const gp_Pnt ref = P(pt).Translated(gp_Vec(dir) * (side == 1 ? -1.0 : 1.0));
            // Meio-espaço do lado oposto: tirar ele deixa o lado pedido.
            const TopoDS_Solid half = BRepPrimAPI_MakeHalfSpace(face, ref).Solid();
            BRepAlgoAPI_Cut c(s, half);
            if (!c.IsDone())
                continue;
            c.SimplifyResult();
            const TopoDS_Shape r = c.Shape();
            for (TopExp_Explorer ex(r, TopAbs_SOLID); ex.More(); ex.Next())
                if (auto m = make(ex.Current()))
                    out.push_back(m);
        }
    } catch (const Standard_Failure&) {
    }
    return out;
}

std::shared_ptr<ModelerEntity> filletEdges(const ModelerEntity& e, double r, const std::vector<V3>& near, bool chamfer)
{
    return guarded([&]() -> std::shared_ptr<ModelerEntity> {
        const TopoDS_Shape s = shapeOf(e);
        std::vector<TopoDS_Edge> list;
        if (near.empty()) {
            for (TopExp_Explorer ex(s, TopAbs_EDGE); ex.More(); ex.Next())
                list.push_back(TopoDS::Edge(ex.Current()));
        } else {
            list = edgesNear(s, near, extent(s) * 0.05);
        }
        if (list.empty())
            return nullptr;
        if (chamfer) {
            BRepFilletAPI_MakeChamfer c(s);
            for (const TopoDS_Edge& edge : list)
                c.Add(r, edge);
            c.Build();
            return c.IsDone() ? make(c.Shape()) : nullptr;
        }
        BRepFilletAPI_MakeFillet f(s);
        for (const TopoDS_Edge& edge : list)
            f.Add(r, edge);
        f.Build();
        return f.IsDone() ? make(f.Shape()) : nullptr;
    });
}

std::shared_ptr<ModelerEntity> shell(const ModelerEntity& e, double t, const std::vector<V3>& removeNear)
{
    return guarded([&]() -> std::shared_ptr<ModelerEntity> {
        const TopoDS_Shape s = shapeOf(e);
        TopTools_ListOfShape faces;
        for (const V3& q : removeNear) {
            // Face cujo centro (na planta) fica mais perto do ponto, preferindo a de cima.
            double best = 1e300;
            TopoDS_Face pick;
            for (TopExp_Explorer ex(s, TopAbs_FACE); ex.More(); ex.Next()) {
                const TopoDS_Face& f = TopoDS::Face(ex.Current());
                GProp_GProps g;
                BRepGProp::SurfaceProperties(f, g);
                const gp_Pnt c = g.CentreOfMass();
                const double d = std::hypot(c.X() - q.x, c.Y() - q.y) - c.Z() * 1e-6;
                if (d < best) {
                    best = d;
                    pick = f;
                }
            }
            if (!pick.IsNull())
                faces.Append(pick);
        }
        BRepOffsetAPI_MakeThickSolid thick;
        thick.MakeThickSolidByJoin(s, faces, -std::abs(t), 1e-6);
        thick.Build();
        return thick.IsDone() ? make(thick.Shape()) : nullptr;
    });
}

std::shared_ptr<ModelerEntity> interference(const ModelerEntity& a, const ModelerEntity& b)
{
    QString err;
    return boolean(2, {&a}, {&b}, &err);
}

std::vector<std::shared_ptr<Entity>> edgesAsCurves(const ModelerEntity& e)
{
    std::vector<std::shared_ptr<Entity>> out;
    try {
        const TopoDS_Shape s = shapeOf(e);
        const double size = extent(s);
        TopTools_IndexedMapOfShape edgeMap;
        TopExp::MapShapes(s, TopAbs_EDGE, edgeMap);
        for (int i = 1; i <= edgeMap.Extent(); ++i) {
            const TopoDS_Edge& edge = TopoDS::Edge(edgeMap(i));
            if (BRep_Tool::Degenerated(edge))
                continue;
            BRepAdaptor_Curve c(edge);
            if (c.GetType() == GeomAbs_Line) {
                const gp_Pnt a = c.Value(c.FirstParameter()), b = c.Value(c.LastParameter());
                auto l = std::make_shared<LineEntity>(WorldPoint{a.X(), a.Y()}, WorldPoint{b.X(), b.Y()});
                l->elevation = a.Z();
                l->endZ = b.Z();
                out.push_back(l);
                continue;
            }
            GCPnts_TangentialDeflection d(c, 0.1, size * 0.002, 2);
            std::vector<WorldPoint> pts;
            std::vector<double> zs;
            for (int k = 1; k <= d.NbPoints(); ++k) {
                pts.push_back({d.Value(k).X(), d.Value(k).Y()});
                zs.push_back(d.Value(k).Z());
            }
            auto pl = std::make_shared<PolylineEntity>(pts, false);
            pl->zs = zs;
            out.push_back(pl);
        }
    } catch (const Standard_Failure&) {
    }
    return out;
}

// ---------------------------------------------------------------- Peças orientadas (bueiros)

namespace {

TopoDS_Shape cylinderBetween(const V3& a, const V3& b, double r)
{
    const gp_Vec v(P(a), P(b));
    if (v.Magnitude() < 1e-9 || r <= 0)
        return TopoDS_Shape();
    return BRepPrimAPI_MakeCylinder(gp_Ax2(P(a), gp_Dir(v)), r, v.Magnitude()).Shape();
}

} // namespace

std::shared_ptr<ModelerEntity> prism(const std::vector<V3>& polygon, const V3& vec, const std::vector<CutCylinder>& cuts)
{
    return guarded([&]() -> std::shared_ptr<ModelerEntity> {
        if (polygon.size() < 3 || std::sqrt(vec.x * vec.x + vec.y * vec.y + vec.z * vec.z) < 1e-9)
            return nullptr;
        BRepBuilderAPI_MakePolygon poly;
        for (const V3& q : polygon)
            poly.Add(P(q));
        poly.Close();
        if (!poly.IsDone())
            return nullptr;
        BRepBuilderAPI_MakeFace face(poly.Wire(), true);
        if (!face.IsDone())
            return nullptr;
        TopoDS_Shape s = BRepPrimAPI_MakePrism(face.Face(), gp_Vec(vec.x, vec.y, vec.z)).Shape();
        for (const CutCylinder& c : cuts) {
            const TopoDS_Shape tool = cylinderBetween(c.a, c.b, c.radius);
            if (tool.IsNull())
                continue;
            BRepAlgoAPI_Cut cut(s, tool);
            if (cut.IsDone())
                s = cut.Shape();
        }
        return make(s);
    });
}

std::shared_ptr<ModelerEntity> prismWithHoles(const std::vector<V3>& polygon, const std::vector<std::vector<V3>>& holes, const V3& vec)
{
    return guarded([&]() -> std::shared_ptr<ModelerEntity> {
        auto solidOf = [](const std::vector<V3>& pts, const V3& start, const V3& v) -> TopoDS_Shape {
            BRepBuilderAPI_MakePolygon poly;
            for (const V3& q : pts)
                poly.Add(P({q.x + start.x, q.y + start.y, q.z + start.z}));
            poly.Close();
            if (!poly.IsDone())
                return {};
            BRepBuilderAPI_MakeFace face(poly.Wire(), true);
            if (!face.IsDone())
                return {};
            return BRepPrimAPI_MakePrism(face.Face(), gp_Vec(v.x, v.y, v.z)).Shape();
        };
        if (polygon.size() < 3 || std::sqrt(vec.x * vec.x + vec.y * vec.y + vec.z * vec.z) < 1e-9)
            return nullptr;
        TopoDS_Shape s = solidOf(polygon, {0, 0, 0}, vec);
        if (s.IsNull())
            return nullptr;
        // Furos um pouco mais longos que o prisma, para não deixar película nas pontas.
        const double k = 0.002;
        const V3 back{-vec.x * k, -vec.y * k, -vec.z * k}, longer{vec.x * (1 + 2 * k), vec.y * (1 + 2 * k), vec.z * (1 + 2 * k)};
        for (const auto& h : holes) {
            if (h.size() < 3)
                continue;
            const TopoDS_Shape tool = solidOf(h, back, longer);
            if (tool.IsNull())
                continue;
            BRepAlgoAPI_Cut cut(s, tool);
            if (cut.IsDone())
                s = cut.Shape();
        }
        return make(s);
    });
}

std::shared_ptr<ModelerEntity> tube(const V3& a, const V3& b, double rInner, double rOuter)
{
    return guarded([&]() -> std::shared_ptr<ModelerEntity> {
        TopoDS_Shape s = cylinderBetween(a, b, rOuter);
        if (s.IsNull())
            return nullptr;
        if (rInner > 0 && rInner < rOuter) {
            // Furo um pouco mais longo que o tubo, para não deixar película nas pontas.
            const double dx = b.x - a.x, dy = b.y - a.y, dz = b.z - a.z, L = std::sqrt(dx * dx + dy * dy + dz * dz);
            const double k = 0.01 / L;
            const V3 a2{a.x - dx * k, a.y - dy * k, a.z - dz * k}, b2{b.x + dx * k, b.y + dy * k, b.z + dz * k};
            BRepAlgoAPI_Cut cut(s, cylinderBetween(a2, b2, rInner));
            if (cut.IsDone())
                s = cut.Shape();
        }
        return make(s);
    });
}

bool massProps(const ModelerEntity& e, double& volume, double& area, V3& centroid)
{
    try {
        const TopoDS_Shape s = shapeOf(e);
        GProp_GProps v, a;
        BRepGProp::VolumeProperties(s, v);
        BRepGProp::SurfaceProperties(s, a);
        volume = v.Mass();
        area = a.Mass();
        centroid = V(v.CentreOfMass());
        return true;
    } catch (const Standard_Failure&) {
        return false;
    }
}

bool rebuild(ModelerEntity& e)
{
    try {
        const TopoDS_Shape s = shapeOf(e);
        if (s.IsNull())
            return false;
        e.brep = toBrep(s);
        e.moved = Affine();
        e.dz = 0.0;
        fillDisplay(e, s);
        return true;
    } catch (const Standard_Failure&) {
        return false;
    }
}

QByteArray currentBrep(const ModelerEntity& e)
{
    if (e.moved.isIdentity() && e.dz == 0.0)
        return e.brep;
    try {
        return toBrep(shapeOf(e));
    } catch (const Standard_Failure&) {
        return e.brep;
    }
}

} // namespace solid3d
