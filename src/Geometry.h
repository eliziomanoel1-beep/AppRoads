#pragma once

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <vector>

constexpr double kPi = 3.14159265358979323846;

// Coordenada do mundo (metros). Sempre em double: coordenadas UTM chegam
// a 10.000.000 m e float não teria precisão suficiente.
struct WorldPoint
{
    double x = 0.0; // Este (E)
    double y = 0.0; // Norte (N)
    bool operator==(const WorldPoint&) const = default;
};

inline WorldPoint operator+(const WorldPoint& a, const WorldPoint& b) { return {a.x + b.x, a.y + b.y}; }
inline WorldPoint operator-(const WorldPoint& a, const WorldPoint& b) { return {a.x - b.x, a.y - b.y}; }
inline WorldPoint operator*(const WorldPoint& a, double s) { return {a.x * s, a.y * s}; }

inline double distance(const WorldPoint& a, const WorldPoint& b)
{
    return std::hypot(a.x - b.x, a.y - b.y);
}

inline WorldPoint midpoint(const WorldPoint& a, const WorldPoint& b)
{
    return {(a.x + b.x) / 2.0, (a.y + b.y) / 2.0};
}

inline WorldPoint rotatePoint(const WorldPoint& p, const WorldPoint& center, double angle)
{
    const double s = std::sin(angle), c = std::cos(angle);
    const double dx = p.x - center.x, dy = p.y - center.y;
    return {center.x + dx * c - dy * s, center.y + dx * s + dy * c};
}

// Reflexão de P na reta que passa por A e B.
inline WorldPoint reflectPoint(const WorldPoint& p, const WorldPoint& a, const WorldPoint& b)
{
    const double dx = b.x - a.x, dy = b.y - a.y;
    const double len2 = dx * dx + dy * dy;
    if (len2 <= 0.0)
        return p;
    const double t = ((p.x - a.x) * dx + (p.y - a.y) * dy) / len2;
    const WorldPoint foot{a.x + t * dx, a.y + t * dy};
    return {2.0 * foot.x - p.x, 2.0 * foot.y - p.y};
}

inline WorldPoint scalePoint(const WorldPoint& p, const WorldPoint& c, double f)
{
    return {c.x + (p.x - c.x) * f, c.y + (p.y - c.y) * f};
}

// Ângulo em [0, 2π)
inline double normalizeAngle(double a)
{
    a = std::fmod(a, 2.0 * kPi);
    if (a < 0.0)
        a += 2.0 * kPi;
    return a;
}

// Ponto do segmento AB mais próximo de P.
inline WorldPoint closestOnSegment(const WorldPoint& p, const WorldPoint& a, const WorldPoint& b)
{
    const double dx = b.x - a.x, dy = b.y - a.y;
    const double len2 = dx * dx + dy * dy;
    if (len2 <= 0.0)
        return a;
    const double t = std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / len2, 0.0, 1.0);
    return {a.x + t * dx, a.y + t * dy};
}

inline double distanceToSegment(const WorldPoint& p, const WorldPoint& a, const WorldPoint& b)
{
    return distance(p, closestOnSegment(p, a, b));
}

// Pé da perpendicular de P sobre o segmento AB, se cair dentro do segmento.
inline std::optional<WorldPoint> perpendicularFoot(const WorldPoint& p, const WorldPoint& a,
                                                   const WorldPoint& b)
{
    const double dx = b.x - a.x, dy = b.y - a.y;
    const double len2 = dx * dx + dy * dy;
    if (len2 <= 0.0)
        return std::nullopt;
    const double t = ((p.x - a.x) * dx + (p.y - a.y) * dy) / len2;
    if (t < 0.0 || t > 1.0)
        return std::nullopt;
    return WorldPoint{a.x + t * dx, a.y + t * dy};
}

// Interseção de dois segmentos (se existir).
inline std::optional<WorldPoint> segmentIntersection(const WorldPoint& a, const WorldPoint& b,
                                                     const WorldPoint& c, const WorldPoint& d)
{
    const double rX = b.x - a.x, rY = b.y - a.y;
    const double sX = d.x - c.x, sY = d.y - c.y;
    const double denom = rX * sY - rY * sX;
    if (std::abs(denom) < 1e-12)
        return std::nullopt;
    const double t = ((c.x - a.x) * sY - (c.y - a.y) * sX) / denom;
    const double u = ((c.x - a.x) * rY - (c.y - a.y) * rX) / denom;
    if (t < 0.0 || t > 1.0 || u < 0.0 || u > 1.0)
        return std::nullopt;
    return WorldPoint{a.x + t * rX, a.y + t * rY};
}

