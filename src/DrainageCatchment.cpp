#include "DrainageCatchment.h"
#include "CivilEntity.h"
#include "Drainage.h"
#include "LandXml.h"

#include <QCoreApplication>
#include <QDomDocument>
#include <QDomElement>

#include <algorithm>
#include <cmath>
#include <limits>

namespace drainage {

namespace {
QString trc(const char* s) { return QCoreApplication::translate("drainage", s); }
QString num(double v, int d) { return QString::number(v, 'f', d); }

QString pointsText(const std::vector<WorldPoint>& pts, const std::vector<double>* z = nullptr)
{
    QStringList t;
    for (size_t i = 0; i < pts.size(); ++i)
        t << (z && i < z->size() ? QStringLiteral("%1 %2 %3").arg(num(pts[i].x, 4), num(pts[i].y, 4), num((*z)[i], 3))
                                 : QStringLiteral("%1 %2").arg(num(pts[i].x, 4), num(pts[i].y, 4)));
    return t.join(QLatin1Char(','));
}

void pointsFrom(const QString& text, std::vector<WorldPoint>& pts, std::vector<double>* z)
{
    for (const QString& p : text.split(QLatin1Char(','), Qt::SkipEmptyParts)) {
        const QStringList v = p.simplified().split(QLatin1Char(' '));
        if (v.size() < 2)
            continue;
        pts.push_back({v[0].toDouble(), v[1].toDouble()});
        if (z && v.size() >= 3)
            z->push_back(v[2].toDouble());
    }
    if (z && z->size() != pts.size())
        z->clear();
}

bool inside(const std::vector<WorldPoint>& poly, const WorldPoint& p)
{
    bool in = false;
    for (size_t i = 0, j = poly.size() - 1; i < poly.size(); j = i++) {
        const WorldPoint& a = poly[i];
        const WorldPoint& b = poly[j];
        if ((a.y > p.y) != (b.y > p.y) && p.x < (b.x - a.x) * (p.y - a.y) / (b.y - a.y) + a.x)
            in = !in;
    }
    return in;
}

double length(const std::vector<WorldPoint>& l)
{
    double s = 0;
    for (size_t i = 1; i < l.size(); ++i)
        s += std::hypot(l[i].x - l[i - 1].x, l[i].y - l[i - 1].y);
    return s;
}

std::shared_ptr<PolylineEntity> pl(const std::vector<WorldPoint>& pts, bool closed, const QString& layer)
{
    auto p = std::make_shared<PolylineEntity>(pts, closed);
    p->props.layer = layer;
    return p;
}
} // namespace

double CatchmentData::compactness() const { return area > 0 ? 0.28 * perimeter / std::sqrt(area) : 0; }
double CatchmentData::formFactor() const { return talwegLength > 0 ? area / (talwegLength * talwegLength) : 0; }
double CatchmentData::tcKirpich() const
{
    if (!hasDrop || drop() <= 0 || talwegLength <= 0)
        return 0;
    const double Lkm = talwegLength / 1000.0;
    return 57.0 * std::pow(Lkm * Lkm * Lkm / drop(), 0.385);
}

CatchmentData catchmentData(const Catchment& b, const landxml::Tin* tin)
{
    CatchmentData d;
    const auto& p = b.boundary;
    for (size_t i = 0, j = p.size() - 1; i < p.size(); j = i++) {
        d.area += p[j].x * p[i].y - p[i].x * p[j].y;
        d.perimeter += std::hypot(p[i].x - p[j].x, p[i].y - p[j].y);
    }
    d.area = std::abs(d.area) / 2;
    d.talwegLength = length(b.talweg);
    if (b.talweg.size() >= 2) {
        double z0 = 0, z1 = 0;
        bool ok = false;
        if (b.talwegZ.size() == b.talweg.size() && (b.talwegZ.front() != 0 || b.talwegZ.back() != 0)) {
            z0 = b.talwegZ.front();
            z1 = b.talwegZ.back();
            ok = true;
        } else if (tin && tin->elevation(b.talweg.front().x, b.talweg.front().y, z0) && tin->elevation(b.talweg.back().x, b.talweg.back().y, z1)) {
            ok = true;
        }
        if (ok) {
            d.zHigh = std::max(z0, z1);
            d.zLow = std::min(z0, z1);
            d.hasDrop = true;
        }
    }
    return d;
}

bool isCatchments(const QByteArray& xml) { return xml.contains("<InfoModelCatchments"); }

QString catchmentsFile(const CatchmentSet& s) { return QStringLiteral("Catchments - %1.xml").arg(s.name); }

QByteArray catchmentsToXml(const CatchmentSet& s)
{
    QDomDocument doc;
    doc.appendChild(doc.createProcessingInstruction(QStringLiteral("xml"), QStringLiteral("version=\"1.0\" encoding=\"UTF-8\"")));
    QDomElement root = doc.createElement(QStringLiteral("InfoModelCatchments"));
    root.setAttribute(QStringLiteral("name"), s.name);
    root.setAttribute(QStringLiteral("surfaceFile"), s.surfaceFile);
    doc.appendChild(root);
    for (const Catchment& b : s.basins) {
        QDomElement e = doc.createElement(QStringLiteral("Catchment"));
        e.setAttribute(QStringLiteral("name"), b.name);
        QDomElement bd = doc.createElement(QStringLiteral("Boundary"));
        bd.appendChild(doc.createTextNode(pointsText(b.boundary)));
        e.appendChild(bd);
        if (b.talweg.size() >= 2) {
            QDomElement t = doc.createElement(QStringLiteral("Talweg"));
            t.appendChild(doc.createTextNode(pointsText(b.talweg, b.talwegZ.size() == b.talweg.size() ? &b.talwegZ : nullptr)));
            e.appendChild(t);
        }
        for (const auto& [k, v] : b.attributes) {
            QDomElement a = doc.createElement(QStringLiteral("Attribute"));
            a.setAttribute(QStringLiteral("name"), k);
            a.setAttribute(QStringLiteral("value"), v);
            e.appendChild(a);
        }
        root.appendChild(e);
    }
    return doc.toByteArray(1);
}

bool catchmentsFromXml(const QByteArray& xml, CatchmentSet& s)
{
    QDomDocument doc;
    if (!doc.setContent(xml) || doc.documentElement().tagName() != QLatin1String("InfoModelCatchments"))
        return false;
    const QDomElement r = doc.documentElement();
    s = CatchmentSet();
    s.name = r.attribute(QStringLiteral("name"));
    s.surfaceFile = r.attribute(QStringLiteral("surfaceFile"));
    for (QDomElement e = r.firstChildElement(QStringLiteral("Catchment")); !e.isNull(); e = e.nextSiblingElement(QStringLiteral("Catchment"))) {
        Catchment b;
        b.name = e.attribute(QStringLiteral("name"));
        pointsFrom(e.firstChildElement(QStringLiteral("Boundary")).text(), b.boundary, nullptr);
        pointsFrom(e.firstChildElement(QStringLiteral("Talweg")).text(), b.talweg, &b.talwegZ);
        for (QDomElement a = e.firstChildElement(QStringLiteral("Attribute")); !a.isNull(); a = a.nextSiblingElement(QStringLiteral("Attribute")))
            b.attributes[a.attribute(QStringLiteral("name"))] = a.attribute(QStringLiteral("value"));
        if (b.boundary.size() >= 3)
            s.basins.push_back(std::move(b));
    }
    return true;
}

void assignTalwegs(std::vector<Catchment>& basins, const std::vector<std::vector<WorldPoint>>& talwegs,
                   const std::vector<std::vector<double>>& talwegZ)
{
    for (size_t t = 0; t < talwegs.size(); ++t) {
        const auto& line = talwegs[t];
        if (line.size() < 2)
            continue;
        Catchment* best = nullptr;
        size_t bestIn = 0;
        for (Catchment& b : basins) {
            size_t in = 0;
            for (const WorldPoint& p : line)
                in += inside(b.boundary, p);
            if (in > bestIn) {
                bestIn = in;
                best = &b;
            }
        }
        if (!best || bestIn * 2 < line.size() || length(line) <= length(best->talweg))
            continue;
        best->talweg = line;
        best->talwegZ = t < talwegZ.size() && talwegZ[t].size() == line.size() ? talwegZ[t] : std::vector<double>();
        // Termina no exutório (o ponto mais baixo), quando há cotas.
        if (best->talwegZ.size() == line.size() && best->talwegZ.front() < best->talwegZ.back()) {
            std::reverse(best->talweg.begin(), best->talweg.end());
            std::reverse(best->talwegZ.begin(), best->talwegZ.end());
        }
    }
}

// Sentido do talvegue para o desenho (setinha no exutório): cotas do arquivo, senão a superfície,
// senão a ponta mais perto do contorno da bacia (o exutório fica no contorno, a cabeceira por dentro).
static std::vector<WorldPoint> orientedTalweg(const Catchment& b, const landxml::Tin* tin)
{
    std::vector<WorldPoint> t = b.talweg;
    if (t.size() < 2)
        return t;
    double z0 = 0, z1 = 0;
    if (b.talwegZ.size() == t.size() && (b.talwegZ.front() != 0 || b.talwegZ.back() != 0)) {
        z0 = b.talwegZ.front();
        z1 = b.talwegZ.back();
    } else if (!(tin && tin->elevation(t.front().x, t.front().y, z0) && tin->elevation(t.back().x, t.back().y, z1))) {
        auto edgeDist = [&](const WorldPoint& p) {
            double best = 1e300;
            for (size_t i = 0, j = b.boundary.size() - 1; i < b.boundary.size(); j = i++) {
                const WorldPoint& a = b.boundary[j];
                const WorldPoint& c = b.boundary[i];
                const double dx = c.x - a.x, dy = c.y - a.y, l2 = dx * dx + dy * dy;
                const double u = l2 > 0 ? std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / l2, 0.0, 1.0) : 0.0;
                best = std::min(best, std::hypot(p.x - a.x - u * dx, p.y - a.y - u * dy));
            }
            return best;
        };
        if (b.boundary.size() >= 3 && edgeDist(t.front()) < edgeDist(t.back()))
            std::reverse(t.begin(), t.end());
        return t;
    }
    if (z0 < z1)
        std::reverse(t.begin(), t.end());
    return t;
}

