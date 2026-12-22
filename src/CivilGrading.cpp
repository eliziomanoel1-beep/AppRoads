#include "CivilGrading.h"

#include "CivilDesign.h"
#include "CivilEntity.h"
#include "CivilStyles.h"
#include "LandXml.h"
#include "Modeler.h"

#include <QCoreApplication>
#include <QDomDocument>

#include <algorithm>
#include <cmath>

namespace grading {

namespace {
const QString kGradingTag = QStringLiteral("InfoModelGrading");
QString tr(const char* s) { return QCoreApplication::translate("grading", s); }
QString n6(double v) { return QString::number(v, 'f', 6); }
double num(const QDomElement& e, const char* a, double def)
{
    bool ok = false;
    const double v = e.attribute(QString::fromLatin1(a)).toDouble(&ok);
    return ok ? v : def;
}
double d2(const WorldPoint& a, const WorldPoint& b) { return std::hypot(b.x - a.x, b.y - a.y); }

// Estilo gravado no elemento (<Feature code="InfoModelStyle"><Property label="style" .../>).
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
} // namespace

bool FeatureLine::closed() const { return pts.size() > 2 && d2(pts.front(), pts.back()) < 1e-6; }

double FeatureLine::length2d() const
{
    double l = 0;
    for (size_t i = 1; i < pts.size(); ++i)
        l += d2(pts[i - 1], pts[i]);
    return l;
}

double FeatureLine::length3d() const
{
    double l = 0;
    for (size_t i = 1; i < pts.size(); ++i)
        l += std::hypot(d2(pts[i - 1], pts[i]), zs[i] - zs[i - 1]);
    return l;
}

std::vector<double> FeatureLine::grades() const
{
    std::vector<double> g;
    for (size_t i = 1; i < pts.size(); ++i) {
        const double d = d2(pts[i - 1], pts[i]);
        g.push_back(d > 1e-9 ? (zs[i] - zs[i - 1]) / d * 100 : 0);
    }
    return g;
}

QString featureFile(const QString& site) { return civildesign::fileName(QStringLiteral("Feature Lines"), site); }

QByteArray featureLinesXml(const QString& site, const std::vector<FeatureLine>& lines)
{
    QDomDocument doc;
    doc.setContent(civildesign::emptyItem(QStringLiteral("PlanFeatures"), site));
    QDomElement col = doc.documentElement().firstChildElement(QStringLiteral("PlanFeatures"));
    for (const FeatureLine& f : lines) {
        QDomElement pf = doc.createElement(QStringLiteral("PlanFeature"));
        pf.setAttribute(QStringLiteral("name"), f.name);
        if (!f.desc.isEmpty())
            pf.setAttribute(QStringLiteral("desc"), f.desc);
        QDomElement cg = doc.createElement(QStringLiteral("CoordGeom"));
        QDomElement il = doc.createElement(QStringLiteral("IrregularLine"));
        QStringList list;
        for (size_t i = 0; i < f.pts.size(); ++i)
            list << n6(f.pts[i].y) << n6(f.pts[i].x) << n6(i < f.zs.size() ? f.zs[i] : 0);
        if (!f.pts.empty()) {
            QDomElement s = doc.createElement(QStringLiteral("Start"));
            s.appendChild(doc.createTextNode(list.mid(0, 3).join(QLatin1Char(' '))));
            QDomElement e = doc.createElement(QStringLiteral("End"));
            e.appendChild(doc.createTextNode(list.mid(list.size() - 3).join(QLatin1Char(' '))));
            il.appendChild(s);
            il.appendChild(e);
        }
        QDomElement pl = doc.createElement(QStringLiteral("PntList3D"));
        pl.appendChild(doc.createTextNode(list.join(QLatin1Char(' '))));
        il.appendChild(pl);
        cg.appendChild(il);
        pf.appendChild(cg);
        writeStyle(doc, pf, f.style);
        col.appendChild(pf);
    }
    return doc.toByteArray(1);
}

std::vector<FeatureLine> featureLinesOf(const QByteArray& xml, QString* site)
{
    std::vector<FeatureLine> out;
    QDomDocument doc;
    if (!doc.setContent(xml))
        return out;
    const QDomElement col = doc.documentElement().firstChildElement(QStringLiteral("PlanFeatures"));
    if (site)
        *site = col.attribute(QStringLiteral("name"));
    for (QDomElement pf = col.firstChildElement(QStringLiteral("PlanFeature")); !pf.isNull(); pf = pf.nextSiblingElement(QStringLiteral("PlanFeature"))) {
        FeatureLine f;
        f.name = pf.attribute(QStringLiteral("name"));
        f.desc = pf.attribute(QStringLiteral("desc"));
        f.style = civilstyle::objectStyleOf(pf).style;
        const QDomElement cg = pf.firstChildElement(QStringLiteral("CoordGeom"));
        for (QDomElement g = cg.firstChildElement(); !g.isNull(); g = g.nextSiblingElement()) {
            const QDomElement pl = g.firstChildElement(QStringLiteral("PntList3D"));
            QStringList v = (pl.isNull() ? g.firstChildElement(QStringLiteral("PntList2D")) : pl).text().simplified().split(QLatin1Char(' '), Qt::SkipEmptyParts);
            const int dim = pl.isNull() ? 2 : 3;
            if (g.tagName() == QLatin1String("Line")) {
                v = (g.firstChildElement(QStringLiteral("Start")).text().simplified() + QLatin1Char(' ') + g.firstChildElement(QStringLiteral("End")).text().simplified())
                        .split(QLatin1Char(' '), Qt::SkipEmptyParts);
            }
            const int stride = g.tagName() == QLatin1String("Line") ? std::max(2, int(v.size()) / 2) : dim;
            for (int i = 0; i + 1 < v.size(); i += stride) {
                const WorldPoint p{v[i + 1].toDouble(), v[i].toDouble()};
                if (!f.pts.empty() && d2(f.pts.back(), p) < 1e-9)
                    continue;
                f.pts.push_back(p);
                f.zs.push_back(stride >= 3 && i + 2 < v.size() ? v[i + 2].toDouble() : 0.0);
            }
        }
        if (f.pts.size() >= 2)
            out.push_back(std::move(f));
    }
    return out;
}

bool isFeatureLines(const QByteArray& xml) { return xml.left(4096).contains("<PlanFeatures"); }

const FeatureLine* findLine(const std::vector<FeatureLine>& lines, const QString& name)
{
    for (const FeatureLine& f : lines)
        if (f.name == name)
            return &f;
    return nullptr;
}

int elevationsFromSurface(FeatureLine& f, const landxml::Tin& tin)
{
    int n = 0;
    for (size_t i = 0; i < f.pts.size(); ++i) {
        double z = 0;
        if (tin.elevation(f.pts[i].x, f.pts[i].y, z)) {
            f.zs[i] = z;
            ++n;
        }
    }
    return n;
}

void densify(FeatureLine& f, double step)
{
    if (step <= 0 || f.pts.size() < 2)
        return;
    std::vector<WorldPoint> p{f.pts.front()};
    std::vector<double> z{f.zs.front()};
    for (size_t i = 1; i < f.pts.size(); ++i) {
        const double d = d2(f.pts[i - 1], f.pts[i]);
        const int n = int(std::ceil(d / step - 1e-9));
        for (int k = 1; k < n; ++k) {
            const double t = double(k) / n;
            p.push_back({f.pts[i - 1].x + (f.pts[i].x - f.pts[i - 1].x) * t, f.pts[i - 1].y + (f.pts[i].y - f.pts[i - 1].y) * t});
            z.push_back(f.zs[i - 1] + (f.zs[i] - f.zs[i - 1]) * t);
        }
        p.push_back(f.pts[i]);
        z.push_back(f.zs[i]);
    }
    f.pts = std::move(p);
    f.zs = std::move(z);
}

void gradeBetween(FeatureLine& f, size_t i, size_t j)
{
    if (i > j)
        std::swap(i, j);
    if (j >= f.pts.size() || j - i < 2)
        return;
    double total = 0;
    for (size_t k = i + 1; k <= j; ++k)
        total += d2(f.pts[k - 1], f.pts[k]);
    if (total < 1e-9)
        return;
    double run = 0;
    for (size_t k = i + 1; k < j; ++k) {
        run += d2(f.pts[k - 1], f.pts[k]);
        f.zs[k] = f.zs[i] + (f.zs[j] - f.zs[i]) * run / total;
    }
}

size_t insertVertex(FeatureLine& f, const WorldPoint& p)
{
    size_t best = 0;
    double bestD = 1e300, bestT = 0;
    for (size_t i = 1; i < f.pts.size(); ++i) {
        const WorldPoint a = f.pts[i - 1], b = f.pts[i];
        const double dx = b.x - a.x, dy = b.y - a.y, l2 = dx * dx + dy * dy;
        const double t = l2 > 0 ? std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / l2, 0.0, 1.0) : 0;
        const double d = std::hypot(a.x + dx * t - p.x, a.y + dy * t - p.y);
        if (d < bestD) {
            bestD = d;
            best = i;
            bestT = t;
        }
    }
    if (best == 0)
        return 0;
    const double z = f.zs[best - 1] + (f.zs[best] - f.zs[best - 1]) * bestT;
    f.pts.insert(f.pts.begin() + long(best), p);
    f.zs.insert(f.zs.begin() + long(best), z);
    return best;
}

