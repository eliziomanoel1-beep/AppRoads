#include "Constraint.h"

#include "Calc.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QRegularExpression>

#include <algorithm>
#include <cmath>
#include <numeric>

namespace gc {

namespace {

double cross(const WorldPoint& a, const WorldPoint& b) { return a.x * b.y - a.y * b.x; }
double dot(const WorldPoint& a, const WorldPoint& b) { return a.x * b.x + a.y * b.y; }
double len(const WorldPoint& a) { return std::hypot(a.x, a.y); }
WorldPoint unit(const WorldPoint& a)
{
    const double l = len(a);
    return l > 1e-300 ? WorldPoint{a.x / l, a.y / l} : WorldPoint{1.0, 0.0};
}
WorldPoint perp(const WorldPoint& a) { return {-a.y, a.x}; }
WorldPoint polar(const WorldPoint& c, double r, double a) { return {c.x + r * std::cos(a), c.y + r * std::sin(a)}; }

// Variáveis de um objeto: a geometria como uma lista de números.
//   Linha: x1 y1 x2 y2; Polilinha: x y de cada vértice; Círculo: cx cy r;
//   Arco: cx cy r ângulo-inicial abertura.
// role: 0 = coordenada E, 1 = coordenada N, 2 = outra (raio, ângulo).
struct Shape
{
    EntityType type = EntityType::Line;
    int vertices = 0;
    bool closed = false;
    const double* v = nullptr;

