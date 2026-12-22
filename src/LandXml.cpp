#include "LandXml.h"

#include "CivilEntity.h"
#include "Drainage.h"
#include "DrainageCatchment.h"
#include "SurfaceDrainage.h"
#include "CivilDesign.h"
#include "CivilStyles.h"
#include "CivilAnnotations.h"
#include "CivilGrading.h"
#include "CivilSurvey.h"
#include "CivilCorridor.h"
#include "CivilSections.h"
#include "SurfaceAnalysis.h"
#include "LayerStandard.h"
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

const QString kAlignLayer = QStringLiteral("IM-ROAD");
const QString kAlignText = QStringLiteral("IM-ROAD-TEXT");
const QString kTopoTri = QStringLiteral("IM-TOPO-TRI");
const QString kTopoBorder = QStringLiteral("IM-TOPO");
const QString kTopoMajor = QStringLiteral("IM-TOPO-MAJR");
const QString kTopoMinor = QStringLiteral("IM-TOPO-MINR");
const QString kPoints = QStringLiteral("IM-NODE");
const QString kPointsText = QStringLiteral("IM-NODE-TEXT");
const QString kParcels = QStringLiteral("IM-PROP");
const QString kParcelsText = QStringLiteral("IM-PROP-TEXT");
const QString kPipes = QStringLiteral("IM-UTIL-PIPE");
const QString kStructs = QStringLiteral("IM-UTIL-STRC");
const QString kProfView = QStringLiteral("IM-ROAD-PROF-GRID");
const QString kProfViewText = QStringLiteral("IM-ROAD-PROF-TEXT");
const QString kProfEG = QStringLiteral("IM-ROAD-PROF-EG");
const QString kProfFG = QStringLiteral("IM-ROAD-PROF-FG");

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

QString station(double s) { return civildesign::stationText(s); }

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

