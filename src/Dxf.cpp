#include "CivilEntity.h"
#include "Dimension.h"
#include "LandXml.h"
#include "Dxf.h"
#include "Drainage.h"
#include "Modeler.h"
#include "Solid3D.h"
#include "Xref.h"

#include <QDir>

#include <array>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSettings>

#include <algorithm>
#include <cmath>
#include <functional>

namespace {
thread_local bool t_culvertSolids = false;
}
#include <map>
#include <set>

// =====================================================================
// Texto: o DXF guarda acentos como \U+00E1 (até a versão 2004) e símbolos
// como %%d (grau), %%c (diâmetro), %%p (mais ou menos).
// =====================================================================

namespace {

double toDegrees(double rad) { return rad * 180.0 / kPi; }
double toRadians(double deg) { return deg * kPi / 180.0; }

QString decodeDxfText(QString s)
{
    static const QRegularExpression unicode(QStringLiteral(R"(\\U\+([0-9A-Fa-f]{4}))"));
    QRegularExpressionMatch m;
    int from = 0;
    while ((m = unicode.match(s, from)).hasMatch()) {
        const QChar c(char16_t(m.captured(1).toUInt(nullptr, 16)));
        s.replace(m.capturedStart(), m.capturedLength(), QString(c));
        from = int(m.capturedStart()) + 1;
    }
    s.replace(QStringLiteral("%%d"), QStringLiteral("°"), Qt::CaseInsensitive);
    s.replace(QStringLiteral("%%c"), QStringLiteral("Ø"), Qt::CaseInsensitive);
    s.replace(QStringLiteral("%%p"), QStringLiteral("±"), Qt::CaseInsensitive);
    s.replace(QStringLiteral("%%u"), QString(), Qt::CaseInsensitive);
    s.replace(QStringLiteral("%%o"), QString(), Qt::CaseInsensitive);
    s.replace(QStringLiteral("%%%"), QStringLiteral("%"));
    return s;
}

QString encodeDxfText(const QString& s)
{
    QString out;
    out.reserve(s.size());
    for (const QChar c : s) {
        const char16_t u = c.unicode();
        if (u == u'\n' || u == u'\r')
            out += QLatin1Char(' ');
        else if (u < 128)
            out += c;
        else
            out += QStringLiteral("\\U+%1").arg(uint(u), 4, 16, QLatin1Char('0')).toUpper().replace(QStringLiteral("\\U+"), QStringLiteral("\\U+"));
    }
    return out;
}

// Formatação do MTEXT: tira os códigos (\P vira quebra de linha).
QStringList mtextLines(QString s)
{
    s = decodeDxfText(s);
    s.replace(QStringLiteral("\\P"), QStringLiteral("\n"));
    s.replace(QStringLiteral("\\~"), QStringLiteral(" "));
    s.replace(QStringLiteral("\\\\"), QStringLiteral("\x01"));
    s.replace(QStringLiteral("\\{"), QStringLiteral("\x02"));
    s.replace(QStringLiteral("\\}"), QStringLiteral("\x03"));
    static const QRegularExpression withArg(QStringLiteral(R"(\\[ACcFfHhQqTtWwp][^;]*;)"));
    static const QRegularExpression stacked(QStringLiteral(R"(\\S([^;]*);)"));
    static const QRegularExpression simple(QStringLiteral(R"(\\[LlOoKkNX])"));
    s.remove(withArg);
    s.replace(stacked, QStringLiteral("\\1"));
    s.remove(simple);
    s.remove(QLatin1Char('{'));
    s.remove(QLatin1Char('}'));
    s.replace(QLatin1Char('\x01'), QLatin1Char('\\'));
    s.replace(QLatin1Char('\x02'), QLatin1Char('{'));
    s.replace(QLatin1Char('\x03'), QLatin1Char('}'));
    s.replace(QLatin1Char('^'), QLatin1Char('/'));
    QStringList lines = s.split(QLatin1Char('\n'));
    for (QString& l : lines)
        l = l.trimmed();
    return lines;
}

// =====================================================================
// Leitura
// =====================================================================

using Group = std::pair<int, QString>;

struct Raw
{
    QString type;
    std::vector<Group> g;
    std::vector<Raw> children; // ATTRIB de um INSERT, VERTEX de uma POLYLINE

    bool has(int code) const
    {
        return std::any_of(g.begin(), g.end(), [code](const Group& x) { return x.first == code; });
    }
    QString str(int code, const QString& def = QString()) const
    {
        for (const Group& x : g)
            if (x.first == code)
                return x.second;
        return def;
    }
    double num(int code, double def = 0.0) const
    {
        for (const Group& x : g)
            if (x.first == code) {
                bool ok = false;
                const double v = x.second.trimmed().toDouble(&ok);
                return ok ? v : def;
            }
        return def;
    }
    int integer(int code, int def = 0) const { return int(std::lround(num(code, def))); }
    WorldPoint point(int codeX, WorldPoint def = {}) const { return {num(codeX, def.x), num(codeX + 10, def.y)}; }
};

// XDATA de um aplicativo (1001 nome, depois 1000 textos), juntado num texto só.
QString xdataText(const Raw& r, const QString& app)
{
    QString out;
    bool inside = false, found = false;
    for (const Group& x : r.g) {
        if (x.first == 1001) {
            inside = x.second.trimmed().compare(app, Qt::CaseInsensitive) == 0;
            found = found || inside;
            continue;
        }
        if (inside && x.first == 1000)
            out += decodeDxfText(x.second);
    }
    return found ? out : QString();
}

const QString kDynApp = QStringLiteral("APPROADS_DYN");

// Estilo próprio de uma tabela (o que ela mudou do estilo da tabela de estilos), em JSON no XDATA.
QJsonObject colorJson(const Color& c)
{
    QJsonObject o;
    o[QStringLiteral("k")] = int(c.kind);
    o[QStringLiteral("i")] = c.index;
    o[QStringLiteral("rgb")] = qint64(c.rgb);
    return o;
}
Color colorFromJson(const QJsonValue& v, const Color& fallback)
{
    if (!v.isObject())
        return fallback;
    const QJsonObject o = v.toObject();
    switch (o[QStringLiteral("k")].toInt()) {
    case int(Color::Kind::ByBlock): return Color::byBlock();
    case int(Color::Kind::Index): return Color::fromIndex(std::clamp(o[QStringLiteral("i")].toInt(), 1, 255));
    case int(Color::Kind::True): return Color::fromRgb(QColor(QRgb(quint32(o[QStringLiteral("rgb")].toInteger()))));
    default: return Color::byLayer();
    }
}
QString tableStyleJson(const TableStyle& s)
{
    auto cell = [](const TableCellStyle& c) {
        QJsonObject o;
        o[QStringLiteral("style")] = c.textStyle;
        o[QStringLiteral("h")] = c.textHeight;
        o[QStringLiteral("align")] = c.alignment;
        o[QStringLiteral("color")] = colorJson(c.textColor);
        o[QStringLiteral("fill")] = c.fill;
        o[QStringLiteral("fillColor")] = colorJson(c.fillColor);
        o[QStringLiteral("borderColor")] = colorJson(c.borderColor);
        o[QStringLiteral("lw")] = c.borderLineweight;
        o[QStringLiteral("borders")] = c.borders;
        return o;
    };
    QJsonObject o;
    o[QStringLiteral("type")] = QStringLiteral("tablestyle");
    o[QStringLiteral("up")] = s.flowUp;
    o[QStringLiteral("hm")] = s.hMargin;
    o[QStringLiteral("vm")] = s.vMargin;
    o[QStringLiteral("noTitle")] = s.suppressTitle;
    o[QStringLiteral("noHeader")] = s.suppressHeader;
    o[QStringLiteral("data")] = cell(s.data);
    o[QStringLiteral("header")] = cell(s.header);
    o[QStringLiteral("title")] = cell(s.title);
    return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact));
}
bool tableStyleFromJson(const QString& text, TableStyle& s)
{
    const QJsonObject o = QJsonDocument::fromJson(text.toUtf8()).object();
    if (o[QStringLiteral("type")].toString() != QLatin1String("tablestyle"))
        return false;
    auto cell = [](const QJsonValue& v, TableCellStyle& c) {
        const QJsonObject x = v.toObject();
        c.textStyle = x[QStringLiteral("style")].toString(c.textStyle);
        c.textHeight = x[QStringLiteral("h")].toDouble(c.textHeight);
        c.alignment = std::clamp(x[QStringLiteral("align")].toInt(c.alignment), 1, 9);
        c.textColor = colorFromJson(x[QStringLiteral("color")], c.textColor);
        c.fill = x[QStringLiteral("fill")].toBool(c.fill);
        c.fillColor = colorFromJson(x[QStringLiteral("fillColor")], c.fillColor);
        c.borderColor = colorFromJson(x[QStringLiteral("borderColor")], c.borderColor);
        c.borderLineweight = x[QStringLiteral("lw")].toInt(c.borderLineweight);
        c.borders = x[QStringLiteral("borders")].toBool(c.borders);
    };
    s.flowUp = o[QStringLiteral("up")].toBool(s.flowUp);
    s.hMargin = o[QStringLiteral("hm")].toDouble(s.hMargin);
    s.vMargin = o[QStringLiteral("vm")].toDouble(s.vMargin);
    s.suppressTitle = o[QStringLiteral("noTitle")].toBool(s.suppressTitle);
    s.suppressHeader = o[QStringLiteral("noHeader")].toBool(s.suppressHeader);
    cell(o[QStringLiteral("data")], s.data);
    cell(o[QStringLiteral("header")], s.header);
    cell(o[QStringLiteral("title")], s.title);
    return true;
}
const QString kLayerStatesKey = QStringLiteral("APPROADS_LAYERSTATES");
const QString kLayerFiltersKey = QStringLiteral("APPROADS_LAYERFILTERS");
const QString kCoordSysKey = QStringLiteral("APPROADS_COORDSYS");
const QString kConstraintsKey = QStringLiteral("APPROADS_CONSTRAINTS");
const QString kProjectKey = QStringLiteral("APPROADS_PROJECT"); // pasta do projeto
const QString kSolidsKey = QStringLiteral("APPROADS_SOLIDS"); // forma exata (BRep) dos sólidos gravados como MESH

// Estados de layer em JSON (guardados num XRECORD do dicionário principal).
QString colorText(const Color& c)
{
    const QColor q = c.toQColor();
    return c.kind == Color::Kind::Index ? QString::number(c.index)
                                        : QStringLiteral("%1,%2,%3").arg(q.red()).arg(q.green()).arg(q.blue());
}

QString layerStatesJson(const std::vector<LayerState>& states)
{
    QJsonArray list;
    for (const LayerState& s : states) {
        QJsonObject o;
        o[QStringLiteral("name")] = s.name;
        o[QStringLiteral("description")] = s.description;
        o[QStringLiteral("current")] = s.current;
        o[QStringLiteral("restore")] = s.restore;
        o[QStringLiteral("turnOffMissing")] = s.turnOffMissing;
        QJsonArray layers;
        for (const Layer& l : s.layers)
            layers.append(QJsonArray{l.name, l.on, l.frozen, l.locked, l.plot, colorText(l.color), l.linetype, l.lineweight});
        o[QStringLiteral("layers")] = layers;
        list.append(o);
    }
    return QString::fromUtf8(QJsonDocument(list).toJson(QJsonDocument::Compact));
}

QString layerFiltersJson(const std::vector<LayerFilter>& filters)
{
    QJsonArray list;
    for (const LayerFilter& f : filters)
        list.append(QJsonObject{{QStringLiteral("name"), f.name}, {QStringLiteral("pattern"), f.namePattern},
                                {QStringLiteral("on"), f.on}, {QStringLiteral("frozen"), f.frozen},
                                {QStringLiteral("locked"), f.locked}, {QStringLiteral("plot"), f.plot},
                                {QStringLiteral("color"), f.color}, {QStringLiteral("linetype"), f.linetype}});
    return QString::fromUtf8(QJsonDocument(list).toJson(QJsonDocument::Compact));
}

std::vector<LayerFilter> layerFiltersFromJson(const QString& text)
{
    std::vector<LayerFilter> out;
    for (const QJsonValue& v : QJsonDocument::fromJson(text.toUtf8()).array()) {
        const QJsonObject o = v.toObject();
        LayerFilter f;
        f.name = o.value(QStringLiteral("name")).toString();
        if (f.name.isEmpty())
            continue;
        f.namePattern = o.value(QStringLiteral("pattern")).toString(QStringLiteral("*"));
        f.on = o.value(QStringLiteral("on")).toInt(-1);
        f.frozen = o.value(QStringLiteral("frozen")).toInt(-1);
        f.locked = o.value(QStringLiteral("locked")).toInt(-1);
        f.plot = o.value(QStringLiteral("plot")).toInt(-1);
        f.color = o.value(QStringLiteral("color")).toString();
        f.linetype = o.value(QStringLiteral("linetype")).toString();
        out.push_back(f);
    }
    return out;
}

std::vector<LayerState> layerStatesFromJson(const QString& text)
{
    std::vector<LayerState> out;
    for (const QJsonValue& v : QJsonDocument::fromJson(text.toUtf8()).array()) {
        const QJsonObject o = v.toObject();
        LayerState s;
        s.name = o.value(QStringLiteral("name")).toString();
        if (s.name.isEmpty())
            continue;
        s.description = o.value(QStringLiteral("description")).toString();
        s.current = o.value(QStringLiteral("current")).toString();
        s.restore = o.value(QStringLiteral("restore")).toInt(LayerState::All);
        s.turnOffMissing = o.value(QStringLiteral("turnOffMissing")).toBool();
        for (const QJsonValue& lv : o.value(QStringLiteral("layers")).toArray()) {
            const QJsonArray a = lv.toArray();
            if (a.size() < 8)
                continue;
            Layer l;
            l.name = a[0].toString();
            l.on = a[1].toBool();
            l.frozen = a[2].toBool();
            l.locked = a[3].toBool();
            l.plot = a[4].toBool();
            Color::parse(a[5].toString(), l.color);
            l.linetype = a[6].toString();
            l.lineweight = a[7].toInt();
            s.layers.push_back(l);
        }
        out.push_back(s);
    }
    return out;
}

struct RawBlock
{
    QString name;
    WorldPoint base;
    int flags = 0;
    QString path; // referência externa
    std::vector<Raw> entities;
};

double toNum(const QString& s)
{
    return s.trimmed().toDouble();
}

void addBulge(std::vector<WorldPoint>& pts, const WorldPoint& a, const WorldPoint& b, double bulge)
{
    // Arco da polilinha: bulge = tangente de 1/4 do ângulo do arco.
    if (std::abs(bulge) < 1e-9)
        return;
    const double theta = 4.0 * std::atan(bulge);
    const WorldPoint c = b - a;
    const double d = std::hypot(c.x, c.y);
    if (d <= 0.0)
        return;
    const double h = (d / 2.0) / std::tan(theta / 2.0);
    const WorldPoint mid{(a.x + b.x) / 2.0, (a.y + b.y) / 2.0};
    const WorldPoint center{mid.x - c.y / d * h, mid.y + c.x / d * h};
    const double r = std::hypot(a.x - center.x, a.y - center.y);
    const double start = std::atan2(a.y - center.y, a.x - center.x);
    const int n = std::max(4, int(std::ceil(std::abs(theta) / (kPi / 32.0))));
    for (int k = 1; k < n; ++k) {
        const double ang = start + theta * k / n;
        pts.push_back({center.x + r * std::cos(ang), center.y + r * std::sin(ang)});
    }
}

// Pontos de um arco (para contornos de hachura, elipses...).
void addArcPoints(std::vector<WorldPoint>& pts, const WorldPoint& c, double rx, double ry, double rotation,
                  double a0, double a1, bool includeStart)
{
    const int n = std::max(4, int(std::ceil(std::abs(a1 - a0) / (kPi / 32.0))));
    const double cr = std::cos(rotation), sr = std::sin(rotation);
    for (int k = includeStart ? 0 : 1; k <= n; ++k) {
        const double t = a0 + (a1 - a0) * k / n;
        const double x = rx * std::cos(t), y = ry * std::sin(t);
        pts.push_back({c.x + x * cr - y * sr, c.y + x * sr + y * cr});
    }
}

// B-spline (SPLINE do AutoCAD) pelo algoritmo de De Boor.
std::vector<WorldPoint> evaluateSpline(int degree, const std::vector<double>& knots,
                                       const std::vector<WorldPoint>& ctrl, const std::vector<double>& weights)
{
    const int n = int(ctrl.size());
    if (degree < 1 || n <= degree || int(knots.size()) != n + degree + 1)
        return ctrl;
    const double t0 = knots[size_t(degree)], t1 = knots[size_t(n)];
    const int samples = std::max(16, n * 8);
    std::vector<WorldPoint> out;
    for (int s = 0; s <= samples; ++s) {
        const double t = std::min(t0 + (t1 - t0) * s / samples, t1 - 1e-12 * std::max(1.0, std::abs(t1)));
        int k = degree;
        while (k < n - 1 && t >= knots[size_t(k + 1)])
            ++k;
        std::vector<double> X(size_t(degree + 1)), Y(size_t(degree + 1)), W(size_t(degree + 1));
        for (int j = 0; j <= degree; ++j) {
            const size_t idx = size_t(k - degree + j);
            const double w = weights.size() == ctrl.size() ? weights[idx] : 1.0;
            X[size_t(j)] = ctrl[idx].x * w;
            Y[size_t(j)] = ctrl[idx].y * w;
            W[size_t(j)] = w;
        }
        for (int r = 1; r <= degree; ++r)
            for (int j = degree; j >= r; --j) {
                const double left = knots[size_t(j + k - degree)];
                const double right = knots[size_t(j + 1 + k - r)];
                const double alpha = right - left == 0.0 ? 0.0 : (t - left) / (right - left);
                X[size_t(j)] = (1 - alpha) * X[size_t(j - 1)] + alpha * X[size_t(j)];
                Y[size_t(j)] = (1 - alpha) * Y[size_t(j - 1)] + alpha * Y[size_t(j)];
                W[size_t(j)] = (1 - alpha) * W[size_t(j - 1)] + alpha * W[size_t(j)];
            }
        const double w = W[size_t(degree)] == 0.0 ? 1.0 : W[size_t(degree)];
        out.push_back({X[size_t(degree)] / w, Y[size_t(degree)] / w});
    }
    return out;
}

Color readColor(const Raw& r)
{
    if (r.has(420)) {
        const uint v = uint(r.integer(420));
        return Color::fromRgb(QColor(int((v >> 16) & 0xff), int((v >> 8) & 0xff), int(v & 0xff)));
    }
    if (!r.has(62))
        return Color::byLayer();
    const int c = std::abs(r.integer(62));
    if (c == 0)
        return Color::byBlock();
    if (c >= 256 || c < 0)
        return Color::byLayer();
    return Color::fromIndex(c);
}

class DxfReader
{
public:
    explicit DxfReader(std::vector<Group> groups) : m_g(std::move(groups)) {}

    bool run(DxfDrawing& out, QString* error)
    {
        while (m_i < m_g.size()) {
            if (m_g[m_i].first == 0 && m_g[m_i].second == QLatin1String("SECTION") && m_i + 1 < m_g.size()) {
                const QString name = m_g[m_i + 1].second.trimmed();
                m_i += 2;
                if (name == QLatin1String("HEADER"))
                    readHeader(out);
                else if (name == QLatin1String("TABLES"))
                    readTables(out);
                else if (name == QLatin1String("BLOCKS"))
                    readBlocks();
                else if (name == QLatin1String("ENTITIES"))
                    readEntities(m_modelEntities, true);
                else if (name == QLatin1String("OBJECTS"))
                    readObjects();
                else
                    skipSection();
            } else {
                ++m_i;
            }
        }
        if (m_g.empty()) {
            if (error)
                *error = QObject::tr("The file is empty or is not a DXF file.");
            return false;
        }

        // Ordem de desenho guardada no arquivo (SORTENTSTABLE): quem não está na tabela
        // usa o próprio handle, como no AutoCAD. Sem tabela, fica a ordem do arquivo.
        if (!m_sortKeys.empty()) {
            auto keyOf = [this](const Raw& r) -> quint64 {
                const QString h = r.str(5).trimmed().toUpper();
                if (const auto k = m_sortKeys.find(h); k != m_sortKeys.end())
                    return k->second;
                bool ok = false;
                const quint64 own = h.toULongLong(&ok, 16);
                return ok ? own : 0;
            };
            std::stable_sort(m_modelEntities.begin(), m_modelEntities.end(),
                             [&](const Raw& a, const Raw& b) { return keyOf(a) < keyOf(b); });
        }
        // Converte: primeiro os blocos (sob demanda, por causa dos blocos aninhados).
        for (const Raw& r : m_modelEntities)
            convert(r, out.entities);
        readLayouts(out);
        // Hachuras associativas: os objetos do contorno viram ids do desenho
        // (Document::load numera na ordem: id = posição + 1).
        {
            std::map<const Entity*, quint64> ids;
            for (size_t k = 0; k < out.entities.size(); ++k)
                ids[out.entities[k].get()] = quint64(k + 1);
            for (const PendingHatch& ph : m_pendingHatches) {
                std::vector<quint64> bound;
                for (const QString& handle : ph.handles) {
                    const auto e = m_byHandle.find(handle);
                    const auto id = e != m_byHandle.end() ? ids.find(e->second) : ids.end();
                    if (id == ids.end()) {
                        bound.clear();
                        break;
                    }
                    if (std::find(bound.begin(), bound.end(), id->second) == bound.end())
                        bound.push_back(id->second);
                }
                ph.hatch->boundaryIds = bound;
                ph.hatch->associative = !bound.empty();
                if (bound.empty())
                    ph.hatch->seeds.clear();
            }
            // Sólidos do InfoModel gravados como MESH: volta a forma exata (BRep).
            for (const auto& [handle, b64] : m_solidBreps) {
                const auto e = m_byHandle.find(handle);
                if (e == m_byHandle.end() || e->second->type() != EntityType::Modeler)
                    continue;
                auto* s = const_cast<ModelerEntity*>(static_cast<const ModelerEntity*>(e->second));
                const QByteArray old = s->brep;
                s->brep = QByteArray::fromBase64(b64.toLatin1());
                if (solid3d::rebuild(*s))
                    s->dxfType = QStringLiteral("3DSOLID");
                else
                    s->brep = old;
            }
            // Restrições (desenho paramétrico): handles viram ids.
            if (!m_constraintsJson.isEmpty())
                gc::fromJson(m_constraintsJson, [&](const QString& handle) -> quint64 {
                    const auto e = m_byHandle.find(handle.toUpper());
                    const auto id = e != m_byHandle.end() ? ids.find(e->second) : ids.end();
                    return id == ids.end() ? 0 : id->second;
                }, out.tables.constraints, out.tables.userParams);
            {
                // Só as que ainda fazem sentido com os objetos lidos.
                std::vector<gc::Constraint> ok;
                auto get = [&](quint64 id) -> EntityPtr { return id >= 1 && id <= out.entities.size() ? out.entities[id - 1] : nullptr; };
                for (const gc::Constraint& c : out.tables.constraints)
                    if (gc::valid(c, get))
                        ok.push_back(c);
                out.tables.constraints = ok;
            }
        }
        for (const auto& [key, raw] : m_rawBlocks)
            block(key);
        for (const auto& [key, def] : m_blocks)
            if (def && !((m_dynAnon.count(key) || m_dimAnon.count(key)) && !m_plainUse.count(key)))
                out.tables.blocks[key] = def;

        // Layers usados que não estão na tabela.
        auto ensureLayer = [&](const QString& name) {
            if (name.isEmpty())
                return;
            for (const Layer& l : m_layers)
                if (l.name.compare(name, Qt::CaseInsensitive) == 0)
                    return;
            Layer l;
            l.name = name;
            m_layers.push_back(l);
        };
        for (const EntityPtr& e : out.entities)
            ensureLayer(e->props.layer);
        for (const auto& [key, def] : m_blocks)
            if (def)
                for (const EntityPtr& e : def->entities)
                    ensureLayer(e->props.layer);
        out.tables.layers = m_layers;
        out.tables.layerStates = m_layerStates;
        out.tables.layerFilters = m_layerFilters;
        out.tables.coordSystem = m_coordSystem;
        out.tables.projectFolder = m_projectFolder;
        out.tables.geoMap = m_geoMap;
        out.tables.currentLayer = m_currentLayer;
        if (!m_textStyles.empty())
            out.tables.textStyles = m_textStyles;
        out.tables.currentTextStyle = m_currentTextStyle;
        resolveTableStyles();
        if (!m_tableStyles.empty()) {
            out.tables.tableStyles.clear();
            for (const auto& [handle, st] : m_tableStyles)
                out.tables.tableStyles.push_back(st);
            std::sort(out.tables.tableStyles.begin(), out.tables.tableStyles.end(),
                      [](const TableStyle& a, const TableStyle& b) { return a.name.compare(b.name, Qt::CaseInsensitive) < 0; });
            out.tables.currentTableStyle = out.tables.tableStyles.front().name;
            for (const auto& [handle, key] : m_dictKey)
                if (key == QLatin1String("CTABLESTYLE"))
                    if (const auto v = m_dictVar.find(handle); v != m_dictVar.end())
                        for (const TableStyle& st : out.tables.tableStyles)
                            if (st.name.compare(v->second, Qt::CaseInsensitive) == 0)
                                out.tables.currentTableStyle = st.name;
        }
        resolveMLeaderStyles();
        if (!m_mlStyles.empty()) {
            out.tables.mleaderStyles.clear();
            for (const auto& [handle, st] : m_mlStyles)
                out.tables.mleaderStyles.push_back(st);
            std::sort(out.tables.mleaderStyles.begin(), out.tables.mleaderStyles.end(),
                      [](const MLeaderStyle& a, const MLeaderStyle& b) { return a.name.compare(b.name, Qt::CaseInsensitive) < 0; });
            out.tables.currentMLeaderStyle = out.tables.mleaderStyles.front().name;
            for (const auto& [handle, key] : m_dictKey)
                if (key == QLatin1String("CMLEADERSTYLE"))
                    if (const auto v = m_dictVar.find(handle); v != m_dictVar.end())
                        for (const MLeaderStyle& st : out.tables.mleaderStyles)
                            if (st.name.compare(v->second, Qt::CaseInsensitive) == 0)
                                out.tables.currentMLeaderStyle = st.name;
        }
        if (!m_dimStyles.empty()) {
            out.tables.dimStyles = m_dimStyles;
            out.tables.currentDimStyle = m_dimStyles.front().name;
            for (const DimStyle& d : m_dimStyles)
                if (d.name.compare(m_currentDimStyle, Qt::CaseInsensitive) == 0)
                    out.tables.currentDimStyle = d.name;
        }
        out.ltscale = m_ltscale;
        out.tables.xclipFrame = m_xclipFrame;
        out.tables.units = m_units;
        for (const auto& [type, count] : m_skipped)
            out.warnings << QObject::tr("%1 object(s) of type %2 not imported yet.").arg(count).arg(type);
        return true;
    }

private:
    bool atZero(const QString& v) const
    {
        return m_i < m_g.size() && m_g[m_i].first == 0 && m_g[m_i].second == v;
    }

    void skipSection()
    {
        while (m_i < m_g.size() && !atZero(QStringLiteral("ENDSEC")))
            ++m_i;
        ++m_i;
    }

    void readHeader(DxfDrawing&)
    {
        while (m_i < m_g.size() && !atZero(QStringLiteral("ENDSEC"))) {
            if (m_g[m_i].first == 9) {
                const QString var = m_g[m_i].second.trimmed();
                ++m_i;
                if (m_i >= m_g.size())
                    break;
                if (var == QLatin1String("$LTSCALE"))
                    m_ltscale = toNum(m_g[m_i].second);
                else if (var == QLatin1String("$XCLIPFRAME"))
                    m_xclipFrame = std::clamp(int(toNum(m_g[m_i].second)), 0, 2);
                else if (var == QLatin1String("$CLAYER"))
                    m_currentLayer = decodeDxfText(m_g[m_i].second.trimmed());
                else if (var == QLatin1String("$DIMSTYLE"))
                    m_currentDimStyle = decodeDxfText(m_g[m_i].second.trimmed());
                else if (var == QLatin1String("$TEXTSTYLE"))
                    m_currentTextStyle = decodeDxfText(m_g[m_i].second.trimmed());
                else if (var == QLatin1String("$LUNITS"))
                    m_units.lunits = std::clamp(int(toNum(m_g[m_i].second)), 1, 5);
                else if (var == QLatin1String("$LUPREC"))
                    m_units.luprec = std::clamp(int(toNum(m_g[m_i].second)), 0, 8);
                else if (var == QLatin1String("$AUNITS"))
                    m_units.aunits = std::clamp(int(toNum(m_g[m_i].second)), 0, 4);
                else if (var == QLatin1String("$AUPREC"))
                    m_units.auprec = std::clamp(int(toNum(m_g[m_i].second)), 0, 8);
                else if (var == QLatin1String("$ANGDIR"))
                    m_units.clockwise = int(toNum(m_g[m_i].second)) == 1;
                else if (var == QLatin1String("$ANGBASE"))
                    m_units.angbase = toNum(m_g[m_i].second); // radianos, como a variável do AutoCAD
                else if (var == QLatin1String("$INSUNITS"))
                    m_units.insunits = std::clamp(int(toNum(m_g[m_i].second)), 0, 20);
                continue;
            }
            ++m_i;
        }
        ++m_i;
    }

    // Lê um registro (0 TIPO ... até o próximo 0).
    Raw readRecord()
    {
        Raw r;
        r.type = m_g[m_i].second.trimmed();
        ++m_i;
        while (m_i < m_g.size() && m_g[m_i].first != 0) {
            r.g.push_back(m_g[m_i]);
            ++m_i;
        }
        return r;
    }

