// Desenho paramétrico, como no CAD: GEOMCONSTRAINT e os GC... (coincidente,
// colinear, concêntrico, fixo, paralelo, perpendicular, horizontal, vertical,
// tangente, simétrico, igual), as cotas DC... (linear, horizontal, vertical,
// alinhada, angular, raio, diâmetro), DELCONSTRAINT, AUTOCONSTRAIN e CONSTRAINTBAR.
#include "ToolManager.h"

#include "Constraint.h"
#include "Document.h"

#include <QLocale>

#include <algorithm>
#include <cmath>

namespace {

bool number(const QString& text, double& value)
{
    bool ok = false;
    value = QLocale::c().toDouble(QString(text.trimmed()).replace(QLatin1Char(','), QLatin1Char('.')), &ok);
    return ok;
}

bool isOption(const QString& upper, std::initializer_list<const char*> words)
{
    for (const char* w : words)
        if (upper == QString::fromUtf8(w))
            return true;
    return false;
}

QString fmt(double v, int decimals = 4) { return QLocale().toString(v, 'f', decimals); }

// O que cada passo pede.
enum Slot { kPoint, kLine, kRound, kAny, kLineOrArc, kLocation, kValue };

} // namespace

bool ToolManager::gcTool() const
{
    return m_tool == Tool::Constraint || m_tool == Tool::DelConstraint || m_tool == Tool::AutoConstrain
           || m_tool == Tool::ConstraintBar;
}

void ToolManager::gcPlan()
{
    using K = gc::Kind;
    m_gcSlots.clear();
    m_gcNew = gc::Constraint();
    m_gcNew.kind = m_gcKind;
    const int mode = m_gcMode;
    auto add = [&](int slot, const QString& text) { m_gcSlots.push_back({slot, text}); };
    switch (m_gcKind) {
    case K::Horizontal:
    case K::Vertical:
        if (mode == 1) {
            add(kPoint, tr("Select first point:"));
            add(kPoint, tr("Select second point:"));
        } else {
            add(kLine, tr("Select an object or [2Points] <2Points>:"));
        }
        break;
    case K::Parallel:
    case K::Perpendicular:
        add(kLine, tr("Select first object:"));
        add(kLine, tr("Select second object:"));
        break;
    case K::Collinear:
        add(kLine, tr("Select first object:"));
        add(kLine, tr("Select second object:"));
        break;
    case K::Tangent:
    case K::Equal:
        add(kAny, tr("Select first object:"));
        add(kAny, tr("Select second object:"));
        break;
    case K::Concentric:
        add(kRound, tr("Select first object:"));
        add(kRound, tr("Select second object:"));
        break;
    case K::Coincident:
    case K::PointOnCurve:
        if (mode == 1) {
            add(kAny, tr("Select object:"));
            add(kPoint, tr("Select point:"));
        } else {
            add(kPoint, tr("Select first point or [Object/Autoconstrain] <Object>:"));
            add(kPoint, tr("Select second point:"));
        }
        break;
    case K::Symmetric:
        if (mode == 1) {
            add(kPoint, tr("Select first point:"));
            add(kPoint, tr("Select second point:"));
        } else {
            add(kAny, tr("Select first object or [2Points] <2Points>:"));
            add(kAny, tr("Select second object:"));
        }
        add(kLine, tr("Select symmetry line:"));
        break;
    case K::Fix:
        if (mode == 1)
            add(kAny, tr("Select object:"));
        else
            add(kPoint, tr("Select point or [Object] <Object>:"));
        break;
    case K::DimHorizontal:
    case K::DimVertical:
    case K::DimAligned:
        if (mode == 1) {
            add(kLine, tr("Select object:"));
        } else {
            add(kPoint, tr("Specify first constraint point or [Object] <Object>:"));
            add(kPoint, tr("Specify second constraint point:"));
        }
        add(kLocation, tr("Specify dimension line location:"));
        add(kValue, QString());
        break;
    case K::DimAngular:
        add(kLineOrArc, tr("Select first line or arc:"));
        add(kLine, tr("Select second line:"));
        add(kLocation, tr("Specify dimension line location:"));
        add(kValue, QString());
        break;
    case K::DimRadius:
    case K::DimDiameter:
        add(kRound, tr("Select arc or circle:"));
        add(kLocation, tr("Specify dimension line location:"));
        add(kValue, QString());
        break;
    }
}

