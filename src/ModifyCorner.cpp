// FILLET e CHAMFER como no AutoCAD:
//  - FILLET entre linhas, arcos, círculos e trechos de polilinha (retos ou em arco);
//    linhas paralelas ganham um meio círculo; o lado que fica é o do clique.
//  - Polilinha: dois trechos vizinhos ganham o arco (bulge) ou o chanfro dentro dela;
//    a ponta de uma polilinha aberta com uma linha/arco vira uma polilinha só (TRIM).
//  - Opção Polyline: arredonda/chanfra todos os cantos de uma vez.
//  - CHAMFER por duas distâncias ou distância + ângulo.
#include "Modify.h"

#include <QCoreApplication>

#include <algorithm>
#include <cmath>
#include <functional>

namespace modify {

namespace {

constexpr double kEps = 1e-9;

QString tr(const char* text) { return QCoreApplication::translate("Modify", text); }

double dotP(const WorldPoint& a, const WorldPoint& b) { return a.x * b.x + a.y * b.y; }
double crossP(const WorldPoint& a, const WorldPoint& b) { return a.x * b.y - a.y * b.x; }
double len(const WorldPoint& a) { return std::hypot(a.x, a.y); }
WorldPoint unitV(const WorldPoint& a)
{
    const double l = len(a);
    return l > 0.0 ? a * (1.0 / l) : WorldPoint{};
}
WorldPoint perp(const WorldPoint& a) { return {-a.y, a.x}; }
double ang(const WorldPoint& c, const WorldPoint& p) { return std::atan2(p.y - c.y, p.x - c.x); }
WorldPoint onCircle(const WorldPoint& c, double r, double a) { return {c.x + r * std::cos(a), c.y + r * std::sin(a)}; }
double norm2pi(double a)
{
    a = std::fmod(a, 2.0 * kPi);
    return a < 0.0 ? a + 2.0 * kPi : a;
}

template <typename T>
std::shared_ptr<T> withPropsOf(std::shared_ptr<T> e, const Entity& from)
{
    e->props = from.props;
    e->elevation = from.elevation;
    e->space = from.space;
    return e;
}

// Pedaço do objeto clicado: reta (a→b) ou arco (centro, raio, ângulo inicial, varredura com
// sinal); t vai de 0 (início) a 1 (fim). Círculo: arco de volta inteira, que não é aparado.
struct Elem
{
    bool arc = false;
    bool circle = false;
    WorldPoint a, b;
    WorldPoint c;
    double r = 0.0, s = 0.0, w = 0.0;
    int seg = -1; // trecho da polilinha (-1 = linha, arco ou círculo soltos)

