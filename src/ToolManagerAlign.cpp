// ALIGN (AL): alinha objetos por pares de pontos origem/destino, como no AutoCAD.
#include "ToolManager.h"

#include "Document.h"

#include <cmath>

// Passos (m_points guarda origem, destino, origem, destino...):
//   0 primeiro ponto de origem   1 primeiro destino
//   2 segundo ponto de origem ou <continuar>   3 segundo destino
//   4 terceiro ponto de origem ou <continuar>  5 terceiro destino
//   6 Escalar os objetos pelos pontos de alinhamento? [Yes/No] <N>
bool ToolManager::alTool() const { return m_tool == Tool::Align; }

bool ToolManager::alValueStep() const { return alTool() && m_step == 6; }

bool ToolManager::alAfterSelection()
{
    if (!alTool())
        return false;
    m_points.clear();
    m_step = 0;
    prompt();
    return true;
}

bool ToolManager::alPrompt(QString& text) const
{
    if (!alTool())
        return false;
    switch (m_step) {
    case 0: text = tr("Specify first source point:"); break;
    case 1: text = tr("Specify first destination point:"); break;
    case 2: text = tr("Specify second source point or <continue>:"); break;
    case 3: text = tr("Specify second destination point:"); break;
    case 4: text = tr("Specify third source point or <continue>:"); break;
    case 5: text = tr("Specify third destination point:"); break;
    case 6: text = tr("Scale objects based on alignment points? [Yes/No] <N>:"); break;
    default: return false;
    }
    return true;
}

void ToolManager::alApply(bool scaleObjects)
{
    const WorldPoint s1 = m_points[0], d1 = m_points[1];
    double angle = 0.0, factor = 1.0;
    if (m_points.size() >= 4) {
        const WorldPoint s2 = m_points[2], d2 = m_points[3];
        const double ls = distance(s1, s2), ld = distance(d1, d2);
        if (ls > 1e-12 && ld > 1e-12) {
            angle = std::atan2(d2.y - d1.y, d2.x - d1.x) - std::atan2(s2.y - s1.y, s2.x - s1.x);
            if (scaleObjects)
                factor = ld / ls;
        }
    }
    std::vector<EntityPtr> copies;
    for (quint64 id : m_doc->selection()) {
        const EntityPtr e = m_doc->entity(id);
        if (!e)
            continue;
        std::shared_ptr<Entity> copy = e->clone();
        copy->move(d1.x - s1.x, d1.y - s1.y);
        if (std::abs(angle) > 1e-15)
            copy->rotate(d1, angle);
        if (std::abs(factor - 1.0) > 1e-15)
            copy->scale(d1, factor);
        copies.push_back(copy);
    }
    replaceSelection(copies, tr("Align"));
    finish();
}

bool ToolManager::alPoint(const WorldPoint& p)
{
    if (!alTool() || m_step > 5)
        return false;
    m_points.resize(size_t(m_step));
    m_points.push_back(p);
    ++m_step;
    if (m_step == 6 && m_points.size() >= 6) {
        // Três pares: no plano vale o mesmo que dois pares, sem perguntar a escala (como no CAD).
        alApply(false);
        return true;
    }
    prompt();
    return true;
}

bool ToolManager::alInput(const QString& text, const QString& upper)
{
    Q_UNUSED(text);
    if (!alTool() || m_step != 6)
        return false;
    if (upper == QLatin1String("Y") || upper == QLatin1String("YES") || upper == QLatin1String("S")
        || upper == QLatin1String("SIM")) {
        alApply(true);
        return true;
    }
    if (upper == QLatin1String("N") || upper == QLatin1String("NO") || upper == QLatin1String("NAO")
        || upper == QString::fromUtf8("NÃO")) {
        alApply(false);
        return true;
    }
    return false;
}

bool ToolManager::alEnter()
{
    if (!alTool())
        return false;
    switch (m_step) {
    case 2: alApply(false); break; // um par: só move
    case 4: m_step = 6; prompt(); break;
    case 6: alApply(false); break;
    default: finish(); break;
    }
    return true;
}

void ToolManager::alPreview(std::vector<EntityPtr>& out) const
{
    if (!alTool() || m_selecting)
        return;
    // Linhas de cada par origem → destino; o par em andamento segue o mouse.
    for (size_t i = 0; i + 1 < m_points.size(); i += 2) {
        auto l = std::make_shared<LineEntity>(m_points[i], m_points[i + 1]);
        l->props.color = Color::fromIndex(3);
        out.push_back(l);
    }
    if (m_step % 2 == 1 && m_step <= 5 && !m_points.empty()) {
        auto l = std::make_shared<LineEntity>(m_points.back(), m_cursor);
        l->props.color = Color::fromIndex(3);
        out.push_back(l);
    }
}