void ToolManager::gcBegin(const QString& upperName)
{
    if (m_tool == Tool::Constraint) {
        static const std::map<QString, gc::Kind> kinds = {
            {QStringLiteral("GCHORIZONTAL"), gc::Kind::Horizontal}, {QStringLiteral("GCVERTICAL"), gc::Kind::Vertical},
            {QStringLiteral("GCPARALLEL"), gc::Kind::Parallel}, {QStringLiteral("GCPERPENDICULAR"), gc::Kind::Perpendicular},
            {QStringLiteral("GCCOLLINEAR"), gc::Kind::Collinear}, {QStringLiteral("GCTANGENT"), gc::Kind::Tangent},
            {QStringLiteral("GCEQUAL"), gc::Kind::Equal}, {QStringLiteral("GCCONCENTRIC"), gc::Kind::Concentric},
            {QStringLiteral("GCCOINCIDENT"), gc::Kind::Coincident}, {QStringLiteral("GCSYMMETRIC"), gc::Kind::Symmetric},
            {QStringLiteral("GCFIX"), gc::Kind::Fix},
            {QStringLiteral("DCLINEAR"), gc::Kind::DimHorizontal}, {QStringLiteral("DCHORIZONTAL"), gc::Kind::DimHorizontal},
            {QStringLiteral("DCVERTICAL"), gc::Kind::DimVertical}, {QStringLiteral("DCALIGNED"), gc::Kind::DimAligned},
            {QStringLiteral("DCANGULAR"), gc::Kind::DimAngular}, {QStringLiteral("DCRADIUS"), gc::Kind::DimRadius},
            {QStringLiteral("DCDIAMETER"), gc::Kind::DimDiameter}};
        const auto it = kinds.find(upperName);
        m_gcPickKind = it == kinds.end(); // GEOMCONSTRAINT / DIMCONSTRAINT: pergunta o tipo antes
        m_gcDimMenu = upperName == QLatin1String("DIMCONSTRAINT") || upperName == QLatin1String("DCDIMENSION");
        m_gcKind = it == kinds.end() ? (m_gcDimMenu ? gc::Kind::DimAligned : gc::Kind::Coincident) : it->second;
        m_gcLinear = upperName == QLatin1String("DCLINEAR");
        m_gcMode = 0;
        // Sem pontos: GCFIX e GCCOINCIDENT começam pelo objeto; cotas pedem os pontos.
        gcPlan();
        m_step = 0;
        if (!m_gcPickKind && gc::isDimensional(m_gcKind) && m_gcKind != gc::Kind::DimAngular
            && m_gcKind != gc::Kind::DimRadius && m_gcKind != gc::Kind::DimDiameter && m_doc->selection().size() == 1) {
            // Linha já selecionada: cota dela (opção Objeto).
            const quint64 id = *m_doc->selection().begin();
            if (const EntityPtr e = m_doc->entity(id); e && (e->type() == EntityType::Line)) {
                m_gcMode = 1;
                gcPlan();
                m_doc->clearSelection();
                gcFill(id, gc::CurveRef{id, -1}, {}, WorldPoint{});
            }
        }
        return;
    }
    if (m_tool == Tool::DelConstraint || m_tool == Tool::AutoConstrain || m_tool == Tool::ConstraintBar) {
        m_step = 0;
        if (m_doc->selection().empty()) {
            m_selecting = true;
            return;
        }
        gcAfterSelection();
    }
}

