// Variantes de CIRCLE e ARC como no AutoCAD:
// Círculo: Centro-Raio, Centro-Diâmetro, 2P, 3P, TTR (tangente, tangente, raio), TTT.
// Arco: 3P, Início-Centro-Fim, Início-Centro-Ângulo, Início-Fim-Raio/Ângulo/Centro,
//       Centro-Início-Fim e Continuar (tangente ao fim da última linha/arco).
#include "Document.h"
#include "Geometry.h"
#include "ToolManager.h"

#include <QLocale>

#include <cmath>
#include <limits>

namespace {

bool parseNumber(const QString& text, double& value)
{
    bool ok = false;
    value = QLocale::c().toDouble(text.trimmed(), &ok);
    return ok;
}
QString formatNumber(double v, int decimals) { return QLocale().toString(v, 'f', decimals); }
double toDegrees(double rad) { return rad * 180.0 / kPi; }
double toRadians(double deg) { return deg * kPi / 180.0; }

// Curva de apoio para tangência: reta infinita (p, u) ou círculo (c, r).
struct Curve {
    bool line = true;
    WorldPoint p, u; // reta: ponto e direção unitária
    WorldPoint c;    // círculo
    double r = 0.0;
};

double cross(const WorldPoint& a, const WorldPoint& b) { return a.x * b.y - a.y * b.x; }
double dot(const WorldPoint& a, const WorldPoint& b) { return a.x * b.x + a.y * b.y; }
WorldPoint unit(const WorldPoint& v)
{
    const double l = std::hypot(v.x, v.y);
    return l > 0 ? WorldPoint{v.x / l, v.y / l} : WorldPoint{1, 0};
}

// A curva do objeto perto do ponto clicado (polilinha: o trecho mais perto).
std::optional<Curve> curveOf(const EntityPtr& e, const WorldPoint& pick)
{
    if (!e)
        return std::nullopt;
    Curve k;
    switch (e->type()) {
    case EntityType::Line: {
        const auto* l = static_cast<const LineEntity*>(e.get());
        if (distance(l->start, l->end) <= 0)
            return std::nullopt;
        k.p = l->start;
        k.u = unit(l->end - l->start);
        return k;
    }
    case EntityType::Polyline: {
        const auto* pl = static_cast<const PolylineEntity*>(e.get());
        const size_t n = pl->points.size();
        double best = std::numeric_limits<double>::max();
        for (size_t i = 0; i + 1 < n + (pl->closed ? 1 : 0); ++i) {
            const WorldPoint& a = pl->points[i];
            const WorldPoint& b = pl->points[(i + 1) % n];
            const double d = distanceToSegment(pick, a, b);
            if (d < best && distance(a, b) > 0) {
                best = d;
                k.p = a;
                k.u = unit(b - a);
            }
        }
        if (best == std::numeric_limits<double>::max())
            return std::nullopt;
        return k;
    }
    case EntityType::Circle: {
        const auto* c = static_cast<const CircleEntity*>(e.get());
        k.line = false;
        k.c = c->center;
        k.r = c->radius;
        return k;
    }
    case EntityType::Arc: {
        const auto* a = static_cast<const ArcEntity*>(e.get());
        k.line = false;
        k.c = a->center;
        k.r = a->radius;
        return k;
    }
    default:
        return std::nullopt;
    }
}

// Distância do ponto à curva (sem sinal).
double distToCurve(const Curve& k, const WorldPoint& q)
{
    if (k.line)
        return std::abs(cross(k.u, q - k.p));
    return std::abs(distance(q, k.c) - k.r);
}

// Ponto de tangência de um círculo de centro q na curva.
WorldPoint touchPoint(const Curve& k, const WorldPoint& q)
{
    if (k.line)
        return k.p + k.u * dot(q - k.p, k.u);
    return k.c + unit(q - k.c) * k.r;
}

// Curvas paralelas à distância r (lugar dos centros tangentes).
std::vector<Curve> offsets(const Curve& k, double r)
{
    std::vector<Curve> out;
    if (k.line) {
        const WorldPoint n{-k.u.y, k.u.x};
        Curve a = k, b = k;
        a.p = k.p + n * r;
        b.p = k.p - n * r;
        out = {a, b};
    } else {
        Curve a = k;
        a.r = k.r + r;
        out.push_back(a);
        if (std::abs(k.r - r) > 1e-12) {
            Curve b = k;
            b.r = std::abs(k.r - r);
            out.push_back(b);
        }
    }
    return out;
}

void intersect(const Curve& a, const Curve& b, std::vector<WorldPoint>& out)
{
    if (a.line && b.line) {
        const double d = cross(a.u, b.u);
        if (std::abs(d) < 1e-12)
            return;
        const double t = cross(b.p - a.p, b.u) / d;
        out.push_back(a.p + a.u * t);
    } else if (a.line != b.line) {
        const Curve& l = a.line ? a : b;
        const Curve& c = a.line ? b : a;
        const WorldPoint foot = l.p + l.u * dot(c.c - l.p, l.u);
        const double h = distance(foot, c.c);
        if (h > c.r + 1e-9)
            return;
        const double s = std::sqrt(std::max(0.0, c.r * c.r - h * h));
        out.push_back(foot + l.u * s);
        if (s > 1e-12)
            out.push_back(foot - l.u * s);
    } else {
        const double d = distance(a.c, b.c);
        if (d < 1e-12 || d > a.r + b.r + 1e-9 || d < std::abs(a.r - b.r) - 1e-9)
            return;
        const double x = (d * d + a.r * a.r - b.r * b.r) / (2 * d);
        const double y = std::sqrt(std::max(0.0, a.r * a.r - x * x));
        const WorldPoint u = unit(b.c - a.c);
        const WorldPoint n{-u.y, u.x};
        out.push_back(a.c + u * x + n * y);
        if (y > 1e-12)
            out.push_back(a.c + u * x - n * y);
    }
}

// Círculo tangente a duas curvas com raio dado: o mais perto dos pontos clicados.
std::optional<WorldPoint> tangentTangentRadius(const Curve& k1, const WorldPoint& p1, const Curve& k2,
                                               const WorldPoint& p2, double r)
{
    std::vector<WorldPoint> centers;
    for (const Curve& a : offsets(k1, r))
        for (const Curve& b : offsets(k2, r))
            intersect(a, b, centers);
    std::optional<WorldPoint> best;
    double bestScore = std::numeric_limits<double>::max();
    for (const WorldPoint& c : centers) {
        const double score = distance(touchPoint(k1, c), p1) + distance(touchPoint(k2, c), p2);
        if (score < bestScore) {
            bestScore = score;
            best = c;
        }
    }
    return best;
}

// Círculo tangente a três curvas (Nelder-Mead a partir do círculo pelos 3 cliques).
bool tangentTangentTangent(const Curve k[3], const WorldPoint picks[3], WorldPoint& center, double& radius)
{
    WorldPoint c0;
    double r0 = 0;
    if (!circleFrom3Points(picks[0], picks[1], picks[2], c0, r0)) {
        c0 = (picks[0] + picks[1] + picks[2]) * (1.0 / 3.0);
        r0 = distance(c0, picks[0]);
    }
    auto f = [&](const double* v) {
        if (v[2] <= 0)
            return 1e30;
        double s = 0;
        for (int i = 0; i < 3; ++i) {
            const double e = distToCurve(k[i], {v[0], v[1]}) - v[2];
            s += e * e;
        }
        return s;
    };
    double simplex[4][3] = {{c0.x, c0.y, r0}, {c0.x + r0 * 0.1, c0.y, r0}, {c0.x, c0.y + r0 * 0.1, r0}, {c0.x, c0.y, r0 * 1.1}};
    double val[4];
    for (int i = 0; i < 4; ++i)
        val[i] = f(simplex[i]);
    for (int it = 0; it < 4000; ++it) {
        // ordena
        for (int i = 0; i < 4; ++i)
            for (int j = i + 1; j < 4; ++j)
                if (val[j] < val[i]) {
                    std::swap(val[i], val[j]);
                    for (int d = 0; d < 3; ++d)
                        std::swap(simplex[i][d], simplex[j][d]);
                }
        double cen[3] = {0, 0, 0};
        for (int i = 0; i < 3; ++i)
            for (int d = 0; d < 3; ++d)
                cen[d] += simplex[i][d] / 3.0;
        double xr[3], xe[3], xc[3];
        for (int d = 0; d < 3; ++d)
            xr[d] = cen[d] + (cen[d] - simplex[3][d]);
        const double fr = f(xr);
        if (fr < val[0]) {
            for (int d = 0; d < 3; ++d)
                xe[d] = cen[d] + 2 * (cen[d] - simplex[3][d]);
            const double fe = f(xe);
            for (int d = 0; d < 3; ++d)
                simplex[3][d] = fe < fr ? xe[d] : xr[d];
            val[3] = std::min(fe, fr);
        } else if (fr < val[2]) {
            for (int d = 0; d < 3; ++d)
                simplex[3][d] = xr[d];
            val[3] = fr;
        } else {
            for (int d = 0; d < 3; ++d)
                xc[d] = cen[d] + 0.5 * (simplex[3][d] - cen[d]);
            const double fc = f(xc);
            if (fc < val[3]) {
                for (int d = 0; d < 3; ++d)
                    simplex[3][d] = xc[d];
                val[3] = fc;
            } else {
                for (int i = 1; i < 4; ++i) {
                    for (int d = 0; d < 3; ++d)
                        simplex[i][d] = simplex[0][d] + 0.5 * (simplex[i][d] - simplex[0][d]);
                    val[i] = f(simplex[i]);
                }
            }
        }
    }
    int b = 0;
    for (int i = 1; i < 4; ++i)
        if (val[i] < val[b])
            b = i;
    center = {simplex[b][0], simplex[b][1]};
    radius = simplex[b][2];
    return radius > 0 && val[b] < 1e-8 * std::max(1.0, radius * radius);
}

// Arco anti-horário de a até b com centro c.
std::shared_ptr<ArcEntity> arcCenterStartEnd(const WorldPoint& c, const WorldPoint& s, const WorldPoint& e)
{
    const double r = distance(c, s);
    if (r <= 0)
        return nullptr;
    const double a1 = std::atan2(s.y - c.y, s.x - c.x);
    const double a2 = std::atan2(e.y - c.y, e.x - c.x);
    double sw = normalizeAngle(a2 - a1);
    if (sw <= 1e-12)
        sw = 2 * kPi;
    return std::make_shared<ArcEntity>(c, r, a1, sw);
}

// Arco de s a e com ângulo incluído (positivo = anti-horário).
std::shared_ptr<ArcEntity> arcStartEndAngle(const WorldPoint& s, const WorldPoint& e, double included)
{
    if (std::abs(included) < 1e-9 || std::abs(included) >= 2 * kPi || distance(s, e) <= 0)
        return nullptr;
    const double half = distance(s, e) / 2;
    const double r = half / std::sin(std::abs(included) / 2);
    const double h = std::sqrt(std::max(0.0, r * r - half * half)) * (std::abs(included) > kPi ? -1 : 1);
    const WorldPoint u = unit(e - s);
    const WorldPoint n{-u.y, u.x};
    const WorldPoint m = midpoint(s, e);
    if (included > 0)
        return arcCenterStartEnd(m + n * h, s, e);
    return arcCenterStartEnd(m - n * h, e, s);
}

// Arco que sai de s na direção d e chega em e.
std::shared_ptr<ArcEntity> arcTangent(const WorldPoint& s, const WorldPoint& d, const WorldPoint& e)
{
    const WorldPoint u = unit(d);
    const double h = cross(u, e - s);
    if (std::abs(h) < 1e-12)
        return nullptr;
    const double r = dot(e - s, e - s) / (2 * h); // com sinal
    const WorldPoint c = s + WorldPoint{-u.y, u.x} * r;
    return h > 0 ? arcCenterStartEnd(c, s, e) : arcCenterStartEnd(c, e, s);
}

bool isOption(const QString& upper, std::initializer_list<const char*> names)
{
    for (const char* n : names)
        if (upper == QLatin1String(n))
            return true;
    return false;
}

} // namespace