    bool pt(const PointRef& r, WorldPoint& out) const
    {
        switch (type) {
        case EntityType::Line:
            if (r.kind == PointKind::Start) { out = {v[0], v[1]}; return true; }
            if (r.kind == PointKind::End) { out = {v[2], v[3]}; return true; }
            if (r.kind == PointKind::Mid) { out = {(v[0] + v[2]) / 2, (v[1] + v[3]) / 2}; return true; }
            return false;
        case EntityType::Polyline: {
            int k = r.index;
            if (r.kind == PointKind::Start) k = 0;
            else if (r.kind == PointKind::End) k = vertices - 1;
            else if (r.kind != PointKind::Vertex) return false;
            if (k < 0 || k >= vertices) return false;
            out = {v[2 * k], v[2 * k + 1]};
            return true;
        }
        case EntityType::Circle:
            if (r.kind != PointKind::Center) return false;
            out = {v[0], v[1]};
            return true;
        case EntityType::Arc:
            if (r.kind == PointKind::Center) { out = {v[0], v[1]}; return true; }
            if (r.kind == PointKind::Start) { out = polar({v[0], v[1]}, v[2], v[3]); return true; }
            if (r.kind == PointKind::End) { out = polar({v[0], v[1]}, v[2], v[3] + v[4]); return true; }
            if (r.kind == PointKind::Mid) { out = polar({v[0], v[1]}, v[2], v[3] + v[4] / 2); return true; }
            return false;
        default:
            return false;
        }
    }
    bool line(int segment, WorldPoint& a, WorldPoint& b) const
    {
        if (type == EntityType::Line) {
            a = {v[0], v[1]};
            b = {v[2], v[3]};
            return true;
        }
        if (type == EntityType::Polyline) {
            const int segs = vertices < 2 ? 0 : (closed && vertices > 2 ? vertices : vertices - 1);
            const int s = segment < 0 ? 0 : segment;
            if (s >= segs) return false;
            const int t = (s + 1) % vertices;
            a = {v[2 * s], v[2 * s + 1]};
            b = {v[2 * t], v[2 * t + 1]};
            return true;
        }
        return false;
    }
    bool circle(WorldPoint& c, double& r) const
    {
        if (type != EntityType::Circle && type != EntityType::Arc) return false;
        c = {v[0], v[1]};
        r = v[2];
        return true;
    }
};

void varsOf(const Entity& e, std::vector<double>& v, std::vector<int>* role = nullptr)
{
    v.clear();
    auto xy = [&](const WorldPoint& p) {
        v.push_back(p.x);
        v.push_back(p.y);
        if (role) { role->push_back(0); role->push_back(1); }
    };
    auto other = [&](double d) {
        v.push_back(d);
        if (role) role->push_back(2);
    };
    switch (e.type()) {
    case EntityType::Line: {
        const auto& l = static_cast<const LineEntity&>(e);
        xy(l.start);
        xy(l.end);
        break;
    }
    case EntityType::Polyline:
        for (const WorldPoint& p : static_cast<const PolylineEntity&>(e).points)
            xy(p);
        break;
    case EntityType::Circle: {
        const auto& c = static_cast<const CircleEntity&>(e);
        xy(c.center);
        other(c.radius);
        break;
    }
    case EntityType::Arc: {
        const auto& a = static_cast<const ArcEntity&>(e);
        xy(a.center);
        other(a.radius);
        other(a.startAngle);
        other(a.sweep);
        break;
    }
    default:
        break;
    }
}

EntityPtr withVars(const Entity& e, const double* v)
{
    auto copy = e.clone();
    switch (e.type()) {
    case EntityType::Line: {
        auto& l = static_cast<LineEntity&>(*copy);
        l.start = {v[0], v[1]};
        l.end = {v[2], v[3]};
        break;
    }
    case EntityType::Polyline: {
        auto& p = static_cast<PolylineEntity&>(*copy);
        for (size_t k = 0; k < p.points.size(); ++k)
            p.points[k] = {v[2 * k], v[2 * k + 1]};
        break;
    }
    case EntityType::Circle: {
        auto& c = static_cast<CircleEntity&>(*copy);
        c.center = {v[0], v[1]};
        c.radius = std::abs(v[2]);
        break;
    }
    case EntityType::Arc: {
        auto& a = static_cast<ArcEntity&>(*copy);
        a.center = {v[0], v[1]};
        a.radius = std::abs(v[2]);
        a.startAngle = v[3];
        a.sweep = v[4];
        break;
    }
    default:
        break;
    }
    return copy;
}

Shape shapeOf(const Entity& e, const double* v)
{
    Shape s;
    s.type = e.type();
    s.v = v;
    if (e.type() == EntityType::Polyline) {
        const auto& p = static_cast<const PolylineEntity&>(e);
        s.vertices = int(p.points.size());
        s.closed = p.closed;
    }
    return s;
}

using Lookup = std::function<const Shape*(quint64)>;

double wrapPi(double a)
{
    while (a > kPi) a -= 2 * kPi;
    while (a <= -kPi) a += 2 * kPi;
    return a;
}

// Ângulo de u1 para u2 (−π..π).
double angleBetween(const WorldPoint& a1, const WorldPoint& b1, const WorldPoint& a2, const WorldPoint& b2)
{
    const WorldPoint u1 = b1 - a1, u2 = b2 - a2;
    return std::atan2(cross(u1, u2), dot(u1, u2));
}

void symmetricPair(const WorldPoint& p, const WorldPoint& q, const WorldPoint& A, const WorldPoint& B,
                   std::vector<double>& out)
{
    const WorldPoint u = unit(B - A);
    out.push_back(cross(u, midpoint(p, q) - A));
    out.push_back(dot(u, q - p));
}

// As equações da restrição (zero quando ela vale). Falso = referência inválida.
bool residuals(const Constraint& c, const Lookup& get, std::vector<double>& out, bool withValue = true)
{
    auto P = [&](size_t i, WorldPoint& p) {
        if (i >= c.points.size()) return false;
        const Shape* s = get(c.points[i].id);
        return s && s->pt(c.points[i], p);
    };
    auto L = [&](size_t i, WorldPoint& a, WorldPoint& b) {
        if (i >= c.curves.size()) return false;
        const Shape* s = get(c.curves[i].id);
        return s && s->line(c.curves[i].segment, a, b);
    };
    auto C = [&](size_t i, WorldPoint& ctr, double& r) {
        if (i >= c.curves.size()) return false;
        const Shape* s = get(c.curves[i].id);
        return s && s->circle(ctr, r);
    };
    const double value = withValue ? c.value : 0.0;
    WorldPoint p1, p2, a1, b1, a2, b2, c1, c2;
    double r1 = 0, r2 = 0;
    switch (c.kind) {
    case Kind::Coincident:
        if (!P(0, p1) || !P(1, p2)) return false;
        out.push_back(p2.x - p1.x);
        out.push_back(p2.y - p1.y);
        return true;
    case Kind::PointOnCurve:
        if (!P(0, p1)) return false;
        if (L(0, a1, b1)) {
            out.push_back(cross(unit(b1 - a1), p1 - a1));
            return true;
        }
        if (C(0, c1, r1)) {
            out.push_back(distance(p1, c1) - std::abs(r1));
            return true;
        }
        return false;
    case Kind::Collinear:
        if (!L(0, a1, b1) || !L(1, a2, b2)) return false;
        out.push_back(cross(unit(b1 - a1), a2 - a1));
        out.push_back(cross(unit(b1 - a1), b2 - a1));
        return true;
    case Kind::Concentric:
        if (!C(0, c1, r1) || !C(1, c2, r2)) return false;
        out.push_back(c2.x - c1.x);
        out.push_back(c2.y - c1.y);
        return true;
    case Kind::Fix:
        if (!c.points.empty()) {
            if (!P(0, p1) || c.data.size() < 2) return false;
            out.push_back(p1.x - c.data[0]);
            out.push_back(p1.y - c.data[1]);
            return true;
        } else {
            if (c.curves.empty()) return false;
            const Shape* s = get(c.curves[0].id);
            if (!s) return false;
            const size_t n = s->type == EntityType::Line ? 4 : s->type == EntityType::Circle ? 3
                           : s->type == EntityType::Arc ? 5 : size_t(2 * s->vertices);
            if (c.data.size() != n) return false;
            for (size_t i = 0; i < n; ++i)
                out.push_back(s->v[i] - c.data[i]);
            return true;
        }
    case Kind::Parallel:
        if (!L(0, a1, b1) || !L(1, a2, b2)) return false;
        out.push_back(cross(unit(b1 - a1), unit(b2 - a2)));
        return true;
    case Kind::Perpendicular:
        if (!L(0, a1, b1) || !L(1, a2, b2)) return false;
        out.push_back(dot(unit(b1 - a1), unit(b2 - a2)));
        return true;
    case Kind::Horizontal:
    case Kind::Vertical:
        if (c.points.size() >= 2) {
            if (!P(0, p1) || !P(1, p2)) return false;
            out.push_back(c.kind == Kind::Horizontal ? p2.y - p1.y : p2.x - p1.x);
            return true;
        }
        if (!L(0, a1, b1)) return false;
        out.push_back(c.kind == Kind::Horizontal ? unit(b1 - a1).y : unit(b1 - a1).x);
        return true;
    case Kind::Tangent: {
        const bool l0 = L(0, a1, b1), l1 = L(1, a2, b2);
        const bool k0 = C(0, c1, r1), k1 = C(1, c2, r2);
        if (l0 && k1) {
            out.push_back(std::abs(cross(unit(b1 - a1), c2 - a1)) - std::abs(r2));
            return true;
        }
        if (k0 && l1) {
            out.push_back(std::abs(cross(unit(b2 - a2), c1 - a2)) - std::abs(r1));
            return true;
        }
        if (k0 && k1) {
            const double d = distance(c1, c2);
            out.push_back(c.sign >= 0 ? d - (std::abs(r1) + std::abs(r2)) : d - std::abs(std::abs(r1) - std::abs(r2)));
            return true;
        }
        return false;
    }
    case Kind::Symmetric: {
        if (c.points.size() >= 2) {
            if (!P(0, p1) || !P(1, p2) || !L(c.curves.size() - 1, a1, b1)) return false;
            symmetricPair(p1, p2, a1, b1, out);
            return true;
        }
        if (c.curves.size() < 3 || !L(2, a1, b1)) return false;
        WorldPoint x1, y1, x2, y2;
        if (L(0, x1, y1) && L(1, x2, y2)) {
            if (c.sign >= 0) {
                symmetricPair(x1, x2, a1, b1, out);
                symmetricPair(y1, y2, a1, b1, out);
            } else {
                symmetricPair(x1, y2, a1, b1, out);
                symmetricPair(y1, x2, a1, b1, out);
            }
            return true;
        }
        if (C(0, c1, r1) && C(1, c2, r2)) {
            symmetricPair(c1, c2, a1, b1, out);
            out.push_back(std::abs(r2) - std::abs(r1));
            return true;
        }
        return false;
    }
    case Kind::Equal:
        if (L(0, a1, b1) && L(1, a2, b2)) {
            out.push_back(distance(a2, b2) - distance(a1, b1));
            return true;
        }
        if (C(0, c1, r1) && C(1, c2, r2)) {
            out.push_back(std::abs(r2) - std::abs(r1));
            return true;
        }
        return false;
    case Kind::DimHorizontal:
        if (!P(0, p1) || !P(1, p2)) return false;
        out.push_back(c.sign * (p2.x - p1.x) - value);
        return true;
    case Kind::DimVertical:
        if (!P(0, p1) || !P(1, p2)) return false;
        out.push_back(c.sign * (p2.y - p1.y) - value);
        return true;
    case Kind::DimAligned:
        if (!P(0, p1) || !P(1, p2)) return false;
        out.push_back(distance(p1, p2) - value);
        return true;
    case Kind::DimAngular:
        if (c.curves.size() == 1) {
            const Shape* s = get(c.curves[0].id);
            if (!s || s->type != EntityType::Arc) return false;
            out.push_back(c.sign * s->v[4] - value * kPi / 180.0);
            return true;
        }
        if (!L(0, a1, b1) || !L(1, a2, b2)) return false;
        out.push_back(wrapPi(angleBetween(a1, b1, a2, b2) - c.sign * value * kPi / 180.0));
        return true;
    case Kind::DimRadius:
    case Kind::DimDiameter:
        if (!C(0, c1, r1)) return false;
        out.push_back((c.kind == Kind::DimDiameter ? 2.0 : 1.0) * std::abs(r1) - value);
        return true;
    }
    return false;
}

// Um sistema pequeno de equações (m×m) por eliminação com pivô parcial.
bool solveLinear(std::vector<double>& A, std::vector<double>& b, int m)
{
    for (int col = 0; col < m; ++col) {
        int piv = col;
        for (int r = col + 1; r < m; ++r)
            if (std::abs(A[r * m + col]) > std::abs(A[piv * m + col]))
                piv = r;
        if (std::abs(A[piv * m + col]) < 1e-300)
            return false;
        if (piv != col) {
            for (int k = 0; k < m; ++k)
                std::swap(A[col * m + k], A[piv * m + k]);
            std::swap(b[col], b[piv]);
        }
        for (int r = col + 1; r < m; ++r) {
            const double f = A[r * m + col] / A[col * m + col];
            if (f == 0.0)
                continue;
            for (int k = col; k < m; ++k)
                A[r * m + k] -= f * A[col * m + k];
            b[r] -= f * b[col];
        }
    }
    for (int r = m - 1; r >= 0; --r) {
        double s = b[r];
        for (int k = r + 1; k < m; ++k)
            s -= A[r * m + k] * b[k];
        b[r] = s / A[r * m + r];
    }
    return true;
}

} // namespace

bool isDimensional(Kind k)
{
    return k >= Kind::DimHorizontal;
}

QString kindName(Kind k)
{
    switch (k) {
    case Kind::Coincident: case Kind::PointOnCurve: return QStringLiteral("GCCOINCIDENT");
    case Kind::Collinear: return QStringLiteral("GCCOLLINEAR");
    case Kind::Concentric: return QStringLiteral("GCCONCENTRIC");
    case Kind::Fix: return QStringLiteral("GCFIX");
    case Kind::Parallel: return QStringLiteral("GCPARALLEL");
    case Kind::Perpendicular: return QStringLiteral("GCPERPENDICULAR");
    case Kind::Horizontal: return QStringLiteral("GCHORIZONTAL");
    case Kind::Vertical: return QStringLiteral("GCVERTICAL");
    case Kind::Tangent: return QStringLiteral("GCTANGENT");
    case Kind::Symmetric: return QStringLiteral("GCSYMMETRIC");
    case Kind::Equal: return QStringLiteral("GCEQUAL");
    case Kind::DimHorizontal: return QStringLiteral("DCHORIZONTAL");
    case Kind::DimVertical: return QStringLiteral("DCVERTICAL");
    case Kind::DimAligned: return QStringLiteral("DCALIGNED");
    case Kind::DimAngular: return QStringLiteral("DCANGULAR");
    case Kind::DimRadius: return QStringLiteral("DCRADIUS");
    case Kind::DimDiameter: return QStringLiteral("DCDIAMETER");
    }
    return QString();
}

QString kindLabel(Kind k)
{
    auto t = [](const char* s) { return QCoreApplication::translate("Constraint", s); };
    switch (k) {
    case Kind::Coincident: case Kind::PointOnCurve: return t("Coincident");
    case Kind::Collinear: return t("Collinear");
    case Kind::Concentric: return t("Concentric");
    case Kind::Fix: return t("Fix");
    case Kind::Parallel: return t("Parallel");
    case Kind::Perpendicular: return t("Perpendicular");
    case Kind::Horizontal: return t("Horizontal");
    case Kind::Vertical: return t("Vertical");
    case Kind::Tangent: return t("Tangent");
    case Kind::Symmetric: return t("Symmetric");
    case Kind::Equal: return t("Equal");
    case Kind::DimHorizontal: return t("Horizontal dimension");
    case Kind::DimVertical: return t("Vertical dimension");
    case Kind::DimAligned: return t("Aligned dimension");
    case Kind::DimAngular: return t("Angular dimension");
    case Kind::DimRadius: return t("Radius dimension");
    case Kind::DimDiameter: return t("Diameter dimension");
    }
    return QString();
}

std::vector<double> variables(const Entity& e)
{
    std::vector<double> v;
    varsOf(e, v);
    return v;
}

bool supported(const Entity& e)
{
    switch (e.type()) {
    case EntityType::Line:
    case EntityType::Circle:
    case EntityType::Arc:
        return true;
    case EntityType::Polyline:
        return static_cast<const PolylineEntity&>(e).points.size() >= 2;
    default:
        return false;
    }
}

std::set<quint64> entityIds(const Constraint& c)
{
    std::set<quint64> ids;
    for (const PointRef& p : c.points)
        ids.insert(p.id);
    for (const CurveRef& k : c.curves)
        ids.insert(k.id);
    return ids;
}

namespace {

// Formas de vários objetos de uma vez (as variáveis ficam guardadas aqui).
struct ShapeSet
{
    std::map<quint64, std::pair<EntityPtr, std::vector<double>>> data;
    std::map<quint64, Shape> shapes;
    bool add(quint64 id, const std::function<EntityPtr(quint64)>& get)
    {
        if (shapes.count(id))
            return true;
        const EntityPtr e = get(id);
        if (!e || !supported(*e))
            return false;
        auto& d = data[id];
        d.first = e;
        varsOf(*e, d.second);
        shapes[id] = shapeOf(*e, d.second.data());
        return true;
    }
    Lookup lookup() const
    {
        return [this](quint64 id) -> const Shape* {
            const auto it = shapes.find(id);
            return it == shapes.end() ? nullptr : &it->second;
        };
    }
};

} // namespace

bool valid(const Constraint& c, const std::function<EntityPtr(quint64)>& get)
{
    ShapeSet set;
    for (quint64 id : entityIds(c))
        if (!set.add(id, get))
            return false;
    std::vector<double> out;
    return residuals(c, set.lookup(), out);
}

std::optional<WorldPoint> pointOf(const Entity& e, const PointRef& r)
{
    if (!supported(e))
        return std::nullopt;
    std::vector<double> v;
    varsOf(e, v);
    WorldPoint p;
    if (!shapeOf(e, v.data()).pt(r, p))
        return std::nullopt;
    return p;
}

bool lineOf(const Entity& e, int segment, WorldPoint& a, WorldPoint& b)
{
    if (!supported(e))
        return false;
    std::vector<double> v;
    varsOf(e, v);
    return shapeOf(e, v.data()).line(segment, a, b);
}

bool circleOf(const Entity& e, WorldPoint& center, double& radius)
{
    if (!supported(e))
        return false;
    std::vector<double> v;
    varsOf(e, v);
    return shapeOf(e, v.data()).circle(center, radius);
}

double measure(const Constraint& c, const std::function<EntityPtr(quint64)>& get)
{
    ShapeSet set;
    for (quint64 id : entityIds(c))
        if (!set.add(id, get))
            return 0.0;
    std::vector<double> out;
    if (!residuals(c, set.lookup(), out, false) || out.empty())
        return 0.0;
    if (c.kind == Kind::DimAngular)
        return std::abs(out[0]) * 180.0 / kPi * (c.curves.size() == 1 ? 1.0 : 1.0);
    return std::abs(out[0]);
}

void orient(Constraint& c, const std::function<EntityPtr(quint64)>& get)
{
    ShapeSet set;
    for (quint64 id : entityIds(c))
        if (!set.add(id, get))
            return;
    const Lookup look = set.lookup();
    switch (c.kind) {
    case Kind::DimHorizontal:
    case Kind::DimVertical:
    case Kind::DimAngular: {
        Constraint probe = c;
        probe.sign = 1;
        std::vector<double> out;
        if (residuals(probe, look, out, false) && !out.empty())
            c.sign = out[0] < 0 ? -1 : 1;
        break;
    }
    case Kind::Tangent: {
        WorldPoint c1, c2;
        double r1, r2;
        const Shape* s0 = look(c.curves[0].id);
        const Shape* s1 = c.curves.size() > 1 ? look(c.curves[1].id) : nullptr;
        if (s0 && s1 && s0->circle(c1, r1) && s1->circle(c2, r2)) {
            const double d = distance(c1, c2);
            c.sign = std::abs(d - (r1 + r2)) <= std::abs(d - std::abs(r1 - r2)) ? 1 : -1;
        }
        break;
    }
    case Kind::Symmetric: {
        if (c.points.size() >= 2 || c.curves.size() < 3)
            break;
        Constraint a = c, b = c;
        a.sign = 1;
        b.sign = -1;
        std::vector<double> ra, rb;
        if (residuals(a, look, ra) && residuals(b, look, rb)) {
            double na = 0, nb = 0;
            for (double x : ra) na += x * x;
            for (double x : rb) nb += x * x;
            c.sign = na <= nb ? 1 : -1;
        }
        break;
    }
    case Kind::Fix: {
        c.data.clear();
        if (!c.points.empty()) {
            WorldPoint p;
            if (const Shape* s = look(c.points[0].id); s && s->pt(c.points[0], p))
                c.data = {p.x, p.y};
        } else if (!c.curves.empty()) {
            const auto& d = set.data.at(c.curves[0].id);
            c.data = d.second;
        }
        break;
    }
    default:
        break;
    }
}

// ---------------------------------------------------------------- parâmetros

bool validName(const QString& name)
{
    static const QRegularExpression re(QStringLiteral("^[A-Za-z_][A-Za-z0-9_]*$"));
    return re.match(name).hasMatch();
}

QString nextName(const std::vector<Constraint>& list, const std::vector<UserParam>& params, Kind kind)
{
    const QString prefix = kind == Kind::DimRadius     ? QStringLiteral("rad")
                           : kind == Kind::DimDiameter ? QStringLiteral("dia")
                           : kind == Kind::DimAngular  ? QStringLiteral("ang")
                           : isDimensional(kind)       ? QStringLiteral("d")
                                                       : QStringLiteral("user");
    std::set<QString> used;
    for (const Constraint& c : list)
        used.insert(c.name.toUpper());
    for (const UserParam& p : params)
        used.insert(p.name.toUpper());
    for (int n = 1;; ++n) {
        const QString name = prefix + QString::number(n);
        if (!used.count(name.toUpper()))
            return name;
    }
}

bool evaluate(std::vector<Constraint>& list, std::vector<UserParam>& params, QString* error)
{
    struct Item
    {
        QString name, expression;
        double* value;
    };
    std::vector<Item> items;
    for (Constraint& c : list)
        if (isDimensional(c.kind))
            items.push_back({c.name, c.expression, &c.value});
    for (UserParam& p : params)
        items.push_back({p.name, p.expression, &p.value});
    std::vector<bool> done(items.size(), false);
    Calc calc;
    size_t remaining = items.size();
    QString lastError;
    for (size_t pass = 0; pass <= items.size() && remaining; ++pass) {
        bool progress = false;
        for (size_t i = 0; i < items.size(); ++i) {
            if (done[i])
                continue;
            const QString expr = items[i].expression.trimmed().isEmpty() ? QLocale::c().toString(*items[i].value, 'g', 17)
                                                                          : items[i].expression;
            QString err;
            const auto v = calc.evaluate(expr, &err);
            if (!v || v->point) {
                lastError = QCoreApplication::translate("Constraint", "%1: %2").arg(items[i].name, err.isEmpty() ? expr : err);
                continue;
            }
            *items[i].value = v->x;
            calc.variables()[items[i].name.toUpper()] = CalcValue::number(v->x);
            done[i] = true;
            --remaining;
            progress = true;
        }
        if (!progress)
            break;
    }
    if (remaining && error)
        *error = lastError;
    return remaining == 0;
}

// ---------------------------------------------------------------- resolvedor

std::vector<Constraint> component(const std::vector<Constraint>& list, const std::set<quint64>& ids)
{
    std::set<quint64> reach = ids;
    std::vector<bool> taken(list.size(), false);
    bool grew = true;
    while (grew) {
        grew = false;
        for (size_t i = 0; i < list.size(); ++i) {
            if (taken[i])
                continue;
            const std::set<quint64> own = entityIds(list[i]);
            if (std::any_of(own.begin(), own.end(), [&](quint64 id) { return reach.count(id) > 0; })) {
                taken[i] = true;
                reach.insert(own.begin(), own.end());
                grew = true;
            }
        }
    }
    std::vector<Constraint> out;
    for (size_t i = 0; i < list.size(); ++i)
        if (taken[i])
            out.push_back(list[i]);
    return out;
}

SolveResult solve(const std::vector<Constraint>& list, const std::function<EntityPtr(quint64)>& get,
                  const std::function<double(quint64, int)>& weight)
{
    SolveResult result;
    if (list.empty())
        return result;
    // Variáveis de todos os objetos, com a origem tirada (coordenadas UTM são grandes).
    std::vector<quint64> ids;
    std::map<quint64, size_t> offsetOf;
    std::vector<double> x, w;
    std::vector<int> role;
    std::vector<EntityPtr> source;
    std::map<quint64, Shape> shapes;
    for (const Constraint& c : list)
        for (quint64 id : entityIds(c)) {
            if (offsetOf.count(id))
                continue;
            const EntityPtr e = get(id);
            if (!e || !supported(*e))
                continue;
            std::vector<double> v;
            std::vector<int> r;
            varsOf(*e, v, &r);
            offsetOf[id] = x.size();
            ids.push_back(id);
            source.push_back(e);
            for (size_t k = 0; k < v.size(); ++k) {
                x.push_back(v[k]);
                role.push_back(r[k]);
                // Peso ≥ 1e9: variável presa (não mexe). iw = 1/peso.
                const double wk = std::max(weight ? weight(id, int(k)) : 1.0, 1e-9);
                w.push_back(wk >= 1e9 ? 0.0 : 1.0 / wk);
            }
        }
    if (x.empty())
        return result;
    double ox = 0, oy = 0;
    for (size_t k = 0; k < x.size(); ++k)
        if (role[k] == 0) { ox = x[k]; oy = x[k + 1]; break; }
    // Fix guarda coordenadas absolutas: tira a origem também.
    std::vector<Constraint> cons = list;
    for (Constraint& c : cons) {
        if (c.kind != Kind::Fix)
            continue;
        if (!c.points.empty() && c.data.size() >= 2) {
            c.data[0] -= ox;
            c.data[1] -= oy;
        } else if (!c.curves.empty() && offsetOf.count(c.curves[0].id)) {
            const size_t off = offsetOf[c.curves[0].id];
            for (size_t k = 0; k < c.data.size() && off + k < role.size(); ++k)
                c.data[k] -= role[off + k] == 0 ? ox : role[off + k] == 1 ? oy : 0.0;
        }
    }
    for (size_t k = 0; k < x.size(); ++k)
        x[k] -= role[k] == 0 ? ox : role[k] == 1 ? oy : 0.0;
    const std::vector<double> x0 = x;

    for (size_t i = 0; i < ids.size(); ++i)
        shapes[ids[i]] = shapeOf(*source[i], nullptr);
    std::vector<double>* cur = &x;
    const Lookup look = [&](quint64 id) -> const Shape* {
        const auto it = shapes.find(id);
        if (it == shapes.end())
            return nullptr;
        it->second.v = cur->data() + offsetOf[id];
        return &it->second;
    };
    auto evalF = [&](std::vector<double>& at, std::vector<double>& F) {
        cur = &at;
        F.clear();
        for (const Constraint& c : cons)
            residuals(c, look, F);
        cur = &x;
    };
    auto norm2 = [](const std::vector<double>& v) { double s = 0; for (double a : v) s += a * a; return s; };

    const int n = int(x.size());
    std::vector<double> F, Ft, Fm, J;
    evalF(x, F);
    double lambda = 1e-12;
    bool settled = false;
    for (int iter = 0; iter < 200 && !settled; ++iter) {
        const int m = int(F.size());
        if (m == 0)
            break;
        // Jacobiano numérico.
        J.assign(size_t(m) * n, 0.0);
        std::vector<double> xp = x;
        for (int j = 0; j < n; ++j) {
            // Diferença central: mais precisa (a geometria tem de fechar exata).
            const double h = 1e-6 * std::max(1.0, std::abs(x[j]));
            xp[j] = x[j] + h;
            evalF(xp, Ft);
            xp[j] = x[j] - h;
            evalF(xp, Fm);
            xp[j] = x[j];
            if (int(Ft.size()) != m || int(Fm.size()) != m)
                return result;
            for (int i = 0; i < m; ++i)
                J[size_t(i) * n + j] = (Ft[i] - Fm[i]) / (2 * h);
        }
        // Passo para a solução mais perto do começo (x0), pesando cada variável:
        // dx = −d + W⁻¹Jᵀ (J W⁻¹ Jᵀ + λI)⁻¹ (J d − F), com d = x − x0.
        std::vector<double> A(size_t(m) * m, 0.0);
        double maxDiag = 0;
        for (int i = 0; i < m; ++i)
            for (int k = i; k < m; ++k) {
                double s = 0;
                for (int j = 0; j < n; ++j)
                    s += J[size_t(i) * n + j] * J[size_t(k) * n + j] * w[j];
                A[size_t(i) * m + k] = A[size_t(k) * m + i] = s;
                if (i == k) maxDiag = std::max(maxDiag, s);
            }
        bool improved = false;
        for (int attempt = 0; attempt < 12 && !improved; ++attempt) {
            std::vector<double> d(n);
            for (int j = 0; j < n; ++j)
                d[j] = x[j] - x0[j];
            std::vector<double> Am = A, y(m);
            for (int i = 0; i < m; ++i) {
                double s = 0;
                for (int j = 0; j < n; ++j)
                    s += J[size_t(i) * n + j] * d[j];
                y[i] = s - F[i];
            }
            for (int i = 0; i < m; ++i)
                Am[size_t(i) * m + i] += lambda * std::max(maxDiag, 1e-30);
            if (!solveLinear(Am, y, m)) {
                lambda = std::max(lambda * 100, 1e-12);
                continue;
            }
            std::vector<double> dx(n, 0.0);
            for (int j = 0; j < n; ++j) {
                double s = 0;
                for (int i = 0; i < m; ++i)
                    s += J[size_t(i) * n + j] * y[i];
                dx[j] = -d[j] + s * w[j];
            }
            double t = 1.0;
            const double base = norm2(F);
            for (int ls = 0; ls < 20; ++ls, t *= 0.5) {
                std::vector<double> xn = x;
                double stepMax = 0;
                for (int j = 0; j < n; ++j) {
                    xn[j] += t * dx[j];
                    stepMax = std::max(stepMax, std::abs(t * dx[j]));
                }
                evalF(xn, Ft);
                const double now = norm2(Ft);
                if (now < base || now <= std::max(base, 1e-22) * 1.0001 + 1e-22) {
                    x = xn;
                    F = Ft;
                    improved = true;
                    settled = now < 1e-20 && stepMax < 1e-10;
                    break;
                }
            }
            if (improved)
                lambda = std::max(lambda / 10, 1e-14);
            else
                lambda *= 100;
        }
        if (!improved)
            break;
    }
    double maxF = 0;
    for (double f : F) maxF = std::max(maxF, std::abs(f));
    result.ok = maxF < 1e-7;
    for (size_t i = 0; i < ids.size(); ++i) {
        const size_t off = offsetOf[ids[i]];
        bool moved = false;
        std::vector<double> v;
        varsOf(*source[i], v, nullptr);
        for (size_t k = 0; k < v.size(); ++k)
            if (std::abs(x[off + k] - x0[off + k]) > 1e-12)
                moved = true;
        if (!moved)
            continue;
        for (size_t k = 0; k < v.size(); ++k)
            v[k] = x[off + k] + (role[off + k] == 0 ? ox : role[off + k] == 1 ? oy : 0.0);
        result.changed[ids[i]] = withVars(*source[i], v.data());
    }
    return result;
}

// ---------------------------------------------------------------- AUTOCONSTRAIN

namespace {

bool sameConstraint(const Constraint& a, const Constraint& b)
{
    if (a.kind != b.kind)
        return false;
    auto sortedP = [](std::vector<PointRef> v) {
        std::sort(v.begin(), v.end(), [](const PointRef& x, const PointRef& y) {
            return std::tie(x.id, x.kind, x.index) < std::tie(y.id, y.kind, y.index);
        });
        return v;
    };
    auto sortedC = [](std::vector<CurveRef> v) {
        std::sort(v.begin(), v.end(), [](const CurveRef& x, const CurveRef& y) { return std::tie(x.id, x.segment) < std::tie(y.id, y.segment); });
        return v;
    };
    return sortedP(a.points) == sortedP(b.points) && sortedC(a.curves) == sortedC(b.curves);
}

struct UnionFind
{
    std::vector<int> parent;
    explicit UnionFind(size_t n) : parent(n) { std::iota(parent.begin(), parent.end(), 0); }
    int find(int a) { return parent[a] == a ? a : parent[a] = find(parent[a]); }
    bool unite(int a, int b)
    {
        a = find(a);
        b = find(b);
        if (a == b) return false;
        parent[b] = a;
        return true;
    }
};

} // namespace

std::vector<Constraint> autoConstrain(const std::vector<quint64>& ids, const std::function<EntityPtr(quint64)>& get,
                                      const std::vector<Constraint>& existing, double tol, double angTol)
{
    std::vector<Constraint> out;
    auto has = [&](const Constraint& c) {
        for (const Constraint& e : existing)
            if (sameConstraint(e, c)) return true;
        for (const Constraint& e : out)
            if (sameConstraint(e, c)) return true;
        return false;
    };
    auto push = [&](Constraint c) {
        if (has(c))
            return;
        orient(c, get);
        out.push_back(c);
    };
    struct End { PointRef ref; WorldPoint p; };
    struct Ln { CurveRef ref; WorldPoint a, b; };
    struct Ci { CurveRef ref; WorldPoint c; double r; bool arc; WorldPoint s, e; double a0, sw; };
    std::vector<End> ends;
    std::vector<Ln> lines;
    std::vector<Ci> circles;
    for (quint64 id : ids) {
        const EntityPtr e = get(id);
        if (!e || !supported(*e))
            continue;
        switch (e->type()) {
        case EntityType::Line: {
            const auto& l = static_cast<const LineEntity&>(*e);
            ends.push_back({{id, PointKind::Start, 0}, l.start});
            ends.push_back({{id, PointKind::End, 0}, l.end});
            lines.push_back({{id, -1}, l.start, l.end});
            break;
        }
        case EntityType::Polyline: {
            const auto& p = static_cast<const PolylineEntity&>(*e);
            if (!p.closed) {
                ends.push_back({{id, PointKind::Vertex, 0}, p.points.front()});
                ends.push_back({{id, PointKind::Vertex, int(p.points.size()) - 1}, p.points.back()});
            }
            for (size_t s = 0; s < p.segmentCount(); ++s)
                if (std::abs(p.bulge(s)) < 1e-12)
                    lines.push_back({{id, int(s)}, p.segmentStart(s), p.segmentEnd(s)});
            break;
        }
        case EntityType::Circle: {
            const auto& c = static_cast<const CircleEntity&>(*e);
            circles.push_back({{id, -1}, c.center, c.radius, false, {}, {}, 0, 0});
            break;
        }
        case EntityType::Arc: {
            const auto& a = static_cast<const ArcEntity&>(*e);
            const WorldPoint s = polar(a.center, a.radius, a.startAngle), en = polar(a.center, a.radius, a.startAngle + a.sweep);
            ends.push_back({{id, PointKind::Start, 0}, s});
            ends.push_back({{id, PointKind::End, 0}, en});
            circles.push_back({{id, -1}, a.center, a.radius, true, s, en, a.startAngle, a.sweep});
            break;
        }
        default:
            break;
        }
    }
    // Coincidentes: pontas de objetos diferentes no mesmo lugar (sem repetir pela transitividade).
    UnionFind pts(ends.size());
    for (const Constraint& c : existing)
        if (c.kind == Kind::Coincident && c.points.size() == 2) {
            int a = -1, b = -1;
            for (size_t i = 0; i < ends.size(); ++i) {
                if (ends[i].ref == c.points[0]) a = int(i);
                if (ends[i].ref == c.points[1]) b = int(i);
            }
            if (a >= 0 && b >= 0)
                pts.unite(a, b);
        }
    for (size_t i = 0; i < ends.size(); ++i)
        for (size_t j = i + 1; j < ends.size(); ++j)
            if (ends[i].ref.id != ends[j].ref.id && distance(ends[i].p, ends[j].p) <= tol && pts.unite(int(i), int(j))) {
                Constraint c;
                c.kind = Kind::Coincident;
                c.points = {ends[i].ref, ends[j].ref};
                push(c);
            }
    // Horizontal / vertical.
    std::vector<int> hv(lines.size(), 0); // 1 = H, 2 = V
    auto existingOn = [&](const CurveRef& r, Kind k) {
        for (const Constraint& c : existing)
            if (c.kind == k && c.points.empty() && c.curves.size() == 1 && c.curves[0] == r)
                return true;
        return false;
    };
    for (size_t i = 0; i < lines.size(); ++i) {
        const WorldPoint u = unit(lines[i].b - lines[i].a);
        if (existingOn(lines[i].ref, Kind::Horizontal)) { hv[i] = 1; continue; }
        if (existingOn(lines[i].ref, Kind::Vertical)) { hv[i] = 2; continue; }
        const double ang = std::abs(std::atan2(u.y, u.x));
        Constraint c;
        c.curves = {lines[i].ref};
        if (std::min(ang, kPi - ang) <= angTol) {
            c.kind = Kind::Horizontal;
            hv[i] = 1;
            push(c);
        } else if (std::abs(ang - kPi / 2) <= angTol) {
            c.kind = Kind::Vertical;
            hv[i] = 2;
            push(c);
        }
    }
    // Colineares e paralelas (grupos), perpendiculares (entre grupos).
    UnionFind par(lines.size()), col(lines.size());
    for (size_t i = 0; i < lines.size(); ++i)
        for (size_t j = i + 1; j < lines.size(); ++j) {
            if (lines[i].ref == lines[j].ref)
                continue;
            const WorldPoint u1 = unit(lines[i].b - lines[i].a), u2 = unit(lines[j].b - lines[j].a);
            const bool parallel = std::abs(cross(u1, u2)) <= std::sin(angTol);
            if (!parallel)
                continue;
            const bool onLine = std::abs(cross(u1, lines[j].a - lines[i].a)) <= tol
                                && std::abs(cross(u1, lines[j].b - lines[i].a)) <= tol;
            if (onLine && lines[i].ref.id != lines[j].ref.id && col.unite(int(i), int(j))) {
                Constraint c;
                c.kind = Kind::Collinear;
                c.curves = {lines[i].ref, lines[j].ref};
                push(c);
                par.unite(int(i), int(j));
                continue;
            }
            if (hv[i] && hv[i] == hv[j])
                continue; // as duas já horizontais (ou verticais)
            if (par.unite(int(i), int(j))) {
                Constraint c;
                c.kind = Kind::Parallel;
                c.curves = {lines[i].ref, lines[j].ref};
                push(c);
            }
        }
    std::set<std::pair<int, int>> perpGroups;
    for (size_t i = 0; i < lines.size(); ++i)
        for (size_t j = i + 1; j < lines.size(); ++j) {
            if (hv[i] && hv[j])
                continue;
            const WorldPoint u1 = unit(lines[i].b - lines[i].a), u2 = unit(lines[j].b - lines[j].a);
            if (std::abs(dot(u1, u2)) > std::sin(angTol))
                continue;
            const int gi = par.find(int(i)), gj = par.find(int(j));
            if (!perpGroups.insert({std::min(gi, gj), std::max(gi, gj)}).second)
                continue;
            Constraint c;
            c.kind = Kind::Perpendicular;
            c.curves = {lines[i].ref, lines[j].ref};
            push(c);
        }
    // Tangentes: linha encostando no círculo/arco, ou dois círculos/arcos.
    auto onArc = [&](const Ci& k, const WorldPoint& p) {
        if (!k.arc)
            return true;
        double a = std::atan2(p.y - k.c.y, p.x - k.c.x) - k.a0;
        while (a < 0) a += 2 * kPi;
        while (a > 2 * kPi) a -= 2 * kPi;
        return a <= k.sw + 1e-6 || distance(p, k.s) <= tol || distance(p, k.e) <= tol;
    };
    for (const Ln& l : lines)
        for (const Ci& k : circles) {
            const WorldPoint u = unit(l.b - l.a);
            const double d = cross(u, k.c - l.a);
            if (std::abs(std::abs(d) - k.r) > tol)
                continue;
            const WorldPoint foot = k.c - perp(u) * d;
            if (distanceToSegment(foot, l.a, l.b) > tol || !onArc(k, foot))
                continue;
            Constraint c;
            c.kind = Kind::Tangent;
            c.curves = {l.ref, k.ref};
            push(c);
        }
    UnionFind conc(circles.size());
    for (size_t i = 0; i < circles.size(); ++i)
        for (size_t j = i + 1; j < circles.size(); ++j) {
            const Ci &a = circles[i], &b = circles[j];
            const double d = distance(a.c, b.c);
            if (d <= tol) {
                if (conc.unite(int(i), int(j))) {
                    Constraint c;
                    c.kind = Kind::Concentric;
                    c.curves = {a.ref, b.ref};
                    push(c);
                }
                continue;
            }
            if (std::abs(d - (a.r + b.r)) <= tol || std::abs(d - std::abs(a.r - b.r)) <= tol) {
                const WorldPoint touch = std::abs(d - (a.r + b.r)) <= tol ? a.c + unit(b.c - a.c) * a.r
                                                                           : (a.r >= b.r ? a.c + unit(b.c - a.c) * a.r
                                                                                         : b.c + unit(a.c - b.c) * b.r);
                if (!onArc(a, touch) || !onArc(b, touch))
                    continue;
                Constraint c;
                c.kind = Kind::Tangent;
                c.curves = {a.ref, b.ref};
                push(c);
            }
        }
    return out;
}

// ---------------------------------------------------------------- desenho

std::vector<Badge> badges(const std::vector<Constraint>& list, const std::function<EntityPtr(quint64)>& get)
{
    std::vector<Badge> out;
    for (size_t i = 0; i < list.size(); ++i) {
        const Constraint& c = list[i];
        if (isDimensional(c.kind))
            continue;
        if (c.kind == Kind::Coincident && !c.points.empty()) {
            if (const EntityPtr e = get(c.points[0].id))
                if (const auto p = pointOf(*e, c.points[0]))
                    out.push_back({c.points[0].id, int(i), c.kind, *p});
            continue;
        }
        auto anchorCurve = [&](const CurveRef& r) {
            const EntityPtr e = get(r.id);
            if (!e)
                return;
            WorldPoint a, b, ctr;
            double rad;
            if (lineOf(*e, r.segment, a, b))
                out.push_back({r.id, int(i), c.kind, midpoint(a, b)});
            else if (e->type() == EntityType::Arc)
                out.push_back({r.id, int(i), c.kind, *pointOf(*e, {r.id, PointKind::Mid, 0})});
            else if (circleOf(*e, ctr, rad))
                out.push_back({r.id, int(i), c.kind, {ctr.x, ctr.y + rad}});
        };
        for (const CurveRef& r : c.curves)
            anchorCurve(r);
        for (const PointRef& r : c.points)
            if (const EntityPtr e = get(r.id))
                if (const auto p = pointOf(*e, r))
                    out.push_back({r.id, int(i), c.kind, *p});
    }
    return out;
}

namespace {

QString valueText(const Constraint& c, int decimals)
{
    const QString v = QLocale().toString(c.value, 'f', c.kind == Kind::DimAngular ? std::min(decimals, 2) : decimals);
    bool numeric = false;
    QLocale::c().toDouble(c.expression.trimmed(), &numeric);
    const QString shown = c.kind == Kind::DimAngular ? v + QStringLiteral("°")
                          : c.kind == Kind::DimRadius ? QStringLiteral("R") + v
                          : c.kind == Kind::DimDiameter ? QStringLiteral("Ø") + v
                                                         : v;
    if (numeric || c.expression.trimmed().isEmpty())
        return c.name + QStringLiteral("=") + shown;
    return QStringLiteral("fx: ") + c.name + QStringLiteral("=") + c.expression.trimmed();
}

} // namespace

std::vector<DimGraphic> dimGraphics(const std::vector<Constraint>& list, const std::function<EntityPtr(quint64)>& get,
                                    double ppm, int decimals)
{
    std::vector<DimGraphic> out;
    const double gap = 4.0 / std::max(ppm, 1e-12);
    for (size_t i = 0; i < list.size(); ++i) {
        const Constraint& c = list[i];
        if (!isDimensional(c.kind))
            continue;
        ShapeSet set;
        bool ok = true;
        for (quint64 id : entityIds(c))
            ok = ok && set.add(id, get);
        if (!ok)
            continue;
        const Lookup look = set.lookup();
        DimGraphic g;
        g.constraint = int(i);
        g.text = valueText(c, decimals);
        WorldPoint p1, p2;
        auto P = [&](size_t k, WorldPoint& p) {
            const Shape* s = k < c.points.size() ? look(c.points[k].id) : nullptr;
            return s && s->pt(c.points[k], p);
        };
        auto ext = [&](const WorldPoint& from, const WorldPoint& to) {
            const double l = distance(from, to);
            if (l > gap)
                g.lines.push_back({from + unit(to - from) * gap, to + unit(to - from) * gap});
        };
        switch (c.kind) {
        case Kind::DimHorizontal:
        case Kind::DimVertical:
        case Kind::DimAligned: {
            if (!P(0, p1) || !P(1, p2))
                continue;
            WorldPoint dir, nrm;
            if (c.kind == Kind::DimHorizontal) { dir = {1, 0}; nrm = {0, 1}; }
            else if (c.kind == Kind::DimVertical) { dir = {0, 1}; nrm = {-1, 0}; }
            else { dir = unit(p2 - p1); nrm = perp(dir); }
            const WorldPoint mid = midpoint(p1, p2);
            const double base = dot(mid, nrm) + c.offset;
            const WorldPoint d1 = p1 + nrm * (base - dot(p1, nrm)), d2 = p2 + nrm * (base - dot(p2, nrm));
            ext(p1, d1);
            ext(p2, d2);
            g.lines.push_back({d1, d2});
            const WorldPoint u = unit(d2 - d1);
            g.arrows.push_back({d1, std::atan2(-u.y, -u.x)});
            g.arrows.push_back({d2, std::atan2(u.y, u.x)});
            g.textPos = midpoint(d1, d2);
            double ang = std::atan2(dir.y, dir.x);
            if (ang > kPi / 2 + 1e-9) ang -= kPi;
            if (ang <= -kPi / 2 + 1e-9) ang += kPi;
            g.textAngle = ang;
            break;
        }
        case Kind::DimRadius:
        case Kind::DimDiameter: {
            WorldPoint ctr;
            double r;
            const Shape* s = look(c.curves[0].id);
            if (!s || !s->circle(ctr, r))
                continue;
            r = std::abs(r);
            const WorldPoint on = polar(ctr, r, c.offset);
            const WorldPoint from = c.kind == Kind::DimDiameter ? polar(ctr, r, c.offset + kPi) : ctr;
            g.lines.push_back({from, on});
            g.arrows.push_back({on, c.offset});
            if (c.kind == Kind::DimDiameter)
                g.arrows.push_back({from, c.offset + kPi});
            g.textPos = midpoint(midpoint(from, on), on);
            double ang = c.offset;
            while (ang > kPi / 2) ang -= kPi;
            while (ang <= -kPi / 2) ang += kPi;
            g.textAngle = ang;
            break;
        }
        case Kind::DimAngular: {
            WorldPoint ctr;
            double a0, sweep, rad;
            if (c.curves.size() == 1) {
                const Shape* s = look(c.curves[0].id);
                if (!s || s->type != EntityType::Arc)
                    continue;
                ctr = {s->v[0], s->v[1]};
                a0 = s->v[3];
                sweep = s->v[4];
                rad = std::abs(s->v[2]) + (c.offset != 0.0 ? c.offset : std::abs(s->v[2]) * 0.25);
                g.lines.push_back({polar(ctr, std::abs(s->v[2]), a0), polar(ctr, rad + gap, a0)});
                g.lines.push_back({polar(ctr, std::abs(s->v[2]), a0 + sweep), polar(ctr, rad + gap, a0 + sweep)});
            } else {
                WorldPoint a1, b1, a2, b2;
                const Shape* s0 = look(c.curves[0].id);
                const Shape* s1 = look(c.curves[1].id);
                if (!s0 || !s1 || !s0->line(c.curves[0].segment, a1, b1) || !s1->line(c.curves[1].segment, a2, b2))
                    continue;
                const WorldPoint u1 = b1 - a1, u2 = b2 - a2;
                const double den = cross(u1, u2);
                if (std::abs(den) < 1e-12)
                    continue;
                const double t = cross(a2 - a1, u2) / den;
                ctr = a1 + u1 * t;
                a0 = std::atan2(u1.y, u1.x);
                sweep = angleBetween(a1, b1, a2, b2);
                rad = c.offset != 0.0 ? std::abs(c.offset) : std::max(std::min(len(u1), len(u2)) * 0.5, gap * 6);
                // Linhas de chamada quando o arco passa além das linhas.
                const WorldPoint e1 = polar(ctr, rad, a0), e2 = polar(ctr, rad, a0 + sweep);
                const WorldPoint n1 = distance(e1, a1) < distance(e1, b1) ? a1 : b1;
                const WorldPoint n2 = distance(e2, a2) < distance(e2, b2) ? a2 : b2;
                if (distanceToSegment(e1, a1, b1) > gap)
                    ext(n1, e1);
                if (distanceToSegment(e2, a2, b2) > gap)
                    ext(n2, e2);
            }
            const int segs = std::max(8, int(std::abs(sweep) / (kPi / 36)));
            WorldPoint prev = polar(ctr, rad, a0);
            for (int k = 1; k <= segs; ++k) {
                const WorldPoint p = polar(ctr, rad, a0 + sweep * k / segs);
                g.lines.push_back({prev, p});
                prev = p;
            }
            const double sgn = sweep >= 0 ? 1.0 : -1.0;
            g.arrows.push_back({polar(ctr, rad, a0), a0 - sgn * kPi / 2});
            g.arrows.push_back({polar(ctr, rad, a0 + sweep), a0 + sweep + sgn * kPi / 2});
            g.textPos = polar(ctr, rad, a0 + sweep / 2);
            double ang = a0 + sweep / 2 - kPi / 2;
            while (ang > kPi / 2) ang -= kPi;
            while (ang <= -kPi / 2) ang += kPi;
            g.textAngle = ang;
            break;
        }
        default:
            continue;
        }
        out.push_back(std::move(g));
    }
    return out;
}

void placeDimension(Constraint& c, const std::function<EntityPtr(quint64)>& get, const WorldPoint& at)
{
    ShapeSet set;
    for (quint64 id : entityIds(c))
        if (!set.add(id, get))
            return;
    const Lookup look = set.lookup();
    WorldPoint p1, p2;
    auto P = [&](size_t k, WorldPoint& p) {
        const Shape* s = k < c.points.size() ? look(c.points[k].id) : nullptr;
        return s && s->pt(c.points[k], p);
    };
    switch (c.kind) {
    case Kind::DimHorizontal:
    case Kind::DimVertical:
    case Kind::DimAligned: {
        if (!P(0, p1) || !P(1, p2))
            return;
        const WorldPoint nrm = c.kind == Kind::DimHorizontal ? WorldPoint{0, 1}
                               : c.kind == Kind::DimVertical ? WorldPoint{-1, 0}
                                                             : perp(unit(p2 - p1));
        c.offset = dot(at - midpoint(p1, p2), nrm);
        break;
    }
    case Kind::DimRadius:
    case Kind::DimDiameter: {
        WorldPoint ctr;
        double r;
        if (const Shape* s = look(c.curves[0].id); s && s->circle(ctr, r))
            c.offset = std::atan2(at.y - ctr.y, at.x - ctr.x);
        break;
    }
    case Kind::DimAngular:
        if (c.curves.size() == 1) {
            const Shape* s = look(c.curves[0].id);
            if (s && s->type == EntityType::Arc)
                c.offset = distance(at, {s->v[0], s->v[1]}) - std::abs(s->v[2]);
        } else {
            WorldPoint a1, b1, a2, b2;
            const Shape* s0 = look(c.curves[0].id);
            const Shape* s1 = look(c.curves[1].id);
            if (s0 && s1 && s0->line(c.curves[0].segment, a1, b1) && s1->line(c.curves[1].segment, a2, b2)) {
                const WorldPoint u1 = b1 - a1, u2 = b2 - a2;
                const double den = cross(u1, u2);
                if (std::abs(den) > 1e-12)
                    c.offset = distance(at, a1 + u1 * (cross(a2 - a1, u2) / den));
            }
        }
        break;
    default:
        break;
    }
}

// ---------------------------------------------------------------- DXF (JSON)

QString toJson(const std::vector<Constraint>& list, const std::vector<UserParam>& params,
               const std::function<QString(quint64)>& handleOf)
{
    QJsonArray arr;
    for (const Constraint& c : list) {
        QJsonObject o;
        o[QStringLiteral("k")] = kindName(c.kind) + (c.kind == Kind::PointOnCurve ? QStringLiteral("_ON") : QString());
        QJsonArray pts, crv, data;
        bool ok = true;
        for (const PointRef& p : c.points) {
            const QString h = handleOf(p.id);
            ok = ok && !h.isEmpty();
            pts.append(QJsonArray{h, int(p.kind), p.index});
        }
        for (const CurveRef& k : c.curves) {
            const QString h = handleOf(k.id);
            ok = ok && !h.isEmpty();
            crv.append(QJsonArray{h, k.segment});
        }
        if (!ok)
            continue;
        for (double d : c.data)
            data.append(d);
        o[QStringLiteral("p")] = pts;
        o[QStringLiteral("c")] = crv;
        if (!data.isEmpty())
            o[QStringLiteral("d")] = data;
        if (c.sign != 1)
            o[QStringLiteral("s")] = c.sign;
        if (isDimensional(c.kind)) {
            o[QStringLiteral("n")] = c.name;
            o[QStringLiteral("e")] = c.expression;
            o[QStringLiteral("v")] = c.value;
            o[QStringLiteral("o")] = c.offset;
        }
        arr.append(o);
    }
    QJsonArray up;
    for (const UserParam& p : params)
        up.append(QJsonObject{{QStringLiteral("n"), p.name}, {QStringLiteral("e"), p.expression}, {QStringLiteral("v"), p.value}});
    QJsonObject root{{QStringLiteral("constraints"), arr}};
    if (!up.isEmpty())
        root[QStringLiteral("params")] = up;
    return QString::fromUtf8(QJsonDocument(root).toJson(QJsonDocument::Compact));
}

void fromJson(const QString& json, const std::function<quint64(const QString&)>& idOf,
              std::vector<Constraint>& list, std::vector<UserParam>& params)
{
    list.clear();
    params.clear();
    const QJsonObject root = QJsonDocument::fromJson(json.toUtf8()).object();
    static const Kind kinds[] = {Kind::Coincident, Kind::Collinear, Kind::Concentric, Kind::Fix, Kind::Parallel,
                                 Kind::Perpendicular, Kind::Horizontal, Kind::Vertical, Kind::Tangent, Kind::Symmetric,
                                 Kind::Equal, Kind::DimHorizontal, Kind::DimVertical, Kind::DimAligned, Kind::DimAngular,
                                 Kind::DimRadius, Kind::DimDiameter};
    for (const QJsonValue& v : root.value(QStringLiteral("constraints")).toArray()) {
        const QJsonObject o = v.toObject();
        Constraint c;
        const QString k = o.value(QStringLiteral("k")).toString();
        bool found = false;
        if (k == QLatin1String("GCCOINCIDENT_ON")) {
            c.kind = Kind::PointOnCurve;
            found = true;
        }
        for (Kind kind : kinds)
            if (!found && kindName(kind) == k) {
                c.kind = kind;
                found = true;
            }
        if (!found)
            continue;
        bool ok = true;
        for (const QJsonValue& p : o.value(QStringLiteral("p")).toArray()) {
            const QJsonArray a = p.toArray();
            const quint64 id = idOf(a.at(0).toString());
            ok = ok && id;
            c.points.push_back({id, PointKind(std::clamp(a.at(1).toInt(), 0, 4)), a.at(2).toInt()});
        }
        for (const QJsonValue& p : o.value(QStringLiteral("c")).toArray()) {
            const QJsonArray a = p.toArray();
            const quint64 id = idOf(a.at(0).toString());
            ok = ok && id;
            c.curves.push_back({id, a.at(1).toInt(-1)});
        }
        if (!ok)
            continue;
        for (const QJsonValue& d : o.value(QStringLiteral("d")).toArray())
            c.data.push_back(d.toDouble());
        c.sign = o.value(QStringLiteral("s")).toInt(1);
        c.name = o.value(QStringLiteral("n")).toString();
        c.expression = o.value(QStringLiteral("e")).toString();
        c.value = o.value(QStringLiteral("v")).toDouble();
        c.offset = o.value(QStringLiteral("o")).toDouble();
        list.push_back(c);
    }
    for (const QJsonValue& v : root.value(QStringLiteral("params")).toArray()) {
        const QJsonObject o = v.toObject();
        params.push_back({o.value(QStringLiteral("n")).toString(), o.value(QStringLiteral("e")).toString(),
                          o.value(QStringLiteral("v")).toDouble()});
    }
}

} // namespace gc
