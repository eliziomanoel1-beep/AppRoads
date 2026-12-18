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

double PolylineEntity::length() const
{
    std::vector<Segment> segs;
    segments(segs, 1.0);
    double total = 0.0;
    for (const Segment& sg : segs)
        total += distance(sg.a, sg.b);
    return total;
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
    return std::abs(twice) / 2.0;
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

double TextEntity::capHeight()
{
    static const double value = QFontMetricsF(font()).capHeight();
    return value;
}

double TextEntity::metersPerFontPixel() const
{
    return height / capHeight();
}

TextPlacement TextEntity::placement(const WorldPoint& pos, double height, double angle, const QString& text)
{
    const double m = height / capHeight();
    TextPlacement t;
    t.origin = pos;
    t.xAxis = {std::cos(angle) * m, std::sin(angle) * m};
    t.yAxis = {-std::sin(angle) * m, std::cos(angle) * m};
    t.text = text;
    return t;
}

void TextEntity::texts(std::vector<TextPlacement>& out) const
{
    out.push_back(placement(position, height, angle, text));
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

void BlockReference::segments(std::vector<Segment>& out, double pixelsPerMeter) const
{
    if (!block)
        return;
    const Affine t = transform();
    const double ppm = pixelsPerMeter * std::max(t.maxScale(), 1e-12);
    std::vector<Segment> tmp;
    for (const EntityPtr& e : block->entities) {
        if (e->type() == EntityType::AttributeDefinition)
            continue;
        tmp.clear();
        e->segments(tmp, ppm);
        transformSegments(out, tmp, t);
    }
}

void BlockReference::hitSegments(std::vector<Segment>& out, double pixelsPerMeter) const
{
    if (!block)
        return;
    const Affine t = transform();
    const double ppm = pixelsPerMeter * std::max(t.maxScale(), 1e-12);
    std::vector<Segment> tmp;
    for (const EntityPtr& e : block->entities) {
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
        transformSegments(out, tmp, t);
    }
}

void BlockReference::snapPoints(std::vector<SnapPoint>& out) const
{
    out.push_back({SnapType::Insertion, position});
    if (!block)
        return;
    const Affine t = transform();
    std::vector<SnapPoint> tmp;
    for (const EntityPtr& e : block->entities) {
        if (e->type() == EntityType::AttributeDefinition)
            continue;
        tmp.clear();
        e->snapPoints(tmp);
        for (const SnapPoint& s : tmp)
            out.push_back({s.type, t.apply(s.point)});
    }
}

void BlockReference::texts(std::vector<TextPlacement>& out) const
{
    if (!block)
        return;
    const Affine t = transform();
    std::vector<TextPlacement> tmp;
    for (const EntityPtr& e : block->entities) {
        tmp.clear();
        if (e->type() == EntityType::AttributeDefinition) {
            const auto& def = static_cast<const AttributeDefinition&>(*e);
            if (!def.invisible)
                tmp.push_back(TextEntity::placement(def.position, def.height, def.angle, attributeValue(def)));
        } else {
            e->texts(tmp);
        }
        for (TextPlacement& p : tmp) {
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
    for (const EntityPtr& e : block->entities) {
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
    case EntityType::Arc: {
        // Vira uma polilinha (elipse aproximada).
        std::vector<Segment> segs;
        e.segments(segs, 200.0 / std::max(1e-9, e.bounds(1.0).maxX - e.bounds(1.0).minX));
        std::vector<WorldPoint> pts;
        for (const Segment& s : segs) {
            if (pts.empty())
                pts.push_back(t.apply(s.a));
            pts.push_back(t.apply(s.b));
        }
        const bool closed = e.type() == EntityType::Circle;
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