    WorldPoint at(double t) const { return arc ? onCircle(c, r, s + w * t) : a + (b - a) * t; }
    WorldPoint tangent(double t) const // na direção de t crescente
    {
        if (!arc)
            return unitV(b - a);
        const WorldPoint radial = onCircle({0, 0}, 1.0, s + w * t);
        return w >= 0.0 ? perp(radial) : perp(radial) * -1.0;
    }
    // Parâmetro do ponto (sobre a reta/círculo de apoio); fora do trecho dá <0 ou >1.
    double param(const WorldPoint& p) const
    {
        if (!arc) {
            const WorldPoint d = b - a;
            return dotP(p - a, d) / std::max(dotP(d, d), 1e-300);
        }
        if (circle)
            return norm2pi(ang(c, p) - s) / (2.0 * kPi);
        const double aw = std::abs(w);
        double delta = w >= 0.0 ? norm2pi(ang(c, p) - s) : norm2pi(s - ang(c, p));
        // Depois do fim: metade do vão vai para "depois do fim", metade para "antes do início".
        if (delta > aw + (2.0 * kPi - aw) / 2.0)
            delta -= 2.0 * kPi;
        return delta / aw;
    }
    WorldPoint foot(const WorldPoint& p) const
    {
        if (!arc) {
            const WorldPoint u = unitV(b - a);
            return a + u * dotP(p - a, u);
        }
        return onCircle(c, r, ang(c, p));
    }
};

void arcFromBulge(const WorldPoint& p0, const WorldPoint& p1, double bulge, Elem& e)
{
    const double w = 4.0 * std::atan(bulge);
    const double chord = distance(p0, p1);
    const double r = chord / (2.0 * std::sin(std::abs(w) / 2.0));
    const WorldPoint mid = (p0 + p1) * 0.5;
    const WorldPoint u = unitV(p1 - p0);
    // Centro: à esquerda da corda para arco anti-horário menor que meia volta.
    const double h = r * std::cos(std::abs(w) / 2.0);
    const WorldPoint n = perp(u);
    e.c = mid + n * (w > 0.0 ? h : -h) * (std::abs(w) > kPi ? -1.0 : 1.0);
    e.r = r;
    e.s = ang(e.c, p0);
    e.w = w;
    e.arc = true;
}

std::optional<Elem> elemAt(const Entity& e, const WorldPoint& pick, QString& error)
{
    Elem el;
    switch (e.type()) {
    case EntityType::Line: {
        const auto& l = static_cast<const LineEntity&>(e);
        if (distance(l.start, l.end) <= kEps)
            break;
        el.a = l.start;
        el.b = l.end;
        return el;
    }
    case EntityType::Arc: {
        const auto& a = static_cast<const ArcEntity&>(e);
        el.arc = true;
        el.c = a.center;
        el.r = a.radius;
        el.s = a.startAngle;
        el.w = a.sweep;
        return el;
    }
    case EntityType::Circle: {
        const auto& c = static_cast<const CircleEntity&>(e);
        el.arc = el.circle = true;
        el.c = c.center;
        el.r = c.radius;
        el.s = 0.0;
        el.w = 2.0 * kPi;
        return el;
    }
    case EntityType::Polyline: {
        const auto& p = static_cast<const PolylineEntity&>(e);
        if (p.is3D()) {
            error = tr("3D polylines cannot be filleted or chamfered.");
            return std::nullopt;
        }
        const size_t segs = p.segmentCount();
        double best = 1e300;
        std::optional<Elem> out;
        for (size_t i = 0; i < segs; ++i) {
            const WorldPoint p0 = p.segmentStart(i), p1 = p.segmentEnd(i);
            if (distance(p0, p1) <= kEps)
                continue;
            Elem cand;
            cand.seg = int(i);
            double d;
            if (std::abs(p.bulge(i)) > 1e-12) {
                arcFromBulge(p0, p1, p.bulge(i), cand);
                const double t = std::clamp(cand.param(pick), 0.0, 1.0);
                d = distance(pick, cand.at(t));
            } else {
                cand.a = p0;
                cand.b = p1;
                d = distanceToSegment(pick, p0, p1);
            }
            if (d < best) {
                best = d;
                out = cand;
            }
        }
        if (out)
            return out;
        break;
    }
    default:
        error = tr("Select lines, arcs, circles or polylines.");
        return std::nullopt;
    }
    error = tr("Select lines, arcs, circles or polylines.");
    return std::nullopt;
}

// O pedaço que fica: [0, t] (keepLow) ou [t, 1].
struct Cut
{
    double t = 0.0;
    bool keepLow = true;
};

bool cutValid(const Elem& e, const Cut& c)
{
    if (e.circle)
        return true;
    return c.keepLow ? c.t > 1e-7 : c.t < 1.0 - 1e-7;
}

// Linha ou arco que sobra depois do corte.
std::shared_ptr<Entity> cutEntity(const Entity& src, const Elem& e, const Cut& c)
{
    if (e.circle)
        return nullptr; // o círculo fica inteiro
    if (!e.arc) {
        auto copy = std::static_pointer_cast<LineEntity>(src.clone());
        if (c.keepLow)
            copy->end = e.at(c.t);
        else
            copy->start = e.at(c.t);
        return copy;
    }
    auto copy = std::static_pointer_cast<ArcEntity>(src.clone());
    const double t0 = c.keepLow ? 0.0 : c.t, t1 = c.keepLow ? c.t : 1.0;
    // ArcEntity é anti-horário: w do Elem já é o do arco (positivo).
    copy->startAngle = norm2pi(e.s + e.w * t0);
    copy->sweep = e.w * (t1 - t0);
    return copy;
}

// Polilinha como lista de vértices com o bulge do trecho que sai de cada um.
struct Chain
{
    std::vector<WorldPoint> pts;
    std::vector<double> bul;
};

Chain chainOf(const PolylineEntity& p)
{
    Chain ch;
    ch.pts = p.points;
    ch.bul.resize(p.points.size(), 0.0);
    for (size_t i = 0; i < p.points.size(); ++i)
        ch.bul[i] = p.bulge(i);
    return ch;
}

void reverseChain(Chain& ch)
{
    const size_t n = ch.pts.size();
    Chain out;
    for (size_t i = n; i-- > 0;) {
        out.pts.push_back(ch.pts[i]);
        out.bul.push_back(i > 0 ? -ch.bul[i - 1] : 0.0);
    }
    ch = std::move(out);
}

std::shared_ptr<PolylineEntity> polyFrom(const PolylineEntity& src, const Chain& ch, bool closed)
{
    auto copy = std::static_pointer_cast<PolylineEntity>(src.clone());
    copy->points.clear();
    copy->bulges.clear();
    Chain clean;
    for (size_t i = 0; i < ch.pts.size(); ++i) {
        if (!clean.pts.empty() && distance(clean.pts.back(), ch.pts[i]) <= 1e-9) {
            clean.bul.back() = ch.bul[i];
            continue;
        }
        clean.pts.push_back(ch.pts[i]);
        clean.bul.push_back(ch.bul[i]);
    }
    if (closed && clean.pts.size() > 2 && distance(clean.pts.front(), clean.pts.back()) <= 1e-9) {
        clean.pts.pop_back();
        clean.bul.pop_back();
    }
    copy->points = clean.pts;
    copy->closed = closed;
    for (size_t i = 0; i < clean.bul.size(); ++i)
        if (std::abs(clean.bul[i]) > 1e-12)
            copy->setBulge(i, clean.bul[i]);
    return copy;
}

// Bulge do pedaço que sobra de um trecho em arco, indo de t0 a t1.
double bulgeOf(const Elem& e, double t0, double t1) { return e.arc ? std::tan(e.w * (t1 - t0) / 4.0) : 0.0; }

// Resultado geométrico de um canto: pontos de tangência, cortes e a ligação.
struct Joint
{
    WorldPoint T1, T2;
    Cut c1, c2;
    bool arc = false; // ligação em arco (FILLET) ou reta (CHAMFER / raio 0)
    WorldPoint center;
    double r = 0.0;
    double sweep = 0.0; // com sinal, de T1 para T2
};

// Corte de um elemento no ponto T: fica o lado de onde a ligação "não vai".
Cut cutAt(const Elem& e, const WorldPoint& T, const WorldPoint& goingOut)
{
    Cut c;
    c.t = e.param(T);
    // A ligação sai de T na direção goingOut; o pedaço que fica vem do lado oposto.
    c.keepLow = dotP(e.tangent(std::clamp(c.t, 0.0, 1.0)), goingOut) > 0.0;
    return c;
}

bool pickKept(const Elem& e, const Cut& c, const WorldPoint& pick)
{
    if (e.circle)
        return true;
    const double tp = e.param(e.foot(pick));
    return c.keepLow ? tp <= c.t + 1e-9 : tp >= c.t - 1e-9;
}

// Interseções de duas "curvas de apoio": reta (a, direção u) ou círculo (c, r).
struct Carrier
{
    bool circle = false;
    WorldPoint a, u;
    WorldPoint c;
    double r = 0.0;
};

std::vector<WorldPoint> hits(const Carrier& p, const Carrier& q)
{
    std::vector<WorldPoint> out;
    if (!p.circle && !q.circle) {
        const double den = crossP(p.u, q.u);
        if (std::abs(den) < 1e-12)
            return out;
        const double t = crossP(q.a - p.a, q.u) / den;
        out.push_back(p.a + p.u * t);
        return out;
    }
    if (p.circle && !q.circle)
        return hits(q, p);
    if (!p.circle && q.circle) {
        const WorldPoint f = p.a + p.u * dotP(q.c - p.a, p.u);
        const double d = distance(f, q.c);
        if (d > q.r + 1e-9)
            return out;
        const double h = std::sqrt(std::max(0.0, q.r * q.r - d * d));
        out.push_back(f + p.u * h);
        if (h > 1e-9)
            out.push_back(f - p.u * h);
        return out;
    }
    const double d = distance(p.c, q.c);
    if (d < 1e-12 || d > p.r + q.r + 1e-9 || d < std::abs(p.r - q.r) - 1e-9)
        return out;
    const double a = (p.r * p.r - q.r * q.r + d * d) / (2.0 * d);
    const double h = std::sqrt(std::max(0.0, p.r * p.r - a * a));
    const WorldPoint u = unitV(q.c - p.c);
    const WorldPoint m = p.c + u * a;
    out.push_back(m + perp(u) * h);
    if (h > 1e-9)
        out.push_back(m - perp(u) * h);
    return out;
}

std::vector<Carrier> offsets(const Elem& e, double r)
{
    std::vector<Carrier> out;
    if (!e.arc) {
        const WorldPoint u = unitV(e.b - e.a);
        for (double s : {1.0, -1.0}) {
            Carrier c;
            c.a = e.a + perp(u) * (r * s);
            c.u = u;
            out.push_back(c);
        }
        return out;
    }
    for (double rr : {e.r + r, e.r - r})
        if (rr > 1e-9) {
            Carrier c;
            c.circle = true;
            c.c = e.c;
            c.r = rr;
            out.push_back(c);
        }
    return out;
}

// Canto com raio zero: as duas curvas se encontram (prolongando) no ponto mais perto dos cliques.
std::optional<Joint> sharpCorner(const Elem& e1, const WorldPoint& p1, const Elem& e2, const WorldPoint& p2, QString& error)
{
    Carrier a, b;
    if (e1.arc) {
        a.circle = true;
        a.c = e1.c;
        a.r = e1.r;
    } else {
        a.a = e1.a;
        a.u = unitV(e1.b - e1.a);
    }
    if (e2.arc) {
        b.circle = true;
        b.c = e2.c;
        b.r = e2.r;
    } else {
        b.a = e2.a;
        b.u = unitV(e2.b - e2.a);
    }
    const auto xs = hits(a, b);
    if (xs.empty()) {
        error = !e1.arc && !e2.arc ? tr("The lines are parallel.") : tr("The objects do not meet, even extended.");
        return std::nullopt;
    }
    std::optional<Joint> best;
    double bestScore = 1e300;
    for (const WorldPoint& x : xs) {
        Joint j;
        j.T1 = j.T2 = x;
        // O lado que fica é o do clique.
        j.c1.t = e1.param(x);
        j.c1.keepLow = e1.param(e1.foot(p1)) < j.c1.t;
        j.c2.t = e2.param(x);
        j.c2.keepLow = e2.param(e2.foot(p2)) < j.c2.t;
        if (!cutValid(e1, j.c1) || !cutValid(e2, j.c2))
            continue;
        const double score = distance(x, p1) + distance(x, p2);
        if (score < bestScore) {
            bestScore = score;
            best = j;
        }
    }
    if (!best)
        error = tr("The objects do not meet, even extended.");
    return best;
}

std::optional<Joint> filletJoint(const Elem& e1, const WorldPoint& p1, const Elem& e2, const WorldPoint& p2, double r,
                                 QString& error)
{
    if (r <= 0.0)
        return sharpCorner(e1, p1, e2, p2, error);
    // Linhas paralelas: meio círculo na ponta da primeira (o raio vem da distância entre elas).
    if (!e1.arc && !e2.arc && std::abs(crossP(unitV(e1.b - e1.a), unitV(e2.b - e2.a))) < 1e-9) {
        const WorldPoint u = unitV(e1.b - e1.a);
        const double gap = std::abs(crossP(u, e2.a - e1.a));
        if (gap < 1e-9) {
            error = tr("The lines are on top of each other.");
            return std::nullopt;
        }
        Joint j;
        const bool atB = distance(p1, e1.b) <= distance(p1, e1.a);
        j.T1 = atB ? e1.b : e1.a;
        j.T2 = e2.foot(j.T1);
        j.center = (j.T1 + j.T2) * 0.5;
        j.r = gap / 2.0;
        j.arc = true;
        const WorldPoint out = atB ? u : u * -1.0; // para fora da primeira linha
        // Meio círculo para o lado de fora: sentido pela posição da segunda linha.
        j.sweep = crossP(out, j.T2 - j.T1) > 0.0 ? kPi : -kPi;
        j.c1 = Cut{atB ? 1.0 : 0.0, atB};
        j.c2.t = e2.param(j.T2);
        j.c2.keepLow = dotP(unitV(e2.b - e2.a), out) > 0.0;
        if (!cutValid(e2, j.c2)) {
            error = tr("The second line does not reach the arc.");
            return std::nullopt;
        }
        return j;
    }
    std::optional<Joint> best;
    double bestScore = 1e300;
    for (const Carrier& o1 : offsets(e1, r))
        for (const Carrier& o2 : offsets(e2, r))
            for (const WorldPoint& C : hits(o1, o2)) {
                Joint j;
                j.arc = true;
                j.center = C;
                j.r = r;
                j.T1 = e1.foot(C);
                j.T2 = e2.foot(C);
                if (distance(j.T1, j.T2) < 1e-9)
                    continue;
                double sw = norm2pi(ang(C, j.T2) - ang(C, j.T1));
                if (sw > kPi)
                    sw -= 2.0 * kPi;
                j.sweep = sw;
                // Direção em que a ligação sai de cada ponta.
                const WorldPoint out1 = perp(unitV(j.T1 - C)) * (sw > 0.0 ? 1.0 : -1.0);
                const WorldPoint out2 = perp(unitV(j.T2 - C)) * (sw > 0.0 ? -1.0 : 1.0);
                // A ligação tem de seguir as curvas (tangente na mesma linha).
                if (std::abs(crossP(out1, e1.tangent(std::clamp(e1.param(j.T1), 0.0, 1.0)))) > 1e-6
                    || std::abs(crossP(out2, e2.tangent(std::clamp(e2.param(j.T2), 0.0, 1.0)))) > 1e-6)
                    continue;
                j.c1 = cutAt(e1, j.T1, out1);
                j.c2 = cutAt(e2, j.T2, out2);
                if (!cutValid(e1, j.c1) || !cutValid(e2, j.c2) || !pickKept(e1, j.c1, p1) || !pickKept(e2, j.c2, p2))
                    continue;
                const double score = distance(j.T1, p1) + distance(j.T2, p2);
                if (score < bestScore) {
                    bestScore = score;
                    best = j;
                }
            }
    if (!best)
        error = tr("Radius is too large.");
    return best;
}

std::optional<Joint> chamferJoint(const Elem& e1, const WorldPoint& p1, const Elem& e2, const WorldPoint& p2, double d1,
                                  double d2, std::optional<double> angle, QString& error)
{
    if (e1.arc || e2.arc) {
        error = tr("CHAMFER works on lines and straight polyline segments.");
        return std::nullopt;
    }
    const auto sharp = sharpCorner(e1, p1, e2, p2, error);
    if (!sharp)
        return std::nullopt;
    const WorldPoint x = sharp->T1;
    // Direções do canto para o lado que fica.
    const WorldPoint u1 = unitV(e1.b - e1.a) * (sharp->c1.keepLow ? -1.0 : 1.0);
    const WorldPoint u2 = unitV(e2.b - e2.a) * (sharp->c2.keepLow ? -1.0 : 1.0);
    if (angle) {
        const double theta = std::acos(std::clamp(dotP(u1, u2), -1.0, 1.0));
        const double s = std::sin(theta + *angle);
        if (*angle <= 0.0 || s <= 1e-9) {
            error = tr("Invalid chamfer angle for these lines.");
            return std::nullopt;
        }
        d2 = d1 * std::sin(*angle) / s;
    }
    if (d1 <= 0.0 && d2 <= 0.0)
        return sharp;
    Joint j;
    j.T1 = x + u1 * d1;
    j.T2 = x + u2 * d2;
    j.c1.t = e1.param(j.T1);
    j.c1.keepLow = sharp->c1.keepLow;
    j.c2.t = e2.param(j.T2);
    j.c2.keepLow = sharp->c2.keepLow;
    if (!cutValid(e1, j.c1) || !cutValid(e2, j.c2)) {
        error = tr("Distance is too large.");
        return std::nullopt;
    }
    return j;
}

std::shared_ptr<Entity> jointEntity(const Joint& j, const Entity& from)
{
    if (distance(j.T1, j.T2) <= 1e-9)
        return nullptr;
    if (!j.arc)
        return withPropsOf(std::make_shared<LineEntity>(j.T1, j.T2), from);
    const double a1 = ang(j.center, j.T1);
    std::shared_ptr<ArcEntity> arc = j.sweep >= 0.0 ? std::make_shared<ArcEntity>(j.center, j.r, norm2pi(a1), j.sweep)
                                                    : std::make_shared<ArcEntity>(j.center, j.r, norm2pi(a1 + j.sweep), -j.sweep);
    return withPropsOf(arc, from);
}

double jointBulge(const Joint& j) { return j.arc ? std::tan(j.sweep / 4.0) : 0.0; }

// Ponta de polilinha aberta: o vértice solto é o 0 ou o último.
bool polyEndSegment(const PolylineEntity& p, const Elem& e, const Cut& c, bool& atStart)
{
    if (p.closed)
        return false;
    const int n = int(p.points.size());
    // O pedaço que sai fica do lado de "keepLow": a ponta mexida é o fim do trecho (t=1) se keepLow.
    const int moved = c.keepLow ? e.seg + 1 : e.seg;
    if (moved == n - 1) {
        atStart = false;
        return true;
    }
    if (moved == 0) {
        atStart = true;
        return true;
    }
    return false;
}

// Polilinha com o trecho e.seg cortado em c e terminando no ponto de tangência (orientada
// para que essa ponta seja a última).
Chain polyCut(const PolylineEntity& p, const Elem& e, const Cut& c, bool atStart)
{
    Chain ch = chainOf(p);
    const size_t s = size_t(e.seg);
    if (!atStart) {
        ch.pts[s + 1] = e.at(c.t);
        ch.bul[s] = bulgeOf(e, 0.0, c.t);
        ch.bul[s + 1] = 0.0;
    } else {
        ch.pts[s] = e.at(c.t);
        ch.bul[s] = bulgeOf(e, c.t, 1.0);
        reverseChain(ch);
    }
    return ch;
}

CornerResult corner(const Entity& e1, const WorldPoint& pick1, const Entity& e2, const WorldPoint& pick2, bool sameEntity,
                    bool trim, const std::function<std::optional<Joint>(const Elem&, const Elem&, QString&)>& make)
{
    CornerResult r;
    const auto el1 = elemAt(e1, pick1, r.error);
    if (!el1)
        return r;
    const auto el2 = elemAt(e2, pick2, r.error);
    if (!el2)
        return r;
    if (sameEntity && el1->seg == el2->seg) {
        r.error = tr("Select two different segments.");
        return r;
    }
    const auto j = make(*el1, *el2, r.error);
    if (!j)
        return r;

    if (sameEntity) {
        // Dois trechos vizinhos da mesma polilinha: o vértice comum vira o arco/chanfro.
        const auto& p = static_cast<const PolylineEntity&>(e1);
        const int n = int(p.points.size());
        const int s1 = el1->seg, s2 = el2->seg;
        const bool oneThenTwo = (s1 + 1) % n == s2 && (p.closed || s1 + 1 < n);
        const bool twoThenOne = (s2 + 1) % n == s1 && (p.closed || s2 + 1 < n);
        if (!oneThenTwo && !twoThenOne) {
            r.error = tr("The two segments must be next to each other.");
            return r;
        }
        const Elem& prev = oneThenTwo ? *el1 : *el2;
        const Elem& next = oneThenTwo ? *el2 : *el1;
        const Cut& cp = oneThenTwo ? j->c1 : j->c2;
        const Cut& cn = oneThenTwo ? j->c2 : j->c1;
        const WorldPoint Tp = oneThenTwo ? j->T1 : j->T2;
        const WorldPoint Tn = oneThenTwo ? j->T2 : j->T1;
        if (!cp.keepLow || cn.keepLow) {
            r.error = tr("Radius is too large.");
            return r;
        }
        const int v = (prev.seg + 1) % n; // vértice comum
        Chain ch = chainOf(p);
        Chain out;
        for (int i = 0; i < n; ++i) {
            if (i == v) {
                out.pts.push_back(Tp);
                out.bul.push_back(oneThenTwo ? jointBulge(*j) : -jointBulge(*j));
                out.pts.push_back(Tn);
                out.bul.push_back(bulgeOf(next, cn.t, 1.0));
            } else {
                out.pts.push_back(ch.pts[size_t(i)]);
                out.bul.push_back(i == prev.seg ? bulgeOf(prev, 0.0, cp.t) : ch.bul[size_t(i)]);
            }
        }
        r.first = polyFrom(p, out, p.closed);
        r.ok = true;
        return r;
    }

    if (!trim) {
        r.joint = jointEntity(*j, e1);
        r.ok = r.joint != nullptr;
        if (!r.ok)
            r.error = tr("Nothing to do: the objects already meet there.");
        return r;
    }

    // Polilinha aberta + linha/arco: tudo vira uma polilinha só (como no AutoCAD).
    const bool poly1 = e1.type() == EntityType::Polyline, poly2 = e2.type() == EntityType::Polyline;
    if (poly1 != poly2 && !(poly1 ? el2->circle : el1->circle)) {
        const Entity& pe = poly1 ? e1 : e2;
        const Elem& pel = poly1 ? *el1 : *el2;
        const Cut& pc = poly1 ? j->c1 : j->c2;
        const Elem& oel = poly1 ? *el2 : *el1;
        const Cut& oc = poly1 ? j->c2 : j->c1;
        const WorldPoint Tp = poly1 ? j->T1 : j->T2;
        const WorldPoint To = poly1 ? j->T2 : j->T1;
        bool atStart = false;
        if (!polyEndSegment(static_cast<const PolylineEntity&>(pe), pel, pc, atStart)) {
            r.error = tr("Only an end segment of an open polyline can be joined. Pick the polyline near one of its ends.");
            return r;
        }
        Chain ch = polyCut(static_cast<const PolylineEntity&>(pe), pel, pc, atStart);
        ch.pts.back() = Tp;
        ch.bul.back() = poly1 ? jointBulge(*j) : -jointBulge(*j);
        ch.pts.push_back(To);
        // O outro objeto, do ponto de tangência até a ponta que fica.
        if (oc.keepLow) {
            ch.bul.push_back(bulgeOf(oel, oc.t, 0.0));
            ch.pts.push_back(oel.at(0.0));
        } else {
            ch.bul.push_back(bulgeOf(oel, oc.t, 1.0));
            ch.pts.push_back(oel.at(1.0));
        }
        ch.bul.push_back(0.0);
        r.first = polyFrom(static_cast<const PolylineEntity&>(pe), ch, false);
        r.removeSecond = true;
        r.polyIsSecond = poly2;
        r.ok = true;
        return r;
    }

    auto adjust = [&](const Entity& e, const Elem& el, const Cut& c, const WorldPoint& T) -> std::shared_ptr<Entity> {
        if (e.type() != EntityType::Polyline)
            return cutEntity(e, el, c);
        const auto& p = static_cast<const PolylineEntity&>(e);
        bool atStart = false;
        if (!polyEndSegment(p, el, c, atStart)) {
            r.error = tr("Only an end segment of an open polyline can be changed. Pick the polyline near one of its ends.");
            return nullptr;
        }
        Chain ch = polyCut(p, el, c, atStart);
        ch.pts.back() = T;
        if (atStart)
            reverseChain(ch); // volta à ordem original
        return polyFrom(p, ch, false);
    };
    r.first = adjust(e1, *el1, j->c1, j->T1);
    if (!r.first && !el1->circle)
        return r;
    r.second = adjust(e2, *el2, j->c2, j->T2);
    if (!r.second && !el2->circle)
        return r;
    r.joint = jointEntity(*j, e1);
    r.ok = true;
    return r;
}

} // namespace

CornerResult fillet(const Entity& e1, const WorldPoint& pick1, const Entity& e2, const WorldPoint& pick2, double radius,
                    bool sameEntity, bool trim)
{
    const WorldPoint p1 = pick1, p2 = pick2;
    return corner(e1, pick1, e2, pick2, sameEntity, trim, [&](const Elem& a, const Elem& b, QString& err) {
        return filletJoint(a, p1, b, p2, std::max(radius, 0.0), err);
    });
}

CornerResult chamfer(const Entity& e1, const WorldPoint& pick1, const Entity& e2, const WorldPoint& pick2, double d1,
                     double d2, bool sameEntity, bool trim, std::optional<double> angle)
{
    const WorldPoint p1 = pick1, p2 = pick2;
    return corner(e1, pick1, e2, pick2, sameEntity, trim, [&](const Elem& a, const Elem& b, QString& err) {
        return chamferJoint(a, p1, b, p2, std::max(d1, 0.0), std::max(d2, 0.0), angle, err);
    });
}

std::shared_ptr<PolylineEntity> cornerPolyline(const PolylineEntity& p, bool isFillet, double a, double b,
                                               std::optional<double> angle, int& done, int& tooShort)
{
    done = tooShort = 0;
    if (p.is3D() || p.points.size() < 3)
        return nullptr;
    const Chain ch = chainOf(p);
    const size_t n = ch.pts.size();
    const size_t segs = p.segmentCount();
    // Para cada vértice entre dois trechos retos: quanto entra em cada lado.
    std::vector<double> back(n, 0.0), fwd(n, 0.0), bulge(n, 0.0);
    std::vector<bool> use(n, false);
    for (size_t v = 0; v < n; ++v) {
        if (!p.closed && (v == 0 || v == n - 1))
            continue;
        const size_t sp = (v + n - 1) % n, sn = v;
        if (sn >= segs || sp >= segs || std::abs(ch.bul[sp]) > 1e-12 || std::abs(ch.bul[sn]) > 1e-12)
            continue;
        const WorldPoint in = unitV(ch.pts[v] - ch.pts[sp]);
        const WorldPoint out = unitV(ch.pts[(v + 1) % n] - ch.pts[v]);
        const double turn = std::atan2(crossP(in, out), dotP(in, out)); // giro com sinal
        if (std::abs(turn) < 1e-9 || std::abs(std::abs(turn) - kPi) < 1e-9)
            continue;
        const double theta = kPi - std::abs(turn); // ângulo interno
        if (isFillet) {
            if (a <= 0.0)
                continue;
            back[v] = fwd[v] = a / std::tan(theta / 2.0);
            bulge[v] = std::tan(turn / 4.0);
        } else {
            back[v] = a;
            fwd[v] = angle ? a * std::sin(*angle) / std::max(std::sin(theta + *angle), 1e-12) : b;
            if (back[v] <= 0.0 && fwd[v] <= 0.0)
                continue;
        }
        use[v] = true;
    }
    // Cabe? Cada trecho tem de ter espaço para as duas pontas.
    for (size_t v = 0; v < n; ++v) {
        if (!use[v])
            continue;
        const size_t sp = (v + n - 1) % n;
        const double lp = distance(ch.pts[sp], ch.pts[v]);
        const double ln = distance(ch.pts[v], ch.pts[(v + 1) % n]);
        const double otherBack = use[sp] ? fwd[sp] : 0.0;
        const size_t nx = (v + 1) % n;
        const double otherFwd = use[nx] ? back[nx] : 0.0;
        if (back[v] + otherBack > lp + 1e-9 || fwd[v] + otherFwd > ln + 1e-9) {
            use[v] = false;
            ++tooShort;
        }
    }
    Chain out;
    for (size_t v = 0; v < n; ++v) {
        if (!use[v]) {
            out.pts.push_back(ch.pts[v]);
            out.bul.push_back(ch.bul[v]);
            continue;
        }
        const size_t sp = (v + n - 1) % n;
        const WorldPoint in = unitV(ch.pts[v] - ch.pts[sp]);
        const WorldPoint outD = unitV(ch.pts[(v + 1) % n] - ch.pts[v]);
        out.pts.push_back(ch.pts[v] - in * back[v]);
        out.bul.push_back(isFillet ? bulge[v] : 0.0);
        out.pts.push_back(ch.pts[v] + outD * fwd[v]);
        out.bul.push_back(ch.bul[v]);
        ++done;
    }
    if (!done)
        return nullptr;
    return polyFrom(p, out, p.closed);
}

} // namespace modify
