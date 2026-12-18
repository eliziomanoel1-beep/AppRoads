#pragma once

#include "Entity.h"

#include <QWidget>

#include <functional>

class Document;
class QLabel;
class QTreeWidget;
class QTreeWidgetItem;

// Painel de propriedades (PR / Ctrl+1), como a paleta Properties do AutoCAD.
// Sem seleção: mostra e muda as propriedades dos próximos objetos (layer,
// cor, tipo de linha...). Com seleção: mostra e muda as propriedades e a
// geometria dos objetos selecionados (cada mudança vira um passo de desfazer).
class PropertiesPanel : public QWidget
{
    Q_OBJECT

public:
    explicit PropertiesPanel(Document* doc, QWidget* parent = nullptr);

    void scheduleRefresh();

protected:
    void showEvent(QShowEvent* event) override;

private:
    void refresh();
    QTreeWidgetItem* addCategory(const QString& title);
    void addReadOnly(QTreeWidgetItem* category, const QString& label, const QString& value);
    void addEdit(QTreeWidgetItem* category, const QString& label, const QString& value,
                 const std::function<bool(const QString&)>& onEdited);
    void addNumber(QTreeWidgetItem* category, const QString& label, double value, int decimals,
                   const std::function<bool(double)>& onEdited);
    void addCombo(QTreeWidgetItem* category, const QString& label, const QStringList& items, int current,
                  const std::function<void(int)>& onPicked, const std::vector<QIcon>& icons = {});

    void addGeneral(const std::vector<EntityPtr>& selected);
    void addGeometry(const Entity& e);
    void modifySelection(const QString& description, const std::function<void(Entity&)>& fn);
    void setProps(const QString& description, const std::function<void(EntityProps&)>& fn);

    Document* m_doc;
    QLabel* m_header = nullptr;
    QTreeWidget* m_tree = nullptr;
    bool m_pending = false;
    int m_vertex = 0; // vértice mostrado da polilinha
};
