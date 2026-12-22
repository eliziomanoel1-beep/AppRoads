// Drenagem: sample lines e seções transversais dos bueiros (uma por bueiro, ao longo do eixo do
// bueiro, com a esconsidade). O grupo "<alinhamento> - Bueiros" guarda só a definição (alinhamento,
// superfície, ponto e escala das vistas); as linhas e as vistas são refeitas dos bueiros sempre
// que um bueiro, o alinhamento ou a superfície mudam. Veja Drainage.h.
#include "Drainage.h"

#include "CivilStyles.h"
#include "CivilDesign.h"

#include <QCoreApplication>
#include <QDomDocument>

#include <algorithm>
#include <cmath>

namespace drainage {

namespace {
QString trs(const char* s) { return QCoreApplication::translate("drainage", s); }
QString fmt(double v, int d) { return QString::number(v, 'f', d); }
double attr(const QDomElement& e, const char* k, double def)
{
    bool ok = false;
    const double v = e.attribute(QLatin1String(k)).toDouble(&ok);
    return ok ? v : def;
}
constexpr double kPiS = 3.14159265358979323846;

std::shared_ptr<LineEntity> line(const WorldPoint& a, const WorldPoint& b, const QString& layer)
{
    auto l = std::make_shared<LineEntity>(a, b);
    l->props.layer = layer;
    return l;
}
std::shared_ptr<PolylineEntity> poly(std::vector<WorldPoint> pts, bool closed, const QString& layer)
{
    auto p = std::make_shared<PolylineEntity>(std::move(pts), closed);
    p->props.layer = layer;
    return p;
}
std::shared_ptr<TextEntity> text(const WorldPoint& at, double h, const QString& s, const QString& layer, double angle = 0)
{
    auto t = std::make_shared<TextEntity>(at, h, angle, s);
    t->props.layer = layer;
    return t;
}
// Texto centrado em x (o texto não tem justificação: mede a largura).
std::shared_ptr<TextEntity> centered(double cx, double y, double h, const QString& s, const QString& layer)
{
    auto t = text({cx, y}, h, s, layer);
    t->position.x -= t->width() / 2;
    return t;
}
} // namespace

bool isSections(const QByteArray& xml) { return xml.contains("<InfoModelCulvertSections"); }

QString sectionsFile(const SectionSet& s) { return QStringLiteral("Culvert Sections - %1.xml").arg(s.name); }

QByteArray sectionsToXml(const SectionSet& s)
{
    QDomDocument doc;
    doc.appendChild(doc.createProcessingInstruction(QStringLiteral("xml"), QStringLiteral("version=\"1.0\" encoding=\"UTF-8\"")));
    QDomElement root = doc.createElement(QStringLiteral("InfoModelCulvertSections"));
    root.setAttribute(QStringLiteral("name"), s.name);
    root.setAttribute(QStringLiteral("alignmentFile"), s.alignmentFile);
    root.setAttribute(QStringLiteral("surfaceFile"), s.surfaceFile);
    root.setAttribute(QStringLiteral("placed"), s.placed ? 1 : 0);
    root.setAttribute(QStringLiteral("originX"), QString::number(s.origin.x, 'g', 15));
    root.setAttribute(QStringLiteral("originY"), QString::number(s.origin.y, 'g', 15));
    root.setAttribute(QStringLiteral("scale"), QString::number(s.scale, 'g', 10));
    root.setAttribute(QStringLiteral("extra"), QString::number(s.extra, 'g', 10));
    root.setAttribute(QStringLiteral("rows"), s.rows);
    for (const auto& [name, pts] : s.channels) {
        if (pts.size() < 2)
            continue;
        QDomElement ch = doc.createElement(QStringLiteral("Channel"));
        ch.setAttribute(QStringLiteral("culvert"), name);
        QStringList t;
        for (const auto& [u, z] : pts)
            t << QStringLiteral("%1 %2").arg(QString::number(u, 'f', 3), QString::number(z, 'f', 3));
        ch.appendChild(doc.createTextNode(t.join(QLatin1Char(','))));
        root.appendChild(ch);
    }
    doc.appendChild(root);
    return doc.toByteArray(1);
}

bool sectionsFromXml(const QByteArray& xml, SectionSet& s)
{
    QDomDocument doc;
    if (!doc.setContent(xml) || doc.documentElement().tagName() != QLatin1String("InfoModelCulvertSections"))
        return false;
    const QDomElement r = doc.documentElement();
    s = SectionSet();
    s.name = r.attribute(QStringLiteral("name"));
    s.alignmentFile = r.attribute(QStringLiteral("alignmentFile"));
    s.surfaceFile = r.attribute(QStringLiteral("surfaceFile"));
    s.placed = r.attribute(QStringLiteral("placed")) == QLatin1String("1");
    s.origin = {attr(r, "originX", 0), attr(r, "originY", 0)};
    s.scale = attr(r, "scale", 200);
    s.extra = attr(r, "extra", 10);
    s.rows = std::max(1, r.attribute(QStringLiteral("rows"), QStringLiteral("6")).toInt());
    for (QDomElement ch = r.firstChildElement(QStringLiteral("Channel")); !ch.isNull(); ch = ch.nextSiblingElement(QStringLiteral("Channel"))) {
        std::vector<std::pair<double, double>> pts;
        for (const QString& p : ch.text().split(QLatin1Char(','), Qt::SkipEmptyParts)) {
            const QStringList v = p.simplified().split(QLatin1Char(' '));
            if (v.size() >= 2)
                pts.push_back({v[0].toDouble(), v[1].toDouble()});
        }
        if (pts.size() >= 2)
            s.channels[ch.attribute(QStringLiteral("culvert"))] = std::move(pts);
    }
    return true;
}

std::vector<Culvert> culvertsOn(const QString& alignmentFile, const std::map<QString, QByteArray>& civil)
{
    std::vector<Culvert> out;
    for (const auto& [file, xml] : civil) {
        if (!isDrainage(xml))
            continue;
        Culvert c;
        if (fromXml(xml, c) && c.alignmentFile == alignmentFile && c.length() > 0)
            out.push_back(c);
    }
    std::sort(out.begin(), out.end(), [](const Culvert& a, const Culvert& b) { return a.station < b.station; });
    return out;
}

bool sampleLine(const Culvert& c, double extra, WorldPoint& a, WorldPoint& b)
{
    if (c.length() <= 0)
        return false;
    const double d = c.direction();
    const WorldPoint u{std::cos(d), std::sin(d)};
    a = {c.axis.x - u.x * (c.lengthLeft + extra), c.axis.y - u.y * (c.lengthLeft + extra)};
    b = {c.axis.x + u.x * (c.lengthRight + extra), c.axis.y + u.y * (c.lengthRight + extra)};
    return true;
}

double excavationArea(const std::vector<std::pair<double, double>>& ground, const std::vector<std::pair<double, double>>& channel,
                      std::vector<std::vector<std::pair<double, double>>>* loops)
{
    // Lê as duas linhas em u (interpolação linear) e soma onde o terreno fica acima do canal, em passos curtos.
    auto at = [](const std::vector<std::pair<double, double>>& l, double u, double& z) {
        for (size_t i = 1; i < l.size(); ++i) {
            const double a = std::min(l[i - 1].first, l[i].first), b = std::max(l[i - 1].first, l[i].first);
            if (u >= a - 1e-9 && u <= b + 1e-9) {
                const double t = b - a > 1e-12 ? (u - l[i - 1].first) / (l[i].first - l[i - 1].first) : 0.0;
                z = l[i - 1].second + t * (l[i].second - l[i - 1].second);
                return true;
            }
        }
        return false;
    };
    if (ground.size() < 2 || channel.size() < 2)
        return 0.0;
    double u0 = channel.front().first, u1 = channel.front().first;
    for (const auto& [u, z] : channel) {
        u0 = std::min(u0, u);
        u1 = std::max(u1, u);
    }
    const double step = 0.05;
    double area = 0;
    std::vector<std::pair<double, double>> top, bottom;
    auto close = [&] {
        if (loops && top.size() >= 2) {
            std::vector<std::pair<double, double>> loop = top;
            loop.insert(loop.end(), bottom.rbegin(), bottom.rend());
            loops->push_back(std::move(loop));
        }
        top.clear();
        bottom.clear();
    };
    for (double u = u0; u <= u1 + 1e-9; u += step) {
        double zg = 0, zc = 0;
        if (at(ground, u, zg) && at(channel, u, zc) && zg > zc + 1e-6) {
            area += (zg - zc) * step;
            top.push_back({u, zg});
            bottom.push_back({u, zc});
        } else {
            close();
        }
    }
    close();
    return area;
}

std::vector<EntityPtr> sectionEntities(const QString& file, const QByteArray& xml, const std::map<QString, QByteArray>* civil,
                                       std::vector<SectionFrame>* frames)
{
    std::vector<EntityPtr> out;
    SectionSet s;
    if (!civil || !sectionsFromXml(xml, s))
        return out;
    const std::vector<Culvert> list = culvertsOn(s.alignmentFile, *civil);
    const auto st = civil->find(s.surfaceFile);
    const landxml::Tin* tinp = st != civil->end() ? tinOf(st->first, st->second) : nullptr;
    const bool hasTin = tinp != nullptr;
    // Plataforma e talude: os do estudo dos bueiros (ou os padrões).
    Study study;
    if (const auto it = civil->find(kStudyFile); it != civil->end())
        studyFromXml(it->second, study);
    const QString tag = landxml::tag(file);

    // ---- Grupo de sample lines (planta): uma linha por bueiro, na direção do bueiro.
    auto group = std::make_shared<CivilEntity>();
    group->kind = CivilEntity::Kind::Other;
    group->name = s.name;
    group->file = file;
    group->props.layer = kLayerSample;
    group->xinfo = tag + QLatin1Char('|') + s.name;
    group->info.push_back({trs("Sample Line Group"), trs("Name"), s.name});
    group->info.push_back({trs("Sample Line Group"), trs("Culverts"), QString::number(list.size())});
    for (const Culvert& c : list) {
        WorldPoint a, b;
        if (!sampleLine(c, s.extra, a, b))
            continue;
        group->items.push_back(line(a, b, kLayerSample));
        // Estaca na ponta direita, ao longo da linha (sempre legível).
        double ang = c.direction();
        if (std::cos(ang) < 0)
            ang += kPiS;
        const double th = 1.0;
        const WorldPoint end = std::cos(c.direction()) >= 0 ? b : a;
        group->items.push_back(text({end.x + std::cos(ang) * 0.5, end.y + std::sin(ang) * 0.5}, th, civildesign::stationText(c.station), kLayerSample, ang));
    }
    if (!group->items.empty())
        out.push_back(group);
    if (!s.placed)
        return out;

    // ---- Vistas das seções (escala 1:scale: textos de 2 mm no papel).
    const double k = s.scale / 1000.0;          // metros do desenho por mm do papel
    const double hText = 2.0 * k, hTitle = 2.5 * k, hAxis = 1.8 * k;
    double x0 = s.origin.x, y0 = s.origin.y;     // canto superior esquerdo da coluna atual
    double colWidth = 0;
    int row = 0;
    for (const Culvert& c : list) {
        const double cosS = std::max(0.3, std::cos(c.skew * kPiS / 180));
        // Faixa da vista: o bueiro e a sample line (folga), em metros ao longo do bueiro.
        const double uMin = -std::ceil((c.lengthLeft + s.extra) / 5) * 5, uMax = std::ceil((c.lengthRight + s.extra) / 5) * 5;
        const double d = c.direction();
        const WorldPoint dir{std::cos(d), std::sin(d)};
        auto ground = [&](double u, double& z) {
            return hasTin && tinp->elevation(c.axis.x + dir.x * u, c.axis.y + dir.y * u, z);
        };
        // Terreno ao longo da linha.
        std::vector<std::pair<double, double>> eg;
        for (double u = uMin; u <= uMax + 1e-9; u += 0.5) {
            double z = 0;
            if (ground(u, z))
                eg.push_back({u, z});
        }
        const double rise = c.rise(), outer = c.outerRise(), e = std::max(0.0, (outer - rise) / 2);
        auto inv = [&](double u) { return c.invertLeft + (u + c.lengthLeft) / c.length() * (c.invertRight - c.invertLeft); };
        double zLo = std::min(c.invertLeft, c.invertRight) - e - 1.5, zHi = std::max(c.invertLeft, c.invertRight) + outer + 1.0;
        if (std::isfinite(c.gradeZ))
            zHi = std::max(zHi, c.gradeZ + 1.0);
        for (const auto& [u, z] : eg) {
            zLo = std::min(zLo, z - 1.0);
            zHi = std::max(zHi, z + 1.0);
        }
        // Espaço para o rótulo embaixo do bueiro.
        zLo = std::min(zLo, std::min(c.invertLeft, c.invertRight) - e - 7.0 * hText * 1.6);
        zLo = std::floor(zLo / 5) * 5;
        zHi = std::ceil(zHi / 5) * 5;
        const double W = uMax - uMin, H = zHi - zLo;
        if (row >= s.rows) {
            x0 += colWidth + 20 * k * 5;
            y0 = s.origin.y;
            colWidth = 0;
            row = 0;
        }
        const double top = y0 - 4 * hTitle;           // espaço do título
        const double bx = x0 + 6 * hAxis;             // espaço das cotas à esquerda
        auto P = [&](double u, double z) { return WorldPoint{bx + (u - uMin), top - (zHi - z)}; };
        if (frames)
            frames->push_back({c.name, uMin, uMax, zLo, zHi, bx, top});

        auto view = std::make_shared<CivilEntity>();
        view->kind = CivilEntity::Kind::Other;
        view->name = QStringLiteral("%1 - %2").arg(s.name, civildesign::stationText(c.station));
        view->file = file;
        view->props.layer = kLayerSection;
        view->xinfo = tag + QLatin1Char('|') + view->name;
        auto add = [&](EntityPtr p) { view->items.push_back(std::move(p)); };
        // Grade de 1 m, cotas e distâncias a cada 5 m.
        for (double u = uMin; u <= uMax + 1e-9; u += 1.0) {
            auto g = line(P(u, zLo), P(u, zHi), kLayerSectionGrid);
            add(g);
            if (std::fmod(std::abs(u), 5.0) < 1e-6)
                add(centered(P(u, zLo).x, P(u, zLo).y - 1.6 * hAxis, hAxis, fmt(u, 0), kLayerSectionGrid));
        }
        for (double z = zLo; z <= zHi + 1e-9; z += 1.0) {
            add(line(P(uMin, z), P(uMax, z), kLayerSectionGrid));
            if (std::fmod(std::abs(z), 5.0) < 1e-6) {
                auto t = text(P(uMin, z), hAxis, fmt(z, 0), kLayerSectionGrid);
                t->position.x -= t->width() + 0.5 * hAxis;
                t->position.y -= hAxis / 2;
                add(t);
            }
        }
        add(poly({P(uMin, zLo), P(uMax, zLo), P(uMax, zHi), P(uMin, zHi)}, true, kLayerSection));
        // Título: estaca e alinhamento.
        const double cx = P((uMin + uMax) / 2, zHi).x;
        add(centered(cx, top + 2.4 * hTitle, hTitle, QStringLiteral("Est. %1m").arg(civildesign::stationText(c.station)), kLayerSection));
        add(centered(cx, top + 0.8 * hTitle, hTitle, c.alignment, kLayerSection));
        // Terreno tracejado.
        if (eg.size() >= 2) {
            std::vector<WorldPoint> pts;
            for (const auto& [u, z] : eg)
                pts.push_back(P(u, z));
            // Linha do terreno: estilo da superfície, direção Section (padrão: tracejada).
            const civilstyle::Style sst = civilstyle::find(civil, QStringLiteral("Surface"),
                                                           st != civil->end() ? civilstyle::objectStyle(st->second).style : QString());
            auto t = poly(pts, false, kLayerSectionGround);
            if (const civilstyle::Component* comp = sst.component(QStringLiteral("section.line")); comp && comp->visible) {
                t->props = comp->props;
                if (t->props.layer.isEmpty())
                    t->props.layer = kLayerSectionGround;
                if (t->props.linetype.compare(QLatin1String("ByLayer"), Qt::CaseInsensitive) == 0)
                    t->props.linetype = QStringLiteral("DASHED");
                t->props.linetypeScale *= 0.5 * k;
                add(t);
            }
        }
        // Escavação do canal: entre o terreno (em cima) e o greide desenhado pelo usuário, hachura marrom-clara.
        if (const auto ch = s.channels.find(c.name); ch != s.channels.end() && ch->second.size() >= 2) {
            std::vector<std::vector<std::pair<double, double>>> loops;
            const double area = excavationArea(eg, ch->second, &loops);
            for (const auto& loop : loops) {
                std::vector<WorldPoint> pts;
                for (const auto& [u, z] : loop)
                    pts.push_back(P(u, z));
                auto h = std::make_shared<HatchEntity>(std::vector<std::vector<WorldPoint>>{pts}, QStringLiteral("SOLID"), 1.0, 0.0);
                h->props.layer = kLayerSectionExc;
                h->props.color = Color::fromRgb(QColor(222, 184, 135)); // marrom-claro (burlywood)
                h->props.transparency = 40;
                add(h);
            }
            std::vector<WorldPoint> pts;
            for (const auto& [u, z] : ch->second)
                pts.push_back(P(u, z));
            auto gl = poly(pts, false, kLayerSectionExc);
            gl->props.color = Color::fromRgb(QColor(150, 100, 50));
            add(gl);
            view->info.push_back({trs("Section View"), trs("Excavation area (m²)"), fmt(area, 2)});
        }
        // Plataforma (greide) e saia do aterro até o terreno, ao longo do bueiro (esconso: mais longa).
        if (std::isfinite(c.gradeZ)) {
            const double hw = study.halfWidth / cosS, slope = study.fillSlope / cosS;
            std::vector<WorldPoint> road;
            auto toe = [&](double edge, double sgn) {
                // Desce (ou sobe, em corte) do bordo até encontrar o terreno.
                double zPrev = c.gradeZ, uPrev = edge;
                for (double t = 0.25; t <= 60; t += 0.25) {
                    const double u = edge + sgn * t;
                    double zg = 0;
                    if (!ground(u, zg))
                        break;
                    const double zf = c.gradeZ - t / slope, zc = c.gradeZ + t; // aterro 1:slope, corte 1:1
                    double zg0 = 0;
                    const bool fill = ground(edge, zg0) ? zg0 < c.gradeZ : true;
                    const double zs = fill ? zf : zc;
                    if ((fill && zs <= zg) || (!fill && zs >= zg))
                        return WorldPoint{u, zg};
                    zPrev = zs;
                    uPrev = u;
                }
                return WorldPoint{uPrev, zPrev};
            };
            const WorldPoint l = toe(-hw, -1), r = toe(hw, 1);
            road = {P(std::max(uMin, l.x), l.y), P(-hw, c.gradeZ), P(hw, c.gradeZ), P(std::min(uMax, r.x), r.y)};
            add(poly(road, false, kLayerSectionRoad));
        }
        // Bueiro: contorno externo e o interno (fundo e topo).
        const double uL = -c.lengthLeft, uR = c.lengthRight;
        add(poly({P(uL, inv(uL) - e), P(uR, inv(uR) - e), P(uR, inv(uR) + rise + e), P(uL, inv(uL) + rise + e)}, true, kLayer));
        add(line(P(uL, inv(uL)), P(uR, inv(uR)), kLayer));
        add(line(P(uL, inv(uL) + rise), P(uR, inv(uR) + rise), kLayer));
        // Bocas: testa, ala (inclinada para fora) e soleira com dente.
        for (int side : {-1, 1}) {
            const QString head = (side < 0) == c.leftIsInlet() ? c.inletHead : c.outletHead;
            if (head.isEmpty())
                continue;
            const double ue = side < 0 ? uL : uR, zb = inv(ue);
            const double t = 0.3, wing = std::clamp(1.5 * (rise + e), 1.0, 4.0);
            const double zTop = zb + rise + e + 0.25, zFoot = zb - e - 0.3;
            auto U = [&](double du) { return ue + side * du; };
            add(poly({P(U(0), zFoot), P(U(t), zFoot), P(U(t), zTop), P(U(0), zTop)}, true, kLayerHead));
            add(poly({P(U(t), zTop), P(U(t + wing), zb + 0.3), P(U(t + wing), zb - e)}, false, kLayerHead));
            add(poly({P(U(t), zFoot), P(U(t + wing + 0.1), zFoot), P(U(t + wing + 0.1), zFoot - 0.4), P(U(t + wing - 0.2), zFoot - 0.4),
                      P(U(t + wing - 0.2), zb - e), P(U(t), zb - e)},
                     false, kLayerHead));
        }
        // Sentido do escoamento: setinha dentro do bueiro, de montante para jusante (liga/desliga no estilo).
        {
            const civilstyle::Style cs = civilstyle::find(civil, QStringLiteral("Culvert"), c.style);
            const civilstyle::Component* fc = cs.component(QStringLiteral("section.flowArrow"));
            if (!fc || fc->visible) {
                const double dir = c.leftIsInlet() ? 1.0 : -1.0;
                const double len = std::clamp(c.length() / 6.0, 1.0, 3.0), hh = std::min(rise * 0.2, len * 0.15);
                const double um = (uL + uR) / 2 + dir * c.length() * 0.2;
                const double u0 = um - dir * len / 2, u1 = um + dir * len / 2;
                auto Z = [&](double u) { return inv(u) + rise / 2; };
                const QString lay = fc && !fc->props.layer.isEmpty() ? fc->props.layer : kLayerText;
                add(line(P(u0, Z(u0)), P(u1, Z(u1)), lay));
                add(poly({P(u1 - dir * hh * 2.2, Z(u1) + hh), P(u1, Z(u1)), P(u1 - dir * hh * 2.2, Z(u1) - hh)}, false, lay));
            }
        }
        // Rótulo: tipo, L, i, CM e CJ, com chamada até o bueiro.
        const QStringList lines = {c.isBox() ? QStringLiteral("%1 %2 m").arg(c.family(), c.section()) : QStringLiteral("%1 %2 m").arg(c.family(), fmt(c.rise(), 2)),
                                   QStringLiteral("L= %1m").arg(fmt(c.length(), 2)), QStringLiteral("i= %1%").arg(fmt(c.slope() * 100, 2)),
                                   QStringLiteral("CM= %1m").arg(fmt(c.inletInvert(), 3)), QStringLiteral("CJ= %1m").arg(fmt(c.outletInvert(), 3))};
        const double zLabel = std::min(c.invertLeft, c.invertRight) - e - 1.5 * hText;
        double wMax = 0;
        std::vector<std::shared_ptr<TextEntity>> texts;
        for (int i = 0; i < lines.size(); ++i) {
            auto t = text(P(0, zLabel), hText, lines[i], kLayerText);
            t->position.y -= i * hText * 1.6 + hText;
            wMax = std::max(wMax, t->width());
            texts.push_back(t);
        }
        for (auto& t : texts) {
            t->position.x = P(0, 0).x - t->width() - 0.5 * hText; // alinhado à direita, à esquerda do eixo
            add(t);
        }
        const WorldPoint hook{P(0, 0).x - 0.2 * hText, texts[2]->position.y + hText / 2};
        add(poly({{hook.x - 0.3 * hText, hook.y}, hook, P(std::min(uR, 2.0), inv(std::min(uR, 2.0)) + rise / 2)}, false, kLayerText));
        (void)wMax;

        view->info.push_back({trs("Section View"), trs("Station"), civildesign::stationText(c.station)});
        view->info.push_back({trs("Section View"), trs("Device"), c.code()});
        view->info.push_back({trs("Section View"), trs("Scale"), QStringLiteral("1:%1").arg(s.scale, 0, 'f', 0)});
        out.push_back(view);

        y0 = top - H - 6 * hTitle - 3 * hAxis;
        colWidth = std::max(colWidth, W + 6 * hAxis);
        ++row;
    }
    return out;
}

} // namespace drainage