bool ToolManager::drawWantsObjectPick() const
{
    if (m_tool == Tool::XLine && m_xlMode == 5 && m_step == 1)
        return true;
    if ((m_tool == Tool::Divide || m_tool == Tool::Measure) && m_step == 0)
        return true;
    if (m_tool == Tool::Revcloud && (m_revMode == 2 || m_revMode == 4) && m_step == 0 && m_revSub == 0)
        return true;
    if (m_tool == Tool::Wipeout && m_wipeMode == 1)
        return true;
    return m_tool == Tool::Circle && (m_circleMode == CircleMode::TTR || m_circleMode == CircleMode::TTT)
           && m_step < (m_circleMode == CircleMode::TTR ? 2 : 3);
}

bool ToolManager::drawIsValueStep() const
{
    if (m_tool == Tool::XLine && ((m_xlMode == 3 && m_step == 0) || (m_xlMode == 5 && m_step == 0)))
        return true;
    if ((m_tool == Tool::Divide || m_tool == Tool::Measure) && m_step == 1)
        return true;
    if (m_tool == Tool::Donut && m_step < 2)
        return true;
    if (m_tool == Tool::Revcloud && (m_step == 10 || m_revSub == 20 || m_revSub == 30))
        return true;
    if (m_tool == Tool::Wipeout && m_wipeMode == 2)
        return true;
    return m_tool == Tool::Circle && m_circleMode == CircleMode::TTR && m_step == 2;
}

