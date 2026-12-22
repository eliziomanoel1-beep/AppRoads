#include "Gis.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>
#include <QtEndian>

#include <cmath>
#include <map>

// GeoPackage (.gpkg): um banco SQLite com as geometrias em WKB. É o formato padrão do QGIS.
namespace gis {

namespace {

QString tr(const char* s) { return QCoreApplication::translate("gis", s); }

bool fail(QString* error, const QString& text)
{
    if (error)
        *error = text;
    return false;
}

// Uma conexão com nome próprio, fechada no fim.
class Connection
{
public:
    explicit Connection(const QString& path, bool readOnly) : m_name(QUuid::createUuid().toString())
    {
        db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_name);
        if (readOnly)
            db.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY"));
        db.setDatabaseName(path);
    }
    ~Connection()
    {
        db.close();
        db = QSqlDatabase();
        QSqlDatabase::removeDatabase(m_name);
    }
    QSqlDatabase db;

private:
    QString m_name;
};

QString quoted(QString name)
{
    return QLatin1Char('"') + name.replace(QLatin1Char('"'), QLatin1String("\"\"")) + QLatin1Char('"');
}

// ---------------------------------------------------------------- WKB

struct WkbReader
{
    const uchar* p;
    qsizetype size;
    qsizetype at = 0;
    bool ok = true;

