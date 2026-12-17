#include "CommandLine.h"

#include <QFontDatabase>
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
    const QFont mono = QFontDatabase::systemFont(QFontDatabase::FixedFont);

    m_history = new QPlainTextEdit(this);
    m_history->setReadOnly(true);
    m_history->setFocusPolicy(Qt::NoFocus);
    m_history->setMaximumBlockCount(500);
    m_history->setFont(mono);
    m_history->setFixedHeight(QFontMetrics(mono).lineSpacing() * 5 + 10);

    m_prompt = new QLabel(tr("Comando:"), this);
    m_prompt->setFont(mono);

    m_input = new QLineEdit(this);
    m_input->setFont(mono);
    m_input->setPlaceholderText(tr("Digite um comando (AJUDA para ver a lista)"));
    m_input->installEventFilter(this);

    auto* inputRow = new QHBoxLayout;
    inputRow->setContentsMargins(0, 0, 0, 0);
    inputRow->addWidget(m_prompt);
    inputRow->addWidget(m_input, 1);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(4, 2, 4, 2);
    layout->setSpacing(2);
    layout->addWidget(m_history);
    layout->addLayout(inputRow);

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

void CommandLine::focusInput()
{
    m_input->setFocus();
}

bool CommandLine::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == m_input && event->type() == QEvent::KeyPress) {
        auto* key = static_cast<QKeyEvent*>(event);
        if (key->key() == Qt::Key_Escape) {
            m_input->clear();
            emit escapePressed();
            return true;
        }
        if (key->key() == Qt::Key_Delete && m_input->text().isEmpty()) {
            emit deletePressed();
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
