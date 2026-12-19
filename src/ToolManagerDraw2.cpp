// Mais comandos do painel Desenho, como no CAD:
// DONUT (rosca), DIVIDE (dividir), MEASURE (medir), REVCLOUD (nuvem de revisão)
// e BOUNDARY (contorno a partir de um ponto dentro de uma área fechada).
#include "ToolManager.h"

#include "Boundary.h"
#include "Document.h"

#include <QLocale>

#include <algorithm>
#include <cmath>

namespace {

QString formatNumber(double v, int decimals) { return QLocale().toString(v, 'g', decimals + 4); }

bool isOpt(const QString& upper, std::initializer_list<const char*> names)
{
    for (const char* n : names)
        if (upper == QLatin1String(n))
            return true;
    return false;
}

std::vector<WorldPoint> circlePoints(const WorldPoint& c, double r, int n = 96)
{
    std::vector<WorldPoint> pts;
    for (int i = 0; i < n; ++i) {
        const double a = 2.0 * kPi * i / n;
        pts.push_back({c.x + r * std::cos(a), c.y + r * std::sin(a)});
    }
    return pts;
}

// Caminho de um objeto como lista de pontos (curvas bem divididas).
std::vector<WorldPoint> pathOf(const Entity& e, bool& closed)
{
    std::vector<Segment> segs;
    const Box b = e.bounds(1.0);
    const double size = std::max({b.maxX - b.minX, b.maxY - b.minY, 1e-6});
    e.segments(segs, 4000.0 / size);
    std::vector<WorldPoint> pts;
    for (const Segment& s : segs) {
        if (pts.empty() || distance(pts.back(), s.a) > 1e-9)
            pts.push_back(s.a);
        pts.push_back(s.b);
    }
    closed = pts.size() > 2 && distance(pts.front(), pts.back()) < 1e-9;
    return pts;
}

} // namespace

bool ToolManager::draw2Prompt(QString& text) const
{
    switch (m_tool) {
    case Tool::Donut:
        text = m_step == 0 ? tr("Specify inside diameter of donut <%1>:").arg(formatNumber(m_donutInner, 4))
               : m_step == 1 ? tr("Specify outside diameter of donut <%1>:").arg(formatNumber(m_donutOuter, 4))
                             : tr("Specify center of donut (Enter = finish):");
        return true;
    case Tool::Divide:
        text = m_step == 0 ? tr("Select object to divide:") : tr("Enter the number of segments (2 or more):");
        return true;
    case Tool::Measure:
        text = m_step == 0 ? tr("Select object to measure:") : tr("Specify length of segment:");
        return true;
    case Tool::Revcloud:
        if (m_step == 10) {
            text = tr("Specify arc length <%1>:").arg(m_revArc > 0 ? formatNumber(m_revArc, 4) : tr("automatic"));
        } else if (m_revMode == 2) {
            text = tr("Select a closed object (polyline, circle, ellipse, rectangle):");
        } else if (m_revMode == 1) {
            text = m_step == 0 ? tr("Specify start point or [Arc length/Rectangular/Object]:")
                               : tr("Specify next point (Enter = close the cloud):");
        } else {
            text = m_step == 0 ? tr("Specify first corner point or [Arc length/Polygonal/Object]:")
                               : tr("Specify opposite corner:");
        }
        return true;
    case Tool::Boundary:
        text = tr("Pick internal point (Enter = finish):");
        return true;
    case Tool::Wipeout:
        text = m_wipeMode == 1 ? tr("Select a closed polyline:")
               : m_wipeMode == 2 ? tr("Enter frame mode [ON/OFF]:")
               : m_points.empty() ? tr("Specify first point or [Frames/Polyline]:")
                                  : tr("Specify next point or [Undo] (Enter = finish):");
        return true;
    case Tool::Spline:
        if (m_points.empty())
            text = m_splineCV ? tr("Specify first control vertex or [Method]:") : tr("Specify first point or [Method]:");
        else if (m_points.size() < 3)
            text = tr("Enter next point or [Undo] (Enter = finish):");
        else
            text = tr("Enter next point or [Close/Undo] (Enter = finish):");
        return true;
    default:
        return false;
    }
}

