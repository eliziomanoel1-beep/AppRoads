#include "LandXml.h"

#include "Modeler.h"

#include <QCoreApplication>
#include <QDomDocument>
#include <QHash>
#include <QLocale>
#include <QRegularExpression>

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <unordered_map>
#include <deque>
#include <functional>

namespace landxml {

namespace {

QString tr(const char* s, const char* c = nullptr, int n = -1) { return QCoreApplication::translate("landxml", s, c, n); }

const QString kAlignLayer = QStringLiteral("C-ROAD");
const QString kAlignText = QStringLiteral("C-ROAD-TEXT");
const QString kTopoTri = QStringLiteral("C-TOPO-TRI");
const QString kTopoBorder = QStringLiteral("C-TOPO");
const QString kTopoMajor = QStringLiteral("C-TOPO-MAJR");
const QString kTopoMinor = QStringLiteral("C-TOPO-MINR");
const QString kPoints = QStringLiteral("V-NODE");
const QString kPointsText = QStringLiteral("V-NODE-TEXT");
const QString kParcels = QStringLiteral("C-PROP");
const QString kParcelsText = QStringLiteral("C-PROP-TEXT");
const QString kPipes = QStringLiteral("C-UTIL-PIPE");
const QString kStructs = QStringLiteral("C-UTIL-STRC");

const QStringList kHeader = {QStringLiteral("Units"), QStringLiteral("CoordinateSystem"), QStringLiteral("Project"),
                             QStringLiteral("Application"), QStringLiteral("FeatureDictionary")};

std::vector<QDomElement> children(const QDomElement& e, const QString& tag = QString())
{
    std::vector<QDomElement> out;
    for (QDomElement c = e.firstChildElement(); !c.isNull(); c = c.nextSiblingElement())
        if (tag.isEmpty() || c.tagName() == tag)
            out.push_back(c);
    return out;
}

void walk(const QDomElement& e, const std::function<void(QDomElement)>& f)
{
    f(e);
    for (QDomElement c = e.firstChildElement(); !c.isNull(); c = c.nextSiblingElement())
        walk(c, f);
}

std::vector<double> numbers(const QString& text)
{
    std::vector<double> out;
    for (const QString& s : text.split(QRegularExpression(QStringLiteral("[\\s,]+")), Qt::SkipEmptyParts)) {
        bool ok = false;
        const double v = s.toDouble(&ok);
        if (ok)
            out.push_back(v);
    }
    return out;
}

// LandXML: "N E Z" (norte primeiro).
bool point(const QDomElement& e, WorldPoint& p, double* z = nullptr)
{
    if (e.isNull())
        return false;
    const std::vector<double> v = numbers(e.text());
    if (v.size() < 2)
        return false;
    p = {v[1], v[0]};
    if (z)
        *z = v.size() > 2 ? v[2] : 0.0;
    return true;
}

double dist(const WorldPoint& a, const WorldPoint& b) { return std::hypot(b.x - a.x, b.y - a.y); }

QString safeName(QString s)
{
    s.replace(QRegularExpression(QStringLiteral("[<>:\"/\\\\|?*\\x00-\\x1f]")), QStringLiteral("_"));
    s = s.trimmed();
    return s.isEmpty() ? QStringLiteral("_") : s;
}

QString num(double v, int decimals) { return QLocale().toString(v, 'f', decimals); }

QString station(double s)
{
    const bool neg = s < 0;
    s = std::abs(s);
    const int km = int(std::floor(s / 1000.0 + 1e-9));
    const double m = s - km * 1000.0;
    return (neg ? QStringLiteral("-") : QString()) + QStringLiteral("%1+%2").arg(km).arg(m, 6, 'f', 2, QLatin1Char('0'));
}

// Geometria (CoordGeom): retas, curvas e espirais numa polilinha com bulges.
struct Geom
{
    std::vector<WorldPoint> pts;
    std::vector<double> bulges;
    int lines = 0, curves = 0, spirals = 0;
    double length = 0.0;
};

void addPoint(Geom& g, const WorldPoint& p)
{
    if (g.pts.empty() || dist(g.pts.back(), p) > 1e-6) {
        if (!g.pts.empty())
            g.bulges.resize(g.pts.size(), 0.0);
        g.pts.push_back(p);
    }
}

Geom coordGeom(const QDomElement& cg)
{
    Geom g;
    for (const QDomElement& c : children(cg)) {
        WorldPoint s, e;
        if (!point(c.firstChildElement(QStringLiteral("Start")), s) || !point(c.firstChildElement(QStringLiteral("End")), e))
            continue;
        const double attrLen = c.attribute(QStringLiteral("length")).toDouble();
        if (c.tagName() == QLatin1String("Line")) {
            addPoint(g, s);
            addPoint(g, e);
            g.length += attrLen > 0 ? attrLen : dist(s, e);
            ++g.lines;
        } else if (c.tagName() == QLatin1String("Curve")) {
            WorldPoint ctr;
            if (!point(c.firstChildElement(QStringLiteral("Center")), ctr)) {
                addPoint(g, s);
                addPoint(g, e);
                continue;
            }
            const bool cw = c.attribute(QStringLiteral("rot")).compare(QLatin1String("cw"), Qt::CaseInsensitive) == 0;
            const double a0 = std::atan2(s.y - ctr.y, s.x - ctr.x), a1 = std::atan2(e.y - ctr.y, e.x - ctr.x);
            double d = cw ? a0 - a1 : a1 - a0;
            while (d <= 1e-12)
                d += 2 * kPi;
            while (d > 2 * kPi)
                d -= 2 * kPi;
            const double sweep = cw ? -d : d;
            addPoint(g, s);
            g.bulges.resize(g.pts.size(), 0.0);
            g.bulges.back() = std::tan(sweep / 4.0);
            g.pts.push_back(e);
            g.length += attrLen > 0 ? attrLen : dist(s, ctr) * d;
            ++g.curves;
        } else if (c.tagName() == QLatin1String("Spiral")) {
            // Espiral (clotoide) aproximada pela curva que passa pelo PI.
            WorldPoint pi;
            addPoint(g, s);
            if (point(c.firstChildElement(QStringLiteral("PI")), pi)) {
                double len = 0;
                WorldPoint last = s;
                for (int k = 1; k <= 24; ++k) {
                    const double t = k / 24.0, u = 1 - t;
                    const WorldPoint q{u * u * s.x + 2 * u * t * pi.x + t * t * e.x, u * u * s.y + 2 * u * t * pi.y + t * t * e.y};
                    len += dist(last, q);
                    last = q;
                    addPoint(g, q);
                }
                g.length += attrLen > 0 ? attrLen : len;
            } else {
                addPoint(g, e);
                g.length += attrLen > 0 ? attrLen : dist(s, e);
            }
            ++g.spirals;
        }
    }
    g.bulges.resize(g.pts.empty() ? 0 : g.pts.size() - 1, 0.0);
    return g;
}

std::shared_ptr<Entity> tagged(std::shared_ptr<Entity> e, const QString& layer, const QString& file)
{
    e->props.layer = layer;
    e->xinfo = tag(file);
    return e;
}

std::shared_ptr<TextEntity> label(const WorldPoint& at, double h, double angle, const QString& text)
{
    return std::make_shared<TextEntity>(at, h, angle, text);
}

QDomElement itemOf(const QDomDocument& doc, QString* collectionTag = nullptr)
{
    for (const QDomElement& c : children(doc.documentElement()))
        if (!kHeader.contains(c.tagName())) {
            if (collectionTag)
                *collectionTag = c.tagName();
            return c;
        }
    return {};
}

void alignmentEntities(const QString& file, const QDomElement& al, std::vector<EntityPtr>& out)
{
    const Geom g = coordGeom(al.firstChildElement(QStringLiteral("CoordGeom")));
    if (g.pts.size() < 2)
        return;
    auto pl = std::make_shared<PolylineEntity>(g.pts, false);
    pl->bulges = g.bulges;
    out.push_back(tagged(pl, kAlignLayer, file));
    // Estacas: traço a cada 20 m e texto a cada 100 m (como o estilo de rótulo padrão).
    const PolylineEntity flat = pl->flattened();
    const double sta0 = al.attribute(QStringLiteral("staStart")).toDouble();
    std::vector<double> cum{0.0};
    for (size_t i = 1; i < flat.points.size(); ++i)
        cum.push_back(cum.back() + dist(flat.points[i - 1], flat.points[i]));
    const double total = cum.back();
    if (total <= 0)
        return;
    const double scale = total / std::max(g.length, 1e-9); // comprimento da polilinha x comprimento do LandXML
    auto at = [&](double along, WorldPoint& p, double& ang) {
        along = std::clamp(along, 0.0, total);
        size_t i = size_t(std::upper_bound(cum.begin(), cum.end(), along) - cum.begin());
        i = std::clamp<size_t>(i, 1, flat.points.size() - 1);
        const WorldPoint a = flat.points[i - 1], b = flat.points[i];
        const double seg = std::max(cum[i] - cum[i - 1], 1e-12), t = (along - cum[i - 1]) / seg;
        p = {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t};
        ang = std::atan2(b.y - a.y, b.x - a.x);
    };
    for (double s = std::ceil(sta0 / 20.0 - 1e-9) * 20.0; (s - sta0) * scale <= total + 1e-6; s += 20.0) {
        WorldPoint p;
        double ang = 0;
        at((s - sta0) * scale, p, ang);
        const bool major = std::fmod(std::abs(s) + 1e-6, 100.0) < 1e-3;
        const double h = major ? 3.0 : 1.5;
        const WorldPoint n{-std::sin(ang), std::cos(ang)};
        out.push_back(tagged(std::make_shared<LineEntity>(WorldPoint{p.x - n.x * h, p.y - n.y * h}, WorldPoint{p.x + n.x * h, p.y + n.y * h}),
                             kAlignLayer, file));
        if (major) {
            // Texto ao longo da estaca, lido da esquerda para a direita.
            double ta = ang + kPi / 2;
            const QString text = station(s);
            WorldPoint tp{p.x + n.x * (h + 0.5), p.y + n.y * (h + 0.5)};
            if (std::cos(ta) < -1e-9) {
                // De cabeça para baixo: gira 180° e começa do outro lado (o fim do texto fica junto da estaca).
                ta += kPi;
                const double w = h + 0.5 + 1.8 * 0.75 * text.size();
                tp = {p.x + n.x * w, p.y + n.y * w};
            }
            out.push_back(tagged(label(tp, 1.8, ta, text), kAlignText, file));
        }
    }
    WorldPoint p0;
    double a0 = 0;
    at(0, p0, a0);
    out.push_back(tagged(label({p0.x - std::sin(a0) * 6, p0.y + std::cos(a0) * 6}, 2.5, a0, al.attribute(QStringLiteral("name"))), kAlignText, file));
}

// Curvas de nível de um TIN: segmentos por triângulo, ligados em polilinhas.
void contours(const std::vector<ModelerEntity::V3>& v, const std::vector<std::array<int, 3>>& tris, double zmin, double zmax,
              const QString& file, std::vector<EntityPtr>& out)
{
    const double range = zmax - zmin;
    if (range <= 1e-9)
        return;
    static const double steps[] = {0.1, 0.2, 0.25, 0.5, 1, 2, 2.5, 5, 10, 20, 25, 50, 100, 200, 500};
    double minor = steps[std::size(steps) - 1];
    for (double s : steps)
        if (range / s <= 40) {
            minor = s;
            break;
        }
    const double major = minor * 5;
    std::map<long long, std::vector<std::pair<WorldPoint, WorldPoint>>> byLevel;
    for (const auto& t : tris) {
        const ModelerEntity::V3* p[3] = {&v[size_t(t[0])], &v[size_t(t[1])], &v[size_t(t[2])]};
        const double lo = std::min({p[0]->z, p[1]->z, p[2]->z}), hi = std::max({p[0]->z, p[1]->z, p[2]->z});
        for (long long k = (long long)std::ceil(lo / minor); k * minor <= hi; ++k) {
            const double L = k * minor + 1e-9;
            WorldPoint pts[2];
            int n = 0;
            for (int i = 0; i < 3 && n < 2; ++i) {
                const auto* a = p[i];
                const auto* b = p[(i + 1) % 3];
                if ((a->z - L) * (b->z - L) < 0) {
                    const double f = (L - a->z) / (b->z - a->z);
                    pts[n++] = {a->x + (b->x - a->x) * f, a->y + (b->y - a->y) * f};
                }
            }
            if (n == 2)
                byLevel[k].push_back({pts[0], pts[1]});
        }
    }
    auto key = [](const WorldPoint& p) {
        return QStringLiteral("%1;%2").arg(std::llround(p.x * 1e5)).arg(std::llround(p.y * 1e5));
    };
    for (auto& [k, segs] : byLevel) {
        QHash<QString, std::vector<int>> ends;
        for (int i = 0; i < int(segs.size()); ++i) {
            ends[key(segs[size_t(i)].first)].push_back(i);
            ends[key(segs[size_t(i)].second)].push_back(i);
        }
        std::vector<bool> used(segs.size(), false);
        auto nextFrom = [&](const WorldPoint& p) -> int {
            for (int j : ends.value(key(p)))
                if (!used[size_t(j)])
                    return j;
            return -1;
        };
        const double level = k * minor;
        const bool isMajor = std::abs(std::remainder(level, major)) < minor * 1e-3;
        for (size_t i = 0; i < segs.size(); ++i) {
            if (used[i])
                continue;
            used[i] = true;
            std::deque<WorldPoint> line{segs[i].first, segs[i].second};
            for (int dir = 0; dir < 2; ++dir) {
                for (;;) {
                    const WorldPoint tip = dir == 0 ? line.back() : line.front();
                    const int j = nextFrom(tip);
                    if (j < 0)
                        break;
                    used[size_t(j)] = true;
                    const auto& s = segs[size_t(j)];
                    const WorldPoint other = key(s.first) == key(tip) ? s.second : s.first;
                    if (dir == 0)
                        line.push_back(other);
                    else
                        line.push_front(other);
                }
            }
            const bool closed = line.size() > 3 && dist(line.front(), line.back()) < 1e-6;
            std::vector<WorldPoint> pts(line.begin(), line.end());
            if (closed)
                pts.pop_back();
            auto pl = std::make_shared<PolylineEntity>(pts, closed);
            pl->elevation = level;
            out.push_back(tagged(pl, isMajor ? kTopoMajor : kTopoMinor, file));
        }
    }
}

void surfaceEntities(const QString& file, const QDomElement& sf, std::vector<EntityPtr>& out, int* nPts = nullptr,
                     int* nTris = nullptr, double* zmin = nullptr, double* zmax = nullptr)
{
    const QDomElement def = sf.firstChildElement(QStringLiteral("Definition"));
    std::unordered_map<QString, int> index;
    auto mesh = std::make_shared<ModelerEntity>();
    mesh->dxfType = QStringLiteral("MESH");
    double lo = 1e300, hi = -1e300;
    for (const QDomElement& p : children(def.firstChildElement(QStringLiteral("Pnts")), QStringLiteral("P"))) {
        const std::vector<double> v = numbers(p.text());
        if (v.size() < 3)
            continue;
        index[p.attribute(QStringLiteral("id"))] = int(mesh->verts.size());
        mesh->verts.push_back({v[1], v[0], v[2]});
        lo = std::min(lo, v[2]);
        hi = std::max(hi, v[2]);
    }
    std::set<std::pair<int, int>> edges;
    std::map<std::pair<int, int>, int> edgeUse;
    for (const QDomElement& f : children(def.firstChildElement(QStringLiteral("Faces")), QStringLiteral("F"))) {
        if (f.attribute(QStringLiteral("i")) == QLatin1String("1"))
            continue; // face invisível (fora do contorno)
        const QStringList ids = f.text().split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
        if (ids.size() < 3)
            continue;
        std::array<int, 3> t{};
        bool ok = true;
        for (int k = 0; k < 3; ++k) {
            const auto it = index.find(ids[k]);
            ok = ok && it != index.end();
            if (ok)
                t[size_t(k)] = it->second;
        }
        if (!ok)
            continue;
        mesh->tris.push_back(t);
        for (int k = 0; k < 3; ++k) {
            const int a = t[size_t(k)], b = t[size_t((k + 1) % 3)];
            edges.insert({std::min(a, b), std::max(a, b)});
            ++edgeUse[{std::min(a, b), std::max(a, b)}];
        }
    }
    if (nPts)
        *nPts = int(mesh->verts.size());
    if (nTris)
        *nTris = int(mesh->tris.size());
    if (zmin)
        *zmin = mesh->verts.empty() ? 0 : lo;
    if (zmax)
        *zmax = mesh->verts.empty() ? 0 : hi;
    if (mesh->tris.empty())
        return;
    mesh->edges.assign(edges.begin(), edges.end());
    mesh->fverts = mesh->verts;
    out.push_back(tagged(mesh, kTopoTri, file));
    // Contorno: arestas usadas por um só triângulo.
    for (const auto& [e, n] : edgeUse)
        if (n == 1) {
            const auto& a = mesh->verts[size_t(e.first)];
            const auto& b = mesh->verts[size_t(e.second)];
            auto l = std::make_shared<LineEntity>(WorldPoint{a.x, a.y}, WorldPoint{b.x, b.y});
            l->elevation = a.z;
            out.push_back(tagged(l, kTopoBorder, file));
        }
    contours(mesh->verts, mesh->tris, lo, hi, file, out);
}

void pointEntities(const QString& file, const QDomElement& cg, std::vector<EntityPtr>& out)
{
    walk(cg, [&](const QDomElement& e) {
        if (e.tagName() != QLatin1String("CgPoint"))
            return;
        WorldPoint p;
        double z = 0;
        if (!point(e, p, &z))
            return;
        auto pt = std::make_shared<PointEntity>(p);
        pt->elevation = z;
        out.push_back(tagged(pt, kPoints, file));
        QString text = e.attribute(QStringLiteral("name"));
        QString second = num(z, 3);
        const QString desc = e.attribute(QStringLiteral("desc"), e.attribute(QStringLiteral("code")));
        if (!desc.isEmpty())
            second += QLatin1Char(' ') + desc;
        out.push_back(tagged(label({p.x + 0.4, p.y + 0.4}, 0.8, 0, text + QLatin1Char('\n') + second), kPointsText, file));
    });
}

void parcelEntities(const QString& file, const QDomElement& col, std::vector<EntityPtr>& out)
{
    for (const QDomElement& pc : children(col, QStringLiteral("Parcel"))) {
        const Geom g = coordGeom(pc.firstChildElement(QStringLiteral("CoordGeom")));
        if (g.pts.size() < 3)
            continue;
        std::vector<WorldPoint> pts = g.pts;
        std::vector<double> bulges = g.bulges;
        if (dist(pts.front(), pts.back()) < 1e-6) {
            pts.pop_back();
        }
        bulges.resize(pts.size(), 0.0);
        auto pl = std::make_shared<PolylineEntity>(pts, true);
        pl->bulges = bulges;
        out.push_back(tagged(pl, kParcels, file));
        WorldPoint c;
        if (!point(pc.firstChildElement(QStringLiteral("Center")), c)) {
            for (const WorldPoint& q : pts) {
                c.x += q.x / double(pts.size());
                c.y += q.y / double(pts.size());
            }
        }
        const QString text = pc.attribute(QStringLiteral("name")) + QLatin1Char('\n')
                             + tr("Area: %1 m²").arg(num(pl->area(), 2));
        out.push_back(tagged(label(c, 1.5, 0, text), kParcelsText, file));
    }
}

void pipeEntities(const QString& file, const QDomElement& net, std::vector<EntityPtr>& out)
{
    std::map<QString, WorldPoint> centers;
    for (const QDomElement& s : children(net.firstChildElement(QStringLiteral("Structs")), QStringLiteral("Struct"))) {
        WorldPoint c;
        if (!point(s.firstChildElement(QStringLiteral("Center")), c))
            continue;
        centers[s.attribute(QStringLiteral("name"))] = c;
        double dia = s.firstChildElement(QStringLiteral("CircStruct")).attribute(QStringLiteral("diameter")).toDouble();
        if (dia <= 0)
            dia = std::max(s.firstChildElement(QStringLiteral("RectStruct")).attribute(QStringLiteral("length")).toDouble(), 1.0);
        out.push_back(tagged(std::make_shared<CircleEntity>(c, std::max(dia / 2, 0.3)), kStructs, file));
        out.push_back(tagged(label({c.x + dia / 2 + 0.3, c.y + 0.3}, 1.0, 0, s.attribute(QStringLiteral("name"))), kStructs, file));
    }
    for (const QDomElement& p : children(net.firstChildElement(QStringLiteral("Pipes")), QStringLiteral("Pipe"))) {
        const auto a = centers.find(p.attribute(QStringLiteral("refStart")));
        const auto b = centers.find(p.attribute(QStringLiteral("refEnd")));
        if (a == centers.end() || b == centers.end())
            continue;
        out.push_back(tagged(std::make_shared<LineEntity>(a->second, b->second), kPipes, file));
    }
}

} // namespace

QString tag(const QString& file) { return QStringLiteral("CV;") + file; }

QString fileOfTag(const QString& xinfo)
{
    return xinfo.startsWith(QLatin1String("CV;")) ? xinfo.mid(3) : QString();
}

const std::vector<LayerSpec>& layers()
{
    static const std::vector<LayerSpec> list = {
        {kAlignLayer, 1, true},  {kAlignText, 7, true},  {kTopoBorder, 8, true}, {kTopoTri, 8, false},
        {kTopoMajor, 30, true}, {kTopoMinor, 9, true},  {kPoints, 7, true},     {kPointsText, 7, true},
        {kParcels, 4, true},    {kParcelsText, 4, true}, {kPipes, 5, true},      {kStructs, 5, true}};
    return list;
}

bool split(const QByteArray& data, std::vector<Item>& out, QString* error)
{
    QDomDocument doc;
    const QDomDocument::ParseResult parsed = doc.setContent(data);
    if (!parsed) {
        if (error)
            *error = tr("invalid XML (line %1): %2").arg(parsed.errorLine).arg(parsed.errorMessage);
        return false;
    }
    const QDomElement root = doc.documentElement();
    if (root.tagName() != QLatin1String("LandXML")) {
        if (error)
            *error = tr("this is not a LandXML file");
        return false;
    }
    // Pontos referenciados (pntRef): a coordenada vai junto, para cada item ficar completo.
    std::map<QString, QString> cg;
    walk(root, [&](const QDomElement& e) {
        if (e.tagName() == QLatin1String("CgPoint") && !e.text().trimmed().isEmpty())
            cg[e.attribute(QStringLiteral("name"))] = e.text().trimmed();
    });
    walk(root, [&](QDomElement e) {
        if (e.hasAttribute(QStringLiteral("pntRef")) && e.text().trimmed().isEmpty()) {
            const auto it = cg.find(e.attribute(QStringLiteral("pntRef")));
            if (it != cg.end())
                e.appendChild(doc.createTextNode(it->second));
        }
    });
    std::vector<QDomElement> header;
    for (const QDomElement& c : children(root))
        if (kHeader.contains(c.tagName()))
            header.push_back(c);
    std::set<QString> names;
    auto add = [&](const QString& kind, const QString& name, const QString& prefix, const QDomElement& collection,
                   const std::vector<QDomElement>& items) {
        QDomDocument o;
        o.appendChild(o.createProcessingInstruction(QStringLiteral("xml"), QStringLiteral("version=\"1.0\" encoding=\"UTF-8\"")));
        QDomElement r = o.importNode(root, false).toElement();
        o.appendChild(r);
        for (const QDomElement& h : header)
            r.appendChild(o.importNode(h, true));
        QDomElement col = items.empty() ? o.importNode(collection, true).toElement() : o.importNode(collection, false).toElement();
        for (const QDomElement& it : items)
            col.appendChild(o.importNode(it, true));
        r.appendChild(col);
        QString file = safeName(prefix + QStringLiteral(" - ") + name);
        QString unique = file;
        for (int n = 2; names.count(unique.toLower()); ++n)
            unique = file + QStringLiteral(" (%1)").arg(n);
        names.insert(unique.toLower());
        out.push_back({unique + QStringLiteral(".xml"), kind, name, o.toByteArray(1)});
    };
    int other = 0;
    for (const QDomElement& c : children(root)) {
        const QString t = c.tagName();
        if (kHeader.contains(t))
            continue;
        const QString colName = c.attribute(QStringLiteral("name"));
        if (t == QLatin1String("Alignments")) {
            for (const QDomElement& a : children(c, QStringLiteral("Alignment")))
                add(QStringLiteral("Alignment"), a.attribute(QStringLiteral("name")), QStringLiteral("Alignment"), c, {a});
        } else if (t == QLatin1String("Surfaces")) {
            for (const QDomElement& s : children(c, QStringLiteral("Surface")))
                add(QStringLiteral("Surface"), s.attribute(QStringLiteral("name")), QStringLiteral("Surface"), c, {s});
        } else if (t == QLatin1String("PipeNetworks")) {
            for (const QDomElement& n : children(c, QStringLiteral("PipeNetwork")))
                add(QStringLiteral("PipeNetwork"), n.attribute(QStringLiteral("name")), QStringLiteral("Pipe Network"), c, {n});
        } else if (t == QLatin1String("CgPoints")) {
            add(QStringLiteral("Points"), colName.isEmpty() ? tr("Points") : colName, QStringLiteral("Points"), c, {});
        } else if (t == QLatin1String("Parcels")) {
            add(QStringLiteral("Parcels"), colName.isEmpty() ? tr("Parcels") : colName, QStringLiteral("Parcels"), c, {});
        } else {
            add(QStringLiteral("Other"), colName.isEmpty() ? QStringLiteral("%1 %2").arg(t).arg(++other) : colName, t, c, {});
        }
    }
    if (out.empty() && error)
        *error = tr("the file has no alignments, surfaces, points, parcels or pipe networks");
    return !out.empty();
}

QByteArray merge(const std::vector<QByteArray>& items)
{
    QDomDocument out;
    QDomElement root;
    for (const QByteArray& xml : items) {
        QDomDocument doc;
        if (!doc.setContent(xml))
            continue;
        const QDomElement r = doc.documentElement();
        if (root.isNull()) {
            out.appendChild(out.createProcessingInstruction(QStringLiteral("xml"), QStringLiteral("version=\"1.0\" encoding=\"UTF-8\"")));
            root = out.importNode(r, false).toElement();
            out.appendChild(root);
            for (const QDomElement& h : children(r))
                if (kHeader.contains(h.tagName()))
                    root.appendChild(out.importNode(h, true));
        }
        for (const QDomElement& c : children(r)) {
            if (kHeader.contains(c.tagName()))
                continue;
            static const QStringList joinable = {QStringLiteral("Alignments"), QStringLiteral("Surfaces"), QStringLiteral("PipeNetworks")};
            QDomElement target;
            if (joinable.contains(c.tagName()))
                for (const QDomElement& o : children(root, c.tagName()))
                    target = o;
            if (target.isNull()) {
                root.appendChild(out.importNode(c, true));
            } else {
                for (const QDomElement& it : children(c))
                    target.appendChild(out.importNode(it, true));
            }
        }
    }
    return out.toByteArray(1);
}

QString kindOf(const QByteArray& xml, QString* name)
{
    QDomDocument doc;
    if (!doc.setContent(xml))
        return QString();
    QString t;
    const QDomElement col = itemOf(doc, &t);
    const QDomElement first = col.firstChildElement();
    static const std::map<QString, QString> kinds = {{QStringLiteral("Alignments"), QStringLiteral("Alignment")},
                                                     {QStringLiteral("Surfaces"), QStringLiteral("Surface")},
                                                     {QStringLiteral("PipeNetworks"), QStringLiteral("PipeNetwork")},
                                                     {QStringLiteral("CgPoints"), QStringLiteral("Points")},
                                                     {QStringLiteral("Parcels"), QStringLiteral("Parcels")}};
    const auto k = kinds.find(t);
    const QString kind = k == kinds.end() ? QStringLiteral("Other") : k->second;
    if (name)
        *name = (kind == QLatin1String("Points") || kind == QLatin1String("Parcels") || kind == QLatin1String("Other"))
                    ? col.attribute(QStringLiteral("name"), t)
                    : first.attribute(QStringLiteral("name"));
    return kind;
}

std::vector<EntityPtr> entities(const QString& file, const QByteArray& xml)
{
    std::vector<EntityPtr> out;
    QDomDocument doc;
    if (!doc.setContent(xml))
        return out;
    QString t;
    const QDomElement col = itemOf(doc, &t);
    if (t == QLatin1String("Alignments"))
        for (const QDomElement& a : children(col, QStringLiteral("Alignment")))
            alignmentEntities(file, a, out);
    else if (t == QLatin1String("Surfaces"))
        for (const QDomElement& s : children(col, QStringLiteral("Surface")))
            surfaceEntities(file, s, out);
    else if (t == QLatin1String("CgPoints"))
        pointEntities(file, col, out);
    else if (t == QLatin1String("Parcels"))
        parcelEntities(file, col, out);
    else if (t == QLatin1String("PipeNetworks"))
        for (const QDomElement& n : children(col, QStringLiteral("PipeNetwork")))
            pipeEntities(file, n, out);
    return out;
}

Node summary(const QString& file, const QByteArray& xml)
{
    Node node{file, QString(), {}};
    QDomDocument doc;
    if (!doc.setContent(xml))
        return node;
    QString t;
    const QDomElement col = itemOf(doc, &t);
    if (t == QLatin1String("Alignments")) {
        const QDomElement al = col.firstChildElement(QStringLiteral("Alignment"));
        const Geom g = coordGeom(al.firstChildElement(QStringLiteral("CoordGeom")));
        const double len = al.hasAttribute(QStringLiteral("length")) ? al.attribute(QStringLiteral("length")).toDouble() : g.length;
        const double s0 = al.attribute(QStringLiteral("staStart")).toDouble();
        node.text = al.attribute(QStringLiteral("name"));
        node.detail = tr("Length %1 m, stations %2 to %3").arg(num(len, 3), station(s0), station(s0 + len));
        node.children.push_back({tr("Geometry"), tr("%1 line(s), %2 curve(s), %3 spiral(s)").arg(g.lines).arg(g.curves).arg(g.spirals), {}});
        // Perfis (ProfAlign: projeto com PVIs; ProfSurf: terreno).
        Node profiles{tr("Profiles"), QString(), {}};
        for (const QDomElement& pr : children(al, QStringLiteral("Profile"))) {
            for (const QDomElement& pa : children(pr, QStringLiteral("ProfAlign"))) {
                Node p{pa.attribute(QStringLiteral("name")), QString(), {}};
                int n = 0;
                for (const QDomElement& v : children(pa)) {
                    const std::vector<double> sv = numbers(v.text());
                    if (sv.size() < 2)
                        continue;
                    ++n;
                    QString d = tr("elevation %1").arg(num(sv[1], 3));
                    if (v.tagName() == QLatin1String("ParaCurve") || v.tagName() == QLatin1String("CircCurve"))
                        d += tr(", vertical curve %1 m").arg(num(v.attribute(QStringLiteral("length")).toDouble(), 2));
                    p.children.push_back({tr("PVI %1").arg(station(sv[0])), d, {}});
                }
                p.detail = tr("Design profile, %n PVI(s)", nullptr, n);
                profiles.children.push_back(p);
            }
            for (const QDomElement& ps : children(pr, QStringLiteral("ProfSurf"))) {
                const std::vector<double> sv = numbers(ps.firstChildElement(QStringLiteral("PntList2D")).text());
                profiles.children.push_back({ps.attribute(QStringLiteral("name")), tr("Surface profile, %n point(s)", nullptr, int(sv.size() / 2)), {}});
            }
        }
        profiles.detail = QString::number(profiles.children.size());
        node.children.push_back(profiles);
        int sections = 0;
        walk(al, [&](const QDomElement& e) { sections += e.tagName() == QLatin1String("CrossSect"); });
        if (sections)
            node.children.push_back({tr("Cross sections"), QString::number(sections), {}});
    } else if (t == QLatin1String("Surfaces")) {
        const QDomElement sf = col.firstChildElement(QStringLiteral("Surface"));
        std::vector<EntityPtr> tmp;
        int np = 0, nt = 0;
        double lo = 0, hi = 0;
        surfaceEntities(file, sf, tmp, &np, &nt, &lo, &hi);
        node.text = sf.attribute(QStringLiteral("name"));
        node.detail = tr("TIN surface: %1 points, %2 triangles").arg(np).arg(nt);
        node.children.push_back({tr("Elevation"), tr("min %1, max %2").arg(num(lo, 3), num(hi, 3)), {}});
        int breaklines = 0;
        walk(sf, [&](const QDomElement& e) { breaklines += e.tagName() == QLatin1String("Breakline"); });
        if (breaklines)
            node.children.push_back({tr("Breaklines"), QString::number(breaklines), {}});
    } else if (t == QLatin1String("CgPoints")) {
        node.text = col.attribute(QStringLiteral("name"), tr("Points"));
        int n = 0;
        walk(col, [&](const QDomElement& e) {
            if (e.tagName() != QLatin1String("CgPoint"))
                return;
            ++n;
            WorldPoint p;
            double z = 0;
            if (n <= 1000 && point(e, p, &z))
                node.children.push_back({e.attribute(QStringLiteral("name")),
                                         QStringLiteral("N %1  E %2  Z %3  %4").arg(num(p.y, 3), num(p.x, 3), num(z, 3),
                                                                                  e.attribute(QStringLiteral("desc"), e.attribute(QStringLiteral("code")))),
                                         {}});
        });
        node.detail = tr("%n point(s)", nullptr, n);
    } else if (t == QLatin1String("Parcels")) {
        node.text = col.attribute(QStringLiteral("name"), tr("Parcels"));
        std::vector<EntityPtr> tmp;
        parcelEntities(file, col, tmp);
        for (const EntityPtr& e : tmp)
            if (e->type() == EntityType::Polyline) {
                const auto& pl = static_cast<const PolylineEntity&>(*e);
                node.children.push_back({QString(), tr("Area %1 m², perimeter %2 m").arg(num(pl.area(), 2), num(pl.length(), 2)), {}});
            }
        int i = 0;
        for (const QDomElement& pc : children(col, QStringLiteral("Parcel")))
            if (i < int(node.children.size()))
                node.children[size_t(i++)].text = pc.attribute(QStringLiteral("name"));
        node.detail = tr("%n parcel(s)", nullptr, int(node.children.size()));
    } else if (t == QLatin1String("PipeNetworks")) {
        const QDomElement net = col.firstChildElement(QStringLiteral("PipeNetwork"));
        node.text = net.attribute(QStringLiteral("name"));
        Node pipes{tr("Pipes"), QString(), {}}, structs{tr("Structures"), QString(), {}};
        for (const QDomElement& p : children(net.firstChildElement(QStringLiteral("Pipes")), QStringLiteral("Pipe"))) {
            const double dia = p.firstChildElement(QStringLiteral("CircPipe")).attribute(QStringLiteral("diameter")).toDouble();
            pipes.children.push_back({p.attribute(QStringLiteral("name")),
                                      tr("%1 to %2, diameter %3, slope %4").arg(p.attribute(QStringLiteral("refStart")), p.attribute(QStringLiteral("refEnd")),
                                                                                num(dia, 3), p.attribute(QStringLiteral("slope"))),
                                      {}});
        }
        for (const QDomElement& s : children(net.firstChildElement(QStringLiteral("Structs")), QStringLiteral("Struct")))
            structs.children.push_back({s.attribute(QStringLiteral("name")),
                                        tr("rim %1, sump %2").arg(s.attribute(QStringLiteral("elevRim")), s.attribute(QStringLiteral("elevSump"))),
                                        {}});
        pipes.detail = QString::number(pipes.children.size());
        structs.detail = QString::number(structs.children.size());
        node.detail = tr("%1 pipe(s), %2 structure(s)").arg(pipes.children.size()).arg(structs.children.size());
        node.children.push_back(pipes);
        node.children.push_back(structs);
    } else {
        node.text = col.attribute(QStringLiteral("name"), t);
        node.detail = t;
    }
    return node;
}

} // namespace landxml
