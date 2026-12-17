#pragma once

#include <QWidget>

class QLineEdit;
class QPlainTextEdit;

// Linha de comando no estilo CAD: histórico em cima, campo de digitação embaixo.
class CommandLine : public QWidget
{
    Q_OBJECT

public:
    explicit CommandLine(QWidget* parent = nullptr);

    void print(const QString& text);
    void focusInput();

signals:
    void commandEntered(const QString& command);

private:
    void onReturnPressed();

    QPlainTextEdit* m_history = nullptr;
    QLineEdit* m_input = nullptr;
    QString m_lastCommand;
};
