#include "ToolManager.h"

#include "Document.h"

#include <QLocale>
#include <QRegularExpression>

namespace {

// Número com ponto decimal (ex.: 2.5).
bool parseNumber(const QString& text, double& value)
{
    bool ok = false;
    value = QLocale::c().toDouble(text.trimmed(), &ok);
    return ok;
}

// Ponto "E,N" ou "E N" (ponto decimal, vírgula ou espaço separando).
bool parsePoint(const QString& text, WorldPoint& p)
{
    const QStringList parts =
        text.split(QRegularExpression(QStringLiteral("[,;\\s]+")), Qt::SkipEmptyParts);
    if (parts.size() != 2)
        return false;
    return parseNumber(parts[0], p.x) && parseNumber(parts[1], p.y);
}

QString formatNumber(double v, int decimals)
{
    return QLocale(QLocale::Portuguese, QLocale::Brazil).toString(v, 'f', decimals);
}

double toDegrees(double rad) { return rad * 180.0 / kPi; }
double toRadians(double deg) { return deg * kPi / 180.0; }

} // namespace

ToolManager::ToolManager(Document* doc, QObject* parent)
    : QObject(parent)
    , m_doc(doc)
{
}

bool ToolManager::start(const QString& name)
{
    const QString n = name.toUpper();
    Tool tool = Tool::None;
    if (n == QLatin1String("PONTO") || n == QLatin1String("PO"))
        tool = Tool::Point;
    else if (n == QLatin1String("LINHA") || n == QLatin1String("L"))
        tool = Tool::Line;
    else if (n == QLatin1String("POLILINHA") || n == QLatin1String("PL"))
        tool = Tool::Polyline;
    else if (n == QLatin1String("CIRCULO") || n == QStringLiteral("CÍRCULO") || n == QLatin1String("C"))
        tool = Tool::Circle;
    else if (n == QLatin1String("ARCO") || n == QLatin1String("A"))
        tool = Tool::Arc;
    else if (n == QLatin1String("TEXTO") || n == QLatin1String("T"))
        tool = Tool::Text;
    else if (n == QLatin1String("MOVER") || n == QLatin1String("M"))
        tool = Tool::Move;
    else if (n == QLatin1String("COPIAR") || n == QLatin1String("CO") || n == QLatin1String("CP"))
        tool = Tool::Copy;
    else if (n == QLatin1String("GIRAR") || n == QLatin1String("RO") || n == QLatin1String("G"))
        tool = Tool::Rotate;
    else if (n == QLatin1String("APAGAR") || n == QLatin1String("E") || n == QLatin1String("AP"))
        tool = Tool::Erase;
    else
        return false;

    begin(tool);
    return true;
}

void ToolManager::begin(Tool tool)
{
    finish();
    m_tool = tool;
    m_step = 0;
    m_points.clear();

    const bool needsSelection =
        tool == Tool::Move || tool == Tool::Copy || tool == Tool::Rotate || tool == Tool::Erase;
    if (needsSelection && m_doc->selection().empty()) {
        m_selecting = true;
        emit message(tr("Selecione os objetos (clique ou janela) e tecle Enter:"));
        return;
    }
    if (tool == Tool::Erase) {
        eraseSelection();
        return;
    }
    prompt();
}

void ToolManager::finish()
{
    m_tool = Tool::None;
    m_selecting = false;
    m_step = 0;
    m_points.clear();
    emit previewChanged();
}

void ToolManager::cancel()
{
    if (!isActive())
        return;
    emit message(tr("*Cancelado*"));
    finish();
}

