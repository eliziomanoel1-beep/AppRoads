#include "Boundary.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

double signedArea(const std::vector<WorldPoint>& loop)
{
    if (loop.size() < 3)
        return 0.0;
    const WorldPoint o = loop.front();
    double twice = 0.0;
    for (size_t i = 1; i + 1 < loop.size(); ++i) {
        const double ax = loop[i].x - o.x, ay = loop[i].y - o.y;
        const double bx = loop[i + 1].x - o.x, by = loop[i + 1].y - o.y;
        twice += ax * by - bx * ay;
    }
    return twice / 2.0;
}

bool pointInLoop(const std::vector<WorldPoint>& loop, const WorldPoint& p)
{
    bool inside = false;
    const size_t n = loop.size();
    for (size_t i = 0, j = n - 1; i < n; j = i++) {
        const WorldPoint& a = loop[i];
        const WorldPoint& b = loop[j];
        if ((a.y > p.y) != (b.y > p.y) && p.x < (b.x - a.x) * (p.y - a.y) / (b.y - a.y) + a.x)
            inside = !inside;
    }
    return inside;
}

namespace {

struct Graph
{
    std::vector<WorldPoint> vertices;            // relativos ao ponto clicado
    std::vector<std::vector<int>> out;           // vizinhos de cada vértice, ordenados pelo ângulo
    std::map<std::pair<long long, long long>, int> index;
    double tolerance = 1e-6;

    int vertex(const WorldPoint& p)
    {
        const auto key = std::make_pair(std::llround(p.x / tolerance), std::llround(p.y / tolerance));
        const auto it = index.find(key);
        if (it != index.end())
            return it->second;
        const int id = int(vertices.size());
        vertices.push_back(p);
        out.emplace_back();
        index.emplace(key, id);
        return id;
    }

    double angle(int from, int to) const
    {
        return std::atan2(vertices[to].y - vertices[from].y, vertices[to].x - vertices[from].x);
    }

    // Próxima aresta do contorno com a área à esquerda: no vértice v, a primeira
    // aresta no sentido horário a partir da aresta de volta (v -> u).
    int next(int u, int v) const
    {
        const auto& list = out[v];
        const auto it = std::find(list.begin(), list.end(), u);
        const size_t i = size_t(it - list.begin());
        return list[(i + list.size() - 1) % list.size()];
    }

    std::vector<int> trace(int u, int v) const
    {
        std::vector<int> loop;
        const int startU = u, startV = v;
        const size_t limit = 4 * vertices.size() + 8;
        do {
            loop.push_back(u);
            const int w = next(u, v);
            u = v;
            v = w;
            if (loop.size() > limit)
                return {};
        } while (u != startU || v != startV);
        return loop;
    }
};

} // namespace

