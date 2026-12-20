#include "MLeader.h"
#include "Table.h"
#include "Dimension.h"
#include "Modify.h"

#include <QCoreApplication>

#include <algorithm>
#include <cmath>

namespace modify {

namespace {

constexpr double kParamEps = 1e-9;  // parâmetros (0..1, ângulos)
constexpr double kDistEps = 1e-7;   // metros

QString tr(const char* text) { return QCoreApplication::translate("Modify", text); }

double cross(const WorldPoint& a, const WorldPoint& b) { return a.x * b.y - a.y * b.x; }
double dot(const WorldPoint& a, const WorldPoint& b) { return a.x * b.x + a.y * b.y; }
double length(const WorldPoint& v) { return std::hypot(v.x, v.y); }
WorldPoint unit(const WorldPoint& v)
{
    const double l = length(v);
    return l > 0.0 ? WorldPoint{v.x / l, v.y / l} : WorldPoint{};
}
double angleOf(const WorldPoint& c, const WorldPoint& p) { return std::atan2(p.y - c.y, p.x - c.x); }

Prim segPrim(const WorldPoint& a, const WorldPoint& b)
{
    Prim p;
    p.a = a;
    p.b = b;
    return p;
}

Prim arcPrim(const WorldPoint& c, double r, double start, double sweep)
{
    Prim p;
    p.isArc = true;
    p.c = c;
    p.r = r;
    p.start = start;
    p.sweep = sweep;
    return p;
}

bool isFull(const Prim& p) { return p.sweep >= 2.0 * kPi - 1e-12; }

// O ponto (que já está sobre o suporte de q) está dentro de q?
bool onPrim(const Prim& q, const WorldPoint& x)
{
    if (!q.isArc) {
        const WorldPoint d = q.b - q.a;
        const double len2 = dot(d, d);
        if (len2 <= 0.0)
            return distance(x, q.a) < kDistEps;
        const double t = dot(x - q.a, d) / len2;
        const double tol = kDistEps / std::sqrt(len2);
        return t >= -tol && t <= 1.0 + tol;
    }
    if (isFull(q))
        return true;
    const double u = normalizeAngle(angleOf(q.c, x) - q.start);
    const double tol = q.r > 0.0 ? kDistEps / q.r : 0.0;
    return u <= q.sweep + tol || u >= 2.0 * kPi - tol;
}

// Pontos do suporte de p (reta infinita ou círculo completo) que estão sobre q.
std::vector<WorldPoint> carrierHits(const Prim& p, const Prim& q)
{
    std::vector<WorldPoint> raw;
    // Trabalha relativo a uma origem local: coordenadas UTM são grandes.
    const WorldPoint o = p.isArc ? p.c : p.a;
    auto rel = [&](const WorldPoint& v) { return v - o; };

    auto lineCircle = [&](const WorldPoint& la, const WorldPoint& ld, const WorldPoint& c, double r) {
        const WorldPoint f = la - c;
        const double a = dot(ld, ld);
        if (a <= 0.0)
            return;
        const double b = 2.0 * dot(f, ld);
        const double cc = dot(f, f) - r * r;
        double disc = b * b - 4.0 * a * cc;
        const double tol = 4.0 * a * (2.0 * r * kDistEps);
        if (disc < -tol)
            return;
        disc = std::max(disc, 0.0);
        const double sq = std::sqrt(disc);
        const double t1 = (-b - sq) / (2.0 * a);
        raw.push_back(la + ld * t1);
        if (sq > 1e-15) {
            const double t2 = (-b + sq) / (2.0 * a);
            raw.push_back(la + ld * t2);
        }
    };

    if (!p.isArc && !q.isArc) {
        const WorldPoint pa = rel(p.a), pd = p.b - p.a;
        const WorldPoint qa = rel(q.a), qd = q.b - q.a;
        const double den = cross(pd, qd);
        if (std::abs(den) <= 1e-12 * length(pd) * length(qd))
            return {};
        const double t = cross(qa - pa, qd) / den;
        raw.push_back(pa + pd * t);
    } else if (!p.isArc && q.isArc) {
        lineCircle(rel(p.a), p.b - p.a, rel(q.c), q.r);
    } else if (p.isArc && !q.isArc) {
        lineCircle(rel(q.a), q.b - q.a, rel(p.c), p.r);
    } else {
        const WorldPoint c1 = rel(p.c), c2 = rel(q.c);
        const double d = distance(c1, c2);
        if (d < kDistEps || d > p.r + q.r + kDistEps || d < std::abs(p.r - q.r) - kDistEps)
            return {};
        const double a = (p.r * p.r - q.r * q.r + d * d) / (2.0 * d);
        const double h = std::sqrt(std::max(p.r * p.r - a * a, 0.0));
        const WorldPoint u = (c2 - c1) * (1.0 / d);
        const WorldPoint m = c1 + u * a;
        raw.push_back(m + WorldPoint{-u.y, u.x} * h);
        if (h > 1e-12)
            raw.push_back(m - WorldPoint{-u.y, u.x} * h);
    }

    std::vector<WorldPoint> out;
    for (const WorldPoint& r : raw) {
        const WorldPoint x = r + o;
        if (onPrim(q, x))
            out.push_back(x);
    }
    return out;
}

// Copia o objeto (mantém layer, cor...) com outra geometria.
template <class T>
std::shared_ptr<T> withProps(std::shared_ptr<T> e, const Entity& from)
{
    e->props = from.props;
    return e;
}

void dedupe(std::vector<double>& v, double eps)
{
    std::sort(v.begin(), v.end());
    v.erase(std::unique(v.begin(), v.end(), [eps](double a, double b) { return std::abs(a - b) <= eps; }), v.end());
}

// Polilinha como caminho: vértices (fechada repete o primeiro no fim) e comprimentos acumulados.
struct Path
{
    std::vector<WorldPoint> pts;
    std::vector<double> cum;
    double total() const { return cum.empty() ? 0.0 : cum.back(); }