    bool need(qsizetype n)
    {
        ok = ok && size - at >= n;
        return ok;
    }
    quint32 u32(bool little)
    {
        if (!need(4))
            return 0;
        const quint32 v = little ? qFromLittleEndian<quint32>(p + at) : qFromBigEndian<quint32>(p + at);
        at += 4;
        return v;
    }
    double f64(bool little)
    {
        if (!need(8))
            return 0;
        const double v = little ? qFromLittleEndian<double>(p + at) : qFromBigEndian<double>(p + at);
        at += 8;
        return v;
    }
    Vertex vertex(bool little, bool z, bool m)
    {
        Vertex v;
        v.x = f64(little);
        v.y = f64(little);
        if (z)
            v.z = f64(little);
        if (m)
            f64(little);
        return v;
    }
    std::vector<Vertex> sequence(bool little, bool z, bool m)
    {
        const quint32 n = u32(little);
        std::vector<Vertex> out;
        if (!need(qsizetype(n) * 8 * (2 + int(z) + int(m))))
            return out;
        out.reserve(n);
        for (quint32 i = 0; i < n; ++i)
            out.push_back(vertex(little, z, m));
        return out;
    }
    void geometry(Feature& f, bool& hasZ, int depth = 0)
    {
        if (depth > 8 || !need(5)) {
            ok = false;
            return;
        }
        const bool little = p[at++] == 1;
        quint32 type = u32(little);
        // ISO (1001 = Z, 2001 = M, 3001 = ZM) e EWKB (bits altos).
        bool z = (type & 0x80000000u) != 0, m = (type & 0x40000000u) != 0;
        if (type & 0x20000000u)
            u32(little);
        type &= 0x0FFFFFFFu;
        z |= type / 1000 == 1 || type / 1000 == 3;
        m |= type / 1000 == 2 || type / 1000 == 3;
        type %= 1000;
        hasZ |= z;
        auto set = [&](Geometry g) {
            if (f.geometry != Geometry::None && f.geometry != g)
                ok = false; // coleção com tipos misturados
            f.geometry = g;
        };
        if (type == 1) {
            set(Geometry::Point);
            const Vertex v = vertex(little, z, m);
            if (ok && std::isfinite(v.x) && std::isfinite(v.y))
                f.parts.push_back(Part{{v}});
        } else if (type == 2) {
            set(Geometry::Line);
            Part part{sequence(little, z, m)};
            if (part.points.size() >= 2)
                f.parts.push_back(std::move(part));
        } else if (type == 3) {
            set(Geometry::Polygon);
            const quint32 rings = u32(little);
            for (quint32 r = 0; ok && r < rings; ++r) {
                Part ring{sequence(little, z, m), r > 0};
                while (ring.points.size() > 1 && ring.points.front().x == ring.points.back().x && ring.points.front().y == ring.points.back().y)
                    ring.points.pop_back();
                if (ring.points.size() >= 3)
                    f.parts.push_back(std::move(ring));
            }
        } else if (type >= 4 && type <= 7) {
            const quint32 n = u32(little);
            for (quint32 i = 0; ok && i < n; ++i)
                geometry(f, hasZ, depth + 1);
        } else {
            ok = false; // curvas
        }
    }
};

bool readBlob(const QByteArray& blob, Feature& f, bool& hasZ)
{
    if (blob.size() < 8 || blob[0] != 'G' || blob[1] != 'P')
        return false;
    static const int envelope[] = {0, 32, 48, 48, 64};
    const int flags = uchar(blob[3]), kind = (flags >> 1) & 7;
    if (kind > 4)
        return false;
    WkbReader r{reinterpret_cast<const uchar*>(blob.constData()), blob.size(), 8 + envelope[kind]};
    r.geometry(f, hasZ);
    return r.ok && !f.parts.empty();
}

template <class T> void put(QByteArray& b, T v)
{
    char c[sizeof(T)];
    qToLittleEndian(v, c);
    b.append(c, sizeof(T));
}

QByteArray blobOf(const Feature& f, bool z, int srs)
{
    QByteArray b("GP\0\x03", 4); // versão 0; little-endian, com envelope XY
    put<qint32>(b, srs);
    Box box;
    for (const Part& p : f.parts)
        for (const Vertex& v : p.points)
            box.add(WorldPoint{v.x, v.y});
    for (double v : {box.minX, box.maxX, box.minY, box.maxY})
        put(b, v);
    const quint32 dim = z ? 1000 : 0;
    auto head = [&](quint32 type) {
        b += char(1);
        put<quint32>(b, type + dim);
    };
    auto vertex = [&](const Vertex& v) {
        put(b, v.x);
        put(b, v.y);
        if (z)
            put(b, v.z);
    };
    auto sequence = [&](const std::vector<Vertex>& pts, bool close) {
        put<quint32>(b, quint32(pts.size() + (close ? 1 : 0)));
        for (const Vertex& v : pts)
            vertex(v);
        if (close)
            vertex(pts.front());
    };
    // Sempre Multi*: a tabela tem um tipo só.
    if (f.geometry == Geometry::Polygon) {
        std::vector<std::vector<const Part*>> polygons;
        for (const Part& p : f.parts) {
            if (!p.hole || polygons.empty())
                polygons.emplace_back();
            polygons.back().push_back(&p);
        }
        head(6);
        put<quint32>(b, quint32(polygons.size()));
        for (const auto& rings : polygons) {
            head(3);
            put<quint32>(b, quint32(rings.size()));
            for (const Part* r : rings)
                sequence(r->points, true);
        }
        return b;
    }
    const bool point = f.geometry == Geometry::Point;
    head(point ? 4 : 5);
    put<quint32>(b, quint32(f.parts.size()));
    for (const Part& p : f.parts) {
        head(point ? 1 : 2);
        if (point)
            vertex(p.points.front());
        else
            sequence(p.points, false);
    }
    return b;
}

} // namespace

