// Mais comandos do painel Modificar, como no CAD: BREAK, BREAKATPOINT, JOIN, LENGTHEN,
// REVERSE, PEDIT, OVERKILL, DRAWORDER, TEXTTOFRONT e SETBYLAYER.
#include "ToolManager.h"

#include "Document.h"
#include "Modify.h"
#include "Buffer.h"
#include "Entity.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLocale>

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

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
        if (upper == QString::fromUtf8(w))
            return true;
    return false;
}

} // namespace

bool ToolManager::editTool() const
{
    switch (m_tool) {
    case Tool::Break: case Tool::BreakAtPoint: case Tool::Join: case Tool::Lengthen: case Tool::Reverse:
    case Tool::Pedit: case Tool::Overkill: case Tool::Buffer: case Tool::DrawOrder: case Tool::SetByLayer: case Tool::TextToFront:
    case Tool::Region: case Tool::Helix: case Tool::LayMrg: case Tool::AttSync: case Tool::AttEdit:
    case Tool::ImageAttach:
        return true;
    default:
        return false;
    }
}

bool ToolManager::editPickStep() const
{
    switch (m_tool) {
    case Tool::Break:
    case Tool::BreakAtPoint: return m_step == 0;
    case Tool::Lengthen: return m_step == 0 || m_step == 5;
    case Tool::Pedit: return m_step == 0 || m_step == 3;
    case Tool::DrawOrder: return m_step == 1;
    case Tool::LayMrg: return m_step == 0 || m_step == 2;
    case Tool::AttSync: return m_step == 1;
    case Tool::AttEdit: return m_step == 0;
    default: return false;
    }
}

bool ToolManager::editValueStep() const
{
    switch (m_tool) {
    case Tool::Lengthen: return m_step >= 1 && m_step <= 3;
    case Tool::Pedit: return m_step == 1 || m_step == 2 || m_step == 4;
    case Tool::DrawOrder: return m_step == 0;
    case Tool::Buffer: return m_step == 0 || m_step == 1;
    case Tool::ImageAttach: return m_step == 0;
    default: return false;
    }
}

bool ToolManager::editPrompt(QString& text) const
{
    switch (m_tool) {
    case Tool::Break:
        text = m_step == 0 ? tr("Select object:")
               : m_step == 1 ? tr("Specify second break point or [First point]:")
               : m_step == 2 ? tr("Specify first break point:")
                             : tr("Specify second break point:");
        return true;
    case Tool::BreakAtPoint:
        text = m_step == 0 ? tr("Select object:") : tr("Specify break point:");
        return true;
    case Tool::Lengthen: {
        static const char* modes[] = {QT_TR_NOOP("DElta"), QT_TR_NOOP("Percent"), QT_TR_NOOP("Total"), QT_TR_NOOP("DYnamic")};
        switch (m_step) {
        case 0:
            text = tr("Select an object to measure or [DElta/Percent/Total/DYnamic] <%1>:").arg(tr(modes[m_lenMode]));
            break;
        case 1:
            text = m_lenAngle ? tr("Enter delta angle <%1>:").arg(fmt(m_lenAngleDeg))
                              : tr("Enter delta length or [Angle] <%1>:").arg(fmt(m_lenDelta));
            break;
        case 2: text = tr("Enter percentage of length <%1>:").arg(fmt(m_lenPercent)); break;
        case 3:
            text = m_lenAngle ? tr("Specify total angle <%1>:").arg(fmt(m_lenAngleDeg))
                              : tr("Specify total length or [Angle] <%1>:").arg(fmt(m_lenTotal));
            break;
        case 5: text = tr("Select an object to change or [Undo]:"); break;
        default: text = tr("Specify new end point:"); break;
        }
        return true;
    }
    case Tool::Pedit: {
        if (m_step == 0) {
            text = tr("Select polyline:");
        } else if (m_step == 1) {
            text = tr("Object selected is not a polyline. Do you want to turn it into one? <Y>");
        } else if (m_step == 3) {
            text = tr("Select objects to join (Enter = join):");
        } else if (m_step == 4) {
            text = tr("Specify new width for all segments:");
        } else {
            const EntityPtr e = m_doc->entity(m_editId);
            const bool closed = e && e->type() == EntityType::Polyline && static_cast<const PolylineEntity&>(*e).closed;
            text = closed ? tr("Enter an option [Open/Join/Width/Fit/Spline/Decurve/Reverse/Undo]:")
                          : tr("Enter an option [Close/Join/Width/Fit/Spline/Decurve/Reverse/Undo]:");
        }
        return true;
    }
    case Tool::Buffer: {
        static const char* caps[] = {QT_TR_NOOP("Round"), QT_TR_NOOP("Flat"), QT_TR_NOOP("Square")};
        static const char* joins[] = {QT_TR_NOOP("Round"), QT_TR_NOOP("Miter"), QT_TR_NOOP("Bevel")};
        switch (m_step) {
        case 0:
            text = tr("Specify buffer distance or [Segments/End cap/Join/Dissolve] <%1>:").arg(fmt(m_bufDist))
                   + QStringLiteral("  (%1, %2, %3, %4)")
                         .arg(tr("%n segment(s)", nullptr, m_bufSegs), tr(caps[m_bufCap]), tr(joins[m_bufJoin]),
                              m_bufDissolve ? tr("dissolved") : tr("not dissolved"));
            break;
        case 1: text = tr("Segments per quarter circle <%1>:").arg(m_bufSegs); break;
        case 2: text = tr("End cap style [Round/Flat/Square] <%1>:").arg(tr(caps[m_bufCap])); break;
        case 3: text = tr("Join style [Round/Miter/Bevel] <%1>:").arg(tr(joins[m_bufJoin])); break;
        default: text = tr("Dissolve result [Yes/No] <%1>:").arg(m_bufDissolve ? tr("Yes") : tr("No")); break;
        }
        return true;
    }
    case Tool::DrawOrder:
        text = m_step == 0 ? tr("Enter object ordering option [Above objects/Under objects/Front/Back] <Back>:")
                           : tr("Select reference object:");
        return true;
    case Tool::AttSync:
        switch (m_step) {
        case 0: text = tr("Enter an option [?/Name/Select] <Select>:"); break;
        case 1: text = tr("Select a block:"); break;
        case 2: text = tr("Enter name of block to sync:"); break;
        default: text = tr("ATTSYNC block %1? [Yes/No] <Yes>:").arg(m_syncBlock); break;
        }
        return true;
    case Tool::AttEdit:
        text = tr("Select a block:");
        return true;
    case Tool::ImageAttach:
        if (m_step == 0)
            text = tr("World file found (georeferenced image). Insert at its coordinates? [Yes/No] <Yes>:");
        else if (m_step == 1)
            text = tr("Specify insertion point <0,0>:");
        else
            text = tr("Specify scale factor (width) <%1>:").arg(fmt(m_imageScale));
        return true;
    case Tool::LayMrg:
        switch (m_step) {
        case 0: text = tr("Select object on layer to merge or [Name]:"); break;
        case 1: text = tr("Enter layer name(s) to merge (separate with commas):"); break;
        case 2: text = tr("Select object on target layer or [Name]:"); break;
        case 3: text = tr("Enter name of target layer:"); break;
        default:
            text = tr("******** WARNING ********\nYou are about to merge %n layer(s) into layer \"%1\".\nDo you wish to continue? [Yes/No] <No>:",
                      nullptr, int(m_mergeFrom.size())).arg(m_mergeTo);
            break;
        }
        return true;
    case Tool::Helix:
        if (m_step == 0)
            text = tr("Specify center point of base:");
        else if (m_step == 1)
            text = m_helixDiameter ? tr("Specify base diameter <%1>:").arg(fmt(m_helixBase * 2))
                                   : tr("Specify base radius or [Diameter] <%1>:").arg(fmt(m_helixBase));
        else if (m_step == 2)
            text = m_helixDiameter ? tr("Specify top diameter <%1>:").arg(fmt(m_helixTop * 2))
                                   : tr("Specify top radius or [Diameter] <%1>:").arg(fmt(m_helixTop));
        else if (m_step == 3)
            text = tr("Specify helix height or [Turns/tWist] <%1>:").arg(fmt(m_helixHeight));
        else if (m_step == 4)
            text = tr("Enter number of turns <%1>:").arg(fmt(m_helixTurns));
        else
            text = tr("Enter twist direction of helix [CW/CCW] <%1>:").arg(m_helixCCW ? QStringLiteral("CCW") : QStringLiteral("CW"));
        return true;
    default:
        return false;
    }
}