    explicit Path(const PolylineEntity& p)
    {
        for (const WorldPoint& q : p.points)
            if (pts.empty() || distance(pts.back(), q) > 0.0)
                pts.push_back(q);
        if (p.closed && pts.size() > 2 && distance(pts.back(), pts.front()) > 0.0)
            pts.push_back(pts.front());
        cum.push_back(0.0);
        for (size_t i = 1; i < pts.size(); ++i)
            cum.push_back(cum.back() + distance(pts[i - 1], pts[i]));
    }

    WorldPoint at(double s) const
    {
        if (pts.size() < 2)
            return pts.empty() ? WorldPoint{} : pts.front();
        s = std::clamp(s, 0.0, total());
        const size_t i = std::min(size_t(std::upper_bound(cum.begin(), cum.end(), s) - cum.begin()), pts.size() - 1);
        const size_t k = i == 0 ? 0 : i - 1;
        const double len = cum[k + 1] - cum[k];
        const double t = len > 0.0 ? (s - cum[k]) / len : 0.0;
        return pts[k] + (pts[k + 1] - pts[k]) * t;
    }

    double project(const WorldPoint& p) const
    {
        double best = 1e300, bestS = 0.0;
        for (size_t i = 0; i + 1 < pts.size(); ++i) {
            const WorldPoint q = closestOnSegment(p, pts[i], pts[i + 1]);
            const double d = distance(p, q);
            if (d < best) {
                best = d;
                bestS = cum[i] + distance(pts[i], q);
            }
        }
        return bestS;
    }

