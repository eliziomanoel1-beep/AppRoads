#pragma once

#include "Properties.h"

#include <QDialog>
#include <QIcon>

class QLabel;

// Janela "Select Color": as 255 cores do padrão do AutoCAD (ACI), ByLayer,
// ByBlock e cor verdadeira (RGB).
class ColorDialog : public QDialog
{
    Q_OBJECT

public:
    explicit ColorDialog(const Color& initial, bool allowByLayerBlock, QWidget* parent = nullptr);

    Color color() const { return m_color; }

    // Abre a janela; devolve falso se cancelada.
    static bool choose(Color& color, bool allowByLayerBlock, QWidget* parent);

private:
    void setColor(const Color& c);

    Color m_color;
    QLabel* m_preview = nullptr;
    QLabel* m_name = nullptr;
};

// Ícone quadrado com a cor (para listas).

QIcon colorSwatch(const QColor& color, int size = 14);
