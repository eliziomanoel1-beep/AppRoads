// XCLIP: recorte de blocos e referências externas, como no AutoCAD.
#include "ToolManager.h"

#include "Document.h"

#include <cmath>

namespace {

bool isOpt(const QString& upper, std::initializer_list<const char*> words)
{
    for (const char* w : words)
        if (upper == QString::fromUtf8(w))
            return true;
    return false;
}

} // namespace

// Passos: 0 opção [ON/OFF/Clipdepth/Delete/generate Polyline/New boundary] <New>
//         1 Delete old boundary(s)? [Yes/No] <Yes>
//         2 [Select polyline/Polygonal/Rectangular/Invert clip] <Rectangular>
//         3 primeiro canto   4 canto oposto
//         5 pontos do polígono   6 escolher a polilinha
bool ToolManager::xcTool() const { return m_tool == Tool::XClip; }

bool ToolManager::xcPickStep() const { return xcTool() && m_step == 6; }

bool ToolManager::xcValueStep() const { return xcTool() && (m_step == 0 || m_step == 1 || m_step == 2); }

bool ToolManager::xcAfterSelection()
{
    if (!xcTool())
        return false;
    m_xcRefs.clear();
    for (quint64 id : m_doc->selection())
        if (const auto ref = std::dynamic_pointer_cast<const BlockReference>(m_doc->entity(id)); ref && ref->block)
            m_xcRefs.push_back(id);
    const int skipped = int(m_doc->selection().size() - m_xcRefs.size());
    if (m_xcRefs.empty()) {
        emit message(tr("No block or external reference selected."));
        finish();
        return true;
    }
    if (skipped > 0)
        emit message(tr("%n object(s) are not block references and were ignored.", nullptr, skipped));
    m_xcInvert = false;
    m_step = 0;
    prompt();
    return true;
}

bool ToolManager::xcPrompt(QString& text) const
{
    if (!xcTool())
        return false;
    switch (m_step) {
    case 0: text = tr("Enter clipping option\n[ON/OFF/Clipdepth/Delete/generate Polyline/New boundary] <New>:"); break;
    case 1: text = tr("Delete old boundary(s)? [Yes/No] <Yes>:"); break;
    case 2:
        text = (m_xcInvert ? tr("Inside mode - Objects inside boundary will be hidden.")
                           : tr("Outside mode - Objects outside boundary will be hidden."))
               + QLatin1Char('\n')
               + tr("Specify clipping boundary or select invert option:\n[Select polyline/Polygonal/Rectangular/Invert clip] <Rectangular>:");
        break;
    case 3: text = tr("Specify first corner:"); break;
    case 4: text = tr("Specify opposite corner:"); break;
    case 5:
        text = m_points.empty() ? tr("Specify first point:")
               : m_points.size() < 3 ? tr("Specify next point or [Undo]:")
                                     : tr("Specify next point or [Undo] (Enter = close):");
        break;
    case 6: text = tr("Select polyline:"); break;
    default: return false;
    }
    return true;
}

void ToolManager::xcApply(const std::vector<WorldPoint>& world)
{
    // Contorno no desenho -> nas coordenadas de cada bloco (acompanha mover, girar, escalar).
    std::vector<std::pair<quint64, EntityPtr>> changes;
    for (quint64 id : m_xcRefs) {
        const auto ref = std::dynamic_pointer_cast<const BlockReference>(m_doc->entity(id));
        if (!ref)
            continue;
        auto c = std::static_pointer_cast<BlockReference>(ref->clone());
        const Affine inv = ref->transform().inverted();
        c->clip.clear();
        for (const WorldPoint& p : world)
            c->clip.push_back(inv.apply(p));
        c->clipInvert = m_xcInvert;
        c->clipOn = true;
        changes.push_back({id, c});
    }
    if (!changes.empty())
        m_doc->replaceEntities(changes, tr("XClip"));
    m_doc->clearSelection();
    finish();
}

