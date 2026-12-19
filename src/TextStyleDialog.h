#pragma once

#include "Properties.h"

#include <QDialog>

#include <map>
#include <vector>

class Document;
class QComboBox;
class QDoubleSpinBox;
class QFontComboBox;
class QLabel;
class QListWidget;

// Estilos de texto (STYLE / ST): fonte, estilo da fonte, altura, largura e
// inclinação; estilo atual; novo, renomear, apagar. "Aplicar" muda também os
// textos que usam o estilo (um passo de desfazer).
class TextStyleDialog : public QDialog
{
    Q_OBJECT

public:
    explicit TextStyleDialog(Document* doc, QWidget* parent = nullptr);

private:
    void load();
    void rebuildList();
    void showStyle();
    void editChanged();
    int row() const;
    bool apply();
    void newStyle();
    void renameStyle();
    void deleteStyle();
    void updatePreview();

    Document* m_doc;
    std::vector<TextStyle> m_styles;
    std::vector<QString> m_original; // nome no desenho (vazio = novo)
    QString m_current;
    QListWidget* m_list = nullptr;
    QFontComboBox* m_font = nullptr;
    QComboBox* m_fontStyle = nullptr;
    QDoubleSpinBox* m_height = nullptr;
    QDoubleSpinBox* m_width = nullptr;
    QDoubleSpinBox* m_oblique = nullptr;
    QLabel* m_preview = nullptr;
    QLabel* m_currentLabel = nullptr;
    bool m_updating = false;
};
