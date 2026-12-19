#pragma once

#include "Properties.h"

#include <QDialog>

#include <vector>

class Document;
class QTableWidget;
class QLabel;

// Gerenciador de layers (LA), como o "Layer Properties Manager" do AutoCAD:
// criar, renomear, apagar, layer atual, ligar/desligar, congelar, travar,
// plotar, cor, tipo de linha, espessura e descrição. As mudanças entram no
// desenho ao clicar OK/Aplicar (um passo de desfazer).
class LayerDialog : public QDialog
{
    Q_OBJECT

public:
    explicit LayerDialog(Document* doc, QWidget* parent = nullptr);

private:
    struct Row
    {
        Layer layer;
        QString originalName; // vazio = layer novo
    };

    enum Column { Status, Name, On, Freeze, Lock, Plot, ColorCol, Linetype, Lineweight, Description, ColumnCount };

    void load();
    void rebuild();
    void onItemChanged(int row, int column);
    void onCellClicked(int row, int column);
    void newLayer();
    void deleteLayer();
    void setCurrent();
    void mergeLayer();
    void exportSheet();
    void importSheet();
    bool apply();
    int selectedRow() const;

    Document* m_doc;
    std::vector<Row> m_rows;
    QString m_current;
    QTableWidget* m_table = nullptr;
    QLabel* m_info = nullptr;
    bool m_updating = false;
};
