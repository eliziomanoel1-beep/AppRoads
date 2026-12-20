#include "Units.h"

#include <QCoreApplication>
#include <QLocale>

#include <algorithm>
#include <cmath>

namespace {

constexpr double kPiU = 3.14159265358979323846;

DrawingUnits& active()
{
    static DrawingUnits u;
    return u;
}

QString num(double v, int decimals)
{
    if (std::abs(v) < 0.5 * std::pow(10.0, -decimals))
        v = 0.0; // sem "-0,000"
    return QLocale().toString(v, 'f', std::clamp(decimals, 0, 8));
}

// Parte inteira + fração com denominador 2^prec (ex.: 3 1/2), sem zeros sobrando.
QString fraction(double v, int prec)
{
    const int den = 1 << std::clamp(prec, 0, 8);
    const bool neg = v < 0;
    long long whole = (long long)std::floor(std::abs(v));
    int n = int(std::llround((std::abs(v) - double(whole)) * den));
    int d = den;
    if (n == den) {
        ++whole;
        n = 0;
    }
    while (n && n % 2 == 0) {
        n /= 2;
        d /= 2;
    }
    QString s = neg ? QStringLiteral("-") : QString();
    if (n == 0)
        return s + QString::number(whole);
    if (whole == 0)
        return s + QStringLiteral("%1/%2").arg(n).arg(d);
    return s + QStringLiteral("%1 %2/%3").arg(whole).arg(n).arg(d);
}

// Graus, minutos e segundos com a precisão do AUPREC (0: só graus; 1-2: minutos; 3+: segundos).
QString dms(double degrees, int prec)
{
    const bool neg = degrees < 0;
    double a = std::abs(degrees);
    QString s;
    if (prec <= 0) {
        s = QStringLiteral("%1d").arg(std::llround(a));
    } else if (prec <= 2) {
        long long totalMin = std::llround(a * 60.0);
        s = QStringLiteral("%1d%2'").arg(totalMin / 60).arg(totalMin % 60);
    } else {
        const int secDec = std::max(0, prec - 4);
        const double scale = std::pow(10.0, secDec);
        long long totalSec = std::llround(a * 3600.0 * scale);
        const long long deg = totalSec / (3600LL * (long long)scale);
        totalSec -= deg * 3600LL * (long long)scale;
        const long long min = totalSec / (60LL * (long long)scale);
        const double sec = double(totalSec - min * 60LL * (long long)scale) / scale;
        s = QStringLiteral("%1d%2'%3\"").arg(deg).arg(min).arg(QLocale().toString(sec, 'f', secDec));
    }
    return neg ? QStringLiteral("-") + s : s;
}

double norm(double a)
{
    a = std::fmod(a, 2.0 * kPiU);
    if (a < 0)
        a += 2.0 * kPiU;
    return a;
}

} // namespace