void ToolManager::drawBegin()
{
    m_circleMode = CircleMode::CenterRadius;
    m_arcMode = ArcMode::ThreePoints;
    m_tanIds.clear();
    m_tanPicks.clear();
    m_arcDir = {};
    m_arcPlan.clear();
    m_ellipseMode = 0;
    m_ellipseRotation = false;
    m_ellipseIncluded = false;
    m_xlMode = 0;
    m_xlSource = 0;
    m_divideId = 0;
    m_revMode = s_revType;
    m_revSub = 0;
    m_revTarget = 0;
    m_revPending.reset();
    if (m_tool == Tool::Revcloud)
        emit message(tr("Minimum arc length: %1   Maximum arc length: %1   Style: %2   Type: %3")
                         .arg(m_revArc > 0 ? formatNumber(m_revArc, 4) : tr("automatic"),
                              s_revCalligraphy ? QStringLiteral("Calligraphy") : QStringLiteral("Normal"),
                              s_revType == 1 ? QStringLiteral("Polygonal") : s_revType == 3 ? QStringLiteral("Freehand")
                                                                                            : QStringLiteral("Rectangular")));
    m_splineCV = false;
    m_wipeMode = 0;
}

// Menu Arco: aplica a opção planejada no passo certo.
void ToolManager::applyArcPlan()
{
    if (m_arcPlan.isEmpty() || m_tool != Tool::Arc)
        return;
    const QString plan = m_arcPlan;
    if (m_arcMode == ArcMode::ThreePoints && m_step == 1) {
        m_arcMode = plan.startsWith(QLatin1Char('E')) ? ArcMode::StartEnd : ArcMode::StartCenter;
        return;
    }
    if ((m_arcMode == ArcMode::StartCenter || m_arcMode == ArcMode::CenterStart) && m_step == 2) {
        const bool angle = plan.endsWith(QLatin1Char('A')), length = plan.endsWith(QLatin1Char('L'));
        if (angle || length) {
            if (m_arcMode == ArcMode::CenterStart)
                std::swap(m_points[0], m_points[1]); // sempre [início, centro]
            m_arcMode = angle ? ArcMode::StartCenterAngle : ArcMode::StartCenterLength;
        }
        m_arcPlan.clear();
        return;
    }
    if (m_arcMode == ArcMode::StartEnd && m_step == 2) {
        m_arcMode = plan == QLatin1String("EA") ? ArcMode::StartEndAngle
                    : plan == QLatin1String("ED") ? ArcMode::StartEndDirection
                                                  : ArcMode::StartEndRadius;
        m_arcPlan.clear();
    }
}

bool ToolManager::drawPrompt(QString& text) const
{
    if (m_tool == Tool::Ellipse)
        return ellipsePrompt(text);
    if (m_tool == Tool::XLine || m_tool == Tool::Ray)
        return xlinePrompt(text);
    if (m_tool >= Tool::Donut)
        return draw2Prompt(text);
    const QString r = formatNumber(m_lastCircleRadius, 4);
    if (m_tool == Tool::Circle) {
        switch (m_circleMode) {
        case CircleMode::CenterRadius:
            text = m_step == 0 ? tr("Specify center point for circle or [3P/2P/Ttr (tan tan radius)]:")
                               : tr("Specify radius of circle or [Diameter] <%1>:").arg(r);
            return true;
        case CircleMode::CenterDiameter:
            text = m_step == 0 ? tr("Specify center point for circle:")
                               : tr("Specify diameter of circle <%1>:").arg(formatNumber(m_lastCircleRadius * 2, 4));
            return true;
        case CircleMode::TwoPoints:
            text = m_step == 0 ? tr("Specify first end point of circle's diameter:")
                               : tr("Specify second end point of circle's diameter:");
            return true;
        case CircleMode::ThreePoints:
            text = m_step == 0 ? tr("Specify first point on circle:")
                   : m_step == 1 ? tr("Specify second point on circle:")
                                 : tr("Specify third point on circle:");
            return true;
        case CircleMode::TTR:
            text = m_step == 0 ? tr("Specify point on object for first tangent of circle:")
                   : m_step == 1 ? tr("Specify point on object for second tangent of circle:")
                                 : tr("Specify radius of circle <%1>:").arg(r);
            return true;
        case CircleMode::TTT:
            text = m_step == 0 ? tr("Specify first tangent object:")
                   : m_step == 1 ? tr("Specify second tangent object:")
                                 : tr("Specify third tangent object:");
            return true;
        }
    }
    if (m_tool == Tool::Arc) {
        switch (m_arcMode) {
        case ArcMode::ThreePoints:
            text = m_step == 0 ? tr("Specify start point of arc or [Center] (Enter = continue):")
                   : m_step == 1 ? tr("Specify second point of arc or [Center/End]:")
                                 : tr("Specify end point of arc:");
            return true;
        case ArcMode::StartCenter:
            text = m_step == 1 ? tr("Specify center point of arc:")
                               : tr("Specify end point of arc or [Angle/chord Length]:");
            return true;
        case ArcMode::StartCenterAngle:
            text = tr("Specify included angle (degrees, + counterclockwise):");
            return true;
        case ArcMode::StartCenterLength:
            text = tr("Specify length of chord:");
            return true;
        case ArcMode::CenterStart:
            text = m_step == 0 ? tr("Specify center point of arc:")
                   : m_step == 1 ? tr("Specify start point of arc:")
                                 : tr("Specify end point of arc or [Angle/chord Length]:");
            return true;
        case ArcMode::StartEnd:
            text = m_step == 1 ? tr("Specify end point of arc:")
                               : tr("Specify center point of arc or [Angle/Direction/Radius]:");
            return true;
        case ArcMode::StartEndRadius:
            text = tr("Specify radius of arc:");
            return true;
        case ArcMode::StartEndAngle:
            text = tr("Specify included angle (degrees, + counterclockwise):");
            return true;
        case ArcMode::StartEndDirection:
            text = tr("Specify tangent direction for the start point of arc:");
            return true;
        case ArcMode::Continue:
            text = tr("Specify end point of arc (tangent to the last line or arc):");
            return true;
        }
    }
    return false;
}

void ToolManager::addDrawn(const EntityPtr& e, const QString& description)
{
    if (auto* c = dynamic_cast<const CircleEntity*>(e.get()))
        m_lastCircleRadius = c->radius;
    if (auto* a = dynamic_cast<const ArcEntity*>(e.get()))
        m_lastCircleRadius = a->radius;
    m_doc->addNewEntities({e}, description);
    finish();
}

