// ARRAYPATH: cópias distribuídas ao longo de um caminho (linha, polilinha, arco, círculo,
// spline...), como no AutoCAD. Associativa (padrão): os itens viram uma matriz que segue
// o caminho e se ajusta pelas setinhas e pelas Propriedades (PathArray.h).
#include "ToolManager.h"

#include "Document.h"
#include "PathArray.h"

#include <QLocale>

#include <algorithm>
#include <cmath>

namespace {

bool apOpt(const QString& upper, std::initializer_list<const char*> words)
{
    for (const char* w : words)
        if (upper == QString::fromUtf8(w))
            return true;
    return false;
}

} // namespace

// Passos: 0 escolher o caminho
//         1 [Method/Base point/Items/ALign items/eXit] <eXit>
//         2 método [Divide/Measure]   3 ponto base
//         4 distância entre itens     5 número de itens
//         6 alinhar os itens ao caminho? [Yes/No]   7 associativa? [Yes/No]
bool ToolManager::apTool() const { return m_tool == Tool::ArrayPath; }

bool ToolManager::apPickStep() const { return apTool() && m_step == 0; }

bool ToolManager::apValueStep() const { return apTool() && m_step != 0 && m_step != 3; }

bool ToolManager::apAfterSelection()
{
    if (!apTool())
        return false;
    m_apPath = 0;
    m_apBase.reset();
    m_apCount = 0;
    m_apSpacing = 0.0;
    m_step = 0;
    emit message(tr("Type = Path  Associative = %1").arg(m_apAssoc ? tr("Yes") : tr("No")));
    prompt();
    return true;
}

bool ToolManager::apPrompt(QString& text) const
{
    if (!apTool())
        return false;
    switch (m_step) {
    case 0: text = tr("Select path curve:"); break;
    case 1: text = tr("Select grip to edit array or [ASsociative/Method/Base point/Items/ALign items/eXit] <eXit>:"); break;
    case 2: text = tr("Enter path method [Divide/Measure] <%1>:").arg(m_apDivide ? tr("Divide") : tr("Measure")); break;
    case 3: text = tr("Specify base point:"); break;
    case 4: text = tr("Specify the distance between items along path <%1>:").arg(QLocale().toString(m_apSpacing, 'f', 4)); break;
    case 5:
        text = m_apDivide ? tr("Enter number of items along path <%1>:").arg(m_apCount)
                          : tr("Specify number of items or [Fill entire path] <%1>:").arg(m_apCount);
        break;
    case 6: text = tr("Align arrayed items to the path? [Yes/No] <%1>:").arg(m_apAlign ? tr("Yes") : tr("No")); break;
    case 7: text = tr("Create associative array [Yes/No] <%1>:").arg(m_apAssoc ? tr("Yes") : tr("No")); break;
    default: return false;
    }
    return true;
}

PathArrayParams ToolManager::apParams() const
{
    PathArrayParams params;
    params.divide = m_apDivide;
    params.count = m_apCount;
    params.spacing = m_apSpacing;
    params.align = m_apAlign;
    if (const EntityPtr pathEntity = m_doc->entity(m_apPath)) {
        // Sem ponto base: o início do caminho (o primeiro item fica no lugar dos originais).
        WorldPoint p0;
        double a0 = 0.0;
        samplePath(*pathEntity).at(0.0, p0, a0);
        params.base = m_apBase ? *m_apBase : p0;
        params.startAngle = a0;
    }
    return params;
}

std::vector<EntityPtr> ToolManager::apItems(bool includeFirst) const
{
    const EntityPtr pathEntity = m_doc->entity(m_apPath);
    if (!pathEntity)
        return {};
    std::vector<EntityPtr> source;
    for (quint64 id : m_doc->selection())
        if (const EntityPtr e = m_doc->entity(id))
            source.push_back(e);
    return pathArrayItems(samplePath(*pathEntity), source, apParams(), includeFirst);
}