// Círculo que passa por 3 pontos. Retorna falso se estiverem alinhados.
inline bool circleFrom3Points(const WorldPoint& p1, const WorldPoint& p2, const WorldPoint& p3,
                              WorldPoint& center, double& radius)
{
    // Trabalha relativo a p1 para não perder precisão com coordenadas grandes.
    const double bx = p2.x - p1.x, by = p2.y - p1.y;
    const double cx = p3.x - p1.x, cy = p3.y - p1.y;
    const double d = 2.0 * (bx * cy - by * cx);
    if (std::abs(d) < 1e-12)
        return false;
    const double b2 = bx * bx + by * by, c2 = cx * cx + cy * cy;
    const double ux = (cy * b2 - by * c2) / d;
    const double uy = (bx * c2 - cx * b2) / d;
    center = {p1.x + ux, p1.y + uy};
    radius = std::hypot(ux, uy);
    return true;
}

struct Segment
{
    WorldPoint a;
    WorldPoint b;
};

struct Box
{
    double minX = std::numeric_limits<double>::infinity();
    double minY = std::numeric_limits<double>::infinity();
    double maxX = -std::numeric_limits<double>::infinity();
    double maxY = -std::numeric_limits<double>::infinity();

    static Box fromCorners(const WorldPoint& a, const WorldPoint& b)
    {
        Box box;
        box.add(a);
        box.add(b);
        return box;
    }

    void add(const WorldPoint& p)
    {
        minX = std::min(minX, p.x);
        minY = std::min(minY, p.y);
        maxX = std::max(maxX, p.x);
        maxY = std::max(maxY, p.y);
    }
    void add(const Box& b)
    {
        if (!b.valid())
            return;
        add(WorldPoint{b.minX, b.minY});
        add(WorldPoint{b.maxX, b.maxY});
    }
    bool valid() const { return minX <= maxX && minY <= maxY; }
    bool contains(const WorldPoint& p) const
    {
        return p.x >= minX && p.x <= maxX && p.y >= minY && p.y <= maxY;
    }
    bool contains(const Box& b) const
    {
        return b.minX >= minX && b.maxX <= maxX && b.minY >= minY && b.maxY <= maxY;
    }
    bool intersects(const Box& b) const
    {
        return b.minX <= maxX && b.maxX >= minX && b.minY <= maxY && b.maxY >= minY;
    }
};

// O segmento toca o retângulo? (recorte de Liang-Barsky)
inline bool segmentIntersectsBox(const Segment& s, const Box& box)
{
    double t0 = 0.0, t1 = 1.0;
    const double dx = s.b.x - s.a.x, dy = s.b.y - s.a.y;
    const double p[4] = {-dx, dx, -dy, dy};
    const double q[4] = {s.a.x - box.minX, box.maxX - s.a.x, s.a.y - box.minY, box.maxY - s.a.y};
    for (int i = 0; i < 4; ++i) {
        if (p[i] == 0.0) {
            if (q[i] < 0.0)
                return false;
        } else {
            const double r = q[i] / p[i];
            if (p[i] < 0.0)
                t0 = std::max(t0, r);
            else
                t1 = std::min(t1, r);
            if (t0 > t1)
                return false;
        }
    }
    return true;
}

// Transformação afim 2D: x' = a·x + c·y + tx ;  y' = b·x + d·y + ty.
// Usada para posicionar o conteúdo de blocos (ponto de inserção, escala, rotação).
struct Affine
{
    double a = 1.0, b = 0.0, c = 0.0, d = 1.0, tx = 0.0, ty = 0.0;

    WorldPoint apply(const WorldPoint& p) const { return {a * p.x + c * p.y + tx, b * p.x + d * p.y + ty}; }
    WorldPoint applyVector(const WorldPoint& v) const { return {a * v.x + c * v.y, b * v.x + d * v.y}; }

    // (this * o)(p) = this(o(p))
    Affine operator*(const Affine& o) const
    {
        Affine r;
        r.a = a * o.a + c * o.b;
        r.b = b * o.a + d * o.b;
        r.c = a * o.c + c * o.d;
        r.d = b * o.c + d * o.d;
        r.tx = a * o.tx + c * o.ty + tx;
        r.ty = b * o.tx + d * o.ty + ty;
        return r;
    }

    double determinant() const { return a * d - b * c; }
    Affine inverted() const
    {
        const double det = determinant();
        if (std::abs(det) < 1e-300)
            return {};
        Affine r;
        r.a = d / det;
        r.b = -b / det;
        r.c = -c / det;
        r.d = a / det;
        r.tx = -(r.a * tx + r.c * ty);
        r.ty = -(r.b * tx + r.d * ty);
        return r;
    }
    // Maior fator de escala (para decidir quantos segmentos usar em arcos).
    double maxScale() const { return std::max(std::hypot(a, b), std::hypot(c, d)); }
    bool isIdentity() const { return a == 1.0 && b == 0.0 && c == 0.0 && d == 1.0 && tx == 0.0 && ty == 0.0; }

