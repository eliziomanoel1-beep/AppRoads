// Vista de perfil do InfoModel 3D (como a Profile View do Civil 3D): um objeto só com a grade,
// as estacas e cotas, o perfil do terreno e o greide (PVIs, rampas e curvas verticais).
// A definição fica num item próprio do civil ("Profile View - nome.xml"); o desenho é refeito
// do alinhamento sempre que ele muda.
#include "LandXml.h"

#include "CivilDesign.h"
#include "CivilEntity.h"
#include "CivilStyles.h"

#include <QCoreApplication>
#include <QLocale>

#include <algorithm>
#include <cmath>

namespace landxml {

namespace {
QString trv(const char* s) { return QCoreApplication::translate("landxml", s); }

const QString kGrid = QStringLiteral("C-ROAD-PROF-GRID");

QString fmt(double v, int d) { return QString::number(v, 'f', d); }

QString stationText(double s) { return civildesign::stationText(s); }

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
    const civilstyle::Style st = civilstyle::find(civil, QStringLiteral("ProfileView"), civilstyle::objectStyle(xml).style);
    // Cada parte no componente do estilo (escondido = não entra).
    auto on = [&](std::shared_ptr<Entity> e, const char* key) {
        if (auto p = civilstyle::apply(std::move(e), st, QString::fromLatin1(key)))
            c->items.push_back(p);
    };
    // Labels: cada lugar com o seu estilo de label (conteúdo, altura, deslocamento, cor...).
    auto ls = [&](const char* slot) { return civilstyle::labelStyle(civil, st, QString::fromLatin1(slot)); };
    const civilstyle::Style lStation = ls("station"), lElev = ls("elevation"), lTitle = ls("title"), lSurf = ls("surfaceName"),
                            lPvi = ls("pvi"), lGrade = ls("grade");
    auto label = [&](const civilstyle::Style& l, const WorldPoint& at, double angle, const QString& t, double autoH) {
        if (auto e = civilstyle::labelEntity(l, at, angle, t, autoH))
            c->items.push_back(e);
    };
    auto width_ = [](const QString& t) {
        qsizetype n = 0;
        for (const QString& ln : t.split(QLatin1Char('\n')))
            n = std::max(n, ln.size());
        return double(n);
    };
    const double s0 = v.staStart, s1 = std::max(v.staEnd, v.staStart + 1), z0 = v.zBase, z1 = std::max(v.zTop, v.zBase + 1);
    auto P = [&](double s, double z) { return viewPoint(v, s, z); };
    const double width = s1 - s0, height = (z1 - z0) * v.vexag;
    const double hWanted = st.param(QStringLiteral("textHeight"));
    const double h = hWanted > 0 ? hWanted / 0.8 : std::clamp(std::min(width, height) / 60.0, 1.0, 6.0); // altura dos textos

