#include "Gis.h"

#include "ToolManager.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMutex>
#include <QMutexLocker>
#include <QProcess>
#include <QStandardPaths>
#include <QtEndian>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <map>

// Imagens georreferenciadas: GeoTIFF lido aqui mesmo (o Qt do Windows vem sem o leitor de TIFF, e as
// ortofotos são grandes demais para abrir inteiras), world file, e conversão de ECW/JP2 pelo GDAL do QGIS.
namespace gis {

namespace {

QString tr(const char* s) { return QCoreApplication::translate("gis", s); }

bool fail(QString* error, const QString& text)
{
    if (error)
        *error = text;
    return false;
}

// ---------------------------------------------------------------- estrutura do TIFF

struct Ifd
{
    std::map<int, std::vector<double>> numbers;
    std::map<int, QByteArray> texts;
    double num(int tag, double def) const
    {
        const auto it = numbers.find(tag);
        return it == numbers.end() || it->second.empty() ? def : it->second.front();
    }
    int integer(int tag, int def) const { return int(num(tag, def)); }
    int width() const { return integer(256, 0); }
    int height() const { return integer(257, 0); }
};

class TiffFile
{
public:
    bool open(const QString& path, QString* error)
    {
        m_file.setFileName(path);
        if (!m_file.open(QIODevice::ReadOnly))
            return fail(error, m_file.errorString());
        const QByteArray h = m_file.read(16);
        if (h.size() < 8 || (!h.startsWith("II") && !h.startsWith("MM")))
            return fail(error, tr("this is not a TIFF image"));
        little = h[0] == 'I';
        const int magic = int(u(h, 2, 2));
        m_big = magic == 43;
        if (magic != 42 && magic != 43)
            return fail(error, tr("this is not a TIFF image"));
        if (m_big && h.size() < 16)
            return fail(error, tr("the TIFF file is damaged"));
        quint64 at = m_big ? u(h, 8, 8) : u(h, 4, 4);
        for (int n = 0; at && n < 64; ++n) {
            Ifd ifd;
            if (!readIfd(at, ifd))
                break;
            ifds.push_back(std::move(ifd));
        }
        return (!ifds.empty() && ifds[0].width() > 0 && ifds[0].height() > 0) || fail(error, tr("the TIFF file is damaged"));
    }
    QByteArray bytes(quint64 at, quint64 size)
    {
        if (at > quint64(m_file.size()) || size > quint64(m_file.size()) - at || !m_file.seek(qint64(at)))
            return {};
        return m_file.read(qint64(size));
    }
    std::vector<Ifd> ifds;
    bool little = true;

private:
    quint64 u(const QByteArray& b, qsizetype at, int size) const
    {
        const char* p = b.constData() + at;
        switch (size) {
        case 1: return uchar(*p);
        case 2: return little ? qFromLittleEndian<quint16>(p) : qFromBigEndian<quint16>(p);
        case 4: return little ? qFromLittleEndian<quint32>(p) : qFromBigEndian<quint32>(p);
        default: return little ? qFromLittleEndian<quint64>(p) : qFromBigEndian<quint64>(p);
        }
    }
    bool readIfd(quint64& at, Ifd& out)
    {
        const int countSize = m_big ? 8 : 2, entry = m_big ? 20 : 12, offsetSize = m_big ? 8 : 4;
        const QByteArray head = bytes(at, quint64(countSize));
        if (head.size() < countSize)
            return false;
        const quint64 n = u(head, 0, countSize);
        if (n == 0 || n > 4096)
            return false;
        const QByteArray body = bytes(at + quint64(countSize), n * quint64(entry) + quint64(offsetSize));
        if (body.size() < qsizetype(n) * entry + offsetSize)
            return false;
        static const int sizes[] = {0, 1, 1, 2, 4, 8, 1, 1, 2, 4, 8, 4, 8, 4, 0, 0, 8, 8, 8};
        for (quint64 i = 0; i < n; ++i) {
            const qsizetype e = qsizetype(i) * entry;
            const int tag = int(u(body, e, 2)), type = int(u(body, e + 2, 2));
            const quint64 count = u(body, e + 4, m_big ? 8 : 4);
            if (type < 1 || type > 18 || !sizes[type] || count > 100000000)
                continue;
            const quint64 total = count * quint64(sizes[type]);
            const qsizetype inlineAt = e + (m_big ? 12 : 8);
            const QByteArray data = total <= quint64(offsetSize) ? body.mid(inlineAt, qsizetype(total)) : bytes(u(body, inlineAt, offsetSize), total);
            if (quint64(data.size()) < total)
                continue;
            if (type == 2 || type == 7) {
                out.texts[tag] = data;
                continue;
            }
            std::vector<double> v(static_cast<size_t>(count));
            for (quint64 k = 0; k < count; ++k) {
                const qsizetype p = qsizetype(k) * sizes[type];
                const quint64 raw = u(data, p, type == 5 || type == 10 ? 4 : sizes[type]);
                double x = double(raw);
                if (type == 5 || type == 10) {
                    const quint64 den = u(data, p + 4, 4);
                    x = den ? double(raw) / double(den) : 0.0;
                } else if (type == 6) {
                    x = qint8(raw);
                } else if (type == 8) {
                    x = qint16(raw);
                } else if (type == 9) {
                    x = qint32(raw);
                } else if (type == 11) {
                    const auto bits = quint32(raw);
                    float f;
                    std::memcpy(&f, &bits, 4);
                    x = double(f);
                } else if (type == 12) {
                    std::memcpy(&x, &raw, 8);
                }
                v[size_t(k)] = x;
            }
            out.numbers[tag] = std::move(v);
        }
        at = u(body, qsizetype(n) * entry, offsetSize);
        return true;
    }
    QFile m_file;
    bool m_big = false;
};

// ---------------------------------------------------------------- descompressão

bool unpackBits(const QByteArray& in, QByteArray& out, qsizetype expected)
{
    out.reserve(expected);
    for (qsizetype i = 0; i < in.size() && out.size() < expected;) {
        const int n = qint8(in[i++]);
        if (n >= 0) {
            out += in.mid(i, n + 1);
            i += n + 1;
        } else if (n != -128 && i < in.size()) {
            out += QByteArray(1 - n, in[i++]);
        }
    }
    return true;
}

bool lzw(const QByteArray& in, QByteArray& out, qsizetype expected)
{
    struct Entry
    {
        int previous;
        int length;
        uchar last, first;
    };
    std::vector<Entry> table(4097);
    for (int i = 0; i < 256; ++i)
        table[size_t(i)] = {-1, 1, uchar(i), uchar(i)};
    out.resize(expected);
    char* const base = out.data();
    qsizetype size = 0;
    int next = 258, bits = 9, old = -1;
    quint32 buffer = 0;
    int have = 0;
    for (qsizetype i = 0; size < expected;) {
        while (have < bits && i < in.size()) {
            buffer = (buffer << 8) | uchar(in[i++]);
            have += 8;
        }
        if (have < bits)
            break;
        const int code = int((buffer >> (have - bits)) & ((1u << bits) - 1));
        have -= bits;
        if (code == 257)
            break;
        if (code == 256) {
            next = 258;
            bits = 9;
            old = -1;
            continue;
        }
        if (code > next || (code == next && old < 0) || (old < 0 && code > 255))
            return false;
        if (old >= 0 && next < 4096) {
            const Entry& o = table[size_t(old)];
            table[size_t(next)] = {old, o.length + 1, code == next ? o.first : table[size_t(code)].first, o.first};
            ++next;
        }
        const int length = table[size_t(code)].length;
        qsizetype at = size + length;
        for (int c = code; c >= 0 && at > size; c = table[size_t(c)].previous)
            if (--at < expected)
                base[at] = char(table[size_t(c)].last);
        size += length;
        if (next + 1 >= (1 << bits) && bits < 12)
            ++bits;
        old = code;
    }
    std::memset(base + std::min(size, expected), 0, size_t(expected - std::min(size, expected)));
    return true;
}

QByteArray inflate(const QByteArray& in, qsizetype expected)
{
    QByteArray framed(4, '\0');
    qToBigEndian<quint32>(quint32(expected), framed.data());
    return qUncompress(framed + in);
}

// ---------------------------------------------------------------- pixels

struct Layout
{
    int w = 0, h = 0, spp = 1, bits = 8, format = 1, compression = 1, photometric = 1, predictor = 1;
    bool planar = false, tiled = false;
    int blockW = 0, blockH = 0;
    bool alpha = false;
};

bool layoutOf(const Ifd& d, Layout& l, QString* error)
{
    l.w = d.width();
    l.h = d.height();
    l.spp = std::max(1, d.integer(277, 1));
    l.bits = d.integer(258, 1);
    l.format = d.integer(339, 1);
    l.compression = d.integer(259, 1);
    l.photometric = d.integer(262, 1);
    l.predictor = d.integer(317, 1);
    l.planar = d.integer(284, 1) == 2 && l.spp > 1;
    l.tiled = d.numbers.count(324) > 0;
    l.blockW = l.tiled ? d.integer(322, 0) : l.w;
    l.blockH = l.tiled ? d.integer(323, 0) : int(std::min<double>(l.h, d.num(278, l.h)));
    const int colors = l.photometric == 2 || l.photometric == 6 ? 3 : 1;
    if (const auto it = d.numbers.find(338); it != d.numbers.end() && l.spp > colors)
        l.alpha = it->second[0] == 1 || it->second[0] == 2;
    const bool sizes = l.w > 0 && l.h > 0 && l.blockW > 0 && l.blockH > 0 && l.blockW <= 1 << 20 && l.spp <= 64;
    const bool depth = l.bits == 8 || l.bits == 16 || l.bits == 32 || l.bits == 64 || ((l.bits == 1 || l.bits == 2 || l.bits == 4) && l.spp == 1);
    const bool color = (l.photometric <= 3 && l.spp >= colors) || (l.photometric == 6 && l.compression == 7);
    const bool packed = l.compression == 1 || l.compression == 5 || l.compression == 7 || l.compression == 8 || l.compression == 32946 || l.compression == 32773;
    if (!sizes)
        return fail(error, tr("the TIFF file is damaged"));
    if (!depth || !color || !packed || (l.compression == 7 && l.bits != 8))
        return fail(error, tr("this kind of TIFF compression or color is not supported"));
    return true;
}

// Desfaz a compressão e o "predictor" de um bloco; amostras de 16 bits ou mais ficam na ordem do processador.
QByteArray decodeBlock(TiffFile& f, const Ifd& d, const Layout& l, size_t index, int rows)
{
    const auto offsets = d.numbers.find(l.tiled ? 324 : 273), counts = d.numbers.find(l.tiled ? 325 : 279);
    if (offsets == d.numbers.end() || index >= offsets->second.size())
        return {};
    const int samples = l.planar ? 1 : l.spp;
    const qsizetype rowBytes = (qsizetype(l.blockW) * samples * l.bits + 7) / 8;
    const qsizetype expected = rowBytes * rows;
    const auto size = counts != d.numbers.end() && index < counts->second.size() ? quint64(counts->second[index]) : quint64(expected);
    if (size == 0)
        return {}; // bloco vazio (GDAL "sparse")
    const QByteArray raw = f.bytes(quint64(offsets->second[index]), size);
    if (raw.isEmpty())
        return {};
    QByteArray out;
    if (l.compression == 1) {
        out = raw;
    } else if (l.compression == 5) {
        if (!lzw(raw, out, expected))
            return {};
    } else if (l.compression == 32773) {
        unpackBits(raw, out, expected);
    } else if (l.compression == 7) {
        // Junta as tabelas do arquivo com o bloco; o marcador Adobe diz se é RGB ou YCbCr.
        QByteArray jpeg = QByteArray::fromHex("ffd8");
        if (samples == 3)
            jpeg += QByteArray::fromHex(l.photometric == 6 ? "ffee000e41646f626500640000000001" : "ffee000e41646f626500640000000000");
        if (const auto t = d.texts.find(347); t != d.texts.end() && t->second.size() > 4)
            jpeg += t->second.mid(2, t->second.size() - 4);
        jpeg += raw.mid(2);
        const QImage img = QImage::fromData(jpeg, "JPG");
        if (img.isNull() || (samples != 1 && samples != 3))
            return {};
        const QImage plain = img.convertToFormat(samples == 1 ? QImage::Format_Grayscale8 : QImage::Format_RGB888);
        out = QByteArray(expected, '\0');
        for (int y = 0; y < std::min(rows, plain.height()); ++y)
            std::memcpy(out.data() + y * rowBytes, plain.constScanLine(y), size_t(std::min<qsizetype>(rowBytes, qsizetype(plain.width()) * samples)));
        return out;
    } else {
        out = inflate(raw, expected);
    }
    if (out.size() < expected)
        out += QByteArray(expected - out.size(), '\0');
    const qsizetype perRow = qsizetype(l.blockW) * samples;
    if (l.predictor == 3 && (l.bits == 32 || l.bits == 64)) {
        // Ponto flutuante: bytes separados por peso, do mais alto para o mais baixo.
        const int bytes = l.bits / 8;
        QByteArray row(rowBytes, '\0');
        for (int y = 0; y < rows; ++y) {
            auto* p = reinterpret_cast<uchar*>(out.data()) + y * rowBytes;
            for (qsizetype i = samples; i < rowBytes; ++i)
                p[i] = uchar(p[i] + p[i - samples]);
            for (qsizetype i = 0; i < perRow; ++i)
                for (int b = 0; b < bytes; ++b)
                    row[i * bytes + (Q_BYTE_ORDER == Q_LITTLE_ENDIAN ? bytes - 1 - b : b)] = char(p[b * perRow + i]);
            std::memcpy(p, row.constData(), size_t(rowBytes));
        }
        return out;
    }
    if (l.bits >= 16 && f.little != (Q_BYTE_ORDER == Q_LITTLE_ENDIAN)) {
        const int bytes = l.bits / 8;
        for (qsizetype i = 0; i + bytes <= out.size(); i += bytes)
            std::reverse(out.data() + i, out.data() + i + bytes);
    }
    if (l.predictor == 2 && l.bits >= 8 && l.bits <= 32) {
        for (int y = 0; y < rows; ++y) {
            char* p = out.data() + y * rowBytes;
            auto run = [&](auto* v) {
                using T = std::remove_reference_t<decltype(*v)>;
                for (qsizetype i = samples; i < perRow; ++i)
                    v[i] = T(v[i] + v[i - samples]);
            };
            if (l.bits == 8)
                run(reinterpret_cast<quint8*>(p));
            else if (l.bits == 16)
                run(reinterpret_cast<quint16*>(p));
            else
                run(reinterpret_cast<quint32*>(p));
        }
    }
    return out;
}

double sampleAt(const char* row, qsizetype i, const Layout& l)
{
    switch (l.bits) {
    case 8: return l.format == 2 ? double(qint8(row[i])) : double(uchar(row[i]));
    case 16: {
        quint16 v;
        std::memcpy(&v, row + i * 2, 2);
        return l.format == 2 ? double(qint16(v)) : double(v);
    }
    case 32: {
        quint32 v;
        std::memcpy(&v, row + i * 4, 4);
        if (l.format == 3) {
            float x;
            std::memcpy(&x, &v, 4);
            return double(x);
        }
        return l.format == 2 ? double(qint32(v)) : double(v);
    }
    case 64: {
        double x;
        std::memcpy(&x, row + i * 8, 8);
        return x;
    }
    default: return (uchar(row[i * l.bits / 8]) >> (8 - l.bits - int(i * l.bits % 8))) & ((1 << l.bits) - 1);
    }
}

// Percorre as linhas de uma parte da imagem, lendo só os blocos dela: f(linha, amostra(x, banda)).
template <class F> bool eachRow(TiffFile& file, const Ifd& d, const Layout& l, const QRect& part, F f)
{
    const int across = (l.w + l.blockW - 1) / l.blockW, down = (l.h + l.blockH - 1) / l.blockH;
    const int bands = l.planar ? l.spp : 1;
    bool any = false;
    std::vector<QByteArray> blocks(static_cast<size_t>(across * bands));
    const int endX = part.x() + part.width(), endY = part.y() + part.height();
    for (int by = part.y() / l.blockH; by <= (endY - 1) / l.blockH; ++by) {
        const int rows = l.tiled ? l.blockH : std::min(l.blockH, l.h - by * l.blockH);
        for (int b = 0; b < bands; ++b)
            for (int bx = part.x() / l.blockW; bx <= (endX - 1) / l.blockW; ++bx) {
                QByteArray& block = blocks[size_t(b * across + bx)];
                block = decodeBlock(file, d, l, size_t(b) * size_t(across) * size_t(down) + size_t(by) * size_t(across) + size_t(bx), rows);
                any |= !block.isEmpty();
            }
        const int samples = l.planar ? 1 : l.spp;
        const qsizetype rowBytes = (qsizetype(l.blockW) * samples * l.bits + 7) / 8;
        for (int y = std::max(0, part.y() - by * l.blockH); y < std::min(rows, endY - by * l.blockH); ++y) {
            // sample(x, banda): NaN onde o bloco não existe.
            f(by * l.blockH + y, [&](int x, int band) {
                const QByteArray& block = blocks[size_t((l.planar ? band * across : 0) + x / l.blockW)];
                if (block.isEmpty())
                    return double(NAN);
                const qsizetype i = qsizetype(x % l.blockW) * samples + (l.planar ? 0 : band);
                return sampleAt(block.constData() + y * rowBytes, i, l);
            });
        }
    }
    return any;
}

// ---------------------------------------------------------------- georreferência do GeoTIFF

bool geoOf(const Ifd& d, RasterInfo& out)
{
    const auto scale = d.numbers.find(33550), tie = d.numbers.find(33922), matrix = d.numbers.find(34264), keys = d.numbers.find(34735);
    if (matrix != d.numbers.end() && matrix->second.size() >= 16) {
        const auto& m = matrix->second;
        out.right = {m[0], m[4]};
        out.down = {m[1], m[5]};
        out.topLeft = {m[3], m[7]};
    } else if (scale != d.numbers.end() && scale->second.size() >= 2 && tie != d.numbers.end() && tie->second.size() >= 6) {
        const auto &s = scale->second, &t = tie->second;
        out.right = {s[0], 0};
        out.down = {0, -s[1]};
        out.topLeft = {t[3] - t[0] * s[0], t[4] + t[1] * s[1]};
    } else {
        return false;
    }
    if (keys != d.numbers.end() && keys->second.size() >= 4) {
        const auto& k = keys->second;
        const QByteArray ascii = d.texts.count(34737) ? d.texts.at(34737) : QByteArray();
        int model = 0, geographic = 0, projected = 0;
        QStringList names;
        for (size_t i = 4; i + 3 < k.size(); i += 4) {
            const int id = int(k[i]), location = int(k[i + 1]), count = int(k[i + 2]), value = int(k[i + 3]);
            if (location == 34737)
                names << QString::fromLatin1(ascii.mid(value, count)).remove(QLatin1Char('|')).trimmed();
            else if (location != 0)
                continue;
            else if (id == 1024)
                model = value;
            else if (id == 1025 && value == 2) // coordenada no centro do pixel
                out.topLeft = out.topLeft - (out.right + out.down) * 0.5;
            else if (id == 2048)
                geographic = value;
            else if (id == 3072)
                projected = value;
        }
        if (model == 2)
            out.crs = crsFromEpsg(geographic);
        else if (projected && projected != 32767)
            out.crs = crsFromEpsg(projected);
        for (const QString& n : names) {
            if (out.crs.known())
                break;
            const qsizetype esri = n.indexOf(QLatin1String("PROJCS"));
            const Crs c = esri >= 0 ? crsFromWkt(n.mid(esri)) : crsFromName(n);
            if (c.known() || out.crs.label.isEmpty())
                out.crs = c;
        }
    }
    return true;
}

} // namespace

QString rasterFilter()
{
    return tr("Images") + QStringLiteral(" (*.tif *.tiff *.jpg *.jpeg *.png *.bmp *.gif *.ecw *.jp2 *.j2k *.sid *.img *.vrt);;")
           + QStringLiteral("GeoTIFF (*.tif *.tiff);;JPEG (*.jpg *.jpeg);;PNG (*.png);;ECW (*.ecw);;JPEG 2000 (*.jp2 *.j2k);;MrSID (*.sid);;")
           + tr("All files (*)");
}

bool readRasterInfo(const QString& path, RasterInfo& out, QString* error)
{
    out = RasterInfo();
    const QFileInfo info(path);
    if (!info.exists())
        return fail(error, tr("file not found"));
    const QString ext = info.suffix().toLower();
    if (ext == QLatin1String("tif") || ext == QLatin1String("tiff")) {
        TiffFile t;
        if (!t.open(path, error))
            return false;
        out.size = {t.ifds[0].width(), t.ifds[0].height()};
        if (geoOf(t.ifds[0], out)) {
            out.georeferenced = true;
            out.source = QStringLiteral("GeoTIFF");
        }
    } else {
        QImageReader r(path);
        r.setDecideFormatFromContent(true);
        out.size = r.size();
        if (!out.size.isValid() || out.size.isEmpty())
            return fail(error, r.error() == QImageReader::UnknownError ? tr("unknown image format") : r.errorString());
    }
    WorldPoint o, u, v;
    if (!out.georeferenced && ToolManager::readWorldFile(path, out.size, o, u, v)) {
        out.georeferenced = true;
        out.source = QStringLiteral("World file");
        out.topLeft = o + v;
        out.right = u * (1.0 / out.size.width());
        out.down = v * (-1.0 / out.size.height());
    }
    if (!out.crs.known())
        for (const char* e : {"prj", "PRJ"}) {
            QFile f(info.absolutePath() + QLatin1Char('/') + info.completeBaseName() + QLatin1Char('.') + QLatin1String(e));
            if (f.open(QIODevice::ReadOnly)) {
                out.crs = crsFromWkt(QString::fromUtf8(f.readAll()));
                break;
            }
        }
    return true;
}

Placement place(const RasterInfo& info, const std::optional<geo::CoordSystem>& drawing)
{
    const double w = info.size.width(), h = info.size.height();
    auto at = [&](double fx, double fy) { // fração da imagem, a partir do canto de cima à esquerda
        const WorldPoint p = info.topLeft + info.right * (w * fx) + info.down * (h * fy);
        return drawing && info.crs.known() ? toDrawing(info.crs, *drawing, p) : p;
    };
    // Melhor transformação afim por uma grade de 5 x 5 pontos (os desvios se dividem pela imagem toda).
    constexpr int kGrid = 5;
    const WorldPoint ref = at(0.5, 0.5);
    WorldPoint sum{0, 0}, sx{0, 0}, sy{0, 0};
    double sxx = 0;
    for (int i = 0; i < kGrid; ++i)
        for (int j = 0; j < kGrid; ++j) {
            const double x = i / double(kGrid - 1) - 0.5, y = j / double(kGrid - 1) - 0.5;
            const WorldPoint p = at(x + 0.5, y + 0.5) - ref;
            sum = sum + p;
            sx = sx + p * x;
            sy = sy + p * y;
            sxx += x * x;
        }
    const WorldPoint center = ref + sum * (1.0 / (kGrid * kGrid)), right = sx * (1.0 / sxx), down = sy * (1.0 / sxx);
    Placement out;
    out.u = right;
    out.v = {-down.x, -down.y};
    out.origin = center - right * 0.5 + down * 0.5;
    for (int i = 0; i < kGrid; ++i)
        for (int j = 0; j < kGrid; ++j) {
            const double x = i / double(kGrid - 1) - 0.5, y = j / double(kGrid - 1) - 0.5;
            out.error = std::max(out.error, distance(center + right * x + down * y, at(x + 0.5, y + 0.5)));
        }
    return out;
}

namespace {
// Imagens com mais de 8 bits: a faixa de valores que vira 0 a 255. Guardada para que os
// pedaços lidos depois saiam com o mesmo contraste da imagem inteira.
QMutex s_stretchLock;
std::map<QString, std::pair<double, double>> s_stretch;

// Lê uma parte da imagem (part, de 0 a 1 a partir do canto de cima à esquerda; volta com o
// que foi lido de fato). side: lado maior que a imagem INTEIRA teria na resolução pedida.
QImage readTiffPart(const QString& path, QRectF& part, double side, QSize* original, QString* error)
{
    TiffFile t;
    if (!t.open(path, error))
        return {};
    const Ifd& first = t.ifds[0];
    if (original)
        *original = {first.width(), first.height()};
    // Pirâmide (overview): a menor imagem que ainda chega ao tamanho pedido.
    const double wanted = std::min(side, double(std::max(first.width(), first.height())));
    size_t chosen = 0;
    for (size_t i = 1; i < t.ifds.size(); ++i) {
        const Ifd& d = t.ifds[i];
        const int kind = d.integer(254, 0), reach = std::max(d.width(), d.height());
        if ((kind & 1) && !(kind & 4) && reach >= wanted && reach < std::max(t.ifds[chosen].width(), t.ifds[chosen].height()))
            chosen = i;
    }
    const Ifd& d = t.ifds[chosen];
    Layout l;
    if (!layoutOf(d, l, error))
        return {};
    // Faixa única sem compressão: vira faixas de poucas linhas, para não ler tudo de uma vez.
    Ifd split;
    const Ifd* source = &d;
    if (l.compression == 1 && !l.tiled && l.blockH > 64) {
        split = d;
        const qsizetype rowBytes = (qsizetype(l.w) * (l.planar ? 1 : l.spp) * l.bits + 7) / 8;
        std::vector<double> offsets, counts;
        for (size_t s = 0; s < d.numbers.at(273).size(); ++s) {
            const int rows = std::min(l.blockH, l.h - int(s % size_t((l.h + l.blockH - 1) / l.blockH)) * l.blockH);
            if (l.blockH < l.h && l.blockH % 64) { // faixas que não dividem certo: deixa como está
                offsets.clear();
                break;
            }
            for (int y = 0; y < rows; y += 64) {
                offsets.push_back(d.numbers.at(273)[s] + double(y) * double(rowBytes));
                counts.push_back(double(std::min(64, rows - y)) * double(rowBytes));
            }
        }
        if (!offsets.empty()) {
            split.numbers[273] = std::move(offsets);
            split.numbers[279] = std::move(counts);
            l.blockH = 64;
            source = &split;
        }
    }
    const QRect all(0, 0, l.w, l.h);
    const QRect box = QRect(QPoint(int(std::floor(part.left() * l.w)), int(std::floor(part.top() * l.h))),
                            QPoint(int(std::ceil(part.right() * l.w)) - 1, int(std::ceil(part.bottom() * l.h)) - 1)).intersected(all);
    if (box.isEmpty())
        return {};
    part = QRectF(double(box.x()) / l.w, double(box.y()) / l.h, double(box.width()) / l.w, double(box.height()) / l.h);
    bool hasNoData = false;
    double noData = 0;
    if (const auto it = first.texts.find(42113); it != first.texts.end())
        noData = QString::fromLatin1(it->second).remove(QChar(0)).trimmed().toDouble(&hasNoData);
    const int colors = (l.photometric == 2 || l.photometric == 6) ? 3 : 1;
    auto isNoData = [&](double v) { return !std::isfinite(v) || (hasNoData && v == noData); };

    // Mais de 8 bits (ortofoto de 16 bits, modelo de elevação): a faixa de valores vira 0 a 255.
    double lo = 0, hi = l.bits < 8 && l.photometric != 3 ? (1 << l.bits) - 1 : 255;
    if (l.bits > 8) {
        const QFileInfo info(path);
        const QString key = info.absoluteFilePath() + QLatin1Char('|') + QString::number(info.lastModified().toMSecsSinceEpoch());
        QMutexLocker lock(&s_stretchLock);
        if (const auto known = s_stretch.find(key); known != s_stretch.end()) {
            lo = known->second.first;
            hi = known->second.second;
        } else {
            lo = INFINITY;
            hi = -INFINITY;
            const int stepX = std::max(1, l.w / 1000), stepY = std::max(1, l.h / 1000);
            std::vector<double> sample;
            eachRow(t, *source, l, all, [&](int y, auto value) {
                if (y % stepY)
                    return;
                for (int x = 0; x < l.w; x += stepX)
                    for (int c = 0; c < colors; ++c)
                        if (const double v = value(x, c); !isNoData(v))
                            sample.push_back(v);
            });
            if (sample.size() > 10) { // corta 1% de cada ponta: um pixel perdido não estraga o contraste
                std::sort(sample.begin(), sample.end());
                lo = sample[sample.size() / 100];
                hi = sample[sample.size() - 1 - sample.size() / 100];
            }
            if (!(hi > lo)) {
                lo = std::isfinite(lo) ? lo - 1 : 0;
                hi = lo + 2;
            }
            s_stretch[key] = {lo, hi};
        }
    }
    const auto palette = first.numbers.find(320);
    const std::vector<double>* map = l.photometric == 3 && palette != first.numbers.end() ? &palette->second : nullptr;
    const size_t entries = map ? map->size() / 3 : 0;

    const double factor = std::max(1.0, double(std::max(l.w, l.h)) / side);
    const int outW = std::max(1, int(box.width() / factor)), outH = std::max(1, int(box.height() / factor));
    auto cell = [](int i, int out, int in) { return int(qint64(i) * out / in); }; // pixel do arquivo -> da tela
    QImage img(outW, outH, l.alpha || hasNoData ? QImage::Format_ARGB32 : QImage::Format_RGB32);
    if (img.isNull()) {
        fail(error, tr("not enough memory for this image"));
        return {};
    }
    img.fill(l.alpha || hasNoData ? Qt::transparent : Qt::white);
    std::vector<quint32> sum(size_t(outW) * 5, 0);
    const double gain = 255.0 / (hi - lo);
    const bool plain8 = l.bits == 8 && l.format != 2;
    // Reduzindo muito: a média de alguns pixels de cada quadro basta (o primeiro e um a cada step).
    const int step = std::max(1, int(factor / 2));
    std::vector<std::pair<int, size_t>> columns;
    for (int x = 0, run = 0; x < box.width(); ++x) {
        run = x && cell(x, outW, box.width()) == cell(x - 1, outW, box.width()) ? run + 1 : 0;
        if (run % step == 0)
            columns.push_back({box.x() + x, size_t(cell(x, outW, box.width())) * 5});
    }
    int rowRun = -1;
    const bool any = eachRow(t, *source, l, box, [&](int line0, auto value) {
        const int y = line0 - box.y();
        const int outY = cell(y, outH, box.height());
        rowRun = y && outY == cell(y - 1, outH, box.height()) ? rowRun + 1 : 0;
        for (size_t k = 0; k < columns.size() && rowRun % step == 0; ++k) {
            const int x = columns[k].first;
            quint32 rgb[3];
            const double first0 = value(x, 0);
            bool empty = isNoData(first0);
            if (map) {
                const auto i = size_t(empty ? 0 : first0);
                for (size_t c = 0; c < 3; ++c)
                    rgb[c] = i < entries ? quint32((*map)[c * entries + i]) >> 8 : 0;
            } else {
                for (int c = 0; c < colors; ++c) {
                    const double v = c ? value(x, c) : first0;
                    empty = empty && isNoData(v);
                    rgb[c] = plain8 ? quint32(std::isfinite(v) ? v : 0) : quint32(std::clamp(std::isfinite(v) ? (v - lo) * gain : 0.0, 0.0, 255.0));
                }
                if (colors == 1) {
                    if (l.photometric == 0)
                        rgb[0] = 255 - rgb[0];
                    rgb[1] = rgb[2] = rgb[0];
                }
            }
            if (l.alpha && !empty) {
                const double a = value(x, map ? 1 : colors);
                empty = !std::isfinite(a) || a < (l.bits == 8 ? 128 : 1);
            }
            if (empty)
                continue;
            quint32* s = &sum[columns[k].second];
            s[0] += rgb[0];
            s[1] += rgb[1];
            s[2] += rgb[2];
            ++s[3];
        }
        if (y == box.height() - 1 || cell(y + 1, outH, box.height()) != outY) {
            auto* line = reinterpret_cast<QRgb*>(img.scanLine(outY));
            for (int x = 0; x < outW; ++x)
                if (quint32* s = &sum[size_t(x) * 5]; s[3])
                    line[x] = qRgb(int(s[0] / s[3]), int(s[1] / s[3]), int(s[2] / s[3]));
            std::fill(sum.begin(), sum.end(), 0u);
        }
    });
    if (!any) {
        fail(error, tr("could not read the pixels of the image"));
        return {};
    }
    return img;
}
} // namespace

QImage readTiff(const QString& path, int maxSide, QSize* original, QString* error)
{
    QRectF whole(0, 0, 1, 1);
    return readTiffPart(path, whole, maxSide, original, error);
}

QImage readImagePart(const QString& path, QRectF& part, double side)
{
    part = part.intersected(QRectF(0, 0, 1, 1));
    if (part.isEmpty() || side < 1)
        return {};
    const QString ext = QFileInfo(path).suffix().toLower();
    if (ext == QLatin1String("tif") || ext == QLatin1String("tiff"))
        if (const QImage img = readTiffPart(path, part, side, nullptr, nullptr); !img.isNull())
            return img;
    QImageReader reader(path);
    reader.setDecideFormatFromContent(true);
    const QSize size = reader.size();
    if (size.isEmpty())
        return {};
    const QRect box = QRect(QPoint(int(part.left() * size.width()), int(part.top() * size.height())),
                            QPoint(int(std::ceil(part.right() * size.width())) - 1, int(std::ceil(part.bottom() * size.height())) - 1))
                          .intersected(QRect(QPoint(0, 0), size));
    if (box.isEmpty())
        return {};
    part = QRectF(double(box.x()) / size.width(), double(box.y()) / size.height(), double(box.width()) / size.width(), double(box.height()) / size.height());
    reader.setClipRect(box);
    if (const double factor = std::max(size.width(), size.height()) / side; factor > 1)
        reader.setScaledSize(QSize(std::max(1, int(box.width() / factor)), std::max(1, int(box.height() / factor))));
    return reader.read();
}

// ---------------------------------------------------------------- GDAL do QGIS

QString gdalTool(const QString& name)
{
    if (const QString p = QStandardPaths::findExecutable(name); !p.isEmpty())
        return p;
#ifdef Q_OS_WIN
    QStringList roots;
    for (const char* v : {"ProgramFiles", "ProgramW6432"}) {
        const QDir programs(qEnvironmentVariable(v));
        if (!programs.exists() || qEnvironmentVariable(v).isEmpty())
            continue;
        for (const QString& d : programs.entryList({QStringLiteral("QGIS*")}, QDir::Dirs, QDir::Name | QDir::Reversed))
            roots << programs.filePath(d);
    }
    roots << QStringLiteral("C:/OSGeo4W") << QStringLiteral("C:/OSGeo4W64");
    for (const QString& r : roots)
        if (const QString exe = r + QStringLiteral("/bin/") + name + QStringLiteral(".exe"); QFileInfo::exists(exe))
            return exe;
#endif
    return QString();
}

bool runGdal(const QString& tool, const QStringList& args, const Tick& tick, QString* error)
{
    QProcess p;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
#ifdef Q_OS_WIN
    // O QGIS acerta estas pastas no .bat dele; aqui é o programa que chama direto.
    QDir root(QFileInfo(tool).absolutePath());
    root.cdUp();
    auto folder = [&](const char* variable, std::initializer_list<const char*> places) {
        for (const char* s : places)
            if (QFileInfo::exists(root.filePath(QLatin1String(s)))) {
                env.insert(QLatin1String(variable), QDir::toNativeSeparators(root.filePath(QLatin1String(s))));
                return;
            }
    };
    folder("GDAL_DATA", {"apps/gdal/share/gdal", "share/gdal"});
    folder("GDAL_DRIVER_PATH", {"apps/gdal/lib/gdalplugins", "bin/gdalplugins"});
    folder("PROJ_LIB", {"share/proj"});
    folder("PROJ_DATA", {"share/proj"});
    env.insert(QStringLiteral("PATH"), QDir::toNativeSeparators(QFileInfo(tool).absolutePath()) + QLatin1Char(';') + env.value(QStringLiteral("PATH")));
#endif
    p.setProcessEnvironment(env);
    p.setProcessChannelMode(QProcess::SeparateChannels);
    p.setStandardOutputFile(QProcess::nullDevice());
    p.start(tool, args);
    if (!p.waitForStarted())
        return fail(error, p.errorString());
    while (!p.waitForFinished(100) && p.state() != QProcess::NotRunning)
        if (tick && !tick()) {
            p.kill();
            p.waitForFinished(3000);
            return fail(error, tr("canceled"));
        }
    if (p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0)
        return true;
    const QString text = QString::fromLocal8Bit(p.readAllStandardError()).trimmed();
    return fail(error, text.isEmpty() ? tr("the conversion failed") : text.section(QLatin1Char('\n'), 0, 2));
}

bool needsConversion(const QString& imagePath)
{
    static const QStringList ext = {QStringLiteral("ecw"), QStringLiteral("jp2"), QStringLiteral("j2k"), QStringLiteral("sid"), QStringLiteral("img"), QStringLiteral("vrt")};
    return ext.contains(QFileInfo(imagePath).suffix().toLower());
}

namespace {
// Imagem grande sem versões reduzidas dentro do arquivo: abrir exige ler todos os pixels.
bool needsPyramid(const QString& tiff)
{
    TiffFile t;
    return t.open(tiff, nullptr) && t.ifds.size() == 1 && std::max(t.ifds[0].width(), t.ifds[0].height()) > 8192;
}

// Grava as versões reduzidas (1/2, 1/4, 1/8...) dentro do TIFF.
bool addPyramid(const QString& tool, const QString& tiff, const Tick& tick, QString* error)
{
    return runGdal(tool, {QStringLiteral("-q"), QStringLiteral("-r"), QStringLiteral("average"), QStringLiteral("--config"), QStringLiteral("GDAL_NUM_THREADS"),
                          QStringLiteral("ALL_CPUS"), tiff, QStringLiteral("2"), QStringLiteral("4"), QStringLiteral("8"), QStringLiteral("16")},
                   tick, error);
}
} // namespace

QString convertRaster(const QString& path, const Tick& tick, QString* error)
{
    const QFileInfo info(path);
    if (!info.exists()) {
        fail(error, tr("file not found"));
        return {};
    }
    // A cópia fica na pasta de dados do programa, e não ao lado da imagem: antivírus e a
    // proteção do Windows barram a troca de nome de um .tif na Área de Trabalho e nos Documentos.
    const QString base = info.completeBaseName() + QLatin1Char('_') + info.suffix().toLower();
    if (const QFileInfo beside(info.absolutePath() + QLatin1Char('/') + base + QStringLiteral(".tif"));
        beside.exists() && beside.lastModified() >= info.lastModified())
        return beside.absoluteFilePath();
    const QDir folder(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + QStringLiteral("/images"));
    if (!folder.mkpath(QStringLiteral("."))) {
        fail(error, tr("could not write the file"));
        return {};
    }
    // O código no nome separa imagens de mesmo nome em pastas diferentes e versões da mesma imagem.
    const QString id = info.absoluteFilePath() + QLatin1Char('|') + QString::number(info.size()) + QLatin1Char('|') + QString::number(info.lastModified().toMSecsSinceEpoch());
    const QString hash = QString::fromLatin1(QCryptographicHash::hash(id.toUtf8(), QCryptographicHash::Sha1).toHex().left(8));
    const QString out = folder.filePath(base + QLatin1Char('_') + hash + QStringLiteral(".tif"));
    const QString temp = out + QStringLiteral(".tmp.tif");
    const QString pyramid = gdalTool(QStringLiteral("gdaladdo"));
    if (QFileInfo::exists(out)) {
        // Cópia feita antes das versões reduzidas: completa numa cópia, e se não der usa como está.
        if (!pyramid.isEmpty() && needsPyramid(out)) {
            QFile::remove(temp);
            if (!QFile::copy(out, temp) || !addPyramid(pyramid, temp, tick, nullptr) || !QFile::remove(out) || !QFile::rename(temp, out))
                QFile::remove(temp);
        }
        if (QFileInfo::exists(out))
            return out;
    }
    const QString tool = gdalTool(QStringLiteral("gdal_translate"));
    if (tool.isEmpty()) {
        fail(error, tr("%1 images are converted through QGIS, which was not found on this computer. Install QGIS (free) or save the image as GeoTIFF")
                        .arg(info.suffix().toUpper()));
        return {};
    }
    bool ok = runGdal(tool, {QStringLiteral("-q"), QStringLiteral("-of"), QStringLiteral("GTiff"), QStringLiteral("-co"), QStringLiteral("COMPRESS=DEFLATE"),
                                   QStringLiteral("-co"), QStringLiteral("PREDICTOR=2"), QStringLiteral("-co"), QStringLiteral("TILED=YES"), QStringLiteral("-co"),
                                   QStringLiteral("BIGTIFF=IF_SAFER"), QStringLiteral("-co"), QStringLiteral("NUM_THREADS=ALL_CPUS"), info.absoluteFilePath(), temp},
                            tick, error);
    if (ok && !pyramid.isEmpty() && needsPyramid(temp))
        ok = addPyramid(pyramid, temp, tick, error);
    if (!ok) {
        QFile::remove(temp);
        return {};
    }
    if (!QFile::rename(temp, out)) {
        QFile::remove(temp);
        fail(error, tr("could not write the file"));
        return {};
    }
    return out;
}

} // namespace gis
