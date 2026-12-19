// Geometria de BREAK, JOIN, LENGTHEN, REVERSE, PEDIT e OVERKILL, como no CAD.
// Funções puras: recebem objetos e devolvem objetos novos.
#include "Modify.h"

#include <QCoreApplication>
#include <QStringList>

#include <algorithm>
#include <cmath>

namespace modify {

namespace {

constexpr double kEps = 1e-7;

QString tr(const char* text) { return QCoreApplication::translate("Modify", text); }
double dot(const WorldPoint& a, const WorldPoint& b) { return a.x * b.x + a.y * b.y; }
double cross(const WorldPoint& a, const WorldPoint& b) { return a.x * b.y - a.y * b.x; }
WorldPoint unit(const WorldPoint& v)
{
    const double l = std::hypot(v.x, v.y);
    return l > 0.0 ? WorldPoint{v.x / l, v.y / l} : WorldPoint{};
}
double angleOf(const WorldPoint& c, const WorldPoint& p) { return std::atan2(p.y - c.y, p.x - c.x); }

template <class T>
std::shared_ptr<T> like(std::shared_ptr<T> e, const Entity& from)
{
    e->props = from.props;
    e->elevation = from.elevation;
    e->space = from.space;
    return e;
}

// Um trecho de polilinha: de a até b, com bulge (0 = reto).
struct Seg
{
    WorldPoint a, b;
    double bulge = 0.0;
};

std::vector<Seg> segsOf(const PolylineEntity& p)
{
    std::vector<Seg> out;
    for (size_t s = 0; s < p.segmentCount(); ++s)
        out.push_back({p.segmentStart(s), p.segmentEnd(s), p.bulge(s)});
    return out;
}

std::shared_ptr<PolylineEntity> fromSegs(const std::vector<Seg>& segs, bool closed, const Entity& from)
{
    if (segs.empty())
        return nullptr;
    std::vector<WorldPoint> pts;
    std::vector<double> bulges;
    for (const Seg& s : segs) {
        pts.push_back(s.a);
        bulges.push_back(s.bulge);
    }
    if (!closed)
        pts.push_back(segs.back().b);
    auto pl = like(std::make_shared<PolylineEntity>(pts, closed), from);
    for (size_t i = 0; i < bulges.size(); ++i)
        pl->setBulge(i, bulges[i]);
    return pl;
}

// Ponto do trecho no parâmetro u (0..1; arco: fração do ângulo).
WorldPoint segAt(const Seg& s, double u)
{
    if (std::abs(s.bulge) < 1e-12)
        return s.a + (s.b - s.a) * u;
    PolylineEntity tmp({s.a, s.b}, false);
    tmp.setBulge(0, s.bulge);
    WorldPoint c;
    double r = 0, a0 = 0, sw = 0;
    tmp.segmentArc(0, c, r, a0, sw);
    return {c.x + r * std::cos(a0 + sw * u), c.y + r * std::sin(a0 + sw * u)};
}

double segLength(const Seg& s)
{
    const double chord = distance(s.a, s.b);
    if (std::abs(s.bulge) < 1e-12)
        return chord;
    const double sweep = 4.0 * std::atan(std::abs(s.bulge));
    return chord / (2.0 * std::sin(sweep / 2.0)) * sweep;
}

// Pedaço do trecho entre u0 e u1.
Seg segPart(const Seg& s, double u0, double u1)
{
    Seg out{segAt(s, u0), segAt(s, u1), 0.0};
    if (std::abs(s.bulge) > 1e-12)
        out.bulge = std::tan(4.0 * std::atan(s.bulge) * (u1 - u0) / 4.0);
    return out;
}

// Parâmetro do ponto mais perto (fração 0..1 no trecho).
double segProject(const Seg& s, const WorldPoint& p)
{
    if (std::abs(s.bulge) < 1e-12) {
        const WorldPoint d = s.b - s.a;
        const double l2 = dot(d, d);
        return l2 > 0 ? std::clamp(dot(p - s.a, d) / l2, 0.0, 1.0) : 0.0;
    }
    PolylineEntity tmp({s.a, s.b}, false);
    tmp.setBulge(0, s.bulge);
    WorldPoint c;
    double r = 0, a0 = 0, sw = 0;
    tmp.segmentArc(0, c, r, a0, sw);
    const double a = angleOf(c, p);
    const double rel = sw > 0 ? normalizeAngle(a - a0) : normalizeAngle(a0 - a);
    const double u = rel / std::abs(sw);
    if (u <= 1.0)
        return u;
    return distance(p, s.a) < distance(p, s.b) ? 0.0 : 1.0;
}

// Caminho de trechos com parâmetro t em [0, n] (fechado: dá a volta).
struct Chain
{
    std::vector<Seg> segs;
    bool closed = false;
    double n() const { return double(segs.size()); }

