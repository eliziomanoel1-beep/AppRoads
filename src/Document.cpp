#include "Document.h"

#include <QUndoCommand>

namespace {

struct Change
{
    quint64 id;
    EntityPtr before; // nulo = não existia
    EntityPtr after;  // nulo = foi apagado
};

class ChangeCommand : public QUndoCommand
{
public:
    ChangeCommand(Document* doc, std::vector<Change> changes, const QString& text)
        : QUndoCommand(text), m_doc(doc), m_changes(std::move(changes)) {}

    void redo() override
    {
        for (const Change& c : m_changes)
            m_doc->apply(c.id, c.after);
        m_doc->notifyChanged();
    }

    void undo() override
    {
        for (auto it = m_changes.rbegin(); it != m_changes.rend(); ++it)
            m_doc->apply(it->id, it->before);
        m_doc->notifyChanged();
    }

private:
    Document* m_doc;
    std::vector<Change> m_changes;
};

} // namespace

Document::Document(QObject* parent)
    : QObject(parent)
{
}

EntityPtr Document::entity(quint64 id) const
{
    const auto it = m_entities.find(id);
    return it == m_entities.end() ? nullptr : it->second;
}

Box Document::bounds(double pixelsPerMeter) const
{
    Box box;
    for (const auto& [id, e] : m_entities)
        box.add(e->bounds(pixelsPerMeter));
    return box;
}

std::vector<quint64> Document::addEntities(const std::vector<EntityPtr>& list,
                                           const QString& description)
{
    std::vector<quint64> ids;
    std::vector<Change> changes;
    for (const EntityPtr& e : list) {
        if (!e)
            continue;
        const quint64 id = m_nextId++;
        ids.push_back(id);
        changes.push_back({id, nullptr, e});
    }
    if (!changes.empty())
        m_undoStack.push(new ChangeCommand(this, std::move(changes), description));
    return ids;
}

void Document::replaceEntities(const std::vector<std::pair<quint64, EntityPtr>>& list,
                               const QString& description)
{
    std::vector<Change> changes;
    for (const auto& [id, e] : list) {
        const EntityPtr before = entity(id);
        if (before && e)
            changes.push_back({id, before, e});
    }
    if (!changes.empty())
        m_undoStack.push(new ChangeCommand(this, std::move(changes), description));
}

void Document::removeEntities(const std::vector<quint64>& ids, const QString& description)
{
    std::vector<Change> changes;
    for (quint64 id : ids) {
        const EntityPtr before = entity(id);
        if (before)
            changes.push_back({id, before, nullptr});
    }
    if (!changes.empty())
        m_undoStack.push(new ChangeCommand(this, std::move(changes), description));
}

void Document::select(const std::vector<quint64>& ids, bool remove)
{
    bool modified = false;
    for (quint64 id : ids) {
        if (remove)
            modified |= m_selection.erase(id) > 0;
        else if (m_entities.count(id))
            modified |= m_selection.insert(id).second;
    }
    if (modified)
        emit selectionChanged();
}

void Document::clearSelection()
{
    if (m_selection.empty())
        return;
    m_selection.clear();
    emit selectionChanged();
}

void Document::apply(quint64 id, const EntityPtr& entity)
{
    if (entity)
        m_entities[id] = entity;
    else
        m_entities.erase(id);
}

void Document::notifyChanged()
{
    // Tira da seleção o que não existe mais.
    bool pruned = false;
    for (auto it = m_selection.begin(); it != m_selection.end();) {
        if (!m_entities.count(*it)) {
            it = m_selection.erase(it);
            pruned = true;
        } else {
            ++it;
        }
    }
    emit changed();
    if (pruned)
        emit selectionChanged();
}
