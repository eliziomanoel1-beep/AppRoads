// MOVE, COPY, ROTATE e SCALE com os pedidos e opções do CAD:
// ponto base ou [Deslocamento], segundo ponto ou <usar o primeiro como deslocamento>,
// COPY com [Matriz/Sair/Desfazer] e modo Único/Múltiplo, ROTATE e SCALE com
// [Cópia/Referência] e o último valor usado entre < >.
#include "ToolManager.h"

#include "Document.h"

#include <QLocale>

#include <cmath>

namespace {

QString num(double v) { return QLocale().toString(v, 'f', 4); }
bool parseNumber(const QString& text, double& value)
{
    bool ok = false;
    value = QLocale::c().toDouble(text.trimmed(), &ok);
    return ok;
}
double toDegrees(double rad) { return rad * 180.0 / kPi; }
double toRadians(double deg) { return deg * kPi / 180.0; }

bool opt(const QString& upper, std::initializer_list<const char*> words)
{
    for (const char* w : words)
        if (upper == QString::fromUtf8(w))
            return true;
    return false;
}

} // namespace

bool ToolManager::xformTool() const
{
    return m_tool == Tool::Move || m_tool == Tool::Copy || m_tool == Tool::Rotate || m_tool == Tool::Scale;
}

void ToolManager::xformBegin()
{
    m_xfSettingsShown = false;
    m_rotRefSet = false;
    m_scaleRefSet = false;
    m_copyBatches.clear();
    m_xfCopy = false;
}

bool ToolManager::xformPrompt(QString& text)
{
    if (!xformTool() || m_selecting)
        return false;
    if (!m_xfSettingsShown) {
        m_xfSettingsShown = true;
        if (m_tool == Tool::Copy)
            emit message(tr("Current settings: Copy mode = %1").arg(m_copySingle ? tr("Single") : tr("Multiple")));
        else if (m_tool == Tool::Rotate)
            emit message(tr("Current positive angle in UCS: ANGDIR=%1 ANGBASE=%2")
                             .arg(m_doc->units().clockwise ? tr("clockwise") : tr("counterclockwise"),
                                  units::formatAngle(m_doc->units().angbase, m_doc->units())));
    }
    const bool copied = !m_copyBatches.empty();
    switch (m_step) {
    case 0:
        if (m_tool == Tool::Move)
            text = tr("Specify base point or [Displacement] <Displacement>:");
        else if (m_tool == Tool::Copy)
            text = tr("Specify base point or [Displacement/mOde] <Displacement>:");
        else
            text = tr("Specify base point:");
        return true;
    case 1:
        if (m_tool == Tool::Move)
            text = tr("Specify second point or <use first point as displacement>:");
        else if (m_tool == Tool::Copy)
            text = copied ? tr("Specify second point or [Array/Exit/Undo] <Exit>:")
                          : tr("Specify second point or [Array] <use first point as displacement>:");
        else if (m_tool == Tool::Rotate)
            text = tr("Specify rotation angle or [Copy/Reference] <%1>:").arg(num(m_lastRotateDeg));
        else
            text = tr("Specify scale factor or [Copy/Reference] <%1>:").arg(num(m_lastScale));
        return true;
    case 2:
        text = m_tool == Tool::Rotate ? tr("Specify the reference angle <%1>:").arg(num(m_rotRefDeg))
                                      : tr("Specify reference length <%1>:").arg(num(m_scaleRefLen));
        return true;
    case 3:
        text = tr("Specify second point:");
        return true;
    case 4:
        text = m_tool == Tool::Rotate ? tr("Specify the new angle or [Points] <%1>:").arg(num(m_lastRotateDeg))
                                      : tr("Specify new length or [Points] <%1>:").arg(num(m_scaleRefLen));
        return true;
    case 41:
        text = tr("Specify first point:");
        return true;
    case 42:
        text = tr("Specify second point:");
        return true;
    case 5:
        text = tr("Specify displacement <%1, %2>:").arg(num(m_lastDisp.x), num(m_lastDisp.y));
        return true;
    case 6:
        text = tr("Enter a copy mode option [Single/Multiple] <%1>:").arg(m_copySingle ? tr("Single") : tr("Multiple"));
        return true;
    case 7:
        text = tr("Enter number of items to array <%1>:").arg(m_copyArrayN);
        return true;
    case 8:
        text = tr("Specify second point or [Fit]:");
        return true;
    default:
        return false;
    }
}

