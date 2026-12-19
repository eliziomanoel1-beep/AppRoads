#include "Xref.h"

#include "Dxf.h"

#include <QDir>
#include <QFileInfo>
#include <QObject>
#include <functional>
#include <map>

namespace xref {

namespace {
int g_depth = 0; // referências dentro de referências: no máximo alguns níveis
} // namespace

QString resolvePath(const QString& stored, const QString& hostDir)
{
    if (stored.isEmpty())
        return QString();
    const QString path = QDir::fromNativeSeparators(stored);
    if (QFileInfo(path).isAbsolute()) {
        if (QFileInfo::exists(path))
            return path;
    } else if (!hostDir.isEmpty()) {
        const QString rel = QDir::cleanPath(QDir(hostDir).filePath(path));
        if (QFileInfo::exists(rel))
            return rel;
    }
    if (!hostDir.isEmpty()) {
        const QString same = QDir(hostDir).filePath(QFileInfo(path).fileName());
        if (QFileInfo::exists(same))
            return same;
    }
    return QString();
}

QString storedPath(const QString& file, const QString& hostDir, PathType type)
{
    switch (type) {
    case PathType::None:
        return QFileInfo(file).fileName();
    case PathType::Relative:
        if (!hostDir.isEmpty())
            return QDir::toNativeSeparators(QDir(hostDir).relativeFilePath(file));
        break;
    case PathType::Full:
        break;
    }
    return QDir::toNativeSeparators(QFileInfo(file).absoluteFilePath());
}

bool load(BlockDefinition& def, const QString& hostDir, std::vector<Layer>& layers, QString* error)
{
    def.xrefLoaded = false;
    def.entities.clear();
    const QString file = resolvePath(def.xrefPath, hostDir);
    if (file.isEmpty()) {
        if (error)
            *error = QObject::tr("File not found: %1").arg(def.xrefPath);
        return false;
    }
    if (g_depth > 4) {
        if (error)
            *error = QObject::tr("Too many nested references");
        return false;
    }
    DxfDrawing d;
    ++g_depth;
    const bool ok = readDxfFile(file, d, error);
    --g_depth;
    if (!ok)
        return false;

    const QString prefix = def.name + QLatin1Char('|');
    auto layerName = [&](const QString& name) {
        return name == QLatin1String("0") ? name : prefix + name;
    };
    for (const Layer& l : d.tables.layers) {
        if (l.name == QLatin1String("0"))
            continue;
        const QString name = layerName(l.name);
        const bool exists = std::any_of(layers.begin(), layers.end(),
                                        [&](const Layer& x) { return x.name.compare(name, Qt::CaseInsensitive) == 0; });
        if (!exists) { // o que já existe fica como o usuário deixou (VISRETAIN)
            Layer copy = l;
            copy.name = name;
            layers.push_back(copy);
        }
    }

    std::map<const BlockDefinition*, std::shared_ptr<BlockDefinition>> memo;
    std::function<EntityPtr(const Entity&)> mapEntity;
    std::function<BlockDefPtr(const BlockDefPtr&)> mapDef = [&](const BlockDefPtr& src) -> BlockDefPtr {
        if (!src)
            return src;
        if (const auto it = memo.find(src.get()); it != memo.end())
            return it->second;
        auto copy = std::make_shared<BlockDefinition>(*src);
        copy->name = prefix + src->name;
        memo[src.get()] = copy;
        for (EntityPtr& child : copy->entities)
            child = mapEntity(*child);
        return copy;
    };
    mapEntity = [&](const Entity& e) -> EntityPtr {
        std::shared_ptr<Entity> c = e.clone();
        c->props.layer = layerName(c->props.layer);
        if (c->type() == EntityType::BlockReference) {
            auto& ref = static_cast<BlockReference&>(*c);
            ref.block = mapDef(ref.block);
        }
        return c;
    };
    for (const EntityPtr& e : d.entities)
        if (e->space == 0)
            def.entities.push_back(mapEntity(*e));
    def.xrefLoaded = true;
    return true;
}

void resolveAll(DxfDrawing& drawing, const QString& dxfPath)
{
    const QString dir = QFileInfo(dxfPath).absolutePath();
    for (auto& [key, def] : drawing.tables.blocks) {
        if (!def || !def->isXref())
            continue;
        // A definição acabou de ser criada pela leitura e as inserções apontam para ela:
        // preencher no lugar evita ter de religar cada inserção.
        auto& target = const_cast<BlockDefinition&>(*def);
        if (target.xrefOverlay && g_depth > 0)
            continue; // sobreposição (overlay) não aparece dentro de outra referência
        QString error;
        if (!load(target, dir, drawing.tables.layers, &error))
            drawing.warnings << QObject::tr("External reference %1 not loaded: %2").arg(target.name, error);
    }
}

} // namespace xref
