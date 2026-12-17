#pragma once

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>

constexpr double kPi = 3.14159265358979323846;

// Coordenada do mundo (metros). Sempre em double: coordenadas UTM chegam
// a 10.000.000 m e float não teria precisão suficiente.
struct WorldPoint
{
    double x = 0.0; // Este (E)
    double y = 0.0; // Norte (N)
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
