#include "Entity.h"

#include <QFontMetricsF>

namespace {

// Divide um arco em segmentos com erro máximo de ~0,25 pixel.
void tessellateArc(std::vector<Segment>& out, const WorldPoint& c, double r, double start,
                   double sweep, double pixelsPerMeter)
{
    const double radiusPx = r * pixelsPerMeter;
    int n = 8;
    if (radiusPx > 0.5) {
        const double step = 2.0 * std::acos(std::clamp(1.0 - 0.25 / radiusPx, -1.0, 1.0));
        if (step > 0.0)
            n = int(std::ceil(sweep / step));
    }
    n = std::clamp(n, 8, 4096);

    WorldPoint prev{c.x + r * std::cos(start), c.y + r * std::sin(start)};
    for (int i = 1; i <= n; ++i) {
        const double a = start + sweep * i / n;
        const WorldPoint p{c.x + r * std::cos(a), c.y + r * std::sin(a)};
        out.push_back({prev, p});
        prev = p;
    }
}

} // namespace

// ---------------------------------------------------------------- Entity

double Entity::distanceTo(const WorldPoint& p, double pixelsPerMeter) const
{
    std::vector<Segment> segs;
    hitSegments(segs, pixelsPerMeter);
    double best = std::numeric_limits<double>::infinity();
    for (const Segment& s : segs)
        best = std::min(best, distanceToSegment(p, s.a, s.b));
    return best;
}

Box Entity::bounds(double pixelsPerMeter) const
{
    std::vector<Segment> segs;
    hitSegments(segs, pixelsPerMeter);
    Box box;
    for (const Segment& s : segs) {
        box.add(s.a);
        box.add(s.b);
    }
    return box;
}

bool Entity::insideBox(const Box& box, double pixelsPerMeter) const
{
    const Box b = bounds(pixelsPerMeter);
    return b.valid() && box.contains(b);
}

bool Entity::crossesBox(const Box& box, double pixelsPerMeter) const
{
    std::vector<Segment> segs;
    hitSegments(segs, pixelsPerMeter);
    for (const Segment& s : segs)
        if (segmentIntersectsBox(s, box))
            return true;
    return false;
}

// ---------------------------------------------------------------- Ponto

void PointEntity::segments(std::vector<Segment>& out, double pixelsPerMeter) const
{
    // Um "x" de 4 pixels, independente do zoom.
    const double h = 4.0 / pixelsPerMeter;
    const WorldPoint p = position;
    out.push_back({{p.x - h, p.y - h}, {p.x + h, p.y + h}});
    out.push_back({{p.x - h, p.y + h}, {p.x + h, p.y - h}});
}

void PointEntity::snapPoints(std::vector<SnapPoint>& out) const
{
    out.push_back({SnapType::Node, position});
}

double PointEntity::distanceTo(const WorldPoint& p, double) const
{
    return distance(p, position);
}

void PointEntity::move(double dx, double dy)
{
    position = position + WorldPoint{dx, dy};
}

void PointEntity::rotate(const WorldPoint& center, double angle)
{
    position = rotatePoint(position, center, angle);
}

// ---------------------------------------------------------------- Linha

void LineEntity::segments(std::vector<Segment>& out, double) const
{
    out.push_back({start, end});
}

void LineEntity::snapPoints(std::vector<SnapPoint>& out) const
{
    out.push_back({SnapType::Endpoint, start});
    out.push_back({SnapType::Endpoint, end});
    out.push_back({SnapType::Midpoint, midpoint(start, end)});
}

void LineEntity::move(double dx, double dy)
{
    start = start + WorldPoint{dx, dy};
    end = end + WorldPoint{dx, dy};
}

void LineEntity::rotate(const WorldPoint& center, double angle)
{
    start = rotatePoint(start, center, angle);
    end = rotatePoint(end, center, angle);
}

// ---------------------------------------------------------------- Polilinha

