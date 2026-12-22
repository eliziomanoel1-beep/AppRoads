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
    void refreshNow() { refresh(); }
    // Vista atual (para a categoria View sem seleção): centro, altura e largura em unidades do desenho.
    struct ViewInfo
    {
        WorldPoint center;
        double width = 0.0, height = 0.0;
    };
    void setViewInfo(std::function<ViewInfo()> info) { m_viewInfo = std::move(info); }
    // Abrir a configuração de página (PAGESETUP) a partir do painel.
    void setPageSetupAction(std::function<void()> action) { m_pageSetup = std::move(action); }

signals:
    // Vértice mostrado em Geometria (polilinha): marcado no desenho, como o X do AutoCAD.
    void vertexMarker(bool show, const WorldPoint& at);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    // Campos X/Y de um ponto (início, fim, centro, posição...): clicar neles marca o ponto com um X.
    void attachPointMarkers(QTreeWidgetItem* category);
    void showEvent(QShowEvent* event) override;

private:
    void refresh();
    QTreeWidgetItem* addCategory(const QString& title);
    void addReadOnly(QTreeWidgetItem* category, const QString& label, const QString& value);
    void addEdit(QTreeWidgetItem* category, const QString& label, const QString& value,
                 const std::function<bool(const QString&)>& onEdited);
    void addNumber(QTreeWidgetItem* category, const QString& label, double value, int decimals,
                   const std::function<bool(double)>& onEdited);
    // Número com setas para subir/descer (o "Vertex" do AutoCAD); dá a volta no fim.
    void addSpin(QTreeWidgetItem* category, const QString& label, int value, int min, int max,
                 const std::function<void(int)>& onChanged);
    void addCombo(QTreeWidgetItem* category, const QString& label, const QStringList& items, int current,
                  const std::function<void(int)>& onPicked, const std::vector<QIcon>& icons = {});

    // Lista de cores (PorLayer, PorBloco, as 7 com nome e "Escolher cor...").
    void addColorCombo(QTreeWidgetItem* category, const QString& label, const Color& current, const std::function<void(const Color&)>& onPicked);
    void addWeightCombo(QTreeWidgetItem* category, const QString& label, int current, const std::function<void(int)>& onPicked);
    void addDimension(const class DimensionEntity& dm, int decimals);
    void addGeneral(const std::vector<EntityPtr>& selected);
    void addGeometry(const Entity& e);
    void addObjectData(const Entity& e);
    void modifySelection(const QString& description, const std::function<void(Entity&)>& fn);
    void setProps(const QString& description, const std::function<void(EntityProps&)>& fn);

    Document* m_doc;
    QLabel* m_header = nullptr;
    QTreeWidget* m_tree = nullptr;
    bool m_pending = false;
    int m_vertex = 0; // vértice mostrado da polilinha
    bool m_markerShown = false;
    WorldPoint m_vertexPoint;
    bool m_vertexActive = false; // o X do vértice só aparece depois de mexer no campo Vértice
    std::function<ViewInfo()> m_viewInfo;
    std::function<void()> m_pageSetup;
    void addNoSelection(); // Layout, Plot style e View, como no AutoCAD sem nada selecionado
};
