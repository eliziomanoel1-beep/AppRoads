#include "CivilCorridor.h"

#include "CivilDesign.h"
#include "CivilEntity.h"
#include "CivilStyles.h"
#include "LandXml.h"
#include "Modeler.h"

#include <QCoreApplication>
#include <QDomDocument>

#include <algorithm>
#include <cmath>
#include <limits>

namespace corridor {

namespace {
constexpr double kPi = 3.14159265358979323846;
QString tr(const char* s) { return QCoreApplication::translate("corridor", s); }
QString n6(double v) { return QString::number(v, 'f', 6); }
double num(const QDomElement& e, const char* a, double def = 0)
{
    bool ok = false;
    const double v = e.attribute(QString::fromLatin1(a)).toDouble(&ok);
    return ok ? v : def;
}
QDomElement root(QDomDocument& doc, const QByteArray& xml, const QString& tag)
{
    if (!doc.setContent(xml))
        return {};
    return doc.documentElement().firstChildElement(tag);
}
void writeStyle(QDomDocument& doc, QDomElement item, const QString& style)
{
    if (style.isEmpty())
        return;
    QDomElement f = doc.createElement(QStringLiteral("Feature"));
    f.setAttribute(QStringLiteral("code"), QStringLiteral("InfoModelStyle"));
    QDomElement p = doc.createElement(QStringLiteral("Property"));
    p.setAttribute(QStringLiteral("label"), QStringLiteral("style"));
    p.setAttribute(QStringLiteral("value"), style);
    f.appendChild(p);
    item.appendChild(f);
}
const QString kAssembly = QStringLiteral("InfoModelAssembly");
const QString kSuper = QStringLiteral("InfoModelSuperelevation");
const QString kCorridor = QStringLiteral("InfoModelCorridor");
const QString kIntersection = QStringLiteral("InfoModelIntersection");

std::shared_ptr<CivilEntity> object(const QString& file, const QString& name)
{
    auto c = std::make_shared<CivilEntity>();
    c->kind = CivilEntity::Kind::Other;
    c->name = name;
    c->file = file;
    c->xinfo = landxml::tag(file) + QLatin1Char('|') + name;
    return c;
}
QString f2(double v) { return QString::number(v, 'f', 2); }
} // namespace

// ---------------------------------------------------------------- Seção-tipo

QStringList componentTypes()
{
    return {QStringLiteral("Lane"), QStringLiteral("Shoulder"), QStringLiteral("Curb"), QStringLiteral("Sidewalk"), QStringLiteral("Ditch"),
            QStringLiteral("Daylight")};
}

QString componentName(const QString& type)
{
    if (type == QLatin1String("Lane"))
        return tr("Lane");
    if (type == QLatin1String("Shoulder"))
        return tr("Shoulder");
    if (type == QLatin1String("Curb"))
        return tr("Curb");
    if (type == QLatin1String("Sidewalk"))
        return tr("Sidewalk");
    if (type == QLatin1String("Ditch"))
        return tr("Ditch");
    if (type == QLatin1String("Daylight"))
        return tr("Daylight (slope to ground)");
    return type;
}

Assembly defaultAssembly()
{
    Assembly a;
    a.name = QStringLiteral("Assembly");
    Component lane;
    lane.depth = 0.5;
    Component sh;
    sh.type = QStringLiteral("Shoulder");
    sh.width = 2.5;
    sh.slope = -5;
    sh.depth = 0.5;
    Component dl;
    dl.type = QStringLiteral("Daylight");
    a.right = {lane, sh, dl};
    return a;
}

QString assemblyFile(const QString& name) { return QStringLiteral("Assembly - ") + name + QStringLiteral(".xml"); }

QByteArray assemblyXml(const Assembly& a)
{
    QDomDocument doc;
    doc.setContent(civildesign::emptyItem(kAssembly, a.name));
    QDomElement c = doc.documentElement().firstChildElement(kAssembly);
    c.setAttribute(QStringLiteral("symmetric"), a.symmetric ? 1 : 0);
    c.setAttribute(QStringLiteral("x"), n6(a.at.x));
    c.setAttribute(QStringLiteral("y"), n6(a.at.y));
    auto write = [&](const char* side, const std::vector<Component>& list) {
        for (const Component& k : list) {
            QDomElement e = doc.createElement(QStringLiteral("Component"));
            e.setAttribute(QStringLiteral("side"), QString::fromLatin1(side));
            e.setAttribute(QStringLiteral("type"), k.type);
            e.setAttribute(QStringLiteral("width"), n6(k.width));
            e.setAttribute(QStringLiteral("slope"), n6(k.slope));
            e.setAttribute(QStringLiteral("depth"), n6(k.depth));
            e.setAttribute(QStringLiteral("height"), n6(k.height));
            e.setAttribute(QStringLiteral("foreSlope"), n6(k.foreSlope));
            e.setAttribute(QStringLiteral("backSlope"), n6(k.backSlope));
            e.setAttribute(QStringLiteral("cutSlope"), n6(k.cutSlope));
            e.setAttribute(QStringLiteral("fillSlope"), n6(k.fillSlope));
            e.setAttribute(QStringLiteral("maxWidth"), n6(k.maxWidth));
            c.appendChild(e);
        }
    };
    write("right", a.right);
    if (!a.symmetric)
        write("left", a.left);
    return doc.toByteArray(1);
}

bool assemblyOf(const QByteArray& xml, Assembly& a)
{
    QDomDocument doc;
    const QDomElement c = root(doc, xml, kAssembly);
    if (c.isNull())
        return false;
    a = Assembly();
    a.name = c.attribute(QStringLiteral("name"));
    a.symmetric = c.attribute(QStringLiteral("symmetric"), QStringLiteral("1")) == QLatin1String("1");
    a.at = {num(c, "x"), num(c, "y")};
    for (QDomElement e = c.firstChildElement(QStringLiteral("Component")); !e.isNull(); e = e.nextSiblingElement(QStringLiteral("Component"))) {
        Component k;
        k.type = e.attribute(QStringLiteral("type"), k.type);
        k.width = std::max(0.0, num(e, "width", k.width));
        k.slope = num(e, "slope", k.slope);
        k.depth = std::max(0.0, num(e, "depth", k.depth));
        k.height = num(e, "height", k.height);
        k.foreSlope = std::max(0.0, num(e, "foreSlope", k.foreSlope));
        k.backSlope = std::max(0.0, num(e, "backSlope", k.backSlope));
        k.cutSlope = std::max(0.01, num(e, "cutSlope", k.cutSlope));
        k.fillSlope = std::max(0.01, num(e, "fillSlope", k.fillSlope));
        k.maxWidth = std::max(1.0, num(e, "maxWidth", k.maxWidth));
        (e.attribute(QStringLiteral("side")) == QLatin1String("left") ? a.left : a.right).push_back(k);
    }
    return true;
}

bool isAssembly(const QByteArray& xml) { return xml.left(4096).contains("<InfoModelAssembly"); }

// ---------------------------------------------------------------- Superelevação

double fmax(double v)
{
    // DNIT (Manual de Projeto Geométrico): atrito transversal máximo por velocidade de projeto.
    static const double table[][2] = {{30, 0.20}, {40, 0.18}, {50, 0.16}, {60, 0.15}, {70, 0.15}, {80, 0.14},
                                      {90, 0.14}, {100, 0.13}, {110, 0.12}, {120, 0.11}};
    if (v <= table[0][0])
        return table[0][1];
    for (size_t i = 1; i < std::size(table); ++i)
        if (v <= table[i][0]) {
            const double t = (v - table[i - 1][0]) / (table[i][0] - table[i - 1][0]);
            return table[i - 1][1] + (table[i][1] - table[i - 1][1]) * t;
        }
    return table[std::size(table) - 1][1];
}

double minRadius(double v, double emax) { return v * v / (127.0 * (emax / 100.0 + fmax(v))); }

double superFor(double r, double v, double emax)
{
    if (r <= 0)
        return 0;
    const double rmin = minRadius(v, emax);
    if (r <= rmin)
        return emax;
    return std::max(0.0, emax * (2 * rmin / r - rmin * rmin / (r * r)));
}

double maxRelativeGrade(double v)
{
    static const double table[][2] = {{30, 0.75}, {40, 0.70}, {50, 0.65}, {60, 0.60}, {70, 0.55}, {80, 0.50},
                                      {90, 0.47}, {100, 0.44}, {110, 0.42}, {120, 0.40}};
    if (v <= table[0][0])
        return table[0][1];
    for (size_t i = 1; i < std::size(table); ++i)
        if (v <= table[i][0]) {
            const double t = (v - table[i - 1][0]) / (table[i][0] - table[i - 1][0]);
            return table[i - 1][1] + (table[i][1] - table[i - 1][1]) * t;
        }
    return table[std::size(table) - 1][1];
}

Superelevation computeSuper(const civildesign::Alignment& a, double speed, double emax, double normal, double width)
{
    Superelevation s;
    s.speed = speed;
    s.emax = emax;
    s.normal = normal;
    s.width = width;
    double sta = a.staStart;
    const double rel = maxRelativeGrade(speed);
    for (const civildesign::Element& el : a.elems) {
        const double len = el.length();
        if (el.curve) {
            SuperCurve c;
            c.pc = sta;
            c.pt = sta + len;
            c.radius = el.r;
            c.right = el.cw;
            c.e = std::round(superFor(el.r, speed, emax) * 10) / 10;
            // Transição: largura girada x superelevação / rampa relativa (mínimo 30 m, múltiplo de 5).
            c.runoff = std::max(30.0, std::ceil(width * c.e / rel / 5.0) * 5.0);
            c.runout = c.e > 0 ? c.runoff * normal / c.e : 0;
            if (c.e > 0)
                s.curves.push_back(c);
        }
        sta += len;
    }
    return s;
}

void slopesAt(const Superelevation& s, double sta, double& left, double& right)
{
    left = right = -s.normal;
    for (const SuperCurve& c : s.curves) {
        // Começo e fim da superelevação total e das transições (parte na tangente, parte na curva).
        const double inTangent = c.runoff * s.tangentShare;
        const double fullIn = std::min(c.pc + (c.runoff - inTangent), (c.pc + c.pt) / 2);
        const double fullOut = std::max(c.pt - (c.runoff - inTangent), (c.pc + c.pt) / 2);
        const double runIn0 = fullIn - c.runoff - c.runout; // começo de tudo
        const double runOut1 = fullOut + c.runoff + c.runout;
        if (sta <= runIn0 || sta >= runOut1)
            continue;
        // Distância até o fim da transição mais próxima (0 = abaulamento normal, runout+runoff = total).
        double t = 0;
        if (sta < fullIn)
            t = sta - runIn0;
        else if (sta > fullOut)
            t = runOut1 - sta;
        else
            t = c.runout + c.runoff;
        // Lado externo: -n -> 0 no runout, 0 -> +e no runoff; interno: -n até o externo chegar a +n, depois -n -> -e.
        const double rate = (c.e + s.normal) / std::max(1e-9, c.runout + c.runoff);
        const double outer = std::min(c.e, -s.normal + rate * t);
        const double inner = outer <= s.normal ? -s.normal : -outer;
        if (c.right) {
            left = outer;  // externo sobe para fora do eixo
            right = inner; // interno desce
        } else {
            right = outer;
            left = inner;
        }
        return;
    }
}

QString superFile(const QString& alignmentName) { return QStringLiteral("Superelevation - ") + alignmentName + QStringLiteral(".xml"); }

QByteArray superXml(const Superelevation& s)
{
    QDomDocument doc;
    doc.setContent(civildesign::emptyItem(kSuper, QString()));
    QDomElement c = doc.documentElement().firstChildElement(kSuper);
    c.setAttribute(QStringLiteral("alignment"), s.alignmentFile);
    c.setAttribute(QStringLiteral("speed"), n6(s.speed));
    c.setAttribute(QStringLiteral("emax"), n6(s.emax));
    c.setAttribute(QStringLiteral("normal"), n6(s.normal));
    c.setAttribute(QStringLiteral("width"), n6(s.width));
    c.setAttribute(QStringLiteral("tangentShare"), n6(s.tangentShare));
    for (const SuperCurve& k : s.curves) {
        QDomElement e = doc.createElement(QStringLiteral("Curve"));
        e.setAttribute(QStringLiteral("pc"), n6(k.pc));
        e.setAttribute(QStringLiteral("pt"), n6(k.pt));
        e.setAttribute(QStringLiteral("radius"), n6(k.radius));
        e.setAttribute(QStringLiteral("right"), k.right ? 1 : 0);
        e.setAttribute(QStringLiteral("e"), n6(k.e));
        e.setAttribute(QStringLiteral("runoff"), n6(k.runoff));
        e.setAttribute(QStringLiteral("runout"), n6(k.runout));
        c.appendChild(e);
    }
    return doc.toByteArray(1);
}

bool superOf(const QByteArray& xml, Superelevation& s)
{
    QDomDocument doc;
    const QDomElement c = root(doc, xml, kSuper);
    if (c.isNull())
        return false;
    s = Superelevation();
    s.alignmentFile = c.attribute(QStringLiteral("alignment"));
    s.speed = num(c, "speed", 80);
    s.emax = num(c, "emax", 8);
    s.normal = num(c, "normal", 2);
    s.width = num(c, "width", 3.6);
    s.tangentShare = std::clamp(num(c, "tangentShare", 0.6), 0.0, 1.0);
    for (QDomElement e = c.firstChildElement(QStringLiteral("Curve")); !e.isNull(); e = e.nextSiblingElement(QStringLiteral("Curve")))
        s.curves.push_back({num(e, "pc"), num(e, "pt"), num(e, "radius"), e.attribute(QStringLiteral("right")) == QLatin1String("1"), num(e, "e"),
                            std::max(0.0, num(e, "runoff")), std::max(0.0, num(e, "runout"))});
    return true;
}

bool isSuper(const QByteArray& xml) { return xml.left(4096).contains("<InfoModelSuperelevation"); }

// ---------------------------------------------------------------- Corredor

QString corridorFile(const QString& name) { return QStringLiteral("Corridor - ") + name + QStringLiteral(".xml"); }

QByteArray corridorXml(const Corridor& c)
{
    QDomDocument doc;
    doc.setContent(civildesign::emptyItem(kCorridor, c.name));
    QDomElement e = doc.documentElement().firstChildElement(kCorridor);
    e.setAttribute(QStringLiteral("alignment"), c.alignmentFile);
    e.setAttribute(QStringLiteral("profile"), c.profile);
    e.setAttribute(QStringLiteral("assembly"), c.assemblyFile);
    e.setAttribute(QStringLiteral("surface"), c.surfaceFile);
    e.setAttribute(QStringLiteral("start"), n6(c.startSta));
    e.setAttribute(QStringLiteral("end"), n6(c.endSta));
    e.setAttribute(QStringLiteral("stepTangent"), n6(c.stepTangent));
    e.setAttribute(QStringLiteral("stepCurve"), n6(c.stepCurve));
    e.setAttribute(QStringLiteral("super"), c.useSuper ? 1 : 0);
    if (!c.resultSurface.isEmpty())
        e.setAttribute(QStringLiteral("resultSurface"), c.resultSurface);
    writeStyle(doc, e, c.style);
    return doc.toByteArray(1);
}

bool corridorOf(const QByteArray& xml, Corridor& c)
{
    QDomDocument doc;
    const QDomElement e = root(doc, xml, kCorridor);
    if (e.isNull())
        return false;
    c = Corridor();
    c.name = e.attribute(QStringLiteral("name"));
    c.alignmentFile = e.attribute(QStringLiteral("alignment"));
    c.profile = e.attribute(QStringLiteral("profile"));
    c.assemblyFile = e.attribute(QStringLiteral("assembly"));
    c.surfaceFile = e.attribute(QStringLiteral("surface"));
    c.startSta = num(e, "start");
    c.endSta = num(e, "end");
    c.stepTangent = std::max(0.5, num(e, "stepTangent", 20));
    c.stepCurve = std::max(0.5, num(e, "stepCurve", 10));
    c.useSuper = e.attribute(QStringLiteral("super"), QStringLiteral("1")) == QLatin1String("1");
    c.resultSurface = e.attribute(QStringLiteral("resultSurface"));
    c.style = civilstyle::objectStyleOf(e).style;
    return true;
}

bool isCorridor(const QByteArray& xml) { return xml.left(4096).contains("<InfoModelCorridor"); }

Section section(const civildesign::Alignment& a, double sta, double zAxis, const Assembly& as, double slopeLeft, double slopeRight,
                const void* groundTin)
{
    const auto* tin = static_cast<const landxml::Tin*>(groundTin);
    Section s;
    s.sta = sta;
    s.zAxis = zAxis;
    a.pointAt(sta, s.p, &s.dir);
    std::vector<SectionPoint> sides[2];
    for (int k = 0; k < 2; ++k) {
        const bool left = k == 0;
        const double sign = left ? -1 : 1;
        // Normal para o lado (direita = direção girada -90°).
        const WorldPoint nrm = left ? WorldPoint{-std::sin(s.dir), std::cos(s.dir)} : WorldPoint{std::sin(s.dir), -std::cos(s.dir)};
        const double laneSlope = left ? slopeLeft : slopeRight;
        double x = 0, z = zAxis;
        auto add = [&](const QString& code, double depth) { sides[k].push_back({sign * x, z, code, depth}); };
        auto groundAt = [&](double off, double& zg) { return tin && tin->elevation(s.p.x + nrm.x * off, s.p.y + nrm.y * off, zg); };
        double lastLane = laneSlope;
        for (const Component& c : as.side(left)) {
            if (c.type == QLatin1String("Lane")) {
                const double sl = std::isnan(laneSlope) ? c.slope : laneSlope;
                lastLane = sl;
                x += c.width;
                z += c.width * sl / 100;
                add(QStringLiteral("ETW"), c.depth);
            } else if (c.type == QLatin1String("Shoulder")) {
                // No lado de dentro da curva o acostamento acompanha a pista quando ela desce mais.
                const double sl = !std::isnan(lastLane) && lastLane < c.slope ? lastLane : c.slope;
                x += c.width;
                z += c.width * sl / 100;
                add(QStringLiteral("ES"), c.depth);
            } else if (c.type == QLatin1String("Curb")) {
                z += c.height;
                add(QStringLiteral("TC"), 0);
                x += c.width;
                add(QStringLiteral("BC"), 0);
            } else if (c.type == QLatin1String("Sidewalk")) {
                x += c.width;
                z += c.width * c.slope / 100;
                add(QStringLiteral("SW"), 0);
            } else if (c.type == QLatin1String("Ditch")) {
                const double d = std::max(0.0, c.depth);
                x += d * c.foreSlope;
                z -= d;
                add(QStringLiteral("DITCH_IN"), 0);
                if (c.width > 0) {
                    x += c.width;
                    add(QStringLiteral("DITCH"), 0);
                }
                x += d * c.backSlope;
                z += d;
                add(QStringLiteral("DITCH_OUT"), 0);
            } else if (c.type == QLatin1String("Daylight")) {
                double zg = 0;
                if (!groundAt(x, zg)) {
                    s.daylightMissed = true;
                    continue;
                }
                const bool cut = zg > z;
                const double slope = cut ? 1.0 / c.cutSlope : -1.0 / c.fillSlope;
                auto diff = [&](double d, bool& ok) {
                    double g = 0;
                    ok = groundAt(x + d, g);
                    return (z + slope * d) - g;
                };
                double prev = z - zg, prevD = 0, found = -1;
                const double inc = 0.25;
                for (double d = inc; d <= c.maxWidth + 1e-9; d += inc) {
                    bool ok = false;
                    const double cur = diff(d, ok);
                    if (!ok)
                        break;
                    if ((prev <= 0) != (cur <= 0)) {
                        double lo = prevD, hi = d, flo = prev;
                        for (int it = 0; it < 40; ++it) {
                            const double m = (lo + hi) / 2;
                            bool okm = false;
                            const double fm = diff(m, okm);
                            if ((flo <= 0) == (fm <= 0)) {
                                lo = m;
                                flo = fm;
                            } else {
                                hi = m;
                            }
                        }
                        found = (lo + hi) / 2;
                        break;
                    }
                    prev = cur;
                    prevD = d;
                }
                if (found < 0) {
                    s.daylightMissed = true;
                    found = c.maxWidth;
                }
                x += found;
                z += slope * found;
                add(QStringLiteral("DAYLIGHT"), 0);
            }
        }
    }
    std::reverse(sides[0].begin(), sides[0].end());
    // Esquerda (de fora para o eixo), eixo, direita. A espessura vale para o trecho que termina no ponto:
    // no lado esquerdo invertido ela passa para o trecho seguinte.
    std::vector<SectionPoint> left = sides[0];
    for (size_t i = 0; i < left.size(); ++i)
        left[i].depth = 0;
    for (size_t i = 0; i < sides[0].size(); ++i)
        if (i + 1 < left.size())
            left[i + 1].depth = sides[0][i].depth; // trecho [i, i+1] = o que terminava em i (antes de inverter)
    s.pts = left;
    s.pts.push_back({0, zAxis, QStringLiteral("CL"), left.empty() ? 0 : sides[0].back().depth});
    for (const SectionPoint& p : sides[1])
        s.pts.push_back(p);
    // Áreas: pavimento (largura x espessura) e terraplenagem (fundo do pavimento contra o terreno).
    for (size_t i = 1; i < s.pts.size(); ++i)
        s.pavement += (s.pts[i].offset - s.pts[i - 1].offset) * s.pts[i].depth;
    if (tin && s.pts.size() >= 2) {
        const WorldPoint nr{std::sin(s.dir), -std::cos(s.dir)};
        for (size_t i = 1; i < s.pts.size(); ++i) {
            const double x0 = s.pts[i - 1].offset, x1 = s.pts[i].offset, w = x1 - x0;
            if (w <= 1e-9)
                continue;
            const int n = std::max(1, int(std::ceil(w / 0.5)));
            for (int k = 0; k < n; ++k) {
                const double t = (k + 0.5) / n;
                const double off = x0 + w * t;
                const double zd = s.pts[i - 1].z + (s.pts[i].z - s.pts[i - 1].z) * t - s.pts[i].depth;
                double zg = 0;
                if (!tin->elevation(s.p.x + nr.x * off, s.p.y + nr.y * off, zg))
                    continue;
                if (zd > zg)
                    s.fill += (zd - zg) * w / n;
                else
                    s.cut += (zg - zd) * w / n;
            }
        }
    }
    return s;
}

Result compute(const Corridor& c, const std::map<QString, QByteArray>& civil)
{
    Result r;
    const auto ait = civil.find(c.alignmentFile);
    civildesign::Alignment a;
    if (ait == civil.end() || !civildesign::alignmentOf(ait->second, a) || a.elems.empty()) {
        r.error = tr("The alignment was not found.");
        return r;
    }
    const civildesign::Profiles prof = civildesign::profilesOf(ait->second);
    std::vector<civildesign::Pvi> pvis;
    if (const auto p = prof.design.find(c.profile); p != prof.design.end())
        pvis = p->second;
    else if (c.profile.isEmpty() && !prof.design.empty())
        pvis = prof.design.begin()->second;
    if (pvis.empty()) {
        r.error = tr("The corridor needs a design profile (grade) on the alignment.");
        return r;
    }
    Assembly as;
    const auto asit = civil.find(c.assemblyFile);
    if (asit == civil.end() || !assemblyOf(asit->second, as)) {
        r.error = tr("The assembly was not found.");
        return r;
    }
    Superelevation sup;
    bool hasSuper = false;
    if (c.useSuper)
        for (const auto& [f, x] : civil)
            if (isSuper(x) && superOf(x, sup) && sup.alignmentFile == c.alignmentFile) {
                hasSuper = true;
                break;
            }
    landxml::Tin tin;
    const auto sit = civil.find(c.surfaceFile);
    const bool hasGround = sit != civil.end() && landxml::tin(sit->second, tin);
    // Estacas: a cada step (menor nas curvas), nas mudanças de elemento e nas da superelevação.
    const double s0 = std::max(a.staStart, c.startSta > 0 || c.endSta > 0 ? c.startSta : a.staStart);
    const double s1 = std::min(a.staStart + a.length(), c.endSta > 0 ? c.endSta : a.staStart + a.length());
    if (s1 <= s0) {
        r.error = tr("Invalid station range.");
        return r;
    }
    std::vector<double> stations;
    double sta = a.staStart;
    for (const civildesign::Element& el : a.elems) {
        const double len = el.length(), step = el.curve ? c.stepCurve : c.stepTangent;
        const double first = std::ceil((std::max(sta, s0) - 1e-9) / step) * step;
        stations.push_back(std::clamp(sta, s0, s1));
        for (double v = first; v < sta + len - 1e-6; v += step)
            if (v >= s0 && v <= s1)
                stations.push_back(v);
        sta += len;
    }
    stations.push_back(s1);
    if (hasSuper)
        for (const SuperCurve& k : sup.curves)
            for (double v : {k.pc, k.pt})
                if (v > s0 && v < s1)
                    stations.push_back(v);
    std::sort(stations.begin(), stations.end());
    stations.erase(std::unique(stations.begin(), stations.end(), [](double x, double y) { return std::abs(x - y) < 0.01; }), stations.end());
    const double nan = std::numeric_limits<double>::quiet_NaN();
    for (double v : stations) {
        double sl = nan, sr = nan;
        if (hasSuper)
            slopesAt(sup, v, sl, sr);
        r.sections.push_back(section(a, v, civildesign::gradeElevation(pvis, v), as, sl, sr, hasGround ? &tin : nullptr));
    }
    for (size_t i = 1; i < r.sections.size(); ++i) {
        const double d = r.sections[i].sta - r.sections[i - 1].sta;
        r.cut += (r.sections[i].cut + r.sections[i - 1].cut) / 2 * d;
        r.fill += (r.sections[i].fill + r.sections[i - 1].fill) / 2 * d;
        r.pavement += (r.sections[i].pavement + r.sections[i - 1].pavement) / 2 * d;
    }
    r.length = s1 - s0;
    r.ok = true;
    return r;
}

namespace {
WorldPoint at(const Section& s, double off)
{
    return {s.p.x + std::sin(s.dir) * off, s.p.y - std::cos(s.dir) * off};
}
} // namespace

QByteArray resultSurfaceXml(const Corridor& c, const Result& r)
{
    civildesign::Mesh m;
    m.name = c.name;
    m.desc = QCoreApplication::translate("corridor", "Corridor top surface");
    std::vector<size_t> start;
    for (const Section& s : r.sections) {
        start.push_back(m.pts.size());
        for (const SectionPoint& p : s.pts) {
            const WorldPoint w = at(s, p.offset);
            m.pts.push_back({w.x, w.y, p.z});
        }
    }
    for (size_t i = 1; i < r.sections.size(); ++i) {
        const size_t na = r.sections[i - 1].pts.size(), nb = r.sections[i].pts.size();
        if (na != nb)
            continue;
        for (size_t k = 1; k < na; ++k) {
            const int a0 = int(start[i - 1] + k - 1), a1 = int(start[i - 1] + k), b0 = int(start[i] + k - 1), b1 = int(start[i] + k);
            m.tris.push_back({a0, a1, b1});
            m.tris.push_back({a0, b1, b0});
        }
    }
    return civildesign::surfaceXml(m);
}

// ---------------------------------------------------------------- Interseção

QString intersectionFile(const QString& name) { return QStringLiteral("Intersection - ") + name + QStringLiteral(".xml"); }

QByteArray intersectionXml(const Intersection& i)
{
    QDomDocument doc;
    doc.setContent(civildesign::emptyItem(kIntersection, i.name));
    QDomElement e = doc.documentElement().firstChildElement(kIntersection);
    e.setAttribute(QStringLiteral("primary"), i.primary);
    e.setAttribute(QStringLiteral("secondary"), i.secondary);
    e.setAttribute(QStringLiteral("primaryHalf"), n6(i.primaryHalf));
    e.setAttribute(QStringLiteral("secondaryHalf"), n6(i.secondaryHalf));
    e.setAttribute(QStringLiteral("radius"), n6(i.radius));
    e.setAttribute(QStringLiteral("tangent"), n6(i.tangent));
    for (const QString& m : i.made) {
        QDomElement x = doc.createElement(QStringLiteral("Made"));
        x.setAttribute(QStringLiteral("file"), m);
        e.appendChild(x);
    }
    return doc.toByteArray(1);
}

bool intersectionOf(const QByteArray& xml, Intersection& i)
{
    QDomDocument doc;
    const QDomElement e = root(doc, xml, kIntersection);
    if (e.isNull())
        return false;
    i = Intersection();
    i.name = e.attribute(QStringLiteral("name"));
    i.primary = e.attribute(QStringLiteral("primary"));
    i.secondary = e.attribute(QStringLiteral("secondary"));
    i.primaryHalf = std::max(0.0, num(e, "primaryHalf", 3.6));
    i.secondaryHalf = std::max(0.0, num(e, "secondaryHalf", 3.6));
    i.radius = std::max(0.1, num(e, "radius", 12));
    i.tangent = std::max(0.0, num(e, "tangent", 10));
    for (QDomElement x = e.firstChildElement(QStringLiteral("Made")); !x.isNull(); x = x.nextSiblingElement(QStringLiteral("Made")))
        i.made << x.attribute(QStringLiteral("file"));
    return true;
}

bool isIntersection(const QByteArray& xml) { return xml.left(4096).contains("<InfoModelIntersection"); }

bool intersectionPoint(const civildesign::Alignment& a, const civildesign::Alignment& b, WorldPoint& p, double& staA, double& staB)
{
    // Pelos eixos em segmentos curtos (a cada 1 m).
    auto poly = [](const civildesign::Alignment& al, std::vector<WorldPoint>& pts, std::vector<double>& st) {
        const double L = al.length();
        const int n = std::max(2, int(std::ceil(L)));
        for (int k = 0; k <= n; ++k) {
            const double s = al.staStart + L * k / n;
            WorldPoint q;
            if (al.pointAt(s, q)) {
                pts.push_back(q);
                st.push_back(s);
            }
        }
    };
    std::vector<WorldPoint> pa, pb;
    std::vector<double> sa, sb;
    poly(a, pa, sa);
    poly(b, pb, sb);
    for (size_t i = 1; i < pa.size(); ++i)
        for (size_t j = 1; j < pb.size(); ++j) {
            const WorldPoint p1 = pa[i - 1], p2 = pa[i], q1 = pb[j - 1], q2 = pb[j];
            const double d = (p2.x - p1.x) * (q2.y - q1.y) - (p2.y - p1.y) * (q2.x - q1.x);
            if (std::abs(d) < 1e-12)
                continue;
            const double t = ((q1.x - p1.x) * (q2.y - q1.y) - (q1.y - p1.y) * (q2.x - q1.x)) / d;
            const double u = ((q1.x - p1.x) * (p2.y - p1.y) - (q1.y - p1.y) * (p2.x - p1.x)) / d;
            if (t >= 0 && t <= 1 && u >= 0 && u <= 1) {
                p = {p1.x + (p2.x - p1.x) * t, p1.y + (p2.y - p1.y) * t};
                staA = sa[i - 1] + (sa[i] - sa[i - 1]) * t;
                staB = sb[j - 1] + (sb[j] - sb[j - 1]) * u;
                return true;
            }
        }
    return false;
}

std::vector<std::pair<QString, QByteArray>> curbReturns(const Intersection& in, const std::map<QString, QByteArray>& civil, QString* error)
{
    std::vector<std::pair<QString, QByteArray>> out;
    civildesign::Alignment a, b;
    const auto ia = civil.find(in.primary), ib = civil.find(in.secondary);
    if (ia == civil.end() || ib == civil.end() || !civildesign::alignmentOf(ia->second, a) || !civildesign::alignmentOf(ib->second, b)) {
        if (error)
            *error = tr("The alignments were not found.");
        return out;
    }
    WorldPoint p;
    double sa = 0, sb = 0;
    if (!intersectionPoint(a, b, p, sa, sb)) {
        if (error)
            *error = tr("The alignments do not cross.");
        return out;
    }
    double da = 0, db = 0;
    WorldPoint tmp;
    a.pointAt(sa, tmp, &da);
    b.pointAt(sb, tmp, &db);
    const WorldPoint ua{std::cos(da), std::sin(da)}, ub{std::cos(db), std::sin(db)};
    const WorldPoint na{-ua.y, ua.x}, nb{-ub.y, ub.x}; // à esquerda
    int k = 0;
    for (int sA : {1, -1})
        for (int sB : {1, -1}) {
            ++k;
            // Bordos: paralelas aos eixos; canto = cruzamento dos bordos do quadrante.
            const WorldPoint pa{p.x + na.x * sA * in.primaryHalf, p.y + na.y * sA * in.primaryHalf};
            const WorldPoint pb{p.x + nb.x * sB * in.secondaryHalf, p.y + nb.y * sB * in.secondaryHalf};
            const double den = ua.x * ub.y - ua.y * ub.x;
            if (std::abs(den) < 1e-9) {
                if (error)
                    *error = tr("The alignments are parallel at the crossing.");
                return {};
            }
            const double t = ((pb.x - pa.x) * ub.y - (pb.y - pa.y) * ub.x) / den;
            const WorldPoint c{pa.x + ua.x * t, pa.y + ua.y * t};
            // Do canto, ao longo de cada bordo, para o lado do quadrante.
            WorldPoint ta = ua, tb = ub;
            if ((ta.x * nb.x + ta.y * nb.y) * sB < 0)
                ta = {-ta.x, -ta.y};
            if ((tb.x * na.x + tb.y * na.y) * sA < 0)
                tb = {-tb.x, -tb.y};
            const double cosT = std::clamp(ta.x * tb.x + ta.y * tb.y, -1.0, 1.0);
            const double theta = std::acos(cosT);
            const double T = in.radius / std::tan(theta / 2);
            const double L = T + in.tangent;
            const WorldPoint s{c.x + ta.x * L, c.y + ta.y * L}, e{c.x + tb.x * L, c.y + tb.y * L};
            civildesign::Alignment cr;
            cr.name = QStringLiteral("%1 - CR%2").arg(in.name).arg(k);
            QStringList warnings;
            cr.elems = civildesign::fromPIs({s, c, e}, {0, in.radius, 0}, &warnings);
            if (cr.elems.empty())
                continue;
            const QByteArray x = civilstyle::withObjectStyle(civildesign::alignmentXml(cr), {QString(), QStringLiteral("Curb Return"), {}});
            out.push_back({civildesign::fileName(QStringLiteral("Alignment"), cr.name), x});
        }
    return out;
}

// ---------------------------------------------------------------- O que aparece no desenho

std::vector<EntityPtr> entities(const QString& file, const QByteArray& xml, const std::map<QString, QByteArray>* civil)
{
    std::vector<EntityPtr> out;
    if (isAssembly(xml)) {
        // Desenho da seção-tipo no ponto escolhido (escala 1:1, como uma seção).
        Assembly as;
        if (!assemblyOf(xml, as))
            return out;
        const civilstyle::Style st = civilstyle::styleFor(civil, QStringLiteral("Assembly"), civilstyle::objectStyle(xml));
        auto c = object(file, as.name);
        civildesign::Alignment line;
        civildesign::Element el;
        el.s = {0, 0};
        el.e = {100, 0};
        line.elems = {el};
        const double nan = std::numeric_limits<double>::quiet_NaN();
        const Section s = section(line, 0, 0, as, nan, nan, nullptr);
        std::vector<WorldPoint> top;
        for (const SectionPoint& p : s.pts)
            top.push_back({as.at.x + p.offset, as.at.y + p.z});
        // Talude até o terreno: desenho indicativo (1 m para baixo em aterro).
        for (int sd = 0; sd < 2; ++sd) {
            const auto& comps = as.side(sd == 0);
            if (!comps.empty() && comps.back().type == QLatin1String("Daylight")) {
                const WorldPoint edge = sd == 0 ? top.front() : top.back();
                const double dx = comps.back().fillSlope * 1.0 * (sd == 0 ? -1 : 1);
                const WorldPoint toe{edge.x + dx, edge.y - 1.0};
                if (sd == 0)
                    top.insert(top.begin(), toe);
                else
                    top.push_back(toe);
            }
        }
        if (auto e = civilstyle::apply(std::make_shared<PolylineEntity>(top, false), st, QStringLiteral("links")))
            c->items.push_back(e);
        // Fundo do pavimento.
        std::vector<WorldPoint> bottom;
        for (size_t i = 1; i < s.pts.size(); ++i)
            if (s.pts[i].depth > 0) {
                bottom.push_back({as.at.x + s.pts[i - 1].offset, as.at.y + s.pts[i - 1].z - s.pts[i].depth});
                bottom.push_back({as.at.x + s.pts[i].offset, as.at.y + s.pts[i].z - s.pts[i].depth});
            }
        if (bottom.size() >= 2)
            if (auto e = civilstyle::apply(std::make_shared<PolylineEntity>(bottom, false), st, QStringLiteral("pavement")))
                c->items.push_back(e);
        if (auto e = civilstyle::apply(std::make_shared<LineEntity>(WorldPoint{as.at.x, as.at.y - 1.5}, WorldPoint{as.at.x, as.at.y + 1.5}), st,
                                       QStringLiteral("baseline")))
            c->items.push_back(e);
        const QString cat = tr("Assembly");
        c->info.push_back({cat, tr("Name"), as.name});
        c->info.push_back({cat, tr("Components (right)"), QString::number(as.right.size())});
        c->info.push_back({cat, tr("Symmetric"), as.symmetric ? tr("Yes") : tr("No")});
        out.push_back(c);
        return out;
    }
    if (isIntersection(xml)) {
        Intersection in;
        if (!intersectionOf(xml, in) || !civil)
            return out;
        civildesign::Alignment a, b;
        const auto ia = civil->find(in.primary), ib = civil->find(in.secondary);
        WorldPoint p;
        double sa = 0, sb = 0;
        if (ia == civil->end() || ib == civil->end() || !civildesign::alignmentOf(ia->second, a) || !civildesign::alignmentOf(ib->second, b)
            || !intersectionPoint(a, b, p, sa, sb))
            return out;
        const civilstyle::Style st = civilstyle::styleFor(civil, QStringLiteral("Intersection"), civilstyle::objectStyle(xml));
        auto c = object(file, in.name);
        const double r = std::max(1.0, in.radius / 3);
        if (auto e = civilstyle::apply(std::make_shared<CircleEntity>(p, r), st, QStringLiteral("marker")))
            c->items.push_back(e);
        const QString cat = tr("Intersection");
        c->info.push_back({cat, tr("Name"), in.name});
        c->info.push_back({cat, tr("Primary road"), a.name + QStringLiteral(" ") + civildesign::stationText(sa)});
        c->info.push_back({cat, tr("Secondary road"), b.name + QStringLiteral(" ") + civildesign::stationText(sb)});
        c->info.push_back({cat, tr("Curb return radius (m)"), f2(in.radius)});
        out.push_back(c);
        return out;
    }
    if (!isCorridor(xml) || !civil)
        return out;
    Corridor cd;
    if (!corridorOf(xml, cd))
        return out;
    const Result r = compute(cd, *civil);
    const civilstyle::Style st = civilstyle::find(civil, QStringLiteral("Corridor"), cd.style.isEmpty() ? civilstyle::kStandard : cd.style);
    auto c = object(file, cd.name);
    const QString cat = tr("Corridor");
    c->info.push_back({cat, tr("Name"), cd.name});
    if (!r.ok) {
        c->info.push_back({cat, tr("Error"), r.error});
        out.push_back(c);
        return out;
    }
    // Linhas longitudinais por código (lado e ordem do ponto na seção).
    std::map<QString, std::pair<std::vector<WorldPoint>, std::vector<double>>> lines;
    std::vector<QString> order;
    for (const Section& s : r.sections) {
        std::map<QString, int> seen;
        for (const SectionPoint& p : s.pts) {
            const QString key = QStringLiteral("%1%2#%3").arg(p.offset < 0 ? QLatin1Char('L') : p.offset > 0 ? QLatin1Char('R') : QLatin1Char('C')).arg(p.code).arg(seen[p.code + (p.offset < 0 ? QStringLiteral("L") : QStringLiteral("R"))]++);
            auto& l = lines[key];
            if (l.first.empty())
                order.push_back(key);
            l.first.push_back(at(s, p.offset));
            l.second.push_back(p.z);
        }
        if (s.pts.size() >= 2)
            if (auto e = civilstyle::apply(std::make_shared<LineEntity>(at(s, s.pts.front().offset), at(s, s.pts.back().offset)), st, QStringLiteral("sections")))
                c->items.push_back(e);
    }
    for (const QString& key : order) {
        const auto& [pts, zs] = lines[key];
        if (pts.size() < 2)
            continue;
        auto pl = std::make_shared<PolylineEntity>(pts, false);
        pl->zs = zs;
        if (auto e = civilstyle::apply(pl, st, key.contains(QLatin1String("DAYLIGHT")) ? QStringLiteral("daylight") : QStringLiteral("lines")))
            c->items.push_back(e);
    }
    // Modelo 3D: o topo do corredor.
    {
        civildesign::Mesh m;
        civildesign::surfaceOf(resultSurfaceXml(cd, r), m);
        auto mesh = std::make_shared<ModelerEntity>();
        mesh->dxfType = QStringLiteral("MESH");
        std::set<std::pair<int, int>> edges;
        for (const auto& p : m.pts)
            mesh->verts.push_back({p.x, p.y, p.z});
        for (const auto& t : m.tris) {
            mesh->tris.push_back(t);
            for (int k = 0; k < 3; ++k)
                edges.insert({std::min(t[k], t[(k + 1) % 3]), std::max(t[k], t[(k + 1) % 3])});
        }
        mesh->edges.assign(edges.begin(), edges.end());
        mesh->fverts = mesh->verts;
        mesh->props.layer = QStringLiteral("IM-ROAD-CORR");
        c->model.push_back(mesh);
        c->ownModel = true;
    }
    QString alName = cd.alignmentFile;
    if (const auto it = civil->find(cd.alignmentFile); it != civil->end())
        landxml::kindOf(it->second, &alName);
    QString asName = cd.assemblyFile;
    if (const auto it = civil->find(cd.assemblyFile); it != civil->end())
        landxml::kindOf(it->second, &asName);
    c->info.push_back({cat, tr("Alignment"), alName});
    c->info.push_back({cat, tr("Profile"), cd.profile});
    c->info.push_back({cat, tr("Assembly"), asName});
    c->info.push_back({cat, tr("Length (m)"), f2(r.length)});
    c->info.push_back({cat, tr("Sections"), QString::number(r.sections.size())});
    if (!cd.surfaceFile.isEmpty()) {
        c->info.push_back({cat, tr("Cut volume (m³)"), f2(r.cut)});
        c->info.push_back({cat, tr("Fill volume (m³)"), f2(r.fill)});
    }
    c->info.push_back({cat, tr("Pavement volume (m³)"), f2(r.pavement)});
    out.push_back(c);
    return out;
}

bool dependsOn(const QByteArray& xml, const std::set<QString>& files, const std::map<QString, QByteArray>& civil)
{
    if (isCorridor(xml)) {
        Corridor c;
        if (!corridorOf(xml, c))
            return false;
        if (files.count(c.alignmentFile) || files.count(c.assemblyFile) || files.count(c.surfaceFile))
            return true;
        for (const QString& f : files)
            if (const auto it = civil.find(f); it != civil.end() && isSuper(it->second)) {
                Superelevation s;
                if (superOf(it->second, s) && s.alignmentFile == c.alignmentFile)
                    return true;
            } else if (it == civil.end() && f.startsWith(QLatin1String("Superelevation - "))) {
                return true; // superelevação apagada
            }
        return false;
    }
    if (isIntersection(xml)) {
        Intersection i;
        return intersectionOf(xml, i) && (files.count(i.primary) || files.count(i.secondary));
    }
    return false;
}

bool isCorridorItem(const QByteArray& xml) { return isAssembly(xml) || isCorridor(xml) || isSuper(xml) || isIntersection(xml); }

} // namespace corridor