void addElement(Geom& g, const QDomElement& c)
{
    {
        WorldPoint s, e;
        if (!point(c.firstChildElement(QStringLiteral("Start")), s) || !point(c.firstChildElement(QStringLiteral("End")), e))
            return;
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
                return;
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
}

Geom coordGeom(const QDomElement& cg)
{
    Geom g;
    for (const QDomElement& c : children(cg))
        addElement(g, c);
    g.bulges.resize(g.pts.empty() ? 0 : g.pts.size() - 1, 0.0);
    return g;
}

std::shared_ptr<Entity> tagged(std::shared_ptr<Entity> e, const QString& layer, const QString& file)
{
    Q_UNUSED(file);
    e->props.layer = layer; // parte de um objeto de civil (o objeto leva a marca do arquivo)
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

// Greide (ProfAlign): PVIs com curvas verticais (parábola); cota numa estaca.
struct Pvi
{
    double sta, z, len;
};

std::vector<Pvi> designPvis(const QDomElement& al, QString* name = nullptr)
{
    std::vector<Pvi> out;
    for (const QDomElement& pr : children(al, QStringLiteral("Profile")))
        for (const QDomElement& pa : children(pr, QStringLiteral("ProfAlign"))) {
            for (const QDomElement& v : children(pa)) {
                const std::vector<double> sv = numbers(v.text());
                if (sv.size() >= 2)
                    out.push_back({sv[0], sv[1], v.attribute(QStringLiteral("length")).toDouble()});
            }
            if (!out.empty()) {
                if (name)
                    *name = pa.attribute(QStringLiteral("name"));
                std::sort(out.begin(), out.end(), [](const Pvi& a, const Pvi& b) { return a.sta < b.sta; });
                return out;
            }
        }
    return out;
}

double gradeElevation(const std::vector<Pvi>& v, double s)
{
    if (v.empty())
        return 0.0;
    if (v.size() == 1 || s <= v.front().sta)
        return v.front().z;
    if (s >= v.back().sta)
        return v.back().z;
    auto grade = [&](size_t i) { return (v[i + 1].z - v[i].z) / std::max(v[i + 1].sta - v[i].sta, 1e-9); };
    for (size_t i = 1; i + 1 < v.size(); ++i) {
        const double L = v[i].len;
        if (L > 0 && std::abs(s - v[i].sta) <= L / 2) {
            const double g1 = grade(i - 1), g2 = grade(i), x = s - (v[i].sta - L / 2);
            return v[i].z - g1 * L / 2 + g1 * x + (g2 - g1) / (2 * L) * x * x;
        }
    }
    size_t i = 0;
    while (i + 2 < v.size() && s > v[i + 1].sta)
        ++i;
    return v[i].z + grade(i) * (s - v[i].sta);
}

std::shared_ptr<CivilEntity> civil(CivilEntity::Kind kind, const QString& name, const QString& layer, const QString& file)
{
    auto c = std::make_shared<CivilEntity>();
    c->kind = kind;
    c->name = name;
    c->file = file;
    c->props.layer = layer;
    c->xinfo = tag(file) + QLatin1Char('|') + name;
    return c;
}

void info(CivilEntity& c, const QString& cat, const QString& label, const QString& value) { c.info.push_back({cat, label, value}); }

std::shared_ptr<CivilEntity> alignmentEntity(const QString& file, const QDomElement& al, const civilstyle::Style& st,
                                             const std::map<QString, QByteArray>* civilMap)
{
    const QDomElement cgEl = al.firstChildElement(QStringLiteral("CoordGeom"));
    const Geom g = coordGeom(cgEl);
    if (g.pts.size() < 2)
        return nullptr;
    const QString name = al.attribute(QStringLiteral("name"));
    auto c = civil(CivilEntity::Kind::Alignment, name, kAlignLayer, file);
    auto& out = c->items;
    auto add = [&](std::shared_ptr<Entity> e, const char* key) {
        if (auto p = civilstyle::apply(std::move(e), st, QString::fromLatin1(key))) {
            out.push_back(p);
            return true;
        }
        return false;
    };
    // Cada elemento (reta, curva, espiral) é uma parte, no componente do estilo; são eles que dão
    // os pontos de OSNAP (pontas, meio, centro).
    for (const QDomElement& el : children(cgEl)) {
        Geom one;
        addElement(one, el);
        one.bulges.resize(one.pts.empty() ? 0 : one.pts.size() - 1, 0.0);
        if (one.pts.size() < 2)
            continue;
        const char* key = el.tagName() == QLatin1String("Curve") ? "curve" : el.tagName() == QLatin1String("Spiral") ? "spiral" : "line";
        std::shared_ptr<Entity> part;
        if (one.pts.size() == 2 && one.bulges.front() == 0.0) {
            part = std::make_shared<LineEntity>(one.pts[0], one.pts[1]);
        } else {
            auto pl = std::make_shared<PolylineEntity>(one.pts, false);
            pl->bulges = one.bulges;
            part = pl;
        }
        if (add(part, key))
            c->snapItems.push_back(out.size() - 1);
    }
    c->useSnapItems = true;
    auto pl = std::make_shared<PolylineEntity>(g.pts, false);
    pl->bulges = g.bulges;
    // Estacas: traço a cada 20 m e texto a cada 100 m (como o estilo de rótulo padrão).
    const PolylineEntity flat = pl->flattened();
    const double sta0 = al.attribute(QStringLiteral("staStart")).toDouble();
    std::vector<double> cum{0.0};
    for (size_t i = 1; i < flat.points.size(); ++i)
        cum.push_back(cum.back() + dist(flat.points[i - 1], flat.points[i]));
    const double total = cum.back();
    if (total <= 0)
        return nullptr;
    const double len = al.hasAttribute(QStringLiteral("length")) ? al.attribute(QStringLiteral("length")).toDouble() : g.length;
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
    // Estacas de 20 m (padrão brasileiro): traço e número em cada estaca; a cada N estacas (estilo,
    // padrão 5 = 100 m), traço maior e o texto completo ("200+0.00").
    const double E = civildesign::kStationLength;
    const long long every = std::max(1LL, std::llround(st.param(QStringLiteral("majorEvery"))));
    const civilstyle::Style majorLabel = civilstyle::labelStyle(civilMap, st, QStringLiteral("majorStation"));
    const civilstyle::Style minorLabel = civilstyle::labelStyle(civilMap, st, QStringLiteral("minorStation"));
    for (double s = std::ceil(sta0 / E - 1e-9) * E; (s - sta0) * scale <= total + 1e-6; s += E) {
        WorldPoint p;
        double ang = 0;
        at((s - sta0) * scale, p, ang);
        const long long est = std::llround(s / E);
        const bool major = est % every == 0;
        const double h = st.param(major ? QStringLiteral("majorTickSize") : QStringLiteral("minorTickSize"));
        const WorldPoint n{-std::sin(ang), std::cos(ang)};
        if (h > 0)
            add(std::make_shared<LineEntity>(WorldPoint{p.x - n.x * h, p.y - n.y * h}, WorldPoint{p.x + n.x * h, p.y + n.y * h}),
                major ? "majorTick" : "minorTick");
        // Label ao longo da estaca, lido da esquerda para a direita (estilo de label: conteúdo,
        // altura, deslocamento, giro, layer e cor).
        const civilstyle::Style& ls = major ? majorLabel : minorLabel;
        const QString text = civilstyle::labelText(
            ls, {{QStringLiteral("Station"), station(s)}, {QStringLiteral("StationNumber"), QString::number(est)},
                 {QStringLiteral("StationMeters"), QVariant(s)}, {QStringLiteral("Alignment"), name}});
        const double th = civilstyle::labelHeight(ls, 1.5);
        qsizetype longest = 0;
        for (const QString& ln : text.split(QLatin1Char('\n')))
            longest = std::max(longest, ln.size());
        double ta = ang + kPi / 2;
        WorldPoint tp{p.x + n.x * (h + 0.5), p.y + n.y * (h + 0.5)};
        if (std::cos(ta) < -1e-9) {
            // De cabeça para baixo: gira 180° e começa do outro lado (o fim do texto fica junto da estaca).
            ta += kPi;
            const double w = h + 0.5 + th * 0.75 * double(longest);
            tp = {p.x + n.x * w, p.y + n.y * w};
        }
        if (auto t = civilstyle::labelEntity(ls, tp, ta, text, th))
            out.push_back(t);
    }
    WorldPoint p0;
    double a0 = 0;
    at(0, p0, a0);
    const civilstyle::Style nameLabel = civilstyle::labelStyle(civilMap, st, QStringLiteral("name"));
    const double nh = civilstyle::labelHeight(nameLabel, 2.5);
    const QString nameText = civilstyle::labelText(
        nameLabel, {{QStringLiteral("Name"), name}, {QStringLiteral("Description"), al.attribute(QStringLiteral("desc"))},
                    {QStringLiteral("Length"), QVariant(len)}, {QStringLiteral("StartStation"), station(sta0)},
                    {QStringLiteral("EndStation"), station(sta0 + len)}});
    if (auto t = civilstyle::labelEntity(nameLabel, {p0.x - std::sin(a0) * nh * 2.4, p0.y + std::cos(a0) * nh * 2.4}, a0, nameText, nh))
        out.push_back(t);

    // Eixo em 3D pelo greide (Object Viewer): um ponto a cada 2 m.
    QString gradeName;
    const std::vector<Pvi> pvis = designPvis(al, &gradeName);
    if (!pvis.empty()) {
        std::vector<WorldPoint> pts;
        std::vector<double> zs;
        const int n = std::max(2, int(std::ceil(total / 2.0)) + 1);
        for (int k = 0; k < n; ++k) {
            const double along = total * k / (n - 1);
            WorldPoint p;
            double ang = 0;
            at(along, p, ang);
            pts.push_back(p);
            zs.push_back(gradeElevation(pvis, sta0 + along / scale));
        }
        auto axis = std::make_shared<PolylineEntity>(pts, false);
        axis->zs = zs;
        if (auto m = civilstyle::apply(axis, st, QStringLiteral("model.axis")))
            c->model.push_back(m);
    } else if (auto m = civilstyle::apply(std::make_shared<PolylineEntity>(*pl), st, QStringLiteral("model.axis"))) {
        c->model.push_back(m); // sem greide: o eixo na cota 0
    }
    c->ownModel = true;

    const QString cat = tr("Alignment");
    info(*c, cat, tr("Name"), name);
    if (const QString d = al.attribute(QStringLiteral("desc")); !d.isEmpty())
        info(*c, cat, tr("Description"), d);
    info(*c, cat, tr("Type"), civilstyle::alignmentTypeLabel(civilstyle::objectStyleOf(al).type));
    info(*c, cat, tr("Style"), st.name);
    info(*c, cat, tr("Length"), num(len, 3) + QStringLiteral(" m"));
    info(*c, cat, tr("Start station"), station(sta0));
    info(*c, cat, tr("End station"), station(sta0 + len));
    info(*c, cat, tr("Tangents"), QString::number(g.lines));
    info(*c, cat, tr("Curves"), QString::number(g.curves));
    info(*c, cat, tr("Spirals"), QString::number(g.spirals));
    const QString prof = tr("Profiles");
    int nProfiles = 0;
    for (const QDomElement& pr : children(al, QStringLiteral("Profile"))) {
        for (const QDomElement& pa : children(pr, QStringLiteral("ProfAlign"))) {
            info(*c, prof, pa.attribute(QStringLiteral("name")), tr("Design profile, %n PVI(s)", nullptr, int(children(pa).size())));
            ++nProfiles;
        }
        for (const QDomElement& ps : children(pr, QStringLiteral("ProfSurf"))) {
            info(*c, prof, ps.attribute(QStringLiteral("name")),
                 tr("Surface profile, %n point(s)", nullptr, int(numbers(ps.firstChildElement(QStringLiteral("PntList2D")).text()).size() / 2)));
            ++nProfiles;
        }
    }
    if (!nProfiles)
        info(*c, prof, tr("Profiles"), tr("None"));
    if (pvis.size() >= 2) {
        double gmax = 0;
        for (size_t i = 0; i + 1 < pvis.size(); ++i)
            gmax = std::max(gmax, std::abs((pvis[i + 1].z - pvis[i].z) / std::max(pvis[i + 1].sta - pvis[i].sta, 1e-9)));
        info(*c, prof, tr("Maximum grade"), num(gmax * 100, 2) + QStringLiteral(" %"));
    }
    return c;
}

// Curvas de nível de um TIN: segmentos por triângulo, ligados em polilinhas.
void contours(const std::vector<ModelerEntity::V3>& v, const std::vector<std::array<int, 3>>& tris, double zmin, double zmax,
              const QString& file, std::vector<EntityPtr>& out, double* minorOut = nullptr, double* majorOut = nullptr,
              double minorWanted = 0, double majorWanted = 0)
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
    // Intervalo escolhido na superfície (EDITSURFACE), com limite de 2000 curvas.
    if (minorWanted > 0 && range / minorWanted <= 2000)
        minor = minorWanted;
    const double major = majorWanted > minor ? majorWanted : minor * 5;
    if (minorOut)
        *minorOut = minor;
    if (majorOut)
        *majorOut = major;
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

std::shared_ptr<CivilEntity> surfaceEntity(const QString& file, const QDomElement& sf, const civilstyle::Style& st, int* nPts = nullptr,
                                           int* nTris = nullptr, double* zmin = nullptr, double* zmax = nullptr)
{
    const QString name = sf.attribute(QStringLiteral("name"));
    auto c = civil(CivilEntity::Kind::Surface, name, kTopoBorder, file);
    auto& out = c->items;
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
        return nullptr;
    mesh->edges.assign(edges.begin(), edges.end());
    mesh->fverts = mesh->verts;
    // Malha: na planta e no modelo 3D, cada um com o seu componente do estilo.
    c->ownModel = true;
    auto styled = [&](const EntityPtr& e, const QString& key, std::vector<EntityPtr>& to) {
        if (auto p = civilstyle::apply(e->clone(), st, key))
            to.push_back(p);
    };
    // A malha é grande: só copia se as duas vistas a mostram.
    if (st.visible(QStringLiteral("triangles")) && st.visible(QStringLiteral("model.triangles")))
        styled(mesh, QStringLiteral("model.triangles"), c->model);
    else if (st.visible(QStringLiteral("model.triangles")))
        c->model.push_back(civilstyle::apply(mesh, st, QStringLiteral("model.triangles")));
    if (st.visible(QStringLiteral("triangles")))
        out.push_back(civilstyle::apply(mesh, st, QStringLiteral("triangles")));
    // Contorno: arestas usadas por um só triângulo.
    double perimeter = 0;
    for (const auto& [e, n] : edgeUse)
        if (n == 1) {
            const auto& a = mesh->verts[size_t(e.first)];
            const auto& b = mesh->verts[size_t(e.second)];
            auto l = std::make_shared<LineEntity>(WorldPoint{a.x, a.y}, WorldPoint{b.x, b.y});
            l->elevation = a.z;
            l->endZ = b.z;
            perimeter += dist({a.x, a.y}, {b.x, b.y});
            styled(l, QStringLiteral("border"), out);
            styled(l, QStringLiteral("model.border"), c->model);
        }
    double minor = 0, major = 0, minorWanted = 0, majorWanted = 0;
    for (const QDomElement& f : children(sf, QStringLiteral("Feature")))
        if (f.attribute(QStringLiteral("code")) == QLatin1String("InfoModelBuild"))
            for (const QDomElement& p : children(f, QStringLiteral("Property"))) {
                if (p.attribute(QStringLiteral("label")) == QLatin1String("minorInterval"))
                    minorWanted = p.attribute(QStringLiteral("value")).toDouble();
                else if (p.attribute(QStringLiteral("label")) == QLatin1String("majorInterval"))
                    majorWanted = p.attribute(QStringLiteral("value")).toDouble();
            }
    // Curvas de nível: calculadas uma vez só se alguma vista as mostra.
    const bool anyContour = st.visible(QStringLiteral("majorContour")) || st.visible(QStringLiteral("minorContour"))
                            || st.visible(QStringLiteral("model.majorContour")) || st.visible(QStringLiteral("model.minorContour"));
    std::vector<EntityPtr> raw;
    contours(mesh->verts, mesh->tris, lo, hi, file, raw, &minor, &major, minorWanted, majorWanted);
    if (anyContour)
        for (const EntityPtr& e : raw) {
            const bool isMajor = e->props.layer == kTopoMajor;
            styled(e, isMajor ? QStringLiteral("majorContour") : QStringLiteral("minorContour"), out);
            styled(e, isMajor ? QStringLiteral("model.majorContour") : QStringLiteral("model.minorContour"), c->model);
        }
    // Análise (faixas de cota e de declividade, setas): só se o estilo mostra.
    const bool showElev = st.visible(QStringLiteral("elevations")), showSlope = st.visible(QStringLiteral("slopes")),
               showArrows = st.visible(QStringLiteral("slopeArrows"));
    const surfanalysis::Analysis analysis = surfanalysis::read(sf);
    if (showElev || showSlope || showArrows) {
        std::vector<surfanalysis::V3> vs;
        vs.reserve(mesh->verts.size());
        for (const auto& v : mesh->verts)
            vs.push_back({v.x, v.y, v.z});
        auto bands = [&](const std::vector<surfanalysis::Range>& ranges, bool bySlope, const QString& key) {
            const std::vector<int> cls = surfanalysis::classify(vs, mesh->tris, ranges, bySlope);
            std::vector<std::vector<std::vector<WorldPoint>>> loops(ranges.size());
            for (size_t i = 0; i < cls.size(); ++i)
                if (cls[i] >= 0) {
                    const auto& t = mesh->tris[i];
                    loops[size_t(cls[i])].push_back({{vs[size_t(t[0])].x, vs[size_t(t[0])].y},
                                                     {vs[size_t(t[1])].x, vs[size_t(t[1])].y},
                                                     {vs[size_t(t[2])].x, vs[size_t(t[2])].y}});
                }
            for (size_t r = 0; r < ranges.size(); ++r) {
                if (loops[r].empty())
                    continue;
                auto h = std::make_shared<HatchEntity>(std::move(loops[r]), QStringLiteral("SOLID"), 1.0, 0.0);
                if (auto e = civilstyle::apply(h, st, key)) {
                    e->props.color = Color::fromIndex(ranges[r].color);
                    out.push_back(e);
                }
            }
        };
        const std::vector<surfanalysis::Range> elevRanges = analysis.elevations.empty() ? surfanalysis::equalRanges(lo, hi, 8, false) : analysis.elevations;
        const std::vector<surfanalysis::Range> slopeRanges = analysis.slopes.empty() ? surfanalysis::defaultSlopeRanges() : analysis.slopes;
        if (showElev)
            bands(elevRanges, false, QStringLiteral("elevations"));
        if (showSlope)
            bands(slopeRanges, true, QStringLiteral("slopes"));
        if (showArrows) {
            // Uma seta por triângulo (no máximo ~20000), no centro, para o lado que desce.
            const size_t stride = std::max<size_t>(1, mesh->tris.size() / 20000);
            const double wanted = st.param(QStringLiteral("arrowLength"));
            const std::vector<int> cls = surfanalysis::classify(vs, mesh->tris, slopeRanges, true);
            for (size_t i = 0; i < mesh->tris.size(); i += stride) {
                const auto& t = mesh->tris[i];
                const auto &a = vs[size_t(t[0])], &b = vs[size_t(t[1])], &cc = vs[size_t(t[2])];
                WorldPoint d;
                if (surfanalysis::slopePercent(a, b, cc, &d) < 1e-6)
                    continue;
                const double area = std::abs((b.x - a.x) * (cc.y - a.y) - (b.y - a.y) * (cc.x - a.x)) / 2;
                const double L = wanted > 0 ? wanted : 0.6 * std::sqrt(area);
                const WorldPoint m{(a.x + b.x + cc.x) / 3, (a.y + b.y + cc.y) / 3};
                const WorldPoint tail{m.x - d.x * L / 2, m.y - d.y * L / 2}, tip{m.x + d.x * L / 2, m.y + d.y * L / 2};
                const WorldPoint n{-d.y, d.x};
                const double hs = L * 0.3;
                auto arrow = std::make_shared<PolylineEntity>(
                    std::vector<WorldPoint>{tail, tip, {tip.x - d.x * hs + n.x * hs * 0.5, tip.y - d.y * hs + n.y * hs * 0.5}, tip,
                                            {tip.x - d.x * hs - n.x * hs * 0.5, tip.y - d.y * hs - n.y * hs * 0.5}},
                    false);
                if (auto e = civilstyle::apply(arrow, st, QStringLiteral("slopeArrows"))) {
                    if (cls[i] >= 0)
                        e->props.color = Color::fromIndex(slopeRanges[size_t(cls[i])].color);
                    out.push_back(e);
                }
            }
        }
    }
    // Áreas 2D e 3D e cota média (pela área).
    double a2 = 0, a3 = 0, zsum = 0;
    for (const auto& t : mesh->tris) {
        const auto& p = mesh->verts[size_t(t[0])];
        const auto& q = mesh->verts[size_t(t[1])];
        const auto& r = mesh->verts[size_t(t[2])];
        const double ux = q.x - p.x, uy = q.y - p.y, uz = q.z - p.z, vx = r.x - p.x, vy = r.y - p.y, vz = r.z - p.z;
        const double flat = std::abs(ux * vy - uy * vx) / 2;
        a2 += flat;
        a3 += std::sqrt(std::pow(uy * vz - uz * vy, 2) + std::pow(uz * vx - ux * vz, 2) + std::pow(ux * vy - uy * vx, 2)) / 2;
        zsum += flat * (p.z + q.z + r.z) / 3;
    }
    const QString cat = tr("Surface");
    info(*c, cat, tr("Name"), name);
    if (const QString d = sf.attribute(QStringLiteral("desc")); !d.isEmpty())
        info(*c, cat, tr("Description"), d);
    info(*c, cat, tr("Type"), tr("TIN surface"));
    info(*c, cat, tr("Style"), st.name);
    const QString stats = tr("Statistics");
    info(*c, stats, tr("Number of points"), QString::number(mesh->verts.size()));
    info(*c, stats, tr("Number of triangles"), QString::number(mesh->tris.size()));
    info(*c, stats, tr("Minimum elevation"), num(lo, 3));
    info(*c, stats, tr("Maximum elevation"), num(hi, 3));
    info(*c, stats, tr("Mean elevation"), num(a2 > 0 ? zsum / a2 : (lo + hi) / 2, 3));
    info(*c, stats, tr("2D area"), num(a2, 2) + QStringLiteral(" m²"));
    info(*c, stats, tr("3D area"), num(a3, 2) + QStringLiteral(" m²"));
    info(*c, stats, tr("Border length"), num(perimeter, 2) + QStringLiteral(" m"));
    if (minor > 0) {
        const QString cont = tr("Contours");
        info(*c, cont, tr("Minor interval"), num(minor, 2) + QStringLiteral(" m"));
        info(*c, cont, tr("Major interval"), num(major, 2) + QStringLiteral(" m"));
    }
    return c;
}

void pointEntities(const QString& file, const QDomElement& cg, std::vector<EntityPtr>& out, const civilstyle::Style& st,
                   const std::map<QString, QByteArray>* civilMap)
{
    const int markerType = int(std::llround(st.param(QStringLiteral("markerType"))));
    const double ms = st.param(QStringLiteral("markerSize")) / 2;
    const civilstyle::Style ls = civilstyle::labelStyle(civilMap, st, QStringLiteral("label"));
    walk(cg, [&](const QDomElement& e) {
        if (e.tagName() != QLatin1String("CgPoint"))
            return;
        WorldPoint p;
        double z = 0;
        if (!point(e, p, &z))
            return;
        const QString name = e.attribute(QStringLiteral("name"));
        auto c = civil(CivilEntity::Kind::Point, name, kPoints, file);
        c->useSnapItems = true;
        c->ownModel = true;
        // Marca: X, +, círculo ou círculo com X (estilo), na planta e no modelo 3D (na cota).
        auto marker = [&](const QString& key, std::vector<EntityPtr>& to) {
            if (!st.visible(key))
                return;
            auto pt = std::make_shared<PointEntity>(p);
            pt->elevation = z;
            to.push_back(civilstyle::apply(pt, st, key));
            auto line = [&](WorldPoint a, WorldPoint b) {
                auto l = std::make_shared<LineEntity>(a, b);
                l->elevation = z;
                l->endZ = z;
                to.push_back(civilstyle::apply(l, st, key));
            };
            if (markerType == 0 || markerType == 3) {
                const double d = markerType == 3 ? ms * 0.7071 : ms;
                line({p.x - d, p.y - d}, {p.x + d, p.y + d});
                line({p.x - d, p.y + d}, {p.x + d, p.y - d});
            } else if (markerType == 1) {
                line({p.x - ms, p.y}, {p.x + ms, p.y});
                line({p.x, p.y - ms}, {p.x, p.y + ms});
            }
            if (markerType >= 2) {
                auto circle = std::make_shared<CircleEntity>(p, ms);
                circle->elevation = z;
                to.push_back(civilstyle::apply(circle, st, key));
            }
        };
        marker(QStringLiteral("marker"), c->items);
        if (!c->items.empty())
            c->snapItems.push_back(0);
        marker(QStringLiteral("model.marker"), c->model);
        const QString desc = e.attribute(QStringLiteral("desc"), e.attribute(QStringLiteral("code")));
        const QString text = civilstyle::labelText(
            ls, {{QStringLiteral("Number"), name}, {QStringLiteral("Elevation"), QVariant(z)}, {QStringLiteral("Description"), desc},
                 {QStringLiteral("Easting"), QVariant(p.x)}, {QStringLiteral("Northing"), QVariant(p.y)},
                 {QStringLiteral("Group"), cg.attribute(QStringLiteral("name"))}});
        if (auto t = civilstyle::labelEntity(ls, {p.x + ms + 0.15, p.y + ms + 0.15}, 0, text, 0.8))
            c->items.push_back(t);
        if (c->items.empty())
            return;
        const QString cat = tr("COGO Point");
        info(*c, cat, tr("Point number"), name);
        info(*c, cat, tr("Easting"), num(p.x, 3));
        info(*c, cat, tr("Northing"), num(p.y, 3));
        info(*c, cat, tr("Point elevation"), num(z, 3));
        info(*c, cat, tr("Raw description"), desc);
        if (const QString group = cg.attribute(QStringLiteral("name")); !group.isEmpty())
            info(*c, cat, tr("Point group"), group);
        info(*c, cat, tr("Style"), st.name);
        out.push_back(c);
    });
}

void parcelEntities(const QString& file, const QDomElement& col, std::vector<EntityPtr>& out, const civilstyle::Style& st,
                    const std::map<QString, QByteArray>* civilMap = nullptr)
{
    const civilstyle::Style ls = civilstyle::labelStyle(civilMap, st, QStringLiteral("area"));
    for (const QDomElement& pc : children(col, QStringLiteral("Parcel"))) {
        const Geom g = coordGeom(pc.firstChildElement(QStringLiteral("CoordGeom")));
        if (g.pts.size() < 3)
            continue;
        std::vector<WorldPoint> pts = g.pts;
        std::vector<double> bulges = g.bulges;
        if (dist(pts.front(), pts.back()) < 1e-6)
            pts.pop_back();
        bulges.resize(pts.size(), 0.0);
        const QString name = pc.attribute(QStringLiteral("name"));
        auto c = civil(CivilEntity::Kind::Parcel, name, kParcels, file);
        auto pl = std::make_shared<PolylineEntity>(pts, true);
        pl->bulges = bulges;
        c->useSnapItems = true;
        if (auto b = civilstyle::apply(pl, st, QStringLiteral("boundary"))) {
            c->items.push_back(b);
            c->snapItems.push_back(0);
        }
        WorldPoint ctr;
        if (!point(pc.firstChildElement(QStringLiteral("Center")), ctr)) {
            for (const WorldPoint& q : pts) {
                ctr.x += q.x / double(pts.size());
                ctr.y += q.y / double(pts.size());
            }
        }
        const QString text = civilstyle::labelText(
            ls, {{QStringLiteral("Name"), name}, {QStringLiteral("Area"), QVariant(pl->area())}, {QStringLiteral("AreaHa"), QVariant(pl->area() / 10000.0)},
                 {QStringLiteral("Perimeter"), QVariant(pl->length())}, {QStringLiteral("Site"), col.attribute(QStringLiteral("name"))}});
        if (auto t = civilstyle::labelEntity(ls, ctr, 0, text, 1.5))
            c->items.push_back(t);
        const QString cat = tr("Parcel");
        info(*c, cat, tr("Name"), name);
        if (const QString d = pc.attribute(QStringLiteral("desc")); !d.isEmpty())
            info(*c, cat, tr("Description"), d);
        if (const QString site = col.attribute(QStringLiteral("name")); !site.isEmpty())
            info(*c, cat, tr("Site"), site);
        info(*c, cat, tr("Area"), num(pl->area(), 2) + QStringLiteral(" m²"));
        info(*c, cat, tr("Area (ha)"), num(pl->area() / 10000.0, 4) + QStringLiteral(" ha"));
        info(*c, cat, tr("Perimeter"), num(pl->length(), 2) + QStringLiteral(" m"));
        info(*c, cat, tr("Segments"), QString::number(pts.size()));
        out.push_back(c);
    }
}

// Cilindro (tubo, poço) entre dois pontos 3D, como malha.
std::shared_ptr<ModelerEntity> cylinder(const ModelerEntity::V3& a, const ModelerEntity::V3& b, double r, const QString& layer)
{
    const double dx = b.x - a.x, dy = b.y - a.y, dz = b.z - a.z, L = std::sqrt(dx * dx + dy * dy + dz * dz);
    if (L < 1e-9 || r <= 0)
        return nullptr;
    auto m = std::make_shared<ModelerEntity>();
    m->dxfType = QStringLiteral("MESH");
    m->props.layer = layer;
    const double ax = dx / L, ay = dy / L, az = dz / L;
    // Dois vetores perpendiculares ao eixo.
    double ux = 0, uy = 0, uz = 0;
    if (std::abs(az) < 0.9) {
        ux = -ay;
        uy = ax;
    } else {
        uy = -az;
        uz = ay;
    }
    const double ul = std::sqrt(ux * ux + uy * uy + uz * uz);
    ux /= ul;
    uy /= ul;
    uz /= ul;
    const double vx = ay * uz - az * uy, vy = az * ux - ax * uz, vz = ax * uy - ay * ux;
    const int n = 16;
    for (int end = 0; end < 2; ++end) {
        const ModelerEntity::V3& o = end ? b : a;
        for (int k = 0; k < n; ++k) {
            const double t = 2 * kPi * k / n, cs = std::cos(t) * r, sn = std::sin(t) * r;
            m->verts.push_back({o.x + ux * cs + vx * sn, o.y + uy * cs + vy * sn, o.z + uz * cs + vz * sn});
        }
    }
    m->verts.push_back(a);
    m->verts.push_back(b);
    const int ca = 2 * n, cb = 2 * n + 1;
    for (int k = 0; k < n; ++k) {
        const int k1 = (k + 1) % n;
        m->tris.push_back({k, k1, n + k1});
        m->tris.push_back({k, n + k1, n + k});
        m->tris.push_back({ca, k1, k});
        m->tris.push_back({cb, n + k, n + k1});
        m->edges.push_back({k, k1});
        m->edges.push_back({n + k, n + k1});
    }
    for (int k = 0; k < n; k += n / 4)
        m->edges.push_back({k, n + k});
    m->fverts = m->verts;
    return m;
}

double diameterFactor(const QDomElement& anyChild)
{
    // Unidade dos diâmetros (Units/Metric@diameterUnit): milímetros no padrão métrico.
    const QDomElement units = anyChild.ownerDocument().documentElement().firstChildElement(QStringLiteral("Units"));
    for (const QDomElement& u : children(units)) {
        const QString d = u.attribute(QStringLiteral("diameterUnit")).toLower();
        if (d == QLatin1String("millimeter"))
            return 0.001;
        if (d == QLatin1String("centimeter"))
            return 0.01;
        if (d == QLatin1String("inch"))
            return 0.0254;
        if (d == QLatin1String("foot"))
            return 0.3048;
    }
    return 1.0;
}

void pipeEntities(const QString& file, const QDomElement& net, std::vector<EntityPtr>& out, const civilstyle::Style& sty,
                  const std::map<QString, QByteArray>* civilMap)
{
    const civilstyle::Style structLabel = civilstyle::labelStyle(civilMap, sty, QStringLiteral("structure"));
    const civilstyle::Style pipeLabel = civilstyle::labelStyle(civilMap, sty, QStringLiteral("pipe"));
    const QString network = net.attribute(QStringLiteral("name"));
    const double unit = diameterFactor(net);
    struct St
    {
        WorldPoint c;
        double rim = 0, sump = 0, dia = 0;
        std::map<QString, double> inverts; // tubo -> cota da geratriz inferior
        QStringList pipes;
    };
    std::map<QString, St> structs;
    const std::vector<QDomElement> structEls = children(net.firstChildElement(QStringLiteral("Structs")), QStringLiteral("Struct"));
    for (const QDomElement& s : structEls) {
        St st;
        double cz = 0;
        if (!point(s.firstChildElement(QStringLiteral("Center")), st.c, &cz))
            continue;
        st.rim = s.hasAttribute(QStringLiteral("elevRim")) ? s.attribute(QStringLiteral("elevRim")).toDouble() : cz;
        st.sump = s.hasAttribute(QStringLiteral("elevSump")) ? s.attribute(QStringLiteral("elevSump")).toDouble() : st.rim - 1.5;
        st.dia = s.firstChildElement(QStringLiteral("CircStruct")).attribute(QStringLiteral("diameter")).toDouble() * unit;
        if (st.dia <= 0)
            st.dia = s.firstChildElement(QStringLiteral("RectStruct")).attribute(QStringLiteral("length")).toDouble() * unit;
        if (st.dia <= 0)
            st.dia = 1.0;
        for (const QDomElement& inv : children(s, QStringLiteral("Invert")))
            st.inverts[inv.attribute(QStringLiteral("refPipe"))] = inv.attribute(QStringLiteral("elev")).toDouble();
        structs[s.attribute(QStringLiteral("name"))] = st;
    }
    for (const QDomElement& p : children(net.firstChildElement(QStringLiteral("Pipes")), QStringLiteral("Pipe"))) {
        const QString name = p.attribute(QStringLiteral("name"));
        const auto a = structs.find(p.attribute(QStringLiteral("refStart")));
        const auto b = structs.find(p.attribute(QStringLiteral("refEnd")));
        if (a == structs.end() || b == structs.end())
            continue;
        a->second.pipes << name;
        b->second.pipes << name;
        double dia = p.firstChildElement(QStringLiteral("CircPipe")).attribute(QStringLiteral("diameter")).toDouble() * unit;
        if (dia <= 0)
            dia = p.firstChildElement(QStringLiteral("RectPipe")).attribute(QStringLiteral("height")).toDouble() * unit;
        if (dia <= 0)
            dia = 0.3;
        const double L2 = dist(a->second.c, b->second.c);
        // Cotas da geratriz inferior: Invert das estruturas; senão o fundo da de início e a declividade.
        const bool slopeGiven = p.hasAttribute(QStringLiteral("slope"));
        const double slopeAttr = p.attribute(QStringLiteral("slope")).toDouble();
        double inv0 = a->second.inverts.count(name) ? a->second.inverts[name] : a->second.sump;
        double inv1 = b->second.inverts.count(name) ? b->second.inverts[name] : slopeGiven ? inv0 - slopeAttr * L2 : b->second.sump;
        if (p.hasAttribute(QStringLiteral("elevStart")))
            inv0 = p.attribute(QStringLiteral("elevStart")).toDouble();
        if (p.hasAttribute(QStringLiteral("elevEnd")))
            inv1 = p.attribute(QStringLiteral("elevEnd")).toDouble();
        a->second.inverts.emplace(name, inv0);
        b->second.inverts.emplace(name, inv1);
        auto c = civil(CivilEntity::Kind::Pipe, name, kPipes, file);
        // Planta: duas linhas na largura do tubo e o eixo, de parede a parede das estruturas.
        const WorldPoint d{(b->second.c.x - a->second.c.x) / std::max(L2, 1e-9), (b->second.c.y - a->second.c.y) / std::max(L2, 1e-9)};
        const WorldPoint nrm{-d.y, d.x};
        const WorldPoint s0{a->second.c.x + d.x * a->second.dia / 2, a->second.c.y + d.y * a->second.dia / 2};
        const WorldPoint s1{b->second.c.x - d.x * b->second.dia / 2, b->second.c.y - d.y * b->second.dia / 2};
        for (double side : {-1.0, 1.0}) {
            const double o = side * dia / 2;
            auto l = std::make_shared<LineEntity>(WorldPoint{s0.x + nrm.x * o, s0.y + nrm.y * o}, WorldPoint{s1.x + nrm.x * o, s1.y + nrm.y * o});
            l->elevation = inv0 + dia / 2;
            l->endZ = inv1 + dia / 2;
            if (auto w = civilstyle::apply(l, sty, QStringLiteral("pipeWalls")))
                c->items.push_back(w);
        }
        auto axis = std::make_shared<LineEntity>(s0, s1);
        axis->elevation = inv0 + dia / 2;
        axis->endZ = inv1 + dia / 2;
        c->useSnapItems = true;
        if (auto ax = civilstyle::apply(axis, sty, QStringLiteral("pipeAxis"))) {
            c->items.push_back(ax);
            c->snapItems.push_back(c->items.size() - 1);
        }
        c->ownModel = true;
        if (sty.visible(QStringLiteral("model.pipe")))
            if (auto m = cylinder({a->second.c.x, a->second.c.y, inv0 + dia / 2}, {b->second.c.x, b->second.c.y, inv1 + dia / 2}, dia / 2, kPipes))
                c->model.push_back(civilstyle::apply(m, sty, QStringLiteral("model.pipe")));
        const double L3 = std::sqrt(L2 * L2 + (inv1 - inv0) * (inv1 - inv0));
        const double slope = L2 > 0 ? (inv0 - inv1) / L2 : 0;
        {
            // Label do tubo: no meio, ao longo do tubo, sem ficar de cabeça para baixo.
            const QString ptext = civilstyle::labelText(
                pipeLabel, {{QStringLiteral("Name"), name}, {QStringLiteral("Diameter"), QVariant(dia)}, {QStringLiteral("Length"), QVariant(L2)},
                            {QStringLiteral("Grade"), QVariant(slope * 100)}, {QStringLiteral("StartInvert"), QVariant(inv0)},
                            {QStringLiteral("EndInvert"), QVariant(inv1)}, {QStringLiteral("StartCover"), QVariant(a->second.rim - (inv0 + dia))},
                            {QStringLiteral("EndCover"), QVariant(b->second.rim - (inv1 + dia))},
                            {QStringLiteral("Material"), p.attribute(QStringLiteral("material"))}, {QStringLiteral("Network"), network}});
            double ang = std::atan2(d.y, d.x);
            WorldPoint up = nrm;
            if (std::cos(ang) < -1e-9 || (std::abs(std::cos(ang)) <= 1e-9 && std::sin(ang) < 0)) {
                ang += 3.14159265358979323846;
                up = {-nrm.x, -nrm.y};
            }
            const double gap = dia / 2 + 0.3;
            const WorldPoint mid{(s0.x + s1.x) / 2 + up.x * gap, (s0.y + s1.y) / 2 + up.y * gap};
            if (auto t = civilstyle::labelEntity(pipeLabel, mid, ang, ptext, 0.8))
                c->items.push_back(t);
        }
        const QString cat = tr("Pipe");
        info(*c, cat, tr("Name"), name);
        info(*c, cat, tr("Network"), network);
        info(*c, cat, tr("Start structure"), p.attribute(QStringLiteral("refStart")));
        info(*c, cat, tr("End structure"), p.attribute(QStringLiteral("refEnd")));
        if (const QString m = p.attribute(QStringLiteral("material")); !m.isEmpty())
            info(*c, cat, tr("Material"), m);
        const QString geo = tr("Geometry");
        info(*c, geo, tr("Inner diameter"), num(dia * 1000, 0) + QStringLiteral(" mm"));
        info(*c, geo, tr("2D length (center to center)"), num(L2, 3) + QStringLiteral(" m"));
        info(*c, geo, tr("3D length (center to center)"), num(L3, 3) + QStringLiteral(" m"));
        info(*c, geo, tr("Slope"), num(slope * 100, 3) + QStringLiteral(" %"));
        info(*c, geo, tr("Start invert elevation"), num(inv0, 3));
        info(*c, geo, tr("End invert elevation"), num(inv1, 3));
        info(*c, geo, tr("Start cover"), num(a->second.rim - (inv0 + dia), 3) + QStringLiteral(" m"));
        info(*c, geo, tr("End cover"), num(b->second.rim - (inv1 + dia), 3) + QStringLiteral(" m"));
        out.push_back(c);
    }
    for (const QDomElement& s : structEls) {
        const QString name = s.attribute(QStringLiteral("name"));
        const auto it = structs.find(name);
        if (it == structs.end())
            continue;
        const St& st = it->second;
        auto c = civil(CivilEntity::Kind::Structure, name, kStructs, file);
        auto circle = std::make_shared<CircleEntity>(st.c, std::max(st.dia / 2, 0.3));
        circle->elevation = st.rim;
        if (auto o = civilstyle::apply(circle, sty, QStringLiteral("structure"))) {
            c->items.push_back(o);
            auto inner = std::make_shared<CircleEntity>(st.c, std::max(st.dia / 2, 0.3) * 0.55);
            inner->elevation = st.rim;
            c->items.push_back(civilstyle::apply(inner, sty, QStringLiteral("structure")));
        }
        const QString stext = civilstyle::labelText(
            structLabel, {{QStringLiteral("Name"), name}, {QStringLiteral("Rim"), QVariant(st.rim)}, {QStringLiteral("Sump"), QVariant(st.sump)},
                          {QStringLiteral("Depth"), QVariant(st.rim - st.sump)}, {QStringLiteral("Diameter"), QVariant(st.dia)},
                          {QStringLiteral("Network"), network}});
        if (auto t = civilstyle::labelEntity(structLabel, {st.c.x + st.dia / 2 + 0.3, st.c.y + 0.3}, 0, stext, 1.0))
            c->items.push_back(t);
        c->ownModel = true;
        if (sty.visible(QStringLiteral("model.structure")))
            if (auto m = cylinder({st.c.x, st.c.y, st.sump}, {st.c.x, st.c.y, st.rim}, st.dia / 2, kStructs))
                c->model.push_back(civilstyle::apply(m, sty, QStringLiteral("model.structure")));
        const QString cat = tr("Structure");
        info(*c, cat, tr("Name"), name);
        info(*c, cat, tr("Network"), network);
        info(*c, cat, tr("Connected pipes"), st.pipes.join(QStringLiteral(", ")));
        const QString geo = tr("Geometry");
        info(*c, geo, tr("Easting"), num(st.c.x, 3));
        info(*c, geo, tr("Northing"), num(st.c.y, 3));
        info(*c, geo, tr("Diameter"), num(st.dia, 3) + QStringLiteral(" m"));
        info(*c, geo, tr("Rim elevation"), num(st.rim, 3));
        info(*c, geo, tr("Sump elevation"), num(st.sump, 3));
        info(*c, geo, tr("Depth"), num(st.rim - st.sump, 3) + QStringLiteral(" m"));
        for (const auto& [pipe, z] : st.inverts)
            info(*c, tr("Inverts"), pipe, num(z, 3));
        out.push_back(c);
    }
}

} // namespace

// ---------------------------------------------------------------- Eixo e TIN para objetos por estaca

bool path(const QByteArray& xml, Path& out)
{
    QDomDocument doc;
    if (!doc.setContent(xml))
        return false;
    QString t;
    const QDomElement col = itemOf(doc, &t);
    if (t != QLatin1String("Alignments"))
        return false;
    const QDomElement al = col.firstChildElement(QStringLiteral("Alignment"));
    const Geom g = coordGeom(al.firstChildElement(QStringLiteral("CoordGeom")));
    if (g.pts.size() < 2)
        return false;
    PolylineEntity pl(g.pts, false);
    pl.bulges = g.bulges;
    const PolylineEntity flat = pl.flattened();
    out = Path();
    out.name = al.attribute(QStringLiteral("name"));
    out.staStart = al.attribute(QStringLiteral("staStart")).toDouble();
    out.pts = flat.points;
    out.cum = {0.0};
    for (size_t i = 1; i < out.pts.size(); ++i)
        out.cum.push_back(out.cum.back() + dist(out.pts[i - 1], out.pts[i]));
    out.length = al.hasAttribute(QStringLiteral("length")) ? al.attribute(QStringLiteral("length")).toDouble() : g.length;
    if (out.length <= 0)
        out.length = out.cum.back();
    out.scale = out.cum.back() / std::max(out.length, 1e-9);
    for (const Pvi& v : designPvis(al, &out.profile))
        out.pvis.push_back({v.sta, v.z, v.len});
    return true;
}

bool Path::at(double station, WorldPoint& p, double& direction) const
{
    if (pts.size() < 2 || station < staStart - 1e-6 || station > staEnd() + 1e-6)
        return false;
    const double total = cum.back();
    const double along = std::clamp((station - staStart) * scale, 0.0, total);
    size_t i = size_t(std::upper_bound(cum.begin(), cum.end(), along) - cum.begin());
    i = std::clamp<size_t>(i, 1, pts.size() - 1);
    const WorldPoint a = pts[i - 1], b = pts[i];
    const double seg = std::max(cum[i] - cum[i - 1], 1e-12), u = (along - cum[i - 1]) / seg;
    p = {a.x + (b.x - a.x) * u, a.y + (b.y - a.y) * u};
    direction = std::atan2(b.y - a.y, b.x - a.x);
    return true;
}

double Path::grade(double station) const
{
    std::vector<Pvi> v;
    for (const auto& q : pvis)
        v.push_back({q[0], q[1], q[2]});
    return gradeElevation(v, station);
}

bool Path::stationOf(const WorldPoint& p, double& station, double& offset) const
{
    double best = 1e300;
    for (size_t i = 1; i < pts.size(); ++i) {
        const WorldPoint a = pts[i - 1], b = pts[i];
        const double dx = b.x - a.x, dy = b.y - a.y, L2 = dx * dx + dy * dy;
        const double u = L2 > 0 ? std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / L2, 0.0, 1.0) : 0.0;
        const WorldPoint q{a.x + dx * u, a.y + dy * u};
        const double d = dist(p, q);
        if (d < best) {
            best = d;
            station = staStart + (cum[i - 1] + std::sqrt(L2) * u) / scale;
            offset = ((p.x - a.x) * dy - (p.y - a.y) * dx) >= 0 ? d : -d; // + à direita
        }
    }
    return best < 1e299;
}

