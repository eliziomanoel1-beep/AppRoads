// Comandos de sólidos 3D, como no AutoCAD: BOX, WEDGE, CYLINDER, CONE, SPHERE, TORUS, PYRAMID,
// POLYSOLID, EXTRUDE, PRESSPULL, REVOLVE, SWEEP, LOFT, UNION, SUBTRACT, INTERSECT, SLICE,
// FILLETEDGE, CHAMFEREDGE, SHELL, INTERFERE, XEDGES, SEPARATE e MASSPROP.
// A geometria é feita pelo Open CASCADE (Solid3D.cpp).
#include "ToolManager.h"

#include "Document.h"
#include "Solid3D.h"

#include <QLocale>
#include <QRegularExpression>

#include <cmath>

namespace {

using solid3d::V3;

bool soNumber(const QString& s, double& v)
{
    bool ok = false;
    v = QLocale::c().toDouble(QString(s.trimmed()).replace(QLatin1Char(','), QLatin1Char('.')), &ok);
    if (!ok)
        v = QLocale().toDouble(s.trimmed(), &ok);
    return ok;
}

QString fmt(double v) { return QLocale().toString(v, 'f', 4); }

bool opt(const QString& upper, std::initializer_list<const char*> words)
{
    for (const char* w : words)
        if (upper == QString::fromUtf8(w))
            return true;
    return false;
}

// Últimos valores usados (o AutoCAD sugere o anterior entre < >).
double s_radius = 1.0, s_height = 1.0, s_tube = 0.25, s_topRadius = 0.0, s_taper = 0.0, s_revAngle = 360.0;
double s_filletRadius = 1.0, s_shell = 0.1, s_psHeight = 4.0, s_psWidth = 0.25;
int s_sides = 4, s_psJustify = 1; // 0 esquerda, 1 centro, 2 direita
bool s_inscribed = false;

std::shared_ptr<PolylineEntity> rect(const WorldPoint& a, const WorldPoint& b)
{
    return std::make_shared<PolylineEntity>(std::vector<WorldPoint>{a, {b.x, a.y}, b, {a.x, b.y}}, true);
}

std::shared_ptr<PolylineEntity> circle(const WorldPoint& c, double r)
{
    auto pl = std::make_shared<PolylineEntity>(std::vector<WorldPoint>{{c.x + r, c.y}, {c.x - r, c.y}}, true);
    pl->setBulge(0, 1.0);
    pl->setBulge(1, 1.0);
    return pl;
}

// Contorno de uma parede (POLYSOLID) em volta do caminho, com cantos em quina.
std::vector<WorldPoint> wallOutline(const std::vector<WorldPoint>& path, double width, int justify)
{
    const double l = justify == 0 ? width : justify == 1 ? width / 2 : 0.0, r = width - l; // à esquerda / à direita
    auto offsetSide = [&](double d) {
        std::vector<WorldPoint> out;
        const size_t n = path.size();
        for (size_t i = 0; i < n; ++i) {
            WorldPoint nPrev{0, 0}, nNext{0, 0};
            if (i > 0) {
                const WorldPoint t = path[i] - path[i - 1];
                const double len = std::hypot(t.x, t.y);
                nPrev = {-t.y / len, t.x / len};
            }
            if (i + 1 < n) {
                const WorldPoint t = path[i + 1] - path[i];
                const double len = std::hypot(t.x, t.y);
                nNext = {-t.y / len, t.x / len};
            }
            if (i == 0)
                nPrev = nNext;
            if (i + 1 == n)
                nNext = nPrev;
            WorldPoint m{nPrev.x + nNext.x, nPrev.y + nNext.y};
            const double ml = std::hypot(m.x, m.y);
            if (ml < 1e-9) {
                out.push_back(path[i] + nNext * d);
                continue;
            }
            m = m * (1.0 / ml);
            const double cosHalf = std::max(0.2, m.x * nNext.x + m.y * nNext.y);
            out.push_back(path[i] + m * (d / cosHalf));
        }
        return out;
    };
    std::vector<WorldPoint> left = offsetSide(l), right = offsetSide(-r);
    std::vector<WorldPoint> outline = left;
    outline.insert(outline.end(), right.rbegin(), right.rend());
    return outline;
}

} // namespace

bool ToolManager::soTool() const { return m_tool == Tool::Solid; }

std::vector<quint64> ToolManager::soSolids(const std::vector<quint64>& ids) const
{
    std::vector<quint64> out;
    for (quint64 id : ids)
        if (const EntityPtr e = m_doc->entity(id); e && e->type() == EntityType::Modeler
                                                   && static_cast<const ModelerEntity&>(*e).isOwnSolid())
            out.push_back(id);
    return out;
}

void ToolManager::soSelect(const QString& promptText)
{
    m_selecting = true;
    emit message(promptText);
}

void ToolManager::soNext(int step)
{
    m_step = step;
    prompt();
    emit previewChanged();
}

void ToolManager::soCreate(const std::shared_ptr<Entity>& e, const QString& undoName)
{
    if (!e) {
        emit message(tr("Modeling Operation Error: the solid could not be created."));
        return;
    }
    m_doc->addNewEntities({e}, undoName);
}

void ToolManager::soFinishCommand()
{
    m_soVals.clear();
    m_soSetA.clear();
    m_soSetB.clear();
    m_soPicks.clear();
    finish();
}

// Início: comandos que começam selecionando (com o que já estava selecionado, como no AutoCAD).
bool ToolManager::soBegin()
{
    m_soVals.clear();
    m_soSetA.clear();
    m_soSetB.clear();
    m_soPicks.clear();
    m_soNextZ.reset();
    m_soMode = 0;
    m_soObject = 0;
    const QString c = m_soCmd;
    const bool selects = opt(c, {"EXTRUDE", "EXT", "EXTRUDAR", "REVOLVE", "REV", "REVOLUCAO", "SWEEP", "VARREDURA", "LOFT", "UNION", "UNI",
                                 "UNIAO", "UNIÃO", "SUBTRACT", "SU", "SUBTRAIR", "INTERSECT", "IN", "INTERSECAO", "SLICE", "SL", "FATIAR",
                                 "INTERFERE", "INF", "XEDGES", "SEPARATE", "MASSPROP"});
    if (opt(c, {"PYRAMID", "PYR", "PIRAMIDE", "PIRÂMIDE"}))
        emit message(tr("%1 sides %2").arg(s_sides).arg(s_inscribed ? tr("Inscribed") : tr("Circumscribed")));
    if (opt(c, {"POLYSOLID", "PSOLID", "POLISSOLIDO"}))
        emit message(tr("Height = %1, Width = %2, Justification = %3")
                         .arg(fmt(s_psHeight), fmt(s_psWidth), s_psJustify == 0 ? tr("Left") : s_psJustify == 1 ? tr("Center") : tr("Right")));
    if (!selects) {
        m_doc->clearSelection();
        prompt();
        return true;
    }
    if (!m_doc->selection().empty()) {
        // Seleção feita antes do comando (pickfirst).
        soAfterSelection();
        return true;
    }
    QString text = tr("Select objects:");
    if (opt(c, {"EXTRUDE", "EXT", "EXTRUDAR", "REVOLVE", "REV", "REVOLUCAO", "SWEEP", "VARREDURA"}))
        text = tr("Select objects to %1:").arg(opt(c, {"SWEEP", "VARREDURA"}) ? tr("sweep") : opt(c, {"REVOLVE", "REV", "REVOLUCAO"}) ? tr("revolve") : tr("extrude"));
    else if (opt(c, {"LOFT"}))
        text = tr("Select cross sections in lofting order:");
    else if (opt(c, {"SUBTRACT", "SU", "SUBTRAIR"}))
        text = tr("Select solids, surfaces, and regions to subtract from ..");
    else if (opt(c, {"SLICE", "SL", "FATIAR"}))
        text = tr("Select objects to slice:");
    else if (opt(c, {"INTERFERE", "INF"}))
        text = tr("Select first set of objects:");
    else if (opt(c, {"SEPARATE"}))
        text = tr("Select a 3D solid:");
    soSelect(text);
    return true;
}

