// Comandos de edição do AutoCAD: TRIM, EXTEND, OFFSET, FILLET, CHAMFER, ARRAY e STRETCH.
#include "ToolManager.h"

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

} // namespace

bool ToolManager::wantsObjectPick() const
{
    if (!isActive() || m_selecting)
        return false;
    if (drawWantsObjectPick())
        return true;
    if (editPickStep() || dimPickStep() || mlPickStep() || tbPickStep() || gcPickStep())
        return true;
    switch (m_tool) {
    case Tool::BAction: return m_actionKindSet && m_step == 1;
    case Tool::Trim:
    case Tool::Extend: return m_step == 0;
    case Tool::Offset: return m_step == 1;
    case Tool::Fillet:
    case Tool::Chamfer: return m_step == 0 || m_step == 1;
    case Tool::Stretch: return m_step == 0 || m_step == 1;
    case Tool::MatchProp: return true;
    default: return false;
    }
}

bool ToolManager::isValueStep() const
{
    if (!isActive() || m_selecting)
        return false;
    if (drawIsValueStep())
        return true;
    if (editValueStep() || dimValueStep() || mlValueStep() || tbValueStep() || gcValueStep())
        return true;
    switch (m_tool) {
    case Tool::BParameter: return !m_paramKindSet;
    case Tool::BAction: return !m_actionKindSet || m_step == 4 || m_step == 5;
    case Tool::Fillet: return m_step == 5 || m_step == 7;
    case Tool::Chamfer: return m_step == 5 || m_step == 6 || m_step == 7;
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
    m_trimErase = false;
    if (m_tool == Tool::Trim || m_tool == Tool::Extend)
        emit message(tr("Current settings: Projection=UCS, Edge=None, Mode=Quick"));
    if (m_tool == Tool::Fillet)
        emit message(tr("Current settings: Mode = %1, Radius = %2")
                         .arg(m_cornerTrim ? tr("TRIM") : tr("NOTRIM"), fmt(m_filletRadius)));
    if (m_tool == Tool::Chamfer)
        emit message(tr("(%1 mode) Current chamfer Dist1 = %2, Dist2 = %3")
                         .arg(m_cornerTrim ? tr("TRIM") : tr("NOTRIM"), fmt(m_chamferD1), fmt(m_chamferD2)));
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
        text = m_trimErase ? tr("Select objects to erase (Enter = back to trim):")
                           : tr("Select object to trim or [eRase/Undo]:");
        return true;
    case Tool::Extend:
        text = m_trimErase ? tr("Select objects to erase (Enter = back to extend):")
                           : tr("Select object to extend or [eRase/Undo]:");
        return true;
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
            text = tr("Select first object or [Undo/Radius/Trim/Multiple]:");
        else if (m_step == 1)
            text = tr("Select second object:");
        else if (m_step == 7)
            text = tr("Enter Trim mode option [Trim/No trim] <%1>:").arg(m_cornerTrim ? tr("Trim") : tr("No trim"));
        else
            text = tr("Specify fillet radius <%1>:").arg(fmt(m_filletRadius));
        return true;
    case Tool::Chamfer:
        if (m_step == 0)
            text = tr("Select first line or [Undo/Distance/Trim/Multiple]:");
        else if (m_step == 1)
            text = tr("Select second line:");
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
        if (m_step == 0) {
            m_firstId = id;
            m_firstPick = p;
            m_step = 1;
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

void ToolManager::trimOrExtendAt(const WorldPoint& p)
{
    const quint64 id = pickAt(p);
    const EntityPtr target = id ? m_doc->entity(id) : nullptr;
    if (!target) {
        emit message(tr("No object found there."));
        return;
    }
    const auto before = snapshot({id});
    if (m_trimErase) {
        m_doc->removeEntities({id}, tr("Erase"));
        recordStep(before, {});
        return;
    }
    // Todos os outros objetos visíveis servem de aresta (modo rápido do AutoCAD).
    std::vector<modify::Prim> edges;
    for (const auto& [otherId, e] : m_doc->entities())
        if (otherId != id && m_doc->isVisible(*e))
            modify::primitives(*e, edges, m_viewScale);

    if (m_tool == Tool::Extend) {
        auto result = modify::extend(*target, p, edges);
        if (!result) {
            emit message(tr("No boundary found in that direction."));
            return;
        }
        m_doc->replaceEntities({{id, result}}, tr("Extend"));
        recordStep(before, {});
        return;
    }

    const modify::TrimResult r = modify::trim(*target, p, edges);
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
    if (r.pieces.empty())
        emit message(tr("No cutting edge crosses it: object erased."));
}

void ToolManager::applyCorner(quint64 secondId, const WorldPoint& secondPick)
{
    const EntityPtr e1 = m_doc->entity(m_firstId);
    const EntityPtr e2 = m_doc->entity(secondId);
    if (!e1 || !e2) {
        finish();
        return;
    }
    const bool same = m_firstId == secondId;
    if (same && e1->type() != EntityType::Polyline) {
        emit message(tr("Select two different objects."));
        m_step = 1;
        prompt();
        return;
    }
    const bool isFillet = m_tool == Tool::Fillet;
    const modify::CornerResult r =
        isFillet ? modify::fillet(*e1, m_firstPick, *e2, secondPick, m_filletRadius, same)
                 : modify::chamfer(*e1, m_firstPick, *e2, secondPick, m_chamferD1, m_chamferD2, same);
    if (!r.ok) {
        emit message(r.error);
        finish();
        return;
    }
    std::vector<std::pair<quint64, EntityPtr>> replace;
    // Sem aparar: os originais ficam como estão, só entra o arco/linha (a não ser numa polilinha).
    if (m_cornerTrim || same) {
        replace.emplace_back(m_firstId, r.first);
        if (!same && r.second)
            replace.emplace_back(secondId, r.second);
    }
    std::vector<EntityPtr> add;
    if (r.joint)
        add.push_back(r.joint);
    const auto before = snapshot({m_firstId, secondId});
    const auto added = m_doc->modifyEntities(replace, add, isFillet ? tr("Fillet") : tr("Chamfer"));
    recordStep(before, added);
    if (m_cornerMultiple) {
        m_firstId = 0;
        m_step = 0;
        prompt();
        return;
    }
    finish();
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
    case Tool::Extend:
        if (isOption(upper, {"R", "ERASE", "APAGAR"})) {
            m_trimErase = true;
            prompt();
            return true;
        }
        if (isOption(upper, {"U", "UNDO", "DESFAZER"})) {
            undoStep();
            prompt();
            return true;
        }
        return false;

    case Tool::Fillet:
    case Tool::Chamfer:
        if (m_step == 0 && isOption(upper, {"U", "UNDO", "DESFAZER"})) {
            undoStep();
            prompt();
            return true;
        }
        if (m_step == 0 && isOption(upper, {"T", "TRIM", "APARAR"})) {
            m_step = 7;
            prompt();
            return true;
        }
        if (m_step == 0 && isOption(upper, {"M", "MULTIPLE", "MULTIPLO", "MÚLTIPLO"})) {
            m_cornerMultiple = true;
            prompt();
            return true;
        }
        if (m_step == 7) {
            if (isOption(upper, {"T", "TRIM", "APARAR"}))
                m_cornerTrim = true;
            else if (isOption(upper, {"N", "NO", "NOTRIM", "NAO", "NÃO"}))
                m_cornerTrim = false;
            else
                return false;
            m_step = 0;
            prompt();
            return true;
        }
        if (m_tool == Tool::Chamfer)
            goto chamferOptions;
        if (m_step == 0 && isOption(upper, {"R", "RADIUS", "RAIO"})) {
            m_step = 5;
            prompt();
            return true;
        }
        if (m_step == 5 && isNumber) {
            if (value >= 0.0) {
                m_filletRadius = value;
                m_step = 0;
            } else {
                emit message(tr("The radius cannot be negative."));
            }
            prompt();
            return true;
        }
        return m_step == 5 ? (emit message(tr("Enter a number.")), true) : false;

    chamferOptions:
        if (m_step == 0 && isOption(upper, {"D", "DISTANCE", "DISTANCIA", "DISTÂNCIA"})) {
            m_step = 5;
            prompt();
            return true;
        }
        if ((m_step == 5 || m_step == 6) && isNumber) {
            if (value < 0.0) {
                emit message(tr("The distance cannot be negative."));
            } else if (m_step == 5) {
                m_chamferD1 = value;
                m_step = 6;
            } else {
                m_chamferD2 = value;
                m_step = 0;
            }
            prompt();
            return true;
        }
        return (m_step == 5 || m_step == 6) ? (emit message(tr("Enter a number.")), true) : false;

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
        if (m_step == 7) {
            m_step = 0;
            prompt();
            return true;
        }
        if (m_step == 0 && m_cornerMultiple) {
            finish();
            return true;
        }
        if (m_step == 5) {
            if (m_tool == Tool::Chamfer) {
                m_step = 6;
            } else {
                m_step = 0;
            }
            prompt();
            return true;
        }
        if (m_step == 6) {
            m_chamferD2 = m_chamferD1;
            m_step = 0;
            prompt();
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