double ParcelDef::area() const
{
    PolylineEntity pl(pts, true);
    pl.bulges = bulges;
    pl.bulges.resize(pts.size(), 0.0);
    return pl.area();
}

double ParcelDef::perimeter() const
{
    PolylineEntity pl(pts, true);
    pl.bulges = bulges;
    pl.bulges.resize(pts.size(), 0.0);
    return pl.length();
}

std::vector<ParcelDef> parcelsOf(const QByteArray& xml, QString* site)
{
    std::vector<ParcelDef> out;
    QDomDocument doc;
    if (!doc.setContent(xml))
        return out;
    QString t;
    const QDomElement col = itemOf(doc, &t);
    if (t != QLatin1String("Parcels"))
        return out;
    if (site)
        *site = col.attribute(QStringLiteral("name"));
    for (const QDomElement& pc : children(col, QStringLiteral("Parcel"))) {
        const Geom g = coordGeom(pc.firstChildElement(QStringLiteral("CoordGeom")));
        if (g.pts.size() < 3)
            continue;
        ParcelDef p;
        p.name = pc.attribute(QStringLiteral("name"));
        p.desc = pc.attribute(QStringLiteral("desc"));
        p.pts = g.pts;
        p.bulges = g.bulges;
        if (dist(p.pts.front(), p.pts.back()) < 1e-6)
            p.pts.pop_back();
        p.bulges.resize(p.pts.size(), 0.0);
        out.push_back(std::move(p));
    }
    return out;
}

