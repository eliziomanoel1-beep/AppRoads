// Comandos de edição do AutoCAD: TRIM, EXTEND, OFFSET, FILLET, CHAMFER, ARRAY e STRETCH.
#include "ToolManager.h"

#include <QGuiApplication>

#include "Document.h"
#include "Modify.h"

#include <QLocale>

#include <cmath>

namespace {

bool number(const QString& text, double& value)
{
    bool ok = false;
    value = QLocale::c().toDouble(QString(text.trimmed()).replace(QLatin1Char(','), QLatin1Char('.')), &ok);
    return ok;
}

QString fmt(double v, int decimals = 4) { return QLocale().toString(v, 'f', decimals); }

bool isOption(const QString& upper, std::initializer_list<const char*> words)
{
    for (const char* w : words)
        if (upper == QLatin1String(w))
            return true;
    return false;
}

// Partes de "target" que somem quando ele vira "pieces" (TRIM e BREAK mostram isso em cinza).
template <class List>
std::vector<EntityPtr> removedParts(const Entity& target, const List& pieces, double viewScale)
{
    std::vector<EntityPtr> result;
    const double m_viewScale = viewScale;
    const auto& r = pieces;
    // O que sai = segmentos do objeto que não estão em nenhum pedaço que fica.
    std::vector<Segment> all, kept;
    target.segments(all, m_viewScale);
    for (const auto& piece : r)
        piece->segments(kept, m_viewScale);
    const double tol = 0.5 / std::max(m_viewScale, 1e-12);
    std::vector<WorldPoint> run;
    auto flush = [&] {
        if (run.size() >= 2) {
            auto pl = std::make_shared<PolylineEntity>(run, false);
            pl->props.color = Color::fromRgb(QColor(90, 90, 90));
            result.push_back(pl);
        }
        run.clear();
    };
    // Cada segmento perde só o trecho que não está coberto pelos pedaços que ficam
    // (uma linha cortada no meio mostra só o meio apagado, como no AutoCAD).
    for (const Segment& sg : all) {
        const WorldPoint d = sg.b - sg.a;
        const double len2 = d.x * d.x + d.y * d.y;
        if (len2 <= 0.0)
            continue;
        const double len = std::sqrt(len2);
        auto offLine = [&](const WorldPoint& q) {
            return std::abs((q.x - sg.a.x) * d.y - (q.y - sg.a.y) * d.x) / len;
        };
        std::vector<std::pair<double, double>> covered;
        for (const Segment& k : kept) {
            if (offLine(k.a) > tol || offLine(k.b) > tol)
                continue;
            double t0 = ((k.a.x - sg.a.x) * d.x + (k.a.y - sg.a.y) * d.y) / len2;
            double t1 = ((k.b.x - sg.a.x) * d.x + (k.b.y - sg.a.y) * d.y) / len2;
            if (t0 > t1)
                std::swap(t0, t1);
            t0 = std::max(t0, 0.0);
            t1 = std::min(t1, 1.0);
            if (t1 > t0)
                covered.push_back({t0, t1});
        }
        std::sort(covered.begin(), covered.end());
        const double eps = tol / len;
        double t = 0.0;
        auto removed = [&](double from, double to) {
            if (to - from <= eps)
                return;
            const WorldPoint p0 = sg.a + d * from, p1 = sg.a + d * to;
            if (!run.empty() && distance(run.back(), p0) > tol)
                flush();
            if (run.empty())
                run.push_back(p0);
            run.push_back(p1);
        };
        for (const auto& [c0, c1] : covered) {
            if (c0 > t + eps) {
                removed(t, c0);
                flush();
            }
            t = std::max(t, c1);
        }
        if (t < 1.0 - eps)
            removed(t, 1.0);
        else
            flush();
    }
    flush();
    return result;
}

} // namespace

bool ToolManager::wantsObjectPick() const
{
    if (!isActive() || m_selecting)
        return false;
    if (drawWantsObjectPick())
        return true;
    if (editPickStep() || dimPickStep() || mlPickStep() || tbPickStep() || gcPickStep() || msPickStep() || xcPickStep() || apPickStep() || soPickStep())
        return true;
    switch (m_tool) {
    case Tool::BAction: return m_actionKindSet && m_step == 1;
    case Tool::Trim:
    case Tool::Extend: return m_step == 0 && m_trimSub == 0 && !m_trimChoosingEdges;
    case Tool::Offset: return m_step == 1;
    case Tool::PickOne: return true;
    case Tool::Fillet:
    case Tool::Chamfer: return m_step == 0 || m_step == 1 || m_step == 8;
    case Tool::Stretch: return m_step == 0 || m_step == 1;
    case Tool::MatchProp: return true;
    default: return false;
    }
}

bool ToolManager::isValueStep() const
{
    if (!isActive() || m_selecting)
        return false;
    if (drawIsValueStep() || cvValueStep())
        return true;
    if (editValueStep() || dimValueStep() || mlValueStep() || tbValueStep() || gcValueStep() || msValueStep() || xcValueStep() || alValueStep() || apValueStep())
        return true;
    switch (m_tool) {
    case Tool::BParameter: return !m_paramKindSet;
    case Tool::BAction: return !m_actionKindSet || m_step == 4 || m_step == 5;
    case Tool::Fillet: return m_step == 5 || m_step == 7;
    case Tool::Chamfer: return m_step == 5 || m_step == 6 || m_step == 7 || m_step == 9 || m_step == 10 || m_step == 11;
    case Tool::Array: return m_step != 11;
    default: return false;
    }
}

quint64 ToolManager::pickAt(const WorldPoint& p) const
{
    if (m_picker)
        return m_picker(p);
    // Sem área de desenho (testes): o objeto mais perto, até 10 pixels.
    quint64 best = 0;
    double bestDist = 10.0 / std::max(m_viewScale, 1e-9);
    for (const auto& [id, e] : m_doc->entities()) {
        if (!m_doc->isSelectable(*e))
            continue;
        const double d = e->distanceTo(p, m_viewScale);
        if (d <= bestDist) {
            bestDist = d;
            best = id;
        }
    }
    return best;
}

void ToolManager::modifyBegin()
{
    m_firstId = 0;
    m_offsetSource = 0;
    m_offsetPre = 0;
    m_offsetMultiple = false;
    m_offsetCreated.clear();
    m_stepUndo.clear();
    m_cornerMultiple = false;
    m_cornerBack = 0;
    m_cornerCacheId = 0;
    if (m_tool == Tool::Fillet || m_tool == Tool::Chamfer)
        m_doc->clearSelection(); // FILLET/CHAMFER pedem os objetos um a um
    m_trimErase = false;
    m_trimEdges.clear();
    m_trimSub = 0;
    m_trimChoosingEdges = false;
    if (m_tool == Tool::Trim || m_tool == Tool::Extend) {
        emit message(trimSettingsText());
        // Objetos já selecionados viram as arestas de corte/limite (como no AutoCAD).
        if (!m_doc->selection().empty()) {
            m_trimEdges = m_doc->selection();
            m_doc->clearSelection();
            emit message((m_tool == Tool::Trim ? tr("Select cutting edges ...%n found", nullptr, int(m_trimEdges.size()))
                                               : tr("Select boundary edges ...%n found", nullptr, int(m_trimEdges.size()))));
        } else if (s_trimStandard) {
            trimBeginEdges();
        }
    }
    if (m_tool == Tool::Fillet)
        emit message(tr("Current settings: Mode = %1, Radius = %2")
                         .arg(m_cornerTrim ? tr("TRIM") : tr("NOTRIM"), fmt(m_filletRadius)));
    if (m_tool == Tool::Chamfer) {
        if (m_chamferByAngle)
            emit message(tr("(%1 mode) Current chamfer Length = %2, Angle = %3")
                             .arg(m_cornerTrim ? tr("TRIM") : tr("NOTRIM"), fmt(m_chamferLen), fmt(m_chamferAng)));
        else
            emit message(tr("(%1 mode) Current chamfer Dist1 = %2, Dist2 = %3")
                             .arg(m_cornerTrim ? tr("TRIM") : tr("NOTRIM"), fmt(m_chamferD1), fmt(m_chamferD2)));
    }
    if (m_tool == Tool::Offset) {
        // Seleção feita antes do comando: um objeto que dá para fazer paralela.
        if (m_doc->selection().size() == 1) {
            const quint64 id = *m_doc->selection().begin();
            if (const EntityPtr e = m_doc->entity(id); e && modify::offsetDistance(*e, WorldPoint{0.0, 0.0}) >= 0.0)
                m_offsetPre = id;
        }
        emit message(tr("Current settings: Erase source=%1  Layer=%2  OFFSETGAPTYPE=0")
                         .arg(m_offsetErase ? tr("Yes") : tr("No"), m_offsetLayerCurrent ? tr("Current") : tr("Source")));
    }
    if (blockBegin())
        return;
    if (m_tool == Tool::Viewport)
        m_vpClipTarget = 0;
    if (m_tool == Tool::Viewport && m_doc->editSpace() == 0) {
        emit message(m_doc->currentSpace() == 0
                         ? tr("Viewports are created on a layout. Click a layout tab (Layout1) first.")
                         : tr("Double-click outside the viewport to return to the sheet first."));
        m_tool = Tool::None;
        return;
    }
    if (m_tool == Tool::Array && m_arrayRowSpacing == 0.0) {
        // Espaçamento sugerido: o tamanho da seleção mais metade (como o AutoCAD).
        Box box;
        for (quint64 id : m_doc->selection())
            if (const EntityPtr e = m_doc->entity(id))
                box.add(e->bounds(m_viewScale));
        if (box.valid()) {
            m_arrayRowSpacing = std::max(box.maxY - box.minY, 1.0) * 1.5;
            m_arrayColumnSpacing = std::max(box.maxX - box.minX, 1.0) * 1.5;
        } else {
            m_arrayRowSpacing = m_arrayColumnSpacing = 10.0;
        }
    }
}