bool ToolManager::soAfterSelection()
{
    if (!soTool())
        return false;
    const std::vector<quint64> sel(m_doc->selection().begin(), m_doc->selection().end());
    m_doc->clearSelection();
    const QString c = m_soCmd;
    auto profiles = [&](std::vector<quint64>& keep) {
        keep.clear();
        int bad = 0;
        for (quint64 id : sel) {
            solid3d::Profile p;
            if (const EntityPtr e = m_doc->entity(id); e && solid3d::profileOf(*e, p))
                keep.push_back(id);
            else
                ++bad;
        }
        if (bad)
            emit message(tr("%n object(s) are not closed profiles and were ignored.", nullptr, bad));
        return !keep.empty();
    };
    if (opt(c, {"EXTRUDE", "EXT", "EXTRUDAR", "REVOLVE", "REV", "REVOLUCAO", "SWEEP", "VARREDURA"})) {
        if (!profiles(m_soSetA)) {
            soFinishCommand();
            return true;
        }
        soNext(1);
        return true;
    }
    if (opt(c, {"LOFT"})) {
        if (!profiles(m_soSetA) || m_soSetA.size() < 2) {
            emit message(tr("Select at least two closed cross sections."));
            soFinishCommand();
            return true;
        }
        m_soSetA = sel; // na ordem escolhida
        soNext(1);
        return true;
    }
    if (opt(c, {"XEDGES"})) {
        std::vector<EntityPtr> curves;
        for (quint64 id : soSolids(sel)) {
            const auto& s = static_cast<const ModelerEntity&>(*m_doc->entity(id));
            for (auto& e : solid3d::edgesAsCurves(s)) {
                e->props = s.props;
                e->space = s.space;
                curves.push_back(e);
            }
        }
        if (!curves.empty())
            m_doc->addNewEntities(curves, tr("Extract Edges"));
        emit message(tr("%n edge(s) extracted.", nullptr, int(curves.size())));
        soFinishCommand();
        return true;
    }
    if (opt(c, {"MASSPROP"})) {
        for (quint64 id : soSolids(sel)) {
            double vol = 0, area = 0;
            V3 cg;
            if (solid3d::massProps(static_cast<const ModelerEntity&>(*m_doc->entity(id)), vol, area, cg))
                emit message(tr("SOLIDS     Volume: %1   Surface area: %2   Centroid: E %3  N %4  Z %5")
                                 .arg(fmt(vol), fmt(area), fmt(cg.x), fmt(cg.y), fmt(cg.z)));
        }
        soFinishCommand();
        return true;
    }
    const std::vector<quint64> solids = soSolids(sel);
    if (solids.size() < sel.size())
        emit message(tr("%n object(s) are not 3D solids made here and were ignored.", nullptr, int(sel.size() - solids.size())));
    if (solids.empty()) {
        soFinishCommand();
        return true;
    }
    auto list = [&](const std::vector<quint64>& ids) {
        std::vector<const ModelerEntity*> out;
        for (quint64 id : ids)
            out.push_back(static_cast<const ModelerEntity*>(m_doc->entity(id).get()));
        return out;
    };
    // Resultado de uma booleana: substitui o primeiro e apaga os outros.
    auto replaceBy = [&](const std::shared_ptr<ModelerEntity>& r, const std::vector<quint64>& gone, const QString& name) {
        if (!r) {
            emit message(tr("Modeling Operation Error: the operation failed."));
            return;
        }
        const EntityPtr first = m_doc->entity(gone.front());
        r->props = first->props;
        r->space = first->space;
        std::vector<std::pair<quint64, EntityPtr>> changes{{gone.front(), r}};
        for (size_t k = 1; k < gone.size(); ++k)
            changes.push_back({gone[k], nullptr});
        std::vector<EntityPtr> added;
        m_doc->modifyEntities(changes, added, name);
    };
    if (opt(c, {"UNION", "UNI", "UNIAO", "UNIÃO"})) {
        if (solids.size() < 2)
            emit message(tr("At least 2 solids or coplanar regions must be selected."));
        else
            replaceBy(solid3d::boolean(0, list(solids), {}), solids, tr("Union"));
        soFinishCommand();
        return true;
    }
    if (opt(c, {"INTERSECT", "IN", "INTERSECAO"})) {
        if (solids.size() < 2) {
            emit message(tr("At least 2 solids or coplanar regions must be selected."));
        } else {
            std::vector<const ModelerEntity*> rest = list(solids);
            const ModelerEntity* first = rest.front();
            rest.erase(rest.begin());
            QString err;
            auto r = solid3d::boolean(2, {first}, rest, &err);
            if (!r && err == QLatin1String("empty"))
                emit message(tr("The solids do not overlap: nothing left (the objects were kept)."));
            else
                replaceBy(r, solids, tr("Intersect"));
        }
        soFinishCommand();
        return true;
    }
    if (opt(c, {"SUBTRACT", "SU", "SUBTRAIR"})) {
        if (m_step == 0) {
            m_soSetA = solids;
            m_step = 1;
            soSelect(tr("Select solids, surfaces, and regions to subtract .."));
            return true;
        }
        std::vector<quint64> b;
        for (quint64 id : solids)
            if (std::find(m_soSetA.begin(), m_soSetA.end(), id) == m_soSetA.end())
                b.push_back(id);
        if (!b.empty()) {
            std::vector<quint64> gone = m_soSetA;
            gone.insert(gone.end(), b.begin(), b.end());
            replaceBy(solid3d::boolean(1, list(m_soSetA), list(b)), gone, tr("Subtract"));
        }
        soFinishCommand();
        return true;
    }
    if (opt(c, {"INTERFERE", "INF"})) {
        if (m_step == 0) {
            m_soSetA = solids;
            m_step = 1;
            soSelect(tr("Select second set of objects or [check first set] <checK>:"));
            return true;
        }
        m_soSetB = solids;
        soEnter();
        return true;
    }
    if (opt(c, {"SEPARATE"})) {
        int parts = 0;
        for (quint64 id : solids) {
            const auto& s = static_cast<const ModelerEntity&>(*m_doc->entity(id));
            auto pieces = solid3d::slice(s, V3{0, 0, -1e9}, V3{0, 0, 1}, 1);
            if (pieces.size() > 1) {
                std::vector<std::pair<quint64, EntityPtr>> changes{{id, nullptr}};
                std::vector<EntityPtr> added;
                for (auto& p : pieces) {
                    p->props = s.props;
                    p->space = s.space;
                    added.push_back(p);
                }
                parts += int(pieces.size());
                m_doc->modifyEntities(changes, added, tr("Separate"));
            }
        }
        emit message(parts ? tr("%n solid(s) created.", nullptr, parts) : tr("The solid has only one lump."));
        soFinishCommand();
        return true;
    }
    if (opt(c, {"SLICE", "SL", "FATIAR"})) {
        m_soSetA = solids;
        soNext(1);
        return true;
    }
    soFinishCommand();
    return true;
}

