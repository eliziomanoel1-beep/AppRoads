#pragma once

#include "Entity.h"

#include <QObject>
#include <QUndoStack>

#include <map>
#include <set>
#include <utility>
#include <vector>

// O desenho: todos os objetos, a seleção atual e o histórico de desfazer.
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
    void replaceEntities(const std::vector<std::pair<quint64, EntityPtr>>& list,
                         const QString& description);
    void removeEntities(const std::vector<quint64>& ids, const QString& description);

    const std::set<quint64>& selection() const { return m_selection; }
    bool isSelected(quint64 id) const { return m_selection.count(id) > 0; }
    void select(const std::vector<quint64>& ids, bool remove = false);
    void clearSelection();

    // Uso interno do desfazer/refazer.
    void apply(quint64 id, const EntityPtr& entity);
    void notifyChanged();

signals:
    void changed();
    void selectionChanged();

private:
    std::map<quint64, EntityPtr> m_entities;
    std::set<quint64> m_selection;
    quint64 m_nextId = 1;
    QUndoStack m_undoStack;
};