std::shared_ptr<SplineEntity> ToolManager::splineFromPoints(bool closed) const
{
    if (m_points.size() < 2)
        return nullptr;
    if (!m_splineCV)
        return SplineEntity::throughPoints(m_points, closed);
    std::vector<WorldPoint> cv = m_points;
    if (closed)
        cv.push_back(cv.front());
    return SplineEntity::fromControlPoints(cv, 3);
}

std::shared_ptr<PolylineEntity> ToolManager::cloudFrom(const std::vector<WorldPoint>& input) const
{
    if (input.size() < 3)
        return nullptr;
    std::vector<WorldPoint> loop = input;
    if (signedArea(loop) < 0) // anti-horário: os arcos (bulge +) ficam para fora
        std::reverse(loop.begin(), loop.end());
    double perimeter = 0;
    for (size_t i = 0; i < loop.size(); ++i)
        perimeter += distance(loop[i], loop[(i + 1) % loop.size()]);
    double arc = m_revArc;
    if (arc <= 0) // automático: uns 40 arcos na volta, como fica bom na tela
        arc = perimeter / 40.0;
    std::vector<WorldPoint> pts;
    for (size_t i = 0; i < loop.size(); ++i) {
        const WorldPoint a = loop[i], b = loop[(i + 1) % loop.size()];
        const int n = std::max(1, int(std::round(distance(a, b) / arc)));
        for (int k = 0; k < n; ++k)
            pts.push_back(a + (b - a) * (double(k) / n));
    }
    auto pl = std::make_shared<PolylineEntity>(pts, true);
    for (size_t i = 0; i < pts.size(); ++i)
        pl->setBulge(i, 0.6); // arcos de ~120°, para fora
    return pl;
}

void ToolManager::placeAlong(const Entity& e, double step, int count)
{
    bool closed = false;
    const std::vector<WorldPoint> path = pathOf(e, closed);
    std::vector<EntityPtr> out;
    double walked = 0, next = step;
    for (size_t i = 1; i < path.size() && int(out.size()) < count; ++i) {
        const double len = distance(path[i - 1], path[i]);
        while (len > 0 && next <= walked + len + 1e-9 && int(out.size()) < count) {
            const double t = (next - walked) / len;
            out.push_back(std::make_shared<PointEntity>(path[i - 1] + (path[i] - path[i - 1]) * t));
            next += step;
        }
        walked += len;
    }
    if (out.empty()) {
        emit message(tr("No point placed: the object is shorter than the segment."));
        return;
    }
    m_doc->addNewEntities(out, m_tool == Tool::Divide ? tr("Divide") : tr("Measure"));
    emit message(tr("%n point(s) placed. Turn on the Node object snap to use them.", nullptr, int(out.size())));
}