bool ToolManager::xcPoint(const WorldPoint& p)
{
    if (!xcTool())
        return false;
    switch (m_step) {
    case 2: // ponto direto = primeiro canto do retângulo (padrão)
    case 3:
        m_points = {p};
        m_step = 4;
        prompt();
        return true;
    case 4: {
        const WorldPoint a = m_points.front();
        if (std::abs(p.x - a.x) < 1e-12 || std::abs(p.y - a.y) < 1e-12) {
            emit message(tr("The rectangle must have width and height."));
            return true;
        }
        xcApply({a, {p.x, a.y}, p, {a.x, p.y}});
        return true;
    }
    case 5:
        if (m_points.empty() || distance(m_points.back(), p) > 0)
            m_points.push_back(p);
        prompt();
        return true;
    case 6: {
        const quint64 id = pickAt(p);
        const EntityPtr e = m_doc->entity(id);
        std::vector<WorldPoint> loop;
        if (e && e->type() == EntityType::Polyline) {
            const auto& pl = static_cast<const PolylineEntity&>(*e);
            // Arcos viram trechos retos (como o AutoCAD faz no contorno do recorte).
            std::vector<Segment> segs;
            Box b;
            for (const WorldPoint& q : pl.points)
                b.add(q);
            pl.segments(segs, 400.0 / std::max({b.maxX - b.minX, b.maxY - b.minY, 1e-9}));
            for (const Segment& s : segs)
                if (loop.empty() || distance(loop.back(), s.a) > 1e-12)
                    loop.push_back(s.a);
            if (!pl.closed && !loop.empty() && distance(pl.points.front(), pl.points.back()) > 1e-9) {
                emit message(tr("The polyline must be closed."));
                return true;
            }
        }
        if (loop.size() < 3) {
            emit message(tr("Select a closed polyline."));
            return true;
        }
        xcApply(loop);
        return true;
    }
    default:
        return false;
    }
}