void ToolManager::xformCopyBy(const WorldPoint& d, int items, bool fit)
{
    std::vector<EntityPtr> all;
    const int n = std::max(items, 2);
    for (int k = 1; k < n; ++k) {
        const double f = fit ? double(k) / double(n - 1) : double(k);
        const auto part = transformedSelection(d.x * f, d.y * f, 0.0);
        all.insert(all.end(), part.begin(), part.end());
    }
    if (items <= 1)
        all = transformedSelection(d.x, d.y, 0.0);
    m_copyBatches.push_back(m_doc->addEntities(all, tr("Copy")));
}

void ToolManager::xformMoveBy(const WorldPoint& d)
{
    m_lastDisp = d;
    if (m_tool == Tool::Move) {
        replaceSelection(transformedSelection(d.x, d.y, 0.0), tr("Move"));
        finish();
        return;
    }
    xformCopyBy(d, 1, false);
    if (m_copySingle) {
        finish();
        return;
    }
    prompt();
}

void ToolManager::xformRotate(double radians)
{
    m_lastRotateDeg = toDegrees(radians);
    const auto rotated = transformedSelection(0.0, 0.0, radians);
    if (m_xfCopy)
        m_doc->addEntities(rotated, tr("Rotate"));
    else
        replaceSelection(rotated, tr("Rotate"));
    emit message(tr("Rotated %1°.").arg(QLocale().toString(m_lastRotateDeg, 'f', 4)));
    finish();
}

void ToolManager::xformScale(double factor)
{
    if (factor <= 0.0) {
        emit message(tr("The factor must be greater than zero."));
        prompt();
        return;
    }
    m_lastScale = factor;
    const auto scaled = scaledSelection(factor);
    if (m_xfCopy)
        m_doc->addEntities(scaled, tr("Scale"));
    else
        replaceSelection(scaled, tr("Scale"));
    emit message(tr("Scale factor applied: %1.").arg(QLocale().toString(factor, 'f', 4)));
    finish();
}