void ToolManager::offsetDistanceSet()
{
    // Com o objeto já selecionado antes do comando, vai direto para o lado.
    if (m_offsetPre && m_doc->entity(m_offsetPre)) {
        m_offsetSource = m_offsetPre;
        m_offsetPre = 0;
        m_doc->clearSelection();
        m_step = 2;
    } else {
        m_offsetPre = 0;
        m_step = 1;
    }
    prompt();
}

bool ToolManager::modifyPrompt(QString& text) const
{
    if (blockPrompt(text))
        return true;
    switch (m_tool) {
    case Tool::Trim:
    case Tool::Extend: {
        const bool trim = m_tool == Tool::Trim;
        const bool undo = !m_stepUndo.empty();
        if (m_trimChoosingEdges)
            text = trim ? tr("Select cutting edges ...\nSelect objects or <select all>:")
                        : tr("Select boundary edges ...\nSelect objects or <select all>:");
        else if (m_trimErase)
            text = tr("Select objects to erase or <exit>:");
        else if (m_trimSub == 1)
            text = tr("Enter a trim mode option [Quick/Standard] <%1>:").arg(s_trimStandard ? tr("Standard") : tr("Quick"));
        else if (m_trimSub == 2)
            text = tr("Enter a projection option [None/Ucs/View] <%1>:")
                       .arg(s_trimProjection == 0 ? tr("None") : s_trimProjection == 2 ? tr("View") : tr("Ucs"));
        else if (m_trimSub == 3)
            text = tr("Enter an implied edge extension mode [Extend/No extend] <%1>:")
                       .arg(s_trimEdgeExtend ? tr("Extend") : tr("No extend"));
        else if (m_trimSub == 10)
            text = m_points.size() < 2 ? tr("Specify next fence point or [Undo]:")
                                       : tr("Specify next fence point or [Undo] (Enter = done):");
        else if (m_trimSub == 20)
            text = tr("Specify first corner:");
        else if (m_trimSub == 21)
            text = tr("Specify opposite corner:");
        else if (!s_trimStandard)
            text = trim ? (undo ? tr("Select object to trim or shift-select to extend or [cuTting edges/Crossing/mOde/Project/eRase/Undo]:")
                                : tr("Select object to trim or shift-select to extend or [cuTting edges/Crossing/mOde/Project/eRase]:"))
                        : (undo ? tr("Select object to extend or shift-select to trim or [Boundary edges/Crossing/mOde/Project/Undo]:")
                                : tr("Select object to extend or shift-select to trim or [Boundary edges/Crossing/mOde/Project]:"));
        else
            text = trim ? (undo ? tr("Select object to trim or shift-select to extend or [cuTting edges/Fence/Crossing/mOde/Project/Edge/eRase/Undo]:")
                                : tr("Select object to trim or shift-select to extend or [cuTting edges/Fence/Crossing/mOde/Project/Edge/eRase]:"))
                        : (undo ? tr("Select object to extend or shift-select to trim or [Boundary edges/Fence/Crossing/mOde/Project/Edge/Undo]:")
                                : tr("Select object to extend or shift-select to trim or [Boundary edges/Fence/Crossing/mOde/Project/Edge]:"));
        return true;
    }
    case Tool::Offset:
        if (m_step == 0)
            text = tr("Specify offset distance or [Through/Erase/Layer] <%1>:")
                       .arg(m_offsetDistance < 0.0 ? tr("Through") : fmt(m_offsetDistance));
        else if (m_step == 10)
            text = tr("Specify second point:");
        else if (m_step == 20)
            text = tr("Erase source object after offsetting? [Yes/No] <%1>:").arg(m_offsetErase ? tr("Yes") : tr("No"));
        else if (m_step == 21)
            text = tr("Enter layer option for offset objects [Current/Source] <%1>:")
                       .arg(m_offsetLayerCurrent ? tr("Current") : tr("Source"));
        else if (m_step == 1)
            text = tr("Select object to offset or [Exit/Undo] <Exit>:");
        else if (m_offsetMultiple)
            text = m_offsetDistance < 0.0 ? tr("Specify through point or [Exit/Undo] <next object>:")
                                          : tr("Specify point on side to offset or [Exit/Undo] <next object>:");
        else
            text = m_offsetDistance < 0.0 ? tr("Specify through point or [Exit/Multiple/Undo] <Exit>:")
                                          : tr("Specify point on side to offset or [Exit/Multiple/Undo] <Exit>:");
        return true;
    case Tool::Fillet:
        if (m_step == 0)
            text = tr("Select first object or [Undo/Polyline/Radius/Trim/Multiple]:");
        else if (m_step == 1)
            text = tr("Select second object or shift-select to apply corner or [Radius]:");
        else if (m_step == 8)
            text = tr("Select 2D polyline or [Radius]:");
        else if (m_step == 7)
            text = tr("Enter Trim mode option [Trim/No trim] <%1>:").arg(m_cornerTrim ? tr("Trim") : tr("No trim"));
        else
            text = tr("Specify fillet radius <%1>:").arg(fmt(m_filletRadius));
        return true;
    case Tool::Chamfer:
        if (m_step == 0)
            text = tr("Select first line or [Undo/Polyline/Distance/Angle/Trim/mEthod/Multiple]:");
        else if (m_step == 1)
            text = tr("Select second line or shift-select to apply corner or [Distance/Angle/Method]:");
        else if (m_step == 8)
            text = tr("Select 2D polyline or [Distance/Angle/Method]:");
        else if (m_step == 9)
            text = tr("Specify chamfer length on the first line <%1>:").arg(fmt(m_chamferLen));
        else if (m_step == 10)
            text = tr("Specify chamfer angle from the first line <%1>:").arg(fmt(m_chamferAng));
        else if (m_step == 11)
            text = tr("Enter trim method [Distance/Angle] <%1>:").arg(m_chamferByAngle ? tr("Angle") : tr("Distance"));
        else if (m_step == 7)
            text = tr("Enter Trim mode option [Trim/No trim] <%1>:").arg(m_cornerTrim ? tr("Trim") : tr("No trim"));
        else if (m_step == 5)
            text = tr("Specify first chamfer distance <%1>:").arg(fmt(m_chamferD1));
        else
            text = tr("Specify second chamfer distance <%1>:").arg(fmt(m_chamferD1));
        return true;
    case Tool::Array:
        switch (m_step) {
        case 0: text = tr("Enter array type [Rectangular/Polar] <%1>:").arg(m_arrayPolar ? QStringLiteral("P") : QStringLiteral("R")); break;
        case 1: text = tr("Enter the number of rows (---) <%1>:").arg(m_arrayRows); break;
        case 2: text = tr("Enter the number of columns (|||) <%1>:").arg(m_arrayColumns); break;
        case 3: text = tr("Enter the distance between rows (negative = down) <%1>:").arg(fmt(m_arrayRowSpacing)); break;
        case 4: text = tr("Specify the distance between columns (negative = left) <%1>:").arg(fmt(m_arrayColumnSpacing)); break;
        case 11: text = tr("Specify center point of array:"); break;
        case 12: text = tr("Enter the number of items in the array <%1>:").arg(m_arrayItems); break;
        case 13: text = tr("Specify the angle to fill (+ = counterclockwise, - = clockwise) <%1>:").arg(fmt(m_arrayFill, 2)); break;
        default: text = tr("Rotate arrayed objects? [Yes/No] <Y>:"); break;
        }
        return true;
    case Tool::Viewport:
        text = m_step == 0    ? tr("Specify first corner of viewport or [Polygonal/Object]:")
               : m_step == 20 ? (m_points.empty() ? tr("Specify start point of the polygonal viewport:")
                                                  : tr("Specify next point or [Close] (Enter = close):"))
               : m_step == 30 && m_vpClipTarget ? tr("Select clipping object or [Polygonal/Delete] <Polygonal>:")
               : m_step == 30 ? tr("Select a closed polyline or circle to become the viewport:")
                              : tr("Specify opposite corner:");
        return true;
    case Tool::PickPoints:
        text = m_step < m_pickPrompts.size() ? m_pickPrompts[m_step] : tr("Specify point:");
        return true;
    case Tool::PickWindow:
        text = m_step == 0 ? tr("Specify first corner of the plot window:") : tr("Specify opposite corner:");
        return true;
    case Tool::Stretch:
        if (m_step == 0)
            text = tr("Select objects to stretch by crossing window. Specify first corner:");
        else if (m_step == 1)
            text = tr("Specify opposite corner:");
        else if (m_step == 2)
            text = tr("Specify base point:");
        else
            text = tr("Specify second point:");
        return true;
    default:
        return false;
    }
}