QByteArray parcelsXml(const QString& site, const std::vector<ParcelDef>& parcels)
{
    QDomDocument doc;
    doc.setContent(civildesign::emptyItem(QStringLiteral("Parcels"), site));
    QDomElement col = doc.documentElement().firstChildElement(QStringLiteral("Parcels"));
    for (const ParcelDef& p : parcels) {
        if (p.pts.size() < 3)
            continue;
        QDomElement pc = doc.createElement(QStringLiteral("Parcel"));
        pc.setAttribute(QStringLiteral("name"), p.name);
        if (!p.desc.isEmpty())
            pc.setAttribute(QStringLiteral("desc"), p.desc);
        pc.setAttribute(QStringLiteral("area"), QString::number(p.area(), 'f', 4));
        col.appendChild(pc);
        std::vector<WorldPoint> pts = p.pts;
        std::vector<double> b = p.bulges;
        b.resize(pts.size(), 0.0);
        pts.push_back(pts.front());
        QDomElement cg = doc.createElement(QStringLiteral("CoordGeom"));
        pc.appendChild(cg);
        civildesign::writeCoordGeom(doc, cg, civildesign::fromPolyline(pts, b));
    }
    return doc.toByteArray(1);
}

bool tin(const QByteArray& xml, Tin& out)
{
    QDomDocument doc;
    if (!doc.setContent(xml))
        return false;
    QString t;
    const QDomElement col = itemOf(doc, &t);
    if (t != QLatin1String("Surfaces"))
        return false;
    const QDomElement sf = col.firstChildElement(QStringLiteral("Surface"));
    const QDomElement def = sf.firstChildElement(QStringLiteral("Definition"));
    out = Tin();
    out.name = sf.attribute(QStringLiteral("name"));
    std::unordered_map<QString, int> index;
    for (const QDomElement& p : children(def.firstChildElement(QStringLiteral("Pnts")), QStringLiteral("P"))) {
        const std::vector<double> v = numbers(p.text());
        if (v.size() < 3)
            continue;
        index[p.attribute(QStringLiteral("id"))] = int(out.v.size());
        out.v.push_back({v[1], v[0], v[2]});
    }
    for (const QDomElement& f : children(def.firstChildElement(QStringLiteral("Faces")), QStringLiteral("F"))) {
        if (f.attribute(QStringLiteral("i")) == QLatin1String("1"))
            continue;
        const QStringList ids = f.text().split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
        if (ids.size() < 3)
            continue;
        std::array<int, 3> tri{};
        bool ok = true;
        for (int k = 0; k < 3 && ok; ++k) {
            const auto it = index.find(ids[k]);
            ok = it != index.end();
            if (ok)
                tri[size_t(k)] = it->second;
        }
        if (ok)
            out.t.push_back(tri);
    }
    return !out.t.empty();
}