bool ToolManager::soPickStep() const
{
    if (!soTool() || m_selecting)
        return false;
    const QString c = m_soCmd;
    if (opt(c, {"FILLETEDGE", "CHAMFEREDGE"}))
        return m_step == 0;
    if (opt(c, {"SHELL"}))
        return m_step == 0;
    if (opt(c, {"PRESSPULL"}))
        return m_step == 0;
    if (opt(c, {"SWEEP", "VARREDURA"}))
        return m_step == 1;
    if (opt(c, {"EXTRUDE", "EXT", "EXTRUDAR"}))
        return m_step == 2;
    return false;
}

bool ToolManager::soPrompt(QString& text) const
{
    if (!soTool())
        return false;
    const QString c = m_soCmd;
    const QString h = tr("<%1>").arg(fmt(s_height));
    if (opt(c, {"BOX", "CAIXA", "WEDGE", "WE", "CUNHA"})) {
        switch (m_step) {
        case 0: text = tr("Specify first corner or [Center]:"); break;
        case 1: text = tr("Specify other corner or [Cube/Length]:"); break;
        case 2: text = tr("Specify height or [2Point] %1:").arg(h); break;
        case 3: text = tr("Specify length:"); break;
        case 4: text = tr("Specify length:"); break;
        case 5: text = tr("Specify width:"); break;
        case 10: text = tr("Specify center:"); break;
        default: text = tr("Specify other corner or [Cube/Length]:"); break;
        }
        return true;
    }
    if (opt(c, {"CYLINDER", "CYL", "CILINDRO", "CONE"})) {
        const bool cone = c == QLatin1String("CONE");
        switch (m_step) {
        case 0: text = tr("Specify center point of base or [3P/2P/Ttr/Elliptical]:"); break;
        case 1: text = tr("Specify base radius or [Diameter] <%1>:").arg(fmt(s_radius)); break;
        case 2:
            text = cone ? tr("Specify height or [2Point/Axis endpoint/Top radius] %1:").arg(h)
                        : tr("Specify height or [2Point/Axis endpoint] %1:").arg(h);
            break;
        case 3: text = tr("Specify top radius <%1>:").arg(fmt(s_topRadius)); break;
        case 11: text = tr("Specify diameter <%1>:").arg(fmt(2 * s_radius)); break;
        }
        return true;
    }
    if (opt(c, {"SPHERE", "ESFERA"})) {
        text = m_step == 0 ? tr("Specify center point or [3P/2P/Ttr]:")
               : m_step == 11 ? tr("Specify diameter <%1>:").arg(fmt(2 * s_radius))
                              : tr("Specify radius or [Diameter] <%1>:").arg(fmt(s_radius));
        return true;
    }
    if (opt(c, {"TORUS", "TOR", "TOROIDE"})) {
        switch (m_step) {
        case 0: text = tr("Specify center point or [3P/2P/Ttr]:"); break;
        case 1: text = tr("Specify radius or [Diameter] <%1>:").arg(fmt(s_radius)); break;
        case 11: text = tr("Specify diameter <%1>:").arg(fmt(2 * s_radius)); break;
        case 2: text = tr("Specify tube radius or [2Point/Diameter] <%1>:").arg(fmt(s_tube)); break;
        case 12: text = tr("Specify tube diameter <%1>:").arg(fmt(2 * s_tube)); break;
        }
        return true;
    }
    if (opt(c, {"PYRAMID", "PYR", "PIRAMIDE", "PIRÂMIDE"})) {
        switch (m_step) {
        case 0: text = tr("Specify center point of base or [Edge/Sides]:"); break;
        case 1:
            text = s_inscribed ? tr("Specify base radius or [Circumscribed] <%1>:").arg(fmt(s_radius))
                               : tr("Specify base radius or [Inscribed] <%1>:").arg(fmt(s_radius));
            break;
        case 2: text = tr("Specify height or [2Point/Axis endpoint/Top radius] %1:").arg(h); break;
        case 3: text = tr("Specify top radius <%1>:").arg(fmt(s_topRadius)); break;
        case 5: text = tr("Enter number of sides <%1>:").arg(s_sides); break;
        }
        return true;
    }
    if (opt(c, {"POLYSOLID", "PSOLID", "POLISSOLIDO"})) {
        switch (m_step) {
        case 0: text = tr("Specify start point or [Object/Height/Width/Justify] <Object>:"); break;
        case 1: text = m_points.size() < 3 ? tr("Specify next point or [Arc/Undo]:") : tr("Specify next point or [Arc/Close/Undo]:"); break;
        case 6: text = tr("Specify height <%1>:").arg(fmt(s_psHeight)); break;
        case 7: text = tr("Specify width <%1>:").arg(fmt(s_psWidth)); break;
        case 8: text = tr("Enter justification [Left/Center/Right] <%1>:").arg(s_psJustify == 0 ? tr("Left") : s_psJustify == 1 ? tr("Center") : tr("Right")); break;
        }
        return true;
    }
    if (opt(c, {"EXTRUDE", "EXT", "EXTRUDAR"})) {
        switch (m_step) {
        case 1: text = tr("Specify height of extrusion or [Direction/Path/Taper angle/Expression] %1:").arg(h); break;
        case 2: text = tr("Select extrusion path or [Taper angle]:"); break;
        case 3: text = tr("Specify angle of taper for extrusion <%1>:").arg(fmt(s_taper)); break;
        }
        return true;
    }
    if (opt(c, {"PRESSPULL"})) {
        text = m_step == 0 ? tr("Select object or bounded area:") : tr("Specify extrusion height %1:").arg(h);
        return true;
    }
    if (opt(c, {"REVOLVE", "REV", "REVOLUCAO"})) {
        switch (m_step) {
        case 1: text = tr("Specify axis start point or define axis by [Object/X/Y/Z] <Object>:"); break;
        case 2: text = tr("Specify axis endpoint:"); break;
        case 3: text = tr("Specify angle of revolution or [STart angle/Reverse/EXpression] <%1>:").arg(fmt(s_revAngle)); break;
        case 4: text = tr("Select an object to define the axis:"); break;
        }
        return true;
    }
    if (opt(c, {"SWEEP", "VARREDURA"})) {
        text = tr("Select sweep path or [Alignment/Base point/Scale/Twist]:");
        return true;
    }
    if (opt(c, {"LOFT"})) {
        text = tr("Enter an option [Guides/Path/Cross sections only/Settings] <Cross sections only>:");
        return true;
    }
    if (opt(c, {"SLICE", "SL", "FATIAR"})) {
        switch (m_step) {
        case 1: text = tr("Specify start point of slicing plane or [planar Object/Surface/Zaxis/View/XY/YZ/ZX/3points] <3points>:"); break;
        case 2: text = tr("Specify second point on plane:"); break;
        case 3: text = tr("Specify a point on desired side or [keep Both sides] <Both>:"); break;
        case 4: text = tr("Specify a point on the plane <0,0,0>:"); break;
        }
        return true;
    }
    if (opt(c, {"FILLETEDGE", "CHAMFEREDGE"})) {
        const bool chamfer = c == QLatin1String("CHAMFEREDGE");
        if (m_step == 0)
            text = chamfer ? tr("Select an edge or [Loop/Distance] (Distance = %1):").arg(fmt(s_filletRadius))
                           : tr("Select an edge or [Chain/Loop/Radius] (Radius = %1):").arg(fmt(s_filletRadius));
        else
            text = chamfer ? tr("Specify distance <%1>:").arg(fmt(s_filletRadius)) : tr("Enter fillet radius <%1>:").arg(fmt(s_filletRadius));
        return true;
    }
    if (opt(c, {"SHELL"})) {
        text = m_step == 0 ? (m_soObject ? tr("Remove faces or [Undo/Add/ALL] (Enter = done):") : tr("Select a 3D solid:"))
                           : tr("Enter the shell offset distance <%1>:").arg(fmt(s_shell));
        return true;
    }
    if (opt(c, {"INTERFERE", "INF"})) {
        text = tr("Select second set of objects or [check first set] <checK>:");
        return true;
    }
    text = tr("Select objects:");
    return true;
}