void ToolManager::apApply()
{
    if (m_apAssoc) {
        apApplyAssociative();
        return;
    }
    // Com ponto base próprio, os originais também vão para o caminho (viram o 1º item).
    const bool moveOriginals = m_apBase.has_value();
    std::vector<EntityPtr> items = apItems(moveOriginals);
    if (moveOriginals) {
        std::vector<std::pair<quint64, EntityPtr>> rep;
        for (quint64 id : m_doc->selection())
            rep.push_back({id, nullptr});
        m_doc->modifyEntities(rep, items, tr("Path Array"));
    } else if (!items.empty()) {
        m_doc->addEntities(items, tr("Path Array"));
    }
    emit message(tr("%n item(s) created along the path.", nullptr, int(items.size())));
    finish();
}

void ToolManager::apApplyAssociative()
{
    // Como no AutoCAD: os objetos de origem saem do desenho e a matriz vira um objeto só
    // (bloco), ligado ao caminho por uma chave guardada nele.
    const EntityPtr pathEntity = m_doc->entity(m_apPath);
    std::vector<quint64> ids(m_doc->selection().begin(), m_doc->selection().end());
    std::vector<EntityPtr> source;
    for (quint64 id : ids)
        if (const EntityPtr e = m_doc->entity(id))
            source.push_back(e->clone());
    if (!pathEntity || source.empty()) {
        finish();
        return;
    }
    PathArrayParams params = apParams();
    const std::vector<EntityPtr> items = pathArrayItems(samplePath(*pathEntity), source, params);
    if (items.empty()) {
        emit message(tr("Nothing to array along this path."));
        finish();
        return;
    }
    m_doc->beginUndoGroup();
    params.key = pathKeyOf(*pathEntity);
    if (params.key.isEmpty()) {
        params.key = newPathKey(*m_doc);
        std::shared_ptr<Entity> path = pathEntity->clone();
        path->xinfo = path->xinfo.isEmpty() ? QStringLiteral("PK=") + params.key
                                            : path->xinfo + QStringLiteral(";PK=") + params.key;
        m_doc->replaceEntities({{m_apPath, path}}, tr("Path Array"));
    }
    int n = 1;
    QString arrayName, sourceName;
    do {
        arrayName = QStringLiteral("_PathArray_%1").arg(n);
        sourceName = QStringLiteral("_PathArraySrc_%1").arg(n);
        ++n;
    } while (m_doc->block(arrayName) || m_doc->block(sourceName));
    params.source = sourceName;
    BlockDefinition src;
    src.name = sourceName;
    src.description = tr("Path Array source objects");
    src.entities = source;
    m_doc->defineBlock(src, ids, false, tr("Path Array")); // os originais saem do desenho
    BlockDefinition arr;
    arr.name = arrayName;
    arr.description = tr("Path Array");
    arr.entities = items;
    m_doc->defineBlock(arr, {}, false, tr("Path Array"));
    auto ref = std::make_shared<BlockReference>(m_doc->block(arrayName), WorldPoint{0.0, 0.0});
    ref->xinfo = params.toString();
    ref->props = source.front()->props;
    ref->props.color = Color::byLayer();
    m_doc->addEntities({ref}, tr("Path Array"));
    m_doc->endUndoGroup();
    emit message(tr("Associative path array created (%n item(s)). Select it to adjust with the arrow grips or in Properties.",
                    nullptr, params.count));
    finish();
}

void ToolManager::apDefaults()
{
    // Como no AutoCAD: distância = 1,5 x a largura dos objetos; enche o caminho todo.
    Box box;
    for (quint64 id : m_doc->selection())
        if (const EntityPtr e = m_doc->entity(id)) {
            const Box b = e->bounds(m_viewScale);
            box.add(WorldPoint{b.minX, b.minY});
            box.add(WorldPoint{b.maxX, b.maxY});
        }
    const double width = std::isfinite(box.minX) ? std::max(box.maxX - box.minX, box.maxY - box.minY) : 1.0;
    m_apSpacing = std::max(width * 1.5, 1e-6);
    apFill();
}

void ToolManager::apFill()
{
    const EntityPtr pathEntity = m_doc->entity(m_apPath);
    const double L = pathEntity ? samplePath(*pathEntity).length() : 0.0;
    m_apCount = m_apSpacing > 0.0 ? int(std::floor(L / m_apSpacing + 1e-9)) + 1 : 1;
    m_apCount = std::clamp(m_apCount, 1, 10000);
}