bool ToolManager::draw2Point(const WorldPoint& p)
{
    switch (m_tool) {
    case Tool::Donut: {
        if (m_step < 2)
            return true;
        const double ro = m_donutOuter / 2, ri = m_donutInner / 2;
        std::vector<std::vector<WorldPoint>> loops{circlePoints(p, ro)};
        if (ri > 0)
            loops.push_back(circlePoints(p, ri));
        m_doc->addNewEntities({std::make_shared<HatchEntity>(loops, QStringLiteral("SOLID"), 1.0, 0.0)}, tr("Donut"));
        return true;
    }
    case Tool::Divide:
    case Tool::Measure: {
        if (m_step != 0)
            return true;
        const quint64 id = pickAt(p);
        const EntityPtr e = m_doc->entity(id);
        if (!e || e->type() == EntityType::Text || e->type() == EntityType::Point || e->type() == EntityType::BlockReference
            || e->type() == EntityType::Hatch || e->type() == EntityType::XLine) {
            emit message(tr("Pick a line, polyline, circle, arc or ellipse."));
            return true;
        }
        m_divideId = id;
        m_step = 1;
        prompt();
        return true;
    }
    case Tool::Revcloud:
        if (m_revMode == 2) {
            const EntityPtr e = m_doc->entity(pickAt(p));
            std::vector<WorldPoint> loop = e ? closedLoopOf(*e) : std::vector<WorldPoint>();
            if (e && e->type() == EntityType::Polyline) { // polilinha fechada: usa os vértices
                const auto& pl = static_cast<const PolylineEntity&>(*e);
                if (pl.closed && !pl.hasArcs())
                    loop = pl.points;
            }
            if (loop.size() < 3) {
                emit message(tr("Pick a closed object."));
                return true;
            }
            if (auto c = cloudFrom(loop)) {
                c->props = e->props;
                m_doc->replaceEntities({{pickAt(p), c}}, tr("Revision Cloud"));
            }
            finish();
            return true;
        }
        if (m_revMode == 0) {
            if (m_step == 0) {
                m_points = {p};
                m_step = 1;
                prompt();
            } else if (std::abs(p.x - m_points[0].x) > 0 && std::abs(p.y - m_points[0].y) > 0) {
                const WorldPoint a = m_points[0];
                addDrawn(cloudFrom({a, {p.x, a.y}, p, {a.x, p.y}}), tr("Revision Cloud"));
            }
            return true;
        }
        m_points.push_back(p);
        m_step = int(m_points.size());
        prompt();
        return true;
    case Tool::Wipeout:
        if (m_wipeMode == 1) {
            const quint64 id = pickAt(p);
            const EntityPtr e = m_doc->entity(id);
            std::vector<WorldPoint> loop;
            if (e && e->type() == EntityType::Polyline) {
                const PolylineEntity pl = static_cast<const PolylineEntity&>(*e).flattened();
                if (pl.closed)
                    loop = pl.points;
            }
            if (loop.size() < 3) {
                emit message(tr("Pick a closed polyline (only straight segments)."));
                return true;
            }
            auto h = std::make_shared<HatchEntity>(std::vector<std::vector<WorldPoint>>{loop}, QStringLiteral("SOLID"), 1.0, 0.0);
            h->wipeout = true;
            m_doc->removeEntities({id}, tr("Wipeout"));
            addDrawn(h, tr("Wipeout"));
            return true;
        }
        if (m_wipeMode == 0 && (m_points.empty() || distance(m_points.back(), p) > 0))
            m_points.push_back(p);
        prompt();
        return true;
    case Tool::Spline:
        if (m_points.empty() || distance(m_points.back(), p) > 0)
            m_points.push_back(p);
        m_step = int(m_points.size());
        prompt();
        return true;
    case Tool::Boundary: {
        std::vector<Segment> segs;
        const double ppm = std::max(m_viewScale, 1e-9) * 2.0;
        for (const auto& [id, e] : m_doc->entities()) {
            if (!m_doc->isVisible(*e))
                continue;
            const EntityType t = e->type();
            if (t == EntityType::Text || t == EntityType::Point || t == EntityType::AttributeDefinition || t == EntityType::Hatch)
                continue;
            e->hitSegments(segs, ppm);
        }
        const auto loops = findBoundary(segs, p);
        if (loops.empty()) {
            emit message(tr("No closed boundary found around this point."));
            return true;
        }
        std::vector<EntityPtr> made;
        for (const auto& loop : loops)
            made.push_back(std::make_shared<PolylineEntity>(loop, true));
        m_doc->addNewEntities(made, tr("Boundary"));
        emit message(tr("BOUNDARY created %n polyline(s).", nullptr, int(made.size())));
        return true;
    }
    default:
        return false;
    }
}

