#include "MLeader.h"

#include "Dimension.h"

#include <cmath>

namespace {

WorldPoint unitOf(const WorldPoint& v)
{
    const double l = std::hypot(v.x, v.y);
    return l > 1e-15 ? WorldPoint{v.x / l, v.y / l} : WorldPoint{1.0, 0.0};
}
WorldPoint perpOf(const WorldPoint& v) { return {-v.y, v.x}; }
double dotOf(const WorldPoint& a, const WorldPoint& b) { return a.x * b.x + a.y * b.y; }
WorldPoint dirAt(double a) { return {std::cos(a), std::sin(a)}; }

double readableAngle(double a)
{
    a = normalizeAngle(a);
    if (a > kPi / 2 + 1e-9 && a <= 3 * kPi / 2 + 1e-9)
        a -= kPi;
    return normalizeAngle(a);
}

double segmentDistance(const WorldPoint& p, const WorldPoint& a, const WorldPoint& b)
{
    const WorldPoint ab = b - a;
    const double len2 = dotOf(ab, ab);
    double t = len2 > 0 ? dotOf(p - a, ab) / len2 : 0.0;
    t = std::clamp(t, 0.0, 1.0);
    return distance(p, a + ab * t);
}

} // namespace

MLeaderStyle MLeaderStyle::merged(const MLeaderStyle& own, const MLeaderStyle& before, const MLeaderStyle& after)
{
    MLeaderStyle out = own;
#define ML_MERGE(field) \
    if (own.field == before.field) \
        out.field = after.field;
    ML_MERGE(leaderType)
    ML_MERGE(leaderColor)
    ML_MERGE(arrow)
    ML_MERGE(arrowSize)
    ML_MERGE(maxPoints)
    ML_MERGE(firstAngle)
    ML_MERGE(secondAngle)
    ML_MERGE(landing)
    ML_MERGE(doglegLength)
    ML_MERGE(scale)
    ML_MERGE(contentType)
    ML_MERGE(textStyle)
    ML_MERGE(textHeight)
    ML_MERGE(textColor)
    ML_MERGE(textFrame)
    ML_MERGE(attachLeft)
    ML_MERGE(attachRight)
    ML_MERGE(landingGap)
    ML_MERGE(alwaysLeftJustify)
    ML_MERGE(blockName)
    ML_MERGE(blockScale)
    ML_MERGE(blockColor)
#undef ML_MERGE
    out.name = after.name;
    return out;
}

QStringList MLeaderStyle::attachmentLabels()
{
    static const char* const names[] = {
        QT_TRANSLATE_NOOP("MLeaderStyle", "Top of top line"),       QT_TRANSLATE_NOOP("MLeaderStyle", "Middle of top line"),
        QT_TRANSLATE_NOOP("MLeaderStyle", "Middle of multi-line text"), QT_TRANSLATE_NOOP("MLeaderStyle", "Middle of bottom line"),
        QT_TRANSLATE_NOOP("MLeaderStyle", "Bottom of bottom line"), QT_TRANSLATE_NOOP("MLeaderStyle", "Underline bottom line"),
        QT_TRANSLATE_NOOP("MLeaderStyle", "Underline top line"),    QT_TRANSLATE_NOOP("MLeaderStyle", "Bottom of top line"),
        QT_TRANSLATE_NOOP("MLeaderStyle", "Underline all text")};
    QStringList out;
    for (const char* n : names)
        out << QCoreApplication::translate("MLeaderStyle", n);
    return out;
}

QString MLeaderEntity::typeName() const
{
    return QCoreApplication::translate("Entity", "Multileader");
}

MLeaderEntity::Key MLeaderEntity::key() const
{
    return {leaders, contentPoint, direction, angle, text, style, fontFamily, block.get()};
}

const std::vector<EntityPtr>* MLeaderEntity::parts() const
{
    const Key k = key();
    if (!m_parts || !m_key || !(*m_key == k)) {
        build();
        m_key = k;
    }
    return m_parts.get();
}

WorldPoint MLeaderEntity::landingStart() const
{
    if (!style.landing || style.leaderType == 0)
        return contentPoint;
    return contentPoint - dirAt(angle) * (direction * style.doglegLength * effectiveScale());
}

double MLeaderEntity::textWidth() const
{
    const double h = style.textHeight * effectiveScale();
    double w = 0.0;
    for (const QString& line : text.split(QLatin1Char('\n'))) {
        TextEntity t({0, 0}, h, 0.0, line);
        t.fontFamily = fontFamily;
        w = std::max(w, t.width());
    }
    return w;
}

double MLeaderEntity::textBlockHeight() const
{
    const double h = style.textHeight * effectiveScale();
    const auto n = std::max<qsizetype>(1, text.split(QLatin1Char('\n')).size());
    return h + double(n - 1) * h * 5.0 / 3.0;
}