void reverse(FeatureLine& f)
{
    std::reverse(f.pts.begin(), f.pts.end());
    std::reverse(f.zs.begin(), f.zs.end());
}

// ---------------------------------------------------------------- Grading

QString gradingFile(const QString& name) { return QStringLiteral("Grading - ") + name + QStringLiteral(".xml"); }

QByteArray gradingXml(const Grading& g)
{
    QDomDocument doc;
    doc.setContent(civildesign::emptyItem(kGradingTag, g.name));
    QDomElement c = doc.documentElement().firstChildElement(kGradingTag);
    c.setAttribute(QStringLiteral("featureFile"), g.featureFile);
    c.setAttribute(QStringLiteral("feature"), g.featureName);
    c.setAttribute(QStringLiteral("side"), int(g.side));
    c.setAttribute(QStringLiteral("criteria"), int(g.criteria));
    c.setAttribute(QStringLiteral("surface"), g.surfaceFile);
    c.setAttribute(QStringLiteral("cutSlope"), n6(g.cutSlope));
    c.setAttribute(QStringLiteral("fillSlope"), n6(g.fillSlope));
    c.setAttribute(QStringLiteral("distance"), n6(g.distance));
    c.setAttribute(QStringLiteral("grade"), n6(g.grade));
    c.setAttribute(QStringLiteral("elevation"), n6(g.elevation));
    c.setAttribute(QStringLiteral("maxDistance"), n6(g.maxDistance));
    c.setAttribute(QStringLiteral("step"), n6(g.step));
    c.setAttribute(QStringLiteral("infill"), g.infill ? 1 : 0);
    if (!g.resultSurface.isEmpty())
        c.setAttribute(QStringLiteral("resultSurface"), g.resultSurface);
    writeStyle(doc, c, g.style);
    return doc.toByteArray(1);
}