    // Quadro e grade.
    auto frame = std::make_shared<PolylineEntity>(std::vector<WorldPoint>{P(s0, z0), P(s1, z0), P(s1, z1), P(s0, z1)}, true);
    on(frame, "frame");
    // Linhas verticais nas estacas (múltiplos de 20 m): 1, 2, 5, 10... estacas.
    double ds = civildesign::kStationLength;
    for (double k : {1.0, 2.0, 5.0, 10.0, 20.0, 50.0, 100.0, 200.0, 500.0})
        if (width / (k * civildesign::kStationLength) <= st.param(QStringLiteral("maxVerticalLines"))) {
            ds = k * civildesign::kStationLength;
            break;
        }
    const double dz = niceStep(z1 - z0, int(st.param(QStringLiteral("maxHorizontalLines"))));
    for (double s = std::ceil(s0 / ds - 1e-9) * ds; s <= s1 + 1e-9; s += ds) {
        on(std::make_shared<LineEntity>(P(s, z0), P(s, z1)), "grid");
        const QString t = civilstyle::labelText(lStation, {{QStringLiteral("Station"), stationText(s)},
                                                           {QStringLiteral("StationNumber"), QString::number(std::llround(s / kStationLength))},
                                                           {QStringLiteral("StationMeters"), QVariant(s)}});
        // Estaca embaixo, de pé (girada 90°), como no Civil 3D.
        const double th = civilstyle::labelHeight(lStation, h * 0.8);
        label(lStation, P(s, z0) + WorldPoint{th / 0.8 * 0.4, -th * 0.9375 * width_(t) - th * 0.625}, kPi / 2, t, h * 0.8);
    }
    for (double z = std::ceil(z0 / dz - 1e-9) * dz; z <= z1 + 1e-9; z += dz) {
        on(std::make_shared<LineEntity>(P(s0, z), P(s1, z)), "grid");
        const QString t = civilstyle::labelText(lElev, {{QStringLiteral("Elevation"), QVariant(z)}});
        const double th = civilstyle::labelHeight(lElev, h * 0.8);
        label(lElev, P(s0, z) + WorldPoint{-th * 0.9375 * width_(t) - th * 0.75, -th * 0.5}, 0, t, h * 0.8);
        label(lElev, P(s1, z) + WorldPoint{th * 0.75, -th * 0.5}, 0, t, h * 0.8);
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
    label(lTitle, P(s0, z1) + WorldPoint{0, h * 1.2}, 0,
          civilstyle::labelText(lTitle, {{QStringLiteral("Alignment"), alignName}, {QStringLiteral("Name"), v.name}}), h * 1.4);
    auto clip = [&](double s, double z) { return P(std::clamp(s, s0, s1), std::clamp(z, z0, z1)); };
    for (const auto& [name, pts] : profs.surface) {
        // A linha do terreno segue o estilo da superfície (direção Profile).
        civilstyle::Style surfStyle = civilstyle::standard(QStringLiteral("Surface"));
        if (civil && profs.surfaceName.count(name)) {
            const auto sf = civil->find(civildesign::fileName(QStringLiteral("Surface"), profs.surfaceName.at(name)));
            if (sf != civil->end())
                surfStyle = civilstyle::find(civil, QStringLiteral("Surface"), civilstyle::objectStyle(sf->second).style);
        }
        std::vector<WorldPoint> line;
        auto flush = [&] {
            if (line.size() >= 2)
                if (auto p = civilstyle::apply(std::make_shared<PolylineEntity>(line, false), surfStyle, QStringLiteral("profile.line")))
                    c->items.push_back(p);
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
            label(lSurf, clip(pts.front().first, pts.front().second) + WorldPoint{h * 0.5, h * 0.5}, 0,
                  civilstyle::labelText(lSurf, {{QStringLiteral("Name"), name},
                                                {QStringLiteral("Surface"), profs.surfaceName.count(name) ? profs.surfaceName.at(name) : QString()}}),
                  h * 0.8);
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
            on(std::make_shared<PolylineEntity>(line, false), "fg");
        // Tangentes (linha fina entre PVIs), PVIs e rampas.
        for (size_t i = 0; i < pvis.size(); ++i) {
            const WorldPoint p = P(pvis[i].sta, pvis[i].z);
            on(std::make_shared<CircleEntity>(p, h * 0.4), "pviMarker");
            const bool curve = i > 0 && i + 1 < pvis.size() && pvis[i].len > 0;
            if (curve) {
                on(std::make_shared<LineEntity>(P(pvis[i - 1].sta, pvis[i - 1].z), p), "tangents");
                on(std::make_shared<LineEntity>(p, P(pvis[i + 1].sta, pvis[i + 1].z)), "tangents");
            }
            const QString pt = civilstyle::labelText(lPvi, {{QStringLiteral("Number"), QString::number(i + 1)},
                                                            {QStringLiteral("Station"), stationText(pvis[i].sta)},
                                                            {QStringLiteral("Elevation"), QVariant(pvis[i].z)},
                                                            {QStringLiteral("CurveLength"), curve ? QVariant(pvis[i].len) : QVariant(QString())},
                                                            {QStringLiteral("Profile"), name}});
            label(lPvi, p + WorldPoint{h * 0.6, h * 1.2}, 0, pt, h * 0.7);
            if (i + 1 < pvis.size()) {
                const double g = (pvis[i + 1].z - pvis[i].z) / std::max(pvis[i + 1].sta - pvis[i].sta, 1e-9) * 100;
                const WorldPoint m = P((pvis[i].sta + pvis[i + 1].sta) / 2, (pvis[i].z + pvis[i + 1].z) / 2);
                label(lGrade, m + WorldPoint{0, h * 0.8}, 0,
                      civilstyle::labelText(lGrade, {{QStringLiteral("Grade"), QVariant(g)},
                                                     {QStringLiteral("Length"), QVariant(pvis[i + 1].sta - pvis[i].sta)}}),
                      h * 0.7);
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
    c->info.push_back({cat, trv("Style"), st.name});
    return c;
}

} // namespace landxml