// Objetos selecionados (JOIN, REVERSE, OVERKILL...) ou que não pedem nada (TEXTTOFRONT).
bool ToolManager::editAfterSelection()
{
    if (!editTool())
        return false;
    const std::vector<quint64> sel(m_doc->selection().begin(), m_doc->selection().end());
    switch (m_tool) {
    case Tool::Join: editJoin(sel); break;
    case Tool::Reverse: {
        std::vector<std::pair<quint64, EntityPtr>> changes;
        for (quint64 id : sel)
            if (const EntityPtr e = m_doc->entity(id))
                if (auto r = modify::reversed(*e))
                    changes.push_back({id, r});
        if (!changes.empty())
            m_doc->replaceEntities(changes, tr("Reverse"));
        emit message(tr("%n object(s) direction has been reversed.", nullptr, int(changes.size())));
        break;
    }
    case Tool::Overkill: editOverkill(sel); break;
    case Tool::Region: editRegion(sel); break;
    case Tool::SetByLayer: {
        std::vector<std::pair<quint64, EntityPtr>> changes;
        for (quint64 id : sel)
            if (const EntityPtr e = m_doc->entity(id)) {
                auto c = e->clone();
                c->props.color = Color::byLayer();
                c->props.linetype = QStringLiteral("ByLayer");
                c->props.lineweight = kLineweightByLayer;
                if (!(c->props == e->props))
                    changes.push_back({id, c});
            }
        if (!changes.empty())
            m_doc->replaceEntities(changes, tr("Set to ByLayer"));
        emit message(tr("%n object(s) changed to ByLayer.", nullptr, int(changes.size())));
        break;
    }
    case Tool::TextToFront: {
        std::vector<quint64> texts;
        for (const auto& [id, e] : m_doc->entities())
            if (e->space == m_doc->editSpace()
                && (e->type() == EntityType::Text || e->type() == EntityType::AttributeDefinition))
                texts.push_back(id);
        reorderToTop(texts, tr("Bring Text to Front"));
        emit message(tr("%n text object(s) brought to front.", nullptr, int(texts.size())));
        break;
    }
    case Tool::DrawOrder:
    case Tool::Buffer:
        prompt();
        return true;
    default:
        return false;
    }
    m_doc->clearSelection();
    finish();
    return true;
}

std::vector<quint64> ToolManager::reorderToTop(const std::vector<quint64>& ids, const QString& description)
{
    std::vector<EntityPtr> copies;
    std::vector<quint64> present;
    for (quint64 id : ids)
        if (const EntityPtr e = m_doc->entity(id)) {
            copies.push_back(e->clone());
            present.push_back(id);
        }
    if (present.empty())
        return {};
    std::vector<std::pair<quint64, EntityPtr>> removed;
    for (quint64 id : present)
        removed.push_back({id, nullptr});
    // A ordem de desenho é a ordem dos objetos: quem entra por último fica por cima.
    return m_doc->modifyEntities(removed, copies, description);
}

void ToolManager::editDrawOrder(int option, quint64 reference)
{
    const std::set<quint64> sel = m_doc->selection();
    std::vector<quint64> chosen(sel.begin(), sel.end());
    std::vector<quint64> tail = chosen;
    const int space = m_doc->editSpace();
    if (option == 3) { // Back: todos os outros passam para cima
        tail.clear();
        for (const auto& [id, e] : m_doc->entities())
            if (!sel.count(id) && e->space == space)
                tail.push_back(id);
    } else if (option == 0 || option == 1) { // Acima / abaixo do objeto de referência
        for (const auto& [id, e] : m_doc->entities())
            if (!sel.count(id) && e->space == space && (option == 0 ? id > reference : id >= reference))
                tail.push_back(id);
    }
    const QString desc = tr("Draw Order");
    const std::vector<quint64> fresh = reorderToTop(tail, desc);
    m_doc->clearSelection();
    if (option != 3 && fresh.size() >= chosen.size())
        m_doc->select(std::vector<quint64>(fresh.begin(), fresh.begin() + long(chosen.size())));
    static const char* done[] = {QT_TR_NOOP("Placed above the reference object."), QT_TR_NOOP("Placed under the reference object."),
                                 QT_TR_NOOP("Brought to front."), QT_TR_NOOP("Sent to back.")};
    emit message(tr(done[option]));
    finish();
}

void ToolManager::editJoin(const std::vector<quint64>& ids)
{
    std::vector<EntityPtr> keep;
    std::vector<const Entity*> list;
    for (quint64 id : ids)
        if (const EntityPtr e = m_doc->entity(id)) {
            keep.push_back(e);
            list.push_back(e.get());
        }
    if (list.size() < 2) {
        emit message(tr("Select at least two objects to join."));
        return;
    }
    // Tenta cada objeto como origem até juntar o máximo.
    modify::JoinResult best;
    size_t bestSource = 0;
    for (size_t s = 0; s < list.size() && best.used.size() < list.size(); ++s) {
        std::vector<const Entity*> order = list;
        std::swap(order[0], order[s]);
        modify::JoinResult r = modify::join(order);
        if (r.ok && r.used.size() > best.used.size()) {
            best = r;
            bestSource = s;
        }
    }
    if (!best.ok) {
        emit message(best.error.isEmpty() ? tr("No objects were joined.") : best.error);
        return;
    }
    std::vector<quint64> order(ids.begin(), ids.end());
    std::swap(order[0], order[bestSource]);
    std::vector<std::pair<quint64, EntityPtr>> changes{{order[best.used[0]], best.joined}};
    for (size_t k = 1; k < best.used.size(); ++k)
        changes.push_back({order[best.used[k]], nullptr});
    m_doc->modifyEntities(changes, {}, tr("Join"));
    emit message(tr("%1 objects joined into 1 %2.").arg(best.used.size()).arg(best.joined->typeName().toLower()));
}