void Tin::buildIndex() const
{
    m_start.clear();
    m_list.clear();
    if (t.empty())
        return;
    double x0 = 1e300, y0 = 1e300, x1 = -1e300, y1 = -1e300;
    for (const auto& p : v) {
        x0 = std::min(x0, p.x);
        y0 = std::min(y0, p.y);
        x1 = std::max(x1, p.x);
        y1 = std::max(y1, p.y);
    }
    // Umas 2 células por triângulo, no máximo 1000 x 1000.
    const double area = std::max((x1 - x0) * (y1 - y0), 1e-6);
    m_cell = std::max(std::sqrt(area / (2.0 * double(t.size()))), 1e-3);
    m_nx = std::clamp(int((x1 - x0) / m_cell) + 1, 1, 1000);
    m_ny = std::clamp(int((y1 - y0) / m_cell) + 1, 1, 1000);
    m_cell = std::max((x1 - x0) / m_nx, (y1 - y0) / m_ny) + 1e-9;
    m_x0 = x0;
    m_y0 = y0;
    const size_t n = size_t(m_nx) * size_t(m_ny);
    std::vector<int> count(n + 1, 0);
    auto each = [&](size_t k, auto&& f) {
        const auto &a = v[size_t(t[k][0])], &b = v[size_t(t[k][1])], &c = v[size_t(t[k][2])];
        const int i0 = std::clamp(int((std::min({a.x, b.x, c.x}) - m_x0) / m_cell), 0, m_nx - 1);
        const int i1 = std::clamp(int((std::max({a.x, b.x, c.x}) - m_x0) / m_cell), 0, m_nx - 1);
        const int j0 = std::clamp(int((std::min({a.y, b.y, c.y}) - m_y0) / m_cell), 0, m_ny - 1);
        const int j1 = std::clamp(int((std::max({a.y, b.y, c.y}) - m_y0) / m_cell), 0, m_ny - 1);
        for (int j = j0; j <= j1; ++j)
            for (int i = i0; i <= i1; ++i)
                f(size_t(j) * size_t(m_nx) + size_t(i));
    };
    for (size_t k = 0; k < t.size(); ++k)
        each(k, [&](size_t c) { ++count[c + 1]; });
    for (size_t c = 0; c < n; ++c)
        count[c + 1] += count[c];
    m_start = count;
    m_list.assign(size_t(count[n]), 0);
    for (size_t k = 0; k < t.size(); ++k)
        each(k, [&](size_t c) { m_list[size_t(count[c]++)] = int(k); });
}

