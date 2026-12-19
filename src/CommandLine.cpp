#include "CommandLine.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QMimeData>

namespace {
const char* clipboardMime() { return "application/x-approads-dxf"; }
}

#include <QFontDatabase>
#include <QMouseEvent>
#include <QSettings>
#include <QStyleOption>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QScrollBar>
#include <QVBoxLayout>

CommandLine::CommandLine(QWidget* parent)
    : QWidget(parent)
{
    // Aparência de linha de comando flutuante (estilo em main.cpp).
    setObjectName(QStringLiteral("CommandLine"));
    setAttribute(Qt::WA_StyledBackground);
    const QFont mono = QFontDatabase::systemFont(QFontDatabase::FixedFont);

    m_history = new QPlainTextEdit(this);
    m_history->setReadOnly(true);
    m_history->setFocusPolicy(Qt::NoFocus);
    m_history->setMaximumBlockCount(500);
    m_history->setFont(mono);
    m_history->setMinimumHeight(QFontMetrics(mono).lineSpacing() + 8);
    m_history->setObjectName(QStringLiteral("CommandHistory"));
    m_history->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);

    m_prompt = new QLabel(tr("Command:"), this);
    m_prompt->setFont(mono);

    m_input = new QLineEdit(this);
    m_input->setFont(mono);
    m_input->setPlaceholderText(tr("Type a command (HELP for the list)"));
    m_input->installEventFilter(this);

    auto* inputRow = new QHBoxLayout;
    inputRow->setContentsMargins(0, 0, 0, 0);
    inputRow->addWidget(m_prompt);
    inputRow->addWidget(m_input, 1);

    // Alça para arrastar (à esquerda, como no AutoCAD).
    m_grip = new QWidget(this);
    m_grip->setObjectName(QStringLiteral("CommandGrip"));
    m_grip->setFixedWidth(10);
    m_grip->setCursor(Qt::SizeAllCursor);
    m_grip->setToolTip(tr("Drag to move the command line. Drag the edges to resize. Double-click to reset."));
    m_grip->setAttribute(Qt::WA_StyledBackground);
    m_grip->installEventFilter(this);

    auto* column = new QVBoxLayout;
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(2);
    column->addWidget(m_history, 1);
    column->addLayout(inputRow);

    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(4, 6, 8, 6);
    layout->setSpacing(6);
    layout->addWidget(m_grip);
    layout->addLayout(column, 1);
    setMouseTracking(true);

    connect(m_input, &QLineEdit::returnPressed, this, [this] {
        const QString text = m_input->text();
        m_input->clear();
        emit commandEntered(text.trimmed());
    });
}

void CommandLine::print(const QString& text)
{
    m_history->appendPlainText(text);
    m_history->verticalScrollBar()->setValue(m_history->verticalScrollBar()->maximum());
}

void CommandLine::setPrompt(const QString& text)
{
    m_prompt->setText(text);
}

void CommandLine::insertText(const QString& text)
{
    m_input->insert(text);
}

void CommandLine::focusInput()
{
    m_input->setFocus();
}

