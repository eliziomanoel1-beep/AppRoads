#include "CommandLine.h"

#include <QFontDatabase>
#include <QFontMetrics>
#include <QHBoxLayout>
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
    m_history->setFixedHeight(QFontMetrics(mono).lineSpacing() * 4 + 10);

    auto* prompt = new QLabel(tr("Comando:"), this);
    prompt->setFont(mono);

    m_input = new QLineEdit(this);
    m_input->setFont(mono);
    m_input->setPlaceholderText(tr("Digite um comando (AJUDA para ver a lista)"));

    auto* inputRow = new QHBoxLayout;
    inputRow->setContentsMargins(0, 0, 0, 0);
    inputRow->addWidget(prompt);
    inputRow->addWidget(m_input, 1);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(4, 2, 4, 2);
    layout->setSpacing(2);
    layout->addWidget(m_history);
    layout->addLayout(inputRow);

    connect(m_input, &QLineEdit::returnPressed, this, &CommandLine::onReturnPressed);
}

void CommandLine::print(const QString& text)
{
    m_history->appendPlainText(text);
    m_history->verticalScrollBar()->setValue(m_history->verticalScrollBar()->maximum());
}

void CommandLine::focusInput()
{
    m_input->setFocus();
}

void CommandLine::onReturnPressed()
{
    QString text = m_input->text().trimmed();
    m_input->clear();

    // Enter vazio repete o último comando, como nos programas CAD.
    if (text.isEmpty())
        text = m_lastCommand;
    if (text.isEmpty())
        return;

    m_lastCommand = text;
    print(tr("Comando: %1").arg(text));
    emit commandEntered(text);
}