// Valor digitado (ou distância medida com dois cliques) no passo atual.
bool ToolManager::soValue(double v)
{
    const QString c = m_soCmd;
    const V3 base{m_points.empty() ? 0.0 : m_points.front().x, m_points.empty() ? 0.0 : m_points.front().y, m_soZ};
    if (opt(c, {"BOX", "CAIXA", "WEDGE", "WE", "CUNHA"})) {
        const bool wedge = !opt(c, {"BOX", "CAIXA"});
        auto build = [&](double dx, double dy, double dz) {
            soCreate(wedge ? solid3d::wedge(base, dx, dy, dz) : solid3d::box(base, dx, dy, dz), wedge ? tr("Wedge") : tr("Box"));
            soFinishCommand();
        };
        if (m_step == 2) {
            if (v == 0.0)
                return false;
            s_height = v;
            if (m_soVals.size() >= 2) {
                build(m_soVals[0], m_soVals[1], v);
            } else {
                const WorldPoint b = m_points.back();
                build(b.x - base.x, b.y - base.y, v);
            }
            return true;
        }
        if (m_step == 3 && v != 0.0) {
            build(v, v, v);
            return true;
        }
        if (m_step == 4 && v != 0.0) {
            m_soVals = {v};
            soNext(5);
            return true;
        }
        if (m_step == 5 && v != 0.0) {
            m_soVals.push_back(v);
            soNext(2);
            return true;
        }
        return false;
    }
    if (opt(c, {"CYLINDER", "CYL", "CILINDRO", "CONE"})) {
        const bool cone = c == QLatin1String("CONE");
        if ((m_step == 1 || m_step == 11) && v > 0.0) {
            s_radius = m_step == 11 ? v / 2.0 : v;
            if (cone)
                s_topRadius = 0.0;
            soNext(2);
            return true;
        }
        if (m_step == 3 && v >= 0.0) {
            s_topRadius = v;
            soNext(2);
            return true;
        }
        if (m_step == 2 && v != 0.0) {
            s_height = v;
            soCreate(cone ? solid3d::cone(base, s_radius, s_topRadius, v) : solid3d::cylinder(base, s_radius, v), cone ? tr("Cone") : tr("Cylinder"));
            soFinishCommand();
            return true;
        }
        return false;
    }
    if (opt(c, {"SPHERE", "ESFERA"})) {
        if ((m_step == 1 || m_step == 11) && v > 0.0) {
            s_radius = m_step == 11 ? v / 2.0 : v;
            soCreate(solid3d::sphere(base, s_radius), tr("Sphere"));
            soFinishCommand();
            return true;
        }
        return false;
    }
    if (opt(c, {"TORUS", "TOR", "TOROIDE"})) {
        if ((m_step == 1 || m_step == 11) && v > 0.0) {
            s_radius = m_step == 11 ? v / 2.0 : v;
            soNext(2);
            return true;
        }
        if ((m_step == 2 || m_step == 12) && v > 0.0) {
            s_tube = m_step == 12 ? v / 2.0 : v;
            soCreate(solid3d::torus(base, s_radius, s_tube), tr("Torus"));
            soFinishCommand();
            return true;
        }
        return false;
    }
    if (opt(c, {"PYRAMID", "PYR", "PIRAMIDE", "PIRÂMIDE"})) {
        if (m_step == 5) {
            if (v < 3 || v > 32) {
                emit message(tr("Enter an integer between 3 and 32."));
                return true;
            }
            s_sides = int(v);
            soNext(0);
            return true;
        }
        if (m_step == 1 && v > 0.0) {
            s_radius = v;
            m_soVals = {kPi / 2.0 - kPi / s_sides}; // lado de baixo na horizontal
            soNext(2);
            return true;
        }
        if (m_step == 3 && v >= 0.0) {
            s_topRadius = v;
            soNext(2);
            return true;
        }
        if (m_step == 2 && v != 0.0) {
            s_height = v;
            // Circunscrito: o raio vai até o meio do lado (o AutoCAD usa o raio do círculo de dentro).
            const double k = s_inscribed ? 1.0 : 1.0 / std::cos(kPi / s_sides);
            const double a0 = m_soVals.empty() ? kPi / 2.0 - kPi / s_sides : m_soVals[0];
            soCreate(solid3d::pyramid(base, s_sides, s_radius * k, a0, s_topRadius * k, v), tr("Pyramid"));
            soFinishCommand();
            return true;
        }
        return false;
    }
    if (opt(c, {"POLYSOLID", "PSOLID", "POLISSOLIDO"})) {
        if (m_step == 6 && v > 0.0) {
            s_psHeight = v;
            soNext(0);
            return true;
        }
        if (m_step == 7 && v > 0.0) {
            s_psWidth = v;
            soNext(0);
            return true;
        }
        return false;
    }
    if (opt(c, {"EXTRUDE", "EXT", "EXTRUDAR", "PRESSPULL"})) {
        if (m_step == 3) {
            if (std::abs(v) >= 90.0)
                return false;
            s_taper = v;
            soNext(1);
            return true;
        }
        if (m_step == 1 && v != 0.0) {
            s_height = v;
            std::vector<EntityPtr> made;
            std::vector<std::pair<quint64, EntityPtr>> gone;
            for (quint64 id : m_soSetA) {
                const EntityPtr e = m_doc->entity(id);
                solid3d::Profile p;
                if (!e || !solid3d::profileOf(*e, p))
                    continue;
                auto s = solid3d::extrude(p, v, s_taper);
                if (!s)
                    continue;
                s->props = e->props;
                s->space = e->space;
                made.push_back(s);
                gone.push_back({id, nullptr}); // DELOBJ: o perfil vira o sólido
            }
            if (made.empty()) {
                emit message(tr("Modeling Operation Error: the solid could not be created."));
            } else {
                m_doc->modifyEntities(gone, made, c == QLatin1String("PRESSPULL") ? tr("Presspull") : tr("Extrude"));
                emit message(tr("%n solid(s) created.", nullptr, int(made.size())));
            }
            soFinishCommand();
            return true;
        }
        return false;
    }
    if (opt(c, {"REVOLVE", "REV", "REVOLUCAO"}) && m_step == 3 && v != 0.0) {
        s_revAngle = std::clamp(v, -360.0, 360.0);
        const V3 a{m_points[0].x, m_points[0].y, m_soZ}, b{m_points[1].x, m_points[1].y, m_soZ};
        std::vector<EntityPtr> made;
        std::vector<std::pair<quint64, EntityPtr>> gone;
        for (quint64 id : m_soSetA) {
            const EntityPtr e = m_doc->entity(id);
            solid3d::Profile p;
            if (!e || !solid3d::profileOf(*e, p))
                continue;
            const V3 aa{a.x, a.y, p.z}, bb{b.x, b.y, p.z};
            if (auto s = solid3d::revolve(p, aa, bb, s_revAngle)) {
                s->props = e->props;
                s->space = e->space;
                made.push_back(s);
                gone.push_back({id, nullptr});
            }
        }
        if (made.empty())
            emit message(tr("Modeling Operation Error: the solid could not be created."));
        else
            m_doc->modifyEntities(gone, made, tr("Revolve"));
        soFinishCommand();
        return true;
    }
    if (opt(c, {"FILLETEDGE", "CHAMFEREDGE"}) && m_step == 1 && v > 0.0) {
        s_filletRadius = v;
        soNext(0);
        return true;
    }
    if (opt(c, {"SHELL"}) && m_step == 1 && v > 0.0) {
        s_shell = v;
        const auto& s = static_cast<const ModelerEntity&>(*m_doc->entity(m_soObject));
        std::vector<V3> faces;
        for (const auto& [id, p] : m_soPicks)
            faces.push_back({p.x, p.y, 0.0});
        auto r = solid3d::shell(s, v, faces);
        if (r) {
            r->props = s.props;
            r->space = s.space;
            m_doc->replaceEntities({{m_soObject, r}}, tr("Shell"));
        } else {
            emit message(tr("Modeling Operation Error: the wall is too thick for this solid."));
        }
        soFinishCommand();
        return true;
    }
    return false;
}

