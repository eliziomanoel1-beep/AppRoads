#pragma once

#include <QWidget>

#include <functional>

class QLabel;
class QLineEdit;
class QListWidget;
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
    void insertText(const QString& text);
    // Espaço funciona como Enter (como no AutoCAD), exceto quando isto
    // devolve falso (ao digitar um texto com espaços).
    void setSpaceAsEnter(std::function<bool()> predicate) { m_spaceAsEnter = std::move(predicate); }
    // Sugestões de comandos enquanto digita (só quando nenhum comando está rodando).
    void setSuggestWhen(std::function<bool()> predicate) { m_suggestWhen = std::move(predicate); }
    // Pedido do comando com as opções [A/B/C] clicáveis; vazio = "Comando:".
    void setActivePrompt(const QString& text);
    // Testes por script: digita o texto como se fosse no teclado (mostra as sugestões).
    void simulateTyping(const QString& text);
    // Flutua sobre o desenho: arrastar pela alça da esquerda move; as bordas mudam o tamanho.
    // A posição fica guardada (relativa à área de desenho).
    void makeFloating();
    void resetPlacement();

signals:
    void commandEntered(const QString& text); // pode ser vazio (Enter sozinho)
    void escapePressed();
    void shortcutCommand(const QString& command); // Ctrl+C, Ctrl+X, Ctrl+V, Ctrl+Shift+C...
    void deletePressed();
    void undoPressed();
    void redoPressed();
    void optionsRequested(); // menu da chave (Customize) e clique direito: Options...
    void clicked(); // clique na linha de comando (o desenho larga a janela de seleção pela metade)

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;

private:
    int edgesAt(const QPoint& p) const;
    void applyPlacement();
    void savePlacement();
    QWidget* m_grip = nullptr;
    QRectF m_rel;            // x, y, largura, altura em frações da área de desenho (vazio = padrão)
    int m_dragEdges = 0;     // 1 esquerda, 2 direita, 4 cima, 8 baixo, 16 mover
    QPoint m_pressGlobal;
    QRect m_pressGeometry;
    QPlainTextEdit* m_history = nullptr;
    QLabel* m_prompt = nullptr;
    QLineEdit* m_input = nullptr;
    std::function<bool()> m_spaceAsEnter;
    std::function<bool()> m_suggestWhen;
    QListWidget* m_suggest = nullptr;
    bool m_suggestNavigated = false;
    bool m_suggestFirstOnEnter = false; // nada bate exato: Enter usa a 1ª sugestão (começa igual)
    void updateSuggestions();
    void showCustomizeMenu(const QPoint& globalPos, class QMenu* base = nullptr);
    void setTransparency(int percent);
    bool m_autoComplete = true;
    bool m_midString = true; // acha também o texto no meio do nome
    int m_maxSuggest = 10;
    void inputSearchOptions();
    void hideSuggestions();
    void acceptSuggestion(int row);
    bool handleEnter(); // Enter/Espaço com uma sugestão escolhida pelas setas
};