    void readTables(DxfDrawing&)
    {
        while (m_i < m_g.size() && !atZero(QStringLiteral("ENDSEC"))) {
            if (atZero(QStringLiteral("BLOCK_RECORD"))) {
                const Raw r = readRecord();
                const QString handle = r.str(5).trimmed().toUpper();
                if (!handle.isEmpty())
                    m_blockRecords[handle] = decodeDxfText(r.str(2).trimmed()).toUpper();
                const QString dyn = xdataText(r, kDynApp);
                if (!dyn.isEmpty())
                    m_dynJson[decodeDxfText(r.str(2).trimmed()).toUpper()] = dyn;
                m_recordBehavior[decodeDxfText(r.str(2).trimmed()).toUpper()] = {r.integer(70), r.integer(280, 1), r.integer(281, 0)};
                continue;
            }
            if (atZero(QStringLiteral("STYLE"))) {
                const Raw r = readRecord();
                TextStyle st;
                st.name = decodeDxfText(r.str(2).trimmed());
                if (const QString handle = r.str(5).trimmed().toUpper(); !handle.isEmpty() && !st.name.isEmpty())
                    m_styleHandles[handle] = st.name;
                if (st.name.isEmpty() || (r.integer(70) & 1)) // sem nome ou arquivo de símbolos (shape)
                    continue;
                st.height = r.num(40);
                st.widthFactor = r.num(41, 1.0) > 0.0 ? r.num(41, 1.0) : 1.0;
                st.oblique = toRadians(r.num(50));
                // Fonte: XDATA ACAD (nome da família e negrito/itálico) ou o nome do arquivo.
                QString family;
                int fontFlags = 0;
                bool inAcad = false;
                for (const Group& x : r.g) {
                    if (x.first == 1001)
                        inAcad = x.second.trimmed() == QLatin1String("ACAD");
                    else if (inAcad && x.first == 1000 && family.isEmpty())
                        family = x.second.trimmed();
                    else if (inAcad && x.first == 1071)
                        fontFlags = int(x.second.trimmed().toLongLong());
                }
                if (family.isEmpty()) {
                    static const std::map<QString, QString> files = {
                        {QStringLiteral("arial"), QStringLiteral("Arial")}, {QStringLiteral("arialbd"), QStringLiteral("Arial")},
                        {QStringLiteral("times"), QStringLiteral("Times New Roman")}, {QStringLiteral("calibri"), QStringLiteral("Calibri")},
                        {QStringLiteral("verdana"), QStringLiteral("Verdana")}, {QStringLiteral("tahoma"), QStringLiteral("Tahoma")},
                        {QStringLiteral("cour"), QStringLiteral("Courier New")}, {QStringLiteral("consola"), QStringLiteral("Consolas")},
                        {QStringLiteral("segoeui"), QStringLiteral("Segoe UI")}, {QStringLiteral("isocpeur"), QStringLiteral("ISOCPEUR")}};
                    const QString file = r.str(3).trimmed().toLower();
                    const QString base = file.section(QLatin1Char('.'), 0, 0);
                    const auto it = files.find(base);
                    family = it != files.end() ? it->second : QStringLiteral("Arial"); // .shx: Arial
                    if (base == QLatin1String("arialbd"))
                        st.bold = true;
                }
                st.font = family;
                if (fontFlags & 0x2000000)
                    st.bold = true;
                if (fontFlags & 0x1000000)
                    st.italic = true;
                if (!styleOf(st.name))
                    m_textStyles.push_back(st);
                continue;
            }
            if (atZero(QStringLiteral("DIMSTYLE"))) {
                const Raw r = readRecord();
                DimStyle st;
                st.name = decodeDxfText(r.str(2).trimmed());
                if (st.name.isEmpty())
                    continue;
                applyDimVars(st, r.g, false);
                if (r.has(340))
                    m_dimStyleTextHandle[st.name.toUpper()] = r.str(340).trimmed().toUpper();
                if (r.has(342))
                    m_dimStyleArrowHandle[st.name.toUpper()] = r.str(342).trimmed().toUpper();
                if (r.has(343))
                    m_dimStyleArrowHandle[st.name.toUpper()] = r.str(343).trimmed().toUpper();
                if (r.has(344))
                    m_dimStyleArrow2Handle[st.name.toUpper()] = r.str(344).trimmed().toUpper();
                m_dimStyles.push_back(st);
                continue;
            }
            if (atZero(QStringLiteral("LAYER"))) {
                const Raw r = readRecord();
                Layer l;
                l.name = decodeDxfText(r.str(2).trimmed());
                if (l.name.isEmpty())
                    continue;
                const int c = r.integer(62, 7);
                l.on = c >= 0;
                l.color = Color::fromIndex(std::clamp(std::abs(c), 1, 255));
                if (r.has(420)) {
                    const uint v = uint(r.integer(420));
                    l.color = Color::fromRgb(QColor(int((v >> 16) & 0xff), int((v >> 8) & 0xff), int(v & 0xff)));
                }
                const int flags = r.integer(70);
                l.frozen = flags & 1;
                l.locked = flags & 4;
                l.linetype = r.str(6, QStringLiteral("Continuous")).trimmed();
                if (const LinetypeDef* lt = findLinetype(l.linetype))
                    l.linetype = lt->name;
                l.lineweight = r.has(370) ? r.integer(370) : kLineweightDefault;
                if (l.lineweight == kLineweightByLayer || l.lineweight == kLineweightByBlock)
                    l.lineweight = kLineweightDefault;
                l.plot = r.integer(290, 1) != 0;
                {
                    bool inside = false;
                    for (const Group& x : r.g) {
                        if (x.first == 1001)
                            inside = x.second.trimmed().compare(QLatin1String("AcCmTransparency"), Qt::CaseInsensitive) == 0;
                        else if (inside && x.first == 1071) {
                            const int t = transparencyFromDxf(int(x.second.trimmed().toLongLong()));
                            l.transparency = t < 0 ? 0 : t;
                            break;
                        }
                    }
                }
                if (l.name == QLatin1String("0"))
                    m_layers.insert(m_layers.begin(), l);
                else
                    m_layers.push_back(l);
                continue;
            }
            ++m_i;
        }
        ++m_i;
    }

    // Lê objetos até ENDSEC ou ENDBLK.
    void readEntities(std::vector<Raw>& out, bool modelSpace)
    {
        while (m_i < m_g.size()) {
            if (m_g[m_i].first != 0) {
                ++m_i;
                continue;
            }
            const QString t = m_g[m_i].second.trimmed();
            if (t == QLatin1String("ENDSEC") || t == QLatin1String("ENDBLK")) {
                ++m_i;
                if (t == QLatin1String("ENDBLK"))
                    while (m_i < m_g.size() && m_g[m_i].first != 0)
                        ++m_i;
                return;
            }
            Raw r = readRecord();
            if ((r.type == QLatin1String("INSERT") && r.integer(66) == 1) || r.type == QLatin1String("POLYLINE")) {
                while (m_i < m_g.size() && m_g[m_i].first == 0) {
                    const QString ct = m_g[m_i].second.trimmed();
                    if (ct == QLatin1String("SEQEND")) {
                        readRecord();
                        break;
                    }
                    if (ct != QLatin1String("ATTRIB") && ct != QLatin1String("VERTEX"))
                        break;
                    r.children.push_back(readRecord());
                }
            }
            if (modelSpace && r.integer(67) == 1) {
                m_paperEntities.push_back(std::move(r)); // folha ativa (*Paper_Space)
                continue;
            }
            out.push_back(std::move(r));
        }
    }

    void readBlocks()
    {
        while (m_i < m_g.size() && !atZero(QStringLiteral("ENDSEC"))) {
            if (atZero(QStringLiteral("BLOCK"))) {
                const Raw head = readRecord();
                RawBlock b;
                b.name = decodeDxfText(head.str(2).trimmed());
                b.base = head.point(10);
                b.flags = head.integer(70);
                b.path = decodeDxfText(head.str(1).trimmed());
                readEntities(b.entities, false);
                const QString upper = b.name.toUpper();
                if (upper.startsWith(QLatin1String("*PAPER_SPACE"))) {
                    if (upper != QLatin1String("*PAPER_SPACE"))
                        m_paperBlocks[upper] = std::move(b.entities);
                    else if (!b.entities.empty())
                        m_paperEntities = std::move(b.entities);
                    continue;
                }
                if (upper.startsWith(QLatin1String("*MODEL_SPACE")) || upper.isEmpty())
                    continue;
                if (b.flags & 4) // referência externa (XREF): o conteúdo vem do arquivo
                    b.entities.clear();
                if (b.flags & 16) // bloco que veio de dentro de uma referência externa: carregado com ela
                    continue;
                m_rawBlocks[upper] = std::move(b);
                continue;
            }
            ++m_i;
        }
        ++m_i;
    }

    BlockDefPtr block(const QString& name)
    {
        const QString key = name.toUpper();
        const auto done = m_blocks.find(key);
        if (done != m_blocks.end())
            return done->second;
        const auto raw = m_rawBlocks.find(key);
        if (raw == m_rawBlocks.end() || m_building.count(key))
            return nullptr;
        m_building.insert(key);
        auto def = std::make_shared<BlockDefinition>();
        def->name = raw->second.name;
        def->base = raw->second.base;
        if (raw->second.flags & 4) {
            def->xrefPath = raw->second.path;
            def->xrefOverlay = (raw->second.flags & 8) != 0;
        }
        for (const Raw& r : raw->second.entities)
            convert(r, def->entities);
        if (const auto dyn = m_dynJson.find(key); dyn != m_dynJson.end())
            dynamicBlockFromJson(*def, dyn->second);
        if (const auto b = m_recordBehavior.find(key); b != m_recordBehavior.end()) {
            def->units = b->second[0];
            def->allowExploding = b->second[1] != 0;
            def->scaleUniformly = b->second[2] != 0;
        }
        m_building.erase(key);
        m_blocks[key] = def;
        return def;
    }

    void setProps(Entity& e, const Raw& r) const
    {
        e.props.layer = decodeDxfText(r.str(8, QStringLiteral("0")).trimmed());
        if (e.props.layer.isEmpty())
            e.props.layer = QStringLiteral("0");
        e.props.color = readColor(r);
        QString lt = r.str(6, QString::fromLatin1(kByLayer)).trimmed();
        if (lt.compare(QLatin1String(kByLayer), Qt::CaseInsensitive) == 0)
            lt = QString::fromLatin1(kByLayer);
        else if (lt.compare(QLatin1String(kByBlock), Qt::CaseInsensitive) == 0)
            lt = QString::fromLatin1(kByBlock);
        else if (const LinetypeDef* def = findLinetype(lt))
            lt = def->name;
        e.props.linetype = lt;
        e.props.linetypeScale = r.num(48, 1.0);
        e.props.lineweight = r.has(370) ? r.integer(370) : kLineweightByLayer;
        e.props.transparency = r.has(440) ? transparencyFromDxf(r.integer(440)) : kTransparencyByLayer;
    }

    // Objetos com sistema de coordenadas espelhado (extrusão 0,0,-1).
    static void fixOcs(Entity& e, const Raw& r)
    {
        if (r.num(230, 1.0) < 0.0)
            e.mirror({0.0, 0.0}, {0.0, 1.0});
    }

    void add(std::vector<EntityPtr>& out, std::shared_ptr<Entity> e, const Raw& r, bool ocs) const
    {
        if (const QString handle = r.str(5).trimmed().toUpper(); !handle.isEmpty())
            m_byHandle[handle] = e.get();
        setProps(*e, r);
        if (ocs)
            fixOcs(*e, r);
        if (const QString x = xdataText(r, kDynApp); x.startsWith(QLatin1String("X;")))
            e->xinfo = x.mid(2);
        out.push_back(std::move(e));
    }

    // Posição do texto conforme o alinhamento do AutoCAD (o nosso é sempre
    // canto esquerdo da linha de base).
    static WorldPoint alignText(const TextEntity& t, int h, int v, const WorldPoint& alignPoint)
    {
        const WorldPoint dir{std::cos(t.angle), std::sin(t.angle)};
        const WorldPoint up{-dir.y, dir.x};
        double dx = 0.0, dy = 0.0;
        const double w = t.width();
        if (h == 1 || h == 4)
            dx = -w / 2.0;
        else if (h == 2)
            dx = -w;
        if (h == 4 || v == 2)
            dy = -t.height / 2.0;
        else if (v == 3)
            dy = -t.height;
        return {alignPoint.x + dir.x * dx + up.x * dy, alignPoint.y + dir.y * dx + up.y * dy};
    }

    std::vector<WorldPoint> lwPoints(const Raw& r, bool closed) const
    {
        std::vector<WorldPoint> v;
        std::vector<double> bulge;
        for (const Group& x : r.g) {
            if (x.first == 10) {
                v.push_back({toNum(x.second), 0.0});
                bulge.push_back(0.0);
            } else if (x.first == 20 && !v.empty()) {
                v.back().y = toNum(x.second);
            } else if (x.first == 42 && !v.empty()) {
                bulge.back() = toNum(x.second);
            }
        }
        return withBulges(v, bulge, closed);
    }

    static std::vector<WorldPoint> withBulges(const std::vector<WorldPoint>& v, const std::vector<double>& bulge,
                                              bool closed)
    {
        std::vector<WorldPoint> pts;
        for (size_t k = 0; k < v.size(); ++k) {
            pts.push_back(v[k]);
            const bool last = k + 1 == v.size();
            if (last && !closed)
                break;
            addBulge(pts, v[k], v[last ? 0 : k + 1], bulge[k]);
        }
        return pts;
    }

    std::vector<std::vector<WorldPoint>> hatchLoops(const Raw& r) const
    {
        std::vector<std::vector<WorldPoint>> loops;
        const auto& g = r.g;
        size_t j = 0;
        while (j < g.size() && g[j].first != 91)
            ++j;
        if (j >= g.size())
            return loops;
        const int nLoops = int(toNum(g[j].second));
        ++j;
        auto next = [&](int code) -> double {
            while (j < g.size() && g[j].first != code)
                ++j;
            if (j >= g.size())
                return 0.0;
            return toNum(g[j++].second);
        };
        auto peek = [&]() { return j < g.size() ? g[j].first : -1; };
        for (int l = 0; l < nLoops && j < g.size(); ++l) {
            const int flags = int(next(92));
            std::vector<WorldPoint> pts;
            if (flags & 2) {
                const bool hasBulge = next(72) != 0.0;
                next(73);
                const int n = int(next(93));
                std::vector<WorldPoint> v;
                std::vector<double> b;
                for (int k = 0; k < n; ++k) {
                    const double x = next(10), y = next(20);
                    v.push_back({x, y});
                    b.push_back(hasBulge && peek() == 42 ? next(42) : 0.0);
                }
                pts = withBulges(v, b, true);
            } else {
                const int ne = int(next(93));
                for (int k = 0; k < ne; ++k) {
                    const int type = int(next(72));
                    if (type == 1) {
                        const double x0 = next(10), y0 = next(20), x1 = next(11), y1 = next(21);
                        if (pts.empty() || distance(pts.back(), {x0, y0}) > 1e-9)
                            pts.push_back({x0, y0});
                        pts.push_back({x1, y1});
                    } else if (type == 2 || type == 3) {
                        const double cx = next(10), cy = next(20);
                        double mx = 0.0, my = 0.0, ratio = 1.0, radius = 0.0;
                        if (type == 2) {
                            radius = next(40);
                        } else {
                            mx = next(11);
                            my = next(21);
                            ratio = next(40);
                        }
                        double a0 = toRadians(next(50)), a1 = toRadians(next(51));
                        const bool ccw = next(73) != 0.0;
                        const double rx = type == 2 ? radius : std::hypot(mx, my);
                        const double ry = type == 2 ? radius : rx * ratio;
                        const double rot = type == 2 ? 0.0 : std::atan2(my, mx);
                        if (!ccw) {
                            a0 = -a0;
                            a1 = -a1;
                            while (a1 > a0)
                                a1 -= 2.0 * kPi;
                        } else {
                            while (a1 < a0)
                                a1 += 2.0 * kPi;
                        }
                        std::vector<WorldPoint> arc;
                        addArcPoints(arc, {cx, cy}, rx, ry, rot, a0, a1, true);
                        for (const WorldPoint& p : arc)
                            if (pts.empty() || distance(pts.back(), p) > 1e-9)
                                pts.push_back(p);
                    } else if (type == 4) {
                        const int degree = int(next(94));
                        const bool rational = next(73) != 0.0;
                        next(74);
                        const int nk = int(next(95));
                        const int nc = int(next(96));
                        std::vector<double> knots, weights;
                        std::vector<WorldPoint> ctrl;
                        for (int q = 0; q < nk; ++q)
                            knots.push_back(next(40));
                        for (int q = 0; q < nc; ++q) {
                            const double x = next(10), y = next(20);
                            ctrl.push_back({x, y});
                            if (rational && peek() == 42)
                                weights.push_back(next(42));
                        }
                        for (const WorldPoint& p : evaluateSpline(degree, knots, ctrl, weights))
                            if (pts.empty() || distance(pts.back(), p) > 1e-9)
                                pts.push_back(p);
                    }
                }
            }
            if (pts.size() > 3 && distance(pts.front(), pts.back()) < 1e-9)
                pts.pop_back();
            if (pts.size() >= 3)
                loops.push_back(std::move(pts));
        }
        return loops;
    }

