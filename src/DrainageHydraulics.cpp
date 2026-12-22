// Drenagem: tempo de recorrência (IN DNIT 08/2026), hidráulica dos bueiros (IPR-724) e a escolha do
// bueiro do álbum pelas vazões. Veja Drainage.h.
#include "Drainage.h"

#include <QCoreApplication>

#include <algorithm>
#include <cmath>

namespace drainage {

namespace {

constexpr double kG = 9.81;
constexpr double kOrificeC = 0.63;    // coeficiente de vazão (IPR-724, tabelas 23 a 25)
constexpr double kMaxVelocity = 4.5;  // limite de erosão do concreto (IPR-724)
constexpr double kMaxDepthRatio = 0.8; // lâmina máxima no regime subcrítico (IPR-724)
constexpr double kFreeboard = 1.0;    // borda livre mínima no aterro na verificação (IN 08/2026)

QString num(double v, int d) { return QString::number(v, 'f', d); }

// Seção circular parcialmente cheia (ângulo central phi, D): área, perímetro e largura da superfície.
struct Circ
{
    double D;
    static double phiOf(double d, double D) { return 2 * std::acos(std::clamp(1 - 2 * d / D, -1.0, 1.0)); }
    double area(double d) const { const double p = phiOf(d, D); return D * D / 8 * (p - std::sin(p)); }
    double perimeter(double d) const { return phiOf(d, D) * D / 2; }
    double top(double d) const { return D * std::sin(phiOf(d, D) / 2); }
};

double manningPipe(double D, double d, double I, double n)
{
    const Circ c{D};
    const double A = c.area(d), P = c.perimeter(d);
    return P > 0 ? A * std::pow(A / P, 2.0 / 3.0) * std::sqrt(I) / n : 0.0;
}

double manningBox(double B, double d, double I, double n)
{
    const double A = B * d, P = B + 2 * d;
    return A * std::pow(A / P, 2.0 / 3.0) * std::sqrt(I) / n;
}

// Lâmina normal (bisseção; a vazão cresce com a lâmina até dMax). 0 se a vazão não cabe.
template <class F>
double normalDepth(F q, double target, double dMax)
{
    if (target <= 0 || q(dMax) < target)
        return 0.0;
    double lo = 1e-6, hi = dMax;
    for (int i = 0; i < 80; ++i) {
        const double mid = (lo + hi) / 2;
        (q(mid) < target ? lo : hi) = mid;
    }
    return (lo + hi) / 2;
}

// Energia específica crítica para uma vazão (entrada livre).
double criticalEnergyPipe(double D, double Q)
{
    const Circ c{D};
    // Q²/g = A³/T: o lado direito cresce com a lâmina.
    auto f = [&](double d) { const double A = c.area(d), T = c.top(d); return T > 0 ? std::sqrt(A * A * A / T * kG) : 0.0; };
    const double dc = normalDepth(f, Q, 0.99 * D);
    if (dc <= 0)
        return D * 1.5; // não cabe: além da seção cheia
    return dc + c.area(dc) / (2 * c.top(dc));
}

double criticalEnergyBox(double B, double Q)
{
    const double q = Q / B;
    return 1.5 * std::cbrt(q * q / kG);
}

} // namespace

// ---------------------------------------------------------------- IN DNIT 08/2026

ReturnPeriod returnPeriod(int roadClassWeight, double fillHeight, int occupation)
{
    ReturnPeriod r;
    r.roadWeight = roadClassWeight;
    r.fillHeight = fillHeight;
    r.fillWeight = fillHeight <= 3.0 ? 0 : fillHeight <= 10.0 ? 1 : 2;
    r.occupationWeight = std::clamp(occupation, 0, 2);
    const int s = r.sum();
    if (s <= 3) {
        r.cls = 1;
        r.design = 25;
        r.check = 50;
    } else if (s <= 5) {
        r.cls = 2;
        r.design = 50;
        r.check = 100;
    } else {
        r.cls = 3;
        r.design = 100;
        r.check = 200;
    }
    return r;
}

ReturnPeriod returnPeriod(const Culvert& c)
{
    const double h = std::isfinite(c.gradeZ) ? std::max(0.0, c.gradeZ - c.invertAtAxis()) : 0.0;
    return returnPeriod(c.roadClassWeight, h, c.occupation);
}

// ---------------------------------------------------------------- IPR-724

Hydraulic hydraulics(const Culvert& c)
{
    Hydraulic h;
    h.vmax = kMaxVelocity;
    const int lines = std::max(1, c.lines);
    const double n = c.manningN > 0 ? c.manningN : 0.015;
    const double I = c.slope();
    const double H = c.rise(), B = c.span();
    const bool box = c.isBox();
    // Regime crítico com energia específica igual à altura do bueiro.
    double qcLine = 0, fullArea = 0;
    if (box) {
        qcLine = 1.705 * B * std::pow(H, 1.5);
        h.ic = 2.60 * n * n * std::pow(3 + 4 * H / B, 4.0 / 3.0) / std::cbrt(H);
        fullArea = B * H;
    } else {
        qcLine = 1.538 * std::pow(H, 2.5);
        h.ic = 32.82 * n * n / std::cbrt(H);
        fullArea = 3.14159265358979 * H * H / 4;
    }
    h.qc = qcLine * lines;
    auto qAt = [&](double d) { return box ? manningBox(B, d, I, n) : manningPipe(H, d, I, n); };
    h.supercritical = I >= h.ic - 1e-12;
    double capLine = qcLine;
    if (!h.supercritical)
        capLine = std::min(qcLine, I > 0 ? qAt(kMaxDepthRatio * H) : 0.0);
    h.capacity = capLine * lines;
    if (I <= 0)
        h.notes << QCoreApplication::translate("drainage", "The culvert has no slope: it cannot work as a channel. Give the inverts a fall.");

    h.hasFlow = c.flowDesign > 0;
    if (h.hasFlow) {
        const double q = c.flowDesign / lines;
        const double dMax = box ? H : 0.938 * H; // na seção circular a vazão máxima é com 93,8% de lâmina
        h.depth = I > 0 ? normalDepth(qAt, q, dMax) : 0.0;
        const double area = h.depth > 0 ? (box ? B * h.depth : Circ{H}.area(h.depth)) : fullArea;
        h.velocity = q / area;
        h.designOk = q <= capLine + 1e-9 && h.velocity <= kMaxVelocity + 1e-9;
        if (q > capLine + 1e-9)
            h.notes << QCoreApplication::translate("drainage", "Design flow %1 m³/s is above the channel capacity %2 m³/s (IPR-724).").arg(num(c.flowDesign, 2), num(h.capacity, 2));
        if (h.velocity > kMaxVelocity + 1e-9)
            h.notes << QCoreApplication::translate("drainage", "Velocity %1 m/s is above %2 m/s (erosion of concrete): reduce the slope or use another section.")
                           .arg(num(h.velocity, 2), num(kMaxVelocity, 1));
    }

    h.hasCheck = c.flowCheck > 0;
    if (h.hasCheck) {
        const double q = c.flowCheck / lines;
        if (q <= qcLine + 1e-9) {
            h.headwater = box ? criticalEnergyBox(B, q) : criticalEnergyPipe(H, q);
            h.checkVelocity = box ? std::sqrt(kG * 2 * h.headwater / 3) : q / fullArea;
        } else {
            // Afogado: orifício (Torricelli, c = 0,63), carga contada do centro da seção.
            const double head = std::pow(q / (kOrificeC * fullArea), 2) / (2 * kG);
            h.headwater = std::max(H, head + H / 2);
            h.checkVelocity = q / fullArea;
            h.orifice = true;
        }
        h.hwLevel = c.inletInvert() + h.headwater;
        if (std::isfinite(c.gradeZ)) {
            h.freeboard = c.gradeZ - h.hwLevel;
            h.checkOk = h.freeboard >= kFreeboard - 1e-9;
            if (!h.checkOk)
                h.notes << QCoreApplication::translate("drainage", "Check flood: water level %1 leaves %2 m below the grade; the minimum is %3 m (IN 08/2026).")
                               .arg(num(h.hwLevel, 3), num(h.freeboard, 2), num(kFreeboard, 2));
        }
        if (h.orifice)
            h.notes << QCoreApplication::translate("drainage", "Works as an orifice in the check flood (HW = %1 m): study the flooded area upstream and the stability of the fill (IN 08/2026).")
                           .arg(num(h.headwater, 2));
        if (h.checkVelocity > kMaxVelocity + 1e-9)
            h.notes << QCoreApplication::translate("drainage", "Outlet velocity %1 m/s in the check flood: protect the outlet (riprap or energy dissipator).").arg(num(h.checkVelocity, 2));
    }
    return h;
}

QString hydraulicStatus(const Hydraulic& h)
{
    if (!h.hasFlow)
        return QCoreApplication::translate("drainage", "No flow");
    return h.ok() ? QCoreApplication::translate("drainage", "Meets") : QCoreApplication::translate("drainage", "Does not meet");
}

std::vector<Option> sizeOptions(const Culvert& site, bool pipes, bool boxes)
{
    std::vector<Option> out;
    auto add = [&](Culvert c) {
        Option o;
        o.check = check(c);
        o.hydraulic = hydraulics(c);
        o.area = c.span() * c.rise() * (c.isBox() ? 1.0 : 3.14159265358979 / 4) * c.lines;
        o.ok = o.hydraulic.ok() && (o.check.ok || !o.check.hasGrade);
        o.culvert = std::move(c);
        out.push_back(std::move(o));
    };
    const bool heads = !site.inletHead.isEmpty() || !site.outletHead.isEmpty();
    for (int lines = 1; lines <= 3; ++lines) {
        if (pipes)
            for (int dn : diameters(lines)) {
                Culvert c = site;
                c.shape = QStringLiteral("pipe");
                c.lines = lines;
                c.dn = dn;
                if (site.isBox()) {
                    c.inletHead = site.inletHead.isEmpty() ? QString() : QStringLiteral("BNAA");
                    c.outletHead = site.outletHead.isEmpty() ? QString() : QStringLiteral("BNAA");
                }
                add(c);
            }
        if (boxes)
            for (const QString& sec : boxSections(lines, site.build)) {
                Culvert c = site;
                c.shape = QStringLiteral("box");
                c.lines = lines;
                c.width = sec.section(QLatin1Char('x'), 0, 0).toInt();
                c.height = sec.section(QLatin1Char('x'), 1, 1).toInt();
                c.inletHead = heads && !site.inletHead.isEmpty() ? QStringLiteral("BNAA") : QString();
                c.outletHead = heads && !site.outletHead.isEmpty() ? QStringLiteral("BNAA") : QString();
                add(c);
            }
    }
    // Indicado: o que atende com a menor altura externa (melhor para o greide), mesmo com mais
    // linhas; no empate, menos linhas e menor área.
    std::stable_sort(out.begin(), out.end(), [](const Option& a, const Option& b) {
        if (a.ok != b.ok)
            return a.ok;
        // Nenhum atende tudo (aterro baixo): primeiro os que dão vazão como canal.
        if (a.hydraulic.designOk != b.hydraulic.designOk)
            return a.hydraulic.designOk;
        const double ra = a.culvert.outerRise(), rb = b.culvert.outerRise();
        if (std::abs(ra - rb) > 1e-6)
            return ra < rb;
        if (a.culvert.lines != b.culvert.lines)
            return a.culvert.lines < b.culvert.lines;
        return a.area < b.area;
    });
    return out;
}

} // namespace drainage