bool ToolManager::soPoint(const WorldPoint& p)
{
    if (!soTool() || m_selecting)
        return false;
    const QString c = m_soCmd;
    const double z = m_soNextZ ? *m_soNextZ : m_cursorZ;
    m_soNextZ.reset();
    auto dist = [&](const WorldPoint& a) { return std::hypot(p.x - a.x, p.y - a.y); };
    // Passo que pede um valor: o clique mede a distância desde o último ponto.
    auto valueFromPoint = [&]() {
        if (!m_points.empty())
            soValue(dist(m_points.back()));
    };
    if (opt(c, {"BOX", "CAIXA", "WEDGE", "WE", "CUNHA"})) {
        if (m_step == 0) {
            m_points = {p};
            m_soZ = z;
            soNext(1);
        } else if (m_step == 10) {
            m_points = {p};
            m_soZ = z;
            m_soMode = 1; // pelo centro
            soNext(1);
        } else if (m_step == 1) {
            if (m_soMode == 1) {
                const WorldPoint cc = m_points.front();
                m_points = {cc * 2.0 - p, p};
            } else {
                m_points.push_back(p);
            }
            if (std::abs(m_points[1].x - m_points[0].x) < 1e-9 || std::abs(m_points[1].y - m_points[0].y) < 1e-9) {
                emit message(tr("The corners must not be on the same line."));
                m_points.resize(1);
                return true;
            }
            soNext(2);
        } else {
            valueFromPoint();
        }
        return true;
    }
    if (opt(c, {"CYLINDER", "CYL", "CILINDRO", "CONE", "SPHERE", "ESFERA", "TORUS", "TOR", "TOROIDE", "PYRAMID", "PYR", "PIRAMIDE", "PIRÂMIDE"})) {
        if (m_step == 0) {
            m_points = {p};
            m_soZ = z;
            soNext(1);
            return true;
        }
        if (m_step == 1 && opt(c, {"PYRAMID", "PYR", "PIRAMIDE", "PIRÂMIDE"})) {
            const WorldPoint cc = m_points.front();
            s_radius = dist(cc);
            if (s_radius <= 0.0)
                return true;
            // O ponto marca o meio de um lado (circunscrito) ou um vértice (inscrito).
            const double ang = std::atan2(p.y - cc.y, p.x - cc.x);
            m_soVals = {s_inscribed ? ang : ang - kPi / s_sides};
            soNext(2);
            return true;
        }
        if (m_step == 2 && opt(c, {"TORUS", "TOR", "TOROIDE"})) {
            // Raio do tubo: distância do ponto ao círculo do toro.
            soValue(std::abs(dist(m_points.front()) - s_radius));
            return true;
        }
        if (m_step == 2 && !m_points.empty()) {
            soValue(dist(m_points.front()) > 0 ? dist(m_points.front()) : 0.0);
            return true;
        }
        if (!m_points.empty())
            soValue(dist(m_points.front()));
        return true;
    }
    if (opt(c, {"POLYSOLID", "PSOLID", "POLISSOLIDO"})) {
        if (m_step == 0) {
            m_points = {p};
            m_soZ = z;
            soNext(1);
        } else if (m_step == 1) {
            if (dist(m_points.back()) > 1e-9)
                m_points.push_back(p);
            prompt();
            emit previewChanged();
        }
        return true;
    }
    if (opt(c, {"EXTRUDE", "EXT", "EXTRUDAR"})) {
        if (m_step == 2) {
            const quint64 id = pickAt(p);
            const EntityPtr path = id ? m_doc->entity(id) : nullptr;
            if (!path) {
                emit message(tr("No object found there."));
                return true;
            }
            std::vector<EntityPtr> made;
            std::vector<std::pair<quint64, EntityPtr>> gone;
            for (quint64 pid : m_soSetA) {
                const EntityPtr e = m_doc->entity(pid);
                solid3d::Profile pr;
                if (!e || pid == id || !solid3d::profileOf(*e, pr))
                    continue;
                if (auto s = solid3d::sweep(pr, *path)) {
                    s->props = e->props;
                    s->space = e->space;
                    made.push_back(s);
                    gone.push_back({pid, nullptr});
                }
            }
            if (made.empty())
                emit message(tr("Modeling Operation Error: the solid could not be created."));
            else
                m_doc->modifyEntities(gone, made, tr("Extrude"));
            soFinishCommand();
            return true;
        }
        if (m_step == 1 && !m_soSetA.empty()) {
            // Altura pelo clique: distância do perfil ao ponto (na planta não há Z: usa a distância ao primeiro ponto do perfil).
            if (m_points.empty()) {
                m_points = {p};
                emit message(tr("Specify second point:"));
            } else {
                soValue(dist(m_points.back()));
            }
        }
        return true;
    }
    if (opt(c, {"PRESSPULL"})) {
        if (m_step == 0) {
            const quint64 id = pickAt(p);
            solid3d::Profile pr;
            const EntityPtr e = id ? m_doc->entity(id) : nullptr;
            if (!e || !solid3d::profileOf(*e, pr)) {
                emit message(tr("Select a closed object (polyline, circle, region)."));
                return true;
            }
            m_soSetA = {id};
            m_points = {p};
            m_soCmd = QStringLiteral("PRESSPULL");
            soNext(1);
        } else {
            valueFromPoint();
        }
        return true;
    }
    if (opt(c, {"REVOLVE", "REV", "REVOLUCAO"})) {
        if (m_step == 1) {
            m_points = {p};
            m_soZ = z;
            soNext(2);
        } else if (m_step == 2) {
            if (dist(m_points.front()) < 1e-9)
                return true;
            m_points.push_back(p);
            soNext(3);
        } else if (m_step == 4) {
            const quint64 id = pickAt(p);
            const EntityPtr e = id ? m_doc->entity(id) : nullptr;
            if (!e || e->type() != EntityType::Line) {
                emit message(tr("Select a line to define the axis."));
                return true;
            }
            const auto& l = static_cast<const LineEntity&>(*e);
            m_points = {l.start, l.end};
            m_soZ = l.elevation;
            soNext(3);
        } else if (m_step == 3) {
            const WorldPoint a = m_points[0];
            soValue(std::atan2(p.y - a.y, p.x - a.x) * 180.0 / kPi);
        }
        return true;
    }
    if (opt(c, {"SWEEP", "VARREDURA"}) && m_step == 1) {
        const quint64 id = pickAt(p);
        const EntityPtr path = id ? m_doc->entity(id) : nullptr;
        if (!path) {
            emit message(tr("No object found there."));
            return true;
        }
        std::vector<EntityPtr> made;
        std::vector<std::pair<quint64, EntityPtr>> gone;
        for (quint64 pid : m_soSetA) {
            const EntityPtr e = m_doc->entity(pid);
            solid3d::Profile pr;
            if (!e || pid == id || !solid3d::profileOf(*e, pr))
                continue;
            if (auto s = solid3d::sweep(pr, *path)) {
                s->props = e->props;
                s->space = e->space;
                made.push_back(s);
                gone.push_back({pid, nullptr});
            }
        }
        if (made.empty())
            emit message(tr("Modeling Operation Error: the solid could not be created."));
        else
            m_doc->modifyEntities(gone, made, tr("Sweep"));
        soFinishCommand();
        return true;
    }
    if (opt(c, {"SLICE", "SL", "FATIAR"})) {
        if (m_step == 1) {
            m_points = {p};
            m_soZ = z;
            soNext(2);
        } else if (m_step == 2) {
            if (dist(m_points.front()) < 1e-9)
                return true;
            m_points.push_back(p);
            m_soMode = 0; // plano vertical pelos dois pontos
            soNext(3);
        } else if (m_step == 4) {
            m_points = {p};
            m_soZ = z;
            soNext(3);
        } else if (m_step == 3) {
            m_soVals = {p.x, p.y, z};
            soEnter();
        }
        return true;
    }
    if (opt(c, {"FILLETEDGE", "CHAMFEREDGE"}) && m_step == 0) {
        const quint64 id = pickAt(p);
        if (soSolids({id}).empty()) {
            emit message(tr("Select an edge of a 3D solid."));
            return true;
        }
        m_soPicks.push_back({id, p});
        emit message(tr("%n edge(s) selected for fillet.", nullptr, int(m_soPicks.size())));
        prompt();
        return true;
    }
    if (opt(c, {"SHELL"}) && m_step == 0) {
        const quint64 id = pickAt(p);
        if (!m_soObject) {
            if (soSolids({id}).empty()) {
                emit message(tr("Select a 3D solid."));
                return true;
            }
            m_soObject = id;
            prompt();
            return true;
        }
        m_soPicks.push_back({id, p});
        emit message(tr("%n face(s) found, 1 removed.", nullptr, 1));
        prompt();
        return true;
    }
    return true;
}