    double project(const WorldPoint& p) const
    {
        double best = 1e300, bt = 0.0;
        for (size_t i = 0; i < segs.size(); ++i) {
            const double u = segProject(segs[i], p);
            const double d = distance(segAt(segs[i], u), p);
            if (d < best) {
                best = d;
                bt = double(i) + u;
            }
        }
        return bt;
    }

    // Trechos de t0 a t1 (t1 > t0; passa de n se fechado).
    std::vector<Seg> sub(double t0, double t1) const
    {
        std::vector<Seg> out;
        const size_t m = segs.size();
        double t = t0;
        while (t < t1 - 1e-12) {
            const double base = std::floor(t + 1e-12);
            const double end = std::min(base + 1.0, t1);
            const size_t i = size_t(base) % m;
            const Seg part = segPart(segs[i], t - base, end - base);
            if (distance(part.a, part.b) > kEps)
                out.push_back(part);
            t = end;
        }
        return out;
    }

    double lengthAt(double t) const
    {
        double L = 0;
        for (size_t i = 0; i < segs.size() && double(i) < t; ++i) {
            const double u = std::min(1.0, t - double(i));
            L += segLength(segs[i]) * u; // arco: fração do ângulo = fração do comprimento
        }
        return L;
    }

    double paramAtLength(double L) const
    {
        for (size_t i = 0; i < segs.size(); ++i) {
            const double l = segLength(segs[i]);
            if (L <= l || i + 1 == segs.size())
                return double(i) + (l > 0 ? std::clamp(L / l, 0.0, 1.0) : 0.0);
            L -= l;
        }
        return 0.0;
    }
};

Seg reverseSeg(const Seg& s) { return {s.b, s.a, -s.bulge}; }

std::vector<Seg> reverseSegs(const std::vector<Seg>& in)
{
    std::vector<Seg> out;
    for (auto it = in.rbegin(); it != in.rend(); ++it)
        out.push_back(reverseSeg(*it));
    return out;
}

// Linha, arco ou polilinha aberta como trechos.
bool toSegs(const Entity& e, std::vector<Seg>& out)
{
    switch (e.type()) {
    case EntityType::Line: {
        const auto& l = static_cast<const LineEntity&>(e);
        out = {{l.start, l.end, 0.0}};
        return distance(l.start, l.end) > kEps;
    }
    case EntityType::Arc: {
        const auto& a = static_cast<const ArcEntity&>(e);
        out = {{a.pointAt(a.startAngle), a.pointAt(a.startAngle + a.sweep), std::tan(a.sweep / 4.0)}};
        return true;
    }
    case EntityType::Polyline: {
        const auto& p = static_cast<const PolylineEntity&>(e);
        if (p.closed)
            return false;
        out = segsOf(p);
        return !out.empty();
    }
    default:
        if (const auto pl = curveToPolyline(e)) {
            if (pl->closed)
                return false;
            out = segsOf(*pl);
            return !out.empty();
        }
        return false;
    }
}

double signedAngle(const WorldPoint& from, const WorldPoint& to)
{
    return std::atan2(cross(from, to), dot(from, to));
}

} // namespace

// ---------------------------------------------------------------- BREAK

TrimResult breakAt(const Entity& e, const WorldPoint& p1, const WorldPoint& p2)
{
    TrimResult r;
    if (const auto pl = curveToPolyline(e))
        return breakAt(*pl, p1, p2);
    switch (e.type()) {
    case EntityType::Line: {
        const auto& l = static_cast<const LineEntity&>(e);
        const WorldPoint d = l.end - l.start;
        const double l2 = dot(d, d);
        if (l2 <= 0)
            break;
        double t1 = std::clamp(dot(p1 - l.start, d) / l2, 0.0, 1.0);
        double t2 = std::clamp(dot(p2 - l.start, d) / l2, 0.0, 1.0);
        if (t1 > t2)
            std::swap(t1, t2);
        const double len = std::sqrt(l2);
        if (t1 * len > kEps)
            r.pieces.push_back(like(std::make_shared<LineEntity>(l.start, l.start + d * t1), e));
        if ((1.0 - t2) * len > kEps)
            r.pieces.push_back(like(std::make_shared<LineEntity>(l.start + d * t2, l.end), e));
        if (r.pieces.size() == 1 && t1 == t2) {
            r.error = tr("The break point is at the end of the object.");
            return r;
        }
        r.ok = true;
        return r;
    }
    case EntityType::Arc: {
        const auto& a = static_cast<const ArcEntity&>(e);
        auto param = [&](const WorldPoint& p) {
            const double u = normalizeAngle(angleOf(a.center, p) - a.startAngle);
            if (u <= a.sweep)
                return u;
            return (u - a.sweep) < (2.0 * kPi - u) ? a.sweep : 0.0;
        };
        double u1 = param(p1), u2 = param(p2);
        if (u1 > u2)
            std::swap(u1, u2);
        if (u1 * a.radius > kEps)
            r.pieces.push_back(like(std::make_shared<ArcEntity>(a.center, a.radius, a.startAngle, u1), e));
        if ((a.sweep - u2) * a.radius > kEps)
            r.pieces.push_back(like(
                std::make_shared<ArcEntity>(a.center, a.radius, normalizeAngle(a.startAngle + u2), a.sweep - u2), e));
        r.ok = true;
        return r;
    }
    case EntityType::Circle: {
        const auto& c = static_cast<const CircleEntity&>(e);
        const double a1 = angleOf(c.center, p1), a2 = angleOf(c.center, p2);
        if (std::abs(normalizeAngle(a1 - a2)) * c.radius < kEps
            || std::abs(normalizeAngle(a1 - a2) - 2.0 * kPi) * c.radius < kEps) {
            r.error = tr("Arc cannot be full 360 degrees.");
            return r;
        }
        // Tira de p1 até p2 no sentido anti-horário: sobra de p2 até p1.
        r.pieces.push_back(like(std::make_shared<ArcEntity>(c.center, c.radius, normalizeAngle(a2),
                                                            normalizeAngle(a1 - a2)), e));
        r.ok = true;
        return r;
    }
    case EntityType::Polyline: {
        const auto& p = static_cast<const PolylineEntity&>(e);
        Chain ch{segsOf(p), p.closed && p.points.size() > 2};
        if (ch.segs.empty())
            break;
        double t1 = ch.project(p1), t2 = ch.project(p2);
        if (!ch.closed) {
            if (t1 > t2)
                std::swap(t1, t2);
            if (auto a = fromSegs(ch.sub(0.0, t1), false, e))
                r.pieces.push_back(a);
            if (auto b = fromSegs(ch.sub(t2, ch.n()), false, e))
                r.pieces.push_back(b);
            if (r.pieces.size() == 1 && t1 == t2) {
                r.error = tr("The break point is at the end of the object.");
                return r;
            }
            r.ok = true;
            return r;
        }
        if (std::abs(t1 - t2) < 1e-9) {
            r.error = tr("A closed object needs two different break points.");
            return r;
        }
        // Tira de t1 até t2 no sentido dos vértices: sobra de t2 até t1.
        const double end = t1 > t2 ? t1 : t1 + ch.n();
        if (auto a = fromSegs(ch.sub(t2, end), false, e))
            r.pieces.push_back(a);
        r.ok = true;
        return r;
    }
    default:
        break;
    }
    r.error = tr("This object cannot be broken (use lines, polylines, circles, arcs, ellipses or splines).");
    return r;
}

// ---------------------------------------------------------------- JOIN

JoinResult join(const std::vector<const Entity*>& list)
{
    JoinResult res;
    if (list.empty() || !list[0])
        return res;
    const Entity& src = *list[0];
    const double tol = 1e-6;

    // Linhas na mesma reta: uma linha só (pode ter espaço entre elas, como no CAD).
    if (src.type() == EntityType::Line) {
        const auto& l0 = static_cast<const LineEntity&>(src);
        const WorldPoint u = unit(l0.end - l0.start);
        double lo = 0.0, hi = dot(l0.end - l0.start, u);
        res.used = {0};
        for (size_t i = 1; i < list.size(); ++i) {
            if (!list[i] || list[i]->type() != EntityType::Line)
                continue;
            const auto& l = static_cast<const LineEntity&>(*list[i]);
            if (std::abs(cross(u, l.start - l0.start)) > tol || std::abs(cross(u, l.end - l0.start)) > tol)
                continue;
            const double a = dot(l.start - l0.start, u), b = dot(l.end - l0.start, u);
            lo = std::min({lo, a, b});
            hi = std::max({hi, a, b});
            res.used.push_back(i);
        }
        if (res.used.size() > 1) {
            res.joined = like(std::make_shared<LineEntity>(l0.start + u * lo, l0.start + u * hi), src);
            res.ok = true;
            return res;
        }
    }
    // Arcos do mesmo círculo: um arco (no sentido anti-horário a partir da origem).
    if (src.type() == EntityType::Arc) {
        const auto& a0 = static_cast<const ArcEntity&>(src);
        double end = a0.sweep;
        res.used = {0};
        for (size_t i = 1; i < list.size(); ++i) {
            if (!list[i] || list[i]->type() != EntityType::Arc)
                continue;
            const auto& a = static_cast<const ArcEntity&>(*list[i]);
            if (distance(a.center, a0.center) > tol || std::abs(a.radius - a0.radius) > tol)
                continue;
            end = std::max(end, normalizeAngle(a.startAngle - a0.startAngle) + a.sweep);
            res.used.push_back(i);
        }
        if (res.used.size() > 1) {
            if (end >= 2.0 * kPi - 1e-9)
                res.joined = like(std::make_shared<CircleEntity>(a0.center, a0.radius), src);
            else
                res.joined = like(std::make_shared<ArcEntity>(a0.center, a0.radius, a0.startAngle, end), src);
            res.ok = true;
            return res;
        }
    }

    // O resto: uma polilinha seguindo as pontas que se tocam.
    std::vector<Seg> chain;
    if (!toSegs(src, chain)) {
        res.error = tr("The source object cannot be joined (closed objects cannot be joined).");
        return res;
    }
    res.used = {0};
    std::vector<std::vector<Seg>> others(list.size());
    std::vector<bool> ok(list.size(), false);
    for (size_t i = 1; i < list.size(); ++i)
        ok[i] = list[i] && toSegs(*list[i], others[i]);
    bool grew = true;
    while (grew) {
        grew = false;
        for (size_t i = 1; i < list.size(); ++i) {
            if (!ok[i])
                continue;
            const auto& s = others[i];
            const WorldPoint head = chain.front().a, tail = chain.back().b;
            if (distance(tail, s.front().a) < tol) {
                chain.insert(chain.end(), s.begin(), s.end());
            } else if (distance(tail, s.back().b) < tol) {
                const auto rs = reverseSegs(s);
                chain.insert(chain.end(), rs.begin(), rs.end());
            } else if (distance(head, s.back().b) < tol) {
                chain.insert(chain.begin(), s.begin(), s.end());
            } else if (distance(head, s.front().a) < tol) {
                const auto rs = reverseSegs(s);
                chain.insert(chain.begin(), rs.begin(), rs.end());
            } else {
                continue;
            }
            ok[i] = false;
            res.used.push_back(i);
            grew = true;
        }
    }
    if (res.used.size() < 2) {
        res.error = tr("No objects were joined (the ends must touch).");
        return res;
    }
    bool closed = chain.size() > 2 && distance(chain.front().a, chain.back().b) < tol;
    res.joined = fromSegs(chain, closed, src);
    res.ok = res.joined != nullptr;
    return res;
}

// ---------------------------------------------------------------- LENGTHEN

double curveLength(const Entity& e)
{
    switch (e.type()) {
    case EntityType::Line: {
        const auto& l = static_cast<const LineEntity&>(e);
        return distance(l.start, l.end);
    }
    case EntityType::Arc: {
        const auto& a = static_cast<const ArcEntity&>(e);
        return a.radius * a.sweep;
    }
    case EntityType::Circle: return 2.0 * kPi * static_cast<const CircleEntity&>(e).radius;
    case EntityType::Polyline: return static_cast<const PolylineEntity&>(e).length();
    case EntityType::Ellipse: return static_cast<const EllipseEntity&>(e).length();
    case EntityType::Spline: return static_cast<const SplineEntity&>(e).length();
    default: return -1.0;
    }
}

std::shared_ptr<Entity> lengthen(const Entity& e, const WorldPoint& pick, double delta, QString* error)
{
    auto fail = [&](const QString& msg) -> std::shared_ptr<Entity> {
        if (error)
            *error = msg;
        return nullptr;
    };
    const double L = curveLength(e);
    if (L >= 0 && L + delta <= kEps)
        return fail(tr("The new length must be greater than zero."));
    switch (e.type()) {
    case EntityType::Line: {
        const auto& l = static_cast<const LineEntity&>(e);
        auto out = std::static_pointer_cast<LineEntity>(l.clone());
        const WorldPoint u = unit(l.end - l.start);
        if (distance(pick, l.end) <= distance(pick, l.start))
            out->end = l.end + u * delta;
        else
            out->start = l.start - u * delta;
        return out;
    }
    case EntityType::Arc: {
        const auto& a = static_cast<const ArcEntity&>(e);
        return lengthenAngle(e, pick, delta / a.radius, error);
    }
    case EntityType::Polyline: {
        const auto& p = static_cast<const PolylineEntity&>(e);
        if (p.closed)
            return fail(tr("A closed polyline cannot be lengthened."));
        std::vector<Seg> segs = segsOf(p);
        if (segs.empty())
            break;
        const bool atStart = distance(pick, segs.front().a) < distance(pick, segs.back().b);
        if (atStart)
            segs = reverseSegs(segs);
        Chain ch{segs, false};
        if (delta < 0) {
            segs = ch.sub(0.0, ch.paramAtLength(L + delta));
        } else {
            Seg& last = segs.back();
            if (std::abs(last.bulge) < 1e-12) {
                last.b = last.b + unit(last.b - last.a) * delta;
            } else {
                const double sweep = 4.0 * std::atan(last.bulge);
                const double len = segLength(last);
                const double r = len / std::abs(sweep);
                const double ns = sweep + (sweep > 0 ? 1 : -1) * delta / r;
                if (std::abs(ns) >= 2.0 * kPi)
                    return fail(tr("The arc would be longer than a full circle."));
                // Mesmo centro: gira o fim.
                PolylineEntity tmp({last.a, last.b}, false);
                tmp.setBulge(0, last.bulge);
                WorldPoint c;
                double rr = 0, a0 = 0, sw = 0;
                tmp.segmentArc(0, c, rr, a0, sw);
                last.b = {c.x + rr * std::cos(a0 + ns), c.y + rr * std::sin(a0 + ns)};
                last.bulge = std::tan(ns / 4.0);
            }
        }
        if (atStart)
            segs = reverseSegs(segs);
        return fromSegs(segs, false, e);
    }
    default:
        break;
    }
    return fail(tr("This object cannot be lengthened (use lines, arcs or open polylines)."));
}

std::shared_ptr<Entity> lengthenAngle(const Entity& e, const WorldPoint& pick, double deltaAngle, QString* error)
{
    if (e.type() != EntityType::Arc) {
        if (error)
            *error = tr("The Angle option works only on arcs.");
        return nullptr;
    }
    const auto& a = static_cast<const ArcEntity&>(e);
    const double ns = a.sweep + deltaAngle;
    if (ns <= 1e-9 || ns >= 2.0 * kPi) {
        if (error)
            *error = tr("The arc angle must stay between 0 and 360 degrees.");
        return nullptr;
    }
    auto out = std::static_pointer_cast<ArcEntity>(a.clone());
    const WorldPoint s = a.pointAt(a.startAngle), f = a.pointAt(a.startAngle + a.sweep);
    if (distance(pick, f) <= distance(pick, s)) {
        out->sweep = ns;
    } else {
        out->startAngle = normalizeAngle(a.startAngle - deltaAngle);
        out->sweep = ns;
    }
    return out;
}

// ---------------------------------------------------------------- REVERSE

std::shared_ptr<Entity> reversed(const Entity& e)
{
    switch (e.type()) {
    case EntityType::Line: {
        auto out = std::static_pointer_cast<LineEntity>(e.clone());
        std::swap(out->start, out->end);
        return out;
    }
    case EntityType::Polyline: {
        const auto& p = static_cast<const PolylineEntity&>(e);
        return fromSegs(reverseSegs(segsOf(p)), p.closed && p.points.size() > 2, e);
    }
    case EntityType::Spline: {
        auto out = std::static_pointer_cast<SplineEntity>(e.clone());
        std::reverse(out->control.begin(), out->control.end());
        std::reverse(out->weights.begin(), out->weights.end());
        std::reverse(out->fit.begin(), out->fit.end());
        if (!out->knots.empty()) {
            const double lo = out->knots.front(), hi = out->knots.back();
            std::vector<double> k;
            for (auto it = out->knots.rbegin(); it != out->knots.rend(); ++it)
                k.push_back(lo + hi - *it);
            out->knots = k;
        }
        return out;
    }
    default:
        return nullptr;
    }
}

// ---------------------------------------------------------------- PEDIT

std::shared_ptr<PolylineEntity> asPolyline(const Entity& e)
{
    if (e.type() == EntityType::Polyline)
        return std::static_pointer_cast<PolylineEntity>(e.clone());
    std::vector<Seg> segs;
    if ((e.type() == EntityType::Line || e.type() == EntityType::Arc) && toSegs(e, segs))
        return fromSegs(segs, false, e);
    return nullptr;
}

std::shared_ptr<PolylineEntity> fitPolyline(const PolylineEntity& p)
{
    const bool closed = p.closed && p.points.size() > 2;
    std::vector<WorldPoint> v;
    for (const WorldPoint& q : p.points)
        if (v.empty() || distance(v.back(), q) > kEps)
            v.push_back(q);
    if (closed && v.size() > 1 && distance(v.front(), v.back()) <= kEps)
        v.pop_back();
    const size_t n = v.size();
    if (n < 3)
        return std::static_pointer_cast<PolylineEntity>(p.clone());
    // Tangente em cada vértice (média das direções vizinhas).
    std::vector<WorldPoint> t(n);
    for (size_t i = 0; i < n; ++i) {
        if (closed || (i > 0 && i + 1 < n))
            t[i] = unit(v[(i + 1) % n] - v[(i + n - 1) % n]);
    }
    if (!closed) {
        const WorldPoint c0 = unit(v[1] - v[0]);
        t[0] = unit(c0 * (2.0 * dot(c0, t[1])) - t[1]);
        const WorldPoint c1 = unit(v[n - 1] - v[n - 2]);
        t[n - 1] = unit(c1 * (2.0 * dot(c1, t[n - 2])) - t[n - 2]);
    }
    // Cada trecho vira dois arcos que seguem as tangentes (biarco).
    std::vector<Seg> segs;
    const size_t count = closed ? n : n - 1;
    for (size_t i = 0; i < count; ++i) {
        const WorldPoint p0 = v[i], p1 = v[(i + 1) % n], t0 = t[i], t1 = t[(i + 1) % n];
        const WorldPoint d = p1 - p0;
        const WorldPoint tt = t0 + t1;
        const double denom = 2.0 * (1.0 - dot(t0, t1));
        double k;
        if (std::abs(denom) < 1e-9) {
            const double vt = dot(d, t1);
            k = std::abs(vt) > 1e-12 ? dot(d, d) / (4.0 * vt) : distance(p0, p1) / 2.0;
        } else {
            const double vt = dot(d, tt);
            k = (-vt + std::sqrt(vt * vt + denom * dot(d, d))) / denom;
        }
        const WorldPoint j = midpoint(p0 + t0 * k, p1 - t1 * k);
        segs.push_back({p0, j, std::tan(2.0 * signedAngle(t0, j - p0) / 4.0)});
        segs.push_back({j, p1, std::tan(2.0 * signedAngle(p1 - j, t1) / 4.0)});
    }
    return fromSegs(segs, closed, p);
}

std::shared_ptr<PolylineEntity> splinePolyline(const PolylineEntity& p)
{
    const bool closed = p.closed && p.points.size() > 2;
    std::vector<WorldPoint> cv = p.points;
    if (cv.size() < 3)
        return std::static_pointer_cast<PolylineEntity>(p.clone());
    if (closed) // volta completa: repete os primeiros vértices
        for (int k = 0; k < 3; ++k)
            cv.push_back(p.points[size_t(k) % p.points.size()]);
    const auto sp = SplineEntity::fromControlPoints(cv, std::min<int>(3, int(cv.size()) - 1));
    if (!sp)
        return std::static_pointer_cast<PolylineEntity>(p.clone());
    std::vector<WorldPoint> pts = sp->evaluate(8);
    if (closed && pts.size() > 2 && distance(pts.front(), pts.back()) < 1e-6)
        pts.pop_back();
    auto out = like(std::make_shared<PolylineEntity>(pts, closed), p);
    return out;
}

// ---------------------------------------------------------------- OVERKILL

QString duplicateKey(const Entity& e, double tol)
{
    auto num = [tol](double v) { return QString::number(std::llround(v / tol)); };
    auto pt = [&](const WorldPoint& p) { return num(p.x) + QLatin1Char(',') + num(p.y); };
    QStringList k{e.typeName(), e.props.layer, QString::number(e.space), QString::number(int(e.props.color.kind)),
                  e.props.linetype, QString::number(e.props.lineweight)};
    switch (e.type()) {
    case EntityType::Point:
        k << pt(static_cast<const PointEntity&>(e).position);
        break;
    case EntityType::Line: {
        const auto& l = static_cast<const LineEntity&>(e);
        QString a = pt(l.start), b = pt(l.end);
        if (b < a)
            std::swap(a, b);
        k << a << b;
        break;
    }
    case EntityType::Circle: {
        const auto& c = static_cast<const CircleEntity&>(e);
        k << pt(c.center) << num(c.radius);
        break;
    }
    case EntityType::Arc: {
        const auto& a = static_cast<const ArcEntity&>(e);
        k << pt(a.center) << num(a.radius) << pt(a.pointAt(a.startAngle)) << pt(a.pointAt(a.startAngle + a.sweep));
        break;
    }
    case EntityType::Polyline: {
        const auto& p = static_cast<const PolylineEntity&>(e);
        QStringList fwd, back;
        for (const Seg& s : segsOf(p))
            fwd << pt(s.a) + QLatin1Char('>') + pt(s.b) + QLatin1Char(':') + QString::number(std::llround(s.bulge * 1e6));
        for (const Seg& s : reverseSegs(segsOf(p)))
            back << pt(s.a) + QLatin1Char('>') + pt(s.b) + QLatin1Char(':') + QString::number(std::llround(s.bulge * 1e6));
        if (p.closed) {
            fwd.sort();
            back.sort();
        }
        const QString a = fwd.join(QLatin1Char(';')), b = back.join(QLatin1Char(';'));
        k << (p.closed ? QStringLiteral("C") : QStringLiteral("O")) << std::min(a, b);
        break;
    }
    case EntityType::Text: {
        const auto& t = static_cast<const TextEntity&>(e);
        k << pt(t.position) << num(t.height) << QString::number(std::llround(t.angle * 1e6)) << t.text;
        break;
    }
    default:
        return QString();
    }
    k << QString::number(e.props.color.index) << QString::number(e.props.color.rgb);
    return k.join(QLatin1Char('|'));
}

} // namespace modify