// BUFFER (como no QGIS): contorno fechado a uma distância dos objetos.
void ToolManager::editBuffer()
{
    std::vector<EntityPtr> keep;
    std::vector<const Entity*> objects;
    for (quint64 id : m_doc->selection())
        if (const EntityPtr e = m_doc->entity(id)) {
            keep.push_back(e);
            objects.push_back(e.get());
        }
    buffer::Options o;
    o.distance = m_bufDist;
    o.segments = m_bufSegs;
    o.cap = buffer::Cap(m_bufCap);
    o.join = buffer::Join(m_bufJoin);
    o.dissolve = m_bufDissolve;
    const auto rings = buffer::compute(objects, o);
    std::vector<EntityPtr> added;
    for (const auto& ring : rings) {
        // Voltas redondas como arcos de verdade (bulge), não pedacinhos retos.
        std::vector<WorldPoint> pts;
        std::vector<double> bulges;
        buffer::withArcs(ring, objects, o, pts, bulges);
        auto pl = std::make_shared<PolylineEntity>(pts, true);
        pl->bulges = bulges;
        pl->bulges.resize(pl->segmentCount(), 0.0);
        if (!pl->hasArcs())
            pl->bulges.clear();
        added.push_back(pl);
    }
    if (!added.empty())
        m_doc->addNewEntities(added, tr("Buffer"));
    if (added.empty())
        emit message(m_bufDist < 0 ? tr("No buffer was created: a negative distance only shrinks closed shapes, and these vanished.")
                                   : tr("No buffer was created: select points, lines, arcs, circles or polylines."));
    else
        emit message(tr("%n buffer polygon(s) created at %1.", nullptr, int(added.size())).arg(fmt(m_bufDist)));
    m_doc->clearSelection();
    finish();
}

void ToolManager::editOverkill(const std::vector<quint64>& ids)
{
    std::map<QString, quint64> seen;
    std::vector<std::pair<quint64, EntityPtr>> changes;
    std::set<quint64> gone;
    int duplicates = 0, overlaps = 0;
    for (quint64 id : ids) {
        const EntityPtr e = m_doc->entity(id);
        if (!e)
            continue;
        const QString key = modify::duplicateKey(*e, 1e-6);
        if (key.isEmpty())
            continue;
        if (seen.count(key)) {
            changes.push_back({id, nullptr});
            gone.insert(id);
            ++duplicates;
        } else {
            seen[key] = id;
        }
    }
    // Linhas na mesma reta que se sobrepõem viram uma só.
    struct L { quint64 id; std::shared_ptr<LineEntity> line; bool alive = true; bool changed = false; };
    std::vector<L> lines;
    for (quint64 id : ids)
        if (!gone.count(id))
            if (const EntityPtr e = m_doc->entity(id); e && e->type() == EntityType::Line)
                lines.push_back({id, std::static_pointer_cast<LineEntity>(e->clone())});
    const double tol = 1e-6;
    bool merged = true;
    while (merged) {
        merged = false;
        for (size_t i = 0; i < lines.size(); ++i) {
            if (!lines[i].alive)
                continue;
            for (size_t j = i + 1; j < lines.size(); ++j) {
                if (!lines[j].alive || !(lines[i].line->props == lines[j].line->props))
                    continue;
                const LineEntity& a = *lines[i].line;
                const LineEntity& b = *lines[j].line;
                const WorldPoint d = a.end - a.start;
                const double len = std::hypot(d.x, d.y);
                if (len <= 0)
                    continue;
                const WorldPoint u{d.x / len, d.y / len};
                auto off = [&](const WorldPoint& p) { return std::abs(u.x * (p.y - a.start.y) - u.y * (p.x - a.start.x)); };
                if (off(b.start) > tol || off(b.end) > tol)
                    continue;
                auto t = [&](const WorldPoint& p) { return u.x * (p.x - a.start.x) + u.y * (p.y - a.start.y); };
                const double b0 = std::min(t(b.start), t(b.end)), b1 = std::max(t(b.start), t(b.end));
                if (b0 > len + tol || b1 < -tol)
                    continue; // não se tocam
                const double lo = std::min(0.0, b0), hi = std::max(len, b1);
                lines[i].line->start = a.start + u * lo;
                lines[i].line->end = a.start + u * hi;
                lines[i].changed = true;
                lines[j].alive = false;
                ++overlaps;
                merged = true;
            }
        }
    }
    for (const L& l : lines) {
        if (!l.alive)
            changes.push_back({l.id, nullptr});
        else if (l.changed)
            changes.push_back({l.id, l.line});
    }
    if (!changes.empty())
        m_doc->modifyEntities(changes, {}, tr("Delete Duplicate Objects"));
    emit message(tr("%1 duplicate(s) deleted, %2 overlapping object(s) or segment(s) deleted.").arg(duplicates).arg(overlaps));
}