bool ToolManager::drawPointPicked(const WorldPoint& p)
{
    if (m_tool == Tool::Ellipse)
        return ellipsePoint(p);
    if (m_tool == Tool::XLine || m_tool == Tool::Ray)
        return xlinePoint(p);
    if (m_tool >= Tool::Donut)
        return draw2Point(p);
    if (m_tool == Tool::Circle) {
        switch (m_circleMode) {
        case CircleMode::CenterRadius:
        case CircleMode::CenterDiameter:
            if (m_step == 0) {
                m_points = {p};
                m_step = 1;
                prompt();
            } else if (distance(m_points.front(), p) > 0) {
                const double d = distance(m_points.front(), p);
                addDrawn(std::make_shared<CircleEntity>(m_points.front(), m_circleMode == CircleMode::CenterDiameter ? d / 2 : d),
                         tr("Circle"));
            }
            return true;
        case CircleMode::TwoPoints:
            m_points.push_back(p);
            if (m_points.size() == 2) {
                if (distance(m_points[0], m_points[1]) <= 0) {
                    m_points.pop_back();
                    return true;
                }
                addDrawn(std::make_shared<CircleEntity>(midpoint(m_points[0], m_points[1]), distance(m_points[0], m_points[1]) / 2),
                         tr("Circle"));
                return true;
            }
            m_step = 1;
            prompt();
            return true;
        case CircleMode::ThreePoints:
            m_points.push_back(p);
            if (m_points.size() == 3) {
                WorldPoint c;
                double r = 0;
                if (!circleFrom3Points(m_points[0], m_points[1], m_points[2], c, r)) {
                    emit message(tr("The three points are aligned. Choose another point."));
                    m_points.pop_back();
                    return true;
                }
                addDrawn(std::make_shared<CircleEntity>(c, r), tr("Circle"));
                return true;
            }
            m_step = int(m_points.size());
            prompt();
            return true;
        case CircleMode::TTR:
        case CircleMode::TTT: {
            const quint64 id = pickAt(p);
            if (!id || !curveOf(m_doc->entity(id), p)) {
                emit message(tr("Pick a line, polyline, circle or arc."));
                return true;
            }
            m_tanIds.push_back(id);
            m_tanPicks.push_back(p);
            m_step = int(m_tanIds.size());
            if (m_circleMode == CircleMode::TTT && m_step == 3) {
                Curve k[3];
                WorldPoint picks[3];
                for (int i = 0; i < 3; ++i) {
                    k[i] = *curveOf(m_doc->entity(m_tanIds[size_t(i)]), m_tanPicks[size_t(i)]);
                    picks[i] = m_tanPicks[size_t(i)];
                }
                WorldPoint c;
                double r = 0;
                if (!tangentTangentTangent(k, picks, c, r)) {
                    emit message(tr("Circle does not exist."));
                    finish();
                    return true;
                }
                addDrawn(std::make_shared<CircleEntity>(c, r), tr("Circle"));
                return true;
            }
            prompt();
            return true;
        }
        }
    }
    if (m_tool != Tool::Arc)
        return false;
    switch (m_arcMode) {
    case ArcMode::ThreePoints:
        m_points.push_back(p);
        if (m_points.size() == 3) {
            auto arc = ArcEntity::fromThreePoints(m_points[0], m_points[1], m_points[2]);
            if (!arc) {
                emit message(tr("The three points are aligned. Choose another end point."));
                m_points.pop_back();
                return true;
            }
            addDrawn(arc, tr("Arc"));
            return true;
        }
        m_step = int(m_points.size());
        applyArcPlan();
        prompt();
        return true;
    case ArcMode::StartCenter:
    case ArcMode::CenterStart:
        m_points.push_back(p);
        if (m_points.size() == 3) {
            const WorldPoint s = m_arcMode == ArcMode::StartCenter ? m_points[0] : m_points[1];
            const WorldPoint c = m_arcMode == ArcMode::StartCenter ? m_points[1] : m_points[0];
            if (auto arc = arcCenterStartEnd(c, s, p))
                addDrawn(arc, tr("Arc"));
            else
                m_points.pop_back();
            return true;
        }
        m_step = int(m_points.size());
        applyArcPlan();
        prompt();
        return true;
    case ArcMode::StartEnd:
        m_points.push_back(p);
        if (m_points.size() == 3) {
            if (distance(p, m_points[0]) > 0) {
                // O centro dá o raio; o fim fica na direção do ponto final (como no AutoCAD).
                const double r = distance(p, m_points[0]);
                const double a1 = std::atan2(m_points[0].y - p.y, m_points[0].x - p.x);
                const double a2 = std::atan2(m_points[1].y - p.y, m_points[1].x - p.x);
                double sw = normalizeAngle(a2 - a1);
                if (sw <= 1e-12)
                    sw = 2 * kPi;
                addDrawn(std::make_shared<ArcEntity>(p, r, a1, sw), tr("Arc"));
            } else {
                m_points.pop_back();
            }
            return true;
        }
        m_step = int(m_points.size());
        applyArcPlan();
        prompt();
        return true;
    case ArcMode::StartEndDirection:
        if (auto arc = arcTangent(m_points[0], p - m_points[0], m_points[1]))
            addDrawn(arc, tr("Arc"));
        return true;
    case ArcMode::StartEndRadius:
        if (const double r = distance(m_points[1], p); r > 0) {
            const double half = distance(m_points[0], m_points[1]) / 2;
            if (r < half) {
                emit message(tr("The radius is too small for these points."));
                return true;
            }
            addDrawn(arcStartEndAngle(m_points[0], m_points[1], 2 * std::asin(half / r)), tr("Arc"));
        }
        return true;
    case ArcMode::StartEndAngle:
    case ArcMode::StartCenterAngle: {
        const WorldPoint ref = m_points.back();
        const double ang = normalizeAngle(std::atan2(p.y - ref.y, p.x - ref.x));
        return drawInput(QString::number(toDegrees(ang), 'g', 12), QString());
    }
    case ArcMode::StartCenterLength:
        return drawInput(QString::number(distance(m_points[1], p), 'g', 12), QString());
    case ArcMode::Continue:
        if (auto arc = arcTangent(m_points[0], m_arcDir, p))
            addDrawn(arc, tr("Arc"));
        return true;
    }
    return false;
}