bool ToolManager::gcAfterSelection()
{
    if (!gcTool() || m_tool == Tool::Constraint)
        return false;
    const std::vector<quint64> ids(m_doc->selection().begin(), m_doc->selection().end());
    if (m_tool == Tool::DelConstraint) {
        std::vector<gc::Constraint> kept;
        int removed = 0;
        for (const gc::Constraint& c : m_doc->constraints()) {
            const std::set<quint64> own = gc::entityIds(c);
            if (std::any_of(ids.begin(), ids.end(), [&](quint64 id) { return own.count(id) > 0; }))
                ++removed;
            else
                kept.push_back(c);
        }
        if (removed)
            m_doc->setConstraints(kept, m_doc->userParams(), tr("Delete Constraints"));
        m_doc->clearSelection();
        emit message(tr("%n constraint(s) removed.", nullptr, removed));
        finish();
        return true;
    }
    if (m_tool == Tool::AutoConstrain) {
        const auto get = [this](quint64 id) { return m_doc->entity(id); };
        const std::vector<gc::Constraint> found =
            gc::autoConstrain(ids, get, m_doc->constraints(), m_acTolerance, m_acAngle * kPi / 180.0);
        std::vector<gc::Constraint> all = m_doc->constraints();
        int added = 0;
        // Uma a uma: a que conflita com as anteriores fica de fora.
        for (const gc::Constraint& c : found) {
            std::vector<gc::Constraint> trial = all;
            trial.push_back(c);
            const gc::SolveResult r = gc::solve(gc::component(trial, gc::entityIds(c)), get, {});
            if (!r.ok)
                continue;
            all = trial;
            ++added;
        }
        if (added)
            m_doc->setConstraints(all, m_doc->userParams(), tr("Autoconstrain"));
        m_doc->clearSelection();
        emit message(tr("%n constraint(s) applied to %1 object(s).", nullptr, added).arg(ids.size()));
        finish();
        return true;
    }
    // CONSTRAINTBAR: mostrar/esconder as barras dos objetos.
    m_gcBarIds = ids;
    m_step = 1;
    prompt();
    return true;
}

bool ToolManager::gcPickStep() const
{
    if (m_tool != Tool::Constraint || m_gcPickKind || m_step >= int(m_gcSlots.size()))
        return false;
    const int s = m_gcSlots[size_t(m_step)].first;
    return s == kLine || s == kRound || s == kAny || s == kLineOrArc;
}

bool ToolManager::gcValueStep() const
{
    if (m_tool == Tool::AutoConstrain)
        return m_step == 1 || m_step == 2;
    return false;
}

bool ToolManager::gcExpectsText() const
{
    if (m_tool == Tool::Constraint)
        return !m_gcPickKind && m_step < int(m_gcSlots.size()) && m_gcSlots[size_t(m_step)].first == kValue;
    return false;
}

bool ToolManager::gcPrompt(QString& text) const
{
    if (!gcTool())
        return false;
    if (m_tool == Tool::AutoConstrain) {
        text = m_step == 1 ? tr("Specify distance tolerance <%1>:").arg(fmt(m_acTolerance))
               : m_step == 2 ? tr("Specify angle tolerance <%1>:").arg(fmt(m_acAngle, 2))
                             : tr("Select objects or [Settings]:");
        return true;
    }
    if (m_tool == Tool::ConstraintBar) {
        text = tr("Enter an option [Show/Hide/Reset] <Show>:");
        return true;
    }
    if (m_tool == Tool::DelConstraint) {
        text = tr("Select objects:");
        return true;
    }
    if (m_gcPickKind) {
        text = m_gcDimMenu ? tr("Enter constraint type [Linear/Horizontal/Vertical/Aligned/ANgular/Radius/Diameter] <Aligned>:")
                           : tr("Enter constraint type [Horizontal/Vertical/Perpendicular/PArallel/Tangent/Coincident/CONcentric/COLlinear/Symmetric/Equal/Fix] <Coincident>:");
        return true;
    }
    if (m_step >= int(m_gcSlots.size()))
        return false;
    if (m_gcSlots[size_t(m_step)].first == kValue) {
        text = tr("Dimension text = <%1>:").arg(m_gcNew.name + QStringLiteral("=") + fmt(m_gcNew.value, m_gcNew.kind == gc::Kind::DimAngular ? 2 : 4));
        return true;
    }
    text = m_gcSlots[size_t(m_step)].second;
    return true;
}