void ToolManager::editLengthenApply(quint64 id, const WorldPoint& pick, std::optional<WorldPoint> dynamicEnd)
{
    const EntityPtr e = m_doc->entity(id);
    if (!e)
        return;
    QString error;
    EntityPtr out;
    const double L = modify::curveLength(*e);
    const bool arc = e->type() == EntityType::Arc;
    if (dynamicEnd) {
        // Novo fim: até a projeção do ponto na direção da ponta.
        double target = -1;
        if (e->type() == EntityType::Line) {
            const auto& l = static_cast<const LineEntity&>(*e);
            const bool atEnd = distance(pick, l.end) <= distance(pick, l.start);
            const WorldPoint fixed = atEnd ? l.start : l.end, moving = atEnd ? l.end : l.start;
            const WorldPoint d = moving - fixed;
            const double len = std::hypot(d.x, d.y);
            if (len > 0)
                target = ((dynamicEnd->x - fixed.x) * d.x + (dynamicEnd->y - fixed.y) * d.y) / len;
        } else if (arc) {
            const auto& a = static_cast<const ArcEntity&>(*e);
            const WorldPoint s = a.pointAt(a.startAngle), f = a.pointAt(a.startAngle + a.sweep);
            const double ang = std::atan2(dynamicEnd->y - a.center.y, dynamicEnd->x - a.center.x);
            const double sweep = distance(pick, f) <= distance(pick, s) ? normalizeAngle(ang - a.startAngle)
                                                                         : normalizeAngle(a.startAngle + a.sweep - ang);
            out = modify::lengthenAngle(*e, pick, sweep - a.sweep, &error);
        } else {
            const auto& p = static_cast<const PolylineEntity&>(*e);
            if (p.segmentCount() > 0) {
                const WorldPoint end = distance(pick, p.points.front()) < distance(pick, p.points.back()) ? p.points.front() : p.points.back();
                target = L + distance(end, *dynamicEnd) * (distance(*dynamicEnd, pick) > distance(end, pick) ? 1.0 : -1.0);
            }
        }
        if (!out && target > 0)
            out = modify::lengthen(*e, pick, target - L, &error);
        else if (!out && error.isEmpty())
            error = tr("The new length must be greater than zero.");
    } else if (m_lenAngle && (m_lenMode == 0 || m_lenMode == 2)) {
        const auto* a = arc ? static_cast<const ArcEntity*>(e.get()) : nullptr;
        const double rad = m_lenAngleDeg * kPi / 180.0;
        out = modify::lengthenAngle(*e, pick, m_lenMode == 0 ? rad : (a ? rad - a->sweep : 0.0), &error);
    } else {
        double delta = 0;
        if (m_lenMode == 0)
            delta = m_lenDelta;
        else if (m_lenMode == 1)
            delta = L * (m_lenPercent / 100.0 - 1.0);
        else
            delta = m_lenTotal - L;
        out = modify::lengthen(*e, pick, delta, &error);
    }
    if (!out) {
        emit message(error.isEmpty() ? tr("This object cannot be lengthened.") : error);
        return;
    }
    const auto before = snapshot({id});
    m_doc->replaceEntities({{id, out}}, tr("Lengthen"));
    recordStep(before, {});
}

bool ToolManager::editPoint(const WorldPoint& p)
{
    if (!editTool())
        return false;
    auto pickObject = [&]() -> quint64 {
        const quint64 id = pickAt(p);
        if (!id)
            emit message(tr("No object found there."));
        return id;
    };
    auto applyBreak = [&](const WorldPoint& a, const WorldPoint& b) {
        const EntityPtr e = m_doc->entity(m_editId);
        if (!e) {
            finish();
            return;
        }
        const modify::TrimResult r = modify::breakAt(*e, a, b);
        if (!r.ok) {
            emit message(r.error);
            finish();
            return;
        }
        std::vector<std::pair<quint64, EntityPtr>> rep;
        std::vector<EntityPtr> add;
        if (r.pieces.empty())
            rep.push_back({m_editId, nullptr});
        else
            rep.push_back({m_editId, r.pieces[0]});
        for (size_t i = 1; i < r.pieces.size(); ++i)
            add.push_back(r.pieces[i]);
        m_doc->modifyEntities(rep, add, tr("Break"));
        finish();
    };
    switch (m_tool) {
    case Tool::Break:
        if (m_step == 0) {
            if (!(m_editId = pickObject()))
                return true;
            m_breakFirst = p; // o ponto do clique é o primeiro ponto, como no CAD
            m_step = 1;
        } else if (m_step == 2) {
            m_breakFirst = p;
            m_step = 3;
        } else {
            applyBreak(m_breakFirst, p);
            return true;
        }
        prompt();
        return true;
    case Tool::BreakAtPoint:
        if (m_step == 0) {
            if (!(m_editId = pickObject()))
                return true;
            m_step = 1;
            prompt();
        } else {
            applyBreak(p, p);
        }
        return true;
    case Tool::Lengthen: {
        if (m_step == 6) {
            editLengthenApply(m_editId, m_breakFirst, p);
            m_step = 5;
            prompt();
            return true;
        }
        const quint64 id = pickObject();
        if (!id)
            return true;
        const EntityPtr e = m_doc->entity(id);
        if (m_step == 0) {
            const double L = modify::curveLength(*e);
            if (L < 0) {
                emit message(tr("This object has no length."));
            } else if (e->type() == EntityType::Arc) {
                emit message(tr("Current length: %1, included angle: %2")
                                 .arg(fmt(L), fmt(static_cast<const ArcEntity&>(*e).sweep * 180.0 / kPi)));
            } else {
                emit message(tr("Current length: %1").arg(fmt(L)));
            }
        } else if (m_lenMode == 3) {
            m_editId = id;
            m_breakFirst = p;
            m_step = 6;
        } else {
            editLengthenApply(id, p, std::nullopt);
        }
        prompt();
        return true;
    }
    case Tool::Pedit: {
        const quint64 id = pickObject();
        if (!id)
            return true;
        const EntityPtr e = m_doc->entity(id);
        if (m_step == 3) {
            if (id != m_editId && std::find(m_peditJoin.begin(), m_peditJoin.end(), id) == m_peditJoin.end()) {
                m_peditJoin.push_back(id);
                m_doc->select({id});
            }
            return true;
        }
        m_editId = id;
        if (e->type() == EntityType::Polyline) {
            m_step = 2;
        } else if (e->type() == EntityType::Line || e->type() == EntityType::Arc) {
            m_step = 1;
        } else {
            emit message(tr("Select a polyline, a line or an arc."));
            return true;
        }
        prompt();
        return true;
    }
    case Tool::DrawOrder: {
        const quint64 id = pickObject();
        if (id)
            editDrawOrder(m_drawOrderOption, id);
        return true;
    }
    case Tool::ImageAttach:
        if (m_step == 1) {
            m_points = {p};
            m_step = 2;
            prompt();
        } else if (m_step == 2 && !m_points.empty()) {
            const double s = distance(m_points.front(), p);
            if (s > 0) {
                m_imageScale = s;
                addDrawn(imagePreview(m_points.front(), s), tr("Attach Image"));
            }
        }
        return true;
    case Tool::AttSync:
    case Tool::AttEdit: {
        const quint64 id = pickObject();
        if (!id)
            return true;
        const EntityPtr e = m_doc->entity(id);
        const auto* ref = e->type() == EntityType::BlockReference ? static_cast<const BlockReference*>(e.get()) : nullptr;
        if (!ref || !ref->block) {
            emit message(tr("The object is not a block."));
            return true;
        }
        if (ref->block->attributeDefinitions().empty()) {
            emit message(tr("This block has no attributes."));
            return true;
        }
        if (m_tool == Tool::AttEdit) {
            finish();
            emit attributeEditRequested(id);
            return true;
        }
        m_syncBlock = ref->block->name;
        m_step = 3;
        prompt();
        return true;
    }
    case Tool::LayMrg: {
        const quint64 id = pickObject();
        if (!id)
            return true;
        const QString layer = m_doc->entity(id)->props.layer;
        if (m_step == 0) {
            addMergeLayer(layer);
        } else {
            if (m_mergeFrom.contains(layer, Qt::CaseInsensitive)) {
                emit message(tr("The target layer cannot be one of the layers to merge."));
                return true;
            }
            m_mergeTo = layer;
            emit message(tr("Target layer: %1").arg(layer));
            m_step = 4;
        }
        prompt();
        return true;
    }
    case Tool::Helix:
        if (m_step == 0) {
            m_points = {p};
            m_step = 1;
        } else if (m_step == 1 || m_step == 2) {
            const double r = distance(m_points.front(), p);
            if (r <= 0)
                return true;
            (m_step == 1 ? m_helixBase : m_helixTop) = r;
            if (m_step == 1)
                m_helixTop = r;
            m_helixDiameter = false;
            ++m_step;
        } else if (m_step == 3) {
            editHelix(distance(m_points.front(), p));
            return true;
        } else {
            return true;
        }
        prompt();
        return true;
    default:
        return false;
    }
}