void ToolManager::prompt()
{
    QString text;
    switch (m_tool) {
    case Tool::Point:
        text = tr("Clique o ponto ou digite E,N (Enter = terminar):");
        break;
    case Tool::Line:
        text = m_step == 0 ? tr("Primeiro ponto:")
                           : tr("Próximo ponto (F = fechar, Enter = terminar):");
        break;
    case Tool::Polyline:
        text = m_step == 0 ? tr("Primeiro ponto:")
                           : tr("Próximo ponto (D = desfazer ponto, F = fechar, Enter = terminar):");
        break;
    case Tool::Circle:
        text = m_step == 0 ? tr("Centro do círculo:") : tr("Raio (número ou clique um ponto):");
        break;
    case Tool::Arc:
        text = m_step == 0   ? tr("Ponto inicial do arco:")
               : m_step == 1 ? tr("Segundo ponto (por onde o arco passa):")
                             : tr("Ponto final do arco:");
        break;
    case Tool::Text:
        if (m_step == 0)
            text = tr("Ponto de inserção do texto:");
        else if (m_step == 1)
            text = tr("Altura do texto <%1> (número, clique ou Enter):").arg(formatNumber(m_textHeight, 2));
        else if (m_step == 2)
            text = tr("Ângulo em graus <%1> (número, clique ou Enter):")
                       .arg(formatNumber(toDegrees(m_textAngle), 2));
        else
            text = tr("Digite o texto:");
        break;
    case Tool::Move:
        text = m_step == 0 ? tr("Ponto base:") : tr("Ponto de destino:");
        break;
    case Tool::Copy:
        text = m_step == 0 ? tr("Ponto base:") : tr("Ponto de destino (Enter = terminar):");
        break;
    case Tool::Rotate:
        text = m_step == 0 ? tr("Ponto base (centro do giro):")
                           : tr("Ângulo em graus, anti-horário (ou clique um ponto):");
        break;
    default:
        return;
    }
    emit message(text);
}

std::optional<WorldPoint> ToolManager::referencePoint() const
{
    if (!wantsPoint() || m_points.empty())
        return std::nullopt;
    switch (m_tool) {
    case Tool::Line:
    case Tool::Polyline:
    case Tool::Arc:
        return m_points.back();
    case Tool::Circle:
    case Tool::Text:
    case Tool::Move:
    case Tool::Copy:
    case Tool::Rotate:
        return m_points.front();
    default:
        return std::nullopt;
    }
}

void ToolManager::pointPicked(const WorldPoint& p)
{
    if (!wantsPoint())
        return;

    switch (m_tool) {
    case Tool::Point:
        m_doc->addEntities({std::make_shared<PointEntity>(p)}, tr("Ponto"));
        break;

    case Tool::Line:
        if (m_step > 0 && distance(m_points.back(), p) > 0.0)
            m_doc->addEntities({std::make_shared<LineEntity>(m_points.back(), p)}, tr("Linha"));
        m_points.push_back(p);
        m_step = 1;
        break;

    case Tool::Polyline:
        if (m_points.empty() || distance(m_points.back(), p) > 0.0)
            m_points.push_back(p);
        m_step = 1;
        break;

    case Tool::Circle:
        if (m_step == 0) {
            m_points = {p};
            m_step = 1;
        } else {
            const double r = distance(m_points.front(), p);
            if (r > 0.0) {
                m_doc->addEntities({std::make_shared<CircleEntity>(m_points.front(), r)}, tr("Círculo"));
                finish();
                return;
            }
        }
        break;

    case Tool::Arc:
        m_points.push_back(p);
        if (m_points.size() == 3) {
            auto arc = ArcEntity::fromThreePoints(m_points[0], m_points[1], m_points[2]);
            if (!arc) {
                emit message(tr("Os três pontos estão alinhados. Escolha outro ponto final."));
                m_points.pop_back();
                break;
            }
            m_doc->addEntities({arc}, tr("Arco"));
            finish();
            return;
        }
        m_step = int(m_points.size());
        break;

    case Tool::Text:
        if (m_step == 0) {
            m_points = {p};
            m_step = 1;
        } else if (m_step == 1) {
            const double h = distance(m_points.front(), p);
            if (h > 0.0)
                m_textHeight = h;
            m_step = 2;
        } else if (m_step == 2) {
            m_textAngle = normalizeAngle(std::atan2(p.y - m_points.front().y, p.x - m_points.front().x));
            m_step = 3;
        }
        break;

    case Tool::Move:
    case Tool::Copy:
        if (m_step == 0) {
            m_points = {p};
            m_step = 1;
        } else {
            const double dx = p.x - m_points.front().x, dy = p.y - m_points.front().y;
            const std::vector<EntityPtr> moved = transformedSelection(dx, dy, 0.0);
            if (m_tool == Tool::Move) {
                std::vector<std::pair<quint64, EntityPtr>> list;
                size_t i = 0;
                for (quint64 id : m_doc->selection())
                    list.emplace_back(id, moved[i++]);
                m_doc->replaceEntities(list, tr("Mover"));
                finish();
                return;
            }
            m_doc->addEntities(moved, tr("Copiar"));
        }
        break;

    case Tool::Rotate:
        if (m_step == 0) {
            m_points = {p};
            m_step = 1;
        } else {
            applyRotation(std::atan2(p.y - m_points.front().y, p.x - m_points.front().x));
            return;
        }
        break;

    default:
        break;
    }

    prompt();
    emit previewChanged();
}