bool ToolManager::soInput(const QString& text, const QString& upper)
{
    if (!soTool() || m_selecting)
        return false;
    const QString c = m_soCmd;
    // Ponto com Z: E,N,Z
    const QStringList parts = text.trimmed().split(QRegularExpression(QStringLiteral("[,;\\s]+")), Qt::SkipEmptyParts);
    if (parts.size() == 3 && !text.contains(QLatin1Char('@'))) {
        double x = 0, y = 0, z = 0;
        if (soNumber(parts[0], x) && soNumber(parts[1], y) && soNumber(parts[2], z)) {
            m_soNextZ = z;
            pointPicked({x, y});
            return true;
        }
    }
    double v = 0.0;
    if (parts.size() == 1 && soNumber(text, v))
        return soValue(v) || (emit message(tr("Invalid value.")), true);
    // Opções de cada comando
    if (opt(c, {"BOX", "CAIXA", "WEDGE", "WE", "CUNHA"})) {
        if (m_step == 0 && opt(upper, {"C", "CENTER", "CENTRO"})) {
            soNext(10);
            return true;
        }
        if (m_step == 1 && opt(upper, {"C", "CUBE", "CUBO"})) {
            soNext(3);
            return true;
        }
        if (m_step == 1 && opt(upper, {"L", "LENGTH", "COMPRIMENTO"})) {
            soNext(4);
            return true;
        }
        if (m_step == 2 && opt(upper, {"2P", "2POINT"})) {
            m_points.push_back(m_points.back());
            emit message(tr("Specify first point:"));
            return true;
        }
    }
    if (opt(c, {"CYLINDER", "CYL", "CILINDRO", "CONE", "SPHERE", "ESFERA", "TORUS", "TOR", "TOROIDE"})) {
        if ((m_step == 1) && opt(upper, {"D", "DIAMETER", "DIAMETRO", "DIÂMETRO"})) {
            soNext(11);
            return true;
        }
        if (m_step == 2 && opt(c, {"TORUS", "TOR", "TOROIDE"}) && opt(upper, {"D", "DIAMETER", "DIAMETRO"})) {
            soNext(12);
            return true;
        }
        if (m_step == 2 && c == QLatin1String("CONE") && opt(upper, {"T", "TOP", "TOPO"})) {
            soNext(3);
            return true;
        }
    }
    if (opt(c, {"PYRAMID", "PYR", "PIRAMIDE", "PIRÂMIDE"})) {
        if (m_step == 0 && opt(upper, {"S", "SIDES", "LADOS"})) {
            soNext(5);
            return true;
        }
        if (m_step == 1 && opt(upper, {"I", "INSCRIBED", "INSCRITO", "C", "CIRCUMSCRIBED", "CIRCUNSCRITO"})) {
            s_inscribed = upper.startsWith(QLatin1Char('I'));
            prompt();
            return true;
        }
        if (m_step == 2 && opt(upper, {"T", "TOP", "TOPO"})) {
            soNext(3);
            return true;
        }
    }
    if (opt(c, {"POLYSOLID", "PSOLID", "POLISSOLIDO"})) {
        if (m_step == 0 && opt(upper, {"H", "HEIGHT", "ALTURA"})) {
            soNext(6);
            return true;
        }
        if (m_step == 0 && opt(upper, {"W", "WIDTH", "LARGURA"})) {
            soNext(7);
            return true;
        }
        if (m_step == 0 && opt(upper, {"J", "JUSTIFY", "JUSTIFICAR"})) {
            soNext(8);
            return true;
        }
        if (m_step == 8) {
            s_psJustify = upper.startsWith(QLatin1Char('L')) || upper.startsWith(QLatin1Char('E')) ? 0 : upper.startsWith(QLatin1Char('R')) || upper.startsWith(QLatin1Char('D')) ? 2 : 1;
            soNext(0);
            return true;
        }
        if (m_step == 1 && opt(upper, {"U", "UNDO", "DESFAZER"})) {
            if (m_points.size() > 1)
                m_points.pop_back();
            prompt();
            emit previewChanged();
            return true;
        }
        if (m_step == 1 && opt(upper, {"C", "CLOSE", "FECHAR"}) && m_points.size() >= 3) {
            m_points.push_back(m_points.front());
            soEnter();
            return true;
        }
    }
    if (opt(c, {"EXTRUDE", "EXT", "EXTRUDAR"})) {
        if (m_step == 1 && opt(upper, {"P", "PATH", "CAMINHO"})) {
            soNext(2);
            return true;
        }
        if ((m_step == 1 || m_step == 2) && opt(upper, {"T", "TAPER", "INCLINACAO"})) {
            soNext(3);
            return true;
        }
    }
    if (opt(c, {"REVOLVE", "REV", "REVOLUCAO"}) && m_step == 1) {
        if (opt(upper, {"O", "OBJECT", "OBJETO"})) {
            soNext(4);
            return true;
        }
        const double z = 0.0;
        if (opt(upper, {"X", "Y", "Z"})) {
            m_points = {{0, 0}, upper == QLatin1String("X") ? WorldPoint{1, 0} : WorldPoint{0, 1}};
            m_soZ = z;
            if (upper == QLatin1String("Z")) {
                emit message(tr("The Z axis is perpendicular to the profile: choose another axis."));
                return true;
            }
            soNext(3);
            return true;
        }
    }
    if (opt(c, {"SLICE", "SL", "FATIAR"})) {
        if (m_step == 1 && opt(upper, {"XY", "YZ", "ZX"})) {
            m_soMode = upper == QLatin1String("XY") ? 1 : upper == QLatin1String("YZ") ? 2 : 3;
            soNext(4);
            return true;
        }
        if (m_step == 3 && opt(upper, {"B", "BOTH", "AMBOS"})) {
            soEnter();
            return true;
        }
    }
    if (opt(c, {"FILLETEDGE", "CHAMFEREDGE"}) && m_step == 0 && opt(upper, {"R", "RADIUS", "RAIO", "D", "DISTANCE", "DISTANCIA"})) {
        soNext(1);
        return true;
    }
    if (opt(c, {"SHELL"}) && m_step == 0 && m_soObject && opt(upper, {"U", "UNDO"})) {
        if (!m_soPicks.empty())
            m_soPicks.pop_back();
        prompt();
        return true;
    }
    if (opt(c, {"INTERFERE", "INF"}) && opt(upper, {"K", "CHECK"})) {
        soEnter();
        return true;
    }
    return false;
}

