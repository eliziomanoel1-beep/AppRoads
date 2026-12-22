#include "Entity.h"
#include "Gis.h"

#include <map>

#include <QDateTime>
#include <QFileInfo>
#include <QImageReader>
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
            n = int(std::ceil(std::abs(sweep) / step));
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

void PolylineEntity::segments(std::vector<Segment>& out, double pixelsPerMeter) const
{
    const size_t n = segmentCount();
    for (size_t s = 0; s < n; ++s) {
        WorldPoint c;
        double r = 0, a0 = 0, sw = 0;
        if (segmentArc(s, c, r, a0, sw)) {
            const size_t first = out.size();
            tessellateArc(out, c, r, a0, sw, pixelsPerMeter);
            // As pontas exatas (sem erro de arredondamento).
            if (out.size() > first) {
                out[first].a = segmentStart(s);
                out.back().b = segmentEnd(s);
            }
        } else {
            out.push_back({segmentStart(s), segmentEnd(s)});
        }
    }
}

void PolylineEntity::setBulge(size_t segment, double b)
{
    if (is3D())
        return; // 3D Polyline: só trechos retos (como no AutoCAD)
    if (bulges.size() < segmentCount())
        bulges.resize(segmentCount(), 0.0);
    if (segment < bulges.size())
        bulges[segment] = b;
}

PolylineEntity PolylineEntity::flattened() const
{
    PolylineEntity out = *this;
    out.bulges.clear();
    if (!hasArcs())
        return out;
    out.points.clear();
    for (size_t s = 0; s < segmentCount(); ++s) {
        std::vector<Segment> segs;
        WorldPoint c;
        double r = 0, a0 = 0, sw = 0;
        if (segmentArc(s, c, r, a0, sw))
            tessellateArc(segs, c, r, a0, sw, 50.0);
        else
            segs.push_back({segmentStart(s), segmentEnd(s)});
        for (const Segment& g : segs)
            out.points.push_back(g.a);
    }
    if (!closed)
        out.points.push_back(points.back());
    return out;
}

bool PolylineEntity::hasArcs() const
{
    for (double b : bulges)
        if (b != 0.0)
            return true;
    return false;
}

bool PolylineEntity::segmentArc(size_t s, WorldPoint& c, double& r, double& start, double& sweep) const
{
    const double b = bulge(s);
    if (std::abs(b) < 1e-12 || s >= segmentCount())
        return false;
    const WorldPoint p1 = segmentStart(s), p2 = segmentEnd(s);
    const double chord = distance(p1, p2);
    if (chord <= 0)
        return false;
    const WorldPoint d = p2 - p1;
    const double k = (1.0 - b * b) / (4.0 * b);
    c = midpoint(p1, p2) + WorldPoint{-d.y, d.x} * k;
    r = distance(c, p1);
    start = std::atan2(p1.y - c.y, p1.x - c.x);
    sweep = 4.0 * std::atan(b);
    return true;
}

WorldPoint PolylineEntity::segmentMid(size_t s) const
{
    WorldPoint c;
    double r = 0, a0 = 0, sw = 0;
    if (segmentArc(s, c, r, a0, sw))
        return {c.x + r * std::cos(a0 + sw / 2), c.y + r * std::sin(a0 + sw / 2)};
    return midpoint(segmentStart(s), segmentEnd(s));
}

void PolylineEntity::setSegmentThrough(size_t s, const WorldPoint& p)
{
    const WorldPoint p1 = segmentStart(s), p2 = segmentEnd(s);
    const WorldPoint d = p2 - p1;
    const double chord = std::hypot(d.x, d.y);
    if (chord <= 0)
        return;
    // Flecha (sagitta) com sinal: o lado do ponto em relação à corda.
    const WorldPoint m = midpoint(p1, p2);
    WorldPoint c;
    double r = 0;
    if (!circleFrom3Points(p1, p, p2, c, r)) {
        setBulge(s, 0.0);
        return;
    }
    const double cross = d.x * (p.y - p1.y) - d.y * (p.x - p1.x); // >0: ponto à esquerda
    // Ângulo do arco: maior que 180 se o centro está do mesmo lado do ponto.
    const double crossC = d.x * (c.y - p1.y) - d.y * (c.x - p1.x);
    const double half = std::asin(std::clamp(chord / (2 * r), -1.0, 1.0));
    double theta = (cross * crossC > 0) ? 2 * kPi - 2 * half : 2 * half;
    (void)m;
    // Ponto à esquerda da direção p1→p2 = arco horário (bulge negativo).
    if (cross > 0)
        theta = -theta;
    setBulge(s, std::tan(theta / 4));
}

void PolylineEntity::insertVertex(size_t afterVertex, const WorldPoint& p)
{
    if (afterVertex >= points.size())
        return;
    if (bulges.size() < segmentCount())
        bulges.resize(segmentCount(), 0.0);
    if (is3D()) {
        zs.resize(points.size(), 0.0);
        const double za = zs[afterVertex], zb = zs[(afterVertex + 1) % zs.size()];
        const WorldPoint a = points[afterVertex], b = points[(afterVertex + 1) % points.size()];
        const double L = distance(a, b);
        zs.insert(zs.begin() + long(afterVertex) + 1, L > 0.0 ? za + (zb - za) * distance(a, p) / L : za);
    }
    points.insert(points.begin() + long(afterVertex) + 1, p);
    if (afterVertex < bulges.size()) {
        bulges[afterVertex] = 0.0; // os dois trechos novos ficam retos
        bulges.insert(bulges.begin() + long(afterVertex) + 1, 0.0);
    }
    bulges.resize(segmentCount(), 0.0);
}

bool PolylineEntity::removeVertex(size_t vertex)
{
    if (points.size() <= 2 || vertex >= points.size())
        return false;
    if (bulges.size() < segmentCount())
        bulges.resize(segmentCount(), 0.0);
    points.erase(points.begin() + long(vertex));
    if (vertex < zs.size())
        zs.erase(zs.begin() + long(vertex));
    if (!bulges.empty()) {
        if (vertex < bulges.size())
            bulges.erase(bulges.begin() + long(vertex));
        if (vertex > 0 && vertex - 1 < bulges.size())
            bulges[vertex - 1] = 0.0;
    }
    if (closed && points.size() < 3)
        closed = false;
    bulges.resize(segmentCount(), 0.0);
    return true;
}

