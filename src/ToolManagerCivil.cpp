// Ferramenta genérica dos comandos do InfoModel 3D (pontos COGO, PIs de alinhamento, PVIs de greide):
// quem chama (MainWindowCivilTools.cpp) diz o que perguntar e o que fazer com cada ponto ou texto.
#include "ToolManager.h"

#include <QLocale>
#include <QRegularExpression>

namespace {
bool cvNumber(const QString& s, double& v)
{
    bool ok = false;
    v = QLocale::c().toDouble(s.trimmed(), &ok);
    return ok;
}
} // namespace

void ToolManager::startCivilPick(CivilPick pick)
{
    if (isActive())
        cancel();
    m_civ = std::move(pick);
    begin(Tool::CivilPick);
    prompt();
}

void ToolManager::endCivilPick()
{
    if (m_tool == Tool::CivilPick)
        finish();
}

bool ToolManager::civilPickActive() const { return m_tool == Tool::CivilPick; }

bool ToolManager::cvPrompt(QString& text) const
{
    if (m_tool != Tool::CivilPick)
        return false;
    text = m_civ.prompt ? m_civ.prompt() : tr("Specify point:");
    return true;
}

bool ToolManager::cvValueStep() const { return m_tool == Tool::CivilPick && m_civ.valueStep && m_civ.valueStep(); }

bool ToolManager::cvPoint(const WorldPoint& p)
{
    if (m_tool != Tool::CivilPick)
        return false;
    m_points = {p};
    if (m_civ.point) {
        auto fn = m_civ.point; // pode terminar o comando
        fn(p, m_cursorZ);
    }
    if (m_tool == Tool::CivilPick)
        prompt();
    return true;
}

bool ToolManager::cvInput(const QString& text)
{
    if (m_civ.text) {
        auto fn = m_civ.text;
        if (fn(text)) {
            if (m_tool == Tool::CivilPick)
                prompt();
            emit previewChanged();
            return true;
        }
    }
    // Ponto digitado: E,N ou E,N,Z.
    if (!cvValueStep()) {
        const QStringList parts = text.split(QRegularExpression(QStringLiteral("[,;\\s]+")), Qt::SkipEmptyParts);
        double x = 0, y = 0, z = 0;
        if ((parts.size() == 2 || parts.size() == 3) && cvNumber(parts[0], x) && cvNumber(parts[1], y)
            && (parts.size() == 2 || cvNumber(parts[2], z))) {
            m_points = {{x, y}};
            if (m_civ.point) {
                auto fn = m_civ.point;
                fn({x, y}, parts.size() == 3 ? z : m_cursorZ);
            }
            if (m_tool == Tool::CivilPick)
                prompt();
            emit previewChanged();
            return true;
        }
    }
    if (isCommandName(text.toUpper()))
        return false; // outro comando: cancela este
    emit message(tr("Invalid input: %1").arg(text));
    prompt();
    return true;
}

bool ToolManager::cvEnter()
{
    if (m_tool != Tool::CivilPick)
        return false;
    if (m_civ.enter) {
        auto fn = m_civ.enter;
        fn();
        if (m_tool == Tool::CivilPick)
            prompt();
        emit previewChanged();
    } else {
        finish();
    }
    return true;
}

void ToolManager::cvPreview(std::vector<EntityPtr>& out) const
{
    if (m_tool == Tool::CivilPick && m_civ.preview)
        m_civ.preview(m_cursor, out);
}