bool ToolManager::soEnter()
{
    if (!soTool() || m_selecting)
        return false;
    const QString c = m_soCmd;
    // Enter = valor sugerido < > nos passos de número.
    auto useDefault = [&](double v) {
        if (!soValue(v))
            soFinishCommand();
        return true;
    };
    if (opt(c, {"BOX", "CAIXA", "WEDGE", "WE", "CUNHA"}) && m_step == 2)
        return useDefault(s_height);
    if (opt(c, {"CYLINDER", "CYL", "CILINDRO", "CONE", "SPHERE", "ESFERA", "TORUS", "TOR", "TOROIDE", "PYRAMID", "PYR", "PIRAMIDE", "PIRÂMIDE"})) {
        switch (m_step) {
        case 1: return useDefault(s_radius);
        case 11: return useDefault(2 * s_radius);
        case 2: return useDefault(opt(c, {"TORUS", "TOR", "TOROIDE"}) ? s_tube : s_height);
        case 12: return useDefault(2 * s_tube);
        case 3: return useDefault(s_topRadius);
        case 5: return useDefault(s_sides);
        default: break;
        }
    }
    if (opt(c, {"POLYSOLID", "PSOLID", "POLISSOLIDO"})) {
        if (m_step == 6)
            return useDefault(s_psHeight);
        if (m_step == 7)
            return useDefault(s_psWidth);
        if (m_step == 8) {
            soNext(0);
            return true;
        }
        if (m_step == 1 && m_points.size() >= 2) {
            solid3d::Profile pr;
            pr.points = wallOutline(m_points, s_psWidth, s_psJustify);
            pr.z = m_soZ;
            soCreate(solid3d::extrude(pr, s_psHeight), tr("Polysolid"));
        }
        soFinishCommand();
        return true;
    }
    if (opt(c, {"EXTRUDE", "EXT", "EXTRUDAR", "PRESSPULL"})) {
        if (m_step == 1)
            return useDefault(s_height);
        if (m_step == 3)
            return useDefault(s_taper);
    }
    if (opt(c, {"REVOLVE", "REV", "REVOLUCAO"})) {
        if (m_step == 1) {
            soNext(4);
            return true;
        }
        if (m_step == 3)
            return useDefault(s_revAngle);
    }
    if (opt(c, {"LOFT"}) && m_step == 1) {
        std::vector<solid3d::Profile> sections;
        std::vector<std::pair<quint64, EntityPtr>> gone;
        EntityPtr first;
        for (quint64 id : m_soSetA) {
            const EntityPtr e = m_doc->entity(id);
            solid3d::Profile p;
            if (e && solid3d::profileOf(*e, p)) {
                sections.push_back(p);
                gone.push_back({id, nullptr});
                if (!first)
                    first = e;
            }
        }
        auto s = solid3d::loft(sections);
        if (!s) {
            emit message(tr("Modeling Operation Error: the cross sections must be at different heights (elevation)."));
        } else {
            s->props = first->props;
            s->space = first->space;
            std::vector<EntityPtr> made{s};
            m_doc->modifyEntities(gone, made, tr("Loft"));
        }
        soFinishCommand();
        return true;
    }
    if (opt(c, {"SLICE", "SL", "FATIAR"})) {
        if (m_step == 1) { // <3points>: aqui, dois pontos na planta (plano vertical)
            prompt();
            return true;
        }
        if (m_step == 4) {
            m_points = {{0, 0}};
            m_soZ = 0.0;
            soNext(3);
            return true;
        }
        if (m_step != 3)
            return true;
        V3 point{m_points[0].x, m_points[0].y, m_soZ}, normal{0, 0, 1};
        if (m_soMode == 0) {
            const WorldPoint d = m_points[1] - m_points[0];
            normal = {-d.y, d.x, 0.0};
        } else if (m_soMode == 2) {
            normal = {1, 0, 0};
        } else if (m_soMode == 3) {
            normal = {0, 1, 0};
        }
        int keep = 0;
        if (m_soVals.size() == 3) {
            const double s = (m_soVals[0] - point.x) * normal.x + (m_soVals[1] - point.y) * normal.y + (m_soVals[2] - point.z) * normal.z;
            keep = s >= 0 ? 1 : 2;
        }
        int made = 0;
        for (quint64 id : m_soSetA) {
            const auto& s = static_cast<const ModelerEntity&>(*m_doc->entity(id));
            auto pieces = solid3d::slice(s, point, normal, keep);
            if (pieces.empty())
                continue;
            std::vector<std::pair<quint64, EntityPtr>> changes{{id, nullptr}};
            std::vector<EntityPtr> added;
            for (auto& p : pieces) {
                p->props = s.props;
                p->space = s.space;
                added.push_back(p);
            }
            made += int(pieces.size());
            m_doc->modifyEntities(changes, added, tr("Slice"));
        }
        if (!made)
            emit message(tr("The plane does not cut the selected solids."));
        soFinishCommand();
        return true;
    }
    if (opt(c, {"FILLETEDGE", "CHAMFEREDGE"})) {
        if (m_step == 1)
            return useDefault(s_filletRadius);
        // Enter: arredonda as arestas escolhidas (por sólido).
        std::map<quint64, std::vector<V3>> bySolid;
        for (const auto& [id, p] : m_soPicks)
            bySolid[id].push_back({p.x, p.y, 0.0});
        for (const auto& [id, pts] : bySolid) {
            const auto& s = static_cast<const ModelerEntity&>(*m_doc->entity(id));
            auto r = solid3d::filletEdges(s, s_filletRadius, pts, c == QLatin1String("CHAMFEREDGE"));
            if (r) {
                r->props = s.props;
                r->space = s.space;
                m_doc->replaceEntities({{id, r}}, c == QLatin1String("CHAMFEREDGE") ? tr("Chamfer Edge") : tr("Fillet Edge"));
            } else {
                emit message(tr("Modeling Operation Error: the radius is too large for these edges."));
            }
        }
        soFinishCommand();
        return true;
    }
    if (opt(c, {"SHELL"})) {
        if (m_step == 0 && m_soObject) {
            soNext(1);
            return true;
        }
        if (m_step == 1)
            return useDefault(s_shell);
    }
    if (opt(c, {"INTERFERE", "INF"})) {
        std::vector<quint64> a = m_soSetA, b = m_soSetB;
        int found = 0;
        std::vector<EntityPtr> made;
        auto test = [&](quint64 i, quint64 j) {
            const auto& sa = static_cast<const ModelerEntity&>(*m_doc->entity(i));
            const auto& sb = static_cast<const ModelerEntity&>(*m_doc->entity(j));
            if (auto r = solid3d::interference(sa, sb)) {
                r->props = sa.props;
                r->props.color = Color::fromIndex(1);
                r->space = sa.space;
                made.push_back(r);
                ++found;
            }
        };
        if (b.empty()) {
            for (size_t i = 0; i < a.size(); ++i)
                for (size_t j = i + 1; j < a.size(); ++j)
                    test(a[i], a[j]);
        } else {
            for (quint64 i : a)
                for (quint64 j : b)
                    if (i != j)
                        test(i, j);
        }
        if (!made.empty())
            m_doc->addNewEntities(made, tr("Interfere"));
        emit message(found ? tr("Interfering pairs: %1. Interference solids created in red.").arg(found)
                           : tr("Objects do not interfere."));
        soFinishCommand();
        return true;
    }
    soFinishCommand();
    return true;
}

