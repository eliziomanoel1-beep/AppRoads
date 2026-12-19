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
            text = tr("Specify approximate length of arc <%1>:").arg(m_revArc > 0 ? formatNumber(m_revArc, 4) : tr("automatic"));
        } else if (m_revSub == 20) {
            text = tr("Select arc style [Normal/Calligraphy] <%1>:").arg(s_revCalligraphy ? tr("Calligraphy") : tr("Normal"));
        } else if (m_revSub == 30) {
            text = tr("Reverse direction [Yes/No] <No>:");
        } else if (m_revSub == 40) {
            text = tr("Pick a side to erase:");
        } else if (m_revMode == 2) {
            text = tr("Select object:");
        } else if (m_revMode == 4) {
            text = m_step == 0 ? tr("Select polyline to modify:")
                               : m_points.size() < 2 ? tr("Specify next point:") : tr("Specify next point or [Undo]:");
        } else if (m_step == 0) {
            const QString opts = tr("[Arc length/Object/Rectangular/Polygonal/Freehand/Style/Modify] <Object>:");
            text = (m_revMode == 1 ? tr("Specify start point or %1") : m_revMode == 3 ? tr("Specify first point or %1")
                                                                                      : tr("Specify first corner point or %1"))
                       .arg(opts);
        } else if (m_revMode == 1) {
            text = m_points.size() < 2 ? tr("Specify next point:") : tr("Specify next point or [Undo]:");
        } else if (m_revMode == 3) {
            text = tr("Guide crosshairs along cloud path...");
        } else {
            text = tr("Specify opposite corner:");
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

double ToolManager::revArcLength(double perimeter) const
{
    if (m_revArc > 0)
        return m_revArc;
    if (perimeter > 0) // automático: uns 40 arcos na volta, como fica bom na tela
        return perimeter / 40.0;
    return 25.0 / std::max(m_viewScale, 1e-9); // à mão livre: uns 25 pixels por arco
}

// Pontos a cada "arc" ao longo do caminho (as pontas dos arcos da nuvem).
std::vector<WorldPoint> ToolManager::cloudPoints(const std::vector<WorldPoint>& path, bool closed, double arc) const
{
    std::vector<WorldPoint> pts;
    const size_t n = path.size();
    const size_t segs = closed ? n : n - 1;
    for (size_t i = 0; i < segs; ++i) {
        const WorldPoint a = path[i], b = path[(i + 1) % n];
        const int k = std::max(1, int(std::round(distance(a, b) / arc)));
        for (int j = 0; j < k; ++j)
            pts.push_back(a + (b - a) * (double(j) / k));
    }
    if (!closed && !path.empty())
        pts.push_back(path.back());
    return pts;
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
    const std::vector<WorldPoint> pts = cloudPoints(loop, true, revArcLength(perimeter));
    auto pl = std::make_shared<PolylineEntity>(pts, true);
    for (size_t i = 0; i < pts.size(); ++i)
        pl->setBulge(i, 0.6); // arcos de ~120°, para fora
    return pl;
}

void ToolManager::revFinish(std::shared_ptr<PolylineEntity> cloud, quint64 replaceId)
{
    if (!cloud) {
        finish();
        return;
    }
    m_revPending.reset();
    m_revSub = 0;
    if (replaceId && m_doc->entity(replaceId)) {
        m_doc->replaceEntities({{replaceId, cloud}}, tr("Revision Cloud"));
        emit message(tr("Revision cloud finished."));
        finish();
        return;
    }
    emit message(tr("Revision cloud finished."));
    addDrawn(cloud, tr("Revision Cloud"));
}

// À mão livre: a nuvem segue o cursor; perto do começo, fecha sozinha (como no AutoCAD).
void ToolManager::revFreehandMove(const WorldPoint& p)
{
    if (m_tool != Tool::Revcloud || m_revMode != 3 || m_step != 1 || m_points.empty())
        return;
    const double arc = revArcLength(0.0);
    if (distance(m_points.back(), p) < arc)
        return;
    m_points.push_back(p);
    double walked = 0;
    for (size_t i = 1; i < m_points.size(); ++i)
        walked += distance(m_points[i - 1], m_points[i]);
    if (m_points.size() >= 6 && walked > 4 * arc && distance(p, m_points.front()) < arc)
        revFinish(cloudFrom(m_points), 0);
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
    case Tool::Revcloud: {
        if (m_revSub == 40) { // Modify: o lado que sai
            const EntityPtr e = m_doc->entity(m_revTarget);
            if (!e || e->type() != EntityType::Polyline) {
                finish();
                return true;
            }
            const auto& pl = static_cast<const PolylineEntity&>(*e);
            // Vértices mais perto do primeiro e do último ponto novo.
            auto nearest = [&](const WorldPoint& q) {
                size_t best = 0;
                for (size_t k = 1; k < pl.points.size(); ++k)
                    if (distance(pl.points[k], q) < distance(pl.points[best], q))
                        best = k;
                return best;
            };
            const size_t a = nearest(m_points.front()), b = nearest(m_points.back());
            const size_t n = pl.points.size();
            auto walk = [&](size_t from, size_t to) {
                std::vector<size_t> idx;
                for (size_t k = from;; k = (k + 1) % n) {
                    idx.push_back(k);
                    if (k == to || idx.size() > n)
                        break;
                }
                return idx;
            };
            const std::vector<size_t> ab = walk(a, b), ba = walk(b, a);
            auto distTo = [&](const std::vector<size_t>& idx) {
                double best = 1e300;
                for (size_t k : idx)
                    best = std::min(best, distance(pl.points[k], p));
                return best;
            };
            // Fica o lado que não foi clicado; a parte nova liga as duas pontas.
            const bool eraseAB = distTo(ab) < distTo(ba);
            const std::vector<size_t> keep = eraseAB ? ba : ab;
            std::vector<WorldPoint> pts;
            std::vector<double> bul;
            for (size_t k = 0; k + 1 < keep.size(); ++k) {
                pts.push_back(pl.points[keep[k]]);
                bul.push_back(pl.bulge(keep[k]));
            }
            // Caminho novo do fim do que ficou até o começo, pelos pontos indicados.
            std::vector<WorldPoint> path = {pl.points[keep.back()]};
            std::vector<WorldPoint> mid = m_points;
            if (distance(mid.front(), path.front()) > distance(mid.back(), path.front()))
                std::reverse(mid.begin(), mid.end());
            path.insert(path.end(), mid.begin(), mid.end());
            path.push_back(pl.points[keep.front()]);
            const double arc = revArcLength(pl.length());
            const std::vector<WorldPoint> np = cloudPoints(path, false, arc);
            const double sign = signedArea(pl.points) >= 0 ? 1.0 : -1.0;
            for (size_t k = 0; k + 1 < np.size(); ++k) {
                pts.push_back(np[k]);
                bul.push_back(0.6 * sign);
            }
            auto out = std::make_shared<PolylineEntity>(pts, true);
            for (size_t k = 0; k < bul.size(); ++k)
                out->setBulge(k, bul[k]);
            out->props = e->props;
            m_revPending = out;
            m_revPendingReplace = true;
            m_revSub = 30;
            m_points.clear();
            prompt();
            return true;
        }
        if (m_revMode == 2 || (m_revMode == 4 && m_step == 0)) {
            const quint64 id = pickAt(p);
            const EntityPtr e = m_doc->entity(id);
            if (m_revMode == 4) {
                if (!e || e->type() != EntityType::Polyline || !static_cast<const PolylineEntity&>(*e).closed) {
                    emit message(tr("Select a closed polyline (revision cloud)."));
                    return true;
                }
                m_revTarget = id;
                m_step = 1;
                m_points.clear();
                prompt();
                return true;
            }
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
                m_revTarget = id;
                m_revPending = c;
                m_revPendingReplace = true;
                m_revSub = 30;
                prompt();
                emit previewChanged();
            }
            return true;
        }
        if (m_revMode == 4) {
            m_points.push_back(p);
            prompt();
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
        if (m_revMode == 3) {
            if (m_step == 0) { // começa a seguir o cursor
                m_points = {p};
                m_step = 1;
                prompt();
                return true;
            }
            // Clique termina (fecha no começo).
            if (m_points.size() >= 3)
                revFinish(cloudFrom(m_points), 0);
            return true;
        }
        m_points.push_back(p);
        m_step = int(m_points.size());
        prompt();
        return true;
    }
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
        if (m_revSub == 20) {
            if (isOpt(upper, {"N", "NORMAL"}))
                s_revCalligraphy = false;
            else if (isOpt(upper, {"C", "CALLIGRAPHY", "CALIGRAFIA"}))
                s_revCalligraphy = true;
            else
                return false;
            emit message(tr("Arc style = %1").arg(s_revCalligraphy ? tr("Calligraphy") : tr("Normal")));
            m_revSub = 0;
            prompt();
            return true;
        }
        if (m_revSub == 30) {
            if (isOpt(upper, {"Y", "YES", "S", "SIM"})) {
                for (double& b : m_revPending->bulges)
                    b = -b;
            } else if (!isOpt(upper, {"N", "NO", "NAO", "NÃO"})) {
                return false;
            }
            revFinish(m_revPending, m_revPendingReplace ? m_revTarget : 0);
            return true;
        }
        if (m_revMode == 4 && m_step == 1 && isOpt(upper, {"U", "UNDO", "DESFAZER"}) && !m_points.empty()) {
            m_points.pop_back();
            prompt();
            return true;
        }
        if (m_revMode == 1 && m_step > 0 && isOpt(upper, {"U", "UNDO", "DESFAZER"}) && !m_points.empty()) {
            m_points.pop_back();
            m_step = int(m_points.size());
            prompt();
            return true;
        }
        if (m_step == 0) {
            if (isOpt(upper, {"A", "ARC", "ARC LENGTH", "ARCO"})) {
                m_step = 10;
                prompt();
                return true;
            }
            auto setType = [&](int mode) {
                m_revMode = mode;
                if (mode <= 1 || mode == 3)
                    s_revType = mode;
                prompt();
                return true;
            };
            if (isOpt(upper, {"R", "RECTANGULAR", "RETANGULAR"}))
                return setType(0);
            if (isOpt(upper, {"P", "POLYGONAL", "POLIGONAL"}))
                return setType(1);
            if (isOpt(upper, {"O", "OBJECT", "OBJETO"}))
                return setType(2);
            if (isOpt(upper, {"F", "L", "FREEHAND", "LIVRE", "MAO LIVRE", "MÃO LIVRE"}))
                return setType(3);
            if (isOpt(upper, {"M", "MODIFY", "MODIFICAR"}))
                return setType(4);
            if (isOpt(upper, {"S", "E", "STYLE", "ESTILO"})) {
                m_revSub = 20;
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
    if (m_tool == Tool::Revcloud) {
        if (m_step == 10 || m_revSub == 20) {
            m_step = 0;
            m_revSub = 0;
            prompt();
            return true;
        }
        if (m_revSub == 30) { // <No>
            revFinish(m_revPending, m_revPendingReplace ? m_revTarget : 0);
            return true;
        }
        if (m_step == 0 && m_revMode != 2 && m_revMode != 4) { // <Object>
            m_revMode = 2;
            prompt();
            return true;
        }
        if (m_revMode == 4 && m_step == 1) {
            if (m_points.size() < 2) {
                finish();
                return true;
            }
            m_revSub = 40;
            prompt();
            return true;
        }
        if ((m_revMode == 1 || m_revMode == 3) && m_points.size() >= 3) {
            revFinish(cloudFrom(m_points), 0);
            return true;
        }
        finish();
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
    } else if (m_tool == Tool::Revcloud && m_revSub == 30 && m_revPending) {
        out.push_back(m_revPending);
    } else if (m_tool == Tool::Revcloud && m_revMode == 1 && !m_points.empty()) {
        // Já mostra a nuvem que vai sair.
        std::vector<WorldPoint> pts = m_points;
        pts.push_back(c);
        if (pts.size() >= 3) {
            if (auto cl = cloudFrom(pts))
                out.push_back(cl);
        } else {
            out.push_back(std::make_shared<PolylineEntity>(pts, false));
        }
    } else if (m_tool == Tool::Revcloud && m_revMode == 3 && !m_points.empty()) {
        const double arc = revArcLength(0.0);
        std::vector<WorldPoint> pts = m_points;
        auto pl = std::make_shared<PolylineEntity>(pts, false);
        const double sign = 1.0;
        for (size_t i = 0; i + 1 < pts.size(); ++i)
            pl->setBulge(i, 0.6 * sign);
        (void)arc;
        out.push_back(pl);
    } else if (m_tool == Tool::Revcloud && m_revMode == 4 && m_step == 1 && !m_points.empty()) {
        std::vector<WorldPoint> pts = m_points;
        pts.push_back(c);
        out.push_back(std::make_shared<PolylineEntity>(pts, false));
    }
}