// ---------------------------------------------------------------- cliques

bool ToolManager::modifyPointPicked(const WorldPoint& p)
{
    if (blockPointPicked(p))
        return true;
    switch (m_tool) {
    case Tool::Trim:
    case Tool::Extend:
        if (m_trimSub == 10) { // cerca
            m_points.push_back(p);
            prompt();
            emit previewChanged();
            return true;
        }
        if (m_trimSub == 20) {
            m_points = {p};
            m_trimSub = 21;
            prompt();
            return true;
        }
        if (m_trimSub == 21) {
            const Box box = Box::fromCorners(m_points.front(), p);
            m_points.clear();
            m_trimSub = 0;
            trimCrossing(box);
            prompt();
            emit previewChanged();
            return true;
        }
        trimOrExtendAt(p);
        prompt();
        return true;

    case Tool::Offset:
        if (m_step == 0) { // distância por dois pontos
            m_points = {p};
            m_step = 10;
        } else if (m_step == 10) {
            const double d = distance(m_points.front(), p);
            m_points.clear();
            if (d > 0.0) {
                m_offsetDistance = d;
                offsetDistanceSet();
            }
        } else if (m_step == 20 || m_step == 21) {
            // esperando Sim/Não ou Atual/Original: clique não vale
        } else if (m_step == 1) {
            const quint64 id = pickAt(p);
            const EntityPtr e = id ? m_doc->entity(id) : nullptr;
            if (!e) {
                emit message(tr("No object found there."));
            } else if (modify::offsetDistance(*e, p) < 0.0) {
                emit message(tr("Cannot offset that object (use lines, polylines, circles or arcs)."));
            } else {
                m_offsetSource = id;
                m_step = 2;
            }
        } else {
            const EntityPtr e = m_doc->entity(m_offsetSource);
            bool keep = false;
            if (e) {
                const double d = m_offsetDistance < 0.0 ? modify::offsetDistance(*e, p) : m_offsetDistance;
                if (auto copy = modify::offset(*e, d, p)) {
                    if (m_offsetLayerCurrent)
                        copy->props.layer = m_doc->currentProps().layer;
                    for (quint64 nid : m_doc->addEntities({copy}, tr("Offset")))
                        m_offsetCreated.push_back(nid);
                    if (m_offsetErase && !m_offsetMultiple)
                        m_doc->removeEntities({m_offsetSource}, tr("Offset"));
                    keep = m_offsetMultiple;
                } else {
                    emit message(tr("Cannot offset to that side (distance too large or point on the object)."));
                    keep = true;
                }
            }
            if (!keep) {
                m_offsetSource = 0;
                m_step = 1;
            }
        }
        prompt();
        return true;

    case Tool::Fillet:
    case Tool::Chamfer: {
        const quint64 id = pickAt(p);
        if (!id) {
            emit message(tr("No object found there."));
            prompt();
            return true;
        }
        if (m_step == 8) {
            applyCornerPolyline(id);
            return true;
        }
        if (m_step == 0) {
            m_firstId = id;
            m_firstPick = p;
            m_step = 1;
            m_doc->clearSelection();
            m_doc->select({id}); // o primeiro objeto fica destacado
            prompt();
            return true;
        }
        applyCorner(id, p);
        return true;
    }

    case Tool::Array:
        if (m_step == 11) {
            m_points = {p};
            m_step = 12;
            prompt();
        }
        return true;

    case Tool::PickPoints: {
        m_points.push_back(p);
        if (++m_step < m_pickPrompts.size()) {
            prompt();
            return true;
        }
        auto done = std::move(m_pointsDone);
        const std::vector<WorldPoint> pts = m_points;
        finish();
        if (done)
            done(pts);
        return true;
    }
    case Tool::PickWindow: {
        if (m_step == 0) {
            m_points = {p};
            m_step = 1;
            prompt();
            return true;
        }
        auto done = std::move(m_windowDone);
        const WorldPoint first = m_points.front();
        finish();
        if (done)
            done(first, p);
        return true;
    }
    case Tool::Viewport: {
        if (m_step == 0) {
            m_points = {p};
            m_step = 1;
            prompt();
            return true;
        }
        if (m_step == 20) { // poligonal: junta os pontos
            m_points.push_back(p);
            prompt();
            return true;
        }
        if (m_step == 30) { // a partir de um objeto fechado
            const quint64 id = pickAt(p);
            const EntityPtr e = id ? m_doc->entity(id) : nullptr;
            std::vector<WorldPoint> loop;
            if (e && e->type() == EntityType::Polyline) {
                const PolylineEntity pl = static_cast<const PolylineEntity&>(*e).flattened();
                if (pl.closed || (pl.points.size() > 3 && distance(pl.points.front(), pl.points.back()) < 1e-9))
                    loop = pl.points;
            } else if (e && e->type() == EntityType::Circle) {
                const auto& c = static_cast<const CircleEntity&>(*e);
                for (int i = 0; i < 72; ++i)
                    loop.push_back(c.center + WorldPoint{c.radius * std::cos(i * kPi / 36.0), c.radius * std::sin(i * kPi / 36.0)});
            }
            if (loop.size() < 3) {
                emit message(tr("That is not a closed polyline or circle."));
                return true;
            }
            createViewport(loop);
            return true;
        }
        const Box b = Box::fromCorners(m_points.front(), p);
        createViewport({{b.minX, b.minY}, {b.maxX, b.minY}, {b.maxX, b.maxY}, {b.minX, b.maxY}}, false);
        return true;
    }

    case Tool::Stretch:
        m_points.push_back(p);
        if (m_step < 3) {
            ++m_step;
            prompt();
        } else {
            commitStretch(p);
        }
        return true;

    default:
        return false;
    }
}

std::map<quint64, EntityPtr> ToolManager::snapshot(const std::vector<quint64>& ids) const
{
    std::map<quint64, EntityPtr> out;
    for (quint64 id : ids)
        out[id] = m_doc->entity(id);
    return out;
}

void ToolManager::recordStep(const std::map<quint64, EntityPtr>& before, const std::vector<quint64>& added)
{
    std::vector<EntityChange> inverse;
    for (const auto& [id, b] : before) {
        const EntityPtr now = m_doc->entity(id);
        if (now != b)
            inverse.push_back({id, now, b});
    }
    for (quint64 id : added)
        if (const EntityPtr now = m_doc->entity(id))
            inverse.push_back({id, now, nullptr});
    if (!inverse.empty())
        m_stepUndo.push_back(std::move(inverse));
}