bool ToolManager::xcInput(const QString& text, const QString& upper)
{
    Q_UNUSED(text);
    if (!xcTool())
        return false;
    auto changeAll = [&](const QString& what, const std::function<bool(BlockReference&)>& fn) {
        std::vector<std::pair<quint64, EntityPtr>> changes;
        for (quint64 id : m_xcRefs)
            if (const auto ref = std::dynamic_pointer_cast<const BlockReference>(m_doc->entity(id))) {
                auto c = std::static_pointer_cast<BlockReference>(ref->clone());
                if (fn(*c))
                    changes.push_back({id, c});
            }
        if (!changes.empty())
            m_doc->replaceEntities(changes, what);
        return int(changes.size());
    };
    switch (m_step) {
    case 0:
        if (isOpt(upper, {"ON", "LIGAR"})) {
            changeAll(tr("XClip on"), [](BlockReference& r) { return !r.clip.empty() && !r.clipOn ? (r.clipOn = true) : false; });
            m_doc->clearSelection();
            finish();
            return true;
        }
        if (isOpt(upper, {"OFF", "DESLIGAR"})) {
            changeAll(tr("XClip off"), [](BlockReference& r) {
                if (r.clip.empty() || !r.clipOn)
                    return false;
                r.clipOn = false;
                return true;
            });
            m_doc->clearSelection();
            finish();
            return true;
        }
        if (isOpt(upper, {"D", "DELETE", "APAGAR"})) {
            const int n = changeAll(tr("XClip delete"), [](BlockReference& r) {
                if (r.clip.empty())
                    return false;
                r.clip.clear();
                r.clipInvert = false;
                r.clipOn = true;
                return true;
            });
            if (n == 0)
                emit message(tr("No clipping boundary to delete."));
            m_doc->clearSelection();
            finish();
            return true;
        }
        if (isOpt(upper, {"C", "CLIPDEPTH"})) {
            emit message(tr("Clipping depth only applies to 3D views; the drawing is clipped in plan."));
            return true;
        }
        if (isOpt(upper, {"P", "POLYLINE", "GENERATE", "POLILINHA"})) {
            // Polilinha no contorno do recorte (layer atual).
            std::vector<EntityPtr> polys;
            for (quint64 id : m_xcRefs)
                if (const auto ref = std::dynamic_pointer_cast<const BlockReference>(m_doc->entity(id)); ref && ref->clip.size() >= 3) {
                    std::vector<WorldPoint> pts;
                    const Affine t = ref->transform();
                    for (const WorldPoint& q : ref->clip)
                        pts.push_back(t.apply(q));
                    auto pl = std::make_shared<PolylineEntity>(pts, true);
                    pl->props = m_doc->currentProps();
                    pl->props.layer = m_doc->currentLayer();
                    pl->space = ref->space;
                    polys.push_back(pl);
                }
            if (polys.empty())
                emit message(tr("No clipping boundary found."));
            else
                m_doc->addEntities(polys, tr("XClip polyline"));
            m_doc->clearSelection();
            finish();
            return true;
        }
        if (isOpt(upper, {"N", "NEW", "NOVO"})) {
            bool anyClip = false;
            for (quint64 id : m_xcRefs)
                if (const auto ref = std::dynamic_pointer_cast<const BlockReference>(m_doc->entity(id)))
                    anyClip |= !ref->clip.empty();
            m_step = anyClip ? 1 : 2;
            prompt();
            return true;
        }
        return false;
    case 1:
        if (isOpt(upper, {"Y", "YES", "S", "SIM"})) {
            m_step = 2;
            prompt();
            return true;
        }
        if (isOpt(upper, {"N", "NO", "NAO", "NÃO"})) {
            m_doc->clearSelection();
            finish();
            return true;
        }
        return false;
    case 2:
        if (isOpt(upper, {"I", "INVERT", "INVERTER"})) {
            m_xcInvert = !m_xcInvert;
            prompt();
            return true;
        }
        if (isOpt(upper, {"R", "RECTANGULAR", "RETANGULAR"})) {
            m_step = 3;
            prompt();
            return true;
        }
        if (isOpt(upper, {"P", "POLYGONAL", "POLIGONAL"})) {
            m_points.clear();
            m_step = 5;
            prompt();
            return true;
        }
        if (isOpt(upper, {"S", "SELECT", "SELECIONAR"})) {
            m_step = 6;
            prompt();
            return true;
        }
        return false;
    case 5:
        if (isOpt(upper, {"U", "UNDO", "DESFAZER"}) && !m_points.empty()) {
            m_points.pop_back();
            prompt();
            return true;
        }
        return false;
    default:
        return false;
    }
}

bool ToolManager::xcEnter()
{
    if (!xcTool())
        return false;
    switch (m_step) {
    case 0: return xcInput(QString(), QStringLiteral("NEW"));
    case 1: return xcInput(QString(), QStringLiteral("YES"));
    case 2: return xcInput(QString(), QStringLiteral("RECTANGULAR"));
    case 5:
        if (m_points.size() >= 3)
            xcApply(m_points);
        else
            finish();
        return true;
    default:
        finish();
        return true;
    }
}

void ToolManager::xcPreview(std::vector<EntityPtr>& out) const
{
    if (!xcTool())
        return;
    const WorldPoint& c = m_cursor;
    if (m_step == 4 && !m_points.empty()) {
        const WorldPoint a = m_points.front();
        out.push_back(std::make_shared<PolylineEntity>(std::vector<WorldPoint>{a, {c.x, a.y}, c, {a.x, c.y}}, true));
    } else if (m_step == 5 && !m_points.empty()) {
        std::vector<WorldPoint> pts = m_points;
        pts.push_back(c);
        out.push_back(std::make_shared<PolylineEntity>(pts, pts.size() > 2));
    }
}