namespace units {

const DrawingUnits& current() { return active(); }
void setCurrent(const DrawingUnits& u) { active() = u; }

QString formatLength(double v, const DrawingUnits& u)
{
    switch (u.lunits) {
    case 1: {
        QString s = QString::number(v, 'E', std::clamp(u.luprec, 0, 8));
        return s.replace(QLatin1Char('.'), QLocale().decimalPoint());
    }
    case 3: { // Engenharia: pés e polegadas decimais (1 unidade = 1 polegada)
        const bool neg = v < 0;
        const double a = std::abs(v);
        long long feet = (long long)std::floor(a / 12.0);
        double inches = a - double(feet) * 12.0;
        if (std::llround(inches * std::pow(10.0, u.luprec)) >= std::llround(12.0 * std::pow(10.0, u.luprec))) {
            ++feet;
            inches = 0.0;
        }
        return QStringLiteral("%1%2'-%3\"").arg(neg ? QStringLiteral("-") : QString()).arg(feet).arg(num(inches, u.luprec));
    }
    case 4: { // Arquitetônico: pés e polegadas com fração
        const bool neg = v < 0;
        const double a = std::abs(v);
        long long feet = (long long)std::floor(a / 12.0);
        double inches = a - double(feet) * 12.0;
        const int den = 1 << std::clamp(u.luprec, 0, 8);
        if (std::llround(inches * den) >= 12LL * den) {
            ++feet;
            inches = 0.0;
        }
        return QStringLiteral("%1%2'-%3\"").arg(neg ? QStringLiteral("-") : QString()).arg(feet).arg(fraction(inches, u.luprec));
    }
    case 5:
        return fraction(v, u.luprec);
    default:
        return num(v, u.luprec);
    }
}

QString formatLength(double v) { return formatLength(v, current()); }

QString formatAngle(double r, const DrawingUnits& u)
{
    const double deg = r * 180.0 / kPiU;
    switch (u.aunits) {
    case 1: return dms(deg, u.auprec);
    case 2: return num(r * 200.0 / kPiU, u.auprec) + QStringLiteral("g");
    case 3: return num(r, u.auprec) + QStringLiteral("r");
    case 4: return dms(deg, u.auprec);
    default: return num(deg, u.auprec) + QStringLiteral("°");
    }
}

QString formatAngle(double r) { return formatAngle(r, current()); }

QString formatDirection(double r, const DrawingUnits& u)
{
    if (u.aunits == 4) {
        // Rumo (topográfico): N/S, ângulo, L/O — sempre a partir do Norte ou do Sul.
        const double a = norm(r);
        const double deg = a * 180.0 / kPiU;
        auto close = [&](double x) { return std::abs(deg - x) < 1e-9; };
        if (close(90.0))
            return QStringLiteral("N");
        if (close(270.0))
            return QStringLiteral("S");
        if (close(0.0) || close(360.0))
            return QStringLiteral("E");
        if (close(180.0))
            return QStringLiteral("W");
        const bool north = deg < 180.0;
        const bool east = deg < 90.0 || deg > 270.0;
        double off = north ? std::abs(90.0 - deg) : std::abs(270.0 - deg);
        return QStringLiteral("%1 %2 %3").arg(north ? QStringLiteral("N") : QStringLiteral("S"), dms(off, u.auprec),
                                              east ? QStringLiteral("E") : QStringLiteral("W"));
    }
    double a = r - u.angbase;
    if (u.clockwise)
        a = -a;
    return formatAngle(norm(a), u);
}

QString formatDirection(double r) { return formatDirection(r, current()); }

QString lengthTypeName(int lunits)
{
    static const char* names[] = {QT_TRANSLATE_NOOP("Units", "Scientific"), QT_TRANSLATE_NOOP("Units", "Decimal"),
                                  QT_TRANSLATE_NOOP("Units", "Engineering"), QT_TRANSLATE_NOOP("Units", "Architectural"),
                                  QT_TRANSLATE_NOOP("Units", "Fractional")};
    return QCoreApplication::translate("Units", names[std::clamp(lunits, 1, 5) - 1]);
}

QString angleTypeName(int aunits)
{
    static const char* names[] = {QT_TRANSLATE_NOOP("Units", "Decimal Degrees"), QT_TRANSLATE_NOOP("Units", "Deg/Min/Sec"),
                                  QT_TRANSLATE_NOOP("Units", "Grads"), QT_TRANSLATE_NOOP("Units", "Radians"),
                                  QT_TRANSLATE_NOOP("Units", "Surveyor's Units")};
    return QCoreApplication::translate("Units", names[std::clamp(aunits, 0, 4)]);
}

static const char* kInsNames[] = {
    QT_TRANSLATE_NOOP("Units", "Unitless"), QT_TRANSLATE_NOOP("Units", "Inches"), QT_TRANSLATE_NOOP("Units", "Feet"),
    QT_TRANSLATE_NOOP("Units", "Miles"), QT_TRANSLATE_NOOP("Units", "Millimeters"), QT_TRANSLATE_NOOP("Units", "Centimeters"),
    QT_TRANSLATE_NOOP("Units", "Meters"), QT_TRANSLATE_NOOP("Units", "Kilometers"), QT_TRANSLATE_NOOP("Units", "Microinches"),
    QT_TRANSLATE_NOOP("Units", "Mils"), QT_TRANSLATE_NOOP("Units", "Yards"), QT_TRANSLATE_NOOP("Units", "Angstroms"),
    QT_TRANSLATE_NOOP("Units", "Nanometers"), QT_TRANSLATE_NOOP("Units", "Microns"), QT_TRANSLATE_NOOP("Units", "Decimeters"),
    QT_TRANSLATE_NOOP("Units", "Decameters"), QT_TRANSLATE_NOOP("Units", "Hectometers"), QT_TRANSLATE_NOOP("Units", "Gigameters"),
    QT_TRANSLATE_NOOP("Units", "Astronomical Units"), QT_TRANSLATE_NOOP("Units", "Light Years"), QT_TRANSLATE_NOOP("Units", "Parsecs")};

int insUnitsCount() { return int(sizeof(kInsNames) / sizeof(kInsNames[0])); }

QString insUnitsName(int i)
{
    return QCoreApplication::translate("Units", kInsNames[std::clamp(i, 0, insUnitsCount() - 1)]);
}

} // namespace units