bool gradingOf(const QByteArray& xml, Grading& g)
{
    QDomDocument doc;
    if (!doc.setContent(xml))
        return false;
    const QDomElement c = doc.documentElement().firstChildElement(kGradingTag);
    if (c.isNull())
        return false;
    g = Grading();
    g.name = c.attribute(QStringLiteral("name"));
    g.featureFile = c.attribute(QStringLiteral("featureFile"));
    g.featureName = c.attribute(QStringLiteral("feature"));
    g.side = Side(std::clamp(c.attribute(QStringLiteral("side")).toInt(), 0, 2));
    g.criteria = Criteria(std::clamp(c.attribute(QStringLiteral("criteria")).toInt(), 0, 2));
    g.surfaceFile = c.attribute(QStringLiteral("surface"));
    g.cutSlope = std::max(0.01, num(c, "cutSlope", 1));
    g.fillSlope = std::max(0.01, num(c, "fillSlope", 1.5));
    g.distance = std::max(0.0, num(c, "distance", 5));
    g.grade = num(c, "grade", -2);
    g.elevation = num(c, "elevation", 0);
    g.maxDistance = std::max(1.0, num(c, "maxDistance", 100));
    g.step = std::max(0.1, num(c, "step", 2));
    g.infill = c.attribute(QStringLiteral("infill"), QStringLiteral("1")) == QLatin1String("1");
    g.resultSurface = c.attribute(QStringLiteral("resultSurface"));
    g.style = civilstyle::objectStyleOf(c).style;
    return true;
}

bool isGrading(const QByteArray& xml) { return xml.left(4096).contains("<InfoModelGrading"); }