std::optional<gc::PointRef> ToolManager::gcPickPoint(const WorldPoint& p, quint64* entityId) const
{
    const quint64 id = pickAt(p);
    const EntityPtr e = id ? m_doc->entity(id) : nullptr;
    if (!e || !gc::supported(*e))
        return std::nullopt;
    std::vector<gc::PointRef> cands;
    switch (e->type()) {
    case EntityType::Line:
        cands = {{id, gc::PointKind::Start, 0}, {id, gc::PointKind::End, 0}, {id, gc::PointKind::Mid, 0}};
        break;
    case EntityType::Arc:
        cands = {{id, gc::PointKind::Start, 0}, {id, gc::PointKind::End, 0}, {id, gc::PointKind::Center, 0}, {id, gc::PointKind::Mid, 0}};
        break;
    case EntityType::Circle:
        cands = {{id, gc::PointKind::Center, 0}};
        break;
    case EntityType::Polyline:
        for (size_t k = 0; k < static_cast<const PolylineEntity&>(*e).points.size(); ++k)
            cands.push_back({id, gc::PointKind::Vertex, int(k)});
        break;
    default:
        break;
    }
    std::optional<gc::PointRef> best;
    double bestD = 1e300;
    for (const gc::PointRef& r : cands)
        if (const auto q = gc::pointOf(*e, r); q && distance(*q, p) < bestD) {
            bestD = distance(*q, p);
            best = r;
        }
    if (entityId)
        *entityId = id;
    return best;
}

std::optional<gc::CurveRef> ToolManager::gcPickCurve(const WorldPoint& p, int slot) const
{
    const quint64 id = pickAt(p);
    const EntityPtr e = id ? m_doc->entity(id) : nullptr;
    if (!e || !gc::supported(*e))
        return std::nullopt;
    gc::CurveRef r{id, -1};
    if (e->type() == EntityType::Polyline) {
        const auto& pl = static_cast<const PolylineEntity&>(*e);
        double best = 1e300;
        for (size_t s = 0; s < pl.segmentCount(); ++s) {
            const double d = distanceToSegment(p, pl.segmentStart(s), pl.segmentEnd(s));
            if (d < best) {
                best = d;
                r.segment = int(s);
            }
        }
        if (std::abs(pl.bulge(size_t(std::max(r.segment, 0)))) > 1e-12)
            return std::nullopt; // trecho em arco: ainda não
    }
    const bool isLine = e->type() == EntityType::Line || e->type() == EntityType::Polyline;
    const bool isRound = e->type() == EntityType::Circle || e->type() == EntityType::Arc;
    if ((slot == kLine && !isLine) || (slot == kRound && !isRound) || (slot == kLineOrArc && !isLine && e->type() != EntityType::Arc))
        return std::nullopt;
    return r;
}

void ToolManager::gcFill(quint64 /*id*/, std::optional<gc::CurveRef> curve, std::optional<gc::PointRef> point, const WorldPoint& at)
{
    const int slot = m_gcSlots[size_t(m_step)].first;
    const auto get = [this](quint64 i) { return m_doc->entity(i); };
    if (slot == kPoint && point)
        m_gcNew.points.push_back(*point);
    else if (curve)
        m_gcNew.curves.push_back(*curve);
    // Cota de um objeto (linha): os dois pontos dele.
    if (gc::isDimensional(m_gcKind) && m_gcMode == 1 && curve && m_gcNew.points.empty()) {
        const EntityPtr e = m_doc->entity(curve->id);
        if (e && e->type() == EntityType::Polyline) {
            const int k = std::max(curve->segment, 0);
            const int n = int(static_cast<const PolylineEntity&>(*e).points.size());
            m_gcNew.points = {{curve->id, gc::PointKind::Vertex, k}, {curve->id, gc::PointKind::Vertex, (k + 1) % n}};
        } else {
            m_gcNew.points = {{curve->id, gc::PointKind::Start, 0}, {curve->id, gc::PointKind::End, 0}};
        }
        m_gcNew.curves.clear();
    }
    // DCANGULAR num arco: sem segunda linha.
    if (m_gcKind == gc::Kind::DimAngular && m_step == 0 && curve) {
        const EntityPtr e = m_doc->entity(curve->id);
        if (e && e->type() == EntityType::Arc)
            ++m_step;
    }
    // GCCOINCIDENT opção Objeto: o objeto vem antes, o ponto depois -> ponto no objeto.
    if (m_gcKind == gc::Kind::Coincident && m_gcMode == 1)
        m_gcNew.kind = gc::Kind::PointOnCurve;
    if (slot == kLocation) {
        gc::placeDimension(m_gcNew, get, at);
        // DCLINEAR: horizontal ou vertical conforme onde a cota fica (como DIMLINEAR).
        if (m_gcLinear && m_gcNew.points.size() == 2) {
            const auto a = gc::pointOf(*m_doc->entity(m_gcNew.points[0].id), m_gcNew.points[0]);
            const auto b = gc::pointOf(*m_doc->entity(m_gcNew.points[1].id), m_gcNew.points[1]);
            if (a && b) {
                const double minX = std::min(a->x, b->x), maxX = std::max(a->x, b->x);
                const double minY = std::min(a->y, b->y), maxY = std::max(a->y, b->y);
                const bool outsideX = at.x < minX || at.x > maxX;
                const bool outsideY = at.y < minY || at.y > maxY;
                m_gcNew.kind = outsideX && !outsideY ? gc::Kind::DimVertical : gc::Kind::DimHorizontal;
                gc::placeDimension(m_gcNew, get, at);
            }
        }
        gc::orient(m_gcNew, get);
        m_gcNew.value = gc::measure(m_gcNew, get);
        m_gcNew.name = gc::nextName(m_doc->constraints(), m_doc->userParams(), m_gcNew.kind);
        m_gcNew.expression = QLocale::c().toString(m_gcNew.value, 'g', 12);
    }
    ++m_step;
    if (m_step >= int(m_gcSlots.size()))
        gcCommit();
    else
        prompt();
    emit previewChanged();
}