bool Tin::elevation(double x, double y, double& z) const
{
    if (m_start.empty())
        buildIndex();
    if (m_start.empty())
        return false;
    const int i = int(std::floor((x - m_x0) / m_cell)), j = int(std::floor((y - m_y0) / m_cell));
    if (i < 0 || j < 0 || i >= m_nx || j >= m_ny)
        return false;
    const size_t cell = size_t(j) * size_t(m_nx) + size_t(i);
    for (int q = m_start[cell]; q < m_start[cell + 1]; ++q) {
        const auto& tri = t[size_t(m_list[size_t(q)])];
        const ModelerEntity::V3 &a = v[size_t(tri[0])], &b = v[size_t(tri[1])], &c = v[size_t(tri[2])];
        const double d = (b.y - c.y) * (a.x - c.x) + (c.x - b.x) * (a.y - c.y);
        if (std::abs(d) < 1e-12)
            continue;
        const double l1 = ((b.y - c.y) * (x - c.x) + (c.x - b.x) * (y - c.y)) / d;
        const double l2 = ((c.y - a.y) * (x - c.x) + (a.x - c.x) * (y - c.y)) / d;
        const double l3 = 1.0 - l1 - l2;
        if (l1 >= -1e-9 && l2 >= -1e-9 && l3 >= -1e-9) {
            z = l1 * a.z + l2 * b.z + l3 * c.z;
            return true;
        }
    }
    return false;
}

