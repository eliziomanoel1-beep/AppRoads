#include "CivilAnnotations.h"

#include "CivilDesign.h"
#include "CivilEntity.h"
#include "CivilStyles.h"
#include "LandXml.h"
#include "SurfaceAnalysis.h"
#include "Table.h"

#include <QCoreApplication>
#include <QDomDocument>

#include <algorithm>
#include <cmath>

namespace annotations {

namespace {
constexpr double kPi = 3.14159265358979323846;
const QString kLabelsTag = QStringLiteral("InfoModelLabels");
const QString kTableTag = QStringLiteral("InfoModelTable");

QString tr(const char* s) { return QCoreApplication::translate("annotations", s); }
QString n6(double v) { return QString::number(v, 'f', 6); }
double num(const QDomElement& e, const char* a, double def)
{
    bool ok = false;
    const double v = e.attribute(QString::fromLatin1(a)).toDouble(&ok);
    return ok ? v : def;
}
QString fmt(double v, int d) { return QString::number(v, 'f', d); }

QString objectName(const std::map<QString, QByteArray>& civil, const QString& file)
{
    const auto it = civil.find(file);
    if (it == civil.end())
        return file;
    QString name;
    landxml::kindOf(it->second, &name);
    return name.isEmpty() ? file : name;
}

civilstyle::Style labelStyleOf(const std::map<QString, QByteArray>* civil, const Label& l)
{
    return civilstyle::find(civil, labelKindOf(l.type), l.style.isEmpty() ? civilstyle::kStandard : l.style);
}

// Texto na horizontal (legível): ângulo entre -90° e 90°.
double readable(double a)
{
    while (a > kPi / 2 + 1e-9)
        a -= kPi;
    while (a < -kPi / 2 - 1e-9)
        a += kPi;
    return a;
}

std::shared_ptr<CivilEntity> makeObject(const QString& file, const QString& key, const QString& name)
{
    auto c = std::make_shared<CivilEntity>();
    c->kind = CivilEntity::Kind::Other;
    c->name = name;
    c->file = file;
    c->xinfo = landxml::tag(file) + QLatin1Char('|') + key;
    return c;
}

// Um rótulo: as partes (marca, seta, linha de chamada e o texto) e o que mostra nas propriedades.
void buildLabel(const Label& l, const std::map<QString, QByteArray>* civil, CivilEntity& c)
{
    const civilstyle::Style st = labelStyleOf(civil, l);
    const auto it = civil ? civil->find(l.ref) : decltype(civil->end()){};
    if (!civil || it == civil->end())
        return;
    const QString objName = objectName(*civil, l.ref);
    const double h = civilstyle::labelHeight(st, 1.0);
    auto mark = [&](std::shared_ptr<Entity> e) {
        if (!e)
            return;
        // A marca segue o componente do texto (layer, cor).
        if (auto x = civilstyle::apply(std::move(e), st, QStringLiteral("text")))
            c.items.push_back(x);
    };
    auto text = [&](const WorldPoint& at, double ang, const civilstyle::FieldValues& values) {
        const QString t = civilstyle::labelText(st, values);
        if (auto e = civilstyle::labelEntity(st, at, ang, t, 1.0))
            c.items.push_back(e);
        c.info.push_back({tr("Label"), tr("Text"), t});
    };
    c.info.push_back({tr("Label"), tr("Type"), labelTypeName(l.type)});
    c.info.push_back({tr("Label"), tr("Object"), objName});
    if (l.type == QLatin1String("SurfaceSpot") || l.type == QLatin1String("SurfaceSlope")) {
        landxml::Tin tin;
        double z = 0;
        if (!landxml::tin(it->second, tin) || !tin.elevation(l.at.x, l.at.y, z))
            return;
        if (l.type == QLatin1String("SurfaceSpot")) {
            const double s = h * 0.4;
            mark(std::make_shared<LineEntity>(WorldPoint{l.at.x - s, l.at.y - s}, WorldPoint{l.at.x + s, l.at.y + s}));
            mark(std::make_shared<LineEntity>(WorldPoint{l.at.x - s, l.at.y + s}, WorldPoint{l.at.x + s, l.at.y - s}));
            text({l.at.x + h * 0.6, l.at.y + h * 0.3}, 0,
                 {{QStringLiteral("Elevation"), QVariant(z)}, {QStringLiteral("Surface"), objName},
                  {QStringLiteral("Easting"), QVariant(l.at.x)}, {QStringLiteral("Northing"), QVariant(l.at.y)}});
            return;
        }
        // Declividade pela diferença de cotas em volta do ponto (o plano do triângulo).
        const double d = 0.05;
        double zx1 = z, zx0 = z, zy1 = z, zy0 = z;
        tin.elevation(l.at.x + d, l.at.y, zx1);
        tin.elevation(l.at.x - d, l.at.y, zx0);
        tin.elevation(l.at.x, l.at.y + d, zy1);
        tin.elevation(l.at.x, l.at.y - d, zy0);
        const double gx = (zx1 - zx0) / (2 * d), gy = (zy1 - zy0) / (2 * d);
        const double g = std::hypot(gx, gy);
        const WorldPoint dn = g > 1e-12 ? WorldPoint{-gx / g, -gy / g} : WorldPoint{1, 0};
        const double L = h * 4;
        const WorldPoint tail{l.at.x - dn.x * L / 2, l.at.y - dn.y * L / 2}, tip{l.at.x + dn.x * L / 2, l.at.y + dn.y * L / 2};
        const WorldPoint nn{-dn.y, dn.x};
        const double hs = h * 0.6;
        mark(std::make_shared<PolylineEntity>(std::vector<WorldPoint>{tail, tip,
                                                                      {tip.x - dn.x * hs + nn.x * hs * 0.4, tip.y - dn.y * hs + nn.y * hs * 0.4}, tip,
                                                                      {tip.x - dn.x * hs - nn.x * hs * 0.4, tip.y - dn.y * hs - nn.y * hs * 0.4}},
                                              false));
        const double ang = readable(std::atan2(dn.y, dn.x));
        const WorldPoint up{-std::sin(ang), std::cos(ang)};
        text({l.at.x - std::cos(ang) * L * 0.3 + up.x * h * 0.4, l.at.y - std::sin(ang) * L * 0.3 + up.y * h * 0.4}, ang,
             {{QStringLiteral("Grade"), QVariant(g * 100)}, {QStringLiteral("Surface"), objName}, {QStringLiteral("Elevation"), QVariant(z)}});
        return;
    }
    civildesign::Alignment a;
    if (!civildesign::alignmentOf(it->second, a) || a.elems.empty())
        return;
    if (l.type == QLatin1String("StationOffset")) {
        double sta = 0, off = 0;
        if (!a.stationOffset(l.at, sta, off))
            return;
        WorldPoint foot;
        double dir = 0;
        if (a.pointAt(sta, foot, &dir))
            mark(std::make_shared<LineEntity>(foot, l.at));
        const double s = h * 0.3;
        mark(std::make_shared<CircleEntity>(l.at, s));
        text({l.at.x + h * 0.6, l.at.y + h * 0.3}, 0,
             {{QStringLiteral("Station"), civildesign::stationText(sta)},
              {QStringLiteral("StationMeters"), QVariant(sta)},
              {QStringLiteral("Offset"), QVariant(std::abs(off))},
              {QStringLiteral("Side"), off >= 0 ? tr("R") : tr("L")},
              {QStringLiteral("Alignment"), a.name},
              {QStringLiteral("Easting"), QVariant(l.at.x)},
              {QStringLiteral("Northing"), QVariant(l.at.y)}});
        return;
    }
    // Trecho mais perto do ponto.
    double sta = 0, off = 0;
    if (!a.stationOffset(l.at, sta, off))
        return;
    double s0 = a.staStart;
    size_t idx = 0;
    for (size_t i = 0; i < a.elems.size(); ++i) {
        const double len = a.elems[i].length();
        if (sta <= s0 + len + 1e-9 || i + 1 == a.elems.size()) {
            idx = i;
            break;
        }
        s0 += len;
    }
    const civildesign::Element& el = a.elems[idx];
    const double len = el.length(), mid = s0 + len / 2;
    WorldPoint p;
    double dir = 0;
    if (!a.pointAt(mid, p, &dir))
        return;
    const double ang = readable(dir);
    const WorldPoint up{-std::sin(ang), std::cos(ang)};
    civilstyle::FieldValues v = {{QStringLiteral("Length"), QVariant(len)},
                                 {QStringLiteral("StartStation"), civildesign::stationText(s0)},
                                 {QStringLiteral("EndStation"), civildesign::stationText(s0 + len)},
                                 {QStringLiteral("Alignment"), a.name},
                                 {QStringLiteral("SegmentType"), el.curve ? tr("Curve") : tr("Tangent")},
                                 {QStringLiteral("Number"), QString::number(idx + 1)}};
    if (el.curve) {
        v[QStringLiteral("Radius")] = QVariant(el.r);
        v[QStringLiteral("Delta")] = QString::number(el.sweep() * 180 / kPi, 'f', 4) + QStringLiteral("°");
    } else {
        v[QStringLiteral("Bearing")] = azimuthText(el.e.x - el.s.x, el.e.y - el.s.y);
    }
    text({p.x + up.x * h * 0.6, p.y + up.y * h * 0.6}, ang, v);
}

std::shared_ptr<CivilEntity> tableEntity(const QString& file, const Table& t, const std::map<QString, QByteArray>* civil)
{
    auto c = makeObject(file, t.name, t.name);
    const TableData d = civil ? tableData(t, *civil) : TableData{};
    c->info.push_back({tr("Table"), tr("Name"), t.name});
    c->info.push_back({tr("Table"), tr("Type"), tableTypeName(t.type)});
    c->info.push_back({tr("Table"), tr("Rows"), QString::number(d.rows.size())});
    if (d.header.isEmpty())
        return c;
    const civilstyle::Style st = civilstyle::find(civil, QStringLiteral("Table"), t.style.isEmpty() ? civilstyle::kStandard : t.style);
    const double h = std::max(0.1, st.param(QStringLiteral("textHeight")));
    const int perBlock = std::max(1, int(std::llround(st.param(QStringLiteral("maxRows")))));
    const bool hasColor = !d.colors.empty();
    const int cols = int(d.header.size()) + (hasColor ? 1 : 0);
    // Larguras das colunas pelo texto mais comprido (iguais em todos os blocos).
    std::vector<double> widths(size_t(cols), 0.0);
    std::vector<int> chars(size_t(cols), 1);
    for (int col = 0; col < int(d.header.size()); ++col)
        chars[size_t(col)] = int(d.header[col].size());
    if (hasColor)
        chars[size_t(cols - 1)] = 5;
    for (const QStringList& r : d.rows)
        for (int col = 0; col < int(d.header.size()) && col < int(r.size()); ++col)
            chars[size_t(col)] = std::max(chars[size_t(col)], int(r[col].size()));
    double total = 0;
    for (int col = 0; col < cols; ++col)
        total += widths[size_t(col)] = chars[size_t(col)] * h * 0.85 + h * 1.5;
    const double need = d.title.size() * h * 1.3 * 0.85 + h * 2;
    if (total < need)
        widths.back() += need - total, total = need;
    const double rowH = h * 2;
    // Tabela comprida: em blocos lado a lado (com o cabeçalho repetido), como no Civil 3D.
    const int blocks = std::max(1, int((d.rows.size() + size_t(perBlock) - 1) / size_t(perBlock)));
    for (int b = 0; b < blocks; ++b) {
        const size_t r0 = size_t(b) * size_t(perBlock), r1 = std::min(d.rows.size(), r0 + size_t(perBlock));
        const bool title = b == 0;
        const int head = title ? 2 : 1;
        auto tb = std::make_shared<TableEntity>(int(r1 - r0) + head, cols, 10.0, rowH);
        tb->style.suppressTitle = !title;
        tb->style.hMargin = h * 0.5;
        tb->style.vMargin = h * 0.4;
        tb->style.data.textHeight = h;
        tb->style.header.textHeight = h;
        tb->style.title.textHeight = h * 1.3;
        tb->style.data.alignment = 5;
        tb->colWidths = widths;
        tb->position = {t.at.x + b * (total + h * 3), t.at.y};
        if (title) {
            tb->merge(0, 0, 0, cols - 1);
            tb->cell(0, 0).text = d.title;
        }
        const int hr = head - 1;
        for (int col = 0; col < int(d.header.size()); ++col)
            tb->cell(hr, col).text = d.header[col];
        if (hasColor)
            tb->cell(hr, cols - 1).text = tr("Color");
        for (size_t r = r0; r < r1; ++r)
            for (int col = 0; col < int(d.header.size()) && col < int(d.rows[r].size()); ++col)
                tb->cell(int(r - r0) + head, col).text = d.rows[r][col];
        if (auto e = civilstyle::apply(tb, st, QStringLiteral("table")))
            c->items.push_back(e);
        if (!hasColor)
            continue;
        // Amostra da cor de cada faixa na última coluna.
        const double x0 = tb->position.x + total - widths.back();
        double y = t.at.y - (title ? tb->rowHeight(0) : 0) - tb->rowHeight(hr);
        for (size_t r = r0; r < r1; ++r) {
            const double rh = tb->rowHeight(int(r - r0) + head);
            if (r < d.colors.size() && d.colors[r] >= 0) {
                const double m = h * 0.3;
                std::vector<std::vector<WorldPoint>> loop = {
                    {{x0 + m, y - m}, {x0 + widths.back() - m, y - m}, {x0 + widths.back() - m, y - rh + m}, {x0 + m, y - rh + m}}};
                auto hatch = std::make_shared<HatchEntity>(std::move(loop), QStringLiteral("SOLID"), 1.0, 0.0);
                if (auto e = civilstyle::apply(hatch, st, QStringLiteral("table"))) {
                    e->props.color = Color::fromIndex(d.colors[r]);
                    c->items.push_back(e);
                }
            }
            y -= rh;
        }
    }
    return c;
}
} // namespace

QStringList labelTypes()
{
    return {QStringLiteral("SurfaceSpot"), QStringLiteral("SurfaceSlope"), QStringLiteral("StationOffset"), QStringLiteral("AlignmentSegment")};
}

QString labelTypeName(const QString& type)
{
    if (type == QLatin1String("SurfaceSpot"))
        return tr("Surface: spot elevation");
    if (type == QLatin1String("SurfaceSlope"))
        return tr("Surface: slope");
    if (type == QLatin1String("StationOffset"))
        return tr("Alignment: station and offset");
    if (type == QLatin1String("AlignmentSegment"))
        return tr("Alignment: segment (tangent or curve)");
    return type;
}

QString labelKindOf(const QString& type) { return QStringLiteral("Label.") + type; }

QString objectKindOf(const QString& type) { return type.startsWith(QLatin1String("Surface")) ? QStringLiteral("Surface") : QStringLiteral("Alignment"); }

QByteArray labelsXml(const std::vector<Label>& labels)
{
    QDomDocument doc;
    doc.setContent(civildesign::emptyItem(kLabelsTag, QStringLiteral("Labels")));
    QDomElement col = doc.documentElement().firstChildElement(kLabelsTag);
    for (const Label& l : labels) {
        QDomElement e = doc.createElement(QStringLiteral("Label"));
        e.setAttribute(QStringLiteral("type"), l.type);
        e.setAttribute(QStringLiteral("ref"), l.ref);
        if (!l.style.isEmpty())
            e.setAttribute(QStringLiteral("style"), l.style);
        e.setAttribute(QStringLiteral("x"), n6(l.at.x));
        e.setAttribute(QStringLiteral("y"), n6(l.at.y));
        col.appendChild(e);
    }
    return doc.toByteArray(1);
}

std::vector<Label> labelsOf(const QByteArray& xml)
{
    std::vector<Label> out;
    QDomDocument doc;
    if (!doc.setContent(xml))
        return out;
    const QDomElement col = doc.documentElement().firstChildElement(kLabelsTag);
    for (QDomElement e = col.firstChildElement(QStringLiteral("Label")); !e.isNull(); e = e.nextSiblingElement(QStringLiteral("Label")))
        out.push_back({e.attribute(QStringLiteral("type")), e.attribute(QStringLiteral("ref")), e.attribute(QStringLiteral("style")),
                       {num(e, "x", 0), num(e, "y", 0)}});
    return out;
}

bool isLabels(const QByteArray& xml) { return xml.left(4096).contains("<InfoModelLabels"); }

QStringList tableTypes()
{
    return {QStringLiteral("Points"), QStringLiteral("Parcels"), QStringLiteral("AlignmentSegments"), QStringLiteral("SurfaceElevations"),
            QStringLiteral("SurfaceSlopes")};
}

QString tableTypeName(const QString& type)
{
    if (type == QLatin1String("Points"))
        return tr("Points");
    if (type == QLatin1String("Parcels"))
        return tr("Parcel areas");
    if (type == QLatin1String("AlignmentSegments"))
        return tr("Alignment segments (tangents and curves)");
    if (type == QLatin1String("SurfaceElevations"))
        return tr("Surface elevation ranges");
    if (type == QLatin1String("SurfaceSlopes"))
        return tr("Surface slope ranges");
    return type;
}

QString tableObjectKind(const QString& type)
{
    if (type == QLatin1String("Points"))
        return QStringLiteral("Points");
    if (type == QLatin1String("Parcels"))
        return QStringLiteral("Parcels");
    if (type == QLatin1String("AlignmentSegments"))
        return QStringLiteral("Alignment");
    return QStringLiteral("Surface");
}

QString tableFile(const QString& name) { return QStringLiteral("Table - ") + name + QStringLiteral(".xml"); }

QByteArray tableXml(const Table& t)
{
    QDomDocument doc;
    doc.setContent(civildesign::emptyItem(kTableTag, t.name));
    QDomElement col = doc.documentElement().firstChildElement(kTableTag);
    col.setAttribute(QStringLiteral("type"), t.type);
    col.setAttribute(QStringLiteral("ref"), t.ref);
    if (!t.style.isEmpty())
        col.setAttribute(QStringLiteral("style"), t.style);
    col.setAttribute(QStringLiteral("x"), n6(t.at.x));
    col.setAttribute(QStringLiteral("y"), n6(t.at.y));
    return doc.toByteArray(1);
}

bool tableOf(const QByteArray& xml, Table& t)
{
    QDomDocument doc;
    if (!doc.setContent(xml))
        return false;
    const QDomElement col = doc.documentElement().firstChildElement(kTableTag);
    if (col.isNull())
        return false;
    t.name = col.attribute(QStringLiteral("name"));
    t.type = col.attribute(QStringLiteral("type"));
    t.ref = col.attribute(QStringLiteral("ref"));
    t.style = col.attribute(QStringLiteral("style"));
    t.at = {num(col, "x", 0), num(col, "y", 0)};
    return true;
}

bool isTable(const QByteArray& xml) { return xml.left(4096).contains("<InfoModelTable"); }

QString azimuthText(double dx, double dy)
{
    double az = std::atan2(dx, dy) * 180 / kPi;
    if (az < 0)
        az += 360;
    long long secs = std::llround(az * 3600);
    if (secs >= 360LL * 3600)
        secs -= 360LL * 3600;
    const long long d = secs / 3600, m = (secs / 60) % 60, s = secs % 60;
    return QStringLiteral("%1°%2'%3\"").arg(d).arg(m, 2, 10, QLatin1Char('0')).arg(s, 2, 10, QLatin1Char('0'));
}

TableData tableData(const Table& t, const std::map<QString, QByteArray>& civil)
{
    TableData d;
    const auto it = civil.find(t.ref);
    if (it == civil.end())
        return d;
    const QString objName = objectName(civil, t.ref);
    d.title = t.name.isEmpty() ? objName : t.name;
    if (t.type == QLatin1String("Points")) {
        d.header = {tr("Point"), tr("Northing"), tr("Easting"), tr("Elevation"), tr("Description")};
        for (const civildesign::CogoPoint& p : civildesign::pointsOf(it->second))
            d.rows.push_back({p.number, fmt(p.n, 3), fmt(p.e, 3), fmt(p.z, 3), p.desc});
    } else if (t.type == QLatin1String("Parcels")) {
        d.header = {tr("Parcel"), tr("Area (m²)"), tr("Area (ha)"), tr("Perimeter (m)")};
        double total = 0;
        for (const landxml::ParcelDef& p : landxml::parcelsOf(it->second, nullptr)) {
            d.rows.push_back({p.name, fmt(p.area(), 2), fmt(p.area() / 10000, 4), fmt(p.perimeter(), 2)});
            total += p.area();
        }
        d.rows.push_back({tr("Total"), fmt(total, 2), fmt(total / 10000, 4), QString()});
    } else if (t.type == QLatin1String("AlignmentSegments")) {
        civildesign::Alignment a;
        if (!civildesign::alignmentOf(it->second, a))
            return d;
        d.header = {tr("No."), tr("Type"), tr("Start"), tr("End"), tr("Length (m)"), tr("Radius (m)"), tr("Azimuth / Delta")};
        double s = a.staStart;
        int n = 0;
        for (const civildesign::Element& e : a.elems) {
            const double len = e.length();
            d.rows.push_back({QString::number(++n), e.curve ? tr("Curve") : tr("Tangent"), civildesign::stationText(s),
                              civildesign::stationText(s + len), fmt(len, 3), e.curve ? fmt(e.r, 3) : QString(),
                              e.curve ? QString::number(e.sweep() * 180 / kPi, 'f', 4) + QStringLiteral("°") + (e.cw ? tr(" R") : tr(" L"))
                                      : azimuthText(e.e.x - e.s.x, e.e.y - e.s.y)});
            s += len;
        }
    } else {
        // Faixas da análise de superfície: área (em planta) de cada faixa.
        const bool slopes = t.type == QLatin1String("SurfaceSlopes");
        landxml::Tin tin;
        if (!landxml::tin(it->second, tin))
            return d;
        std::vector<surfanalysis::V3> vs;
        double lo = 1e300, hi = -1e300;
        for (const auto& v : tin.v) {
            vs.push_back({v.x, v.y, v.z});
            lo = std::min(lo, v.z);
            hi = std::max(hi, v.z);
        }
        const surfanalysis::Analysis an = surfanalysis::read(it->second);
        std::vector<surfanalysis::Range> ranges = slopes ? an.slopes : an.elevations;
        if (ranges.empty())
            ranges = slopes ? surfanalysis::defaultSlopeRanges() : surfanalysis::equalRanges(lo, hi, 8, false);
        const std::vector<int> cls = surfanalysis::classify(vs, tin.t, ranges, slopes);
        std::vector<double> area(ranges.size(), 0.0);
        double total = 0;
        for (size_t i = 0; i < tin.t.size(); ++i) {
            const auto& a = vs[size_t(tin.t[i][0])];
            const auto& b = vs[size_t(tin.t[i][1])];
            const auto& c = vs[size_t(tin.t[i][2])];
            const double ar = std::abs((b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x)) / 2;
            total += ar;
            if (cls[i] >= 0)
                area[size_t(cls[i])] += ar;
        }
        d.header = {tr("No."), slopes ? tr("From (%)") : tr("From (m)"), slopes ? tr("To (%)") : tr("To (m)"), tr("Area (m²)"), tr("% of area")};
        for (size_t r = 0; r < ranges.size(); ++r) {
            d.rows.push_back({QString::number(r + 1), fmt(ranges[r].from, slopes ? 2 : 3), fmt(ranges[r].to, slopes ? 2 : 3), fmt(area[r], 2),
                              fmt(total > 0 ? area[r] / total * 100 : 0, 2)});
            d.colors.push_back(ranges[r].color);
        }
        if (d.title == objName)
            d.title = (slopes ? tr("Slopes - %1") : tr("Elevations - %1")).arg(objName);
    }
    return d;
}

std::vector<EntityPtr> entities(const QString& file, const QByteArray& xml, const std::map<QString, QByteArray>* civil)
{
    std::vector<EntityPtr> out;
    if (isTable(xml)) {
        Table t;
        if (tableOf(xml, t))
            out.push_back(tableEntity(file, t, civil));
        return out;
    }
    const std::vector<Label> labels = labelsOf(xml);
    for (size_t i = 0; i < labels.size(); ++i) {
        auto c = makeObject(file, QStringLiteral("L%1").arg(i + 1), labelTypeName(labels[i].type));
        buildLabel(labels[i], civil, *c);
        if (!c->items.empty())
            out.push_back(c);
    }
    return out;
}

bool dependsOn(const QByteArray& xml, const std::set<QString>& files)
{
    if (isTable(xml)) {
        Table t;
        return tableOf(xml, t) && files.count(t.ref);
    }
    if (!isLabels(xml))
        return false;
    for (const Label& l : labelsOf(xml))
        if (files.count(l.ref))
            return true;
    return false;
}

} // namespace annotations