    void convert(const Raw& r, std::vector<EntityPtr>& out)
    {
        if (r.integer(60) == 1)
            return; // invisível
        const QString& t = r.type;
        if (t == QLatin1String("VIEWPORT")) {
            if (r.integer(69) == 1)
                return; // viewport geral da folha (o AutoCAD cria sozinho)
            const double w = r.num(40), hgt = r.num(41), viewH = r.num(45);
            if (w <= 0.0 || hgt <= 0.0)
                return;
            const WorldPoint target = r.point(17);
            auto vp = std::make_shared<ViewportEntity>(r.point(10), w, hgt,
                                                       WorldPoint{target.x + r.num(12), target.y + r.num(22)},
                                                       viewH > 0.0 ? hgt / viewH : 1.0);
            vp->locked = (r.integer(90) & 16384) != 0;
            {
                // Vista 3D: direção da vista (16/26/36) e giro (51, graus).
                const double dx = r.num(16), dy = r.num(26), dz = r.num(36);
                const double horiz = std::hypot(dx, dy);
                const double twist = r.num(51) * 3.14159265358979323846 / 180.0;
                if (horiz > 1e-9 * std::max(1.0, std::abs(dz))) {
                    vp->viewTilt = std::clamp(std::atan2(horiz, dz), 0.0, 89.0 * 3.14159265358979323846 / 180.0);
                    vp->viewAngle = std::atan2(dx, -dy) - twist;
                } else if (std::abs(twist) > 1e-12) {
                    vp->viewAngle = -twist;
                }
                if (vp->is3D()) // no 3D o centro é o alvo (17), não o deslocamento 12/22
                    vp->viewCenter = WorldPoint{target.x, target.y};
            }
            const QString clip = xdataText(r, kDynApp);
            if (clip.startsWith(QLatin1String("CLIP;"))) {
                for (const QString& part : clip.mid(5).split(QLatin1Char(';'), Qt::SkipEmptyParts)) {
                    const QStringList xy = part.split(QLatin1Char(','));
                    if (xy.size() == 2)
                        vp->clip.push_back({xy[0].toDouble(), xy[1].toDouble()});
                }
                if (vp->clip.size() < 3)
                    vp->clip.clear();
            }
            add(out, vp, r, false);
            return;
        }
        if (t == QLatin1String("LINE")) {
            auto line = std::make_shared<LineEntity>(r.point(10), r.point(11));
            line->elevation = r.num(30);
            line->endZ = r.num(31);
            add(out, line, r, false);
        } else if (t == QLatin1String("WIPEOUT")) {
            const WorldPoint ins = r.point(10), u = r.point(11), v = r.point(12);
            std::vector<WorldPoint> loop;
            for (size_t k = 0; k < r.g.size(); ++k) {
                if (r.g[k].first == 14)
                    loop.push_back({toNum(r.g[k].second), 0.0});
                else if (r.g[k].first == 24 && !loop.empty())
                    loop.back().y = toNum(r.g[k].second);
            }
            // Retangular (2 cantos) vira 4 pontos.
            if (loop.size() == 2)
                loop = {loop[0], {loop[1].x, loop[0].y}, loop[1], {loop[0].x, loop[1].y}};
            if (loop.size() > 3 && distance(loop.front(), loop.back()) < 1e-12)
                loop.pop_back();
            std::vector<WorldPoint> world;
            for (const WorldPoint& q : loop)
                world.push_back(ins + u * (q.x + 0.5) + v * (0.5 - q.y));
            if (world.size() >= 3) {
                auto h = std::make_shared<HatchEntity>(std::vector<std::vector<WorldPoint>>{world}, QStringLiteral("SOLID"), 1.0, 0.0);
                h->wipeout = true;
                h->wipeoutFrame = (r.integer(70, 7) & 1) != 0;
                add(out, h, r, false);
            }
        } else if (t == QLatin1String("XLINE") || t == QLatin1String("RAY")) {
            auto x = std::make_shared<XLineEntity>(r.point(10), r.point(11, {1, 0}), t == QLatin1String("RAY"));
            x->elevation = r.num(30);
            add(out, x, r, false);
        } else if (t == QLatin1String("POINT")) {
            auto point = std::make_shared<PointEntity>(r.point(10));
            point->elevation = r.num(30);
            add(out, point, r, false);
        } else if (t == QLatin1String("CIRCLE")) {
            if (r.num(40) > 0.0) {
                auto circle = std::make_shared<CircleEntity>(r.point(10), r.num(40));
                circle->elevation = r.num(30);
                add(out, circle, r, true);
            }
        } else if (t == QLatin1String("ARC")) {
            const double a0 = normalizeAngle(toRadians(r.num(50)));
            double sweep = normalizeAngle(toRadians(r.num(51)) - a0);
            if (sweep <= 0.0)
                sweep = 2.0 * kPi;
            if (r.num(40) > 0.0) {
                auto arc = std::make_shared<ArcEntity>(r.point(10), r.num(40), a0, sweep);
                arc->elevation = r.num(30);
                add(out, arc, r, true);
            }
        } else if (t == QLatin1String("LWPOLYLINE")) {
            const bool closed = r.integer(70) & 1;
            // Vértices e bulges guardados como estão (arcos de verdade na polilinha).
            std::vector<WorldPoint> pts;
            std::vector<double> bulges;
            for (const Group& x : r.g) {
                if (x.first == 10) {
                    pts.push_back({toNum(x.second), 0.0});
                    bulges.push_back(0.0);
                } else if (x.first == 20 && !pts.empty()) {
                    pts.back().y = toNum(x.second);
                } else if (x.first == 42 && !bulges.empty()) {
                    bulges.back() = toNum(x.second);
                }
            }
            if (pts.size() >= 2) {
                auto pl = std::make_shared<PolylineEntity>(std::move(pts), closed && pts.size() > 2);
                pl->bulges = std::move(bulges);
                pl->bulges.resize(pl->segmentCount(), 0.0);
                if (!pl->hasArcs())
                    pl->bulges.clear();
                pl->elevation = r.num(38);
                // Largura: a constante (43), ou a de cada vértice (40/41) quando é a mesma em todos.
                double w = r.num(43);
                if (w <= 0.0) {
                    double common = -1.0;
                    bool same = true;
                    for (const Group& x : r.g)
                        if (x.first == 40 || x.first == 41) {
                            const double v = toNum(x.second);
                            if (common < 0.0)
                                common = v;
                            else if (std::abs(v - common) > 1e-9)
                                same = false;
                        }
                    if (same && common > 0.0)
                        w = common;
                }
                pl->width = std::max(0.0, w);
                add(out, pl, r, true);
            }
        } else if (t == QLatin1String("POLYLINE")) {
            const int flags = r.integer(70);
            if (flags & (16 | 64)) {
                ++m_skipped[QStringLiteral("POLYLINE (3D mesh)")];
                return;
            }
            std::vector<WorldPoint> v;
            std::vector<double> b;
            std::vector<double> z;
            for (const Raw& c : r.children) {
                if (c.type != QLatin1String("VERTEX") || (c.integer(70) & 16))
                    continue;
                v.push_back(c.point(10));
                b.push_back(c.num(42));
                z.push_back(c.num(30));
            }
            const bool closed = flags & 1;
            if (flags & 8) { // 3D Polyline: Z em cada vértice, só trechos retos
                if (v.size() >= 2) {
                    auto pl = std::make_shared<PolylineEntity>(v, closed && v.size() > 2);
                    pl->zs = z;
                    add(out, pl, r, false);
                }
                return;
            }
            auto pts = withBulges(v, b, closed);
            if (pts.size() >= 2) {
                auto pl = std::make_shared<PolylineEntity>(std::move(pts), closed && pts.size() > 2);
                if (r.num(40) > 0.0 && std::abs(r.num(40) - r.num(41, r.num(40))) < 1e-9)
                    pl->width = r.num(40); // largura padrão da POLYLINE
                add(out, pl, r, !(flags & 8));
            }
        } else if (t == QLatin1String("TEXT")) {
            const QString text = decodeDxfText(r.str(1));
            if (text.trimmed().isEmpty())
                return;
            const double h = r.num(40, 2.5) > 0.0 ? r.num(40, 2.5) : 2.5;
            auto e = std::make_shared<TextEntity>(r.point(10), h, toRadians(r.num(50)), text);
            applyStyle(*e, r, true);
            const int ha = r.integer(72), va = r.integer(73);
            if ((ha != 0 || va != 0) && ha != 3 && ha != 5 && r.has(11))
                e->position = alignText(*e, ha, va, r.point(11));
            add(out, e, r, true);
        } else if (t == QLatin1String("MTEXT")) {
            QString raw;
            for (const Group& x : r.g)
                if (x.first == 3)
                    raw += x.second;
            raw += r.str(1);
            // Fonte, negrito e itálico do primeiro código \f.
            static const QRegularExpression fontCode(QStringLiteral(R"(\\f([^|;]*)(?:\|b(\d))?(?:\|i(\d))?)"));
            const QRegularExpressionMatch fm = fontCode.match(raw);
            const QStringList lines = mtextLines(raw);
            const double h = r.num(40, 2.5) > 0.0 ? r.num(40, 2.5) : 2.5;
            double angle = toRadians(r.num(50));
            if (r.has(11))
                angle = std::atan2(r.num(21), r.num(11));
            const int attach = std::clamp(r.integer(71, 1), 1, 9);
            const double spacing = h * 5.0 / 3.0 * r.num(44, 1.0);
            const double total = h + spacing * (lines.size() - 1);
            const int row = (attach - 1) / 3, col = (attach - 1) % 3;
            const double firstBaseline = row == 0 ? -h : row == 1 ? total / 2.0 - h : total - h;
            const WorldPoint ins = r.point(10);
            const WorldPoint dir{std::cos(angle), std::sin(angle)};
            const WorldPoint up{-dir.y, dir.x};
            // Um texto só, com as linhas (alinhado pela linha mais larga).
            auto e = std::make_shared<TextEntity>(ins, h, angle, lines.join(QLatin1Char('\n')));
            applyStyle(*e, r, true);
            e->widthFactor = styleOf(e->style) ? styleOf(e->style)->widthFactor : 1.0; // 41 no MTEXT é a largura da caixa
            e->oblique = styleOf(e->style) ? styleOf(e->style)->oblique : 0.0;
            if (fm.hasMatch() && !fm.captured(1).trimmed().isEmpty()) {
                e->fontFamily = fm.captured(1).trimmed();
                e->bold = fm.captured(2) == QLatin1String("1");
                e->italic = fm.captured(3) == QLatin1String("1");
            }
            if (e->text.trimmed().isEmpty())
                return;
            const double w = e->width();
            const double dx = col == 0 ? 0.0 : col == 1 ? -w / 2.0 : -w;
            e->position = {ins.x + dir.x * dx + up.x * firstBaseline, ins.y + dir.y * dx + up.y * firstBaseline};
            add(out, e, r, false);
        } else if (t == QLatin1String("ATTDEF")) {
            const double h = r.num(40, 2.5) > 0.0 ? r.num(40, 2.5) : 2.5;
            auto e = std::make_shared<AttributeDefinition>(r.str(2).trimmed().toUpper(), decodeDxfText(r.str(3)),
                                                           decodeDxfText(r.str(1)), r.point(10), h,
                                                           toRadians(r.num(50)));
            const int flags = r.integer(70);
            e->invisible = flags & 1;
            e->constant = flags & 2;
            const int ha = r.integer(72), va = r.integer(74);
            if ((ha != 0 || va != 0) && ha != 3 && ha != 5 && r.has(11)) {
                TextEntity probe(r.point(10), h, e->angle, e->defaultValue.isEmpty() ? e->tag : e->defaultValue);
                e->position = alignText(probe, ha, va, r.point(11));
            }
            add(out, e, r, true);
        } else if (t == QLatin1String("INSERT")) {
            const QString insertName = decodeDxfText(r.str(2).trimmed());
            BlockDefPtr def;
            DynValues dynValues;
            // Bloco dinâmico mudado: o INSERT aponta para um *U com a forma pronta
            // (para o AutoCAD); aqui voltamos ao bloco de verdade com os valores.
            QString realName;
            if (const QString dyn = xdataText(r, kDynApp); !dyn.isEmpty() && dynValuesFromJson(dyn, realName, dynValues)) {
                def = block(realName);
                if (def && realName.compare(insertName, Qt::CaseInsensitive) != 0)
                    m_dynAnon.insert(insertName.toUpper());
            }
            if (!def) {
                def = block(insertName);
                dynValues.clear();
                m_plainUse.insert(insertName.toUpper());
            }
            if (!def)
                return;
            auto e = std::make_shared<BlockReference>(def, r.point(10));
            for (const auto& [key, v] : dynValues)
                if (const BlockParameter* p = def->parameter(key))
                    e->setValue(*p, v);
            e->scaleX = r.num(41, 1.0);
            e->scaleY = r.num(42, 1.0);
            if (e->scaleX == 0.0)
                e->scaleX = 1.0;
            if (e->scaleY == 0.0)
                e->scaleY = 1.0;
            e->rotation = normalizeAngle(toRadians(r.num(50)));
            for (const Raw& c : r.children)
                if (c.type == QLatin1String("ATTRIB"))
                    e->attributes.push_back({c.str(2).trimmed().toUpper(), decodeDxfText(c.str(1))});
            readXclip(r, *e);
            add(out, e, r, true);
        } else if (t == QLatin1String("ACAD_TABLE")) {
            if (auto tb = tableFrom(r)) {
                m_dimAnon.insert(decodeDxfText(r.str(2).trimmed()).toUpper());
                add(out, tb, r, false);
                return;
            }
            BlockDefPtr def = block(decodeDxfText(r.str(2).trimmed()));
            if (!def)
                return;
            m_plainUse.insert(decodeDxfText(r.str(2).trimmed()).toUpper());
            add(out, std::make_shared<BlockReference>(def, WorldPoint{r.num(10), r.num(20)}), r, false);
        } else if (t == QLatin1String("MULTILEADER") || t == QLatin1String("MLEADER")) {
            if (auto ml = mleaderFrom(r))
                add(out, ml, r, false);
        } else if (t == QLatin1String("DIMENSION") || t == QLatin1String("ARC_DIMENSION") || t == QLatin1String("LARGE_RADIAL_DIMENSION")) {
            if (auto dim = dimensionFrom(r, t)) {
                m_dimAnon.insert(decodeDxfText(r.str(2).trimmed()).toUpper());
                add(out, dim, r, false);
                return;
            }
            // Tipo que não conhecemos: desenhada pelo bloco dela (*D...), como inserção.
            BlockDefPtr def = block(decodeDxfText(r.str(2).trimmed()));
            if (!def)
                return;
            m_plainUse.insert(decodeDxfText(r.str(2).trimmed()).toUpper());
            add(out, std::make_shared<BlockReference>(def, WorldPoint{0.0, 0.0}), r, false);
        } else if (t == QLatin1String("HATCH")) {
            auto loops = hatchLoops(r);
            if (loops.empty())
                return;
            const bool solid = r.integer(70) & 1;
            const QString name = solid ? QStringLiteral("SOLID") : r.str(2, QStringLiteral("ANSI31")).trimmed().toUpper();
            auto hatch = std::make_shared<HatchEntity>(std::move(loops), name, r.num(41, 1.0), toRadians(r.num(52)));
            // Origem do padrão: a base da 1ª família menos a origem dela no padrão.
            if (const HatchPattern* pat = findHatchPattern(name); pat && !pat->families.empty() && r.has(43)) {
                const HatchLineFamily& f = pat->families.front();
                const WorldPoint famBase = rotatePoint({f.originX * hatch->patternScale, f.originY * hatch->patternScale},
                                                      {0, 0}, hatch->patternAngle);
                hatch->origin = WorldPoint{r.num(43), r.num(44)} - famBase;
            }
            if (r.integer(71) == 1) { // associativa: objetos do contorno (330 depois de cada 97)
                PendingHatch ph{hatch, {}};
                bool afterCount = false;
                int seedsLeft = -1;
                WorldPoint seed;
                for (const auto& [code, value] : r.g) {
                    if (code == 97)
                        afterCount = true;
                    else if (code == 330 && afterCount)
                        ph.handles.push_back(value.trimmed().toUpper());
                    else if (code == 98)
                        seedsLeft = value.trimmed().toInt();
                    else if (seedsLeft > 0 && code == 10)
                        seed.x = toNum(value);
                    else if (seedsLeft > 0 && code == 20) {
                        seed.y = toNum(value);
                        hatch->seeds.push_back(seed);
                        --seedsLeft;
                    }
                }
                if (!ph.handles.empty())
                    m_pendingHatches.push_back(std::move(ph));
            }
            if (r.integer(450) == 1) { // gradiente
                static const std::map<QString, QString> names = {
                    {QStringLiteral("LINEAR"), QStringLiteral("GR_LINEAR")}, {QStringLiteral("CYLINDER"), QStringLiteral("GR_CYLIN")},
                    {QStringLiteral("INVCYLINDER"), QStringLiteral("GR_INVCYL")}, {QStringLiteral("SPHERICAL"), QStringLiteral("GR_SPHER")},
                    {QStringLiteral("INVSPHERICAL"), QStringLiteral("GR_INVSPH")}, {QStringLiteral("HEMISPHERICAL"), QStringLiteral("GR_HEMISP")},
                    {QStringLiteral("INVHEMISPHERICAL"), QStringLiteral("GR_INVHEM")}, {QStringLiteral("CURVED"), QStringLiteral("GR_CURVED")},
                    {QStringLiteral("INVCURVED"), QStringLiteral("GR_INVCUR")}};
                const auto it = names.find(r.str(470, QStringLiteral("LINEAR")).trimmed().toUpper());
                hatch->pattern = it != names.end() ? it->second : QStringLiteral("GR_LINEAR");
                hatch->patternAngle = r.num(460);
                hatch->gradCentered = r.num(461) == 0.0;
                // Cores: depois de cada 463 vêm 63 (índice) e 421 (RGB).
                int k = -1;
                for (const auto& [code, value] : r.g) {
                    if (code == 463)
                        ++k;
                    else if (k >= 0 && k < 2 && (code == 63 || code == 421)) {
                        Color& c = k == 0 ? hatch->gradColor1 : hatch->gradColor2;
                        if (code == 421) {
                            const uint v = value.trimmed().toUInt();
                            const QColor q(int((v >> 16) & 0xff), int((v >> 8) & 0xff), int(v & 0xff));
                            if (!(c.kind == Color::Kind::Index && c.toQColor().rgb() == q.rgb()))
                                c = Color::fromRgb(q);
                        } else if (c.kind != Color::Kind::True) {
                            c = Color::fromIndex(std::clamp(value.trimmed().toInt(), 1, 255));
                        }
                    }
                }
            }
            add(out, hatch, r, true);
        } else if (t == QLatin1String("SOLID") || t == QLatin1String("TRACE")) {
            const WorldPoint p0 = r.point(10), p1 = r.point(11), p2 = r.point(12), p3 = r.point(13, p2);
            std::vector<WorldPoint> loop = {p0, p1, p3, p2};
            if (distance(p2, p3) < 1e-12)
                loop.pop_back();
            add(out, std::make_shared<HatchEntity>(std::vector<std::vector<WorldPoint>>{loop}, QStringLiteral("SOLID"), 1.0, 0.0), r, true);
        } else if (t == QLatin1String("MESH")) {
            // Malha do AutoCAD (AcDbSubDMesh): vértices e faces (polígonos).
            auto e = std::make_shared<ModelerEntity>();
            e->dxfType = t;
            e->sourceHandle = r.str(5).trimmed().toUpper();
            bool inMesh = false;
            int stage = 0, remaining = 0, faceLeft = 0;
            std::vector<int> face;
            std::set<std::pair<int, int>> edgeSet;
            for (size_t gi = 0; gi < r.g.size(); ++gi) {
                const Group& x = r.g[gi];
                if (x.first == 100) {
                    inMesh = x.second.trimmed() == QLatin1String("AcDbSubDMesh");
                    continue;
                }
                if (!inMesh)
                    continue;
                if (x.first == 92) {
                    stage = 1;
                } else if (x.first == 10 && stage == 1) {
                    ModelerEntity::V3 v;
                    v.x = x.second.trimmed().toDouble();
                    if (gi + 2 < r.g.size() && r.g[gi + 1].first == 20 && r.g[gi + 2].first == 30) {
                        v.y = r.g[gi + 1].second.trimmed().toDouble();
                        v.z = r.g[gi + 2].second.trimmed().toDouble();
                        gi += 2;
                    }
                    e->fverts.push_back(v);
                } else if (x.first == 93) {
                    stage = 2;
                    remaining = x.second.trimmed().toInt();
                    faceLeft = 0;
                } else if (x.first == 90 && stage == 2 && remaining > 0) {
                    --remaining;
                    const int v = x.second.trimmed().toInt();
                    if (faceLeft == 0) {
                        faceLeft = v;
                        face.clear();
                    } else {
                        face.push_back(v);
                        if (--faceLeft == 0 && face.size() >= 3) {
                            const int n = int(e->fverts.size());
                            bool ok = true;
                            for (int k : face)
                                ok = ok && k >= 0 && k < n;
                            if (!ok)
                                continue;
                            for (size_t k = 1; k + 1 < face.size(); ++k)
                                e->tris.push_back({face[0], face[k], face[k + 1]});
                            for (size_t k = 0; k < face.size(); ++k) {
                                const int a = face[k], b = face[(k + 1) % face.size()];
                                edgeSet.insert({std::min(a, b), std::max(a, b)});
                            }
                        }
                    }
                } else if (x.first == 94 || x.first == 95) {
                    stage = 3;
                }
            }
            e->verts = e->fverts;
            e->edges.assign(edgeSet.begin(), edgeSet.end());
            if (!e->verts.empty())
                add(out, e, r, false);
        } else if (modeler::isModelerType(t)) {
            // Sólido/região/superfície: guarda o SAT (DXF 2010 ou mais velho) e a malha que o InfoModel gravou.
            auto e = std::make_shared<ModelerEntity>();
            e->dxfType = t;
            e->sourceHandle = r.str(5).trimmed().toUpper();
            bool inGeometry = false, inMesh = false;
            int nv = 0;
            for (size_t gi = 0; gi < r.g.size(); ++gi) {
                const Group& x = r.g[gi];
                if (x.first == 100) {
                    inGeometry = x.second.trimmed() == QLatin1String("AcDbModelerGeometry");
                    continue;
                }
                if (x.first == 1001) {
                    inGeometry = false;
                    inMesh = false;
                    continue;
                }
                if (inGeometry && (x.first == 1 || x.first == 3)) {
                    e->sat.push_back({x.first, x.second});
                } else if (x.first == 1000 && x.second.trimmed() == QLatin1String("MESH")) {
                    inMesh = true;
                } else if (inMesh && x.first == 1010) {
                    ModelerEntity::V3 v;
                    v.x = x.second.trimmed().toDouble();
                    if (gi + 2 < r.g.size() && r.g[gi + 1].first == 1020 && r.g[gi + 2].first == 1030) {
                        v.y = r.g[gi + 1].second.trimmed().toDouble();
                        v.z = r.g[gi + 2].second.trimmed().toDouble();
                        gi += 2;
                    }
                    e->verts.push_back(v);
                    ++nv;
                } else if (inMesh && x.first == 1071) {
                    const qint64 pk = x.second.trimmed().toLongLong();
                    const int a = int((pk >> 16) & 0xffff), b = int(pk & 0xffff);
                    if (a < nv && b < nv)
                        e->edges.push_back({a, b});
                }
            }
            add(out, e, r, true);
        } else if (t == QLatin1String("IMAGE")) {
            const auto def = m_imageDefs.find(r.str(340).trimmed().toUpper());
            const double w = std::max(1.0, r.num(13, 1.0)), hgt = std::max(1.0, r.num(23, 1.0));
            const WorldPoint u{r.num(11) * w, r.num(21) * w}, v{r.num(12) * hgt, r.num(22) * hgt};
            auto e = std::make_shared<ImageEntity>(def != m_imageDefs.end() ? def->second : QString(), r.point(10), u, v);
            e->pixels = QSize(int(w), int(hgt));
            e->fade = std::clamp(r.integer(283), 0, 100);
            e->brightness = std::clamp(r.integer(281, 50), 0, 100);
            e->contrast = std::clamp(r.integer(282, 50), 0, 100);
            add(out, e, r, true);
        } else if (t == QLatin1String("ELLIPSE")) {
            const WorldPoint c = r.point(10), m = r.point(11);
            const double rx = std::hypot(m.x, m.y), ry = rx * r.num(40, 1.0);
            double a0 = r.num(41, 0.0), a1 = r.num(42, 2.0 * kPi);
            while (a1 <= a0)
                a1 += 2.0 * kPi;
            (void)ry;
            // Elipse de verdade (sem virar polilinha).
            auto el = std::make_shared<EllipseEntity>(c, m, r.num(40, 1.0));
            if (r.num(230, 1.0) < 0.0) { // extrusão para baixo: espelhada no eixo Y
                el->center.x = -el->center.x;
                el->majorAxis.x = -el->majorAxis.x;
                const double s0 = -a1, s1 = -a0;
                a0 = s0;
                a1 = s1;
            }
            el->startParam = a0;
            el->endParam = a1;
            el->elevation = r.num(30, 0.0);
            add(out, el, r, false);
        } else if (t == QLatin1String("SPLINE")) {
            std::vector<double> knots, weights;
            std::vector<WorldPoint> ctrl, fit;
            for (size_t k = 0; k < r.g.size(); ++k) {
                const Group& x = r.g[k];
                if (x.first == 40)
                    knots.push_back(toNum(x.second));
                else if (x.first == 41)
                    weights.push_back(toNum(x.second));
                else if (x.first == 10)
                    ctrl.push_back({toNum(x.second), 0.0});
                else if (x.first == 20 && !ctrl.empty())
                    ctrl.back().y = toNum(x.second);
                else if (x.first == 11)
                    fit.push_back({toNum(x.second), 0.0});
                else if (x.first == 21 && !fit.empty())
                    fit.back().y = toNum(x.second);
            }
            // Spline de verdade (sem virar polilinha).
            std::shared_ptr<SplineEntity> sp;
            const int deg = r.integer(71, 3);
            if (ctrl.size() > size_t(deg) && knots.size() == ctrl.size() + size_t(deg) + 1) {
                sp = std::make_shared<SplineEntity>();
                sp->degree = deg;
                sp->knots = knots;
                sp->control = ctrl;
                if (weights.size() == ctrl.size())
                    sp->weights = weights;
                sp->fit = fit;
            } else if (fit.size() >= 2) {
                sp = SplineEntity::throughPoints(fit);
            } else if (ctrl.size() >= 2) {
                sp = SplineEntity::fromControlPoints(ctrl, deg);
            }
            if (sp) {
                sp->closed = r.integer(70) & 1;
                add(out, sp, r, false);
            }
        } else if (t == QLatin1String("LEADER")) {
            std::vector<WorldPoint> pts;
            for (size_t k = 0; k < r.g.size(); ++k) {
                if (r.g[k].first == 10)
                    pts.push_back({toNum(r.g[k].second), 0.0});
                else if (r.g[k].first == 20 && !pts.empty())
                    pts.back().y = toNum(r.g[k].second);
            }
            if (pts.size() >= 2)
                add(out, std::make_shared<PolylineEntity>(std::move(pts), false), r, false);
        } else if (t == QLatin1String("VIEWPORT") || t == QLatin1String("ATTRIB") || t == QLatin1String("SEQEND")
                   || t == QLatin1String("VERTEX")) {
            // nada
        } else {
            ++m_skipped[t];
        }
    }

    std::vector<Group> m_g;
    size_t m_i = 0;
    std::vector<Layer> m_layers;
    QString m_currentLayer = QStringLiteral("0");
    QString m_currentTextStyle = QStringLiteral("Standard");
    std::vector<TextStyle> m_textStyles;
    const TextStyle* styleOf(const QString& name) const
    {
        for (const TextStyle& t : m_textStyles)
            if (t.name.compare(name, Qt::CaseInsensitive) == 0)
                return &t;
        return nullptr;
    }
    // Texto com o estilo do arquivo: fonte do estilo, largura (41) e inclinação (51).
    void applyStyle(TextEntity& e, const Raw& r, bool fontFromStyle) const
    {
        e.style = decodeDxfText(r.str(7, QStringLiteral("Standard")).trimmed());
        const TextStyle* st = styleOf(e.style);
        if (st) {
            e.style = st->name;
            if (fontFromStyle) {
                e.fontFamily = st->font;
                e.bold = st->bold;
                e.italic = st->italic;
            }
        } else {
            e.style = QStringLiteral("Standard");
        }
        e.widthFactor = r.has(41) && r.num(41) > 0.0 ? r.num(41) : (st ? st->widthFactor : 1.0);
        e.oblique = r.has(51) ? toRadians(r.num(51)) : (st ? st->oblique : 0.0);
    }
    double m_ltscale = 1.0;
    int m_xclipFrame = 2;
    DrawingUnits m_units;
    std::vector<Raw> m_paperEntities;                     // da folha ativa
    std::map<QString, std::vector<Raw>> m_paperBlocks;    // *PAPER_SPACE0, 1...
    std::map<QString, QString> m_blockRecords;            // handle -> nome do bloco
    struct RawLayout
    {
        QString name;
        int order = 0;
        QString block; // nome do bloco (maiúsculas)
        double paperW = 0.0, paperH = 0.0, margin = 10.0;
        int rotation = 0;
        QString paperName;
        PlotSettings plot;
        bool model = false;
    };
    PlotSettings m_modelPlot = defaultModelPlot();
    std::vector<RawLayout> m_layouts;

    // XCLIP: INSERT -> {ACAD_XDICTIONARY} -> ACAD_FILTER -> SPATIAL -> SPATIAL_FILTER.
    // Os pontos vêm no desenho (WCS) e a 1ª matriz (inversa da inserção) leva para o bloco.
    void readXclip(const Raw& r, BlockReference& e) const
    {
        QString xdict;
        bool inXdict = false;
        for (const Group& x : r.g) {
            if (x.first == 102)
                inXdict = x.second.trimmed().compare(QLatin1String("{ACAD_XDICTIONARY"), Qt::CaseInsensitive) == 0;
            else if (inXdict && x.first == 360)
                xdict = x.second.trimmed().toUpper();
        }
        if (xdict.isEmpty())
            return;
        auto entry = [&](const QString& dict, const char* key) -> QString {
            const auto d = m_dictEntries.find(dict);
            if (d == m_dictEntries.end())
                return {};
            const auto k = d->second.find(QString::fromLatin1(key));
            return k == d->second.end() ? QString() : k->second;
        };
        const QString filterDict = entry(xdict, "ACAD_FILTER");
        const auto f = m_spatialFilters.find(entry(filterDict, "SPATIAL"));
        if (filterDict.isEmpty() || f == m_spatialFilters.end())
            return;
        std::vector<WorldPoint> pts;
        std::vector<double> m;
        double x = 0.0;
        bool haveX = false;
        int display = 1;
        for (const Group& g : f->second.g) {
            if (g.first == 10) {
                x = toNum(g.second);
                haveX = true;
            } else if (g.first == 20 && haveX) {
                pts.push_back({x, toNum(g.second)});
                haveX = false;
            } else if (g.first == 71) {
                display = int(toNum(g.second));
            } else if (g.first == 40) {
                m.push_back(toNum(g.second));
            }
        }
        if (pts.size() == 2) // retângulo: dois cantos
            pts = {pts[0], {pts[1].x, pts[0].y}, pts[1], {pts[0].x, pts[1].y}};
        if (pts.size() < 3)
            return;
        Affine toBlock = e.transform().inverted();
        if (m.size() >= 12) {
            toBlock.a = m[0], toBlock.c = m[1], toBlock.tx = m[3];
            toBlock.b = m[4], toBlock.d = m[5], toBlock.ty = m[7];
        }
        if (m.size() >= 24) { // 2ª matriz: do desenho para o sistema do contorno (normalmente identidade)
            Affine clipT;
            clipT.a = m[12], clipT.c = m[13], clipT.tx = m[15];
            clipT.b = m[16], clipT.d = m[17], clipT.ty = m[19];
            toBlock = toBlock * clipT.inverted();
        }
        // Invertido pelo AutoCAD: o contorno original fica num XRECORD (ACAD_INVERTEDCLIP_ROUNDTRIP).
        {
            QString filterXdict;
            bool inX = false;
            for (const Group& g : f->second.g) {
                if (g.first == 102)
                    inX = g.second.trimmed().compare(QLatin1String("{ACAD_XDICTIONARY"), Qt::CaseInsensitive) == 0;
                else if (inX && g.first == 360)
                    filterXdict = g.second.trimmed().toUpper();
            }
            const auto xr = m_xrecords.find(entry(filterXdict, "ACAD_XREC_ROUNDTRIP"));
            if (!filterXdict.isEmpty() && xr != m_xrecords.end()) {
                std::vector<WorldPoint> hole;
                bool inHole = false;
                double hx = 0.0;
                for (const Group& g : xr->second.g) {
                    if (g.first == 102)
                        inHole = g.second.trimmed() == QLatin1String("ACAD_INVERTEDCLIP_ROUNDTRIP");
                    else if (inHole && g.first == 10)
                        hx = toNum(g.second);
                    else if (inHole && g.first == 20)
                        hole.push_back({hx, toNum(g.second)});
                }
                if (hole.size() == 2)
                    hole = {hole[0], {hole[1].x, hole[0].y}, hole[1], {hole[0].x, hole[1].y}};
                if (hole.size() >= 3) {
                    for (WorldPoint& p : hole)
                        p = toBlock.apply(p);
                    e.clip = hole;
                    e.clipInvert = true;
                    e.clipOn = display != 0;
                    return;
                }
            }
        }
        for (WorldPoint& p : pts)
            p = toBlock.apply(p);
        // Recorte invertido gravado por este programa: caixa + fenda + contorno.
        Box ext;
        for (const WorldPoint& p : pts)
            ext.add(p);
        const double tol = 1e-9 * std::max({1.0, ext.maxX - ext.minX, ext.maxY - ext.minY});
        auto same = [tol](double u, double v) { return std::abs(u - v) <= tol; };
        const double slit = 1e-4 * std::max({1.0, ext.maxX - ext.minX, ext.maxY - ext.minY});
        if (pts.size() >= 10 && same(pts[1].x, pts[2].x) && same(pts[1].x, pts[5].x) && same(pts[1].x, pts[6].x)
            && same(pts[0].x, pts[7].x) && same(pts[0].y, pts[1].y) && same(pts[6].y, pts[7].y)
            && std::abs(pts[0].y - pts[7].y) <= slit) {
            e.clip = {{pts[0].x, (pts[0].y + pts[7].y) / 2}};
            e.clip.insert(e.clip.end(), pts.begin() + 8, pts.end());
            e.clipInvert = true;
        } else {
            e.clip = pts;
        }
        e.clipOn = display != 0;
    }

    void readObjects()
    {
        while (m_i < m_g.size() && !atZero(QStringLiteral("ENDSEC"))) {
            if (atZero(QStringLiteral("IMAGEDEF"))) {
                const Raw r = readRecord();
                m_imageDefs[r.str(5).trimmed().toUpper()] = decodeDxfText(r.str(1).trimmed());
                continue;
            }
            if (atZero(QStringLiteral("DICTIONARY")) || atZero(QStringLiteral("ACDBDICTIONARYWDFLT"))) {
                // Nome de cada objeto no dicionário (estilos de multileader, variáveis...).
                const Raw r = readRecord();
                const QString self = r.str(5).trimmed().toUpper();
                QString key;
                for (const Group& x : r.g) {
                    if (x.first == 3)
                        key = decodeDxfText(x.second.trimmed());
                    else if ((x.first == 350 || x.first == 360) && !key.isEmpty()) {
                        m_dictKey[x.second.trimmed().toUpper()] = key;
                        m_dictEntries[self][key.toUpper()] = x.second.trimmed().toUpper();
                    }
                }
                continue;
            }
            if (atZero(QStringLiteral("SORTENTSTABLE"))) {
                // Ordem de desenho (DRAWORDER): pares 331 (objeto) + 5 (chave de ordem).
                const Raw r = readRecord();
                QString entityHandle;
                for (const Group& x : r.g) {
                    if (x.first == 331)
                        entityHandle = x.second.trimmed().toUpper();
                    else if (x.first == 5 && !entityHandle.isEmpty()) {
                        bool ok = false;
                        const quint64 key = x.second.trimmed().toULongLong(&ok, 16);
                        if (ok)
                            m_sortKeys[entityHandle] = key;
                        entityHandle.clear();
                    }
                }
                continue;
            }
            if (atZero(QStringLiteral("SPATIAL_FILTER"))) {
                const Raw r = readRecord();
                m_spatialFilters[r.str(5).trimmed().toUpper()] = r;
                continue;
            }
            if (atZero(QStringLiteral("TABLESTYLE"))) {
                const Raw r = readRecord();
                m_tableStyleRaw[r.str(5).trimmed().toUpper()] = r;
                continue;
            }
            if (atZero(QStringLiteral("MLEADERSTYLE"))) {
                const Raw r = readRecord();
                m_mlStyleRaw[r.str(5).trimmed().toUpper()] = r;
                continue;
            }
            if (atZero(QStringLiteral("DICTIONARYVAR"))) {
                const Raw r = readRecord();
                m_dictVar[r.str(5).trimmed().toUpper()] = decodeDxfText(r.str(1).trimmed());
                continue;
            }
            if (atZero(QStringLiteral("XRECORD"))) {
                const Raw r = readRecord();
                m_xrecords[r.str(5).trimmed().toUpper()] = r;
                QString json, key, solid;
                for (const Group& x : r.g) {
                    if (x.first != 1)
                        continue;
                    if (key.isEmpty()) {
                        key = x.second.trimmed();
                        if (key != kLayerStatesKey && key != kLayerFiltersKey && key != kCoordSysKey && key != kConstraintsKey && key != kSolidsKey && key != kProjectKey)
                            break;
                        continue;
                    }
                    if (key == kSolidsKey) {
                        const QString v = x.second.trimmed();
                        if (v.startsWith(QLatin1String("H:")))
                            solid = v.mid(2).toUpper();
                        else if (!solid.isEmpty())
                            m_solidBreps[solid] += v;
                        continue;
                    }
                    json += x.second.trimmed();
                }
                const QString decoded = QString::fromUtf8(QByteArray::fromBase64(json.toLatin1()));
                if (key == kLayerStatesKey)
                    m_layerStates = layerStatesFromJson(decoded);
                else if (key == kLayerFiltersKey)
                    m_layerFilters = layerFiltersFromJson(decoded);
                else if (key == kProjectKey)
                    m_projectFolder = decoded;
                else if (key == kCoordSysKey) {
                    m_coordSystem = decoded;
                    m_geoMap = r.has(70) ? std::clamp(r.integer(70), 0, 1) : 0;
                }
                else if (key == kConstraintsKey)
                    m_constraintsJson = decoded;
                continue;
            }
            if (!atZero(QStringLiteral("LAYOUT"))) {
                ++m_i;
                continue;
            }
            const Raw r = readRecord();
            RawLayout l;
            bool inLayout = false;
            QString blockHandle;
            double w1x = 0, w1y = 0, w2x = 0, w2y = 0, num = 1.0, den = 1.0;
            int flags = 0, type = 5, stdScale = 16;
            bool hasType = false;
            for (const Group& x : r.g) {
                if (!inLayout) {
                    const QString v = x.second.trimmed();
                    switch (x.first) {
                    case 2: l.plot.device = v.compare(QLatin1String("DWG To PDF.pc3"), Qt::CaseInsensitive) == 0
                                                    || v.compare(QLatin1String("none_device"), Qt::CaseInsensitive) == 0
                                                    || v.isEmpty()
                                                ? QStringLiteral("PDF")
                                                : v;
                        break;
                    case 7: if (!v.isEmpty()) l.plot.penTable = v; break;
                    case 46: l.plot.offsetX = toNum(v); break;
                    case 47: l.plot.offsetY = toNum(v); break;
                    case 48: w1x = toNum(v); break;
                    case 49: w1y = toNum(v); break;
                    case 140: w2x = toNum(v); break;
                    case 141: w2y = toNum(v); break;
                    case 142: num = toNum(v); break;
                    case 143: den = toNum(v); break;
                    case 70: flags = v.toInt(); break;
                    case 74: type = v.toInt(); hasType = true; break;
                    case 75: stdScale = v.toInt(); break;
                    default: break;
                    }
                }
                if (x.first == 100)
                    inLayout = x.second.trimmed() == QLatin1String("AcDbLayout");
                else if (inLayout && x.first == 1)
                    l.name = decodeDxfText(x.second.trimmed());
                else if (inLayout && x.first == 71)
                    l.order = x.second.trimmed().toInt();
                else if (inLayout && x.first == 330)
                    blockHandle = x.second.trimmed().toUpper();
                else if (!inLayout && x.first == 44)
                    l.paperW = toNum(x.second);
                else if (!inLayout && x.first == 45)
                    l.paperH = toNum(x.second);
                else if (!inLayout && x.first == 40)
                    l.margin = toNum(x.second);
                else if (!inLayout && x.first == 73)
                    l.rotation = x.second.trimmed().toInt();
                else if (!inLayout && x.first == 4)
                    l.paperName = x.second.trimmed();
            }
            // Configuração de página lida.
            l.model = l.name.compare(QLatin1String("Model"), Qt::CaseInsensitive) == 0;
            l.plot.center = flags & 4;
            l.plot.usePenTable = flags & 32;
            l.plot.lineweights = flags & 128;
            l.plot.fit = (flags & 16) && stdScale == 0;
            const double unitMm = l.model ? 1000.0 : 1.0;
            if ((flags & 16) && stdScale == 16)
                l.plot.scaleDenominator = unitMm; // 1:1 em unidades do desenho
            else if (num > 0.0 && den > 0.0)
                l.plot.scaleDenominator = den / num * unitMm;
            l.plot.window1 = {w1x, w1y};
            l.plot.window2 = {w2x, w2y};
            if (hasType)
                l.plot.area = type == 0   ? PlotSettings::Area::Display
                              : type == 1 ? PlotSettings::Area::Extents
                              : type == 4 ? PlotSettings::Area::Window
                              : l.model   ? PlotSettings::Area::Extents
                                          : PlotSettings::Area::Layout;
            if (l.model) {
                PlotSettings mp = l.plot;
                if (l.paperW > 1.0 && l.paperH > 1.0) {
                    double pw = l.paperW, ph = l.paperH;
                    if (l.rotation == 1 || l.rotation == 3)
                        std::swap(pw, ph);
                    mp.paperWidth = pw;
                    mp.paperHeight = ph;
                    mp.paper = QStringLiteral("Custom");
                    for (const PaperSize& s : paperSizes())
                        if (std::abs(s.width - std::min(pw, ph)) < 1.0 && std::abs(s.height - std::max(pw, ph)) < 1.0)
                            mp.paper = QString::fromLatin1(s.name);
                }
                m_modelPlot = mp;
                continue;
            }
            if (l.name.isEmpty())
                continue;
            const auto rec = m_blockRecords.find(blockHandle);
            l.block = rec != m_blockRecords.end() ? rec->second : QString();
            m_layouts.push_back(l);
        }
        ++m_i;
    }