bool ToolManager::editInput(const QString& text, const QString& upper)
{
    if (!editTool())
        return false;
    double v = 0;
    const bool num = number(text, v);
    switch (m_tool) {
    case Tool::Break:
        if (m_step == 1 && isOption(upper, {"F", "FIRST", "P", "PRIMEIRO"})) {
            m_step = 2;
            prompt();
            return true;
        }
        if ((m_step == 1 || m_step == 3) && upper == QLatin1String("@")) {
            editPoint(m_breakFirst); // mesmo ponto: só divide
            return true;
        }
        return false;
    case Tool::Lengthen:
        if (m_step == 0 || m_step == 5) {
            if (m_step == 5 && isOption(upper, {"U", "UNDO", "DESFAZER"})) {
                undoStep();
                prompt();
                return true;
            }
            int mode = -1;
            if (isOption(upper, {"DE", "DELTA"}))
                mode = 0;
            else if (isOption(upper, {"P", "PERCENT", "PORCENTAGEM", "PERCENTUAL"}))
                mode = 1;
            else if (isOption(upper, {"T", "TOTAL"}))
                mode = 2;
            else if (isOption(upper, {"DY", "DYNAMIC", "DI", "DINAMICO", "DINÂMICO"}))
                mode = 3;
            if (mode < 0)
                return false;
            m_lenMode = mode;
            m_lenAngle = false;
            m_step = mode == 0 ? 1 : mode == 1 ? 2 : mode == 2 ? 3 : 5;
            prompt();
            return true;
        }
        if ((m_step == 1 || m_step == 3) && !m_lenAngle && isOption(upper, {"A", "ANGLE", "ANGULO", "ÂNGULO"})) {
            m_lenAngle = true;
            prompt();
            return true;
        }
        if (!num) {
            emit message(tr("Enter a number."));
            return true;
        }
        if (m_step == 1) {
            (m_lenAngle ? m_lenAngleDeg : m_lenDelta) = v;
        } else if (m_step == 2) {
            if (v <= 0) {
                emit message(tr("The percentage must be greater than zero."));
                return true;
            }
            m_lenPercent = v;
        } else {
            if (v <= 0) {
                emit message(tr("The value must be greater than zero."));
                return true;
            }
            (m_lenAngle ? m_lenAngleDeg : m_lenTotal) = v;
        }
        m_step = 5;
        prompt();
        return true;
    case Tool::Pedit:
        if (m_step == 1) {
            if (isOption(upper, {"N", "NO", "NAO", "NÃO"})) {
                finish();
                return true;
            }
            if (isOption(upper, {"Y", "YES", "S", "SIM"}))
                return editEnter();
            return false;
        }
        if (m_step == 2)
            return editPeditOption(upper);
        if (m_step == 4) {
            bool ok = false;
            double v = QLocale().toDouble(text, &ok);
            if (!ok)
                v = QLocale::c().toDouble(QString(text).replace(QLatin1Char(','), QLatin1Char('.')), &ok);
            if (!ok || v < 0.0) {
                emit message(tr("Enter a width of zero or more."));
                return true;
            }
            if (const EntityPtr e = m_doc->entity(m_editId); e && e->type() == EntityType::Polyline) {
                auto c = std::static_pointer_cast<PolylineEntity>(e->clone());
                c->width = v;
                const auto before = snapshot({m_editId});
                m_doc->replaceEntities({{m_editId, c}}, tr("Edit Polyline") + QStringLiteral(" (") + tr("Width") + QLatin1Char(')'));
                recordStep(before, {});
            }
            m_step = 2;
            prompt();
            return true;
        }
        return false;
    case Tool::ImageAttach:
        if (m_step == 0) {
            if (isOption(upper, {"Y", "YES", "S", "SIM"})) {
                WorldPoint o, u, w;
                const QImage* img = ImageEntity::loadImage(m_imagePath);
                if (img && readWorldFile(m_imagePath, img->size(), o, u, w))
                    addDrawn(std::make_shared<ImageEntity>(m_imagePath, o, u, w), tr("Attach Image"));
                else
                    finish();
            } else if (isOption(upper, {"N", "NO", "NAO", "NÃO"})) {
                m_step = 1;
                prompt();
            } else {
                return false;
            }
            return true;
        }
        if (m_step == 2 && num) {
            if (v <= 0) {
                emit message(tr("The value must be greater than zero."));
                return true;
            }
            m_imageScale = v;
            addDrawn(imagePreview(m_points.front(), v), tr("Attach Image"));
            return true;
        }
        return false;
    case Tool::AttSync:
        if (m_step == 0) {
            if (upper == QLatin1String("?")) {
                QStringList names;
                for (const auto& [key, def] : m_doc->blocks())
                    if (!def->attributeDefinitions().empty())
                        names << def->name;
                emit message(names.isEmpty() ? tr("No blocks with attributes.") : tr("Blocks with attributes: %1").arg(names.join(QStringLiteral(", "))));
            } else if (isOption(upper, {"N", "NAME", "NOME"})) {
                m_step = 2;
            } else if (isOption(upper, {"S", "SELECT", "SELECIONAR"})) {
                m_step = 1;
            } else {
                return false;
            }
            prompt();
            return true;
        }
        if (m_step == 2) {
            const BlockDefPtr def = m_doc->block(text.trimmed());
            if (!def) {
                emit message(tr("Block \"%1\" not found.").arg(text.trimmed()));
            } else if (def->attributeDefinitions().empty()) {
                emit message(tr("This block has no attributes."));
            } else {
                m_syncBlock = def->name;
                m_step = 3;
            }
            prompt();
            return true;
        }
        if (m_step == 3) {
            if (isOption(upper, {"Y", "YES", "S", "SIM"})) {
                const int n = m_doc->syncAttributes(m_syncBlock, tr("Synchronize Attributes"));
                emit message(tr("ATTSYNC complete: %n block reference(s) updated.", nullptr, n));
                finish();
            } else if (isOption(upper, {"N", "NO", "NAO", "NÃO"})) {
                finish();
            } else {
                return false;
            }
            return true;
        }
        return false;
    case Tool::LayMrg:
        if ((m_step == 0 || m_step == 2) && isOption(upper, {"N", "NAME", "NOME"})) {
            ++m_step;
            prompt();
            return true;
        }
        if (m_step == 1) {
            for (const QString& part : text.split(QLatin1Char(','), Qt::SkipEmptyParts))
                addMergeLayer(part.trimmed());
            m_step = 0;
            prompt();
            return true;
        }
        if (m_step == 3) {
            const Layer* l = m_doc->layer(text.trimmed());
            if (!l) {
                emit message(tr("Layer \"%1\" not found.").arg(text.trimmed()));
            } else if (m_mergeFrom.contains(l->name, Qt::CaseInsensitive)) {
                emit message(tr("The target layer cannot be one of the layers to merge."));
            } else {
                m_mergeTo = l->name;
                m_step = 4;
            }
            prompt();
            return true;
        }
        if (m_step == 4) {
            if (isOption(upper, {"Y", "YES", "S", "SIM"})) {
                const int n = int(m_mergeFrom.size());
                if (m_doc->mergeLayers(m_mergeFrom, m_mergeTo, tr("Merge Layers")))
                    emit message(tr("Deleting layer(s): %1. %n layer(s) merged.", nullptr, n).arg(m_mergeFrom.join(QStringLiteral(", "))));
                finish();
            } else if (isOption(upper, {"N", "NO", "NAO", "NÃO"})) {
                finish();
            } else {
                return false;
            }
            return true;
        }
        return false;
    case Tool::Helix: {
        if (m_step == 0)
            return false;
        if ((m_step == 1 || m_step == 2) && isOption(upper, {"D", "DIAMETER", "DIAMETRO", "DIÂMETRO"})) {
            m_helixDiameter = true;
            prompt();
            return true;
        }
        if (m_step == 3 && isOption(upper, {"T", "TURNS", "VOLTAS"})) {
            m_step = 4;
            prompt();
            return true;
        }
        if (m_step == 3 && isOption(upper, {"W", "TWIST", "G", "GIRO"})) {
            m_step = 5;
            prompt();
            return true;
        }
        if (m_step == 5) {
            if (isOption(upper, {"CW", "H", "HORARIO", "HORÁRIO"}))
                m_helixCCW = false;
            else if (isOption(upper, {"CCW", "AH", "ANTIHORARIO", "ANTI-HORÁRIO"}))
                m_helixCCW = true;
            else
                return false;
            m_step = 3;
            prompt();
            return true;
        }
        if (!num)
            return false;
        if (m_step == 1 || m_step == 2) {
            const double r = m_helixDiameter ? v / 2.0 : v;
            if (r <= 0) {
                emit message(tr("The value must be greater than zero."));
                return true;
            }
            (m_step == 1 ? m_helixBase : m_helixTop) = r;
            if (m_step == 1)
                m_helixTop = r;
            m_helixDiameter = false;
            ++m_step;
        } else if (m_step == 3) {
            editHelix(v);
            return true;
        } else if (m_step == 4) {
            if (v <= 0 || v > 500) {
                emit message(tr("Enter a number of turns between 0 and 500."));
                return true;
            }
            m_helixTurns = v;
            m_step = 3;
        }
        prompt();
        return true;
    }
    case Tool::Buffer:
        switch (m_step) {
        case 0:
            if (num) {
                if (v == 0.0) {
                    emit message(tr("The distance cannot be zero."));
                    prompt();
                    return true;
                }
                m_bufDist = v;
                editBuffer();
                return true;
            }
            if (isOption(upper, {"S", "SEGMENTS", "SEG", "SEGMENTOS"}))
                m_step = 1;
            else if (isOption(upper, {"E", "ENDCAP", "END", "EXTREMIDADE", "PONTA"}))
                m_step = 2;
            else if (isOption(upper, {"J", "JOIN", "JUNCAO", "JUNÇÃO", "CANTO"}))
                m_step = 3;
            else if (isOption(upper, {"D", "DISSOLVE", "DISSOLVER"}))
                m_step = 4;
            else
                emit message(tr("Enter a distance or an option."));
            prompt();
            return true;
        case 1:
            if (!num || v < 1 || v > 100) {
                emit message(tr("Enter a whole number from 1 to 100."));
                prompt();
                return true;
            }
            m_bufSegs = int(std::lround(v));
            break;
        case 2:
            if (isOption(upper, {"R", "ROUND", "REDONDO", "REDONDA"}))
                m_bufCap = 0;
            else if (isOption(upper, {"F", "FLAT", "P", "PLANO", "RETO", "RETA"}))
                m_bufCap = 1;
            else if (isOption(upper, {"S", "SQ", "SQUARE", "Q", "QUADRADO", "QUADRADA"}))
                m_bufCap = 2;
            else {
                prompt();
                return true;
            }
            break;
        case 3:
            if (isOption(upper, {"R", "ROUND", "REDONDO", "REDONDA"}))
                m_bufJoin = 0;
            else if (isOption(upper, {"M", "MITER", "MITRE", "ESQUADRIA", "V", "VIVO"}))
                m_bufJoin = 1;
            else if (isOption(upper, {"B", "BEVEL", "CHANFRO", "CHANFRADO", "C"}))
                m_bufJoin = 2;
            else {
                prompt();
                return true;
            }
            break;
        default:
            if (isOption(upper, {"Y", "YES", "S", "SIM"}))
                m_bufDissolve = true;
            else if (isOption(upper, {"N", "NO", "NAO", "NÃO"}))
                m_bufDissolve = false;
            else {
                prompt();
                return true;
            }
            break;
        }
        m_step = 0;
        prompt();
        return true;
    case Tool::DrawOrder:
        if (m_step != 0)
            return false;
        if (isOption(upper, {"A", "ABOVE", "ACIMA"})) {
            m_drawOrderOption = 0;
        } else if (isOption(upper, {"U", "UNDER", "AB", "ABAIXO"})) {
            m_drawOrderOption = 1;
        } else if (isOption(upper, {"F", "FRONT", "FR", "FRENTE"})) {
            editDrawOrder(2, 0);
            return true;
        } else if (isOption(upper, {"B", "BACK", "T", "TRAS", "TRÁS", "FUNDO"})) {
            editDrawOrder(3, 0);
            return true;
        } else {
            return false;
        }
        m_step = 1;
        prompt();
        return true;
    default:
        return false;
    }
}