bool ToolManager::xformInput(const QString& text, const QString& upper)
{
    if (!xformTool() || m_selecting)
        return false;
    double value = 0.0;
    const bool isNumber = parseNumber(text, value);
    switch (m_step) {
    case 0:
        if ((m_tool == Tool::Move || m_tool == Tool::Copy) && opt(upper, {"D", "DISPLACEMENT", "DESLOCAMENTO"})) {
            m_step = 5;
            prompt();
            return true;
        }
        if (m_tool == Tool::Copy && opt(upper, {"O", "MODE", "MODO"})) {
            m_step = 6;
            prompt();
            return true;
        }
        return false;
    case 1:
        if (m_tool == Tool::Copy && opt(upper, {"A", "ARRAY", "MATRIZ"})) {
            m_step = 7;
            prompt();
            return true;
        }
        if (m_tool == Tool::Copy && !m_copyBatches.empty() && opt(upper, {"E", "EXIT", "SAIR"})) {
            finish();
            return true;
        }
        if (m_tool == Tool::Copy && opt(upper, {"U", "UNDO", "DESFAZER"})) {
            if (m_copyBatches.empty()) {
                emit message(tr("Nothing to undo."));
            } else {
                m_doc->removeEntities(m_copyBatches.back(), tr("Copy"));
                m_copyBatches.pop_back();
            }
            prompt();
            return true;
        }
        if ((m_tool == Tool::Rotate || m_tool == Tool::Scale) && opt(upper, {"C", "COPY", "COPIA", "CÓPIA"})) {
            m_xfCopy = true;
            emit message(m_tool == Tool::Rotate ? tr("Rotating a copy of the selected objects.")
                                                : tr("Scaling a copy of the selected objects."));
            prompt();
            return true;
        }
        if ((m_tool == Tool::Rotate || m_tool == Tool::Scale) && opt(upper, {"R", "REFERENCE", "REFERENCIA", "REFERÊNCIA"})) {
            m_step = 2;
            prompt();
            return true;
        }
        if (m_tool == Tool::Rotate && isNumber) {
            xformRotate(toRadians(value));
            return true;
        }
        if (m_tool == Tool::Scale && isNumber) {
            xformScale(value);
            return true;
        }
        return false;
    case 2:
        if (isNumber) {
            if (m_tool == Tool::Rotate) {
                m_rotRefDeg = value;
                m_step = 4;
            } else if (value > 0.0) {
                m_scaleRefLen = value;
                m_step = 4;
            } else {
                emit message(tr("The length must be greater than zero."));
            }
            prompt();
            return true;
        }
        return false;
    case 4:
        if (opt(upper, {"P", "POINTS", "PONTOS"})) {
            m_step = 41;
            prompt();
            return true;
        }
        if (isNumber) {
            if (m_tool == Tool::Rotate)
                xformRotate(toRadians(value - m_rotRefDeg));
            else
                xformScale(value / m_scaleRefLen);
            return true;
        }
        return false;
    case 6:
        if (opt(upper, {"S", "SINGLE", "UNICO", "ÚNICO"}) || opt(upper, {"M", "MULTIPLE", "MULTIPLO", "MÚLTIPLO"})) {
            m_copySingle = opt(upper, {"S", "SINGLE", "UNICO", "ÚNICO"});
            m_step = 0;
            prompt();
            return true;
        }
        return false;
    case 7:
        if (isNumber) {
            const int n = int(std::lround(value));
            if (n >= 2 && n <= 100000) {
                m_copyArrayN = n;
                m_step = 8;
            } else {
                emit message(tr("Use 2 or more items."));
            }
            prompt();
            return true;
        }
        return false;
    case 8:
        if (opt(upper, {"F", "FIT", "AJUSTAR"})) {
            m_copyArrayFit = !m_copyArrayFit;
            emit message(m_copyArrayFit ? tr("Fit: the items are spread between the two points.")
                                        : tr("The second point sets the spacing between items."));
            prompt();
            return true;
        }
        return false;
    default:
        return false;
    }
}

bool ToolManager::xformEnter()
{
    if (!xformTool() || m_selecting)
        return false;
    switch (m_step) {
    case 0:
        if (m_tool == Tool::Move || m_tool == Tool::Copy) {
            m_step = 5; // <Deslocamento>
            prompt();
            return true;
        }
        return false;
    case 1:
        if (m_tool == Tool::Move || m_tool == Tool::Copy) {
            if (!m_copyBatches.empty()) {
                finish(); // <Sair>
                return true;
            }
            // <usar o primeiro ponto como deslocamento>
            xformMoveBy(m_points.front());
            if (m_tool == Tool::Copy && isActive())
                finish();
            return true;
        }
        if (m_tool == Tool::Rotate)
            xformRotate(toRadians(m_lastRotateDeg));
        else
            xformScale(m_lastScale);
        return true;
    case 2:
        m_step = 4; // mantém a referência
        prompt();
        return true;
    case 4:
        if (m_tool == Tool::Rotate)
            xformRotate(toRadians(m_lastRotateDeg - m_rotRefDeg));
        else
            xformScale(1.0);
        return true;
    case 5:
        m_points = {{0.0, 0.0}};
        xformMoveBy(m_lastDisp);
        if (m_tool == Tool::Copy && isActive())
            finish();
        return true;
    case 6:
    case 7:
        m_step = m_step == 6 ? 0 : 8;
        prompt();
        return true;
    default:
        return true;
    }
}

