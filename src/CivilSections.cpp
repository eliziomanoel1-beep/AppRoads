// Sample lines e vistas de seção. Veja CivilSections.h.
#include "CivilSections.h"

#include "CivilDesign.h"
#include "CivilEntity.h"
#include "CivilStyles.h"
#include "LandXml.h"

#include <QCoreApplication>
#include <QDomDocument>

#include <algorithm>
#include <cmath>
#include <memory>

namespace sections {

namespace {
QString n6(double v) { return QString::number(v, 'g', 15); }
double num(const QDomElement& e, const char* k, double def)
{
    bool ok = false;
    const double v = e.attribute(QLatin1String(k)).toDouble(&ok);
    return ok ? v : def;
}
const QString kTag = QStringLiteral("InfoModelSampleLines");
const QString kLayerLines = QStringLiteral("IM-ROAD-SAMP");
const QString kLayerViews = QStringLiteral("IM-ROAD-SECT-GRID");

double niceStep(double range, int lines)
{
    static const double steps[] = {0.1, 0.2, 0.25, 0.5, 1, 2, 2.5, 5, 10, 20, 25, 50, 100, 200, 500, 1000};
    for (double s : steps)
        if (range / s <= std::max(1, lines))
            return s;
    return 1000;
}
} // namespace

QString groupFile(const QString& name) { return civildesign::fileName(QStringLiteral("Sample Lines"), name); }

bool isGroup(const QByteArray& xml) { return xml.left(8192).contains("<InfoModelSampleLines"); }

QByteArray toXml(const Group& g)
{
    QDomDocument doc;
    doc.setContent(civildesign::emptyItem(kTag, g.name));
    QDomElement col = doc.documentElement().firstChildElement(kTag);
    col.setAttribute(QStringLiteral("alignment"), g.alignmentFile);
    col.setAttribute(QStringLiteral("placed"), g.placed ? 1 : 0);
    col.setAttribute(QStringLiteral("x"), n6(g.origin.x));
    col.setAttribute(QStringLiteral("y"), n6(g.origin.y));
    col.setAttribute(QStringLiteral("columns"), g.columns);
    col.setAttribute(QStringLiteral("vexag"), n6(g.vexag));
    col.setAttribute(QStringLiteral("gap"), n6(g.gap));
    col.setAttribute(QStringLiteral("margin"), n6(g.margin));
    if (!g.viewStyle.isEmpty())
        col.setAttribute(QStringLiteral("viewStyle"), g.viewStyle);
    for (const QString& s : g.surfaceFiles) {
        QDomElement e = doc.createElement(QStringLiteral("Surface"));
        e.setAttribute(QStringLiteral("file"), s);
        col.appendChild(e);
    }
    for (const SampleLine& l : g.lines) {
        QDomElement e = doc.createElement(QStringLiteral("SampleLine"));
        e.setAttribute(QStringLiteral("name"), l.name);
        e.setAttribute(QStringLiteral("station"), n6(l.station));
        e.setAttribute(QStringLiteral("left"), n6(l.left));
        e.setAttribute(QStringLiteral("right"), n6(l.right));
        if (l.hasView) {
            e.setAttribute(QStringLiteral("viewX"), n6(l.view.x));
            e.setAttribute(QStringLiteral("viewY"), n6(l.view.y));
        }
        col.appendChild(e);
    }
    return doc.toByteArray(1);
}

bool fromXml(const QByteArray& xml, Group& g)
{
    QDomDocument doc;
    if (!doc.setContent(xml))
        return false;
    const QDomElement col = doc.documentElement().firstChildElement(kTag);
    if (col.isNull())
        return false;
    g = Group();
    g.name = col.attribute(QStringLiteral("name"));
    g.alignmentFile = col.attribute(QStringLiteral("alignment"));
    g.placed = col.attribute(QStringLiteral("placed")) == QLatin1String("1");
    g.origin = {num(col, "x", 0), num(col, "y", 0)};
    g.columns = std::max(1, col.attribute(QStringLiteral("columns"), QStringLiteral("5")).toInt());
    g.vexag = std::max(0.1, num(col, "vexag", 1));
    g.gap = std::max(0.0, num(col, "gap", 10));
    g.margin = std::max(0.0, num(col, "margin", 2));
    g.viewStyle = col.attribute(QStringLiteral("viewStyle"));
    for (QDomElement e = col.firstChildElement(QStringLiteral("Surface")); !e.isNull(); e = e.nextSiblingElement(QStringLiteral("Surface")))
        g.surfaceFiles << e.attribute(QStringLiteral("file"));
    for (QDomElement e = col.firstChildElement(QStringLiteral("SampleLine")); !e.isNull(); e = e.nextSiblingElement(QStringLiteral("SampleLine"))) {
        SampleLine l;
        l.name = e.attribute(QStringLiteral("name"));
        l.station = num(e, "station", 0);
        l.left = std::max(0.0, num(e, "left", 20));
        l.right = std::max(0.0, num(e, "right", 20));
        l.hasView = e.hasAttribute(QStringLiteral("viewX"));
        l.view = {num(e, "viewX", 0), num(e, "viewY", 0)};
        g.lines.push_back(l);
    }
    return true;
}

std::vector<SampleLine> stationLines(double from, double to, double increment, double left, double right, bool ends)
{
    std::vector<SampleLine> out;
    if (to < from)
        std::swap(from, to);
    auto add = [&](double s) {
        for (const SampleLine& l : out)
            if (std::abs(l.station - s) < 1e-4)
                return;
        out.push_back({civildesign::stationText(s), s, left, right, false, {}});
    };
    if (ends)
        add(from);
    if (increment > 1e-6) {
        const double first = std::ceil(from / increment - 1e-9) * increment;
        for (double s = first; s <= to + 1e-6 && out.size() < 100000; s += increment)
            add(s);
    }
    if (ends)
        add(to);
    sortLines(out);
    return out;
}

void sortLines(std::vector<SampleLine>& lines)
{
    std::stable_sort(lines.begin(), lines.end(), [](const SampleLine& a, const SampleLine& b) { return a.station < b.station; });
}

bool lineEnds(const landxml::Path& path, const SampleLine& line, WorldPoint& a, WorldPoint& b)
{
    WorldPoint c;
    double dir = 0;
    if (!path.at(line.station, c, dir))
        return false;
    // Direita = sentido horário a partir da direção das estacas.
    const WorldPoint r{std::sin(dir), -std::cos(dir)};
    a = {c.x - r.x * line.left, c.y - r.y * line.left};
    b = {c.x + r.x * line.right, c.y + r.y * line.right};
    return true;
}

std::vector<Section> sample(const WorldPoint& a, const WorldPoint& b, double offset0, const std::vector<std::pair<QString, QByteArray>>& surfaces)
{
    std::vector<Section> out;
    const double L = std::hypot(b.x - a.x, b.y - a.y);
    if (L <= 1e-9)
        return out;
    const int n = std::clamp(int(std::ceil(L / 0.25)), 2, 4000);
    for (const auto& [name, xml] : surfaces) {
        landxml::Tin tin;
        if (!landxml::tin(xml, tin))
            continue;
        Section s;
        s.surface = name.isEmpty() ? tin.name : name;
        for (int i = 0; i <= n; ++i) {
            const double u = double(i) / n;
            double z = 0;
            if (tin.elevation(a.x + (b.x - a.x) * u, a.y + (b.y - a.y) * u, z))
                s.pts.push_back({offset0 + L * u, z});
            else if (!s.pts.empty() && !std::isnan(s.pts.back().second))
                s.pts.push_back({offset0 + L * u, std::nan("")}); // falha: quebra a linha
        }
        // Tira pontos alinhados (mesma rampa) para não pesar o desenho.
        std::vector<std::pair<double, double>> slim;
        for (const auto& p : s.pts) {
            if (slim.size() >= 2 && !std::isnan(p.second) && !std::isnan(slim.back().second) && !std::isnan(slim[slim.size() - 2].second)) {
                const auto& p0 = slim[slim.size() - 2];
                const auto& p1 = slim.back();
                const double g0 = (p1.second - p0.second) / std::max(1e-9, p1.first - p0.first);
                const double g1 = (p.second - p1.second) / std::max(1e-9, p.first - p1.first);
                if (std::abs(g0 - g1) < 1e-6) {
                    slim.back() = p;
                    continue;
                }
            }
            slim.push_back(p);
        }
        s.pts = std::move(slim);
        if (!s.pts.empty())
            out.push_back(std::move(s));
    }
    return out;
}

void viewRange(ViewData& v, double margin)
{
    double lo = 1e300, hi = -1e300;
    for (const Section& s : v.sections)
        for (const auto& [o, z] : s.pts)
            if (!std::isnan(z)) {
                lo = std::min(lo, z);
                hi = std::max(hi, z);
            }
    if (v.hasGrade) {
        lo = std::min(lo, v.grade);
        hi = std::max(hi, v.grade);
    }
    if (lo > hi) {
        lo = 0;
        hi = 10;
    }
    lo -= margin;
    hi += margin;
    const double dz = niceStep(hi - lo, 6);
    v.z0 = std::floor(lo / dz) * dz;
    v.z1 = std::max(std::ceil(hi / dz) * dz, v.z0 + dz);
}

double viewHeight(const ViewData& v) { return (v.z1 - v.z0) * v.vexag; }

std::vector<EntityPtr> viewEntities(const ViewData& v, const WorldPoint& corner, const std::map<QString, QByteArray>* civil, const QString& styleName)
{
    std::vector<EntityPtr> out;
    const civilstyle::Style st = civilstyle::find(civil, QStringLiteral("SectionView"), styleName);
    auto on = [&](std::shared_ptr<Entity> e, const char* key) {
        if (auto p = civilstyle::apply(std::move(e), st, QString::fromLatin1(key)))
            out.push_back(p);
    };
    auto ls = [&](const char* slot) { return civilstyle::labelStyle(civil, st, QString::fromLatin1(slot)); };
    const civilstyle::Style lOff = ls("offset"), lElev = ls("elevation"), lTitle = ls("title"), lGrade = ls("grade");
    auto label = [&](const civilstyle::Style& l, const WorldPoint& at, double angle, const QString& t, double autoH) {
        if (auto e = civilstyle::labelEntity(l, at, angle, t, autoH))
            out.push_back(e);
    };
    auto P = [&](double off, double z) { return WorldPoint{corner.x + off + v.left, corner.y + (z - v.z0) * v.vexag}; };
    const double width = v.left + v.right, height = viewHeight(v);
    const double hWanted = st.param(QStringLiteral("textHeight"));
    const double h = hWanted > 0 ? hWanted : std::clamp(std::min(width, height) / 25.0, 0.4, 3.0);
    on(std::make_shared<PolylineEntity>(std::vector<WorldPoint>{P(-v.left, v.z0), P(v.right, v.z0), P(v.right, v.z1), P(-v.left, v.z1)}, true),
       "frame");
    const double dOff = niceStep(width, int(st.param(QStringLiteral("maxVerticalLines"))));
    for (double o = std::ceil(-v.left / dOff - 1e-9) * dOff; o <= v.right + 1e-9; o += dOff) {
        on(std::make_shared<LineEntity>(P(o, v.z0), P(o, v.z1)), "grid");
        const QString t = civilstyle::labelText(lOff, {{QStringLiteral("Offset"), QVariant(std::abs(o))}});
        auto e = civilstyle::labelEntity(lOff, P(o, v.z0) + WorldPoint{0, -h * 1.6}, 0, t, h);
        if (e) { // centrado na linha
            if (auto* te = dynamic_cast<TextEntity*>(e.get()))
                te->position.x -= te->width() / 2;
            out.push_back(e);
        }
    }
    const double dz = niceStep(v.z1 - v.z0, int(st.param(QStringLiteral("maxHorizontalLines"))));
    for (double z = std::ceil(v.z0 / dz - 1e-9) * dz; z <= v.z1 + 1e-9; z += dz) {
        on(std::make_shared<LineEntity>(P(-v.left, z), P(v.right, z)), "grid");
        const QString t = civilstyle::labelText(lElev, {{QStringLiteral("Elevation"), QVariant(z)}});
        if (auto e = civilstyle::labelEntity(lElev, P(-v.left, z) + WorldPoint{-h * 0.6, -h * 0.5}, 0, t, h)) {
            if (auto* te = dynamic_cast<TextEntity*>(e.get()))
                te->position.x -= te->width();
            out.push_back(e);
        }
        label(lElev, P(v.right, z) + WorldPoint{h * 0.6, -h * 0.5}, 0, t, h);
    }
    on(std::make_shared<LineEntity>(P(0, v.z0), P(0, v.z1)), "centerline");
    if (auto e = civilstyle::labelEntity(lTitle, P(0, v.z1) + WorldPoint{0, h * 0.8}, 0,
                                         civilstyle::labelText(lTitle, {{QStringLiteral("Station"), v.title}, {QStringLiteral("Name"), v.title}}), h * 1.4)) {
        if (auto* te = dynamic_cast<TextEntity*>(e.get()))
            te->position.x -= te->width() / 2;
        out.push_back(e);
    }
    // Terrenos: no estilo de cada superfície (componente da direção Section).
    for (const Section& s : v.sections) {
        civilstyle::Style sst = civilstyle::standard(QStringLiteral("Surface"));
        if (civil) {
            const auto it = civil->find(civildesign::fileName(QStringLiteral("Surface"), s.surface));
            if (it != civil->end())
                sst = civilstyle::find(civil, QStringLiteral("Surface"), civilstyle::objectStyle(it->second).style);
        }
        std::vector<WorldPoint> line;
        auto flush = [&] {
            if (line.size() >= 2)
                if (auto p = civilstyle::apply(std::make_shared<PolylineEntity>(line, false), sst, QStringLiteral("section.line")))
                    out.push_back(p);
            line.clear();
        };
        for (const auto& [o, z] : s.pts) {
            if (std::isnan(z)) {
                flush();
                continue;
            }
            line.push_back(P(std::clamp(o, -v.left, v.right), std::clamp(z, v.z0, v.z1)));
        }
        flush();
    }
    if (v.hasGrade && v.grade >= v.z0 && v.grade <= v.z1) {
        const WorldPoint g = P(0, v.grade);
        const double r = h * 0.35;
        on(std::make_shared<PolylineEntity>(std::vector<WorldPoint>{{g.x - r, g.y + r * 1.6}, {g.x + r, g.y + r * 1.6}, g}, true), "grade");
        label(lGrade, g + WorldPoint{h * 0.8, h * 0.6}, 0, civilstyle::labelText(lGrade, {{QStringLiteral("Elevation"), QVariant(v.grade)}}), h);
    }
    return out;
}

namespace {
// Dados de todas as vistas do grupo e a posição de cada uma.
std::vector<std::pair<WorldPoint, ViewData>> layout(const Group& g, const std::map<QString, QByteArray>& civil, const landxml::Path* path)
{
    std::vector<std::pair<WorldPoint, ViewData>> out;
    if (!path)
        return out;
    std::vector<std::pair<QString, QByteArray>> surfaces;
    for (const QString& f : g.surfaceFiles) {
        const auto it = civil.find(f);
        if (it != civil.end()) {
            QString name;
            landxml::kindOf(it->second, &name);
            surfaces.push_back({name, it->second});
        }
    }
    std::vector<ViewData> data;
    for (const SampleLine& l : g.lines) {
        ViewData v;
        v.title = l.name.isEmpty() ? civildesign::stationText(l.station) : l.name;
        v.left = l.left;
        v.right = l.right;
        v.vexag = g.vexag;
        WorldPoint a, b;
        if (lineEnds(*path, l, a, b))
            v.sections = sample(a, b, -l.left, surfaces);
        if (path->hasGrade() && l.station >= path->staStart - 1e-6 && l.station <= path->staEnd() + 1e-6) {
            v.hasGrade = true;
            v.grade = path->grade(l.station);
        }
        viewRange(v, g.margin);
        data.push_back(std::move(v));
    }
    double cellW = 0, cellH = 0;
    for (const ViewData& v : data) {
        cellW = std::max(cellW, v.left + v.right);
        cellH = std::max(cellH, viewHeight(v));
    }
    const double textRoom = std::clamp(cellW / 25.0, 0.4, 3.0) * 6; // estacas embaixo e título em cima
    cellW += g.gap + textRoom;
    cellH += g.gap + textRoom;
    for (size_t i = 0; i < data.size(); ++i) {
        const SampleLine& l = g.lines[i];
        WorldPoint corner;
        if (l.hasView) {
            corner = l.view;
        } else if (g.placed) {
            const int col = int(i) % g.columns, row = int(i) / g.columns;
            corner = {g.origin.x + col * cellW, g.origin.y - (row + 1) * cellH + g.gap};
        } else {
            continue;
        }
        out.push_back({corner, data[i]});
    }
    return out;
}
} // namespace

std::vector<std::pair<WorldPoint, ViewData>> views(const Group& g, const std::map<QString, QByteArray>& civil)
{
    landxml::Path path;
    const auto it = civil.find(g.alignmentFile);
    if (it == civil.end() || !landxml::path(it->second, path))
        return {};
    return layout(g, civil, &path);
}

std::vector<EntityPtr> entities(const QString& file, const QByteArray& xml, const std::map<QString, QByteArray>* civil)
{
    std::vector<EntityPtr> out;
    Group g;
    if (!fromXml(xml, g) || !civil)
        return out;
    landxml::Path path;
    QString alignName = g.alignmentFile;
    const auto al = civil->find(g.alignmentFile);
    const bool hasPath = al != civil->end() && landxml::path(al->second, path);
    if (hasPath)
        alignName = path.name;
    // Linhas na planta: um objeto com todas as linhas do grupo.
    const civilstyle::Style st = civilstyle::styleFor(civil, QStringLiteral("SampleLine"), civilstyle::objectStyle(xml));
    const civilstyle::Style lName = civilstyle::labelStyle(civil, st, QStringLiteral("name"));
    auto c = std::make_shared<CivilEntity>();
    c->kind = CivilEntity::Kind::Other;
    c->name = g.name;
    c->file = file;
    c->props.layer = kLayerLines;
    c->xinfo = landxml::tag(file) + QLatin1Char('|') + g.name;
    if (hasPath) {
        for (const SampleLine& l : g.lines) {
            WorldPoint a, b;
            if (!lineEnds(path, l, a, b))
                continue;
            if (auto e = civilstyle::apply(std::make_shared<LineEntity>(a, b), st, QStringLiteral("line")))
                c->items.push_back(e);
            // Label na ponta de fora (direita), lido da esquerda para a direita: virado, vai na outra ponta.
            double ang = std::atan2(b.y - a.y, b.x - a.x);
            WorldPoint end = b;
            if (std::cos(ang) < -1e-9) {
                ang += kPi;
                end = a;
            }
            const QString t = civilstyle::labelText(lName, {{QStringLiteral("Name"), l.name},
                                                            {QStringLiteral("Station"), civildesign::stationText(l.station)},
                                                            {QStringLiteral("StationMeters"), QVariant(l.station)},
                                                            {QStringLiteral("Alignment"), alignName}});
            const double h = civilstyle::labelHeight(lName, 1.0);
            const WorldPoint d{std::cos(ang), std::sin(ang)}, nrm{-d.y, d.x};
            const WorldPoint at{end.x + d.x * h * 0.5 - nrm.x * h * 0.5, end.y + d.y * h * 0.5 - nrm.y * h * 0.5};
            if (auto e = civilstyle::labelEntity(lName, at, ang, t, 1.0)) {
                c->items.push_back(e);
            }
        }
    }
    const QString cat = QCoreApplication::translate("sections", "Sample Line Group");
    c->info.push_back({cat, QCoreApplication::translate("sections", "Name"), g.name});
    c->info.push_back({cat, QCoreApplication::translate("sections", "Alignment"), hasPath ? alignName : alignName + QCoreApplication::translate("sections", " (not found)")});
    c->info.push_back({cat, QCoreApplication::translate("sections", "Sample lines"), QString::number(g.lines.size())});
    QStringList surf;
    for (const QString& f : g.surfaceFiles) {
        const auto it = civil->find(f);
        QString n = f;
        if (it != civil->end())
            landxml::kindOf(it->second, &n);
        surf << n;
    }
    c->info.push_back({cat, QCoreApplication::translate("sections", "Sampled surfaces"), surf.join(QStringLiteral(", "))});
    if (!g.lines.empty()) {
        c->info.push_back({cat, QCoreApplication::translate("sections", "Start station"), civildesign::stationText(g.lines.front().station)});
        c->info.push_back({cat, QCoreApplication::translate("sections", "End station"), civildesign::stationText(g.lines.back().station)});
    }
    c->info.push_back({cat, QCoreApplication::translate("sections", "Style"), st.name});
    out.push_back(c);
    // Vistas de seção.
    if (!hasPath)
        return out;
    for (const auto& [corner, v] : layout(g, *civil, &path)) {
        auto view = std::make_shared<CivilEntity>();
        view->kind = CivilEntity::Kind::Other;
        view->name = g.name + QStringLiteral(" - ") + v.title;
        view->file = file;
        view->props.layer = kLayerViews;
        view->xinfo = landxml::tag(file) + QLatin1Char('|') + view->name;
        view->items = viewEntities(v, corner, civil, g.viewStyle);
        const QString vc = QCoreApplication::translate("sections", "Section View");
        view->info.push_back({vc, QCoreApplication::translate("sections", "Name"), view->name});
        view->info.push_back({vc, QCoreApplication::translate("sections", "Alignment"), alignName});
        view->info.push_back({vc, QCoreApplication::translate("sections", "Station"), v.title});
        view->info.push_back({vc, QCoreApplication::translate("sections", "Width left"), QString::number(v.left, 'f', 2)});
        view->info.push_back({vc, QCoreApplication::translate("sections", "Width right"), QString::number(v.right, 'f', 2)});
        view->info.push_back({vc, QCoreApplication::translate("sections", "Minimum elevation"), QString::number(v.z0, 'f', 2)});
        view->info.push_back({vc, QCoreApplication::translate("sections", "Maximum elevation"), QString::number(v.z1, 'f', 2)});
        if (v.hasGrade)
            view->info.push_back({vc, QCoreApplication::translate("sections", "Grade elevation"), QString::number(v.grade, 'f', 3)});
        for (const Section& s : v.sections) {
            double z = std::nan("");
            for (size_t i = 1; i < s.pts.size(); ++i)
                if (s.pts[i - 1].first <= 0 && s.pts[i].first >= 0 && !std::isnan(s.pts[i - 1].second) && !std::isnan(s.pts[i].second)) {
                    const double u = (0 - s.pts[i - 1].first) / std::max(1e-9, s.pts[i].first - s.pts[i - 1].first);
                    z = s.pts[i - 1].second + (s.pts[i].second - s.pts[i - 1].second) * u;
                }
            if (!std::isnan(z))
                view->info.push_back({vc, QCoreApplication::translate("sections", "Elevation on the centerline: %1").arg(s.surface), QString::number(z, 'f', 3)});
        }
        out.push_back(view);
    }
    return out;
}

} // namespace sections