QString estaca(double station)
{
    const bool neg = station < 0;
    station = std::abs(station);
    long long e = static_cast<long long>(std::floor(station / 20.0 + 1e-9));
    double m = station - double(e) * 20.0;
    if (m < 0)
        m = 0;
    return (neg ? QStringLiteral("-") : QString()) + QStringLiteral("%1 + %2").arg(e).arg(QString::number(m, 'f', 2));
}

QString tag(const QString& file) { return QStringLiteral("CV;") + file; }

void regroup(std::vector<EntityPtr>& entities, const std::map<QString, QByteArray>& civil)
{
    std::vector<EntityPtr> keep;
    std::map<QString, std::shared_ptr<CivilEntity>> loose; // marca -> objeto refeito das partes
    std::vector<QString> order;
    for (EntityPtr& e : entities) {
        const QString file = fileOfTag(e->xinfo);
        if (!file.isEmpty() && civil.count(file))
            continue; // refeito do LandXML abaixo
        if (file.isEmpty() || e->type() == EntityType::Civil) {
            keep.push_back(std::move(e));
            continue;
        }
        auto& c = loose[e->xinfo];
        if (!c) {
            c = std::make_shared<CivilEntity>();
            c->xinfo = e->xinfo;
            c->file = file;
            const int bar = e->xinfo.indexOf(QLatin1Char('|'));
            c->name = bar < 0 ? file : e->xinfo.mid(bar + 1);
            c->props.layer = e->props.layer;
            c->space = e->space;
            using K = CivilEntity::Kind;
            // O nome de agora ou o de antes do padrão de layers (DXF antigo).
            const auto is = [&](const QString& now, const char* before) {
                return e->props.layer == now || e->props.layer == QLatin1String(before);
            };
            c->kind = file.startsWith(QLatin1String("Culvert"))     ? K::Culvert
                      : file.startsWith(QLatin1String("SurfaceDrain")) ? K::SurfaceDrain
                      : file.startsWith(QLatin1String("Alignment")) ? K::Alignment
                      : file.startsWith(QLatin1String("Surface")) ? K::Surface
                      : file.startsWith(QLatin1String("Parcels")) ? K::Parcel
                      : file.startsWith(QLatin1String("Points"))  ? K::Point
                      : is(kStructs, "C-UTIL-STRC")               ? K::Structure
                      : is(kPipes, "C-UTIL-PIPE")                 ? K::Pipe
                                                                  : K::Other;
            order.push_back(e->xinfo);
        }
        std::shared_ptr<Entity> part = e->clone();
        part->xinfo.clear();
        c->items.push_back(part);
    }
    for (const QString& key : order)
        keep.push_back(loose[key]);
    for (const auto& [file, xml] : civil)
        for (EntityPtr& e : landxml::entities(file, xml, &civil))
            keep.push_back(std::move(e));
    entities = std::move(keep);
}