bool ToolManager::undoStep()
{
    if (m_stepUndo.empty()) {
        emit message(tr("Everything has been undone."));
        return false;
    }
    m_doc->commit(std::move(m_stepUndo.back()), std::nullopt, tr("Undo"));
    m_stepUndo.pop_back();
    return true;
}

QString ToolManager::trimSettingsText() const
{
    return tr("Current settings: Projection=%1, Edge=%2, Mode=%3")
        .arg(s_trimProjection == 0 ? QStringLiteral("None") : s_trimProjection == 2 ? QStringLiteral("View") : QStringLiteral("UCS"),
             s_trimEdgeExtend && s_trimStandard ? QStringLiteral("Extend") : QStringLiteral("None"),
             s_trimStandard ? QStringLiteral("Standard") : QStringLiteral("Quick"));
}

void ToolManager::trimBeginEdges()
{
    m_trimChoosingEdges = true;
    m_selecting = true;
    m_doc->clearSelection();
}

std::vector<modify::Prim> ToolManager::trimEdgesFor(quint64 target, const Box& near, bool extend) const
{
    // Arestas: as escolhidas ou (modo Quick) todos os objetos visíveis. Para aparar só
    // interessam as que passam perto do objeto; para estender, todas.
    std::vector<modify::Prim> edges;
    auto use = [&](quint64 id, const Entity& e) {
        if (id == target || !m_doc->isVisible(e))
            return;
        if (!extend && near.valid()) {
            const Box b = e.bounds(m_viewScale);
            if (b.maxX < near.minX || b.minX > near.maxX || b.maxY < near.minY || b.minY > near.maxY)
                return;
        }
        const size_t first = edges.size();
        modify::primitives(e, edges, m_viewScale);
        // Edge = Extend: as arestas retas valem como se fossem prolongadas (aresta imaginária).
        if (s_trimEdgeExtend && s_trimStandard)
            for (size_t i = first; i < edges.size(); ++i)
                if (!edges[i].isArc) {
                    const WorldPoint d = edges[i].b - edges[i].a;
                    const double len = std::hypot(d.x, d.y);
                    if (len > 0.0) {
                        const WorldPoint u = d * (1e6 / len);
                        edges[i].a = edges[i].a - u;
                        edges[i].b = edges[i].b + u;
                    }
                }
    };
    if (!m_trimEdges.empty()) {
        for (quint64 id : m_trimEdges)
            if (const EntityPtr e = m_doc->entity(id))
                use(id, *e);
    } else {
        for (const auto& [id, e] : m_doc->entities())
            use(id, *e);
    }
    return edges;
}

void ToolManager::trimApplyAt(quint64 id, const WorldPoint& p, bool extend, std::vector<quint64>* touched)
{
    const EntityPtr target = m_doc->entity(id);
    if (!target)
        return;
    const auto before = snapshot({id});
    Box near = target->bounds(m_viewScale);
    if (extend) {
        auto result = modify::extend(*target, p, trimEdgesFor(id, near, true));
        if (!result) {
            emit message(tr("No boundary found in that direction."));
            return;
        }
        m_doc->replaceEntities({{id, result}}, tr("Extend"));
        recordStep(before, {});
        if (touched)
            touched->push_back(id);
        return;
    }
    const modify::TrimResult r = modify::trim(*target, p, trimEdgesFor(id, near, false));
    if (!r.ok) {
        emit message(r.error);
        return;
    }
    std::vector<EntityPtr> extra;
    for (size_t i = 1; i < r.pieces.size(); ++i)
        extra.push_back(r.pieces[i]);
    const auto added =
        m_doc->modifyEntities({{id, r.pieces.empty() ? nullptr : EntityPtr(r.pieces.front())}}, extra, tr("Trim"));
    recordStep(before, added);
    if (touched) {
        if (!r.pieces.empty())
            touched->push_back(id);
        touched->insert(touched->end(), added.begin(), added.end());
    }
}

void ToolManager::trimOrExtendAt(const WorldPoint& p)
{
    const quint64 id = pickAt(p);
    const EntityPtr target = id ? m_doc->entity(id) : nullptr;
    if (!target) {
        // Clique no vazio: começa uma cerca (como no AutoCAD); cada clique é um ponto, Enter aplica.
        if (!m_trimErase) {
            m_points = {p};
            m_trimSub = 10;
        }
        return;
    }
    if (m_trimErase) {
        const auto before = snapshot({id});
        m_doc->removeEntities({id}, tr("Erase"));
        recordStep(before, {});
        return;
    }
    // Shift troca: no TRIM, Shift+clique estende; no EXTEND, Shift+clique apara.
    const bool shift = QGuiApplication::queryKeyboardModifiers() & Qt::ShiftModifier;
    const bool extend = (m_tool == Tool::Extend) != shift;
    trimApplyAt(id, p, extend);
}

// Pontos onde a cerca (ou a borda da janela) cruza cada objeto.
static void fenceHits(const Entity& e, const std::vector<WorldPoint>& fence, double scale, std::vector<WorldPoint>& out)
{
    std::vector<Segment> segs;
    e.segments(segs, scale);
    for (size_t i = 0; i + 1 < fence.size(); ++i) {
        const WorldPoint a = fence[i], b = fence[i + 1];
        for (const Segment& s : segs) {
            const WorldPoint r = b - a, q = s.b - s.a;
            const double den = r.x * q.y - r.y * q.x;
            if (std::abs(den) < 1e-15)
                continue;
            const WorldPoint w = s.a - a;
            const double t = (w.x * q.y - w.y * q.x) / den;
            const double u = (w.x * r.y - w.y * r.x) / den;
            if (t >= 0.0 && t <= 1.0 && u >= 0.0 && u <= 1.0)
                out.push_back(a + r * t);
        }
    }
}

void ToolManager::trimFence(const std::vector<WorldPoint>& fence)
{
    if (fence.size() < 2)
        return;
    // Primeiro acha todos os cruzamentos; depois apara/estende um a um (o objeto já cortado
    // é procurado de novo no ponto).
    std::vector<std::pair<quint64, WorldPoint>> hits;
    for (const auto& [id, e] : m_doc->entities()) {
        if (!m_doc->isSelectable(*e))
            continue;
        std::vector<WorldPoint> pts;
        fenceHits(*e, fence, m_viewScale, pts);
        for (const WorldPoint& p : pts)
            hits.emplace_back(id, p);
    }
    const bool extend = m_tool == Tool::Extend;
    int done = 0;
    for (const auto& [id, p] : hits) {
        quint64 target = m_doc->entity(id) ? id : 0;
        if (target) {
            // O pedaço deste objeto que passa pelo ponto (depois de cortes anteriores).
            if (m_doc->entity(id)->distanceTo(p, m_viewScale) > 1e-6)
                target = 0;
        }
        if (!target) {
            double best = 1e-6;
            for (const auto& [oid, oe] : m_doc->entities())
                if (m_doc->isSelectable(*oe))
                    if (const double d = oe->distanceTo(p, m_viewScale); d <= best) {
                        best = d;
                        target = oid;
                    }
        }
        if (!target)
            continue;
        const size_t before = m_stepUndo.size();
        trimApplyAt(target, p, extend);
        done += m_stepUndo.size() > before;
    }
    if (!done)
        emit message(tr("Nothing to trim or extend along the fence."));
}

void ToolManager::trimCrossing(const Box& box)
{
    // Crossing: cada objeto que cruza a janela é aparado/estendido no pedaço que está dentro dela.
    const std::vector<WorldPoint> sides = {{box.minX, box.minY}, {box.maxX, box.minY}, {box.maxX, box.maxY},
                                           {box.minX, box.maxY}, {box.minX, box.minY}};
    std::vector<std::pair<quint64, WorldPoint>> picks;
    for (const auto& [id, e] : m_doc->entities()) {
        if (!m_doc->isSelectable(*e) || !e->crossesBox(box, m_viewScale))
            continue;
        std::vector<Segment> segs;
        e->segments(segs, m_viewScale);
        for (const Segment& sg : segs) {
            // Recorta o trecho com a janela (Liang-Barsky) e usa o meio do que ficou dentro.
            double t0 = 0.0, t1 = 1.0;
            const WorldPoint d = sg.b - sg.a;
            const double p[4] = {-d.x, d.x, -d.y, d.y};
            const double q[4] = {sg.a.x - box.minX, box.maxX - sg.a.x, sg.a.y - box.minY, box.maxY - sg.a.y};
            bool inside = true;
            for (int k = 0; k < 4 && inside; ++k) {
                if (std::abs(p[k]) < 1e-15) {
                    inside = q[k] >= 0.0;
                } else {
                    const double r = q[k] / p[k];
                    if (p[k] < 0.0)
                        t0 = std::max(t0, r);
                    else
                        t1 = std::min(t1, r);
                    inside = t0 <= t1;
                }
            }
            if (inside) {
                picks.emplace_back(id, sg.a + d * ((t0 + t1) / 2.0));
                break;
            }
        }
    }
    (void)sides;
    for (const auto& [id, p] : picks)
        if (m_doc->entity(id))
            trimApplyAt(id, p, m_tool == Tool::Extend);
    if (picks.empty())
        emit message(tr("No objects cross the window."));
}

