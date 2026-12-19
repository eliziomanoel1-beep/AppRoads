#pragma once

#include "Properties.h"

#include <QDialog>
#include <QIcon>

class QColorDialog;
class QLabel;
class QLineEdit;
class QTabWidget;

// Janela "Select Color", como no AutoCAD: abas Index Color (as 255 cores ACI,
// ByLayer e ByBlock), True Color (RGB/HSL) e Color Books (cores com nome).
// No campo "Color:" dá para digitar o número da cor (1-255), o nome, ByLayer,
// ByBlock ou R,G,B.
class ColorDialog : public QDialog
{
    Q_OBJECT

public:
    explicit ColorDialog(const Color& initial, bool allowByLayerBlock, QWidget* parent = nullptr);

    Color color() const { return m_color; }

    // Abre a janela; devolve falso se cancelada.
    static bool choose(Color& color, bool allowByLayerBlock, QWidget* parent);

    void accept() override;

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void setColor(const Color& c, bool updateEdit = true);
    QString swatchStyle(const Color& c) const;

    Color m_color;
    Color m_initial;
    bool m_allowByLayerBlock = true;
    bool m_updating = false;
    QTabWidget* m_tabs = nullptr;
    QColorDialog* m_trueColor = nullptr;
    QLineEdit* m_edit = nullptr;
    QLabel* m_old = nullptr;
    QLabel* m_new = nullptr;
    QLabel* m_name = nullptr;
    QLabel* m_hoverIndex = nullptr;
    QLabel* m_hoverRgb = nullptr;
};

// Ícone quadrado com a cor (para listas).

QIcon colorSwatch(const QColor& color, int size = 14);