bool ToolManager::drawInput(const QString& text, const QString& upper)
{
    double value = 0;
    const bool number = parseNumber(text, value);
    if (m_tool == Tool::Ellipse)
        return ellipseInput(upper, value, number);
    if (m_tool == Tool::XLine || m_tool == Tool::Ray)
        return xlineInput(upper, value, number);
    if (m_tool >= Tool::Donut)
        return draw2Input(upper, value, number);
    if (m_tool == Tool::Circle) {
        if (m_step == 0 && m_circleMode == CircleMode::CenterRadius) {
            CircleMode mode = m_circleMode;
            if (upper == QLatin1String("3P"))
                mode = CircleMode::ThreePoints;
            else if (upper == QLatin1String("2P"))
                mode = CircleMode::TwoPoints;
            else if (isOption(upper, {"T", "TTR"}))
                mode = CircleMode::TTR;
            else if (upper == QLatin1String("TTT"))
                mode = CircleMode::TTT;
            else if (isOption(upper, {"D", "CD", "DIAMETER", "DIAMETRO"}))
                mode = CircleMode::CenterDiameter; // atalho do menu: Centro, Diâmetro
            if (mode != m_circleMode) {
                m_circleMode = mode;
                prompt();
                return true;
            }
        }
        if (m_step == 1 && m_circleMode == CircleMode::CenterRadius && isOption(upper, {"D", "DIAMETER", "DIAMETRO", "DIÂMETRO"})) {
            m_circleMode = CircleMode::CenterDiameter;
            prompt();
            return true;
        }
        if (m_step == 1 && (m_circleMode == CircleMode::CenterRadius || m_circleMode == CircleMode::CenterDiameter) && number) {
            const double r = m_circleMode == CircleMode::CenterDiameter ? value / 2 : value;
            if (r <= 0) {
                emit message(tr("The radius must be greater than zero."));
                return true;
            }
            addDrawn(std::make_shared<CircleEntity>(m_points.front(), r), tr("Circle"));
            return true;
        }
        if (m_circleMode == CircleMode::TTR && m_step == 2 && number) {
            if (value <= 0) {
                emit message(tr("The radius must be greater than zero."));
                return true;
            }
            const auto k1 = curveOf(m_doc->entity(m_tanIds[0]), m_tanPicks[0]);
            const auto k2 = curveOf(m_doc->entity(m_tanIds[1]), m_tanPicks[1]);
            const auto c = k1 && k2 ? tangentTangentRadius(*k1, m_tanPicks[0], *k2, m_tanPicks[1], value) : std::nullopt;
            if (!c) {
                emit message(tr("Circle does not exist."));
                finish();
                return true;
            }
            addDrawn(std::make_shared<CircleEntity>(*c, value), tr("Circle"));
            return true;
        }
        return false;
    }
    if (m_tool != Tool::Arc)
        return false;
    switch (m_arcMode) {
    case ArcMode::ThreePoints:
        if (m_step == 0 && isOption(upper, {"C", "CE", "CENTER", "CENTRO"})) {
            m_arcMode = ArcMode::CenterStart;
            prompt();
            return true;
        }
        if (m_step == 0 && isOption(upper, {"CONTINUE", "CONTINUAR"}))
            return drawEnter();
        if (m_step == 1 && isOption(upper, {"C", "CE", "CENTER", "CENTRO"})) {
            m_arcMode = ArcMode::StartCenter;
            prompt();
            return true;
        }
        if (m_step == 1 && isOption(upper, {"E", "EN", "END", "FIM"})) {
            m_arcMode = ArcMode::StartEnd;
            prompt();
            return true;
        }
        return false;
    case ArcMode::StartCenter:
    case ArcMode::CenterStart:
        if (m_step == 2 && isOption(upper, {"A", "ANGLE", "ANGULO", "ÂNGULO"})) {
            if (m_arcMode == ArcMode::CenterStart)
                std::swap(m_points[0], m_points[1]); // guarda sempre [início, centro]
            m_arcMode = ArcMode::StartCenterAngle;
            prompt();
            return true;
        }
        if (m_step == 2 && isOption(upper, {"L", "LENGTH", "CORDA", "COMPRIMENTO"})) {
            if (m_arcMode == ArcMode::CenterStart)
                std::swap(m_points[0], m_points[1]);
            m_arcMode = ArcMode::StartCenterLength;
            prompt();
            return true;
        }
        return false;
    case ArcMode::StartEnd:
        if (m_step == 2 && isOption(upper, {"R", "RADIUS", "RAIO"})) {
            m_arcMode = ArcMode::StartEndRadius;
            prompt();
            return true;
        }
        if (m_step == 2 && isOption(upper, {"A", "ANGLE", "ANGULO", "ÂNGULO"})) {
            m_arcMode = ArcMode::StartEndAngle;
            prompt();
            return true;
        }
        if (m_step == 2 && isOption(upper, {"D", "DIRECTION", "DIRECAO", "DIREÇÃO"})) {
            m_arcMode = ArcMode::StartEndDirection;
            prompt();
            return true;
        }
        return false;
    case ArcMode::StartEndRadius:
        if (number) {
            const double half = distance(m_points[0], m_points[1]) / 2;
            if (std::abs(value) < half) {
                emit message(tr("The radius is too small for these points."));
                return true;
            }
            // Raio negativo: o arco maior (como no AutoCAD).
            const double inc = 2 * std::asin(half / std::abs(value));
            addDrawn(arcStartEndAngle(m_points[0], m_points[1], value > 0 ? inc : 2 * kPi - inc), tr("Arc"));
            return true;
        }
        return false;
    case ArcMode::StartEndAngle:
        if (number) {
            if (auto arc = arcStartEndAngle(m_points[0], m_points[1], toRadians(value)))
                addDrawn(arc, tr("Arc"));
            else
                emit message(tr("Invalid angle."));
            return true;
        }
        return false;
    case ArcMode::StartCenterAngle:
        if (number) {
            const WorldPoint s = m_points[0], c = m_points[1];
            const double r = distance(c, s);
            const double a1 = std::atan2(s.y - c.y, s.x - c.x);
            const double inc = toRadians(value);
            if (r <= 0 || std::abs(inc) < 1e-9) {
                emit message(tr("Invalid angle."));
                return true;
            }
            const double sw = std::min(std::abs(inc), 2 * kPi);
            addDrawn(inc > 0 ? std::make_shared<ArcEntity>(c, r, a1, sw) : std::make_shared<ArcEntity>(c, r, a1 - sw, sw),
                     tr("Arc"));
            return true;
        }
        return false;
    case ArcMode::StartCenterLength:
        if (number) {
            const WorldPoint s = m_points[0], c = m_points[1];
            const double r = distance(c, s);
            if (r <= 0 || std::abs(value) > 2 * r || value == 0) {
                emit message(tr("The chord must be shorter than the diameter."));
                return true;
            }
            const double inc = 2 * std::asin(std::abs(value) / (2 * r));
            const double a1 = std::atan2(s.y - c.y, s.x - c.x);
            // Corda positiva: arco menor anti-horário; negativa: o maior.
            const double sw = value > 0 ? inc : 2 * kPi - inc;
            addDrawn(std::make_shared<ArcEntity>(c, r, a1, sw), tr("Arc"));
            return true;
        }
        return false;
    default:
        return false;
    }
}