namespace {
// Direção para fora (normal à esquerda ou à direita) no vértice i: média das normais dos trechos.
WorldPoint normalAt(const std::vector<WorldPoint>& p, size_t i, bool closed, bool left)
{
    auto segN = [&](size_t a, size_t b) {
        const double dx = p[b].x - p[a].x, dy = p[b].y - p[a].y, l = std::hypot(dx, dy);
        return l > 1e-12 ? WorldPoint{-dy / l, dx / l} : WorldPoint{0, 0}; // à esquerda
    };
    const size_t n = p.size();
    WorldPoint s{0, 0};
    if (i > 0)
        s = segN(i - 1, i);
    else if (closed)
        s = segN(n - 2, n - 1);
    WorldPoint t{0, 0};
    if (i + 1 < n)
        t = segN(i, i + 1);
    else if (closed)
        t = segN(0, 1);
    WorldPoint m{s.x + t.x, s.y + t.y};
    double l = std::hypot(m.x, m.y);
    if (l < 1e-9) {
        m = i + 1 < n ? t : s;
        l = std::hypot(m.x, m.y);
    }
    m = {m.x / l, m.y / l};
    // Canto: a normal média encurta; compensa para o talude manter a distância (limitado).
    const WorldPoint ref = i + 1 < n ? t : s;
    const double cosA = std::max(0.3, m.x * ref.x + m.y * ref.y);
    m = {m.x / cosA, m.y / cosA};
    return left ? m : WorldPoint{-m.x, -m.y};
}

bool inside(const std::vector<WorldPoint>& poly, const WorldPoint& p)
{
    bool in = false;
    for (size_t i = 0, j = poly.size() - 1; i < poly.size(); j = i++)
        if ((poly[i].y > p.y) != (poly[j].y > p.y) && p.x < (poly[j].x - poly[i].x) * (p.y - poly[i].y) / (poly[j].y - poly[i].y) + poly[i].x)
            in = !in;
    return in;
}
} // namespace