void ToolManager::gcCommit()
{
    const auto get = [this](quint64 i) { return m_doc->entity(i); };
    gc::Constraint c = m_gcNew;
    // Validação: tangente precisa de um círculo/arco; igual precisa do mesmo tipo.
    WorldPoint a, b, ctr;
    double r;
    auto isLine = [&](const gc::CurveRef& k) { const EntityPtr e = get(k.id); return e && gc::lineOf(*e, k.segment, a, b); };
    auto isRound = [&](const gc::CurveRef& k) { const EntityPtr e = get(k.id); return e && gc::circleOf(*e, ctr, r); };
    if (c.kind == gc::Kind::Tangent && c.curves.size() == 2 && isLine(c.curves[0]) && isLine(c.curves[1])) {
        emit message(tr("Tangent needs a circle or an arc."));
        finish();
        return;
    }
    if (c.kind == gc::Kind::Equal && c.curves.size() == 2 && isLine(c.curves[0]) != isLine(c.curves[1])) {
        emit message(tr("Equal works between two lines or between two circles/arcs."));
        finish();
        return;
    }
    if ((c.kind == gc::Kind::Coincident || c.kind == gc::Kind::Symmetric) && c.points.size() == 2 && c.points[0] == c.points[1]) {
        emit message(tr("Pick two different points."));
        finish();
        return;
    }
    if (c.kind != gc::Kind::Coincident && c.kind != gc::Kind::PointOnCurve && c.curves.size() >= 2 && c.curves[0] == c.curves[1]) {
        emit message(tr("Pick two different objects."));
        finish();
        return;
    }
    gc::orient(c, get);
    for (const gc::Constraint& e : m_doc->constraints())
        if (e == c) {
            emit message(tr("The constraint already exists."));
            finish();
            return;
        }
    std::vector<gc::Constraint> list = m_doc->constraints();
    list.push_back(c);
    std::set<quint64> drivers;
    if (!c.curves.empty())
        drivers.insert(c.curves[0].id);
    else if (!c.points.empty())
        drivers.insert(c.points[0].id);
    QString error;
    if (!m_doc->setConstraints(list, m_doc->userParams(), gc::kindName(c.kind), &error, drivers)) {
        emit message(error.isEmpty() ? tr("Constraint would over-constrain the geometry.") : error);
        finish();
        return;
    }
    emit message(gc::isDimensional(c.kind) ? tr("%1 created: %2 = %3").arg(gc::kindLabel(c.kind), c.name, c.expression)
                                           : tr("%1 constraint applied.").arg(gc::kindLabel(c.kind)));
    finish();
}