bool ToolManager::input(const QString& raw)
{
    const QString text = raw.trimmed();
    const QString upper = text.toUpper();

    // Passo em que qualquer texto vale (o conteúdo do texto).
    if (m_tool == Tool::Text && m_step == 3) {
        if (!text.isEmpty())
            m_doc->addEntities({std::make_shared<TextEntity>(m_points.front(), m_textHeight,
                                                             m_textAngle, text)},
                               tr("Texto"));
        finish();
        return true;
    }

    if (m_selecting) {
        emit message(tr("Selecione com o mouse e tecle Enter para continuar."));
        return true;
    }

    // Opções de letra
    if (m_tool == Tool::Polyline && upper == QLatin1String("D")) {
        if (!m_points.empty())
            m_points.pop_back();
        if (m_points.empty())
            m_step = 0;
        prompt();
        emit previewChanged();
        return true;
    }
    if (m_tool == Tool::Polyline && upper == QLatin1String("F")) {
        commitPolyline(true);
        return true;
    }
    if (m_tool == Tool::Line && upper == QLatin1String("F")) {
        if (m_points.size() >= 3)
            m_doc->addEntities({std::make_shared<LineEntity>(m_points.back(), m_points.front())},
                               tr("Linha"));
        finish();
        return true;
    }

    // Passos que aceitam um número
    double value = 0.0;
    if (parseNumber(text, value)) {
        if (m_tool == Tool::Circle && m_step == 1) {
            if (value > 0.0) {
                m_doc->addEntities({std::make_shared<CircleEntity>(m_points.front(), value)}, tr("Círculo"));
                finish();
            } else {
                emit message(tr("O raio precisa ser maior que zero."));
            }
            return true;
        }
        if (m_tool == Tool::Text && m_step == 1) {
            if (value > 0.0) {
                m_textHeight = value;
                m_step = 2;
            } else {
                emit message(tr("A altura precisa ser maior que zero."));
            }
            prompt();
            return true;
        }
        if (m_tool == Tool::Text && m_step == 2) {
            m_textAngle = normalizeAngle(toRadians(value));
            m_step = 3;
            prompt();
            return true;
        }
        if (m_tool == Tool::Rotate && m_step == 1) {
            applyRotation(toRadians(value));
            return true;
        }
    }

    // Coordenada digitada
    WorldPoint p;
    if (parsePoint(text, p)) {
        pointPicked(p);
        return true;
    }

    // Outro comando digitado no meio deste: cancela este e deixa o novo rodar.
    if (isCommandName(upper.section(QLatin1Char(' '), 0, 0)))
        return false;

    emit message(tr("Entrada não reconhecida: %1").arg(text));
    prompt();
    return true;
}

bool ToolManager::isCommandName(const QString& name)
{
    static const QStringList names = {
        QStringLiteral("PONTO"), QStringLiteral("PO"), QStringLiteral("LINHA"), QStringLiteral("L"),
        QStringLiteral("POLILINHA"), QStringLiteral("PL"), QStringLiteral("CIRCULO"), QStringLiteral("CÍRCULO"),
        QStringLiteral("C"), QStringLiteral("ARCO"), QStringLiteral("A"), QStringLiteral("TEXTO"),
        QStringLiteral("T"), QStringLiteral("MOVER"), QStringLiteral("M"), QStringLiteral("COPIAR"),
        QStringLiteral("CO"), QStringLiteral("CP"), QStringLiteral("GIRAR"), QStringLiteral("RO"),
        QStringLiteral("G"), QStringLiteral("APAGAR"), QStringLiteral("E"), QStringLiteral("AP"),
        QStringLiteral("ZOOM"), QStringLiteral("Z"), QStringLiteral("IR"), QStringLiteral("AJUDA"),
        QStringLiteral("GRADE"), QStringLiteral("SNAP"), QStringLiteral("ORTO"), QStringLiteral("OSNAP"),
        QStringLiteral("DESFAZER"), QStringLiteral("U"), QStringLiteral("REFAZER"), QStringLiteral("SAIR"),
    };
    return names.contains(name);
}