modify::CornerResult ToolManager::cornerResult(quint64 secondId, const WorldPoint& secondPick, bool zero) const
{
    modify::CornerResult r;
    const EntityPtr e1 = m_doc->entity(m_firstId);
    const EntityPtr e2 = m_doc->entity(secondId);
    if (!e1 || !e2) {
        r.error = tr("No object found there.");
        return r;
    }
    const bool same = m_firstId == secondId;
    if (same && e1->type() != EntityType::Polyline) {
        r.error = tr("Select two different objects.");
        return r;
    }
    // Shift no segundo objeto: canto vivo (raio / distância 0), como no AutoCAD.
    if (m_tool == Tool::Fillet)
        return modify::fillet(*e1, m_firstPick, *e2, secondPick, zero ? 0.0 : m_filletRadius, same, m_cornerTrim);
    if (zero)
        return modify::chamfer(*e1, m_firstPick, *e2, secondPick, 0.0, 0.0, same, m_cornerTrim);
    if (m_chamferByAngle)
        return modify::chamfer(*e1, m_firstPick, *e2, secondPick, m_chamferLen, 0.0, same, m_cornerTrim,
                               m_chamferAng * kPi / 180.0);
    return modify::chamfer(*e1, m_firstPick, *e2, secondPick, m_chamferD1, m_chamferD2, same, m_cornerTrim);
}

void ToolManager::applyCorner(quint64 secondId, const WorldPoint& secondPick)
{
    const bool zero = QGuiApplication::queryKeyboardModifiers() & Qt::ShiftModifier;
    const modify::CornerResult r = cornerResult(secondId, secondPick, zero);
    const bool isFillet = m_tool == Tool::Fillet;
    if (!r.ok) {
        emit message(r.error);
        m_step = 1; // como no AutoCAD: continua pedindo o segundo objeto
        prompt();
        return;
    }
    std::vector<std::pair<quint64, EntityPtr>> replace;
    if (r.removeSecond) {
        // Polilinha + linha/arco viraram uma polilinha só.
        const quint64 polyId = r.polyIsSecond ? secondId : m_firstId;
        replace.emplace_back(polyId, r.first);
        replace.emplace_back(r.polyIsSecond ? m_firstId : secondId, nullptr); // o outro entra na polilinha
    } else {
        if (r.first)
            replace.emplace_back(m_firstId, r.first);
        if (m_firstId != secondId && r.second)
            replace.emplace_back(secondId, r.second);
    }
    std::vector<EntityPtr> add;
    if (r.joint)
        add.push_back(r.joint);
    const auto before = snapshot({m_firstId, secondId});
    m_doc->clearSelection();
    const auto added = m_doc->modifyEntities(replace, add, isFillet ? tr("Fillet") : tr("Chamfer"));
    recordStep(before, added);
    m_cornerCacheId = 0;
    if (m_cornerMultiple) {
        m_firstId = 0;
        m_step = 0;
        prompt();
        return;
    }
    finish();
}

void ToolManager::applyCornerPolyline(quint64 id)
{
    const auto pl = std::dynamic_pointer_cast<const PolylineEntity>(m_doc->entity(id));
    if (!pl || pl->is3D()) {
        emit message(tr("Select a 2D polyline."));
        prompt();
        return;
    }
    const bool isFillet = m_tool == Tool::Fillet;
    int done = 0, tooShort = 0;
    const auto result = isFillet ? modify::cornerPolyline(*pl, true, m_filletRadius, 0.0, std::nullopt, done, tooShort)
                        : m_chamferByAngle
                            ? modify::cornerPolyline(*pl, false, m_chamferLen, 0.0, m_chamferAng * kPi / 180.0, done, tooShort)
                            : modify::cornerPolyline(*pl, false, m_chamferD1, m_chamferD2, std::nullopt, done, tooShort);
    if (result) {
        const auto before = snapshot({id});
        const auto added = m_doc->modifyEntities({{id, result}}, {}, isFillet ? tr("Fillet") : tr("Chamfer"));
        recordStep(before, added);
    }
    emit message(isFillet ? tr("%n line(s) were filleted", nullptr, done) : tr("%n line(s) were chamfered", nullptr, done));
    if (tooShort > 0)
        emit message(tr("%n were too short", nullptr, tooShort));
    if (m_cornerMultiple) {
        m_step = 0;
        prompt();
        return;
    }
    finish();
}

void ToolManager::cornerPreview(std::vector<EntityPtr>& out) const
{
    // Como no AutoCAD: passando o mouse no segundo objeto, aparece como vai ficar.
    if ((m_tool != Tool::Fillet && m_tool != Tool::Chamfer) || m_step != 1 || !m_firstId)
        return;
    const quint64 id = pickAt(m_cursor);
    if (!id) {
        m_cornerCacheId = 0;
        return;
    }
    const bool shift = QGuiApplication::queryKeyboardModifiers() & Qt::ShiftModifier;
    const double px = 3.0 / std::max(m_viewScale, 1e-12);
    if (id != m_cornerCacheId || shift != m_cornerCacheShift || distance(m_cursor, m_cornerCachePoint) > px) {
        m_cornerCacheId = id;
        m_cornerCacheShift = shift;
        m_cornerCachePoint = m_cursor;
        m_cornerCache.clear();
        const modify::CornerResult r = cornerResult(id, m_cursor, shift);
        if (r.ok) {
            for (const EntityPtr& e : {r.first, r.second, r.joint})
                if (e) {
                    auto c = e->clone();
                    c->props.color = Color::fromIndex(4);
                    m_cornerCache.push_back(c);
                }
        }
    }
    out.insert(out.end(), m_cornerCache.begin(), m_cornerCache.end());
}

// ---------------------------------------------------------------- texto digitado

