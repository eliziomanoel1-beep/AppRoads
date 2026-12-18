#pragma once

#include "Entity.h"

#include <QObject>
#include <QUndoStack>

#include <functional>
#include <map>
#include <optional>
#include <set>
#include <utility>
#include <vector>

// Tabelas do desenho: layers, layer atual e definições de blocos.
struct DocTables
{
    std::vector<Layer> layers;
    QString currentLayer = QStringLiteral("0");
    std::map<QString, BlockDefPtr> blocks; // chave: nome em maiúsculas
};

// Uma alteração de objeto: before nulo = não existia; after nulo = foi apagado.
struct EntityChange
{
    quint64 id;
    EntityPtr before;
    EntityPtr after;
};

// O desenho: todos os objetos, layers, blocos, a seleção atual e o histórico
// de desfazer.
class Document : public QObject
{
    Q_OBJECT

public:
    explicit Document(QObject* parent = nullptr);

    // Ordenado por id = ordem em que foram criados (ordem de desenho).
    const std::map<quint64, EntityPtr>& entities() const { return m_entities; }
    EntityPtr entity(quint64 id) const;
    Box bounds(double pixelsPerMeter) const;

    QUndoStack* undoStack() { return &m_undoStack; }

    // Cada operação abaixo vira um passo de desfazer.
    std::vector<quint64> addEntities(const std::vector<EntityPtr>& list, const QString& description);
    // Igual, mas aplica as propriedades atuais (layer, cor...) aos objetos novos.
    std::vector<quint64> addNewEntities(const std::vector<EntityPtr>& list, const QString& description);
    void replaceEntities(const std::vector<std::pair<quint64, EntityPtr>>& list,
                         const QString& description);
    void removeEntities(const std::vector<quint64>& ids, const QString& description);
    // Num passo só de desfazer: troca (ou apaga, se nulo) objetos e acrescenta outros.
    // Os novos objetos mantêm as propriedades que já têm.
    std::vector<quint64> modifyEntities(const std::vector<std::pair<quint64, EntityPtr>>& replace,
                                        const std::vector<EntityPtr>& add, const QString& description);

    // ---- seleção
    const std::set<quint64>& selection() const { return m_selection; }
    bool isSelected(quint64 id) const { return m_selection.count(id) > 0; }
    void select(const std::vector<quint64>& ids, bool remove = false);
    void clearSelection();

    // ---- layers
    const DocTables& tables() const { return m_tables; }
    const std::vector<Layer>& layers() const { return m_tables.layers; }
    const Layer* layer(const QString& name) const;
    QString currentLayer() const { return m_tables.currentLayer; }
    void setCurrentLayer(const QString& name);
    // Troca a tabela inteira de layers. renames: nome antigo -> novo (os
    // objetos nesses layers, inclusive dentro de blocos, acompanham).
    bool setLayers(const std::vector<Layer>& layers, const QString& current,
                   const std::map<QString, QString>& renames, const QString& description);
    bool isLayerUsed(const QString& name) const;
    // Objeto visível (layer ligado e não congelado)?
    bool isVisible(const Entity& e) const;
    // Pode ser selecionado (visível e layer destravado)?
    bool isSelectable(const Entity& e) const;

    // ---- propriedades para objetos novos (cor, tipo de linha...; o layer é o atual)
    const EntityProps& currentProps() const { return m_currentProps; }
    void setCurrentProps(const EntityProps& props);
    double linetypeScale() const { return m_ltscale; } // LTSCALE global
    void setLinetypeScale(double scale);

    // ---- blocos
    const std::map<QString, BlockDefPtr>& blocks() const { return m_tables.blocks; }
    BlockDefPtr block(const QString& name) const;
    // Cria ou redefine um bloco. Os objetos de origem saem do desenho e, se
    // convertToReference, viram uma inserção do bloco no ponto base (como
    // "Converter em bloco" do AutoCAD); retorna o id dessa inserção.
    // Redefinir atualiza todas as inserções, inclusive dentro de outros blocos.
    std::optional<quint64> defineBlock(const BlockDefinition& def, const std::vector<quint64>& sourceIds,
                                       bool convertToReference, const QString& description);
    bool isBlockUsed(const QString& name) const;
    // Remove blocos e layers sem uso. Retorna quantos foram removidos.
    std::pair<int, int> purge();

    // Troca o desenho inteiro (abrir arquivo, novo desenho). Limpa o histórico.
    void load(DocTables tables, const std::vector<EntityPtr>& entities, double ltscale);
    void clear();

    // Aplica alterações de objetos e (opcional) novas tabelas como um passo de desfazer.
    void commit(std::vector<EntityChange> changes, std::optional<DocTables> newTables,
                const QString& description);

    // Uso interno do desfazer/refazer.
    void apply(quint64 id, const EntityPtr& entity);
    void applyTables(const DocTables& tables);
    void notifyChanged(bool tablesChanged);

signals:
    void changed();
    void selectionChanged();
    void tablesChanged();     // layers, layer atual ou blocos
    void currentPropsChanged();

private:
    // Reescreve todos os objetos (do desenho e de dentro dos blocos) com
    // rewrite (que devolve nulo se não mudou) e religa as inserções às
    // definições atuais de tables.
    void rewriteAll(DocTables& tables, const std::function<std::shared_ptr<Entity>(const Entity&)>& rewrite,
                    std::vector<EntityChange>& changes) const;

    std::map<quint64, EntityPtr> m_entities;
    std::set<quint64> m_selection;
    quint64 m_nextId = 1;
    DocTables m_tables;
    EntityProps m_currentProps;
    double m_ltscale = 1.0;
    QUndoStack m_undoStack;
};