std::vector<EntityPtr> catchmentEntities(const QString& file, const QByteArray& xml, const std::map<QString, QByteArray>* civil)
{
    std::vector<EntityPtr> out;
    CatchmentSet s;
    if (!catchmentsFromXml(xml, s))
        return out;
    const landxml::Tin* tin = nullptr;
    if (civil && !s.surfaceFile.isEmpty())
        if (const auto it = civil->find(s.surfaceFile); it != civil->end())
            tin = tinOf(it->first, it->second);
    const QString tag = landxml::tag(file);
    const QString cat = trc("Catchment");
    for (const Catchment& b : s.basins) {
        auto obj = std::make_shared<CivilEntity>();
        obj->kind = CivilEntity::Kind::Other;
        obj->name = b.name;
        obj->file = file;
        obj->props.layer = kLayerCatchment;
        obj->xinfo = tag + QLatin1Char('|') + b.name;
        obj->items.push_back(pl(b.boundary, true, kLayerCatchment));
        const CatchmentData d = catchmentData(b, tin);
        if (b.talweg.size() >= 2) {
            const std::vector<WorldPoint> tw = orientedTalweg(b, tin);
            obj->items.push_back(pl(tw, false, kLayerTalweg));
            // Setinha no exutório.
            const WorldPoint a = tw[tw.size() - 2], e = tw.back();
            const double ang = std::atan2(e.y - a.y, e.x - a.x), h = std::clamp(d.talwegLength / 60.0, 2.0, 25.0);
            obj->items.push_back(pl({{e.x - h * std::cos(ang - 0.4), e.y - h * std::sin(ang - 0.4)}, e,
                                     {e.x - h * std::cos(ang + 0.4), e.y - h * std::sin(ang + 0.4)}},
                                    false, kLayerTalweg));
        }
        // Rótulo no centro: nome, área e talvegue.
        double cx = 0, cy = 0;
        for (const WorldPoint& p : b.boundary) {
            cx += p.x;
            cy += p.y;
        }
        cx /= double(b.boundary.size());
        cy /= double(b.boundary.size());
        const double th = std::clamp(std::sqrt(d.area) / 40.0, 1.5, 30.0);
        const QStringList lines = {b.name, QStringLiteral("A = %1 km²").arg(num(d.area / 1e6, 3)),
                                   QStringLiteral("L = %1 km").arg(num(d.talwegLength / 1000.0, 3))};
        for (int i = 0; i < lines.size(); ++i) {
            auto t = std::make_shared<TextEntity>(WorldPoint{cx, cy - i * th * 1.6}, th, 0.0, lines[i]);
            t->props.layer = kLayerCatchmentText;
            t->position.x -= t->width() / 2;
            obj->items.push_back(t);
        }
        auto info = [&](const QString& l, const QString& v) { obj->info.push_back({cat, l, v}); };
        info(trc("Name"), b.name);
        info(trc("Area (km²)"), num(d.area / 1e6, 4));
        info(trc("Area (ha)"), num(d.area / 1e4, 2));
        info(trc("Perimeter (km)"), num(d.perimeter / 1000.0, 3));
        info(trc("Talweg length (km)"), b.talweg.size() >= 2 ? num(d.talwegLength / 1000.0, 3) : QStringLiteral("-"));
        info(trc("Upper elevation (m)"), d.hasDrop ? num(d.zHigh, 2) : QStringLiteral("-"));
        info(trc("Outlet elevation (m)"), d.hasDrop ? num(d.zLow, 2) : QStringLiteral("-"));
        info(trc("Drop (m)"), d.hasDrop ? num(d.drop(), 2) : QStringLiteral("-"));
        info(trc("Talweg slope (m/m)"), d.hasDrop ? num(d.slope(), 4) : QStringLiteral("-"));
        info(trc("Compactness Kc"), num(d.compactness(), 3));
        info(trc("Form factor Kf"), b.talweg.size() >= 2 ? num(d.formFactor(), 3) : QStringLiteral("-"));
        info(trc("Time of concentration, Kirpich (min)"), d.tcKirpich() > 0 ? num(d.tcKirpich(), 1) : QStringLiteral("-"));
        for (const auto& [k, v] : b.attributes)
            obj->info.push_back({trc("Shapefile fields"), k, v});
        out.push_back(obj);
    }
    return out;
}

} // namespace drainage