bool ToolManager::modifyInput(const QString& text, const QString& upper)
{
    if (blockInput(text, upper))
        return true;
    double value = 0.0;
    const bool isNumber = number(text, value);
    if (m_tool == Tool::Viewport && m_step == 0) {
        if (isOption(upper, {"P", "POLYGONAL", "POLIGONAL"})) {
            m_points.clear();
            m_step = 20;
            prompt();
            return true;
        }
        if (isOption(upper, {"O", "OBJECT", "OBJETO"})) {
            m_step = 30;
            prompt();
            return true;
        }
    }
    if (m_tool == Tool::Viewport && m_step == 30 && m_vpClipTarget) {
        if (isOption(upper, {"P", "POLYGONAL", "POLIGONAL"})) {
            m_points.clear();
            m_step = 20;
            prompt();
            return true;
        }
        if (isOption(upper, {"D", "DELETE", "APAGAR"})) {
            if (const EntityPtr e = m_doc->entity(m_vpClipTarget); e && e->type() == EntityType::Viewport) {
                auto vp = std::static_pointer_cast<ViewportEntity>(e->clone());
                if (vp->clip.empty()) {
                    emit message(tr("The viewport has no clipping boundary."));
                } else {
                    vp->clip.clear();
                    m_doc->replaceEntities({{m_vpClipTarget, vp}}, tr("Viewport clip"));
                }
            }
            finish();
            return true;
        }
    }
    if (m_tool == Tool::Viewport && m_step == 20 && isOption(upper, {"C", "CLOSE", "FECHAR"})) {
        modifyEnter();
        return true;
    }
    switch (m_tool) {
    case Tool::Offset:
        if (m_step == 0) {
            if (isOption(upper, {"T", "THROUGH", "A", "ATRAVES", "ATRAVÉS"})) {
                m_offsetDistance = -1.0;
                offsetDistanceSet();
                return true;
            }
            if (isOption(upper, {"E", "ERASE", "APAGAR"})) {
                m_step = 20;
                prompt();
                return true;
            }
            if (isOption(upper, {"L", "LAYER"})) {
                m_step = 21;
                prompt();
                return true;
            }
            if (isNumber) {
                if (value > 0.0) {
                    m_offsetDistance = value;
                    offsetDistanceSet();
                } else {
                    emit message(tr("The distance must be greater than zero."));
                    prompt();
                }
                return true;
            }
        } else if (m_step == 20) {
            const bool yes = isOption(upper, {"Y", "YES", "S", "SIM"});
            if (!yes && !isOption(upper, {"N", "NO", "NAO", "NÃO"}))
                return false;
            m_offsetErase = yes;
            m_step = 0;
            prompt();
            return true;
        } else if (m_step == 21) {
            const bool cur = isOption(upper, {"C", "CURRENT", "ATUAL"});
            if (!cur && !isOption(upper, {"S", "SOURCE", "O", "ORIGINAL", "ORIGEM"}))
                return false;
            m_offsetLayerCurrent = cur;
            m_step = 0;
            prompt();
            return true;
        } else if (m_step == 1 || m_step == 2) {
            if (isOption(upper, {"E", "EXIT", "SAIR"})) {
                finish();
                return true;
            }
            if (isOption(upper, {"U", "UNDO", "DESFAZER"})) {
                if (m_offsetCreated.empty()) {
                    emit message(tr("Nothing to undo."));
                } else {
                    m_doc->removeEntities({m_offsetCreated.back()}, tr("Offset"));
                    m_offsetCreated.pop_back();
                }
                prompt();
                return true;
            }
            if (m_step == 2 && isOption(upper, {"M", "MULTIPLE", "MULTIPLO", "MÚLTIPLO"})) {
                m_offsetMultiple = true;
                prompt();
                return true;
            }
        }
        return false;

    case Tool::Trim:
    case Tool::Extend: {
        if (m_trimSub == 1) {
            if (isOption(upper, {"Q", "QUICK", "RAPIDO", "RÁPIDO"}))
                s_trimStandard = false;
            else if (isOption(upper, {"S", "STANDARD", "PADRAO", "PADRÃO"}))
                s_trimStandard = true;
            else
                return false;
            m_trimSub = 0;
            m_trimEdges.clear();
            emit message(trimSettingsText());
            if (s_trimStandard)
                trimBeginEdges();
            prompt();
            return true;
        }
        if (m_trimSub == 2) {
            if (isOption(upper, {"N", "NONE", "NENHUMA"}))
                s_trimProjection = 0;
            else if (isOption(upper, {"U", "UCS"}))
                s_trimProjection = 1;
            else if (isOption(upper, {"V", "VIEW", "VISTA"}))
                s_trimProjection = 2;
            else
                return false;
            m_trimSub = 0;
            prompt();
            return true;
        }
        if (m_trimSub == 3) {
            if (isOption(upper, {"E", "EXTEND", "ESTENDER"}))
                s_trimEdgeExtend = true;
            else if (isOption(upper, {"N", "NO", "NO EXTEND", "NAO", "NÃO"}))
                s_trimEdgeExtend = false;
            else
                return false;
            m_trimSub = 0;
            prompt();
            return true;
        }
        if (m_trimSub == 10) {
            if (isOption(upper, {"U", "UNDO", "DESFAZER"}) && !m_points.empty()) {
                m_points.pop_back();
                if (m_points.empty())
                    m_trimSub = 0;
                prompt();
                emit previewChanged();
                return true;
            }
            return false;
        }
        if (m_trimSub != 0)
            return false;
        const bool trim = m_tool == Tool::Trim;
        if ((trim && isOption(upper, {"T", "CUTTING EDGES", "CUTTING", "ARESTAS"}))
            || (!trim && isOption(upper, {"B", "BOUNDARY EDGES", "BOUNDARY", "LIMITES"}))) {
            trimBeginEdges();
            prompt();
            return true;
        }
        if (isOption(upper, {"C", "CROSSING", "CRUZANDO"})) {
            m_trimSub = 20;
            prompt();
            return true;
        }
        if (isOption(upper, {"O", "MODE", "MODO"})) {
            m_trimSub = 1;
            prompt();
            return true;
        }
        if (isOption(upper, {"P", "PROJECT", "PROJETAR"})) {
            m_trimSub = 2;
            prompt();
            return true;
        }
        if (s_trimStandard && isOption(upper, {"E", "EDGE", "ARESTA"})) {
            m_trimSub = 3;
            prompt();
            return true;
        }
        if (s_trimStandard && isOption(upper, {"F", "FENCE", "CERCA"})) {
            m_points.clear();
            m_trimSub = 10;
            emit message(tr("Specify first fence point:"));
            return true;
        }
        if (trim && isOption(upper, {"R", "ERASE", "APAGAR"})) {
            m_trimErase = true;
            prompt();
            return true;
        }
        if (isOption(upper, {"U", "UNDO", "DESFAZER"})) {
            if (!undoStep())
                emit message(tr("Everything has been undone."));
            prompt();
            return true;
        }
        return false;
    }

    case Tool::Fillet:
    case Tool::Chamfer: {
        const bool fil = m_tool == Tool::Fillet;
        const bool picking = m_step == 0 || m_step == 1 || m_step == 8;
        auto go = [&](int step) {
            if (picking)
                m_cornerBack = m_step;
            m_step = step;
            prompt();
            return true;
        };
        auto back = [&] {
            m_step = m_cornerBack;
            prompt();
            return true;
        };
        if (m_step == 0 && isOption(upper, {"U", "UNDO", "DESFAZER"})) {
            undoStep();
            prompt();
            return true;
        }
        if (m_step == 0 && isOption(upper, {"P", "POLYLINE", "POLILINHA"}))
            return go(8);
        if (m_step == 0 && isOption(upper, {"T", "TRIM", "APARAR"}))
            return go(7);
        if (m_step == 0 && isOption(upper, {"M", "MULTIPLE", "MULTIPLO", "MÚLTIPLO"})) {
            m_cornerMultiple = true;
            prompt();
            return true;
        }
        if (m_step == 7) {
            if (isOption(upper, {"T", "TRIM", "APARAR"}))
                m_cornerTrim = true;
            else if (isOption(upper, {"N", "NO", "NOTRIM", "NO TRIM", "NAO", "NÃO"}))
                m_cornerTrim = false;
            else
                return false;
            return back();
        }
        if (fil) {
            if (picking && isOption(upper, {"R", "RADIUS", "RAIO"}))
                return go(5);
            if (m_step == 5) {
                if (!isNumber)
                    return emit message(tr("Enter a number.")), true;
                if (value < 0.0) {
                    emit message(tr("The radius cannot be negative."));
                    prompt();
                    return true;
                }
                m_filletRadius = value;
                return back();
            }
            return false;
        }
        if (picking && isOption(upper, {"D", "DISTANCE", "DISTANCIA", "DISTÂNCIA"})) {
            m_chamferByAngle = false;
            return go(5);
        }
        if (picking && isOption(upper, {"A", "ANGLE", "ANGULO", "ÂNGULO"})) {
            m_chamferByAngle = true;
            return go(9);
        }
        if (picking && isOption(upper, {"E", "METHOD", "METODO", "MÉTODO"}))
            return go(11);
        if (m_step == 11) {
            if (isOption(upper, {"D", "DISTANCE", "DISTANCIA", "DISTÂNCIA"}))
                m_chamferByAngle = false;
            else if (isOption(upper, {"A", "ANGLE", "ANGULO", "ÂNGULO"}))
                m_chamferByAngle = true;
            else
                return false;
            return back();
        }
        if (m_step == 5 || m_step == 6 || m_step == 9 || m_step == 10) {
            if (!isNumber)
                return emit message(tr("Enter a number.")), true;
            if (value < 0.0 || (m_step == 10 && value >= 180.0)) {
                emit message(m_step == 10 ? tr("The angle must be between 0 and 180.") : tr("The distance cannot be negative."));
                prompt();
                return true;
            }
            if (m_step == 5) {
                m_chamferD1 = value;
                m_step = 6;
                prompt();
                return true;
            }
            if (m_step == 9) {
                m_chamferLen = value;
                m_step = 10;
                prompt();
                return true;
            }
            if (m_step == 6)
                m_chamferD2 = value;
            else
                m_chamferAng = value;
            return back();
        }
        return false;
    }

    case Tool::Array: {
        if (m_step == 0) {
            if (isOption(upper, {"R", "RECTANGULAR", "RETANGULAR"})) {
                m_arrayPolar = false;
                m_step = 1;
            } else if (isOption(upper, {"P", "POLAR"})) {
                m_arrayPolar = true;
                m_step = 11;
            } else {
                emit message(tr("Type R (rectangular) or P (polar)."));
            }
            prompt();
            return true;
        }
        if (m_step == 14) {
            if (isOption(upper, {"Y", "YES", "S", "SIM"}) || isOption(upper, {"N", "NO", "NAO", "NÃO"})) {
                m_points.push_back(m_points.front()); // 2 pontos = girar; 3 = não girar
                if (upper.startsWith(QLatin1Char('N')))
                    m_points.push_back(m_points.front());
                commitArray();
                return true;
            }
            emit message(tr("Type Y (yes) or N (no)."));
            prompt();
            return true;
        }
        if (m_step == 11)
            return false; // ponto digitado: segue o fluxo normal
        if (!isNumber) {
            emit message(tr("Enter a number."));
            prompt();
            return true;
        }
        switch (m_step) {
        case 1:
        case 2: {
            const int n = int(std::lround(value));
            if (n < 1 || n > 10000) {
                emit message(tr("Use 1 to 10000."));
            } else if (m_step == 1) {
                m_arrayRows = n;
                m_step = 2;
            } else {
                m_arrayColumns = n;
                m_step = m_arrayRows > 1 ? 3 : 4;
            }
            break;
        }
        case 3:
            m_arrayRowSpacing = value;
            m_step = 4;
            break;
        case 4:
            m_arrayColumnSpacing = value;
            commitArray();
            return true;
        case 12: {
            const int n = int(std::lround(value));
            if (n < 2 || n > 10000)
                emit message(tr("Use 2 to 10000."));
            else {
                m_arrayItems = n;
                m_step = 13;
            }
            break;
        }
        case 13:
            if (value == 0.0 || std::abs(value) > 360.0)
                emit message(tr("Use an angle between -360 and 360 (not 0)."));
            else {
                m_arrayFill = value;
                m_step = 14;
            }
            break;
        default:
            break;
        }
        prompt();
        return true;
    }

    default:
        return false;
    }
}