    void readLayouts(DxfDrawing& out)
    {
        std::sort(m_layouts.begin(), m_layouts.end(), [](const RawLayout& a, const RawLayout& b) { return a.order < b.order; });
        if (m_layouts.empty()) { // DXF sem objetos LAYOUT (R12): uma folha só
            RawLayout l;
            l.name = QStringLiteral("Layout1");
            l.block = QStringLiteral("*PAPER_SPACE");
            m_layouts.push_back(l);
        }
        out.tables.layouts.clear();
        out.tables.modelPlot = m_modelPlot;
        int nextId = 1;
        for (const RawLayout& l : m_layouts) {
            LayoutDef def;
            def.id = nextId++;
            def.name = l.name;
            if (l.paperW > 1.0 && l.paperH > 1.0) {
                double w = l.paperW, h = l.paperH;
                if (l.rotation == 1 || l.rotation == 3)
                    std::swap(w, h);
                def.paperWidth = w;
                def.paperHeight = h;
                def.margin = std::clamp(l.margin, 0.0, std::min(w, h) / 4.0);
                def.paper = QStringLiteral("Custom");
                for (const PaperSize& ps : paperSizes())
                    if ((std::abs(ps.width - std::min(w, h)) < 1.0 && std::abs(ps.height - std::max(w, h)) < 1.0))
                        def.paper = QString::fromLatin1(ps.name);
            }
            def.plot = l.plot;
            def.plot.paper = def.paper;
            def.plot.paperWidth = def.paperWidth;
            def.plot.paperHeight = def.paperHeight;
            const std::vector<Raw>* raws = nullptr;
            if (l.block.isEmpty() || l.block == QLatin1String("*PAPER_SPACE"))
                raws = &m_paperEntities;
            else if (const auto it = m_paperBlocks.find(l.block); it != m_paperBlocks.end())
                raws = &it->second;
            std::vector<EntityPtr> items;
            if (raws)
                for (const Raw& r : *raws)
                    convert(r, items);
            def.initialized = !items.empty();
            for (const EntityPtr& e : items) {
                const_cast<Entity&>(*e).space = def.id; // recém-criados, ainda não compartilhados
                out.entities.push_back(e);
            }
            out.tables.layouts.push_back(def);
        }
    }
    std::vector<Raw> m_modelEntities;
    std::map<QString, RawBlock> m_rawBlocks;
    std::map<QString, BlockDefPtr> m_blocks;
    std::vector<LayerState> m_layerStates;
    std::vector<LayerFilter> m_layerFilters;
    QString m_coordSystem;
    QString m_projectFolder;
    int m_geoMap = 0;
    QString m_constraintsJson;
    std::map<QString, QString> m_solidBreps; // handle do MESH -> BRep (base64)
    std::map<QString, quint64> m_sortKeys; // SORTENTSTABLE: handle do objeto -> chave de ordem
    mutable std::map<QString, const Entity*> m_byHandle; // handle do DXF -> objeto lido
    struct PendingHatch
    {
        std::shared_ptr<HatchEntity> hatch;
        std::vector<QString> handles;
    };
    std::vector<PendingHatch> m_pendingHatches;
    std::map<QString, QString> m_imageDefs; // handle do IMAGEDEF -> arquivo
    std::map<QString, QString> m_dynJson; // bloco -> parâmetros e ações (XDATA APPROADS_DYN)
    std::map<QString, std::map<QString, QString>> m_dictEntries; // dicionário -> nome -> objeto
    std::map<QString, Raw> m_spatialFilters; // XCLIP (SPATIAL_FILTER) por handle
    std::map<QString, Raw> m_xrecords;       // XRECORD por handle (contorno original do XCLIP invertido)
    std::map<QString, std::array<int, 3>> m_recordBehavior; // bloco -> unidade, pode explodir, escala uniforme
    std::set<QString> m_dynAnon;          // *U só usados por blocos dinâmicos (somem ao abrir)
    std::set<QString> m_plainUse;
    std::set<QString> m_dimAnon; // *D das cotas (somem: a cota se desenha sozinha)
    std::map<QString, QString> m_dictKey;       // handle -> nome no dicionário
    std::map<QString, QString> m_dictVar;       // handle do DICTIONARYVAR -> valor
    std::map<QString, Raw> m_mlStyleRaw;        // handle -> MLEADERSTYLE
    std::map<QString, Raw> m_tableStyleRaw;     // handle -> TABLESTYLE
    std::map<QString, TableStyle> m_tableStyles; // handle -> estilo lido
    bool m_tableStylesResolved = false;

    static Color fromAci(int i, const Color& byLayerAs = Color::byLayer())
    {
        if (i == 0)
            return Color::byBlock();
        if (i == 256 || i < 0)
            return byLayerAs;
        return Color::fromIndex(std::clamp(i, 1, 255));
    }
    void resolveTableStyles()
    {
        if (m_tableStylesResolved)
            return;
        m_tableStylesResolved = true;
        for (const auto& [handle, r] : m_tableStyleRaw) {
            TableStyle st;
            const auto key = m_dictKey.find(handle);
            st.name = key != m_dictKey.end() ? key->second : decodeDxfText(r.str(3).trimmed());
            if (st.name.isEmpty())
                continue;
            // Cabeçalho até o primeiro 7; depois três estilos de célula: dados, título, cabeçalho.
            int cell = -1;
            int count280 = 0;
            TableCellStyle* cs = nullptr;
            for (const Group& x : r.g) {
                const int c = x.first;
                const QString v = x.second.trimmed();
                const double d = toNum(v);
                if (c == 7) {
                    ++cell;
                    cs = cell == 0 ? &st.data : cell == 1 ? &st.title : cell == 2 ? &st.header : nullptr;
                    if (cs)
                        cs->textStyle = decodeDxfText(v).isEmpty() ? QStringLiteral("Standard") : decodeDxfText(v);
                    continue;
                }
                if (cell < 0) {
                    switch (c) {
                    case 70: st.flowUp = int(d) == 1; break;
                    case 40: st.hMargin = d; break;
                    case 41: st.vMargin = d; break;
                    case 280:
                        // O primeiro 280 é a versão; os dois seguintes, suprimir título e cabeçalho.
                        if (count280 == 1)
                            st.suppressTitle = int(d) != 0;
                        ++count280;
                        break;
                    case 281: st.suppressHeader = int(d) != 0; break;
                    default: break;
                    }
                    continue;
                }
                if (!cs)
                    continue;
                switch (c) {
                case 140: if (d > 0) cs->textHeight = d; break;
                case 170: cs->alignment = std::clamp(int(d), 1, 9); break;
                case 62: cs->textColor = fromAci(int(d)); break;
                case 63: cs->fillColor = fromAci(int(d), Color::fromIndex(7)); break;
                case 283: cs->fill = int(d) != 0; break;
                case 274: cs->borderLineweight = int(d); break;
                case 284: cs->borders = int(d) != 0; break;
                case 64: cs->borderColor = fromAci(int(d)); break;
                default: break;
                }
            }
            m_tableStyles[handle] = st;
        }
    }
    std::shared_ptr<TableEntity> tableFrom(const Raw& r)
    {
        resolveTableStyles();
        auto tb = std::make_shared<TableEntity>();
        bool inTable = false, inValue = false;
        int rows = 0, cols = 0;
        bool haveRows = false, haveCols = false;
        std::vector<double> heights, widths;
        WorldPoint dir{1, 0};
        QString styleHandle;
        std::vector<TableCell> cells;
        bool haveLegacyText = false;
        for (const Group& x : r.g) {
            const int c = x.first;
            const QString& v = x.second;
            if (c == 100) {
                inTable = v.trimmed() == QLatin1String("AcDbTable");
                continue;
            }
            if (!inTable)
                continue;
            const double d = toNum(v);
            if (c == 171) {
                cells.emplace_back();
                haveLegacyText = false;
                inValue = false;
                continue;
            }
            if (cells.empty()) {
                switch (c) {
                case 342: styleHandle = v.trimmed().toUpper(); break;
                case 11: dir.x = d; break;
                case 21: dir.y = d; break;
                case 91: if (!haveRows) rows = int(d), haveRows = true; break;
                case 92: if (!haveCols) cols = int(d), haveCols = true; break;
                case 141: heights.push_back(d); break;
                case 142: widths.push_back(d); break;
                default: break;
                }
                continue;
            }
            TableCell& cell = cells.back();
            if (c == 301) { inValue = true; continue; }
            if (c == 304) { inValue = false; continue; }
            if (inValue) {
                if ((c == 1 || c == 302) && !haveLegacyText && cell.text.isEmpty())
                    cell.text = mtextLines(v).join(QLatin1Char('\n'));
                continue;
            }
            switch (c) {
            case 173: cell.covered = int(d) == 1; break;
            case 175: cell.spanCols = std::max(1, int(d)); break;
            case 176: cell.spanRows = std::max(1, int(d)); break;
            case 1:
                cell.text = mtextLines(v).join(QLatin1Char('\n'));
                haveLegacyText = true;
                break;
            default: break;
            }
        }
        if (rows <= 0 || cols <= 0 || int(heights.size()) < rows || int(widths.size()) < cols || int(cells.size()) < rows * cols)
            return nullptr;
        tb->rowHeights.assign(heights.begin(), heights.begin() + rows);
        tb->colWidths.assign(widths.begin(), widths.begin() + cols);
        tb->cells.assign(cells.begin(), cells.begin() + rows * cols);
        for (TableCell& cell : tb->cells)
            if (cell.covered) {
                cell.spanCols = cell.spanRows = 1;
                cell.text.clear();
            }
        if (const auto s = m_tableStyles.find(styleHandle); s != m_tableStyles.end())
            tb->style = s->second;
        else if (!m_tableStyles.empty())
            tb->style = m_tableStyles.begin()->second;
        const TextStyle* ts = styleOf(tb->style.data.textStyle);
        tb->fontFamily = ts ? ts->font : QStringLiteral("Arial");
        if (const QString own = xdataText(r, kDynApp); !own.isEmpty()) {
            TableStyle st = tb->style;
            if (tableStyleFromJson(own, st))
                tb->style = st;
        }
        tb->position = {r.num(10), r.num(20)};
        tb->elevation = r.num(30);
        tb->angle = std::atan2(dir.y, dir.x);
        return tb;
    }
    std::map<QString, MLeaderStyle> m_mlStyles; // handle -> estilo lido
    bool m_mlStylesResolved = false;

    static Color fromRawColor(int raw)
    {
        const quint32 v = quint32(raw);
        switch (v >> 24) {
        case 0xC1: return Color::byBlock();
        case 0xC3: return Color::fromIndex(std::clamp(int(v & 0xff), 1, 255));
        case 0xC2: return Color::fromRgb(QColor(QRgb(v & 0xffffff)));
        default: return Color::byLayer();
        }
    }
    QString arrowOfHandle(const QString& handle) const
    {
        const auto b = m_blockRecords.find(handle.trimmed().toUpper());
        return b != m_blockRecords.end() ? arrowFromBlock(b->second) : QString();
    }
    QString textStyleOfHandle(const QString& handle) const
    {
        const auto s = m_styleHandles.find(handle.trimmed().toUpper());
        return s != m_styleHandles.end() ? s->second : QStringLiteral("Standard");
    }
    void resolveMLeaderStyles()
    {
        if (m_mlStylesResolved)
            return;
        m_mlStylesResolved = true;
        for (const auto& [handle, r] : m_mlStyleRaw) {
            MLeaderStyle st;
            const auto key = m_dictKey.find(handle);
            st.name = key != m_dictKey.end() ? key->second : decodeDxfText(r.str(3).trimmed());
            if (st.name.isEmpty())
                continue;
            st.contentType = std::clamp(r.integer(170), 0, 2);
            st.maxPoints = std::max(0, r.integer(90));
            st.firstAngle = r.num(40);
            st.secondAngle = r.num(41);
            st.leaderType = std::clamp(r.integer(173), 0, 2);
            if (r.has(91))
                st.leaderColor = fromRawColor(r.integer(91));
            st.landingGap = r.has(42) ? r.num(42) : st.landingGap;
            st.landing = r.integer(291) != 0;
            st.doglegLength = r.has(43) ? r.num(43) : st.doglegLength;
            st.arrow = r.has(341) ? arrowOfHandle(r.str(341)) : QString();
            st.arrowSize = r.has(44) ? r.num(44) : st.arrowSize;
            st.textStyle = r.has(342) ? textStyleOfHandle(r.str(342)) : st.textStyle;
            st.attachLeft = std::clamp(r.integer(174), 0, 8);
            st.attachRight = r.has(178) ? std::clamp(r.integer(178), 0, 8) : st.attachLeft;
            if (r.has(93))
                st.textColor = fromRawColor(r.integer(93));
            st.textHeight = r.has(45) && r.num(45) > 0 ? r.num(45) : st.textHeight;
            st.textFrame = r.integer(292) != 0;
            st.alwaysLeftJustify = r.integer(297) != 0;
            if (r.has(343))
                if (const auto b = m_blockRecords.find(r.str(343).trimmed().toUpper()); b != m_blockRecords.end())
                    st.blockName = b->second;
            if (r.has(94))
                st.blockColor = fromRawColor(r.integer(94));
            st.blockScale = r.has(47) && r.num(47) > 0 ? r.num(47) : 1.0;
            st.scale = r.has(142) && r.num(142) > 0 ? r.num(142) : 1.0;
            m_mlStyles[handle] = st;
        }
    }
    std::shared_ptr<MLeaderEntity> mleaderFrom(const Raw& r)
    {
        resolveMLeaderStyles();
        auto ml = std::make_shared<MLeaderEntity>();
        MLeaderStyle st;
        int depth = 0;
        double ctxScale = 1.0, ctxTextH = 0.0, ctxGap = -1.0;
        bool hasText = false, hasBlock = false;
        QString text, ctxTextStyle, blockHandle;
        WorldPoint base, textDir{1, 0}, dogleg{1, 0}, lp;
        std::vector<WorldPoint> line;
        bool haveDogleg = false;
        Raw top; // só os grupos fora do CONTEXT_DATA (os da entidade)
        int pendingCoord = 0; // 10 / 13 esperando o 20 / 23
        double px = 0.0;
        for (const Group& x : r.g) {
            const int c = x.first;
            const QString& v = x.second;
            if (c == 300 && v.trimmed() == QLatin1String("CONTEXT_DATA{")) { depth = 1; continue; }
            if (c == 302 && v.trimmed() == QLatin1String("LEADER{")) { depth = 2; continue; }
            if (c == 304 && v.trimmed() == QLatin1String("LEADER_LINE{")) { depth = 3; line.clear(); continue; }
            if (c == 305 && depth == 3) { if (!line.empty()) ml->leaders.push_back(line); depth = 2; continue; }
            if (c == 303 && depth == 2) { depth = 1; continue; }
            if (c == 301 && depth == 1) { depth = 0; continue; }
            const double d = toNum(v);
            if (depth == 3) {
                if (c == 10) px = d;
                else if (c == 20) line.push_back({px, d});
                continue;
            }
            if (depth == 2) {
                if (c == 11) px = d;
                else if (c == 21 && !haveDogleg) { dogleg = {px, d}; haveDogleg = true; }
                else if (c == 10) pendingCoord = 10, lp.x = d;
                else if (c == 20 && pendingCoord == 10) lp.y = d, pendingCoord = 0;
                continue;
            }
            if (depth == 1) {
                switch (c) {
                case 40: ctxScale = d > 0 ? d : 1.0; break;
                case 10: base.x = d; break;
                case 20: base.y = d; break;
                case 41: ctxTextH = d; break;
                case 145: ctxGap = d; break;
                case 290: hasText = int(d) != 0; break;
                case 304: text += v; break;
                case 340: ctxTextStyle = v.trimmed(); break;
                case 13: textDir.x = d; break;
                case 23: textDir.y = d; break;
                case 296: hasBlock = int(d) != 0; break;
                case 341: blockHandle = v.trimmed(); break;
                case 46: if (hasBlock) textDir = {std::cos(d), std::sin(d)}; break;
                default: break;
                }
                continue;
            }
            top.g.push_back(x);
            if (c == 340)
                if (const auto s = m_mlStyles.find(v.trimmed().toUpper()); s != m_mlStyles.end())
                    st = s->second;
        }
        const Raw& r2 = top;
        // Valores da própria entidade (o CAD grava todos).
        if (r2.has(170)) st.leaderType = std::clamp(r2.integer(170), 0, 2);
        if (r2.has(91)) st.leaderColor = fromRawColor(r2.integer(91));
        if (r2.has(291)) st.landing = r2.integer(291) != 0;
        if (r2.has(41)) st.doglegLength = r2.num(41);
        st.arrow = r2.has(342) ? arrowOfHandle(r2.str(342)) : st.arrow;
        if (r2.has(42)) st.arrowSize = r2.num(42);
        if (r2.has(172)) st.contentType = std::clamp(r2.integer(172), 0, 2);
        if (r2.has(343)) st.textStyle = textStyleOfHandle(r2.str(343));
        else if (!ctxTextStyle.isEmpty()) st.textStyle = textStyleOfHandle(ctxTextStyle);
        if (r2.has(173)) st.attachLeft = std::clamp(r2.integer(173), 0, 8);
        if (r2.has(95)) st.attachRight = std::clamp(r2.integer(95), 0, 8);
        if (r2.has(92)) st.textColor = fromRawColor(r2.integer(92));
        if (r2.has(292)) st.textFrame = r2.integer(292) != 0;
        if (r2.has(93)) st.blockColor = fromRawColor(r2.integer(93));
        st.scale = ctxScale;
        if (ctxTextH > 0) st.textHeight = ctxTextH / ctxScale;
        if (ctxGap >= 0) st.landingGap = ctxGap / ctxScale;
        if (!hasText && st.contentType == 2) st.contentType = hasBlock ? 1 : 0;
        if (hasBlock) {
            const QString h = r2.has(344) ? r2.str(344).trimmed().toUpper() : blockHandle.toUpper();
            if (const auto b = m_blockRecords.find(h); b != m_blockRecords.end()) {
                st.blockName = b->second;
                ml->block = block(b->second);
            }
            st.contentType = 1;
        }
        ml->style = st;
        const TextStyle* ts = styleOf(st.textStyle);
        ml->fontFamily = ts ? ts->font : QStringLiteral("Arial");
        if (hasText)
            ml->text = mtextLines(text).join(QLatin1Char('\n'));
        ml->angle = std::atan2(textDir.y, textDir.x);
        ml->contentPoint = base;
        const WorldPoint ux{std::cos(ml->angle), std::sin(ml->angle)};
        ml->direction = dogleg.x * ux.x + dogleg.y * ux.y >= 0 ? 1 : -1;
        if (!haveDogleg && !ml->leaders.empty())
            ml->updateDirection();
        return ml;
    }
    std::vector<DimStyle> m_dimStyles;
    QString m_currentDimStyle;
    std::map<QString, QString> m_styleHandles;        // handle do STYLE -> nome
    std::map<QString, QString> m_dimStyleTextHandle;  // estilo de cota -> handle do STYLE
    std::map<QString, QString> m_dimStyleArrowHandle; // estilo de cota -> handle do bloco da seta
    std::map<QString, QString> m_dimStyleArrow2Handle; // segunda seta (DIMBLK2)
    bool m_dimStylesResolved = false;

    // Variáveis de cota (tabela DIMSTYLE ou XDATA DSTYLE da cota) no estilo.
    void applyDimVars(DimStyle& st, const std::vector<Group>& groups, bool xdata) const
    {
        int tolOn = -1, limOn = -1;
        // DIMTOL/DIMLIM: decide o tipo de tolerância depois de ler DIMTP e DIMTM.
        auto settleTolerance = [&] {
            if (limOn == 1)
                st.tolDisplay = 3;
            else if (tolOn == 1)
                st.tolDisplay = std::abs(st.tolUpper - st.tolLower) < 1e-12 ? 1 : 2;
            else if ((tolOn == 0 || limOn == 0) && st.tolDisplay != 4)
                st.tolDisplay = 0;
        };
        auto setVar = [&](int code, const QString& value) {
            const double v = toNum(value);
            const int i = int(std::lround(v));
            auto color = [&](int aci) { return aci == 0 ? Color::byBlock() : aci == 256 ? Color::byLayer() : Color::fromIndex(std::clamp(aci, 1, 255)); };
            switch (code) {
            case 3: {
                const QString post = decodeDxfText(value);
                const int at = int(post.indexOf(QLatin1String("<>")));
                st.prefix = at >= 0 ? post.left(at) : QString();
                st.suffix = at >= 0 ? post.mid(at + 2) : post;
                break;
            }
            case 40: if (v > 0) st.overallScale = v; break;
            case 41: st.arrowSize = v; break;
            case 42: st.extOffset = v; break;
            case 43: st.baselineSpacing = v; break;
            case 44: st.extBeyond = v; break;
            case 45: st.roundOff = v; break;
            case 140: if (v > 0) st.textHeight = v; break;
            case 141: st.centerMark = std::abs(v); break;
            case 144: if (v != 0) st.linearFactor = std::abs(v); break;
            case 147: st.textGap = std::abs(v); if (v < 0) st.tolDisplay = 4; break;
            case 73: st.textHorizontal = i != 0; break;
            case 75: st.suppressExt1 = i != 0; break;
            case 76: st.suppressExt2 = i != 0; break;
            case 77: st.textVertical = std::clamp(i, 0, 4); break;
            case 78: st.suppressLeadingZeros = (i & 4) != 0; st.suppressTrailingZeros = (i & 8) != 0; st.zeroFeetInches = i & 3; break;
            case 79: st.angSuppressLeading = (i & 1) != 0; st.angSuppressTrailing = (i & 2) != 0; break;
            case 4: {
                const QString post = decodeDxfText(value);
                const int at = int(post.indexOf(QLatin1String("[]")));
                st.altPrefix = at >= 0 ? post.left(at) : QString();
                st.altSuffix = at >= 0 ? post.mid(at + 2) : post;
                break;
            }
            case 46: st.dimLineExt = v; break;
            case 47: st.tolUpper = v; break;
            case 48: st.tolLower = v; break;
            case 49: st.extFixedLength = v; break;
            case 69: st.fillMode = std::clamp(i, 0, 2); break;
            case 70: st.fillColor = color(i); break;
            case 71: tolOn = i != 0 ? 1 : 0; break;
            case 72: limOn = i != 0 ? 1 : 0; break;
            case 143: if (v > 0) st.altScale = v; break;
            case 146: if (v > 0) st.tolScale = v; break;
            case 148: st.altRound = v; break;
            case 170: st.altEnabled = i != 0; break;
            case 171: st.altDecimals = std::clamp(i, 0, 8); break;
            case 172: st.dimLineForced = i != 0; break;
            case 173: st.separateArrows = i != 0; break;
            case 174: st.textInside = i != 0; break;
            case 175: st.dimLineInside = i != 0; break;
            case 272: st.tolDecimals = std::clamp(i, 0, 8); break;
            case 273: st.altFormat = std::clamp(i, 1, 6); break;
            case 274: st.altTolDecimals = std::clamp(i, 0, 8); break;
            case 276: st.fractionFormat = std::clamp(i, 0, 2); break;
            case 277: st.unitFormat = std::clamp(i, 1, 6); break;
            case 279: st.textMovement = std::clamp(i, 0, 2); break;
            case 280: st.textJust = std::clamp(i, 0, 4); break;
            case 281: st.suppressDim1 = i != 0; break;
            case 282: st.suppressDim2 = i != 0; break;
            case 283: st.tolVertical = std::clamp(i, 0, 2); break;
            case 284: st.tolSuppressLeading = (i & 4) != 0; st.tolSuppressTrailing = (i & 8) != 0; break;
            case 285: st.altSuppressLeading = (i & 4) != 0; st.altSuppressTrailing = (i & 8) != 0; break;
            case 286: st.altTolSuppressLeading = (i & 4) != 0; st.altTolSuppressTrailing = (i & 8) != 0; break;
            case 289: st.fit = std::clamp(i, 0, 3); break;
            case 290: st.extFixed = i != 0; break;
            case 294: st.textDirection = i != 0 ? 1 : 0; break;
            case 90: st.arcSymbol = std::clamp(i, 0, 2); break;
            case 371: st.dimLineWeight = i; break;
            case 372: st.extLineWeight = i; break;
            case 176: st.dimLineColor = color(i); break;
            case 177: st.extLineColor = color(i); break;
            case 178: st.textColor = color(i); break;
            case 179: st.angularDecimals = std::clamp(i, 0, 8); break;
            case 271: st.decimals = std::clamp(i, 0, 8); break;
            case 275: st.angularFormat = std::clamp(i, 0, 4); break;
            case 278: if (i > 0) st.decimalSeparator = QChar(i); break;
            default: break;
            }
        };
        if (!xdata) {
            for (const Group& x : groups)
                setVar(x.first, x.second);
            settleTolerance();
            return;
        }
        // XDATA: 1001 ACAD, 1000 DSTYLE, 1002 {, (1070 código, valor)..., 1002 }
        bool inAcad = false, inStyle = false;
        int pending = -1;
        for (const Group& x : groups) {
            if (x.first == 1001) {
                inAcad = x.second.trimmed() == QLatin1String("ACAD");
                inStyle = false;
                continue;
            }
            if (!inAcad)
                continue;
            if (x.first == 1000 && x.second.trimmed() == QLatin1String("DSTYLE")) {
                inStyle = true;
                continue;
            }
            if (!inStyle || x.first == 1002)
                continue;
            if (pending < 0 && x.first == 1070) {
                pending = int(toNum(x.second));
                continue;
            }
            if (pending >= 0) {
                if (pending == 342 || pending == 5 || pending == 343 || pending == 344) {
                    const auto it = m_blockRecords.find(x.second.trimmed().toUpper());
                    if (x.first == 1005 && it != m_blockRecords.end()) {
                        if (pending == 344)
                            st.arrow2 = arrowFromBlock(it->second);
                        else if (pending == 343)
                            st.arrow = arrowFromBlock(it->second);
                        else
                            st.arrow = arrowFromBlock(it->second);
                    }
                } else if (pending == 340) {
                    const auto it = m_styleHandles.find(x.second.trimmed().toUpper());
                    if (it != m_styleHandles.end())
                        st.textStyle = it->second;
                } else {
                    setVar(pending, x.second);
                }
                pending = -1;
            }
        }
        if (tolOn >= 0 || limOn >= 0)
            settleTolerance();
    }
    static QString arrowFromBlock(const QString& blockName)
    {
        const QString n = blockName.trimmed().toUpper();
        if (n.isEmpty() || n == QLatin1String("_CLOSEDFILLED"))
            return QString();
        return DimStyle::arrowNames().contains(n) ? n : QString();
    }
    // Liga o estilo de texto e a seta (que vêm por handle) depois de ler as tabelas.
    void resolveDimStyles()
    {
        if (m_dimStylesResolved)
            return;
        m_dimStylesResolved = true;
        for (DimStyle& st : m_dimStyles) {
            const QString key = st.name.toUpper();
            if (const auto t = m_dimStyleTextHandle.find(key); t != m_dimStyleTextHandle.end())
                if (const auto s = m_styleHandles.find(t->second); s != m_styleHandles.end())
                    st.textStyle = s->second;
            if (const auto a = m_dimStyleArrowHandle.find(key); a != m_dimStyleArrowHandle.end())
                if (const auto b = m_blockRecords.find(a->second); b != m_blockRecords.end())
                    st.arrow = arrowFromBlock(b->second);
            if (const auto a = m_dimStyleArrow2Handle.find(key); a != m_dimStyleArrow2Handle.end())
                if (const auto b = m_blockRecords.find(a->second); b != m_blockRecords.end())
                    st.arrow2 = arrowFromBlock(b->second);
        }
    }
    std::shared_ptr<DimensionEntity> dimensionFrom(const Raw& r, const QString& entityName = QStringLiteral("DIMENSION"))
    {
        resolveDimStyles();
        using K = DimensionEntity::Kind;
        const int flags = r.integer(70);
        static const K kinds[] = {K::Linear, K::Aligned, K::Angular, K::Diameter, K::Radius, K::Angular3Point, K::Ordinate};
        const int type = flags & 0x0F;
        K kind = K::Linear;
        if (entityName == QLatin1String("ARC_DIMENSION"))
            kind = K::ArcLength;
        else if (entityName == QLatin1String("LARGE_RADIAL_DIMENSION"))
            kind = K::Jogged;
        else if (type > 6)
            return nullptr;
        else
            kind = kinds[type];
        auto d = std::make_shared<DimensionEntity>(kind);
        const QString styleName = decodeDxfText(r.str(3).trimmed());
        const DimStyle* base = nullptr;
        for (const DimStyle& s : m_dimStyles)
            if (s.name.compare(styleName, Qt::CaseInsensitive) == 0)
                base = &s;
        if (base)
            d->style = *base;
        else if (!styleName.isEmpty())
            d->style.name = styleName;
        applyDimVars(d->style, r.g, true);
        const TextStyle* ts = styleOf(d->style.textStyle);
        d->fontFamily = ts ? ts->font : QStringLiteral("Arial");
        QString text = decodeDxfText(r.str(1));
        if (text.startsWith(QLatin1String("\\A1;")))
            text = text.mid(4);
        d->text = text == QLatin1String("<>") ? QString() : text;
        if (r.has(53)) {
            d->hasTextAngle = true;
            d->textAngle = toRadians(r.num(53));
        }
        d->textPos = r.point(11);
        d->textMoved = (flags & 128) != 0;
        switch (d->kind) {
        case K::Linear:
            d->p1 = r.point(13);
            d->p2 = r.point(14);
            d->linePoint = r.point(10);
            d->rotation = normalizeAngle(toRadians(r.num(50)));
            break;
        case K::Aligned:
            d->p1 = r.point(13);
            d->p2 = r.point(14);
            d->linePoint = r.point(10);
            break;
        case K::Angular:
            d->p1 = r.point(13);
            d->p2 = r.point(14);
            d->p3 = r.point(15);
            d->p4 = r.point(10);
            d->linePoint = r.point(16);
            break;
        case K::Angular3Point:
            d->p1 = r.point(13);
            d->p2 = r.point(14);
            d->p3 = r.point(15);
            d->linePoint = r.point(10);
            break;
        case K::Diameter:
            d->p1 = midpoint(r.point(10), r.point(15));
            d->p2 = r.point(15);
            d->setTextCenter(r.point(11));
            break;
        case K::Radius:
            d->p1 = r.point(10);
            d->p2 = r.point(15);
            d->setTextCenter(r.point(11));
            break;
        case K::Ordinate:
            d->p1 = r.point(13);
            d->p2 = r.point(14);
            d->xOrdinate = (flags & 64) != 0;
            break;
        case K::ArcLength:
            // 13/14 = pontas do arco medido, 15 = centro, 10 = ponto do arco da cota.
            d->p1 = r.point(13);
            d->p2 = r.point(14);
            d->p3 = r.point(15);
            d->linePoint = r.point(10);
            break;
        case K::Jogged:
            // 10 = centro, 13 = centro deslocado, 14 = meio da quebra, 15 = ponto na curva.
            d->p1 = r.point(10);
            d->p3 = r.point(13);
            d->p4 = r.point(14);
            d->p2 = r.point(15);
            d->textPos = r.point(11);
            d->textMoved = true;
            break;
        }
        return d;
    }
    std::set<QString> m_building;
    std::map<QString, int> m_skipped;
};