void PolylineEntity::segments(std::vector<Segment>& out, double) const
{
    for (size_t i = 1; i < points.size(); ++i)
        out.push_back({points[i - 1], points[i]});
    if (closed && points.size() > 2)
        out.push_back({points.back(), points.front()});
}

void PolylineEntity::snapPoints(std::vector<SnapPoint>& out) const
{
    for (const WorldPoint& p : points)
        out.push_back({SnapType::Endpoint, p});
    std::vector<Segment> segs;
    segments(segs, 1.0);
    for (const Segment& s : segs)
        out.push_back({SnapType::Midpoint, midpoint(s.a, s.b)});
}

void PolylineEntity::move(double dx, double dy)
{
    for (WorldPoint& p : points)
        p = p + WorldPoint{dx, dy};
}

void PolylineEntity::rotate(const WorldPoint& center, double angle)
{
    for (WorldPoint& p : points)
        p = rotatePoint(p, center, angle);
}

// ---------------------------------------------------------------- Círculo

void CircleEntity::segments(std::vector<Segment>& out, double pixelsPerMeter) const
{
    tessellateArc(out, center, radius, 0.0, 2.0 * kPi, pixelsPerMeter);
}

void CircleEntity::snapPoints(std::vector<SnapPoint>& out) const
{
    out.push_back({SnapType::Center, center});
    out.push_back({SnapType::Quadrant, {center.x + radius, center.y}});
    out.push_back({SnapType::Quadrant, {center.x, center.y + radius}});
    out.push_back({SnapType::Quadrant, {center.x - radius, center.y}});
    out.push_back({SnapType::Quadrant, {center.x, center.y - radius}});
}

double CircleEntity::distanceTo(const WorldPoint& p, double) const
{
    return std::abs(distance(p, center) - radius);
}

void CircleEntity::move(double dx, double dy)
{
    center = center + WorldPoint{dx, dy};
}

void CircleEntity::rotate(const WorldPoint& c, double angle)
{
    center = rotatePoint(center, c, angle);
}

// ---------------------------------------------------------------- Arco

std::shared_ptr<ArcEntity> ArcEntity::fromThreePoints(const WorldPoint& p1, const WorldPoint& p2,
                                                      const WorldPoint& p3)
{
    WorldPoint c;
    double r = 0.0;
    if (!circleFrom3Points(p1, p2, p3, c, r))
        return nullptr;

    const double a1 = std::atan2(p1.y - c.y, p1.x - c.x);
    const double a2 = std::atan2(p2.y - c.y, p2.x - c.x);
    const double a3 = std::atan2(p3.y - c.y, p3.x - c.x);
    const double sweep13 = normalizeAngle(a3 - a1);
    if (normalizeAngle(a2 - a1) < sweep13)
        return std::make_shared<ArcEntity>(c, r, a1, sweep13); // anti-horário de p1 a p3
    return std::make_shared<ArcEntity>(c, r, a3, 2.0 * kPi - sweep13); // horário: inverte
}

WorldPoint ArcEntity::pointAt(double angle) const
{
    return {center.x + radius * std::cos(angle), center.y + radius * std::sin(angle)};
}

void ArcEntity::segments(std::vector<Segment>& out, double pixelsPerMeter) const
{
    tessellateArc(out, center, radius, startAngle, sweep, pixelsPerMeter);
}

void ArcEntity::snapPoints(std::vector<SnapPoint>& out) const
{
    out.push_back({SnapType::Endpoint, pointAt(startAngle)});
    out.push_back({SnapType::Endpoint, pointAt(startAngle + sweep)});
    out.push_back({SnapType::Midpoint, pointAt(startAngle + sweep / 2.0)});
    out.push_back({SnapType::Center, center});
}

void ArcEntity::move(double dx, double dy)
{
    center = center + WorldPoint{dx, dy};
}

void ArcEntity::rotate(const WorldPoint& c, double angle)
{
    center = rotatePoint(center, c, angle);
    startAngle = normalizeAngle(startAngle + angle);
}

// ---------------------------------------------------------------- Texto

