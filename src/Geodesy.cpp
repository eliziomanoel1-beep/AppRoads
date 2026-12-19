#include "Geodesy.h"

#include <QRegularExpression>
#include <QStringList>
#include <cmath>

namespace geo {

namespace {

constexpr double kDeg = kPi / 180.0;

struct DatumShift
{
    double dx, dy, dz; // para SIRGAS 2000 (m)
};

DatumShift shiftToSirgas(Datum d)
{
    switch (d) {
    case Datum::Sad69: return {-67.35, 3.88, -38.22};           // IBGE R.PR 1/2005
    case Datum::CorregoAlegre: return {-206.05, 168.28, -3.82}; // IBGE / EPSG
    case Datum::Sirgas2000:
    case Datum::Wgs84: break; // iguais na prática (IBGE)
    }
    return {0, 0, 0};
}

void toEcef(const Ellipsoid& el, double lat, double lon, double h, double& x, double& y, double& z)
{
    const double e2 = el.f * (2 - el.f);
    const double s = std::sin(lat);
    const double n = el.a / std::sqrt(1 - e2 * s * s);
    x = (n + h) * std::cos(lat) * std::cos(lon);
    y = (n + h) * std::cos(lat) * std::sin(lon);
    z = (n * (1 - e2) + h) * s;
}

void fromEcef(const Ellipsoid& el, double x, double y, double z, double& lat, double& lon, double& h)
{
    const double e2 = el.f * (2 - el.f);
    lon = std::atan2(y, x);
    const double p = std::hypot(x, y);
    lat = std::atan2(z, p * (1 - e2));
    for (int i = 0; i < 10; ++i) {
        const double s = std::sin(lat);
        const double n = el.a / std::sqrt(1 - e2 * s * s);
        h = p / std::cos(lat) - n;
        const double next = std::atan2(z, p * (1 - e2 * n / (n + h)));
        if (std::abs(next - lat) < 1e-14) {
            lat = next;
            break;
        }
        lat = next;
    }
    const double s = std::sin(lat);
    h = p / std::cos(lat) - el.a / std::sqrt(1 - e2 * s * s);
}

struct TmSeries
{
    double A;
    double alpha[7];
    double beta[7];
    double delta[7];
};

TmSeries series(const Ellipsoid& el)
{
    const double n = el.f / (2 - el.f);
    const double n2 = n * n, n3 = n2 * n, n4 = n3 * n, n5 = n4 * n, n6 = n5 * n;
    TmSeries s{};
    s.A = el.a / (1 + n) * (1 + n2 / 4 + n4 / 64 + n6 / 256);
    s.alpha[1] = n / 2 - 2.0 / 3 * n2 + 5.0 / 16 * n3 + 41.0 / 180 * n4 - 127.0 / 288 * n5 + 7891.0 / 37800 * n6;
    s.alpha[2] = 13.0 / 48 * n2 - 3.0 / 5 * n3 + 557.0 / 1440 * n4 + 281.0 / 630 * n5 - 1983433.0 / 1935360 * n6;
    s.alpha[3] = 61.0 / 240 * n3 - 103.0 / 140 * n4 + 15061.0 / 26880 * n5 + 167603.0 / 181440 * n6;
    s.alpha[4] = 49561.0 / 161280 * n4 - 179.0 / 168 * n5 + 6601661.0 / 7257600 * n6;
    s.alpha[5] = 34729.0 / 80640 * n5 - 3418889.0 / 1995840 * n6;
    s.alpha[6] = 212378941.0 / 319334400 * n6;
    s.beta[1] = n / 2 - 2.0 / 3 * n2 + 37.0 / 96 * n3 - 1.0 / 360 * n4 - 81.0 / 512 * n5 + 96199.0 / 604800 * n6;
    s.beta[2] = 1.0 / 48 * n2 + 1.0 / 15 * n3 - 437.0 / 1440 * n4 + 46.0 / 105 * n5 - 1118711.0 / 3870720 * n6;
    s.beta[3] = 17.0 / 480 * n3 - 37.0 / 840 * n4 - 209.0 / 4480 * n5 + 5569.0 / 90720 * n6;
    s.beta[4] = 4397.0 / 161280 * n4 - 11.0 / 504 * n5 - 830251.0 / 7257600 * n6;
    s.beta[5] = 4583.0 / 161280 * n5 - 108847.0 / 3991680 * n6;
    s.beta[6] = 20648693.0 / 638668800 * n6;
    s.delta[1] = 2 * n - 2.0 / 3 * n2 - 2 * n3 + 116.0 / 45 * n4 + 26.0 / 45 * n5 - 2854.0 / 675 * n6;
    s.delta[2] = 7.0 / 3 * n2 - 8.0 / 5 * n3 - 227.0 / 45 * n4 + 2704.0 / 315 * n5 + 2323.0 / 945 * n6;
    s.delta[3] = 56.0 / 15 * n3 - 136.0 / 35 * n4 - 1262.0 / 105 * n5 + 73814.0 / 2835 * n6;
    s.delta[4] = 4279.0 / 630 * n4 - 332.0 / 35 * n5 - 399572.0 / 14175 * n6;
    s.delta[5] = 4174.0 / 315 * n5 - 144838.0 / 6237 * n6;
    s.delta[6] = 601676.0 / 22275 * n6;
    return s;
}

} // namespace

QString datumName(Datum d)
{
    switch (d) {
    case Datum::Sirgas2000: return QStringLiteral("SIRGAS 2000");
    case Datum::Wgs84: return QStringLiteral("WGS 84");
    case Datum::Sad69: return QStringLiteral("SAD 69");
    case Datum::CorregoAlegre: return QStringLiteral("Córrego Alegre");
    }
    return QString();
}

QStringList datumNames()
{
    return {datumName(Datum::Sirgas2000), datumName(Datum::Wgs84), datumName(Datum::Sad69), datumName(Datum::CorregoAlegre)};
}

Ellipsoid ellipsoid(Datum d)
{
    switch (d) {
    case Datum::Sirgas2000: return {6378137.0, 1.0 / 298.257222101};  // GRS80
    case Datum::Wgs84: return {6378137.0, 1.0 / 298.257223563};
    case Datum::Sad69: return {6378160.0, 1.0 / 298.25};              // UGGI 67
    case Datum::CorregoAlegre: return {6378388.0, 1.0 / 297.0};       // Hayford 1924
    }
    return {6378137.0, 1.0 / 298.257222101};
}

double CoordSystem::centralMeridianDeg() const
{
    return projection == Projection::Ltm ? centralMeridian : -183.0 + 6.0 * std::clamp(zone, 1, 60);
}
double CoordSystem::scaleFactor() const { return projection == Projection::Ltm ? 0.999995 : 0.9996; }
double CoordSystem::falseEasting() const { return projection == Projection::Ltm ? 200000.0 : 500000.0; }
double CoordSystem::falseNorthing() const
{
    if (!south)
        return 0.0;
    return projection == Projection::Ltm ? 5000000.0 : 10000000.0;
}

QString CoordSystem::name() const
{
    const QString d = datumName(datum);
    switch (projection) {
    case Projection::Geographic: return d + QStringLiteral(" / Lat-Long");
    case Projection::Ltm:
        return d + QStringLiteral(" / LTM MC %1° %2").arg(QString::number(centralMeridian, 'f', 1), south ? QStringLiteral("S") : QStringLiteral("N"));
    case Projection::Utm: break;
    }
    return d + QStringLiteral(" / UTM %1%2").arg(zone).arg(south ? QLatin1Char('S') : QLatin1Char('N'));
}

QString CoordSystem::key() const
{
    return QStringLiteral("%1;%2;%3;%4;%5").arg(int(datum)).arg(int(projection)).arg(zone).arg(south ? 1 : 0)
        .arg(centralMeridian, 0, 'g', 12);
}

bool CoordSystem::fromKey(const QString& key, CoordSystem& out)
{
    const QStringList f = key.split(QLatin1Char(';'));
    if (f.size() < 5)
        return false;
    CoordSystem c;
    c.datum = Datum(std::clamp(f[0].toInt(), 0, 3));
    c.projection = Projection(std::clamp(f[1].toInt(), 0, 2));
    c.zone = std::clamp(f[2].toInt(), 1, 60);
    c.south = f[3].toInt() != 0;
    c.centralMeridian = f[4].toDouble();
    out = c;
    return true;
}

void tmForward(const Ellipsoid& el, double lon0Deg, double k0, double fe, double fn, double latDeg, double lonDeg,
               double& east, double& north)
{
    const TmSeries s = series(el);
    const double n = el.f / (2 - el.f);
    const double lat = latDeg * kDeg;
    const double lon = (lonDeg - lon0Deg) * kDeg;
    const double c = 2 * std::sqrt(n) / (1 + n);
    const double t = std::sinh(std::atanh(std::sin(lat)) - c * std::atanh(c * std::sin(lat)));
    const double xi0 = std::atan2(t, std::cos(lon));
    const double eta0 = std::atanh(std::sin(lon) / std::sqrt(1 + t * t));
    double xi = xi0, eta = eta0;
    for (int j = 1; j <= 6; ++j) {
        xi += s.alpha[j] * std::sin(2 * j * xi0) * std::cosh(2 * j * eta0);
        eta += s.alpha[j] * std::cos(2 * j * xi0) * std::sinh(2 * j * eta0);
    }
    east = fe + k0 * s.A * eta;
    north = fn + k0 * s.A * xi;
}

void tmInverse(const Ellipsoid& el, double lon0Deg, double k0, double fe, double fn, double east, double north,
               double& latDeg, double& lonDeg)
{
    const TmSeries s = series(el);
    const double xi = (north - fn) / (k0 * s.A);
    const double eta = (east - fe) / (k0 * s.A);
    double xi0 = xi, eta0 = eta;
    for (int j = 1; j <= 6; ++j) {
        xi0 -= s.beta[j] * std::sin(2 * j * xi) * std::cosh(2 * j * eta);
        eta0 -= s.beta[j] * std::cos(2 * j * xi) * std::sinh(2 * j * eta);
    }
    const double chi = std::asin(std::sin(xi0) / std::cosh(eta0));
    double lat = chi;
    for (int j = 1; j <= 6; ++j)
        lat += s.delta[j] * std::sin(2 * j * chi);
    latDeg = lat / kDeg;
    lonDeg = lon0Deg + std::atan2(std::sinh(eta0), std::cos(xi0)) / kDeg;
}

void convertDatum(Datum from, Datum to, double& latDeg, double& lonDeg)
{
    if (from == to)
        return;
    const DatumShift a = shiftToSirgas(from), b = shiftToSirgas(to);
    double x, y, z, h;
    toEcef(ellipsoid(from), latDeg * kDeg, lonDeg * kDeg, 0.0, x, y, z);
    x += a.dx - b.dx;
    y += a.dy - b.dy;
    z += a.dz - b.dz;
    double lat, lon;
    fromEcef(ellipsoid(to), x, y, z, lat, lon, h);
    latDeg = lat / kDeg;
    lonDeg = lon / kDeg;
}

void toGeographic(const CoordSystem& cs, const WorldPoint& p, double& latDeg, double& lonDeg)
{
    if (cs.projection == Projection::Geographic) {
        lonDeg = p.x;
        latDeg = p.y;
        return;
    }
    tmInverse(ellipsoid(cs.datum), cs.centralMeridianDeg(), cs.scaleFactor(), cs.falseEasting(), cs.falseNorthing(), p.x,
              p.y, latDeg, lonDeg);
}

WorldPoint fromGeographic(const CoordSystem& cs, double latDeg, double lonDeg)
{
    if (cs.projection == Projection::Geographic)
        return {lonDeg, latDeg};
    WorldPoint out;
    tmForward(ellipsoid(cs.datum), cs.centralMeridianDeg(), cs.scaleFactor(), cs.falseEasting(), cs.falseNorthing(),
              latDeg, lonDeg, out.x, out.y);
    return out;
}

WorldPoint transform(const CoordSystem& from, const CoordSystem& to, const WorldPoint& p)
{
    if (from == to)
        return p;
    double lat, lon;
    toGeographic(from, p, lat, lon);
    convertDatum(from.datum, to.datum, lat, lon);
    return fromGeographic(to, lat, lon);
}

int utmZoneFor(double lonDeg)
{
    return std::clamp(int(std::floor((lonDeg + 180.0) / 6.0)) + 1, 1, 60);
}

double ltmCentralMeridianFor(double lonDeg)
{
    return std::floor(lonDeg) + 0.5;
}

QString formatDms(double deg, bool latitude, int decimals)
{
    const QChar hemi = latitude ? (deg < 0 ? QLatin1Char('S') : QLatin1Char('N')) : (deg < 0 ? QLatin1Char('W') : QLatin1Char('E'));
    double v = std::abs(deg);
    int d = int(v);
    double mf = (v - d) * 60.0;
    int m = int(mf);
    double sec = (mf - m) * 60.0;
    const double round = std::pow(10.0, decimals);
    sec = std::round(sec * round) / round;
    if (sec >= 60.0) {
        sec -= 60.0;
        ++m;
    }
    if (m >= 60) {
        m -= 60;
        ++d;
    }
    QString s = QString::number(sec, 'f', decimals);
    if (sec < 10)
        s.prepend(QLatin1Char('0'));
    return QStringLiteral("%1°%2'%3\"%4").arg(d).arg(m, 2, 10, QLatin1Char('0')).arg(s.replace(QLatin1Char('.'), QLatin1Char(','))).arg(hemi);
}

bool parseAngle(const QString& text, double& deg)
{
    QString t = text.trimmed().toUpper();
    if (t.isEmpty())
        return false;
    int sign = 1;
    if (t.endsWith(QLatin1Char('S')) || t.endsWith(QLatin1Char('W')) || t.endsWith(QLatin1Char('O'))) {
        sign = -1;
        t.chop(1);
    } else if (t.endsWith(QLatin1Char('N')) || t.endsWith(QLatin1Char('E')) || t.endsWith(QLatin1Char('L'))) {
        t.chop(1);
    }
    t.replace(QLatin1Char(','), QLatin1Char('.'));
    const QStringList parts = t.split(QRegularExpression(QStringLiteral("[^0-9.\\-+]+")), Qt::SkipEmptyParts);
    if (parts.isEmpty() || parts.size() > 3)
        return false;
    double v = 0.0, div = 1.0;
    bool negative = false;
    for (int i = 0; i < parts.size(); ++i) {
        bool ok = false;
        double x = parts[i].toDouble(&ok);
        if (!ok)
            return false;
        if (i == 0 && x < 0) {
            negative = true;
            x = -x;
        }
        v += x / div;
        div *= 60.0;
    }
    deg = (negative ? -v : v) * sign;
    return true;
}

} // namespace geo
