#include "ClipboardData.h"
#include "Modeler.h"

#include <QCoreApplication>

namespace clipboard {

Data copy(const Document& doc, const std::vector<quint64>& ids, std::optional<WorldPoint> base)
{
    Document tmp;
    std::vector<EntityPtr> list;
    Box box;
    for (quint64 id : ids) {
        const EntityPtr e = doc.entity(id);
        if (!e)
            continue;
        auto c = e->clone();
        c->space = 0;
        box.add(c->bounds(1.0));
        list.push_back(std::move(c));
    }
    DocTables tables = doc.tables();
    tables.layouts = {LayoutDef()};
    tmp.load(tables, list, doc.linetypeScale());
    Data d;
    d.dxf = writeDxfData(tmp);
    // Sem ponto base escolhido (Ctrl+C): o canto de baixo à esquerda, como no AutoCAD.
    d.base = base ? *base : (box.valid() ? WorldPoint{box.minX, box.minY} : WorldPoint{});
    return d;
}

std::vector<quint64> paste(Document& doc, const Data& data, const WorldPoint& to, bool asBlock, QString* error)
{
    DxfDrawing in;
    if (!readDxfData(data.dxf, in, error) || in.entities.empty()) {
        if (error && error->isEmpty())
            *error = QCoreApplication::translate("Clipboard", "Nothing to paste.");
        return {};
    }
    if (!data.satDxf.isEmpty() || !data.meshDxf.isEmpty()) {
        std::vector<EntityPtr> all = in.entities;
        for (const auto& [name, def] : in.tables.blocks)
            if (def)
                all.insert(all.end(), def->entities.begin(), def->entities.end());
        modeler::attach(all, modeler::readSat(data.satDxf), modeler::readMeshes(data.meshDxf));
    }
    DocTables tables = doc.tables();
    bool tablesChanged = false;
    for (const Layer& l : in.tables.layers)
        if (!doc.layer(l.name)) {
            tables.layers.push_back(l);
            tablesChanged = true;
        }
    for (const auto& [key, def] : in.tables.blocks)
        if (!tables.blocks.count(key)) {
            tables.blocks[key] = def;
            tablesChanged = true;
        }
    const WorldPoint d = to - data.base;
    std::vector<EntityPtr> add;
    if (asBlock) {
        // Bloco novo com nome único (como o A$C... do AutoCAD), base no ponto base.
        auto def = std::make_shared<BlockDefinition>();
        int n = 1;
        do
            def->name = QStringLiteral("A$C%1").arg(n++, 4, 10, QLatin1Char('0'));
        while (tables.blocks.count(def->name.toUpper()));
        def->base = data.base;
        for (const EntityPtr& e : in.entities)
            def->entities.push_back(e);
        tables.blocks[def->name.toUpper()] = def;
        tablesChanged = true;
        auto ref = std::make_shared<BlockReference>(def, to);
        ref->props = doc.currentProps();
        ref->props.layer = doc.currentLayer();
        add.push_back(ref);
    } else {
        for (const EntityPtr& e : in.entities) {
            auto c = e->clone();
            c->move(d.x, d.y);
            add.push_back(std::move(c));
        }
    }
    // Objetos e tabelas numa etapa só de desfazer.
    doc.beginUndoGroup();
    if (tablesChanged)
        doc.commit({}, tables, QCoreApplication::translate("Clipboard", "Paste"));
    std::vector<quint64> ids = doc.addEntities(add, QCoreApplication::translate("Clipboard", "Paste"));
    doc.endUndoGroup();
    doc.select(ids);
    return ids;
}

} // namespace clipboard
