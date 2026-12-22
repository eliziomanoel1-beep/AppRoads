#include "Gis.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QDate>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStringDecoder>
#include <QTemporaryDir>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>
#include <QtEndian>
#include <private/qzipreader_p.h>
#include <private/qzipwriter_p.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <memory>
#include <set>

// Leitura e gravação de Shapefile, KML/KMZ, GeoJSON e GPX, sem biblioteca externa.
namespace gis {

namespace {

QString tr(const char* s) { return QCoreApplication::translate("gis", s); }

bool fail(QString* error, const QString& text)
{
    if (error)
        *error = text;
    return false;
}

bool samePlace(const Vertex& a, const Vertex& b) { return a.x == b.x && a.y == b.y; }

void openRing(std::vector<Vertex>& ring)
{
    while (ring.size() > 1 && samePlace(ring.front(), ring.back()))
        ring.pop_back();
}

double signedArea(const std::vector<Vertex>& p)
{
    if (p.empty())
        return 0;
    double a = 0;
    const Vertex o = p.front(); // relativo ao primeiro ponto: UTM tem números grandes
    for (size_t i = 0; i < p.size(); ++i) {
        const Vertex& q = p[i];
        const Vertex& r = p[(i + 1) % p.size()];
        a += (q.x - o.x) * (r.y - o.y) - (r.x - o.x) * (q.y - o.y);
    }
    return a / 2;
}

QString baseWithoutSuffix(const QString& path)
{
    const QFileInfo info(path);
    return info.absolutePath() + QLatin1Char('/') + info.completeBaseName();
}

// Arquivo irmão com outra extensão, sem ligar para maiúsculas (.DBF, .dbf).
QString sibling(const QString& path, const QString& ext)
{
    const QString base = baseWithoutSuffix(path);
    for (const QString& e : {ext, ext.toUpper()})
        if (QFileInfo::exists(base + QLatin1Char('.') + e))
            return base + QLatin1Char('.') + e;
    return QString();
}

bool saveBytes(const QString& path, const QByteArray& data, QString* error)
{
    {
        QSaveFile f(path);
        if (f.open(QIODevice::WriteOnly) && f.write(data) == data.size() && f.commit())
            return true;
    }
    // Há antivírus que barra a troca de nome no fim da gravação: grava direto.
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(data) != data.size() || !f.flush())
        return fail(error, QDir::toNativeSeparators(path) + QStringLiteral(": ") + f.errorString());
    return true;
}

// ---------------------------------------------------------------- textos do DBF

// Metade de cima da página de código 850 (DOS), ainda comum em shapefiles antigos.
QString fromCp850(const QByteArray& b)
{
    static const QString high = QStringLiteral(
        "ÇüéâäàåçêëèïîìÄÅÉæÆôöòûùÿÖÜø£Ø×ƒáíóúñÑªº¿®¬½¼¡«»░▒▓│┤ÁÂÀ©╣║╗╝¢¥┐└┴┬├─┼ãÃ╚╔╩╦╠═╬¤"
        "ðÐÊËÈıÍÎÏ┘┌█▄¦Ì▀ÓßÔÒõÕµþÞÚÛÙýÝ¯´\u00ad±‗¾¶§÷¸°¨·¹³²■\u00a0");
    QString s;
    s.reserve(b.size());
    for (const char c : b) {
        const auto u = static_cast<unsigned char>(c);
        s += u < 128 ? QChar(u) : high.at(u - 128);
    }
    return s;
}

QString fromCp1252(const QByteArray& b)
{
    static const char16_t c1[32] = {0x20AC, 0x81,   0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160,
                                    0x2039, 0x0152, 0x8D,   0x017D, 0x8F,   0x90,   0x2018, 0x2019, 0x201C, 0x201D, 0x2022,
                                    0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0x9D,   0x017E, 0x0178};
    QString s = QString::fromLatin1(b);
    for (QChar& c : s)
        if (c.unicode() >= 0x80 && c.unicode() < 0xA0)
            c = QChar(c1[c.unicode() - 0x80]);
    return s;
}

enum class Encoding { Guess, Utf8, Cp1252, Cp850 };

QString decodeText(const QByteArray& b, Encoding enc)
{
    if (enc == Encoding::Cp850)
        return fromCp850(b);
    if (enc == Encoding::Cp1252)
        return fromCp1252(b);
    QStringDecoder utf8(QStringDecoder::Utf8);
    const QString s = utf8.decode(b);
    // Texto cortado no meio de uma letra (campo cheio) também dá erro: só cai no 1252 se não disseram que é UTF-8.
    return utf8.hasError() && enc == Encoding::Guess ? fromCp1252(b) : s;
}

struct Dbf
{
    std::vector<Field> fields;
    std::vector<std::vector<QString>> rows;
    std::vector<bool> deleted;
};

bool readDbf(const QString& path, const QString& cpgPath, Dbf& out)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return false;
    const QByteArray data = f.readAll();
    if (data.size() < 33)
        return false;
    const auto* p = reinterpret_cast<const uchar*>(data.constData());
    const quint32 count = qFromLittleEndian<quint32>(p + 4);
    const int headerSize = qFromLittleEndian<quint16>(p + 8);
    const int recordSize = qFromLittleEndian<quint16>(p + 10);
    if (headerSize < 33 || recordSize < 1 || headerSize > data.size())
        return false;
    Encoding enc = Encoding::Guess;
    QFile cpg(cpgPath);
    if (!cpgPath.isEmpty() && cpg.open(QIODevice::ReadOnly)) {
        const QByteArray c = cpg.readAll().trimmed().toUpper();
        if (c.contains("UTF-8") || c.contains("UTF8") || c == "65001")
            enc = Encoding::Utf8;
        else if (c.contains("850"))
            enc = Encoding::Cp850;
        else if (c.contains("1252") || c.contains("8859-1") || c.contains("88591"))
            enc = Encoding::Cp1252;
    } else if (p[29] == 0x02 || p[29] == 0x25) {
        enc = Encoding::Cp850; // LDID: 850 (0x25 = português, DOS)
    }
    struct Column
    {
        int offset, width;
        char type;
    };
    std::vector<Column> columns;
    int offset = 1;
    for (int at = 32; at + 32 <= headerSize && p[at] != 0x0D; at += 32) {
        QByteArray name(data.constData() + at, 11);
        if (const auto zero = name.indexOf('\0'); zero >= 0)
            name.truncate(zero);
        Column c{offset, p[at + 16], char(p[at + 11])};
        const int decimals = p[at + 17];
        if (c.type == 'C') // texto com mais de 255 letras: a parte alta vai nas "casas decimais"
            c.width += 256 * decimals;
        Field field;
        field.name = decodeText(name, enc).trimmed();
        if (c.type == 'N')
            field.type = decimals == 0 && c.width < 19 ? Field::Type::Integer : Field::Type::Real;
        else if (c.type == 'F' || c.type == 'O' || c.type == 'B')
            field.type = Field::Type::Real;
        else if (c.type == 'I')
            field.type = Field::Type::Integer;
        columns.push_back(c);
        out.fields.push_back(field);
        offset += c.width;
    }
    for (quint32 r = 0; r < count; ++r) {
        const qint64 start = headerSize + qint64(r) * recordSize;
        if (start + recordSize > data.size())
            break;
        const char* rec = data.constData() + start;
        std::vector<QString> row;
        row.reserve(columns.size());
        for (const Column& c : columns) {
            if (c.offset + c.width > recordSize) {
                row.emplace_back();
                continue;
            }
            const QByteArray raw(rec + c.offset, c.width);
            if (c.type == 'I' && c.width == 4) {
                row.push_back(QString::number(qFromLittleEndian<qint32>(raw.constData())));
            } else if ((c.type == 'O' || c.type == 'B') && c.width == 8) {
                double v = 0;
                std::memcpy(&v, raw.constData(), 8);
                row.push_back(std::isfinite(v) ? QString::number(v, 'g', 15) : QString());
            } else {
                QByteArray t = raw;
                if (const auto zero = t.indexOf('\0'); zero >= 0)
                    t.truncate(zero);
                t = t.trimmed();
                if (c.type == 'D') {
                    const QDate d = QDate::fromString(QString::fromLatin1(t), QStringLiteral("yyyyMMdd"));
                    row.push_back(d.isValid() ? d.toString(Qt::ISODate) : QString());
                } else if (c.type == 'N' || c.type == 'F') {
                    if (t.startsWith('*')) // **** = vazio
                        t.clear();
                    if (t.contains('.') && !t.contains('e') && !t.contains('E')) { // 700.500000 -> 700.5
                        while (t.endsWith('0'))
                            t.chop(1);
                        if (t.endsWith('.'))
                            t.chop(1);
                    }
                    row.push_back(QString::fromLatin1(t));
                } else {
                    row.push_back(decodeText(t, enc));
                }
            }
        }
        out.rows.push_back(std::move(row));
        out.deleted.push_back(rec[0] == '*');
    }
    return true;
}

