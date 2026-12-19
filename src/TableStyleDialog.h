#pragma once

#include "Table.h"

#include <QDialog>

class Document;
class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QRadioButton;
class QSpinBox;

QPixmap tableStylePreview(const TableStyle& style, const Document* doc, const QSize& size);

// Novo / Modificar estilo de tabela: direção, margens e, para cada estilo de
// célula (Dados, Cabeçalho, Título), as abas Geral, Texto e Bordas, com a imagem.
class TableStyleEditDialog : public QDialog
{
    Q_OBJECT

public:
    TableStyleEditDialog(const TableStyle& style, const Document* doc, QWidget* parent = nullptr);
    TableStyle style() const;

private:
    void loadCell();  // mostra o estilo de célula escolhido
    void storeCell(); // guarda os campos no estilo de célula escolhido
    void updatePreview();
    TableCellStyle& cellStyle(int index);

    const Document* m_doc;
    TableStyle m_style;
    int m_cellIndex = 0;
    bool m_loading = false;
    QComboBox* m_direction = nullptr;
    QComboBox* m_cell = nullptr;
    QDoubleSpinBox* m_hMargin = nullptr;
    QDoubleSpinBox* m_vMargin = nullptr;
    QCheckBox* m_fill = nullptr;
    QComboBox* m_fillColor = nullptr;
    QComboBox* m_alignment = nullptr;
    QComboBox* m_textStyle = nullptr;
    QDoubleSpinBox* m_textHeight = nullptr;
    QComboBox* m_textColor = nullptr;
    QCheckBox* m_borders = nullptr;
    QComboBox* m_borderLineweight = nullptr;
    QComboBox* m_borderColor = nullptr;
    QLabel* m_preview = nullptr;
};

// TABLESTYLE: abre o gerenciador; Fechar grava num passo de desfazer.
void runTableStyleManager(Document* doc, QWidget* parent);

// Caixa Inserir tabela (TABLE): estilo, colunas e largura, linhas de dados e altura em linhas.
class InsertTableDialog : public QDialog
{
    Q_OBJECT

public:
    InsertTableDialog(Document* doc, int cols, int rows, double colWidth, int rowLines, QWidget* parent = nullptr);
    QString styleName() const;
    int columns() const;
    int dataRows() const;
    double columnWidth() const;
    int rowLines() const;

private:
    void updatePreview();
    Document* m_doc;
    QComboBox* m_style = nullptr;
    QSpinBox* m_cols = nullptr;
    QDoubleSpinBox* m_colWidth = nullptr;
    QSpinBox* m_rows = nullptr;
    QSpinBox* m_rowLines = nullptr;
    QLabel* m_preview = nullptr;
};
