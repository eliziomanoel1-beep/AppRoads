#include "Document.h"

#include <algorithm>

#include <QUndoCommand>

namespace {

class ChangeCommand : public QUndoCommand
{
public:
    ChangeCommand(Document* doc, std::vector<EntityChange> changes, std::optional<DocTables> before,
                  std::optional<DocTables> after, const QString& text)
        : QUndoCommand(text)
        , m_doc(doc)
        , m_changes(std::move(changes))
        , m_before(std::move(before))
        , m_after(std::move(after))
    {
    }

    void redo() override
    {
        if (m_after)
            m_doc->applyTables(*m_after);
        for (const EntityChange& c : m_changes)
            m_doc->apply(c.id, c.after);
        m_doc->notifyChanged(m_after.has_value());
    }

    void undo() override
    {
        if (m_before)
            m_doc->applyTables(*m_before);
        for (auto it = m_changes.rbegin(); it != m_changes.rend(); ++it)
            m_doc->apply(it->id, it->before);
        m_doc->notifyChanged(m_before.has_value());
    }

private:
    Document* m_doc;
    std::vector<EntityChange> m_changes;
    std::optional<DocTables> m_before;
    std::optional<DocTables> m_after;
};

bool sameName(const QString& a, const QString& b)
{
    return a.compare(b, Qt::CaseInsensitive) == 0;
}

} // namespace

Document::Document(QObject* parent)
    : QObject(parent)
{
    Layer zero;
    zero.name = QStringLiteral("0");
    m_tables.layers.push_back(zero);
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
        if (isVisible(*e))
            box.add(e->bounds(pixelsPerMeter));
    return box;
}

// ---------------------------------------------------------------- alterações

void Document::commit(std::vector<EntityChange> changes, std::optional<DocTables> newTables,
                      const QString& description)
{
    if (changes.empty() && !newTables)
        return;
    std::optional<DocTables> before;
    if (newTables)
        before = m_tables;
    m_undoStack.push(new ChangeCommand(this, std::move(changes), std::move(before), std::move(newTables),
                                       description));
}

std::vector<quint64> Document::addEntities(const std::vector<EntityPtr>& list, const QString& description)
{
    std::vector<quint64> ids;
    std::vector<EntityChange> changes;
    for (const EntityPtr& e : list) {
        if (!e)
            continue;
        const quint64 id = m_nextId++;
        ids.push_back(id);
        changes.push_back({id, nullptr, e});
    }
    commit(std::move(changes), std::nullopt, description);
    return ids;
}

std::vector<quint64> Document::addNewEntities(const std::vector<EntityPtr>& list, const QString& description)
{
    std::vector<EntityPtr> stamped;
    for (const EntityPtr& e : list) {
        if (!e)
            continue;
        std::shared_ptr<Entity> copy = e->clone();
        copy->props = m_currentProps;
        copy->props.layer = m_tables.currentLayer;
        stamped.push_back(copy);
    }
    return addEntities(stamped, description);
}

void Document::replaceEntities(const std::vector<std::pair<quint64, EntityPtr>>& list,
                               const QString& description)
{
    std::vector<EntityChange> changes;
    for (const auto& [id, e] : list) {
        const EntityPtr before = entity(id);
        if (before && e)
            changes.push_back({id, before, e});
    }
    commit(std::move(changes), std::nullopt, description);
}

std::vector<quint64> Document::modifyEntities(const std::vector<std::pair<quint64, EntityPtr>>& replace,
                                              const std::vector<EntityPtr>& add, const QString& description)
{
    std::vector<EntityChange> changes;
    for (const auto& [id, e] : replace) {
        const EntityPtr before = entity(id);
        if (before)
            changes.push_back({id, before, e});
    }
    std::vector<quint64> ids;
    for (const EntityPtr& e : add) {
        if (!e)
            continue;
        const quint64 id = m_nextId++;
        ids.push_back(id);
        changes.push_back({id, nullptr, e});
    }
    commit(std::move(changes), std::nullopt, description);
    return ids;
}