bool ToolManager::apPoint(const WorldPoint& p)
{
    if (!apTool())
        return false;
    if (m_step == 0) {
        const quint64 id = pickAt(p);
        const EntityPtr e = id ? m_doc->entity(id) : nullptr;
        if (!e || m_doc->isSelected(id)) {
            emit message(tr("No path curve found there."));
            return true;
        }
        std::vector<Segment> segs;
        e->segments(segs, m_viewScale);
        if (segs.empty()) {
            emit message(tr("This object cannot be used as a path."));
            return true;
        }
        m_apPath = id;
        apDefaults();
        m_step = 1;
        prompt();
        return true;
    }
    if (m_step == 3) {
        m_apBase = p;
        m_step = 1;
        prompt();
        return true;
    }
    return false;
}

bool ToolManager::apInput(const QString& text, const QString& upper)
{
    if (!apTool())
        return false;
    double v = 0.0;
    bool num = false;
    v = QLocale::c().toDouble(QString(text.trimmed()).replace(QLatin1Char(','), QLatin1Char('.')), &num);
    switch (m_step) {
    case 1:
        if (apOpt(upper, {"AS", "ASSOCIATIVE", "ASSOCIATIVA"}))
            m_step = 7;
        else if (apOpt(upper, {"M", "METHOD", "METODO", "MÉTODO"}))
            m_step = 2;
        else if (apOpt(upper, {"B", "BASE", "BASE POINT", "PONTO BASE"}))
            m_step = 3;
        else if (apOpt(upper, {"I", "ITEMS", "ITENS"}))
            m_step = m_apDivide ? 5 : 4;
        else if (apOpt(upper, {"AL", "ALIGN", "ALIGN ITEMS", "ALINHAR", "ALINHAR ITENS"}))
            m_step = 6;
        else if (apOpt(upper, {"X", "EXIT", "SAIR"})) {
            apApply();
            return true;
        } else
            return false;
        prompt();
        return true;
    case 2:
        if (apOpt(upper, {"D", "DIVIDE", "DIVIDIR"}))
            m_apDivide = true;
        else if (apOpt(upper, {"M", "MEASURE", "MEDIR"})) {
            m_apDivide = false;
            apFill();
        } else
            return false;
        m_step = 1;
        prompt();
        return true;
    case 4:
        if (!num || v <= 0.0)
            return false;
        m_apSpacing = v;
        apFill();
        m_step = 5;
        prompt();
        return true;
    case 5:
        if (!m_apDivide && apOpt(upper, {"F", "FILL", "FILL ENTIRE PATH", "PREENCHER"})) {
            apFill();
        } else {
            if (!num || v < 1.0)
                return false;
            m_apCount = std::clamp(int(std::lround(v)), 1, 10000);
        }
        m_step = 1;
        prompt();
        return true;
    case 7:
        if (apOpt(upper, {"Y", "YES", "S", "SIM"}))
            m_apAssoc = true;
        else if (apOpt(upper, {"N", "NO", "NAO", "NÃO"}))
            m_apAssoc = false;
        else
            return false;
        m_step = 1;
        prompt();
        return true;
    case 6:
        if (apOpt(upper, {"Y", "YES", "S", "SIM"}))
            m_apAlign = true;
        else if (apOpt(upper, {"N", "NO", "NAO", "NÃO"}))
            m_apAlign = false;
        else
            return false;
        m_step = 1;
        prompt();
        return true;
    default:
        return false;
    }
}

bool ToolManager::apEnter()
{
    if (!apTool())
        return false;
    switch (m_step) {
    case 0: finish(); break;
    case 1: apApply(); break;
    default: m_step = 1; prompt(); break; // mantém o valor sugerido
    }
    return true;
}

void ToolManager::apPreview(std::vector<EntityPtr>& out) const
{
    if (!apTool() || m_selecting || m_step == 0)
        return;
    std::vector<EntityPtr> items = apItems(m_apBase.has_value());
    if (items.size() > 4000)
        items.resize(4000);
    out.insert(out.end(), items.begin(), items.end());
    if (m_step == 3)
        out.push_back(std::make_shared<LineEntity>(m_apBase ? *m_apBase : m_cursor, m_cursor));
}