    // Trecho de s0 a s1 (s1 pode passar do fim se o caminho for fechado).
    std::vector<WorldPoint> sub(double s0, double s1, bool cyclic) const
    {
        std::vector<WorldPoint> out;
        const double L = total();
        auto pointAt = [&](double s) { return at(cyclic ? std::fmod(s, L) : s); };
        out.push_back(pointAt(s0));
        const int laps = cyclic ? 2 : 1;
        for (int lap = 0; lap < laps; ++lap)
            for (size_t i = 1; i + (lap == 0 ? 0 : 0) < pts.size(); ++i) {
                const double s = cum[i] + lap * L;
                if (s > s0 + kDistEps && s < s1 - kDistEps)
                    out.push_back(pts[i]);
            }
        out.push_back(pointAt(s1));
        return out;
    }
};

std::shared_ptr<PolylineEntity> makePolyline(std::vector<WorldPoint> pts, const Entity& from)
{
    std::vector<WorldPoint> clean;
    for (const WorldPoint& p : pts)
        if (clean.empty() || distance(clean.back(), p) > kDistEps)
            clean.push_back(p);
    if (clean.size() < 2)
        return nullptr;
    return withProps(std::make_shared<PolylineEntity>(std::move(clean), false), from);
}

} // namespace

// ---------------------------------------------------------------- curvas livres

namespace {
// Elipse e spline: os comandos de modificar trabalham numa polilinha bem dividida
// (o resultado vira polilinha, como acontece em muitos casos no CAD).
std::shared_ptr<PolylineEntity> curveAsPolyline(const Entity& e)
{
    if (e.type() != EntityType::Ellipse && e.type() != EntityType::Spline)
        return nullptr;
    std::vector<Segment> segs;
    const Box b = e.bounds(1.0);
    const double size = std::max({b.maxX - b.minX, b.maxY - b.minY, 1e-6});
    e.segments(segs, 2000.0 / size);
    std::vector<WorldPoint> pts;
    for (const Segment& sg : segs) {
        if (pts.empty())
            pts.push_back(sg.a);
        pts.push_back(sg.b);
    }
    bool closed = pts.size() > 3 && distance(pts.front(), pts.back()) < 1e-9;
    if (closed)
        pts.pop_back();
    if (pts.size() < 2)
        return nullptr;
    auto pl = std::make_shared<PolylineEntity>(pts, closed);
    pl->props = e.props;
    pl->elevation = e.elevation;
    pl->space = e.space;
    return pl;
}
} // namespace

std::shared_ptr<PolylineEntity> curveToPolyline(const Entity& e) { return curveAsPolyline(e); }

// ---------------------------------------------------------------- arestas

void primitives(const Entity& e, std::vector<Prim>& out, double pixelsPerMeter)
{
    switch (e.type()) {
    case EntityType::Line: {
        const auto& l = static_cast<const LineEntity&>(e);
        out.push_back(segPrim(l.start, l.end));
        break;
    }
    case EntityType::Polyline: {
        const PolylineEntity p = static_cast<const PolylineEntity&>(e).flattened();
        const size_t n = p.points.size();
        for (size_t i = 0; i + 1 < n; ++i)
            out.push_back(segPrim(p.points[i], p.points[i + 1]));
        if (p.closed && n > 2)
            out.push_back(segPrim(p.points.back(), p.points.front()));
        break;
    }
    case EntityType::Circle: {
        const auto& c = static_cast<const CircleEntity&>(e);
        out.push_back(arcPrim(c.center, c.radius, 0.0, 2.0 * kPi));
        break;
    }
    case EntityType::Arc: {
        const auto& a = static_cast<const ArcEntity&>(e);
        out.push_back(arcPrim(a.center, a.radius, a.startAngle, a.sweep));
        break;
    }
    case EntityType::Point:
    case EntityType::Text:
    case EntityType::AttributeDefinition:
        break;
    default: {
        std::vector<Segment> segs;
        e.segments(segs, pixelsPerMeter);
        for (const Segment& s : segs)
            out.push_back(segPrim(s.a, s.b));
        break;
    }
    }
}

// ---------------------------------------------------------------- TRIM

TrimResult trim(const Entity& target, const WorldPoint& pick, const std::vector<Prim>& edges)
{
    if (const auto pl = curveAsPolyline(target))
        return trim(*pl, pick, edges);
    TrimResult r;
    switch (target.type()) {
    case EntityType::Line: {
        const auto& l = static_cast<const LineEntity&>(target);
        const WorldPoint d = l.end - l.start;
        const double len2 = dot(d, d);
        if (len2 <= 0.0)
            break;
        std::vector<double> cuts;
        const Prim self = segPrim(l.start, l.end);
        for (const Prim& e : edges)
            for (const WorldPoint& x : carrierHits(self, e)) {
                const double t = dot(x - l.start, d) / len2;
                if (t > kParamEps && t < 1.0 - kParamEps)
                    cuts.push_back(t);
            }
        dedupe(cuts, kParamEps);
        const double tp = std::clamp(dot(pick - l.start, d) / len2, 0.0, 1.0);
        std::optional<double> lo, hi;
        for (double t : cuts) {
            if (t < tp)
                lo = t;
            else if (!hi)
                hi = t;
        }
        if (lo)
            r.pieces.push_back(withProps(std::make_shared<LineEntity>(l.start, l.start + d * *lo), target));
        if (hi)
            r.pieces.push_back(withProps(std::make_shared<LineEntity>(l.start + d * *hi, l.end), target));
        r.ok = true;
        return r;
    }
    case EntityType::Arc: {
        const auto& a = static_cast<const ArcEntity&>(target);
        const Prim self = arcPrim(a.center, a.radius, 0.0, 2.0 * kPi);
        std::vector<double> cuts;
        for (const Prim& e : edges)
            for (const WorldPoint& x : carrierHits(self, e)) {
                const double u = normalizeAngle(angleOf(a.center, x) - a.startAngle);
                if (u > kParamEps && u < a.sweep - kParamEps)
                    cuts.push_back(u);
            }
        dedupe(cuts, kParamEps);
        double up = normalizeAngle(angleOf(a.center, pick) - a.startAngle);
        if (up > a.sweep)
            up = (up - a.sweep) < (2.0 * kPi - up) ? a.sweep : 0.0;
        std::optional<double> lo, hi;
        for (double u : cuts) {
            if (u < up)
                lo = u;
            else if (!hi)
                hi = u;
        }
        if (lo)
            r.pieces.push_back(withProps(std::make_shared<ArcEntity>(a.center, a.radius, a.startAngle, *lo), target));
        if (hi)
            r.pieces.push_back(withProps(
                std::make_shared<ArcEntity>(a.center, a.radius, normalizeAngle(a.startAngle + *hi), a.sweep - *hi),
                target));
        r.ok = true;
        return r;
    }
    case EntityType::Circle: {
        const auto& c = static_cast<const CircleEntity&>(target);
        const Prim self = arcPrim(c.center, c.radius, 0.0, 2.0 * kPi);
        std::vector<double> cuts;
        for (const Prim& e : edges)
            for (const WorldPoint& x : carrierHits(self, e))
                cuts.push_back(normalizeAngle(angleOf(c.center, x)));
        dedupe(cuts, kParamEps);
        if (cuts.size() >= 2 && cuts.back() - cuts.front() > 2.0 * kPi - kParamEps)
            cuts.pop_back(); // 0 e 2π são o mesmo ponto
        if (cuts.empty()) {
            r.ok = true; // nada cruza: apaga
            return r;
        }
        if (cuts.size() == 1) {
            r.error = tr("A circle needs two cutting edges to be trimmed.");
            return r;
        }
        const double ap = normalizeAngle(angleOf(c.center, pick));
        double ahead = 1e9, behind = 1e9, hiAngle = 0.0, loAngle = 0.0;
        for (double a : cuts) {
            const double fwd = normalizeAngle(a - ap), back = normalizeAngle(ap - a);
            if (fwd < ahead) {
                ahead = fwd;
                hiAngle = a;
            }
            if (back < behind) {
                behind = back;
                loAngle = a;
            }
        }
        r.pieces.push_back(withProps(
            std::make_shared<ArcEntity>(c.center, c.radius, hiAngle, normalizeAngle(loAngle - hiAngle)), target));
        r.ok = true;
        return r;
    }
    case EntityType::Polyline: {
        const PolylineEntity p = static_cast<const PolylineEntity&>(target).flattened();
        const Path path(p);
        const double L = path.total();
        if (path.pts.size() < 2 || L <= 0.0)
            break;
        const bool closed = p.closed && path.pts.size() > 3;
        std::vector<double> cuts;
        for (size_t i = 0; i + 1 < path.pts.size(); ++i) {
            const Prim self = segPrim(path.pts[i], path.pts[i + 1]);
            const double len = path.cum[i + 1] - path.cum[i];
            if (len <= 0.0)
                continue;
            for (const Prim& e : edges)
                for (const WorldPoint& x : carrierHits(self, e)) {
                    const double t = dot(x - path.pts[i], path.pts[i + 1] - path.pts[i]) / (len * len);
                    if (t < -kParamEps || t > 1.0 + kParamEps)
                        continue;
                    double s = path.cum[i] + std::clamp(t, 0.0, 1.0) * len;
                    if (closed) {
                        s = std::fmod(s, L);
                        cuts.push_back(s);
                    } else if (s > kDistEps && s < L - kDistEps) {
                        cuts.push_back(s);
                    }
                }
        }
        dedupe(cuts, kDistEps);
        if (closed && cuts.size() >= 2 && cuts.back() - cuts.front() > L - kDistEps)
            cuts.pop_back();
        const double sp = path.project(pick);
        if (!closed) {
            std::optional<double> lo, hi;
            for (double s : cuts) {
                if (s < sp)
                    lo = s;
                else if (!hi)
                    hi = s;
            }
            if (lo)
                if (auto e = makePolyline(path.sub(0.0, *lo, false), target))
                    r.pieces.push_back(e);
            if (hi)
                if (auto e = makePolyline(path.sub(*hi, L, false), target))
                    r.pieces.push_back(e);
            r.ok = true;
            return r;
        }
        if (cuts.empty()) {
            r.ok = true;
            return r;
        }
        if (cuts.size() == 1) {
            r.error = tr("A closed polyline needs two cutting edges to be trimmed.");
            return r;
        }
        double ahead = 1e300, behind = 1e300, hi = 0.0, lo = 0.0;
        for (double s : cuts) {
            const double fwd = std::fmod(s - sp + 2.0 * L, L), back = std::fmod(sp - s + 2.0 * L, L);
            if (fwd < ahead) {
                ahead = fwd;
                hi = s;
            }
            if (back < behind) {
                behind = back;
                lo = s;
            }
        }
        const double span = std::fmod(lo - hi + 2.0 * L, L);
        if (auto e = makePolyline(path.sub(hi, hi + span, true), target))
            r.pieces.push_back(e);
        r.ok = true;
        return r;
    }
    default:
        break;
    }
    r.error = tr("This object cannot be trimmed (use lines, polylines, circles or arcs).");
    return r;
}

// ---------------------------------------------------------------- EXTEND

std::shared_ptr<Entity> extend(const Entity& target, const WorldPoint& pick, const std::vector<Prim>& edges)
{
    if (const auto pl = curveAsPolyline(target))
        return extend(*pl, pick, edges);
    // Ponta de uma reta: o primeiro limite depois dela, seguindo a direção dir.
    auto rayHit = [&](const WorldPoint& from, const WorldPoint& dir) -> std::optional<WorldPoint> {
        const Prim ray = segPrim(from, from + dir);
        const double len2 = dot(dir, dir);
        std::optional<double> best;
        for (const Prim& e : edges)
            for (const WorldPoint& x : carrierHits(ray, e)) {
                const double t = dot(x - from, dir) / len2;
                if (t * std::sqrt(len2) > kDistEps && (!best || t < *best))
                    best = t;
            }
        if (!best)
            return std::nullopt;
        return from + dir * *best;
    };

    switch (target.type()) {
    case EntityType::Line: {
        const auto& l = static_cast<const LineEntity&>(target);
        const WorldPoint d = l.end - l.start;
        if (dot(d, d) <= 0.0)
            return nullptr;
        const bool atEnd = dot(pick - l.start, d) / dot(d, d) >= 0.5;
        auto copy = std::static_pointer_cast<LineEntity>(target.clone());
        if (atEnd) {
            const auto x = rayHit(l.end, d);
            if (!x)
                return nullptr;
            copy->end = *x;
        } else {
            const auto x = rayHit(l.start, d * -1.0);
            if (!x)
                return nullptr;
            copy->start = *x;
        }
        return copy;
    }
    case EntityType::Polyline: {
        const PolylineEntity p = static_cast<const PolylineEntity&>(target).flattened();
        if (p.closed || p.points.size() < 2)
            return nullptr;
        const Path path(p);
        const bool atEnd = path.project(pick) >= path.total() / 2.0;
        auto copy = std::make_shared<PolylineEntity>(p);
        const size_t n = p.points.size();
        if (atEnd) {
            const auto x = rayHit(p.points[n - 1], p.points[n - 1] - p.points[n - 2]);
            if (!x)
                return nullptr;
            copy->points[n - 1] = *x;
        } else {
            const auto x = rayHit(p.points[0], p.points[0] - p.points[1]);
            if (!x)
                return nullptr;
            copy->points[0] = *x;
        }
        return copy;
    }
    case EntityType::Arc: {
        const auto& a = static_cast<const ArcEntity&>(target);
        const Prim full = arcPrim(a.center, a.radius, 0.0, 2.0 * kPi);
        double up = normalizeAngle(angleOf(a.center, pick) - a.startAngle);
        if (up > a.sweep)
            up = (up - a.sweep) < (2.0 * kPi - up) ? a.sweep : 0.0;
        const bool atEnd = up >= a.sweep / 2.0;
        std::optional<double> best;
        for (const Prim& e : edges)
            for (const WorldPoint& x : carrierHits(full, e)) {
                const double ang = angleOf(a.center, x);
                const double delta = atEnd ? normalizeAngle(ang - (a.startAngle + a.sweep))
                                           : normalizeAngle(a.startAngle - ang);
                if (delta > kParamEps && a.sweep + delta < 2.0 * kPi - kParamEps && (!best || delta < *best))
                    best = delta;
            }
        if (!best)
            return nullptr;
        auto copy = std::static_pointer_cast<ArcEntity>(target.clone());
        if (!atEnd)
            copy->startAngle = normalizeAngle(a.startAngle - *best);
        copy->sweep = a.sweep + *best;
        return copy;
    }
    default:
        return nullptr;
    }
}

// ---------------------------------------------------------------- OFFSET

double offsetDistance(const Entity& e, const WorldPoint& through)
{
    if (const auto pl = curveAsPolyline(e))
        return offsetDistance(*pl, through);
    switch (e.type()) {
    case EntityType::Line: {
        const auto& l = static_cast<const LineEntity&>(e);
        const WorldPoint u = unit(l.end - l.start);
        return std::abs(cross(u, through - l.start));
    }
    case EntityType::Circle: {
        const auto& c = static_cast<const CircleEntity&>(e);
        return std::abs(distance(c.center, through) - c.radius);
    }
    case EntityType::Arc: {
        const auto& a = static_cast<const ArcEntity&>(e);
        return std::abs(distance(a.center, through) - a.radius);
    }
    case EntityType::Polyline: {
        const PolylineEntity p = static_cast<const PolylineEntity&>(e).flattened();
        double best = 1e300;
        const size_t n = p.points.size();
        for (size_t i = 0; i + 1 < n; ++i)
            best = std::min(best, distanceToSegment(through, p.points[i], p.points[i + 1]));
        if (p.closed && n > 2)
            best = std::min(best, distanceToSegment(through, p.points.back(), p.points.front()));
        return best < 1e300 ? best : -1.0;
    }
    default:
        return -1.0;
    }
}

std::shared_ptr<Entity> offset(const Entity& e, double dist, const WorldPoint& side)
{
    if (dist <= 0.0)
        return nullptr;
    if (e.type() == EntityType::XLine) {
        const auto& x = static_cast<const XLineEntity&>(e);
        const double s = cross(x.dir, side - x.base);
        if (std::abs(s) < kDistEps)
            return nullptr;
        auto copy = std::static_pointer_cast<XLineEntity>(e.clone());
        copy->base = x.base + WorldPoint{-x.dir.y, x.dir.x} * (s > 0.0 ? dist : -dist);
        return copy;
    }
    if (const auto pl = curveAsPolyline(e))
        return offset(*pl, dist, side);
    switch (e.type()) {
    case EntityType::Line: {
        const auto& l = static_cast<const LineEntity&>(e);
        const WorldPoint u = unit(l.end - l.start);
        const double s = cross(u, side - l.start);
        if (length(u) == 0.0 || std::abs(s) < kDistEps)
            return nullptr;
        const WorldPoint n = WorldPoint{-u.y, u.x} * (s > 0.0 ? dist : -dist);
        auto copy = std::static_pointer_cast<LineEntity>(e.clone());
        copy->start = l.start + n;
        copy->end = l.end + n;
        return copy;
    }
    case EntityType::Circle: {
        const auto& c = static_cast<const CircleEntity&>(e);
        const double r = distance(side, c.center) > c.radius ? c.radius + dist : c.radius - dist;
        if (r <= kDistEps)
            return nullptr;
        auto copy = std::static_pointer_cast<CircleEntity>(e.clone());
        copy->radius = r;
        return copy;
    }
    case EntityType::Arc: {
        const auto& a = static_cast<const ArcEntity&>(e);
        const double r = distance(side, a.center) > a.radius ? a.radius + dist : a.radius - dist;
        if (r <= kDistEps)
            return nullptr;
        auto copy = std::static_pointer_cast<ArcEntity>(e.clone());
        copy->radius = r;
        return copy;
    }
    case EntityType::Polyline: {
        const PolylineEntity p = static_cast<const PolylineEntity&>(e).flattened();
        std::vector<WorldPoint> pts;
        for (const WorldPoint& q : p.points)
            if (pts.empty() || distance(pts.back(), q) > kDistEps)
                pts.push_back(q);
        bool closed = p.closed;
        if (closed && pts.size() > 2 && distance(pts.back(), pts.front()) <= kDistEps)
            pts.pop_back();
        if (pts.size() < 3)
            closed = false;
        const size_t n = pts.size();
        if (n < 2)
            return nullptr;
        const size_t segs = closed ? n : n - 1;
        // Lado: pelo segmento mais perto do ponto.
        size_t k = 0;
        double best = 1e300;
        for (size_t i = 0; i < segs; ++i) {
            const double d = distanceToSegment(side, pts[i], pts[(i + 1) % n]);
            if (d < best) {
                best = d;
                k = i;
            }
        }
        const double s = cross(unit(pts[(k + 1) % n] - pts[k]), side - pts[k]);
        if (std::abs(s) < kDistEps)
            return nullptr;
        const double off = s > 0.0 ? dist : -dist;
        std::vector<WorldPoint> dirs(segs), bases(segs);
        for (size_t i = 0; i < segs; ++i) {
            const WorldPoint u = unit(pts[(i + 1) % n] - pts[i]);
            dirs[i] = u;
            bases[i] = pts[i] + WorldPoint{-u.y, u.x} * off;
        }
        auto join = [&](size_t prev, size_t next, const WorldPoint& vertex) {
            const double den = cross(dirs[prev], dirs[next]);
            if (std::abs(den) < 1e-10)
                return vertex + WorldPoint{-dirs[next].y, dirs[next].x} * off;
            const double t = cross(bases[next] - bases[prev], dirs[next]) / den;
            return bases[prev] + dirs[prev] * t;
        };
        std::vector<WorldPoint> out;
        for (size_t j = 0; j < n; ++j) {
            if (!closed && j == 0)
                out.push_back(bases[0]);
            else if (!closed && j == n - 1)
                out.push_back(pts[j] + WorldPoint{-dirs[segs - 1].y, dirs[segs - 1].x} * off);
            else
                out.push_back(join((j + segs - 1) % segs, j % segs, pts[j]));
        }
        auto copy = std::make_shared<PolylineEntity>(p);
        copy->points = std::move(out);
        copy->closed = closed;
        return copy;
    }
    default:
        return nullptr;
    }
}

// ---------------------------------------------------------------- FILLET / CHAMFER

// ---------------------------------------------------------------- STRETCH

std::shared_ptr<Entity> stretch(const Entity& e, const Box& w, double dx, double dy)
{
    const WorldPoint delta{dx, dy};
    auto moveIn = [&](WorldPoint& p) {
        if (w.contains(p)) {
            p = p + delta;
            return true;
        }
        return false;
    };
    switch (e.type()) {
    case EntityType::Point: {
        auto c = std::static_pointer_cast<PointEntity>(e.clone());
        return moveIn(c->position) ? c : nullptr;
    }
    case EntityType::Line: {
        auto c = std::static_pointer_cast<LineEntity>(e.clone());
        const bool a = moveIn(c->start), b = moveIn(c->end);
        return a || b ? c : nullptr;
    }
    case EntityType::Polyline: {
        auto c = std::static_pointer_cast<PolylineEntity>(e.clone());
        bool any = false;
        for (WorldPoint& p : c->points)
            any |= moveIn(p);
        return any ? c : nullptr;
    }
    case EntityType::Hatch: {
        auto c = std::static_pointer_cast<HatchEntity>(e.clone());
        bool any = false;
        for (auto& loop : c->loops)
            for (WorldPoint& p : loop)
                any |= moveIn(p);
        return any ? c : nullptr;
    }
    case EntityType::Circle: {
        const auto& ci = static_cast<const CircleEntity&>(e);
        if (!w.contains(ci.center))
            return nullptr;
        auto c = e.clone();
        c->move(dx, dy);
        return c;
    }
    case EntityType::Arc: {
        // Arco: só se move inteiro (as duas pontas dentro da janela).
        const auto& a = static_cast<const ArcEntity&>(e);
        if (!w.contains(a.pointAt(a.startAngle)) || !w.contains(a.pointAt(a.startAngle + a.sweep)))
            return nullptr;
        auto c = e.clone();
        c->move(dx, dy);
        return c;
    }
    case EntityType::Text:
    case EntityType::AttributeDefinition:
    case EntityType::BlockReference: {
        const WorldPoint pos = e.type() == EntityType::Text ? static_cast<const TextEntity&>(e).position
                               : e.type() == EntityType::BlockReference
                                   ? static_cast<const BlockReference&>(e).position
                                   : static_cast<const AttributeDefinition&>(e).position;
        if (!w.contains(pos))
            return nullptr;
        auto c = e.clone();
        c->move(dx, dy);
        return c;
    }
    case EntityType::Dimension: {
        // Cota: os pontos de definição dentro da janela andam (a medida muda).
        auto c = std::static_pointer_cast<DimensionEntity>(e.clone());
        bool any = false;
        const WorldPoint d{dx, dy};
        for (WorldPoint* p : {&c->p1, &c->p2, &c->p3, &c->p4, &c->linePoint, &c->textPos})
            if (w.contains(*p)) {
                *p = *p + d;
                any = true;
            }
        return any ? c : nullptr;
    }
    case EntityType::MLeader: {
        // Multileader: os vértices dentro da janela andam; o conteúdo, se o ponto dele estiver dentro.
        auto c = std::static_pointer_cast<MLeaderEntity>(e.clone());
        bool any = false;
        const WorldPoint d{dx, dy};
        for (auto& pts : c->leaders)
            for (WorldPoint& p : pts)
                if (w.contains(p)) {
                    p = p + d;
                    any = true;
                }
        if (w.contains(c->contentPoint)) {
            c->moveContent(c->contentPoint + d);
            any = true;
        }
        return any ? c : nullptr;
    }
    case EntityType::Table: {
        // Tabela: anda se o canto de inserção estiver dentro da janela.
        if (!w.contains(static_cast<const TableEntity&>(e).position))
            return nullptr;
        auto c = e.clone();
        c->move(dx, dy);
        return c;
    }
    }
    return nullptr;
}

} // namespace modify