void Document::removeEntities(const std::vector<quint64>& ids, const QString& description)
{
    std::vector<EntityChange> changes;
    for (quint64 id : ids) {
        const EntityPtr before = entity(id);
        if (before)
            changes.push_back({id, before, nullptr});
    }
    commit(std::move(changes), std::nullopt, description);
}

// ---------------------------------------------------------------- seleção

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

// ---------------------------------------------------------------- layers

const Layer* Document::layer(const QString& name) const
{
    for (const Layer& l : m_tables.layers)
        if (sameName(l.name, name))
            return &l;
    return nullptr;
}

void Document::setCurrentLayer(const QString& name)
{
    const Layer* l = layer(name);
    if (!l || l->name == m_tables.currentLayer)
        return;
    m_tables.currentLayer = l->name;
    emit tablesChanged();
}

bool Document::setLayers(const std::vector<Layer>& layers, const QString& current,
                         const std::map<QString, QString>& renames, const QString& description)
{
    // O layer "0" sempre existe e nomes não se repetem.
    bool hasZero = false;
    for (size_t i = 0; i < layers.size(); ++i) {
        if (!isValidName(layers[i].name))
            return false;
        hasZero |= layers[i].name == QLatin1String("0");
        for (size_t j = i + 1; j < layers.size(); ++j)
            if (sameName(layers[i].name, layers[j].name))
                return false;
    }
    if (!hasZero)
        return false;

    DocTables tables = m_tables;
    tables.layers = layers;
    tables.currentLayer = QStringLiteral("0");
    for (const Layer& l : layers)
        if (sameName(l.name, current))
            tables.currentLayer = l.name;

    std::vector<EntityChange> changes;
    if (!renames.empty()) {
        rewriteAll(tables,
                   [&renames](const Entity& e) -> std::shared_ptr<Entity> {
                       for (const auto& [from, to] : renames) {
                           if (sameName(e.props.layer, from)) {
                               std::shared_ptr<Entity> copy = e.clone();
                               copy->props.layer = to;
                               return copy;
                           }
                       }
                       return nullptr;
                   },
                   changes);
    }
    commit(std::move(changes), tables, description);
    return true;
}

bool Document::isLayerUsed(const QString& name) const
{
    for (const auto& [id, e] : m_entities)
        if (sameName(e->props.layer, name))
            return true;
    for (const auto& [key, def] : m_tables.blocks)
        for (const EntityPtr& e : def->entities)
            if (sameName(e->props.layer, name))
                return true;
    return false;
}

bool Document::isVisible(const Entity& e) const
{
    const Layer* l = layer(e.props.layer);
    return !l || l->visible();
}

bool Document::isSelectable(const Entity& e) const
{
    const Layer* l = layer(e.props.layer);
    return !l || (l->visible() && !l->locked);
}

void Document::setCurrentProps(const EntityProps& props)
{
    if (props == m_currentProps)
        return;
    m_currentProps = props;
    emit currentPropsChanged();
}

void Document::setLinetypeScale(double scale)
{
    if (scale <= 0.0 || scale == m_ltscale)
        return;
    m_ltscale = scale;
    emit changed();
}

// ---------------------------------------------------------------- blocos

BlockDefPtr Document::block(const QString& name) const
{
    const auto it = m_tables.blocks.find(name.toUpper());
    return it == m_tables.blocks.end() ? nullptr : it->second;
}

