// Drenagem (DNIT IPR-736): bueiros tubulares como objetos paramétricos. Veja Drainage.h.
#include "Drainage.h"

#include "Solid3D.h"

#include <QCoreApplication>
#include <QDomDocument>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>

#include <algorithm>
#include <cmath>

namespace drainage {

namespace {

constexpr double kPiD = 3.14159265358979323846;
using V3 = ModelerEntity::V3;

QString num(double v, int decimals) { return QString::number(v, 'f', decimals); }
double cm(const QJsonValue& v) { return v.toDouble() / 100.0; }

struct Dir
{
    double x = 1, y = 0;
    static Dir of(double angle) { return {std::cos(angle), std::sin(angle)}; }
    Dir left() const { return {-y, x}; }
    Dir neg() const { return {-x, -y}; }
};

// Referencial local de uma boca: origem na ponta do tubo (cota da geratriz inferior interna),
// o = para fora do bueiro, n = à esquerda de o, z = para cima.
struct Frame
{
    V3 origin;
    Dir o, n;
    V3 at(double oo, double nn, double zz) const
    {
        return {origin.x + o.x * oo + n.x * nn, origin.y + o.y * oo + n.y * nn, origin.z + zz};
    }
    WorldPoint plan(double oo, double nn) const { return {origin.x + o.x * oo + n.x * nn, origin.y + o.y * oo + n.y * nn}; }
    V3 vec(double oo, double nn, double zz) const { return {o.x * oo + n.x * nn, o.y * oo + n.y * nn, zz}; }
};

// Uma peça: o contorno em planta e o sólido.
struct Piece
{
    std::vector<WorldPoint> plan;
    std::shared_ptr<ModelerEntity> solid;
    QString layer;
};

QJsonObject findIn(const QJsonObject& dados, const QString& adaptavel)
{
    for (auto it = dados.begin(); it != dados.end(); ++it) {
        QJsonObject o = it.value().toObject();
        if (o.value(QStringLiteral("adaptavel_em")).toString().compare(adaptavel, Qt::CaseInsensitive) == 0) {
            o.insert(QStringLiteral("_code"), it.key());
            return o;
        }
    }
    return {};
}

// Caixa (prisma vertical) num referencial: o de o0 a o1, n de n0 a n1, z de z0 a z1.
Piece boxPiece(const Frame& f, double o0, double o1, double n0, double n1, double z0, double z1, const QString& layer,
               const std::vector<solid3d::CutCylinder>& cuts = {})
{
    Piece p;
    p.layer = layer;
    p.plan = {f.plan(o0, n0), f.plan(o1, n0), f.plan(o1, n1), f.plan(o0, n1)};
    std::vector<V3> base = {f.at(o0, n0, z0), f.at(o1, n0, z0), f.at(o1, n1, z0), f.at(o0, n1, z0)};
    p.solid = solid3d::prism(base, {0, 0, z1 - z0}, cuts);
    return p;
}

// Ala: perfil lateral (s ao longo da ala: 0..len; altura h no começo e e no fim) com espessura t,
// começando em (o, n) e indo na direção w (no plano); a espessura vai para o lado "side" de w.
Piece wingPiece(const Frame& f, double o, double n, double wo, double wn, double len, double h, double e, double t, double side,
                const QString& layer)
{
    const double L = std::hypot(wo, wn);
    wo /= L;
    wn /= L;
    const double to = -wn * side, tn = wo * side; // normal da ala
    Piece p;
    p.layer = layer;
    p.plan = {f.plan(o, n), f.plan(o + wo * len, n + wn * len), f.plan(o + wo * len + to * t, n + wn * len + tn * t),
              f.plan(o + to * t, n + tn * t)};
    std::vector<V3> sideProfile = {f.at(o, n, 0), f.at(o + wo * len, n + wn * len, 0), f.at(o + wo * len, n + wn * len, e), f.at(o, n, h)};
    p.solid = solid3d::prism(sideProfile, f.vec(to * t, tn * t, 0));
    return p;
}

// Laje (soleira, dente) de contorno qualquer em planta (pontos o,n), de z0 a z1.
Piece slabPiece(const Frame& f, const std::vector<std::pair<double, double>>& on, double z0, double z1, const QString& layer)
{
    Piece p;
    p.layer = layer;
    std::vector<V3> base;
    for (const auto& [oo, nn] : on) {
        p.plan.push_back(f.plan(oo, nn));
        base.push_back(f.at(oo, nn, z0));
    }
    p.solid = solid3d::prism(base, {0, 0, z1 - z0});
    return p;
}

double val(const QJsonObject& d, const char* k) { return cm(d.value(QLatin1String(k))); }

// Boca de alas retas (BNAR, desenho 6.4): testa, duas alas, soleira e dente.
void bnar(const Frame& f, const QJsonObject& d, const std::vector<solid3d::CutCylinder>& cuts, std::vector<Piece>& out)
{
    const double a = val(d, "a"), b = val(d, "b"), c = val(d, "c"), e = val(d, "e"), fw = val(d, "f"), h = val(d, "h"),
                 k = val(d, "k"), m = val(d, "m"), n = val(d, "n"), p = val(d, "p"), L = val(d, "L");
    out.push_back(boxPiece(f, -b, 0, -a / 2, a / 2, 0, h, kLayerHead, cuts));                     // testa
    out.push_back(wingPiece(f, 0, a / 2, 1, 0, c, h, e, fw, -1, kLayerHead));                      // ala esquerda
    out.push_back(wingPiece(f, 0, -a / 2, 1, 0, c, h, e, fw, 1, kLayerHead));                      // ala direita
    out.push_back(boxPiece(f, -b, c + k, -L / 2, L / 2, -p, 0, kLayerHead));                       // soleira
    if (m > 0 && n > 0)
        out.push_back(boxPiece(f, c + k - m, c + k, -L / 2, L / 2, -p - n, -p, kLayerHead));      // dente
}

// Boca de alas abertas (BNAA, desenho 6.5) e esconsa (BEAA, 6.6 a 6.8): alas abertas para fora,
// com as projeções x (esquerda) e y (direita) e os comprimentos i e j da tabela.
// swap: a ala maior (x, i) vai para a direita (o tubo sai desviado para a direita da testa).
void bnaa(const Frame& f, const QJsonObject& d, const std::vector<solid3d::CutCylinder>& cuts, std::vector<Piece>& out, bool swap)
{
    const double a = val(d, "a"), b = val(d, "b"), c = val(d, "c"), e = val(d, "e"), fw = val(d, "f"), h = val(d, "h"),
                 k = val(d, "k"), m = val(d, "m"), n = val(d, "n"), p = val(d, "p"), L = val(d, "L");
    double i = val(d, "i") > 0 ? val(d, "i") : c, j = val(d, "j") > 0 ? val(d, "j") : c;
    double x = val(d, "x"), y = val(d, "y");
    if (swap) {
        std::swap(i, j);
        std::swap(x, y);
    }
    out.push_back(boxPiece(f, -b, 0, -a / 2, a / 2, 0, h, kLayerHead, cuts)); // testa
    // Ala esquerda (n > 0) e direita: ângulo pela projeção lateral (x, y) sobre o comprimento.
    const double sl = std::clamp(x / std::max(i, 1e-6), -0.95, 0.95), sr = std::clamp(y / std::max(j, 1e-6), -0.95, 0.95);
    out.push_back(wingPiece(f, 0, a / 2, std::sqrt(1 - sl * sl), sl, i, h, e, fw, -1, kLayerHead));
    out.push_back(wingPiece(f, 0, -a / 2, std::sqrt(1 - sr * sr), -sr, j, h, e, fw, 1, kLayerHead));
    // Soleira: da testa (largura a + 2k) até o fim (largura L), puxada para o lado da ala maior.
    const double end = std::max(c, std::max(i * std::sqrt(1 - sl * sl), j * std::sqrt(1 - sr * sr))) + k;
    const double shift = (x - y) / 2;
    const double nl = shift + L / 2, nr = shift - L / 2;
    out.push_back(slabPiece(f, {{-b, a / 2 + k}, {-b, -a / 2 - k}, {end, nr}, {end, nl}}, -p, 0, kLayerHead));
    if (m > 0 && n > 0)
        out.push_back(slabPiece(f, {{end - m, nl}, {end - m, nr}, {end, nr}, {end, nl}}, -p - n, -p, kLayerHead));
}

std::shared_ptr<CivilEntity> civilOf(const QString& file, const QString& name)
{
    auto c = std::make_shared<CivilEntity>();
    c->kind = CivilEntity::Kind::Culvert;
    c->name = name;
    c->file = file;
    c->props.layer = kLayer;
    c->xinfo = landxml::tag(file) + QLatin1Char('|') + name;
    return c;
}

QString headLabel(const QString& kind)
{
    if (kind == QLatin1String("BNAR"))
        return QCoreApplication::translate("drainage", "BNAR (straight wings)");
    if (kind == QLatin1String("BNAA"))
        return QCoreApplication::translate("drainage", "BNAA (flared wings)");
    if (kind == QLatin1String("BEAA"))
        return QCoreApplication::translate("drainage", "BEAA (skewed, flared wings)");
    return QCoreApplication::translate("drainage", "none");
}

QString beddingLabel(const QString& b) { return b == QLatin1String("granular") ? QCoreApplication::translate("drainage", "Granular (crushed stone 1 or sand)") : QCoreApplication::translate("drainage", "Concrete fck 20 MPa"); }
QString installLabel(const QString& s) { return s == QLatin1String("trench") ? QCoreApplication::translate("drainage", "Trench") : QCoreApplication::translate("drainage", "Embankment"); }

} // namespace

// ---------------------------------------------------------------- Catálogo

const QJsonObject& catalog()
{
    static const QJsonObject cat = [] {
        QFile f(QStringLiteral(":/drainage/dnit_ipr736_oac.json"));
        if (!f.open(QIODevice::ReadOnly))
            return QJsonObject();
        return QJsonDocument::fromJson(f.readAll()).object();
    }();
    return cat;
}

double outerDiameter(int dn)
{
    const double de = cm(catalog().value(QStringLiteral("tubos_concreto")).toObject().value(QStringLiteral("DE_PA4_derivado_cm")).toObject().value(QString::number(dn)));
    return de > 0 ? de : dn / 100.0 * 1.25;
}

double wallThickness(int dn) { return (outerDiameter(dn) - dn / 100.0) / 2.0; }

double lineSpacing(int dn) { return outerDiameter(dn) + 0.30; }

std::vector<int> diameters(int lines)
{
    if (lines >= 3)
        return {100, 120, 150};
    if (lines == 2)
        return {80, 100, 120, 150};
    return {60, 80, 100, 120, 150};
}

// ---------------------------------------------------------------- Bueiro

QString Culvert::family() const
{
    return lines >= 3 ? QStringLiteral("BTTC") : lines == 2 ? QStringLiteral("BDTC") : QStringLiteral("BSTC");
}

double Culvert::direction() const { return axisDirection - kPiD / 2 + skew * kPiD / 180.0; }

WorldPoint Culvert::leftEnd() const
{
    const Dir u = Dir::of(direction());
    return {axis.x - u.x * lengthLeft, axis.y - u.y * lengthLeft};
}

WorldPoint Culvert::rightEnd() const
{
    const Dir u = Dir::of(direction());
    return {axis.x + u.x * lengthRight, axis.y + u.y * lengthRight};
}

double Culvert::slope() const { return length() > 0 ? std::abs(invertLeft - invertRight) / length() : 0.0; }

double Culvert::invertAtAxis() const
{
    return length() > 0 ? invertLeft + (invertRight - invertLeft) * lengthLeft / length() : invertLeft;
}

QString Check::status() const
{
    if (!hasGrade)
        return QCoreApplication::translate("drainage", "No grade");
    return ok ? QCoreApplication::translate("drainage", "Meets") : QCoreApplication::translate("drainage", "Does not meet");
}

Check check(const Culvert& c)
{
    Check r;
    const QJsonObject tubos = catalog().value(QStringLiteral("tubos_concreto")).toObject();
    const std::vector<int> dns = diameters(c.lines);
    if (std::find(dns.begin(), dns.end(), c.dn) == dns.end())
        r.notes << QCoreApplication::translate("drainage", "%1 is not in the DNIT album (IPR-736): use one of the listed diameters.").arg(c.code());
    if (c.slope() > 0.04) {
        if (c.bedding == QLatin1String("granular"))
            r.notes << QCoreApplication::translate("drainage", "Slope above 4%: granular bedding is only for slopes under 4% (drawing 6.1 b). Use concrete bedding.");
        else
            r.notes << QCoreApplication::translate("drainage", "Slope above 4%: concrete teeth every 5 m (drawing 6.1 a).");
    }
    if (std::abs(c.skew) > 1e-6
        && (c.inletHead == QLatin1String("BNAR") || c.inletHead == QLatin1String("BNAA") || c.outletHead == QLatin1String("BNAR")
            || c.outletHead == QLatin1String("BNAA")))
        r.notes << QCoreApplication::translate("drainage", "Skewed culvert with normal headwall: the skewed headwall (BEAA) fits the road better.");
    r.hasGrade = std::isfinite(c.gradeZ);
    if (!r.hasGrade) {
        r.notes << QCoreApplication::translate("drainage", "The alignment has no design profile (grade): the cover was not checked.");
        return r;
    }
    const double top = c.invertAtAxis() + c.dn / 100.0 + wallThickness(c.dn);
    r.fill = c.gradeZ - top;
    // Classe do tubo (desenho 6.2): assentamento, solo, berço e altura de aterro.
    const QString cond = c.install == QLatin1String("trench") ? QStringLiteral("vala_talude_vertical") : QStringLiteral("aterro");
    const QString soil = c.soil >= 21 ? QStringLiteral("gamma<=21") : QStringLiteral("gamma<=19");
    const QJsonArray heights = tubos.value(QStringLiteral("alturas_aterro_m")).toArray();
    QJsonArray classes;
    for (const QJsonValue& v : tubos.value(QStringLiteral("tabela_classes")).toArray()) {
        const QJsonObject o = v.toObject();
        if (o.value(QStringLiteral("assentamento")).toString() == cond && o.value(QStringLiteral("solo")).toString() == soil
            && o.value(QStringLiteral("DN")).toInt() == c.dn)
            classes = o.value(c.bedding == QLatin1String("granular") ? QStringLiteral("berco_granular") : QStringLiteral("berco_concreto")).toArray();
    }
    if (classes.isEmpty() || heights.isEmpty()) {
        r.notes << QCoreApplication::translate("drainage", "No pipe class in the table for this case.");
        return r;
    }
    if (r.fill < r.minCover - 1e-9) {
        r.raise = r.minCover - r.fill;
        r.pipeClass = classes.first().toString();
        r.ok = false;
        r.notes.prepend(QCoreApplication::translate("drainage", "Fill %1 m is less than the minimum cover %2 m: raise the grade %3 m or lower the culvert.")
                            .arg(num(r.fill, 2), num(r.minCover, 2), num(r.raise, 2)));
        return r;
    }
    int idx = -1;
    for (int i = 0; i < heights.size(); ++i)
        if (heights[i].toDouble() >= r.fill - 1e-9) {
            idx = i;
            break;
        }
    if (idx < 0) {
        r.ok = false;
        r.notes.prepend(QCoreApplication::translate("drainage", "Fill %1 m is above the table (%2 m): special structural design.")
                            .arg(num(r.fill, 2), num(heights.last().toDouble(), 2)));
        return r;
    }
    r.pipeClass = classes[idx].toString();
    r.ok = true;
    if (r.pipeClass == QLatin1String("ESP"))
        r.notes << QCoreApplication::translate("drainage", "Special class pipe (ESP) for this fill: ask the manufacturer for the design.");
    return r;
}

Head headFor(const Culvert& c, const QString& kind)
{
    Head h;
    if (kind.isEmpty())
        return h;
    const QJsonObject bocas = catalog().value(QStringLiteral("bocas_tubulares")).toObject();
    QString fam = kind;
    if (kind == QLatin1String("BEAA")) {
        const double s = std::abs(c.skew);
        fam = s < 7.5 ? QStringLiteral("BNAA") : s < 22.5 ? QStringLiteral("BEAA_15") : s < 37.5 ? QStringLiteral("BEAA_30") : QStringLiteral("BEAA_45");
    }
    const QJsonObject d = findIn(bocas.value(fam).toObject().value(QStringLiteral("dados")).toObject(), c.code());
    if (d.isEmpty())
        return h;
    h.code = d.value(QStringLiteral("_code")).toString();
    h.family = fam;
    h.dims = d;
    return h;
}

// ---------------------------------------------------------------- Item no desenho

QString fileName(const Culvert& c)
{
    QString n = c.name;
    for (QChar& ch : n)
        if (QStringLiteral("\\/:*?\"<>|").contains(ch))
            ch = QLatin1Char('_');
    return QStringLiteral("Culvert - %1.xml").arg(n);
}

QByteArray toXml(const Culvert& c)
{
    QDomDocument doc;
    doc.appendChild(doc.createProcessingInstruction(QStringLiteral("xml"), QStringLiteral("version=\"1.0\" encoding=\"UTF-8\"")));
    QDomElement root = doc.createElement(QStringLiteral("LandXML"));
    root.setAttribute(QStringLiteral("xmlns"), QStringLiteral("http://www.landxml.org/schema/LandXML-1.2"));
    root.setAttribute(QStringLiteral("version"), QStringLiteral("1.2"));
    doc.appendChild(root);
    QDomElement units = doc.createElement(QStringLiteral("Units"));
    QDomElement metric = doc.createElement(QStringLiteral("Metric"));
    metric.setAttribute(QStringLiteral("linearUnit"), QStringLiteral("meter"));
    metric.setAttribute(QStringLiteral("diameterUnit"), QStringLiteral("centimeter"));
    units.appendChild(metric);
    root.appendChild(units);
    QDomElement col = doc.createElement(kCollection);
    col.setAttribute(QStringLiteral("name"), c.name);
    col.setAttribute(QStringLiteral("source"), QStringLiteral("DNIT IPR-736"));
    root.appendChild(col);
    QDomElement e = doc.createElement(QStringLiteral("PipeCulvert"));
    auto set = [&](const char* k, const QString& v) { e.setAttribute(QLatin1String(k), v); };
    auto setD = [&](const char* k, double v) { e.setAttribute(QLatin1String(k), QString::number(v, 'g', 15)); };
    set("name", c.name);
    e.setAttribute(QStringLiteral("lines"), c.lines);
    e.setAttribute(QStringLiteral("dn"), c.dn);
    set("bedding", c.bedding);
    set("install", c.install);
    e.setAttribute(QStringLiteral("soil"), c.soil);
    set("inletHead", c.inletHead);
    set("outletHead", c.outletHead);
    set("alignment", c.alignment);
    set("alignmentFile", c.alignmentFile);
    set("surfaceFile", c.surfaceFile);
    setD("station", c.station);
    setD("skew", c.skew);
    setD("lengthLeft", c.lengthLeft);
    setD("lengthRight", c.lengthRight);
    setD("invertLeft", c.invertLeft);
    setD("invertRight", c.invertRight);
    setD("axisX", c.axis.x);
    setD("axisY", c.axis.y);
    setD("axisDirection", c.axisDirection);
    if (std::isfinite(c.gradeZ))
        setD("gradeZ", c.gradeZ);
    col.appendChild(e);
    return doc.toByteArray(1);
}

bool isDrainage(const QByteArray& xml) { return xml.contains("<" + kCollection.toLatin1()); }

bool fromXml(const QByteArray& xml, Culvert& c)
{
    QDomDocument doc;
    if (!doc.setContent(xml))
        return false;
    const QDomElement e = doc.documentElement().firstChildElement(kCollection).firstChildElement(QStringLiteral("PipeCulvert"));
    if (e.isNull())
        return false;
    auto d = [&](const char* k, double def = 0.0) {
        bool ok = false;
        const double v = e.attribute(QLatin1String(k)).toDouble(&ok);
        return ok ? v : def;
    };
    c = Culvert();
    c.name = e.attribute(QStringLiteral("name"));
    c.lines = std::clamp(e.attribute(QStringLiteral("lines"), QStringLiteral("1")).toInt(), 1, 3);
    c.dn = e.attribute(QStringLiteral("dn"), QStringLiteral("100")).toInt();
    c.bedding = e.attribute(QStringLiteral("bedding"), c.bedding);
    c.install = e.attribute(QStringLiteral("install"), c.install);
    c.soil = e.attribute(QStringLiteral("soil"), QStringLiteral("19")).toInt();
    c.inletHead = e.attribute(QStringLiteral("inletHead"));
    c.outletHead = e.attribute(QStringLiteral("outletHead"));
    c.alignment = e.attribute(QStringLiteral("alignment"));
    c.alignmentFile = e.attribute(QStringLiteral("alignmentFile"));
    c.surfaceFile = e.attribute(QStringLiteral("surfaceFile"));
    c.station = d("station");
    c.skew = d("skew");
    c.lengthLeft = d("lengthLeft", 10);
    c.lengthRight = d("lengthRight", 10);
    c.invertLeft = d("invertLeft");
    c.invertRight = d("invertRight");
    c.axis = {d("axisX"), d("axisY")};
    c.axisDirection = d("axisDirection");
    c.gradeZ = e.hasAttribute(QStringLiteral("gradeZ")) ? d("gradeZ") : std::numeric_limits<double>::quiet_NaN();
    return true;
}

bool locate(Culvert& c, const landxml::Path& path, QString* error)
{
    WorldPoint p;
    double dir = 0;
    if (!path.at(c.station, p, dir)) {
        if (error)
            *error = QCoreApplication::translate("drainage", "Station %1 is outside the alignment %2 (stations %3 to %4).")
                         .arg(landxml::estaca(c.station), path.name, landxml::estaca(path.staStart), landxml::estaca(path.staEnd()));
        return false;
    }
    c.axis = p;
    c.axisDirection = dir;
    c.alignment = path.name;
    c.gradeZ = path.hasGrade() ? path.grade(c.station) : std::numeric_limits<double>::quiet_NaN();
    return true;
}

const std::vector<landxml::LayerSpec>& layers()
{
    static const std::vector<landxml::LayerSpec> list = {{kLayer, 4, true}, {kLayerHead, 8, true}, {kLayerText, 7, true}};
    return list;
}

// ---------------------------------------------------------------- Objeto (planta, sólidos, propriedades)

std::vector<EntityPtr> entities(const QString& file, const QByteArray& xml)
{
    std::vector<EntityPtr> out;
    Culvert c;
    if (!fromXml(xml, c) || c.length() <= 0)
        return out;
    auto obj = civilOf(file, c.name);
    const Dir u = Dir::of(c.direction()), nv = u.left();
    const WorldPoint L = c.leftEnd(), R = c.rightEnd();
    const double r = c.dn / 200.0, ro = outerDiameter(c.dn) / 2.0, e = wallThickness(c.dn);
    const double spacing = lineSpacing(c.dn);

    // Eixo do bueiro (primeira parte: snap nas pontas e no meio).
    auto axisLine = std::make_shared<LineEntity>(L, R);
    axisLine->props.layer = kLayer;
    axisLine->elevation = c.invertLeft;
    obj->items.push_back(axisLine);

    std::vector<solid3d::CutCylinder> pipeCuts;
    for (int k = 0; k < c.lines; ++k) {
        const double off = (k - (c.lines - 1) / 2.0) * spacing;
        const WorldPoint a{L.x + nv.x * off, L.y + nv.y * off}, b{R.x + nv.x * off, R.y + nv.y * off};
        // Planta: as duas geratrizes externas.
        for (double s : {-ro, ro}) {
            auto ln = std::make_shared<LineEntity>(WorldPoint{a.x + nv.x * s, a.y + nv.y * s}, WorldPoint{b.x + nv.x * s, b.y + nv.y * s});
            ln->props.layer = kLayer;
            obj->items.push_back(ln);
        }
        const V3 a3{a.x, a.y, c.invertLeft + r}, b3{b.x, b.y, c.invertRight + r};
        if (auto t = solid3d::tube(a3, b3, r, ro)) {
            t->props.layer = kLayer;
            obj->model.push_back(t);
        }
        // Furo das testas: um pouco além das pontas.
        const double ext = 2.0;
        pipeCuts.push_back({{a.x - u.x * ext, a.y - u.y * ext, a3.z - (b3.z - a3.z) * ext / c.length()},
                            {b.x + u.x * ext, b.y + u.y * ext, b3.z + (b3.z - a3.z) * ext / c.length()},
                            ro});
    }

    // Berço (desenhos 6.1 a e b): seção na ponta esquerda varrida até a direita.
    const QJsonObject bercos = catalog().value(QStringLiteral("bercos")).toObject();
    const QString dnKey = QString::number(c.dn);
    double ba = 0, bb = 0, bw = 0;
    const char* widthKey = c.lines >= 3 ? "g" : c.lines == 2 ? "f" : "d";
    if (c.bedding == QLatin1String("granular")) {
        const QJsonObject g = bercos.value(QStringLiteral("granular")).toObject();
        const QJsonObject at = g.value(QStringLiteral("aterro")).toObject().value(dnKey).toObject();
        ba = cm(at.value(QStringLiteral("a")));
        bb = cm(at.value(QStringLiteral("b")));
        const QJsonObject src = c.install == QLatin1String("trench") ? g.value(QStringLiteral("vala")).toObject().value(dnKey).toObject() : at;
        bw = cm(src.value(QLatin1String(widthKey)));
    } else {
        const QJsonObject t = bercos.value(QStringLiteral("concreto")).toObject().value(QStringLiteral("tabela")).toObject().value(dnKey).toObject();
        ba = cm(t.value(QStringLiteral("a")));
        bb = cm(t.value(QStringLiteral("b")));
        bw = cm(t.value(QLatin1String(widthKey)));
    }
    if (bw <= 0)
        bw = 2 * ro + 0.20 + (c.lines - 1) * spacing;
    if (ba <= 0)
        ba = 0.15;
    if (bb <= 0)
        bb = r;
    {
        const double zb = c.invertLeft - e; // geratriz inferior externa na ponta esquerda
        std::vector<V3> sec;
        for (const auto& [nn, zz] : std::vector<std::pair<double, double>>{{-bw / 2, -ba}, {bw / 2, -ba}, {bw / 2, bb}, {-bw / 2, bb}})
            sec.push_back({L.x + nv.x * nn, L.y + nv.y * nn, zb + zz});
        const V3 sweepVec{R.x - L.x, R.y - L.y, c.invertRight - c.invertLeft};
        if (auto s = solid3d::prism(sec, sweepVec, pipeCuts)) {
            s->props.layer = kLayerHead;
            obj->model.push_back(s);
        }
        auto outline = std::make_shared<PolylineEntity>(
            std::vector<WorldPoint>{{L.x - nv.x * bw / 2, L.y - nv.y * bw / 2}, {R.x - nv.x * bw / 2, R.y - nv.y * bw / 2},
                                    {R.x + nv.x * bw / 2, R.y + nv.y * bw / 2}, {L.x + nv.x * bw / 2, L.y + nv.y * bw / 2}},
            true);
        outline->props.layer = kLayerHead;
        outline->props.linetype = QStringLiteral("HIDDEN");
        obj->items.push_back(outline);
    }

    // Bocas de montante e jusante.
    std::vector<Head> heads;
    for (int side = 0; side < 2; ++side) {
        const bool left = side == 0;
        const bool inlet = left == c.leftIsInlet();
        const QString kind = inlet ? c.inletHead : c.outletHead;
        const Head h = headFor(c, kind);
        if (h.code.isEmpty())
            continue;
        heads.push_back(h);
        Frame f;
        const WorldPoint end = left ? L : R;
        f.origin = {end.x, end.y, left ? c.invertLeft : c.invertRight};
        f.o = left ? u.neg() : u;
        if (h.family.startsWith(QLatin1String("BEAA"))) {
            // Esconsa: a testa fica paralela ao eixo da rodovia.
            const Dir road = Dir::of(c.axisDirection);
            const Dir out = left ? road.left() : road.left().neg();
            f.o = out;
        }
        f.n = f.o.left();
        // Na esconsa, a ala maior fica do lado para onde o tubo sai desviado da testa.
        const Dir pipeOut = left ? u.neg() : u;
        const bool swap = f.o.x * pipeOut.y - f.o.y * pipeOut.x < -1e-9;
        std::vector<Piece> pieces;
        if (h.family == QLatin1String("BNAR"))
            bnar(f, h.dims, pipeCuts, pieces);
        else
            bnaa(f, h.dims, pipeCuts, pieces, swap);
        for (Piece& p : pieces) {
            auto pl = std::make_shared<PolylineEntity>(p.plan, true);
            pl->props.layer = p.layer;
            obj->items.push_back(pl);
            if (p.solid) {
                p.solid->props.layer = p.layer;
                obj->model.push_back(p.solid);
            }
        }
    }

    // Rótulo no meio, ao longo do bueiro.
    const Check chk = check(c);
    double ang = c.direction();
    if (std::cos(ang) < 0)
        ang += kPiD; // texto sempre legível
    const double th = std::clamp(0.12 * c.length() / 10.0, 0.25, 0.8);
    const WorldPoint lp{c.axis.x + nv.x * (ro + th * 0.6 + (c.lines - 1) * spacing / 2), c.axis.y + nv.y * (ro + th * 0.6 + (c.lines - 1) * spacing / 2)};
    auto label = std::make_shared<TextEntity>(lp, th, ang, QStringLiteral("%1 - Est. %2 - L=%3 m - i=%4%")
                                                             .arg(c.code(), landxml::estaca(c.station), num(c.length(), 2), num(c.slope() * 100, 2)));
    label->props.layer = kLayerText;
    obj->items.push_back(label);

    // Propriedades (painel, nota de serviço).
    auto info = [&](const QString& cat, const QString& l, const QString& v) { obj->info.push_back({cat, l, v}); };
    const QString gcat = QCoreApplication::translate("drainage", "Culvert"), ccat = QCoreApplication::translate("drainage", "Check"), qcat = QCoreApplication::translate("drainage", "Quantities");
    info(gcat, QCoreApplication::translate("drainage", "Station"), landxml::estaca(c.station));
    info(gcat, QCoreApplication::translate("drainage", "Station (m)"), num(c.station, 3));
    info(gcat, QCoreApplication::translate("drainage", "Alignment"), c.alignment);
    info(gcat, QCoreApplication::translate("drainage", "Device"), c.code());
    info(gcat, QCoreApplication::translate("drainage", "Lines"), QString::number(c.lines));
    info(gcat, QCoreApplication::translate("drainage", "DN (m)"), num(c.dn / 100.0, 2));
    info(gcat, QCoreApplication::translate("drainage", "Pipe class"), chk.pipeClass.isEmpty() ? QStringLiteral("-") : chk.pipeClass);
    info(gcat, QCoreApplication::translate("drainage", "Bedding"), beddingLabel(c.bedding));
    info(gcat, QCoreApplication::translate("drainage", "Installation"), installLabel(c.install));
    info(gcat, QCoreApplication::translate("drainage", "Inlet headwall"), headFor(c, c.inletHead).code.isEmpty() ? headLabel(QString()) : headFor(c, c.inletHead).code);
    info(gcat, QCoreApplication::translate("drainage", "Outlet headwall"), headFor(c, c.outletHead).code.isEmpty() ? headLabel(QString()) : headFor(c, c.outletHead).code);
    info(gcat, QCoreApplication::translate("drainage", "Skew (°)"), num(c.skew, 1));
    info(gcat, QCoreApplication::translate("drainage", "Length (m)"), num(c.length(), 2));
    info(gcat, QCoreApplication::translate("drainage", "Inlet invert"), num(std::max(c.invertLeft, c.invertRight), 3));
    info(gcat, QCoreApplication::translate("drainage", "Outlet invert"), num(std::min(c.invertLeft, c.invertRight), 3));
    info(gcat, QCoreApplication::translate("drainage", "Slope (%)"), num(c.slope() * 100, 2));
    info(ccat, QCoreApplication::translate("drainage", "Grade at axis"), chk.hasGrade ? num(c.gradeZ, 3) : QStringLiteral("-"));
    info(ccat, QCoreApplication::translate("drainage", "Fill height (m)"), chk.hasGrade ? num(chk.fill, 2) : QStringLiteral("-"));
    info(ccat, QCoreApplication::translate("drainage", "Minimum cover (m)"), num(chk.minCover, 2));
    info(ccat, QCoreApplication::translate("drainage", "Status"), chk.status());
    info(ccat, QCoreApplication::translate("drainage", "Raise grade (m)"), chk.raise > 0 ? num(chk.raise, 2) : QStringLiteral("0.00"));
    info(ccat, QCoreApplication::translate("drainage", "Notes"), chk.notes.join(QStringLiteral(" ")));
    // Consumos do catálogo: berço por metro e bocas por unidade.
    double concrete = 0;
    if (c.bedding != QLatin1String("granular")) {
        const QJsonObject t = bercos.value(QStringLiteral("concreto")).toObject().value(QStringLiteral("tabela")).toObject().value(dnKey).toObject();
        const QJsonArray rest = t.value(QStringLiteral("consumo_resto_raw")).toArray();
        double perM = t.value(QStringLiteral("consumo_simples")).toObject().value(QStringLiteral("concreto_m3_m")).toDouble();
        if (c.lines == 2 && rest.size() >= 2)
            perM = rest[1].toString().replace(QLatin1Char(','), QLatin1Char('.')).toDouble();
        if (c.lines == 3 && rest.size() >= 5)
            perM = rest[4].toString().replace(QLatin1Char(','), QLatin1Char('.')).toDouble();
        concrete += perM * c.length();
        info(qcat, QCoreApplication::translate("drainage", "Bedding concrete (m³)"), num(perM * c.length(), 3));
    }
    double steel = 0;
    for (const Head& h : heads) {
        const QJsonObject q = h.dims.value(QStringLiteral("consumos")).toObject();
        concrete += q.value(QStringLiteral("concreto_fck20_m3")).toDouble();
        steel += q.value(QStringLiteral("aco_CA50_kg")).toDouble();
    }
    info(qcat, QCoreApplication::translate("drainage", "Pipes (m)"), num(c.length() * c.lines, 2));
    info(qcat, QCoreApplication::translate("drainage", "Concrete fck 20 MPa (m³)"), num(concrete, 3));
    info(qcat, QCoreApplication::translate("drainage", "Steel CA-50 (kg)"), num(steel, 1));
    out.push_back(obj);
    return out;
}

landxml::Node summary(const QString& file, const QByteArray& xml)
{
    landxml::Node node{file, QString(), {}};
    Culvert c;
    if (!fromXml(xml, c))
        return node;
    const Check chk = check(c);
    node.text = c.name;
    node.detail = QCoreApplication::translate("drainage", "%1, station %2, %3").arg(c.code(), landxml::estaca(c.station), chk.status());
    node.children.push_back({QCoreApplication::translate("drainage", "Length"), QCoreApplication::translate("drainage", "%1 m, slope %2%").arg(num(c.length(), 2), num(c.slope() * 100, 2)), {}});
    if (chk.hasGrade)
        node.children.push_back({QCoreApplication::translate("drainage", "Fill height"), QCoreApplication::translate("drainage", "%1 m (minimum %2 m)").arg(num(chk.fill, 2), num(chk.minCover, 2)), {}});
    for (const QString& n : chk.notes)
        node.children.push_back({QCoreApplication::translate("drainage", "Note"), n, {}});
    return node;
}

// ---------------------------------------------------------------- Memorial de cálculo

QString reportHtml(const Culvert& c)
{
    const Check chk = check(c);
    const double e = wallThickness(c.dn), de = outerDiameter(c.dn), inv = c.invertAtAxis();
    auto row = [](const QString& a, const QString& b) { return QStringLiteral("<tr><td>%1</td><td><b>%2</b></td></tr>").arg(a.toHtmlEscaped(), b.toHtmlEscaped()); };
    QString h;
    h += QStringLiteral("<h2>%1 — %2</h2>").arg(QCoreApplication::translate("drainage", "Calculation report").toHtmlEscaped(), c.name.toHtmlEscaped());
    h += QStringLiteral("<p>%1</p>").arg(QCoreApplication::translate("drainage", "Reference: DNIT IPR-736, Album of standard drainage devices, 5th ed. 2018, Amendment 3 (drawings 6.1 to 6.9).").toHtmlEscaped());
    h += QStringLiteral("<h3>1. %1</h3><table border=1 cellpadding=4 cellspacing=0>").arg(QCoreApplication::translate("drainage", "Data").toHtmlEscaped());
    h += row(QCoreApplication::translate("drainage", "Device"), c.code());
    h += row(QCoreApplication::translate("drainage", "Alignment / station"), QStringLiteral("%1 / %2 (%3 m)").arg(c.alignment, landxml::estaca(c.station), num(c.station, 3)));
    h += row(QCoreApplication::translate("drainage", "Skew"), num(c.skew, 1) + QStringLiteral("°"));
    h += row(QCoreApplication::translate("drainage", "Lines"), QString::number(c.lines));
    h += row(QCoreApplication::translate("drainage", "DN / DE / wall"), QStringLiteral("%1 / %2 / %3 m").arg(num(c.dn / 100.0, 2), num(de, 3), num(e, 3)));
    h += row(QCoreApplication::translate("drainage", "Bedding"), beddingLabel(c.bedding));
    h += row(QCoreApplication::translate("drainage", "Installation / soil"), QStringLiteral("%1 / γ ≤ %2 kN/m³").arg(installLabel(c.install)).arg(c.soil));
    h += row(QCoreApplication::translate("drainage", "Headwalls (inlet / outlet)"),
             QStringLiteral("%1 / %2").arg(headFor(c, c.inletHead).code.isEmpty() ? QStringLiteral("-") : headFor(c, c.inletHead).code,
                                           headFor(c, c.outletHead).code.isEmpty() ? QStringLiteral("-") : headFor(c, c.outletHead).code));
    h += QStringLiteral("</table>");
    h += QStringLiteral("<h3>2. %1</h3><table border=1 cellpadding=4 cellspacing=0>").arg(QCoreApplication::translate("drainage", "Geometry").toHtmlEscaped());
    h += row(QCoreApplication::translate("drainage", "Length"), num(c.length(), 2) + QStringLiteral(" m"));
    h += row(QCoreApplication::translate("drainage", "Inlet / outlet invert"), QStringLiteral("%1 / %2").arg(num(std::max(c.invertLeft, c.invertRight), 3), num(std::min(c.invertLeft, c.invertRight), 3)));
    h += row(QCoreApplication::translate("drainage", "Slope"), QStringLiteral("i = %1 / %2 = %3%").arg(num(std::abs(c.invertLeft - c.invertRight), 3), num(c.length(), 2), num(c.slope() * 100, 2)));
    h += row(QCoreApplication::translate("drainage", "Invert at the axis"), num(inv, 3));
    h += QStringLiteral("</table>");
    h += QStringLiteral("<h3>3. %1</h3>").arg(QCoreApplication::translate("drainage", "Cover and pipe class").toHtmlEscaped());
    if (!chk.hasGrade) {
        h += QStringLiteral("<p>%1</p>").arg(QCoreApplication::translate("drainage", "The alignment has no design profile: the fill over the culvert could not be computed.").toHtmlEscaped());
    } else {
        const double top = inv + c.dn / 100.0 + e;
        h += QStringLiteral("<table border=1 cellpadding=4 cellspacing=0>");
        h += row(QCoreApplication::translate("drainage", "Grade at the axis (G)"), num(c.gradeZ, 3));
        h += row(QCoreApplication::translate("drainage", "Top of pipe (T = invert + DN + e)"), QStringLiteral("%1 + %2 + %3 = %4").arg(num(inv, 3), num(c.dn / 100.0, 2), num(e, 3), num(top, 3)));
        h += row(QCoreApplication::translate("drainage", "Fill height (h = G − T)"), QStringLiteral("%1 m").arg(num(chk.fill, 2)));
        h += row(QCoreApplication::translate("drainage", "Minimum cover (drawings 6.3)"), QStringLiteral("%1 m").arg(num(chk.minCover, 2)));
        h += row(QCoreApplication::translate("drainage", "Pipe class (drawing 6.2, NBR 8890)"), chk.pipeClass.isEmpty() ? QStringLiteral("-") : chk.pipeClass);
        if (chk.raise > 0)
            h += row(QCoreApplication::translate("drainage", "Raise the grade"), QStringLiteral("%1 m").arg(num(chk.raise, 2)));
        h += QStringLiteral("</table>");
    }
    h += QStringLiteral("<h3>4. %1: <span style='color:%2'>%3</span></h3>")
             .arg(QCoreApplication::translate("drainage", "Result").toHtmlEscaped(), chk.ok ? QStringLiteral("#15803d") : QStringLiteral("#b91c1c"), chk.status().toHtmlEscaped());
    if (!chk.notes.isEmpty()) {
        h += QStringLiteral("<ul>");
        for (const QString& n : chk.notes)
            h += QStringLiteral("<li>%1</li>").arg(n.toHtmlEscaped());
        h += QStringLiteral("</ul>");
    }
    h += QStringLiteral("<p><i>%1</i></p>")
             .arg(QCoreApplication::translate("drainage", "Fill measured at the alignment axis. Pipe outer diameter of class PA4 (as in the album drawings); check the manufacturer's NBR 8890 dimensions.").toHtmlEscaped());
    return h;
}

} // namespace drainage
