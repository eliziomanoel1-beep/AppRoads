// ARRAYPATH: cópias distribuídas ao longo de um caminho (linha, polilinha, arco, círculo,
// spline...), como no AutoCAD. Os itens ficam soltos (não associativos).
#include "ToolManager.h"

#include "Document.h"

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

// Caminho como uma sequência de pontos com o comprimento acumulado.
struct PathSamples
{
    std::vector<WorldPoint> pts;
    std::vector<double> acc;
    double length() const { return acc.empty() ? 0.0 : acc.back(); }
    // Ponto e ângulo da tangente a uma distância do início.
    void at(double s, WorldPoint& p, double& angle) const
    {
        if (pts.size() < 2) {
            p = pts.empty() ? WorldPoint{} : pts.front();
            angle = 0.0;
            return;
        }
        s = std::clamp(s, 0.0, length());
        size_t i = size_t(std::upper_bound(acc.begin(), acc.end(), s) - acc.begin());
        i = std::clamp<size_t>(i, 1, pts.size() - 1);
        const WorldPoint a = pts[i - 1], b = pts[i];
        const double seg = acc[i] - acc[i - 1];
        const double t = seg > 0.0 ? (s - acc[i - 1]) / seg : 0.0;
        p = a + (b - a) * t;
        angle = std::atan2(b.y - a.y, b.x - a.x);
    }
};

PathSamples samplePath(const Entity& e, double viewScale)
{
    std::vector<Segment> segs;
    e.segments(segs, std::max(viewScale, 1e-9) * 8.0); // mais fino que a tela
    PathSamples path;
    for (const Segment& sg : segs) {
        if (path.pts.empty()) {
            path.pts.push_back(sg.a);
            path.acc.push_back(0.0);
        } else if (distance(path.pts.back(), sg.a) > 1e-9) {
            path.acc.push_back(path.acc.back() + distance(path.pts.back(), sg.a));
            path.pts.push_back(sg.a);
        }
        path.acc.push_back(path.acc.back() + distance(sg.a, sg.b));
        path.pts.push_back(sg.b);
    }
    return path;
}

} // namespace

// Passos: 0 escolher o caminho
//         1 [Method/Base point/Items/ALign items/eXit] <eXit>
//         2 método [Divide/Measure]   3 ponto base
//         4 distância entre itens     5 número de itens
//         6 alinhar os itens ao caminho? [Yes/No]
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
    emit message(tr("Type = Path  Associative = No"));
    prompt();
    return true;
}

bool ToolManager::apPrompt(QString& text) const
{
    if (!apTool())
        return false;
    switch (m_step) {
    case 0: text = tr("Select path curve:"); break;
    case 1: text = tr("Select grip to edit array or [Method/Base point/Items/ALign items/eXit] <eXit>:"); break;
    case 2: text = tr("Enter path method [Divide/Measure] <%1>:").arg(m_apDivide ? tr("Divide") : tr("Measure")); break;
    case 3: text = tr("Specify base point:"); break;
    case 4: text = tr("Specify the distance between items along path <%1>:").arg(QLocale().toString(m_apSpacing, 'f', 4)); break;
    case 5:
        text = m_apDivide ? tr("Enter number of items along path <%1>:").arg(m_apCount)
                          : tr("Specify number of items or [Fill entire path] <%1>:").arg(m_apCount);
        break;
    case 6: text = tr("Align arrayed items to the path? [Yes/No] <%1>:").arg(m_apAlign ? tr("Yes") : tr("No")); break;
    default: return false;
    }
    return true;
}

std::vector<EntityPtr> ToolManager::apItems(bool includeFirst) const
{
    std::vector<EntityPtr> out;
    const EntityPtr pathEntity = m_doc->entity(m_apPath);
    if (!pathEntity)
        return out;
    const PathSamples path = samplePath(*pathEntity, m_viewScale);
    const double L = path.length();
    if (L <= 0.0 || m_apCount < 1)
        return out;
    WorldPoint p0;
    double a0 = 0.0;
    path.at(0.0, p0, a0);
    const WorldPoint base = m_apBase ? *m_apBase : p0;
    // Divide: os itens cobrem o caminho inteiro (no fechado, sem repetir o início).
    bool closed = distance(path.pts.front(), path.pts.back()) < 1e-9;
    double step = m_apSpacing;
    if (m_apDivide)
        step = m_apCount > 1 ? L / double(closed ? m_apCount : m_apCount - 1) : 0.0;
    for (int i = includeFirst ? 0 : 1; i < m_apCount; ++i) {
        const double s = step * i;
        if (s > L + 1e-9)
            break;
        WorldPoint p;
        double a = 0.0;
        path.at(s, p, a);
        for (quint64 id : m_doc->selection()) {
            const EntityPtr e = m_doc->entity(id);
            if (!e)
                continue;
            std::shared_ptr<Entity> copy = e->clone();
            // O ponto base dos objetos vai para o ponto do caminho (sem ponto base, o
            // início do caminho: o primeiro item fica no lugar dos originais).
            copy->move(p.x - base.x, p.y - base.y);
            if (m_apAlign && std::abs(a - a0) > 1e-12)
                copy->rotate(p, a - a0);
            out.push_back(copy);
        }
    }
    return out;
}

void ToolManager::apApply()
{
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
    const double L = pathEntity ? samplePath(*pathEntity, m_viewScale).length() : 0.0;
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
        if (apOpt(upper, {"M", "METHOD", "METODO", "MÉTODO"}))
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