// ---------------------------------------------------------------- Shapefile

double le64(const uchar* p)
{
    return qFromLittleEndian<double>(p);
}

bool readShapefile(const QString& path, std::vector<FeatureSet>& out, QString* error)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return fail(error, f.errorString());
    const qint64 size = f.size();
    if (size < 100)
        return fail(error, tr("the Shapefile is empty or damaged"));
    QByteArray copy;
    const uchar* p = f.map(0, size);
    if (!p) {
        copy = f.readAll();
        p = reinterpret_cast<const uchar*>(copy.constData());
        if (copy.size() < size)
            return fail(error, tr("could not read the file"));
    }
    if (qFromBigEndian<qint32>(p) != 9994)
        return fail(error, tr("this is not a Shapefile (.shp)"));

    FeatureSet set;
    set.name = QFileInfo(path).completeBaseName();
    if (const QString prj = sibling(path, QStringLiteral("prj")); !prj.isEmpty()) {
        QFile pf(prj);
        if (pf.open(QIODevice::ReadOnly))
            set.crs = crsFromWkt(QString::fromUtf8(pf.readAll()));
    }
    Dbf dbf;
    if (const QString db = sibling(path, QStringLiteral("dbf")); !db.isEmpty() && readDbf(db, sibling(path, QStringLiteral("cpg")), dbf))
        set.fields = dbf.fields;

    size_t index = 0;
    for (qint64 at = 100; at + 12 <= size; ++index) {
        const qint64 length = qint64(qFromBigEndian<quint32>(p + at + 4)) * 2;
        const qint64 body = at + 8;
        if (length < 4 || body + length > size)
            break; // arquivo cortado: fica com o que já leu
        at = body + length;
        if (index < dbf.deleted.size() && dbf.deleted[index])
            continue;
        const uchar* r = p + body;
        const int type = qFromLittleEndian<qint32>(r);
        if (type == 0)
            continue;
        const int base = type % 10;
        const bool z = type > 10 && type < 20;
        Feature feature;
        if (index < dbf.rows.size())
            feature.values = std::move(dbf.rows[index]);
        feature.values.resize(set.fields.size());
        bool ok = true;
        auto zValue = [&](qint64 pos) {
            const double v = pos + 8 <= length ? le64(r + pos) : 0.0;
            return std::isfinite(v) && v > -1e30 ? v : 0.0; // < -1e38 = "sem dado"
        };
        if (base == 1) {
            ok = length >= 20;
            if (ok) {
                feature.geometry = Geometry::Point;
                feature.parts = {Part{{Vertex{le64(r + 4), le64(r + 12), z ? zValue(20) : 0.0}}}};
            }
        } else if (base == 8 && length >= 40) {
            const qint64 n = qFromLittleEndian<quint32>(r + 36);
            ok = n > 0 && 40 + n * 16 <= length;
            if (ok) {
                feature.geometry = Geometry::Point;
                for (qint64 i = 0; i < n; ++i)
                    feature.parts.push_back(
                        Part{{Vertex{le64(r + 40 + i * 16), le64(r + 48 + i * 16), z ? zValue(40 + n * 16 + 16 + i * 8) : 0.0}}});
            }
        } else if ((base == 3 || base == 5) && length >= 44) {
            const qint64 parts = qFromLittleEndian<quint32>(r + 36), n = qFromLittleEndian<quint32>(r + 40);
            const qint64 points = 44 + parts * 4;
            ok = parts > 0 && n > 0 && points + n * 16 <= length;
            if (ok) {
                feature.geometry = base == 3 ? Geometry::Line : Geometry::Polygon;
                for (qint64 k = 0; k < parts; ++k) {
                    const qint64 first = qFromLittleEndian<quint32>(r + 44 + k * 4);
                    const qint64 last = k + 1 < parts ? qint64(qFromLittleEndian<quint32>(r + 48 + k * 4)) : n;
                    if (first >= last || last > n)
                        continue;
                    Part part;
                    part.points.reserve(size_t(last - first));
                    for (qint64 i = first; i < last; ++i)
                        part.points.push_back({le64(r + points + i * 16), le64(r + points + i * 16 + 8), z ? zValue(points + n * 16 + 16 + i * 8) : 0.0});
                    if (base == 5) {
                        openRing(part.points);
                        // Anel de fora no sentido horário; furo no anti-horário.
                        part.hole = !feature.parts.empty() && signedArea(part.points) > 0;
                    }
                    if (part.points.size() >= (base == 5 ? 3u : 2u))
                        feature.parts.push_back(std::move(part));
                }
                ok = !feature.parts.empty();
                if (base == 5)
                    orderRings(feature.parts);
            }
        } else {
            ok = false; // MultiPatch e outros
        }
        if (!ok) {
            ++set.skipped;
            continue;
        }
        set.hasZ |= z;
        set.features.push_back(std::move(feature));
    }
    out.push_back(std::move(set));
    return true;
}

void putLe32(QByteArray& b, qint32 v)
{
    char c[4];
    qToLittleEndian(v, c);
    b.append(c, 4);
}
void putBe32(QByteArray& b, qint32 v)
{
    char c[4];
    qToBigEndian(v, c);
    b.append(c, 4);
}
void putDouble(QByteArray& b, double v)
{
    char c[8];
    qToLittleEndian(v, c);
    b.append(c, 8);
}

struct Extent
{
    double x0 = INFINITY, y0 = INFINITY, z0 = INFINITY, x1 = -INFINITY, y1 = -INFINITY, z1 = -INFINITY;
    void add(const Vertex& v)
    {
        x0 = std::min(x0, v.x), y0 = std::min(y0, v.y), z0 = std::min(z0, v.z);
        x1 = std::max(x1, v.x), y1 = std::max(y1, v.y), z1 = std::max(z1, v.z);
    }
};