void ToolManager::enter()
{
    if (!isActive())
        return;

    if (m_selecting) {
        if (m_doc->selection().empty()) {
            emit message(tr("Nada selecionado."));
            finish();
            return;
        }
        m_selecting = false;
        if (m_tool == Tool::Erase) {
            eraseSelection();
            return;
        }
        prompt();
        return;
    }

    switch (m_tool) {
    case Tool::Polyline:
        commitPolyline(false);
        return;
    case Tool::Text:
        if (m_step == 1 || m_step == 2) {
            ++m_step; // mantém altura/ângulo atuais
            prompt();
            return;
        }
        break;
    default:
        break;
    }
    finish();
}

void ToolManager::eraseSelection()
{
    const std::vector<quint64> ids(m_doc->selection().begin(), m_doc->selection().end());
    m_doc->removeEntities(ids, tr("Apagar"));
    emit message(tr("%n objeto(s) apagado(s).", nullptr, int(ids.size())));
    finish();
}

void ToolManager::commitPolyline(bool closed)
{
    if (m_points.size() >= 2)
        m_doc->addEntities({std::make_shared<PolylineEntity>(m_points, closed && m_points.size() > 2)},
                           tr("Polilinha"));
    finish();
}

void ToolManager::applyRotation(double angle)
{
    const std::vector<EntityPtr> rotated = transformedSelection(0.0, 0.0, angle);
    std::vector<std::pair<quint64, EntityPtr>> list;
    size_t i = 0;
    for (quint64 id : m_doc->selection())
        list.emplace_back(id, rotated[i++]);
    m_doc->replaceEntities(list, tr("Girar"));
    emit message(tr("Girado %1°.").arg(formatNumber(toDegrees(angle), 4)));
    finish();
}

std::vector<EntityPtr> ToolManager::transformedSelection(double dx, double dy, double angle) const
{
    std::vector<EntityPtr> out;
    for (quint64 id : m_doc->selection()) {
        const EntityPtr e = m_doc->entity(id);
        if (!e)
            continue;
        std::shared_ptr<Entity> copy = e->clone();
        if (dx != 0.0 || dy != 0.0)
            copy->move(dx, dy);
        if (angle != 0.0 && !m_points.empty())
            copy->rotate(m_points.front(), angle);
        out.push_back(copy);
    }
    return out;
}

void ToolManager::setCursor(const WorldPoint& p)
{
    m_cursor = p;
    if (wantsPoint() && !m_points.empty())
        emit previewChanged();
}

std::vector<EntityPtr> ToolManager::preview() const
{
    std::vector<EntityPtr> out;
    if (!wantsPoint() || m_points.empty())
        return out;

    const WorldPoint& c = m_cursor;
    switch (m_tool) {
    case Tool::Line:
        out.push_back(std::make_shared<LineEntity>(m_points.back(), c));
        break;
    case Tool::Polyline: {
        std::vector<WorldPoint> pts = m_points;
        pts.push_back(c);
        out.push_back(std::make_shared<PolylineEntity>(pts, false));
        break;
    }
    case Tool::Circle:
        out.push_back(std::make_shared<LineEntity>(m_points.front(), c));
        if (distance(m_points.front(), c) > 0.0)
            out.push_back(std::make_shared<CircleEntity>(m_points.front(), distance(m_points.front(), c)));
        break;
    case Tool::Arc:
        if (m_points.size() == 1) {
            out.push_back(std::make_shared<LineEntity>(m_points[0], c));
        } else if (auto arc = ArcEntity::fromThreePoints(m_points[0], m_points[1], c)) {
            out.push_back(arc);
        } else {
            out.push_back(std::make_shared<LineEntity>(m_points[0], m_points[1]));
            out.push_back(std::make_shared<LineEntity>(m_points[1], c));
        }
        break;
    case Tool::Text:
        if (m_step == 1 || m_step == 2)
            out.push_back(std::make_shared<LineEntity>(m_points.front(), c));
        break;
    case Tool::Move:
    case Tool::Copy: {
        out.push_back(std::make_shared<LineEntity>(m_points.front(), c));
        const auto moved = transformedSelection(c.x - m_points.front().x, c.y - m_points.front().y, 0.0);
        out.insert(out.end(), moved.begin(), moved.end());
        break;
    }
    case Tool::Rotate: {
        out.push_back(std::make_shared<LineEntity>(m_points.front(), c));
        const double angle = std::atan2(c.y - m_points.front().y, c.x - m_points.front().x);
        const auto rotated = transformedSelection(0.0, 0.0, angle);
        out.insert(out.end(), rotated.begin(), rotated.end());
        break;
    }
    default:
        break;
    }
    return out;
}