// =====================================================================
// Gravação (DXF 2013 / AC1027; texto só ASCII, o resto em \U+)
// =====================================================================

QString num(double v)
{
    if (std::abs(v) < 1e-14)
        v = 0.0;
    return QString::number(v, 'g', 16);
}

struct PaperSpace
{
    LayoutDef def;
    QString record; // handle do BLOCK_RECORD
    QString layout; // handle do objeto LAYOUT
    QString block;  // *Paper_Space, *Paper_Space0...
};

class DxfWriter
{
public:
    explicit DxfWriter(const Document& doc, DxfVersion version = DxfVersion::R2018) : m_doc(doc), m_version(version) {}
    DxfVersion m_version;

    QByteArray run()
    {
        // Handles fixos (alguns são citados antes de serem escritos).
        m_hVportTable = h();
        m_hVport = h();
        m_hLtypeTable = h();
        m_hLayerTable = h();
        m_hStyleTable = h();
        m_hStyle = h();
        m_hViewTable = h();
        m_hUcsTable = h();
        m_hAppidTable = h();
        m_hAppid = h();
        m_hDimTable = h();
        m_hDim = h();
        m_hBrTable = h();
        m_hBrModel = h();
        m_hBrPaper = h();
        m_hRootDict = h();
        m_hGroupDict = h();
        m_hPlotDict = h();
        m_hPlaceholder = h();
        m_hLayoutDict = h();
        m_hLayoutModel = h();
        m_hLayoutPaper = h();
        // Layouts: o primeiro usa *Paper_Space; os outros, *Paper_Space0, 1...
        for (size_t i = 0; i < m_doc.layouts().size(); ++i) {
            PaperSpace ps;
            ps.def = m_doc.layouts()[i];
            if (i == 0) {
                ps.record = m_hBrPaper;
                ps.layout = m_hLayoutPaper;
                ps.block = QStringLiteral("*Paper_Space");
            } else {
                ps.record = h();
                ps.layout = h();
                ps.block = QStringLiteral("*Paper_Space%1").arg(i - 1);
            }
            m_papers.push_back(ps);
        }
        for (const auto& [key, def] : m_doc.blocks())
            m_hBlockRecord[key] = h();
        m_hAppidDyn = h();
        m_hAppidTransp = h();
        m_hLayerStates = h();
        m_hLayerFilters = h();
        m_hCoordSys = h();
        m_hConstraints = h();
        m_hSolids = h();
        m_hProject = h();
        // Sólidos do InfoModel: handle fixo do MESH para o XRECORD com a forma exata apontar para ele.
        for (const auto& [id, e] : m_doc.entities())
            if (e->type() == EntityType::Modeler && static_cast<const ModelerEntity&>(*e).isOwnSolid() && !m_fixedHandle.count(e.get())) {
                m_fixedHandle[e.get()] = h();
                m_ownSolids.push_back(static_cast<const ModelerEntity*>(e.get()));
            }
        // Objetos com restrições: handles fixos para o JSON apontar para eles.
        for (const gc::Constraint& c : m_doc.constraints())
            for (quint64 id : gc::entityIds(c))
                if (const EntityPtr e = m_doc.entity(id); e && !m_fixedHandle.count(e.get()))
                    m_fixedHandle[e.get()] = h();
        // Hachuras associativas: handles fixos da hachura e do contorno (que aponta de volta).
        for (const auto& [id, e] : m_doc.entities()) {
            if (e->type() != EntityType::Hatch)
                continue;
            const auto& x = static_cast<const HatchEntity&>(*e);
            if (!x.associative || x.boundaryIds.empty() || x.wipeout)
                continue;
            std::vector<const Entity*> bound;
            for (quint64 b : x.boundaryIds)
                if (const EntityPtr be = m_doc.entity(b); be && be->space == e->space)
                    bound.push_back(be.get());
            if (bound.size() != x.boundaryIds.size())
                continue;
            if (!m_fixedHandle.count(e.get()))
                m_fixedHandle[e.get()] = h();
            for (const Entity* be : bound) {
                if (!m_fixedHandle.count(be))
                    m_fixedHandle[be] = h();
                m_reactors[be].push_back(m_fixedHandle[e.get()]);
            }
            m_hatchSources[e.get()] = bound;
        }
        // Imagens: um IMAGEDEF por arquivo.
        auto noteImage = [&](const Entity& e) {
            if (e.type() == EntityType::Image) {
                const QString path = static_cast<const ImageEntity&>(e).path;
                if (!m_hImageDef.count(path))
                    m_hImageDef[path] = h();
            }
        };
        for (const auto& [id, e] : m_doc.entities())
            noteImage(*e);
        for (const auto& [key, def] : m_doc.blocks())
            if (!def->isXref())
                for (const EntityPtr& e : def->entities)
                    noteImage(*e);
        if (!m_hImageDef.empty())
            m_hImageDict = h();
        for (const TextStyle& st : m_doc.textStyles())
            if (st.name.compare(QLatin1String("Standard"), Qt::CaseInsensitive) != 0)
                m_hTextStyle[st.name.toUpper()] = h();
        // Blocos dinâmicos mudados: um bloco anônimo (*U) com a forma pronta,
        // para o AutoCAD (e outros programas) mostrarem certo.
        int anon = 1;
        for (const auto& [id, e] : m_doc.entities()) {
            if (e->type() != EntityType::BlockReference)
                continue;
            const auto& ref = static_cast<const BlockReference&>(*e);
            if (!ref.block || !ref.isCustomized())
                continue;
            auto def = std::make_shared<BlockDefinition>();
            do
                def->name = QStringLiteral("*U%1").arg(anon++);
            while (m_doc.block(def->name));
            def->base = ref.block->base;
            def->entities = ref.content();
            m_anon.push_back({def, h()});
            m_anonOf[e.get()] = m_anon.size() - 1;
        }

        // Cotas: um bloco anônimo (*D) com as linhas, setas e texto prontos, como o CAD faz.
        int dimAnon = 1;
        std::set<QString> arrows;
        auto noteDim = [&](const EntityPtr& e) {
            if (e->type() != EntityType::Dimension)
                return;
            const auto& dim = static_cast<const DimensionEntity&>(*e);
            auto def = std::make_shared<BlockDefinition>();
            do
                def->name = QStringLiteral("*D%1").arg(dimAnon++);
            while (m_doc.block(def->name));
            def->entities = *dim.parts();
            m_anon.push_back({def, h()});
            m_anonOf[e.get()] = m_anon.size() - 1;
            if (!dim.style.arrow.isEmpty())
                arrows.insert(dim.style.arrow.toUpper());
            if (dim.style.separateArrows && !dim.style.arrow2.isEmpty())
                arrows.insert(dim.style.arrow2.toUpper());
        };
        for (const auto& [id, e] : m_doc.entities())
            noteDim(e);
        for (const auto& [key, def] : m_doc.blocks())
            if (!def->isXref())
                for (const EntityPtr& e : def->entities)
                    noteDim(e);
        auto noteMl = [&](const EntityPtr& e) {
            if (e->type() == EntityType::MLeader)
                if (const QString a = static_cast<const MLeaderEntity&>(*e).style.arrow.toUpper(); !a.isEmpty())
                    arrows.insert(a);
        };
        for (const auto& [id, e] : m_doc.entities())
            noteMl(e);
        for (const auto& [key, def] : m_doc.blocks())
            if (!def->isXref())
                for (const EntityPtr& e : def->entities)
                    noteMl(e);
        // Tabelas: um bloco anônimo (*T) com as linhas e os textos prontos.
        int tableAnon = 1;
        auto noteTable = [&](const EntityPtr& e) {
            if (e->type() != EntityType::Table)
                return;
            const auto& tb = static_cast<const TableEntity&>(*e);
            auto def = std::make_shared<BlockDefinition>();
            do
                def->name = QStringLiteral("*T%1").arg(tableAnon++);
            while (m_doc.block(def->name));
            def->base = tb.position;
            def->entities = *tb.parts();
            m_anon.push_back({def, h()});
            m_anonOf[e.get()] = m_anon.size() - 1;
        };
        for (const auto& [id, e] : m_doc.entities())
            noteTable(e);
        for (const auto& [key, def] : m_doc.blocks())
            if (!def->isXref())
                for (const EntityPtr& e : def->entities)
                    noteTable(e);
        m_hTableStyleDict = h();
        m_hVarTableStyle = h();
        for (const TableStyle& st : m_doc.tableStyles())
            m_hTableStyle[st.name.toUpper()] = h();
        m_hMlStyleDict = h();
        m_hVarDict = h();
        m_hVarMlStyle = h();
        for (const MLeaderStyle& st : m_doc.mleaderStyles()) {
            m_hMlStyle[st.name.toUpper()] = h();
            if (!st.arrow.isEmpty())
                arrows.insert(st.arrow.toUpper());
        }
        for (const DimStyle& st : m_doc.dimStyles()) {
            m_hDimStyle[st.name.toUpper()] = h();
            if (!st.arrow.isEmpty())
                arrows.insert(st.arrow.toUpper());
            if (st.separateArrows && !st.arrow2.isEmpty())
                arrows.insert(st.arrow2.toUpper());
        }
        // Blocos das setas (_ARCHTICK, _OPEN...), tamanho 1, ponta na origem apontando para +X.
        for (const QString& name : arrows) {
            if (!DimStyle::arrowNames().contains(name) || m_doc.block(name))
                continue;
            auto def = std::make_shared<BlockDefinition>();
            def->name = name;
            auto ln = [&](WorldPoint a, WorldPoint b, int lw = kLineweightByBlock) {
                auto l = std::make_shared<LineEntity>(a, b);
                l->props.color = Color::byBlock();
                l->props.linetype = QStringLiteral("ByBlock");
                l->props.lineweight = lw;
                def->entities.push_back(l);
            };
            auto disk = [&](double r) {
                std::vector<WorldPoint> loop;
                for (int i = 0; i < 24; ++i)
                    loop.push_back({r * std::cos(2 * kPi * i / 24), r * std::sin(2 * kPi * i / 24)});
                auto hch = std::make_shared<HatchEntity>(std::vector<std::vector<WorldPoint>>{loop}, QStringLiteral("SOLID"), 1.0, 0.0);
                hch->props.color = Color::byBlock();
                def->entities.push_back(hch);
            };
            const double half = name == QLatin1String("_OPEN30") ? std::tan(kPi / 12) : 1.0 / 6.0;
            if (name == QLatin1String("_CLOSEDBLANK")) {
                ln({0, 0}, {-1, half});
                ln({-1, half}, {-1, -half});
                ln({-1, -half}, {0, 0});
            } else if (name == QLatin1String("_OPEN") || name == QLatin1String("_OPEN30")) {
                ln({0, 0}, {-1, half});
                ln({0, 0}, {-1, -half});
                ln({0, 0}, {-1, 0});
            } else if (name == QLatin1String("_OBLIQUE") || name == QLatin1String("_ARCHTICK")) {
                ln({-0.5, -0.5}, {0.5, 0.5}, name == QLatin1String("_ARCHTICK") ? 50 : kLineweightByBlock);
            } else if (name == QLatin1String("_DOT")) {
                disk(0.25);
            } else if (name == QLatin1String("_DOTSMALL")) {
                disk(1.0 / 16.0);
            }
            m_anon.push_back({def, h()});
            m_hArrowRecord[name] = m_anon.back().second;
        }

        // Tipos de linha usados que não estão na nossa lista: entram como contínuos.
        for (const LinetypeDef& lt : linetypes())
            m_linetypes.push_back(lt);
        auto noteLinetype = [&](const QString& name) {
            if (name.isEmpty() || name.compare(QLatin1String(kByLayer), Qt::CaseInsensitive) == 0
                || name.compare(QLatin1String(kByBlock), Qt::CaseInsensitive) == 0 || findLinetype(name))
                return;
            for (const LinetypeDef& lt : m_linetypes)
                if (lt.name.compare(name, Qt::CaseInsensitive) == 0)
                    return;
            m_linetypes.push_back({name, name, {}});
        };
        for (const Layer& l : m_doc.layers())
            noteLinetype(l.linetype);
        for (const auto& [id, e] : m_doc.entities())
            noteLinetype(e->props.linetype);
        for (const auto& [key, def] : m_doc.blocks())
            for (const EntityPtr& e : def->entities)
                noteLinetype(e->props.linetype);

        // Corpo primeiro (para saber o último handle), cabeçalho depois.
        QString body;
        m_out = &body;
        writeClasses();
        writeTables();
        writeBlocks();
        writeEntities();
        writeObjects();
        p(0, QStringLiteral("EOF"));

        QString header;
        m_out = &header;
        writeHeader();
        return (header + body).toLatin1();
    }

private:
    QString h() { return QString::number(m_next++, 16).toUpper(); }

    struct XclipOut
    {
        QString insert, dict, filterDict, filter;
        QString roundDict, roundRec;   // invertido: contorno original (como o AutoCAD)
        std::vector<WorldPoint> hole;
        std::vector<WorldPoint> points; // no sistema de quem contém a inserção
        Affine inverse;
        bool on = true;
    };
    std::vector<XclipOut> m_xclips;

    // Invertido: o polígono "buraco de fechadura" (vale mesmo com o recorte desligado).
    static std::vector<WorldPoint> keyholeFor(const BlockReference& ref)
    {
        BlockReference on = ref;
        on.clipOn = true;
        return on.clipPolygon();
    }

    void writeXclipObjects()
    {
        auto m = [&](const Affine& t) {
            for (double v : {t.a, t.c, 0.0, t.tx, t.b, t.d, 0.0, t.ty, 0.0, 0.0, 1.0, 0.0})
                p(40, v);
        };
        for (const XclipOut& x : m_xclips) {
            p(0, QStringLiteral("DICTIONARY"));
            p(5, x.dict);
            p(330, x.insert);
            p(100, QStringLiteral("AcDbDictionary"));
            pi(280, 1);
            pi(281, 1);
            p(3, QStringLiteral("ACAD_FILTER"));
            p(360, x.filterDict);
            p(0, QStringLiteral("DICTIONARY"));
            p(5, x.filterDict);
            p(102, QStringLiteral("{ACAD_REACTORS"));
            p(330, x.dict);
            p(102, QStringLiteral("}"));
            p(330, x.dict);
            p(100, QStringLiteral("AcDbDictionary"));
            pi(280, 1);
            pi(281, 1);
            p(3, QStringLiteral("SPATIAL"));
            p(360, x.filter);
            p(0, QStringLiteral("SPATIAL_FILTER"));
            p(5, x.filter);
            if (!x.roundDict.isEmpty()) {
                p(102, QStringLiteral("{ACAD_XDICTIONARY"));
                p(360, x.roundDict);
                p(102, QStringLiteral("}"));
            }
            p(102, QStringLiteral("{ACAD_REACTORS"));
            p(330, x.filterDict);
            p(102, QStringLiteral("}"));
            p(330, x.filterDict);
            p(100, QStringLiteral("AcDbFilter"));
            p(100, QStringLiteral("AcDbSpatialFilter"));
            pi(70, int(x.points.size()));
            for (const WorldPoint& q : x.points) {
                p(10, q.x);
                p(20, q.y);
            }
            p(210, 0.0);
            p(220, 0.0);
            p(230, 1.0);
            p(11, 0.0);
            p(21, 0.0);
            p(31, 0.0);
            pi(71, x.on ? 1 : 0);
            pi(72, 0);
            pi(73, 0);
            m(x.inverse);
            m(Affine());
            if (!x.roundDict.isEmpty()) {
                p(0, QStringLiteral("DICTIONARY"));
                p(5, x.roundDict);
                p(330, x.filter);
                p(100, QStringLiteral("AcDbDictionary"));
                pi(280, 1);
                pi(281, 1);
                p(3, QStringLiteral("ACAD_XREC_ROUNDTRIP"));
                p(360, x.roundRec);
                p(0, QStringLiteral("XRECORD"));
                p(5, x.roundRec);
                p(102, QStringLiteral("{ACAD_REACTORS"));
                p(330, x.roundDict);
                p(102, QStringLiteral("}"));
                p(330, x.roundDict);
                p(100, QStringLiteral("AcDbXrecord"));
                pi(280, 1);
                p(102, QStringLiteral("ACAD_INVERTEDCLIP_ROUNDTRIP"));
                for (const WorldPoint& q : x.hole) {
                    p(10, q.x);
                    p(20, q.y);
                    p(30, 0.0);
                }
                p(102, QStringLiteral("ACAD_INVERTEDCLIP_ROUNDTRIP_COMPARE"));
                for (const WorldPoint& q : x.points) {
                    p(10, q.x);
                    p(20, q.y);
                    p(30, 0.0);
                }
            }
        }
    }

    void p(int code, const QString& value)
    {
        *m_out += QString::number(code).rightJustified(3, QLatin1Char(' '));
        *m_out += QLatin1Char('\n');
        *m_out += value;
        *m_out += QLatin1Char('\n');
    }
    void p(int code, double value) { p(code, num(value)); }
    void pi(int code, int value) { p(code, QString::number(value)); }
    void pt(int code, const WorldPoint& w, double z = 0.0)
    {
        p(code, w.x);
        p(code + 10, w.y);
        p(code + 20, z);
    }

    void writeHeader()
    {
        Box ext = m_doc.bounds(1.0);
        if (!ext.valid())
            ext = Box::fromCorners({0, 0}, {100, 100});
        p(0, QStringLiteral("SECTION"));
        p(2, QStringLiteral("HEADER"));
        p(9, QStringLiteral("$ACADVER"));
        // Com sólidos 3D grava no máximo como 2010 (AC1024): o AutoCAD lê o SAT dentro do objeto só até essa versão.
        DxfVersion v = m_version;
        if (hasModeler() && (v == DxfVersion::R2018 || v == DxfVersion::R2013))
            v = DxfVersion::R2010;
        p(1, dxfVersionCode(v));
        p(9, QStringLiteral("$DWGCODEPAGE"));
        p(3, QStringLiteral("ANSI_1252"));
        p(9, QStringLiteral("$INSBASE"));
        pt(10, {0, 0});
        p(9, QStringLiteral("$EXTMIN"));
        pt(10, {ext.minX, ext.minY});
        p(9, QStringLiteral("$EXTMAX"));
        pt(10, {ext.maxX, ext.maxY});
        p(9, QStringLiteral("$LTSCALE"));
        p(40, m_doc.linetypeScale());
        p(9, QStringLiteral("$XCLIPFRAME"));
        pi(280, m_doc.xclipFrame());
        p(9, QStringLiteral("$CLAYER"));
        p(8, encodeDxfText(m_doc.currentLayer()));
        p(9, QStringLiteral("$CELTYPE"));
        p(6, QStringLiteral("ByLayer"));
        p(9, QStringLiteral("$CECOLOR"));
        pi(62, 256);
        p(9, QStringLiteral("$TEXTSTYLE"));
        p(7, encodeDxfText(m_doc.currentTextStyle()));
        if (m_doc.dimStyle(m_doc.currentDimStyle())) {
            p(9, QStringLiteral("$DIMSTYLE"));
            p(2, encodeDxfText(m_doc.currentDimStyle()));
        }
        const DrawingUnits& un = m_doc.units();
        p(9, QStringLiteral("$LUNITS"));
        pi(70, un.lunits);
        p(9, QStringLiteral("$LUPREC"));
        pi(70, un.luprec);
        p(9, QStringLiteral("$AUNITS"));
        pi(70, un.aunits);
        p(9, QStringLiteral("$AUPREC"));
        pi(70, un.auprec);
        p(9, QStringLiteral("$ANGBASE"));
        p(50, un.angbase);
        p(9, QStringLiteral("$ANGDIR"));
        pi(70, un.clockwise ? 1 : 0);
        p(9, QStringLiteral("$INSUNITS"));
        pi(70, un.insunits);
        p(9, QStringLiteral("$MEASUREMENT"));
        pi(70, 1);
        p(9, QStringLiteral("$HANDSEED"));
        p(5, QString::number(m_next + 16, 16).toUpper());
        p(0, QStringLiteral("ENDSEC"));
    }

    void writeClasses()
    {
        p(0, QStringLiteral("SECTION"));
        p(2, QStringLiteral("CLASSES"));
        // WIPEOUT precisa da classe declarada (como o CAD grava).
        p(0, QStringLiteral("CLASS"));
        p(1, QStringLiteral("WIPEOUT"));
        p(2, QStringLiteral("AcDbWipeout"));
        p(3, QStringLiteral("WipeOut|Product Desc: Object Enabler for WipeOut entity | Company: Autodesk, Inc. | WEB Address: www.autodesk.com"));
        pi(90, 2175);
        if (m_version != DxfVersion::R2000)
            pi(91, 0); // contagem: só a partir do 2004
        pi(280, 0);
        pi(281, 1);
        // Recorte de blocos e referências (XCLIP).
        p(0, QStringLiteral("CLASS"));
        p(1, QStringLiteral("SPATIAL_FILTER"));
        p(2, QStringLiteral("AcDbSpatialFilter"));
        p(3, QStringLiteral("ObjectDBX Classes"));
        pi(90, 0);
        if (m_version != DxfVersion::R2000)
            pi(91, 0); // contagem: só a partir do 2004
        pi(280, 0);
        pi(281, 0);
        // Imagens (IMAGE / IMAGEDEF).
        p(0, QStringLiteral("CLASS"));
        p(1, QStringLiteral("IMAGEDEF"));
        p(2, QStringLiteral("AcDbRasterImageDef"));
        p(3, QStringLiteral("ISM"));
        pi(90, 0);
        if (m_version != DxfVersion::R2000)
            pi(91, 0); // contagem: só a partir do 2004
        pi(280, 0);
        pi(281, 0);
        p(0, QStringLiteral("CLASS"));
        p(1, QStringLiteral("IMAGE"));
        p(2, QStringLiteral("AcDbRasterImage"));
        p(3, QStringLiteral("ISM"));
        pi(90, 127);
        if (m_version != DxfVersion::R2000)
            pi(91, 0); // contagem: só a partir do 2004
        pi(280, 0);
        pi(281, 1);
        // Multileader e o estilo dele.
        p(0, QStringLiteral("CLASS"));
        p(1, QStringLiteral("MLEADERSTYLE"));
        p(2, QStringLiteral("AcDbMLeaderStyle"));
        p(3, QStringLiteral("ACDB_MLEADERSTYLE_CLASS"));
        pi(90, 4095);
        if (m_version != DxfVersion::R2000)
            pi(91, int(m_doc.mleaderStyles().size())); // contagem: só a partir do 2004
        pi(280, 0);
        pi(281, 0);
        p(0, QStringLiteral("CLASS"));
        p(1, QStringLiteral("MULTILEADER"));
        p(2, QStringLiteral("AcDbMLeader"));
        p(3, QStringLiteral("ACDB_MLEADER_CLASS"));
        pi(90, 1025);
        if (m_version != DxfVersion::R2000)
            pi(91, 0); // contagem: só a partir do 2004
        pi(280, 0);
        pi(281, 1);
        // Tabela e o estilo dela.
        p(0, QStringLiteral("CLASS"));
        p(1, QStringLiteral("TABLESTYLE"));
        p(2, QStringLiteral("AcDbTableStyle"));
        p(3, QStringLiteral("ObjectDBX Classes"));
        pi(90, 4095);
        if (m_version != DxfVersion::R2000)
            pi(91, int(m_doc.tableStyles().size())); // contagem: só a partir do 2004
        pi(280, 0);
        pi(281, 0);
        p(0, QStringLiteral("CLASS"));
        p(1, QStringLiteral("ACAD_TABLE"));
        p(2, QStringLiteral("AcDbTable"));
        p(3, QStringLiteral("ObjectDBX Classes"));
        pi(90, 1025);
        if (m_version != DxfVersion::R2000)
            pi(91, 0); // contagem: só a partir do 2004
        pi(280, 0);
        pi(281, 1);
        p(0, QStringLiteral("CLASS"));
        p(1, QStringLiteral("DICTIONARYVAR"));
        p(2, QStringLiteral("AcDbDictionaryVar"));
        p(3, QStringLiteral("ObjectDBX Classes"));
        pi(90, 0);
        if (m_version != DxfVersion::R2000)
            pi(91, 0); // contagem: só a partir do 2004
        pi(280, 0);
        pi(281, 0);
        p(0, QStringLiteral("ENDSEC"));
    }

    void tableStart(const QString& name, const QString& handle, int count)
    {
        p(0, QStringLiteral("TABLE"));
        p(2, name);
        p(5, handle);
        p(330, QStringLiteral("0"));
        p(100, QStringLiteral("AcDbSymbolTable"));
        pi(70, count);
    }
    void record(const QString& type, const QString& handle, const QString& owner, const QString& subclass)
    {
        p(0, type);
        p(5, handle);
        p(330, owner);
        p(100, QStringLiteral("AcDbSymbolTableRecord"));
        p(100, subclass);
    }

