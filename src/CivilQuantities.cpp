#include "CivilQuantities.h"

#include "CivilCorridor.h"
#include "CivilDesign.h"
#include "CivilPipes.h"
#include "CivilStyles.h"
#include "LandXml.h"

#include <QCoreApplication>
#include <QDomDocument>

#include <algorithm>
#include <cmath>

namespace quantities {

namespace {
QString tr(const char* s) { return QCoreApplication::translate("quantities", s); }
QString n2(double v) { return QString::number(v, 'f', 2); }
QString n3(double v) { return QString::number(v, 'f', 3); }
QString itemName(const QByteArray& xml, const QString& file)
{
    QString n;
    landxml::kindOf(xml, &n);
    return n.isEmpty() ? file : n;
}
} // namespace

Volume surfaceVolume(const landxml::Tin& base, const landxml::Tin& comparison, double cutFactor, double fillFactor, double step)
{
    Volume out;
    if (base.v.empty() || comparison.v.empty())
        return out;
    auto box = [](const landxml::Tin& t, double& x0, double& y0, double& x1, double& y1) {
        x0 = y0 = 1e300;
        x1 = y1 = -1e300;
        for (const auto& p : t.v) {
            x0 = std::min(x0, p.x);
            y0 = std::min(y0, p.y);
            x1 = std::max(x1, p.x);
            y1 = std::max(y1, p.y);
        }
    };
    double a0, b0, a1, b1, c0, d0, c1, d1;
    box(base, a0, b0, a1, b1);
    box(comparison, c0, d0, c1, d1);
    const double x0 = std::max(a0, c0), y0 = std::max(b0, d0), x1 = std::min(a1, c1), y1 = std::min(b1, d1);
    if (x1 <= x0 || y1 <= y0)
        return out;
    if (step <= 0)
        step = std::max(0.1, std::sqrt((x1 - x0) * (y1 - y0) / 250000.0));
    out.step = step;
    const double cell = step * step;
    for (double y = y0 + step / 2; y < y1; y += step)
        for (double x = x0 + step / 2; x < x1; x += step) {
            double zb = 0, zc = 0;
            if (!base.elevation(x, y, zb) || !comparison.elevation(x, y, zc))
                continue;
            out.area += cell;
            const double d = zc - zb;
            if (d < 0)
                out.cut += -d * cell;
            else
                out.fill += d * cell;
        }
    out.cut *= cutFactor;
    out.fill *= fillFactor;
    return out;
}

std::vector<MaterialRow> materials(const corridor::Result& r, double fillFactor)
{
    std::vector<MaterialRow> rows;
    for (size_t i = 0; i < r.sections.size(); ++i) {
        const corridor::Section& s = r.sections[i];
        MaterialRow m;
        m.sta = s.sta;
        m.cutArea = s.cut;
        m.fillArea = s.fill;
        m.pavArea = s.pavement;
        if (!rows.empty()) {
            const MaterialRow& p = rows.back();
            const double L = s.sta - p.sta;
            m.cutVol = (p.cutArea + m.cutArea) / 2 * L;
            m.fillVol = (p.fillArea + m.fillArea) / 2 * L;
            m.pavVol = (p.pavArea + m.pavArea) / 2 * L;
            m.cumCut = p.cumCut + m.cutVol;
            m.cumFill = p.cumFill + m.fillVol;
            m.cumPav = p.cumPav + m.pavVol;
        }
        m.mass = m.cumCut - m.cumFill * fillFactor;
        rows.push_back(m);
    }
    return rows;
}

std::vector<Quantity> takeoff(const std::map<QString, QByteArray>& civil)
{
    std::vector<Quantity> out;
    std::map<std::pair<QString, QString>, std::pair<double, QString>> sums; // (categoria, item) -> (quantidade, unidade)
    auto add = [&](const QString& cat, const QString& item, double q, const QString& unit) {
        auto& s = sums[{cat, item}];
        s.first += q;
        s.second = unit;
    };
    for (const auto& [file, xml] : civil) {
        civildesign::Alignment a;
        if (xml.left(8192).contains("<Alignments") && civildesign::alignmentOf(xml, a)) {
            add(tr("Alignments"), a.name, a.length(), QStringLiteral("m"));
            continue;
        }
        pipes::Network n;
        if (pipes::isNetwork(xml) && pipes::networkOf(xml, n)) {
            for (const pipes::Pipe& p : n.pipes) {
                const pipes::Structure* s0 = n.structure(p.start);
                const pipes::Structure* s1 = n.structure(p.end);
                if (s0 && s1)
                    add(tr("Pipes"), tr("%1 Ø%2 mm").arg(p.material).arg(p.dia * 1000, 0, 'f', 0), std::hypot(s1->c.x - s0->c.x, s1->c.y - s0->c.y),
                        QStringLiteral("m"));
            }
            for (const pipes::Structure& s : n.structs) {
                add(tr("Structures"), tr("Manhole Ø%1 m").arg(s.dia, 0, 'f', 2), 1, tr("un"));
                add(tr("Structures"), tr("Manhole Ø%1 m - total depth").arg(s.dia, 0, 'f', 2), s.rim - s.sump, QStringLiteral("m"));
            }
            continue;
        }
        corridor::Corridor cd;
        if (corridor::isCorridor(xml) && corridor::corridorOf(xml, cd)) {
            const corridor::Result r = corridor::compute(cd, civil);
            if (r.ok) {
                add(tr("Earthwork"), tr("Cut - %1").arg(cd.name), r.cut, QStringLiteral("m³"));
                add(tr("Earthwork"), tr("Fill - %1").arg(cd.name), r.fill, QStringLiteral("m³"));
                add(tr("Pavement"), tr("Pavement - %1").arg(cd.name), r.pavement, QStringLiteral("m³"));
                add(tr("Corridors"), cd.name, r.length, QStringLiteral("m"));
            }
            continue;
        }
        if (xml.left(8192).contains("<Parcels")) {
            for (const landxml::ParcelDef& p : landxml::parcelsOf(xml))
                add(tr("Parcels"), p.name, p.area(), QStringLiteral("m²"));
            continue;
        }
        if (xml.left(8192).contains("<CgPoints")) {
            add(tr("Points"), itemName(xml, file), double(civildesign::pointsOf(xml).size()), tr("un"));
            continue;
        }
    }
    for (const auto& [k, v] : sums)
        out.push_back({k.first, k.second, v.first, v.second});
    return out;
}

double stoppingSight(double speed)
{
    // Coeficiente de atrito longitudinal (DNIT, pavimento molhado).
    static const double tab[][2] = {{30, 0.40}, {40, 0.37}, {50, 0.35}, {60, 0.33}, {70, 0.31}, {80, 0.30},
                                    {90, 0.29}, {100, 0.28}, {110, 0.28}, {120, 0.27}};
    double f = tab[0][1];
    for (const auto& r : tab)
        if (speed >= r[0])
            f = r[1];
    return 0.7 * speed + speed * speed / (255 * f);
}
double minKCrest(double speed)
{
    const double s = stoppingSight(speed);
    return s * s / 412;
}
double minKSag(double speed)
{
    const double s = stoppingSight(speed);
    return s * s / (120 + 3.5 * s);
}

std::vector<Issue> designChecks(const std::map<QString, QByteArray>& civil, const Criteria& c)
{
    std::vector<Issue> out;
    // Velocidade e e máx. de cada alinhamento: da superelevação, quando houver.
    std::map<QString, std::pair<double, double>> speedOf; // nome do alinhamento -> (V, emax)
    for (const auto& [file, xml] : civil) {
        corridor::Superelevation s;
        if (corridor::isSuper(xml) && corridor::superOf(xml, s)) {
            const auto it = civil.find(s.alignmentFile);
            civildesign::Alignment a;
            if (it != civil.end() && civildesign::alignmentOf(it->second, a))
                speedOf[a.name] = {s.speed, s.emax};
        }
    }
    for (const auto& [file, xml] : civil) {
        civildesign::Alignment a;
        if (xml.left(8192).contains("<Alignments") && civildesign::alignmentOf(xml, a)) {
            const auto sp = speedOf.find(a.name);
            const double v = sp != speedOf.end() ? sp->second.first : c.speed;
            const double emax = sp != speedOf.end() ? sp->second.second : c.emax;
            const double rmin = corridor::minRadius(v, emax);
            // Curvas de concordância de interseção (e meio-fio) não seguem o raio mínimo da rodovia.
            const QString type = civilstyle::objectStyle(xml).type;
            const bool checkRadius = type != QLatin1String("Curb Return") && type != QLatin1String("Offset");
            double sta = a.staStart;
            for (const civildesign::Element& e : a.elems) {
                if (checkRadius && e.curve && e.r < rmin - 1e-6)
                    out.push_back({a.name, civildesign::stationText(sta),
                                   tr("curve radius %1 m is below the minimum %2 m for %3 km/h (e max %4%).").arg(n2(e.r), n2(rmin)).arg(v).arg(emax)});
                sta += e.length();
            }
            const civildesign::Profiles pr = civildesign::profilesOf(xml);
            for (const auto& [name, pvis] : pr.design) {
                const QString obj = a.name + QStringLiteral(" / ") + name;
                for (size_t i = 0; i + 1 < pvis.size(); ++i) {
                    const double L = pvis[i + 1].sta - pvis[i].sta;
                    if (L <= 0)
                        continue;
                    const double g = (pvis[i + 1].z - pvis[i].z) / L * 100;
                    const QString where = civildesign::stationText(pvis[i].sta) + QStringLiteral(" - ") + civildesign::stationText(pvis[i + 1].sta);
                    if (std::abs(g) > c.maxGrade + 1e-6)
                        out.push_back({obj, where, tr("grade %1% is above the maximum %2%.").arg(n3(g), n2(c.maxGrade))});
                    if (c.minGrade > 0 && std::abs(g) < c.minGrade - 1e-6)
                        out.push_back({obj, where, tr("grade %1% is below the minimum %2% (drainage).").arg(n3(g), n2(c.minGrade))});
                }
                for (size_t i = 1; i + 1 < pvis.size(); ++i) {
                    const double g1 = (pvis[i].z - pvis[i - 1].z) / std::max(1e-9, pvis[i].sta - pvis[i - 1].sta) * 100;
                    const double g2 = (pvis[i + 1].z - pvis[i].z) / std::max(1e-9, pvis[i + 1].sta - pvis[i].sta) * 100;
                    const double A = std::abs(g2 - g1);
                    if (A < 1e-6)
                        continue;
                    const bool crest = g2 < g1;
                    const double kmin = crest ? minKCrest(v) : minKSag(v);
                    const double k = pvis[i].len / A;
                    if (k < kmin - 1e-6)
                        out.push_back({obj, civildesign::stationText(pvis[i].sta),
                                       (crest ? tr("crest curve K %1 is below the minimum %2 (L = %3 m, needs %4 m).")
                                              : tr("sag curve K %1 is below the minimum %2 (L = %3 m, needs %4 m)."))
                                           .arg(n2(k), n2(kmin), n2(pvis[i].len), n2(std::ceil(kmin * A)))});
                }
            }
            continue;
        }
        pipes::Network n;
        if (pipes::isNetwork(xml) && pipes::networkOf(xml, n)) {
            for (const QString& p : pipes::check(n)) {
                const int colon = p.indexOf(QLatin1String(": "));
                out.push_back({n.name, colon > 0 ? p.left(colon) : QString(), colon > 0 ? p.mid(colon + 2) : p});
            }
            continue;
        }
        corridor::Corridor cd;
        if (c.corridors && corridor::isCorridor(xml) && corridor::corridorOf(xml, cd)) {
            const corridor::Result r = corridor::compute(cd, civil);
            if (!r.ok) {
                out.push_back({cd.name, QString(), r.error});
                continue;
            }
            for (const corridor::Section& s : r.sections)
                if (s.daylightMissed)
                    out.push_back({cd.name, civildesign::stationText(s.sta), tr("the slope does not reach the target surface.")});
        }
    }
    return out;
}

} // namespace quantities