bool readGeoPackage(const QString& path, std::vector<FeatureSet>& out, QString* error)
{
    Connection c(path, true);
    if (!c.db.open())
        return fail(error, c.db.lastError().text());
    struct Table
    {
        QString name, title, geometry;
        int srs = 0;
    };
    std::vector<Table> tables;
    QSqlQuery q(c.db);
    if (!q.exec(QStringLiteral("SELECT g.table_name, g.column_name, g.srs_id, c.identifier FROM gpkg_geometry_columns g "
                               "LEFT JOIN gpkg_contents c ON c.table_name = g.table_name")))
        return fail(error, tr("this is not a GeoPackage with vector layers"));
    while (q.next())
        tables.push_back({q.value(0).toString(), q.value(3).toString(), q.value(1).toString(), q.value(2).toInt()});
    for (const Table& t : tables) {
        FeatureSet set;
        set.name = t.name;
        if (t.srs > 0) {
            QSqlQuery s(c.db);
            s.prepare(QStringLiteral("SELECT organization, organization_coordsys_id, definition, srs_name FROM gpkg_spatial_ref_sys WHERE srs_id = ?"));
            s.addBindValue(t.srs);
            if (s.exec() && s.next()) {
                if (s.value(0).toString().compare(QLatin1String("EPSG"), Qt::CaseInsensitive) == 0)
                    set.crs = crsFromEpsg(s.value(1).toInt());
                if (!set.crs.known())
                    set.crs = crsFromWkt(s.value(2).toString());
                if (!set.crs.known())
                    set.crs.label = s.value(3).toString();
            }
        }
        // Colunas: todas menos a chave e a geometria.
        QSqlQuery info(c.db);
        info.exec(QStringLiteral("PRAGMA table_info(%1)").arg(quoted(t.name)));
        QStringList select{quoted(t.geometry)};
        while (info.next()) {
            const QString name = info.value(1).toString();
            if (name.compare(t.geometry, Qt::CaseInsensitive) == 0 || info.value(5).toInt() > 0)
                continue;
            const QString type = info.value(2).toString().toUpper();
            if (type.startsWith(QLatin1String("BLOB")))
                continue;
            Field f{name, Field::Type::Text};
            if (type.contains(QLatin1String("INT")))
                f.type = Field::Type::Integer;
            else if (type.startsWith(QLatin1String("REAL")) || type.startsWith(QLatin1String("DOUBLE")) || type.startsWith(QLatin1String("FLOAT")))
                f.type = Field::Type::Real;
            set.fields.push_back(f);
            select << quoted(name);
        }
        QSqlQuery rows(c.db);
        rows.setForwardOnly(true);
        if (!rows.exec(QStringLiteral("SELECT %1 FROM %2").arg(select.join(QLatin1Char(',')), quoted(t.name))))
            return fail(error, rows.lastError().text());
        while (rows.next()) {
            Feature f;
            const QByteArray blob = rows.value(0).toByteArray();
            if (blob.isEmpty())
                continue; // linha sem geometria
            if (!readBlob(blob, f, set.hasZ)) {
                ++set.skipped;
                continue;
            }
            f.values.reserve(set.fields.size());
            for (size_t i = 0; i < set.fields.size(); ++i) {
                const QVariant v = rows.value(int(i) + 1);
                f.values.push_back(v.isNull()                               ? QString()
                                   : set.fields[i].type == Field::Type::Real ? QString::number(v.toDouble(), 'g', 15)
                                                                             : v.toString());
            }
            set.features.push_back(std::move(f));
        }
        out.push_back(std::move(set));
    }
    return !out.empty() || fail(error, tr("this is not a GeoPackage with vector layers"));
}