void Document::rewriteAll(DocTables& tables, const std::function<std::shared_ptr<Entity>(const Entity&)>& rewrite,
                          std::vector<EntityChange>& changes) const
{
    std::map<QString, BlockDefPtr> resolved;
    std::set<QString> visiting;
    std::function<BlockDefPtr(const QString&)> resolveDef;

    const std::function<std::shared_ptr<Entity>(const Entity&)> rewriteEntity =
        [&](const Entity& e) -> std::shared_ptr<Entity> {
        std::shared_ptr<Entity> copy = rewrite ? rewrite(e) : nullptr;
        const Entity& current = copy ? *copy : e;
        if (current.type() == EntityType::BlockReference) {
            const auto& ref = static_cast<const BlockReference&>(current);
            if (ref.block) {
                const BlockDefPtr target = resolveDef(ref.block->name.toUpper());
                if (target && target != ref.block) {
                    if (!copy)
                        copy = e.clone();
                    static_cast<BlockReference&>(*copy).block = target;
                }
            }
        }
        return copy;
    };

    resolveDef = [&](const QString& key) -> BlockDefPtr {
        if (const auto r = resolved.find(key); r != resolved.end())
            return r->second;
        const auto it = tables.blocks.find(key);
        if (it == tables.blocks.end())
            return nullptr;
        if (visiting.count(key))
            return it->second;
        visiting.insert(key);
        const BlockDefPtr def = it->second;
        auto updated = std::make_shared<BlockDefinition>(*def);
        bool modified = false;
        for (EntityPtr& child : updated->entities) {
            if (std::shared_ptr<Entity> c = rewriteEntity(*child)) {
                child = c;
                modified = true;
            }
        }
        const BlockDefPtr result = modified ? BlockDefPtr(updated) : def;
        it->second = result;
        resolved[key] = result;
        visiting.erase(key);
        return result;
    };

    std::vector<QString> keys;
    for (const auto& [key, def] : tables.blocks)
        keys.push_back(key);
    for (const QString& key : keys)
        resolveDef(key);

    for (const auto& [id, e] : m_entities)
        if (std::shared_ptr<Entity> c = rewriteEntity(*e))
            changes.push_back({id, e, c});
}

std::optional<quint64> Document::defineBlock(const BlockDefinition& def, const std::vector<quint64>& sourceIds,
                                             bool convertToReference, const QString& description)
{
    if (!isValidName(def.name))
        return std::nullopt;

    DocTables tables = m_tables;
    const QString key = def.name.toUpper();
    const bool redefining = tables.blocks.count(key) > 0;
    auto newDef = std::make_shared<BlockDefinition>(def);
    tables.blocks[key] = newDef;

    std::vector<EntityChange> changes;
    const std::set<quint64> sources(sourceIds.begin(), sourceIds.end());
    if (redefining) {
        std::vector<EntityChange> rebinds;
        rewriteAll(tables, nullptr, rebinds);
        for (EntityChange& c : rebinds)
            if (!sources.count(c.id))
                changes.push_back(std::move(c));
    }

    for (quint64 id : sourceIds)
        if (const EntityPtr e = entity(id))
            changes.push_back({id, e, nullptr});

    std::optional<quint64> refId;
    if (convertToReference) {
        auto ref = std::make_shared<BlockReference>(tables.blocks[key], def.base);
        ref->props = m_currentProps;
        ref->props.layer = tables.currentLayer;
        for (const AttributeDefinition* a : newDef->attributeDefinitions())
            if (!a->constant)
                ref->attributes.push_back({a->tag, a->defaultValue});
        refId = m_nextId++;
        changes.push_back({*refId, nullptr, ref});
    }
    commit(std::move(changes), tables, description);
    return refId;
}

bool Document::isBlockUsed(const QString& name) const
{
    for (const auto& [id, e] : m_entities) {
        if (e->type() != EntityType::BlockReference)
            continue;
        const auto& ref = static_cast<const BlockReference&>(*e);
        if (ref.block && sameName(ref.block->name, name))
            return true;
    }
    for (const auto& [key, def] : m_tables.blocks) {
        if (sameName(def->name, name))
            continue;
        for (const EntityPtr& e : def->entities) {
            if (e->type() != EntityType::BlockReference)
                continue;
            const auto& ref = static_cast<const BlockReference&>(*e);
            if (ref.block && sameName(ref.block->name, name))
                return true;
        }
    }
    return false;
}