bool ToolManager::drawEnter()
{
    if (m_tool == Tool::XLine && m_xlMode == 5 && m_step == 0)
        return xlineInput(QString(), m_xlOffset, true); // distância sugerida
    if (m_tool >= Tool::Donut && draw2Enter())
        return true;
    if (m_tool == Tool::Circle && m_circleMode == CircleMode::TTR && m_step == 2 && m_lastCircleRadius > 0)
        return drawInput(QString::number(m_lastCircleRadius, 'g', 15), QString());
    if (m_tool == Tool::Circle && m_step == 1
        && (m_circleMode == CircleMode::CenterRadius || m_circleMode == CircleMode::CenterDiameter) && m_lastCircleRadius > 0) {
        addDrawn(std::make_shared<CircleEntity>(m_points.front(), m_lastCircleRadius), tr("Circle"));
        return true;
    }
    if (m_tool == Tool::Arc && m_arcMode == ArcMode::ThreePoints && m_step == 0) {
        // Continuar: do fim da última linha ou arco desenhado, na mesma direção.
        quint64 lastId = 0;
        for (const auto& [id, e] : m_doc->entities())
            if (e->space == m_doc->currentSpace() && (e->type() == EntityType::Line || e->type() == EntityType::Arc
                                                      || e->type() == EntityType::Polyline) && id > lastId)
                lastId = id;
        const EntityPtr e = m_doc->entity(lastId);
        if (!e) {
            emit message(tr("There is no line or arc to continue from."));
            return true;
        }
        WorldPoint s, d;
        if (auto* l = dynamic_cast<const LineEntity*>(e.get())) {
            s = l->end;
            d = l->end - l->start;
        } else if (auto* a = dynamic_cast<const ArcEntity*>(e.get())) {
            const double t = a->startAngle + a->sweep;
            s = a->pointAt(t);
            d = {-std::sin(t), std::cos(t)};
        } else if (auto* pl = dynamic_cast<const PolylineEntity*>(e.get()); pl && pl->points.size() >= 2) {
            s = pl->points.back();
            d = pl->points.back() - pl->points[pl->points.size() - 2];
        } else {
            return true;
        }
        m_points = {s};
        m_arcDir = d;
        m_arcMode = ArcMode::Continue;
        m_step = 1;
        prompt();
        return true;
    }
    return false;
}

bool ToolManager::drawPreview(std::vector<EntityPtr>& out) const
{
    if (m_tool == Tool::Ellipse) {
        ellipsePreview(out);
        return true;
    }
    if (m_tool == Tool::XLine || m_tool == Tool::Ray) {
        xlinePreview(out);
        return true;
    }
    if (m_tool >= Tool::Donut) {
        draw2Preview(out);
        return true;
    }
    if (m_tool != Tool::Circle && m_tool != Tool::Arc)
        return false;
    const WorldPoint& c = m_cursor;
    if (m_tool == Tool::Circle) {
        if (m_points.empty())
            return true;
        switch (m_circleMode) {
        case CircleMode::CenterRadius:
        case CircleMode::CenterDiameter: {
            const double d = distance(m_points[0], c);
            out.push_back(std::make_shared<LineEntity>(m_points[0], c));
            if (d > 0)
                out.push_back(std::make_shared<CircleEntity>(m_points[0], m_circleMode == CircleMode::CenterDiameter ? d / 2 : d));
            break;
        }
        case CircleMode::TwoPoints:
            if (distance(m_points[0], c) > 0)
                out.push_back(std::make_shared<CircleEntity>(midpoint(m_points[0], c), distance(m_points[0], c) / 2));
            break;
        case CircleMode::ThreePoints: {
            WorldPoint cc;
            double r = 0;
            if (m_points.size() == 2 && circleFrom3Points(m_points[0], m_points[1], c, cc, r))
                out.push_back(std::make_shared<CircleEntity>(cc, r));
            else
                out.push_back(std::make_shared<LineEntity>(m_points.back(), c));
            break;
        }
        default:
            break;
        }
        return true;
    }
    if (m_points.empty())
        return true;
    switch (m_arcMode) {
    case ArcMode::ThreePoints:
        if (m_points.size() == 1) {
            out.push_back(std::make_shared<LineEntity>(m_points[0], c));
        } else if (auto arc = ArcEntity::fromThreePoints(m_points[0], m_points[1], c)) {
            out.push_back(arc);
        }
        break;
    case ArcMode::StartCenter:
    case ArcMode::CenterStart:
        out.push_back(std::make_shared<LineEntity>(m_points.back(), c));
        if (m_points.size() == 2) {
            const WorldPoint s = m_arcMode == ArcMode::StartCenter ? m_points[0] : m_points[1];
            const WorldPoint cc = m_arcMode == ArcMode::StartCenter ? m_points[1] : m_points[0];
            if (auto arc = arcCenterStartEnd(cc, s, c))
                out.push_back(arc);
        }
        break;
    case ArcMode::StartEnd:
        if (m_points.size() == 1) {
            out.push_back(std::make_shared<LineEntity>(m_points[0], c));
        } else if (distance(c, m_points[0]) > 0) {
            const double r = distance(c, m_points[0]);
            const double a1 = std::atan2(m_points[0].y - c.y, m_points[0].x - c.x);
            const double a2 = std::atan2(m_points[1].y - c.y, m_points[1].x - c.x);
            out.push_back(std::make_shared<ArcEntity>(c, r, a1, normalizeAngle(a2 - a1)));
        }
        break;
    case ArcMode::StartEndDirection:
        out.push_back(std::make_shared<LineEntity>(m_points[0], c));
        if (auto arc = arcTangent(m_points[0], c - m_points[0], m_points[1]))
            out.push_back(arc);
        break;
    case ArcMode::Continue:
        if (auto arc = arcTangent(m_points[0], m_arcDir, c))
            out.push_back(arc);
        break;
    default:
        out.push_back(std::make_shared<LineEntity>(m_points.back(), c));
        break;
    }
    return true;
}

// ---------------------------------------------------------------- ELLIPSE
// Passos: 0 = 1º ponto (fim do eixo ou centro), 1 = outro fim do eixo,
// 2 = distância do outro eixo (ou rotação), 3 = ângulo inicial, 4 = ângulo final (arco).

std::shared_ptr<EllipseEntity> ToolManager::ellipseFrom(const WorldPoint& c, const WorldPoint& axisEnd, double other) const
{
    const WorldPoint major = axisEnd - c;
    const double a = std::hypot(major.x, major.y);
    if (a <= 0.0 || other <= 0.0)
        return nullptr;
    if (other <= a)
        return std::make_shared<EllipseEntity>(c, major, other / a);
    // O "outro eixo" é o maior: ele vira o eixo maior (perpendicular).
    const WorldPoint perp{-major.y / a * other, major.x / a * other};
    return std::make_shared<EllipseEntity>(c, perp, a / other);
}

std::shared_ptr<EllipseEntity> ToolManager::ellipseBase() const
{
    if (m_points.size() < 3)
        return nullptr;
    // m_points: [centro, fim do eixo, (ponto/valor do outro eixo em .x)]
    return ellipseFrom(m_points[0], m_points[1], m_points[2].x);
}

double ToolManager::ellipseParamAt(const EllipseEntity& e, const WorldPoint& p) const
{
    // Ângulo verdadeiro do ponto (a partir do eixo maior) -> parâmetro da elipse.
    const double a = std::atan2(p.y - e.center.y, p.x - e.center.x) - e.rotation();
    return std::atan2(std::sin(a), e.ratio * std::cos(a));
}