bool writeGeoPackage(const QString& path, const FeatureSet& set, QString* error)
{
    // Grava num arquivo provisório e só no fim troca o antigo: um erro no meio não estraga o que existia.
    const QString temp = path + QStringLiteral(".tmp");
    QFile::remove(temp);
    const bool written = [&] {
        Connection c(temp, false);
        if (!c.db.open())
            return fail(error, c.db.lastError().text());
        QSqlQuery q(c.db);
        auto run = [&](const QString& sql) { return q.exec(sql) || fail(error, q.lastError().text()); };
        const bool known = set.crs.kind == Crs::Kind::System;
        const int epsg = known ? epsgOf(set.crs.cs) : 0;
        const int srs = !known ? -1 : epsg ? epsg : 100000;
        const char* const setup[] = {
            "PRAGMA application_id = 1196444487", // "GPKG"
            "PRAGMA user_version = 10300",
            "CREATE TABLE gpkg_spatial_ref_sys (srs_name TEXT NOT NULL, srs_id INTEGER NOT NULL PRIMARY KEY, organization TEXT NOT NULL, "
            "organization_coordsys_id INTEGER NOT NULL, definition TEXT NOT NULL, description TEXT)",
            "CREATE TABLE gpkg_contents (table_name TEXT NOT NULL PRIMARY KEY, data_type TEXT NOT NULL, identifier TEXT UNIQUE, "
            "description TEXT DEFAULT '', last_change DATETIME NOT NULL DEFAULT (strftime('%Y-%m-%dT%H:%M:%fZ','now')), min_x DOUBLE, "
            "min_y DOUBLE, max_x DOUBLE, max_y DOUBLE, srs_id INTEGER, CONSTRAINT fk_gc_r_srs_id FOREIGN KEY (srs_id) REFERENCES "
            "gpkg_spatial_ref_sys(srs_id))",
            "CREATE TABLE gpkg_geometry_columns (table_name TEXT NOT NULL, column_name TEXT NOT NULL, geometry_type_name TEXT NOT NULL, "
            "srs_id INTEGER NOT NULL, z TINYINT NOT NULL, m TINYINT NOT NULL, CONSTRAINT pk_geom_cols PRIMARY KEY (table_name, "
            "column_name), CONSTRAINT fk_gc_tn FOREIGN KEY (table_name) REFERENCES gpkg_contents(table_name), CONSTRAINT fk_gc_srs "
            "FOREIGN KEY (srs_id) REFERENCES gpkg_spatial_ref_sys (srs_id))",
            "INSERT INTO gpkg_spatial_ref_sys VALUES ('Undefined cartesian SRS', -1, 'NONE', -1, 'undefined', NULL), "
            "('Undefined geographic SRS', 0, 'NONE', 0, 'undefined', NULL)"};
        for (const char* sql : setup)
            if (!run(QString::fromLatin1(sql)))
                return false;
        auto addSystem = [&](const geo::CoordSystem& cs, int id, const QString& organization) {
            q.prepare(QStringLiteral("INSERT OR IGNORE INTO gpkg_spatial_ref_sys VALUES (?, ?, ?, ?, ?, NULL)"));
            for (const QVariant& v : {QVariant(cs.name()), QVariant(id), QVariant(organization), QVariant(id), QVariant(wktOf(cs))})
                q.addBindValue(v);
            return q.exec() || fail(error, q.lastError().text());
        };
        if (!addSystem(Crs::wgs84().cs, 4326, QStringLiteral("EPSG")))
            return false;
        if (known && !addSystem(set.crs.cs, srs, epsg ? QStringLiteral("EPSG") : QStringLiteral("NONE")))
            return false;

        const std::pair<Geometry, std::pair<const char*, const char*>> kinds[] = {
            {Geometry::Point, {"_point", "MULTIPOINT"}}, {Geometry::Line, {"_line", "MULTILINESTRING"}}, {Geometry::Polygon, {"_polygon", "MULTIPOLYGON"}}};
        int used = 0;
        for (const auto& k : kinds)
            used += set.count(k.first) > 0;
        if (!used)
            return fail(error, tr("nothing to export"));
        // Nomes de coluna sem repetir (o SQLite não diferencia maiúsculas) e sem bater com as nossas.
        std::map<QString, int> taken{{QStringLiteral("fid"), 1}, {QStringLiteral("geom"), 1}};
        QStringList columns, definitions;
        for (const Field& f : set.fields) {
            QString name = f.name.isEmpty() ? QStringLiteral("field") : f.name;
            for (int i = 1; taken.count(name.toLower()); ++i)
                name = f.name + QLatin1Char('_') + QString::number(i);
            taken[name.toLower()] = 1;
            columns << quoted(name);
            definitions << quoted(name)
                               + (f.type == Field::Type::Integer ? QStringLiteral(" INTEGER") : f.type == Field::Type::Real ? QStringLiteral(" REAL") : QStringLiteral(" TEXT"));
        }
        if (!c.db.transaction())
            return fail(error, c.db.lastError().text());
        for (const auto& [g, names] : kinds) {
            if (!set.count(g))
                continue;
            const QString table = set.name + (used > 1 ? QString::fromLatin1(names.first) : QString());
            if (!run(QStringLiteral("CREATE TABLE %1 (fid INTEGER PRIMARY KEY AUTOINCREMENT NOT NULL, geom %2%3)")
                         .arg(quoted(table), QString::fromLatin1(names.second),
                              definitions.isEmpty() ? QString() : QStringLiteral(", ") + definitions.join(QStringLiteral(", ")))))
                return false;
            QStringList marks;
            for (int i = 0; i < columns.size() + 1; ++i)
                marks << QStringLiteral("?");
            q.prepare(QStringLiteral("INSERT INTO %1 (%2) VALUES (%3)")
                          .arg(quoted(table), (QStringList{QStringLiteral("geom")} + columns).join(QStringLiteral(", ")), marks.join(QStringLiteral(", "))));
            Box box;
            for (const Feature& f : set.features) {
                if (f.geometry != g || f.parts.empty())
                    continue;
                q.bindValue(0, blobOf(f, set.hasZ, srs));
                for (size_t i = 0; i < set.fields.size(); ++i) {
                    const QString& v = f.values[i];
                    QVariant value = v.isEmpty() ? QVariant() : QVariant(v);
                    bool ok = false;
                    if (set.fields[i].type == Field::Type::Integer) {
                        if (const qlonglong n = v.toLongLong(&ok); ok)
                            value = n;
                    } else if (set.fields[i].type == Field::Type::Real) {
                        if (const double d = v.toDouble(&ok); ok)
                            value = d;
                    }
                    q.bindValue(int(i) + 1, value);
                }
                if (!q.exec())
                    return fail(error, q.lastError().text());
                for (const Part& p : f.parts)
                    for (const Vertex& v : p.points)
                        box.add(WorldPoint{v.x, v.y});
            }
            q.prepare(QStringLiteral("INSERT INTO gpkg_contents (table_name, data_type, identifier, min_x, min_y, max_x, max_y, srs_id) "
                                     "VALUES (?, 'features', ?, ?, ?, ?, ?, ?)"));
            for (const QVariant& v : {QVariant(table), QVariant(table), QVariant(box.minX), QVariant(box.minY), QVariant(box.maxX), QVariant(box.maxY), QVariant(srs)})
                q.addBindValue(v);
            if (!q.exec())
                return fail(error, q.lastError().text());
            q.prepare(QStringLiteral("INSERT INTO gpkg_geometry_columns VALUES (?, 'geom', ?, ?, ?, 0)"));
            for (const QVariant& v : {QVariant(table), QVariant(QString::fromLatin1(names.second)), QVariant(srs), QVariant(set.hasZ ? 1 : 0)})
                q.addBindValue(v);
            if (!q.exec())
                return fail(error, q.lastError().text());
        }
        return c.db.commit() || fail(error, c.db.lastError().text());
    }();
    if (!written) {
        QFile::remove(temp);
        return false;
    }
    if (QFile::exists(path) && !QFile::remove(path)) {
        QFile::remove(temp);
        return fail(error, tr("%1 is open in another program").arg(QFileInfo(path).fileName()));
    }
    if (QFile::rename(temp, path))
        return true;
    // Há antivírus que barra a troca de nome: copia.
    const bool copied = QFile::copy(temp, path);
    QFile::remove(temp);
    return copied || fail(error, tr("could not write the file"));
}

} // namespace gis