WorldPoint MLeaderEntity::textTopLeft() const
{
    const double S = effectiveScale();
    const double h = style.textHeight * S, g = style.landingGap * S;
    const double T = textBlockHeight(), w = textWidth();
    const int attach = direction > 0 ? style.attachLeft : style.attachRight;
    double top = h / 2.0;
    switch (attach) {
    case 0: top = 0.0; break;
    case 1: top = h / 2.0; break;
    case 2: top = T / 2.0; break;
    case 3: top = T - h / 2.0; break;
    case 4: top = T; break;
    case 5: top = T + g; break;
    case 6: top = h + g; break;
    case 7: top = h; break;
    case 8: top = T + g; break;
    default: break;
    }
    const double left = direction > 0 ? g : -g - w;
    const WorldPoint ux = dirAt(angle), uy = perpOf(ux);
    return contentPoint + ux * left + uy * top;
}

void MLeaderEntity::build() const
{
    auto out = std::make_shared<std::vector<EntityPtr>>();
    const double S = effectiveScale();
    const WorldPoint ux = dirAt(angle), uy = perpOf(ux);
    auto finish = [](std::shared_ptr<Entity> e, const Color& c) {
        e->props.layer = QStringLiteral("0");
        e->props.color = c;
        e->props.linetype = QStringLiteral("ByBlock");
        e->props.lineweight = kLineweightByBlock;
        return e;
    };
    // Linhas de chamada, setas e patamar.
    if (style.leaderType != 0) {
        const WorldPoint ls = landingStart();
        for (const auto& pts : leaders) {
            if (pts.empty())
                continue;
            std::vector<WorldPoint> path = pts;
            if (distance(path.back(), ls) > 1e-12)
                path.push_back(ls);
            if (path.size() < 2)
                continue;
            if (style.leaderType == 2 && path.size() > 2) {
                out->push_back(finish(SplineEntity::throughPoints(path), style.leaderColor));
            } else {
                for (size_t i = 0; i + 1 < path.size(); ++i)
                    if (distance(path[i], path[i + 1]) > 1e-12)
                        out->push_back(finish(std::make_shared<LineEntity>(path[i], path[i + 1]), style.leaderColor));
            }
            annotationArrow(*out, style.arrow, path[0], unitOf(path[1] - path[0]), style.arrowSize * S, style.leaderColor);
        }
        if (!leaders.empty() && distance(ls, contentPoint) > 1e-12)
            out->push_back(finish(std::make_shared<LineEntity>(ls, contentPoint), style.leaderColor));
    }
    // Conteúdo.
    if (style.contentType == 2 && !text.isEmpty()) {
        const double h = style.textHeight * S, g = style.landingGap * S;
        const double sp = h * 5.0 / 3.0;
        const double w = textWidth();
        const WorldPoint tl = textTopLeft();
        const QStringList lines = text.split(QLatin1Char('\n'));
        for (qsizetype i = 0; i < lines.size(); ++i) {
            if (lines[i].isEmpty())
                continue;
            auto t = std::make_shared<TextEntity>(WorldPoint{}, h, angle, lines[i]);
            t->fontFamily = fontFamily;
            t->style = style.textStyle;
            double x = 0.0;
            if (direction < 0 && !style.alwaysLeftJustify)
                x = w - t->width();
            t->position = tl + ux * x - uy * (h + double(i) * sp);
            out->push_back(finish(t, style.textColor));
        }
        const int attach = direction > 0 ? style.attachLeft : style.attachRight;
        if (attach == 5 || attach == 6 || attach == 8)
            out->push_back(finish(std::make_shared<LineEntity>(contentPoint, contentPoint + ux * (direction * (w + g))),
                                  style.leaderColor));
        if (style.textFrame) {
            const double T = textBlockHeight();
            const WorldPoint a = tl - ux * g + uy * g, b = a + ux * (w + 2 * g), c = b - uy * (T + 2 * g), d = a - uy * (T + 2 * g);
            for (const auto& [p, q] : {std::pair{a, b}, std::pair{b, c}, std::pair{c, d}, std::pair{d, a}})
                out->push_back(finish(std::make_shared<LineEntity>(p, q), style.textColor));
        }
    } else if (style.contentType == 1 && block) {
        auto ref = std::make_shared<BlockReference>(block, contentPoint);
        ref->scaleX = ref->scaleY = style.blockScale * S;
        ref->rotation = angle;
        out->push_back(finish(ref, style.blockColor));
    }
    m_parts = out;
}

void MLeaderEntity::segments(std::vector<Segment>& out, double pixelsPerMeter) const
{
    for (const EntityPtr& e : *parts())
        e->segments(out, pixelsPerMeter);
}

void MLeaderEntity::hitSegments(std::vector<Segment>& out, double pixelsPerMeter) const
{
    for (const EntityPtr& e : *parts())
        e->hitSegments(out, pixelsPerMeter);
}