bool ToolManager::editPeditOption(const QString& upper)
{
    const EntityPtr e = m_doc->entity(m_editId);
    if (!e || e->type() != EntityType::Polyline) {
        finish();
        return true;
    }
    const auto& pl = static_cast<const PolylineEntity&>(*e);
    std::shared_ptr<Entity> out;
    QString desc;
    if (isOption(upper, {"C", "CLOSE", "FECHAR"}) && !pl.closed) {
        auto c = std::static_pointer_cast<PolylineEntity>(pl.clone());
        c->closed = true;
        out = c;
        desc = tr("Close");
    } else if (isOption(upper, {"O", "OPEN", "ABRIR"}) && pl.closed) {
        auto c = std::static_pointer_cast<PolylineEntity>(pl.clone());
        c->closed = false;
        out = c;
        desc = tr("Open");
    } else if (isOption(upper, {"J", "JOIN", "UNIR"})) {
        if (pl.closed) {
            emit message(tr("A closed polyline cannot be joined."));
            return true;
        }
        m_peditJoin.clear();
        m_step = 3;
        prompt();
        return true;
    } else if (isOption(upper, {"W", "WIDTH", "LARGURA", "LA"}) && !pl.is3D()) {
        m_step = 4;
        prompt();
        return true;
    } else if (isOption(upper, {"F", "FIT", "AJUSTAR"})) {
        out = modify::fitPolyline(pl);
        desc = tr("Fit");
    } else if (isOption(upper, {"S", "SPLINE"})) {
        out = modify::splinePolyline(pl);
        desc = tr("Spline");
    } else if (isOption(upper, {"D", "DECURVE", "RETIFICAR"})) {
        auto c = std::static_pointer_cast<PolylineEntity>(pl.clone());
        c->bulges.assign(c->bulges.size(), 0.0);
        out = c;
        desc = tr("Decurve");
    } else if (isOption(upper, {"R", "REVERSE", "INVERTER"})) {
        out = modify::reversed(pl);
        desc = tr("Reverse");
    } else if (isOption(upper, {"U", "UNDO", "DESFAZER"})) {
        undoStep();
        prompt();
        return true;
    } else {
        return false;
    }
    if (out) {
        const auto before = snapshot({m_editId});
        m_doc->replaceEntities({{m_editId, out}}, tr("Edit Polyline") + QStringLiteral(" (") + desc + QLatin1Char(')'));
        recordStep(before, {});
    }
    prompt();
    return true;
}