bool ToolManager::gcPoint(const WorldPoint& p)
{
    if (!gcTool())
        return false;
    if (m_tool != Tool::Constraint || m_gcPickKind || m_step >= int(m_gcSlots.size()))
        return true;
    const int slot = m_gcSlots[size_t(m_step)].first;
    if (slot == kValue)
        return true;
    if (slot == kLocation) {
        gcFill(0, std::nullopt, std::nullopt, p);
        return true;
    }
    if (slot == kPoint) {
        quint64 id = 0;
        const auto r = gcPickPoint(p, &id);
        if (!r) {
            emit message(tr("Select a point of a line, polyline, arc or circle."));
            return true;
        }
        gcFill(id, std::nullopt, r, p);
        return true;
    }
    const auto c = gcPickCurve(p, slot);
    if (!c) {
        emit message(slot == kLine ? tr("Select a line or a straight polyline segment.")
                     : slot == kRound ? tr("Select a circle or an arc.")
                                      : tr("Select a line, polyline, arc or circle."));
        return true;
    }
    gcFill(c->id, c, std::nullopt, p);
    return true;
}

bool ToolManager::gcInput(const QString& text, const QString& upper)
{
    if (!gcTool())
        return false;
    if (m_tool == Tool::AutoConstrain && (m_step == 1 || m_step == 2)) {
        double v = 0;
        if (!text.isEmpty() && (!number(text, v) || v < 0)) {
            emit message(tr("Requires a positive number."));
            return true;
        }
        if (!text.isEmpty())
            (m_step == 1 ? m_acTolerance : m_acAngle) = v;
        m_step = m_step == 1 ? 2 : 0;
        if (m_step == 0)
            m_selecting = true;
        prompt();
        return true;
    }
    if (m_tool == Tool::ConstraintBar && m_step == 1) {
        const int mode = isOption(upper, {"H", "HIDE", "ESCONDER"}) ? 1 : isOption(upper, {"R", "RESET"}) ? 4 : 0;
        emit constraintBars(m_gcBarIds, mode);
        m_doc->clearSelection();
        finish();
        return true;
    }
    if (m_tool != Tool::Constraint)
        return false;
    using K = gc::Kind;
    if (m_gcPickKind) {
        static const std::vector<std::pair<std::initializer_list<const char*>, K>> geo = {
            {{"H", "HORIZONTAL"}, K::Horizontal}, {{"V", "VERTICAL"}, K::Vertical},
            {{"P", "PERPENDICULAR"}, K::Perpendicular}, {{"PA", "PARALLEL", "PARALELO"}, K::Parallel},
            {{"T", "TANGENT", "TANGENTE"}, K::Tangent}, {{"C", "COINCIDENT", "COINCIDENTE"}, K::Coincident},
            {{"CON", "CONCENTRIC", "CONCENTRICO"}, K::Concentric}, {{"COL", "COLLINEAR", "COLINEAR"}, K::Collinear},
            {{"S", "SYMMETRIC", "SIMETRICO"}, K::Symmetric}, {{"E", "EQUAL", "IGUAL"}, K::Equal}, {{"F", "FIX", "FIXO"}, K::Fix}};
        static const std::vector<std::pair<std::initializer_list<const char*>, K>> dims = {
            {{"L", "LINEAR"}, K::DimHorizontal}, {{"H", "HORIZONTAL"}, K::DimHorizontal}, {{"V", "VERTICAL"}, K::DimVertical},
            {{"AL", "ALIGNED", "ALINHADA"}, K::DimAligned}, {{"AN", "ANGULAR"}, K::DimAngular},
            {{"R", "RADIUS", "RAIO"}, K::DimRadius}, {{"D", "DIAMETER", "DIAMETRO"}, K::DimDiameter}};
        bool found = text.isEmpty();
        for (const auto& [words, kind] : m_gcDimMenu ? dims : geo)
            if (!found && isOption(upper, words)) {
                m_gcKind = kind;
                m_gcLinear = m_gcDimMenu && isOption(upper, {"L", "LINEAR"});
                found = true;
            }
        if (!found) {
            emit message(tr("Invalid option."));
            return true;
        }
        m_gcPickKind = false;
        m_gcMode = 0;
        gcPlan();
        m_step = 0;
        prompt();
        return true;
    }
    if (m_step >= int(m_gcSlots.size()))
        return true;
    // Opções do primeiro passo.
    if (m_step == 0) {
        const bool twoPoints = isOption(upper, {"2P", "2POINTS", "2PONTOS"});
        const bool object = isOption(upper, {"O", "OBJECT", "OBJETO"});
        if ((m_gcKind == K::Horizontal || m_gcKind == K::Vertical || m_gcKind == K::Symmetric) && twoPoints) {
            m_gcMode = 1;
            gcPlan();
            prompt();
            return true;
        }
        if ((m_gcKind == K::Coincident || m_gcKind == K::Fix || gc::isDimensional(m_gcKind)) && object) {
            m_gcMode = 1;
            gcPlan();
            prompt();
            return true;
        }
        if (m_gcKind == K::Coincident && isOption(upper, {"A", "AUTOCONSTRAIN"})) {
            finish();
            begin(Tool::AutoConstrain);
            prompt();
            return true;
        }
    }
    return false;
}

