#include "Document.h"

#include <set>

#include "Boundary.h"

#include <algorithm>
#include <cmath>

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

class DrawOrderCommand : public QUndoCommand
{
public:
    DrawOrderCommand(Document* doc, std::map<quint64, double> before, std::map<quint64, double> after, const QString& text)
        : QUndoCommand(text), m_doc(doc), m_before(std::move(before)), m_after(std::move(after))
    {
    }
    void redo() override { m_doc->applyDrawKeys(m_after); }
    void undo() override { m_doc->applyDrawKeys(m_before); }

private:
    Document* m_doc;
    std::map<quint64, double> m_before, m_after;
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

void Document::swapContents(Document& o)
{
    endUndoGroup();
    o.endUndoGroup();
    std::swap(m_entities, o.m_entities);
    std::swap(m_selection, o.m_selection);
    std::swap(m_nextId, o.m_nextId);
    std::swap(m_drawKey, o.m_drawKey);
    units::setCurrent(m_tables.units);
    m_drawDirty = o.m_drawDirty = true;
    std::swap(m_tables, o.m_tables);
    std::swap(m_currentProps, o.m_currentProps);
    std::swap(m_ltscale, o.m_ltscale);
    std::swap(m_space, o.m_space);
    std::swap(m_activeViewport, o.m_activeViewport);
    std::swap(m_undoStack, o.m_undoStack);
    std::swap(m_editorStack, o.m_editorStack);
    std::swap(m_blockEditing, o.m_blockEditing);
    std::swap(m_blockEditName, o.m_blockEditName);
    std::swap(m_blockEditBase, o.m_blockEditBase);
    std::swap(m_blockEditTextHeight, o.m_blockEditTextHeight);
    std::swap(m_blockEditState, o.m_blockEditState);
    emit tablesChanged();
    emit currentPropsChanged();
    emit spaceChanged();
    emit selectionChanged();
    emit changed();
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
        if (isVisible(*e)) {
            if (e->type() == EntityType::XLine) // linhas infinitas: só o ponto base conta no "zoom tudo"
                box.add(static_cast<const XLineEntity&>(*e).base);
            else
                box.add(e->bounds(pixelsPerMeter));
        }
    return box;
}

// ---------------------------------------------------------------- alterações

void Document::commit(std::vector<EntityChange> changes, std::optional<DocTables> newTables,
                      const QString& description)
{
    if (changes.empty() && !newTables)
        return;
    if (!m_constraintsBusy)
        enforceConstraints(changes, newTables);
    updateAssociativeHatches(changes);
    std::optional<DocTables> before;
    if (newTables)
        before = m_tables;
    if (m_groupWanted && !m_groupOpen) {
        undoStack()->beginMacro(description);
        m_groupOpen = true;
    }
    undoStack()->push(new ChangeCommand(this, std::move(changes), std::move(before), std::move(newTables),
                                       description));
}

// Objetos novos vão para o espaço onde se está desenhando (Model ou a folha).
EntityPtr Document::inEditSpace(const EntityPtr& e) const
{
    if (!e || e->space == editSpace())
        return e;
    auto copy = e->clone();
    copy->space = editSpace();
    return copy;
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
        changes.push_back({id, nullptr, inEditSpace(e)});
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
        copy->space = editSpace();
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
        changes.push_back({id, nullptr, inEditSpace(e)});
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

void Document::regen()
{
    for (const auto& [id, e] : m_entities)
        e->regen();
    for (const auto& [name, def] : m_tables.blocks)
        if (def)
            for (const EntityPtr& e : def->entities)
                e->regen();
    emit changed();
}

void Document::setLayersQuiet(const std::vector<Layer>& layers)
{
    if (layers.size() != m_tables.layers.size())
        return;
    m_tables.layers = layers;
    emit tablesChanged();
    emit changed();
}

void Document::setCurrentLayer(const QString& name)
{
    const Layer* l = layer(name);
    if (!l || l->name == m_tables.currentLayer)
        return;
    m_tables.currentLayer = l->name;
    emit tablesChanged();
}

const TextStyle* Document::textStyle(const QString& name) const
{
    for (const TextStyle& t : m_tables.textStyles)
        if (sameName(t.name, name))
            return &t;
    return nullptr;
}

void Document::setCurrentTextStyle(const QString& name)
{
    const TextStyle* t = textStyle(name);
    if (!t || t->name == m_tables.currentTextStyle)
        return;
    m_tables.currentTextStyle = t->name;
    emit tablesChanged();
}

void Document::applyCurrentTextStyle(TextEntity& text) const
{
    const TextStyle* st = textStyle(m_tables.currentTextStyle);
    if (!st)
        st = &m_tables.textStyles.front();
    text.style = st->name;
    text.fontFamily = st->font;
    text.bold = st->bold;
    text.italic = st->italic;
    text.widthFactor = st->widthFactor;
    text.oblique = st->oblique;
    if (st->height > 0.0)
        text.height = st->height;
}

const DimStyle* Document::dimStyle(const QString& name) const
{
    for (const DimStyle& d : m_tables.dimStyles)
        if (sameName(d.name, name))
            return &d;
    return nullptr;
}

void Document::setCurrentDimStyle(const QString& name)
{
    const DimStyle* d = dimStyle(name);
    if (!d || d->name == m_tables.currentDimStyle)
        return;
    m_tables.currentDimStyle = d->name;
    emit tablesChanged();
}

void Document::applyDimStyle(DimensionEntity& dim, const DimStyle& style) const
{
    dim.style = style;
    const TextStyle* t = textStyle(style.textStyle);
    dim.fontFamily = t ? t->font : QStringLiteral("Arial");
}

void Document::applyCurrentDimStyle(DimensionEntity& dim) const
{
    const DimStyle* d = dimStyle(m_tables.currentDimStyle);
    if (!d && !m_tables.dimStyles.empty())
        d = &m_tables.dimStyles.front();
    applyDimStyle(dim, d ? *d : DimStyle());
}

bool Document::isDimStyleUsed(const QString& name) const
{
    auto uses = [&](const Entity& e) {
        return e.type() == EntityType::Dimension && sameName(static_cast<const DimensionEntity&>(e).style.name, name);
    };
    for (const auto& [id, e] : m_entities)
        if (uses(*e))
            return true;
    for (const auto& [key, def] : m_tables.blocks)
        for (const EntityPtr& e : def->entities)
            if (uses(*e))
                return true;
    return false;
}

bool Document::setDimStyles(const std::vector<DimStyle>& styles, const QString& current,
                            const std::map<QString, QString>& renames, const QString& description)
{
    if (styles.empty())
        return false;
    for (size_t i = 0; i < styles.size(); ++i) {
        if (!isValidName(styles[i].name))
            return false;
        for (size_t j = i + 1; j < styles.size(); ++j)
            if (sameName(styles[i].name, styles[j].name))
                return false;
    }
    DocTables tables = m_tables;
    tables.dimStyles = styles;
    tables.currentDimStyle = styles.front().name;
    for (const DimStyle& d : styles)
        if (sameName(d.name, current))
            tables.currentDimStyle = d.name;
    std::map<QString, const DimStyle*> byOld;
    for (const DimStyle& old : m_tables.dimStyles) {
        QString newName = old.name;
        for (const auto& [from, to] : renames)
            if (sameName(from, old.name))
                newName = to;
        for (const DimStyle& d : tables.dimStyles)
            if (sameName(d.name, newName))
                byOld[old.name.toUpper()] = &d;
    }
    std::vector<EntityChange> changes;
    rewriteAll(tables,
               [&](const Entity& e) -> std::shared_ptr<Entity> {
                   if (e.type() != EntityType::Dimension)
                       return nullptr;
                   const auto& dim = static_cast<const DimensionEntity&>(e);
                   const auto it = byOld.find(dim.style.name.toUpper());
                   const DimStyle* before = dimStyle(dim.style.name);
                   if (it == byOld.end() || !before || (*it->second == *before))
                       return nullptr;
                   auto copy = std::static_pointer_cast<DimensionEntity>(dim.clone());
                   copy->style = DimStyle::merged(dim.style, *before, *it->second);
                   if (copy->style == dim.style)
                       return nullptr;
                   const TextStyle* t = textStyle(copy->style.textStyle);
                   if (t)
                       copy->fontFamily = t->font;
                   return copy;
               },
               changes);
    commit(std::move(changes), tables, description);
    return true;
}

const MLeaderStyle* Document::mleaderStyle(const QString& name) const
{
    for (const MLeaderStyle& d : m_tables.mleaderStyles)
        if (sameName(d.name, name))
            return &d;
    return nullptr;
}

void Document::setCurrentMLeaderStyle(const QString& name)
{
    const MLeaderStyle* d = mleaderStyle(name);
    if (!d || d->name == m_tables.currentMLeaderStyle)
        return;
    m_tables.currentMLeaderStyle = d->name;
    emit tablesChanged();
}

void Document::applyMLeaderStyle(MLeaderEntity& ml, const MLeaderStyle& style) const
{
    ml.style = style;
    const TextStyle* t = textStyle(style.textStyle);
    ml.fontFamily = t ? t->font : QStringLiteral("Arial");
    ml.block = style.contentType == 1 && !style.blockName.isEmpty() ? block(style.blockName) : nullptr;
}

void Document::applyCurrentMLeaderStyle(MLeaderEntity& ml) const
{
    const MLeaderStyle* d = mleaderStyle(m_tables.currentMLeaderStyle);
    if (!d && !m_tables.mleaderStyles.empty())
        d = &m_tables.mleaderStyles.front();
    applyMLeaderStyle(ml, d ? *d : MLeaderStyle());
}

bool Document::isMLeaderStyleUsed(const QString& name) const
{
    auto uses = [&](const Entity& e) {
        return e.type() == EntityType::MLeader && sameName(static_cast<const MLeaderEntity&>(e).style.name, name);
    };
    for (const auto& [id, e] : m_entities)
        if (uses(*e))
            return true;
    for (const auto& [key, def] : m_tables.blocks)
        for (const EntityPtr& e : def->entities)
            if (uses(*e))
                return true;
    return false;
}

bool Document::setMLeaderStyles(const std::vector<MLeaderStyle>& styles, const QString& current, const QString& description)
{
    if (styles.empty())
        return false;
    for (size_t i = 0; i < styles.size(); ++i) {
        if (!isValidName(styles[i].name))
            return false;
        for (size_t j = i + 1; j < styles.size(); ++j)
            if (sameName(styles[i].name, styles[j].name))
                return false;
    }
    DocTables tables = m_tables;
    tables.mleaderStyles = styles;
    tables.currentMLeaderStyle = styles.front().name;
    for (const MLeaderStyle& d : styles)
        if (sameName(d.name, current))
            tables.currentMLeaderStyle = d.name;
    std::vector<EntityChange> changes;
    rewriteAll(tables,
               [&](const Entity& e) -> std::shared_ptr<Entity> {
                   if (e.type() != EntityType::MLeader)
                       return nullptr;
                   const auto& ml = static_cast<const MLeaderEntity&>(e);
                   const MLeaderStyle* before = mleaderStyle(ml.style.name);
                   const MLeaderStyle* after = nullptr;
                   for (const MLeaderStyle& d : tables.mleaderStyles)
                       if (sameName(d.name, ml.style.name))
                           after = &d;
                   if (!before || !after || *before == *after)
                       return nullptr;
                   auto copy = std::static_pointer_cast<MLeaderEntity>(ml.clone());
                   copy->style = MLeaderStyle::merged(ml.style, *before, *after);
                   if (copy->style == ml.style)
                       return nullptr;
                   if (const TextStyle* t = textStyle(copy->style.textStyle))
                       copy->fontFamily = t->font;
                   copy->block = copy->style.contentType == 1 && !copy->style.blockName.isEmpty() ? block(copy->style.blockName) : nullptr;
                   return copy;
               },
               changes);
    commit(std::move(changes), tables, description);
    return true;
}

const TableStyle* Document::tableStyle(const QString& name) const
{
    for (const TableStyle& d : m_tables.tableStyles)
        if (sameName(d.name, name))
            return &d;
    return nullptr;
}

void Document::setCurrentTableStyle(const QString& name)
{
    const TableStyle* d = tableStyle(name);
    if (!d || d->name == m_tables.currentTableStyle)
        return;
    m_tables.currentTableStyle = d->name;
    emit tablesChanged();
}

void Document::applyTableStyle(TableEntity& t, const TableStyle& style) const
{
    t.style = style;
    const TextStyle* ts = textStyle(style.data.textStyle);
    t.fontFamily = ts ? ts->font : QStringLiteral("Arial");
}

bool Document::isTableStyleUsed(const QString& name) const
{
    auto uses = [&](const Entity& e) {
        return e.type() == EntityType::Table && sameName(static_cast<const TableEntity&>(e).style.name, name);
    };
    for (const auto& [id, e] : m_entities)
        if (uses(*e))
            return true;
    for (const auto& [key, def] : m_tables.blocks)
        for (const EntityPtr& e : def->entities)
            if (uses(*e))
                return true;
    return false;
}

bool Document::setTableStyles(const std::vector<TableStyle>& styles, const QString& current, const QString& description)
{
    if (styles.empty())
        return false;
    for (size_t i = 0; i < styles.size(); ++i) {
        if (!isValidName(styles[i].name))
            return false;
        for (size_t j = i + 1; j < styles.size(); ++j)
            if (sameName(styles[i].name, styles[j].name))
                return false;
    }
    DocTables tables = m_tables;
    tables.tableStyles = styles;
    tables.currentTableStyle = styles.front().name;
    for (const TableStyle& d : styles)
        if (sameName(d.name, current))
            tables.currentTableStyle = d.name;
    std::vector<EntityChange> changes;
    rewriteAll(tables,
               [&](const Entity& e) -> std::shared_ptr<Entity> {
                   if (e.type() != EntityType::Table)
                       return nullptr;
                   const auto& t = static_cast<const TableEntity&>(e);
                   const TableStyle* before = tableStyle(t.style.name);
                   const TableStyle* after = nullptr;
                   for (const TableStyle& d : tables.tableStyles)
                       if (sameName(d.name, t.style.name))
                           after = &d;
                   if (!before || !after || *before == *after)
                       return nullptr;
                   auto copy = std::static_pointer_cast<TableEntity>(t.clone());
                   copy->style = TableStyle::merged(t.style, *before, *after);
                   if (copy->style == t.style)
                       return nullptr;
                   if (const TextStyle* ts = textStyle(copy->style.data.textStyle))
                       copy->fontFamily = ts->font;
                   return copy;
               },
               changes);
    commit(std::move(changes), tables, description);
    return true;
}

bool Document::isTextStyleUsed(const QString& name) const
{
    auto uses = [&](const Entity& e) {
        return e.type() == EntityType::Text && sameName(static_cast<const TextEntity&>(e).style, name);
    };
    for (const auto& [id, e] : m_entities)
        if (uses(*e))
            return true;
    for (const auto& [key, def] : m_tables.blocks)
        for (const EntityPtr& e : def->entities)
            if (uses(*e))
                return true;
    return false;
}

bool Document::setTextStyles(const std::vector<TextStyle>& styles, const QString& current,
                             const std::map<QString, QString>& renames, const QString& description)
{
    bool hasStandard = false;
    for (size_t i = 0; i < styles.size(); ++i) {
        if (!isValidName(styles[i].name))
            return false;
        hasStandard |= sameName(styles[i].name, QStringLiteral("Standard"));
        for (size_t j = i + 1; j < styles.size(); ++j)
            if (sameName(styles[i].name, styles[j].name))
                return false;
    }
    if (!hasStandard)
        return false;
    DocTables tables = m_tables;
    tables.textStyles = styles;
    tables.currentTextStyle = QStringLiteral("Standard");
    for (const TextStyle& t : styles)
        if (sameName(t.name, current))
            tables.currentTextStyle = t.name;
    // Os textos acompanham o estilo (nome novo, fonte, largura, inclinação).
    std::map<QString, const TextStyle*> byOld; // nome antigo (maiúsculas) -> estilo novo
    for (const TextStyle& old : m_tables.textStyles) {
        QString newName = old.name;
        for (const auto& [from, to] : renames)
            if (sameName(from, old.name))
                newName = to;
        for (const TextStyle& t : tables.textStyles)
            if (sameName(t.name, newName))
                byOld[old.name.toUpper()] = &t;
    }
    std::vector<EntityChange> changes;
    rewriteAll(tables,
               [&](const Entity& e) -> std::shared_ptr<Entity> {
                   if (e.type() != EntityType::Text)
                       return nullptr;
                   const auto& t = static_cast<const TextEntity&>(e);
                   const auto it = byOld.find(t.style.toUpper());
                   const TextStyle* st = it != byOld.end() ? it->second : &tables.textStyles.front();
                   const TextStyle* old = textStyle(t.style);
                   // Só muda o que vinha do estilo antigo (a fonte trocada à mão no texto fica).
                   const bool fontFromStyle = !old || (old->font == t.fontFamily && old->bold == t.bold && old->italic == t.italic);
                   auto copy = std::static_pointer_cast<TextEntity>(t.clone());
                   copy->style = st->name;
                   if (fontFromStyle) {
                       copy->fontFamily = st->font;
                       copy->bold = st->bold;
                       copy->italic = st->italic;
                   }
                   copy->widthFactor = st->widthFactor;
                   copy->oblique = st->oblique;
                   if (st->height > 0.0)
                       copy->height = st->height;
                   if (copy->style == t.style && copy->fontFamily == t.fontFamily && copy->bold == t.bold
                       && copy->italic == t.italic && copy->widthFactor == t.widthFactor && copy->oblique == t.oblique
                       && copy->height == t.height)
                       return nullptr;
                   return copy;
               },
               changes);
    commit(std::move(changes), tables, description);
    return true;
}

bool Document::setLayers(const std::vector<Layer>& layers, const QString& current,
                         const std::map<QString, QString>& renames, const QString& description)
{
    // O layer "0" sempre existe e nomes não se repetem.
    bool hasZero = false;
    for (size_t i = 0; i < layers.size(); ++i) {
        // Layers de referência externa ("REF|layer") já existem com a barra.
        const bool xrefLayer = layers[i].name.contains(QLatin1Char('|')) && layer(layers[i].name)
                               && !renames.count(layers[i].name);
        if (!xrefLayer && !isValidName(layers[i].name))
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

bool Document::mergeLayers(const QStringList& from, const QString& to, const QString& description)
{
    const Layer* target = layer(to);
    if (!target || from.isEmpty())
        return false;
    std::vector<Layer> layers;
    std::map<QString, QString> renames;
    QString current = m_tables.currentLayer;
    for (const Layer& l : m_tables.layers) {
        const bool merged = l.name != QLatin1String("0") && !sameName(l.name, target->name)
                            && std::any_of(from.begin(), from.end(), [&](const QString& f) { return sameName(f, l.name); });
        if (!merged) {
            layers.push_back(l);
            continue;
        }
        renames[l.name] = target->name;
        if (sameName(current, l.name))
            current = target->name;
    }
    if (renames.empty())
        return false;
    return setLayers(layers, current, renames, description);
}

void Document::setLayerStates(const std::vector<LayerState>& states, const QString& description)
{
    if (states == m_tables.layerStates)
        return;
    DocTables tables = m_tables;
    tables.layerStates = states;
    commit({}, tables, description);
}

void Document::setLayerFilters(const std::vector<LayerFilter>& filters, const QString& description)
{
    if (filters == m_tables.layerFilters)
        return;
    DocTables tables = m_tables;
    tables.layerFilters = filters;
    commit({}, tables, description);
}

void Document::setUnits(const DrawingUnits& u, const QString& description)
{
    if (u == m_tables.units)
        return;
    DocTables tables = m_tables;
    tables.units = u;
    commit({}, tables, description);
}

void Document::setGeoMap(int mode, const QString& description)
{
    if (mode == m_tables.geoMap)
        return;
    DocTables tables = m_tables;
    tables.geoMap = mode;
    commit({}, tables, description);
}

void Document::setCivilData(std::map<QString, QByteArray> civil, const QString& description)
{
    if (civil == m_tables.civil)
        return;
    DocTables tables = m_tables;
    tables.civil = std::move(civil);
    commit({}, tables, description);
}

void Document::setProjectFolder(const QString& folder, const QString& description)
{
    if (folder == m_tables.projectFolder)
        return;
    DocTables tables = m_tables;
    tables.projectFolder = folder;
    commit({}, tables, description);
}

void Document::setCoordSystem(const QString& key, const QString& description)
{
    if (key == m_tables.coordSystem)
        return;
    DocTables tables = m_tables;
    tables.coordSystem = key;
    commit({}, tables, description);
}

void Document::reproject(const std::function<WorldPoint(const WorldPoint&)>& f, const QString& key,
                         const QString& description)
{
    DocTables tables = m_tables;
    tables.coordSystem = key;
    std::vector<EntityChange> changes;
    for (const auto& [id, e] : m_entities) {
        std::shared_ptr<Entity> c = e->clone();
        if (e->space != 0) {
            // Folhas: só o que a viewport mostra do Model muda.
            if (e->type() != EntityType::Viewport)
                continue;
            auto& vp = static_cast<ViewportEntity&>(*c);
            vp.viewCenter = f(vp.viewCenter);
            changes.push_back({id, e, c});
            continue;
        }
        switch (c->type()) {
        case EntityType::Point: {
            auto& x = static_cast<PointEntity&>(*c);
            x.position = f(x.position);
            break;
        }
        case EntityType::Line: {
            auto& x = static_cast<LineEntity&>(*c);
            x.start = f(x.start);
            x.end = f(x.end);
            break;
        }
        case EntityType::Polyline: {
            auto& x = static_cast<PolylineEntity&>(*c);
            for (WorldPoint& p : x.points)
                p = f(p);
            break;
        }
        case EntityType::Hatch: {
            auto& x = static_cast<HatchEntity&>(*c);
            for (auto& loop : x.loops)
                for (WorldPoint& p : loop)
                    p = f(p);
            for (WorldPoint& p : x.seeds)
                p = f(p);
            x.origin = f(x.origin);
            break;
        }
        default: {
            // Demais objetos: movem e giram como o terreno em volta do seu ponto principal.
            std::vector<WorldPoint> grips;
            c->grips(grips);
            const WorldPoint p0 = grips.empty() ? WorldPoint{(c->bounds(1.0).minX + c->bounds(1.0).maxX) / 2.0,
                                                             (c->bounds(1.0).minY + c->bounds(1.0).maxY) / 2.0}
                                                : grips.front();
            const WorldPoint p1 = f(p0);
            const WorldPoint px = f({p0.x + 10.0, p0.y});
            const double angle = std::atan2(px.y - p1.y, px.x - p1.x);
            const double scale = std::hypot(px.x - p1.x, px.y - p1.y) / 10.0;
            c->move(p1.x - p0.x, p1.y - p0.y);
            if (std::abs(angle) > 1e-12)
                c->rotate(p1, angle);
            const bool keepSize = c->type() == EntityType::Text || c->type() == EntityType::BlockReference;
            if (!keepSize && std::abs(scale - 1.0) > 1e-9)
                c->scale(p1, scale);
            break;
        }
        }
        changes.push_back({id, e, c});
    }
    commit(std::move(changes), tables, description);
}

LayerState Document::captureLayerState(const QString& name, const QString& description) const
{
    LayerState s;
    s.name = name;
    s.description = description;
    s.current = m_tables.currentLayer;
    s.layers = m_tables.layers;
    return s;
}

bool Document::restoreLayerState(const QString& name)
{
    const auto it = std::find_if(m_tables.layerStates.begin(), m_tables.layerStates.end(),
                                 [&](const LayerState& s) { return sameName(s.name, name); });
    if (it == m_tables.layerStates.end())
        return false;
    const LayerState& st = *it;
    std::vector<Layer> layers = m_tables.layers;
    for (Layer& l : layers) {
        const auto saved = std::find_if(st.layers.begin(), st.layers.end(), [&](const Layer& x) { return sameName(x.name, l.name); });
        if (saved == st.layers.end()) {
            if (st.turnOffMissing)
                l.on = false;
            continue;
        }
        if (st.restore & LayerState::On)
            l.on = saved->on;
        if (st.restore & LayerState::Frozen)
            l.frozen = saved->frozen;
        if (st.restore & LayerState::Locked)
            l.locked = saved->locked;
        if (st.restore & LayerState::Plot)
            l.plot = saved->plot;
        if (st.restore & LayerState::ColorBit)
            l.color = saved->color;
        if (st.restore & LayerState::LinetypeBit)
            l.linetype = saved->linetype;
        if (st.restore & LayerState::LineweightBit)
            l.lineweight = saved->lineweight;
    }
    QString current = m_tables.currentLayer;
    if (layer(st.current))
        current = st.current;
    // O layer atual não pode ficar congelado.
    for (Layer& l : layers)
        if (sameName(l.name, current))
            l.frozen = false;
    return setLayers(layers, current, {}, tr("Restore Layer State"));
}

QString Document::matchingLayerState() const
{
    for (const LayerState& st : m_tables.layerStates) {
        bool same = true;
        for (const Layer& l : m_tables.layers) {
            const auto saved = std::find_if(st.layers.begin(), st.layers.end(), [&](const Layer& x) { return sameName(x.name, l.name); });
            if (saved == st.layers.end()) {
                if (st.turnOffMissing && l.on)
                    same = false;
                continue;
            }
            if (((st.restore & LayerState::On) && saved->on != l.on) || ((st.restore & LayerState::Frozen) && saved->frozen != l.frozen)
                || ((st.restore & LayerState::Locked) && saved->locked != l.locked)
                || ((st.restore & LayerState::Plot) && saved->plot != l.plot)
                || ((st.restore & LayerState::ColorBit) && !(saved->color == l.color))
                || ((st.restore & LayerState::LinetypeBit) && saved->linetype.compare(l.linetype, Qt::CaseInsensitive) != 0)
                || ((st.restore & LayerState::LineweightBit) && saved->lineweight != l.lineweight))
                same = false;
            if (!same)
                break;
        }
        if (same)
            return st.name;
    }
    return {};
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

void Document::setTempHidden(const std::vector<EntityPtr>& hidden)
{
    m_tempHidden.clear();
    m_tempHiddenRefs = hidden;
    for (const EntityPtr& e : hidden)
        m_tempHidden.insert(e.get());
    std::vector<quint64> keep;
    for (quint64 id : m_selection)
        if (const EntityPtr e = entity(id); e && !m_tempHidden.count(e.get()))
            keep.push_back(id);
    clearSelection();
    select(keep);
    notifyChanged(false);
}

bool Document::isVisible(const Entity& e) const
{
    if (e.space != editSpace() || m_tempHidden.count(&e))
        return false;
    const Layer* l = layer(e.props.layer);
    return !l || l->visible();
}

bool Document::isSelectable(const Entity& e) const
{
    if (e.space != editSpace() || m_tempHidden.count(&e))
        return false;
    const Layer* l = layer(e.props.layer);
    return !l || (l->visible() && !l->locked);
}

// ---------------------------------------------------------------- espaços e layouts

const std::vector<PaperSize>& paperSizes()
{
    static const std::vector<PaperSize> sizes = {
        {"A0", 841.0, 1189.0}, {"A1", 594.0, 841.0}, {"A2", 420.0, 594.0},
        {"A3", 297.0, 420.0},  {"A4", 210.0, 297.0},
    };
    return sizes;
}

void Document::setCurrentSpace(int space)
{
    if (m_blockEditing) {
        emit spaceChanged(); // as abas voltam para o Model
        return;
    }
    if (space != 0 && !layoutDef(space))
        space = 0;
    if (space == m_space && !m_activeViewport)
        return;
    m_activeViewport = 0;
    m_space = space;
    m_selection.clear();
    emit selectionChanged();
    emit spaceChanged();
}

void Document::setActiveViewport(quint64 id)
{
    if (id == m_activeViewport)
        return;
    m_activeViewport = id;
    m_selection.clear();
    emit selectionChanged();
    emit spaceChanged();
}

const LayoutDef* Document::layoutDef(int id) const
{
    for (const LayoutDef& l : m_tables.layouts)
        if (l.id == id)
            return &l;
    return nullptr;
}

const LayoutDef* Document::layoutByName(const QString& name) const
{
    for (const LayoutDef& l : m_tables.layouts)
        if (sameName(l.name, name))
            return &l;
    return nullptr;
}

int Document::addLayout(const QString& name, const QString& description)
{
    DocTables t = m_tables;
    int id = 1;
    for (const LayoutDef& l : t.layouts)
        id = std::max(id, l.id + 1);
    LayoutDef def;
    def.id = id;
    def.name = name;
    if (name.isEmpty() || layoutByName(name)) {
        int n = int(t.layouts.size()) + 1;
        while (layoutByName(QStringLiteral("Layout%1").arg(n)))
            ++n;
        def.name = QStringLiteral("Layout%1").arg(n);
    }
    t.layouts.push_back(def);
    commit({}, t, description);
    return id;
}

bool Document::renameLayout(int id, const QString& name)
{
    const QString n = name.trimmed();
    if (n.isEmpty() || !layoutDef(id))
        return false;
    if (const LayoutDef* other = layoutByName(n); other && other->id != id)
        return false;
    DocTables t = m_tables;
    for (LayoutDef& l : t.layouts)
        if (l.id == id)
            l.name = n;
    commit({}, t, tr("Rename Layout"));
    return true;
}

bool Document::deleteLayout(int id)
{
    if (!layoutDef(id) || m_tables.layouts.size() <= 1)
        return false; // como no AutoCAD, sempre fica pelo menos um layout
    DocTables t = m_tables;
    t.layouts.erase(std::remove_if(t.layouts.begin(), t.layouts.end(), [id](const LayoutDef& l) { return l.id == id; }),
                    t.layouts.end());
    std::vector<EntityChange> changes;
    for (const auto& [eid, e] : m_entities)
        if (e->space == id)
            changes.push_back({eid, e, nullptr});
    if (m_space == id)
        setCurrentSpace(0);
    commit(std::move(changes), t, tr("Delete Layout"));
    return true;
}

PlotSettings defaultModelPlot()
{
    PlotSettings s;
    s.area = PlotSettings::Area::Extents;
    s.fit = true;
    s.scaleDenominator = 1000.0;
    return s;
}

PlotSettings Document::plotSettings(int space) const
{
    if (space == 0)
        return m_tables.modelPlot;
    const LayoutDef* l = layoutDef(space);
    PlotSettings s = l ? l->plot : PlotSettings();
    if (l) {
        s.paper = l->paper;
        s.paperWidth = l->paperWidth;
        s.paperHeight = l->paperHeight;
    }
    return s;
}

void Document::setPlotSettings(int space, const PlotSettings& s)
{
    DocTables t = m_tables;
    if (space == 0) {
        if (t.modelPlot == s)
            return;
        t.modelPlot = s;
    } else {
        bool found = false;
        for (LayoutDef& l : t.layouts)
            if (l.id == space) {
                found = true;
                l.plot = s;
                if (s.paperWidth > 1.0 && s.paperHeight > 1.0) {
                    l.paper = s.paper;
                    l.paperWidth = s.paperWidth;
                    l.paperHeight = s.paperHeight;
                }
            }
        if (!found)
            return;
    }
    commit({}, t, tr("Page Setup"));
}

bool Document::setLayoutPaper(int id, const QString& paper, bool landscape)
{
    const PaperSize* size = nullptr;
    for (const PaperSize& p : paperSizes())
        if (sameName(QLatin1String(p.name), paper))
            size = &p;
    if (!size || !layoutDef(id))
        return false;
    DocTables t = m_tables;
    for (LayoutDef& l : t.layouts)
        if (l.id == id) {
            l.paper = QLatin1String(size->name);
            l.paperWidth = landscape ? size->height : size->width;
            l.paperHeight = landscape ? size->width : size->height;
        }
    commit({}, t, tr("Page Setup"));
    return true;
}

void Document::setBlockQuietly(const BlockDefinition& def)
{
    DocTables tables = m_tables;
    tables.blocks[def.name.toUpper()] = std::make_shared<BlockDefinition>(def);
    std::vector<EntityChange> changes;
    rewriteAll(tables, nullptr, changes);
    m_tables = tables;
    for (const EntityChange& c : changes)
        if (c.after && m_entities.count(c.id))
            m_entities[c.id] = c.after;
    emit changed();
}

void Document::updateQuietly(quint64 id, const EntityPtr& e)
{
    if (!e || !m_entities.count(id))
        return;
    m_entities[id] = e;
    emit changed();
}

double Document::standardScaleBelow(double scale)
{
    // Escalas usadas em projeto de estradas (1:N); escolhe a maior que cabe.
    static const double denominators[] = {1, 2, 5, 10, 20, 25, 50, 75, 100, 125, 200, 250, 500, 750, 1000, 1250,
                                          1500, 2000, 2500, 3000, 4000, 5000, 7500, 10000, 15000, 20000, 25000,
                                          50000, 100000, 200000, 250000, 500000, 1000000};
    for (double d : denominators)
        if (1000.0 / d <= scale * (1.0 + 1e-9))
            return 1000.0 / d;
    return scale;
}

void Document::initializeLayout(int id, double pixelsPerMeter)
{
    const LayoutDef* def = layoutDef(id);
    if (!def || def->initialized)
        return;
    DocTables t = m_tables;
    for (LayoutDef& l : t.layouts)
        if (l.id == id)
            l.initialized = true;
    // Viewport do tamanho da área de impressão, mostrando todo o Model.
    const double w = def->paperWidth - 2.0 * def->margin, h = def->paperHeight - 2.0 * def->margin;
    Box box;
    for (const auto& [eid, e] : m_entities)
        if (e->space == 0) {
            const Layer* l = layer(e->props.layer);
            if (!l || l->visible())
                box.add(e->bounds(pixelsPerMeter));
        }
    std::vector<EntityChange> changes;
    if (w > 0.0 && h > 0.0) {
        WorldPoint view{0.0, 0.0};
        double scale = 1.0;
        if (box.valid()) {
            view = {(box.minX + box.maxX) / 2.0, (box.minY + box.maxY) / 2.0};
            const double mw = std::max(box.maxX - box.minX, 1e-6), mh = std::max(box.maxY - box.minY, 1e-6);
            scale = standardScaleBelow(std::min(w / mw, h / mh) * 0.95);
        }
        auto vp = std::make_shared<ViewportEntity>(WorldPoint{def->paperWidth / 2.0, def->paperHeight / 2.0}, w, h,
                                                   view, scale);
        vp->props = m_currentProps;
        vp->props.layer = m_tables.currentLayer;
        vp->space = id;
        changes.push_back({m_nextId++, nullptr, vp});
    }
    commit(std::move(changes), t, tr("Layout"));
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
        ref->space = editSpace();
        for (const AttributeDefinition* a : newDef->attributeDefinitions())
            if (!a->constant)
                ref->attributes.push_back({a->tag, a->defaultValue});
        refId = m_nextId++;
        changes.push_back({*refId, nullptr, ref});
    }
    commit(std::move(changes), tables, description);
    return refId;
}

namespace {

std::vector<AttributeValue> syncedAttributes(const BlockReference& ref, const BlockDefinition& def,
                                             const std::map<QString, QString>& renames)
{
    std::vector<AttributeValue> out;
    for (const AttributeDefinition* a : def.attributeDefinitions()) {
        if (a->constant)
            continue;
        QString oldTag = a->tag;
        for (const auto& [from, to] : renames)
            if (to.compare(a->tag, Qt::CaseInsensitive) == 0)
                oldTag = from;
        QString value = a->defaultValue;
        for (const AttributeValue& v : ref.attributes)
            if (v.tag.compare(oldTag, Qt::CaseInsensitive) == 0)
                value = v.value;
        out.push_back({a->tag, value});
    }
    return out;
}

bool sameAttributes(const std::vector<AttributeValue>& a, const std::vector<AttributeValue>& b)
{
    if (a.size() != b.size())
        return false;
    for (size_t i = 0; i < a.size(); ++i)
        if (a[i].tag != b[i].tag || a[i].value != b[i].value)
            return false;
    return true;
}

} // namespace

bool Document::setBlockAttributes(const BlockDefinition& def, const std::map<QString, QString>& renames, bool sync,
                                  const QString& description)
{
    const QString key = def.name.toUpper();
    if (!m_tables.blocks.count(key))
        return false;
    DocTables tables = m_tables;
    auto newDef = std::make_shared<BlockDefinition>(def);
    tables.blocks[key] = newDef;
    std::vector<EntityChange> changes;
    rewriteAll(tables,
               [&](const Entity& e) -> std::shared_ptr<Entity> {
                   if (!sync || e.type() != EntityType::BlockReference)
                       return nullptr;
                   const auto& ref = static_cast<const BlockReference&>(e);
                   if (!ref.block || !sameName(ref.block->name, def.name))
                       return nullptr;
                   auto copy = std::static_pointer_cast<BlockReference>(ref.clone());
                   copy->attributes = syncedAttributes(ref, *newDef, renames);
                   return copy;
               },
               changes);
    commit(std::move(changes), tables, description);
    return true;
}

int Document::syncAttributes(const QString& blockName, const QString& description)
{
    const BlockDefPtr def = block(blockName);
    if (!def)
        return 0;
    DocTables tables = m_tables;
    std::vector<EntityChange> changes;
    int count = 0;
    rewriteAll(tables,
               [&](const Entity& e) -> std::shared_ptr<Entity> {
                   if (e.type() != EntityType::BlockReference)
                       return nullptr;
                   const auto& ref = static_cast<const BlockReference&>(e);
                   if (!ref.block || !sameName(ref.block->name, blockName))
                       return nullptr;
                   std::vector<AttributeValue> attrs = syncedAttributes(ref, *def, {});
                   if (sameAttributes(attrs, ref.attributes))
                       return nullptr;
                   auto copy = std::static_pointer_cast<BlockReference>(ref.clone());
                   copy->attributes = std::move(attrs);
                   ++count;
                   return copy;
               },
               changes);
    if (count > 0)
        commit(std::move(changes), tables, description);
    return count;
}

std::pair<int, int> Document::countReferences(const QString& blockName) const
{
    int all = 0, model = 0;
    for (const auto& [id, e] : m_entities)
        if (e->type() == EntityType::BlockReference) {
            const auto& ref = static_cast<const BlockReference&>(*e);
            if (ref.block && sameName(ref.block->name, blockName)) {
                ++all;
                if (e->space == 0)
                    ++model;
            }
        }
    for (const auto& [key, d] : m_tables.blocks)
        for (const EntityPtr& e : d->entities)
            if (e->type() == EntityType::BlockReference) {
                const auto& ref = static_cast<const BlockReference&>(*e);
                if (ref.block && sameName(ref.block->name, blockName))
                    ++all;
            }
    return {all, model};
}

void Document::setXref(const BlockDefinition& def, const std::vector<Layer>& layers, const QString& description)
{
    DocTables tables = m_tables;
    tables.layers = layers;
    tables.blocks[def.name.toUpper()] = std::make_shared<BlockDefinition>(def);
    std::vector<EntityChange> changes;
    rewriteAll(tables, nullptr, changes);
    commit(std::move(changes), tables, description);
}

Document::ImportCount Document::importContent(const std::vector<BlockDefPtr>& blocks, const std::vector<Layer>& layers,
                                              const std::vector<TextStyle>& styles,
                                              const std::vector<Layer>& sourceLayers, const QString& description)
{
    ImportSet set;
    set.blocks = blocks;
    set.layers = layers;
    set.textStyles = styles;
    DocTables source;
    source.layers = sourceLayers;
    source.textStyles.clear();
    source.dimStyles.clear();
    source.mleaderStyles.clear();
    source.tableStyles.clear();
    return importContent(set, source, description);
}

Document::ImportCount Document::importContent(const ImportSet& set, const DocTables& source, const QString& description,
                                              std::vector<QString>* layoutNames)
{
    ImportCount count;
    DocTables tables = m_tables;
    auto hasLayer = [&](const QString& n) {
        return std::any_of(tables.layers.begin(), tables.layers.end(), [&](const Layer& l) { return sameName(l.name, n); });
    };
    auto addLayer = [&](const Layer& l) {
        if (l.name.isEmpty() || hasLayer(l.name))
            return;
        tables.layers.push_back(l);
        ++count.layers;
    };
    auto needLayer = [&](const QString& n) {
        if (n.isEmpty() || hasLayer(n))
            return;
        Layer l;
        l.name = n;
        for (const Layer& s : source.layers)
            if (sameName(s.name, n))
                l = s;
        addLayer(l);
    };
    // Estilos: entra se o nome ainda não existe aqui (fica o deste desenho, como no AutoCAD).
    auto addTextStyle = [&](const TextStyle& s) {
        if (s.name.isEmpty()
            || std::any_of(tables.textStyles.begin(), tables.textStyles.end(), [&](const TextStyle& t) { return sameName(t.name, s.name); }))
            return;
        tables.textStyles.push_back(s);
        ++count.styles;
    };
    auto needTextStyle = [&](const QString& n) {
        for (const TextStyle& s : source.textStyles)
            if (sameName(s.name, n))
                return addTextStyle(s);
    };
    auto addDimStyle = [&](const DimStyle& s) {
        if (s.name.isEmpty()
            || std::any_of(tables.dimStyles.begin(), tables.dimStyles.end(), [&](const DimStyle& t) { return sameName(t.name, s.name); }))
            return;
        needTextStyle(s.textStyle);
        tables.dimStyles.push_back(s);
        ++count.dimStyles;
    };
    auto addMLeaderStyle = [&](const MLeaderStyle& s) {
        if (s.name.isEmpty()
            || std::any_of(tables.mleaderStyles.begin(), tables.mleaderStyles.end(), [&](const MLeaderStyle& t) { return sameName(t.name, s.name); }))
            return;
        needTextStyle(s.textStyle);
        tables.mleaderStyles.push_back(s);
        ++count.mleaderStyles;
    };
    auto addTableStyle = [&](const TableStyle& s) {
        if (s.name.isEmpty()
            || std::any_of(tables.tableStyles.begin(), tables.tableStyles.end(), [&](const TableStyle& t) { return sameName(t.name, s.name); }))
            return;
        needTextStyle(s.data.textStyle);
        needTextStyle(s.header.textStyle);
        needTextStyle(s.title.textStyle);
        tables.tableStyles.push_back(s);
        ++count.tableStyles;
    };
    // O que um objeto usa: layer, estilo de texto/cota/multileader/tabela.
    std::function<void(const BlockDefPtr&)> addBlock;
    auto needFor = [&](const Entity& e) {
        needLayer(e.props.layer);
        switch (e.type()) {
        case EntityType::BlockReference:
            addBlock(static_cast<const BlockReference&>(e).block);
            break;
        case EntityType::Text:
            needTextStyle(static_cast<const TextEntity&>(e).style);
            break;
        case EntityType::Dimension: {
            const DimStyle& ds = static_cast<const DimensionEntity&>(e).style;
            bool found = false;
            for (const DimStyle& s : source.dimStyles)
                if (sameName(s.name, ds.name)) {
                    addDimStyle(s);
                    found = true;
                }
            if (!found)
                addDimStyle(ds);
            break;
        }
        case EntityType::MLeader: {
            const MLeaderStyle& ms = static_cast<const MLeaderEntity&>(e).style;
            bool found = false;
            for (const MLeaderStyle& s : source.mleaderStyles)
                if (sameName(s.name, ms.name)) {
                    addMLeaderStyle(s);
                    found = true;
                }
            if (!found)
                addMLeaderStyle(ms);
            break;
        }
        case EntityType::Table: {
            const TableStyle& ts = static_cast<const TableEntity&>(e).style;
            bool found = false;
            for (const TableStyle& s : source.tableStyles)
                if (sameName(s.name, ts.name)) {
                    addTableStyle(s);
                    found = true;
                }
            if (!found)
                addTableStyle(ts);
            break;
        }
        default:
            break;
        }
    };
    for (const Layer& l : set.layers)
        addLayer(l);
    std::set<QString> visiting;
    addBlock = [&](const BlockDefPtr& def) {
        if (!def || def->isXref())
            return;
        const QString key = def->name.toUpper();
        if (tables.blocks.count(key) || visiting.count(key))
            return; // já existe: fica a definição deste desenho
        visiting.insert(key);
        for (const EntityPtr& e : def->entities)
            needFor(*e);
        tables.blocks[key] = def;
        ++count.blocks;
    };
    for (const BlockDefPtr& b : set.blocks)
        addBlock(b);
    for (const TextStyle& s : set.textStyles)
        addTextStyle(s);
    for (const DimStyle& s : set.dimStyles)
        addDimStyle(s);
    for (const MLeaderStyle& s : set.mleaderStyles)
        addMLeaderStyle(s);
    for (const TableStyle& s : set.tableStyles)
        addTableStyle(s);

    // Layouts: nome que ainda não existe ("Layout1 (2)"...), na ordem, com os objetos copiados.
    std::vector<std::shared_ptr<Entity>> newEntities;
    for (const ImportSet::LayoutCopy& lc : set.layouts) {
        int newId = 1;
        for (const LayoutDef& l : tables.layouts)
            newId = std::max(newId, l.id + 1);
        auto taken = [&](const QString& n) {
            return std::any_of(tables.layouts.begin(), tables.layouts.end(), [&](const LayoutDef& l) { return sameName(l.name, n); })
                   || sameName(n, QStringLiteral("Model"));
        };
        LayoutDef def = lc.def;
        def.id = newId;
        if (def.name.trimmed().isEmpty())
            def.name = QStringLiteral("Layout");
        if (taken(def.name)) {
            int n = 2;
            while (taken(QStringLiteral("%1 (%2)").arg(lc.def.name).arg(n)))
                ++n;
            def.name = QStringLiteral("%1 (%2)").arg(lc.def.name).arg(n);
        }
        def.initialized = true; // já vem com as viewports dele
        tables.layouts.push_back(def);
        if (layoutNames)
            layoutNames->push_back(def.name);
        ++count.layouts;
        for (const EntityPtr& e : lc.entities) {
            if (!e)
                continue;
            needFor(*e);
            auto copy = e->clone();
            copy->space = newId;
            newEntities.push_back(copy);
        }
    }
    if (count.blocks + count.layers + count.styles + count.dimStyles + count.mleaderStyles + count.tableStyles + count.layouts == 0)
        return count;
    std::vector<EntityChange> changes;
    rewriteAll(tables, nullptr, changes);
    for (const std::shared_ptr<Entity>& copy : newEntities) {
        if (copy->type() == EntityType::BlockReference) {
            // Bloco com o mesmo nome que já existe aqui: a referência usa a definição deste desenho.
            auto& ref = static_cast<BlockReference&>(*copy);
            if (ref.block)
                if (const auto it = tables.blocks.find(ref.block->name.toUpper()); it != tables.blocks.end())
                    ref.block = it->second;
        }
        changes.push_back({m_nextId++, nullptr, copy});
    }
    commit(std::move(changes), tables, description);
    return count;
}

bool Document::detachXref(const QString& name, const QString& description)
{
    const QString key = name.toUpper();
    const auto it = m_tables.blocks.find(key);
    if (it == m_tables.blocks.end() || !it->second->isXref())
        return false;
    DocTables tables = m_tables;
    tables.blocks.erase(key);
    const QString prefix = it->second->name + QLatin1Char('|');
    std::erase_if(tables.layers, [&](const Layer& l) { return l.name.startsWith(prefix, Qt::CaseInsensitive); });
    if (tables.currentLayer.startsWith(prefix, Qt::CaseInsensitive))
        tables.currentLayer = QStringLiteral("0");
    std::vector<EntityChange> changes;
    for (const auto& [id, e] : m_entities)
        if (e->type() == EntityType::BlockReference) {
            const auto& ref = static_cast<const BlockReference&>(*e);
            if (ref.block && sameName(ref.block->name, name))
                changes.push_back({id, e, nullptr});
        }
    // Inserções dentro de outros blocos também saem.
    for (auto& [k, d] : tables.blocks) {
        auto copy = std::make_shared<BlockDefinition>(*d);
        const auto before = copy->entities.size();
        std::erase_if(copy->entities, [&](const EntityPtr& e) {
            return e->type() == EntityType::BlockReference && static_cast<const BlockReference&>(*e).block
                   && sameName(static_cast<const BlockReference&>(*e).block->name, name);
        });
        if (copy->entities.size() != before)
            d = copy;
    }
    std::vector<EntityChange> rebinds;
    rewriteAll(tables, nullptr, rebinds);
    for (EntityChange& c : rebinds)
        if (std::none_of(changes.begin(), changes.end(), [&](const EntityChange& x) { return x.id == c.id; }))
            changes.push_back(std::move(c));
    commit(std::move(changes), tables, description);
    return true;
}

bool Document::bindXref(const QString& name, bool insert, const QString& description)
{
    const QString key = name.toUpper();
    const auto it = m_tables.blocks.find(key);
    if (it == m_tables.blocks.end() || !it->second->isXref() || !it->second->xrefLoaded)
        return false;
    DocTables tables = m_tables;
    const QString xname = it->second->name;
    const QString prefix = xname + QLatin1Char('|');
    // Nome novo de um layer ou bloco que veio da referência.
    auto rename = [&](const QString& n) -> QString {
        if (!n.startsWith(prefix, Qt::CaseInsensitive))
            return n;
        const QString base = n.mid(prefix.size());
        return insert ? base : xname + QStringLiteral("$0$") + base;
    };
    // Layers.
    std::vector<Layer> layers;
    for (const Layer& l : tables.layers) {
        if (!l.name.startsWith(prefix, Qt::CaseInsensitive)) {
            layers.push_back(l);
            continue;
        }
        Layer copy = l;
        copy.name = rename(l.name);
        if (std::none_of(layers.begin(), layers.end(), [&](const Layer& x) { return x.name.compare(copy.name, Qt::CaseInsensitive) == 0; })
            && std::none_of(tables.layers.begin(), tables.layers.end(), [&](const Layer& x) { return x.name.compare(copy.name, Qt::CaseInsensitive) == 0; }))
            layers.push_back(copy);
    }
    tables.layers = layers;
    if (tables.currentLayer.startsWith(prefix, Qt::CaseInsensitive))
        tables.currentLayer = rename(tables.currentLayer);
    // Blocos de dentro da referência viram blocos do desenho.
    std::map<const BlockDefinition*, std::shared_ptr<BlockDefinition>> memo;
    std::function<EntityPtr(const Entity&)> mapEntity;
    std::function<BlockDefPtr(const BlockDefPtr&)> mapDef = [&](const BlockDefPtr& src) -> BlockDefPtr {
        if (!src || !src->name.startsWith(prefix, Qt::CaseInsensitive))
            return src;
        if (const auto m = memo.find(src.get()); m != memo.end())
            return m->second;
        QString newName = rename(src->name);
        if (const auto existing = tables.blocks.find(newName.toUpper()); existing != tables.blocks.end() && insert)
            return existing->second; // INSERT: um bloco com o mesmo nome no desenho prevalece
        auto copy = std::make_shared<BlockDefinition>(*src);
        copy->name = newName;
        memo[src.get()] = copy;
        for (EntityPtr& child : copy->entities)
            child = mapEntity(*child);
        tables.blocks[newName.toUpper()] = copy;
        return copy;
    };
    mapEntity = [&](const Entity& e) -> EntityPtr {
        std::shared_ptr<Entity> c = e.clone();
        c->props.layer = rename(c->props.layer);
        if (c->type() == EntityType::BlockReference) {
            auto& ref = static_cast<BlockReference&>(*c);
            ref.block = mapDef(ref.block);
        }
        return c;
    };
    auto bound = std::make_shared<BlockDefinition>(*it->second);
    bound->xrefPath.clear();
    bound->xrefOverlay = false;
    bound->xrefLoaded = false;
    for (EntityPtr& child : bound->entities)
        child = mapEntity(*child);
    tables.blocks[key] = bound;
    std::vector<EntityChange> changes;
    rewriteAll(tables, nullptr, changes);
    commit(std::move(changes), tables, description);
    return true;
}

bool Document::isBlockUsed(const QString& name) const
{
    // Origem de uma matriz associativa (ARRAYPATH): usada pela matriz.
    const QString srcTag = QStringLiteral(";src=") + name + QLatin1Char(';');
    for (const auto& [id, e] : m_entities)
        if (e->xinfo.startsWith(QLatin1String("AP;")) && e->xinfo.contains(srcTag, Qt::CaseInsensitive))
            return true;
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
            const QString srcTag = QStringLiteral(";src=") + name + QLatin1Char(';');
            for (const auto& [id, e] : m_entities) {
                // Origem de uma matriz associativa (ARRAYPATH).
                if (e->xinfo.startsWith(QLatin1String("AP;")) && e->xinfo.contains(srcTag, Qt::CaseInsensitive))
                    used = true;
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
    m_drawDirty = true;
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
    units::setCurrent(m_tables.units);
    // A viewport ativa ou o layout aberto podem ter sumido (desfazer).
    if (m_activeViewport && !m_entities.count(m_activeViewport))
        m_activeViewport = 0;
    if (m_space != 0 && !layoutDef(m_space)) {
        m_space = 0;
        m_activeViewport = 0;
        emit spaceChanged();
    }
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
    endUndoGroup();
    if (m_blockEditing) {
        m_blockEditing = false;
        m_editorStack->clear();
    }
    m_undoStack->clear();
    m_entities.clear();
    m_selection.clear();
    m_nextId = 1;
    m_drawKey.clear();
    m_drawDirty = true;
    m_space = 0;
    m_activeViewport = 0;
    if (tables.layouts.empty())
        tables.layouts.push_back(LayoutDef());
    if (!std::any_of(tables.layers.begin(), tables.layers.end(),
                     [](const Layer& l) { return l.name == QLatin1String("0"); })) {
        Layer zero;
        zero.name = QStringLiteral("0");
        tables.layers.insert(tables.layers.begin(), zero);
    }
    if (!std::any_of(tables.layers.begin(), tables.layers.end(),
                     [&](const Layer& l) { return l.name.compare(tables.currentLayer, Qt::CaseInsensitive) == 0; }))
        tables.currentLayer = QStringLiteral("0");
    if (!std::any_of(tables.textStyles.begin(), tables.textStyles.end(),
                     [](const TextStyle& t) { return t.name.compare(QLatin1String("Standard"), Qt::CaseInsensitive) == 0; }))
        tables.textStyles.insert(tables.textStyles.begin(), TextStyle());
    if (!std::any_of(tables.textStyles.begin(), tables.textStyles.end(),
                     [&](const TextStyle& t) { return t.name.compare(tables.currentTextStyle, Qt::CaseInsensitive) == 0; }))
        tables.currentTextStyle = tables.textStyles.front().name;
    m_tables = std::move(tables);
    units::setCurrent(m_tables.units);
    for (const EntityPtr& e : entities)
        if (e)
            m_entities.emplace(m_nextId++, e);
    m_ltscale = ltscale > 0.0 ? ltscale : 1.0;
    m_currentProps = EntityProps();
    m_currentProps.layer = m_tables.currentLayer;
    emit currentPropsChanged();
    emit selectionChanged();
    emit spaceChanged();
    notifyChanged(true);
}

void Document::clear()
{
    load(DocTables(), {}, 1.0);
}

void Document::endUndoGroup()
{
    m_groupWanted = false;
    if (m_groupOpen) {
        m_groupOpen = false;
        undoStack()->endMacro();
    }
}

// ---------------------------------------------------------------- Editor de blocos

bool Document::openBlockEditor(const QString& name, double textHeight, QString* error)
{
    if (m_blockEditing) {
        if (error)
            *error = tr("The Block Editor is already open.");
        return false;
    }
    if (!isValidName(name)) {
        if (error)
            *error = tr("Invalid block name.");
        return false;
    }
    endUndoGroup();
    const BlockDefPtr def = block(name);
    m_activeViewport = 0;
    m_space = 0;
    m_selection.clear();
    m_blockEditing = true;
    m_blockEditName = def ? def->name : name;
    m_blockEditBase = def ? def->base : WorldPoint{};
    m_blockEditTextHeight = textHeight > 0 ? textHeight : 1.0;
    m_blockEditState = 0;
    m_editorStack->clear();

    if (def) {
        // Objetos do bloco no espaço do editor (fora do desfazer).
        std::vector<quint64> ids;
        for (const EntityPtr& e : def->entities) {
            auto copy = e->clone();
            copy->space = kBlockEditorSpace;
            const quint64 id = m_nextId++;
            m_entities[id] = copy;
            ids.push_back(id);
        }
        auto toIds = [&](const std::vector<int>& indexes) {
            std::vector<quint64> out;
            for (int i : indexes)
                if (i >= 0 && i < int(ids.size()))
                    out.push_back(ids[size_t(i)]);
            return out;
        };
        for (const BlockParameter& p : def->parameters) {
            auto pe = std::make_shared<BlockParameterEntity>(p);
            pe->space = kBlockEditorSpace;
            pe->textHeight = m_blockEditTextHeight;
            pe->props.color = Color::fromIndex(4);
            for (const auto& h : p.hidden)
                pe->hiddenIds.push_back(toIds(h));
            pe->param.hidden.clear();
            m_entities[m_nextId++] = pe;
        }
        for (const BlockAction& a : def->actions) {
            auto ae = std::make_shared<BlockActionEntity>(a);
            ae->space = kBlockEditorSpace;
            ae->textHeight = m_blockEditTextHeight;
            ae->props.color = Color::fromIndex(6);
            ae->selection = toIds(a.entities);
            ae->action.entities.clear();
            m_entities[m_nextId++] = ae;
        }
    }
    emit spaceChanged();
    notifyChanged(true);
    emit selectionChanged();
    return true;
}

void Document::setBlockEditorBase(const WorldPoint& p)
{
    if (!m_blockEditing)
        return;
    m_blockEditBase = p;
    emit changed();
}

quint64 Document::visibilityParameterId() const
{
    for (const auto& [id, e] : m_entities)
        if (e->space == kBlockEditorSpace && e->type() == EntityType::BlockParameter
            && static_cast<const BlockParameterEntity&>(*e).param.kind == BlockParameter::Kind::Visibility)
            return id;
    return 0;
}

void Document::setBlockEditorState(int state)
{
    m_blockEditState = std::max(0, state);
    emit changed();
}

std::set<quint64> Document::blockEditorHidden() const
{
    std::set<quint64> out;
    const quint64 vis = visibilityParameterId();
    if (!vis)
        return out;
    const auto& pe = static_cast<const BlockParameterEntity&>(*entity(vis));
    if (m_blockEditState < int(pe.hiddenIds.size()))
        out.insert(pe.hiddenIds[size_t(m_blockEditState)].begin(), pe.hiddenIds[size_t(m_blockEditState)].end());
    return out;
}

BlockDefinition Document::blockEditorDefinition(const QString& name) const
{
    BlockDefinition def;
    def.name = name;
    def.base = m_blockEditBase;
    if (const BlockDefPtr old = block(name))
        def.description = old->description;
    std::map<quint64, int> index;
    std::vector<const BlockParameterEntity*> params;
    std::vector<const BlockActionEntity*> actions;
    for (const auto& [id, e] : m_entities) {
        if (e->space != kBlockEditorSpace)
            continue;
        if (e->type() == EntityType::BlockParameter) {
            params.push_back(static_cast<const BlockParameterEntity*>(e.get()));
        } else if (e->type() == EntityType::BlockAction) {
            actions.push_back(static_cast<const BlockActionEntity*>(e.get()));
        } else {
            auto copy = e->clone();
            copy->space = 0;
            index[id] = int(def.entities.size());
            def.entities.push_back(copy);
        }
    }
    auto toIndexes = [&](const std::vector<quint64>& ids) {
        std::vector<int> out;
        for (quint64 id : ids)
            if (const auto it = index.find(id); it != index.end())
                out.push_back(it->second);
        return out;
    };
    for (const BlockParameterEntity* pe : params) {
        BlockParameter p = pe->param;
        p.hidden.clear();
        if (p.kind == BlockParameter::Kind::Visibility) {
            for (int s = 0; s < p.states.size(); ++s)
                p.hidden.push_back(s < int(pe->hiddenIds.size()) ? toIndexes(pe->hiddenIds[size_t(s)]) : std::vector<int>());
        }
        def.parameters.push_back(p);
    }
    for (const BlockActionEntity* ae : actions) {
        if (!def.parameter(ae->action.parameter))
            continue; // o parâmetro foi apagado
        BlockAction a = ae->action;
        a.entities = toIndexes(ae->selection);
        if (a.entities.empty())
            continue;
        def.actions.push_back(a);
    }
    return def;
}

bool Document::saveBlockEditor(const QString& name, QString* error)
{
    if (!m_blockEditing)
        return false;
    if (!isValidName(name)) {
        if (error)
            *error = tr("Invalid block name.");
        return false;
    }
    endUndoGroup();
    const BlockDefinition def = blockEditorDefinition(name);
    if (def.entities.empty()) {
        if (error)
            *error = tr("The block has no objects.");
        return false;
    }
    if (def.uses(name)) {
        if (error)
            *error = tr("A block cannot contain itself.");
        return false;
    }
    // A redefinição vai para o desfazer do desenho.
    m_blockEditing = false;
    defineBlock(def, {}, false, tr("Save block %1").arg(name));
    m_blockEditing = true;
    m_blockEditName = def.name;
    m_editorStack->setClean();
    return true;
}

void Document::closeBlockEditor()
{
    if (!m_blockEditing)
        return;
    endUndoGroup();
    for (auto it = m_entities.begin(); it != m_entities.end();)
        it = it->second->space == kBlockEditorSpace ? m_entities.erase(it) : std::next(it);
    m_selection.clear();
    m_blockEditing = false;
    m_editorStack->clear();
    emit spaceChanged();
    notifyChanged(true);
    emit selectionChanged();
}

bool Document::setConstraints(std::vector<gc::Constraint> list, std::vector<gc::UserParam> params,
                              const QString& description, QString* error, const std::set<quint64>& drivers)
{
    if (!gc::evaluate(list, params, error))
        return false;
    std::optional<DocTables> tables = m_tables;
    tables->constraints = std::move(list);
    tables->userParams = std::move(params);
    std::vector<EntityChange> changes;
    m_constraintDrivers = drivers;
    const bool ok = enforceConstraints(changes, tables);
    m_constraintDrivers.clear();
    if (!ok) {
        if (error)
            *error = tr("The constraints cannot all be satisfied (over-constrained or conflicting).");
        return false;
    }
    m_constraintsBusy = true;
    commit(std::move(changes), std::move(tables), description);
    m_constraintsBusy = false;
    return true;
}

bool Document::enforceConstraints(std::vector<EntityChange>& changes, std::optional<DocTables>& newTables)
{
    const std::vector<gc::Constraint>& current = newTables ? newTables->constraints : m_tables.constraints;
    if (current.empty())
        return true;
    std::map<quint64, size_t> changed;
    for (size_t i = 0; i < changes.size(); ++i)
        changed[changes[i].id] = i;
    auto get = [&](quint64 id) -> EntityPtr {
        const auto it = changed.find(id);
        return it != changed.end() ? changes[it->second].after : entity(id);
    };
    auto isNew = [&](const gc::Constraint& c) {
        return newTables && std::find(m_tables.constraints.begin(), m_tables.constraints.end(), c) == m_tables.constraints.end();
    };
    std::vector<gc::Constraint> kept;
    std::set<quint64> dirty;
    bool dropped = false;
    for (const gc::Constraint& c : current) {
        const std::set<quint64> ids = gc::entityIds(c);
        const bool touched = std::any_of(ids.begin(), ids.end(), [&](quint64 id) { return changed.count(id) > 0; });
        const bool fresh = isNew(c);
        if ((touched || fresh) && !gc::valid(c, get)) {
            dropped = true; // objeto apagado ou que mudou de forma: a restrição sai
            continue;
        }
        kept.push_back(c);
        if (fresh)
            dirty.insert(ids.begin(), ids.end());
        for (quint64 id : ids)
            if (changed.count(id))
                dirty.insert(id);
    }
    bool ok = true;
    if (!dirty.empty()) {
        // O que acabou de ser mexido fica onde o usuário pôs; o resto se ajusta.
        std::map<quint64, std::vector<double>> before, after;
        for (const auto& [id, i] : changed)
            if (changes[i].before && changes[i].after && gc::supported(*changes[i].before) && gc::supported(*changes[i].after)) {
                before[id] = gc::variables(*changes[i].before);
                after[id] = gc::variables(*changes[i].after);
            }
        // Primeiro com o que mudou preso; se não dá, só "pesado".
        double edited = 1e12;
        auto weight = [&](quint64 id, int k) {
            const auto b = before.find(id);
            if (b != before.end()) {
                const std::vector<double>& a = after[id];
                if (b->second.size() != a.size())
                    return edited;
                if (size_t(k) < a.size() && std::abs(a[k] - b->second[k]) > 1e-12)
                    return edited;
            }
            return m_constraintDrivers.count(id) ? 1e4 : 1.0;
        };
        const std::vector<gc::Constraint> comp = gc::component(kept, dirty);
        gc::SolveResult res = gc::solve(comp, get, weight);
        if (!res.ok && !before.empty()) {
            edited = 1e6;
            res = gc::solve(comp, get, weight);
        }
        ok = res.ok;
        for (const auto& [id, e] : res.changed) {
            if (const auto it = changed.find(id); it != changed.end()) {
                if (changes[it->second].after)
                    changes[it->second].after = e;
            } else if (const EntityPtr old = entity(id)) {
                changes.push_back({id, old, e});
            }
        }
    }
    if (dropped) {
        if (!newTables)
            newTables = m_tables;
        newTables->constraints = kept;
    }
    return ok;
}

void Document::updateAssociativeHatches(std::vector<EntityChange>& changes) const
{
    std::map<quint64, const EntityChange*> changed;
    for (const EntityChange& c : changes)
        changed[c.id] = &c;
    std::vector<EntityChange> extra;
    for (const auto& [id, e] : m_entities) {
        if (e->type() != EntityType::Hatch || changed.count(id))
            continue;
        const auto& h = static_cast<const HatchEntity&>(*e);
        if (!h.associative || h.boundaryIds.empty())
            continue;
        bool touched = false;
        std::vector<std::shared_ptr<const Entity>> before;
        for (quint64 b : h.boundaryIds) {
            const auto it = changed.find(b);
            touched = touched || it != changed.end();
            before.push_back(it != changed.end() ? it->second->before : entity(b));
        }
        if (!touched)
            continue;
        auto copy = std::static_pointer_cast<HatchEntity>(h.clone());
        auto lookup = [&](quint64 b) -> std::shared_ptr<const Entity> {
            const auto it = changed.find(b);
            return it != changed.end() ? it->second->after : entity(b);
        };
        if (!rebuildHatchBoundary(*copy, lookup, before)) {
            // Contorno apagado ou aberto: a hachura fica como está e deixa de ser associativa.
            copy = std::static_pointer_cast<HatchEntity>(h.clone());
            copy->associative = false;
            copy->boundaryIds.clear();
            copy->seeds.clear();
        }
        extra.push_back({id, e, copy});
    }
    for (EntityChange& c : extra)
        changes.push_back(std::move(c));
}

bool Document::deleteLayouts(const std::vector<int>& ids)
{
    std::set<int> gone;
    for (int id : ids)
        if (layoutDef(id))
            gone.insert(id);
    if (gone.empty() || gone.size() >= m_tables.layouts.size())
        return false;
    DocTables t = m_tables;
    t.layouts.erase(std::remove_if(t.layouts.begin(), t.layouts.end(), [&](const LayoutDef& l) { return gone.count(l.id) > 0; }),
                    t.layouts.end());
    std::vector<EntityChange> changes;
    for (const auto& [eid, e] : m_entities)
        if (gone.count(e->space))
            changes.push_back({eid, e, nullptr});
    if (gone.count(m_space))
        setCurrentSpace(0);
    commit(std::move(changes), t, tr("Delete Layout"));
    return true;
}

bool Document::moveLayout(int id, int index)
{
    DocTables t = m_tables;
    const auto it = std::find_if(t.layouts.begin(), t.layouts.end(), [id](const LayoutDef& l) { return l.id == id; });
    if (it == t.layouts.end())
        return false;
    const LayoutDef def = *it;
    const int from = int(it - t.layouts.begin());
    t.layouts.erase(it);
    index = std::clamp(index, 0, int(t.layouts.size()));
    if (index == from)
        return true;
    t.layouts.insert(t.layouts.begin() + index, def);
    commit({}, t, tr("Move Layout"));
    return true;
}

int Document::copyLayout(int id, int index)
{
    const LayoutDef* src = layoutDef(id);
    if (!src)
        return 0;
    DocTables t = m_tables;
    int newId = 1;
    for (const LayoutDef& l : t.layouts)
        newId = std::max(newId, l.id + 1);
    LayoutDef def = *src;
    def.id = newId;
    // Nome: "Layout1 (2)", "Layout1 (3)"...
    int n = 2;
    while (layoutByName(QStringLiteral("%1 (%2)").arg(src->name).arg(n)))
        ++n;
    def.name = QStringLiteral("%1 (%2)").arg(src->name).arg(n);
    def.initialized = true;
    if (index < 0 || index > int(t.layouts.size()))
        index = int(t.layouts.size());
    t.layouts.insert(t.layouts.begin() + index, def);
    std::vector<EntityChange> changes;
    for (const auto& [eid, e] : m_entities)
        if (e->space == id) {
            auto copy = e->clone();
            copy->space = newId;
            changes.push_back({m_nextId++, nullptr, copy});
        }
    commit(std::move(changes), t, tr("Copy Layout"));
    return newId;
}

// ---------------------------------------------------------------- RENAME

QStringList Document::namedObjects(NamedKind kind) const
{
    QStringList out;
    switch (kind) {
    case NamedKind::Block:
        for (const auto& [key, def] : m_tables.blocks)
            if (def && !def->name.startsWith(QLatin1Char('*')) && !def->name.contains(QLatin1Char('|')))
                out << def->name;
        break;
    case NamedKind::DimStyle:
        for (const DimStyle& d : m_tables.dimStyles)
            out << d.name;
        break;
    case NamedKind::Layer:
        for (const Layer& l : m_tables.layers)
            if (!l.name.contains(QLatin1Char('|')))
                out << l.name;
        break;
    case NamedKind::MLeaderStyle:
        for (const MLeaderStyle& d : m_tables.mleaderStyles)
            out << d.name;
        break;
    case NamedKind::TableStyle:
        for (const TableStyle& d : m_tables.tableStyles)
            out << d.name;
        break;
    case NamedKind::TextStyle:
        for (const TextStyle& d : m_tables.textStyles)
            out << d.name;
        break;
    }
    out.sort(Qt::CaseInsensitive);
    return out;
}

bool Document::renameNamed(NamedKind kind, const QString& oldName, const QString& newNameIn, const QString& description,
                           QString* error)
{
    auto fail = [&](const QString& text) {
        if (error)
            *error = text;
        return false;
    };
    if (error)
        error->clear();
    const QString newName = newNameIn.trimmed();
    QString old;
    for (const QString& n : namedObjects(kind))
        if (sameName(n, oldName))
            old = n;
    if (old.isEmpty())
        return fail(tr("\"%1\" not found.").arg(oldName));
    if (!isValidName(newName))
        return fail(tr("Invalid name: \"%1\".").arg(newName));
    if (old == newName)
        return true;
    if (!sameName(old, newName))
        for (const QString& n : namedObjects(kind))
            if (sameName(n, newName))
                return fail(tr("\"%1\" already exists.").arg(newName));

    switch (kind) {
    case NamedKind::Layer: {
        if (old == QLatin1String("0") || sameName(old, QStringLiteral("Defpoints")))
            return fail(tr("Layer \"%1\" cannot be renamed.").arg(old));
        std::vector<Layer> layers = m_tables.layers;
        for (Layer& l : layers)
            if (l.name == old)
                l.name = newName;
        const QString current = sameName(m_tables.currentLayer, old) ? newName : m_tables.currentLayer;
        return setLayers(layers, current, {{old, newName}}, description) || fail(tr("Could not rename \"%1\".").arg(old));
    }
    case NamedKind::DimStyle: {
        std::vector<DimStyle> styles = m_tables.dimStyles;
        for (DimStyle& d : styles)
            if (d.name == old)
                d.name = newName;
        const QString current = sameName(m_tables.currentDimStyle, old) ? newName : m_tables.currentDimStyle;
        return setDimStyles(styles, current, {{old, newName}}, description) || fail(tr("Could not rename \"%1\".").arg(old));
    }
    default:
        break;
    }

    DocTables tables = m_tables;
    std::function<std::shared_ptr<Entity>(const Entity&)> rewrite;
    if (kind == NamedKind::TextStyle) {
        for (TextStyle& t : tables.textStyles)
            if (t.name == old)
                t.name = newName;
        if (sameName(tables.currentTextStyle, old))
            tables.currentTextStyle = newName;
        auto fix = [&](QString& n) {
            if (sameName(n, old)) {
                n = newName;
                return true;
            }
            return false;
        };
        for (DimStyle& d : tables.dimStyles)
            fix(d.textStyle);
        for (MLeaderStyle& d : tables.mleaderStyles)
            fix(d.textStyle);
        for (TableStyle& d : tables.tableStyles) {
            fix(d.data.textStyle);
            fix(d.header.textStyle);
            fix(d.title.textStyle);
        }
        rewrite = [&](const Entity& e) -> std::shared_ptr<Entity> {
            auto copy = e.clone();
            bool changed = false;
            switch (e.type()) {
            case EntityType::Text: changed = fix(static_cast<TextEntity&>(*copy).style); break;
            case EntityType::Dimension: changed = fix(static_cast<DimensionEntity&>(*copy).style.textStyle); break;
            case EntityType::MLeader: changed = fix(static_cast<MLeaderEntity&>(*copy).style.textStyle); break;
            case EntityType::Table: {
                TableStyle& st = static_cast<TableEntity&>(*copy).style;
                changed = fix(st.data.textStyle) | fix(st.header.textStyle) | fix(st.title.textStyle);
                break;
            }
            default: break;
            }
            return changed ? copy : nullptr;
        };
    } else if (kind == NamedKind::MLeaderStyle) {
        for (MLeaderStyle& d : tables.mleaderStyles)
            if (d.name == old)
                d.name = newName;
        if (sameName(tables.currentMLeaderStyle, old))
            tables.currentMLeaderStyle = newName;
        rewrite = [&](const Entity& e) -> std::shared_ptr<Entity> {
            if (e.type() != EntityType::MLeader || !sameName(static_cast<const MLeaderEntity&>(e).style.name, old))
                return nullptr;
            auto copy = std::static_pointer_cast<MLeaderEntity>(e.clone());
            copy->style.name = newName;
            return copy;
        };
    } else if (kind == NamedKind::TableStyle) {
        for (TableStyle& d : tables.tableStyles)
            if (d.name == old)
                d.name = newName;
        if (sameName(tables.currentTableStyle, old))
            tables.currentTableStyle = newName;
        rewrite = [&](const Entity& e) -> std::shared_ptr<Entity> {
            if (e.type() != EntityType::Table || !sameName(static_cast<const TableEntity&>(e).style.name, old))
                return nullptr;
            auto copy = std::static_pointer_cast<TableEntity>(e.clone());
            copy->style.name = newName;
            return copy;
        };
    } else { // Block
        const auto it = tables.blocks.find(old.toUpper());
        if (it == tables.blocks.end())
            return fail(tr("\"%1\" not found.").arg(oldName));
        auto def = std::make_shared<BlockDefinition>(*it->second);
        def->name = newName;
        tables.blocks.erase(it);
        const BlockDefPtr renamed = def;
        tables.blocks[newName.toUpper()] = renamed;
        for (MLeaderStyle& d : tables.mleaderStyles)
            if (sameName(d.blockName, old))
                d.blockName = newName;
        rewrite = [&](const Entity& e) -> std::shared_ptr<Entity> {
            if (e.type() == EntityType::BlockReference) {
                const auto& ref = static_cast<const BlockReference&>(e);
                if (!ref.block || !sameName(ref.block->name, old))
                    return nullptr;
                auto copy = std::static_pointer_cast<BlockReference>(e.clone());
                copy->block = renamed;
                return copy;
            }
            if (e.type() == EntityType::MLeader) {
                const auto& ml = static_cast<const MLeaderEntity&>(e);
                const bool usesBlock = (ml.block && sameName(ml.block->name, old)) || sameName(ml.style.blockName, old);
                if (!usesBlock)
                    return nullptr;
                auto copy = std::static_pointer_cast<MLeaderEntity>(e.clone());
                if (sameName(copy->style.blockName, old))
                    copy->style.blockName = newName;
                if (copy->block && sameName(copy->block->name, old))
                    copy->block = renamed;
                return copy;
            }
            return nullptr;
        };
    }
    std::vector<EntityChange> changes;
    rewriteAll(tables, rewrite, changes);
    commit(std::move(changes), tables, description);
    return true;
}

// ---------------------------------------------------------------- ordem de desenho

double Document::drawKey(quint64 id) const
{
    const auto k = m_drawKey.find(id);
    return k == m_drawKey.end() ? double(id) : k->second;
}

const std::vector<const Document::EntityItem*>& Document::drawOrdered() const
{
    if (m_drawDirty) {
        m_drawOrdered.clear();
        m_drawOrdered.reserve(m_entities.size());
        for (const auto& item : m_entities)
            m_drawOrdered.push_back(&item);
        if (!m_drawKey.empty())
            std::stable_sort(m_drawOrdered.begin(), m_drawOrdered.end(),
                             [this](const EntityItem* a, const EntityItem* b) { return drawKey(a->first) < drawKey(b->first); });
        m_drawDirty = false;
    }
    return m_drawOrdered;
}

void Document::applyDrawKeys(const std::map<quint64, double>& keys)
{
    m_drawKey = keys;
    m_drawDirty = true;
    notifyChanged(false);
}

bool Document::setDrawOrder(int option, std::vector<quint64> ids, quint64 reference, const QString& description)
{
    ids.erase(std::remove_if(ids.begin(), ids.end(), [&](quint64 id) { return !m_entities.count(id) || id == reference; }),
              ids.end());
    if (ids.empty() || ((option == 0 || option == 1) && !m_entities.count(reference)))
        return false;
    // Mantém a ordem atual entre os escolhidos.
    std::sort(ids.begin(), ids.end(), [&](quint64 a, quint64 b) { return drawKey(a) < drawKey(b); });
    const std::set<quint64> chosen(ids.begin(), ids.end());
    // Chaves dos outros objetos, em ordem.
    std::vector<double> others;
    for (const auto& [id, e] : m_entities)
        if (!chosen.count(id))
            others.push_back(drawKey(id));
    std::sort(others.begin(), others.end());
    double lo = 0.0, hi = 0.0;
    if (option == 2) {
        lo = others.empty() ? 0.0 : others.back();
        hi = std::floor(lo) + double(ids.size()) + 1.0;
    } else if (option == 3) {
        hi = others.empty() ? 0.0 : others.front();
        lo = std::ceil(hi) - double(ids.size()) - 1.0;
    } else {
        const double ref = drawKey(reference);
        const auto it = std::lower_bound(others.begin(), others.end(), ref);
        if (option == 0) {
            lo = ref;
            hi = (it != others.end() && it + 1 != others.end()) ? *(it + 1) : std::floor(ref) + double(ids.size()) + 1.0;
        } else {
            hi = ref;
            lo = it != others.begin() ? *(it - 1) : std::ceil(ref) - double(ids.size()) - 1.0;
        }
    }
    std::map<quint64, double> keys = m_drawKey;
    const double step = (hi - lo) / double(ids.size() + 1);
    for (size_t k = 0; k < ids.size(); ++k)
        keys[ids[k]] = lo + step * double(k + 1);
    // Espaço ficou pequeno demais entre chaves vizinhas: renumera todos (mesma ordem).
    if (step < 1e-6) {
        std::vector<std::pair<double, quint64>> all;
        for (const auto& [id, e] : m_entities)
            all.push_back({keys.count(id) ? keys[id] : double(id), id});
        std::sort(all.begin(), all.end());
        keys.clear();
        for (size_t k = 0; k < all.size(); ++k)
            if (all[k].second != quint64(k + 1))
                keys[all[k].second] = double(k + 1);
        m_nextId = std::max<quint64>(m_nextId, all.size() + 1);
    }
    // Chaves iguais ao próprio id não precisam ficar guardadas.
    for (auto it = keys.begin(); it != keys.end();)
        it = (it->second == double(it->first)) ? keys.erase(it) : std::next(it);
    // Objetos novos sempre por cima: os próximos ids passam da maior chave.
    for (const auto& [id, key] : keys)
        if (key >= double(m_nextId))
            m_nextId = quint64(std::floor(key)) + 1;
    if (keys == m_drawKey)
        return true;
    if (m_groupWanted && !m_groupOpen) {
        undoStack()->beginMacro(description);
        m_groupOpen = true;
    }
    undoStack()->push(new DrawOrderCommand(this, m_drawKey, std::move(keys), description));
    return true;
}
