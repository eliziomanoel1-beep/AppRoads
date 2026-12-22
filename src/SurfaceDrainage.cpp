// Drenagem superficial (DNIT IPR-736) como objetos paramétricos. Veja SurfaceDrainage.h.
#include "SurfaceDrainage.h"

#include "CivilStyles.h"
#include "Drainage.h"
#include "Solid3D.h"
#include "SurfaceFlow.h"

#include <QCoreApplication>
#include <QDomDocument>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

#include <algorithm>
#include <cmath>
#include <set>

namespace surfdrain {

namespace {

constexpr double kPi = 3.14159265358979323846;
using V3 = ModelerEntity::V3;

struct Dr // mesmo contexto de tradução do módulo de drenagem
{
    Q_DECLARE_TR_FUNCTIONS(drainage)
};
QString num(double v, int decimals) { return QString::number(v, 'f', decimals); }

double cross(const std::pair<double, double>& o, const std::pair<double, double>& a, const std::pair<double, double>& b)
{
    return (a.first - o.first) * (b.second - o.second) - (a.second - o.second) * (b.first - o.first);
}

double signedArea(const std::vector<std::pair<double, double>>& p)
{
    double a = 0;
    for (size_t i = 0; i < p.size(); ++i) {
        const auto& u = p[i];
        const auto& v = p[(i + 1) % p.size()];
        a += u.first * v.second - v.first * u.second;
    }
    return a / 2;
}

// Triângulos de um polígono simples anti-horário (corte de orelhas): as pontas do corpo varrido.
std::vector<std::array<int, 3>> triangulate(const std::vector<std::pair<double, double>>& p)
{
    std::vector<std::array<int, 3>> out;
    std::vector<int> idx(p.size());
    for (size_t i = 0; i < p.size(); ++i)
        idx[i] = int(i);
    while (idx.size() > 3) {
        bool cut = false;
        for (size_t i = 0; i < idx.size(); ++i) {
            const int a = idx[(i + idx.size() - 1) % idx.size()], b = idx[i], c = idx[(i + 1) % idx.size()];
            const double turn = cross(p[size_t(a)], p[size_t(b)], p[size_t(c)]);
            if (turn <= 1e-9)
                continue; // côncavo ou alinhado (fica para depois: a malha não pode abrir)
            bool ear = true;
            for (int k : idx) {
                if (k == a || k == b || k == c)
                    continue;
                if (cross(p[size_t(a)], p[size_t(b)], p[size_t(k)]) >= 0 && cross(p[size_t(b)], p[size_t(c)], p[size_t(k)]) >= 0
                    && cross(p[size_t(c)], p[size_t(a)], p[size_t(k)]) >= 0) {
                    ear = false;
                    break;
                }
            }
            if (!ear)
                continue;
            out.push_back({a, b, c});
            idx.erase(idx.begin() + long(i));
            cut = true;
            break;
        }
        if (!cut)
            return out; // polígono que se cruza: fica o que deu
    }
    if (idx.size() == 3)
        out.push_back({idx[0], idx[1], idx[2]});
    return out;
}

// Base local em cada ponto do caminho: r = para a direita, já com a mitra da curva.
struct Station
{
    V3 p;
    double rx = 0, ry = 0;
    bool bend = false;
};

std::vector<Station> stations(const std::vector<V3>& path)
{
    std::vector<Station> out;
    const size_t n = path.size();
    for (size_t i = 0; i < n; ++i) {
        auto dirOf = [&](size_t a, size_t b, double& x, double& y) {
            x = path[b].x - path[a].x;
            y = path[b].y - path[a].y;
            const double l = std::hypot(x, y);
            x /= l;
            y /= l;
        };
        double ax = 0, ay = 0, bx = 0, by = 0;
        if (i > 0)
            dirOf(i - 1, i, ax, ay);
        if (i + 1 < n)
            dirOf(i, i + 1, bx, by);
        if (i == 0) {
            ax = bx;
            ay = by;
        } else if (i + 1 == n) {
            bx = ax;
            by = ay;
        }
        Station s;
        s.p = path[i];
        double mx = ay + by, my = -(ax + bx); // soma das normais à direita (dy, -dx)
        const double ml = std::hypot(mx, my);
        if (ml < 1e-6) {
            mx = ay;
            my = -ax;
        } else {
            mx /= ml;
            my /= ml;
        }
        const double c = std::max(0.25, mx * ay - my * ax); // cosseno da meia deflexão
        s.rx = mx / c;
        s.ry = my / c;
        s.bend = i > 0 && i + 1 < n && std::abs(ax * by - ay * bx) > 0.02;
        out.push_back(s);
    }
    return out;
}

V3 onSection(const Station& s, double x, double z) { return {s.p.x + s.rx * x, s.p.y + s.ry * x, s.p.z + z}; }

// Corpo da seção varrida pelo caminho (malha fechada, com mitra nas curvas).
std::shared_ptr<ModelerEntity> sweepMesh(const std::vector<Station>& st, std::vector<std::pair<double, double>> sec)
{
    if (st.size() < 2 || sec.size() < 3)
        return nullptr;
    if (signedArea(sec) < 0)
        std::reverse(sec.begin(), sec.end());
    auto m = std::make_shared<ModelerEntity>();
    const int n = int(sec.size()), last = int(st.size()) - 1;
    for (const Station& s : st)
        for (const auto& [x, z] : sec)
            m->verts.push_back(onSection(s, x, z));
    for (int i = 0; i <= last; ++i)
        for (int k = 0; k < n; ++k) {
            const int k1 = (k + 1) % n, a = i * n + k, b = i * n + k1;
            if (i == 0 || i == last || st[size_t(i)].bend)
                m->edges.push_back({a, b});
            if (i < last) {
                m->edges.push_back({a, a + n});
                m->tris.push_back({a, a + n, b + n});
                m->tris.push_back({a, b + n, b});
            }
        }
    for (const auto& t : triangulate(sec)) {
        m->tris.push_back({t[0], t[1], t[2]});                                           // começo: normal para trás
        m->tris.push_back({last * n + t[0], last * n + t[2], last * n + t[1]});           // fim
    }
    m->fverts = m->verts;
    return m;
}

// Faixa ao longo do caminho, entre x0 e x1 da seção, com fundo e topo por trecho: degraus, paredes
// de descida e blocos de ancoragem. Fundo e topo podem saltar de um trecho para o outro.
struct Cell
{
    double s0 = 0, s1 = 0;               // distância em planta
    double bottom0 = 0, bottom1 = 0, top0 = 0, top1 = 0; // cotas
};

// Distância em planta de cada estação.
std::vector<double> runs(const std::vector<Station>& st)
{
    std::vector<double> run(st.size(), 0.0);
    for (size_t i = 1; i < st.size(); ++i)
        run[i] = run[i - 1] + std::hypot(st[i].p.x - st[i - 1].p.x, st[i].p.y - st[i - 1].p.y);
    return run;
}

Station stationAt(const std::vector<Station>& st, const std::vector<double>& run, double s)
{
    size_t i = 1;
    while (i + 1 < st.size() && run[i] < s)
        ++i;
    const double t = std::clamp((s - run[i - 1]) / (run[i] - run[i - 1]), 0.0, 1.0);
    const Station &a = st[i - 1], &b = st[i];
    Station out;
    out.p = {a.p.x + (b.p.x - a.p.x) * t, a.p.y + (b.p.y - a.p.y) * t, a.p.z + (b.p.z - a.p.z) * t};
    out.rx = a.rx + (b.rx - a.rx) * t;
    out.ry = a.ry + (b.ry - a.ry) * t;
    return out;
}

void addStrip(ModelerEntity& m, const std::vector<Station>& st, const std::vector<double>& run, double x0, double x1, const std::vector<Cell>& cells)
{
    constexpr double eps = 1e-6;
    const size_t n = cells.size();
    std::vector<std::vector<double>> levels(n + 1); // cotas em cada divisa
    for (size_t i = 0; i <= n; ++i) {
        std::vector<double>& l = levels[i];
        if (i > 0)
            l.insert(l.end(), {cells[i - 1].bottom1, cells[i - 1].top1});
        if (i < n)
            l.insert(l.end(), {cells[i].bottom0, cells[i].top0});
        std::sort(l.begin(), l.end());
        l.erase(std::unique(l.begin(), l.end(), [](double a, double b) { return b - a < eps; }), l.end());
    }
    std::vector<int> first(n + 1);
    for (size_t i = 0; i <= n; ++i) {
        const Station s = stationAt(st, run, i < n ? cells[i].s0 : cells[n - 1].s1);
        first[i] = int(m.verts.size());
        for (double z : levels[i])
            for (double x : {x0, x1})
                m.verts.push_back({s.p.x + s.rx * x, s.p.y + s.ry * x, z});
    }
    auto at = [&](size_t i, size_t k, int side) { return first[i] + int(k) * 2 + side; };
    auto quad = [&](int a, int b, int c, int d) {
        m.tris.push_back({a, b, c});
        m.tris.push_back({a, c, d});
    };
    auto find = [&](size_t i, double z) {
        size_t k = 0;
        while (k + 1 < levels[i].size() && levels[i][k] < z - eps)
            ++k;
        return k;
    };
    for (size_t i = 0; i < n; ++i) {
        const Cell& c = cells[i];
        const size_t b0 = find(i, c.bottom0), t0 = find(i, c.top0), b1 = find(i + 1, c.bottom1), t1 = find(i + 1, c.top1);
        quad(at(i, t0, 0), at(i, t0, 1), at(i + 1, t1, 1), at(i + 1, t1, 0)); // topo
        quad(at(i, b0, 0), at(i + 1, b1, 0), at(i + 1, b1, 1), at(i, b0, 1)); // fundo
        for (int side : {0, 1}) {                                              // lados
            size_t a = b0, b = b1;
            while (a < t0 || b < t1) {
                const bool left = a < t0 && (b == t1 || double(a - b0 + 1) / double(t0 - b0) <= double(b - b1 + 1) / double(t1 - b1));
                const int p = at(i, a, side), q = at(i + 1, b, side), r = left ? at(i, a + 1, side) : at(i + 1, b + 1, side);
                if (side == 1)
                    m.tris.push_back({p, q, r});
                else
                    m.tris.push_back({p, r, q});
                left ? ++a : ++b;
            }
            m.edges.push_back({at(i, t0, side), at(i + 1, t1, side)});
            m.edges.push_back({at(i, b0, side), at(i + 1, b1, side)});
        }
    }
    for (size_t i = 0; i <= n; ++i) { // faces atravessadas: pontas e espelhos dos degraus
        std::set<size_t> cut;
        for (size_t k = 0; k + 1 < levels[i].size(); ++k) {
            const double z = (levels[i][k] + levels[i][k + 1]) / 2;
            const bool before = i > 0 && z > cells[i - 1].bottom1 && z < cells[i - 1].top1, after = i < n && z > cells[i].bottom0 && z < cells[i].top0;
            if (before == after)
                continue;
            const int a = at(i, k, 0), b = at(i, k, 1), c = at(i, k + 1, 1), d = at(i, k + 1, 0);
            if (after)
                quad(a, b, c, d);
            else
                quad(a, d, c, b);
            m.edges.push_back({a, d});
            m.edges.push_back({b, c});
            cut.insert(k);
            cut.insert(k + 1);
        }
        for (size_t k : cut)
            m.edges.push_back({at(i, k, 0), at(i, k, 1)});
    }
}

// Blocos de ancoragem sob uma seção inclinada (descidas tipo rápido).
std::shared_ptr<ModelerEntity> anchorMesh(const std::vector<Station>& st, const Part::Anchors& a, double zScale)
{
    if (st.size() < 2)
        return nullptr;
    const auto run = runs(st);
    const double total = run.back(), t = std::min(a.thickness / 100, total), step = a.spacing / 100 / zScale;
    const bool down = st.back().p.z <= st.front().p.z;
    auto m = std::make_shared<ModelerEntity>();
    auto block = [&](double s) {
        const double z0 = stationAt(st, run, s).p.z + a.under / 100 * zScale, z1 = stationAt(st, run, s + t).p.z + a.under / 100 * zScale;
        const double low = std::min(z0, z1) - a.depth / 100;
        addStrip(*m, st, run, -a.width / 200, a.width / 200, {{s, s + t, low, low, z0, z1}});
    };
    // A partir de cima, uma a cada "spacing", e uma em cada ponta.
    for (double s = 0; s < total - 2 * t && m->verts.size() < 40000; s += step)
        block(down ? s : total - t - s);
    block(down ? total - t : 0);
    m->fverts = m->verts;
    return m;
}

// Degraus sob a linha do talude: um "espelho" constante; o piso muda com a inclinação.
struct Flight
{
    std::vector<Station> st;             // de cima para baixo
    std::vector<double> run;
    struct Tread
    {
        double s0, s1, z;
    };
    std::vector<Tread> treads;
};

Flight flightOf(std::vector<V3> path, const Part::Steps& k)
{
    Flight f;
    if (path.size() < 2)
        return f;
    if (path.back().z > path.front().z)
        std::reverse(path.begin(), path.end());
    f.st = stations(path);
    f.run = runs(f.st);
    const double total = f.run.back(), drop = path.front().z - path.back().z, cosine = total / std::hypot(total, drop);
    const double below = k.freeboard / 100 - k.cover / 100 / cosine, rise = k.rise / 100;
    // A quina de cada degrau encosta na linha paralela ao talude, "cover" abaixo da borda.
    double z = f.st.front().p.z + below - (drop > rise ? k.start / 100 : 0.0), from = 0;
    for (size_t i = 1; i < f.st.size(); ++i) {
        const double a = f.st[i - 1].p.z + below, b = f.st[i].p.z + below;
        while (b < z - 1e-6 && f.treads.size() < 5000) {
            const double s = f.run[i - 1] + (f.run[i] - f.run[i - 1]) * std::clamp((a - z) / (a - b), 0.0, 1.0);
            if (s >= total - 1e-3)
                break;
            if (s > from + 1e-3)
                f.treads.push_back({from, s, z});
            from = std::max(from, s);
            z -= rise;
        }
    }
    f.treads.push_back({from, total, z});
    return f;
}

std::shared_ptr<ModelerEntity> stepsMesh(const Flight& f, const Part::Steps& k)
{
    if (f.treads.empty())
        return nullptr;
    const double total = f.run.back(), slab = k.slab / 100, half = k.width / 200, wall = k.wall / 100;
    const bool stepped = f.treads.size() > 1;
    // Blocos: sob o começo, sob um espelho a cada "spacing" e no fim.
    std::vector<std::array<double, 3>> blocks; // de, até, profundidade abaixo da laje
    if (stepped) {
        blocks.push_back({0, std::min(slab, total), k.block / 100});
        double last = 0;
        for (size_t i = 0; i + 1 < f.treads.size(); ++i)
            if (f.treads[i].s1 - last >= k.spacing / 100 - 1e-3) {
                last = f.treads[i].s1;
                blocks.push_back({std::max(0.0, last - slab), last, k.block / 100});
            }
        blocks.push_back({std::max(0.0, total - slab), total, k.end / 100});
    }
    std::vector<double> cuts = f.run;
    for (const auto& t : f.treads)
        cuts.insert(cuts.end(), {t.s1, std::max(0.0, t.s1 - slab)});
    for (const auto& b : blocks)
        cuts.insert(cuts.end(), {b[0], b[1]});
    std::sort(cuts.begin(), cuts.end());
    std::vector<double> s;
    for (double c : cuts)
        if (s.empty() || c - s.back() > 1e-4)
            s.push_back(c);
    std::vector<Cell> floor, side;
    const double edge = k.freeboard / 100;
    size_t ti = 0, bi = 0;
    for (size_t i = 0; i + 1 < s.size(); ++i) {
        const double mid = (s[i] + s[i + 1]) / 2;
        while (ti + 1 < f.treads.size() && f.treads[ti].s1 < mid)
            ++ti;
        double top = f.treads[ti].z, bottom = top - slab;
        // O espelho desce até a laje do degrau seguinte.
        for (size_t j = ti + 1; j < f.treads.size() && f.treads[j].s0 - slab < mid; ++j)
            bottom = f.treads[j].z - slab;
        while (bi + 1 < blocks.size() && blocks[bi][1] < mid)
            ++bi;
        for (size_t j = bi; j < blocks.size() && blocks[j][0] < mid; ++j)
            if (mid < blocks[j][1])
                bottom = std::min(bottom, (j + 1 == blocks.size() ? f.treads.back().z : bottom + slab) - slab - blocks[j][2]);
        // Paredes: do fundo até a borda, paralela ao talude.
        const double t0 = stationAt(f.st, f.run, s[i]).p.z + edge, t1 = stationAt(f.st, f.run, s[i + 1]).p.z + edge;
        if (i == 0 && stepped && k.start > 0)
            top += k.start / 100; // espelho da chegada
        floor.push_back({s[i], s[i + 1], bottom, bottom, top, top});
        side.push_back({s[i], s[i + 1], bottom, bottom, std::max(t0, bottom + 0.01), std::max(t1, bottom + 0.01)});
    }
    auto m = std::make_shared<ModelerEntity>();
    addStrip(*m, f.st, f.run, -half, half, floor);
    addStrip(*m, f.st, f.run, -half - wall, -half, side);
    addStrip(*m, f.st, f.run, half, half + wall, side);
    m->fverts = m->verts;
    return m;
}

// Corpo entre duas faces ponto a ponto (mesma planta ou não). Pontos em que as faces se tocam viram um só.
std::shared_ptr<ModelerEntity> slabMesh(std::vector<V3> base, std::vector<V3> top)
{
    std::vector<std::pair<double, double>> flat;
    for (const V3& v : base)
        flat.push_back({v.x - base[0].x, v.y - base[0].y});
    if (signedArea(flat) < 0) { // espelhado
        std::reverse(flat.begin(), flat.end());
        std::reverse(base.begin(), base.end());
        std::reverse(top.begin(), top.end());
    }
    auto m = std::make_shared<ModelerEntity>();
    const int n = int(base.size());
    m->verts = base;
    std::vector<int> up(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) {
        const V3 &a = base[size_t(i)], &b = top[size_t(i)];
        const bool same = std::abs(a.x - b.x) + std::abs(a.y - b.y) + std::abs(a.z - b.z) < 1e-6;
        up[size_t(i)] = same ? i : int(m->verts.size());
        if (!same)
            m->verts.push_back(b);
    }
    auto tri = [&](int a, int b, int c) {
        if (a != b && b != c && c != a)
            m->tris.push_back({a, b, c});
    };
    for (int i = 0; i < n; ++i) {
        const int j = (i + 1) % n, ui = up[size_t(i)], uj = up[size_t(j)];
        tri(i, j, uj);
        tri(i, uj, ui);
        m->edges.push_back({i, j});
        if (ui != i || uj != j)
            m->edges.push_back({ui, uj});
        if (ui != i)
            m->edges.push_back({i, ui});
    }
    for (const auto& t : triangulate(flat)) {
        tri(t[0], t[2], t[1]);
        tri(up[size_t(t[0])], up[size_t(t[1])], up[size_t(t[2])]);
    }
    m->fverts = m->verts;
    return m;
}

// Pedras de mão ilustrativas (Ø 15 a 25 cm) espalhadas numa planta (cm); sempre iguais para o mesmo dispositivo.
template <typename At>
std::shared_ptr<ModelerEntity> stonesMesh(const std::vector<std::pair<double, double>>& region, double z0, double z1, bool flip, At at)
{
    auto m = std::make_shared<ModelerEntity>();
    double x0 = 1e9, x1 = -1e9, y0 = 1e9, y1 = -1e9;
    for (const auto& [x, y] : region) {
        x0 = std::min(x0, x);
        x1 = std::max(x1, x);
        y0 = std::min(y0, y);
        y1 = std::max(y1, y);
    }
    const double pitch = std::max(27.0, std::sqrt((x1 - x0) * (y1 - y0) / 500)); // no máximo umas 500 pedras
    unsigned seed = 736;
    auto rnd = [&] {
        seed = seed * 1103515245u + 12345u;
        return double((seed >> 16) & 0x7fff) / 32767.0;
    };
    auto inside = [&](double x, double y, double r) {
        for (size_t i = 0; i < region.size(); ++i) {
            const auto &a = region[i], &b = region[(i + 1) % region.size()];
            if (cross(a, b, {x, y}) / std::hypot(b.first - a.first, b.second - a.second) < r)
                return false; // a planta é convexa e anti-horária
        }
        return true;
    };
    for (double gx = x0 + pitch / 2; gx < x1; gx += pitch)
        for (double gy = y0 + pitch / 2; gy < y1; gy += pitch) {
            const double r = 7.5 + 5 * rnd(), x = gx + (rnd() - 0.5) * (pitch - 2 * r), y = gy + (rnd() - 0.5) * (pitch - 2 * r), turn = rnd() * kPi;
            if (!inside(x, y, r))
                continue;
            const int first = int(m->verts.size());
            const double h = std::min(2 * r, z1 - z0);
            for (const auto& [level, size] : {std::pair{0.0, 0.7}, std::pair{0.45, 1.0}, std::pair{1.0, 0.5}})
                for (int i = 0; i < 6; ++i) {
                    const double a = turn + i * kPi / 3, q = r * size * (i % 2 ? 0.85 : 1.0);
                    m->verts.push_back(at(x + q * std::cos(a), y + q * std::sin(a), z0 + h * level));
                }
            auto tri = [&](int a, int b, int c) {
                if (flip)
                    std::swap(b, c);
                m->tris.push_back({first + a, first + b, first + c});
            };
            for (int ring = 0; ring < 2; ++ring)
                for (int i = 0; i < 6; ++i) {
                    const int a = ring * 6 + i, b = ring * 6 + (i + 1) % 6;
                    tri(a, b, b + 6);
                    tri(a, b + 6, a + 6);
                }
            for (int i = 1; i < 5; ++i) {
                tri(0, i + 1, i);
                tri(12, 12 + i, 12 + i + 1);
            }
        }
    m->fverts = m->verts;
    return m->tris.empty() ? nullptr : m;
}

const landxml::Tin* tinFor(const Drain& d, const std::map<QString, QByteArray>* civil)
{
    if (!civil || d.surfaceFile.isEmpty())
        return nullptr;
    const auto it = civil->find(d.surfaceFile);
    return it != civil->end() ? drainage::tinOf(d.surfaceFile, it->second) : nullptr;
}

double vertexZ(const Drain& d, const Vertex& v, const landxml::Tin* tin)
{
    double z = 0;
    if (!v.fixedZ && tin && tin->elevation(v.p.x, v.p.y, z))
        return z - d.depth;
    return v.z;
}

CivilProvider& provider()
{
    static CivilProvider p;
    return p;
}

std::vector<Device>& catalogStore()
{
    static std::vector<Device> list = [] {
        QFile f(QStringLiteral(":/drainage/dnit_ipr736_superficial.json"));
        return f.open(QIODevice::ReadOnly) ? parseCatalog(f.readAll()) : std::vector<Device>();
    }();
    return list;
}

Ring ringOf(const QJsonValue& v)
{
    Ring r;
    for (const QJsonValue& p : v.toArray())
        r.pts.push_back({p.toArray().at(0).toDouble(), p.toArray().at(1).toDouble()});
    return r;
}

std::vector<std::pair<QString, double>> pairsOf(const QJsonValue& v)
{
    std::vector<std::pair<QString, double>> out;
    for (const QJsonValue& p : v.toArray()) // [["a", 30], ...]: a ordem do álbum
        out.push_back({p.toArray().at(0).toString(), p.toArray().at(1).toDouble()});
    return out;
}

QString labelOfFlow(const Measure& m) { return m.grade < 0 ? Dr::tr("Against the drawing direction") : Dr::tr("In the drawing direction"); }

} // namespace

// ---------------------------------------------------------------- Catálogo

std::vector<Device> parseCatalog(const QByteArray& json, QString* source)
{
    std::vector<Device> out;
    const QJsonObject root = QJsonDocument::fromJson(json).object();
    if (source)
        *source = root.value(QStringLiteral("fonte")).toObject().value(QStringLiteral("publicacao")).toString();
    for (const QJsonValue& fv : root.value(QStringLiteral("familias")).toArray()) {
        const QJsonObject f = fv.toObject();
        for (const QJsonValue& dv : f.value(QStringLiteral("dispositivos")).toArray()) {
            const QJsonObject o = dv.toObject();
            Device d;
            d.code = o.value(QStringLiteral("codigo")).toString();
            d.family = f.value(QStringLiteral("codigo")).toString();
            d.familyName = f.value(QStringLiteral("nome")).toString();
            d.group = f.value(QStringLiteral("grupo")).toString();
            d.drawing = o.value(QStringLiteral("desenho")).toString(f.value(QStringLiteral("desenho")).toString());
            d.note = o.value(QStringLiteral("nota")).toString(f.value(QStringLiteral("nota")).toString());
            d.linear = f.value(QStringLiteral("tipo")).toString() != QLatin1String("ponto");
            d.dims = pairsOf(o.value(QStringLiteral("medidas")));
            d.quantities = pairsOf(o.value(QStringLiteral("consumos")));
            d.outletAhead = f.value(QStringLiteral("saida")).toString() == QLatin1String("sentido");
            d.normal = o.value(QStringLiteral("normal")).toBool();
            const QJsonArray inv = o.value(QStringLiteral("fundo")).toArray();
            d.invertX = inv.at(0).toDouble();
            d.invertZ = inv.at(1).toDouble();
            for (const QJsonValue& pv : o.value(QStringLiteral("pecas")).toArray()) {
                const QJsonObject p = pv.toObject();
                Part part;
                part.material = p.value(QStringLiteral("material")).toString(QStringLiteral("concrete"));
                part.profile = p.contains(QStringLiteral("perfil"));
                part.outline = ringOf(p.value(d.linear ? QStringLiteral("secao") : part.profile ? QStringLiteral("perfil") : QStringLiteral("planta")));
                for (const QJsonValue& h : p.value(QStringLiteral("furos")).toArray())
                    part.holes.push_back(ringOf(h));
                for (const auto& [key, list] : {std::pair{"base", &part.base}, std::pair{"topo", &part.top}})
                    for (const QJsonValue& q : p.value(QLatin1String(key)).toArray())
                        list->push_back({q.toArray().at(0).toDouble(), q.toArray().at(1).toDouble(), q.toArray().at(2).toDouble()});
                if (part.base.size() != part.top.size())
                    continue;
                for (const auto& q : part.base)
                    part.outline.pts.push_back({q[0], q[1]});
                if (p.contains(QStringLiteral("pedras"))) {
                    part.stones = true;
                    part.outline = ringOf(p.value(QStringLiteral("pedras")));
                }
                const QJsonObject an = p.value(QStringLiteral("ancoras")).toObject(), st = p.value(QStringLiteral("degraus")).toObject();
                auto cm = [](const QJsonObject& from, const char* key) { return from.value(QLatin1String(key)).toDouble(); };
                if (!an.isEmpty()) {
                    part.anchors = {cm(an, "largura"), cm(an, "passo"), cm(an, "espessura"), cm(an, "altura"), cm(an, "fundo")};
                    const double w = part.anchors.width / 2, u = part.anchors.under, b = u - part.anchors.depth;
                    part.outline.pts = {{-w, u}, {-w, b}, {w, b}, {w, u}};
                }
                if (!st.isEmpty())
                    part.steps = {cm(st, "a"), cm(st, "b"), cm(st, "parede"), cm(st, "laje"), cm(st, "espelho"), cm(st, "borda"),
                                  cm(st, "passo"), cm(st, "bloco"), cm(st, "inicio"), cm(st, "fim")};
                const QJsonArray range = p.value(part.profile ? QStringLiteral("y") : QStringLiteral("z")).toArray();
                part.from = range.at(0).toDouble();
                part.to = range.at(1).toDouble();
                if (part.outline.pts.size() >= 3)
                    d.parts.push_back(std::move(part));
            }
            if (!d.code.isEmpty() && !d.parts.empty())
                out.push_back(std::move(d));
        }
    }
    return out;
}

const std::vector<Device>& catalog() { return catalogStore(); }
void setCatalog(std::vector<Device> devices) { catalogStore() = std::move(devices); }

const Device* device(const QString& code)
{
    for (const Device& d : catalog())
        if (d.code.compare(code, Qt::CaseInsensitive) == 0)
            return &d;
    return nullptr;
}

QString materialLabel(const QString& m)
{
    if (m == QLatin1String("grass"))
        return Dr::tr("Grass");
    if (m == QLatin1String("stone"))
        return Dr::tr("Stone");
    if (m == QLatin1String("soil"))
        return Dr::tr("Compacted soil");
    if (m == QLatin1String("steel"))
        return Dr::tr("Steel");
    return Dr::tr("Concrete");
}

// ---------------------------------------------------------------- Item no desenho

QString fileName(const Drain& d)
{
    QString n = d.name;
    n.replace(QRegularExpression(QStringLiteral("[\\\\/:*?\"<>|]")), QStringLiteral("_"));
    return QStringLiteral("SurfaceDrain - %1.xml").arg(n);
}

bool isSurfaceDrain(const QByteArray& xml) { return xml.left(4096).contains("<" + kCollection.toLatin1()); }

QByteArray toXml(const Drain& d)
{
    QDomDocument doc;
    doc.appendChild(doc.createProcessingInstruction(QStringLiteral("xml"), QStringLiteral("version=\"1.0\" encoding=\"UTF-8\"")));
    QDomElement root = doc.createElement(QStringLiteral("LandXML"));
    root.setAttribute(QStringLiteral("xmlns"), QStringLiteral("http://www.landxml.org/schema/LandXML-1.2"));
    root.setAttribute(QStringLiteral("version"), QStringLiteral("1.2"));
    doc.appendChild(root);
    QDomElement units = doc.createElement(QStringLiteral("Units")), metric = doc.createElement(QStringLiteral("Metric"));
    metric.setAttribute(QStringLiteral("linearUnit"), QStringLiteral("meter"));
    units.appendChild(metric);
    root.appendChild(units);
    QDomElement col = doc.createElement(kCollection);
    col.setAttribute(QStringLiteral("name"), d.name);
    root.appendChild(col);
    QDomElement e = doc.createElement(QStringLiteral("Device"));
    auto n = [](double v) { return QString::number(v, 'f', 6); };
    e.setAttribute(QStringLiteral("name"), d.name);
    e.setAttribute(QStringLiteral("code"), d.code);
    e.setAttribute(QStringLiteral("surfaceFile"), d.surfaceFile);
    e.setAttribute(QStringLiteral("depth"), n(d.depth));
    e.setAttribute(QStringLiteral("sampling"), n(d.sampling));
    e.setAttribute(QStringLiteral("flip"), d.flip ? 1 : 0);
    e.setAttribute(QStringLiteral("direction"), QString::number(d.direction, 'g', 17));
    for (const auto& [key, value] : {std::pair{"catchWidth", d.catchWidth}, {"runoff", d.runoff}, {"rainfall", d.rainfall}, {"extraFlow", d.extraFlow}})
        if (value > 0)
            e.setAttribute(QLatin1String(key), n(value));
    for (const Vertex& v : d.points) {
        QDomElement p = doc.createElement(QStringLiteral("Vertex"));
        p.setAttribute(QStringLiteral("e"), n(v.p.x));
        p.setAttribute(QStringLiteral("n"), n(v.p.y));
        p.setAttribute(QStringLiteral("z"), n(v.z));
        if (v.fixedZ)
            p.setAttribute(QStringLiteral("fixed"), 1);
        e.appendChild(p);
    }
    col.appendChild(e);
    return doc.toByteArray(1);
}

bool fromXml(const QByteArray& xml, Drain& d)
{
    QDomDocument doc;
    if (!isSurfaceDrain(xml) || !doc.setContent(xml))
        return false;
    const QDomElement e = doc.documentElement().firstChildElement(kCollection).firstChildElement(QStringLiteral("Device"));
    if (e.isNull())
        return false;
    d = Drain();
    d.name = e.attribute(QStringLiteral("name"));
    d.code = e.attribute(QStringLiteral("code"));
    d.surfaceFile = e.attribute(QStringLiteral("surfaceFile"));
    d.depth = e.attribute(QStringLiteral("depth")).toDouble();
    d.sampling = e.attribute(QStringLiteral("sampling"), QStringLiteral("5")).toDouble();
    d.flip = e.attribute(QStringLiteral("flip")).toInt() != 0;
    d.direction = e.attribute(QStringLiteral("direction")).toDouble();
    d.catchWidth = e.attribute(QStringLiteral("catchWidth")).toDouble();
    d.runoff = e.attribute(QStringLiteral("runoff")).toDouble();
    d.rainfall = e.attribute(QStringLiteral("rainfall")).toDouble();
    d.extraFlow = e.attribute(QStringLiteral("extraFlow")).toDouble();
    for (QDomElement p = e.firstChildElement(QStringLiteral("Vertex")); !p.isNull(); p = p.nextSiblingElement(QStringLiteral("Vertex")))
        d.points.push_back({{p.attribute(QStringLiteral("e")).toDouble(), p.attribute(QStringLiteral("n")).toDouble()},
                            p.attribute(QStringLiteral("z")).toDouble(), p.attribute(QStringLiteral("fixed")).toInt() != 0});
    return !d.points.empty();
}

// ---------------------------------------------------------------- Geometria

std::vector<V3> path3d(const Drain& d, const landxml::Tin* tin)
{
    std::vector<V3> out;
    auto add = [&](const V3& p) {
        if (out.empty() || std::hypot(p.x - out.back().x, p.y - out.back().y) > 1e-4)
            out.push_back(p);
    };
    for (size_t i = 0; i < d.points.size(); ++i) {
        const Vertex& v = d.points[i];
        if (i > 0 && tin && d.sampling > 0 && !(v.fixedZ && d.points[i - 1].fixedZ)) {
            // Entre dois vértices no terreno, o fundo acompanha o terreno.
            const Vertex& u = d.points[i - 1];
            const double len = std::hypot(v.p.x - u.p.x, v.p.y - u.p.y);
            const int n = std::min(2000, int(std::ceil(len / d.sampling)));
            for (int k = 1; k < n; ++k) {
                const double t = double(k) / n;
                const WorldPoint p{u.p.x + (v.p.x - u.p.x) * t, u.p.y + (v.p.y - u.p.y) * t};
                double z = 0;
                if (tin->elevation(p.x, p.y, z))
                    add({p.x, p.y, z - d.depth});
            }
        }
        add({v.p.x, v.p.y, vertexZ(d, v, tin)});
    }
    return out;
}

Measure measure(const Drain& d, const landxml::Tin* tin)
{
    Measure m;
    const auto path = path3d(d, tin);
    if (path.empty())
        return m;
    const Device* dev = device(d.code);
    const double iz = dev ? dev->invertZ / 100 : 0.0;
    m.startInvert = path.front().z + iz;
    m.endInvert = path.back().z + iz;
    m.minGrade = path.size() > 1 ? 1e9 : 0;
    int falling = 0; // -1 desce, +1 sobe (sentido do desenho)
    for (size_t i = 1; i < path.size(); ++i) {
        const double h = std::hypot(path[i].x - path[i - 1].x, path[i].y - path[i - 1].y), dz = path[i].z - path[i - 1].z;
        m.planLength += h;
        m.length += std::hypot(h, dz);
        m.minGrade = std::min(m.minGrade, std::abs(dz) / h * 100);
        const int now = dz < -1e-6 ? -1 : dz > 1e-6 ? 1 : falling;
        if (falling == -1 && now == 1)
            ++m.lowPoints;
        falling = now;
    }
    if (m.planLength > 0)
        m.grade = (path.front().z - path.back().z) / m.planLength * 100;
    return m;
}

void registerStyles()
{
    using namespace civilstyle;
    const QString text = QStringLiteral("text");
    registerField({QStringLiteral("Device"), QT_TRANSLATE_NOOP("civilstyle", "Device"), FieldType::Text});
    registerField({QStringLiteral("DeviceFamily"), QT_TRANSLATE_NOOP("civilstyle", "Device family"), FieldType::Text});
    registerField({QStringLiteral("PlanLength"), QT_TRANSLATE_NOOP("civilstyle", "Length in plan"), FieldType::Length});
    registerField({QStringLiteral("ConcreteVolume"), QT_TRANSLATE_NOOP("civilstyle", "Concrete volume"), FieldType::Volume});

    KindDef k;
    k.kind = kStyleKind;
    k.label = QT_TRANSLATE_NOOP("civilstyle", "Surface Drainage");
    k.icon = "civ_gutter";
    k.components = {{QStringLiteral("outline"), QT_TRANSLATE_NOOP("civilstyle", "Outline"), kLayer, true, QStringLiteral("plan")},
                    {QStringLiteral("invert"), QT_TRANSLATE_NOOP("civilstyle", "Flow line"), kLayerFlow, true, QStringLiteral("plan")},
                    {QStringLiteral("arrows"), QT_TRANSLATE_NOOP("civilstyle", "Flow arrows"), kLayerFlow, true, QStringLiteral("plan")},
                    {QStringLiteral("model.concrete"), QT_TRANSLATE_NOOP("civilstyle", "Concrete (solid)"), kLayerConcrete, true, QStringLiteral("model")},
                    {QStringLiteral("model.stone"), QT_TRANSLATE_NOOP("civilstyle", "Riprap stones (solid)"), kLayerStone, true, QStringLiteral("model")},
                    {QStringLiteral("model.lining"), QT_TRANSLATE_NOOP("civilstyle", "Lining: grass, soil (solid)"), kLayerLining, true, QStringLiteral("model")}};
    k.labelSlots = {{QStringLiteral("device"), QT_TRANSLATE_NOOP("civilstyle", "Device label"), kLabelKind}};
    registerKind(k);

    KindDef l;
    if (const KindDef* like = kindDef(QStringLiteral("Label.Pipe")))
        l = *like; // os mesmos parâmetros de todo label
    l.kind = kLabelKind;
    l.label = QT_TRANSLATE_NOOP("civilstyle", "Surface drainage: device");
    l.components = {{text, QT_TRANSLATE_NOOP("civilstyle", "Text"), kLayerText, true, QStringLiteral("plan")}};
    l.isLabel = true;
    l.fields = QStringList{QStringLiteral("Name"), QStringLiteral("Device"), QStringLiteral("DeviceFamily"), QStringLiteral("Length"), QStringLiteral("PlanLength"),
                           QStringLiteral("Grade"), QStringLiteral("StartInvert"), QStringLiteral("EndInvert"), QStringLiteral("ConcreteVolume")};
    l.content = "{Device}\nL = {Length}  i = {Grade:%.2}%";
    registerKind(l);
}

// ---------------------------------------------------------------- Objeto (planta, 3D, propriedades)

std::vector<EntityPtr> entities(const QString& file, const QByteArray& xml, const std::map<QString, QByteArray>* civil, bool solids)
{
    std::vector<EntityPtr> out;
    Drain d;
    if (!fromXml(xml, d))
        return out;
    const Device* dev = device(d.code);
    const landxml::Tin* tin = tinFor(d, civil);
    const auto path = path3d(d, tin);
    if (path.empty() || (dev && dev->linear && path.size() < 2))
        return out;
    const civilstyle::Style style = civilstyle::styleFor(civil, kStyleKind, civilstyle::objectStyle(xml));

    auto obj = std::make_shared<CivilEntity>();
    obj->kind = CivilEntity::Kind::SurfaceDrain;
    obj->name = d.name;
    obj->file = file;
    obj->source = xml;
    obj->ownModel = true;
    obj->useSnapItems = true;
    // Entradas e caixas coletoras têm layer próprio; quem trocou o layer no estilo fica com o do estilo.
    const bool inlet = dev && (dev->family.startsWith(QLatin1String("EDA")) || dev->family.startsWith(QLatin1String("CC")));
    obj->props.layer = inlet ? kLayerInlet : kLayer;
    obj->xinfo = landxml::tag(file) + QLatin1Char('|') + d.name;
    const Measure m = measure(d, tin);
    const Flow flow = dev ? flowOf(file, d, civil) : Flow();
    const bool failing = flow.overflow || flow.erosion || m.lowPoints > 0;
    auto plan = [&](std::shared_ptr<Entity> e, const char* key, bool snap = false) {
        if (auto p = civilstyle::apply(std::move(e), style, QString::fromLatin1(key))) {
            if (inlet && p->props.layer == kLayer)
                p->props.layer = kLayerInlet;
            // Não atende: a linha de fluxo e as setas ficam vermelhas na planta.
            if (failing && (!qstrcmp(key, "invert") || !qstrcmp(key, "arrows")))
                p->props.color = Color::fromIndex(1);
            if (snap)
                obj->snapItems.push_back(obj->items.size());
            obj->items.push_back(p);
        }
    };
    auto body = [&](std::shared_ptr<Entity> e, const QString& material) {
        const bool lining = material != QLatin1String("concrete") && material != QLatin1String("steel") && material != QLatin1String("stone");
        if (e)
            if (auto p = civilstyle::apply(std::move(e), style, lining ? QStringLiteral("model.lining") : material == QLatin1String("stone") ? QStringLiteral("model.stone") : QStringLiteral("model.concrete")))
                obj->model.push_back(p);
    };
    double arrow = 1.0; // tamanho da seta (m)
    WorldPoint labelAt{path.front().x, path.front().y};
    double labelAngle = 0;

    if (!dev || dev->linear) {
        const auto st = stations(path);
        const double side = d.flip ? -1.0 : 1.0;
        auto lineAt = [&](double x) {
            std::vector<WorldPoint> pts;
            for (const Station& s : st)
                pts.push_back({s.p.x + s.rx * x, s.p.y + s.ry * x});
            return std::make_shared<PolylineEntity>(pts, false);
        };
        // Planta: uma linha por quina da seção; o fundo é a linha de fluxo.
        std::set<int> xs; // mm
        double right = 0;
        if (dev)
            for (const Part& p : dev->parts)
                for (const auto& [x, z] : p.outline.pts)
                    xs.insert(int(std::lround(x * side * 10)));
        const double inv = dev ? dev->invertX * side / 100 : 0.0;
        plan(lineAt(inv), "invert", true);
        for (int x : xs) {
            right = std::max(right, x / 1000.0);
            if (std::abs(x / 1000.0 - inv) > 0.0005)
                plan(lineAt(x / 1000.0), "outline");
        }
        if (xs.size() > 1) {
            const double lo = *xs.begin() / 1000.0, hi = *xs.rbegin() / 1000.0;
            arrow = std::clamp((hi - lo) * 0.8, 0.3, 2.0);
            for (const Station* s : {&st.front(), &st.back()})
                plan(std::make_shared<LineEntity>(WorldPoint{s->p.x + s->rx * lo, s->p.y + s->ry * lo}, WorldPoint{s->p.x + s->rx * hi, s->p.y + s->ry * hi}), "outline");
        }
        if (dev)
            for (const Part& p : dev->parts) {
                if (p.steps.rise > 0) {
                    const Flight f = flightOf(path, p.steps);
                    const double w = p.steps.width / 200;
                    for (size_t i = 0; i + 1 < f.treads.size(); ++i) { // quinas dos degraus em planta
                        const Station s = stationAt(f.st, f.run, f.treads[i].s1);
                        plan(std::make_shared<LineEntity>(WorldPoint{s.p.x - s.rx * w, s.p.y - s.ry * w}, WorldPoint{s.p.x + s.rx * w, s.p.y + s.ry * w}), "outline");
                    }
                    if (solids)
                        body(stepsMesh(f, p.steps), p.material);
                    continue;
                }
                if (!solids)
                    continue;
                // Descida: a altura da seção é medida na perpendicular ao talude.
                const double k = dev->normal && m.planLength > 0 ? m.length / m.planLength : 1.0;
                if (p.anchors.width > 0) {
                    body(anchorMesh(st, p.anchors, k), p.material);
                    continue;
                }
                auto sec = p.outline.pts;
                for (auto& [x, z] : sec) {
                    x *= side / 100;
                    z *= k / 100;
                }
                body(sweepMesh(st, sec), p.material);
            }
        // Setas no sentido em que a água desce, uma por trecho entre vértices (no máximo 200).
        for (size_t i = 1; i < d.points.size() && i <= 200; ++i) {
            const WorldPoint a = d.points[i - 1].p, b = d.points[i].p;
            const double len = std::hypot(b.x - a.x, b.y - a.y);
            const double dz = vertexZ(d, d.points[i], tin) - vertexZ(d, d.points[i - 1], tin);
            if (len < arrow * 2 || std::abs(dz) < 1e-6)
                continue;
            const double s = dz < 0 ? 1 : -1, ux = (b.x - a.x) / len * s, uy = (b.y - a.y) / len * s;
            const WorldPoint c{(a.x + b.x) / 2 + uy * inv * s, (a.y + b.y) / 2 - ux * inv * s};
            const WorldPoint tip{c.x + ux * arrow / 2, c.y + uy * arrow / 2}, back{c.x - ux * arrow / 2, c.y - uy * arrow / 2};
            plan(std::make_shared<PolylineEntity>(std::vector<WorldPoint>{{back.x - uy * arrow / 4, back.y + ux * arrow / 4}, tip, {back.x + uy * arrow / 4, back.y - ux * arrow / 4}}, false), "arrows");
        }
        // Rótulo no meio do caminho, do lado direito.
        double run = 0;
        for (size_t i = 1; i < path.size(); ++i) {
            const double h = std::hypot(path[i].x - path[i - 1].x, path[i].y - path[i - 1].y);
            if (run + h >= m.planLength / 2 || i + 1 == path.size()) {
                const double t = std::clamp((m.planLength / 2 - run) / h, 0.0, 1.0);
                const double ux = (path[i].x - path[i - 1].x) / h, uy = (path[i].y - path[i - 1].y) / h;
                labelAngle = std::atan2(uy, ux);
                const bool turned = std::cos(labelAngle) < -1e-9;
                // Fora da seção, contando as duas linhas do texto quando ele cresce para dentro.
                const double off = right + 0.4 + (turned ? 0.0 : 0.8);
                labelAt = {path[i - 1].x + ux * h * t + uy * off, path[i - 1].y + uy * h * t - ux * off};
                if (turned)
                    labelAngle += kPi;
                break;
            }
            run += h;
        }
    } else {
        const V3 o = path.front();
        const double c = std::cos(d.direction), s = std::sin(d.direction), side = d.flip ? -1.0 : 1.0;
        auto at = [&](double x, double y, double z) {
            if (dev->outletAhead) {
                const double t = x;
                x = y;
                y = -t;
            }
            x /= 100;
            y *= side / 100;
            return V3{o.x + c * x - s * y, o.y + s * x + c * y, o.z + z / 100};
        };
        plan(std::make_shared<PointEntity>(WorldPoint{o.x, o.y}), "invert", true);
        double top = 0;
        for (const Part& p : dev->parts) {
            if (p.stones) {
                if (solids)
                    body(stonesMesh(p.outline.pts, p.from, p.to, d.flip, at), p.material);
                continue;
            }
            if (!p.base.empty()) { // faces de baixo e de cima ponto a ponto
                std::vector<V3> lower, upper;
                std::vector<WorldPoint> pts;
                for (size_t i = 0; i < p.base.size(); ++i) {
                    lower.push_back(at(p.base[i][0], p.base[i][1], p.base[i][2]));
                    upper.push_back(at(p.top[i][0], p.top[i][1], p.top[i][2]));
                    pts.push_back({lower.back().x, lower.back().y});
                    top = std::max(top, pts.back().y - o.y);
                }
                plan(std::make_shared<PolylineEntity>(pts, true), "outline");
                if (solids)
                    body(slabMesh(lower, upper), p.material);
                continue;
            }
            std::vector<V3> base;
            for (const auto& [a, b] : p.outline.pts)
                base.push_back(p.profile ? at(a, p.from, b) : at(a, b, p.from));
            const V3 zero = at(0, 0, 0), up = p.profile ? at(0, p.to - p.from, 0) : at(0, 0, p.to - p.from);
            const V3 dir{up.x - zero.x, up.y - zero.y, up.z - zero.z};
            // Contorno em planta: a própria planta, ou o retângulo do perfil.
            std::vector<WorldPoint> pts;
            if (p.profile) {
                double lo = 1e9, hi = -1e9;
                for (const auto& q : p.outline.pts) {
                    lo = std::min(lo, q.first);
                    hi = std::max(hi, q.first);
                }
                for (const auto& [x, y] : std::vector<std::pair<double, double>>{{lo, p.from}, {hi, p.from}, {hi, p.to}, {lo, p.to}})
                    pts.push_back({at(x, y, 0).x, at(x, y, 0).y});
            } else {
                for (const V3& v : base)
                    pts.push_back({v.x, v.y});
            }
            for (const WorldPoint& w : pts)
                top = std::max(top, w.y - o.y);
            plan(std::make_shared<PolylineEntity>(pts, true), "outline");
            std::vector<std::vector<V3>> holes;
            for (const Ring& h : p.holes) {
                std::vector<V3> hv;
                std::vector<WorldPoint> hp;
                for (const auto& [a, b] : h.pts) {
                    hv.push_back(p.profile ? at(a, p.from, b) : at(a, b, p.from));
                    hp.push_back({hv.back().x, hv.back().y});
                }
                holes.push_back(hv);
                if (!p.profile)
                    plan(std::make_shared<PolylineEntity>(hp, true), "outline");
            }
            if (solids)
                body(holes.empty() ? solid3d::prism(base, dir) : solid3d::prismWithHoles(base, holes, dir), p.material);
        }
        labelAt = {o.x, o.y + top + 1.4};
    }

    // Consumos do álbum x comprimento (ou por unidade).
    const double factor = !dev || dev->linear ? m.length : 1.0;
    double concrete = 0;
    if (dev)
        for (const auto& [name, q] : dev->quantities)
            if (name.contains(QStringLiteral("concreto"), Qt::CaseInsensitive) && name.contains(QStringLiteral("m³")))
                concrete += q * factor;

    const civilstyle::Style ls = civilstyle::labelStyle(civil, style, QStringLiteral("device"));
    civilstyle::FieldValues values{{QStringLiteral("Name"), d.name}, {QStringLiteral("Device"), d.code},
                                   {QStringLiteral("DeviceFamily"), dev ? dev->familyName : QString()},
                                   {QStringLiteral("StartInvert"), m.startInvert}, {QStringLiteral("EndInvert"), m.endInvert}};
    // Peça de ponto não tem extensão nem declividade: campo vazio, e a linha do rótulo sai.
    const bool along = !dev || dev->linear;
    values[QStringLiteral("ConcreteVolume")] = concrete > 0 ? QVariant(concrete) : QVariant(QString());
    values[QStringLiteral("Length")] = along ? QVariant(m.length) : QVariant(QString());
    values[QStringLiteral("PlanLength")] = along ? QVariant(m.planLength) : QVariant(QString());
    values[QStringLiteral("Grade")] = along ? QVariant(std::abs(m.grade)) : QVariant(QString());
    if (auto t = civilstyle::labelEntity(ls, labelAt, labelAngle, civilstyle::labelText(ls, values), 0.8))
        obj->items.push_back(t);

    auto info = [&](const QString& cat, const QString& l, const QString& v) { obj->info.push_back({cat, l, v}); };
    const QString gcat = Dr::tr("Surface drainage"), dcat = Dr::tr("Dimensions (cm)"), qcat = Dr::tr("Quantities");
    info(gcat, Dr::tr("Device"), d.code);
    if (!dev) {
        info(gcat, Dr::tr("Status"), Dr::tr("Device not found in the library"));
        out.push_back(obj);
        return out;
    }
    info(gcat, Dr::tr("Description"), dev->familyName);
    info(gcat, Dr::tr("Album drawing"), dev->drawing);
    if (dev->linear) {
        info(gcat, Dr::tr("Length (m)"), num(m.length, 2));
        info(gcat, Dr::tr("Length in plan (m)"), num(m.planLength, 2));
        info(gcat, Dr::tr("Start invert"), num(m.startInvert, 3));
        info(gcat, Dr::tr("End invert"), num(m.endInvert, 3));
        info(gcat, Dr::tr("Average slope (%)"), num(std::abs(m.grade), 2));
        info(gcat, Dr::tr("Minimum slope (%)"), num(m.minGrade, 2));
        info(gcat, Dr::tr("Flow"), labelOfFlow(m));
        info(gcat, Dr::tr("Low points along the way"), QString::number(m.lowPoints));
    } else {
        info(gcat, Dr::tr("Elevation"), num(path.front().z, 3));
        info(gcat, Dr::tr("Direction (°)"), num(d.direction * 180 / kPi, 2));
    }
    // Rede e vazão.
    const QString ncat = Dr::tr("Water"), dash = QStringLiteral("-");
    const auto names = [&](const std::vector<QString>& v) {
        QStringList l(v.begin(), v.end());
        return l.isEmpty() ? dash : l.join(QStringLiteral(", "));
    };
    const bool ends = !dev->linear && !dev->family.startsWith(QLatin1String("EDA")); // caixas e dissipadores entregam ao bueiro ou ao terreno
    info(ncat, Dr::tr("Receives from"), names(flow.upstream));
    if (!ends)
        info(ncat, Dr::tr("Discharges into"), flow.downstream.empty() ? Dr::tr("nothing (free end)") : names(flow.downstream));
    if (flow.out > 0)
        info(ncat, Dr::tr("Design flow (m³/s)"), num(flow.out, 4));
    if (const Channel ch = channelOf(*dev); ch.valid) {
        info(ncat, Dr::tr("Capacity (m³/s)"), num(flow.minCapacity, 4));
        if (!ch.chute && flow.maxVelocity > 0)
            info(ncat, Dr::tr("Velocity / limit (m/s)"), QStringLiteral("%1 / %2").arg(num(flow.maxVelocity, 2), num(ch.maxVelocity, 2)));
        if (flow.depth > 0)
            info(ncat, Dr::tr("Water depth (cm)"), num(flow.depth * 100, 1));
        if (flow.criticalLength > 0)
            info(ncat, Dr::tr("Critical length (m)"), num(flow.criticalLength, 1));
        QStringList why;
        if (flow.overflow)
            why << Dr::tr("overflows");
        if (flow.erosion)
            why << Dr::tr("velocity above the limit");
        if (m.lowPoints > 0)
            why << Dr::tr("low point along the way");
        if (!flow.suggestion.isEmpty())
            why << Dr::tr("use %1").arg(flow.suggestion);
        info(ncat, Dr::tr("Check"), failing ? Dr::tr("Does not meet: %1").arg(why.join(QStringLiteral("; "))) : flow.out > 0 ? Dr::tr("Meets") : Dr::tr("flow not given"));
    } else if (dev->linear) {
        info(ncat, Dr::tr("Check"), Dr::tr("no channel of its own: the water runs on the pavement"));
    }
    for (const auto& [k, v] : dev->dims)
        info(dcat, k, num(v, std::abs(v - std::round(v)) > 1e-9 ? 1 : 0));
    for (const auto& [k, v] : dev->quantities)
        info(qcat, k, num(v * factor, 3));
    if (!dev->note.isEmpty())
        info(gcat, Dr::tr("Notes"), dev->note);
    out.push_back(obj);
    return out;
}

landxml::Node summary(const QString& file, const QByteArray& xml)
{
    landxml::Node node{file, QString(), {}};
    Drain d;
    if (!fromXml(xml, d))
        return node;
    node.text = d.name;
    const Device* dev = device(d.code);
    node.detail = dev && !dev->linear ? d.code : Dr::tr("%1, %2 m").arg(d.code, num(measure(d, nullptr).length, 2));
    return node;
}

// ---------------------------------------------------------------- Alças

void setCivilProvider(CivilProvider p) { provider() = std::move(p); }

void grips(const CivilEntity& e, std::vector<WorldPoint>& out)
{
    Drain d;
    if (!fromXml(e.source, d))
        return;
    const Device* dev = device(d.code);
    if (dev && !dev->linear) {
        out.push_back(d.points.front().p);
        out.push_back({d.points.front().p.x + 2 * std::cos(d.direction), d.points.front().p.y + 2 * std::sin(d.direction)});
        return;
    }
    for (const Vertex& v : d.points)
        out.push_back(v.p);
    for (size_t i = 1; i < d.points.size(); ++i)
        out.push_back({(d.points[i - 1].p.x + d.points[i].p.x) / 2, (d.points[i - 1].p.y + d.points[i].p.y) / 2});
}

bool moveGrip(CivilEntity& e, int index, const WorldPoint& p)
{
    Drain d;
    if (index < 0 || !fromXml(e.source, d))
        return false;
    const auto* civil = provider() ? provider()() : nullptr;
    const landxml::Tin* tin = tinFor(d, civil);
    const Device* dev = device(d.code);
    const int n = int(d.points.size());
    if (dev && !dev->linear) {
        if (index == 0)
            d.points.front().p = p;
        else
            d.direction = std::atan2(p.y - d.points.front().p.y, p.x - d.points.front().p.x);
        d.points.front().z = vertexZ(d, d.points.front(), tin);
    } else if (index < n) {
        d.points[size_t(index)].p = p;
        d.points[size_t(index)].z = vertexZ(d, d.points[size_t(index)], tin);
    } else if (index < 2 * n - 1) {
        // Alça do meio: vira um vértice novo, na cota do trecho ou da superfície.
        const size_t k = size_t(index - n);
        Vertex v{p, (vertexZ(d, d.points[k], tin) + vertexZ(d, d.points[k + 1], tin)) / 2, d.points[k].fixedZ && d.points[k + 1].fixedZ};
        v.z = vertexZ(d, v, tin);
        d.points.insert(d.points.begin() + long(k) + 1, v);
    } else {
        return false;
    }
    const QByteArray xml = civilstyle::carry(e.source, toXml(d));
    const auto ents = entities(e.file, xml, civil, false);
    if (ents.size() != 1)
        return false;
    e = static_cast<const CivilEntity&>(*ents.front());
    return true;
}

} // namespace surfdrain
