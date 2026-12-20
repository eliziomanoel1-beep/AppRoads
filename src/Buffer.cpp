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
