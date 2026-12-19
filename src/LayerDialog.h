#pragma once

#include "Properties.h"

#include <QDialog>

#include <vector>

class Document;
class QTableWidget;
class QLabel;
class QTreeWidget;
class QTreeWidgetItem;
class QLineEdit;
class QCheckBox;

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

    enum Column { Status, Name, On, Freeze, Lock, Plot, ColorCol, Linetype, Lineweight, Transparency, Description, ColumnCount };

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
    // Filtros (painel da esquerda): Todos, Usados, por referência externa e os do usuário.
    void rebuildFilters();
    void applyFilter();
    void editFilter(int index); // -1 = novo
    void deleteFilter();
    static bool editFilterDialog(LayerFilter& filter, const std::vector<Layer>& layers, QWidget* parent);

    Document* m_doc;
    std::vector<Row> m_rows;
    QString m_current;
    QTableWidget* m_table = nullptr;
    QLabel* m_info = nullptr;
    QTreeWidget* m_filterTree = nullptr;
    QLineEdit* m_search = nullptr;
    QCheckBox* m_invert = nullptr;
    std::vector<LayerFilter> m_filters;
    QString m_activeFilter = QStringLiteral("*ALL");
    bool m_updating = false;
};