Result compute(const Grading& g, const FeatureLine& baseLine, const landxml::Tin* ground)
{
    Result r;
    FeatureLine f = baseLine;
    densify(f, g.step);
    const bool closed = f.closed();
    if (closed) { // o último repete o primeiro
        f.pts.pop_back();
        f.zs.pop_back();
    }
    std::vector<WorldPoint> ring = f.pts;
    if (closed)
        ring.push_back(f.pts.front());
    const int sides = g.side == Side::Both ? 2 : 1;
    // Índices do começo de cada lado em base/target (para montar os triângulos).
    std::vector<size_t> sideStart;
    for (int s = 0; s < sides; ++s) {
        const bool left = g.side == Side::Left || (g.side == Side::Both && s == 0);
        sideStart.push_back(r.base.size());
        for (size_t i = 0; i < f.pts.size(); ++i) {
            const WorldPoint p = f.pts[i];
            const double z0 = f.zs[i];
            const WorldPoint nrm = normalAt(ring, i, closed, left);
            WorldPoint q = p;
            double zq = z0;
            int kind = 0;
            if (g.criteria == Criteria::Distance) {
                q = {p.x + nrm.x * g.distance, p.y + nrm.y * g.distance};
                zq = z0 + g.distance * g.grade / 100;
                kind = zq >= z0 ? 1 : -1;
            } else if (g.criteria == Criteria::Elevation) {
                const double dz = g.elevation - z0;
                const double d = std::abs(dz) * (dz >= 0 ? g.cutSlope : g.fillSlope);
                q = {p.x + nrm.x * d, p.y + nrm.y * d};
                zq = g.elevation;
                kind = dz >= 0 ? 1 : -1;
            } else if (ground) {
                // Daylight: sobe em corte (terreno acima) ou desce em aterro até encontrar o terreno.
                double zg = 0;
                const bool have = ground->elevation(p.x, p.y, zg);
                const bool cut = have && zg > z0;
                const double slope = cut ? 1.0 / g.cutSlope : -1.0 / g.fillSlope;
                auto diff = [&](double d, bool& ok) {
                    double z = 0;
                    ok = ground->elevation(p.x + nrm.x * d, p.y + nrm.y * d, z);
                    return (z0 + slope * d) - z;
                };
                bool ok0 = false;
                double prev = diff(0, ok0), prevD = 0;
                if (ok0 && std::abs(prev) < 1e-6) { // a base já está no terreno
                    r.base.push_back(p);
                    r.baseZ.push_back(z0);
                    r.target.push_back(p);
                    r.targetZ.push_back(z0);
                    r.kind.push_back(0);
                    r.side.push_back(left ? 0 : 1);
                    continue;
                }
                const double inc = std::max(0.25, std::min(1.0, g.maxDistance / 200));
                bool found = false;
                for (double d = inc; d <= g.maxDistance + 1e-9; d += inc) {
                    bool ok = false;
                    const double cur = diff(d, ok);
                    if (!ok)
                        break;
                    if (ok0 && ((prev <= 0) != (cur <= 0) || std::abs(cur) < 1e-9)) {
                        double a = prevD, b = d, fa = prev;
                        for (int it = 0; it < 40; ++it) {
                            const double m = (a + b) / 2;
                            bool okm = false;
                            const double fm = diff(m, okm);
                            if ((fa <= 0) == (fm <= 0)) {
                                a = m;
                                fa = fm;
                            } else {
                                b = m;
                            }
                        }
                        const double d0 = (a + b) / 2;
                        q = {p.x + nrm.x * d0, p.y + nrm.y * d0};
                        zq = z0 + slope * d0;
                        kind = cut ? 1 : -1;
                        found = true;
                        break;
                    }
                    ok0 = true;
                    prev = cur;
                    prevD = d;
                }
                if (!found) {
                    ++r.missed;
                    const double d0 = g.maxDistance;
                    q = {p.x + nrm.x * d0, p.y + nrm.y * d0};
                    zq = z0 + slope * d0;
                }
            }
            r.base.push_back(p);
            r.baseZ.push_back(z0);
            r.target.push_back(q);
            r.targetZ.push_back(zq);
            r.kind.push_back(kind);
            r.side.push_back(left ? 0 : 1);
        }
    }
    // Superfície: faixas de triângulos entre a base e o alvo, e o miolo da base fechada.
    const size_t nb = r.base.size();
    for (size_t i = 0; i < nb; ++i) {
        r.pts.push_back(r.base[i]);
        r.zs.push_back(r.baseZ[i]);
    }
    for (size_t i = 0; i < nb; ++i) {
        r.pts.push_back(r.target[i]);
        r.zs.push_back(r.targetZ[i]);
    }
    const size_t per = f.pts.size();
    for (size_t s = 0; s < sideStart.size(); ++s) {
        const size_t o = sideStart[s];
        const size_t segs = closed ? per : per - 1;
        for (size_t k = 0; k < segs; ++k) {
            const int a = int(o + k), b = int(o + (k + 1) % per);
            const int ta = int(nb) + a, tb = int(nb) + b;
            r.tris.push_back({a, b, tb});
            r.tris.push_back({a, tb, ta});
        }
    }
    if (closed && g.infill && per >= 3) {
        std::vector<civildesign::P3> pp;
        for (size_t i = 0; i < per; ++i)
            pp.push_back({f.pts[i].x, f.pts[i].y, f.zs[i]});
        for (const auto& t : civildesign::delaunay(pp)) {
            const WorldPoint c{(pp[size_t(t[0])].x + pp[size_t(t[1])].x + pp[size_t(t[2])].x) / 3,
                               (pp[size_t(t[0])].y + pp[size_t(t[1])].y + pp[size_t(t[2])].y) / 3};
            if (inside(f.pts, c))
                r.tris.push_back({t[0], t[1], t[2]}); // os primeiros per pontos são a base do 1º lado
        }
    }
    if (ground)
        volumes(r, *ground);
    return r;
}

void volumes(Result& r, const landxml::Tin& ground)
{
    r.cut = r.fill = 0;
    for (const auto& t : r.tris) {
        const WorldPoint A = r.pts[size_t(t[0])], B = r.pts[size_t(t[1])], C = r.pts[size_t(t[2])];
        const double za = r.zs[size_t(t[0])], zb = r.zs[size_t(t[1])], zc = r.zs[size_t(t[2])];
        const double area = std::abs((B.x - A.x) * (C.y - A.y) - (B.y - A.y) * (C.x - A.x)) / 2;
        if (area < 1e-9)
            continue;
        const double edge = std::max({d2(A, B), d2(B, C), d2(C, A)});
        const int n = std::clamp(int(std::ceil(edge / 1.0)), 1, 20);
        const double sub = area / (n * n);
        // n² subtriângulos: pontos de amostra nos baricentros (u, v em terços da grade).
        for (int i = 0; i < n; ++i)
            for (int j = 0; j < n - i; ++j)
                for (int up = 0; up < 2; ++up) {
                    if (up && j == n - i - 1)
                        continue;
                    const double u = up ? (i + 2.0 / 3) / n : (i + 1.0 / 3) / n;
                    const double v = up ? (j + 2.0 / 3) / n : (j + 1.0 / 3) / n;
                    const double w = 1 - u - v;
                    const double x = A.x * w + B.x * u + C.x * v, y = A.y * w + B.y * u + C.y * v;
                    const double zd = za * w + zb * u + zc * v;
                    double zg = 0;
                    if (!ground.elevation(x, y, zg))
                        continue;
                    const double dz = zd - zg;
                    if (dz > 0)
                        r.fill += dz * sub;
                    else
                        r.cut -= dz * sub;
                }
    }
}