bool ToolManager::modifyEnter()
{
    if (blockEnter())
        return true;
    if (m_tool == Tool::Viewport && m_step == 30 && m_vpClipTarget) {
        m_points.clear();
        m_step = 20; // <Polygonal>
        prompt();
        return true;
    }
    if (m_tool == Tool::Viewport && m_step == 20) {
        if (m_points.size() < 3) {
            emit message(tr("The polygonal viewport needs at least 3 points."));
            return true;
        }
        createViewport(m_points);
        return true;
    }
    if ((m_tool == Tool::Trim || m_tool == Tool::Extend) && m_trimErase) {
        m_trimErase = false; // volta a aparar/estender
        prompt();
        return true;
    }
    if ((m_tool == Tool::Trim || m_tool == Tool::Extend) && m_trimSub == 10) {
        const std::vector<WorldPoint> fence = m_points;
        m_points.clear();
        m_trimSub = 0;
        trimFence(fence);
        prompt();
        emit previewChanged();
        return true;
    }
    if ((m_tool == Tool::Trim || m_tool == Tool::Extend) && m_trimSub != 0) {
        m_trimSub = 0; // Enter numa opção: fica o valor entre < >
        m_points.clear();
        prompt();
        return true;
    }
    switch (m_tool) {
    case Tool::Offset:
        if (m_step == 0) {
            offsetDistanceSet(); // mantém a distância atual (o valor entre < >)
            return true;
        }
        if (m_step == 20 || m_step == 21) {
            m_step = 0; // mantém a opção atual
            prompt();
            return true;
        }
        if (m_step == 2) {
            if (!m_offsetMultiple) {
                finish(); // <Sair>
                return true;
            }
            if (m_offsetErase && m_offsetSource)
                m_doc->removeEntities({m_offsetSource}, tr("Offset"));
            m_offsetMultiple = false;
            m_offsetSource = 0;
            m_step = 1;
            prompt();
            return true;
        }
        return false;
    case Tool::Fillet:
    case Tool::Chamfer:
        // Enter aceita o valor <padrão> e volta para onde estava.
        if (m_step == 7 || m_step == 11 || m_step == 10 || (m_step == 5 && m_tool == Tool::Fillet)) {
            m_step = m_cornerBack;
            prompt();
            return true;
        }
        if (m_step == 6) {
            m_chamferD2 = m_chamferD1; // segunda distância = primeira, como no AutoCAD
            m_step = m_cornerBack;
            prompt();
            return true;
        }
        if (m_step == 5 || m_step == 9) {
            m_step = m_step == 5 ? 6 : 10;
            prompt();
            return true;
        }
        if (m_step == 8) {
            m_step = 0;
            prompt();
            return true;
        }
        if (m_step == 1 || (m_step == 0 && m_cornerMultiple)) {
            m_doc->clearSelection(); // Enter: termina (tira o destaque do primeiro objeto)
            finish();
            return true;
        }
        return false;
    case Tool::Array:
        switch (m_step) {
        case 0: m_step = m_arrayPolar ? 11 : 1; break;
        case 1: m_step = 2; break;
        case 2: m_step = m_arrayRows > 1 ? 3 : 4; break;
        case 3: m_step = 4; break;
        case 4: commitArray(); return true;
        case 12: m_step = 13; break;
        case 13: m_step = 14; break;
        case 14:
            m_points.push_back(m_points.front());
            commitArray();
            return true;
        default: return false;
        }
        prompt();
        return true;
    default:
        return false;
    }
}

// ---------------------------------------------------------------- ARRAY e STRETCH

void ToolManager::commitArray()
{
    std::vector<EntityPtr> copies;
    std::vector<EntityPtr> sources;
    for (quint64 id : m_doc->selection())
        if (const EntityPtr e = m_doc->entity(id))
            sources.push_back(e);
    if (!m_arrayPolar) {
        for (int r = 0; r < m_arrayRows; ++r)
            for (int c = 0; c < m_arrayColumns; ++c) {
                if (r == 0 && c == 0)
                    continue;
                for (const EntityPtr& e : sources) {
                    auto copy = e->clone();
                    copy->move(c * m_arrayColumnSpacing, r * m_arrayRowSpacing);
                    copies.push_back(copy);
                }
            }
    } else if (!m_points.empty()) {
        // m_points: centro, e uma marca extra se respondeu "Não" para girar.
        const WorldPoint center = m_points.front();
        const bool rotateItems = m_points.size() < 3;
        const bool full = std::abs(std::abs(m_arrayFill) - 360.0) < 1e-9;
        const double step = (m_arrayFill * kPi / 180.0) / (full ? m_arrayItems : m_arrayItems - 1);
        Box box;
        for (const EntityPtr& e : sources)
            box.add(e->bounds(m_viewScale));
        const WorldPoint ref = box.valid() ? WorldPoint{(box.minX + box.maxX) / 2.0, (box.minY + box.maxY) / 2.0}
                                           : center;
        for (int i = 1; i < m_arrayItems; ++i) {
            const double a = step * i;
            for (const EntityPtr& e : sources) {
                auto copy = e->clone();
                if (rotateItems) {
                    copy->rotate(center, a);
                } else {
                    const WorldPoint moved = rotatePoint(ref, center, a);
                    copy->move(moved.x - ref.x, moved.y - ref.y);
                }
                copies.push_back(copy);
            }
        }
    }
    m_doc->addEntities(copies, tr("Array"));
    emit message(tr("%n copies created.", nullptr, int(copies.size())));
    m_doc->clearSelection();
    finish();
}

void ToolManager::commitStretch(const WorldPoint& to)
{
    if (m_points.size() < 3) {
        finish();
        return;
    }
    const Box window = Box::fromCorners(m_points[0], m_points[1]);
    const WorldPoint base = m_points[2];
    std::vector<std::pair<quint64, EntityPtr>> changes;
    for (const auto& [id, e] : m_doc->entities()) {
        if (!m_doc->isSelectable(*e))
            continue;
        if (auto s = modify::stretch(*e, window, to.x - base.x, to.y - base.y))
            changes.emplace_back(id, s);
    }
    m_doc->replaceEntities(changes, tr("Stretch"));
    emit message(tr("%n object(s) stretched.", nullptr, int(changes.size())));
    finish();
}