bool ToolManager::draw2Input(const QString& upper, double value, bool number)
{
    switch (m_tool) {
    case Tool::Donut:
        if (number && m_step == 0 && value >= 0) {
            m_donutInner = value;
            m_donutOuter = std::max(m_donutOuter, value * 2);
            m_step = 1;
            prompt();
            return true;
        }
        if (number && m_step == 1) {
            if (value <= m_donutInner) {
                emit message(tr("The outside diameter must be bigger than the inside one."));
                return true;
            }
            m_donutOuter = value;
            m_step = 2;
            prompt();
            return true;
        }
        return false;
    case Tool::Divide:
    case Tool::Measure: {
        if (!number || m_step != 1)
            return false;
        const EntityPtr e = m_doc->entity(m_divideId);
        if (!e)
            return true;
        bool closed = false;
        const std::vector<WorldPoint> path = pathOf(*e, closed);
        double length = 0;
        for (size_t i = 1; i < path.size(); ++i)
            length += distance(path[i - 1], path[i]);
        if (m_tool == Tool::Divide) {
            const int n = int(std::round(value));
            if (n < 2 || n > 32767) {
                emit message(tr("Enter a number from 2 to 32767."));
                return true;
            }
            placeAlong(*e, length / n, closed ? n : n - 1);
        } else {
            if (value <= 0) {
                emit message(tr("The distance must be greater than zero."));
                return true;
            }
            placeAlong(*e, value, int(std::floor(length / value + 1e-9)));
        }
        finish();
        return true;
    }
    case Tool::Wipeout:
        if (m_wipeMode == 2) {
            const bool on = isOpt(upper, {"ON", "LIGADO", "SIM", "S", "Y"});
            const bool off = isOpt(upper, {"OFF", "DESLIGADO", "NAO", "N"});
            if (!on && !off)
                return false;
            // Vale para todas as máscaras do desenho (como a variável do CAD).
            std::vector<std::pair<quint64, EntityPtr>> changes;
            for (const auto& [id, e] : m_doc->entities())
                if (auto* h = dynamic_cast<const HatchEntity*>(e.get()); h && h->wipeout && h->wipeoutFrame != on) {
                    auto c = std::static_pointer_cast<HatchEntity>(h->clone());
                    c->wipeoutFrame = on;
                    changes.push_back({id, c});
                }
            if (!changes.empty())
                m_doc->replaceEntities(changes, tr("Wipeout frames"));
            emit message(on ? tr("Wipeout frames are on.") : tr("Wipeout frames are off."));
            finish();
            return true;
        }
        if (m_points.empty() && isOpt(upper, {"F", "FRAMES", "MOLDURAS"})) {
            m_wipeMode = 2;
            prompt();
            return true;
        }
        if (m_points.empty() && isOpt(upper, {"P", "POLYLINE", "POLILINHA"})) {
            m_wipeMode = 1;
            prompt();
            return true;
        }
        if (!m_points.empty() && isOpt(upper, {"U", "UNDO", "DESFAZER"})) {
            m_points.pop_back();
            prompt();
            return true;
        }
        return false;
    case Tool::Spline:
        if (isOpt(upper, {"M", "METHOD", "METODO"}) && m_points.empty()) {
            m_splineCV = !m_splineCV;
            emit message(m_splineCV ? tr("Method: control vertices (CV).") : tr("Method: fit points."));
            prompt();
            return true;
        }
        if (isOpt(upper, {"U", "UNDO", "DESFAZER"}) && !m_points.empty()) {
            m_points.pop_back();
            m_step = int(m_points.size());
            prompt();
            return true;
        }
        if (isOpt(upper, {"C", "CLOSE", "FECHAR"}) && m_points.size() >= 3) {
            addDrawn(splineFromPoints(true), tr("Spline"));
            return true;
        }
        return false;
    case Tool::Revcloud:
        if (m_step == 10) {
            if (number && value > 0) {
                m_revArc = value;
                m_step = 0;
                prompt();
                return true;
            }
            return false;
        }
        if (m_step == 0) {
            if (isOpt(upper, {"A", "ARC", "ARCO"})) {
                m_step = 10;
                prompt();
                return true;
            }
            if (isOpt(upper, {"R", "RECTANGULAR", "RETANGULAR"})) {
                m_revMode = 0;
                prompt();
                return true;
            }
            if (isOpt(upper, {"P", "POLYGONAL", "POLIGONAL"})) {
                m_revMode = 1;
                prompt();
                return true;
            }
            if (isOpt(upper, {"O", "OBJECT", "OBJETO"})) {
                m_revMode = 2;
                prompt();
                return true;
            }
        }
        return false;
    default:
        return false;
    }
}