void PolylineEntity::snapPoints(std::vector<SnapPoint>& out) const
{
    for (const WorldPoint& p : points)
        out.push_back({SnapType::Endpoint, p});
    for (size_t s = 0; s < segmentCount(); ++s) {
        out.push_back({SnapType::Midpoint, segmentMid(s)});
        WorldPoint c;
        double r = 0, a0 = 0, sw = 0;
        if (segmentArc(s, c, r, a0, sw))
            out.push_back({SnapType::Center, c});
    }
    // Centro geométrico (centroide) da polilinha fechada.
    if (closed && points.size() >= 3) {
        const WorldPoint o = points.front();
        double a2 = 0.0, cx = 0.0, cy = 0.0;
        for (size_t i = 0; i < points.size(); ++i) {
            const WorldPoint p = points[i] - o, q = points[(i + 1) % points.size()] - o;
            const double cross = p.x * q.y - q.x * p.y;
            a2 += cross;
            cx += (p.x + q.x) * cross;
            cy += (p.y + q.y) * cross;
        }
        if (std::abs(a2) > 1e-12)
            out.push_back({SnapType::GeometricCenter, {o.x + cx / (3.0 * a2), o.y + cy / (3.0 * a2)}});
    }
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

double PolylineEntity::length() const
{
    double total = 0.0;
    for (size_t s = 0; s < segmentCount(); ++s) {
        WorldPoint c;
        double r = 0, a0 = 0, sw = 0;
        if (is3D()) { // comprimento de verdade, com a subida
            const double dz = vertexZ((s + 1) % points.size()) - vertexZ(s);
            total += std::hypot(distance(segmentStart(s), segmentEnd(s)), dz);
            continue;
        }
        total += segmentArc(s, c, r, a0, sw) ? r * std::abs(sw) : distance(segmentStart(s), segmentEnd(s));
    }
    return total;
}

double PolylineEntity::zAt(const WorldPoint& p) const
{
    if (!is3D() || points.empty())
        return elevation;
    // Z do trecho mais perto, interpolado.
    double best = 1e300, z = vertexZ(0);
    for (size_t s = 0; s < segmentCount(); ++s) {
        const WorldPoint a = segmentStart(s), b = segmentEnd(s);
        const WorldPoint d = b - a;
        const double len2 = d.x * d.x + d.y * d.y;
        const double t = len2 > 0.0 ? std::clamp(((p.x - a.x) * d.x + (p.y - a.y) * d.y) / len2, 0.0, 1.0) : 0.0;
        const double dist = distance(a + d * t, p);
        if (dist < best) {
            best = dist;
            const double za = vertexZ(s), zb = vertexZ((s + 1) % points.size());
            z = za + (zb - za) * t;
        }
    }
    return z;
}

double PolylineEntity::area() const
{
    if (points.size() < 3)
        return 0.0;
    // Fórmula de Gauss, relativa ao primeiro ponto (precisão com UTM).
    const WorldPoint o = points.front();
    double twice = 0.0;
    for (size_t i = 1; i + 1 < points.size(); ++i) {
        const WorldPoint a = points[i] - o, b = points[i + 1] - o;
        twice += a.x * b.y - b.x * a.y;
    }
    // Trechos em arco: soma (ou tira) o segmento circular de cada um.
    double arcs = 0.0;
    for (size_t s = 0; s < segmentCount(); ++s) {
        WorldPoint c;
        double r = 0, a0 = 0, sw = 0;
        if (segmentArc(s, c, r, a0, sw))
            arcs += 0.5 * r * r * (sw - std::sin(sw));
    }
    return std::abs(twice / 2.0 + arcs);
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
    for (int q = 0; q < 4; ++q) {
        const double a = q * kPi / 2.0;
        if (normalizeAngle(a - startAngle) <= sweep)
            out.push_back({SnapType::Quadrant, pointAt(a)});
    }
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

QFont TextEntity::font(const QString& family, bool bold, bool italic)
{
    QFont f(family.isEmpty() ? QStringLiteral("Arial") : family);
    f.setPixelSize(kFontPixelSize);
    f.setBold(bold);
    f.setItalic(italic);
    return f;
}

double TextEntity::capHeight(const QString& family, bool bold, bool italic)
{
    static std::map<QString, double> cache;
    const QString key = family + (bold ? QStringLiteral("|b") : QString()) + (italic ? QStringLiteral("|i") : QString());
    const auto it = cache.find(key);
    if (it != cache.end())
        return it->second;
    double value = QFontMetricsF(font(family, bold, italic)).capHeight();
    if (value <= 0.0)
        value = kFontPixelSize * 0.7;
    cache.emplace(key, value);
    return value;
}

double TextEntity::metersPerFontPixel() const
{
    return height / capHeight(fontFamily, bold, italic);
}

TextPlacement TextEntity::placement(const WorldPoint& pos, double height, double angle, const QString& text,
                                    const QString& family, bool bold, bool italic)
{
    const double m = height / capHeight(family, bold, italic);
    TextPlacement t;
    t.origin = pos;
    t.xAxis = {std::cos(angle) * m, std::sin(angle) * m};
    t.yAxis = {-std::sin(angle) * m, std::cos(angle) * m};
    t.text = text;
    t.family = family;
    t.bold = bold;
    t.italic = italic;
    return t;
}

void TextEntity::texts(std::vector<TextPlacement>& out) const
{
    const QStringList list = lines();
    const WorldPoint down{std::sin(angle) * lineSpacing(), -std::cos(angle) * lineSpacing()};
    for (int k = 0; k < list.size(); ++k)
        out.push_back(placement(position + down * double(k), height, angle, list[k], fontFamily, bold, italic));
    if (widthFactor != 1.0 || oblique != 0.0) {
        const double shear = std::tan(std::clamp(oblique, -1.48, 1.48));
        for (size_t k = out.size() - size_t(list.size()); k < out.size(); ++k) {
            TextPlacement& t = out[k];
            const WorldPoint x = t.xAxis;
            t.xAxis = x * widthFactor;
            t.yAxis = t.yAxis + x * shear; // a letra inclina para a direita
        }
    }
}

double TextEntity::width() const
{
    const QFontMetricsF fm(entityFont());
    double w = 0.0;
    for (const QString& line : lines())
        w = std::max(w, fm.horizontalAdvance(line));
    return w * metersPerFontPixel() * widthFactor;
}

void TextEntity::hitSegments(std::vector<Segment>& out, double) const
{
    // Retângulo em volta do texto, girado junto com ele.
    const double descent = QFontMetricsF(entityFont()).descent() * metersPerFontPixel();
    const double bottom = -descent - lineSpacing() * double(lines().size() - 1);
    const double w = width();
    const WorldPoint local[4] = {{0, bottom}, {w, bottom}, {w, height}, {0, height}};
    WorldPoint corners[4];
    for (int i = 0; i < 4; ++i)
        corners[i] = rotatePoint(position + local[i], position, angle);
    for (int i = 0; i < 4; ++i)
        out.push_back({corners[i], corners[(i + 1) % 4]});
}

void TextEntity::snapPoints(std::vector<SnapPoint>& out) const
{
    out.push_back({SnapType::Insertion, position});
}

double TextEntity::distanceTo(const WorldPoint& p, double pixelsPerMeter) const
{
    // Dentro do retângulo do texto conta como distância zero.
    const WorldPoint local = rotatePoint(p, position, -angle) - position;
    const double descent = QFontMetricsF(entityFont()).descent() * metersPerFontPixel()
                           + lineSpacing() * double(lines().size() - 1);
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
    for (double& v : bulges)
        v = -v; // espelhar troca o sentido dos arcos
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

// ---------------------------------------------------------------- Atributo

TextEntity AttributeDefinition::asText(const QString& value) const
{
    TextEntity t(position, height, angle, value);
    t.props = props;
    return t;
}

void AttributeDefinition::hitSegments(std::vector<Segment>& out, double pixelsPerMeter) const
{
    asText(tag).hitSegments(out, pixelsPerMeter);
}

void AttributeDefinition::snapPoints(std::vector<SnapPoint>& out) const
{
    out.push_back({SnapType::Insertion, position});
}

double AttributeDefinition::distanceTo(const WorldPoint& p, double pixelsPerMeter) const
{
    return asText(tag).distanceTo(p, pixelsPerMeter);
}

void AttributeDefinition::move(double dx, double dy) { position = position + WorldPoint{dx, dy}; }

void AttributeDefinition::rotate(const WorldPoint& center, double a)
{
    position = rotatePoint(position, center, a);
    angle = normalizeAngle(angle + a);
}

void AttributeDefinition::mirror(const WorldPoint& a, const WorldPoint& b) { position = reflectPoint(position, a, b); }

void AttributeDefinition::scale(const WorldPoint& c, double f)
{
    position = scalePoint(position, c, f);
    height *= f;
}

void AttributeDefinition::texts(std::vector<TextPlacement>& out) const
{
    out.push_back(TextEntity::placement(position, height, angle, tag));
}

// ---------------------------------------------------------------- Bloco

std::vector<const AttributeDefinition*> BlockDefinition::attributeDefinitions() const
{
    std::vector<const AttributeDefinition*> out;
    for (const EntityPtr& e : entities)
        if (e->type() == EntityType::AttributeDefinition)
            out.push_back(static_cast<const AttributeDefinition*>(e.get()));
    return out;
}

bool BlockDefinition::uses(const QString& blockName) const
{
    for (const EntityPtr& e : entities) {
        if (e->type() != EntityType::BlockReference)
            continue;
        const auto& ref = static_cast<const BlockReference&>(*e);
        if (!ref.block)
            continue;
        if (ref.block->name.compare(blockName, Qt::CaseInsensitive) == 0 || ref.block->uses(blockName))
            return true;
    }
    return false;
}

Affine BlockReference::transform() const
{
    const WorldPoint base = block ? block->base : WorldPoint{};
    return Affine::translation(position.x, position.y) * Affine::rotation(rotation)
           * Affine::scaling(scaleX, scaleY) * Affine::translation(-base.x, -base.y);
}

QString BlockReference::attributeValue(const AttributeDefinition& def) const
{
    if (def.constant)
        return def.defaultValue;
    for (const AttributeValue& a : attributes)
        if (a.tag.compare(def.tag, Qt::CaseInsensitive) == 0)
            return a.value;
    return def.defaultValue;
}

void BlockReference::setAttributeValue(const QString& tag, const QString& value)
{
    for (AttributeValue& a : attributes) {
        if (a.tag.compare(tag, Qt::CaseInsensitive) == 0) {
            a.value = value;
            return;
        }
    }
    attributes.push_back({tag, value});
}

namespace {

void transformSegments(std::vector<Segment>& out, const std::vector<Segment>& in, const Affine& t)
{
    for (const Segment& s : in)
        out.push_back({t.apply(s.a), t.apply(s.b)});
}

} // namespace

std::vector<WorldPoint> BlockReference::clipPolygon() const
{
    if (!clipped())
        return {};
    if (!clipInvert)
        return clip;
    // Invertido: caixa em volta do bloco e do contorno, com o contorno como buraco.
    Box b;
    for (const WorldPoint& p : clip)
        b.add(p);
    if (block) {
        std::vector<Segment> segs;
        for (const EntityPtr& e : content())
            if (e->type() != EntityType::AttributeDefinition)
                e->segments(segs, 1.0);
        for (const Segment& s : segs) {
            b.add(s.a);
            b.add(s.b);
        }
    }
    const double m = std::max(b.maxX - b.minX, b.maxY - b.minY) * 0.05 + 1e-6;
    return keyholePolygon(clip, b.minX - m, b.minY - m, b.maxX + m, b.maxY + m);
}

namespace {

// Recorta segmentos (coordenadas do bloco) pelo XCLIP.
void clipBlockSegments(std::vector<Segment>& segs, const std::vector<WorldPoint>& poly)
{
    if (poly.size() < 3)
        return;
    std::vector<Segment> kept;
    for (const Segment& s : segs)
        clipSegmentToPolygon(s.a, s.b, poly, kept);
    segs.swap(kept);
}

} // namespace

void BlockReference::segments(std::vector<Segment>& out, double pixelsPerMeter) const
{
    if (!block)
        return;
    const Affine t = transform();
    const double ppm = pixelsPerMeter * std::max(t.maxScale(), 1e-12);
    const std::vector<WorldPoint> poly = clipPolygon();
    std::vector<Segment> tmp;
    for (const EntityPtr& e : content()) {
        if (e->type() == EntityType::AttributeDefinition)
            continue;
        tmp.clear();
        e->segments(tmp, ppm);
        clipBlockSegments(tmp, poly);
        transformSegments(out, tmp, t);
    }
}

void BlockReference::hitSegments(std::vector<Segment>& out, double pixelsPerMeter) const
{
    if (!block)
        return;
    const Affine t = transform();
    const std::vector<WorldPoint> poly = clipPolygon();
    const double ppm = pixelsPerMeter * std::max(t.maxScale(), 1e-12);
    std::vector<Segment> tmp;
    for (const EntityPtr& e : content()) {
        tmp.clear();
        if (e->type() == EntityType::AttributeDefinition) {
            const auto& def = static_cast<const AttributeDefinition&>(*e);
            if (def.invisible)
                continue;
            const QString value = attributeValue(def);
            if (value.isEmpty())
                continue;
            def.asText(value).hitSegments(tmp, ppm);
        } else {
            e->hitSegments(tmp, ppm);
        }
        clipBlockSegments(tmp, poly);
        transformSegments(out, tmp, t);
    }
}

void BlockReference::snapPoints(std::vector<SnapPoint>& out) const
{
    out.push_back({SnapType::Insertion, position});
    if (!block)
        return;
    const Affine t = transform();
    const std::vector<WorldPoint> poly = clipPolygon();
    std::vector<SnapPoint> tmp;
    for (const EntityPtr& e : content()) {
        if (e->type() == EntityType::AttributeDefinition)
            continue;
        tmp.clear();
        e->snapPoints(tmp);
        for (const SnapPoint& s : tmp)
            if (poly.empty() || pointInPolygon(s.point, poly)) // recortado: só o que aparece
                out.push_back({s.type, t.apply(s.point)});
    }
}

void BlockReference::texts(std::vector<TextPlacement>& out) const
{
    if (!block)
        return;
    const Affine t = transform();
    const std::vector<WorldPoint> poly = clipPolygon();
    std::vector<TextPlacement> tmp;
    for (const EntityPtr& e : content()) {
        tmp.clear();
        if (e->type() == EntityType::AttributeDefinition) {
            const auto& def = static_cast<const AttributeDefinition&>(*e);
            if (!def.invisible)
                tmp.push_back(TextEntity::placement(def.position, def.height, def.angle, attributeValue(def)));
        } else {
            e->texts(tmp);
        }
        for (TextPlacement& p : tmp) {
            if (!poly.empty() && !pointInPolygon(p.origin, poly))
                continue; // texto fora do recorte (XCLIP)
            p.transform(t);
            out.push_back(p);
        }
    }
}

void BlockReference::move(double dx, double dy) { position = position + WorldPoint{dx, dy}; }

void BlockReference::rotate(const WorldPoint& center, double angle)
{
    position = rotatePoint(position, center, angle);
    rotation = normalizeAngle(rotation + angle);
}

void BlockReference::mirror(const WorldPoint& a, const WorldPoint& b)
{
    // Espelho = rotação de 2φ − θ com a escala Y invertida.
    const double lineAngle = std::atan2(b.y - a.y, b.x - a.x);
    position = reflectPoint(position, a, b);
    rotation = normalizeAngle(2.0 * lineAngle - rotation);
    scaleY = -scaleY;
}

void BlockReference::scale(const WorldPoint& c, double f)
{
    position = scalePoint(position, c, f);
    scaleX *= f;
    scaleY *= f;
}

std::vector<EntityPtr> BlockReference::explode() const
{
    std::vector<EntityPtr> out;
    if (!block)
        return out;
    const Affine t = transform();
    for (const EntityPtr& e : content()) {
        if (e->type() == EntityType::AttributeDefinition) {
            const auto& def = static_cast<const AttributeDefinition&>(*e);
            const QString value = attributeValue(def);
            if (def.invisible || value.isEmpty())
                continue;
            const TextEntity text = def.asText(value);
            out.push_back(transformedClone(text, t));
        } else {
            out.push_back(transformedClone(*e, t));
        }
    }
    return out;
}

// ---------------------------------------------------------------- transformação genérica

std::shared_ptr<Entity> transformedClone(const Entity& e, const Affine& t)
{
    std::shared_ptr<Entity> copy = e.clone();
    const double len1 = std::hypot(t.a, t.b), len2 = std::hypot(t.c, t.d);
    const double dot = t.a * t.c + t.b * t.d;
    const bool similarity = len1 > 0.0 && std::abs(len1 - len2) <= 1e-9 * len1 && std::abs(dot) <= 1e-9 * len1 * len1;

    if (similarity) {
        // Semelhança: espelho (se houver) + escala + rotação + deslocamento.
        Affine m = t;
        const bool mirrored = t.determinant() < 0.0;
        if (mirrored) {
            copy->mirror({0.0, 0.0}, {1.0, 0.0}); // y -> -y
            m = t * Affine::scaling(1.0, -1.0);
        }
        if (std::abs(len1 - 1.0) > 1e-12)
            copy->scale({0.0, 0.0}, len1);
        const double angle = std::atan2(m.b, m.a);
        if (angle != 0.0)
            copy->rotate({0.0, 0.0}, angle);
        copy->move(t.tx, t.ty);
        return copy;
    }

    // Escala não uniforme: aplica ponto a ponto.
    switch (e.type()) {
    case EntityType::Point: {
        auto& p = static_cast<PointEntity&>(*copy);
        p.position = t.apply(p.position);
        return copy;
    }
    case EntityType::Line: {
        auto& l = static_cast<LineEntity&>(*copy);
        l.start = t.apply(l.start);
        l.end = t.apply(l.end);
        return copy;
    }
    case EntityType::Polyline: {
        auto& pl = static_cast<PolylineEntity&>(*copy);
        for (WorldPoint& p : pl.points)
            p = t.apply(p);
        return copy;
    }
    case EntityType::Circle:
    case EntityType::Arc:
    case EntityType::Ellipse:
    case EntityType::Spline: {
        // Vira uma polilinha (elipse aproximada).
        std::vector<Segment> segs;
        e.segments(segs, 200.0 / std::max(1e-9, e.bounds(1.0).maxX - e.bounds(1.0).minX));
        std::vector<WorldPoint> pts;
        for (const Segment& s : segs) {
            if (pts.empty())
                pts.push_back(t.apply(s.a));
            pts.push_back(t.apply(s.b));
        }
        const bool closed = e.type() == EntityType::Circle
                            || (e.type() == EntityType::Ellipse && static_cast<const EllipseEntity&>(e).isFull());
        if (closed && !pts.empty())
            pts.pop_back();
        auto pl = std::make_shared<PolylineEntity>(pts, closed);
        pl->props = e.props;
        return pl;
    }
    case EntityType::Text:
    case EntityType::AttributeDefinition: {
        WorldPoint* pos = nullptr;
        double* height = nullptr;
        double* angle = nullptr;
        if (e.type() == EntityType::Text) {
            auto& x = static_cast<TextEntity&>(*copy);
            pos = &x.position, height = &x.height, angle = &x.angle;
        } else {
            auto& x = static_cast<AttributeDefinition&>(*copy);
            pos = &x.position, height = &x.height, angle = &x.angle;
        }
        const WorldPoint u = t.applyVector({std::cos(*angle), std::sin(*angle)});
        const WorldPoint v = t.applyVector({-std::sin(*angle), std::cos(*angle)});
        *pos = t.apply(*pos);
        *angle = normalizeAngle(std::atan2(u.y, u.x));
        *height *= std::abs(u.x * v.y - u.y * v.x) / std::max(1e-12, std::hypot(u.x, u.y));
        return copy;
    }
    case EntityType::Hatch: {
        auto& h = static_cast<HatchEntity&>(*copy);
        for (auto& loop : h.loops)
            for (WorldPoint& p : loop)
                p = t.apply(p);
        return copy;
    }
    case EntityType::Viewport: {
        auto& v = static_cast<ViewportEntity&>(*copy);
        const Box b = v.paperBox();
        Box nb;
        nb.add(t.apply({b.minX, b.minY}));
        nb.add(t.apply({b.maxX, b.maxY}));
        v.center = {(nb.minX + nb.maxX) / 2.0, (nb.minY + nb.maxY) / 2.0};
        v.width = nb.maxX - nb.minX;
        v.height = nb.maxY - nb.minY;
        return copy;
    }
    case EntityType::BlockReference: {
        auto& r = static_cast<BlockReference&>(*copy);
        const WorldPoint u = t.applyVector({std::cos(r.rotation), std::sin(r.rotation)});
        const WorldPoint v = t.applyVector({-std::sin(r.rotation), std::cos(r.rotation)});
        const double lu = std::hypot(u.x, u.y);
        r.position = t.apply(r.position);
        r.rotation = normalizeAngle(std::atan2(u.y, u.x));
        r.scaleX *= lu;
        r.scaleY *= (u.x * v.y - u.y * v.x) / std::max(1e-12, lu);
        return copy;
    }
    }
    return copy;
}

// ---------------------------------------------------------------- Hachura

const std::vector<HatchPattern>& hatchPatterns()
{
    // Padrões do acadiso.pat (unidades do desenho; ajuste com a escala).
    static const std::vector<HatchPattern> list = {
        {QStringLiteral("SOLID"), QStringLiteral("Solid fill"), {}},
        {QStringLiteral("ANSI31"), QStringLiteral("ANSI Iron, Brick, Stone masonry"), {{45, 0, 0, 0, 3.175, {}}}},
        {QStringLiteral("ANSI32"), QStringLiteral("ANSI Steel"), {{45, 0, 0, 0, 9.525, {}}, {45, 4.490128, 0, 0, 9.525, {}}}},
        {QStringLiteral("ANSI37"), QStringLiteral("ANSI Lead, Zinc, Magnesium"), {{45, 0, 0, 0, 3.175, {}}, {135, 0, 0, 0, 3.175, {}}}},
        {QStringLiteral("NET"), QStringLiteral("Horizontal / vertical grid"), {{0, 0, 0, 0, 3.175, {}}, {90, 0, 0, 0, 3.175, {}}}},
        {QStringLiteral("LINE"), QStringLiteral("Parallel horizontal lines"), {{0, 0, 0, 0, 3.175, {}}}},
        {QStringLiteral("DOTS"), QStringLiteral("A series of dots"), {{0, 0, 0, 0.79375, 1.5875, {0, -1.5875}}}},
        {QStringLiteral("DASH"), QStringLiteral("Dashed lines"), {{0, 0, 0, 3.175, 3.175, {3.175, -3.175}}}},
        {QStringLiteral("BRICK"), QStringLiteral("Brick or masonry-type surface"),
         {{0, 0, 0, 0, 6.35, {}}, {90, 0, 0, 6.35, 6.35, {6.35, -6.35}}, {90, 3.175, 0, 6.35, 6.35, {-6.35, 6.35}}}},
        {QStringLiteral("EARTH"), QStringLiteral("Earth or ground (subterranean)"),
         {{0, 0, 0, 6.35, 6.35, {6.35, -6.35}},
          {0, 0, 2.38125, 6.35, 6.35, {6.35, -6.35}},
          {0, 0, 4.7625, 6.35, 6.35, {6.35, -6.35}},
          {90, 0.79375, 5.55625, -6.35, 6.35, {6.35, -6.35}},
          {90, 3.175, 5.55625, -6.35, 6.35, {6.35, -6.35}},
          {90, 5.55625, 5.55625, -6.35, 6.35, {6.35, -6.35}}}},
    };
    return list;
}

const HatchPattern* findHatchPattern(const QString& name)
{
    for (const HatchPattern& p : hatchPatterns())
        if (p.name.compare(name, Qt::CaseInsensitive) == 0)
            return &p;
    return nullptr;
}

QStringList HatchEntity::gradientNames()
{
    return {QStringLiteral("GR_LINEAR"), QStringLiteral("GR_CYLIN"), QStringLiteral("GR_INVCYL"),
            QStringLiteral("GR_SPHER"),  QStringLiteral("GR_INVSPH"), QStringLiteral("GR_HEMISP"),
            QStringLiteral("GR_INVHEM"), QStringLiteral("GR_CURVED"), QStringLiteral("GR_INVCUR")};
}

HatchEntity::GradientFrame HatchEntity::gradientFrame() const
{
    GradientFrame f;
    f.d = {std::cos(patternAngle), std::sin(patternAngle)};
    f.n = {-f.d.y, f.d.x};
    bool first = true;
    Box box;
    for (const auto& loop : loops)
        for (const WorldPoint& p : loop) {
            box.add(p);
            const double u = p.x * f.d.x + p.y * f.d.y, v = p.x * f.n.x + p.y * f.n.y;
            if (first) {
                f.u0 = f.u1 = u;
                f.v0 = f.v1 = v;
                first = false;
            }
            f.u0 = std::min(f.u0, u), f.u1 = std::max(f.u1, u);
            f.v0 = std::min(f.v0, v), f.v1 = std::max(f.v1, v);
        }
    if (box.valid())
        f.c = {(box.minX + box.maxX) / 2.0, (box.minY + box.maxY) / 2.0};
    if (!gradCentered) // fora do centro: a luz vai para cima e para a esquerda, como no CAD
        f.c = f.c + WorldPoint{-(box.maxX - box.minX) / 4.0, (box.maxY - box.minY) / 4.0};
    f.radius = std::max(1e-12, std::hypot(box.maxX - box.minX, box.maxY - box.minY) / 2.0);
    return f;
}

double HatchEntity::gradientValue(const GradientFrame& f, const WorldPoint& p) const
{
    const double du = f.u1 - f.u0, dv = f.v1 - f.v0;
    const double s = du > 0 ? std::clamp((p.x * f.d.x + p.y * f.d.y - f.u0) / du, 0.0, 1.0) : 0.0;
    const double r = std::clamp(distance(p, f.c) / f.radius, 0.0, 1.0);
    const QString name = pattern.toUpper();
    if (name == QLatin1String("GR_CYLIN"))
        return 1.0 - std::abs(2.0 * s - 1.0);
    if (name == QLatin1String("GR_INVCYL"))
        return std::abs(2.0 * s - 1.0);
    if (name == QLatin1String("GR_SPHER"))
        return 1.0 - r;
    if (name == QLatin1String("GR_INVSPH"))
        return r;
    if (name == QLatin1String("GR_HEMISP") || name == QLatin1String("GR_INVHEM")) {
        // Centro no meio da borda de baixo (no sentido do ângulo).
        const double v = dv > 0 ? (p.x * f.n.x + p.y * f.n.y - f.v0) / dv : 0.0;
        const double h = std::clamp(std::hypot(2.0 * s - 1.0, v), 0.0, 1.0);
        return name == QLatin1String("GR_HEMISP") ? 1.0 - h : h;
    }
    if (name == QLatin1String("GR_CURVED"))
        return 1.0 - (1.0 - s) * (1.0 - s);
    if (name == QLatin1String("GR_INVCUR"))
        return (1.0 - s) * (1.0 - s);
    return s; // GR_LINEAR
}

double HatchEntity::gradientValue(const WorldPoint& p) const { return gradientValue(gradientFrame(), p); }

bool HatchEntity::isSolid() const
{
    if (wipeout || isGradient())
        return true;
    const HatchPattern* p = findHatchPattern(pattern);
    return p ? p->families.empty() : pattern.compare(QLatin1String("SOLID"), Qt::CaseInsensitive) == 0;
}

bool HatchEntity::contains(const WorldPoint& p) const
{
    bool inside = false;
    for (const auto& loop : loops) {
        const size_t n = loop.size();
        for (size_t i = 0, j = n - 1; i < n; j = i++) {
            const WorldPoint& a = loop[i];
            const WorldPoint& b = loop[j];
            if ((a.y > p.y) != (b.y > p.y) && p.x < (b.x - a.x) * (p.y - a.y) / (b.y - a.y) + a.x)
                inside = !inside;
        }
    }
    return inside;
}

double HatchEntity::area() const
{
    // Área com sinal de cada contorno; ilhas são descontadas.
    std::vector<double> areas;
    for (const auto& loop : loops) {
        if (loop.size() < 3) {
            areas.push_back(0.0);
            continue;
        }
        const WorldPoint o = loop.front();
        double twice = 0.0;
        for (size_t i = 1; i + 1 < loop.size(); ++i) {
            const WorldPoint a = loop[i] - o, b = loop[i + 1] - o;
            twice += a.x * b.y - b.x * a.y;
        }
        areas.push_back(std::abs(twice) / 2.0);
    }
    if (areas.empty())
        return 0.0;
    // O maior contorno é o de fora; os outros são ilhas.
    const auto outer = std::max_element(areas.begin(), areas.end());
    double total = *outer;
    for (auto it = areas.begin(); it != areas.end(); ++it)
        if (it != outer)
            total -= *it;
    return std::max(0.0, total);
}

void HatchEntity::hitSegments(std::vector<Segment>& out, double) const
{
    for (const auto& loop : loops)
        for (size_t i = 0; i < loop.size(); ++i)
            out.push_back({loop[i], loop[(i + 1) % loop.size()]});
}

double HatchEntity::distanceTo(const WorldPoint& p, double pixelsPerMeter) const
{
    if (contains(p))
        return 0.0;
    return Entity::distanceTo(p, pixelsPerMeter);
}

void HatchEntity::segments(std::vector<Segment>& out, double pixelsPerMeter) const
{
    const HatchPattern* pat = findHatchPattern(pattern);
    if (!pat) // padrão que não conhecemos (veio de um DXF): mostra como ANSI31
        pat = findHatchPattern(QStringLiteral("ANSI31"));
    if (!pat || pat->families.empty() || loops.empty() || patternScale <= 0.0)
        return; // SOLID: preenchido pela área de desenho

    Box box;
    for (const auto& loop : loops)
        for (const WorldPoint& p : loop)
            box.add(p);
    if (!box.valid())
        return;
    // Trabalha relativo a um ponto do desenho (precisão com UTM).
    const WorldPoint base{std::floor(box.minX), std::floor(box.minY)};

    for (const HatchLineFamily& f : pat->families) {
        const double theta = f.angle * kPi / 180.0 + patternAngle;
        const double c = std::cos(theta), s = std::sin(theta);
        const double spacing = std::abs(f.deltaY) * patternScale;
        if (spacing <= 0.0)
            continue;
        // Origem da família (rodada pelo ângulo da hachura), relativa à base.
        const WorldPoint famOrigin = rotatePoint({f.originX * patternScale, f.originY * patternScale}, {0, 0}, patternAngle);
        const WorldPoint o = origin + famOrigin - base; // origem do padrão relativa à base
        // Sistema local: u ao longo das linhas, v perpendicular.
        auto toLocal = [&](const WorldPoint& w) {
            const WorldPoint d = (w - base) - o;
            return WorldPoint{d.x * c + d.y * s, -d.x * s + d.y * c};
        };
        auto toWorld = [&](double u, double v) {
            return WorldPoint{base.x + o.x + u * c - v * s, base.y + o.y + u * s + v * c};
        };

        std::vector<std::vector<WorldPoint>> local;
        double vmin = std::numeric_limits<double>::infinity(), vmax = -vmin;
        for (const auto& loop : loops) {
            std::vector<WorldPoint> l;
            for (const WorldPoint& p : loop) {
                l.push_back(toLocal(p));
                vmin = std::min(vmin, l.back().y);
                vmax = std::max(vmax, l.back().y);
            }
            local.push_back(std::move(l));
        }
        const long long k0 = (long long)std::ceil(vmin / spacing);
        const long long k1 = (long long)std::floor(vmax / spacing);
        if (k1 - k0 > 4000 || spacing * pixelsPerMeter < 0.8)
            continue; // linhas densas demais para ver: não desenha esta família

        double dashLength = 0.0;
        for (double d : f.dashes)
            dashLength += std::abs(d) * patternScale;
        const double dot = 1.0 / std::max(pixelsPerMeter, 1e-9);

        std::vector<double> xs;
        for (long long k = k0; k <= k1; ++k) {
            const double v = k * spacing;
            xs.clear();
            for (const auto& l : local) {
                const size_t n = l.size();
                for (size_t i = 0, j = n - 1; i < n; j = i++) {
                    const WorldPoint& a = l[j];
                    const WorldPoint& b = l[i];
                    if ((a.y > v) != (b.y > v))
                        xs.push_back(a.x + (v - a.y) * (b.x - a.x) / (b.y - a.y));
                }
            }
            std::sort(xs.begin(), xs.end());
            const double shift = k * f.deltaX * patternScale; // deslocamento do padrão de traços nesta linha
            for (size_t i = 0; i + 1 < xs.size(); i += 2) {
                const double x0 = xs[i], x1 = xs[i + 1];
                if (f.dashes.empty() || dashLength <= 0.0) {
                    out.push_back({toWorld(x0, v), toWorld(x1, v)});
                    continue;
                }
                if ((x1 - x0) / dashLength > 2000.0) {
                    out.push_back({toWorld(x0, v), toWorld(x1, v)});
                    continue;
                }
                // Começa no início do ciclo de traços anterior a x0.
                double x = shift + std::floor((x0 - shift) / dashLength) * dashLength;
                for (int guard = 0; x < x1 && guard < 100000; ++guard) {
                    for (double d : f.dashes) {
                        const double len = std::abs(d) * patternScale;
                        if (d >= 0.0) {
                            const double a = std::max(x, x0);
                            const double b = std::min(x + (d == 0.0 ? dot : len), x1);
                            if (b > a)
                                out.push_back({toWorld(a, v), toWorld(b, v)});
                        }
                        x += len;
                        if (x >= x1)
                            break;
                    }
                }
            }
        }
    }
}

void HatchEntity::move(double dx, double dy)
{
    for (auto& loop : loops)
        for (WorldPoint& p : loop)
            p = p + WorldPoint{dx, dy};
    origin = origin + WorldPoint{dx, dy};
    for (WorldPoint& s : seeds)
        s = s + WorldPoint{dx, dy};
}

void HatchEntity::rotate(const WorldPoint& center, double angle)
{
    for (auto& loop : loops)
        for (WorldPoint& p : loop)
            p = rotatePoint(p, center, angle);
    origin = rotatePoint(origin, center, angle);
    for (WorldPoint& s : seeds)
        s = rotatePoint(s, center, angle);
    patternAngle = normalizeAngle(patternAngle + angle);
}

void HatchEntity::mirror(const WorldPoint& a, const WorldPoint& b)
{
    for (auto& loop : loops)
        for (WorldPoint& p : loop)
            p = reflectPoint(p, a, b);
    origin = reflectPoint(origin, a, b);
    for (WorldPoint& s : seeds)
        s = reflectPoint(s, a, b);
    const double lineAngle = std::atan2(b.y - a.y, b.x - a.x);
    patternAngle = normalizeAngle(2.0 * lineAngle - patternAngle);
}

void HatchEntity::scale(const WorldPoint& center, double factor)
{
    for (auto& loop : loops)
        for (WorldPoint& p : loop)
            p = scalePoint(p, center, factor);
    origin = scalePoint(origin, center, factor);
    for (WorldPoint& s : seeds)
        s = scalePoint(s, center, factor);
    patternScale *= factor;
}

// ---------------------------------------------------------------- Viewport

Box ViewportEntity::paperBox() const
{
    return Box::fromCorners({center.x - width / 2.0, center.y - height / 2.0},
                            {center.x + width / 2.0, center.y + height / 2.0});
}

void ViewportEntity::segments(std::vector<Segment>& out, double) const
{
    const std::vector<WorldPoint> p = outline();
    for (size_t i = 0; i < p.size(); ++i)
        out.push_back({p[i], p[(i + 1) % p.size()]});
}

void ViewportEntity::snapPoints(std::vector<SnapPoint>& out) const
{
    const std::vector<WorldPoint> p = outline();
    const size_t n = p.size();
    for (size_t i = 0; i < n; ++i) {
        out.push_back({SnapType::Endpoint, p[i]});
        out.push_back({SnapType::Midpoint, midpoint(p[i], p[(i + 1) % n])});
    }
    out.push_back({SnapType::Center, center});
}

void ViewportEntity::move(double dx, double dy)
{
    center = center + WorldPoint{dx, dy};
    for (WorldPoint& p : clip)
        p = p + WorldPoint{dx, dy};
}
void ViewportEntity::rotate(const WorldPoint& c, double a)
{
    const WorldPoint before = center;
    center = rotatePoint(center, c, a);
    for (WorldPoint& p : clip)
        p = p + (center - before); // o contorno acompanha (a vista não gira)
}
void ViewportEntity::mirror(const WorldPoint& a, const WorldPoint& b)
{
    const WorldPoint before = center;
    center = reflectPoint(center, a, b);
    for (WorldPoint& p : clip)
        p = p + (center - before);
}
void ViewportEntity::scale(const WorldPoint& c, double f)
{
    for (WorldPoint& p : clip)
        p = scalePoint(p, c, f);
    center = scalePoint(center, c, f);
    width *= std::abs(f);
    height *= std::abs(f);
}

Affine ViewportEntity::modelToPaper() const
{
    // Mesma projeção da vista do Model: giro (viewAngle) e inclinação (viewTilt), na escala.
    const double s = viewScale;
    const double c = std::cos(viewAngle), si = std::sin(viewAngle);
    double tc = std::cos(viewTilt);
    if (std::abs(tc) < 0.01)
        tc = tc < 0.0 ? -0.01 : 0.01; // quase de lado: não deixa a folha virar uma linha
    Affine t;
    t.a = s * c;
    t.c = s * si;
    t.b = -s * si * tc;
    t.d = s * c * tc;
    if (!is3D()) {
        t.a = t.d = s;
        t.b = t.c = 0.0;
    }
    t.tx = center.x - (t.a * viewCenter.x + t.c * viewCenter.y);
    t.ty = center.y - (t.b * viewCenter.x + t.d * viewCenter.y);
    return t;
}

WorldPoint ViewportEntity::zToPaper() const
{
    return {0.0, viewTilt == 0.0 ? 0.0 : viewScale * std::sin(viewTilt)};
}

Affine ViewportEntity::paperToModel() const
{
    if (is3D())
        return modelToPaper().inverted();
    Affine t;
    const double k = viewScale > 0.0 ? 1.0 / viewScale : 1.0;
    t.a = k;
    t.d = k;
    t.tx = viewCenter.x - k * center.x;
    t.ty = viewCenter.y - k * center.y;
    return t;
}

// ---------------------------------------------------------------- alças (grips)

void PointEntity::grips(std::vector<WorldPoint>& out) const { out.push_back(position); }
bool PointEntity::moveGrip(int, const WorldPoint& to)
{
    position = to;
    return true;
}

void LineEntity::grips(std::vector<WorldPoint>& out) const
{
    out.push_back(start);
    out.push_back((start + end) * 0.5);
    out.push_back(end);
}
bool LineEntity::moveGrip(int index, const WorldPoint& to)
{
    if (index == 0)
        start = to;
    else if (index == 2)
        end = to;
    else {
        const WorldPoint d = to - (start + end) * 0.5; // meio: move a linha toda
        move(d.x, d.y);
    }
    return distance(start, end) > 0.0;
}

void PolylineEntity::grips(std::vector<WorldPoint>& out) const
{
    for (const WorldPoint& p : points)
        out.push_back(p);
    if (is3D())
        return; // 3D Polyline: alças só nos vértices (como no AutoCAD)
    // Meio de cada trecho: estica o trecho (reto) ou muda a curva (arco).
    for (size_t s = 0; s < segmentCount(); ++s)
        out.push_back(segmentMid(s));
}
bool PolylineEntity::moveGrip(int index, const WorldPoint& to)
{
    const int n = int(points.size());
    if (index < 0)
        return false;
    if (index < n) {
        points[size_t(index)] = to;
        return true;
    }
    const int seg = index - n;
    const int a = seg, b = (seg + 1) % n;
    if (seg >= n || (!closed && seg >= n - 1))
        return false;
    if (bulge(size_t(seg)) != 0.0) { // arco: passa a curva pelo ponto (como no CAD)
        setSegmentThrough(size_t(seg), to);
        return true;
    }
    const WorldPoint d = to - (points[size_t(a)] + points[size_t(b)]) * 0.5;
    points[size_t(a)] = points[size_t(a)] + d;
    points[size_t(b)] = points[size_t(b)] + d;
    return true;
}

void CircleEntity::grips(std::vector<WorldPoint>& out) const
{
    out.push_back(center);
    out.push_back(center + WorldPoint{radius, 0});
    out.push_back(center + WorldPoint{0, radius});
    out.push_back(center + WorldPoint{-radius, 0});
    out.push_back(center + WorldPoint{0, -radius});
}
bool CircleEntity::moveGrip(int index, const WorldPoint& to)
{
    if (index == 0) {
        center = to;
        return true;
    }
    const double r = distance(center, to);
    if (r <= 0.0)
        return false;
    radius = r; // quadrante: muda o raio
    return true;
}

void ArcEntity::grips(std::vector<WorldPoint>& out) const
{
    out.push_back(pointAt(startAngle));
    out.push_back(pointAt(startAngle + sweep / 2.0));
    out.push_back(pointAt(startAngle + sweep));
    out.push_back(center);
}
bool ArcEntity::moveGrip(int index, const WorldPoint& to)
{
    if (index == 3) {
        center = to;
        return true;
    }
    WorldPoint p[3] = {pointAt(startAngle), pointAt(startAngle + sweep / 2.0), pointAt(startAngle + sweep)};
    p[std::clamp(index, 0, 2)] = to;
    const auto arc = fromThreePoints(p[0], p[1], p[2]);
    if (!arc)
        return false;
    center = arc->center;
    radius = arc->radius;
    startAngle = arc->startAngle;
    sweep = arc->sweep;
    return true;
}

void TextEntity::grips(std::vector<WorldPoint>& out) const { out.push_back(position); }
bool TextEntity::moveGrip(int, const WorldPoint& to)
{
    position = to;
    return true;
}

void AttributeDefinition::grips(std::vector<WorldPoint>& out) const { out.push_back(position); }
bool AttributeDefinition::moveGrip(int, const WorldPoint& to)
{
    position = to;
    return true;
}

void BlockReference::grips(std::vector<WorldPoint>& out) const { out.push_back(position); }
bool BlockReference::moveGrip(int, const WorldPoint& to)
{
    position = to;
    return true;
}

std::vector<WorldPoint> ViewportEntity::outline() const
{
    if (clip.size() >= 3)
        return clip;
    const Box b = paperBox();
    return {{b.minX, b.minY}, {b.maxX, b.minY}, {b.maxX, b.maxY}, {b.minX, b.maxY}};
}

bool ViewportEntity::containsPaper(const WorldPoint& p) const
{
    if (clip.size() < 3)
        return paperBox().contains(p);
    bool inside = false;
    for (size_t i = 0, j = clip.size() - 1; i < clip.size(); j = i++) {
        const WorldPoint& a = clip[i];
        const WorldPoint& b = clip[j];
        if ((a.y > p.y) != (b.y > p.y) && p.x < (b.x - a.x) * (p.y - a.y) / (b.y - a.y) + a.x)
            inside = !inside;
    }
    return inside;
}

void ViewportEntity::setBox(const Box& box)
{
    // O Model fica parado na folha: o centro da vista acompanha o centro novo.
    const WorldPoint newCenter{(box.minX + box.maxX) / 2.0, (box.minY + box.maxY) / 2.0};
    viewCenter = paperToModel().apply(newCenter);
    center = newCenter;
    width = box.maxX - box.minX;
    height = box.maxY - box.minY;
}

void ViewportEntity::grips(std::vector<WorldPoint>& out) const
{
    for (const WorldPoint& p : outline())
        out.push_back(p);
}

bool ViewportEntity::moveGrip(int index, const WorldPoint& to)
{
    if (clip.size() >= 3) {
        if (index < 0 || index >= int(clip.size()))
            return false;
        clip[size_t(index)] = to;
        Box b;
        for (const WorldPoint& p : clip)
            b.add(p);
        if (b.maxX - b.minX <= 0.0 || b.maxY - b.minY <= 0.0)
            return false;
        setBox(b);
        return true;
    }
    // Retângulo: o canto oposto fica parado.
    const std::vector<WorldPoint> corners = outline();
    if (index < 0 || index > 3)
        return false;
    const WorldPoint opposite = corners[size_t((index + 2) % 4)];
    const Box b = Box::fromCorners(opposite, to);
    if (b.maxX - b.minX < 1.0 || b.maxY - b.minY < 1.0)
        return false;
    setBox(b);
    return true;
}

double LineEntity::zAt(const WorldPoint& p) const
{
    const double dx = end.x - start.x, dy = end.y - start.y;
    const double len2 = dx * dx + dy * dy;
    double t = len2 > 0.0 ? ((p.x - start.x) * dx + (p.y - start.y) * dy) / len2 : 0.0;
    t = std::clamp(t, 0.0, 1.0);
    return elevation + (endZ - elevation) * t;
}

// ---------------------------------------------------------------- Elipse

WorldPoint EllipseEntity::pointAt(double t) const
{
    const WorldPoint u = majorAxis;
    const WorldPoint v{-majorAxis.y * ratio, majorAxis.x * ratio};
    return center + u * std::cos(t) + v * std::sin(t);
}

void EllipseEntity::segments(std::vector<Segment>& out, double pixelsPerMeter) const
{
    const double rPx = majorRadius() * pixelsPerMeter;
    const double span = endParam - startParam;
    int n = 16;
    if (rPx > 0.5) {
        const double step = 2.0 * std::acos(std::clamp(1.0 - 0.25 / rPx, -1.0, 1.0));
        if (step > 0)
            n = int(std::ceil(std::abs(span) / step));
    }
    n = std::clamp(n, 16, 4096);
    WorldPoint prev = pointAt(startParam);
    for (int i = 1; i <= n; ++i) {
        const WorldPoint p = pointAt(startParam + span * i / n);
        out.push_back({prev, p});
        prev = p;
    }
}

void EllipseEntity::snapPoints(std::vector<SnapPoint>& out) const
{
    out.push_back({SnapType::Center, center});
    for (int k = 0; k < 4; ++k) {
        double t = k * kPi / 2;
        double rel = t - startParam;
        while (rel < 0)
            rel += 2 * kPi;
        if (isFull() || rel <= endParam - startParam + 1e-12)
            out.push_back({SnapType::Quadrant, pointAt(t)});
    }
    if (!isFull()) {
        out.push_back({SnapType::Endpoint, pointAt(startParam)});
        out.push_back({SnapType::Endpoint, pointAt(endParam)});
        out.push_back({SnapType::Midpoint, pointAt((startParam + endParam) / 2)});
    }
}

void EllipseEntity::grips(std::vector<WorldPoint>& out) const
{
    out.push_back(center);
    for (int k = 0; k < 4; ++k)
        out.push_back(pointAt(k * kPi / 2));
}

bool EllipseEntity::moveGrip(int index, const WorldPoint& to)
{
    if (index == 0) {
        center = to;
        return true;
    }
    if (index < 1 || index > 4)
        return false;
    const double d = distance(center, to);
    if (d <= 0)
        return false;
    if (index == 1 || index == 3) { // ponta do eixo maior: muda o tamanho e a direção
        const double minor = minorRadius();
        majorAxis = (index == 1 ? to - center : center - to);
        ratio = minor / d;
    } else { // ponta do eixo menor
        ratio = d / majorRadius();
    }
    if (ratio > 1.0) { // o menor passou do maior: troca os eixos
        const double newMajor = majorRadius() * ratio;
        const double rot = rotation() + kPi / 2;
        ratio = 1.0 / ratio;
        majorAxis = {newMajor * std::cos(rot), newMajor * std::sin(rot)};
        startParam -= kPi / 2;
        endParam -= kPi / 2;
    }
    return true;
}

void EllipseEntity::move(double dx, double dy) { center = center + WorldPoint{dx, dy}; }

void EllipseEntity::rotate(const WorldPoint& c, double angle)
{
    center = rotatePoint(center, c, angle);
    majorAxis = rotatePoint(majorAxis, {0, 0}, angle);
}

void EllipseEntity::mirror(const WorldPoint& a, const WorldPoint& b)
{
    // O espelho inverte o sentido: o ponto do parâmetro t vira o do parâmetro -t.
    center = reflectPoint(center, a, b);
    majorAxis = reflectPoint(majorAxis, {0, 0}, b - a);
    if (!isFull()) {
        const double s0 = -endParam, s1 = -startParam;
        startParam = s0;
        endParam = s1;
    }
}

void EllipseEntity::scale(const WorldPoint& c, double f)
{
    center = scalePoint(center, c, f);
    majorAxis = majorAxis * f;
}

double EllipseEntity::area() const { return kPi * majorRadius() * minorRadius(); }

double EllipseEntity::length() const
{
    std::vector<Segment> segs;
    segments(segs, 2000.0 / std::max(1e-9, majorRadius()));
    double l = 0;
    for (const Segment& s : segs)
        l += distance(s.a, s.b);
    return l;
}

// ---------------------------------------------------------------- XLINE / RAY

void XLineEntity::normalize()
{
    const double l = std::hypot(dir.x, dir.y);
    dir = l > 0 ? WorldPoint{dir.x / l, dir.y / l} : WorldPoint{1, 0};
}

void XLineEntity::segments(std::vector<Segment>& out, double) const
{
    out.push_back({ray ? base : base - dir * kReach, base + dir * kReach});
}

void XLineEntity::snapPoints(std::vector<SnapPoint>& out) const
{
    out.push_back({ray ? SnapType::Endpoint : SnapType::Midpoint, base});
}

void XLineEntity::grips(std::vector<WorldPoint>& out) const
{
    out.push_back(base);
    out.push_back(base + dir * 10.0);
    if (!ray)
        out.push_back(base - dir * 10.0);
}

bool XLineEntity::moveGrip(int index, const WorldPoint& to)
{
    if (index == 0) {
        base = to;
        return true;
    }
    const WorldPoint d = index == 1 ? to - base : base - to;
    if (std::hypot(d.x, d.y) <= 0)
        return false;
    dir = d;
    normalize();
    return true;
}

void XLineEntity::rotate(const WorldPoint& c, double angle)
{
    base = rotatePoint(base, c, angle);
    dir = rotatePoint(dir, {0, 0}, angle);
}

void XLineEntity::mirror(const WorldPoint& a, const WorldPoint& b)
{
    base = reflectPoint(base, a, b);
    dir = reflectPoint(dir, {0, 0}, b - a);
}

void XLineEntity::scale(const WorldPoint& c, double f) { base = scalePoint(base, c, f); }

// ---------------------------------------------------------------- SPLINE

namespace {

// Funções de base B-spline N(i,p)(u) para todos os i (Cox-de Boor).
std::vector<double> basisAll(int p, const std::vector<double>& U, int nCtrl, double u)
{
    std::vector<double> N(size_t(nCtrl), 0.0);
    const double uMax = U[size_t(nCtrl)];
    if (u >= uMax) { // fim: só o último
        N[size_t(nCtrl - 1)] = 1.0;
        return N;
    }
    std::vector<double> tmp(U.size() - 1, 0.0);
    for (size_t i = 0; i + 1 < U.size(); ++i)
        tmp[i] = (u >= U[i] && u < U[i + 1]) ? 1.0 : 0.0;
    for (int k = 1; k <= p; ++k)
        for (size_t i = 0; i + size_t(k) + 1 < U.size(); ++i) {
            double a = 0, b = 0;
            const double d1 = U[i + size_t(k)] - U[i], d2 = U[i + size_t(k) + 1] - U[i + 1];
            if (d1 > 0)
                a = (u - U[i]) / d1 * tmp[i];
            if (d2 > 0)
                b = (U[i + size_t(k) + 1] - u) / d2 * tmp[i + 1];
            tmp[i] = a + b;
        }
    for (int i = 0; i < nCtrl; ++i)
        N[size_t(i)] = tmp[size_t(i)];
    return N;
}

// Resolve A·x = b (Gauss com pivô), A n×n.
bool solve(std::vector<std::vector<double>> A, std::vector<WorldPoint>& b)
{
    const size_t n = A.size();
    for (size_t c = 0; c < n; ++c) {
        size_t piv = c;
        for (size_t r = c + 1; r < n; ++r)
            if (std::abs(A[r][c]) > std::abs(A[piv][c]))
                piv = r;
        if (std::abs(A[piv][c]) < 1e-14)
            return false;
        std::swap(A[c], A[piv]);
        std::swap(b[c], b[piv]);
        for (size_t r = 0; r < n; ++r) {
            if (r == c || A[r][c] == 0.0)
                continue;
            const double f = A[r][c] / A[c][c];
            for (size_t k = c; k < n; ++k)
                A[r][k] -= f * A[c][k];
            b[r] = b[r] - b[c] * f;
        }
    }
    for (size_t i = 0; i < n; ++i)
        b[i] = b[i] * (1.0 / A[i][i]);
    return true;
}

} // namespace

std::shared_ptr<SplineEntity> SplineEntity::fromControlPoints(const std::vector<WorldPoint>& cv, int deg)
{
    auto s = std::make_shared<SplineEntity>();
    const int n = int(cv.size());
    s->degree = std::max(1, std::min(deg, n - 1));
    s->control = cv;
    const int p = s->degree;
    for (int i = 0; i <= p; ++i)
        s->knots.push_back(0.0);
    for (int i = 1; i < n - p; ++i)
        s->knots.push_back(double(i) / (n - p));
    for (int i = 0; i <= p; ++i)
        s->knots.push_back(1.0);
    return s;
}

std::shared_ptr<SplineEntity> SplineEntity::throughPoints(const std::vector<WorldPoint>& fitPts, bool isClosed)
{
    auto s = std::make_shared<SplineEntity>();
    s->fit = fitPts;
    s->closed = isClosed;
    s->refit();
    return s;
}

void SplineEntity::refit()
{
    std::vector<WorldPoint> Q = fit;
    if (closed && Q.size() > 2 && distance(Q.front(), Q.back()) > 1e-12)
        Q.push_back(Q.front()); // fechada: volta ao começo
    const int n = int(Q.size());
    if (n < 2)
        return;
    const int p = std::min(3, n - 1);
    degree = p;
    // Parâmetros pelo comprimento das cordas.
    std::vector<double> u(size_t(n), 0.0);
    double total = 0;
    for (int i = 1; i < n; ++i)
        total += distance(Q[size_t(i - 1)], Q[size_t(i)]);
    for (int i = 1; i < n; ++i)
        u[size_t(i)] = total > 0 ? u[size_t(i - 1)] + distance(Q[size_t(i - 1)], Q[size_t(i)]) / total : double(i) / (n - 1);
    u.back() = 1.0;
    // Nós pela média dos parâmetros.
    knots.assign(size_t(p + 1), 0.0);
    for (int j = 1; j < n - p; ++j) {
        double sum = 0;
        for (int i = j; i < j + p; ++i)
            sum += u[size_t(i)];
        knots.push_back(sum / p);
    }
    for (int i = 0; i <= p; ++i)
        knots.push_back(1.0);
    std::vector<std::vector<double>> A(static_cast<size_t>(n));
    for (int k = 0; k < n; ++k)
        A[size_t(k)] = basisAll(p, knots, n, u[size_t(k)]);
    std::vector<WorldPoint> P = Q;
    if (solve(A, P))
        control = P;
    else
        *this = *fromControlPoints(Q, p), fit = Q;
    weights.clear();
}

std::vector<WorldPoint> SplineEntity::evaluate(int samplesPerSpan) const
{
    const int n = int(control.size());
    const int p = degree;
    if (p < 1 || n <= p || int(knots.size()) != n + p + 1)
        return control;
    const double t0 = knots[size_t(p)], t1 = knots[size_t(n)];
    const int samples = std::max(8, (n - p) * samplesPerSpan);
    std::vector<WorldPoint> out;
    for (int s = 0; s <= samples; ++s) {
        const double t = t0 + (t1 - t0) * s / samples;
        const std::vector<double> N = basisAll(p, knots, n, t);
        double x = 0, y = 0, w = 0;
        for (int i = 0; i < n; ++i) {
            const double wi = weights.size() == control.size() ? weights[size_t(i)] : 1.0;
            x += N[size_t(i)] * wi * control[size_t(i)].x;
            y += N[size_t(i)] * wi * control[size_t(i)].y;
            w += N[size_t(i)] * wi;
        }
        out.push_back(w != 0 ? WorldPoint{x / w, y / w} : control.back());
    }
    return out;
}

void SplineEntity::segments(std::vector<Segment>& out, double pixelsPerMeter) const
{
    // Mais pontos quando o trecho aparece grande na tela.
    double size = 0;
    for (size_t i = 1; i < control.size(); ++i)
        size += distance(control[i - 1], control[i]);
    const int spans = std::max(1, int(control.size()) - degree);
    const int per = std::clamp(int(size * pixelsPerMeter / spans / 6.0), 8, 64);
    const std::vector<WorldPoint> pts = evaluate(per);
    for (size_t i = 1; i < pts.size(); ++i)
        out.push_back({pts[i - 1], pts[i]});
}

void SplineEntity::snapPoints(std::vector<SnapPoint>& out) const
{
    if (control.empty())
        return;
    const std::vector<WorldPoint> pts = evaluate(8);
    out.push_back({SnapType::Endpoint, pts.front()});
    if (!closed)
        out.push_back({SnapType::Endpoint, pts.back()});
    for (const WorldPoint& f : fit)
        out.push_back({SnapType::Node, f});
}

void SplineEntity::grips(std::vector<WorldPoint>& out) const
{
    for (const WorldPoint& p : fit.empty() ? control : fit)
        out.push_back(p);
}

bool SplineEntity::moveGrip(int index, const WorldPoint& to)
{
    std::vector<WorldPoint>& v = fit.empty() ? control : fit;
    if (index < 0 || index >= int(v.size()))
        return false;
    v[size_t(index)] = to;
    if (!fit.empty())
        refit();
    return true;
}

void SplineEntity::move(double dx, double dy)
{
    for (WorldPoint& p : control)
        p = p + WorldPoint{dx, dy};
    for (WorldPoint& p : fit)
        p = p + WorldPoint{dx, dy};
}

void SplineEntity::rotate(const WorldPoint& c, double angle)
{
    for (WorldPoint& p : control)
        p = rotatePoint(p, c, angle);
    for (WorldPoint& p : fit)
        p = rotatePoint(p, c, angle);
}

void SplineEntity::mirror(const WorldPoint& a, const WorldPoint& b)
{
    for (WorldPoint& p : control)
        p = reflectPoint(p, a, b);
    for (WorldPoint& p : fit)
        p = reflectPoint(p, a, b);
}

void SplineEntity::scale(const WorldPoint& c, double f)
{
    for (WorldPoint& p : control)
        p = scalePoint(p, c, f);
    for (WorldPoint& p : fit)
        p = scalePoint(p, c, f);
}

double SplineEntity::length() const
{
    const std::vector<WorldPoint> pts = evaluate(64);
    double l = 0;
    for (size_t i = 1; i < pts.size(); ++i)
        l += distance(pts[i - 1], pts[i]);
    return l;
}

// =====================================================================
// Imagem

namespace {
struct CachedImage
{
    QDateTime modified;
    std::shared_ptr<QImage> image;
    QSize size; // no arquivo
};

const CachedImage* cachedImage(const QString& path)
{
    constexpr int kMaxSide = 8192; // imagem maior: guarda reduzida
    static std::map<QString, CachedImage> cache;
    const QFileInfo info(path);
    const QString key = info.absoluteFilePath().toLower();
    if (!info.exists())
        return nullptr;
    auto it = cache.find(key);
    if (it == cache.end() || it->second.modified != info.lastModified()) {
        CachedImage c{info.lastModified(), nullptr, QSize()};
        QImage img;
        const QString ext = info.suffix().toLower();
        if (ext == QLatin1String("tif") || ext == QLatin1String("tiff"))
            img = gis::readTiff(info.absoluteFilePath(), kMaxSide, &c.size, nullptr);
        if (img.isNull()) {
            QImageReader reader(info.absoluteFilePath());
            reader.setDecideFormatFromContent(true);
            const int limit = QImageReader::allocationLimit();
            QImageReader::setAllocationLimit(4096); // o limite do Qt (256 MB) recusa ortofotos
            c.size = reader.size();
            if (std::max(c.size.width(), c.size.height()) > kMaxSide)
                reader.setScaledSize(c.size.scaled(kMaxSide, kMaxSide, Qt::KeepAspectRatio));
            img = reader.read();
            QImageReader::setAllocationLimit(limit);
            if (!c.size.isValid())
                c.size = img.size();
        }
        if (std::max(img.width(), img.height()) > kMaxSide)
            img = img.scaled(kMaxSide, kMaxSide, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        if (!img.isNull())
            c.image = std::make_shared<QImage>(std::move(img));
        it = cache.insert_or_assign(key, std::move(c)).first;
    }
    return it->second.image ? &it->second : nullptr;
}
} // namespace

const QImage* ImageEntity::loadImage(const QString& path)
{
    const CachedImage* c = cachedImage(path);
    return c ? c->image.get() : nullptr;
}

QSize ImageEntity::fileSize(const QString& path)
{
    const CachedImage* c = cachedImage(path);
    return c ? c->size : QSize();
}

const QImage* ImageEntity::image() const { return loadImage(path); }

QSize ImageEntity::pixelSize() const
{
    const QSize size = fileSize(path);
    return size.isValid() ? size : pixels;
}

void ImageEntity::segments(std::vector<Segment>& out, double) const
{
    const WorldPoint c[4] = {origin, origin + u, origin + u + v, origin + v};
    if ((!showFrame || BlockDefinition::imageFrame() == 0) && found())
        return;
    for (int i = 0; i < 4; ++i)
        out.push_back({c[i], c[(i + 1) % 4]});
    if (!found()) {
        // Arquivo não encontrado: um X no lugar.
        out.push_back({c[0], c[2]});
        out.push_back({c[1], c[3]});
    }
}

Box ImageEntity::bounds(double) const
{
    Box box;
    for (const WorldPoint& p : {origin, origin + u, origin + u + v, origin + v})
        box.add(p);
    return box;
}

void ImageEntity::snapPoints(std::vector<SnapPoint>& out) const
{
    for (const WorldPoint& p : {origin, origin + u, origin + u + v, origin + v})
        out.push_back({SnapType::Endpoint, p});
}

double ImageEntity::distanceTo(const WorldPoint& p, double) const
{
    // Dentro da imagem conta como em cima dela (para clicar e selecionar).
    const WorldPoint d = p - origin;
    const double uu = u.x * u.x + u.y * u.y, vv = v.x * v.x + v.y * v.y;
    if (uu > 0 && vv > 0) {
        const double s = (d.x * u.x + d.y * u.y) / uu, t = (d.x * v.x + d.y * v.y) / vv;
        if (s >= 0 && s <= 1 && t >= 0 && t <= 1)
            return 0.0;
    }
    const WorldPoint c[4] = {origin, origin + u, origin + u + v, origin + v};
    double best = std::numeric_limits<double>::max();
    for (int i = 0; i < 4; ++i)
        best = std::min(best, distanceToSegment(p, c[i], c[(i + 1) % 4]));
    return best;
}

void ImageEntity::grips(std::vector<WorldPoint>& out) const
{
    out.push_back(origin);
    out.push_back(origin + u);
    out.push_back(origin + u + v);
    out.push_back(origin + v);
}

bool ImageEntity::moveGrip(int index, const WorldPoint& to)
{
    // Os cantos mudam o tamanho mantendo a proporção (o canto oposto fica).
    const WorldPoint c[4] = {origin, origin + u, origin + u + v, origin + v};
    if (index < 0 || index > 3)
        return false;
    const WorldPoint fixed = c[(index + 2) % 4];
    const double oldDiag = distance(c[index], fixed), newDiag = distance(to, fixed);
    if (oldDiag <= 0 || newDiag <= 0)
        return false;
    scale(fixed, newDiag / oldDiag);
    return true;
}

void ImageEntity::move(double dx, double dy) { origin = origin + WorldPoint{dx, dy}; }

void ImageEntity::rotate(const WorldPoint& center, double angle)
{
    origin = rotatePoint(origin, center, angle);
    u = rotatePoint(u, {0, 0}, angle);
    v = rotatePoint(v, {0, 0}, angle);
}

void ImageEntity::mirror(const WorldPoint& a, const WorldPoint& b)
{
    // A imagem não fica ao contrário (como o CAD com MIRRTEXT 0 para imagens): espelha a posição.
    const WorldPoint c0 = reflectPoint(origin, a, b), c1 = reflectPoint(origin + u, a, b), c3 = reflectPoint(origin + v, a, b);
    // Depois de espelhar, u aponta para o outro lado: a origem passa a ser o canto c1.
    origin = c1;
    u = c0 - c1;
    v = c3 - c0;
}

void ImageEntity::scale(const WorldPoint& center, double factor)
{
    origin = center + (origin - center) * factor;
    u = u * factor;
    v = v * factor;
}
