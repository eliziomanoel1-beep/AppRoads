#include "Gis.h"

#include "CivilEntity.h"
#include "Document.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

#include <algorithm>
#include <cmath>
#include <map>

// Ponte entre o GIS e o desenho: feições viram objetos (com os atributos) e objetos viram feições.
namespace gis {

namespace {

const QString kTag = QStringLiteral("OD;"); // xinfo "OD;z<base64>": JSON comprimido
const QString kGroup = QStringLiteral("@parte"); // liga as partes de uma mesma feição

bool sameName(const QString& a, const char* b) { return a.compare(QLatin1String(b), Qt::CaseInsensitive) == 0; }

QString validLayer(QString name)
{
    static const QRegularExpression bad(QStringLiteral("[<>/\\\\\":;?*|,=`\\x00-\\x1f]"));
    name = name.replace(bad, QStringLiteral("_")).trimmed().left(200);
    return name.isEmpty() ? QStringLiteral("0") : name;
}

bool boxesTouch(const Box& a, const Box& b)
{
    return a.minX <= b.maxX && a.maxX >= b.minX && a.minY <= b.maxY && a.maxY >= b.minY;
}

// Junta os segmentos que se emendam em sequências de pontos.
std::vector<std::vector<WorldPoint>> chains(const std::vector<Segment>& segments)
{
    std::vector<std::vector<WorldPoint>> out;
    for (const Segment& s : segments) {
        if (!out.empty() && distance(out.back().back(), s.a) < 1e-9)
            out.back().push_back(s.b);
        else
            out.push_back({s.a, s.b});
    }
    return out;
}

// Curva em pedacinhos com desvio de milímetros, seja qual for o zoom.
constexpr double kExportPixelsPerMeter = 200.0;

struct Shape
{
    Geometry geometry = Geometry::None;
    std::vector<Part> parts;
};

Shape shapeOf(const Entity& e)
{
    Shape s;
    auto line = [&](const std::vector<WorldPoint>& pts, auto z, bool closed) {
        Part p;
        for (size_t i = 0; i < pts.size(); ++i)
            p.points.push_back({pts[i].x, pts[i].y, z(i)});
        while (closed && p.points.size() > 1 && std::hypot(p.points.front().x - p.points.back().x, p.points.front().y - p.points.back().y) < 1e-9)
            p.points.pop_back();
        if (p.points.size() < (closed ? 3u : 2u))
            return;
        s.geometry = closed ? Geometry::Polygon : Geometry::Line;
        s.parts.push_back(std::move(p));
    };
    auto level = [&](size_t) { return e.elevation; };
    auto point = [&](const WorldPoint& p) {
        s.geometry = Geometry::Point;
        s.parts = {Part{{Vertex{p.x, p.y, e.elevation}}}};
    };
    switch (e.type()) {
    case EntityType::Point: point(static_cast<const PointEntity&>(e).position); break;
    case EntityType::Text: point(static_cast<const TextEntity&>(e).position); break;
    case EntityType::BlockReference: point(static_cast<const BlockReference&>(e).position); break;
    case EntityType::Line: {
        const auto& l = static_cast<const LineEntity&>(e);
        line({l.start, l.end}, [&](size_t i) { return i ? l.endZ : l.elevation; }, false);
        break;
    }
    case EntityType::Polyline: {
        const auto& pl = static_cast<const PolylineEntity&>(e);
        if (pl.hasArcs()) {
            const PolylineEntity flat = pl.flattened();
            line(flat.points, level, flat.closed);
        } else {
            line(pl.points, [&](size_t i) { return pl.vertexZ(i); }, pl.closed);
        }
        break;
    }
    case EntityType::Circle:
    case EntityType::Arc:
    case EntityType::Ellipse:
    case EntityType::Spline: {
        std::vector<Segment> segments;
        e.segments(segments, kExportPixelsPerMeter);
        const bool closed = e.type() == EntityType::Circle || (e.type() == EntityType::Ellipse && static_cast<const EllipseEntity&>(e).isFull())
                            || (e.type() == EntityType::Spline && static_cast<const SplineEntity&>(e).closed);
        for (const auto& c : chains(segments))
            line(c, level, closed);
        break;
    }
    case EntityType::Hatch: {
        const auto& h = static_cast<const HatchEntity&>(e);
        if (h.wipeout)
            break;
        for (const auto& loop : h.loops) {
            line(loop, level, true);
            // Contorno dentro de um número ímpar de outros é furo.
            if (!s.parts.empty() && !loop.empty()) {
                int inside = 0;
                for (const auto& other : h.loops)
                    if (&other != &loop && HatchEntity({other}, QStringLiteral("SOLID"), 1, 0).contains(loop.front()))
                        ++inside;
                s.parts.back().hole = inside % 2 == 1;
            }
        }
        break;
    }
    default: break;
    }
    return s;
}

} // namespace

// ---------------------------------------------------------------- atributos

std::optional<ObjectData> objectData(const Entity& e)
{
    if (!e.xinfo.startsWith(kTag))
        return std::nullopt;
    const QByteArray packed = QByteArray::fromBase64(e.xinfo.mid(kTag.size() + 1).section(QLatin1Char(';'), 0, 0).toLatin1());
    const QJsonObject root = QJsonDocument::fromJson(qUncompress(packed)).object();
    if (root.isEmpty())
        return std::nullopt;
    ObjectData d;
    d.table = root.value(QStringLiteral("t")).toString();
    for (const QJsonValue& v : root.value(QStringLiteral("v")).toArray()) {
        const QJsonArray a = v.toArray();
        d.values.push_back({{a.at(0).toString(), Field::Type(std::clamp(a.at(1).toInt(), 0, 2))}, a.at(2).toString()});
    }
    return d;
}

void setObjectData(Entity& e, const ObjectData& data)
{
    // Outras marcas do objeto (ex.: caminho de matriz, "PK=") ficam.
    QString rest = e.xinfo.startsWith(kTag) ? e.xinfo.section(QLatin1Char(';'), 2) : e.xinfo;
    // O AutoCAD aceita até 16 KB de dados por objeto: textos enormes (descrição de KML) são encurtados.
    QByteArray encoded;
    for (int limit = 4000; limit >= 30; limit /= 2) {
        QJsonArray values;
        for (const auto& [field, value] : data.values)
            values.append(QJsonArray{field.name, int(field.type), value.left(limit)});
        const QByteArray json = QJsonDocument(QJsonObject{{QStringLiteral("t"), data.table}, {QStringLiteral("v"), values}}).toJson(QJsonDocument::Compact);
        encoded = qCompress(json, 9).toBase64();
        if (encoded.size() < 14000)
            break;
    }
    e.xinfo = kTag + QLatin1Char('z') + QString::fromLatin1(encoded) + (rest.isEmpty() ? QString() : QLatin1Char(';') + rest);
}

int guessElevationField(const FeatureSet& set)
{
    static const QRegularExpression pattern(QStringLiteral("^(cota|cotas|elev|elevation|elevacao|elevação|altitude|altimetria|alt|z|height|contour|curva)"),
                                            QRegularExpression::CaseInsensitiveOption);
    for (size_t i = 0; i < set.fields.size(); ++i)
        if (set.fields[i].type != Field::Type::Text && pattern.match(set.fields[i].name).hasMatch()
            && (set.fields[i].name.size() > 1 || set.fields[i].name.compare(QLatin1String("z"), Qt::CaseInsensitive) == 0))
            return int(i);
    return -1;
}

// ---------------------------------------------------------------- GIS -> desenho

ImportResult toEntities(const FeatureSet& set, const ImportOptions& o)
{
    ImportResult out;
    std::map<QString, bool> seen;
    int group = 0;
    auto value = [&](const Feature& f, int field) { return field >= 0 && size_t(field) < f.values.size() ? f.values[size_t(field)] : QString(); };
    for (const Feature& f : set.features) {
        // Coordenadas no sistema do desenho.
        std::vector<Part> parts = f.parts;
        Box box;
        bool finite = true;
        for (Part& p : parts)
            for (Vertex& v : p.points) {
                WorldPoint w{v.x, v.y};
                if (o.target)
                    w = toDrawing(set.crs, *o.target, w);
                finite &= std::isfinite(w.x) && std::isfinite(w.y);
                v.x = w.x;
                v.y = w.y;
                box.add(w);
            }
        if (!finite || parts.empty()) {
            ++out.failed;
            continue;
        }
        if (o.window && !boxesTouch(box, *o.window)) {
            ++out.outside;
            continue;
        }
        ++out.features;
        bool hasElevation = false;
        const double fieldZ = value(f, o.elevationField).replace(QLatin1Char(','), QLatin1Char('.')).toDouble(&hasElevation);
        QString layer = o.layerField >= 0 ? value(f, o.layerField) : o.layer;
        layer = validLayer(layer.trimmed().isEmpty() ? (o.layer.isEmpty() ? set.name : o.layer) : layer);
        if (seen.emplace(layer.toUpper(), true).second)
            out.layers << layer;

        ObjectData data;
        if (o.objectData && !set.fields.empty()) {
            data.table = set.name;
            for (size_t i = 0; i < set.fields.size(); ++i)
                data.values.push_back({set.fields[i], f.values[i]});
        }
        // Feição de várias partes: um número em comum, para voltar a ser uma só ao exportar.
        if (parts.size() > 1) {
            ++group;
            data.table = set.name;
        }
        auto add = [&](std::shared_ptr<Entity> e, bool withData, int part = -1) {
            e->props.layer = layer;
            if (withData && !data.table.isEmpty()) {
                ObjectData d = data;
                if (parts.size() > 1 && part >= 0)
                    d.values.push_back({{kGroup, Field::Type::Text}, QStringLiteral("%1%2").arg(group).arg(parts[size_t(part)].hole ? QStringLiteral("h") : QString())});
                setObjectData(*e, d);
            }
            out.entities.push_back(std::move(e));
        };
        if (o.fillPolygons && f.geometry == Geometry::Polygon) {
            std::vector<std::vector<WorldPoint>> loops;
            for (const Part& p : parts) {
                loops.emplace_back();
                for (const Vertex& v : p.points)
                    loops.back().push_back({v.x, v.y});
            }
            auto h = std::make_shared<HatchEntity>(std::move(loops), QStringLiteral("SOLID"), 1.0, 0.0);
            h->props.transparency = 60;
            if (hasElevation)
                h->elevation = fieldZ;
            add(h, false);
        }
        for (size_t k = 0; k < parts.size(); ++k) {
            const Part& p = parts[k];
            const bool flat = hasElevation || std::all_of(p.points.begin(), p.points.end(), [&](const Vertex& v) { return v.z == p.points.front().z; });
            const double z = hasElevation ? fieldZ : p.points.front().z;
            if (f.geometry == Geometry::Point) {
                auto e = std::make_shared<PointEntity>(WorldPoint{p.points.front().x, p.points.front().y});
                e->elevation = z;
                add(e, true, int(k));
                continue;
            }
            std::vector<WorldPoint> pts;
            pts.reserve(p.points.size());
            for (const Vertex& v : p.points)
                pts.push_back({v.x, v.y});
            bool closed = f.geometry == Geometry::Polygon;
            if (!closed && flat && pts.size() > 3 && pts.front() == pts.back()) {
                pts.pop_back(); // linha que volta ao começo (curva de nível fechada)
                closed = true;
            }
            auto e = std::make_shared<PolylineEntity>(std::move(pts), closed);
            if (flat)
                e->elevation = z;
            else
                for (const Vertex& v : p.points)
                    e->zs.push_back(v.z);
            add(e, true, int(k));
        }
        if (const QString text = value(f, o.labelField).trimmed(); !text.isEmpty()) {
            const Part& p = parts.front();
            WorldPoint at{p.points.front().x, p.points.front().y};
            if (f.geometry == Geometry::Point) {
                at = at + WorldPoint{o.labelHeight * 0.6, o.labelHeight * 0.4};
            } else {
                Box b;
                for (const Vertex& v : p.points)
                    b.add(WorldPoint{v.x, v.y});
                const Vertex& mid = p.points[p.points.size() / 2];
                at = f.geometry == Geometry::Line ? WorldPoint{mid.x, mid.y} : WorldPoint{(b.minX + b.maxX) / 2, (b.minY + b.maxY) / 2};
            }
            auto t = std::make_shared<TextEntity>(at, o.labelHeight, 0.0, text);
            t->elevation = hasElevation ? fieldZ : 0.0;
            add(t, false);
        }
    }
    return out;
}

// ---------------------------------------------------------------- desenho -> GIS

FeatureSet fromDrawing(const Document& doc, const ExportOptions& o)
{
    FeatureSet set;
    if (o.target)
        set.crs = Crs::of(*o.target);
    LayerFilter filter;
    filter.namePattern = o.layers.trimmed().isEmpty() ? QStringLiteral("*") : o.layers;

    std::map<QString, size_t> index; // nome do campo em maiúsculas
    std::map<QString, size_t> grouped; // "tabela|nº da feição" -> feição
    auto put = [&](Feature& f, const Field& field, const QString& value) {
        auto [it, added] = index.try_emplace(field.name.toUpper(), set.fields.size());
        if (added)
            set.fields.push_back(field);
        else if (set.fields[it->second].type != field.type && !value.isEmpty()) // tipos diferentes em tabelas diferentes
            set.fields[it->second].type = field.type == Field::Type::Text || set.fields[it->second].type == Field::Type::Text ? Field::Type::Text : Field::Type::Real;
        if (f.values.size() <= it->second)
            f.values.resize(it->second + 1);
        f.values[it->second] = value;
    };
    const Field layerField{QStringLiteral("LAYER"), Field::Type::Text}, elevationField{QStringLiteral("ELEVATION"), Field::Type::Real},
        textField{QStringLiteral("TEXT"), Field::Type::Text}, blockField{QStringLiteral("BLOCK"), Field::Type::Text},
        nameField{QStringLiteral("CIVIL_NAME"), Field::Type::Text}, kindField{QStringLiteral("CIVIL_TYPE"), Field::Type::Text};

    auto add = [&](const Entity& e, const QString& layer, const Entity* owner) {
        Layer named;
        named.name = layer;
        if (!filter.matches(named))
            return;
        Shape s = shapeOf(e);
        if (s.geometry == Geometry::Polygon && !o.polygons && o.lines) {
            s.geometry = Geometry::Line; // só linhas: o contorno fechado também serve
            for (Part& p : s.parts) {
                p.hole = false;
                p.points.push_back(p.points.front());
            }
        }
        if (s.parts.empty() || (s.geometry == Geometry::Point && !o.points) || (s.geometry == Geometry::Line && !o.lines)
            || (s.geometry == Geometry::Polygon && !o.polygons))
            return;
        for (Part& p : s.parts)
            for (Vertex& v : p.points) {
                set.hasZ |= v.z != 0.0;
                if (o.source && o.target) {
                    const WorldPoint w = geo::transform(*o.source, *o.target, {v.x, v.y});
                    v.x = w.x;
                    v.y = w.y;
                }
            }
        const auto data = objectData(owner ? *owner : e);
        if (data && !owner)
            for (const auto& [field, value] : data->values)
                if (field.name == kGroup) {
                    // Parte de uma feição maior: entra na que já existe.
                    const bool hole = value.endsWith(QLatin1Char('h'));
                    for (Part& p : s.parts)
                        p.hole = hole && s.geometry == Geometry::Polygon;
                    const QString key = data->table + QLatin1Char('|') + (hole ? value.chopped(1) : value);
                    const auto [it, first] = grouped.try_emplace(key, set.features.size());
                    if (!first && set.features[it->second].geometry == s.geometry) {
                        auto& parts = set.features[it->second].parts;
                        parts.insert(parts.end(), s.parts.begin(), s.parts.end());
                        return;
                    }
                }
        Feature f;
        f.geometry = s.geometry;
        f.parts = std::move(s.parts);
        if (o.properties) {
            put(f, layerField, layer);
            if (e.elevation != 0.0 || e.type() == EntityType::Text)
                put(f, elevationField, QString::number(e.elevation, 'g', 12));
            if (e.type() == EntityType::Text)
                put(f, textField, static_cast<const TextEntity&>(e).text);
            if (e.type() == EntityType::BlockReference && static_cast<const BlockReference&>(e).block)
                put(f, blockField, static_cast<const BlockReference&>(e).block->name);
        }
        if (owner) {
            const auto& c = static_cast<const CivilEntity&>(*owner);
            put(f, nameField, c.name);
            put(f, kindField, c.typeName());
        }
        if (o.objectData) {
            if (data)
                for (const auto& [field, value] : data->values)
                    if (field.name != kGroup)
                        put(f, field, value);
            if (e.type() == EntityType::BlockReference)
                for (const AttributeValue& a : static_cast<const BlockReference&>(e).attributes)
                    put(f, {a.tag, Field::Type::Text}, a.value);
        }
        set.features.push_back(std::move(f));
    };
    for (const auto& [id, ptr] : doc.entities()) {
        const Entity& e = *ptr;
        if (e.space != 0 || (o.selectionOnly && !doc.isSelected(id)))
            continue;
        const Layer* l = doc.layer(e.props.layer);
        if (l && !l->visible())
            continue;
        if (e.type() == EntityType::Civil) {
            const auto& c = static_cast<const CivilEntity&>(e);
            if (c.kind == CivilEntity::Kind::Point) {
                // Ponto COGO: um ponto só (sem os traços do símbolo), com a cota e a descrição.
                std::vector<SnapPoint> snaps;
                c.snapPoints(snaps);
                if (snaps.empty() || !o.points)
                    continue;
                PointEntity p(snaps.front().point);
                p.elevation = c.items.front()->type() == EntityType::Point ? c.items.front()->elevation : snaps.front().z;
                const size_t before = set.features.size();
                add(p, e.props.layer, &e);
                if (o.objectData && set.features.size() > before)
                    for (const CivilEntity::Info& i : c.info)
                        put(set.features.back(), {i.label, Field::Type::Text}, i.value);
                continue;
            }
            for (const EntityPtr& part : c.items) {
                const Layer* pl = doc.layer(part->props.layer);
                if (part->type() != EntityType::Text && (!pl || pl->visible()))
                    add(*part, part->props.layer, &e);
            }
            continue;
        }
        add(e, e.props.layer, nullptr);
    }
    for (Feature& f : set.features) {
        f.values.resize(set.fields.size());
        if (f.geometry == Geometry::Polygon)
            orderRings(f.parts);
    }
    return set;
}

} // namespace gis