// Nomes de campo do DBF: até 10 letras, sem repetir.
std::vector<QByteArray> dbfNames(const std::vector<Field>& fields)
{
    std::vector<QByteArray> out;
    std::set<QByteArray> used;
    for (const Field& f : fields) {
        QString plain = f.name.normalized(QString::NormalizationForm_D);
        QByteArray n;
        for (const QChar c : plain)
            if (c.unicode() < 128 && (c.isLetterOrNumber() || c == QLatin1Char('_')))
                n += c.toLatin1();
            else if (c.category() != QChar::Mark_NonSpacing)
                n += '_';
        if (n.isEmpty())
            n = "FIELD";
        n.truncate(10);
        QByteArray unique = n;
        for (int i = 1; used.count(unique.toUpper()); ++i) {
            const QByteArray tail = '_' + QByteArray::number(i);
            unique = n.left(10 - tail.size()) + tail;
        }
        used.insert(unique.toUpper());
        out.push_back(unique);
    }
    return out;
}

QByteArray utf8Cut(const QString& s, int maxBytes)
{
    QByteArray b = s.toUtf8();
    if (b.size() <= maxBytes)
        return b;
    int n = maxBytes;
    while (n > 0 && (uchar(b[n]) & 0xC0) == 0x80)
        --n;
    b.truncate(n);
    return b;
}

QByteArray dbfData(const FeatureSet& set, const std::vector<const Feature*>& features)
{
    std::vector<Field> fields = set.fields;
    if (fields.size() > 254)
        fields.resize(254);
    const bool idOnly = fields.empty(); // o DBF precisa de pelo menos um campo
    if (idOnly)
        fields.push_back({QStringLiteral("ID"), Field::Type::Integer});
    struct Column
    {
        char type;
        int width, decimals;
    };
    std::vector<Column> columns;
    auto valueOf = [&](const Feature& f, size_t c, size_t row) {
        return idOnly ? QString::number(row + 1) : c < f.values.size() ? f.values[c].trimmed() : QString();
    };
    for (size_t c = 0; c < fields.size(); ++c) {
        Column col{'C', 1, 0};
        if (fields[c].type != Field::Type::Text) {
            col.type = 'N';
            int whole = 1;
            for (size_t r = 0; r < features.size(); ++r) {
                const QString v = valueOf(*features[r], c, r);
                const auto dot = v.indexOf(QLatin1Char('.'));
                const bool sci = v.contains(QLatin1Char('e'), Qt::CaseInsensitive);
                whole = std::max(whole, sci ? 20 : int(dot < 0 ? v.size() : dot));
                col.decimals = std::max(col.decimals, sci ? 11 : dot < 0 ? 0 : int(v.size() - dot - 1));
            }
            col.decimals = fields[c].type == Field::Type::Integer ? 0 : std::clamp(col.decimals, 1, 11);
            col.width = std::min(31, whole + (col.decimals ? col.decimals + 1 : 0));
            if (fields[c].type == Field::Type::Integer)
                col.width = std::min(col.width, 18);
        } else {
            for (size_t r = 0; r < features.size(); ++r)
                col.width = std::max(col.width, int(std::min<qsizetype>(254, valueOf(*features[r], c, r).toUtf8().size())));
        }
        columns.push_back(col);
    }
    int recordSize = 1;
    for (const Column& c : columns)
        recordSize += c.width;
    const auto names = dbfNames(fields);
    const QDate today = QDate::currentDate();
    QByteArray b;
    b.reserve(33 + int(columns.size()) * 32 + qsizetype(features.size()) * recordSize);
    b += char(0x03);
    b += char(today.year() - 1900);
    b += char(today.month());
    b += char(today.day());
    putLe32(b, qint32(features.size()));
    const int headerSize = 33 + int(columns.size()) * 32;
    b += char(headerSize & 0xFF);
    b += char(headerSize >> 8);
    b += char(recordSize & 0xFF);
    b += char(recordSize >> 8);
    b += QByteArray(20, '\0');
    for (size_t c = 0; c < columns.size(); ++c) {
        b += names[c].leftJustified(11, '\0');
        b += columns[c].type;
        b += QByteArray(4, '\0');
        b += char(columns[c].width);
        b += char(columns[c].decimals);
        b += QByteArray(14, '\0');
    }
    b += char(0x0D);
    for (size_t r = 0; r < features.size(); ++r) {
        b += ' ';
        for (size_t c = 0; c < columns.size(); ++c) {
            const QString v = valueOf(*features[r], c, r);
            const Column& col = columns[c];
            if (col.type == 'C') {
                b += utf8Cut(v, col.width).leftJustified(col.width, ' ');
                continue;
            }
            bool ok = false;
            const double number = v.toDouble(&ok);
            QByteArray n;
            if (ok && std::isfinite(number)) {
                // Inteiro grande (código do IBGE, matrícula): sem passar por double.
                bool whole = false;
                const qlonglong i = v.toLongLong(&whole);
                n = whole && col.decimals == 0 ? QByteArray::number(i) : QByteArray::number(number, 'f', col.decimals);
            }
            b += n.size() > col.width ? QByteArray(col.width, '*') : n.rightJustified(col.width, ' ');
        }
    }
    b += char(0x1A);
    return b;
}

