#pragma once

#include "Geometry.h"

#include <QFrame>

#include <functional>

class DrawingView;
class QDoubleSpinBox;
class QComboBox;
class QPlainTextEdit;
class QToolButton;

// Caixa de texto em cima do desenho (como o editor de MTEXT do AutoCAD):
// digita-se direto nela, vendo o texto na posição e no tamanho reais.
// Enter = nova linha; Ctrl+Enter, OK ou clicar fora = terminar; Esc = cancelar.
class TextEditor : public QFrame
{
    Q_OBJECT

public:
    struct Result
    {
        QString text;
        QString family;
        bool bold = false;
        bool italic = false;
        double height = 2.5;
    };

    explicit TextEditor(DrawingView* view);

    void open(const WorldPoint& position, double angle, const Result& initial);
    bool isOpen() const { return isVisible(); }
    void commit();
    void cancel();
    // Reposiciona (depois de zoom/pan).
    void reposition();

signals:
    void finished(const TextEditor::Result& result); // texto vazio = nada a fazer
    void canceled();

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void applyFont();

    DrawingView* m_view;
    QComboBox* m_fontCombo = nullptr;
    QDoubleSpinBox* m_height = nullptr;
    QToolButton* m_bold = nullptr;
    QToolButton* m_italic = nullptr;
    QPlainTextEdit* m_edit = nullptr;
    WorldPoint m_position;
    double m_angle = 0.0;
};
