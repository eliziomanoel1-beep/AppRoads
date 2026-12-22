#include "CivilSurvey.h"

#include "CivilDesign.h"
#include "CivilEntity.h"
#include "CivilStyles.h"
#include "LandXml.h"

#include <QCoreApplication>
#include <QDomDocument>
#include <QRegularExpression>

#include <algorithm>
#include <cmath>

namespace survey {

namespace {
constexpr double kPi = 3.14159265358979323846;
const QString kTag = QStringLiteral("InfoModelSurvey");
QString tr(const char* s) { return QCoreApplication::translate("survey", s); }
QString n6(double v) { return QString::number(v, 'f', 6); }
double num(const QDomElement& e, const char* a, double def = 0)
{
    bool ok = false;
    const double v = e.attribute(QString::fromLatin1(a)).toDouble(&ok);
    return ok ? v : def;
}
double norm360(double a)
{
    a = std::fmod(a, 360.0);
    return a < 0 ? a + 360 : a;
}
double norm180(double a)
{
    a = norm360(a);
    return a > 180 ? a - 360 : a;
}
double rad(double d) { return d * kPi / 180; }
QString f3(double v) { return QString::number(v, 'f', 3); }

// Distância horizontal e desnível (se houver zenital) de uma visada.
bool reduce(const Observation& o, double& h, double& dz, bool& hasZ)
{
    double z = 0;
    if (o.zenith.trimmed().isEmpty()) {
        h = o.distance;
        dz = 0;
        hasZ = false;
        return true;
    }
    if (!parseAngle(o.zenith, z))
        return false;
    h = o.distance * std::sin(rad(z));
    dz = o.distance * std::cos(rad(z)) + o.hi - o.ht;
    hasZ = true;
    return true;
}
} // namespace

bool parseAngle(const QString& text, double& degrees)
{
    QString t = text.trimmed();
    if (t.isEmpty())
        return false;
    const bool neg = t.startsWith(QLatin1Char('-'));
    if (neg)
        t = t.mid(1).trimmed();
    static const QRegularExpression parts(QStringLiteral("[°º'\"dDmMsS\\s:]+"));
    const bool marked = t.contains(QRegularExpression(QStringLiteral("[°º'\"dDmMsS:\\s]")));
    double v = 0;
    if (marked) {
        const QStringList p = t.split(parts, Qt::SkipEmptyParts);
        if (p.isEmpty() || p.size() > 3)
            return false;
        double scale = 1;
        for (const QString& s : p) {
            bool ok = false;
            const double x = s.toDouble(&ok);
            if (!ok)
                return false;
            v += x / scale;
            scale *= 60;
        }
    } else {
        bool ok = false;
        v = t.toDouble(&ok);
        if (!ok)
            return false;
    }
    degrees = neg ? -v : v;
    return true;
}

QString dms(double degrees, int secDecimals)
{
    const bool neg = degrees < 0;
    const double f = std::pow(10.0, secDecimals);
    long long total = std::llround(std::abs(degrees) * 3600 * f);
    const long long d = total / (3600 * (long long)f);
    total -= d * 3600 * (long long)f;
    const long long m = total / (60 * (long long)f);
    total -= m * 60 * (long long)f;
    const double s = total / f;
    QString sec = QString::number(s, 'f', secDecimals);
    if (s < 10)
        sec.prepend(QLatin1Char('0'));
    return QStringLiteral("%1%2°%3'%4\"").arg(neg ? QStringLiteral("-") : QString()).arg(d).arg(m, 2, 10, QLatin1Char('0')).arg(sec);
}

Result compute(const Survey& s)
{
    Result r;
    const size_t n = s.stations.size();
    if (n < 2) {
        r.error = tr("The traverse needs at least 2 stations.");
        return r;
    }
    double az0 = 0;
    if (!parseAngle(s.startAzimuth, az0)) {
        r.error = tr("Invalid starting azimuth.");
        return r;
    }
    const size_t legs = s.closedLoop ? n : n - 1;
    std::vector<double> ang(n, 0.0), h(legs, 0.0), dz(legs, 0.0);
    bool allZ = true;
    for (size_t i = 0; i < n; ++i) {
        const bool needAngle = s.closedLoop ? true : (i >= 1 && i + 1 < n);
        if (needAngle && !parseAngle(s.stations[i].angle, ang[i])) {
            r.error = tr("Invalid horizontal angle at station %1.").arg(s.stations[i].name);
            return r;
        }
        if (i < legs) {
            bool hz = false;
            if (!reduce(s.stations[i], h[i], dz[i], hz)) {
                r.error = tr("Invalid zenith angle at station %1.").arg(s.stations[i].name);
                return r;
            }
            if (h[i] <= 0) {
                r.error = tr("Missing distance at station %1.").arg(s.stations[i].name);
                return r;
            }
            allZ = allZ && hz;
        }
    }
    // Azimutes: vante = ré + 180 + ângulo horário.
    std::vector<double> az(legs, 0.0);
    az[0] = norm360(az0);
    for (size_t i = 1; i < legs; ++i)
        az[i] = norm360(az[i - 1] + 180 + ang[i]);
    r.report << tr("Traverse \"%1\": %2 stations, %3.").arg(s.name).arg(n).arg(s.closedLoop ? tr("closed loop") : tr("open"));
    if (s.closedLoop) {
        const double closing = norm360(az[n - 1] + 180 + ang[0]);
        r.angularError = norm180(closing - az[0]);
        r.report << tr("Angular closure error: %1 (%2 per angle).").arg(dms(r.angularError), dms(r.angularError / double(n)));
        if (s.adjust)
            for (size_t i = 1; i < legs; ++i)
                az[i] = norm360(az[i] - r.angularError * double(i) / double(n));
    }
    // Coordenadas parciais e erro linear.
    std::vector<double> de(legs), dn(legs);
    for (size_t i = 0; i < legs; ++i) {
        de[i] = h[i] * std::sin(rad(az[i]));
        dn[i] = h[i] * std::cos(rad(az[i]));
        r.perimeter += h[i];
    }
    double sumE = 0, sumN = 0, sumZ = 0;
    for (size_t i = 0; i < legs; ++i) {
        sumE += de[i];
        sumN += dn[i];
        sumZ += dz[i];
    }
    if (s.closedLoop) {
        r.errE = sumE;
        r.errN = sumN;
        r.errZ = allZ ? sumZ : 0;
        r.controlled = true;
    } else if (s.hasEnd) {
        r.errE = s.startE + sumE - s.endE;
        r.errN = s.startN + sumN - s.endN;
        r.errZ = allZ ? s.startZ + sumZ - s.endZ : 0;
        r.controlled = true;
    }
    if (r.controlled) {
        r.linearError = std::hypot(r.errE, r.errN);
        r.report << tr("Linear closure error: %1 m (E %2, N %3), perimeter %4 m, precision 1:%5.")
                        .arg(f3(r.linearError), f3(r.errE), f3(r.errN), f3(r.perimeter))
                        .arg(r.linearError > 1e-9 ? QString::number(std::llround(r.perimeter / r.linearError)) : QStringLiteral("∞"));
        if (allZ)
            r.report << tr("Vertical closure error: %1 m.").arg(f3(r.errZ));
    } else {
        r.report << tr("No check: open traverse without a known end point.");
    }
    // Bowditch (proporcional à distância acumulada).
    std::vector<Point> st(n);
    double run = 0;
    st[0] = {s.stations[0].name, s.stations[0].desc, s.startE, s.startN, s.startZ, true, true};
    for (size_t i = 0; i + 1 < n; ++i) {
        run += h[i];
        const double k = r.controlled && s.adjust && r.perimeter > 0 ? run / r.perimeter : 0;
        Point& p = st[i + 1];
        p.name = s.stations[i + 1].name;
        p.desc = s.stations[i + 1].desc;
        p.e = st[i].e + de[i];
        p.n = st[i].n + dn[i];
        p.z = st[i].z + dz[i];
        p.hasZ = allZ;
        p.station = true;
        // Correção acumulada até aqui menos a já aplicada no ponto anterior.
        const double kPrev = r.controlled && s.adjust && r.perimeter > 0 ? (run - h[i]) / r.perimeter : 0;
        p.e -= r.errE * (k - kPrev);
        p.n -= r.errN * (k - kPrev);
        if (allZ)
            p.z -= r.errZ * (k - kPrev);
    }
    r.points = st;
    r.azimuths = az;
    r.report << tr("Station coordinates:");
    for (const Point& p : st)
        r.report << QStringLiteral("  %1  E %2  N %3%4").arg(p.name, f3(p.e), f3(p.n), p.hasZ ? QStringLiteral("  Z ") + f3(p.z) : QString());
    // Irradiações.
    auto stationIndex = [&](const QString& name) -> int {
        for (size_t i = 0; i < n; ++i)
            if (st[i].name.compare(name.trimmed(), Qt::CaseInsensitive) == 0)
                return int(i);
        return -1;
    };
    int shots = 0;
    for (const Observation& o : s.shots) {
        const int k = stationIndex(o.station);
        if (k < 0) {
            r.report << tr("Shot %1: unknown station \"%2\".").arg(o.name, o.station);
            continue;
        }
        int b = o.backsight.trimmed().isEmpty() ? -1 : stationIndex(o.backsight);
        if (b < 0)
            b = k > 0 ? k - 1 : (s.closedLoop ? int(n) - 1 : 1);
        double a = 0, hh = 0, zz = 0;
        bool hz = false;
        if (!parseAngle(o.angle, a) || !reduce(o, hh, zz, hz)) {
            r.report << tr("Shot %1: invalid angle.").arg(o.name);
            continue;
        }
        const double azBack = std::atan2(st[size_t(b)].e - st[size_t(k)].e, st[size_t(b)].n - st[size_t(k)].n) * 180 / kPi;
        const double azShot = rad(norm360(azBack + a));
        Point p;
        p.name = o.name;
        p.desc = o.desc;
        p.e = st[size_t(k)].e + hh * std::sin(azShot);
        p.n = st[size_t(k)].n + hh * std::cos(azShot);
        p.hasZ = hz && st[size_t(k)].hasZ;
        p.z = p.hasZ ? st[size_t(k)].z + zz : 0;
        r.points.push_back(p);
        ++shots;
    }
    if (shots)
        r.report << tr("%1 shot point(s) computed.").arg(shots);
    r.ok = true;
    return r;
}

QString surveyFile(const QString& name) { return QStringLiteral("Survey - ") + name + QStringLiteral(".xml"); }

QByteArray surveyXml(const Survey& s)
{
    QDomDocument doc;
    doc.setContent(civildesign::emptyItem(kTag, s.name));
    QDomElement c = doc.documentElement().firstChildElement(kTag);
    c.setAttribute(QStringLiteral("loop"), s.closedLoop ? 1 : 0);
    c.setAttribute(QStringLiteral("startE"), n6(s.startE));
    c.setAttribute(QStringLiteral("startN"), n6(s.startN));
    c.setAttribute(QStringLiteral("startZ"), n6(s.startZ));
    c.setAttribute(QStringLiteral("startAzimuth"), s.startAzimuth);
    c.setAttribute(QStringLiteral("hasEnd"), s.hasEnd ? 1 : 0);
    c.setAttribute(QStringLiteral("endE"), n6(s.endE));
    c.setAttribute(QStringLiteral("endN"), n6(s.endN));
    c.setAttribute(QStringLiteral("endZ"), n6(s.endZ));
    c.setAttribute(QStringLiteral("adjust"), s.adjust ? 1 : 0);
    auto write = [&](const char* tag, const Observation& o) {
        QDomElement e = doc.createElement(QString::fromLatin1(tag));
        e.setAttribute(QStringLiteral("name"), o.name);
        if (!o.station.isEmpty())
            e.setAttribute(QStringLiteral("station"), o.station);
        if (!o.backsight.isEmpty())
            e.setAttribute(QStringLiteral("backsight"), o.backsight);
        e.setAttribute(QStringLiteral("angle"), o.angle);
        e.setAttribute(QStringLiteral("distance"), n6(o.distance));
        if (!o.zenith.isEmpty())
            e.setAttribute(QStringLiteral("zenith"), o.zenith);
        e.setAttribute(QStringLiteral("hi"), n6(o.hi));
        e.setAttribute(QStringLiteral("ht"), n6(o.ht));
        if (!o.desc.isEmpty())
            e.setAttribute(QStringLiteral("desc"), o.desc);
        c.appendChild(e);
    };
    for (const Observation& o : s.stations)
        write("Station", o);
    for (const Observation& o : s.shots)
        write("Shot", o);
    return doc.toByteArray(1);
}

bool surveyOf(const QByteArray& xml, Survey& s)
{
    QDomDocument doc;
    if (!doc.setContent(xml))
        return false;
    const QDomElement c = doc.documentElement().firstChildElement(kTag);
    if (c.isNull())
        return false;
    s = Survey();
    s.name = c.attribute(QStringLiteral("name"));
    s.closedLoop = c.attribute(QStringLiteral("loop")) == QLatin1String("1");
    s.startE = num(c, "startE");
    s.startN = num(c, "startN");
    s.startZ = num(c, "startZ");
    s.startAzimuth = c.attribute(QStringLiteral("startAzimuth"));
    s.hasEnd = c.attribute(QStringLiteral("hasEnd")) == QLatin1String("1");
    s.endE = num(c, "endE");
    s.endN = num(c, "endN");
    s.endZ = num(c, "endZ");
    s.adjust = c.attribute(QStringLiteral("adjust"), QStringLiteral("1")) == QLatin1String("1");
    for (QDomElement e = c.firstChildElement(); !e.isNull(); e = e.nextSiblingElement()) {
        Observation o;
        o.name = e.attribute(QStringLiteral("name"));
        o.station = e.attribute(QStringLiteral("station"));
        o.backsight = e.attribute(QStringLiteral("backsight"));
        o.angle = e.attribute(QStringLiteral("angle"));
        o.distance = num(e, "distance");
        o.zenith = e.attribute(QStringLiteral("zenith"));
        o.hi = num(e, "hi");
        o.ht = num(e, "ht");
        o.desc = e.attribute(QStringLiteral("desc"));
        if (e.tagName() == QLatin1String("Station"))
            s.stations.push_back(o);
        else if (e.tagName() == QLatin1String("Shot"))
            s.shots.push_back(o);
    }
    return true;
}

bool isSurvey(const QByteArray& xml) { return xml.left(4096).contains("<InfoModelSurvey"); }

std::vector<EntityPtr> entities(const QString& file, const QByteArray& xml, const std::map<QString, QByteArray>* civil)
{
    std::vector<EntityPtr> out;
    Survey s;
    if (!surveyOf(xml, s))
        return out;
    const Result r = compute(s);
    const civilstyle::Style st = civilstyle::styleFor(civil, QStringLiteral("Survey"), civilstyle::objectStyle(xml));
    auto c = std::make_shared<CivilEntity>();
    c->kind = CivilEntity::Kind::Other;
    c->name = s.name;
    c->file = file;
    c->xinfo = landxml::tag(file) + QLatin1Char('|') + s.name;
    const QString cat = tr("Survey");
    c->info.push_back({cat, tr("Name"), s.name});
    c->info.push_back({cat, tr("Stations"), QString::number(s.stations.size())});
    c->info.push_back({cat, tr("Shots"), QString::number(s.shots.size())});
    if (!r.ok) {
        c->info.push_back({cat, tr("Error"), r.error});
        return out;
    }
    std::vector<WorldPoint> line;
    size_t nst = 0;
    for (const Point& p : r.points)
        if (p.station) {
            line.push_back({p.e, p.n});
            ++nst;
        }
    if (s.closedLoop && !line.empty())
        line.push_back(line.front());
    if (auto e = civilstyle::apply(std::make_shared<PolylineEntity>(line, false), st, QStringLiteral("traverse")))
        c->items.push_back(e);
    const double size = std::clamp(r.perimeter / 150, 0.3, 3.0);
    for (size_t i = 0; i < nst; ++i) {
        const WorldPoint p = line[i];
        std::vector<WorldPoint> tri = {{p.x, p.y + size}, {p.x - size * 0.866, p.y - size * 0.5}, {p.x + size * 0.866, p.y - size * 0.5}, {p.x, p.y + size}};
        if (auto e = civilstyle::apply(std::make_shared<PolylineEntity>(tri, false), st, QStringLiteral("stations")))
            c->items.push_back(e);
    }
    if (r.controlled) {
        c->info.push_back({cat, tr("Angular error"), dms(r.angularError)});
        c->info.push_back({cat, tr("Linear error (m)"), f3(r.linearError)});
        c->info.push_back({cat, tr("Precision"), r.linearError > 1e-9 ? QStringLiteral("1:%1").arg(std::llround(r.perimeter / r.linearError)) : QStringLiteral("1:∞")});
    }
    c->info.push_back({cat, tr("Perimeter (m)"), f3(r.perimeter)});
    out.push_back(c);
    return out;
}

} // namespace survey