bool ToolManager::ellipsePrompt(QString& text) const
{
    switch (m_step) {
    case 0:
        text = m_ellipseMode == 1 ? tr("Specify center of ellipse:")
               : m_ellipseMode == 2 ? tr("Specify axis endpoint of elliptical arc or [Center]:")
                                    : tr("Specify axis endpoint of ellipse or [Arc/Center]:");
        break;
    case 1:
        text = m_ellipseMode == 1 ? tr("Specify endpoint of axis:") : tr("Specify other endpoint of axis:");
        break;
    case 2:
        text = m_ellipseRotation ? tr("Specify rotation around major axis (degrees):")
                                 : tr("Specify distance to other axis or [Rotation]:");
        break;
    case 3:
        text = tr("Specify start angle:");
        break;
    default:
        text = m_ellipseIncluded ? tr("Specify included angle for arc:") : tr("Specify end angle or [Included angle]:");
        break;
    }
    return true;
}

bool ToolManager::ellipsePoint(const WorldPoint& p)
{
    switch (m_step) {
    case 0:
        m_points = {p};
        m_step = 1;
        break;
    case 1:
        if (distance(m_points[0], p) <= 0)
            return true;
        if (m_ellipseMode == 1) {
            m_points.push_back(p); // [centro, fim do eixo]
        } else {
            const WorldPoint c = midpoint(m_points[0], p);
            m_points = {c, p};      // guarda como centro + fim do eixo
        }
        m_step = 2;
        break;
    case 2: {
        if (m_ellipseRotation) {
            // Rotação clicada: ângulo do ponto em relação ao centro.
            const double ang = std::abs(std::atan2(p.y - m_points[0].y, p.x - m_points[0].x));
            return ellipseInput(QString(), toDegrees(std::fmod(ang, kPi / 2)), true);
        }
        // Distância do ponto até a reta do eixo (como no CAD).
        const WorldPoint u = m_points[1] - m_points[0];
        const double len = std::hypot(u.x, u.y);
        const double d = std::abs(cross(u, p - m_points[0])) / len;
        return ellipseInput(QString(), d, true);
    }
    case 3: {
        const auto e = ellipseBase();
        if (!e)
            return true;
        m_ellipseStartParam = ellipseParamAt(*e, p);
        m_step = 4;
        break;
    }
    default: {
        const auto e = ellipseBase();
        if (!e)
            return true;
        e->startParam = m_ellipseStartParam;
        double t1 = ellipseParamAt(*e, p);
        while (t1 <= e->startParam)
            t1 += 2 * kPi;
        e->endParam = t1;
        addDrawn(e, tr("Elliptical arc"));
        return true;
    }
    }
    prompt();
    return true;
}

bool ToolManager::ellipseInput(const QString& upper, double value, bool number)
{
    if (m_step == 0 && m_ellipseMode != 1 && isOption(upper, {"C", "CENTER", "CENTRO"})) {
        m_ellipseMode = 1;
        prompt();
        return true;
    }
    if (m_step == 0 && m_ellipseMode == 0 && isOption(upper, {"A", "ARC", "ARCO"})) {
        m_ellipseMode = 2;
        prompt();
        return true;
    }
    if (m_step == 2 && isOption(upper, {"R", "ROTATION", "ROTACAO", "ROTAÇÃO"})) {
        m_ellipseRotation = true;
        prompt();
        return true;
    }
    if (m_step == 4 && isOption(upper, {"I", "INCLUDED", "INCLUIDO"})) {
        m_ellipseIncluded = true;
        prompt();
        return true;
    }
    if (!number)
        return false;
    if (m_step == 2) {
        const WorldPoint u = m_points[1] - m_points[0];
        const double a = std::hypot(u.x, u.y);
        double other = value;
        if (m_ellipseRotation) {
            if (value < 0 || value >= 89.4) {
                emit message(tr("The rotation must be between 0 and 89.4 degrees."));
                return true;
            }
            other = a * std::cos(toRadians(value));
        }
        if (other <= 0) {
            emit message(tr("The distance must be greater than zero."));
            return true;
        }
        m_points.resize(2);
        m_points.push_back({other, 0});
        if (m_ellipseMode == 2) {
            m_step = 3;
            prompt();
            return true;
        }
        if (const auto e = ellipseBase())
            addDrawn(e, tr("Ellipse"));
        return true;
    }
    if (m_step == 3 || m_step == 4) {
        const auto e = ellipseBase();
        if (!e)
            return true;
        // Ângulo digitado a partir do eixo maior.
        auto paramOf = [&](double deg) {
            const double a = toRadians(deg);
            return std::atan2(std::sin(a), e->ratio * std::cos(a));
        };
        if (m_step == 3) {
            m_ellipseStartParam = paramOf(value);
            m_step = 4;
            prompt();
            return true;
        }
        const double startAngle = std::atan2(std::sin(m_ellipseStartParam) * e->ratio, std::cos(m_ellipseStartParam));
        double t1 = m_ellipseIncluded ? paramOf(toDegrees(startAngle) + value) : paramOf(value);
        e->startParam = m_ellipseStartParam;
        while (t1 <= e->startParam)
            t1 += 2 * kPi;
        e->endParam = t1;
        addDrawn(e, tr("Elliptical arc"));
        return true;
    }
    return false;
}

void ToolManager::ellipsePreview(std::vector<EntityPtr>& out) const
{
    const WorldPoint& c = m_cursor;
    if (m_points.empty())
        return;
    if (m_step == 1) {
        out.push_back(std::make_shared<LineEntity>(m_points[0], c));
        if (m_ellipseMode == 1) {
            if (auto e = ellipseFrom(m_points[0], c, distance(m_points[0], c) * 0.5))
                out.push_back(e);
        } else if (auto e = ellipseFrom(midpoint(m_points[0], c), c, distance(m_points[0], c) * 0.25)) {
            out.push_back(e);
        }
        return;
    }
    if (m_step == 2 && m_points.size() >= 2) {
        out.push_back(std::make_shared<LineEntity>(m_points[0], c));
        const WorldPoint u = m_points[1] - m_points[0];
        const double a = std::hypot(u.x, u.y);
        double other = std::abs(cross(u, c - m_points[0])) / std::max(1e-12, a);
        if (m_ellipseRotation)
            other = a * std::cos(std::fmod(std::abs(std::atan2(c.y - m_points[0].y, c.x - m_points[0].x)), kPi / 2));
        if (auto e = ellipseFrom(m_points[0], m_points[1], other))
            out.push_back(e);
        return;
    }
    if (m_step >= 3) {
        auto e = ellipseBase();
        if (!e)
            return;
        out.push_back(std::make_shared<LineEntity>(e->center, c));
        if (m_step == 4) {
            e->startParam = m_ellipseStartParam;
            double t1 = ellipseParamAt(*e, c);
            while (t1 <= e->startParam)
                t1 += 2 * kPi;
            e->endParam = t1;
        }
        out.push_back(e);
    }
}

