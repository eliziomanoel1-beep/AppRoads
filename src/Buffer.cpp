#include "Buffer.h"

#include "Entity.h"

#include <QPainterPath>
#include <QPolygonF>

#include <algorithm>
#include <cmath>

namespace {

constexpr double kPi = 3.14159265358979323846;

struct Chain {
    std::vector<WorldPoint> pts;
    bool closed = false;
};

double signedArea(const QPolygonF& p)
{
    double a = 0;
    for (int i = 0, n = int(p.size()); i < n; ++i) {
        const QPointF& u = p[i];
        const QPointF& v = p[(i + 1) % n];
        a += u.x() * v.y() - v.x() * u.y();
    }
    return a / 2.0;
}

// Todos os pedaços no mesmo sentido (anti-horário): com o preenchimento "winding",
// a união é tudo o que tiver contagem diferente de zero.
void addCcw(QPainterPath& path, QPolygonF poly)
{
    if (poly.size() < 3)
        return;
    if (signedArea(poly) < 0)
        std::reverse(poly.begin(), poly.end());
    poly.append(poly.first());
    path.addPolygon(poly);
    path.closeSubpath();
}

QPolygonF circle(QPointF c, double r, int segments)
{
    const int n = std::max(8, 4 * segments);
    QPolygonF p;
    for (int i = 0; i < n; ++i) {
        const double a = 2.0 * kPi * i / n;
        p << QPointF(c.x() + r * std::cos(a), c.y() + r * std::sin(a));
    }
    return p;
}

std::vector<Chain> chains(const Entity& e, double ppm)
{
    std::vector<Chain> out;
    if (e.type() == EntityType::Point) {
        out.push_back({{static_cast<const PointEntity&>(e).position}, false});
        return out;
    }
    if (e.type() == EntityType::Text || e.type() == EntityType::AttributeDefinition || e.type() == EntityType::Image
        || e.type() == EntityType::Hatch || e.type() == EntityType::Dimension || e.type() == EntityType::MLeader
        || e.type() == EntityType::Table || e.type() == EntityType::Viewport || e.type() == EntityType::XLine)
        return out;
    std::vector<Segment> segs;
    e.segments(segs, ppm); // arcos com lados bem menores que a distância
    const double tol = 1e-9;
    auto same = [&](const WorldPoint& a, const WorldPoint& b) { return std::abs(a.x - b.x) < tol && std::abs(a.y - b.y) < tol; };
    for (const Segment& s : segs) {
        if (out.empty() || !same(out.back().pts.back(), s.a))
            out.push_back({{s.a}, false});
        if (!same(out.back().pts.back(), s.b))
            out.back().pts.push_back(s.b);
    }
    for (Chain& c : out) {
        if (c.pts.size() >= 4 && same(c.pts.front(), c.pts.back())) {
            c.pts.pop_back();
            c.closed = true;
        }
    }
    return out;
}

// Faixa em volta de uma cadeia aberta ou fechada (só a faixa, sem o miolo).
void strokeChain(QPainterPath& path, const std::vector<QPointF>& p, bool closed, double d, const buffer::Options& o)
{
    const int n = int(p.size());
    if (n == 1) {
        addCcw(path, o.cap == buffer::Cap::Square ? QPolygonF({p[0] + QPointF(-d, -d), p[0] + QPointF(d, -d), p[0] + QPointF(d, d), p[0] + QPointF(-d, d)})
                     : o.cap == buffer::Cap::Flat ? QPolygonF() : circle(p[0], d, o.segments));
        return;
    }
    const int segCount = closed ? n : n - 1;
    auto dirOf = [&](int i) {
        const QPointF a = p[i], b = p[(i + 1) % n];
        const QPointF v = b - a;
        const double len = std::hypot(v.x(), v.y());
        return len > 0 ? v / len : QPointF();
    };
    for (int i = 0; i < segCount; ++i) {
        QPointF a = p[i], b = p[(i + 1) % n];
        const QPointF t = dirOf(i);
        if (t.isNull())
            continue;
        const QPointF nrm(-t.y() * d, t.x() * d);
        if (!closed && o.cap == buffer::Cap::Square) {
            if (i == 0)
                a -= t * d;
            if (i == segCount - 1)
                b += t * d;
        }
        addCcw(path, QPolygonF({a + nrm, a - nrm, b - nrm, b + nrm}));
    }
    // Cantos (vértices internos; no fechado, todos).
    for (int i = closed ? 0 : 1; i < (closed ? n : n - 1); ++i) {
        const QPointF t0 = dirOf((i - 1 + n) % n), t1 = dirOf(i);
        if (t0.isNull() || t1.isNull())
            continue;
        const QPointF v = p[i];
        // Lado de fora da curva: onde a faixa abre uma fresta.
        const double cross = t0.x() * t1.y() - t0.y() * t1.x();
        const double dot = t0.x() * t1.x() + t0.y() * t1.y();
        if (std::abs(cross) < 1e-12 && dot > 0)
            continue;
        const double side = cross > 0 ? -1.0 : 1.0; // virando à esquerda, a fresta fica à direita
        const QPointF n0 = QPointF(-t0.y(), t0.x()) * (side * d);
        const QPointF n1 = QPointF(-t1.y(), t1.x()) * (side * d);
        QPolygonF corner{v, v + n0};
        if (o.join == buffer::Join::Round) {
            // Arco de n0 até n1 pelo lado de fora.
            const double a0 = std::atan2(n0.y(), n0.x());
            double sweep = std::atan2(n1.y(), n1.x()) - a0;
            sweep = std::remainder(sweep, 2.0 * kPi); // o caminho curto, pelo lado de fora
            if (std::abs(std::abs(sweep) - kPi) < 1e-6) { // meia-volta: o arco passa pela frente
                const double mid = a0 + sweep / 2.0;
                if (std::cos(mid) * t0.x() + std::sin(mid) * t0.y() < 0)
                    sweep = -sweep;
            }
            const int steps = std::max(1, int(std::ceil(std::abs(sweep) / (kPi / 2.0) * o.segments)));
            for (int k = 1; k < steps; ++k) {
                const double a = a0 + sweep * k / steps;
                corner << v + QPointF(std::cos(a), std::sin(a)) * d;
            }
            corner << v + n1;
            addCcw(path, corner);
            continue;
        }
        if (o.join == buffer::Join::Miter) {
            const QPointF bis = n0 + n1;
            const double bl = std::hypot(bis.x(), bis.y());
            if (bl > 1e-12) {
                const double cosHalf = bl / (2.0 * d);
                const double miterLen = d / std::max(cosHalf, 1e-9);
                if (miterLen <= o.miterLimit * d) {
                    corner << v + bis / bl * miterLen;
                } else { // passou do limite: corta (como o QGIS)
                    const QPointF u = bis / bl;
                    const double lim = o.miterLimit * d;
                    const QPointF tip = v + u * lim;
                    const QPointF perp(-u.y(), u.x());
                    // pontos da reta de corte sobre as duas bordas
                    auto cut = [&](const QPointF& off, const QPointF& dir) {
                        const QPointF a0 = v + off;
                        const double den = dir.x() * perp.y() - dir.y() * perp.x();
                        if (std::abs(den) < 1e-12)
                            return a0;
                        const double s = ((tip.x() - a0.x()) * perp.y() - (tip.y() - a0.y()) * perp.x()) / den;
                        return a0 + dir * s;
                    };
                    corner << cut(n0, t0) << cut(n1, -t1);
                }
            }
        }
        corner << v + n1;
        addCcw(path, corner);
    }
    if (!closed) {
        if (o.cap == buffer::Cap::Round) {
            addCcw(path, circle(p.front(), d, o.segments));
            addCcw(path, circle(p.back(), d, o.segments));
        }
    }
}

QPainterPath bufferOf(const Entity& e, const buffer::Options& o, const WorldPoint& origin)
{
    QPainterPath result;
    const double d = std::abs(o.distance);
    for (const Chain& c : chains(e, 1000.0 / d)) {
        std::vector<QPointF> pts;
        for (const WorldPoint& w : c.pts)
            pts.emplace_back(w.x - origin.x, w.y - origin.y);
        QPainterPath band;
        band.setFillRule(Qt::WindingFill);
        strokeChain(band, pts, c.closed, d, o);
        if (c.closed) {
            QPainterPath fill;
            fill.setFillRule(Qt::WindingFill);
            addCcw(fill, QPolygonF(QList<QPointF>(pts.begin(), pts.end())));
            if (o.distance >= 0) {
                band.addPath(fill);
                result = result.united(band.simplified());
            } else {
                result = result.united(fill.simplified().subtracted(band.simplified()));
            }
        } else if (o.distance > 0) {
            result = result.united(band.simplified());
        }
    }
    return result;
}

void collect(const QPainterPath& path, const WorldPoint& origin, double tol, std::vector<std::vector<WorldPoint>>& out)
{
    for (const QPolygonF& poly : path.toSubpathPolygons()) {
        std::vector<WorldPoint> pts;
        for (const QPointF& q : poly) {
            const WorldPoint w{q.x() + origin.x, q.y() + origin.y};
            if (!pts.empty() && std::hypot(w.x - pts.back().x, w.y - pts.back().y) < tol)
                continue;
            pts.push_back(w);
        }
        if (pts.size() > 1 && std::hypot(pts.front().x - pts.back().x, pts.front().y - pts.back().y) < tol)
            pts.pop_back();
        // Tira os vértices no meio de retas (sobras da união).
        bool changed = true;
        while (changed && pts.size() > 3) {
            changed = false;
            for (size_t i = 0; i < pts.size() && pts.size() > 3; ++i) {
                const WorldPoint& a = pts[(i + pts.size() - 1) % pts.size()];
                const WorldPoint& b = pts[i];
                const WorldPoint& c = pts[(i + 1) % pts.size()];
                const double cross = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
                const double len = std::hypot(c.x - a.x, c.y - a.y);
                if (len > 0 && std::abs(cross) / len < tol) {
                    pts.erase(pts.begin() + long(i));
                    changed = true;
                    --i;
                }
            }
        }
        if (pts.size() >= 3)
            out.push_back(std::move(pts));
    }
}

} // namespace