bool ToolManager::xformPoint(const WorldPoint& p)
{
    if (!xformTool())
        return false;
    switch (m_step) {
    case 0:
        m_points = {p};
        m_step = 1;
        prompt();
        return true;
    case 1:
        if (m_tool == Tool::Move || m_tool == Tool::Copy) {
            xformMoveBy(p - m_points.front());
        } else if (m_tool == Tool::Rotate) {
            const WorldPoint b = m_points.front();
            xformRotate(std::atan2(p.y - b.y, p.x - b.x));
        } else if (distance(m_points.front(), p) > 0.0) {
            xformScale(distance(m_points.front(), p));
        }
        return true;
    case 2: // referência por dois pontos
        m_refA = p;
        m_step = 3;
        prompt();
        return true;
    case 3:
        if (distance(m_refA, p) > 0.0) {
            if (m_tool == Tool::Rotate)
                m_rotRefDeg = toDegrees(std::atan2(p.y - m_refA.y, p.x - m_refA.x));
            else
                m_scaleRefLen = distance(m_refA, p);
            m_step = 4;
        }
        prompt();
        return true;
    case 4: {
        const WorldPoint b = m_points.front();
        if (m_tool == Tool::Rotate)
            xformRotate(std::atan2(p.y - b.y, p.x - b.x) - toRadians(m_rotRefDeg));
        else if (distance(b, p) > 0.0)
            xformScale(distance(b, p) / m_scaleRefLen);
        return true;
    }
    case 41:
        m_refB = p;
        m_step = 42;
        prompt();
        return true;
    case 42:
        if (distance(m_refB, p) > 0.0) {
            if (m_tool == Tool::Rotate)
                xformRotate(std::atan2(p.y - m_refB.y, p.x - m_refB.x) - toRadians(m_rotRefDeg));
            else
                xformScale(distance(m_refB, p) / m_scaleRefLen);
        }
        return true;
    case 5: // deslocamento digitado (x,y) ou clicado
        m_points = {{0.0, 0.0}};
        xformMoveBy(p);
        if (m_tool == Tool::Copy && isActive())
            finish();
        return true;
    case 8: {
        const WorldPoint d = p - m_points.front();
        xformCopyBy(d, m_copyArrayN, m_copyArrayFit);
        m_copyArrayFit = false;
        m_step = 1;
        if (m_copySingle)
            finish();
        else
            prompt();
        return true;
    }
    default:
        return true;
    }
}

bool ToolManager::xformPreview(std::vector<EntityPtr>& out) const
{
    if (!xformTool() || m_selecting || m_points.empty())
        return false;
    const WorldPoint& c = m_cursor;
    const WorldPoint& base = m_points.front();
    switch (m_step) {
    case 1:
        out.push_back(std::make_shared<LineEntity>(base, c));
        if (m_tool == Tool::Move || m_tool == Tool::Copy) {
            const auto moved = transformedSelection(c.x - base.x, c.y - base.y, 0.0);
            out.insert(out.end(), moved.begin(), moved.end());
        } else if (m_tool == Tool::Rotate) {
            const auto r = transformedSelection(0.0, 0.0, std::atan2(c.y - base.y, c.x - base.x));
            out.insert(out.end(), r.begin(), r.end());
        } else if (distance(base, c) > 0.0) {
            const auto s = scaledSelection(distance(base, c));
            out.insert(out.end(), s.begin(), s.end());
        }
        return true;
    case 3:
        out.push_back(std::make_shared<LineEntity>(m_refA, c));
        return true;
    case 4:
        out.push_back(std::make_shared<LineEntity>(base, c));
        if (m_tool == Tool::Rotate) {
            const auto r = transformedSelection(0.0, 0.0, std::atan2(c.y - base.y, c.x - base.x) - toRadians(m_rotRefDeg));
            out.insert(out.end(), r.begin(), r.end());
        } else if (distance(base, c) > 0.0) {
            const auto s = scaledSelection(distance(base, c) / m_scaleRefLen);
            out.insert(out.end(), s.begin(), s.end());
        }
        return true;
    case 42:
        out.push_back(std::make_shared<LineEntity>(m_refB, c));
        return true;
    case 8: {
        out.push_back(std::make_shared<LineEntity>(base, c));
        const WorldPoint d = c - base;
        const int n = std::max(m_copyArrayN, 2);
        for (int k = 1; k < n; ++k) {
            const double f = m_copyArrayFit ? double(k) / double(n - 1) : double(k);
            const auto part = transformedSelection(d.x * f, d.y * f, 0.0);
            out.insert(out.end(), part.begin(), part.end());
        }
        return true;
    }
    default:
        return true;
    }
}