std::pair<int, int> Document::purge()
{
    DocTables tables = m_tables;
    int blocksRemoved = 0;
    // Repete: tirar um bloco pode deixar outro (aninhado) sem uso.
    for (bool again = true; again;) {
        again = false;
        for (auto it = tables.blocks.begin(); it != tables.blocks.end();) {
            const QString name = it->second->name;
            bool used = false;
            for (const auto& [id, e] : m_entities) {
                if (e->type() == EntityType::BlockReference) {
                    const auto& ref = static_cast<const BlockReference&>(*e);
                    used |= ref.block && sameName(ref.block->name, name);
                }
            }
            for (const auto& [key, def] : tables.blocks) {
                if (key == it->first)
                    continue;
                for (const EntityPtr& e : def->entities) {
                    if (e->type() == EntityType::BlockReference) {
                        const auto& ref = static_cast<const BlockReference&>(*e);
                        used |= ref.block && sameName(ref.block->name, name);
                    }
                }
            }
            if (used) {
                ++it;
            } else {
                it = tables.blocks.erase(it);
                ++blocksRemoved;
                again = true;
            }
        }
    }

    int layersRemoved = 0;
    std::vector<Layer> kept;
    for (const Layer& l : tables.layers) {
        bool used = l.name == QLatin1String("0") || sameName(l.name, tables.currentLayer);
        for (const auto& [id, e] : m_entities)
            used = used || sameName(e->props.layer, l.name);
        for (const auto& [key, def] : tables.blocks)
            for (const EntityPtr& e : def->entities)
                used = used || sameName(e->props.layer, l.name);
        if (used)
            kept.push_back(l);
        else
            ++layersRemoved;
    }
    tables.layers = kept;

    if (blocksRemoved || layersRemoved)
        commit({}, tables, tr("Purge"));
    return {blocksRemoved, layersRemoved};
}

// ---------------------------------------------------------------- desfazer/refazer

void Document::apply(quint64 id, const EntityPtr& entity)
{
    if (entity)
        m_entities[id] = entity;
    else
        m_entities.erase(id);
}

void Document::applyTables(const DocTables& tables)
{
    m_tables = tables;
}

void Document::notifyChanged(bool tablesWereChanged)
{
    // Tira da seleção o que não existe mais (ou ficou invisível/travado).
    bool pruned = false;
    for (auto it = m_selection.begin(); it != m_selection.end();) {
        const auto e = m_entities.find(*it);
        if (e == m_entities.end() || !isSelectable(*e->second)) {
            it = m_selection.erase(it);
            pruned = true;
        } else {
            ++it;
        }
    }
    if (tablesWereChanged)
        emit tablesChanged();
    emit changed();
    if (pruned)
        emit selectionChanged();
}

void Document::load(DocTables tables, const std::vector<EntityPtr>& entities, double ltscale)
{
    m_undoStack.clear();
    m_entities.clear();
    m_selection.clear();
    m_nextId = 1;
    if (!std::any_of(tables.layers.begin(), tables.layers.end(),
                     [](const Layer& l) { return l.name == QLatin1String("0"); })) {
        Layer zero;
        zero.name = QStringLiteral("0");
        tables.layers.insert(tables.layers.begin(), zero);
    }
    if (!std::any_of(tables.layers.begin(), tables.layers.end(),
                     [&](const Layer& l) { return l.name.compare(tables.currentLayer, Qt::CaseInsensitive) == 0; }))
        tables.currentLayer = QStringLiteral("0");
    m_tables = std::move(tables);
    for (const EntityPtr& e : entities)
        if (e)
            m_entities.emplace(m_nextId++, e);
    m_ltscale = ltscale > 0.0 ? ltscale : 1.0;
    m_currentProps = EntityProps();
    m_currentProps.layer = m_tables.currentLayer;
    emit currentPropsChanged();
    emit selectionChanged();
    notifyChanged(true);
}

void Document::clear()
{
    load(DocTables(), {}, 1.0);
}