std::vector<std::vector<WorldPoint>> findBoundary(const std::vector<Segment>& input, const WorldPoint& point)
{
    // Trabalha relativo ao ponto clicado (precisão com coordenadas UTM grandes).
    std::vector<Segment> segs;
    segs.reserve(input.size());
    double size = 0.0;
    for (const Segment& s : input) {
        const Segment r{s.a - point, s.b - point};
        if (std::abs(r.a.x - r.b.x) + std::abs(r.a.y - r.b.y) <= 1e-9)
            continue;
        size = std::max({size, std::abs(r.a.x), std::abs(r.a.y), std::abs(r.b.x), std::abs(r.b.y)});
        segs.push_back(r);
    }
    if (segs.size() < 2 || segs.size() > 20000)
        return {};

    // 1) Corta os segmentos onde eles se cruzam.
    const double eps = std::max(size, 1.0) * 1e-9;
    std::vector<std::vector<double>> cuts(segs.size());
    std::vector<Box> boxes(segs.size());
    for (size_t i = 0; i < segs.size(); ++i) {
        boxes[i] = Box::fromCorners(segs[i].a, segs[i].b);
        cuts[i] = {0.0, 1.0};
    }
    for (size_t i = 0; i < segs.size(); ++i) {
        const WorldPoint p = segs[i].a, r = segs[i].b - segs[i].a;
        for (size_t j = i + 1; j < segs.size(); ++j) {
            if (boxes[j].minX > boxes[i].maxX + eps || boxes[j].maxX < boxes[i].minX - eps
                || boxes[j].minY > boxes[i].maxY + eps || boxes[j].maxY < boxes[i].minY - eps)
                continue;
            const WorldPoint q = segs[j].a, s = segs[j].b - segs[j].a;
            const double rxs = r.x * s.y - r.y * s.x;
            const WorldPoint qp = q - p;
            const double rr = r.x * r.x + r.y * r.y, ss = s.x * s.x + s.y * s.y;
            if (std::abs(rxs) <= 1e-12 * std::sqrt(rr * ss)) {
                // Paralelos: se estiverem na mesma reta, corta nas pontas um do outro.
                if (std::abs(qp.x * r.y - qp.y * r.x) > eps * std::sqrt(rr))
                    continue;
                auto onI = [&](const WorldPoint& x) {
                    const double t = ((x.x - p.x) * r.x + (x.y - p.y) * r.y) / rr;
                    if (t > 0.0 && t < 1.0)
                        cuts[i].push_back(t);
                };
                auto onJ = [&](const WorldPoint& x) {
                    const double t = ((x.x - q.x) * s.x + (x.y - q.y) * s.y) / ss;
                    if (t > 0.0 && t < 1.0)
                        cuts[j].push_back(t);
                };
                onI(segs[j].a);
                onI(segs[j].b);
                onJ(segs[i].a);
                onJ(segs[i].b);
                continue;
            }
            const double t = (qp.x * s.y - qp.y * s.x) / rxs;
            const double u = (qp.x * r.y - qp.y * r.x) / rxs;
            const double ti = eps / std::sqrt(rr), tj = eps / std::sqrt(ss);
            if (t < -ti || t > 1.0 + ti || u < -tj || u > 1.0 + tj)
                continue;
            cuts[i].push_back(std::clamp(t, 0.0, 1.0));
            cuts[j].push_back(std::clamp(u, 0.0, 1.0));
        }
    }

    // 2) Monta o grafo (pontos iguais viram o mesmo vértice).
    Graph g;
    g.tolerance = std::max(size, 1.0) * 1e-9 * 100.0;
    std::set<std::pair<int, int>> edges;
    for (size_t i = 0; i < segs.size(); ++i) {
        auto& c = cuts[i];
        std::sort(c.begin(), c.end());
        const WorldPoint a = segs[i].a, d = segs[i].b - segs[i].a;
        int prev = g.vertex(a);
        for (size_t k = 1; k < c.size(); ++k) {
            const int v = g.vertex(c[k] >= 1.0 ? segs[i].b : WorldPoint{a.x + d.x * c[k], a.y + d.y * c[k]});
            if (v != prev && edges.insert({std::min(prev, v), std::max(prev, v)}).second) {
                g.out[prev].push_back(v);
                g.out[v].push_back(prev);
            }
            prev = v;
        }
    }
    for (size_t v = 0; v < g.out.size(); ++v)
        std::sort(g.out[v].begin(), g.out[v].end(),
                  [&](int a, int b) { return g.angle(int(v), a) < g.angle(int(v), b); });

    auto toPoints = [&](const std::vector<int>& ids) {
        std::vector<WorldPoint> pts;
        pts.reserve(ids.size());
        for (int id : ids)
            pts.push_back(g.vertices[id]);
        return pts;
    };

    // 3) Raio do ponto para a direita: a primeira face anti-horária que contém
    //    o ponto é a área procurada.
    struct Hit { double x; int a, b; };
    std::vector<Hit> hits;
    for (const auto& e : edges) {
        const WorldPoint& a = g.vertices[e.first];
        const WorldPoint& b = g.vertices[e.second];
        if ((a.y > 0.0) == (b.y > 0.0))
            continue;
        const double x = a.x + (0.0 - a.y) * (b.x - a.x) / (b.y - a.y);
        if (x > 0.0)
            hits.push_back({x, e.first, e.second});
    }
    std::sort(hits.begin(), hits.end(), [](const Hit& l, const Hit& r) { return l.x < r.x; });

    std::vector<int> outerIds;
    std::vector<WorldPoint> outer;
    for (const Hit& h : hits) {
        // Sentido da aresta com o ponto à esquerda.
        const WorldPoint& a = g.vertices[h.a];
        const WorldPoint& b = g.vertices[h.b];
        const double cross = (b.x - a.x) * (0.0 - a.y) - (b.y - a.y) * (0.0 - a.x);
        const std::vector<int> ids = cross > 0.0 ? g.trace(h.a, h.b) : g.trace(h.b, h.a);
        if (ids.size() < 3)
            continue;
        std::vector<WorldPoint> pts = toPoints(ids);
        if (signedArea(pts) > 0.0 && pointInLoop(pts, {0.0, 0.0})) {
            outerIds = ids;
            outer = std::move(pts);
            break;
        }
    }
    if (outer.empty())
        return {};

    // 4) Ilhas: contorno externo (face horária) de cada grupo de linhas que
    //    está inteiro dentro da área e não encosta nela.
    const std::set<int> outerSet(outerIds.begin(), outerIds.end());
    std::vector<std::vector<WorldPoint>> islands;
    std::set<std::pair<int, int>> used;
    for (size_t v = 0; v < g.out.size(); ++v) {
        for (int w : g.out[v]) {
            if (used.count({int(v), w}))
                continue;
            const std::vector<int> ids = g.trace(int(v), w);
            for (size_t k = 0; k < ids.size(); ++k)
                used.insert({ids[k], ids[(k + 1) % ids.size()]});
            if (ids.size() < 3)
                continue;
            std::vector<WorldPoint> pts = toPoints(ids);
            if (signedArea(pts) >= 0.0 || std::abs(signedArea(pts)) < 1e-12)
                continue;
            bool inside = true;
            for (int id : ids)
                if (outerSet.count(id) || !pointInLoop(outer, g.vertices[id])) {
                    inside = false;
                    break;
                }
            if (inside && !pointInLoop(pts, {0.0, 0.0}))
                islands.push_back(std::move(pts));
        }
    }

    std::vector<std::vector<WorldPoint>> result;
    result.push_back(std::move(outer));
    for (auto& island : islands)
        result.push_back(std::move(island));
    for (auto& loop : result)
        for (WorldPoint& p : loop)
            p = p + point;
    return result;
}