bool writeShapefile(const QString& path, const FeatureSet& set, Geometry geometry, QStringList* files, QString* error)
{
    std::vector<const Feature*> features;
    bool multi = false;
    for (const Feature& f : set.features)
        if (f.geometry == geometry && !f.parts.empty()) {
            features.push_back(&f);
            multi |= geometry == Geometry::Point && f.parts.size() > 1;
        }
    const int type = (geometry == Geometry::Point ? (multi ? 8 : 1) : geometry == Geometry::Line ? 3 : 5) + (set.hasZ ? 10 : 0);
    QByteArray shp, shx;
    Extent all;
    int number = 0;
    for (const Feature* f : features) {
        // Pontos em sequência, com o começo de cada parte.
        std::vector<Vertex> points;
        std::vector<int> starts;
        for (const Part& part : f->parts) {
            starts.push_back(int(points.size()));
            std::vector<Vertex> ring = part.points;
            if (geometry == Geometry::Polygon) {
                if ((signedArea(ring) > 0) != part.hole)
                    std::reverse(ring.begin(), ring.end());
                ring.push_back(ring.front());
            }
            points.insert(points.end(), ring.begin(), ring.end());
        }
        Extent e;
        for (const Vertex& v : points) {
            e.add(v);
            all.add(v);
        }
        QByteArray body;
        putLe32(body, type);
        if (type % 10 == 1) {
            putDouble(body, points[0].x);
            putDouble(body, points[0].y);
            if (set.hasZ) {
                putDouble(body, points[0].z);
                putDouble(body, 0.0); // M
            }
        } else {
            for (double v : {e.x0, e.y0, e.x1, e.y1})
                putDouble(body, v);
            if (type % 10 != 8)
                putLe32(body, qint32(starts.size()));
            putLe32(body, qint32(points.size()));
            if (type % 10 != 8)
                for (int s : starts)
                    putLe32(body, s);
            for (const Vertex& v : points) {
                putDouble(body, v.x);
                putDouble(body, v.y);
            }
            if (set.hasZ) {
                putDouble(body, e.z0);
                putDouble(body, e.z1);
                for (const Vertex& v : points)
                    putDouble(body, v.z);
            }
        }
        if (qint64(shp.size()) + body.size() > 2000000000LL)
            return fail(error, tr("too much data for one Shapefile (2 GB limit); use GeoPackage"));
        putBe32(shx, qint32((100 + shp.size()) / 2));
        putBe32(shx, qint32(body.size() / 2));
        putBe32(shp, ++number);
        putBe32(shp, qint32(body.size() / 2));
        shp += body;
    }
    auto header = [&](qsizetype bytes) {
        QByteArray h;
        putBe32(h, 9994);
        h += QByteArray(20, '\0');
        putBe32(h, qint32((100 + bytes) / 2));
        putLe32(h, 1000);
        putLe32(h, type);
        const bool empty = features.empty();
        for (double v : {all.x0, all.y0, all.x1, all.y1})
            putDouble(h, empty ? 0.0 : v);
        putDouble(h, set.hasZ && !empty ? all.z0 : 0.0);
        putDouble(h, set.hasZ && !empty ? all.z1 : 0.0);
        putDouble(h, 0.0);
        putDouble(h, 0.0);
        return h;
    };
    const QString base = baseWithoutSuffix(path);
    if (!saveBytes(base + QStringLiteral(".shp"), header(shp.size()) + shp, error)
        || !saveBytes(base + QStringLiteral(".shx"), header(shx.size()) + shx, error)
        || !saveBytes(base + QStringLiteral(".dbf"), dbfData(set, features), error) || !saveBytes(base + QStringLiteral(".cpg"), "UTF-8", error))
        return false;
    if (set.crs.kind == Crs::Kind::System) {
        if (!saveBytes(base + QStringLiteral(".prj"), wktOf(set.crs.cs).toUtf8(), error))
            return false;
    } else {
        QFile::remove(base + QStringLiteral(".prj")); // de uma exportação anterior: diria o sistema errado
    }
    if (files)
        *files << base + QStringLiteral(".shp");
    return true;
}

// ---------------------------------------------------------------- campos descobertos pelos valores

// KML, GeoJSON e GPX não têm uma lista de campos: os campos aparecem conforme se lê.
class FieldCollector
{
public:
    explicit FieldCollector(FeatureSet& s) : m_set(s) {}
    void set(Feature& f, const QString& name, const QString& value)
    {
        auto [it, added] = m_index.try_emplace(name, m_set.fields.size());
        if (added)
            m_set.fields.push_back({name, Field::Type::Text});
        if (f.values.size() <= it->second)
            f.values.resize(it->second + 1);
        f.values[it->second] = value;
    }
    // No fim: completa as linhas e descobre os campos numéricos.
    void finish()
    {
        for (Feature& f : m_set.features)
            f.values.resize(m_set.fields.size());
        for (size_t c = 0; c < m_set.fields.size(); ++c) {
            bool any = false, real = false, number = true;
            for (const Feature& f : m_set.features) {
                const QString& v = f.values[c];
                if (v.isEmpty())
                    continue;
                any = true;
                bool ok = false;
                const double d = v.toDouble(&ok);
                // "007" e "+5" são códigos, não números.
                const QString digits = v.startsWith(QLatin1Char('-')) ? v.mid(1) : v;
                if (!ok || !std::isfinite(d) || digits.startsWith(QLatin1Char('+'))
                    || (digits.size() > 1 && digits[0] == QLatin1Char('0') && digits[1] != QLatin1Char('.'))) {
                    number = false;
                    break;
                }
                bool whole = false;
                v.toLongLong(&whole);
                real |= !whole;
            }
            m_set.fields[c].type = !any || !number ? Field::Type::Text : real ? Field::Type::Real : Field::Type::Integer;
        }
    }

private:
    FeatureSet& m_set;
    std::map<QString, size_t> m_index;
};

// ---------------------------------------------------------------- KML / KMZ

std::vector<Vertex> kmlCoordinates(const QString& text, bool& hasZ)
{
    std::vector<Vertex> out;
    for (const QString& tuple : text.simplified().split(QLatin1Char(' '), Qt::SkipEmptyParts)) {
        const QStringList n = tuple.split(QLatin1Char(','));
        bool a = false, b = false;
        Vertex v;
        if (n.size() >= 2) {
            v.x = n[0].toDouble(&a);
            v.y = n[1].toDouble(&b);
        }
        if (!a || !b)
            continue;
        if (n.size() > 2)
            v.z = n[2].toDouble();
        hasZ |= v.z != 0.0;
        out.push_back(v);
    }
    return out;
}

