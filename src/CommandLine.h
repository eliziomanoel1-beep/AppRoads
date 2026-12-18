#pragma once

#include <QWidget>

#include <functional>

class QLabel;
class QLineEdit;
class QPlainTextEdit;

// Linha de comando no estilo CAD: histórico em cima, campo de digitação embaixo.
// O teclado fica sempre aqui; teclas especiais (Esc, Delete, Ctrl+Z, Ctrl+Y)
// são repassadas como sinais.
class CommandLine : public QWidget
{
    Q_OBJECT

public:
    explicit CommandLine(QWidget* parent = nullptr);

    void print(const QString& text);
    void setPrompt(const QString& text);
    void focusInput();
    // Espaço funciona como Enter (como no AutoCAD), exceto quando isto
    // devolve falso (ao digitar um texto com espaços).
    void setSpaceAsEnter(std::function<bool()> predicate) { m_spaceAsEnter = std::move(predicate); }

signals:
    void commandEntered(const QString& text); // pode ser vazio (Enter sozinho)
    void escapePressed();
    void deletePressed();
    void undoPressed();
    void redoPressed();

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    QPlainTextEdit* m_history = nullptr;
    QLabel* m_prompt = nullptr;
    QLineEdit* m_input = nullptr;
    std::function<bool()> m_spaceAsEnter;
};