bool ToolManager::editEnter()
{
    if (!editTool())
        return false;
    switch (m_tool) {
    case Tool::Lengthen:
        if (m_step == 0) {
            m_lenMode = 2;
            m_lenAngle = false;
            m_step = 3;
            prompt();
        } else if (m_step >= 1 && m_step <= 3) {
            m_step = 5; // mantém o valor sugerido
            prompt();
        } else {
            finish();
        }
        return true;
    case Tool::Pedit:
        if (m_step == 1) {
            const EntityPtr e = m_doc->entity(m_editId);
            if (auto pl = e ? modify::asPolyline(*e) : nullptr) {
                const auto before = snapshot({m_editId});
                m_doc->replaceEntities({{m_editId, pl}}, tr("Edit Polyline"));
                recordStep(before, {});
            }
            m_step = 2;
            prompt();
        } else if (m_step == 3) {
            std::vector<quint64> ids{m_editId};
            ids.insert(ids.end(), m_peditJoin.begin(), m_peditJoin.end());
            m_doc->clearSelection();
            std::vector<EntityPtr> keep;
            std::vector<const Entity*> list;
            for (quint64 id : ids)
                if (const EntityPtr e = m_doc->entity(id)) {
                    keep.push_back(e);
                    list.push_back(e.get());
                }
            const modify::JoinResult r = modify::join(list);
            if (r.ok && r.used.size() > 1) {
                auto pl = modify::asPolyline(*r.joined);
                if (!pl) // círculo de arcos juntos: fica como está
                    pl = nullptr;
                const auto before = snapshot(ids);
                std::vector<std::pair<quint64, EntityPtr>> changes{{ids[0], pl ? EntityPtr(pl) : r.joined}};
                for (size_t k = 1; k < r.used.size(); ++k)
                    changes.push_back({ids[r.used[k]], nullptr});
                m_doc->modifyEntities(changes, {}, tr("Join"));
                recordStep(before, {});
                emit message(tr("%n segment(s) added to polyline", nullptr, int(r.used.size() - 1)));
            } else {
                emit message(tr("0 segments added to polyline"));
            }
            m_peditJoin.clear();
            m_step = 2;
            prompt();
        } else {
            finish();
        }
        return true;
    case Tool::DrawOrder:
        if (m_step == 0) {
            editDrawOrder(3, 0);
            return true;
        }
        return true;
    case Tool::Buffer:
        if (m_step == 0)
            editBuffer();
        else {
            m_step = 0;
            prompt();
        }
        return true;
    case Tool::Break:
    case Tool::BreakAtPoint:
        finish();
        return true;
    case Tool::ImageAttach:
        if (m_step == 0) {
            const QImage* img = ImageEntity::loadImage(m_imagePath);
            WorldPoint o, u, w;
            if (img && readWorldFile(m_imagePath, img->size(), o, u, w))
                addDrawn(std::make_shared<ImageEntity>(m_imagePath, o, u, w), tr("Attach Image"));
            else
                finish();
        } else if (m_step == 1) {
            m_points = {WorldPoint{0, 0}};
            m_step = 2;
            prompt();
        } else if (m_step == 2) {
            addDrawn(imagePreview(m_points.front(), m_imageScale), tr("Attach Image"));
        }
        return true;
    case Tool::AttSync:
        if (m_step == 0) {
            m_step = 1;
        } else if (m_step == 3) {
            const int n = m_doc->syncAttributes(m_syncBlock, tr("Synchronize Attributes"));
            emit message(tr("ATTSYNC complete: %n block reference(s) updated.", nullptr, n));
            finish();
            return true;
        }
        prompt();
        return true;
    case Tool::LayMrg:
        if (m_step == 0 || m_step == 1) {
            if (m_mergeFrom.isEmpty()) {
                finish();
                return true;
            }
            m_step = 2;
        } else if (m_step == 4) {
            finish(); // <Não>
            return true;
        }
        prompt();
        return true;
    case Tool::Helix:
        if (m_step == 1 || m_step == 2) {
            if (m_step == 1)
                m_helixTop = m_helixBase;
            m_helixDiameter = false;
            ++m_step;
            prompt();
        } else if (m_step == 3) {
            editHelix(m_helixHeight);
        } else if (m_step >= 4) {
            m_step = 3;
            prompt();
        }
        return true;
    default:
        return false;
    }
}