    static Affine translation(double dx, double dy) { Affine t; t.tx = dx; t.ty = dy; return t; }
    static Affine rotation(double angle)
    {
        Affine t;
        t.a = std::cos(angle); t.b = std::sin(angle);
        t.c = -t.b; t.d = t.a;
        return t;
    }
    static Affine scaling(double sx, double sy) { Affine t; t.a = sx; t.d = sy; return t; }
};

// Ponto dentro do polígono (par-ímpar: um polígono "buraco de fechadura" do
// recorte invertido do AutoCAD também funciona).
inline bool pointInPolygon(const WorldPoint& q, const std::vector<WorldPoint>& poly)
{
    bool in = false;
    for (size_t i = 0, j = poly.size() - 1; i < poly.size(); j = i++)
        if ((poly[i].y > q.y) != (poly[j].y > q.y)
            && q.x < (poly[j].x - poly[i].x) * (q.y - poly[i].y) / (poly[j].y - poly[i].y) + poly[i].x)
            in = !in;
    return in;
}

// Pedaços do segmento a-b que ficam dentro do polígono (XCLIP, viewport poligonal).
inline void clipSegmentToPolygon(const WorldPoint& a, const WorldPoint& b, const std::vector<WorldPoint>& poly,
                                 std::vector<Segment>& out)
{
    if (poly.size() < 3)
        return;
    std::vector<double> ts{0.0, 1.0};
    const WorldPoint d{b.x - a.x, b.y - a.y};
    for (size_t i = 0; i < poly.size(); ++i) {
        const WorldPoint& p = poly[i];
        const WorldPoint& p2 = poly[(i + 1) % poly.size()];
        const WorldPoint e{p2.x - p.x, p2.y - p.y};
        const double den = d.x * e.y - d.y * e.x;
        if (std::abs(den) < 1e-18)
            continue;
        const double t = ((p.x - a.x) * e.y - (p.y - a.y) * e.x) / den;
        const double u = ((p.x - a.x) * d.y - (p.y - a.y) * d.x) / den;
        if (t > 0.0 && t < 1.0 && u >= 0.0 && u <= 1.0)
            ts.push_back(t);
    }
    std::sort(ts.begin(), ts.end());
    for (size_t k = 0; k + 1 < ts.size(); ++k) {
        if (ts[k + 1] - ts[k] < 1e-12)
            continue;
        const WorldPoint p0{a.x + d.x * ts[k], a.y + d.y * ts[k]};
        const WorldPoint p1{a.x + d.x * ts[k + 1], a.y + d.y * ts[k + 1]};
        if (pointInPolygon({(p0.x + p1.x) / 2, (p0.y + p1.y) / 2}, poly))
            out.push_back({p0, p1});
    }
}

// Recorte invertido (esconde o que está dentro): um só polígono com a caixa por fora e o
// contorno como buraco, ligados por uma fenda bem fina, como o AutoCAD grava o XCLIP invertido.
// A fenda sai do ponto mais à esquerda do contorno; os dois lados dela não se tocam
// (o AutoCAD recusa o arquivo se a fenda tiver largura zero).
inline std::vector<WorldPoint> keyholePolygon(const std::vector<WorldPoint>& hole, double minX, double minY, double maxX,
                                              double maxY)
{
    std::vector<WorldPoint> out;
    const size_t n = hole.size();
    if (n < 3)
        return out;
    size_t k = 0;
    for (size_t i = 1; i < n; ++i)
        if (hole[i].x < hole[k].x || (hole[i].x == hole[k].x && hole[i].y < hole[k].y))
            k = i;
    std::vector<WorldPoint> h;
    for (size_t i = 0; i < n; ++i)
        h.push_back(hole[(k + i) % n]);
    // O vizinho mais "para baixo" vem logo depois da fenda de baixo.
    const WorldPoint& h0 = h[0];
    if (std::atan2(h[1].y - h0.y, h[1].x - h0.x) > std::atan2(h[n - 1].y - h0.y, h[n - 1].x - h0.x))
        std::reverse(h.begin() + 1, h.end());
    const double g = 2e-6 * std::max({1.0, maxX - minX, maxY - minY});
    out.push_back({h0.x, h0.y + g});
    out.push_back({minX, h0.y + g});
    out.push_back({minX, maxY});
    out.push_back({maxX, maxY});
    out.push_back({maxX, minY});
    out.push_back({minX, minY});
    out.push_back({minX, h0.y - g});
    out.push_back({h0.x, h0.y - g});
    for (size_t i = 1; i < n; ++i)
        out.push_back(h[i]);
    return out;
}