bool readKml(const QByteArray& data, const QString& fallbackName, std::vector<FeatureSet>& out, QString* error)
{
    // Uma pasta do KML vira um conjunto; pastas com o mesmo nome se juntam.
    std::vector<std::unique_ptr<FeatureSet>> sets;
    std::vector<std::unique_ptr<FieldCollector>> collectors;
    auto setFor = [&](const QString& name) {
        for (size_t i = 0; i < sets.size(); ++i)
            if (sets[i]->name == name)
                return i;
        sets.push_back(std::make_unique<FeatureSet>());
        sets.back()->name = name;
        sets.back()->crs = Crs::wgs84();
        collectors.push_back(std::make_unique<FieldCollector>(*sets.back()));
        return sets.size() - 1;
    };
    QXmlStreamReader x(data);
    QStringList folders;
    // Geometrias de um Placemark, separadas por tipo (um MultiGeometry pode misturar).
    auto geometry = [&](auto&& self, std::map<Geometry, Feature>& parts, bool& hasZ) -> void {
        const auto name = x.name();
        auto add = [&](Geometry g, Part part) {
            Feature& f = parts[g];
            f.geometry = g;
            f.parts.push_back(std::move(part));
        };
        if (name == QLatin1String("MultiGeometry") || name == QLatin1String("MultiTrack")) {
            while (x.readNextStartElement())
                self(self, parts, hasZ);
        } else if (name == QLatin1String("Point") || name == QLatin1String("LineString") || name == QLatin1String("LinearRing")) {
            const bool point = name == QLatin1String("Point"), ring = name == QLatin1String("LinearRing");
            std::vector<Vertex> pts;
            while (x.readNextStartElement()) {
                if (x.name() == QLatin1String("coordinates"))
                    pts = kmlCoordinates(x.readElementText(QXmlStreamReader::SkipChildElements), hasZ);
                else
                    x.skipCurrentElement();
            }
            if (point && !pts.empty())
                add(Geometry::Point, Part{{pts.front()}});
            else if (ring && pts.size() >= 3) {
                openRing(pts);
                add(Geometry::Polygon, Part{std::move(pts)});
            } else if (!point && pts.size() >= 2)
                add(Geometry::Line, Part{std::move(pts)});
        } else if (name == QLatin1String("Track")) {
            Part track;
            while (x.readNextStartElement()) {
                if (x.name() == QLatin1String("coord")) {
                    const auto p = kmlCoordinates(x.readElementText().simplified().replace(QLatin1Char(' '), QLatin1Char(',')), hasZ);
                    track.points.insert(track.points.end(), p.begin(), p.end());
                } else {
                    x.skipCurrentElement();
                }
            }
            if (track.points.size() >= 2)
                add(Geometry::Line, std::move(track));
        } else if (name == QLatin1String("Polygon")) {
            while (x.readNextStartElement()) {
                const bool outer = x.name() == QLatin1String("outerBoundaryIs"), inner = x.name() == QLatin1String("innerBoundaryIs");
                if (!outer && !inner) {
                    x.skipCurrentElement();
                    continue;
                }
                while (x.readNextStartElement()) {
                    std::map<Geometry, Feature> ring;
                    self(self, ring, hasZ);
                    for (Part& p : ring[Geometry::Polygon].parts)
                        if (p.points.size() >= 3) {
                            p.hole = inner;
                            add(Geometry::Polygon, std::move(p));
                        }
                }
            }
        } else {
            x.skipCurrentElement();
        }
    };
    auto placemark = [&] {
        std::map<Geometry, Feature> parts;
        std::vector<std::pair<QString, QString>> values;
        bool hasZ = false;
        while (x.readNextStartElement()) {
            const auto n = x.name();
            if (n == QLatin1String("name"))
                values.insert(values.begin(), {QStringLiteral("Name"), x.readElementText(QXmlStreamReader::IncludeChildElements).trimmed()});
            else if (n == QLatin1String("description"))
                values.push_back({QStringLiteral("Description"), x.readElementText(QXmlStreamReader::IncludeChildElements).trimmed()});
            else if (n == QLatin1String("ExtendedData")) {
                while (x.readNextStartElement()) {
                    if (x.name() == QLatin1String("Data")) {
                        const QString key = x.attributes().value(QLatin1String("name")).toString();
                        while (x.readNextStartElement()) {
                            if (x.name() == QLatin1String("value"))
                                values.push_back({key, x.readElementText(QXmlStreamReader::IncludeChildElements).trimmed()});
                            else
                                x.skipCurrentElement();
                        }
                    } else if (x.name() == QLatin1String("SchemaData")) {
                        while (x.readNextStartElement()) {
                            const QString key = x.attributes().value(QLatin1String("name")).toString();
                            if (x.name() == QLatin1String("SimpleData"))
                                values.push_back({key, x.readElementText(QXmlStreamReader::IncludeChildElements).trimmed()});
                            else
                                x.skipCurrentElement();
                        }
                    } else {
                        x.skipCurrentElement();
                    }
                }
            } else {
                geometry(geometry, parts, hasZ);
            }
        }
        const size_t s = setFor(folders.isEmpty() || folders.last().isEmpty() ? fallbackName : folders.last());
        if (parts.empty())
            ++sets[s]->skipped;
        for (auto& [g, f] : parts) {
            for (const auto& [k, v] : values)
                if (!k.isEmpty())
                    collectors[s]->set(f, k, v);
            sets[s]->hasZ |= hasZ;
            sets[s]->features.push_back(std::move(f));
        }
    };
    bool isKml = false;
    while (!x.atEnd()) {
        const auto token = x.readNext();
        if (token == QXmlStreamReader::EndElement && (x.name() == QLatin1String("Folder") || x.name() == QLatin1String("Document"))) {
            if (!folders.isEmpty())
                folders.removeLast();
            continue;
        }
        if (token != QXmlStreamReader::StartElement)
            continue;
        const auto n = x.name();
        if (n == QLatin1String("kml") || n == QLatin1String("Placemark"))
            isKml = true;
        if (n == QLatin1String("Document"))
            folders.append(QString()); // o nome do documento não separa nada
        else if (n == QLatin1String("Folder"))
            folders.append(QString());
        else if (n == QLatin1String("name") && !folders.isEmpty() && folders.size() > 1)
            folders.last() = x.readElementText(QXmlStreamReader::IncludeChildElements).trimmed();
        else if (n == QLatin1String("Placemark"))
            placemark();
        else if (n != QLatin1String("kml"))
            x.skipCurrentElement();
    }
    if (!isKml)
        return fail(error, x.hasError() ? x.errorString() : tr("this is not a KML file"));
    bool any = false;
    for (size_t i = 0; i < sets.size(); ++i) {
        collectors[i]->finish();
        any |= !sets[i]->features.empty();
        if (!sets[i]->features.empty() || sets[i]->skipped)
            out.push_back(std::move(*sets[i]));
    }
    if (!any && x.hasError())
        return fail(error, x.errorString());
    return true;
}

bool readKmz(const QString& path, std::vector<FeatureSet>& out, QString* error)
{
    QZipReader zip(path);
    if (!zip.isReadable())
        return fail(error, tr("could not read the KMZ file"));
    QString name;
    for (const QZipReader::FileInfo& fi : zip.fileInfoList())
        if (fi.isFile && fi.filePath.endsWith(QLatin1String(".kml"), Qt::CaseInsensitive)
            && (name.isEmpty() || fi.filePath.compare(QLatin1String("doc.kml"), Qt::CaseInsensitive) == 0))
            name = fi.filePath;
    if (name.isEmpty())
        return fail(error, tr("the KMZ file has no KML inside"));
    return readKml(zip.fileData(name), QFileInfo(path).completeBaseName(), out, error);
}

QString coordinate(double v, int decimals)
{
    QString s = QString::number(v, 'f', decimals);
    if (s.contains(QLatin1Char('.'))) {
        while (s.endsWith(QLatin1Char('0')))
            s.chop(1);
        if (s.endsWith(QLatin1Char('.')))
            s.chop(1);
    }
    return s == QLatin1String("-0") ? QStringLiteral("0") : s;
}