bool ToolManager::gcText(const QString& text)
{
    if (!gcExpectsText())
        return false;
    // "d1=12.5", "12.5" ou "d2*2".
    QString t = text.trimmed();
    if (!t.isEmpty()) {
        const int eq = t.indexOf(QLatin1Char('='));
        if (eq > 0) {
            const QString name = t.left(eq).trimmed();
            if (!gc::validName(name)) {
                emit message(tr("Invalid parameter name."));
                return true;
            }
            m_gcNew.name = name;
            t = t.mid(eq + 1).trimmed();
        }
        double v;
        m_gcNew.expression = number(t, v) ? QLocale::c().toString(v, 'g', 12) : t;
    }
    for (const gc::Constraint& c : m_doc->constraints())
        if (c.name.compare(m_gcNew.name, Qt::CaseInsensitive) == 0) {
            emit message(tr("The name %1 is already used.").arg(m_gcNew.name));
            return true;
        }
    ++m_step;
    gcCommit();
    return true;
}

bool ToolManager::gcEnter()
{
    if (!gcTool())
        return false;
    if (m_tool == Tool::AutoConstrain && (m_step == 1 || m_step == 2))
        return gcInput(QString(), QString());
    if (m_tool == Tool::ConstraintBar && m_step == 1)
        return gcInput(QString(), QString());
    if (m_tool != Tool::Constraint)
        return false;
    if (m_gcPickKind)
        return gcInput(QString(), QString());
    if (gcExpectsText())
        return gcText(QString());
    // Enter no primeiro passo = a opção sugerida (<2Points>, <Object>).
    if (m_step == 0) {
        using K = gc::Kind;
        if (m_gcKind == K::Horizontal || m_gcKind == K::Vertical || m_gcKind == K::Symmetric) {
            if (m_gcMode == 0) {
                m_gcMode = 1;
                gcPlan();
                prompt();
                return true;
            }
        } else if ((m_gcKind == K::Coincident || m_gcKind == K::Fix || gc::isDimensional(m_gcKind)) && m_gcMode == 0
                   && m_gcKind != K::DimAngular && m_gcKind != K::DimRadius && m_gcKind != K::DimDiameter) {
            m_gcMode = 1;
            gcPlan();
            prompt();
            return true;
        }
    }
    finish();
    return true;
}

void ToolManager::gcPreview(std::vector<EntityPtr>& out) const
{
    if (m_tool != Tool::Constraint || m_gcPickKind || m_step >= int(m_gcSlots.size()))
        return;
    if (m_gcSlots[size_t(m_step)].first != kLocation)
        return;
    const auto get = [this](quint64 i) { return m_doc->entity(i); };
    gc::Constraint c = m_gcNew;
    gc::placeDimension(c, get, m_cursor);
    gc::orient(c, get);
    c.value = gc::measure(c, get);
    c.name = QStringLiteral("d");
    for (const gc::DimGraphic& g : gc::dimGraphics({c}, get, m_viewScale, 4))
        for (const auto& [a, b] : g.lines)
            out.push_back(std::make_shared<LineEntity>(a, b));
}