void ToolManager::modifyPreview(std::vector<EntityPtr>& out) const
{
    blockPreview(out);
    if (!isActive())
        return;
    cornerPreview(out);
    if ((m_tool == Tool::Trim || m_tool == Tool::Extend) && !m_selecting) {
        if (m_trimSub == 10 && !m_points.empty()) { // cerca
            std::vector<WorldPoint> pts = m_points;
            pts.push_back(m_cursor);
            auto f = std::make_shared<PolylineEntity>(pts, false);
            f->props.color = Color::fromIndex(3);
            out.push_back(f);
        } else if (m_trimSub == 21 && !m_points.empty()) {
            const WorldPoint a = m_points.front(), b = m_cursor;
            auto w = std::make_shared<PolylineEntity>(std::vector<WorldPoint>{a, {b.x, a.y}, b, {a.x, b.y}}, true);
            w->props.color = Color::fromIndex(3);
            w->props.linetype = QStringLiteral("DASHED");
            out.push_back(w);
        } else if (m_trimSub == 0 && !m_trimErase) {
            trimHoverPreview(out);
        }
        return;
    }
    if (m_tool == Tool::Break && (m_step == 1 || m_step == 3)) {
        // Como no AutoCAD: o trecho entre o primeiro ponto e o mouse aparece apagado (vai sair).
        if (const EntityPtr e = m_doc->entity(m_editId)) {
            const modify::TrimResult r = modify::breakAt(*e, m_breakFirst, m_cursor);
            if (r.ok)
                for (const EntityPtr& part : removedParts(*e, r.pieces, m_viewScale))
                    out.push_back(part);
        }
        return;
    }
    if (m_tool == Tool::Offset && m_step == 2) {
        if (const EntityPtr e = m_doc->entity(m_offsetSource)) {
            const double d = m_offsetDistance < 0.0 ? modify::offsetDistance(*e, m_cursor) : m_offsetDistance;
            if (auto copy = modify::offset(*e, d, m_cursor))
                out.push_back(copy);
        }
    } else if (m_tool == Tool::Viewport && m_step == 20 && !m_points.empty()) {
        std::vector<WorldPoint> pts = m_points;
        pts.push_back(m_cursor);
        out.push_back(std::make_shared<PolylineEntity>(pts, pts.size() >= 3));
    } else if (m_tool == Tool::PickPoints && !m_points.empty()) {
        out.push_back(std::make_shared<LineEntity>(m_points.back(), m_cursor));
    } else if (m_tool == Tool::Offset && m_step == 10 && !m_points.empty()) {
        out.push_back(std::make_shared<LineEntity>(m_points.front(), m_cursor));
    } else if ((m_tool == Tool::Stretch || m_tool == Tool::Viewport || m_tool == Tool::PickWindow) && m_step == 1
               && !m_points.empty()) {
        const WorldPoint a = m_points.front(), b = m_cursor;
        out.push_back(std::make_shared<PolylineEntity>(
            std::vector<WorldPoint>{a, {b.x, a.y}, b, {a.x, b.y}}, true));
    } else if (m_tool == Tool::Stretch && m_step == 3 && m_points.size() >= 3) {
        const Box window = Box::fromCorners(m_points[0], m_points[1]);
        const WorldPoint base = m_points[2];
        for (const auto& [id, e] : m_doc->entities())
            if (m_doc->isSelectable(*e))
                if (auto s = modify::stretch(*e, window, m_cursor.x - base.x, m_cursor.y - base.y))
                    out.push_back(s);
        out.push_back(std::make_shared<LineEntity>(base, m_cursor));
    }
}

void ToolManager::startViewportClip(quint64 viewportId)
{
    if (!start(QStringLiteral("MVIEW")))
        return;
    m_vpClipTarget = viewportId;
    m_points.clear();
    m_step = 30;
    prompt();
}

void ToolManager::createViewport(const std::vector<WorldPoint>& outline, bool polygonal)
{
    Box b;
    for (const WorldPoint& q : outline)
        b.add(q);
    const double w = b.maxX - b.minX, h = b.maxY - b.minY;
    if (!b.valid() || w <= 0.0 || h <= 0.0) {
        emit message(tr("The viewport needs a width and a height."));
        return;
    }
    if (m_vpClipTarget) { // VPCLIP: a viewport existente fica com este contorno
        if (const EntityPtr e = m_doc->entity(m_vpClipTarget); e && e->type() == EntityType::Viewport) {
            auto vp = std::static_pointer_cast<ViewportEntity>(e->clone());
            vp->setBox(b);
            vp->clip = outline;
            m_doc->replaceEntities({{m_vpClipTarget, vp}}, tr("Viewport clip"));
            emit message(tr("Viewport clipped."));
        }
        m_vpClipTarget = 0;
        finish();
        return;
    }
    // Mostra todo o Model, numa escala redonda.
    Box model;
    for (const auto& [id, e] : m_doc->entities())
        if (e->space == 0) {
            const Layer* l = m_doc->layer(e->props.layer);
            if (!l || l->visible())
                model.add(e->bounds(1.0));
        }
    WorldPoint view{0.0, 0.0};
    double scale = 1.0;
    if (model.valid()) {
        view = {(model.minX + model.maxX) / 2.0, (model.minY + model.maxY) / 2.0};
        scale = Document::standardScaleBelow(std::min(w / std::max(model.maxX - model.minX, 1e-6),
                                                      h / std::max(model.maxY - model.minY, 1e-6)) * 0.95);
    }
    auto vp = std::make_shared<ViewportEntity>(WorldPoint{(b.minX + b.maxX) / 2.0, (b.minY + b.maxY) / 2.0}, w, h,
                                               view, scale);
    if (polygonal)
        vp->clip = outline;
    m_doc->addNewEntities({vp}, tr("Viewport"));
    emit message(tr("Viewport created at 1:%1. Double-click inside it to adjust the view.")
                     .arg(QLocale().toString(vp->scaleDenominator(), 'g', 8)));
    finish();
}

void ToolManager::trimHoverPreview(std::vector<EntityPtr>& out) const
{
    // Como no AutoCAD: passando o mouse, o pedaço que vai sair fica apagado (cinza) e aparece
    // um X vermelho; no EXTEND (ou com Shift), aparece a extensão.
    const quint64 id = pickAt(m_cursor);
    const EntityPtr target = id ? m_doc->entity(id) : nullptr;
    if (!target)
        return;
    const bool shift = QGuiApplication::queryKeyboardModifiers() & Qt::ShiftModifier;
    const bool extend = (m_tool == Tool::Extend) != shift;
    // Guarda o último cálculo: o mesmo objeto e quase o mesmo ponto não recalculam.
    const double px = 3.0 / std::max(m_viewScale, 1e-12);
    const bool same = id == m_trimCacheId && extend == m_trimCacheExtend && m_doc->entity(id) == m_trimCacheTarget
                      && distance(m_cursor, m_trimCachePoint) < px;
    if (!same) {
        m_trimCacheId = id;
        m_trimCacheExtend = extend;
        m_trimCacheTarget = target;
        m_trimCachePoint = m_cursor;
        m_trimCache.clear();
        const Box near = target->bounds(m_viewScale);
        if (extend) {
            if (auto r = modify::extend(*target, m_cursor, trimEdgesFor(id, near, true)))
                m_trimCache.push_back(r);
        } else {
            const modify::TrimResult r = modify::trim(*target, m_cursor, trimEdgesFor(id, near, false));
            if (r.ok)
                m_trimCache = removedParts(*target, r.pieces, m_viewScale);
        }
    }
    out.insert(out.end(), m_trimCache.begin(), m_trimCache.end());
    if (!extend && !m_trimCache.empty()) {
        const double r = 5.0 / std::max(m_viewScale, 1e-12);
        auto x1 = std::make_shared<LineEntity>(m_cursor + WorldPoint{-r, -r}, m_cursor + WorldPoint{r, r});
        auto x2 = std::make_shared<LineEntity>(m_cursor + WorldPoint{-r, r}, m_cursor + WorldPoint{r, -r});
        x1->props.color = x2->props.color = Color::fromIndex(1);
        out.push_back(x1);
        out.push_back(x2);
    }
}