QByteArray kmlData(const FeatureSet& set)
{
    QByteArray data;
    QXmlStreamWriter w(&data);
    w.setAutoFormatting(true);
    w.setAutoFormattingIndent(1);
    w.writeStartDocument();
    w.writeStartElement(QStringLiteral("kml"));
    w.writeDefaultNamespace(QStringLiteral("http://www.opengis.net/kml/2.2"));
    w.writeStartElement(QStringLiteral("Document"));
    w.writeTextElement(QStringLiteral("name"), set.name);
    const int layerField = set.fieldIndex(QStringLiteral("LAYER"));
    int nameField = -1;
    for (const char* n : {"Name", "NOME", "TEXT"})
        if (nameField < 0)
            nameField = set.fieldIndex(QString::fromLatin1(n));
    // Uma pasta por layer, na ordem em que aparecem.
    std::vector<QString> order;
    std::map<QString, std::vector<const Feature*>> folders;
    for (const Feature& f : set.features) {
        const QString key = layerField >= 0 ? f.values[size_t(layerField)] : QString();
        auto& list = folders[key];
        if (list.empty())
            order.push_back(key);
        list.push_back(&f);
    }
    auto coordinates = [&](const std::vector<Vertex>& pts, bool close) {
        QString s;
        for (size_t i = 0; i < pts.size() + (close ? 1 : 0); ++i) {
            const Vertex& v = pts[i % pts.size()];
            s += (i ? QStringLiteral(" ") : QString()) + coordinate(v.x, 9) + QLatin1Char(',') + coordinate(v.y, 9);
            if (set.hasZ)
                s += QLatin1Char(',') + coordinate(v.z, 3);
        }
        w.writeTextElement(QStringLiteral("coordinates"), s);
    };
    for (const QString& key : order) {
        w.writeStartElement(QStringLiteral("Folder"));
        w.writeTextElement(QStringLiteral("name"), key.isEmpty() ? set.name : key);
        for (const Feature* f : folders[key]) {
            w.writeStartElement(QStringLiteral("Placemark"));
            if (nameField >= 0 && !f->values[size_t(nameField)].isEmpty())
                w.writeTextElement(QStringLiteral("name"), f->values[size_t(nameField)]);
            w.writeStartElement(QStringLiteral("ExtendedData"));
            for (size_t c = 0; c < set.fields.size(); ++c)
                if (int(c) != nameField && !f->values[c].isEmpty()) {
                    w.writeStartElement(QStringLiteral("Data"));
                    w.writeAttribute(QStringLiteral("name"), set.fields[c].name);
                    w.writeTextElement(QStringLiteral("value"), f->values[c]);
                    w.writeEndElement();
                }
            w.writeEndElement();
            // Cada anel de fora leva os furos que vêm depois dele.
            const bool multi = std::count_if(f->parts.begin(), f->parts.end(), [](const Part& p) { return !p.hole; }) > 1;
            if (multi)
                w.writeStartElement(QStringLiteral("MultiGeometry"));
            if (f->geometry == Geometry::Polygon) {
                bool open = false;
                for (const Part& p : f->parts) {
                    if (!p.hole || !open) {
                        if (open)
                            w.writeEndElement();
                        w.writeStartElement(QStringLiteral("Polygon"));
                    }
                    w.writeStartElement(p.hole && open ? QStringLiteral("innerBoundaryIs") : QStringLiteral("outerBoundaryIs"));
                    w.writeStartElement(QStringLiteral("LinearRing"));
                    coordinates(p.points, true);
                    w.writeEndElement();
                    w.writeEndElement();
                    open = true;
                }
                if (open)
                    w.writeEndElement();
            } else {
                for (const Part& p : f->parts) {
                    w.writeStartElement(f->geometry == Geometry::Point ? QStringLiteral("Point") : QStringLiteral("LineString"));
                    coordinates(p.points, false);
                    w.writeEndElement();
                }
            }
            if (multi)
                w.writeEndElement();
            w.writeEndElement();
        }
        w.writeEndElement();
    }
    w.writeEndDocument();
    return data;
}

// ---------------------------------------------------------------- GeoJSON

bool readGeoJson(const QByteArray& data, const QString& name, std::vector<FeatureSet>& out, QString* error)
{
    QJsonParseError parse;
    const QJsonObject root = QJsonDocument::fromJson(data, &parse).object();
    if (root.isEmpty())
        return fail(error, parse.error ? parse.errorString() : tr("this is not a GeoJSON file"));
    FeatureSet set;
    set.name = root.value(QStringLiteral("name")).toString(name);
    set.crs = Crs::wgs84(); // o padrão do formato
    const QString crsName = root.value(QStringLiteral("crs")).toObject().value(QStringLiteral("properties")).toObject().value(QStringLiteral("name")).toString();
    if (!crsName.isEmpty() && !crsName.contains(QLatin1String("CRS84"))) {
        const Crs c = crsFromEpsg(crsName.section(QLatin1Char(':'), -1).toInt());
        set.crs = c.known() ? c : crsFromName(crsName);
    }
    FieldCollector fields(set);
    auto vertex = [&](const QJsonArray& a) {
        Vertex v{a.at(0).toDouble(), a.at(1).toDouble(), a.at(2).toDouble()};
        set.hasZ |= a.size() > 2;
        return v;
    };
    auto line = [&](const QJsonArray& a) {
        Part p;
        for (const QJsonValue& v : a)
            if (v.toArray().size() >= 2)
                p.points.push_back(vertex(v.toArray()));
        return p;
    };
    auto polygon = [&](const QJsonArray& rings, Feature& f) {
        bool first = true;
        for (const QJsonValue& r : rings) {
            Part p = line(r.toArray());
            openRing(p.points);
            p.hole = !first;
            if (p.points.size() >= 3) {
                f.parts.push_back(std::move(p));
                first = false;
            }
        }
    };
    auto addGeometry = [&](auto&& self, const QJsonObject& g, const QJsonObject& properties) -> void {
        const QString type = g.value(QStringLiteral("type")).toString();
        if (type == QLatin1String("GeometryCollection")) {
            for (const QJsonValue& child : g.value(QStringLiteral("geometries")).toArray())
                self(self, child.toObject(), properties);
            return;
        }
        const QJsonArray c = g.value(QStringLiteral("coordinates")).toArray();
        Feature f;
        if (type == QLatin1String("Point")) {
            f.geometry = Geometry::Point;
            if (c.size() >= 2)
                f.parts.push_back(Part{{vertex(c)}});
        } else if (type == QLatin1String("MultiPoint")) {
            f.geometry = Geometry::Point;
            for (const Vertex& v : line(c).points)
                f.parts.push_back(Part{{v}});
        } else if (type == QLatin1String("LineString")) {
            f.geometry = Geometry::Line;
            f.parts.push_back(line(c));
        } else if (type == QLatin1String("MultiLineString")) {
            f.geometry = Geometry::Line;
            for (const QJsonValue& l : c)
                f.parts.push_back(line(l.toArray()));
        } else if (type == QLatin1String("Polygon")) {
            f.geometry = Geometry::Polygon;
            polygon(c, f);
        } else if (type == QLatin1String("MultiPolygon")) {
            f.geometry = Geometry::Polygon;
            for (const QJsonValue& p : c)
                polygon(p.toArray(), f);
        }
        if (f.geometry == Geometry::Line)
            std::erase_if(f.parts, [](const Part& p) { return p.points.size() < 2; });
        if (f.parts.empty()) {
            ++set.skipped;
            return;
        }
        for (auto it = properties.begin(); it != properties.end(); ++it) {
            const QJsonValue v = it.value();
            QString text;
            if (v.isDouble()) {
                const double d = v.toDouble();
                text = d == std::floor(d) && std::abs(d) < 9e15 ? QString::number(qlonglong(d)) : QString::number(d, 'g', 15);
            } else if (v.isBool()) {
                text = v.toBool() ? QStringLiteral("true") : QStringLiteral("false");
            } else if (v.isObject()) {
                text = QString::fromUtf8(QJsonDocument(v.toObject()).toJson(QJsonDocument::Compact));
            } else if (v.isArray()) {
                text = QString::fromUtf8(QJsonDocument(v.toArray()).toJson(QJsonDocument::Compact));
            } else {
                text = v.toString();
            }
            fields.set(f, it.key(), text);
        }
        set.features.push_back(std::move(f));
    };
    const QString type = root.value(QStringLiteral("type")).toString();
    if (type == QLatin1String("FeatureCollection")) {
        for (const QJsonValue& v : root.value(QStringLiteral("features")).toArray())
            addGeometry(addGeometry, v.toObject().value(QStringLiteral("geometry")).toObject(), v.toObject().value(QStringLiteral("properties")).toObject());
    } else if (type == QLatin1String("Feature")) {
        addGeometry(addGeometry, root.value(QStringLiteral("geometry")).toObject(), root.value(QStringLiteral("properties")).toObject());
    } else if (root.contains(QStringLiteral("coordinates")) || root.contains(QStringLiteral("geometries"))) {
        addGeometry(addGeometry, root, {});
    } else {
        return fail(error, tr("this is not a GeoJSON file"));
    }
    fields.finish();
    out.push_back(std::move(set));
    return true;
}