QFont TextEntity::font()
{
    QFont f(QStringLiteral("Arial"));
    f.setPixelSize(kFontPixelSize);
    return f;
}

double TextEntity::metersPerFontPixel() const
{
    static const double capHeight = QFontMetricsF(font()).capHeight();
    return height / capHeight;
}

double TextEntity::width() const
{
    return QFontMetricsF(font()).horizontalAdvance(text) * metersPerFontPixel();
}

void TextEntity::hitSegments(std::vector<Segment>& out, double) const
{
    // Retângulo em volta do texto, girado junto com ele.
    const double descent = QFontMetricsF(font()).descent() * metersPerFontPixel();
    const double w = width();
    const WorldPoint local[4] = {{0, -descent}, {w, -descent}, {w, height}, {0, height}};
    WorldPoint corners[4];
    for (int i = 0; i < 4; ++i)
        corners[i] = rotatePoint(position + local[i], position, angle);
    for (int i = 0; i < 4; ++i)
        out.push_back({corners[i], corners[(i + 1) % 4]});
}

void TextEntity::snapPoints(std::vector<SnapPoint>& out) const
{
    out.push_back({SnapType::Node, position});
}

double TextEntity::distanceTo(const WorldPoint& p, double pixelsPerMeter) const
{
    // Dentro do retângulo do texto conta como distância zero.
    const WorldPoint local = rotatePoint(p, position, -angle) - position;
    const double descent = QFontMetricsF(font()).descent() * metersPerFontPixel();
    if (local.x >= 0.0 && local.x <= width() && local.y >= -descent && local.y <= height)
        return 0.0;
    return Entity::distanceTo(p, pixelsPerMeter);
}

void TextEntity::move(double dx, double dy)
{
    position = position + WorldPoint{dx, dy};
}

void TextEntity::rotate(const WorldPoint& center, double a)
{
    position = rotatePoint(position, center, a);
    angle = normalizeAngle(angle + a);
}

// ---------------------------------------------------------------- espelhar e escala

void PointEntity::mirror(const WorldPoint& a, const WorldPoint& b) { position = reflectPoint(position, a, b); }
void PointEntity::scale(const WorldPoint& c, double f) { position = scalePoint(position, c, f); }

void LineEntity::mirror(const WorldPoint& a, const WorldPoint& b)
{
    start = reflectPoint(start, a, b);
    end = reflectPoint(end, a, b);
}
void LineEntity::scale(const WorldPoint& c, double f)
{
    start = scalePoint(start, c, f);
    end = scalePoint(end, c, f);
}

void PolylineEntity::mirror(const WorldPoint& a, const WorldPoint& b)
{
    for (WorldPoint& p : points)
        p = reflectPoint(p, a, b);
}
void PolylineEntity::scale(const WorldPoint& c, double f)
{
    for (WorldPoint& p : points)
        p = scalePoint(p, c, f);
}

void CircleEntity::mirror(const WorldPoint& a, const WorldPoint& b) { center = reflectPoint(center, a, b); }
void CircleEntity::scale(const WorldPoint& c, double f)
{
    center = scalePoint(center, c, f);
    radius *= f;
}

void ArcEntity::mirror(const WorldPoint& a, const WorldPoint& b)
{
    // O espelho inverte o sentido: o fim refletido vira o novo início.
    const double lineAngle = std::atan2(b.y - a.y, b.x - a.x);
    center = reflectPoint(center, a, b);
    startAngle = normalizeAngle(2.0 * lineAngle - (startAngle + sweep));
}
void ArcEntity::scale(const WorldPoint& c, double f)
{
    center = scalePoint(center, c, f);
    radius *= f;
}

void TextEntity::mirror(const WorldPoint& a, const WorldPoint& b)
{
    // Como o AutoCAD (MIRRTEXT = 0): o texto muda de lugar, mas continua legível.
    position = reflectPoint(position, a, b);
}
void TextEntity::scale(const WorldPoint& c, double f)
{
    position = scalePoint(position, c, f);
    height *= f;
}
