// 3DPOLY (3P): polilinha 3D, como no AutoCAD. Cada vértice tem o seu Z: o do ponto do
// OSNAP clicado (objeto com elevação), ou o digitado (E,N,Z ou @dE,dN,dZ).
#include "ToolManager.h"

#include "Document.h"

#include <QLocale>
#include <QRegularExpression>

#include <cmath>

namespace {

bool p3Number(const QString& s, double& v)
{
    bool ok = false;
    v = QLocale::c().toDouble(QString(s.trimmed()).replace(QLatin1Char(','), QLatin1Char('.')), &ok);
    if (!ok)
        v = QLocale().toDouble(s.trimmed(), &ok);
    return ok;
}

} // namespace

bool ToolManager::p3Tool() const { return m_tool == Tool::Poly3D; }

bool ToolManager::p3Prompt(QString& text) const
{
    if (!p3Tool())
        return false;
    if (m_points.empty())
        text = tr("Specify start point of polyline:");
    else if (m_points.size() < 3)
        text = tr("Specify endpoint of line or [Undo]:");
    else
        text = tr("Specify endpoint of line or [Close/Undo]:");
    return true;
}

bool ToolManager::p3Point(const WorldPoint& p)
{
    if (!p3Tool())
        return false;
    const double z = m_p3NextZ ? *m_p3NextZ : m_cursorZ;
    m_p3NextZ.reset();
    if (!m_points.empty() && distance(m_points.back(), p) < 1e-12 && std::abs(m_p3z.back() - z) < 1e-12)
        return true; // mesmo ponto
    m_points.push_back(p);
    m_p3z.push_back(z);
    m_step = 1;
    prompt();
    return true;
}

void ToolManager::p3Commit(bool close)
{
    if (m_points.size() >= 2) {
        auto pl = std::make_shared<PolylineEntity>(m_points, close && m_points.size() > 2);
        pl->zs = m_p3z;
        m_doc->addNewEntities({pl}, tr("3D Polyline"));
    }
    finish();
}

bool ToolManager::p3Input(const QString& text, const QString& upper)
{
    if (!p3Tool())
        return false;
    if (upper == QLatin1String("U") || upper == QLatin1String("UNDO") || upper == QLatin1String("D") || upper == QLatin1String("DESFAZER")) {
        if (!m_points.empty()) {
            m_points.pop_back();
            m_p3z.pop_back();
        }
        if (m_points.empty())
            m_step = 0;
        prompt();
        emit previewChanged();
        return true;
    }
    if ((upper == QLatin1String("C") || upper == QLatin1String("CLOSE") || upper == QLatin1String("F") || upper == QLatin1String("FECHAR"))
        && m_points.size() >= 3) {
        p3Commit(true);
        return true;
    }
    // Ponto digitado: E,N[,Z]  @dE,dN[,dZ]  @dist<ângulo  ou só a distância (na direção do cursor).
    QString t = text.trimmed();
    const bool relative = t.startsWith(QLatin1Char('@'));
    if (relative)
        t = t.mid(1).trimmed();
    const std::optional<WorldPoint> last = m_points.empty() ? std::nullopt : std::optional<WorldPoint>(m_points.back());
    const double lastZ = m_p3z.empty() ? 0.0 : m_p3z.back();
    if (relative && !last)
        return false;
    if (relative && t.contains(QLatin1Char('<'))) {
        double d = 0, a = 0;
        const QStringList parts = t.split(QLatin1Char('<'));
        if (parts.size() != 2 || !p3Number(parts[0], d) || !p3Number(parts[1], a))
            return false;
        m_p3NextZ = lastZ;
        pointPicked({last->x + d * std::cos(a * kPi / 180.0), last->y + d * std::sin(a * kPi / 180.0)});
        return true;
    }
    const QStringList parts = t.split(QRegularExpression(QStringLiteral("[,;\\s]+")), Qt::SkipEmptyParts);
    if (parts.size() == 2 || parts.size() == 3) {
        double x = 0, y = 0, z = 0;
        if (!p3Number(parts[0], x) || !p3Number(parts[1], y) || (parts.size() == 3 && !p3Number(parts[2], z)))
            return false;
        if (relative) {
            m_p3NextZ = lastZ + z;
            pointPicked({last->x + x, last->y + y});
        } else {
            m_p3NextZ = parts.size() == 3 ? z : 0.0;
            pointPicked({x, y});
        }
        return true;
    }
    double dist = 0.0;
    if (parts.size() == 1 && last && p3Number(parts[0], dist) && !relative) {
        WorldPoint dir = m_cursor - *last;
        const double len = std::hypot(dir.x, dir.y);
        if (len <= 0.0)
            return true;
        m_p3NextZ = lastZ;
        pointPicked(*last + dir * (dist / len));
        return true;
    }
    return false;
}

bool ToolManager::p3Enter()
{
    if (!p3Tool())
        return false;
    p3Commit(false);
    return true;
}

void ToolManager::p3Preview(std::vector<EntityPtr>& out) const
{
    if (!p3Tool() || m_points.empty())
        return;
    std::vector<WorldPoint> pts = m_points;
    std::vector<double> zs = m_p3z;
    pts.push_back(m_cursor);
    zs.push_back(m_cursorZ);
    auto pl = std::make_shared<PolylineEntity>(pts, false);
    pl->zs = zs;
    out.push_back(pl);
}