// Escrito à mão: o QJsonObject trocaria a ordem dos campos.
QByteArray geoJsonData(const FeatureSet& set)
{
    const bool degrees = set.crs.kind == Crs::Kind::System && set.crs.cs.projection == geo::Projection::Geographic;
    const int decimals = degrees ? 9 : 4;
    auto quoted = [](const QString& s) {
        const QByteArray a = QJsonDocument(QJsonArray{s}).toJson(QJsonDocument::Compact);
        return a.mid(1, a.size() - 2);
    };
    auto point = [&](const Vertex& v) {
        QByteArray b = '[' + coordinate(v.x, decimals).toLatin1() + ',' + coordinate(v.y, decimals).toLatin1();
        if (set.hasZ)
            b += ',' + coordinate(v.z, 3).toLatin1();
        return b + ']';
    };
    auto list = [&](std::vector<Vertex> pts, bool ring, bool hole) {
        if (ring) { // anel de fora anti-horário (RFC 7946)
            if ((signedArea(pts) < 0) != hole)
                std::reverse(pts.begin(), pts.end());
            pts.push_back(pts.front());
        }
        QByteArray b = "[";
        for (size_t i = 0; i < pts.size(); ++i)
            b += (i ? "," : "") + point(pts[i]);
        return b + ']';
    };
    QByteArray b = "{\"type\":\"FeatureCollection\",\"name\":" + quoted(set.name);
    if (set.crs.kind == Crs::Kind::System && set.crs.cs != Crs::wgs84().cs)
        if (const int epsg = epsgOf(set.crs.cs))
            b += ",\"crs\":{\"type\":\"name\",\"properties\":{\"name\":\"urn:ogc:def:crs:EPSG::" + QByteArray::number(epsg) + "\"}}";
    b += ",\"features\":[\n";
    bool firstFeature = true;
    for (const Feature& f : set.features) {
        if (!firstFeature)
            b += ",\n";
        firstFeature = false;
        b += "{\"type\":\"Feature\",\"properties\":{";
        bool firstField = true;
        for (size_t c = 0; c < set.fields.size(); ++c) {
            if (!firstField)
                b += ',';
            firstField = false;
            const QString& v = f.values[c];
            bool ok = false;
            const double d = set.fields[c].type == Field::Type::Text ? 0.0 : v.toDouble(&ok);
            b += quoted(set.fields[c].name) + ':'
                 + (v.isEmpty() ? QByteArray("null") : ok && std::isfinite(d) ? QByteArray::number(d, 'g', 15) : quoted(v));
        }
        b += "},\"geometry\":{\"type\":\"";
        std::vector<QByteArray> pieces;
        QByteArray type;
        if (f.geometry == Geometry::Polygon) {
            type = "Polygon";
            for (const Part& p : f.parts) {
                if (p.hole && !pieces.empty())
                    pieces.back().chop(1), pieces.back() += ',' + list(p.points, true, true) + ']';
                else
                    pieces.push_back('[' + list(p.points, true, false) + ']');
            }
        } else {
            type = f.geometry == Geometry::Point ? "Point" : "LineString";
            for (const Part& p : f.parts)
                pieces.push_back(f.geometry == Geometry::Point ? point(p.points.front()) : list(p.points, false, false));
        }
        if (pieces.size() == 1) {
            b += type + "\",\"coordinates\":" + pieces[0];
        } else {
            b += "Multi" + type + "\",\"coordinates\":[";
            for (size_t i = 0; i < pieces.size(); ++i)
                b += (i ? "," : "") + pieces[i];
            b += ']';
        }
        b += "}}";
    }
    return b + "\n]}\n";
}

// ---------------------------------------------------------------- GPX (GPS de navegação)

bool readGpx(const QByteArray& data, std::vector<FeatureSet>& out, QString* error)
{
    FeatureSet points, tracks;
    points.name = QStringLiteral("waypoints");
    tracks.name = QStringLiteral("tracks");
    points.crs = tracks.crs = Crs::wgs84();
    FieldCollector pf(points), tf(tracks);
    QXmlStreamReader x(data);
    bool isGpx = false;
    // Um ponto (wpt, trkpt, rtept) com os textos dele.
    auto readPoint = [&](FeatureSet& set, std::vector<std::pair<QString, QString>>* values) {
        Vertex v{x.attributes().value(QLatin1String("lon")).toDouble(), x.attributes().value(QLatin1String("lat")).toDouble(), 0};
        while (x.readNextStartElement()) {
            const QString n = x.name().toString();
            if (n == QLatin1String("ele")) {
                v.z = x.readElementText().toDouble();
                set.hasZ = true;
            } else if (values && (n == QLatin1String("name") || n == QLatin1String("desc") || n == QLatin1String("cmt") || n == QLatin1String("time")))
                values->push_back({n, x.readElementText(QXmlStreamReader::IncludeChildElements).trimmed()});
            else
                x.skipCurrentElement();
        }
        return v;
    };
    while (!x.atEnd()) {
        if (x.readNext() != QXmlStreamReader::StartElement)
            continue;
        const auto n = x.name();
        if (n == QLatin1String("gpx")) {
            isGpx = true;
        } else if (n == QLatin1String("wpt")) {
            std::vector<std::pair<QString, QString>> values;
            Feature f;
            f.geometry = Geometry::Point;
            f.parts = {Part{{readPoint(points, &values)}}};
            for (const auto& [k, v] : values)
                pf.set(f, k, v);
            points.features.push_back(std::move(f));
        } else if (n == QLatin1String("trk") || n == QLatin1String("rte")) {
            Feature f;
            f.geometry = Geometry::Line;
            const bool route = n == QLatin1String("rte");
            if (route)
                f.parts.emplace_back();
            while (x.readNextStartElement()) {
                const auto c = x.name();
                if (c == QLatin1String("name") || c == QLatin1String("desc")) {
                    const QString key = c.toString();
                    tf.set(f, key, x.readElementText(QXmlStreamReader::IncludeChildElements).trimmed());
                } else if (c == QLatin1String("rtept")) {
                    f.parts.back().points.push_back(readPoint(tracks, nullptr));
                } else if (c == QLatin1String("trkseg")) {
                    f.parts.emplace_back();
                    while (x.readNextStartElement()) {
                        if (x.name() == QLatin1String("trkpt"))
                            f.parts.back().points.push_back(readPoint(tracks, nullptr));
                        else
                            x.skipCurrentElement();
                    }
                } else {
                    x.skipCurrentElement();
                }
            }
            std::erase_if(f.parts, [](const Part& p) { return p.points.size() < 2; });
            if (f.parts.empty())
                ++tracks.skipped;
            else
                tracks.features.push_back(std::move(f));
        } else {
            x.skipCurrentElement();
        }
    }
    if (!isGpx)
        return fail(error, x.hasError() ? x.errorString() : tr("this is not a GPX file"));
    pf.finish();
    tf.finish();
    if (!points.features.empty())
        out.push_back(std::move(points));
    if (!tracks.features.empty() || tracks.skipped)
        out.push_back(std::move(tracks));
    return true;
}

} // namespace

