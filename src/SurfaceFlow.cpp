// Vazão, capacidade e rede dos dispositivos de drenagem superficial. Veja SurfaceFlow.h.
#include "SurfaceFlow.h"

#include "Drainage.h"

#include <algorithm>
#include <cmath>
#include <functional>

namespace surfdrain {

namespace {

constexpr double kTouch = 0.25; // duas pontas até esta distância em planta estão ligadas (m)
constexpr double kStep = 0.005; // passo da seção (m)

double dist(const WorldPoint& a, const WorldPoint& b) { return std::hypot(a.x - b.x, a.y - b.y); }

// A face de cima da seção (m), a cada kStep, a partir de x0; e a coluna do fundo.
struct Profile
{
    std::vector<double> z;
    size_t bottom = 0;
    double rim = 0;  // borda mais baixa
    double base = 0; // fundo
};

Profile build(const Device& dev)
{
    Profile out;
    double lo = 1e9, hi = -1e9;
    for (const Part& p : dev.parts)
        if (p.anchors.width <= 0)
            for (const auto& [x, z] : p.outline.pts) {
                lo = std::min(lo, x / 100);
                hi = std::max(hi, x / 100);
            }
    if (!dev.linear || lo >= hi)
        return out;
    const size_t n = size_t((hi - lo) / kStep);
    out.z.assign(n, -1e9);
    for (size_t i = 0; i < n; ++i) {
        const double x = (lo + (double(i) + 0.5) * kStep) * 100;
        for (const Part& p : dev.parts) {
            if (p.anchors.width > 0)
                continue;
            const auto& q = p.outline.pts;
            for (size_t k = 0; k < q.size(); ++k) {
                const auto& a = q[k];
                const auto& b = q[(k + 1) % q.size()];
                if ((a.first <= x) != (b.first <= x))
                    out.z[i] = std::max(out.z[i], (a.second + (b.second - a.second) * (x - a.first) / (b.first - a.first)) / 100);
            }
        }
    }
    if (n < 4) {
        out.z.clear();
        return out;
    }
    out.bottom = std::min(n - 1, size_t(std::max(0.0, (dev.invertX / 100 - lo) / kStep)));
    // O fundo de verdade perto da linha de fluxo (a quina pode cair entre duas colunas).
    for (size_t i = out.bottom > 4 ? out.bottom - 4 : 0; i < std::min(n, out.bottom + 5); ++i)
        if (out.z[i] < out.z[out.bottom])
            out.bottom = i;
    double left = -1e9, right = -1e9;
    for (size_t i = 0; i <= out.bottom; ++i)
        left = std::max(left, out.z[i]);
    for (size_t i = out.bottom; i < n; ++i)
        right = std::max(right, out.z[i]);
    out.base = out.z[out.bottom];
    out.rim = std::min(left, right);
    return out;
}

const Profile& profileOf(const Device& dev)
{
    // Por código e seção: os testes trocam a biblioteca.
    struct Item
    {
        std::vector<std::pair<double, double>> key;
        Profile profile;
    };
    static std::map<QString, Item> cache;
    std::vector<std::pair<double, double>> key{{dev.invertX, dev.invertZ}};
    for (const Part& p : dev.parts)
        key.insert(key.end(), p.outline.pts.begin(), p.outline.pts.end());
    Item& it = cache[dev.code];
    if (it.key != key)
        it = {key, build(dev)};
    return it.profile;
}

struct Segment
{
    double length = 0, slope = 0; // slope em módulo (m/m)
};
struct Node
{
    QByteArray xml, surface; // cópias: garantem que o endereço não é reusado
    Drain d;
    std::vector<Port> ports;
    std::vector<ModelerEntity::V3> path;
    std::vector<Segment> run; // da ponta alta para a baixa
    double length = 0;
};

const landxml::Tin* tinIn(const Drain& d, const std::map<QString, QByteArray>* civil)
{
    if (!civil || d.surfaceFile.isEmpty())
        return nullptr;
    const auto it = civil->find(d.surfaceFile);
    return it != civil->end() ? drainage::tinOf(it->first, it->second) : nullptr;
}

Node makeNode(const Drain& d, const landxml::Tin* tin)
{
    Node n;
    n.d = d;
    n.ports = ports(d, tin);
    const auto path = path3d(d, tin);
    for (const auto& v : path)
        n.path.push_back(v);
    for (size_t i = 1; i < path.size(); ++i) {
        const double h = std::hypot(path[i].x - path[i - 1].x, path[i].y - path[i - 1].y);
        if (h < 1e-6)
            continue;
        n.run.push_back({h, std::abs(path[i].z - path[i - 1].z) / h});
        n.length += h;
    }
    if (path.size() > 1 && path.back().z > path.front().z + 1e-6)
        std::reverse(n.run.begin(), n.run.end());
    return n;
}

using Nodes = std::map<QString, Node>;

const Nodes& nodesOf(const std::map<QString, QByteArray>& civil)
{
    static Nodes cache;
    for (auto it = cache.begin(); it != cache.end();)
        it = civil.count(it->first) ? std::next(it) : cache.erase(it);
    const auto same = [](const QByteArray& a, const QByteArray& b) { return a.constData() == b.constData() && a.size() == b.size(); };
    for (const auto& [file, xml] : civil) {
        if (!file.startsWith(QLatin1String("SurfaceDrain")) || !isSurfaceDrain(xml))
            continue;
        Node& n = cache[file];
        const auto surface = [&](const Drain& d) {
            const auto s = civil.find(d.surfaceFile);
            return s != civil.end() ? s->second : QByteArray();
        };
        if (!n.xml.isEmpty() && same(n.xml, xml) && same(n.surface, surface(n.d)))
            continue;
        Drain d;
        if (!fromXml(xml, d)) {
            cache.erase(file);
            continue;
        }
        n = makeNode(d, tinIn(d, &civil));
        n.xml = xml;
        n.surface = surface(d);
    }
    return cache;
}

// Distância de p ao caminho (planta).
double distance(const WorldPoint& p, const std::vector<ModelerEntity::V3>& path)
{
    double best = 1e18;
    for (size_t i = 1; i < path.size(); ++i) {
        const double dx = path[i].x - path[i - 1].x, dy = path[i].y - path[i - 1].y, l2 = dx * dx + dy * dy;
        const double t = l2 > 0 ? std::clamp(((p.x - path[i - 1].x) * dx + (p.y - path[i - 1].y) * dy) / l2, 0.0, 1.0) : 0.0;
        best = std::min(best, std::hypot(p.x - path[i - 1].x - dx * t, p.y - path[i - 1].y - dy * t));
    }
    return best;
}

// A água de "a" entra em "b"?
bool feeds(const Node& a, const Node& b)
{
    for (const Port& o : a.ports) {
        if (!o.out)
            continue;
        bool atOut = false;
        for (const Port& i : b.ports) {
            const bool near = dist(o.p, i.p) <= kTouch;
            if (near && !i.out)
                return true;
            atOut = atOut || near;
        }
        // Afluente no meio de um canal (duas saídas no mesmo lugar não se alimentam).
        if (!atOut && b.path.size() > 1 && distance(o.p, b.path) <= kTouch)
            return true;
    }
    return false;
}

bool touches(const Node& a, const Node& b) { return feeds(a, b) || feeds(b, a); }

struct Result
{
    double minCapacity = 0, maxVelocity = 0, depth = 0;
    bool overflow = false, erosion = false;
};
Result check(const Device& dev, const Node& n, double in, double own)
{
    Result r;
    const Channel c = channelOf(dev);
    if (!c.valid || n.run.empty())
        return r;
    r.minCapacity = 1e18;
    double s = 0;
    for (const Segment& g : n.run) {
        s += g.length;
        const double q = in + own * (n.length > 0 ? s / n.length : 1), cap = capacity(dev, g.slope);
        r.minCapacity = std::min(r.minCapacity, cap);
        if (q <= 0)
            continue;
        if (q > cap * (1 + 1e-9)) {
            r.overflow = true;
            continue;
        }
        const double v = velocity(dev, g.slope, q);
        r.maxVelocity = std::max(r.maxVelocity, v);
        r.depth = std::max(r.depth, normalDepth(dev, g.slope, q));
        r.erosion = r.erosion || v > c.maxVelocity;
    }
    return r;
}

double ownFlow(const Node& n, const Device* dev)
{
    // Método racional: C (adimensional), i em mm/h, área em m².
    const double sheet = dev && dev->linear ? n.d.runoff * n.d.rainfall * n.d.catchWidth * n.length / 3.6e6 : 0.0;
    return sheet + n.d.extraFlow;
}

WorldPoint local(const Drain& d, double x, double y, const Device& dev) // cm, no eixo da peça -> planta
{
    if (dev.outletAhead) {
        const double t = x;
        x = y;
        y = -t;
    }
    x /= 100;
    y *= (d.flip ? -1.0 : 1.0) / 100;
    const double c = std::cos(d.direction), s = std::sin(d.direction);
    const WorldPoint o = d.points.front().p;
    return {o.x + c * x - s * y, o.y + s * x + c * y};
}

// Medidas em planta de uma peça de ponto (cm) que interessam para ligar.
struct Plan
{
    double x0 = 0, x1 = 0, y0 = 0, y1 = 0;
    double floor = 0; // entrada de descida: cota do fundo na saída
};
Plan planOf(const Device& dev)
{
    Plan b{1e9, -1e9, 1e9, -1e9, 0};
    for (const Part& p : dev.parts) {
        if (p.profile || p.stones)
            continue;
        for (const auto& [x, y] : p.outline.pts)
            b = {std::min(b.x0, x), std::max(b.x1, x), std::min(b.y0, y), std::max(b.y1, y), 0};
    }
    // Fundo na saída: a laje (plana) que passa pelo eixo, avaliada na ponta.
    double best = -1e9;
    for (const Part& p : dev.parts) {
        double lo = 1e9, hi = -1e9, y = 1e9;
        for (const auto& t : p.top)
            y = std::min(y, t[1]);
        for (const auto& t : p.top)
            if (t[1] < b.y0 + 15) {
                lo = std::min(lo, t[0]);
                hi = std::max(hi, t[0]);
            }
        if (p.top.size() < 3 || y > b.y0 + 15 || lo > -5 || hi < 5)
            continue;
        double z = 0;
        int k = 0;
        for (const auto& t : p.top)
            if (t[1] < b.y0 + 15) {
                z += t[2];
                ++k;
            }
        best = std::max(best, z / k);
    }
    if (best > -1e8)
        b.floor = best;
    return b;
}

bool isInlet(const Device& d) { return d.family.startsWith(QLatin1String("EDA")); }
bool isBox(const Device& d) { return d.family.startsWith(QLatin1String("CC")); }

} // namespace

// ---------------------------------------------------------------- Canal

Channel channelOf(const Device& dev)
{
    Channel c;
    if (!dev.linear || dev.parts.empty() || dev.family == QLatin1String("TSS"))
        return c;
    const Profile& p = profileOf(dev);
    if (p.z.empty())
        return c;
    c.full = p.rim - p.base;
    const QString m = dev.parts.front().material;
    if (m == QLatin1String("grass")) {
        c.n = 0.027;
        c.maxVelocity = 1.5;
    } else if (m == QLatin1String("soil")) {
        c.n = 0.022;
        c.maxVelocity = 0.8;
    }
    if (dev.family.startsWith(QLatin1Char('D'))) {
        c.chute = true;
        c.maxVelocity = 0;
        for (const Part& q : dev.parts)
            if (q.steps.rise > 0) { // a e b do álbum
                c.width = q.steps.width / 100;
                c.full = q.steps.cover / 100;
            }
        if (c.width <= 0) {
            const Section s = sectionAt(dev, c.full);
            c.width = s.top;
            c.full = s.top > 0 ? s.area / s.top : 0; // altura média das paredes
        }
    } else if (dev.family.startsWith(QLatin1String("VP"))) {
        // Folga: 20 % da altura sem revestimento de concreto; 10 cm revestida (tabela 36, até 0,25 m³/s).
        c.freeboard = m == QLatin1String("concrete") ? std::min(0.10, c.full / 2) : 0.2 * c.full;
    }
    c.valid = c.full > 0.01;
    return c;
}

Section sectionAt(const Device& dev, double depth)
{
    Section s;
    const Profile& p = profileOf(dev);
    if (p.z.empty() || depth <= 0)
        return s;
    const double level = p.base + depth;
    size_t a = p.bottom, b = p.bottom;
    while (a > 0 && p.z[a - 1] < level)
        --a;
    while (b + 1 < p.z.size() && p.z[b + 1] < level)
        ++b;
    for (size_t i = a; i <= b; ++i) {
        s.area += (level - p.z[i]) * kStep;
        s.perimeter += i > a ? std::hypot(kStep, p.z[i] - p.z[i - 1]) : 0.0;
    }
    // As duas margens, da última coluna até a linha d'água.
    s.perimeter += (level - p.z[a]) + (level - p.z[b]);
    s.top = double(b - a + 1) * kStep;
    s.depth = depth;
    return s;
}

namespace {
double manning(const Device& dev, const Channel& c, double depth, double slope)
{
    const Section s = sectionAt(dev, depth);
    return s.perimeter > 0 ? s.area * std::pow(s.area / s.perimeter, 2.0 / 3) * std::sqrt(std::max(0.0, slope)) / c.n : 0.0;
}
} // namespace

double capacity(const Device& dev, double slope)
{
    const Channel c = channelOf(dev);
    if (!c.valid)
        return 0;
    if (c.chute)
        return 2.07 * std::pow(c.width, 0.9) * std::pow(c.full, 1.6);
    // Valeta revestida: a folga cresce com a vazão (tabela 36).
    if (dev.parts.front().material == QLatin1String("concrete") && c.freeboard > 0) {
        double q = 0;
        for (const auto& [limit, f] : {std::pair{0.25, 0.10}, {0.56, 0.13}, {0.84, 0.14}, {1.40, 0.15}, {2.80, 0.18}, {1e9, 0.20}}) {
            const double now = std::min(limit, manning(dev, c, std::max(c.full / 2, c.full - f), slope));
            q = std::max(q, now);
            if (now < limit)
                break;
        }
        return q;
    }
    return manning(dev, c, c.full - c.freeboard, slope);
}

double normalDepth(const Device& dev, double slope, double q)
{
    const Channel c = channelOf(dev);
    if (!c.valid || q > capacity(dev, slope) * (1 + 1e-9))
        return -1;
    if (q <= 0)
        return 0;
    if (c.chute)
        return std::pow(q / (2.07 * std::pow(c.width, 0.9)), 1 / 1.6);
    double lo = 0, hi = c.full;
    for (int i = 0; i < 40; ++i) {
        const double mid = (lo + hi) / 2;
        (manning(dev, c, mid, slope) < q ? lo : hi) = mid;
    }
    return hi;
}

double velocity(const Device& dev, double slope, double q)
{
    if (channelOf(dev).chute)
        return 0;
    const double h = normalDepth(dev, slope, q);
    const double a = h > 0 ? sectionAt(dev, h).area : 0;
    return a > 0 ? q / a : 0;
}

// ---------------------------------------------------------------- Rede

std::vector<Port> ports(const Drain& d, const landxml::Tin* tin)
{
    std::vector<Port> out;
    const Device* dev = device(d.code);
    const auto path = path3d(d, tin);
    if (!dev || path.empty())
        return out;
    if (dev->linear) {
        if (path.size() < 2)
            return out;
        const auto& a = path.front();
        const auto& b = path.back();
        const auto& a2 = path[1];
        const auto& b2 = path[path.size() - 2];
        const bool forward = a.z > b.z - 1e-6; // plano: no sentido do desenho
        out.push_back({{a.x, a.y}, a.z, !forward, false, std::atan2(a.y - a2.y, a.x - a2.x), !d.flip});
        out.push_back({{b.x, b.y}, b.z, forward, false, std::atan2(b.y - b2.y, b.x - b2.x), d.flip});
        return out;
    }
    const double z = path.front().z, side = d.flip ? -1.0 : 1.0;
    const Plan b = planOf(*dev);
    out.push_back({local(d, 0, 0, *dev), z, false, false, d.direction});
    if (isInlet(*dev)) {
        out.push_back({local(d, b.x0, 0, *dev), z, false, false, d.direction});
        out.push_back({local(d, b.x1, 0, *dev), z, false, false, d.direction});
        out.push_back({local(d, 0, b.y0, *dev), z + b.floor / 100, true, true, d.direction - side * std::acos(0.0)});
    } else if (isBox(*dev)) {
        if (dev->outletAhead) { // talvegue: entra por trás e pelos lados
            out.push_back({local(d, 0, -70, *dev), z, false, false, d.direction});
            out.push_back({local(d, b.x0, 0, *dev), z, false, false, d.direction});
            out.push_back({local(d, b.x1, 0, *dev), z, false, false, d.direction});
            out.push_back({local(d, 0, 70, *dev), z + dev->invertZ / 100, true, true, d.direction});
        } else {
            out.push_back({local(d, b.x0, 0, *dev), z, false, false, d.direction});
            out.push_back({local(d, b.x1, 0, *dev), z, false, false, d.direction});
            out.push_back({local(d, 0, 20, *dev), z + dev->invertZ / 100, true, true, d.direction + side * std::acos(0.0)});
        }
    }
    return out;
}

Flow flowOf(const QString& file, const Drain& d, const std::map<QString, QByteArray>* civil)
{
    Flow f;
    static const Nodes none;
    const Nodes& nodes = civil ? nodesOf(*civil) : none;
    const Node self = makeNode(d, tinIn(d, civil));
    const Device* dev = device(d.code);
    std::set<QString> open{file}; // em cálculo: uma volta na rede não soma de novo
    std::function<double(const Node&, const QString&, std::vector<QString>*)> inflow = [&](const Node& to, const QString& me, std::vector<QString>* names) {
        double q = 0;
        for (const auto& [other, n] : nodes) {
            if (other == me || open.count(other) || !feeds(n, to))
                continue;
            if (names)
                names->push_back(n.d.name);
            open.insert(other);
            q += inflow(n, other, nullptr) + ownFlow(n, device(n.d.code));
            open.erase(other);
        }
        return q;
    };
    f.own = ownFlow(self, dev);
    f.in = inflow(self, file, &f.upstream);
    f.out = f.in + f.own;
    for (const auto& [other, n] : nodes)
        if (other != file && feeds(self, n))
            f.downstream.push_back(n.d.name);
    if (!dev || !dev->linear)
        return f;
    const Result r = check(*dev, self, f.in, f.own);
    f.minCapacity = r.minCapacity;
    f.maxVelocity = r.maxVelocity;
    f.depth = r.depth;
    f.overflow = r.overflow;
    f.erosion = r.erosion;
    const double perMetre = self.length > 0 ? (f.own - d.extraFlow) / self.length : 0;
    if (perMetre > 0 && r.minCapacity < 1e17)
        f.criticalLength = std::max(0.0, (r.minCapacity - f.in - d.extraFlow) / perMetre);
    if (r.overflow || r.erosion) {
        // O menor da mesma família que atende; se nenhum, o menor do grupo.
        const Device* best = nullptr;
        double bestArea = 1e18;
        for (const bool family : {true, false}) {
            for (const Device& o : catalog()) {
                if (!o.linear || o.code == dev->code || o.group != dev->group || (o.family == dev->family) != family)
                    continue;
                const Channel c = channelOf(o);
                const double area = c.chute ? c.width * c.full : sectionAt(o, c.full).area;
                if (!c.valid || area >= bestArea)
                    continue;
                const Result t = check(o, self, f.in, f.own);
                if (!t.overflow && !t.erosion) {
                    best = &o;
                    bestArea = area;
                }
            }
            if (best)
                break;
        }
        if (best)
            f.suggestion = best->code;
    }
    return f;
}

std::set<QString> connected(const std::set<QString>& files, const std::map<QString, QByteArray>& civil)
{
    const Nodes& nodes = nodesOf(civil);
    std::set<QString> out;
    std::vector<QString> queue;
    for (const QString& f : files)
        if (nodes.count(f) && out.insert(f).second)
            queue.push_back(f);
    while (!queue.empty()) {
        const Node& n = nodes.at(queue.back());
        queue.pop_back();
        for (const auto& [f, o] : nodes)
            if (!out.count(f) && touches(n, o)) {
                out.insert(f);
                queue.push_back(f);
            }
    }
    return out;
}

std::map<QString, Drain> follow(const QString& file, const Drain& before, const Drain& after, const std::map<QString, QByteArray>& civil)
{
    std::map<QString, Drain> out;
    const Nodes& nodes = nodesOf(civil);
    std::set<QString> done{file};
    std::function<void(const Drain&, const Drain&)> push = [&](const Drain& a, const Drain& b) {
        const auto pa = ports(a, tinIn(a, &civil)), pb = ports(b, tinIn(b, &civil));
        if (pa.size() != pb.size())
            return;
        std::vector<std::pair<QString, std::pair<Drain, Drain>>> next;
        for (const auto& [f, n] : nodes) {
            if (done.count(f))
                continue;
            const Device* dev = device(n.d.code);
            Drain moved = n.d;
            bool changed = false;
            auto shift = [&](Vertex& v, size_t k) {
                v.p = {v.p.x + pb[k].p.x - pa[k].p.x, v.p.y + pb[k].p.y - pa[k].p.y};
                v.z += pb[k].z - pa[k].z;
                changed = true;
            };
            auto still = [&](size_t k) { return dist(pa[k].p, pb[k].p) < 1e-6 && std::abs(pa[k].z - pb[k].z) < 1e-6; };
            if (dev && dev->linear) {
                for (Vertex* v : {&moved.points.front(), &moved.points.back()})
                    for (size_t k = 0; k < pa.size(); ++k)
                        if (dist(v->p, pa[k].p) <= kTouch) {
                            if (!still(k))
                                shift(*v, k);
                            break;
                        }
            } else {
                for (size_t k = 0; k < pa.size() && !changed; ++k)
                    for (const Port& q : n.ports)
                        if (dist(q.p, pa[k].p) <= kTouch) {
                            if (!still(k))
                                shift(moved.points.front(), k);
                            break;
                        }
            }
            if (changed) {
                done.insert(f);
                out[f] = moved;
                next.push_back({f, {n.d, moved}});
            }
        }
        for (const auto& [f, pair] : next)
            push(pair.first, pair.second);
    };
    push(before, after);
    return out;
}

std::optional<Near> nearestPort(const WorldPoint& p, double tolerance, const std::map<QString, QByteArray>& civil, bool outOnly)
{
    std::optional<Near> best;
    double d = tolerance;
    for (const auto& [f, n] : nodesOf(civil))
        for (const Port& q : n.ports)
            if ((q.out || !outOnly) && dist(q.p, p) <= d) {
                d = dist(q.p, p);
                best = Near{q, n.d.name};
            }
    return best;
}

void attach(Drain& d, const Port& port)
{
    const Device* dev = device(d.code);
    if (!dev || dev->linear)
        return;
    d.direction = port.direction;
    d.points = {{port.p, port.z, port.invert}};
    // A entrada da peça (e não a origem) encosta na ponta que chega.
    double x = 0, y = 0;
    if (isInlet(*dev) || (isBox(*dev) && !dev->outletAhead)) {
        x = planOf(*dev).x0;
        d.flip = port.left; // do mesmo lado que a seção da sarjeta
    }
    else if (isBox(*dev))
        y = -70;
    const WorldPoint in = local(d, x, y, *dev);
    d.points.front().p = {2 * port.p.x - in.x, 2 * port.p.y - in.y};
}

} // namespace surfdrain