void ToolManager::soPreview(std::vector<EntityPtr>& out) const
{
    if (!soTool() || m_selecting || m_points.empty())
        return;
    const QString c = m_soCmd;
    const WorldPoint a = m_points.front();
    if (opt(c, {"BOX", "CAIXA", "WEDGE", "WE", "CUNHA"})) {
        if (m_step == 1) {
            const WorldPoint b = m_soMode == 1 ? a * 2.0 - m_cursor : a;
            out.push_back(rect(b, m_cursor));
        } else if (m_points.size() >= 2) {
            out.push_back(rect(m_points[0], m_points[1]));
        }
        return;
    }
    if (opt(c, {"CYLINDER", "CYL", "CILINDRO", "CONE", "SPHERE", "ESFERA", "TORUS", "TOR", "TOROIDE"})) {
        const double r = m_step == 1 ? std::hypot(m_cursor.x - a.x, m_cursor.y - a.y) : s_radius;
        if (r > 0)
            out.push_back(circle(a, r));
        if (m_step == 2 && opt(c, {"TORUS", "TOR", "TOROIDE"})) {
            const double t = std::abs(std::hypot(m_cursor.x - a.x, m_cursor.y - a.y) - s_radius);
            if (s_radius + t > 0)
                out.push_back(circle(a, s_radius + t));
            if (s_radius - t > 0)
                out.push_back(circle(a, s_radius - t));
        }
        return;
    }
    if (opt(c, {"PYRAMID", "PYR", "PIRAMIDE", "PIRÂMIDE"})) {
        const double r = m_step == 1 ? std::hypot(m_cursor.x - a.x, m_cursor.y - a.y) : s_radius;
        double a0 = m_step == 1 ? std::atan2(m_cursor.y - a.y, m_cursor.x - a.x) - (s_inscribed ? 0.0 : kPi / s_sides)
                                : (m_soVals.empty() ? 0.0 : m_soVals[0]);
        const double k = s_inscribed ? 1.0 : 1.0 / std::cos(kPi / s_sides);
        std::vector<WorldPoint> pts;
        for (int i = 0; i < s_sides; ++i)
            pts.push_back({a.x + r * k * std::cos(a0 + 2 * kPi * i / s_sides), a.y + r * k * std::sin(a0 + 2 * kPi * i / s_sides)});
        if (r > 0)
            out.push_back(std::make_shared<PolylineEntity>(pts, true));
        return;
    }
    if (opt(c, {"POLYSOLID", "PSOLID", "POLISSOLIDO"}) && m_step == 1) {
        std::vector<WorldPoint> path = m_points;
        if (std::hypot(m_cursor.x - path.back().x, m_cursor.y - path.back().y) > 1e-9)
            path.push_back(m_cursor);
        if (path.size() >= 2)
            out.push_back(std::make_shared<PolylineEntity>(wallOutline(path, s_psWidth, s_psJustify), true));
        return;
    }
    if (opt(c, {"REVOLVE", "REV", "REVOLUCAO", "SLICE", "SL", "FATIAR"}) && m_step == 2) {
        out.push_back(std::make_shared<LineEntity>(a, m_cursor));
        return;
    }
}