// ---------------------------------------------------------------- XLINE / RAY
// Como no CAD: cada clique cria uma linha; Enter termina.

void ToolManager::addConstruction(const WorldPoint& base, const WorldPoint& dir)
{
    if (std::hypot(dir.x, dir.y) <= 0)
        return;
    m_doc->addNewEntities({std::make_shared<XLineEntity>(base, dir, m_tool == Tool::Ray)},
                          m_tool == Tool::Ray ? tr("Ray") : tr("Construction Line"));
}

bool ToolManager::xlinePrompt(QString& text) const
{
    if (m_tool == Tool::Ray) {
        text = m_step == 0 ? tr("Specify start point:") : tr("Specify through point (Enter = finish):");
        return true;
    }
    switch (m_xlMode) {
    case 0:
        text = m_step == 0 ? tr("Specify a point or [Hor/Ver/Ang/Bisect/Offset]:")
                           : tr("Specify through point (Enter = finish):");
        break;
    case 1:
    case 2:
        text = tr("Specify through point (Enter = finish):");
        break;
    case 3:
        text = m_step == 0 ? tr("Enter angle of xline (degrees):") : tr("Specify through point (Enter = finish):");
        break;
    case 4:
        text = m_step == 0 ? tr("Specify angle vertex point:")
               : m_step == 1 ? tr("Specify angle start point:")
                             : tr("Specify angle end point (Enter = finish):");
        break;
    default:
        text = m_step == 0 ? tr("Specify offset distance <%1>:").arg(formatNumber(m_xlOffset, 4))
               : m_step == 1 ? tr("Select a line object (Enter = finish):")
                             : tr("Specify side to offset:");
        break;
    }
    return true;
}

bool ToolManager::xlinePoint(const WorldPoint& p)
{
    if (m_tool == Tool::Ray) {
        if (m_step == 0) {
            m_points = {p};
            m_step = 1;
            prompt();
        } else {
            addConstruction(m_points[0], p - m_points[0]);
        }
        return true;
    }
    switch (m_xlMode) {
    case 0:
        if (m_step == 0) {
            m_points = {p};
            m_step = 1;
            prompt();
        } else {
            addConstruction(m_points[0], p - m_points[0]);
        }
        return true;
    case 1:
        addConstruction(p, {1, 0});
        return true;
    case 2:
        addConstruction(p, {0, 1});
        return true;
    case 3:
        if (m_step == 1)
            addConstruction(p, {std::cos(m_xlAngle), std::sin(m_xlAngle)});
        return true;
    case 4:
        if (m_step < 2) {
            m_points.push_back(p);
            m_step = int(m_points.size());
            prompt();
        } else {
            // Bissetriz do ângulo vértice-início-fim.
            const WorldPoint v = m_points[0];
            WorldPoint a = m_points[1] - v, b = p - v;
            const double la = std::hypot(a.x, a.y), lb = std::hypot(b.x, b.y);
            if (la <= 0 || lb <= 0)
                return true;
            a = a * (1.0 / la);
            b = b * (1.0 / lb);
            WorldPoint d = a + b;
            if (std::hypot(d.x, d.y) < 1e-12)
                d = {-a.y, a.x};
            addConstruction(v, d);
        }
        return true;
    default:
        if (m_step == 1) {
            const quint64 id = pickAt(p);
            const EntityPtr e = m_doc->entity(id);
            if (!e || (e->type() != EntityType::Line && e->type() != EntityType::XLine)) {
                emit message(tr("Pick a line or construction line."));
                return true;
            }
            m_xlSource = id;
            m_step = 2;
            prompt();
        } else if (m_step == 2) {
            const EntityPtr e = m_doc->entity(m_xlSource);
            WorldPoint b, d;
            if (auto* l = dynamic_cast<const LineEntity*>(e.get())) {
                b = l->start;
                d = l->end - l->start;
            } else if (auto* x = dynamic_cast<const XLineEntity*>(e.get())) {
                b = x->base;
                d = x->dir;
            } else {
                return true;
            }
            const double len = std::hypot(d.x, d.y);
            if (len <= 0)
                return true;
            WorldPoint n{-d.y / len, d.x / len};
            if (dot(p - b, n) < 0)
                n = n * -1.0;
            addConstruction(b + n * m_xlOffset, d);
            m_step = 1;
            prompt();
        }
        return true;
    }
}

bool ToolManager::xlineInput(const QString& upper, double value, bool number)
{
    if (m_tool == Tool::XLine && m_step == 0 && m_xlMode == 0) {
        int mode = 0;
        if (isOption(upper, {"H", "HOR", "HORIZONTAL"}))
            mode = 1;
        else if (isOption(upper, {"V", "VER", "VERTICAL"}))
            mode = 2;
        else if (isOption(upper, {"A", "ANG", "ANGLE", "ANGULO"}))
            mode = 3;
        else if (isOption(upper, {"B", "BISECT", "BISSETRIZ"}))
            mode = 4;
        else if (isOption(upper, {"O", "OFFSET", "DESLOCAR"}))
            mode = 5;
        if (mode) {
            m_xlMode = mode;
            m_points.clear();
            prompt();
            return true;
        }
    }
    if (m_tool == Tool::XLine && m_xlMode == 3 && m_step == 0 && number) {
        m_xlAngle = toRadians(value);
        m_step = 1;
        prompt();
        return true;
    }
    if (m_tool == Tool::XLine && m_xlMode == 5 && m_step == 0 && number) {
        if (value <= 0) {
            emit message(tr("The distance must be greater than zero."));
            return true;
        }
        m_xlOffset = value;
        m_step = 1;
        prompt();
        return true;
    }
    return false;
}

void ToolManager::xlinePreview(std::vector<EntityPtr>& out) const
{
    const WorldPoint& c = m_cursor;
    const bool ray = m_tool == Tool::Ray;
    auto add = [&](const WorldPoint& b, const WorldPoint& d) {
        if (std::hypot(d.x, d.y) > 0)
            out.push_back(std::make_shared<XLineEntity>(b, d, ray));
    };
    if (ray || m_xlMode == 0) {
        if (!m_points.empty())
            add(m_points[0], c - m_points[0]);
        return;
    }
    if (m_xlMode == 1)
        add(c, {1, 0});
    else if (m_xlMode == 2)
        add(c, {0, 1});
    else if (m_xlMode == 3 && m_step == 1)
        add(c, {std::cos(m_xlAngle), std::sin(m_xlAngle)});
    else if (m_xlMode == 4 && m_points.size() == 2) {
        const WorldPoint v = m_points[0];
        WorldPoint a = m_points[1] - v, b = c - v;
        const double la = std::hypot(a.x, a.y), lb = std::hypot(b.x, b.y);
        if (la > 0 && lb > 0)
            add(v, a * (1.0 / la) + b * (1.0 / lb));
    }
}