bool CommandLine::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == parentWidget() && event->type() == QEvent::Resize) {
        applyPlacement();
        return false;
    }
    if (watched == m_grip) {
        auto* me = static_cast<QMouseEvent*>(event);
        if (event->type() == QEvent::MouseButtonPress && me->button() == Qt::LeftButton) {
            m_dragEdges = 16;
            m_pressGlobal = me->globalPosition().toPoint();
            m_pressGeometry = geometry();
            return true;
        }
        if (event->type() == QEvent::MouseMove && m_dragEdges == 16) {
            mouseMoveEvent(me);
            return true;
        }
        if (event->type() == QEvent::MouseButtonRelease && m_dragEdges) {
            mouseReleaseEvent(me);
            return true;
        }
        if (event->type() == QEvent::MouseButtonDblClick) {
            resetPlacement();
            return true;
        }
    }
    if (watched == m_input && event->type() == QEvent::KeyPress) {
        auto* key = static_cast<QKeyEvent*>(event);
        if (key->key() == Qt::Key_Escape) {
            m_input->clear();
            emit escapePressed();
            return true;
        }
        if (key->key() == Qt::Key_Space && key->modifiers() == Qt::NoModifier
            && (!m_spaceAsEnter || m_spaceAsEnter())) {
            const QString text = m_input->text();
            m_input->clear();
            emit commandEntered(text.trimmed());
            return true;
        }
        if (key->key() == Qt::Key_Delete && m_input->text().isEmpty()) {
            emit deletePressed();
            return true;
        }
        // Copiar/colar objetos (sem texto marcado na linha de comando), como no AutoCAD.
        const bool noTextSelected = !m_input->hasSelectedText();
        const auto mods = key->modifiers() & (Qt::ControlModifier | Qt::ShiftModifier | Qt::AltModifier);
        if (mods == (Qt::ControlModifier | Qt::ShiftModifier) && key->key() == Qt::Key_C) {
            emit shortcutCommand(QStringLiteral("COPYBASE"));
            return true;
        }
        if (mods == (Qt::ControlModifier | Qt::ShiftModifier) && key->key() == Qt::Key_V) {
            emit shortcutCommand(QStringLiteral("PASTEBLOCK"));
            return true;
        }
        if (mods == Qt::ControlModifier && noTextSelected && key->key() == Qt::Key_C) {
            emit shortcutCommand(QStringLiteral("COPYCLIP"));
            return true;
        }
        if (mods == Qt::ControlModifier && noTextSelected && key->key() == Qt::Key_X) {
            emit shortcutCommand(QStringLiteral("CUTCLIP"));
            return true;
        }
        if (mods == Qt::ControlModifier && key->key() == Qt::Key_V) {
            const QMimeData* mime = QGuiApplication::clipboard()->mimeData();
            if (mime && mime->hasFormat(QString::fromLatin1(clipboardMime()))) {
                emit shortcutCommand(QStringLiteral("PASTECLIP"));
                return true;
            }
        }
        if (mods == Qt::ControlModifier && key->key() == Qt::Key_A && m_input->text().isEmpty()) {
            emit shortcutCommand(QStringLiteral("SELECTALL"));
            return true;
        }
        if (key->matches(QKeySequence::Undo)) {
            emit undoPressed();
            return true;
        }
        if (key->matches(QKeySequence::Redo)) {
            emit redoPressed();
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

// ---------------------------------------------------------------- mover e redimensionar

void CommandLine::makeFloating()
{
    if (parentWidget())
        parentWidget()->installEventFilter(this);
    const QVariant v = QSettings().value(QStringLiteral("commandLine/rect"));
    m_rel = v.isValid() ? v.toRectF() : QRectF();
    applyPlacement();
    raise();
}

void CommandLine::resetPlacement()
{
    m_rel = QRectF();
    QSettings().remove(QStringLiteral("commandLine/rect"));
    applyPlacement();
}

void CommandLine::applyPlacement()
{
    QWidget* p = parentWidget();
    if (!p)
        return;
    const int pw = p->width(), ph = p->height();
    QRect r;
    if (m_rel.isEmpty()) {
        // Padrão: embaixo, centrada, com 4 linhas de histórico.
        const int w = std::clamp(pw - 220, std::min(360, pw), 1100);
        const int h = QFontMetrics(m_history->font()).lineSpacing() * 5 + 40;
        r = QRect((pw - w) / 2, ph - h - 14, w, h);
    } else {
        r = QRect(int(m_rel.x() * pw), int(m_rel.y() * ph), int(m_rel.width() * pw), int(m_rel.height() * ph));
    }
    r.setWidth(std::clamp(r.width(), 260, std::max(260, pw)));
    r.setHeight(std::clamp(r.height(), minimumSizeHint().height(), std::max(minimumSizeHint().height(), ph)));
    r.moveLeft(std::clamp(r.left(), 0, std::max(0, pw - r.width())));
    r.moveTop(std::clamp(r.top(), 0, std::max(0, ph - r.height())));
    setGeometry(r);
}

void CommandLine::savePlacement()
{
    QWidget* p = parentWidget();
    if (!p || p->width() <= 0 || p->height() <= 0)
        return;
    const QRect g = geometry();
    m_rel = QRectF(double(g.x()) / p->width(), double(g.y()) / p->height(), double(g.width()) / p->width(),
                   double(g.height()) / p->height());
    QSettings().setValue(QStringLiteral("commandLine/rect"), m_rel);
}

int CommandLine::edgesAt(const QPoint& pos) const
{
    const int m = 6;
    int e = 0;
    if (pos.x() < m)
        e |= 1;
    if (pos.x() > width() - m)
        e |= 2;
    if (pos.y() < m)
        e |= 4;
    if (pos.y() > height() - m)
        e |= 8;
    return e;
}

void CommandLine::mousePressEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton) {
        m_dragEdges = edgesAt(event->position().toPoint());
        if (!m_dragEdges)
            m_dragEdges = 16; // clicou no fundo: move
        m_pressGlobal = event->globalPosition().toPoint();
        m_pressGeometry = geometry();
        event->accept();
        return;
    }
    QWidget::mousePressEvent(event);
}

void CommandLine::mouseMoveEvent(QMouseEvent* event)
{
    if (!m_dragEdges) {
        const int e = edgesAt(event->position().toPoint());
        if ((e & 3) && (e & 12))
            setCursor((e == 5 || e == 10) ? Qt::SizeFDiagCursor : Qt::SizeBDiagCursor);
        else if (e & 3)
            setCursor(Qt::SizeHorCursor);
        else if (e & 12)
            setCursor(Qt::SizeVerCursor);
        else
            unsetCursor();
        return;
    }
    QWidget* p = parentWidget();
    const QPoint d = event->globalPosition().toPoint() - m_pressGlobal;
    QRect r = m_pressGeometry;
    const int minW = 260, minH = minimumSizeHint().height();
    if (m_dragEdges == 16) {
        r.translate(d);
    } else {
        if (m_dragEdges & 1)
            r.setLeft(std::min(r.left() + d.x(), r.right() - minW));
        if (m_dragEdges & 2)
            r.setRight(std::max(r.right() + d.x(), r.left() + minW));
        if (m_dragEdges & 4)
            r.setTop(std::min(r.top() + d.y(), r.bottom() - minH));
        if (m_dragEdges & 8)
            r.setBottom(std::max(r.bottom() + d.y(), r.top() + minH));
    }
    if (p) {
        r.moveLeft(std::clamp(r.left(), 0, std::max(0, p->width() - r.width())));
        r.moveTop(std::clamp(r.top(), 0, std::max(0, p->height() - r.height())));
    }
    setGeometry(r);
}

void CommandLine::mouseReleaseEvent(QMouseEvent* event)
{
    if (m_dragEdges) {
        m_dragEdges = 0;
        savePlacement();
        event->accept();
        return;
    }
    QWidget::mouseReleaseEvent(event);
}

void CommandLine::mouseDoubleClickEvent(QMouseEvent* event)
{
    QWidget::mouseDoubleClickEvent(event);
}