void MLeaderEntity::texts(std::vector<TextPlacement>& out) const
{
    for (const EntityPtr& e : *parts())
        e->texts(out);
}

void MLeaderEntity::snapPoints(std::vector<SnapPoint>& out) const
{
    for (const auto& pts : leaders)
        for (size_t i = 0; i < pts.size(); ++i)
            out.push_back({i == 0 ? SnapType::Endpoint : SnapType::Node, pts[i]});
    out.push_back({SnapType::Endpoint, landingStart()});
    out.push_back({SnapType::Insertion, contentPoint});
}

void MLeaderEntity::grips(std::vector<WorldPoint>& out) const
{
    for (const auto& pts : leaders)
        out.insert(out.end(), pts.begin(), pts.end());
    if (style.landing && style.leaderType != 0)
        out.push_back(landingStart());
    out.push_back(contentPoint);
}

bool MLeaderEntity::moveGrip(int index, const WorldPoint& to)
{
    int i = index;
    for (auto& pts : leaders) {
        if (i < int(pts.size())) {
            pts[size_t(i)] = to;
            return true;
        }
        i -= int(pts.size());
    }
    if (style.landing && style.leaderType != 0) {
        if (i == 0) {
            const double len = dotOf(contentPoint - to, dirAt(angle)) * direction;
            style.doglegLength = std::max(0.0, len / effectiveScale());
            return true;
        }
        --i;
    }
    if (i == 0) {
        moveContent(to);
        return true;
    }
    return false;
}

void MLeaderEntity::moveContent(const WorldPoint& p)
{
    contentPoint = p;
    updateDirection();
}

void MLeaderEntity::updateDirection()
{
    if (leaders.empty() || leaders.front().empty())
        return;
    // Lado pela posição do último vértice da 1ª chamada em relação ao conteúdo.
    const double along = dotOf(contentPoint - leaders.front().back(), dirAt(angle));
    if (std::abs(along) > 1e-12)
        direction = along >= 0 ? 1 : -1;
}

int MLeaderEntity::leaderNear(const WorldPoint& p) const
{
    int best = -1;
    double bestD = 1e300;
    const WorldPoint ls = landingStart();
    for (size_t k = 0; k < leaders.size(); ++k) {
        std::vector<WorldPoint> path = leaders[k];
        path.push_back(ls);
        for (size_t i = 0; i + 1 < path.size(); ++i) {
            const double d = segmentDistance(p, path[i], path[i + 1]);
            if (d < bestD) {
                bestD = d;
                best = int(k);
            }
        }
    }
    return best;
}

void MLeaderEntity::move(double dx, double dy)
{
    const WorldPoint d{dx, dy};
    for (auto& pts : leaders)
        for (WorldPoint& p : pts)
            p = p + d;
    contentPoint = contentPoint + d;
}

void MLeaderEntity::rotate(const WorldPoint& center, double a)
{
    auto rot = [&](const WorldPoint& p) {
        const double c = std::cos(a), s = std::sin(a);
        const WorldPoint v = p - center;
        return center + WorldPoint{v.x * c - v.y * s, v.x * s + v.y * c};
    };
    for (auto& pts : leaders)
        for (WorldPoint& p : pts)
            p = rot(p);
    contentPoint = rot(contentPoint);
    angle = normalizeAngle(angle + a);
}

void MLeaderEntity::mirror(const WorldPoint& a, const WorldPoint& b)
{
    const WorldPoint u = unitOf(b - a);
    auto mir = [&](const WorldPoint& p) {
        const WorldPoint v = p - a;
        const WorldPoint along = u * dotOf(v, u);
        return a + along * 2.0 - v;
    };
    for (auto& pts : leaders)
        for (WorldPoint& p : pts)
            p = mir(p);
    contentPoint = mir(contentPoint);
    const double line = std::atan2(u.y, u.x);
    angle = readableAngle(2.0 * line - angle);
    updateDirection();
}

void MLeaderEntity::scale(const WorldPoint& center, double factor)
{
    for (auto& pts : leaders)
        for (WorldPoint& p : pts)
            p = center + (p - center) * factor;
    contentPoint = center + (contentPoint - center) * factor;
    style.scale = effectiveScale() * factor;
}

std::vector<EntityPtr> MLeaderEntity::exploded() const
{
    std::vector<EntityPtr> out;
    for (const EntityPtr& e : *parts()) {
        std::shared_ptr<Entity> c = e->clone();
        c->props.layer = props.layer;
        if (c->props.color.isByBlock())
            c->props.color = props.color;
        if (c->props.linetype.compare(QLatin1String("ByBlock"), Qt::CaseInsensitive) == 0)
            c->props.linetype = props.linetype;
        if (c->props.lineweight == kLineweightByBlock)
            c->props.lineweight = props.lineweight;
        c->space = space;
        c->elevation = elevation;
        out.push_back(c);
    }
    return out;
}