// REGION: objetos fechados (e cadeias de linhas/arcos que fecham) viram regiões
// (polilinhas fechadas; os originais saem, como no CAD).
void ToolManager::editRegion(const std::vector<quint64>& ids)
{
    std::vector<std::pair<quint64, EntityPtr>> changes;
    std::vector<EntityPtr> added;
    std::vector<quint64> open;
    int loops = 0;
    for (quint64 id : ids) {
        const EntityPtr e = m_doc->entity(id);
        if (!e)
            continue;
        std::shared_ptr<PolylineEntity> closed;
        if (e->type() == EntityType::Polyline && static_cast<const PolylineEntity&>(*e).closed) {
            ++loops; // já é fechada: fica como está
            continue;
        }
        if (e->type() == EntityType::Circle) {
            const auto& c = static_cast<const CircleEntity&>(*e);
            closed = std::make_shared<PolylineEntity>(
                std::vector<WorldPoint>{{c.center.x + c.radius, c.center.y}, {c.center.x - c.radius, c.center.y}}, true);
            closed->setBulge(0, 1.0);
            closed->setBulge(1, 1.0);
        } else if (const auto pl = modify::curveToPolyline(*e); pl && pl->closed) {
            closed = pl;
        } else if (e->type() == EntityType::Line || e->type() == EntityType::Arc || e->type() == EntityType::Polyline) {
            open.push_back(id);
            continue;
        }
        if (closed) {
            closed->props = e->props;
            closed->space = e->space;
            changes.push_back({id, closed});
            ++loops;
        }
    }
    // Linhas e arcos: junta em cadeias; as que fecham viram região.
    while (!open.empty()) {
        std::vector<EntityPtr> keep;
        std::vector<const Entity*> list;
        for (quint64 id : open) {
            keep.push_back(m_doc->entity(id));
            list.push_back(keep.back().get());
        }
        const modify::JoinResult r = modify::join(list);
        std::vector<size_t> used = r.ok ? r.used : std::vector<size_t>{0};
        if (r.ok && r.joined) {
            std::shared_ptr<Entity> loop = r.joined;
            if (loop->type() == EntityType::Circle) {
                const auto& c = static_cast<const CircleEntity&>(*loop);
                auto pl = std::make_shared<PolylineEntity>(
                    std::vector<WorldPoint>{{c.center.x + c.radius, c.center.y}, {c.center.x - c.radius, c.center.y}}, true);
                pl->setBulge(0, 1.0);
                pl->setBulge(1, 1.0);
                pl->props = c.props;
                loop = pl;
            }
            if (loop->type() == EntityType::Polyline && static_cast<const PolylineEntity&>(*loop).closed) {
                changes.push_back({open[used[0]], loop});
                for (size_t k = 1; k < used.size(); ++k)
                    changes.push_back({open[used[k]], nullptr});
                ++loops;
            }
        }
        std::vector<quint64> rest;
        for (size_t k = 0; k < open.size(); ++k)
            if (std::find(used.begin(), used.end(), k) == used.end())
                rest.push_back(open[k]);
        open = rest;
    }
    if (!changes.empty())
        m_doc->modifyEntities(changes, added, tr("Region"));
    emit message(tr("%1 loop(s) extracted.").arg(loops));
    emit message(tr("%1 Region(s) created.").arg(loops));
}

// HELIX: na planta, a espiral (o raio vai da base ao topo), como spline.
void ToolManager::editHelix(double height)
{
    if (height < 0)
        height = -height;
    m_helixHeight = height > 0 ? height : m_helixHeight;
    const WorldPoint c = m_points.empty() ? WorldPoint{} : m_points.front();
    const int perTurn = 16;
    const int n = std::max(8, int(std::ceil(m_helixTurns * perTurn)));
    std::vector<WorldPoint> pts;
    for (int i = 0; i <= n; ++i) {
        const double t = double(i) / n;
        const double a = (m_helixCCW ? 1.0 : -1.0) * 2.0 * kPi * m_helixTurns * t;
        const double r = m_helixBase + (m_helixTop - m_helixBase) * t;
        pts.push_back({c.x + r * std::cos(a), c.y + r * std::sin(a)});
    }
    if (auto sp = SplineEntity::throughPoints(pts, false))
        addDrawn(sp, tr("Helix"));
    else
        finish();
}

bool ToolManager::addMergeLayer(const QString& name)
{
    const Layer* l = m_doc->layer(name);
    if (!l) {
        emit message(tr("Layer \"%1\" not found.").arg(name));
        return false;
    }
    if (l->name == QLatin1String("0")) {
        emit message(tr("Layer 0 cannot be merged."));
        return false;
    }
    if (!m_mergeFrom.contains(l->name, Qt::CaseInsensitive))
        m_mergeFrom.push_back(l->name);
    emit message(tr("Selected layers: %1").arg(m_mergeFrom.join(QStringLiteral(", "))));
    return true;
}

// ---------------------------------------------------------------- IMAGEATTACH

std::shared_ptr<ImageEntity> ToolManager::imagePreview(const WorldPoint& at, double scale) const
{
    const QImage* img = ImageEntity::loadImage(m_imagePath);
    const double ratio = img && img->width() > 0 ? double(img->height()) / img->width() : 0.75;
    auto e = std::make_shared<ImageEntity>(m_imagePath, at, WorldPoint{scale, 0}, WorldPoint{0, scale * ratio});
    if (img)
        e->pixels = img->size();
    return e;
}

bool ToolManager::readWorldFile(const QString& imagePath, const QSize& pixels, WorldPoint& origin, WorldPoint& u,
                                WorldPoint& v)
{
    const QFileInfo info(imagePath);
    const QString ext = info.suffix().toLower();
    QStringList candidates;
    if (ext.size() >= 3)
        candidates << QString(ext.at(0)) + ext.at(ext.size() - 1) + QLatin1Char('w'); // jpg -> jgw
    candidates << ext + QLatin1Char('w') << QStringLiteral("wld");
    for (const QString& c : candidates) {
        for (const QString& name : {info.completeBaseName() + QLatin1Char('.') + c,
                                    info.completeBaseName() + QLatin1Char('.') + c.toUpper()}) {
            QFile f(info.absoluteDir().filePath(name));
            if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
                continue;
            double a[6];
            int n = 0;
            while (n < 6 && !f.atEnd()) {
                const QString line = QString::fromLatin1(f.readLine()).trimmed();
                if (line.isEmpty())
                    continue;
                bool ok = false;
                a[n] = QLocale::c().toDouble(line, &ok);
                if (!ok)
                    break;
                ++n;
            }
            if (n < 6 || pixels.isEmpty())
                continue;
            // A, D, B, E, C, F: tamanho do pixel e giro; C,F = centro do pixel de cima à esquerda.
            const double A = a[0], D = a[1], B = a[2], E = a[3], C = a[4], F = a[5];
            const WorldPoint topLeft{C - A / 2.0 - B / 2.0, F - D / 2.0 - E / 2.0};
            u = {A * pixels.width(), D * pixels.width()};
            const WorldPoint down{B * pixels.height(), E * pixels.height()}; // de cima para baixo
            origin = topLeft + down;
            v = {-down.x, -down.y};
            return true;
        }
    }
    return false;
}

void ToolManager::startImageAttach(const QString& path)
{
    begin(Tool::ImageAttach);
    m_imagePath = path;
    const QImage* img = ImageEntity::loadImage(path);
    if (!img) {
        emit message(tr("Could not open the image: %1").arg(QDir::toNativeSeparators(path)));
        finish();
        return;
    }
    const double ratio = double(img->height()) / img->width();
    emit message(tr("Base image size: Width: 1.000000, Height: %1, Unitless (%2 x %3 pixels)")
                     .arg(QLocale().toString(ratio, 'f', 6)).arg(img->width()).arg(img->height()));
    WorldPoint o, u, v;
    m_step = readWorldFile(path, img->size(), o, u, v) ? 0 : 1;
    prompt();
}