    void writeTables()
    {
        p(0, QStringLiteral("SECTION"));
        p(2, QStringLiteral("TABLES"));

        // VPORT: a vista inicial já mostra o desenho inteiro.
        Box ext = m_doc.bounds(1.0);
        if (!ext.valid())
            ext = Box::fromCorners({0, 0}, {100, 100});
        tableStart(QStringLiteral("VPORT"), m_hVportTable, 1);
        record(QStringLiteral("VPORT"), m_hVport, m_hVportTable, QStringLiteral("AcDbViewportTableRecord"));
        p(2, QStringLiteral("*Active"));
        pi(70, 0);
        p(10, 0.0);
        p(20, 0.0);
        p(11, 1.0);
        p(21, 1.0);
        p(12, (ext.minX + ext.maxX) / 2.0);
        p(22, (ext.minY + ext.maxY) / 2.0);
        p(13, 0.0);
        p(23, 0.0);
        p(14, 1.0);
        p(24, 1.0);
        p(15, 10.0);
        p(25, 10.0);
        p(16, 0.0);
        p(26, 0.0);
        p(36, 1.0);
        p(17, 0.0);
        p(27, 0.0);
        p(37, 0.0);
        const double aspect = 1.8;
        p(40, std::max(ext.maxY - ext.minY, (ext.maxX - ext.minX) / aspect) * 1.1 + 1e-6);
        p(41, aspect);
        p(42, 50.0);
        p(43, 0.0);
        p(44, 0.0);
        p(50, 0.0);
        p(51, 0.0);
        pi(71, 0);
        pi(72, 1000);
        pi(73, 1);
        pi(74, 3);
        pi(75, 0);
        pi(76, 0);
        pi(77, 0);
        pi(78, 0);
        p(0, QStringLiteral("ENDTAB"));

        // LTYPE
        tableStart(QStringLiteral("LTYPE"), m_hLtypeTable, int(m_linetypes.size()) + 2);
        auto ltype = [&](const QString& name, const QString& desc, const std::vector<double>& pattern) {
            record(QStringLiteral("LTYPE"), h(), m_hLtypeTable, QStringLiteral("AcDbLinetypeTableRecord"));
            p(2, name);
            pi(70, 0);
            p(3, encodeDxfText(desc));
            pi(72, 65);
            pi(73, int(pattern.size()));
            double total = 0.0;
            for (double d : pattern)
                total += std::abs(d);
            p(40, total);
            for (double d : pattern) {
                p(49, d);
                pi(74, 0);
            }
        };
        m_hLtByBlock = QString::number(m_next, 16).toUpper();
        ltype(QStringLiteral("ByBlock"), QString(), {});
        ltype(QStringLiteral("ByLayer"), QString(), {});
        for (const LinetypeDef& lt : m_linetypes)
            ltype(lt.name, lt.description, lt.pattern);
        p(0, QStringLiteral("ENDTAB"));

        // LAYER
        tableStart(QStringLiteral("LAYER"), m_hLayerTable, int(m_doc.layers().size()));
        for (const Layer& l : m_doc.layers()) {
            record(QStringLiteral("LAYER"), h(), m_hLayerTable, QStringLiteral("AcDbLayerTableRecord"));
            p(2, encodeDxfText(l.name));
            pi(70, (l.frozen ? 1 : 0) | (l.locked ? 4 : 0) | (l.name.contains(QLatin1Char('|')) ? 48 : 0));
            int aci = l.color.kind == Color::Kind::Index ? l.color.index : 7;
            pi(62, l.on ? aci : -aci);
            if (l.color.kind == Color::Kind::True)
                pi(420, int(l.color.rgb & 0xffffff));
            p(6, l.linetype.isEmpty() ? QStringLiteral("Continuous") : l.linetype);
            pi(290, l.plot ? 1 : 0);
            pi(370, l.lineweight);
            p(390, m_hPlaceholder);
            if (l.transparency > 0) {
                p(1001, QStringLiteral("AcCmTransparency"));
                pi(1071, transparencyToDxf(l.transparency));
            }
        }
        p(0, QStringLiteral("ENDTAB"));

        // STYLE
        tableStart(QStringLiteral("STYLE"), m_hStyleTable, int(m_doc.textStyles().size()));
        for (const TextStyle& st : m_doc.textStyles()) {
            const bool standard = st.name.compare(QLatin1String("Standard"), Qt::CaseInsensitive) == 0;
            record(QStringLiteral("STYLE"), standard ? m_hStyle : m_hTextStyle[st.name.toUpper()], m_hStyleTable, QStringLiteral("AcDbTextStyleTableRecord"));
            p(2, encodeDxfText(st.name));
            pi(70, 0);
            p(40, st.height);
            p(41, st.widthFactor);
            p(50, toDegrees(st.oblique));
            pi(71, 0);
            p(42, st.height > 0.0 ? st.height : 2.5);
            static const std::map<QString, QString> files = {
                {QStringLiteral("Arial"), QStringLiteral("arial.ttf")}, {QStringLiteral("Times New Roman"), QStringLiteral("times.ttf")},
                {QStringLiteral("Calibri"), QStringLiteral("calibri.ttf")}, {QStringLiteral("Verdana"), QStringLiteral("verdana.ttf")},
                {QStringLiteral("Tahoma"), QStringLiteral("tahoma.ttf")}, {QStringLiteral("Courier New"), QStringLiteral("cour.ttf")},
                {QStringLiteral("Consolas"), QStringLiteral("consola.ttf")}, {QStringLiteral("Segoe UI"), QStringLiteral("segoeui.ttf")}};
            const auto file = files.find(st.font);
            p(3, file != files.end() ? file->second : st.font + QStringLiteral(".ttf"));
            p(4, QString());
            // Família e negrito/itálico, como o AutoCAD grava.
            p(1001, QStringLiteral("ACAD"));
            p(1000, encodeDxfText(st.font));
            pi(1071, (st.italic ? 0x1000000 : 0) | (st.bold ? 0x2000000 : 0) | 34);
        }
        p(0, QStringLiteral("ENDTAB"));

        tableStart(QStringLiteral("VIEW"), m_hViewTable, 0);
        p(0, QStringLiteral("ENDTAB"));
        tableStart(QStringLiteral("UCS"), m_hUcsTable, 0);
        p(0, QStringLiteral("ENDTAB"));

        tableStart(QStringLiteral("APPID"), m_hAppidTable, 3);
        record(QStringLiteral("APPID"), m_hAppid, m_hAppidTable, QStringLiteral("AcDbRegAppTableRecord"));
        p(2, QStringLiteral("ACAD"));
        pi(70, 0);
        record(QStringLiteral("APPID"), m_hAppidDyn, m_hAppidTable, QStringLiteral("AcDbRegAppTableRecord"));
        p(2, kDynApp);
        pi(70, 0);
        record(QStringLiteral("APPID"), m_hAppidTransp, m_hAppidTable, QStringLiteral("AcDbRegAppTableRecord"));
        p(2, QStringLiteral("AcCmTransparency"));
        pi(70, 0);
        p(0, QStringLiteral("ENDTAB"));

        tableStart(QStringLiteral("DIMSTYLE"), m_hDimTable, int(m_doc.dimStyles().size()));
        p(100, QStringLiteral("AcDbDimStyleTable"));
        pi(71, 0);
        for (const DimStyle& st : m_doc.dimStyles()) {
            p(0, QStringLiteral("DIMSTYLE"));
            p(105, m_hDimStyle[st.name.toUpper()]);
            p(330, m_hDimTable);
            p(100, QStringLiteral("AcDbSymbolTableRecord"));
            p(100, QStringLiteral("AcDbDimStyleTableRecord"));
            p(2, encodeDxfText(st.name));
            pi(70, 0);
            for (const DimVar& v : dimVars(st)) {
                if (v.code == 3 || v.code == 4)
                    p(v.code, encodeDxfText(v.text));
                else if (v.isInt)
                    pi(v.code, int(v.value));
                else
                    p(v.code, v.value);
            }
            p(340, textStyleHandle(st.textStyle));
            if (const QString arrow = arrowHandle(st.arrow); !arrow.isEmpty())
                p(342, arrow);
            if (st.separateArrows) {
                if (const QString a1 = arrowHandle(st.arrow); !a1.isEmpty())
                    p(343, a1);
                if (const QString a2 = arrowHandle(st.arrow2); !a2.isEmpty())
                    p(344, a2);
            }
        }
        p(0, QStringLiteral("ENDTAB"));

        tableStart(QStringLiteral("BLOCK_RECORD"), m_hBrTable, int(m_doc.blocks().size() + m_papers.size() + m_anon.size()) + 1);
        record(QStringLiteral("BLOCK_RECORD"), m_hBrModel, m_hBrTable, QStringLiteral("AcDbBlockTableRecord"));
        p(2, QStringLiteral("*Model_Space"));
        p(340, m_hLayoutModel);
        for (const PaperSpace& ps : m_papers) {
            record(QStringLiteral("BLOCK_RECORD"), ps.record, m_hBrTable, QStringLiteral("AcDbBlockTableRecord"));
            p(2, ps.block);
            p(340, ps.layout);
        }
        for (const auto& [key, def] : m_doc.blocks()) {
            record(QStringLiteral("BLOCK_RECORD"), m_hBlockRecord[key], m_hBrTable, QStringLiteral("AcDbBlockTableRecord"));
            p(2, encodeDxfText(def->name));
            p(340, QStringLiteral("0"));
            pi(70, def->units);
            pi(280, def->allowExploding ? 1 : 0);
            pi(281, def->scaleUniformly ? 1 : 0);
            if (def->isDynamic())
                xdata(dynamicBlockToJson(*def));
        }
        for (const auto& [def, handle] : m_anon) {
            record(QStringLiteral("BLOCK_RECORD"), handle, m_hBrTable, QStringLiteral("AcDbBlockTableRecord"));
            p(2, def->name);
            p(340, QStringLiteral("0"));
        }
        p(0, QStringLiteral("ENDTAB"));

        p(0, QStringLiteral("ENDSEC"));
    }

    void blockStart(const QString& name, const QString& owner, const WorldPoint& base, bool paper,
                    const BlockDefinition* xrefDef = nullptr)
    {
        p(0, QStringLiteral("BLOCK"));
        p(5, h());
        p(330, owner);
        p(100, QStringLiteral("AcDbEntity"));
        if (paper)
            pi(67, 1);
        p(8, QStringLiteral("0"));
        p(100, QStringLiteral("AcDbBlockBegin"));
        p(2, name);
        if (xrefDef)
            pi(70, 4 | (xrefDef->xrefOverlay ? 8 : 0));
        else
            pi(70, name.startsWith(QLatin1Char('*')) && !name.startsWith(QLatin1String("*Model")) && !name.startsWith(QLatin1String("*Paper")) ? 1 : 0);
        pt(10, base);
        p(3, name);
        p(1, xrefDef ? encodeDxfText(xrefDef->xrefPath) : QString());
    }
    void blockEnd(const QString& owner, bool paper)
    {
        p(0, QStringLiteral("ENDBLK"));
        p(5, h());
        p(330, owner);
        p(100, QStringLiteral("AcDbEntity"));
        if (paper)
            pi(67, 1);
        p(8, QStringLiteral("0"));
        p(100, QStringLiteral("AcDbBlockEnd"));
    }

    void writeBlocks()
    {
        p(0, QStringLiteral("SECTION"));
        p(2, QStringLiteral("BLOCKS"));
        blockStart(QStringLiteral("*Model_Space"), m_hBrModel, {0, 0}, false);
        blockEnd(m_hBrModel, false);
        for (size_t i = 0; i < m_papers.size(); ++i) {
            const PaperSpace& ps = m_papers[i];
            blockStart(ps.block, ps.record, {0, 0}, true);
            if (i > 0)
                writeSpace(ps);
            blockEnd(ps.record, true);
        }
        for (const auto& [key, def] : m_doc.blocks()) {
            const QString owner = m_hBlockRecord[key];
            blockStart(encodeDxfText(def->name), owner, def->base, false, def->isXref() ? def.get() : nullptr);
            if (!def->isXref()) // a referência externa é gravada vazia: o conteúdo fica no arquivo dela
                for (const EntityPtr& e : def->entities)
                    writeEntity(*e, owner);
            blockEnd(owner, false);
        }
        for (const auto& [def, handle] : m_anon) {
            blockStart(def->name, handle, def->base, false);
            for (const EntityPtr& e : def->entities)
                writeEntity(*e, handle);
            blockEnd(handle, false);
        }
        p(0, QStringLiteral("ENDSEC"));
    }

    void writeEntities()
    {
        p(0, QStringLiteral("SECTION"));
        p(2, QStringLiteral("ENTITIES"));
        for (const auto& [id, e] : m_doc.inDrawOrder())
            if (e->space == 0)
                writeEntity(*e, m_hBrModel);
        if (!m_papers.empty())
            writeSpace(m_papers.front());
        p(0, QStringLiteral("ENDSEC"));
    }

    // Objetos de uma folha: a viewport geral (id 1, exigida pelo AutoCAD) e depois os desenhos.
    void writeSpace(const PaperSpace& ps)
    {
        m_paper = true;
        const LayoutDef& d = ps.def;
        ViewportEntity overall({d.paperWidth / 2.0, d.paperHeight / 2.0}, d.paperWidth * 1.1, d.paperHeight * 1.1,
                               {d.paperWidth / 2.0, d.paperHeight / 2.0}, 1.0);
        overall.props.layer = QStringLiteral("0");
        writeViewport(overall, ps.record, 1);
        int vpId = 2;
        for (const auto& [id, e] : m_doc.inDrawOrder()) {
            if (e->space != d.id)
                continue;
            if (e->type() == EntityType::Viewport)
                writeViewport(static_cast<const ViewportEntity&>(*e), ps.record, vpId++);
            else
                writeEntity(*e, ps.record);
        }
        m_paper = false;
    }

    void writeViewport(const ViewportEntity& v, const QString& owner, int id)
    {
        common(QStringLiteral("VIEWPORT"), v, owner);
        p(100, QStringLiteral("AcDbViewport"));
        pt(10, v.center);
        p(40, v.width);
        p(41, v.height);
        pi(68, id);
        pi(69, id);
        // Vista 3D: o alvo é o centro e a direção da vista diz o giro e a inclinação.
        const bool view3D = v.is3D();
        p(12, view3D ? 0.0 : v.viewCenter.x);
        p(22, view3D ? 0.0 : v.viewCenter.y);
        p(13, 0.0);
        p(23, 0.0);
        p(14, 10.0);
        p(24, 10.0);
        p(15, 10.0);
        p(25, 10.0);
        const double ts = std::sin(v.viewTilt), tc = std::cos(v.viewTilt);
        const bool tilted = v.viewTilt != 0.0;
        p(16, tilted ? std::sin(v.viewAngle) * ts : 0.0);
        p(26, tilted ? -std::cos(v.viewAngle) * ts : 0.0);
        p(36, tilted ? tc : 1.0);
        pt(17, view3D ? v.viewCenter : WorldPoint{0, 0});
        p(42, 50.0);
        p(43, 0.0);
        p(44, 0.0);
        p(45, v.viewScale > 0.0 ? v.height / v.viewScale : v.height); // altura da vista no Model
        p(50, 0.0);
        p(51, view3D && !tilted ? -v.viewAngle * 180.0 / 3.14159265358979323846 : 0.0);
        pi(72, 1000);
        pi(90, 32864 | (v.locked ? 16384 : 0));
        p(1, QString());
        pi(281, 0);
        pi(71, 1);
        pi(74, 0);
        pt(110, {0, 0});
        pt(111, {1, 0});
        pt(112, {0, 1});
        pi(79, 0);
        p(146, 0.0);
        if (v.clip.size() >= 3) { // viewport poligonal (o AutoCAD mostra o retângulo em volta)
            QStringList pts;
            for (const WorldPoint& q : v.clip)
                pts << num(q.x) + QLatin1Char(',') + num(q.y);
            xdata(QStringLiteral("CLIP;") + pts.join(QLatin1Char(';')));
        }
    }

    struct DimVar
    {
        int code;
        double value;
        bool isInt;
        QString text;
    };
    static int aciOf(const Color& c)
    {
        return c.isByBlock() ? 0 : c.isByLayer() ? 256 : c.kind == Color::Kind::Index ? c.index : 256;
    }
    // Variáveis de cota do estilo, com o código do DXF.
    static std::vector<DimVar> dimVars(const DimStyle& s)
    {
        std::vector<DimVar> v = {
            {40, s.overallScale, false, {}}, {41, s.arrowSize, false, {}}, {42, s.extOffset, false, {}},
            {43, s.baselineSpacing, false, {}}, {44, s.extBeyond, false, {}}, {45, s.roundOff, false, {}},
            {140, s.textHeight, false, {}}, {141, s.centerMark, false, {}}, {144, s.linearFactor, false, {}},
            {147, s.textGap, false, {}}, {73, s.textHorizontal ? 1.0 : 0.0, true, {}}, {74, s.textHorizontal ? 1.0 : 0.0, true, {}},
            {75, s.suppressExt1 ? 1.0 : 0.0, true, {}}, {76, s.suppressExt2 ? 1.0 : 0.0, true, {}},
            {77, double(s.textVertical), true, {}},
            {176, double(aciOf(s.dimLineColor)), true, {}}, {177, double(aciOf(s.extLineColor)), true, {}},
            {178, double(aciOf(s.textColor)), true, {}}, {179, double(s.angularDecimals), true, {}},
            {271, double(s.decimals), true, {}}, {275, double(s.angularFormat), true, {}},
            {278, double(s.decimalSeparator.unicode()), true, {}},
            {78, double((s.suppressLeadingZeros ? 4 : 0) | (s.suppressTrailingZeros ? 8 : 0) | (s.zeroFeetInches & 3)), true, {}},
            {79, double((s.angSuppressLeading ? 1 : 0) | (s.angSuppressTrailing ? 2 : 0)), true, {}},
            {46, s.dimLineExt, false, {}}, {47, s.tolUpper, false, {}}, {48, s.tolLower, false, {}},
            {49, s.extFixedLength, false, {}}, {69, double(s.fillMode), true, {}}, {70, double(aciOf(s.fillColor)), true, {}},
            {71, (s.tolDisplay == 1 || s.tolDisplay == 2) ? 1.0 : 0.0, true, {}}, {72, s.tolDisplay == 3 ? 1.0 : 0.0, true, {}},
            {143, s.altScale, false, {}}, {146, s.tolScale, false, {}}, {148, s.altRound, false, {}},
            {170, s.altEnabled ? 1.0 : 0.0, true, {}}, {171, double(s.altDecimals), true, {}},
            {172, s.dimLineForced ? 1.0 : 0.0, true, {}}, {173, s.separateArrows ? 1.0 : 0.0, true, {}},
            {174, s.textInside ? 1.0 : 0.0, true, {}}, {175, s.dimLineInside ? 1.0 : 0.0, true, {}},
            {272, double(s.tolDecimals), true, {}}, {273, double(s.altFormat), true, {}}, {274, double(s.altTolDecimals), true, {}},
            {276, double(s.fractionFormat), true, {}}, {277, double(s.unitFormat), true, {}}, {279, double(s.textMovement), true, {}},
            {280, double(s.textJust), true, {}}, {281, s.suppressDim1 ? 1.0 : 0.0, true, {}}, {282, s.suppressDim2 ? 1.0 : 0.0, true, {}},
            {283, double(s.tolVertical), true, {}},
            {284, double((s.tolSuppressLeading ? 4 : 0) | (s.tolSuppressTrailing ? 8 : 0)), true, {}},
            {285, double((s.altSuppressLeading ? 4 : 0) | (s.altSuppressTrailing ? 8 : 0)), true, {}},
            {286, double((s.altTolSuppressLeading ? 4 : 0) | (s.altTolSuppressTrailing ? 8 : 0)), true, {}},
            {289, double(s.fit), true, {}}, {290, s.extFixed ? 1.0 : 0.0, true, {}}, {294, double(s.textDirection), true, {}}, {90, double(s.arcSymbol), true, {}},
            {371, double(s.dimLineWeight), true, {}}, {372, double(s.extLineWeight), true, {}}};
        if (s.tolDisplay == 4)
            for (DimVar& d : v)
                if (d.code == 147)
                    d.value = -std::abs(d.value);
        if (!s.altPrefix.isEmpty() || !s.altSuffix.isEmpty())
            v.insert(v.begin(), {4, 0.0, false, s.altPrefix + QStringLiteral("[]") + s.altSuffix});
        if (!s.prefix.isEmpty() || !s.suffix.isEmpty())
            v.insert(v.begin(), {3, 0.0, false, s.prefix + QStringLiteral("<>") + s.suffix});
        return v;
    }
    QString textStyleHandle(const QString& name)
    {
        const TextStyle* st = m_doc.textStyle(name);
        if (!st || st->name.compare(QLatin1String("Standard"), Qt::CaseInsensitive) == 0)
            return m_hStyle;
        return m_hTextStyle[st->name.toUpper()];
    }
    QString arrowHandle(const QString& arrow) const
    {
        const auto it = m_hArrowRecord.find(arrow.toUpper());
        return it != m_hArrowRecord.end() ? it->second : QString();
    }

    // Cor "crua" do CAD (multileader): 0xC0 = PorLayer, 0xC1 = PorBloco, 0xC3 = índice, 0xC2 = RGB.
    static int rawColor(const Color& c)
    {
        quint32 v = 0xC0000000u;
        if (c.isByBlock())
            v = 0xC1000000u;
        else if (c.kind == Color::Kind::Index)
            v = 0xC3000000u | quint32(c.index & 0xff);
        else if (c.kind == Color::Kind::True)
            v = 0xC2000000u | (c.rgb & 0xffffffu);
        return int(v);
    }

    static int dxfColorIndex(const Color& c)
    {
        return c.isByBlock() ? 0 : c.isByLayer() ? 256 : c.kind == Color::Kind::Index ? c.index : 7;
    }

    void writeTableStyle(const TableStyle& st)
    {
        p(0, QStringLiteral("TABLESTYLE"));
        p(5, m_hTableStyle[st.name.toUpper()]);
        p(102, QStringLiteral("{ACAD_REACTORS"));
        p(330, m_hTableStyleDict);
        p(102, QStringLiteral("}"));
        p(330, m_hTableStyleDict);
        p(100, QStringLiteral("AcDbTableStyle"));
        pi(280, 0);
        p(3, encodeDxfText(st.name));
        pi(70, st.flowUp ? 1 : 0);
        pi(71, 0);
        p(40, st.hMargin);
        p(41, st.vMargin);
        pi(280, st.suppressTitle ? 1 : 0);
        pi(281, st.suppressHeader ? 1 : 0);
        // Estilos de célula na ordem do CAD: dados, título, cabeçalho.
        for (const TableCellStyle* c : {&st.data, &st.title, &st.header}) {
            p(7, encodeDxfText(c->textStyle));
            p(140, c->textHeight);
            pi(170, std::clamp(c->alignment, 1, 9));
            pi(62, dxfColorIndex(c->textColor));
            pi(63, c->fill ? std::max(1, dxfColorIndex(c->fillColor)) : 7);
            pi(283, c->fill ? 1 : 0);
            pi(90, 512);
            pi(91, 0);
            p(1, QString());
            for (int k = 0; k < 6; ++k) {
                pi(274 + k, c->borderLineweight);
                pi(284 + k, c->borders ? 1 : 0);
                pi(64 + k, dxfColorIndex(c->borderColor));
            }
        }
    }

    void writeMLeaderStyle(const MLeaderStyle& st)
    {
        p(0, QStringLiteral("MLEADERSTYLE"));
        p(5, m_hMlStyle[st.name.toUpper()]);
        p(102, QStringLiteral("{ACAD_REACTORS"));
        p(330, m_hMlStyleDict);
        p(102, QStringLiteral("}"));
        p(330, m_hMlStyleDict);
        p(100, QStringLiteral("AcDbMLeaderStyle"));
        pi(179, 2);
        pi(170, st.contentType);
        pi(171, 1);
        pi(172, 0);
        pi(90, st.maxPoints == 0 ? 0 : st.maxPoints);
        p(40, st.firstAngle);
        p(41, st.secondAngle);
        pi(173, st.leaderType);
        pi(91, rawColor(st.leaderColor));
        p(340, m_hLtByBlock);
        pi(92, -2);
        pi(290, 1);
        p(42, st.landingGap);
        pi(291, st.landing ? 1 : 0);
        p(43, st.doglegLength);
        p(3, encodeDxfText(st.name));
        if (const QString a = arrowHandle(st.arrow); !a.isEmpty())
            p(341, a);
        p(44, st.arrowSize);
        p(300, QString());
        p(342, textStyleHandle(st.textStyle));
        pi(174, st.attachLeft);
        pi(178, st.attachRight);
        pi(175, 1);
        pi(176, 0);
        pi(93, rawColor(st.textColor));
        p(45, st.textHeight);
        pi(292, st.textFrame ? 1 : 0);
        pi(297, st.alwaysLeftJustify ? 1 : 0);
        p(46, 4.0);
        if (st.contentType == 1 && !st.blockName.isEmpty())
            if (const auto b = m_hBlockRecord.find(st.blockName.toUpper()); b != m_hBlockRecord.end())
                p(343, b->second);
        pi(94, rawColor(st.blockColor));
        p(47, st.blockScale);
        p(49, st.blockScale);
        p(140, st.blockScale);
        pi(293, 1);
        p(141, 0.0);
        pi(294, 1);
        pi(177, 1);
        p(142, st.scale);
        pi(295, 0);
        pi(296, 0);
        p(143, 3.75);
        pi(271, 0);
        pi(272, 9);
        pi(273, 9);
        pi(298, 0);
    }

    bool hasModeler() const
    {
        // Só sólidos com SAT (do AutoCAD) obrigam o DXF 2010; os do InfoModel vão como MESH.
        auto sat = [](const Entity& e) { return e.type() == EntityType::Modeler && !static_cast<const ModelerEntity&>(e).sat.empty(); };
        for (const auto& [id, e] : m_doc.entities())
            if (sat(*e))
                return true;
        for (const auto& [name, def] : m_doc.blocks())
            if (def)
                for (const EntityPtr& e : def->entities)
                    if (sat(*e))
                        return true;
        return false;
    }

    QString common(const QString& type, const Entity& e, const QString& owner, const QString& layer = QString())
    {
        const auto fixed = m_fixedHandle.find(&e);
        const QString handle = fixed != m_fixedHandle.end() ? fixed->second : h();
        p(0, type);
        p(5, handle);
        if (e.type() == EntityType::BlockReference)
            if (const auto& ref = static_cast<const BlockReference&>(e); ref.clip.size() >= 3 && ref.block) {
                // XCLIP: dicionário de extensão com ACAD_FILTER / SPATIAL (como o AutoCAD grava).
                XclipOut x;
                x.insert = handle;
                x.dict = h();
                x.filterDict = h();
                x.filter = h();
                const Affine t = ref.transform();
                for (const WorldPoint& q : ref.clipInvert ? keyholeFor(ref) : ref.clip)
                    x.points.push_back(t.apply(q));
                if (ref.clipInvert) {
                    for (const WorldPoint& q : ref.clip)
                        x.hole.push_back(t.apply(q));
                    x.roundDict = h();
                    x.roundRec = h();
                }
                x.inverse = t.inverted();
                x.on = ref.clipOn;
                p(102, QStringLiteral("{ACAD_XDICTIONARY"));
                p(360, x.dict);
                p(102, QStringLiteral("}"));
                m_xclips.push_back(std::move(x));
            }
        if (const auto r = m_reactors.find(&e); r != m_reactors.end()) {
            p(102, QStringLiteral("{ACAD_REACTORS"));
            for (const QString& hatch : r->second)
                p(330, hatch);
            p(102, QStringLiteral("}"));
        }
        p(330, owner);
        p(100, QStringLiteral("AcDbEntity"));
        if (m_paper)
            pi(67, 1);
        p(8, encodeDxfText(layer.isEmpty() ? e.props.layer : layer));
        const QString& lt = e.props.linetype;
        if (!lt.isEmpty() && lt.compare(QLatin1String(kByLayer), Qt::CaseInsensitive) != 0)
            p(6, lt.compare(QLatin1String(kByBlock), Qt::CaseInsensitive) == 0 ? QStringLiteral("ByBlock") : lt);
        switch (e.props.color.kind) {
        case Color::Kind::ByLayer: break;
        case Color::Kind::ByBlock: pi(62, 0); break;
        case Color::Kind::Index: pi(62, e.props.color.index); break;
        case Color::Kind::True: pi(420, int(e.props.color.rgb & 0xffffff)); break;
        }
        if (e.props.lineweight != kLineweightByLayer)
            pi(370, e.props.lineweight);
        if (e.props.linetypeScale != 1.0)
            p(48, e.props.linetypeScale);
        if (e.props.transparency != kTransparencyByLayer)
            pi(440, transparencyToDxf(e.props.transparency));
        return handle;
    }

    void textBody(const WorldPoint& pos, double height, double angle, const QString& text,
                  const QString& style = QStringLiteral("Standard"), double width = 1.0, double oblique = 0.0)
    {
        p(100, QStringLiteral("AcDbText"));
        pt(10, pos);
        p(40, height);
        p(1, encodeDxfText(text));
        if (angle != 0.0)
            p(50, toDegrees(normalizeAngle(angle)));
        if (width != 1.0)
            p(41, width);
        if (oblique != 0.0)
            p(51, toDegrees(oblique));
        p(7, encodeDxfText(style));
    }

    void writeEntity(const Entity& e, const QString& owner)
    {
        if (e.type() == EntityType::Civil) {
            // Objeto de civil: as partes, cada uma no seu layer, com a marca do objeto (volta a ser um só ao abrir).
            const auto& c = static_cast<const CivilEntity&>(e);
            if (t_culvertSolids && c.kind == CivilEntity::Kind::Culvert)
                for (const EntityPtr& part : c.model)
                    if (part->type() == EntityType::Modeler && part->props.layer != drainage::kLayer) {
                        std::shared_ptr<Entity> copy = part->clone();
                        copy->xinfo.clear();
                        copy->space = c.space;
                        writeEntity(*copy, owner);
                    }
            for (const EntityPtr& part : c.items) {
                std::shared_ptr<Entity> copy = part->clone();
                copy->xinfo = c.xinfo;
                copy->space = c.space;
                if (copy->props.layer == QLatin1String("0"))
                    copy->props.layer = c.props.layer;
                writeEntity(*copy, owner);
            }
            return;
        }
        m_xdataWritten = false;
        writeEntityBody(e, owner);
        // Informação extra (matriz associativa, chave do caminho): XDATA no fim do objeto.
        if (!e.xinfo.isEmpty() && !m_xdataWritten)
            xdata(QStringLiteral("X;") + e.xinfo);
    }
    bool m_xdataWritten = false;

    // Sólido do InfoModel (ou malha lida) como MESH do AutoCAD: CONVTOSOLID o transforma em sólido lá.
    void writeMesh(const ModelerEntity& x, const QString& owner)
    {
        // Junta os vértices repetidos (cada face do OCCT tem os seus): malha fechada.
        std::map<std::tuple<long long, long long, long long>, int> index;
        std::vector<ModelerEntity::V3> verts;
        std::vector<int> remap(x.fverts.size());
        for (size_t i = 0; i < x.fverts.size(); ++i) {
            const auto& v = x.fverts[i];
            const auto key = std::make_tuple(std::llround(v.x * 1e6), std::llround(v.y * 1e6), std::llround(v.z * 1e6));
            const auto it = index.find(key);
            if (it != index.end()) {
                remap[i] = it->second;
            } else {
                remap[i] = int(verts.size());
                index.emplace(key, remap[i]);
                verts.push_back(v);
            }
        }
        std::vector<std::array<int, 3>> faces;
        for (const auto& t : x.tris) {
            if (t[0] < 0 || t[1] < 0 || t[2] < 0 || size_t(t[0]) >= remap.size() || size_t(t[1]) >= remap.size() || size_t(t[2]) >= remap.size())
                continue;
            const std::array<int, 3> f{remap[size_t(t[0])], remap[size_t(t[1])], remap[size_t(t[2])]};
            if (f[0] != f[1] && f[1] != f[2] && f[0] != f[2])
                faces.push_back(f);
        }
        if (verts.empty() || faces.empty())
            return;
        common(QStringLiteral("MESH"), x, owner);
        p(100, QStringLiteral("AcDbSubDMesh"));
        pi(71, 2);
        pi(72, 0);
        pi(91, 0);
        pi(92, int(verts.size()));
        for (const auto& v : verts) {
            p(10, v.x);
            p(20, v.y);
            p(30, v.z);
        }
        pi(93, int(faces.size()) * 4);
        for (const auto& f : faces) {
            pi(90, 3);
            pi(90, f[0]);
            pi(90, f[1]);
            pi(90, f[2]);
        }
        pi(94, 0);
        pi(95, 0);
        pi(90, 0);
    }