void orderRings(std::vector<Part>& parts)
{
    if (std::none_of(parts.begin(), parts.end(), [](const Part& p) { return p.hole; }))
        return;
    auto contains = [](const Part& ring, const Vertex& p) {
        bool in = false;
        const auto& r = ring.points;
        for (size_t i = 0, j = r.size() - 1; i < r.size(); j = i++)
            if ((r[i].y > p.y) != (r[j].y > p.y) && p.x < (r[j].x - r[i].x) * (p.y - r[i].y) / (r[j].y - r[i].y) + r[i].x)
                in = !in;
        return in;
    };
    std::vector<Part> outers, holes;
    for (Part& p : parts)
        (p.hole ? holes : outers).push_back(std::move(p));
    std::vector<std::vector<Part>> of(outers.size());
    std::vector<Part> loose;
    for (Part& h : holes) {
        int best = -1;
        double bestArea = 0;
        for (size_t i = 0; i < outers.size(); ++i) {
            // Um furo pode encostar no contorno: vale a maioria dos vértices.
            size_t inside = 0;
            for (const Vertex& v : h.points)
                inside += contains(outers[i], v);
            const double area = std::abs(signedArea(outers[i].points));
            if (inside * 2 > h.points.size() && (best < 0 || area < bestArea)) {
                best = int(i);
                bestArea = area;
            }
        }
        if (best >= 0) {
            of[size_t(best)].push_back(std::move(h));
        } else { // furo sem contorno em volta: é um polígono
            h.hole = false;
            loose.push_back(std::move(h));
        }
    }
    parts.clear();
    for (size_t i = 0; i < outers.size(); ++i) {
        parts.push_back(std::move(outers[i]));
        for (Part& h : of[i])
            parts.push_back(std::move(h));
    }
    for (Part& p : loose)
        parts.push_back(std::move(p));
}

// ================================================================ FeatureSet

int FeatureSet::fieldIndex(const QString& field) const
{
    for (size_t i = 0; i < fields.size(); ++i)
        if (fields[i].name.compare(field, Qt::CaseInsensitive) == 0)
            return int(i);
    return -1;
}

int FeatureSet::count(Geometry g) const
{
    return int(std::count_if(features.begin(), features.end(), [g](const Feature& f) { return f.geometry == g; }));
}

Box FeatureSet::bounds() const
{
    Box b;
    for (const Feature& f : features)
        for (const Part& p : f.parts)
            for (const Vertex& v : p.points)
                b.add(WorldPoint{v.x, v.y});
    return b;
}

// ================================================================ entrada geral

QString vectorFilter()
{
    return tr("GIS files") + QStringLiteral(" (*.shp *.gpkg *.kml *.kmz *.geojson *.json *.gpx *.tab *.mif *.gml *.gdbtable *.fgb);;")
           + QStringLiteral("Shapefile (*.shp);;GeoPackage (*.gpkg);;KML / KMZ (*.kml *.kmz);;GeoJSON (*.geojson *.json);;GPX (*.gpx);;")
           + tr("Other formats, with QGIS installed") + QStringLiteral(" (*.tab *.mif *.gml *.gdbtable *.fgb);;") + tr("All files (*)");
}

QString vectorExportFilter()
{
    return QStringLiteral("Shapefile (*.shp);;GeoPackage (*.gpkg);;KML (*.kml);;KMZ (*.kmz);;GeoJSON (*.geojson)");
}

bool readVector(const QString& path, std::vector<FeatureSet>& out, QString* error, const Tick& tick)
{
    const QFileInfo info(path);
    if (!info.exists())
        return fail(error, tr("file not found"));
    const QString ext = info.suffix().toLower();
    if (ext == QLatin1String("shp"))
        return readShapefile(path, out, error);
    if (ext == QLatin1String("dbf") || ext == QLatin1String("shx") || ext == QLatin1String("prj") || ext == QLatin1String("cpg")) {
        // Escolheu um dos arquivos que acompanham o .shp.
        const QString shp = sibling(path, QStringLiteral("shp"));
        return shp.isEmpty() ? fail(error, tr("the .shp file is missing")) : readShapefile(shp, out, error);
    }
    if (ext == QLatin1String("gpkg"))
        return readGeoPackage(path, out, error);
    if (ext == QLatin1String("kmz"))
        return readKmz(path, out, error);
    if (ext == QLatin1String("kml") || ext == QLatin1String("geojson") || ext == QLatin1String("json") || ext == QLatin1String("gpx")) {
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly))
            return fail(error, f.errorString());
        const QByteArray data = f.readAll();
        const QString name = info.completeBaseName();
        return ext == QLatin1String("kml")   ? readKml(data, name, out, error)
               : ext == QLatin1String("gpx") ? readGpx(data, out, error)
                                             : readGeoJson(data, name, out, error);
    }
    // Outros formatos: o ogr2ogr do QGIS converte para GeoPackage numa pasta temporária.
    const QString tool = gdalTool(QStringLiteral("ogr2ogr"));
    if (tool.isEmpty())
        return fail(error, tr("this format is read through QGIS, which was not found on this computer. Install QGIS (free) or save the file as "
                              "Shapefile or GeoPackage"));
    QTemporaryDir dir;
    // File Geodatabase é uma pasta .gdb: a pessoa escolhe um arquivo de dentro dela.
    const QString source = info.absolutePath().endsWith(QLatin1String(".gdb"), Qt::CaseInsensitive) ? info.absolutePath() : info.absoluteFilePath();
    const QString converted = dir.filePath(QStringLiteral("converted.gpkg"));
    return runGdal(tool, {QStringLiteral("-f"), QStringLiteral("GPKG"), QStringLiteral("-skipfailures"), converted, source}, tick, error)
           && readGeoPackage(converted, out, error);
}

bool writeVector(const QString& path, const FeatureSet& set, QStringList* files, QString* error)
{
    const QString ext = QFileInfo(path).suffix().toLower();
    bool ok = false;
    if (ext == QLatin1String("shp")) {
        const std::pair<Geometry, const char*> kinds[] = {{Geometry::Point, "_point"}, {Geometry::Line, "_line"}, {Geometry::Polygon, "_polygon"}};
        const int used = int(std::count_if(std::begin(kinds), std::end(kinds), [&](const auto& k) { return set.count(k.first) > 0; }));
        for (const auto& [g, suffix] : kinds) {
            if (!set.count(g))
                continue;
            const QString file = used > 1 ? baseWithoutSuffix(path) + QString::fromLatin1(suffix) + QStringLiteral(".shp") : path;
            if (!writeShapefile(file, set, g, files, error))
                return false;
        }
        return used > 0 || fail(error, tr("nothing to export"));
    }
    if (ext == QLatin1String("gpkg")) {
        ok = writeGeoPackage(path, set, error);
    } else if (ext == QLatin1String("geojson") || ext == QLatin1String("json")) {
        ok = saveBytes(path, geoJsonData(set), error);
    } else if (ext == QLatin1String("kml")) {
        ok = saveBytes(path, kmlData(set), error);
    } else if (ext == QLatin1String("kmz")) {
        QBuffer buffer;
        buffer.open(QIODevice::WriteOnly);
        QZipWriter zip(&buffer);
        zip.setCompressionPolicy(QZipWriter::AlwaysCompress);
        zip.addFile(QStringLiteral("doc.kml"), kmlData(set));
        zip.close();
        ok = saveBytes(path, buffer.data(), error);
    } else {
        return fail(error, tr("unknown file type: .%1").arg(ext));
    }
    if (ok && files)
        *files << path;
    return ok;
}

} // namespace gis