bool ToolManager::draw2Enter()
{
    if (m_tool == Tool::Wipeout && m_wipeMode == 0) {
        if (m_points.size() >= 3) {
            auto h = std::make_shared<HatchEntity>(std::vector<std::vector<WorldPoint>>{m_points}, QStringLiteral("SOLID"), 1.0, 0.0);
            h->wipeout = true;
            addDrawn(h, tr("Wipeout"));
        } else {
            finish();
        }
        return true;
    }
    if (m_tool == Tool::Spline) {
        if (m_points.size() >= 2)
            addDrawn(splineFromPoints(false), tr("Spline"));
        else
            finish();
        return true;
    }
    if (m_tool == Tool::Donut && m_step < 2) {
        return draw2Input(QString(), m_step == 0 ? m_donutInner : m_donutOuter, true);
    }
    if (m_tool == Tool::Revcloud && m_step == 10) {
        m_step = 0;
        prompt();
        return true;
    }
    if (m_tool == Tool::Revcloud && m_revMode == 1 && m_points.size() >= 3) {
        addDrawn(cloudFrom(m_points), tr("Revision Cloud"));
        return true;
    }
    return false;
}

void ToolManager::draw2Preview(std::vector<EntityPtr>& out) const
{
    const WorldPoint& c = m_cursor;
    if (m_tool == Tool::Wipeout && m_wipeMode == 0 && !m_points.empty()) {
        std::vector<WorldPoint> pts = m_points;
        pts.push_back(c);
        out.push_back(std::make_shared<PolylineEntity>(pts, pts.size() > 2));
        return;
    }
    if (m_tool == Tool::Spline && !m_points.empty()) {
        std::vector<WorldPoint> pts = m_points;
        if (distance(pts.back(), c) > 0)
            pts.push_back(c);
        if (pts.size() >= 2) {
            auto s = m_splineCV ? SplineEntity::fromControlPoints(pts, 3) : SplineEntity::throughPoints(pts);
            out.push_back(s);
            if (m_splineCV) // polígono de controle
                out.push_back(std::make_shared<PolylineEntity>(pts, false));
        }
        return;
    }
    if (m_tool == Tool::Donut && m_step == 2) {
        out.push_back(std::make_shared<CircleEntity>(c, m_donutOuter / 2));
        if (m_donutInner > 0)
            out.push_back(std::make_shared<CircleEntity>(c, m_donutInner / 2));
    } else if (m_tool == Tool::Revcloud && m_revMode == 0 && m_step == 1) {
        const WorldPoint a = m_points[0];
        if (std::abs(c.x - a.x) > 0 && std::abs(c.y - a.y) > 0)
            if (auto cl = cloudFrom({a, {c.x, a.y}, c, {a.x, c.y}}))
                out.push_back(cl);
    } else if (m_tool == Tool::Revcloud && m_revMode == 1 && !m_points.empty()) {
        std::vector<WorldPoint> pts = m_points;
        pts.push_back(c);
        out.push_back(std::make_shared<PolylineEntity>(pts, pts.size() > 2));
    }
}