QString fileOfTag(const QString& xinfo)
{
    if (!xinfo.startsWith(QLatin1String("CV;")))
        return QString();
    const int bar = xinfo.indexOf(QLatin1Char('|'), 3);
    return bar < 0 ? xinfo.mid(3) : xinfo.mid(3, bar - 3);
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
        if (r.tagName() != QLatin1String("LandXML"))
            continue; // estilos do InfoModel: não são LandXML
        if (root.isNull()) {
            out.appendChild(out.createProcessingInstruction(QStringLiteral("xml"), QStringLiteral("version=\"1.0\" encoding=\"UTF-8\"")));
            root = out.importNode(r, false).toElement();
            out.appendChild(root);
            for (const QDomElement& h : children(r))
                if (kHeader.contains(h.tagName()))
                    root.appendChild(out.importNode(h, true));
        }
        for (const QDomElement& c : children(r)) {
            if (c.tagName() == drainage::kCollection) {
                // Bueiro: vai como rede de tubulação (uma tubulação por linha), na unidade de diâmetro do arquivo.
                QDomElement metric = root.firstChildElement(QStringLiteral("Units")).firstChildElement(QStringLiteral("Metric"));
                if (metric.isNull()) {
                    QDomElement units = root.firstChildElement(QStringLiteral("Units"));
                    if (units.isNull()) {
                        units = out.createElement(QStringLiteral("Units"));
                        root.insertBefore(units, root.firstChild());
                    }
                    metric = out.createElement(QStringLiteral("Metric"));
                    metric.setAttribute(QStringLiteral("linearUnit"), QStringLiteral("meter"));
                    units.appendChild(metric);
                }
                QString du = metric.attribute(QStringLiteral("diameterUnit")).toLower();
                if (du.isEmpty()) {
                    du = QStringLiteral("millimeter");
                    metric.setAttribute(QStringLiteral("diameterUnit"), du);
                }
                const double perMeter = du == QLatin1String("millimeter") ? 1000.0 : du == QLatin1String("centimeter") ? 100.0
                                        : du == QLatin1String("inch") ? 1 / 0.0254 : du == QLatin1String("foot") ? 1 / 0.3048 : 1.0;
                QDomDocument nd;
                if (!nd.setContent(drainage::civil3dNetwork(xml, perMeter)))
                    continue;
                QDomElement nets;
                for (const QDomElement& o : children(root, QStringLiteral("PipeNetworks")))
                    nets = o;
                if (nets.isNull()) {
                    nets = out.createElement(QStringLiteral("PipeNetworks"));
                    root.appendChild(nets);
                }
                nets.appendChild(out.importNode(nd.documentElement(), true));
                continue;
            }
            if (kHeader.contains(c.tagName()) || c.tagName() == surfdrain::kCollection || c.tagName() == QLatin1String("InfoModelProfileViews")
                || c.tagName() == QLatin1String("InfoModelSampleLines") || c.tagName() == QLatin1String("InfoModelLabels")
                || c.tagName() == QLatin1String("InfoModelTable") || c.tagName() == QLatin1String("InfoModelCatchments") || c.tagName() == QLatin1String("InfoModelGrading")
                || c.tagName() == QLatin1String("InfoModelSurvey") || c.tagName() == QLatin1String("InfoModelAssembly")
                || c.tagName() == QLatin1String("InfoModelCorridor") || c.tagName() == QLatin1String("InfoModelSuperelevation")
                || c.tagName() == QLatin1String("InfoModelIntersection"))
                continue; // bueiros e vistas de perfil do InfoModel: o Civil 3D não conhece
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
    if (doc.documentElement().tagName() == QLatin1String("InfoModelStyles") || doc.documentElement().tagName() == layerstd::kRoot)
        return QStringLiteral("Styles");
    QString t;
    const QDomElement col = itemOf(doc, &t);
    const QDomElement first = col.firstChildElement();
    static const std::map<QString, QString> kinds = {{QStringLiteral("Alignments"), QStringLiteral("Alignment")},
                                                     {QStringLiteral("Surfaces"), QStringLiteral("Surface")},
                                                     {QStringLiteral("PipeNetworks"), QStringLiteral("PipeNetwork")},
                                                     {QStringLiteral("CgPoints"), QStringLiteral("Points")},
                                                     {QStringLiteral("Parcels"), QStringLiteral("Parcels")},
                                                     {drainage::kCollection, QStringLiteral("Culvert")},
                                                     {surfdrain::kCollection, QStringLiteral("SurfaceDrain")},
                                                     {QStringLiteral("InfoModelSampleLines"), QStringLiteral("SampleLines")},
                                                     {QStringLiteral("InfoModelLabels"), QStringLiteral("Labels")},
                                                     {QStringLiteral("InfoModelTable"), QStringLiteral("Table")},
                                                     {QStringLiteral("PlanFeatures"), QStringLiteral("FeatureLines")},
                                                     {QStringLiteral("InfoModelGrading"), QStringLiteral("Grading")},
                                                     {QStringLiteral("InfoModelSurvey"), QStringLiteral("Survey")},
                                                     {QStringLiteral("InfoModelAssembly"), QStringLiteral("Assembly")},
                                                     {QStringLiteral("InfoModelCorridor"), QStringLiteral("Corridor")},
                                                     {QStringLiteral("InfoModelSuperelevation"), QStringLiteral("Superelevation")},
                                                     {QStringLiteral("InfoModelIntersection"), QStringLiteral("Intersection")}};
    const auto k = kinds.find(t);
    const QString kind = k == kinds.end() ? QStringLiteral("Other") : k->second;
    if (name)
        *name = (kind == QLatin1String("Points") || kind == QLatin1String("Parcels") || kind == QLatin1String("Other") || kind == QLatin1String("Culvert") || kind == QLatin1String("SurfaceDrain")
                 || kind == QLatin1String("SampleLines") || kind == QLatin1String("Labels") || kind == QLatin1String("Table")
                 || kind == QLatin1String("FeatureLines") || kind == QLatin1String("Grading") || kind == QLatin1String("Survey")
                 || kind == QLatin1String("Assembly") || kind == QLatin1String("Corridor") || kind == QLatin1String("Superelevation")
                 || kind == QLatin1String("Intersection"))
                    ? col.attribute(QStringLiteral("name"), t)
                    : first.attribute(QStringLiteral("name"));
    return kind;
}

std::vector<EntityPtr> entities(const QString& file, const QByteArray& xml) { return entities(file, xml, nullptr); }

static std::vector<EntityPtr> build(const QString& file, const QByteArray& xml, const std::map<QString, QByteArray>* civil)
{
    std::vector<EntityPtr> out;
    if (civildesign::isProfileView(xml)) {
        if (auto c = profileViewEntity(file, xml, civil))
            out.push_back(c);
        return out;
    }
    if (drainage::isCatchments(xml))
        return drainage::catchmentEntities(file, xml, civil);
    if (drainage::isSections(xml))
        return drainage::sectionEntities(file, xml, civil);
    if (sections::isGroup(xml))
        return sections::entities(file, xml, civil);
    if (corridor::isCorridorItem(xml))
        return corridor::entities(file, xml, civil);
    if (survey::isSurvey(xml))
        return survey::entities(file, xml, civil);
    if (grading::isFeatureLines(xml) || grading::isGrading(xml))
        return grading::entities(file, xml, civil);
    if (annotations::isLabels(xml) || annotations::isTable(xml))
        return annotations::entities(file, xml, civil);
    QDomDocument doc;
    if (!doc.setContent(xml))
        return out;
    QString t;
    const QDomElement col = itemOf(doc, &t);
    auto style = [&](const char* kind, const QDomElement& item) {
        return civilstyle::styleFor(civil, QString::fromLatin1(kind), civilstyle::objectStyleOf(item));
    };
    if (t == QLatin1String("Alignments")) {
        for (const QDomElement& a : children(col, QStringLiteral("Alignment")))
            if (auto c = alignmentEntity(file, a, style("Alignment", a), civil))
                out.push_back(c);
    } else if (t == QLatin1String("Surfaces")) {
        for (const QDomElement& s : children(col, QStringLiteral("Surface")))
            if (auto c = surfaceEntity(file, s, style("Surface", s)))
                out.push_back(c);
    }
    else if (t == QLatin1String("CgPoints"))
        pointEntities(file, col, out, style("Point", col), civil);
    else if (t == QLatin1String("Parcels"))
        parcelEntities(file, col, out, style("Parcel", col), civil);
    else if (t == QLatin1String("PipeNetworks")) {
        const civilstyle::Style st = style("PipeNetwork", col);
        for (const QDomElement& n : children(col, QStringLiteral("PipeNetwork")))
            pipeEntities(file, n, out, st, civil);
    }
    else if (t == drainage::kCollection)
        return drainage::entities(file, xml, true, civil);
    else if (t == surfdrain::kCollection)
        return surfdrain::entities(file, xml, civil);
    return out;
}

std::vector<EntityPtr> entities(const QString& file, const QByteArray& xml, const std::map<QString, QByteArray>* civil)
{
    std::vector<EntityPtr> out = build(file, xml, civil);
    layerstd::applyNames(out, civil); // layers que o usuário renomeou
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
    if (t == drainage::kCollection)
        return drainage::summary(file, xml);
    if (t == surfdrain::kCollection)
        return surfdrain::summary(file, xml);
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
        int np = 0, nt = 0;
        double lo = 0, hi = 0;
        surfaceEntity(file, sf, civilstyle::standard(QStringLiteral("Surface")), &np, &nt, &lo, &hi);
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
        parcelEntities(file, col, tmp, civilstyle::standard(QStringLiteral("Parcel")));
        for (const EntityPtr& e : tmp)
            if (const Entity* pl0 = static_cast<const CivilEntity&>(*e).items.empty() ? nullptr : static_cast<const CivilEntity&>(*e).items.front().get();
                pl0 && pl0->type() == EntityType::Polyline) {
                const auto& pl = static_cast<const PolylineEntity&>(*pl0);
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