QByteArray resultSurfaceXml(const Grading& g, const Result& r)
{
    civildesign::Mesh m;
    m.name = g.name;
    m.desc = QCoreApplication::translate("grading", "Grading surface");
    for (size_t i = 0; i < r.pts.size(); ++i)
        m.pts.push_back({r.pts[i].x, r.pts[i].y, r.zs[i]});
    m.tris = r.tris;
    return civildesign::surfaceXml(m);
}

std::vector<EntityPtr> entities(const QString& file, const QByteArray& xml, const std::map<QString, QByteArray>* civil)
{
    std::vector<EntityPtr> out;
    if (isFeatureLines(xml)) {
        QString site;
        for (const FeatureLine& f : featureLinesOf(xml, &site)) {
            const civilstyle::Style st = civilstyle::find(civil, QStringLiteral("FeatureLine"), f.style.isEmpty() ? civilstyle::kStandard : f.style);
            auto c = std::make_shared<CivilEntity>();
            c->kind = CivilEntity::Kind::Other;
            c->name = f.name;
            c->file = file;
            c->xinfo = landxml::tag(file) + QLatin1Char('|') + f.name;
            auto pl = std::make_shared<PolylineEntity>(f.pts, false);
            pl->zs = f.zs;
            if (auto e = civilstyle::apply(pl, st, QStringLiteral("line")))
                c->items.push_back(e);
            const double s = std::clamp(f.length2d() / 200, 0.15, 1.0);
            for (const WorldPoint& p : f.pts)
                if (auto e = civilstyle::apply(std::make_shared<CircleEntity>(p, s), st, QStringLiteral("vertices")))
                    c->items.push_back(e);
            const auto gr = f.grades();
            double zmin = 1e300, zmax = -1e300, gmax = 0;
            for (double z : f.zs) {
                zmin = std::min(zmin, z);
                zmax = std::max(zmax, z);
            }
            for (double v : gr)
                gmax = std::max(gmax, std::abs(v));
            const QString cat = tr("Feature Line");
            c->info.push_back({cat, tr("Name"), f.name});
            c->info.push_back({cat, tr("Site"), site});
            c->info.push_back({cat, tr("Vertices"), QString::number(f.pts.size())});
            c->info.push_back({cat, tr("2D length"), QString::number(f.length2d(), 'f', 3)});
            c->info.push_back({cat, tr("3D length"), QString::number(f.length3d(), 'f', 3)});
            c->info.push_back({cat, tr("Minimum elevation"), QString::number(zmin, 'f', 3)});
            c->info.push_back({cat, tr("Maximum elevation"), QString::number(zmax, 'f', 3)});
            c->info.push_back({cat, tr("Maximum grade (%)"), QString::number(gmax, 'f', 2)});
            c->model.push_back(pl);
            out.push_back(c);
        }
        return out;
    }
    Grading g;
    if (!gradingOf(xml, g) || !civil)
        return out;
    const auto fit = civil->find(g.featureFile);
    if (fit == civil->end())
        return out;
    const auto lines = featureLinesOf(fit->second);
    const FeatureLine* base = findLine(lines, g.featureName);
    if (!base)
        return out;
    landxml::Tin tin;
    const auto sit = civil->find(g.surfaceFile);
    const bool hasGround = sit != civil->end() && landxml::tin(sit->second, tin);
    const Result r = compute(g, *base, hasGround ? &tin : nullptr);
    const civilstyle::Style st = civilstyle::find(civil, QStringLiteral("Grading"), g.style.isEmpty() ? civilstyle::kStandard : g.style);
    auto c = std::make_shared<CivilEntity>();
    c->kind = CivilEntity::Kind::Other;
    c->name = g.name;
    c->file = file;
    c->xinfo = landxml::tag(file) + QLatin1Char('|') + g.name;
    // Linha do alvo (daylight) por lado, e as linhas de projeção (corte ou aterro).
    const size_t per = r.base.size() / (g.side == Side::Both ? 2 : 1);
    const bool closed = base->closed();
    for (size_t o = 0; o + per <= r.target.size() && per > 0; o += per) {
        std::vector<WorldPoint> t(r.target.begin() + long(o), r.target.begin() + long(o + per));
        std::vector<double> tz(r.targetZ.begin() + long(o), r.targetZ.begin() + long(o + per));
        if (closed) {
            t.push_back(t.front());
            tz.push_back(tz.front());
        }
        auto pl = std::make_shared<PolylineEntity>(t, false);
        pl->zs = tz;
        if (auto e = civilstyle::apply(pl, st, QStringLiteral("target")))
            c->items.push_back(e);
    }
    for (size_t i = 0; i < r.base.size(); ++i) {
        if (d2(r.base[i], r.target[i]) < 1e-6)
            continue;
        auto ln = std::make_shared<PolylineEntity>(std::vector<WorldPoint>{r.base[i], r.target[i]}, false);
        ln->zs = {r.baseZ[i], r.targetZ[i]};
        if (auto e = civilstyle::apply(ln, st, r.kind[i] >= 0 ? QStringLiteral("cut") : QStringLiteral("fill")))
            c->items.push_back(e);
    }
    // Modelo 3D: a superfície do grading.
    {
        auto pf = std::make_shared<ModelerEntity>();
        pf->dxfType = QStringLiteral("MESH");
        std::set<std::pair<int, int>> edges;
        for (size_t i = 0; i < r.pts.size(); ++i)
            pf->verts.push_back({r.pts[i].x, r.pts[i].y, r.zs[i]});
        for (const auto& t : r.tris) {
            pf->tris.push_back(t);
            for (int k = 0; k < 3; ++k)
                edges.insert({std::min(t[k], t[(k + 1) % 3]), std::max(t[k], t[(k + 1) % 3])});
        }
        pf->edges.assign(edges.begin(), edges.end());
        pf->fverts = pf->verts;
        pf->props.layer = QStringLiteral("IM-GRAD-FEAT");
        c->model.push_back(pf);
        c->ownModel = true;
    }
    const QString cat = tr("Grading");
    static const char* const crit[] = {QT_TRANSLATE_NOOP("grading", "Surface (daylight)"), QT_TRANSLATE_NOOP("grading", "Distance at grade"),
                                       QT_TRANSLATE_NOOP("grading", "Elevation at slope")};
    static const char* const sides[] = {QT_TRANSLATE_NOOP("grading", "Left"), QT_TRANSLATE_NOOP("grading", "Right"), QT_TRANSLATE_NOOP("grading", "Both")};
    c->info.push_back({cat, tr("Name"), g.name});
    c->info.push_back({cat, tr("Feature line"), g.featureName});
    c->info.push_back({cat, tr("Criteria"), tr(crit[int(g.criteria)])});
    c->info.push_back({cat, tr("Side"), tr(sides[int(g.side)])});
    c->info.push_back({cat, tr("Cut slope (H:V)"), QStringLiteral("%1:1").arg(QString::number(g.cutSlope, 'f', 2))});
    c->info.push_back({cat, tr("Fill slope (H:V)"), QStringLiteral("%1:1").arg(QString::number(g.fillSlope, 'f', 2))});
    if (hasGround) {
        c->info.push_back({cat, tr("Cut volume (m³)"), QString::number(r.cut, 'f', 2)});
        c->info.push_back({cat, tr("Fill volume (m³)"), QString::number(r.fill, 'f', 2)});
        c->info.push_back({cat, tr("Net volume (m³, + fill)"), QString::number(r.fill - r.cut, 'f', 2)});
    }
    if (r.missed)
        c->info.push_back({cat, tr("Lines without daylight"), QString::number(r.missed)});
    out.push_back(c);
    return out;
}

bool dependsOn(const QByteArray& xml, const std::set<QString>& files)
{
    Grading g;
    return isGrading(xml) && gradingOf(xml, g) && (files.count(g.featureFile) || files.count(g.surfaceFile));
}

} // namespace grading