    void writeEntityBody(const Entity& e, const QString& owner)
    {
        switch (e.type()) {
        case EntityType::Modeler: {
            const auto& x = static_cast<const ModelerEntity&>(e);
            if (x.isOwnSolid() || (x.sat.empty() && !x.tris.empty())) {
                writeMesh(x, owner);
                break;
            }
            const std::vector<std::pair<int, QString>> sat = x.satForSave();
            if (sat.empty())
                break; // sem os dados do sólido (arquivo novo do AutoCAD sem conversor): não dá para gravar
            QString type = x.dxfType.toUpper();
            if (type != QLatin1String("3DSOLID") && type != QLatin1String("REGION") && type != QLatin1String("BODY"))
                type = QStringLiteral("BODY"); // superfícies: o corpo ACIS vai como BODY
            common(type, e, owner);
            p(100, QStringLiteral("AcDbModelerGeometry"));
            pi(70, 1);
            for (const auto& [code, text] : sat)
                p(code, text);
            if (type == QLatin1String("3DSOLID")) {
                p(100, QStringLiteral("AcDb3dSolid"));
                p(350, QStringLiteral("0"));
            }
            // Malha para mostrar sem o AutoCAD (pequena: o XDATA do AutoCAD tem limite de 16 KB).
            if (!x.verts.empty() && x.verts.size() < 65536 && x.verts.size() * 26 + x.edges.size() * 6 < 15000) {
                p(1001, kDynApp);
                p(1000, QStringLiteral("MESH"));
                for (const ModelerEntity::V3& v : x.verts) {
                    p(1010, v.x);
                    p(1020, v.y);
                    p(1030, v.z);
                }
                for (const auto& [a, b] : x.edges)
                    p(1071, QString::number((qint64(a) << 16) | qint64(b)));
            }
            break;
        }
        case EntityType::Point: {
            const auto& x = static_cast<const PointEntity&>(e);
            common(QStringLiteral("POINT"), e, owner);
            p(100, QStringLiteral("AcDbPoint"));
            pt(10, x.position, e.elevation);
            break;
        }
        case EntityType::Line: {
            const auto& x = static_cast<const LineEntity&>(e);
            common(QStringLiteral("LINE"), e, owner);
            p(100, QStringLiteral("AcDbLine"));
            pt(10, x.start, x.elevation);
            pt(11, x.end, x.endZ);
            break;
        }
        case EntityType::Polyline: {
            const auto& x = static_cast<const PolylineEntity&>(e);
            if (x.is3D()) {
                // 3D Polyline: POLYLINE com a marca 8 e um VERTEX (marca 32) por ponto.
                const QString handle = common(QStringLiteral("POLYLINE"), e, owner);
                p(100, QStringLiteral("AcDb3dPolyline"));
                pi(66, 1);
                pt(10, WorldPoint{0.0, 0.0}, 0.0);
                pi(70, 8 | (x.closed ? 1 : 0));
                if (!e.xinfo.isEmpty())
                    xdata(QStringLiteral("X;") + e.xinfo);
                for (size_t k = 0; k < x.points.size(); ++k) {
                    p(0, QStringLiteral("VERTEX"));
                    p(5, h());
                    p(330, handle);
                    p(100, QStringLiteral("AcDbEntity"));
                    p(8, encodeDxfText(e.props.layer));
                    p(100, QStringLiteral("AcDbVertex"));
                    p(100, QStringLiteral("AcDb3dPolylineVertex"));
                    pt(10, x.points[k], x.vertexZ(k));
                    pi(70, 32);
                }
                p(0, QStringLiteral("SEQEND"));
                p(5, h());
                p(330, handle);
                p(100, QStringLiteral("AcDbEntity"));
                p(8, encodeDxfText(e.props.layer));
                break;
            }
            common(QStringLiteral("LWPOLYLINE"), e, owner);
            p(100, QStringLiteral("AcDbPolyline"));
            pi(90, int(x.points.size()));
            pi(70, x.closed ? 1 : 0);
            p(43, std::max(0.0, x.width));
            if (x.elevation != 0.0)
                p(38, x.elevation);
            for (size_t k = 0; k < x.points.size(); ++k) {
                p(10, x.points[k].x);
                p(20, x.points[k].y);
                if (x.bulge(k) != 0.0)
                    p(42, x.bulge(k));
            }
            break;
        }
        case EntityType::Image: {
            const auto& x = static_cast<const ImageEntity&>(e);
            const QSize size = x.pixelSize().isValid() && !x.pixelSize().isEmpty() ? x.pixelSize() : QSize(1, 1);
            const double w = size.width(), hgt = size.height();
            common(QStringLiteral("IMAGE"), e, owner);
            p(100, QStringLiteral("AcDbRasterImage"));
            pi(90, 0);
            pt(10, x.origin, e.elevation);
            pt(11, {x.u.x / w, x.u.y / w});
            pt(12, {x.v.x / hgt, x.v.y / hgt});
            p(13, w);
            p(23, hgt);
            p(340, m_hImageDef[x.path]);
            pi(70, 7);
            pi(280, 0);
            pi(281, x.brightness);
            pi(282, x.contrast);
            pi(283, x.fade);
            pi(71, 1);
            pi(91, 2);
            p(14, -0.5);
            p(24, -0.5);
            p(14, w - 0.5);
            p(24, hgt - 0.5);
            break;
        }
        case EntityType::Spline: {
            const auto& x = static_cast<const SplineEntity&>(e);
            common(QStringLiteral("SPLINE"), e, owner);
            p(100, QStringLiteral("AcDbSpline"));
            p(210, 0.0);
            p(220, 0.0);
            p(230, 1.0);
            pi(70, 8 + (x.weights.empty() ? 0 : 4)); // plana (+ racional)
            pi(71, x.degree);
            pi(72, int(x.knots.size()));
            pi(73, int(x.control.size()));
            pi(74, int(x.fit.size()));
            p(42, 1e-10);
            p(43, 1e-10);
            p(44, 1e-10);
            for (double k : x.knots)
                p(40, k);
            for (double w : x.weights)
                p(41, w);
            for (const WorldPoint& c : x.control)
                pt(10, c, x.elevation);
            for (const WorldPoint& f : x.fit)
                pt(11, f, x.elevation);
            break;
        }
        case EntityType::XLine: {
            const auto& x = static_cast<const XLineEntity&>(e);
            common(x.ray ? QStringLiteral("RAY") : QStringLiteral("XLINE"), e, owner);
            p(100, x.ray ? QStringLiteral("AcDbRay") : QStringLiteral("AcDbXline"));
            pt(10, x.base, x.elevation);
            pt(11, x.dir, 0.0);
            break;
        }
        case EntityType::Ellipse: {
            const auto& x = static_cast<const EllipseEntity&>(e);
            common(QStringLiteral("ELLIPSE"), e, owner);
            p(100, QStringLiteral("AcDbEllipse"));
            pt(10, x.center, x.elevation);
            pt(11, x.majorAxis, 0.0);
            p(40, x.ratio);
            p(41, x.startParam);
            p(42, x.endParam);
            break;
        }
        case EntityType::MLeader: {
            const auto& x = static_cast<const MLeaderEntity&>(e);
            const MLeaderStyle& s = x.style;
            const double S = x.effectiveScale();
            const WorldPoint ux{std::cos(x.angle), std::sin(x.angle)};
            const bool hasText = s.contentType == 2 && !x.text.isEmpty();
            const auto blockRec = x.block ? m_hBlockRecord.find(x.block->name.toUpper()) : m_hBlockRecord.end();
            const bool hasBlock = s.contentType == 1 && blockRec != m_hBlockRecord.end();
            const MLeaderStyle* table = m_doc.mleaderStyle(s.name);
            if (!table)
                table = &m_doc.mleaderStyles().front();
            common(QStringLiteral("MULTILEADER"), e, owner);
            p(100, QStringLiteral("AcDbMLeader"));
            pi(270, 2);
            p(300, QStringLiteral("CONTEXT_DATA{"));
            p(40, S);
            pt(10, x.contentPoint, x.elevation);
            p(41, s.textHeight * S);
            p(140, s.arrowSize * S);
            p(145, s.landingGap * S);
            pi(174, s.attachLeft);
            pi(175, s.attachRight);
            pi(176, 0);
            pi(177, 0);
            pi(290, hasText ? 1 : 0);
            if (hasText) {
                QString t = x.text;
                t.replace(QLatin1Char('\n'), QLatin1String("\\P"));
                p(304, encodeDxfText(t));
                p(11, 0.0);
                p(21, 0.0);
                p(31, 1.0);
                p(340, textStyleHandle(s.textStyle));
                const bool right = x.direction < 0 && !s.alwaysLeftJustify;
                const WorldPoint loc = x.textTopLeft() + (right ? ux * x.textWidth() : WorldPoint{0, 0});
                pt(12, loc, x.elevation);
                p(13, ux.x);
                p(23, ux.y);
                p(33, 0.0);
                p(42, x.angle);
                p(43, 0.0);
                p(44, 0.0);
                p(45, 1.0);
                pi(170, 1);
                pi(90, rawColor(s.textColor));
                pi(171, right ? 3 : 1);
                pi(172, 5);
                pi(91, int(0xC0000000u));
                p(141, 0.0);
                pi(92, 0);
                pi(291, 0);
                pi(292, 0);
                pi(173, 0);
                pi(293, 0);
                p(142, 0.0);
                p(143, 0.0);
                pi(294, 0);
                pi(295, 0);
            }
            pi(296, hasBlock ? 1 : 0);
            if (hasBlock) {
                const double bs = s.blockScale * S;
                p(341, blockRec->second);
                p(14, 0.0);
                p(24, 0.0);
                p(34, 1.0);
                pt(15, x.contentPoint, x.elevation);
                p(16, bs);
                p(26, bs);
                p(36, bs);
                p(46, x.angle);
                pi(93, rawColor(s.blockColor));
                const double c = std::cos(x.angle) * bs, sn = std::sin(x.angle) * bs;
                const double m[16] = {c, -sn, 0, x.contentPoint.x, sn, c, 0, x.contentPoint.y, 0, 0, bs, x.elevation, 0, 0, 0, 1};
                for (double v : m)
                    p(47, v);
            }
            p(110, 0.0);
            p(120, 0.0);
            p(130, 0.0);
            p(111, 1.0);
            p(121, 0.0);
            p(131, 0.0);
            p(112, 0.0);
            p(122, 1.0);
            p(132, 0.0);
            pi(297, 0);
            if (!x.leaders.empty() && s.leaderType != 0) {
                const WorldPoint ls = x.landingStart();
                p(302, QStringLiteral("LEADER{"));
                pi(290, 1);
                pi(291, 1);
                pt(10, ls, x.elevation);
                p(11, ux.x * x.direction);
                p(21, ux.y * x.direction);
                p(31, 0.0);
                pi(90, 0);
                p(40, s.landing ? s.doglegLength * S : 0.0);
                int index = 0;
                for (const auto& pts : x.leaders) {
                    p(304, QStringLiteral("LEADER_LINE{"));
                    for (const WorldPoint& v : pts)
                        pt(10, v, x.elevation);
                    pi(91, index++);
                    p(305, QStringLiteral("}"));
                }
                pi(271, 0);
                p(303, QStringLiteral("}"));
            }
            pi(272, 9);
            pi(273, 9);
            p(301, QStringLiteral("}"));
            p(340, m_hMlStyle[table->name.toUpper()]);
            // Bits do que é diferente do estilo (como o CAD marca).
            int flags = 279552;
            auto mark = [&](bool differs, int bit) {
                if (differs)
                    flags |= bit;
            };
            mark(s.leaderType != table->leaderType, 1);
            mark(!(s.leaderColor == table->leaderColor), 2);
            mark(s.landing != table->landing, 64);
            mark(s.doglegLength != table->doglegLength, 128);
            mark(s.arrow.compare(table->arrow, Qt::CaseInsensitive) != 0, 256);
            mark(s.arrowSize != table->arrowSize, 512);
            mark(s.textStyle.compare(table->textStyle, Qt::CaseInsensitive) != 0, 2048);
            mark(s.attachLeft != table->attachLeft, 4096);
            mark(!(s.textColor == table->textColor), 32768);
            mark(s.textHeight != table->textHeight, 65536);
            mark(s.textFrame != table->textFrame, 131072);
            mark(s.scale != table->scale, 16777216);
            mark(s.attachRight != table->attachRight, 33554432);
            pi(90, flags);
            pi(170, s.leaderType);
            pi(91, rawColor(s.leaderColor));
            p(341, m_hLtByBlock);
            pi(171, -2);
            pi(290, 1);
            pi(291, s.landing ? 1 : 0);
            p(41, s.doglegLength);
            if (const QString a = arrowHandle(s.arrow); !a.isEmpty())
                p(342, a);
            p(42, s.arrowSize);
            pi(172, s.contentType);
            p(343, textStyleHandle(s.textStyle));
            pi(173, s.attachLeft);
            pi(95, s.attachRight);
            pi(174, 1);
            pi(175, 0);
            pi(92, rawColor(s.textColor));
            pi(292, s.textFrame ? 1 : 0);
            if (hasBlock)
                p(344, blockRec->second);
            pi(93, rawColor(s.blockColor));
            p(10, s.blockScale);
            p(20, s.blockScale);
            p(30, s.blockScale);
            p(43, 0.0);
            pi(176, 0);
            pi(293, 0);
            pi(294, 0);
            pi(178, 0);
            pi(179, 1);
            p(45, S);
            pi(271, 0);
            pi(272, 9);
            pi(273, 9);
            pi(295, 1);
            break;
        }
        case EntityType::Table: {
            const auto& x = static_cast<const TableEntity&>(e);
            const auto anon = m_anonOf.find(&e);
            if (anon == m_anonOf.end())
                break;
            QString styleHandle = m_hTableStyle[x.style.name.toUpper()];
            if (!m_doc.tableStyle(x.style.name))
                styleHandle = m_hTableStyle[m_doc.tableStyles().front().name.toUpper()];
            common(QStringLiteral("ACAD_TABLE"), e, owner);
            p(100, QStringLiteral("AcDbBlockReference"));
            p(2, m_anon[anon->second].first->name);
            pt(10, x.position, e.elevation);
            p(100, QStringLiteral("AcDbTable"));
            pi(280, 0);
            p(342, styleHandle);
            p(343, m_anon[anon->second].second);
            pt(11, WorldPoint{std::cos(x.angle), std::sin(x.angle)});
            pi(90, 22);
            pi(91, x.rows());
            pi(92, x.cols());
            pi(93, 0);
            pi(94, 0);
            pi(95, 0);
            pi(96, 0);
            for (int r = 0; r < x.rows(); ++r)
                p(141, x.rowHeight(r));
            for (double w : x.colWidths)
                p(142, w);
            for (int r = 0; r < x.rows(); ++r)
                for (int c = 0; c < x.cols(); ++c) {
                    const TableCell& cell = x.cell(r, c);
                    const QString text = encodeDxfText(QString(cell.text).replace(QLatin1Char('\n'), QLatin1String("\\P")));
                    pi(171, 1);
                    pi(172, 0);
                    pi(173, cell.covered ? 1 : 0);
                    pi(174, 0);
                    pi(175, cell.covered ? 1 : std::max(1, cell.spanCols));
                    pi(176, cell.covered ? 1 : std::max(1, cell.spanRows));
                    pi(91, 0);
                    pi(178, 0);
                    p(145, 0.0);
                    pi(92, 0);
                    p(301, QStringLiteral("CELL_VALUE"));
                    if (!cell.covered && !text.isEmpty()) {
                        pi(93, 2);
                        pi(90, 4);
                        p(1, text);
                        pi(94, 0);
                        p(300, QString());
                        p(302, text);
                    } else {
                        pi(93, 3);
                        pi(90, 0);
                        pi(94, 0);
                        p(300, QString());
                        p(302, QString());
                    }
                    p(304, QStringLiteral("ACVALUE_END"));
                }
            if (const TableStyle* table = m_doc.tableStyle(x.style.name); !table || !(*table == x.style))
                xdata(tableStyleJson(x.style));
            break;
        }
        case EntityType::Dimension: {
            const auto& x = static_cast<const DimensionEntity&>(e);
            const auto anon = m_anonOf.find(&e);
            if (anon == m_anonOf.end())
                break;
            using K = DimensionEntity::Kind;
            // Estilo da tabela (se sumiu, o atual) e o que a cota tem de diferente (XDATA DSTYLE).
            const DimStyle* table = m_doc.dimStyle(x.style.name);
            if (!table)
                table = m_doc.dimStyle(m_doc.currentDimStyle());
            if (!table && !m_doc.dimStyles().empty())
                table = &m_doc.dimStyles().front();
            common(x.kind == K::ArcLength ? QStringLiteral("ARC_DIMENSION")
                   : x.kind == K::Jogged  ? QStringLiteral("LARGE_RADIAL_DIMENSION")
                                          : QStringLiteral("DIMENSION"),
                   e, owner);
            p(100, QStringLiteral("AcDbDimension"));
            p(2, m_anon[anon->second].first->name);
            WorldPoint def10;
            int type = 0;
            switch (x.kind) {
            case K::Linear:
            case K::Aligned: {
                WorldPoint a, b;
                x.dimLineEnds(a, b);
                def10 = b;
                type = x.kind == K::Linear ? 0 : 1;
                break;
            }
            case K::Angular: def10 = x.p4; type = 2; break;
            case K::Angular3Point: def10 = x.linePoint; type = 5; break;
            case K::Diameter: def10 = x.p1 - (x.p2 - x.p1); type = 3; break;
            case K::Radius: def10 = x.p1; type = 4; break;
            case K::Ordinate: def10 = {0, 0}; type = 6; break;
            case K::ArcLength: def10 = x.linePoint; type = 5; break;
            case K::Jogged: def10 = x.p1; type = 9; break;
            }
            pt(10, def10, x.elevation);
            pt(11, x.textCenter(), x.elevation);
            pi(70, type | 32 | (x.kind == K::Ordinate && x.xOrdinate ? 64 : 0) | (x.textMoved || x.kind == K::Jogged ? 128 : 0));
            if (!x.text.isEmpty())
                p(1, encodeDxfText(x.text));
            pi(71, 5);
            pi(72, 1);
            p(41, 1.0);
            p(42, x.isAngular() ? x.measurement() : x.measurement() / (x.style.linearFactor != 0 ? x.style.linearFactor : 1.0));
            if (x.hasTextAngle)
                p(53, toDegrees(x.textAngle));
            p(3, encodeDxfText(table ? table->name : x.style.name));
            switch (x.kind) {
            case K::Linear:
            case K::Aligned:
                p(100, QStringLiteral("AcDbAlignedDimension"));
                pt(13, x.p1, x.elevation);
                pt(14, x.p2, x.elevation);
                if (x.kind == K::Linear) {
                    p(50, toDegrees(x.rotation));
                    p(100, QStringLiteral("AcDbRotatedDimension"));
                }
                break;
            case K::Angular:
                p(100, QStringLiteral("AcDb2LineAngularDimension"));
                pt(13, x.p1, x.elevation);
                pt(14, x.p2, x.elevation);
                pt(15, x.p3, x.elevation);
                pt(16, x.linePoint, x.elevation);
                break;
            case K::Angular3Point:
                p(100, QStringLiteral("AcDb3PointAngularDimension"));
                pt(13, x.p1, x.elevation);
                pt(14, x.p2, x.elevation);
                pt(15, x.p3, x.elevation);
                break;
            case K::Diameter:
                p(100, QStringLiteral("AcDbDiametricDimension"));
                pt(15, x.p2, x.elevation);
                p(40, 0.0);
                break;
            case K::Radius:
                p(100, QStringLiteral("AcDbRadialDimension"));
                pt(15, x.p2, x.elevation);
                p(40, 0.0);
                break;
            case K::Ordinate:
                p(100, QStringLiteral("AcDbOrdinateDimension"));
                pt(13, x.p1, x.elevation);
                pt(14, x.p2, x.elevation);
                break;
            case K::ArcLength:
                p(100, QStringLiteral("AcDbArcDimension"));
                pt(13, x.p1, x.elevation);
                pt(14, x.p2, x.elevation);
                pt(15, x.p3, x.elevation);
                pi(70, 0);
                p(40, normalizeAngle(std::atan2(x.p1.y - x.p3.y, x.p1.x - x.p3.x)));
                p(41, normalizeAngle(std::atan2(x.p2.y - x.p3.y, x.p2.x - x.p3.x)));
                pi(71, 0);
                pt(16, x.p1, x.elevation);
                pt(17, x.p2, x.elevation);
                break;
            case K::Jogged: {
                p(100, QStringLiteral("AcDbRadialDimensionLarge"));
                pt(13, x.p3, x.elevation);
                // Meio da quebra: entre a linha radial e a do centro deslocado.
                const WorldPoint u = distance(x.p1, x.p2) > 1e-12 ? (x.p2 - x.p1) * (1.0 / distance(x.p1, x.p2)) : WorldPoint{1, 0};
                const WorldPoint n{-u.y, u.x};
                const double off = (x.p3 - x.p1).x * n.x + (x.p3 - x.p1).y * n.y;
                const double al = (x.p4 - x.p1).x * u.x + (x.p4 - x.p1).y * u.y;
                pt(14, x.p1 + n * (off / 2.0) + u * al, x.elevation);
                pt(15, x.p2, x.elevation);
                p(40, 0.0);
                break;
            }
            }
            if (table && !(*table == x.style)) {
                const auto mine = dimVars(x.style), theirs = dimVars(*table);
                std::vector<std::pair<const DimVar*, bool>> diff;
                for (const DimVar& v : mine) {
                    bool same = false;
                    for (const DimVar& t : theirs)
                        if (t.code == v.code)
                            same = t.value == v.value && t.text == v.text;
                    if (!same)
                        diff.push_back({&v, true});
                }
                const bool arrowDiff = x.style.arrow.compare(table->arrow, Qt::CaseInsensitive) != 0;
                const bool arrow2Diff = x.style.separateArrows
                                        && (x.style.arrow2.compare(table->arrow2, Qt::CaseInsensitive) != 0 || !table->separateArrows);
                const bool textDiff = x.style.textStyle.compare(table->textStyle, Qt::CaseInsensitive) != 0;
                if (!diff.empty() || arrowDiff || arrow2Diff || textDiff) {
                    p(1001, QStringLiteral("ACAD"));
                    p(1000, QStringLiteral("DSTYLE"));
                    p(1002, QStringLiteral("{"));
                    for (const auto& [v, unused] : diff) {
                        pi(1070, v->code);
                        if (v->code == 3 || v->code == 4)
                            p(1000, encodeDxfText(v->text));
                        else if (v->isInt)
                            pi(1070, int(v->value));
                        else
                            p(1040, v->value);
                    }
                    if (arrowDiff) {
                        const QString hnd = arrowHandle(x.style.arrow);
                        pi(1070, 342);
                        p(1005, hnd.isEmpty() ? QStringLiteral("0") : hnd);
                    }
                    if (arrow2Diff) {
                        const QString h1 = arrowHandle(x.style.arrow), h2 = arrowHandle(x.style.arrow2);
                        pi(1070, 343);
                        p(1005, h1.isEmpty() ? QStringLiteral("0") : h1);
                        pi(1070, 344);
                        p(1005, h2.isEmpty() ? QStringLiteral("0") : h2);
                    }
                    if (textDiff) {
                        pi(1070, 340);
                        p(1005, textStyleHandle(x.style.textStyle));
                    }
                    p(1002, QStringLiteral("}"));
                }
            }
            break;
        }
        case EntityType::Circle: {
            const auto& x = static_cast<const CircleEntity&>(e);
            common(QStringLiteral("CIRCLE"), e, owner);
            p(100, QStringLiteral("AcDbCircle"));
            pt(10, x.center, x.elevation);
            p(40, x.radius);
            break;
        }
        case EntityType::Arc: {
            const auto& x = static_cast<const ArcEntity&>(e);
            common(QStringLiteral("ARC"), e, owner);
            p(100, QStringLiteral("AcDbCircle"));
            pt(10, x.center, x.elevation);
            p(40, x.radius);
            p(100, QStringLiteral("AcDbArc"));
            p(50, toDegrees(normalizeAngle(x.startAngle)));
            p(51, toDegrees(normalizeAngle(x.startAngle + x.sweep)));
            break;
        }
        case EntityType::Text: {
            const auto& x = static_cast<const TextEntity&>(e);
            const TextStyle* st = m_doc.textStyle(x.style);
            const QString styleName = st ? st->name : QStringLiteral("Standard");
            const bool plain = !x.text.contains(QLatin1Char('\n'))
                               && (st ? st->font.compare(x.fontFamily.isEmpty() ? QStringLiteral("Arial") : x.fontFamily, Qt::CaseInsensitive) == 0
                                            && st->bold == x.bold && st->italic == x.italic
                                      : !x.bold && !x.italic && (x.fontFamily.isEmpty() || x.fontFamily == QLatin1String("Arial")));
            if (!plain) {
                // Várias linhas ou outra fonte: MTEXT com o código da fonte.
                common(QStringLiteral("MTEXT"), e, owner);
                p(100, QStringLiteral("AcDbMText"));
                const WorldPoint up{-std::sin(x.angle), std::cos(x.angle)};
                pt(10, x.position + up * x.height); // canto de cima à esquerda
                p(40, x.height);
                p(41, 0.0);
                pi(71, 1);
                pi(72, 1);
                QString body = QStringLiteral("{\\f%1|b%2|i%3|c0|p34;").arg(x.fontFamily.isEmpty() ? QStringLiteral("Arial") : x.fontFamily)
                                   .arg(x.bold ? 1 : 0).arg(x.italic ? 1 : 0);
                QString content = x.text;
                content.replace(QLatin1Char('\\'), QStringLiteral("\\\\"));
                content.replace(QLatin1Char('{'), QStringLiteral("\\{"));
                content.replace(QLatin1Char('}'), QStringLiteral("\\}"));
                content.replace(QLatin1Char('\n'), QStringLiteral("\\P"));
                body += encodeDxfText(content) + QLatin1Char('}');
                // Texto longo vai em pedaços de 250 caracteres (código 3) e o fim no código 1.
                while (body.size() > 250) {
                    p(3, body.left(250));
                    body.remove(0, 250);
                }
                p(1, body);
                p(7, encodeDxfText(styleName));
                p(11, std::cos(x.angle));
                p(21, std::sin(x.angle));
                p(31, 0.0);
                pi(73, 1);
                p(44, 1.0);
                break;
            }
            common(QStringLiteral("TEXT"), e, owner);
            textBody(x.position, x.height, x.angle, x.text, styleName, x.widthFactor, x.oblique);
            p(100, QStringLiteral("AcDbText"));
            break;
        }
        case EntityType::AttributeDefinition: {
            const auto& x = static_cast<const AttributeDefinition&>(e);
            common(QStringLiteral("ATTDEF"), e, owner);
            textBody(x.position, x.height, x.angle, x.defaultValue);
            p(100, QStringLiteral("AcDbAttributeDefinition"));
            p(3, encodeDxfText(x.prompt));
            p(2, x.tag);
            pi(70, (x.invisible ? 1 : 0) | (x.constant ? 2 : 0));
            break;
        }
        case EntityType::BlockReference: {
            const auto& x = static_cast<const BlockReference&>(e);
            if (!x.block)
                break;
            std::vector<const AttributeDefinition*> atts;
            for (const AttributeDefinition* a : x.block->attributeDefinitions())
                if (!a->constant)
                    atts.push_back(a);
            const QString handle = common(QStringLiteral("INSERT"), e, owner);
            p(100, QStringLiteral("AcDbBlockReference"));
            if (!atts.empty())
                pi(66, 1);
            const auto anon = m_anonOf.find(&e);
            p(2, anon != m_anonOf.end() ? m_anon[anon->second].first->name : encodeDxfText(x.block->name));
            pt(10, x.position);
            if (x.scaleX != 1.0)
                p(41, x.scaleX);
            if (x.scaleY != 1.0)
                p(42, x.scaleY);
            if (x.rotation != 0.0)
                p(50, toDegrees(normalizeAngle(x.rotation)));
            if (x.block->isDynamic() && !x.dyn.empty())
                xdata(dynValuesToJson(x.block->name, x.dyn));
            else if (!e.xinfo.isEmpty() && !atts.empty())
                xdata(QStringLiteral("X;") + e.xinfo); // antes dos ATTRIB (senão iria no SEQEND)
            if (atts.empty())
                break;
            const Affine t = x.transform();
            for (const AttributeDefinition* a : atts) {
                // Atributo já posicionado no desenho (como o AutoCAD grava).
                TextEntity text = a->asText(x.attributeValue(*a));
                const WorldPoint pos = t.apply(text.position);
                const WorldPoint dir = t.applyVector({std::cos(a->angle), std::sin(a->angle)});
                const double scaleH = std::abs(x.scaleY);
                p(0, QStringLiteral("ATTRIB"));
                p(5, h());
                p(330, handle);
                p(100, QStringLiteral("AcDbEntity"));
                p(8, encodeDxfText(a->props.layer == QLatin1String("0") ? e.props.layer : a->props.layer));
                textBody(pos, a->height * scaleH, std::atan2(dir.y, dir.x), x.attributeValue(*a));
                p(100, QStringLiteral("AcDbAttribute"));
                p(2, a->tag);
                pi(70, a->invisible ? 1 : 0);
            }
            p(0, QStringLiteral("SEQEND"));
            p(5, h());
            p(330, handle);
            p(100, QStringLiteral("AcDbEntity"));
            p(8, encodeDxfText(e.props.layer));
            break;
        }
        case EntityType::Hatch: {
            if (static_cast<const HatchEntity&>(e).wipeout && !static_cast<const HatchEntity&>(e).loops.empty()) {
                // WIPEOUT como o CAD grava: quadrado do tamanho da maior medida, contorno em
                // coordenadas da "imagem" (-0,5 a 0,5, Y para baixo).
                const auto& x = static_cast<const HatchEntity&>(e);
                const auto& loop = x.loops.front();
                Box b;
                for (const WorldPoint& q : loop)
                    b.add(q);
                const double size = std::max({b.maxX - b.minX, b.maxY - b.minY, 1e-9});
                common(QStringLiteral("WIPEOUT"), e, owner);
                p(100, QStringLiteral("AcDbWipeout"));
                pi(90, 0);
                pt(10, {b.minX, b.minY}, x.elevation);
                pt(11, {size, 0.0});
                pt(12, {0.0, size});
                p(13, 1.0);
                p(23, 1.0);
                p(340, QStringLiteral("0"));
                pi(70, x.wipeoutFrame ? 7 : 6);
                pi(280, 1);
                pi(281, 50);
                pi(282, 50);
                pi(283, 0);
                pi(290, 0);
                p(360, QStringLiteral("0"));
                pi(71, 2);
                pi(91, int(loop.size()) + 1);
                for (size_t k = 0; k <= loop.size(); ++k) {
                    const WorldPoint& q = loop[k % loop.size()];
                    p(14, (q.x - b.minX) / size - 0.5);
                    p(24, 0.5 - (q.y - b.minY) / size);
                }
                break;
            }
            const auto& x = static_cast<const HatchEntity&>(e);
            const HatchPattern* pat = findHatchPattern(x.pattern);
            const bool solid = x.isSolid();
            common(QStringLiteral("HATCH"), e, owner);
            p(100, QStringLiteral("AcDbHatch"));
            pt(10, {0, 0});
            p(210, 0.0);
            p(220, 0.0);
            p(230, 1.0);
            p(2, solid ? QStringLiteral("SOLID") : x.pattern.toUpper());
            pi(70, solid ? 1 : 0);
            const auto sources = m_hatchSources.find(&e);
            const bool assoc = sources != m_hatchSources.end();
            pi(71, assoc ? 1 : 0);
            // Cada objeto do contorno vai para o contorno (loop) mais perto dele.
            std::vector<std::vector<QString>> loopSources(x.loops.size());
            if (assoc) {
                const auto& objs = sources->second;
                if (x.seeds.empty() && objs.size() == x.loops.size()) {
                    for (size_t k = 0; k < objs.size(); ++k)
                        loopSources[k].push_back(m_fixedHandle[objs[k]]);
                } else {
                    for (const Entity* obj : objs) {
                        std::vector<WorldPoint> pts;
                        obj->grips(pts);
                        size_t best = 0;
                        double bestD = 1e300;
                        for (size_t k = 0; k < x.loops.size(); ++k) {
                            const auto& loop = x.loops[k];
                            for (const WorldPoint& q : pts)
                                for (size_t s = 0; s < loop.size(); ++s) {
                                    const double d = distanceToSegment(q, loop[s], loop[(s + 1) % loop.size()]);
                                    if (d < bestD) {
                                        bestD = d;
                                        best = k;
                                    }
                                }
                        }
                        loopSources[best].push_back(m_fixedHandle[obj]);
                    }
                }
            }
            pi(91, int(x.loops.size()));
            for (size_t k = 0; k < x.loops.size(); ++k) {
                pi(92, k == 0 ? 3 : 2); // polilinha (+ externa no primeiro)
                pi(72, 0);
                pi(73, 1);
                pi(93, int(x.loops[k].size()));
                for (const WorldPoint& v : x.loops[k]) {
                    p(10, v.x);
                    p(20, v.y);
                }
                pi(97, int(loopSources[k].size()));
                for (const QString& handle : loopSources[k])
                    p(330, handle);
            }
            pi(75, 0);
            pi(76, 1);
            if (!solid) {
                p(52, toDegrees(normalizeAngle(x.patternAngle)));
                p(41, x.patternScale);
                pi(77, 0);
                const HatchPattern* def = pat ? pat : findHatchPattern(QStringLiteral("ANSI31"));
                pi(78, int(def->families.size()));
                for (const HatchLineFamily& f : def->families) {
                    const double ang = toRadians(f.angle) + x.patternAngle;
                    const WorldPoint base = rotatePoint({f.originX * x.patternScale, f.originY * x.patternScale}, {0, 0},
                                                        x.patternAngle);
                    const double c = std::cos(ang), s = std::sin(ang);
                    const double ox = (f.deltaX * c - f.deltaY * s) * x.patternScale;
                    const double oy = (f.deltaX * s + f.deltaY * c) * x.patternScale;
                    p(53, toDegrees(normalizeAngle(ang)));
                    p(43, base.x + x.origin.x);
                    p(44, base.y + x.origin.y);
                    p(45, ox);
                    p(46, oy);
                    pi(79, int(f.dashes.size()));
                    for (double d : f.dashes)
                        p(49, d * x.patternScale);
                }
            }
            pi(98, int(x.seeds.size())); // pontos clicados dentro (para refazer o contorno)
            for (const WorldPoint& s : x.seeds) {
                p(10, s.x);
                p(20, s.y);
            }
            if (x.isGradient()) {
                static const std::map<QString, QString> names = {
                    {QStringLiteral("GR_LINEAR"), QStringLiteral("LINEAR")}, {QStringLiteral("GR_CYLIN"), QStringLiteral("CYLINDER")},
                    {QStringLiteral("GR_INVCYL"), QStringLiteral("INVCYLINDER")}, {QStringLiteral("GR_SPHER"), QStringLiteral("SPHERICAL")},
                    {QStringLiteral("GR_INVSPH"), QStringLiteral("INVSPHERICAL")}, {QStringLiteral("GR_HEMISP"), QStringLiteral("HEMISPHERICAL")},
                    {QStringLiteral("GR_INVHEM"), QStringLiteral("INVHEMISPHERICAL")}, {QStringLiteral("GR_CURVED"), QStringLiteral("CURVED")},
                    {QStringLiteral("GR_INVCUR"), QStringLiteral("INVCURVED")}};
                const auto it = names.find(x.pattern.toUpper());
                pi(450, 1);
                pi(451, 0);
                p(460, normalizeAngle(x.patternAngle));
                p(461, x.gradCentered ? 0.0 : 1.0);
                pi(452, 0);
                p(462, 1.0);
                pi(453, 2);
                for (int k = 0; k < 2; ++k) {
                    const Color& c = k == 0 ? x.gradColor1 : x.gradColor2;
                    const QColor q = c.toQColor();
                    p(463, double(k));
                    pi(63, c.kind == Color::Kind::Index ? c.index : 7);
                    pi(421, (q.red() << 16) | (q.green() << 8) | q.blue());
                }
                p(470, it != names.end() ? it->second : QStringLiteral("LINEAR"));
            }
            break;
        }
        }
    }