// ---------------------------------------------------------------- hachura associativa

#include "Entity.h"

std::vector<WorldPoint> closedLoopOf(const Entity& e)
{
    std::vector<WorldPoint> loop;
    if (e.type() == EntityType::Polyline) {
        const PolylineEntity pl = static_cast<const PolylineEntity&>(e).flattened();
        const bool closedByPoints = pl.points.size() > 3 && distance(pl.points.front(), pl.points.back()) < 1e-9;
        if ((pl.closed || closedByPoints) && pl.points.size() >= 3) {
            loop = pl.points;
            if (closedByPoints)
                loop.pop_back();
        }
    } else if (e.type() == EntityType::Circle) {
        const auto& c = static_cast<const CircleEntity&>(e);
        const int n = 128;
        for (int i = 0; i < n; ++i) {
            const double a = 2.0 * kPi * i / n;
            loop.push_back({c.center.x + c.radius * std::cos(a), c.center.y + c.radius * std::sin(a)});
        }
    } else if (e.type() == EntityType::Ellipse) {
        const auto& el = static_cast<const EllipseEntity&>(e);
        if (el.isFull())
            for (int i = 0; i < 128; ++i)
                loop.push_back(el.pointAt(2.0 * kPi * i / 128));
    }
    return loop;
}

bool rebuildHatchBoundary(HatchEntity& hatch, const std::function<std::shared_ptr<const Entity>(quint64)>& lookup,
                          const std::vector<std::shared_ptr<const Entity>>& before)
{
    std::vector<std::shared_ptr<const Entity>> now;
    for (quint64 id : hatch.boundaryIds) {
        auto e = lookup(id);
        if (!e)
            return false; // contorno apagado
        now.push_back(std::move(e));
    }
    if (now.empty())
        return false;
    std::vector<std::vector<WorldPoint>> loops;
    if (hatch.seeds.empty()) {
        // Feita com "Selecionar objetos": um contorno por objeto.
        for (const auto& e : now) {
            auto loop = closedLoopOf(*e);
            if (loop.size() < 3)
                return false;
            loops.push_back(std::move(loop));
        }
    } else {
        // Feita clicando dentro: acha de novo a área em volta de cada ponto,
        // só com as linhas do contorno. Se o contorno andou, o ponto anda junto.
        Box boxNow, boxBefore;
        for (const auto& e : now)
            boxNow.add(e->bounds(1.0));
        for (const auto& e : before)
            if (e)
                boxBefore.add(e->bounds(1.0));
        const double size = std::max({boxNow.maxX - boxNow.minX, boxNow.maxY - boxNow.minY, 1e-6});
        const double ppm = 4000.0 / size;
        std::vector<Segment> segs;
        for (const auto& e : now)
            e->hitSegments(segs, ppm);
        const WorldPoint shift = boxBefore.valid()
                                     ? WorldPoint{(boxNow.minX + boxNow.maxX - boxBefore.minX - boxBefore.maxX) / 2.0,
                                                  (boxNow.minY + boxNow.maxY - boxBefore.minY - boxBefore.maxY) / 2.0}
                                     : WorldPoint{0.0, 0.0};
        std::vector<WorldPoint> newSeeds;
        for (const WorldPoint& seed : hatch.seeds) {
            WorldPoint s = seed;
            auto found = findBoundary(segs, s);
            if (found.empty()) {
                s = seed + shift;
                found = findBoundary(segs, s);
            }
            if (found.empty())
                return false;
            newSeeds.push_back(s);
            for (auto& l : found)
                loops.push_back(std::move(l));
        }
        hatch.seeds = newSeeds;
    }
    hatch.loops = std::move(loops);
    return true;
}