std::vector<std::vector<WorldPoint>> buffer::compute(const std::vector<const Entity*>& objects, const Options& options)
{
    std::vector<std::vector<WorldPoint>> out;
    if (objects.empty() || options.distance == 0.0)
        return out;
    // Origem local: coordenadas UTM grandes perdem precisão nas operações de união.
    WorldPoint origin{0, 0};
    bool first = true;
    for (const Entity* e : objects)
        for (const Chain& c : chains(*e, 1.0))
            if (first && !c.pts.empty()) {
                origin = c.pts.front();
                first = false;
            }
    const double tol = std::max(std::abs(options.distance) * 1e-7, 1e-9);
    if (options.dissolve) {
        QPainterPath all;
        for (const Entity* e : objects)
            all = all.united(bufferOf(*e, options, origin));
        collect(all, origin, tol, out);
    } else {
        for (const Entity* e : objects)
            collect(bufferOf(*e, options, origin), origin, tol, out);
    }
    return out;
}

void buffer::withArcs(const std::vector<WorldPoint>& ring, const std::vector<const Entity*>& objects, const Options& o,
              std::vector<WorldPoint>& points, std::vector<double>& bulges)
{
    constexpr double kArcPi = 3.14159265358979323846;
    points.clear();
    bulges.clear();
    const size_t n = ring.size();
    if (n < 3) {
        points = ring;
        bulges.assign(n, 0.0);
        return;
    }
    // Raios possíveis das voltas: a distância (cantos e pontas redondas) e, nos arcos e
    // círculos selecionados, o raio deles mais ou menos a distância.
    const double d = std::abs(o.distance);
    std::vector<double> radii{d};
    for (const Entity* e : objects) {
        if (!e)
            continue;
        double r = 0.0;
        if (e->type() == EntityType::Circle)
            r = static_cast<const CircleEntity*>(e)->radius;
        else if (e->type() == EntityType::Arc)
            r = static_cast<const ArcEntity*>(e)->radius;
        else if (e->type() == EntityType::Polyline) {
            const auto* pl = static_cast<const PolylineEntity*>(e);
            for (size_t s = 0; s < pl->segmentCount(); ++s) {
                WorldPoint c;
                double rr = 0.0, a0 = 0.0, sw = 0.0;
                if (pl->bulge(s) != 0.0 && pl->segmentArc(s, c, rr, a0, sw)) {
                    radii.push_back(rr + d);
                    if (rr > d)
                        radii.push_back(rr - d);
                }
            }
            continue;
        }
        if (r > 0.0) {
            radii.push_back(r + d);
            if (r > d)
                radii.push_back(r - d);
        }
    }
    auto knownRadius = [&](double r) {
        for (double k : radii)
            if (std::abs(r - k) <= 1e-4 * std::max(k, 1.0))
                return true;
        return false;
    };
    auto at = [&](size_t i) { return ring[i % n]; };
    // Círculo por três pontos.
    auto circle = [](const WorldPoint& a, const WorldPoint& b, const WorldPoint& c, WorldPoint& center, double& r) {
        const double bx = b.x - a.x, by = b.y - a.y, cx = c.x - a.x, cy = c.y - a.y;
        const double den = 2.0 * (bx * cy - by * cx);
        if (std::abs(den) < 1e-18)
            return false;
        const double b2 = bx * bx + by * by, c2 = cx * cx + cy * cy;
        const double ux = (cy * b2 - by * c2) / den, uy = (bx * c2 - cx * b2) / den;
        center = {a.x + ux, a.y + uy};
        r = std::hypot(ux, uy);
        return true;
    };
    const double maxStep = std::max(kArcPi / (2.0 * std::max(o.segments, 1)) * 1.6, 0.35);
    // Trecho i (de i a i+1) faz parte de um arco com o seguinte? Marca as voltas.
    // arcOf[i] = índice do centro/raio do trecho i, ou -1.
    std::vector<int> arcId(n, -1);
    std::vector<std::pair<WorldPoint, double>> arcs;
    auto onCircle = [&](const WorldPoint& p, const WorldPoint& c, double r) {
        return std::abs(std::hypot(p.x - c.x, p.y - c.y) - r) <= 1e-6 * std::max(r, 1.0) + 1e-7;
    };
    auto stepAngle = [&](const WorldPoint& a, const WorldPoint& b, const WorldPoint& c) {
        const double a0 = std::atan2(a.y - c.y, a.x - c.x), a1 = std::atan2(b.y - c.y, b.x - c.x);
        double s = a1 - a0;
        while (s > kArcPi)
            s -= 2 * kArcPi;
        while (s < -kArcPi)
            s += 2 * kArcPi;
        return s;
    };
    for (size_t i = 0; i < n; ++i) {
        WorldPoint c;
        double r = 0.0;
        if (!circle(at(i), at(i + 1), at(i + 2), c, r) || !knownRadius(r))
            continue;
        const double s1 = stepAngle(at(i), at(i + 1), c), s2 = stepAngle(at(i + 1), at(i + 2), c);
        if (std::abs(s1) > maxStep || std::abs(s2) > maxStep || s1 * s2 <= 0.0)
            continue;
        // Mesmo arco do trecho anterior?
        int id = arcId[i];
        if (id < 0 || !onCircle(at(i + 2), arcs[size_t(id)].first, arcs[size_t(id)].second)) {
            id = int(arcs.size());
            arcs.push_back({c, r});
        }
        arcId[i] = id;
        arcId[(i + 1) % n] = id;
    }
    // Volta inteira num círculo só (ex.: buffer de um ponto).
    bool full = true;
    for (size_t i = 0; i < n && full; ++i)
        full = arcId[i] >= 0 && arcId[i] == arcId[0];
    if (full) {
        const WorldPoint c = arcs[size_t(arcId[0])].first;
        const double r = arcs[size_t(arcId[0])].second;
        const double s = stepAngle(at(0), at(1), c) > 0.0 ? 1.0 : -1.0;
        // Três arcos de 120° (polilinha fechada precisa de 3 vértices).
        for (int q = 0; q < 3; ++q) {
            const double ang = s * q * 2.0 * kArcPi / 3.0;
            points.push_back({c.x + r * std::cos(ang), c.y + r * std::sin(ang)});
            bulges.push_back(s * std::tan(kArcPi / 6.0));
        }
        return;
    }
    // Começa num trecho que não continua o arco do anterior.
    size_t start = 0;
    for (size_t i = 0; i < n; ++i)
        if (arcId[i] < 0 || arcId[(i + n - 1) % n] != arcId[i]) {
            start = i;
            break;
        }
    size_t k = 0;
    while (k < n) {
        const size_t i = (start + k) % n;
        const int id = arcId[i];
        points.push_back(ring[i]);
        if (id < 0) {
            bulges.push_back(0.0);
            ++k;
            continue;
        }
        // Junta os trechos seguidos do mesmo arco.
        const WorldPoint c = arcs[size_t(id)].first;
        double sweep = 0.0;
        size_t m = k;
        while (m < n && arcId[(start + m) % n] == id) {
            sweep += stepAngle(at(start + m), at(start + m + 1), c);
            ++m;
        }
        // Arco de mais de 180° vira dois (bulge fica pequeno e estável).
        if (std::abs(sweep) > kArcPi * 1.001 && m - k >= 2) {
            const size_t mid = k + (m - k) / 2;
            double s1 = 0.0;
            for (size_t q = k; q < mid; ++q)
                s1 += stepAngle(at(start + q), at(start + q + 1), c);
            bulges.push_back(std::tan(s1 / 4.0));
            points.push_back(ring[(start + mid) % n]);
            bulges.push_back(std::tan((sweep - s1) / 4.0));
        } else {
            bulges.push_back(std::tan(sweep / 4.0));
        }
        k = m;
    }
}
