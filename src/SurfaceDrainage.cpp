// Drenagem superficial (DNIT IPR-736) como objetos paramétricos. Veja SurfaceDrainage.h.
#include "SurfaceDrainage.h"

#include "CivilStyles.h"
#include "Drainage.h"
#include "Solid3D.h"

#include <QCoreApplication>
#include <QDomDocument>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

#include <algorithm>
#include <cmath>
#include <set>

namespace surfdrain {

namespace {

constexpr double kPi = 3.14159265358979323846;
using V3 = ModelerEntity::V3;

QString trd(const char* s) { return QCoreApplication::translate("drainage", s); }
QString num(double v, int decimals) { return QString::number(v, 'f', decimals); }

double cross(const std::pair<double, double>& o, const std::pair<double, double>& a, const std::pair<double, double>& b)
{
    return (a.first - o.first) * (b.second - o.second) - (a.second - o.second) * (b.first - o.first);
}

double signedArea(const std::vector<std::pair<double, double>>& p)
{
    double a = 0;
    for (size_t i = 0; i < p.size(); ++i) {
        const auto& u = p[i];
        const auto& v = p[(i + 1) % p.size()];
        a += u.first * v.second - v.first * u.second;
    }
    return a / 2;
}

// Triângulos de um polígono simples anti-horário (corte de orelhas): as pontas do corpo varrido.
std::vector<std::array<int, 3>> triangulate(const std::vector<std::pair<double, double>>& p)
{
    std::vector<std::array<int, 3>> out;
    std::vector<int> idx(p.size());
    for (size_t i = 0; i < p.size(); ++i)
        idx[i] = int(i);
    while (idx.size() > 3) {
        bool cut = false;
        for (size_t i = 0; i < idx.size(); ++i) {
            const int a = idx[(i + idx.size() - 1) % idx.size()], b = idx[i], c = idx[(i + 1) % idx.size()];
            const double turn = cross(p[size_t(a)], p[size_t(b)], p[size_t(c)]);
            if (turn <= 1e-9)
                continue; // côncavo ou alinhado (fica para depois: a malha não pode abrir)
            bool ear = true;
            for (int k : idx) {
                if (k == a || k == b || k == c)
                    continue;
                if (cross(p[size_t(a)], p[size_t(b)], p[size_t(k)]) >= 0 && cross(p[size_t(b)], p[size_t(c)], p[size_t(k)]) >= 0
                    && cross(p[size_t(c)], p[size_t(a)], p[size_t(k)]) >= 0) {
                    ear = false;
                    break;
                }
            }
            if (!ear)
                continue;
            out.push_back({a, b, c});
            idx.erase(idx.begin() + long(i));
            cut = true;
            break;
        }
        if (!cut)
            return out; // polígono que se cruza: fica o que deu
    }
    if (idx.size() == 3)
        out.push_back({idx[0], idx[1], idx[2]});
    return out;
}

// Base local em cada ponto do caminho: r = para a direita, já com a mitra da curva.
struct Station
{
    V3 p;
    double rx = 0, ry = 0;
    bool bend = false;
};

std::vector<Station> stations(const std::vector<V3>& path)
{
    std::vector<Station> out;
    const size_t n = path.size();
    for (size_t i = 0; i < n; ++i) {
        auto dirOf = [&](size_t a, size_t b, double& x, double& y) {
            x = path[b].x - path[a].x;
            y = path[b].y - path[a].y;
            const double l = std::hypot(x, y);
            x /= l;
            y /= l;
        };
        double ax = 0, ay = 0, bx = 0, by = 0;
        if (i > 0)
            dirOf(i - 1, i, ax, ay);
        if (i + 1 < n)
            dirOf(i, i + 1, bx, by);
        if (i == 0) {
            ax = bx;
            ay = by;
        } else if (i + 1 == n) {
            bx = ax;
            by = ay;
        }
        Station s;
        s.p = path[i];
        double mx = ay + by, my = -(ax + bx); // soma das normais à direita (dy, -dx)
        const double ml = std::hypot(mx, my);
        if (ml < 1e-6) {
            mx = ay;
            my = -ax;
        } else {
            mx /= ml;
            my /= ml;
        }
        const double c = std::max(0.25, mx * ay - my * ax); // cosseno da meia deflexão
        s.rx = mx / c;
        s.ry = my / c;
        s.bend = i > 0 && i + 1 < n && std::abs(ax * by - ay * bx) > 0.02;
        out.push_back(s);
    }
    return out;
}

V3 onSection(const Station& s, double x, double z) { return {s.p.x + s.rx * x, s.p.y + s.ry * x, s.p.z + z}; }

// Corpo da seção varrida pelo caminho (malha fechada, com mitra nas curvas).
std::shared_ptr<ModelerEntity> sweepMesh(const std::vector<Station>& st, std::vector<std::pair<double, double>> sec)
{
    if (st.size() < 2 || sec.size() < 3)
        return nullptr;
    if (signedArea(sec) < 0)
        std::reverse(sec.begin(), sec.end());
    auto m = std::make_shared<ModelerEntity>();
    const int n = int(sec.size()), last = int(st.size()) - 1;
    for (const Station& s : st)
        for (const auto& [x, z] : sec)
            m->verts.push_back(onSection(s, x, z));
    for (int i = 0; i <= last; ++i)
        for (int k = 0; k < n; ++k) {
            const int k1 = (k + 1) % n, a = i * n + k, b = i * n + k1;
            if (i == 0 || i == last || st[size_t(i)].bend)
                m->edges.push_back({a, b});
            if (i < last) {
                m->edges.push_back({a, a + n});
                m->tris.push_back({a, a + n, b + n});
                m->tris.push_back({a, b + n, b});
            }
        }
    for (const auto& t : triangulate(sec)) {
        m->tris.push_back({t[0], t[1], t[2]});                                           // começo: normal para trás
        m->tris.push_back({last * n + t[0], last * n + t[2], last * n + t[1]});           // fim
    }
    m->fverts = m->verts;
    return m;
}

const landxml::Tin* tinFor(const Drain& d, const std::map<QString, QByteArray>* civil)
{
    if (!civil || d.surfaceFile.isEmpty())
        return nullptr;
    const auto it = civil->find(d.surfaceFile);
    return it != civil->end() ? drainage::tinOf(d.surfaceFile, it->second) : nullptr;
}

double vertexZ(const Drain& d, const Vertex& v, const landxml::Tin* tin)
{
    double z = 0;
    if (!v.fixedZ && tin && tin->elevation(v.p.x, v.p.y, z))
        return z - d.depth;
    return v.z;
}

CivilProvider& provider()
{
    static CivilProvider p;
    return p;
}

std::vector<Device>& catalogStore()
{
    static std::vector<Device> list = [] {
        QFile f(QStringLiteral(":/drainage/dnit_ipr736_superficial.json"));
        return f.open(QIODevice::ReadOnly) ? parseCatalog(f.readAll()) : std::vector<Device>();
    }();
    return list;
}

Ring ringOf(const QJsonValue& v)
{
    Ring r;
    for (const QJsonValue& p : v.toArray())
        r.pts.push_back({p.toArray().at(0).toDouble(), p.toArray().at(1).toDouble()});
    return r;
}

std::vector<std::pair<QString, double>> pairsOf(const QJsonValue& v)
{
    std::vector<std::pair<QString, double>> out;
    for (const QJsonValue& p : v.toArray()) // [["a", 30], ...]: a ordem do álbum
        out.push_back({p.toArray().at(0).toString(), p.toArray().at(1).toDouble()});
    return out;
}

QString labelOfFlow(const Measure& m) { return m.grade < 0 ? trd("Against the drawing direction") : trd("In the drawing direction"); }

} // namespace

// ---------------------------------------------------------------- Catálogo

std::vector<Device> parseCatalog(const QByteArray& json, QString* source)
{
    std::vector<Device> out;
    const QJsonObject root = QJsonDocument::fromJson(json).object();
    if (source)
        *source = root.value(QStringLiteral("fonte")).toObject().value(QStringLiteral("publicacao")).toString();
    for (const QJsonValue& fv : root.value(QStringLiteral("familias")).toArray()) {
        const QJsonObject f = fv.toObject();
        for (const QJsonValue& dv : f.value(QStringLiteral("dispositivos")).toArray()) {
            const QJsonObject o = dv.toObject();
            Device d;
            d.code = o.value(QStringLiteral("codigo")).toString();
            d.family = f.value(QStringLiteral("codigo")).toString();
            d.familyName = f.value(QStringLiteral("nome")).toString();
            d.group = f.value(QStringLiteral("grupo")).toString();
            d.drawing = o.value(QStringLiteral("desenho")).toString(f.value(QStringLiteral("desenho")).toString());
            d.note = o.value(QStringLiteral("nota")).toString(f.value(QStringLiteral("nota")).toString());
            d.linear = f.value(QStringLiteral("tipo")).toString() != QLatin1String("ponto");
            d.dims = pairsOf(o.value(QStringLiteral("medidas")));
            d.quantities = pairsOf(o.value(QStringLiteral("consumos")));
            const QJsonArray inv = o.value(QStringLiteral("fundo")).toArray();
            d.invertX = inv.at(0).toDouble();
            d.invertZ = inv.at(1).toDouble();
            for (const QJsonValue& pv : o.value(QStringLiteral("pecas")).toArray()) {
                const QJsonObject p = pv.toObject();
                Part part;
                part.material = p.value(QStringLiteral("material")).toString(QStringLiteral("concrete"));
                part.profile = p.contains(QStringLiteral("perfil"));
                part.outline = ringOf(p.value(d.linear ? QStringLiteral("secao") : part.profile ? QStringLiteral("perfil") : QStringLiteral("planta")));
                for (const QJsonValue& h : p.value(QStringLiteral("furos")).toArray())
                    part.holes.push_back(ringOf(h));
                const QJsonArray range = p.value(part.profile ? QStringLiteral("y") : QStringLiteral("z")).toArray();
                part.from = range.at(0).toDouble();
                part.to = range.at(1).toDouble();
                if (part.outline.pts.size() >= 3)
                    d.parts.push_back(std::move(part));
            }
            if (!d.code.isEmpty() && !d.parts.empty())
                out.push_back(std::move(d));
        }
    }
    return out;
}

const std::vector<Device>& catalog() { return catalogStore(); }
void setCatalog(std::vector<Device> devices) { catalogStore() = std::move(devices); }

const Device* device(const QString& code)
{
    for (const Device& d : catalog())
        if (d.code.compare(code, Qt::CaseInsensitive) == 0)
            return &d;
    return nullptr;
}

QString materialLabel(const QString& m)
{
    if (m == QLatin1String("grass"))
        return trd("Grass");
    if (m == QLatin1String("stone"))
        return trd("Stone");
    if (m == QLatin1String("soil"))
        return trd("Compacted soil");
    if (m == QLatin1String("steel"))
        return trd("Steel");
    return trd("Concrete");
}

// ---------------------------------------------------------------- Item no desenho

QString fileName(const Drain& d)
{
    QString n = d.name;
    n.replace(QRegularExpression(QStringLiteral("[\\\\/:*?\"<>|]")), QStringLiteral("_"));
    return QStringLiteral("SurfaceDrain - %1.xml").arg(n);
}

bool isSurfaceDrain(const QByteArray& xml) { return xml.left(4096).contains("<" + kCollection.toLatin1()); }

QByteArray toXml(const Drain& d)
{
    QDomDocument doc;
    doc.appendChild(doc.createProcessingInstruction(QStringLiteral("xml"), QStringLiteral("version=\"1.0\" encoding=\"UTF-8\"")));
    QDomElement root = doc.createElement(QStringLiteral("LandXML"));
    root.setAttribute(QStringLiteral("xmlns"), QStringLiteral("http://www.landxml.org/schema/LandXML-1.2"));
    root.setAttribute(QStringLiteral("version"), QStringLiteral("1.2"));
    doc.appendChild(root);
    QDomElement units = doc.createElement(QStringLiteral("Units")), metric = doc.createElement(QStringLiteral("Metric"));
    metric.setAttribute(QStringLiteral("linearUnit"), QStringLiteral("meter"));
    units.appendChild(metric);
    root.appendChild(units);
    QDomElement col = doc.createElement(kCollection);
    col.setAttribute(QStringLiteral("name"), d.name);
    root.appendChild(col);
    QDomElement e = doc.createElement(QStringLiteral("Device"));
    auto n = [](double v) { return QString::number(v, 'f', 6); };
    e.setAttribute(QStringLiteral("name"), d.name);
    e.setAttribute(QStringLiteral("code"), d.code);
    e.setAttribute(QStringLiteral("surfaceFile"), d.surfaceFile);
    e.setAttribute(QStringLiteral("depth"), n(d.depth));
    e.setAttribute(QStringLiteral("sampling"), n(d.sampling));
    e.setAttribute(QStringLiteral("flip"), d.flip ? 1 : 0);
    e.setAttribute(QStringLiteral("direction"), QString::number(d.direction, 'g', 17));
    for (const Vertex& v : d.points) {
        QDomElement p = doc.createElement(QStringLiteral("Vertex"));
        p.setAttribute(QStringLiteral("e"), n(v.p.x));
        p.setAttribute(QStringLiteral("n"), n(v.p.y));
        p.setAttribute(QStringLiteral("z"), n(v.z));
        if (v.fixedZ)
            p.setAttribute(QStringLiteral("fixed"), 1);
        e.appendChild(p);
    }
    col.appendChild(e);
    return doc.toByteArray(1);
}

bool fromXml(const QByteArray& xml, Drain& d)
{
    QDomDocument doc;
    if (!isSurfaceDrain(xml) || !doc.setContent(xml))
        return false;
    const QDomElement e = doc.documentElement().firstChildElement(kCollection).firstChildElement(QStringLiteral("Device"));
    if (e.isNull())
        return false;
    d = Drain();
    d.name = e.attribute(QStringLiteral("name"));
    d.code = e.attribute(QStringLiteral("code"));
    d.surfaceFile = e.attribute(QStringLiteral("surfaceFile"));
    d.depth = e.attribute(QStringLiteral("depth")).toDouble();
    d.sampling = e.attribute(QStringLiteral("sampling"), QStringLiteral("5")).toDouble();
    d.flip = e.attribute(QStringLiteral("flip")).toInt() != 0;
    d.direction = e.attribute(QStringLiteral("direction")).toDouble();
    for (QDomElement p = e.firstChildElement(QStringLiteral("Vertex")); !p.isNull(); p = p.nextSiblingElement(QStringLiteral("Vertex")))
        d.points.push_back({{p.attribute(QStringLiteral("e")).toDouble(), p.attribute(QStringLiteral("n")).toDouble()},
                            p.attribute(QStringLiteral("z")).toDouble(), p.attribute(QStringLiteral("fixed")).toInt() != 0});
    return !d.points.empty();
}

// ---------------------------------------------------------------- Geometria

std::vector<V3> path3d(const Drain& d, const landxml::Tin* tin)
{
    std::vector<V3> out;
    auto add = [&](const V3& p) {
        if (out.empty() || std::hypot(p.x - out.back().x, p.y - out.back().y) > 1e-4)
            out.push_back(p);
    };
    for (size_t i = 0; i < d.points.size(); ++i) {
        const Vertex& v = d.points[i];
        if (i > 0 && tin && d.sampling > 0 && !(v.fixedZ && d.points[i - 1].fixedZ)) {
            // Entre dois vértices no terreno, o fundo acompanha o terreno.
            const Vertex& u = d.points[i - 1];
            const double len = std::hypot(v.p.x - u.p.x, v.p.y - u.p.y);
            const int n = std::min(2000, int(std::ceil(len / d.sampling)));
            for (int k = 1; k < n; ++k) {
                const double t = double(k) / n;
                const WorldPoint p{u.p.x + (v.p.x - u.p.x) * t, u.p.y + (v.p.y - u.p.y) * t};
                double z = 0;
                if (tin->elevation(p.x, p.y, z))
                    add({p.x, p.y, z - d.depth});
            }
        }
        add({v.p.x, v.p.y, vertexZ(d, v, tin)});
    }
    return out;
}

Measure measure(const Drain& d, const landxml::Tin* tin)
{
    Measure m;
    const auto path = path3d(d, tin);
    if (path.empty())
        return m;
    const Device* dev = device(d.code);
    const double iz = dev ? dev->invertZ / 100 : 0.0;
    m.startInvert = path.front().z + iz;
    m.endInvert = path.back().z + iz;
    m.minGrade = path.size() > 1 ? 1e9 : 0;
    int falling = 0; // -1 desce, +1 sobe (sentido do desenho)
    for (size_t i = 1; i < path.size(); ++i) {
        const double h = std::hypot(path[i].x - path[i - 1].x, path[i].y - path[i - 1].y), dz = path[i].z - path[i - 1].z;
        m.planLength += h;
        m.length += std::hypot(h, dz);
        m.minGrade = std::min(m.minGrade, std::abs(dz) / h * 100);
        const int now = dz < -1e-6 ? -1 : dz > 1e-6 ? 1 : falling;
        if (falling == -1 && now == 1)
            ++m.lowPoints;
        falling = now;
    }
    if (m.planLength > 0)
        m.grade = (path.front().z - path.back().z) / m.planLength * 100;
    return m;
}

const std::vector<landxml::LayerSpec>& layers()
{
    static const std::vector<landxml::LayerSpec> list = {{kLayer, 9, true}, {kLayerFlow, 5, true}, {kLayerText, 7, true}, {kLayerLining, 3, true}};
    return list;
}

void registerStyles()
{
    using namespace civilstyle;
    const QString text = QStringLiteral("text");
    registerField({QStringLiteral("Device"), QT_TRANSLATE_NOOP("civilstyle", "Device"), FieldType::Text});
    registerField({QStringLiteral("DeviceFamily"), QT_TRANSLATE_NOOP("civilstyle", "Device family"), FieldType::Text});
    registerField({QStringLiteral("PlanLength"), QT_TRANSLATE_NOOP("civilstyle", "Length in plan"), FieldType::Length});
    registerField({QStringLiteral("ConcreteVolume"), QT_TRANSLATE_NOOP("civilstyle", "Concrete volume"), FieldType::Volume});

    KindDef k;
    k.kind = kStyleKind;
    k.label = QT_TRANSLATE_NOOP("civilstyle", "Surface Drainage");
    k.icon = "civ_gutter";
    k.components = {{QStringLiteral("outline"), QT_TRANSLATE_NOOP("civilstyle", "Outline"), kLayer, true, QStringLiteral("plan")},
                    {QStringLiteral("invert"), QT_TRANSLATE_NOOP("civilstyle", "Flow line"), kLayerFlow, true, QStringLiteral("plan")},
                    {QStringLiteral("arrows"), QT_TRANSLATE_NOOP("civilstyle", "Flow arrows"), kLayerFlow, true, QStringLiteral("plan")},
                    {QStringLiteral("model.concrete"), QT_TRANSLATE_NOOP("civilstyle", "Concrete (solid)"), kLayer, true, QStringLiteral("model")},
                    {QStringLiteral("model.lining"), QT_TRANSLATE_NOOP("civilstyle", "Lining: grass, soil, stone (solid)"), kLayerLining, true, QStringLiteral("model")}};
    k.labelSlots = {{QStringLiteral("device"), QT_TRANSLATE_NOOP("civilstyle", "Device label"), kLabelKind}};
    registerKind(k);

    KindDef l;
    if (const KindDef* like = kindDef(QStringLiteral("Label.Pipe")))
        l = *like; // os mesmos parâmetros de todo label
    l.kind = kLabelKind;
    l.label = QT_TRANSLATE_NOOP("civilstyle", "Surface drainage: device");
    l.components = {{text, QT_TRANSLATE_NOOP("civilstyle", "Text"), kLayerText, true, QStringLiteral("plan")}};
    l.isLabel = true;
    l.fields = QStringList{QStringLiteral("Name"), QStringLiteral("Device"), QStringLiteral("DeviceFamily"), QStringLiteral("Length"), QStringLiteral("PlanLength"),
                           QStringLiteral("Grade"), QStringLiteral("StartInvert"), QStringLiteral("EndInvert"), QStringLiteral("ConcreteVolume")};
    l.content = "{Device}\nL = {Length}  i = {Grade:%.2}";
    registerKind(l);
}

// ---------------------------------------------------------------- Objeto (planta, 3D, propriedades)

std::vector<EntityPtr> entities(const QString& file, const QByteArray& xml, const std::map<QString, QByteArray>* civil, bool solids)
{
    std::vector<EntityPtr> out;
    Drain d;
    if (!fromXml(xml, d))
        return out;
    const Device* dev = device(d.code);
    const landxml::Tin* tin = tinFor(d, civil);
    const auto path = path3d(d, tin);
    if (path.empty() || (dev && dev->linear && path.size() < 2))
        return out;
    const civilstyle::Style style = civilstyle::styleFor(civil, kStyleKind, civilstyle::objectStyle(xml));

    auto obj = std::make_shared<CivilEntity>();
    obj->kind = CivilEntity::Kind::SurfaceDrain;
    obj->name = d.name;
    obj->file = file;
    obj->source = xml;
    obj->ownModel = true;
    obj->useSnapItems = true;
    obj->props.layer = kLayer;
    obj->xinfo = landxml::tag(file) + QLatin1Char('|') + d.name;
    auto plan = [&](std::shared_ptr<Entity> e, const char* key, bool snap = false) {
        if (auto p = civilstyle::apply(std::move(e), style, QString::fromLatin1(key))) {
            if (snap)
                obj->snapItems.push_back(obj->items.size());
            obj->items.push_back(p);
        }
    };
    auto body = [&](std::shared_ptr<Entity> e, const QString& material) {
        const bool lining = material != QLatin1String("concrete") && material != QLatin1String("steel");
        if (e)
            if (auto p = civilstyle::apply(std::move(e), style, lining ? QStringLiteral("model.lining") : QStringLiteral("model.concrete")))
                obj->model.push_back(p);
    };
    const Measure m = measure(d, tin);
    double arrow = 1.0; // tamanho da seta (m)
    WorldPoint labelAt{path.front().x, path.front().y};
    double labelAngle = 0;

    if (!dev || dev->linear) {
        const auto st = stations(path);
        const double side = d.flip ? -1.0 : 1.0;
        auto lineAt = [&](double x) {
            std::vector<WorldPoint> pts;
            for (const Station& s : st)
                pts.push_back({s.p.x + s.rx * x, s.p.y + s.ry * x});
            return std::make_shared<PolylineEntity>(pts, false);
        };
        // Planta: uma linha por quina da seção; o fundo é a linha de fluxo.
        std::set<int> xs; // mm
        double right = 0;
        if (dev)
            for (const Part& p : dev->parts)
                for (const auto& [x, z] : p.outline.pts)
                    xs.insert(int(std::lround(x * side * 10)));
        const double inv = dev ? dev->invertX * side / 100 : 0.0;
        plan(lineAt(inv), "invert", true);
        for (int x : xs) {
            right = std::max(right, x / 1000.0);
            if (std::abs(x / 1000.0 - inv) > 0.0005)
                plan(lineAt(x / 1000.0), "outline");
        }
        if (xs.size() > 1) {
            const double lo = *xs.begin() / 1000.0, hi = *xs.rbegin() / 1000.0;
            arrow = std::clamp((hi - lo) * 0.8, 0.3, 2.0);
            for (const Station* s : {&st.front(), &st.back()})
                plan(std::make_shared<LineEntity>(WorldPoint{s->p.x + s->rx * lo, s->p.y + s->ry * lo}, WorldPoint{s->p.x + s->rx * hi, s->p.y + s->ry * hi}), "outline");
        }
        if (solids && dev)
            for (const Part& p : dev->parts) {
                auto sec = p.outline.pts;
                for (auto& [x, z] : sec) {
                    x *= side / 100;
                    z /= 100;
                }
                body(sweepMesh(st, sec), p.material);
            }
        // Setas no sentido em que a água desce, uma por trecho entre vértices (no máximo 200).
        for (size_t i = 1; i < d.points.size() && i <= 200; ++i) {
            const WorldPoint a = d.points[i - 1].p, b = d.points[i].p;
            const double len = std::hypot(b.x - a.x, b.y - a.y);
            const double dz = vertexZ(d, d.points[i], tin) - vertexZ(d, d.points[i - 1], tin);
            if (len < arrow * 2 || std::abs(dz) < 1e-6)
                continue;
            const double s = dz < 0 ? 1 : -1, ux = (b.x - a.x) / len * s, uy = (b.y - a.y) / len * s;
            const WorldPoint c{(a.x + b.x) / 2 + uy * inv * s, (a.y + b.y) / 2 - ux * inv * s};
            const WorldPoint tip{c.x + ux * arrow / 2, c.y + uy * arrow / 2}, back{c.x - ux * arrow / 2, c.y - uy * arrow / 2};
            plan(std::make_shared<PolylineEntity>(std::vector<WorldPoint>{{back.x - uy * arrow / 4, back.y + ux * arrow / 4}, tip, {back.x + uy * arrow / 4, back.y - ux * arrow / 4}}, false), "arrows");
        }
        // Rótulo no meio do caminho, do lado direito.
        double run = 0;
        for (size_t i = 1; i < path.size(); ++i) {
            const double h = std::hypot(path[i].x - path[i - 1].x, path[i].y - path[i - 1].y);
            if (run + h >= m.planLength / 2 || i + 1 == path.size()) {
                const double t = std::clamp((m.planLength / 2 - run) / h, 0.0, 1.0);
                const double ux = (path[i].x - path[i - 1].x) / h, uy = (path[i].y - path[i - 1].y) / h;
                labelAngle = std::atan2(uy, ux);
                const bool turned = std::cos(labelAngle) < -1e-9;
                // Fora da seção, contando as duas linhas do texto quando ele cresce para dentro.
                const double off = right + 0.4 + (turned ? 0.0 : 0.8);
                labelAt = {path[i - 1].x + ux * h * t + uy * off, path[i - 1].y + uy * h * t - ux * off};
                if (turned)
                    labelAngle += kPi;
                break;
            }
            run += h;
        }
    } else {
        const V3 o = path.front();
        const double c = std::cos(d.direction), s = std::sin(d.direction), side = d.flip ? -1.0 : 1.0;
        auto at = [&](double x, double y, double z) {
            x /= 100;
            y *= side / 100;
            return V3{o.x + c * x - s * y, o.y + s * x + c * y, o.z + z / 100};
        };
        plan(std::make_shared<PointEntity>(WorldPoint{o.x, o.y}), "invert", true);
        double top = 0;
        for (const Part& p : dev->parts) {
            std::vector<V3> base;
            for (const auto& [a, b] : p.outline.pts)
                base.push_back(p.profile ? at(a, p.from, b) : at(a, b, p.from));
            const V3 zero = at(0, 0, 0), up = p.profile ? at(0, p.to - p.from, 0) : at(0, 0, p.to - p.from);
            const V3 dir{up.x - zero.x, up.y - zero.y, up.z - zero.z};
            // Contorno em planta: a própria planta, ou o retângulo do perfil.
            std::vector<WorldPoint> pts;
            if (p.profile) {
                double lo = 1e9, hi = -1e9;
                for (const auto& q : p.outline.pts) {
                    lo = std::min(lo, q.first);
                    hi = std::max(hi, q.first);
                }
                for (const auto& [x, y] : std::vector<std::pair<double, double>>{{lo, p.from}, {hi, p.from}, {hi, p.to}, {lo, p.to}})
                    pts.push_back({at(x, y, 0).x, at(x, y, 0).y});
            } else {
                for (const V3& v : base)
                    pts.push_back({v.x, v.y});
            }
            for (const WorldPoint& w : pts)
                top = std::max(top, w.y - o.y);
            plan(std::make_shared<PolylineEntity>(pts, true), "outline");
            std::vector<std::vector<V3>> holes;
            for (const Ring& h : p.holes) {
                std::vector<V3> hv;
                std::vector<WorldPoint> hp;
                for (const auto& [a, b] : h.pts) {
                    hv.push_back(p.profile ? at(a, p.from, b) : at(a, b, p.from));
                    hp.push_back({hv.back().x, hv.back().y});
                }
                holes.push_back(hv);
                if (!p.profile)
                    plan(std::make_shared<PolylineEntity>(hp, true), "outline");
            }
            if (solids)
                body(holes.empty() ? solid3d::prism(base, dir) : solid3d::prismWithHoles(base, holes, dir), p.material);
        }
        labelAt = {o.x, o.y + top + 1.4};
    }

    // Consumos do álbum x comprimento (ou por unidade).
    const double factor = !dev || dev->linear ? m.length : 1.0;
    double concrete = 0;
    if (dev)
        for (const auto& [name, q] : dev->quantities)
            if (name.contains(QStringLiteral("concreto"), Qt::CaseInsensitive) && name.contains(QStringLiteral("m³")))
                concrete += q * factor;

    const civilstyle::Style ls = civilstyle::labelStyle(civil, style, QStringLiteral("device"));
    civilstyle::FieldValues values{{QStringLiteral("Name"), d.name}, {QStringLiteral("Device"), d.code},
                                   {QStringLiteral("DeviceFamily"), dev ? dev->familyName : QString()},
                                   {QStringLiteral("StartInvert"), m.startInvert}, {QStringLiteral("EndInvert"), m.endInvert}};
    if (concrete > 0)
        values[QStringLiteral("ConcreteVolume")] = concrete;
    if (!dev || dev->linear) {
        values[QStringLiteral("Length")] = m.length;
        values[QStringLiteral("PlanLength")] = m.planLength;
        values[QStringLiteral("Grade")] = std::abs(m.grade);
    }
    if (auto t = civilstyle::labelEntity(ls, labelAt, labelAngle, civilstyle::labelText(ls, values), 0.8))
        obj->items.push_back(t);

    auto info = [&](const QString& cat, const QString& l, const QString& v) { obj->info.push_back({cat, l, v}); };
    const QString gcat = trd("Surface drainage"), dcat = trd("Dimensions (cm)"), qcat = trd("Quantities");
    info(gcat, trd("Device"), d.code);
    if (!dev) {
        info(gcat, trd("Status"), trd("Device not found in the library"));
        out.push_back(obj);
        return out;
    }
    info(gcat, trd("Description"), dev->familyName);
    info(gcat, trd("Album drawing"), dev->drawing);
    if (dev->linear) {
        info(gcat, trd("Length (m)"), num(m.length, 2));
        info(gcat, trd("Length in plan (m)"), num(m.planLength, 2));
        info(gcat, trd("Start invert"), num(m.startInvert, 3));
        info(gcat, trd("End invert"), num(m.endInvert, 3));
        info(gcat, trd("Average slope (%)"), num(std::abs(m.grade), 2));
        info(gcat, trd("Minimum slope (%)"), num(m.minGrade, 2));
        info(gcat, trd("Flow"), labelOfFlow(m));
        info(gcat, trd("Low points along the way"), QString::number(m.lowPoints));
    } else {
        info(gcat, trd("Elevation"), num(path.front().z, 3));
        info(gcat, trd("Direction (°)"), num(d.direction * 180 / kPi, 2));
    }
    for (const auto& [k, v] : dev->dims)
        info(dcat, k, num(v, std::abs(v - std::round(v)) > 1e-9 ? 1 : 0));
    for (const auto& [k, v] : dev->quantities)
        info(qcat, k, num(v * factor, 3));
    if (!dev->note.isEmpty())
        info(gcat, trd("Notes"), dev->note);
    out.push_back(obj);
    return out;
}

landxml::Node summary(const QString& file, const QByteArray& xml)
{
    landxml::Node node{file, QString(), {}};
    Drain d;
    if (!fromXml(xml, d))
        return node;
    node.text = d.name;
    const Device* dev = device(d.code);
    node.detail = dev && !dev->linear ? d.code : trd("%1, %2 m").arg(d.code, num(measure(d, nullptr).length, 2));
    return node;
}

// ---------------------------------------------------------------- Alças

void setCivilProvider(CivilProvider p) { provider() = std::move(p); }

void grips(const CivilEntity& e, std::vector<WorldPoint>& out)
{
    Drain d;
    if (!fromXml(e.source, d))
        return;
    const Device* dev = device(d.code);
    if (dev && !dev->linear) {
        out.push_back(d.points.front().p);
        out.push_back({d.points.front().p.x + 2 * std::cos(d.direction), d.points.front().p.y + 2 * std::sin(d.direction)});
        return;
    }
    for (const Vertex& v : d.points)
        out.push_back(v.p);
    for (size_t i = 1; i < d.points.size(); ++i)
        out.push_back({(d.points[i - 1].p.x + d.points[i].p.x) / 2, (d.points[i - 1].p.y + d.points[i].p.y) / 2});
}

bool moveGrip(CivilEntity& e, int index, const WorldPoint& p)
{
    Drain d;
    if (index < 0 || !fromXml(e.source, d))
        return false;
    const auto* civil = provider() ? provider()() : nullptr;
    const landxml::Tin* tin = tinFor(d, civil);
    const Device* dev = device(d.code);
    const int n = int(d.points.size());
    if (dev && !dev->linear) {
        if (index == 0)
            d.points.front().p = p;
        else
            d.direction = std::atan2(p.y - d.points.front().p.y, p.x - d.points.front().p.x);
        d.points.front().z = vertexZ(d, d.points.front(), tin);
    } else if (index < n) {
        d.points[size_t(index)].p = p;
        d.points[size_t(index)].z = vertexZ(d, d.points[size_t(index)], tin);
    } else if (index < 2 * n - 1) {
        // Alça do meio: vira um vértice novo, na cota do trecho ou da superfície.
        const size_t k = size_t(index - n);
        Vertex v{p, (vertexZ(d, d.points[k], tin) + vertexZ(d, d.points[k + 1], tin)) / 2, d.points[k].fixedZ && d.points[k + 1].fixedZ};
        v.z = vertexZ(d, v, tin);
        d.points.insert(d.points.begin() + long(k) + 1, v);
    } else {
        return false;
    }
    const QByteArray xml = civilstyle::carry(e.source, toXml(d));
    const auto ents = entities(e.file, xml, civil, false);
    if (ents.size() != 1)
        return false;
    e = static_cast<const CivilEntity&>(*ents.front());
    return true;
}

} // namespace surfdrain
