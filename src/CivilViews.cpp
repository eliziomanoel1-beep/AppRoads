// Vista de perfil do InfoModel 3D (como a Profile View do Civil 3D): um objeto só com a grade,
// as estacas e cotas, o perfil do terreno e o greide (PVIs, rampas e curvas verticais).
// A definição fica num item próprio do civil ("Profile View - nome.xml"); o desenho é refeito
// do alinhamento sempre que ele muda.
#include "LandXml.h"

#include "CivilDesign.h"
#include "CivilEntity.h"

#include <QCoreApplication>
#include <QLocale>

#include <algorithm>
#include <cmath>

namespace landxml {

namespace {
QString trv(const char* s) { return QCoreApplication::translate("landxml", s); }

const QString kGrid = QStringLiteral("C-ROAD-PROF-GRID");
const QString kText = QStringLiteral("C-ROAD-PROF-TEXT");
const QString kEG = QStringLiteral("C-ROAD-PROF-EG");
const QString kFG = QStringLiteral("C-ROAD-PROF-FG");

QString fmt(double v, int d) { return QString::number(v, 'f', d); }

QString stationText(double s) { return civildesign::stationText(s); }

template <class T> EntityPtr on(std::shared_ptr<T> e, const QString& layer)
{
    e->props.layer = layer;
    return e;
}

EntityPtr text(const WorldPoint& at, double h, const QString& s, const QString& layer = kText, double angle = 0)
{
    return on(std::make_shared<TextEntity>(at, h, angle, s), layer);
}

double niceStep(double range, int lines)
{
    static const double steps[] = {0.1, 0.2, 0.25, 0.5, 1, 2, 2.5, 5, 10, 20, 25, 50, 100, 200, 500, 1000};
    for (double s : steps)
        if (range / s <= lines)
            return s;
    return 1000;
}
} // namespace

EntityPtr profileViewEntity(const QString& file, const QByteArray& xml, const std::map<QString, QByteArray>* civil)
{
    using namespace civildesign;
    ProfileView v;
    if (!profileViewOf(xml, v))
        return nullptr;
    auto c = std::make_shared<CivilEntity>();
    c->kind = CivilEntity::Kind::Other;
    c->name = v.name;
    c->file = file;
    c->props.layer = kGrid;
    c->xinfo = tag(file) + QLatin1Char('|') + v.name;
    auto& out = c->items;
    const double s0 = v.staStart, s1 = std::max(v.staEnd, v.staStart + 1), z0 = v.zBase, z1 = std::max(v.zTop, v.zBase + 1);
    auto P = [&](double s, double z) { return viewPoint(v, s, z); };
    const double width = s1 - s0, height = (z1 - z0) * v.vexag;
    const double h = std::clamp(std::min(width, height) / 60.0, 1.0, 6.0); // altura dos textos

    // Quadro e grade.
    auto frame = std::make_shared<PolylineEntity>(std::vector<WorldPoint>{P(s0, z0), P(s1, z0), P(s1, z1), P(s0, z1)}, true);
    out.push_back(on(frame, kGrid));
    // Linhas verticais nas estacas (múltiplos de 20 m): 1, 2, 5, 10... estacas.
    double ds = civildesign::kStationLength;
    for (double k : {1.0, 2.0, 5.0, 10.0, 20.0, 50.0, 100.0, 200.0, 500.0})
        if (width / (k * civildesign::kStationLength) <= 25) {
            ds = k * civildesign::kStationLength;
            break;
        }
    const double dz = niceStep(z1 - z0, 12);
    for (double s = std::ceil(s0 / ds - 1e-9) * ds; s <= s1 + 1e-9; s += ds) {
        out.push_back(on(std::make_shared<LineEntity>(P(s, z0), P(s, z1)), kGrid));
        const QString t = stationText(s);
        // Estaca embaixo, de pé (girada 90°), como no Civil 3D.
        out.push_back(text(P(s, z0) + WorldPoint{h * 0.4, -h * 0.75 * t.size() - h * 0.5}, h * 0.8, t, kText, kPi / 2));
    }
    for (double z = std::ceil(z0 / dz - 1e-9) * dz; z <= z1 + 1e-9; z += dz) {
        out.push_back(on(std::make_shared<LineEntity>(P(s0, z), P(s1, z)), kGrid));
        const QString t = fmt(z, dz < 1 ? 2 : 1);
        out.push_back(text(P(s0, z) + WorldPoint{-h * 0.75 * t.size() - h * 0.6, -h * 0.4}, h * 0.8, t));
        out.push_back(text(P(s1, z) + WorldPoint{h * 0.6, -h * 0.4}, h * 0.8, t));
    }

    // Alinhamento e perfis.
    QString alignName = v.alignmentFile;
    Profiles profs;
    if (civil) {
        const auto it = civil->find(v.alignmentFile);
        if (it != civil->end()) {
            Alignment a;
            if (alignmentOf(it->second, a))
                alignName = a.name;
            profs = profilesOf(it->second);
        } else {
            alignName += trv(" (not found)");
        }
    }
    out.push_back(text(P(s0, z1) + WorldPoint{0, h * 1.2}, h * 1.4, alignName + QStringLiteral(" - ") + v.name));
    auto clip = [&](double s, double z) { return P(std::clamp(s, s0, s1), std::clamp(z, z0, z1)); };
    for (const auto& [name, pts] : profs.surface) {
        std::vector<WorldPoint> line;
        auto flush = [&] {
            if (line.size() >= 2)
                out.push_back(on(std::make_shared<PolylineEntity>(line, false), kEG));
            line.clear();
        };
        // Falha na superfície: salto de estaca bem maior que o espaçamento normal dos pontos.
        std::vector<double> gaps;
        for (size_t i = 1; i < pts.size(); ++i)
            gaps.push_back(pts[i].first - pts[i - 1].first);
        double typical = 1.0;
        if (!gaps.empty()) {
            std::nth_element(gaps.begin(), gaps.begin() + gaps.size() / 2, gaps.end());
            typical = gaps[gaps.size() / 2];
        }
        for (size_t i = 0; i < pts.size(); ++i) {
            if (i > 0 && pts[i].first - pts[i - 1].first > std::max(3.0 * typical, 0.5))
                flush();
            if (pts[i].first >= s0 - 1e-9 && pts[i].first <= s1 + 1e-9)
                line.push_back(clip(pts[i].first, pts[i].second));
        }
        flush();
        if (!pts.empty())
            out.push_back(text(clip(pts.front().first, pts.front().second) + WorldPoint{h * 0.5, h * 0.5}, h * 0.8, name, kEG));
    }
    for (const auto& [name, pvis] : profs.design) {
        if (pvis.size() < 2)
            continue;
        std::vector<WorldPoint> line;
        const double a = std::max(pvis.front().sta, s0), b = std::min(pvis.back().sta, s1);
        for (double s = a; s < b; s += std::max(0.5, (b - a) / 2000.0))
            line.push_back(clip(s, gradeElevation(pvis, s)));
        line.push_back(clip(b, gradeElevation(pvis, b)));
        if (line.size() >= 2)
            out.push_back(on(std::make_shared<PolylineEntity>(line, false), kFG));
        // Tangentes (linha fina entre PVIs), PVIs e rampas.
        for (size_t i = 0; i < pvis.size(); ++i) {
            const WorldPoint p = P(pvis[i].sta, pvis[i].z);
            out.push_back(on(std::make_shared<CircleEntity>(p, h * 0.4), kFG));
            QString label = QStringLiteral("PVI %1\n%2  %3").arg(i + 1).arg(stationText(pvis[i].sta), fmt(pvis[i].z, 3));
            if (i > 0 && i + 1 < pvis.size() && pvis[i].len > 0) {
                label += QStringLiteral("\nL = %1").arg(fmt(pvis[i].len, 2));
                out.push_back(on(std::make_shared<LineEntity>(P(pvis[i - 1].sta, pvis[i - 1].z), p), kGrid));
                out.push_back(on(std::make_shared<LineEntity>(p, P(pvis[i + 1].sta, pvis[i + 1].z)), kGrid));
            }
            out.push_back(text(p + WorldPoint{h * 0.6, h * 1.2}, h * 0.7, label, kFG));
            if (i + 1 < pvis.size()) {
                const double g = (pvis[i + 1].z - pvis[i].z) / std::max(pvis[i + 1].sta - pvis[i].sta, 1e-9) * 100;
                const WorldPoint m = P((pvis[i].sta + pvis[i + 1].sta) / 2, (pvis[i].z + pvis[i + 1].z) / 2);
                out.push_back(text(m + WorldPoint{0, h * 0.8}, h * 0.7, QStringLiteral("i = %1%").arg(fmt(g, 3)), kFG));
            }
        }
    }
    const QString cat = trv("Profile View");
    c->info.push_back({cat, trv("Name"), v.name});
    c->info.push_back({cat, trv("Alignment"), alignName});
    c->info.push_back({cat, trv("Start station"), stationText(s0)});
    c->info.push_back({cat, trv("End station"), stationText(s1)});
    c->info.push_back({cat, trv("Minimum elevation"), fmt(z0, 3)});
    c->info.push_back({cat, trv("Maximum elevation"), fmt(z1, 3)});
    c->info.push_back({cat, trv("Vertical exaggeration"), fmt(v.vexag, 1)});
    return c;
}

} // namespace landxml