    void writeObjects()
    {
        p(0, QStringLiteral("SECTION"));
        p(2, QStringLiteral("OBJECTS"));
        p(0, QStringLiteral("DICTIONARY"));
        p(5, m_hRootDict);
        p(330, QStringLiteral("0"));
        p(100, QStringLiteral("AcDbDictionary"));
        pi(281, 1);
        p(3, QStringLiteral("ACAD_GROUP"));
        p(350, m_hGroupDict);
        p(3, QStringLiteral("ACAD_LAYOUT"));
        p(350, m_hLayoutDict);
        p(3, QStringLiteral("ACAD_PLOTSTYLENAME"));
        p(350, m_hPlotDict);
        if (!m_doc.layerStates().empty()) {
            p(3, kLayerStatesKey);
            p(350, m_hLayerStates);
        }
        if (!m_doc.layerFilters().empty()) {
            p(3, kLayerFiltersKey);
            p(350, m_hLayerFilters);
        }
        if (!m_doc.coordSystem().isEmpty()) {
            p(3, kCoordSysKey);
            p(350, m_hCoordSys);
        }
        if (!m_doc.projectFolder().isEmpty()) {
            p(3, kProjectKey);
            p(350, m_hProject);
        }
        if (!m_doc.constraints().empty() || !m_doc.userParams().empty()) {
            p(3, kConstraintsKey);
            p(350, m_hConstraints);
        }
        if (!m_ownSolids.empty()) {
            p(3, kSolidsKey);
            p(350, m_hSolids);
        }
        if (!m_hImageDef.empty()) {
            p(3, QStringLiteral("ACAD_IMAGE_DICT"));
            p(350, m_hImageDict);
        }
        p(3, QStringLiteral("ACAD_MLEADERSTYLE"));
        p(350, m_hMlStyleDict);
        p(3, QStringLiteral("ACAD_TABLESTYLE"));
        p(350, m_hTableStyleDict);
        p(3, QStringLiteral("AcDbVariableDictionary"));
        p(350, m_hVarDict);

        auto reactors = [&](const QString& owner) {
            p(102, QStringLiteral("{ACAD_REACTORS"));
            p(330, owner);
            p(102, QStringLiteral("}"));
            p(330, owner);
        };
        p(0, QStringLiteral("DICTIONARY"));
        p(5, m_hGroupDict);
        reactors(m_hRootDict);
        p(100, QStringLiteral("AcDbDictionary"));
        pi(281, 1);

        p(0, QStringLiteral("DICTIONARY"));
        p(5, m_hLayoutDict);
        reactors(m_hRootDict);
        p(100, QStringLiteral("AcDbDictionary"));
        pi(281, 1);
        for (const PaperSpace& ps : m_papers) {
            p(3, encodeDxfText(ps.def.name));
            p(350, ps.layout);
        }
        p(3, QStringLiteral("Model"));
        p(350, m_hLayoutModel);

        p(0, QStringLiteral("ACDBDICTIONARYWDFLT"));
        p(5, m_hPlotDict);
        reactors(m_hRootDict);
        p(100, QStringLiteral("AcDbDictionary"));
        pi(281, 1);
        p(3, QStringLiteral("Normal"));
        p(350, m_hPlaceholder);
        p(100, QStringLiteral("AcDbDictionaryWithDefault"));
        p(340, m_hPlaceholder);

        p(0, QStringLiteral("ACDBPLACEHOLDER"));
        p(5, m_hPlaceholder);
        reactors(m_hPlotDict);

        // Estilos de multileader.
        p(0, QStringLiteral("DICTIONARY"));
        p(5, m_hMlStyleDict);
        reactors(m_hRootDict);
        p(100, QStringLiteral("AcDbDictionary"));
        pi(281, 1);
        for (const MLeaderStyle& st : m_doc.mleaderStyles()) {
            p(3, encodeDxfText(st.name));
            p(350, m_hMlStyle[st.name.toUpper()]);
        }
        for (const MLeaderStyle& st : m_doc.mleaderStyles())
            writeMLeaderStyle(st);
        // Variáveis guardadas em dicionário (estilo de multileader atual).
        p(0, QStringLiteral("DICTIONARY"));
        p(5, m_hVarDict);
        reactors(m_hRootDict);
        p(100, QStringLiteral("AcDbDictionary"));
        pi(281, 1);
        p(3, QStringLiteral("CMLEADERSTYLE"));
        p(350, m_hVarMlStyle);
        p(3, QStringLiteral("CTABLESTYLE"));
        p(350, m_hVarTableStyle);
        p(0, QStringLiteral("DICTIONARYVAR"));
        p(5, m_hVarMlStyle);
        reactors(m_hVarDict);
        p(100, QStringLiteral("DictionaryVariables"));
        pi(280, 0);
        p(1, encodeDxfText(m_doc.mleaderStyle(m_doc.currentMLeaderStyle()) ? m_doc.currentMLeaderStyle()
                                                                            : m_doc.mleaderStyles().front().name));
        p(0, QStringLiteral("DICTIONARYVAR"));
        p(5, m_hVarTableStyle);
        reactors(m_hVarDict);
        p(100, QStringLiteral("DictionaryVariables"));
        pi(280, 0);
        p(1, encodeDxfText(m_doc.tableStyle(m_doc.currentTableStyle()) ? m_doc.currentTableStyle()
                                                                        : m_doc.tableStyles().front().name));
        // Estilos de tabela.
        p(0, QStringLiteral("DICTIONARY"));
        p(5, m_hTableStyleDict);
        reactors(m_hRootDict);
        p(100, QStringLiteral("AcDbDictionary"));
        pi(281, 1);
        for (const TableStyle& st : m_doc.tableStyles()) {
            p(3, encodeDxfText(st.name));
            p(350, m_hTableStyle[st.name.toUpper()]);
        }
        for (const TableStyle& st : m_doc.tableStyles())
            writeTableStyle(st);

        auto layout = [&](const QString& handle, const QString& name, int order, const QString& blockRecord, bool model,
                          const LayoutDef& def) {
            // Configuração de página (PAGESETUP) gravada no LAYOUT, como o AutoCAD faz.
            const PlotSettings ps = model ? m_doc.plotSettings(0) : m_doc.plotSettings(def.id);
            p(0, QStringLiteral("LAYOUT"));
            p(5, handle);
            reactors(m_hLayoutDict);
            p(100, QStringLiteral("AcDbPlotSettings"));
            p(1, QString());
            p(2, ps.device == QLatin1String("PDF") ? QStringLiteral("DWG To PDF.pc3") : ps.device);
            // Papel em retrato; a rotação (73) diz se a folha está deitada.
            const bool landscape = ps.paperWidth > ps.paperHeight;
            const double pw = std::min(ps.paperWidth, ps.paperHeight), ph = std::max(ps.paperWidth, ps.paperHeight);
            p(4, QStringLiteral("ISO_full_bleed_%1_(%2_x_%3_MM)").arg(ps.paper, num(pw), num(ph)));
            p(6, QString());
            for (int c : {40, 41, 42, 43})
                p(c, model ? 0.0 : def.margin);
            p(44, pw);
            p(45, ph);
            p(46, ps.offsetX);
            p(47, ps.offsetY);
            const Box w = Box::fromCorners(ps.window1, ps.window2);
            const bool hasWindow = ps.area == PlotSettings::Area::Window && w.valid();
            p(48, hasWindow ? w.minX : 0.0);
            p(49, hasWindow ? w.minY : 0.0);
            p(140, hasWindow ? w.maxX : 0.0);
            p(141, hasWindow ? w.maxY : 0.0);
            const double unitMm = model ? 1000.0 : 1.0;
            p(142, 1.0);
            p(143, ps.fit ? 1.0 : ps.scaleDenominator / unitMm);
            int flags = 512 | (model ? 1024 : 0);
            if (ps.center)
                flags |= 4;
            if (ps.fit)
                flags |= 16;
            if (ps.usePenTable)
                flags |= 32;
            if (ps.lineweights)
                flags |= 128;
            pi(70, flags);
            pi(72, 1);
            pi(73, landscape ? 1 : 0);
            int type = 5;
            switch (ps.area) {
            case PlotSettings::Area::Display: type = 0; break;
            case PlotSettings::Area::Extents: type = 1; break;
            case PlotSettings::Area::Window: type = 4; break;
            case PlotSettings::Area::Layout: type = model ? 1 : 5; break;
            }
            pi(74, type);
            p(7, ps.penTable);
            pi(75, ps.fit ? 0 : 16);
            p(147, 1.0);
            p(148, 0.0);
            p(149, 0.0);
            p(100, QStringLiteral("AcDbLayout"));
            p(1, name);
            pi(70, 1);
            pi(71, order);
            p(10, 0.0);
            p(20, 0.0);
            p(11, def.paperWidth);
            p(21, def.paperHeight);
            pt(12, {0, 0});
            pt(14, {0, 0});
            pt(15, {def.paperWidth, def.paperHeight});
            p(146, 0.0);
            pt(13, {0, 0});
            pt(16, {1, 0});
            pt(17, {0, 1});
            pi(76, 0);
            p(330, blockRecord);
        };
        layout(m_hLayoutModel, QStringLiteral("Model"), 0, m_hBrModel, true, LayoutDef());
        for (size_t i = 0; i < m_papers.size(); ++i)
            layout(m_papers[i].layout, encodeDxfText(m_papers[i].def.name), int(i) + 1, m_papers[i].record, false,
                   m_papers[i].def);
        if (!m_hImageDef.empty()) {
            p(0, QStringLiteral("DICTIONARY"));
            p(5, m_hImageDict);
            p(330, m_hRootDict);
            p(100, QStringLiteral("AcDbDictionary"));
            pi(281, 1);
            std::set<QString> names;
            for (const auto& [path, handle] : m_hImageDef) {
                QString name = QFileInfo(path).completeBaseName();
                if (name.isEmpty())
                    name = QStringLiteral("image");
                QString unique = name;
                for (int k = 2; names.count(unique.toUpper()); ++k)
                    unique = name + QStringLiteral("_%1").arg(k);
                names.insert(unique.toUpper());
                p(3, encodeDxfText(unique));
                p(350, handle);
            }
            for (const auto& [path, handle] : m_hImageDef) {
                const QSize size = [&] {
                    const QImage* img = ImageEntity::loadImage(path);
                    return img ? img->size() : QSize(1, 1);
                }();
                p(0, QStringLiteral("IMAGEDEF"));
                p(5, handle);
                p(330, m_hImageDict);
                p(100, QStringLiteral("AcDbRasterImageDef"));
                pi(90, 0);
                p(1, encodeDxfText(QDir::toNativeSeparators(path)));
                p(10, double(size.width()));
                p(20, double(size.height()));
                p(11, 1.0);
                p(21, 1.0);
                pi(280, 1);
                pi(281, 0);
            }
        }
        if (!m_doc.layerStates().empty()) {
            // Estados de layer do InfoModel (o AutoCAD ignora este registro).
            p(0, QStringLiteral("XRECORD"));
            p(5, m_hLayerStates);
            p(330, m_hRootDict);
            p(100, QStringLiteral("AcDbXrecord"));
            pi(280, 1);
            p(1, kLayerStatesKey);
            // Em base64: as linhas do DXF perdem espaços nas pontas.
            const QString json = QString::fromLatin1(layerStatesJson(m_doc.layerStates()).toUtf8().toBase64());
            for (int i = 0; i < json.size(); i += 200)
                p(1, json.mid(i, 200));
        }
        if (!m_doc.layerFilters().empty()) {
            p(0, QStringLiteral("XRECORD"));
            p(5, m_hLayerFilters);
            p(330, m_hRootDict);
            p(100, QStringLiteral("AcDbXrecord"));
            pi(280, 1);
            p(1, kLayerFiltersKey);
            const QString json = QString::fromLatin1(layerFiltersJson(m_doc.layerFilters()).toUtf8().toBase64());
            for (int i = 0; i < json.size(); i += 200)
                p(1, json.mid(i, 200));
        }
        if (!m_doc.projectFolder().isEmpty()) {
            p(0, QStringLiteral("XRECORD"));
            p(5, m_hProject);
            p(330, m_hRootDict);
            p(100, QStringLiteral("AcDbXrecord"));
            pi(280, 1);
            p(1, kProjectKey);
            p(1, QString::fromLatin1(m_doc.projectFolder().toUtf8().toBase64()));
        }
        if (!m_doc.coordSystem().isEmpty()) {
            p(0, QStringLiteral("XRECORD"));
            p(5, m_hCoordSys);
            p(330, m_hRootDict);
            p(100, QStringLiteral("AcDbXrecord"));
            pi(280, 1);
            p(1, kCoordSysKey);
            p(1, QString::fromLatin1(m_doc.coordSystem().toUtf8().toBase64()));
            pi(70, m_doc.geoMap()); // GEOMAP (mapa de fundo)
        }
        if (!m_doc.constraints().empty() || !m_doc.userParams().empty()) {
            p(0, QStringLiteral("XRECORD"));
            p(5, m_hConstraints);
            p(330, m_hRootDict);
            p(100, QStringLiteral("AcDbXrecord"));
            pi(280, 1);
            p(1, kConstraintsKey);
            const QString json = gc::toJson(m_doc.constraints(), m_doc.userParams(), [&](quint64 id) {
                const EntityPtr e = m_doc.entity(id);
                const auto it = e ? m_fixedHandle.find(e.get()) : m_fixedHandle.end();
                return it == m_fixedHandle.end() ? QString() : it->second;
            });
            const QString b64 = QString::fromLatin1(json.toUtf8().toBase64());
            for (int i = 0; i < b64.size(); i += 200)
                p(1, b64.mid(i, 200));
        }
        if (!m_ownSolids.empty()) {
            p(0, QStringLiteral("XRECORD"));
            p(5, m_hSolids);
            p(330, m_hRootDict);
            p(100, QStringLiteral("AcDbXrecord"));
            pi(280, 1);
            p(1, kSolidsKey);
            for (const ModelerEntity* s : m_ownSolids) {
                p(1, QStringLiteral("H:") + m_fixedHandle[s]);
                const QString b64 = QString::fromLatin1(solid3d::currentBrep(*s).toBase64());
                for (int i = 0; i < b64.size(); i += 250)
                    p(1, b64.mid(i, 250));
            }
        }
        writeXclipObjects();
        p(0, QStringLiteral("ENDSEC"));
    }

    const Document& m_doc;
    QString* m_out = nullptr;
    quint64 m_next = 0x20;
    std::vector<LinetypeDef> m_linetypes;
    QString m_hVportTable, m_hVport, m_hLtypeTable, m_hLayerTable, m_hStyleTable, m_hStyle, m_hViewTable,
        m_hUcsTable, m_hAppidTable, m_hAppid, m_hDimTable, m_hDim, m_hBrTable, m_hBrModel, m_hBrPaper,
        m_hRootDict, m_hGroupDict, m_hPlotDict, m_hPlaceholder, m_hLayoutDict, m_hLayoutModel, m_hLayoutPaper;
    std::map<QString, QString> m_hBlockRecord;
    QString m_hAppidDyn, m_hAppidTransp, m_hLayerStates, m_hLayerFilters, m_hCoordSys, m_hConstraints, m_hSolids, m_hProject;
    std::vector<const ModelerEntity*> m_ownSolids;
    std::map<const Entity*, QString> m_fixedHandle;               // handle reservado
    std::map<const Entity*, std::vector<QString>> m_reactors;      // contorno -> hachuras
    std::map<const Entity*, std::vector<const Entity*>> m_hatchSources; // hachura -> contorno
    std::map<QString, QString> m_hTextStyle;
    std::map<QString, QString> m_hImageDef; // arquivo -> handle do IMAGEDEF
    QString m_hImageDict;
    std::vector<std::pair<BlockDefPtr, QString>> m_anon; // *U dos blocos dinâmicos mudados
    std::map<const Entity*, size_t> m_anonOf;
    std::map<QString, QString> m_hDimStyle;    // estilo de cota (maiúsculas) -> handle
    std::map<QString, QString> m_hMlStyle;     // estilo de multileader (maiúsculas) -> handle
    std::map<QString, QString> m_hTableStyle;  // estilo de tabela (maiúsculas) -> handle
    QString m_hTableStyleDict, m_hVarTableStyle;
    QString m_hMlStyleDict, m_hVarDict, m_hVarMlStyle, m_hLtByBlock;
    std::map<QString, QString> m_hArrowRecord; // bloco da seta -> handle do BLOCK_RECORD
    std::vector<PaperSpace> m_papers;

    // XDATA do AppRoads: o texto em pedaços (código 1000 tem limite de tamanho).
    void xdata(const QString& text)
    {
        m_xdataWritten = true;
        p(1001, kDynApp);
        for (int i = 0; i < text.size(); i += 200)
            p(1000, encodeDxfText(text.mid(i, 200)));
    }
    bool m_paper = false; // escrevendo objetos de folha (código 67 = 1)
};

} // namespace

// =====================================================================

bool readDxfData(const QByteArray& data, DxfDrawing& out, QString* error)
{
    if (data.startsWith("AutoCAD Binary DXF")) {
        if (error)
            *error = QObject::tr("Binary DXF is not supported yet. Save it as ASCII DXF in the program that made it.");
        return false;
    }
    // Versão 2007 ou mais nova: UTF-8; antes: página de código do Windows.
    const bool utf8 = [&] {
        const int i = data.indexOf("$ACADVER");
        if (i < 0)
            return false;
        const int j = data.indexOf("AC", i + 8);
        return j > 0 && data.mid(j, 6) >= QByteArray("AC1021");
    }();
    const QString text = utf8 ? QString::fromUtf8(data) : QString::fromLatin1(data);
    const QStringList lines = text.split(QLatin1Char('\n'));
    std::vector<Group> groups;
    groups.reserve(size_t(lines.size() / 2));
    for (qsizetype i = 0; i + 1 < lines.size(); i += 2) {
        bool ok = false;
        const int code = lines[i].trimmed().toInt(&ok);
        if (!ok) {
            if (error)
                *error = QObject::tr("This is not a valid DXF file (line %1).").arg(i + 1);
            return false;
        }
        QString value = lines[i + 1];
        if (value.endsWith(QLatin1Char('\r')))
            value.chop(1);
        groups.emplace_back(code, value);
    }
    DxfReader reader(std::move(groups));
    if (!reader.run(out, error))
        return false;
    landxml::regroup(out.entities, out.tables.civil);
    return true;
}

bool readDxfFile(const QString& path, DxfDrawing& out, QString* error)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (error)
            *error = f.errorString();
        return false;
    }
    if (!readDxfData(f.readAll(), out, error))
        return false;
    xref::resolveAll(out, path);
    // Imagens: caminho relativo ao DXF, ou o arquivo na mesma pasta do DXF.
    const QDir dir = QFileInfo(path).absoluteDir();
    for (EntityPtr& e : out.entities) {
        if (e->type() != EntityType::Image)
            continue;
        const auto& img = static_cast<const ImageEntity&>(*e);
        if (img.path.isEmpty() || QFileInfo::exists(img.path))
            continue;
        QString found;
        const QString rel = QDir::cleanPath(dir.filePath(img.path));
        if (QFileInfo(img.path).isRelative() && QFileInfo::exists(rel))
            found = rel;
        else if (const QString same = dir.filePath(QFileInfo(QString(img.path).replace(QLatin1Char('\\'), QLatin1Char('/'))).fileName());
                 QFileInfo::exists(same))
            found = same;
        if (!found.isEmpty()) {
            auto copy = std::static_pointer_cast<ImageEntity>(img.clone());
            copy->path = found;
            e = copy;
        }
    }
    return true;
}

QString dxfVersionLabel(DxfVersion v)
{
    switch (v) {
    case DxfVersion::R2018: return QObject::tr("AutoCAD 2018 DXF");
    case DxfVersion::R2013: return QObject::tr("AutoCAD 2013 DXF");
    case DxfVersion::R2010: return QObject::tr("AutoCAD 2010 DXF");
    case DxfVersion::R2007: return QObject::tr("AutoCAD 2007 DXF");
    case DxfVersion::R2004: return QObject::tr("AutoCAD 2004 DXF");
    case DxfVersion::R2000: return QObject::tr("AutoCAD 2000 DXF");
    case DxfVersion::R12: return QObject::tr("AutoCAD R12/LT2 DXF");
    }
    return {};
}

QString dxfVersionCode(DxfVersion v)
{
    switch (v) {
    case DxfVersion::R2018: return QStringLiteral("AC1032");
    case DxfVersion::R2013: return QStringLiteral("AC1027");
    case DxfVersion::R2010: return QStringLiteral("AC1024");
    case DxfVersion::R2007: return QStringLiteral("AC1021");
    case DxfVersion::R2004: return QStringLiteral("AC1018");
    case DxfVersion::R2000: return QStringLiteral("AC1015");
    case DxfVersion::R12: return QStringLiteral("AC1009");
    }
    return QStringLiteral("AC1032");
}

std::vector<DxfVersion> dxfVersions()
{
    return {DxfVersion::R2018, DxfVersion::R2013, DxfVersion::R2010, DxfVersion::R2007,
            DxfVersion::R2004, DxfVersion::R2000, DxfVersion::R12};
}

DxfVersion dxfDefaultVersion()
{
    const QString code = QSettings().value(QStringLiteral("options/saveVersion"), QStringLiteral("AC1032")).toString();
    for (DxfVersion v : dxfVersions())
        if (dxfVersionCode(v) == code)
            return v;
    return DxfVersion::R2018;
}

void setDxfDefaultVersion(DxfVersion v)
{
    QSettings().setValue(QStringLiteral("options/saveVersion"), dxfVersionCode(v));
}

QByteArray writeDxfData(const Document& doc, DxfVersion version)
{
    if (version == DxfVersion::R12)
        return writeDxfR12(doc);
    DxfWriter writer(doc, version);
    return writer.run();
}

void setDxfCulvertSolids(bool on) { t_culvertSolids = on; }

bool writeDxfFile(const QString& path, const Document& doc, QString* error)
{
    return writeDxfFile(path, doc, error, dxfDefaultVersion());
}

bool writeDxfFile(const QString& path, const Document& doc, QString* error, DxfVersion version)
{
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) {
        if (error)
            *error = f.errorString();
        return false;
    }
    QByteArray data = writeDxfData(doc, version);
    data.replace("\n", "\r\n");
    f.write(data);
    if (!f.commit()) {
        if (error)
            *error = f.errorString();
        return false;
    }
    return true;
}

bool writeEntitiesDxfFile(const QString& path, const Document& source, const std::vector<EntityPtr>& entities,
                          QString* error)
{
    DocTables tables;
    tables.layers = source.layers();
    tables.blocks = source.blocks();
    tables.currentLayer = QStringLiteral("0");
    std::vector<EntityPtr> copies;
    for (const EntityPtr& e : entities) {
        std::shared_ptr<Entity> c = e->clone();
        c->space = 0;
        copies.push_back(c);
    }
    Document doc;
    doc.load(tables, copies, source.linetypeScale());
    doc.purge(); // só o que os objetos usam
    return writeDxfFile(path, doc, error);
}
