#pragma once

#include "Dimension.h"

#include <QDialog>

#include <vector>

class Document;
class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QSpinBox;
class QPainter;
class QTransform;

// Desenha partes (linhas, SOLIDs e textos) de cotas/chamadas numa imagem de exemplo.
void paintAnnotationParts(QPainter& p, const QTransform& world, double pixelsPerUnit, const std::vector<EntityPtr>& parts);

// Imagem de exemplo de um estilo de cota (linear, alinhada, raio e angular).
QPixmap dimStylePreview(const DimStyle& style, const QString& fontFamily, const QSize& size);

// Novo / Modificar estilo de cota: abas Linhas, Símbolos e setas, Texto, Ajuste,
// Unidades primárias, com a imagem de exemplo.
class DimStyleEditDialog : public QDialog
{
    Q_OBJECT

public:
    DimStyleEditDialog(const DimStyle& style, const QStringList& textStyles, const Document* doc, QWidget* parent = nullptr);
    DimStyle style() const;

private:
    void updatePreview();
    const Document* m_doc;
    DimStyle m_style;
    QComboBox* m_dimColor = nullptr;
    QComboBox* m_extColor = nullptr;
    QDoubleSpinBox* m_extBeyond = nullptr;
    QDoubleSpinBox* m_extOffset = nullptr;
    QDoubleSpinBox* m_baseline = nullptr;
    QCheckBox* m_supExt1 = nullptr;
    QCheckBox* m_supExt2 = nullptr;
    QComboBox* m_arrow = nullptr;
    QDoubleSpinBox* m_arrowSize = nullptr;
    QDoubleSpinBox* m_center = nullptr;
    QComboBox* m_textStyle = nullptr;
    QComboBox* m_textColor = nullptr;
    QDoubleSpinBox* m_textHeight = nullptr;
    QComboBox* m_vertical = nullptr;
    QDoubleSpinBox* m_gap = nullptr;
    QComboBox* m_alignment = nullptr;
    QDoubleSpinBox* m_scale = nullptr;
    QSpinBox* m_decimals = nullptr;
    QComboBox* m_separator = nullptr;
    QDoubleSpinBox* m_round = nullptr;
    QLineEdit* m_prefix = nullptr;
    QLineEdit* m_suffix = nullptr;
    QDoubleSpinBox* m_factor = nullptr;
    QCheckBox* m_leading = nullptr;
    QCheckBox* m_trailing = nullptr;
    QComboBox* m_angFormat = nullptr;
    QSpinBox* m_angDecimals = nullptr;
    QLabel* m_preview = nullptr;
};

// Gerenciador de estilos de cota (DIMSTYLE / D): lista, atual, novo, modificar, apagar.
// Fechar grava tudo num passo de desfazer e atualiza as cotas.
class DimStyleDialog : public QDialog
{
    Q_OBJECT

public:
    explicit DimStyleDialog(Document* doc, QWidget* parent = nullptr);

private:
    void rebuildList();
    void showSelected();
    int row() const;
    void newStyle();
    void modifyStyle();
    void deleteStyle();
    bool apply();

    Document* m_doc;
    std::vector<DimStyle> m_styles;
    std::vector<QString> m_original; // nome no desenho (vazio = novo)
    QString m_current;
    QListWidget* m_list = nullptr;
    QLabel* m_preview = nullptr;
    QLabel* m_currentLabel = nullptr;
    QLabel* m_description = nullptr;
};
