// Drenagem (DNIT IPR-736): bueiros tubulares como objetos paramétricos. Veja Drainage.h.
#include "Drainage.h"
#include "CivilStyles.h"

#include "Solid3D.h"
#include "SurfaceDrainage.h"

#include <QCoreApplication>
#include <QDomDocument>
#include <QFile>
#include <QHashFunctions>

#include <memory>
#include <QJsonArray>
#include <QJsonDocument>

#include <algorithm>
#include <cmath>

namespace drainage {

namespace {

constexpr double kPiD = 3.14159265358979323846;
using V3 = ModelerEntity::V3;

thread_local bool t_solids = true; // false: só a planta (prévia das alças)

QString num(double v, int decimals) { return QString::number(v, 'f', decimals); }
double cm(const QJsonValue& v) { return v.toDouble() / 100.0; }

struct Dir
{
    double x = 1, y = 0;
    static Dir of(double angle) { return {std::cos(angle), std::sin(angle)}; }
    Dir left() const { return {-y, x}; }
    Dir neg() const { return {-x, -y}; }
};

// Referencial local de uma boca: origem na ponta do tubo (cota da geratriz inferior interna),
// o = para fora do bueiro, n = à esquerda de o, z = para cima.
struct Frame
{
    V3 origin;
    Dir o, n;
    V3 at(double oo, double nn, double zz) const
    {
        return {origin.x + o.x * oo + n.x * nn, origin.y + o.y * oo + n.y * nn, origin.z + zz};
    }
    WorldPoint plan(double oo, double nn) const { return {origin.x + o.x * oo + n.x * nn, origin.y + o.y * oo + n.y * nn}; }
    V3 vec(double oo, double nn, double zz) const { return {o.x * oo + n.x * nn, o.y * oo + n.y * nn, zz}; }
};

// Uma peça: o contorno em planta e o sólido.
struct Piece
{
    std::vector<WorldPoint> plan;
    std::shared_ptr<ModelerEntity> solid;
    QString layer;
};

QJsonObject findIn(const QJsonObject& dados, const QString& adaptavel)
{
    for (auto it = dados.begin(); it != dados.end(); ++it) {
        QJsonObject o = it.value().toObject();
        if (o.value(QStringLiteral("adaptavel_em")).toString().compare(adaptavel, Qt::CaseInsensitive) == 0) {
            o.insert(QStringLiteral("_code"), it.key());
            return o;
        }
    }
    return {};
}

// Caixa (prisma vertical) num referencial: o de o0 a o1, n de n0 a n1, z de z0 a z1.
Piece boxPiece(const Frame& f, double o0, double o1, double n0, double n1, double z0, double z1, const QString& layer,
               const std::vector<solid3d::CutCylinder>& cuts = {})
{
    Piece p;
    p.layer = layer;
    p.plan = {f.plan(o0, n0), f.plan(o1, n0), f.plan(o1, n1), f.plan(o0, n1)};
    std::vector<V3> base = {f.at(o0, n0, z0), f.at(o1, n0, z0), f.at(o1, n1, z0), f.at(o0, n1, z0)};
    if (t_solids)
        p.solid = solid3d::prism(base, {0, 0, z1 - z0}, cuts);
    return p;
}

// Ala: perfil lateral (s ao longo da ala: 0..len; altura h no começo e e no fim) com espessura t,
// começando em (o, n) e indo na direção w (no plano); a espessura vai para o lado "side" de w.
Piece wingPiece(const Frame& f, double o, double n, double wo, double wn, double len, double h, double e, double t, double side,
                const QString& layer)
{
    const double L = std::hypot(wo, wn);
    wo /= L;
    wn /= L;
    const double to = -wn * side, tn = wo * side; // normal da ala
    Piece p;
    p.layer = layer;
    p.plan = {f.plan(o, n), f.plan(o + wo * len, n + wn * len), f.plan(o + wo * len + to * t, n + wn * len + tn * t),
              f.plan(o + to * t, n + tn * t)};
    std::vector<V3> sideProfile = {f.at(o, n, 0), f.at(o + wo * len, n + wn * len, 0), f.at(o + wo * len, n + wn * len, e), f.at(o, n, h)};
    if (t_solids)
        p.solid = solid3d::prism(sideProfile, f.vec(to * t, tn * t, 0));
    return p;
}

// Laje (soleira, dente) de contorno qualquer em planta (pontos o,n), de z0 a z1.
Piece slabPiece(const Frame& f, const std::vector<std::pair<double, double>>& on, double z0, double z1, const QString& layer)
{
    Piece p;
    p.layer = layer;
    std::vector<V3> base;
    for (const auto& [oo, nn] : on) {
        p.plan.push_back(f.plan(oo, nn));
        base.push_back(f.at(oo, nn, z0));
    }
    if (t_solids)
        p.solid = solid3d::prism(base, {0, 0, z1 - z0});
    return p;
}

double val(const QJsonObject& d, const char* k) { return cm(d.value(QLatin1String(k))); }

// Faces externas dos tubos de fora no plano da testa (o = 0), em n: a ala nunca entra na abertura
// dos tubos (na esconsa, o furo na testa é mais largo: raio / cos).
void pipeEdges(const Frame& f, const std::vector<solid3d::CutCylinder>& cuts, double& left, double& right)
{
    left = -1e9;
    right = 1e9;
    for (const solid3d::CutCylinder& cc : cuts) {
        const double dx = cc.b.x - cc.a.x, dy = cc.b.y - cc.a.y, dl = std::hypot(dx, dy);
        if (dl < 1e-9)
            continue;
        const double dO = (dx * f.o.x + dy * f.o.y) / dl, dN = (dx * f.n.x + dy * f.n.y) / dl;
        if (std::abs(dO) < 1e-6)
            continue;
        const double ao = (cc.a.x - f.origin.x) * f.o.x + (cc.a.y - f.origin.y) * f.o.y;
        const double an = (cc.a.x - f.origin.x) * f.n.x + (cc.a.y - f.origin.y) * f.n.y;
        const double nAt = an + dN * (-ao / dO), half = cc.radius / std::abs(dO);
        left = std::max(left, nAt + half);
        right = std::min(right, nAt - half);
    }
}

// Boca de alas retas (BNAR, desenho 6.4): testa, duas alas, soleira e dente.
void bnar(const Frame& f, const QJsonObject& d, const std::vector<solid3d::CutCylinder>& cuts, std::vector<Piece>& out)
{
    const double a = val(d, "a"), b = val(d, "b"), c = val(d, "c"), e = val(d, "e"), fw = val(d, "f"), h = val(d, "h"),
                 k = val(d, "k"), m = val(d, "m"), n = val(d, "n"), p = val(d, "p"), L = val(d, "L");
    out.push_back(boxPiece(f, -b, 0, -a / 2, a / 2, 0, h, kLayerHead, cuts));                     // testa
    // Alas rentes à borda da testa, mas nunca dentro da abertura dos tubos de fora.
    double pl = 0, pr = 0;
    pipeEdges(f, cuts, pl, pr);
    const double wl = std::max(a / 2, pl + fw), wr = std::min(-a / 2, pr - fw);
    out.push_back(wingPiece(f, 0, wl, 1, 0, c, h, e, fw, -1, kLayerHead));                         // ala esquerda
    out.push_back(wingPiece(f, 0, wr, 1, 0, c, h, e, fw, 1, kLayerHead));                          // ala direita
    const double hw = std::max(L / 2, std::max(wl, -wr) + k);
    out.push_back(boxPiece(f, -b, c + k, -hw, hw, -p, 0, kLayerHead));                             // soleira
    if (m > 0 && n > 0)
        out.push_back(boxPiece(f, c + k - m, c + k, -hw, hw, -p - n, -p, kLayerHead));            // dente
}

// Boca de alas abertas (BNAA, desenho 6.5) e esconsa (BEAA, 6.6 a 6.8), como na planta do álbum:
// a face interna de cada ala nasce na testa a d1/d2 da borda e chega ao fim (c) afastada x / y
// para fora; a espessura f fica do lado de fora e a soleira (largura L) vai até c + k.
// swap: a ala maior (x) vai para a direita (o tubo sai desviado para a direita da testa).
void bnaa(const Frame& f, const QJsonObject& d, const std::vector<solid3d::CutCylinder>& cuts, std::vector<Piece>& out, bool swap,
          WorldPoint* apronEnd = nullptr)
{
    const double a = val(d, "a"), b = val(d, "b"), c = val(d, "c"), e = val(d, "e"), fw = val(d, "f"), h = val(d, "h"),
                 k = val(d, "k"), m = val(d, "m"), n = val(d, "n"), p = val(d, "p"), L = val(d, "L");
    double x = val(d, "x"), y = val(d, "y");
    double d1 = val(d, "d1") > 0 ? val(d, "d1") : val(d, "d"), d2 = val(d, "d2") > 0 ? val(d, "d2") : d1;
    if (swap) {
        std::swap(x, y);
        std::swap(d1, d2);
    }
    out.push_back(boxPiece(f, -b, 0, -a / 2, a / 2, 0, h, kLayerHead, cuts)); // testa
    // Ala esquerda (n > 0): de (0, a/2 - d1) até (c, a/2 - d1 + x); direita espelhada com d2 e y.
    double pipeLeft = 0, pipeRight = 0;
    pipeEdges(f, cuts, pipeLeft, pipeRight);
    const double nl0 = std::max(a / 2 - d1, pipeLeft), nr0 = std::min(-(a / 2 - d2), pipeRight);
    const double lenL = std::hypot(c, x), lenR = std::hypot(c, y);
    out.push_back(wingPiece(f, 0, nl0, c, x, lenL, h, e, fw, 1, kLayerHead));
    out.push_back(wingPiece(f, 0, nr0, c, -y, lenR, h, e, fw, -1, kLayerHead));
    // Pontas externas das alas (a espessura vai para fora, perpendicular à ala).
    const double nlOut = nl0 + x + fw * c / std::max(lenL, 1e-9), nrOut = nr0 - y - fw * c / std::max(lenR, 1e-9);
    // Soleira: largura L do álbum, centrada entre as pontas; nunca mais estreita que as alas.
    const double extra = std::max(0.0, (L - (nlOut - nrOut)) / 2);
    const double nl = std::max(nlOut + extra, a / 2 + k), nr = std::min(nrOut - extra, -a / 2 - k);
    const double end = c + k;
    // Borda da soleira de um lado (s = +1 esquerda, -1 direita): reta da testa ao fim, ou, quando a ala
    // abre mais que essa reta, rente à face externa da ala (como na planta do álbum).
    auto edge = [&](double sgn, double n0, double open, double len, double nEnd) {
        std::vector<std::pair<double, double>> pts{{0, sgn * (a / 2 + k)}};
        const double so = c / std::max(len, 1e-9), sn = open / std::max(len, 1e-9);         // direção da ala (o, |n|)
        const double tipO = c - fw * sn, tipN = std::abs(n0) + open + fw * so;              // ponta externa
        const double baseN = std::abs(n0) + fw * so, baseO = -fw * sn;                     // início da face externa
        const double lineAtTip = (a / 2 + k) + (nEnd - (a / 2 + k)) * tipO / end;
        if (tipN > lineAtTip - 1e-9 && open > 1e-9) {
            // Onde a face externa da ala cruza a largura da testa (a/2 + k).
            const double t = std::clamp(((a / 2 + k) - baseN) / (tipN - baseN), 0.0, 1.0);
            pts.push_back({std::max(0.0, baseO + (tipO - baseO) * t), sgn * (a / 2 + k)});
            pts.push_back({tipO, sgn * tipN});
        }
        // Faixa do fim com a largura toda, onde fica o dente (m).
        const double oFull = end - std::max(m, k);
        if (pts.size() > 1 && pts.back().first > oFull)
            pts.pop_back(); // a ponta da ala fica dentro da faixa do fim
        pts.push_back({oFull, sgn * nEnd});
        pts.push_back({end, sgn * nEnd});
        return pts;
    };
    std::vector<std::pair<double, double>> apron{{-b, -a / 2 - k}, {-b, a / 2 + k}};
    for (const auto& q : edge(1, nl0, x, lenL, nl))
        apron.push_back(q);
    auto right = edge(-1, nr0, y, lenR, -nr);
    std::reverse(right.begin(), right.end());
    for (const auto& q : right)
        apron.push_back(q);
    out.push_back(slabPiece(f, apron, -p, 0, kLayerHead));
    if (m > 0 && n > 0)
        out.push_back(slabPiece(f, {{end - m, nl}, {end - m, nr}, {end, nr}, {end, nl}}, -p - n, -p, kLayerHead));
    if (apronEnd)
        *apronEnd = f.plan(end, (nl + nr) / 2); // meio do fim da soleira: onde encaixa o dissipador
}

// Boca normal com alas abertas a 30° para bueiros celulares (BNAA 12 a 41, desenhos 7.99 a 7.114):
// viga superior (b x 50 cm) sobre a abertura, alas com altura h na testa caindo até o fim (c),
// laje de fundo (g) entre as alas e vigas de fundação de 20 cm com 80 cm de altura na testa e no fim.
void bnaaBox(const Frame& f, const QJsonObject& d, std::vector<Piece>& out)
{
    const double a = val(d, "a"), b = val(d, "b"), c = val(d, "c"), dd = val(d, "d"), e = val(d, "e"), g = val(d, "g"),
                 h = val(d, "h"), L = val(d, "L");
    const double depth = b + c;                                   // da testa até o fim das alas
    const double t30 = std::tan(30.0 * kPiD / 180.0);
    out.push_back(boxPiece(f, 0, b, -a / 2, a / 2, h - 0.50, h, kLayerHead));     // viga superior
    const double wl = depth / std::cos(30.0 * kPiD / 180.0);
    const double co = std::cos(30.0 * kPiD / 180.0), sn = std::sin(30.0 * kPiD / 180.0);
    out.push_back(wingPiece(f, 0, a / 2, co, sn, wl, h, 0.05, e, 1, kLayerHead));   // ala esquerda (abre para fora)
    out.push_back(wingPiece(f, 0, -a / 2, co, -sn, wl, h, 0.05, e, -1, kLayerHead)); // ala direita
    // Laje de fundo: da testa (largura d) abrindo com as alas até o fim (largura L), com a faixa de 20 cm.
    // A borda acompanha a face externa das alas (espessura e), para a ala nunca sair da laje.
    const double n0 = std::max(dd / 2, a / 2 + e / std::cos(30.0 * kPiD / 180.0));
    const double nEnd = std::max(n0 + depth * t30, L / 2 - 0.32);
    const double half = std::max(L / 2, nEnd);
    out.push_back(slabPiece(f, {{0, n0}, {depth, nEnd}, {depth, half}, {depth + 0.20, half}, {depth + 0.20, -half},
                                {depth, -half}, {depth, -nEnd}, {0, -n0}},
                            -g, 0, kLayerHead));
    out.push_back(boxPiece(f, 0, 0.20, -dd / 2, dd / 2, -0.80, -g, kLayerHead));                // viga de fundação na testa
    out.push_back(boxPiece(f, depth, depth + 0.20, -L / 2, L / 2, -0.80, -g, kLayerHead));      // viga de fundação no fim
}

} // namespace

// DEB do álbum para o bueiro ("Adaptável em: BTTC 100"); nulo quando não há (celulares).
const surfdrain::Device* dissipatorFor(const Culvert& c)
{
    if (c.isBox())
        return nullptr;
    const QString key = QStringLiteral("Adaptável em: %1 %2.").arg(c.family()).arg(c.dn);
    for (const surfdrain::Device& d : surfdrain::catalog())
        if (d.family == QLatin1String("DEB") && d.note.contains(key))
            return &d;
    return nullptr;
}

namespace {
std::shared_ptr<CivilEntity> civilOf(const QString& file, const QString& name)
{
    auto c = std::make_shared<CivilEntity>();
    c->kind = CivilEntity::Kind::Culvert;
    c->name = name;
    c->file = file;
    c->props.layer = kLayer;
    c->xinfo = landxml::tag(file) + QLatin1Char('|') + name;
    return c;
}

QString headLabel(const QString& kind)
{
    if (kind == QLatin1String("BNAR"))
        return QCoreApplication::translate("drainage", "BNAR (straight wings)");
    if (kind == QLatin1String("BNAA"))
        return QCoreApplication::translate("drainage", "BNAA (flared wings)");
    if (kind == QLatin1String("BEAA"))
        return QCoreApplication::translate("drainage", "BEAA (skewed, flared wings)");
    return QCoreApplication::translate("drainage", "none");
}

QString beddingLabel(const QString& b) { return b == QLatin1String("granular") ? QCoreApplication::translate("drainage", "Granular (crushed stone 1 or sand)") : QCoreApplication::translate("drainage", "Concrete fck 20 MPa"); }
QString buildLabel(const QString& b) { return b == QLatin1String("cast") ? QCoreApplication::translate("drainage", "Cast in place") : QCoreApplication::translate("drainage", "Precast (box sections)"); }
QString classRoman(int c) { return c >= 3 ? QStringLiteral("III") : c == 2 ? QStringLiteral("II") : QStringLiteral("I"); }
QString upstreamLabel(const QString& u) { return u == QLatin1String("right") ? QCoreApplication::translate("drainage", "Right of the alignment") : QCoreApplication::translate("drainage", "Left of the alignment"); }
QString installLabel(const QString& s) { return s == QLatin1String("trench") ? QCoreApplication::translate("drainage", "Trench") : QCoreApplication::translate("drainage", "Embankment"); }

} // namespace

// ---------------------------------------------------------------- Catálogo

const QJsonObject& catalog()
{
    static const QJsonObject cat = [] {
        QFile f(QStringLiteral(":/drainage/dnit_ipr736_oac.json"));
        if (!f.open(QIODevice::ReadOnly))
            return QJsonObject();
        return QJsonDocument::fromJson(f.readAll()).object();
    }();
    return cat;
}

double outerDiameter(int dn)
{
    const double de = cm(catalog().value(QStringLiteral("tubos_concreto")).toObject().value(QStringLiteral("DE_PA4_derivado_cm")).toObject().value(QString::number(dn)));
    return de > 0 ? de : dn / 100.0 * 1.25;
}

double wallThickness(int dn) { return (outerDiameter(dn) - dn / 100.0) / 2.0; }

double lineSpacing(int dn) { return outerDiameter(dn) + 0.30; }

std::vector<int> diameters(int lines)
{
    if (lines >= 3)
        return {100, 120, 150};
    if (lines == 2)
        return {80, 100, 120, 150};
    return {60, 80, 100, 120, 150};
}

// ---------------------------------------------------------------- Bueiro

QString Culvert::family() const
{
    if (isBox())
        return lines >= 3 ? QStringLiteral("BTCC") : lines == 2 ? QStringLiteral("BDCC") : QStringLiteral("BSCC");
    return lines >= 3 ? QStringLiteral("BTTC") : lines == 2 ? QStringLiteral("BDTC") : QStringLiteral("BSTC");
}

QString Culvert::section() const
{
    return isBox() ? QStringLiteral("%1x%2").arg(width).arg(height) : QString::number(dn);
}

double Culvert::rise() const { return isBox() ? height / 100.0 : dn / 100.0; }

double Culvert::span() const { return isBox() ? width / 100.0 : dn / 100.0; }

double Culvert::outerRise() const
{
    if (!isBox())
        return outerDiameter(dn);
    const Check k = check(*this);
    const double e = k.slab > 0 ? k.slab : cm(boxRow(*this, 1).value(QStringLiteral("e")));
    return rise() + 2 * e;
}

// ---------------------------------------------------------------- Celulares (Emenda 4)

namespace {
QJsonObject boxTable(const QString& family, const QString& build)
{
    return catalog().value(QStringLiteral("bueiros_celulares")).toObject().value(family).toObject()
        .value(build == QLatin1String("cast") ? QStringLiteral("in_loco") : QStringLiteral("pre_moldado")).toObject()
        .value(QStringLiteral("tabela")).toObject();
}
} // namespace

std::vector<QString> boxSections(int lines, const QString& build)
{
    Culvert c;
    c.shape = QStringLiteral("box");
    c.lines = lines;
    const QJsonObject t = boxTable(c.family(), build);
    std::vector<QString> out;
    for (const QJsonValue& v : catalog().value(QStringLiteral("bueiros_celulares")).toObject().value(QStringLiteral("secoes_LxH_cm")).toArray())
        if (t.contains(v.toString()))
            out.push_back(v.toString());
    return out;
}

QJsonObject boxRow(const Culvert& c, int fillType)
{
    const QJsonObject sec = boxTable(c.family(), c.build).value(c.section()).toObject();
    return sec.value(QString::number(std::clamp(fillType, 1, 7))).toObject();
}

int boxFillType(double fill)
{
    const QJsonObject tipos = catalog().value(QStringLiteral("bueiros_celulares")).toObject().value(QStringLiteral("tipos_aterro_m")).toObject();
    if (fill < 0.5 - 1e-9)
        return 0;
    for (int t = 1; t <= 7; ++t) {
        const QJsonArray r = tipos.value(QString::number(t)).toArray();
        if (r.size() == 2 && fill <= r[1].toDouble() + 1e-9)
            return t;
    }
    return 8;
}

double Culvert::direction() const { return axisDirection - kPiD / 2 + skew * kPiD / 180.0; }

WorldPoint Culvert::leftEnd() const
{
    const Dir u = Dir::of(direction());
    return {axis.x - u.x * lengthLeft, axis.y - u.y * lengthLeft};
}

WorldPoint Culvert::rightEnd() const
{
    const Dir u = Dir::of(direction());
    return {axis.x + u.x * lengthRight, axis.y + u.y * lengthRight};
}

double Culvert::slope() const { return length() > 0 ? std::abs(invertLeft - invertRight) / length() : 0.0; }

double Culvert::invertAtAxis() const
{
    return length() > 0 ? invertLeft + (invertRight - invertLeft) * lengthLeft / length() : invertLeft;
}

QString Check::status() const
{
    if (!hasGrade)
        return QCoreApplication::translate("drainage", "No grade");
    return ok ? QCoreApplication::translate("drainage", "Meets") : QCoreApplication::translate("drainage", "Does not meet");
}

namespace {
Check checkBox(const Culvert& c)
{
    Check r;
    r.minCover = catalog().value(QStringLiteral("bueiros_celulares")).toObject().value(QStringLiteral("premissas")).toObject()
                     .value(QStringLiteral("aterro_min_m")).toDouble(0.5);
    const std::vector<QString> secs = boxSections(c.lines, c.build);
    if (std::find(secs.begin(), secs.end(), c.section()) == secs.end())
        r.notes << QCoreApplication::translate("drainage", "%1 is not in the DNIT album (IPR-736): use one of the listed sections.").arg(c.code());
    if (std::abs(c.skew) > 1e-6 && (!c.inletHead.isEmpty() || !c.outletHead.isEmpty()))
        r.notes << QCoreApplication::translate("drainage", "Skewed box culvert: the album has only normal headwalls (BNAA) for box culverts; adapt the wings to the skew.");
    r.hasGrade = std::isfinite(c.gradeZ);
    // Espessura do tipo 1 para começar; o tipo depende do aterro, que depende da espessura.
    r.slab = cm(boxRow(c, 1).value(QStringLiteral("e")));
    if (!r.hasGrade) {
        r.notes << QCoreApplication::translate("drainage", "The alignment has no design profile (grade): the cover was not checked.");
        return r;
    }
    for (int it = 0; it < 4; ++it) {
        r.fill = c.gradeZ - (c.invertAtAxis() + c.rise() + r.slab);
        r.fillType = boxFillType(r.fill);
        const double e = cm(boxRow(c, std::clamp(r.fillType, 1, 7)).value(QStringLiteral("e")));
        if (e <= 0 || std::abs(e - r.slab) < 1e-9)
            break;
        r.slab = e;
    }
    if (r.fillType == 0) {
        r.raise = r.minCover - r.fill;
        r.ok = false;
        r.notes.prepend(QCoreApplication::translate("drainage", "Fill %1 m is less than the minimum fill %2 m of the box culverts: raise the grade %3 m or lower the culvert.")
                            .arg(num(r.fill, 2), num(r.minCover, 2), num(r.raise, 2)));
        r.fillType = 1;
        return r;
    }
    if (r.fillType > 7) {
        r.ok = false;
        r.fillType = 7;
        r.notes.prepend(QCoreApplication::translate("drainage", "Fill %1 m is above the album (15 m): special structural design.").arg(num(r.fill, 2)));
        return r;
    }
    if (boxRow(c, r.fillType).isEmpty()) {
        r.ok = false;
        r.notes << QCoreApplication::translate("drainage", "No box section in the table for this case.");
        return r;
    }
    r.ok = true;
    return r;
}
} // namespace

namespace {
void flowNotes(const Culvert& c, Check& r)
{
    if (c.inletInvert() < c.outletInvert() - 1e-6)
        r.notes << QCoreApplication::translate("drainage", "The inverts are against the flow: the upstream end (inlet) is lower than the outlet.");
}
} // namespace

Check check(const Culvert& c)
{
    if (c.isBox()) {
        Check r = checkBox(c);
        flowNotes(c, r);
        return r;
    }
    Check r;
    flowNotes(c, r);
    const QJsonObject tubos = catalog().value(QStringLiteral("tubos_concreto")).toObject();
    const std::vector<int> dns = diameters(c.lines);
    if (std::find(dns.begin(), dns.end(), c.dn) == dns.end())
        r.notes << QCoreApplication::translate("drainage", "%1 is not in the DNIT album (IPR-736): use one of the listed diameters.").arg(c.code());
    if (c.slope() > 0.04) {
        if (c.bedding == QLatin1String("granular"))
            r.notes << QCoreApplication::translate("drainage", "Slope above 4%: granular bedding is only for slopes under 4% (drawing 6.1 b). Use concrete bedding.");
        else
            r.notes << QCoreApplication::translate("drainage", "Slope above 4%: concrete teeth every 5 m (drawing 6.1 a).");
    }
    if (std::abs(c.skew) > 1e-6
        && (c.inletHead == QLatin1String("BNAR") || c.inletHead == QLatin1String("BNAA") || c.outletHead == QLatin1String("BNAR")
            || c.outletHead == QLatin1String("BNAA")))
        r.notes << QCoreApplication::translate("drainage", "Skewed culvert with normal headwall: the skewed headwall (BEAA) fits the road better.");
    r.hasGrade = std::isfinite(c.gradeZ);
    if (!r.hasGrade) {
        r.notes << QCoreApplication::translate("drainage", "The alignment has no design profile (grade): the cover was not checked.");
        return r;
    }
    const double top = c.invertAtAxis() + c.dn / 100.0 + wallThickness(c.dn);
    r.fill = c.gradeZ - top;
    // Classe do tubo (desenho 6.2): assentamento, solo, berço e altura de aterro.
    const QString cond = c.install == QLatin1String("trench") ? QStringLiteral("vala_talude_vertical") : QStringLiteral("aterro");
    const QString soil = c.soil >= 21 ? QStringLiteral("gamma<=21") : QStringLiteral("gamma<=19");
    const QJsonArray heights = tubos.value(QStringLiteral("alturas_aterro_m")).toArray();
    QJsonArray classes;
    for (const QJsonValue& v : tubos.value(QStringLiteral("tabela_classes")).toArray()) {
        const QJsonObject o = v.toObject();
        if (o.value(QStringLiteral("assentamento")).toString() == cond && o.value(QStringLiteral("solo")).toString() == soil
            && o.value(QStringLiteral("DN")).toInt() == c.dn)
            classes = o.value(c.bedding == QLatin1String("granular") ? QStringLiteral("berco_granular") : QStringLiteral("berco_concreto")).toArray();
    }
    if (classes.isEmpty() || heights.isEmpty()) {
        r.notes << QCoreApplication::translate("drainage", "No pipe class in the table for this case.");
        return r;
    }
    if (r.fill < r.minCover - 1e-9) {
        r.raise = r.minCover - r.fill;
        r.pipeClass = classes.first().toString();
        r.ok = false;
        r.notes.prepend(QCoreApplication::translate("drainage", "Fill %1 m is less than the minimum cover %2 m: raise the grade %3 m or lower the culvert.")
                            .arg(num(r.fill, 2), num(r.minCover, 2), num(r.raise, 2)));
        return r;
    }
    int idx = -1;
    for (int i = 0; i < heights.size(); ++i)
        if (heights[i].toDouble() >= r.fill - 1e-9) {
            idx = i;
            break;
        }
    if (idx < 0) {
        r.ok = false;
        r.notes.prepend(QCoreApplication::translate("drainage", "Fill %1 m is above the table (%2 m): special structural design.")
                            .arg(num(r.fill, 2), num(heights.last().toDouble(), 2)));
        return r;
    }
    r.pipeClass = classes[idx].toString();
    r.ok = true;
    if (r.pipeClass == QLatin1String("ESP"))
        r.notes << QCoreApplication::translate("drainage", "Special class pipe (ESP) for this fill: ask the manufacturer for the design.");
    return r;
}

Head headFor(const Culvert& c, const QString& kind)
{
    Head h;
    if (kind.isEmpty())
        return h;
    if (c.isBox()) {
        // O álbum só tem a boca normal de alas abertas (BNAA 12 a 41) para os celulares.
        const QJsonObject d = findIn(catalog().value(QStringLiteral("bocas_celulares")).toObject().value(QStringLiteral("BNAA")).toObject()
                                         .value(QStringLiteral("dados")).toObject(), c.code());
        if (d.isEmpty())
            return h;
        h.code = d.value(QStringLiteral("_code")).toString();
        h.family = QStringLiteral("BNAA_BOX");
        h.dims = d;
        return h;
    }
    const QJsonObject bocas = catalog().value(QStringLiteral("bocas_tubulares")).toObject();
    QString fam = kind;
    if (kind == QLatin1String("BEAA")) {
        const double s = std::abs(c.skew);
        fam = s < 7.5 ? QStringLiteral("BNAA") : s < 22.5 ? QStringLiteral("BEAA_15") : s < 37.5 ? QStringLiteral("BEAA_30") : QStringLiteral("BEAA_45");
    }
    const QJsonObject d = findIn(bocas.value(fam).toObject().value(QStringLiteral("dados")).toObject(), c.code());
    if (d.isEmpty())
        return h;
    h.code = d.value(QStringLiteral("_code")).toString();
    h.family = fam;
    h.dims = d;
    return h;
}

// ---------------------------------------------------------------- Item no desenho

QString fileName(const Culvert& c)
{
    QString n = c.name;
    for (QChar& ch : n)
        if (QStringLiteral("\\/:*?\"<>|").contains(ch))
            ch = QLatin1Char('_');
    return QStringLiteral("Culvert - %1.xml").arg(n);
}

QByteArray toXml(const Culvert& c)
{
    QDomDocument doc;
    doc.appendChild(doc.createProcessingInstruction(QStringLiteral("xml"), QStringLiteral("version=\"1.0\" encoding=\"UTF-8\"")));
    QDomElement root = doc.createElement(QStringLiteral("LandXML"));
    root.setAttribute(QStringLiteral("xmlns"), QStringLiteral("http://www.landxml.org/schema/LandXML-1.2"));
    root.setAttribute(QStringLiteral("version"), QStringLiteral("1.2"));
    doc.appendChild(root);
    QDomElement units = doc.createElement(QStringLiteral("Units"));
    QDomElement metric = doc.createElement(QStringLiteral("Metric"));
    metric.setAttribute(QStringLiteral("linearUnit"), QStringLiteral("meter"));
    metric.setAttribute(QStringLiteral("diameterUnit"), QStringLiteral("centimeter"));
    units.appendChild(metric);
    root.appendChild(units);
    QDomElement col = doc.createElement(kCollection);
    col.setAttribute(QStringLiteral("name"), c.name);
    col.setAttribute(QStringLiteral("source"), QStringLiteral("DNIT IPR-736"));
    root.appendChild(col);
    QDomElement e = doc.createElement(c.isBox() ? QStringLiteral("BoxCulvert") : QStringLiteral("PipeCulvert"));
    auto set = [&](const char* k, const QString& v) { e.setAttribute(QLatin1String(k), v); };
    auto setD = [&](const char* k, double v) { e.setAttribute(QLatin1String(k), QString::number(v, 'g', 15)); };
    set("name", c.name);
    e.setAttribute(QStringLiteral("lines"), c.lines);
    if (c.isBox()) {
        e.setAttribute(QStringLiteral("width"), c.width);
        e.setAttribute(QStringLiteral("height"), c.height);
        set("build", c.build);
    } else {
        e.setAttribute(QStringLiteral("dn"), c.dn);
    }
    set("bedding", c.bedding);
    if (c.dissipator)
        set("dissipator", QStringLiteral("DEB"));
    set("install", c.install);
    e.setAttribute(QStringLiteral("soil"), c.soil);
    set("upstream", c.upstream);
    set("inletHead", c.inletHead);
    set("outletHead", c.outletHead);
    set("alignment", c.alignment);
    set("alignmentFile", c.alignmentFile);
    set("surfaceFile", c.surfaceFile);
    if (!c.roadSurfaceFile.isEmpty())
        set("roadSurfaceFile", c.roadSurfaceFile);
    setD("station", c.station);
    setD("skew", c.skew);
    setD("lengthLeft", c.lengthLeft);
    setD("lengthRight", c.lengthRight);
    setD("invertLeft", c.invertLeft);
    setD("invertRight", c.invertRight);
    setD("axisX", c.axis.x);
    setD("axisY", c.axis.y);
    setD("axisDirection", c.axisDirection);
    if (std::isfinite(c.gradeZ))
        setD("gradeZ", c.gradeZ);
    if (c.flowDesign > 0)
        setD("flowDesign", c.flowDesign);
    if (c.flowCheck > 0)
        setD("flowCheck", c.flowCheck);
    e.setAttribute(QStringLiteral("roadClassWeight"), c.roadClassWeight);
    e.setAttribute(QStringLiteral("occupation"), c.occupation);
    setD("manningN", c.manningN);
    col.appendChild(e);
    const QByteArray out = doc.toByteArray(1);
    return c.style.isEmpty() ? out : civilstyle::withObjectStyle(out, {c.style, {}});
}

bool isDrainage(const QByteArray& xml) { return xml.contains("<" + kCollection.toLatin1()); }

bool fromXml(const QByteArray& xml, Culvert& c)
{
    QDomDocument doc;
    if (!doc.setContent(xml))
        return false;
    const QDomElement col = doc.documentElement().firstChildElement(kCollection);
    QDomElement e = col.firstChildElement(QStringLiteral("PipeCulvert"));
    const bool box = e.isNull();
    if (box)
        e = col.firstChildElement(QStringLiteral("BoxCulvert"));
    if (e.isNull())
        return false;
    auto d = [&](const char* k, double def = 0.0) {
        bool ok = false;
        const double v = e.attribute(QLatin1String(k)).toDouble(&ok);
        return ok ? v : def;
    };
    c = Culvert();
    c.name = e.attribute(QStringLiteral("name"));
    c.lines = std::clamp(e.attribute(QStringLiteral("lines"), QStringLiteral("1")).toInt(), 1, 3);
    c.shape = box ? QStringLiteral("box") : QStringLiteral("pipe");
    c.dn = e.attribute(QStringLiteral("dn"), QStringLiteral("100")).toInt();
    c.width = e.attribute(QStringLiteral("width"), QStringLiteral("200")).toInt();
    c.height = e.attribute(QStringLiteral("height"), QStringLiteral("200")).toInt();
    c.build = e.attribute(QStringLiteral("build"), c.build);
    c.bedding = e.attribute(QStringLiteral("bedding"), c.bedding);
    c.dissipator = e.attribute(QStringLiteral("dissipator")) == QLatin1String("DEB");
    c.install = e.attribute(QStringLiteral("install"), c.install);
    c.soil = e.attribute(QStringLiteral("soil"), QStringLiteral("19")).toInt();
    c.inletHead = e.attribute(QStringLiteral("inletHead"));
    c.outletHead = e.attribute(QStringLiteral("outletHead"));
    c.alignment = e.attribute(QStringLiteral("alignment"));
    c.alignmentFile = e.attribute(QStringLiteral("alignmentFile"));
    c.surfaceFile = e.attribute(QStringLiteral("surfaceFile"));
    c.roadSurfaceFile = e.attribute(QStringLiteral("roadSurfaceFile"));
    c.station = d("station");
    c.skew = d("skew");
    c.style = civilstyle::objectStyle(xml).style;
    c.lengthLeft = d("lengthLeft", 10);
    c.lengthRight = d("lengthRight", 10);
    c.invertLeft = d("invertLeft");
    c.invertRight = d("invertRight");
    c.axis = {d("axisX"), d("axisY")};
    c.axisDirection = d("axisDirection");
    c.gradeZ = e.hasAttribute(QStringLiteral("gradeZ")) ? d("gradeZ") : std::numeric_limits<double>::quiet_NaN();
    c.flowDesign = d("flowDesign");
    c.flowCheck = d("flowCheck");
    c.roadClassWeight = e.attribute(QStringLiteral("roadClassWeight"), QStringLiteral("0")).toInt();
    c.occupation = std::clamp(e.attribute(QStringLiteral("occupation"), QStringLiteral("0")).toInt(), 0, 2);
    c.manningN = d("manningN", 0.015);
    // Antes do campo: montante era a ponta mais alta.
    c.upstream = e.attribute(QStringLiteral("upstream"), c.invertLeft >= c.invertRight ? QStringLiteral("left") : QStringLiteral("right"));
    return true;
}

bool roadLevel(Culvert& c, const landxml::Tin* road)
{
    double z = 0;
    if (!road || c.roadSurfaceFile.isEmpty() || !road->elevation(c.axis.x, c.axis.y, z))
        return false;
    c.gradeZ = z;
    return true;
}

bool locate(Culvert& c, const landxml::Path& path, QString* error)
{
    WorldPoint p;
    double dir = 0;
    if (!path.at(c.station, p, dir)) {
        if (error)
            *error = QCoreApplication::translate("drainage", "Station %1 is outside the alignment %2 (stations %3 to %4).")
                         .arg(landxml::estaca(c.station), path.name, landxml::estaca(path.staStart), landxml::estaca(path.staEnd()));
        return false;
    }
    c.axis = p;
    c.axisDirection = dir;
    c.alignment = path.name;
    c.gradeZ = path.hasGrade() ? path.grade(c.station) : std::numeric_limits<double>::quiet_NaN();
    return true;
}

// ---------------------------------------------------------------- Objeto (planta, sólidos, propriedades)

std::vector<EntityPtr> entities(const QString& file, const QByteArray& xml, bool solids, const std::map<QString, QByteArray>* civil)
{
    std::vector<EntityPtr> out;
    Culvert c;
    if (!fromXml(xml, c) || c.length() <= 0)
        return out;
    struct SolidsFlag
    {
        bool old;
        explicit SolidsFlag(bool on) : old(t_solids) { t_solids = on; }
        ~SolidsFlag() { t_solids = old; }
    } flag(solids);
    auto obj = civilOf(file, c.name);
    obj->source = xml;
    const Dir u = Dir::of(c.direction()), nv = u.left();
    const WorldPoint L = c.leftEnd(), R = c.rightEnd();
    const double r = c.dn / 200.0, ro = outerDiameter(c.dn) / 2.0, e = wallThickness(c.dn);
    const double spacing = lineSpacing(c.dn);
    const double grad = c.length() > 0 ? (c.invertRight - c.invertLeft) / c.length() : 0.0; // dz por metro de L para R

    // Boca esconsa (BEAA): a testa fica paralela à rodovia, então cada tubo (e o berço) termina no
    // plano da testa, e não no corte reto da ponta. shift(off) = quanto a linha afastada "off" do eixo
    // anda ao longo do bueiro até a testa.
    const Dir road = Dir::of(c.axisDirection);
    auto cross = [](const Dir& a, const Dir& b) { return a.x * b.y - a.y * b.x; };
    auto skewedEnd = [&](bool left) {
        if (c.isBox())
            return false;
        const QString kind = left == c.leftIsInlet() ? c.inletHead : c.outletHead;
        return headFor(c, kind).family.startsWith(QLatin1String("BEAA")) && std::abs(cross(u, road)) > 1e-6
               && std::abs(cross(nv, road)) > 1e-9;
    };
    const bool skewL = skewedEnd(true), skewR = skewedEnd(false);
    auto shift = [&](double off) { return std::abs(cross(u, road)) > 1e-6 ? -off * cross(nv, road) / cross(u, road) : 0.0; };
    auto endL = [&](double off) { const double t = skewL ? shift(off) : 0.0; return WorldPoint{L.x + nv.x * off + u.x * t, L.y + nv.y * off + u.y * t}; };
    auto endR = [&](double off) { const double t = skewR ? shift(off) : 0.0; return WorldPoint{R.x + nv.x * off + u.x * t, R.y + nv.y * off + u.y * t}; };
    // Sólidos varridos de ponta reta: alonga as pontas esconsas e corta no plano da testa.
    const double reach = (skewL || skewR) ? std::abs(shift(1.0)) * (outerDiameter(c.dn) + c.lines * spacing + 1.0) + 0.5 : 0.0;
    auto trimSkew = [&](std::shared_ptr<ModelerEntity> s) -> std::shared_ptr<ModelerEntity> {
        for (int side = 0; side < 2 && s; ++side) {
            const bool left = side == 0;
            if (!(left ? skewL : skewR))
                continue;
            const WorldPoint end = left ? L : R;
            const Dir out = left ? road.left() : road.left().neg();
            // A normal para fora do bueiro (do lado da ponta).
            const Dir along = left ? u.neg() : u;
            const double sg = out.x * along.x + out.y * along.y >= 0 ? 1.0 : -1.0;
            auto parts = solid3d::slice(*s, V3{end.x, end.y, 0.0}, V3{out.x * sg, out.y * sg, 0.0}, 2);
            if (!parts.empty() && parts.front())
                s = parts.front();
        }
        return s;
    };

    // Eixo do bueiro (primeira parte: snap nas pontas e no meio).
    auto axisLine = std::make_shared<LineEntity>(L, R);
    axisLine->props.layer = kLayer;
    axisLine->elevation = c.invertLeft;
    obj->items.push_back(axisLine);

    std::vector<solid3d::CutCylinder> pipeCuts;
    const QJsonObject bercos = catalog().value(QStringLiteral("bercos")).toObject();
    const QString dnKey = QString::number(c.dn);
    const Check chk = check(c);
    double boxWidth = 0; // largura total do celular (m)
    if (c.isBox()) {
        // Celular: aduelas separadas (10 cm entre elas) ou células moldadas juntas, com mísulas.
        const double es = chk.slab > 0 ? chk.slab : 0.20, W = c.span(), Hc = c.rise();
        const QJsonObject row = boxRow(c, std::max(1, chk.fillType));
        const double mis = std::min(cm(row.value(QStringLiteral("misula"))), std::min(W, Hc) / 4);
        const bool cast = c.build == QLatin1String("cast");
        const double gap = cast ? 0.0 : cm(catalog().value(QStringLiteral("bueiros_celulares")).toObject().value(QStringLiteral("premissas")).toObject()
                                                .value(QStringLiteral("espacamento_aduelas_cm")));
        boxWidth = cast ? c.lines * W + (c.lines + 1) * es : c.lines * (W + 2 * es) + (c.lines - 1) * gap;
        auto at = [&](double nn, double zz) { return V3{L.x + nv.x * nn, L.y + nv.y * nn, c.invertLeft + zz}; };
        auto cell = [&](double center) {
            std::vector<V3> h;
            const double l = center - W / 2, r = center + W / 2;
            for (const auto& [nn, zz] : std::vector<std::pair<double, double>>{{l + mis, 0}, {r - mis, 0}, {r, mis}, {r, Hc - mis}, {r - mis, Hc}, {l + mis, Hc}, {l, Hc - mis}, {l, mis}})
                h.push_back(at(nn, zz));
            return h;
        };
        auto rect = [&](double n0, double n1) {
            return std::vector<V3>{at(n0, -es), at(n1, -es), at(n1, Hc + es), at(n0, Hc + es)};
        };
        const V3 sweepVec{R.x - L.x, R.y - L.y, c.invertRight - c.invertLeft};
        std::vector<double> centers;
        for (int k = 0; k < c.lines; ++k)
            centers.push_back(cast ? -boxWidth / 2 + es + W / 2 + k * (W + es) : -boxWidth / 2 + (W + 2 * es) / 2 + k * (W + 2 * es + gap));
        auto addSolid = [&](std::shared_ptr<ModelerEntity> s) {
            if (s && t_solids) {
                s->props.layer = kLayer;
                obj->model.push_back(s);
            }
        };
        if (!t_solids) {
        } else if (cast) {
            std::vector<std::vector<V3>> holes;
            for (double ctr : centers)
                holes.push_back(cell(ctr));
            addSolid(solid3d::prismWithHoles(rect(-boxWidth / 2, boxWidth / 2), holes, sweepVec));
        } else {
            for (double ctr : centers)
                addSolid(solid3d::prismWithHoles(rect(ctr - W / 2 - es, ctr + W / 2 + es), {cell(ctr)}, sweepVec));
        }
        // Planta: contorno externo de cada peça e as paredes internas tracejadas.
        auto planLine = [&](double nn, bool hidden) {
            auto ln = std::make_shared<LineEntity>(WorldPoint{L.x + nv.x * nn, L.y + nv.y * nn}, WorldPoint{R.x + nv.x * nn, R.y + nv.y * nn});
            ln->props.layer = kLayer;
            if (hidden)
                ln->props.linetype = QStringLiteral("HIDDEN");
            obj->items.push_back(ln);
        };
        if (cast) {
            planLine(-boxWidth / 2, false);
            planLine(boxWidth / 2, false);
        } else {
            for (double ctr : centers) {
                planLine(ctr - W / 2 - es, false);
                planLine(ctr + W / 2 + es, false);
            }
        }
        for (double ctr : centers) {
            planLine(ctr - W / 2, true);
            planLine(ctr + W / 2, true);
        }
    } else
    for (int k = 0; k < c.lines; ++k) {
        const double off = (k - (c.lines - 1) / 2.0) * spacing;
        const WorldPoint a{L.x + nv.x * off, L.y + nv.y * off}, b{R.x + nv.x * off, R.y + nv.y * off};
        // Planta: as duas geratrizes externas, terminando na testa (reta ou esconsa).
        for (double s : {-ro, ro}) {
            auto ln = std::make_shared<LineEntity>(endL(off + s), endR(off + s));
            ln->props.layer = kLayer;
            obj->items.push_back(ln);
        }
        const double eL = skewL ? reach : 0.0, eR = skewR ? reach : 0.0;
        const V3 a3{a.x - u.x * eL, a.y - u.y * eL, c.invertLeft + r - grad * eL}, b3{b.x + u.x * eR, b.y + u.y * eR, c.invertRight + r + grad * eR};
        if (auto t = t_solids ? trimSkew(solid3d::tube(a3, b3, r, ro)) : nullptr) {
            t->props.layer = kLayer;
            obj->model.push_back(t);
        }
        // Furo das testas: um pouco além das pontas.
        const double ext = 2.0 + reach;
        pipeCuts.push_back({{a.x - u.x * ext, a.y - u.y * ext, c.invertLeft + r - grad * ext},
                            {b.x + u.x * ext, b.y + u.y * ext, c.invertRight + r + grad * ext},
                            ro});
    }

    // Berço (desenhos 6.1 a e b): seção na ponta esquerda varrida até a direita (só tubulares).
    double ba = 0, bb = 0, bw = 0;
    const char* widthKey = c.lines >= 3 ? "g" : c.lines == 2 ? "f" : "d";
    if (c.bedding == QLatin1String("granular")) {
        const QJsonObject g = bercos.value(QStringLiteral("granular")).toObject();
        const QJsonObject at = g.value(QStringLiteral("aterro")).toObject().value(dnKey).toObject();
        ba = cm(at.value(QStringLiteral("a")));
        bb = cm(at.value(QStringLiteral("b")));
        const QJsonObject src = c.install == QLatin1String("trench") ? g.value(QStringLiteral("vala")).toObject().value(dnKey).toObject() : at;
        bw = cm(src.value(QLatin1String(widthKey)));
    } else {
        const QJsonObject t = bercos.value(QStringLiteral("concreto")).toObject().value(QStringLiteral("tabela")).toObject().value(dnKey).toObject();
        ba = cm(t.value(QStringLiteral("a")));
        bb = cm(t.value(QStringLiteral("b")));
        bw = cm(t.value(QLatin1String(widthKey)));
    }
    if (bw <= 0)
        bw = 2 * ro + 0.20 + (c.lines - 1) * spacing;
    if (ba <= 0)
        ba = 0.15;
    if (bb <= 0)
        bb = r;
    if (!c.isBox()) {
        const double eL = skewL ? reach : 0.0, eR = skewR ? reach : 0.0;
        const double zb = c.invertLeft - e - grad * eL; // geratriz inferior externa na ponta esquerda (alongada)
        std::vector<V3> sec;
        for (const auto& [nn, zz] : std::vector<std::pair<double, double>>{{-bw / 2, -ba}, {bw / 2, -ba}, {bw / 2, bb}, {-bw / 2, bb}})
            sec.push_back({L.x - u.x * eL + nv.x * nn, L.y - u.y * eL + nv.y * nn, zb + zz});
        const double run = c.length() + eL + eR;
        const V3 sweepVec{u.x * run, u.y * run, grad * run};
        if (auto s = t_solids ? trimSkew(solid3d::prism(sec, sweepVec, pipeCuts)) : nullptr) {
            s->props.layer = kLayerHead;
            obj->model.push_back(s);
        }
        auto outline = std::make_shared<PolylineEntity>(
            std::vector<WorldPoint>{endL(-bw / 2), endR(-bw / 2), endR(bw / 2), endL(bw / 2)}, true);
        outline->props.layer = kLayerHead;
        outline->props.linetype = QStringLiteral("HIDDEN");
        obj->items.push_back(outline);
    }

    // Bocas de montante e jusante.
    std::vector<Head> heads;
    for (int side = 0; side < 2; ++side) {
        const bool left = side == 0;
        const bool inlet = left == c.leftIsInlet();
        const QString kind = inlet ? c.inletHead : c.outletHead;
        const Head h = headFor(c, kind);
        if (h.code.isEmpty())
            continue;
        heads.push_back(h);
        Frame f;
        const WorldPoint end = left ? L : R;
        f.origin = {end.x, end.y, left ? c.invertLeft : c.invertRight};
        f.o = left ? u.neg() : u;
        if (h.family.startsWith(QLatin1String("BEAA")) && !c.isBox()) {
            // Esconsa: a testa fica paralela ao eixo da rodovia.
            const Dir out = left ? road.left() : road.left().neg();
            f.o = out;
        }
        f.n = f.o.left();
        // Na esconsa com caimento, os tubos de fora cruzam a testa em cotas diferentes: o piso fica na
        // geratriz inferior mais baixa, para nunca aparecer dentro de um tubo.
        if (!c.isBox())
            for (const solid3d::CutCylinder& cc : pipeCuts) {
                const double da = (cc.a.x - end.x) * f.o.x + (cc.a.y - end.y) * f.o.y;
                const double db = (cc.b.x - end.x) * f.o.x + (cc.b.y - end.y) * f.o.y;
                if (std::abs(db - da) < 1e-9)
                    continue;
                const double t = -da / (db - da);
                f.origin.z = std::min(f.origin.z, cc.a.z + t * (cc.b.z - cc.a.z) - r);
            }
        // Na esconsa, a ala maior fica do lado para onde o tubo sai desviado da testa.
        const Dir pipeOut = left ? u.neg() : u;
        const bool swap = f.o.x * pipeOut.y - f.o.y * pipeOut.x < -1e-9;
        std::vector<Piece> pieces;
        if (h.family == QLatin1String("BNAA_BOX"))
            bnaaBox(f, h.dims, pieces);
        else if (h.family == QLatin1String("BNAR"))
            bnar(f, h.dims, pipeCuts, pieces);
        else {
            WorldPoint apronEnd;
            bnaa(f, h.dims, pipeCuts, pieces, swap, &apronEnd);
            // Dissipador de energia (DEB, desenho 1.20) encaixado no fim da soleira da boca de jusante.
            if (!inlet && c.dissipator && !c.isBox())
                if (const surfdrain::Device* deb = dissipatorFor(c)) {
                    surfdrain::Drain dd;
                    dd.name = c.name + QStringLiteral(" DEB");
                    dd.code = deb->code;
                    dd.points.push_back({apronEnd, f.origin.z, true});
                    dd.direction = std::atan2(f.o.y, f.o.x);
                    for (const EntityPtr& e : surfdrain::entities(surfdrain::fileName(dd), surfdrain::toXml(dd), nullptr, t_solids))
                        if (const auto* ce = dynamic_cast<const CivilEntity*>(e.get())) {
                            for (const EntityPtr& it : ce->items)
                                if (dynamic_cast<const PolylineEntity*>(it.get())) {
                                    auto q = it->clone();
                                    q->props.layer = kLayerHead;
                                    obj->items.push_back(q);
                                }
                            for (const EntityPtr& m : ce->model) {
                                auto q = m->clone();
                                q->props.layer = kLayerHead;
                                obj->model.push_back(q);
                            }
                        }
                }
        }
        for (Piece& p : pieces) {
            auto pl = std::make_shared<PolylineEntity>(p.plan, true);
            pl->props.layer = p.layer;
            obj->items.push_back(pl);
            if (p.solid) {
                p.solid->props.layer = p.layer;
                obj->model.push_back(p.solid);
            }
        }
    }

    // Rótulo no meio, ao longo do bueiro.
    double ang = c.direction();
    if (std::cos(ang) < 0)
        ang += kPiD; // texto sempre legível
    const double th = std::clamp(0.02 * c.length(), 0.4, 1.0);
    const double half = c.isBox() ? boxWidth / 2 : ro + (c.lines - 1) * spacing / 2;
    // Começa um pouco depois do eixo (no sentido da leitura), para não cobrir o rótulo da estaca.
    const Dir rd = Dir::of(ang);
    const double gapAxis = std::abs(shift(half + th * 0.6)) + 2.0 * th + 1.0;
    const WorldPoint lp{c.axis.x + nv.x * (half + th * 0.6) + rd.x * gapAxis, c.axis.y + nv.y * (half + th * 0.6) + rd.y * gapAxis};
    // Rótulo pelo estilo de label do estilo do bueiro (editável no gerenciador de estilos).
    const civilstyle::Style sty = civilstyle::styleFor(civil, QStringLiteral("Culvert"), civilstyle::objectStyle(xml));
    const civilstyle::Style ls = civilstyle::labelStyle(civil, sty, QStringLiteral("label"));
    QString headText = headFor(c, c.inletHead).code;
    if (!headFor(c, c.outletHead).code.isEmpty() && headFor(c, c.outletHead).code != headText)
        headText += (headText.isEmpty() ? QString() : QStringLiteral(" / ")) + headFor(c, c.outletHead).code;
    civilstyle::FieldValues fv = {{QStringLiteral("Device"), c.code()},
                                        {QStringLiteral("Station"), landxml::estaca(c.station)},
                                        {QStringLiteral("StationMeters"), c.station},
                                        {QStringLiteral("Alignment"), c.alignment},
                                        {QStringLiteral("Name"), c.name},
                                        {QStringLiteral("Length"), c.length()},
                                        {QStringLiteral("Slope"), c.slope() * 100},
                                        {QStringLiteral("InletInvert"), c.inletInvert()},
                                        {QStringLiteral("OutletInvert"), c.outletInvert()},
                                        {QStringLiteral("Skew"), c.skew},
                                        {QStringLiteral("Lines"), c.lines},
                                        {QStringLiteral("Headwalls"), headText}};
    {
        // Berço (só tubulares): tipo e volume pela tabela do álbum (desenhos 6.1 a e b).
        double bedVol = 0;
        if (!c.isBox()) {
            if (c.bedding == QLatin1String("granular")) {
                bedVol = bw * (ba + bb) * c.length(); // seção cheia; o tubo ocupa parte, aproximado
            } else {
                const QJsonObject t = bercos.value(QStringLiteral("concreto")).toObject().value(QStringLiteral("tabela")).toObject().value(dnKey).toObject();
                const QJsonArray rest = t.value(QStringLiteral("consumo_resto_raw")).toArray();
                double perM = t.value(QStringLiteral("consumo_simples")).toObject().value(QStringLiteral("concreto_m3_m")).toDouble();
                if (c.lines == 2 && rest.size() >= 2)
                    perM = rest[1].toString().replace(QLatin1Char(','), QLatin1Char('.')).toDouble();
                if (c.lines == 3 && rest.size() >= 5)
                    perM = rest[4].toString().replace(QLatin1Char(','), QLatin1Char('.')).toDouble();
                bedVol = perM * c.length();
            }
        }
        auto& v = fv;
        v[QStringLiteral("Bedding")] = !c.isBox();
        v[QStringLiteral("BeddingType")] = c.isBox() ? QString() : beddingLabel(c.bedding);
        if (bedVol > 0)
            v[QStringLiteral("BeddingVolume")] = bedVol;
        else
            v[QStringLiteral("BeddingVolume")] = QString();
        v[QStringLiteral("Cover")] = chk.hasGrade ? QVariant(chk.fill) : QVariant(QString());
        v[QStringLiteral("PipeClass")] = c.isBox() ? (chk.hasGrade ? QString::number(chk.fillType) : QString()) : chk.pipeClass;
        v[QStringLiteral("Status")] = chk.status();
    }
    if (auto label = civilstyle::labelEntity(ls, lp, ang, civilstyle::labelText(ls, fv), th))
        obj->items.push_back(label);

    // Sentido do escoamento (montante -> jusante): setinha discreta do lado oposto ao rótulo.
    if (const civilstyle::Component* fc = sty.component(QStringLiteral("flowArrow")); !fc || fc->visible) {
        const Dir flow = c.leftIsInlet() ? u : u.neg();
        const double len = std::clamp(c.length() / 8.0, 1.0, 3.0), hw = len * 0.18;
        const double side = -(half + std::max(0.6, len * 0.3));
        const WorldPoint mid{c.axis.x + nv.x * side + flow.x * c.length() * 0.2, c.axis.y + nv.y * side + flow.y * c.length() * 0.2};
        const WorldPoint tail{mid.x - flow.x * len / 2, mid.y - flow.y * len / 2}, tip{mid.x + flow.x * len / 2, mid.y + flow.y * len / 2};
        const Dir fl = flow.left();
        const WorldPoint b1{tip.x - flow.x * hw * 2.2 + fl.x * hw, tip.y - flow.y * hw * 2.2 + fl.y * hw};
        const WorldPoint b2{tip.x - flow.x * hw * 2.2 - fl.x * hw, tip.y - flow.y * hw * 2.2 - fl.y * hw};
        auto shaft = std::make_shared<LineEntity>(tail, tip);
        auto head = std::make_shared<PolylineEntity>(std::vector<WorldPoint>{b1, tip, b2}, false);
        for (const std::shared_ptr<Entity>& a : std::initializer_list<std::shared_ptr<Entity>>{shaft, head}) {
            a->props.layer = fc && !fc->props.layer.isEmpty() ? fc->props.layer : kLayerText;
            if (fc)
                a->props.color = fc->props.color;
            obj->items.push_back(a);
        }
    }

    // Componentes do estilo: esconde o que o estilo esconde; layer e cor do componente
    // (o tipo de linha de cada parte, como o tracejado do berço, fica).
    auto styled = [&](std::vector<EntityPtr>& parts, const QString& prefix) {
        std::vector<EntityPtr> kept;
        for (auto& p : parts) {
            const bool head = p->props.layer == kLayerHead, body = p->props.layer == kLayer;
            if (!head && !body) {
                kept.push_back(p);
                continue;
            }
            const civilstyle::Component* comp = sty.component(prefix + (head ? QStringLiteral("headwalls") : QStringLiteral("body")));
            if (comp && !comp->visible)
                continue;
            if (comp && (!comp->props.layer.isEmpty() || !(comp->props.color == p->props.color))) {
                auto q = p->clone();
                if (!comp->props.layer.isEmpty())
                    q->props.layer = comp->props.layer;
                q->props.color = comp->props.color;
                kept.push_back(q);
                continue;
            }
            kept.push_back(p);
        }
        parts = std::move(kept);
    };
    styled(obj->items, QString());
    styled(obj->model, QStringLiteral("model."));

    // Propriedades (painel, nota de serviço).
    auto info = [&](const QString& cat, const QString& l, const QString& v) { obj->info.push_back({cat, l, v}); };
    const QString gcat = QCoreApplication::translate("drainage", "Culvert"), ccat = QCoreApplication::translate("drainage", "Check"), qcat = QCoreApplication::translate("drainage", "Quantities");
    info(gcat, QCoreApplication::translate("drainage", "Station"), landxml::estaca(c.station));
    info(gcat, QCoreApplication::translate("drainage", "Station (m)"), num(c.station, 3));
    info(gcat, QCoreApplication::translate("drainage", "Alignment"), c.alignment);
    info(gcat, QCoreApplication::translate("drainage", "Device"), c.code());
    info(gcat, QCoreApplication::translate("drainage", "Lines"), QString::number(c.lines));
    if (c.isBox()) {
        info(gcat, QCoreApplication::translate("drainage", "Section B x H (m)"), QStringLiteral("%1 x %2").arg(num(c.span(), 2), num(c.rise(), 2)));
        info(gcat, QCoreApplication::translate("drainage", "Construction"), buildLabel(c.build));
        info(gcat, QCoreApplication::translate("drainage", "Fill type"), chk.hasGrade ? QString::number(chk.fillType) : QStringLiteral("-"));
        info(gcat, QCoreApplication::translate("drainage", "Slab and wall thickness (m)"), num(chk.slab, 2));
    } else {
        info(gcat, QCoreApplication::translate("drainage", "DN (m)"), num(c.dn / 100.0, 2));
        info(gcat, QCoreApplication::translate("drainage", "Pipe class"), chk.pipeClass.isEmpty() ? QStringLiteral("-") : chk.pipeClass);
        info(gcat, QCoreApplication::translate("drainage", "Bedding"), beddingLabel(c.bedding));
        info(gcat, QCoreApplication::translate("drainage", "Installation"), installLabel(c.install));
    }
    info(gcat, QCoreApplication::translate("drainage", "Inlet headwall"), headFor(c, c.inletHead).code.isEmpty() ? headLabel(QString()) : headFor(c, c.inletHead).code);
    info(gcat, QCoreApplication::translate("drainage", "Outlet headwall"), headFor(c, c.outletHead).code.isEmpty() ? headLabel(QString()) : headFor(c, c.outletHead).code);
    {
        const surfdrain::Device* deb = c.dissipator ? dissipatorFor(c) : nullptr;
        const bool fits = deb && c.outletHead != QLatin1String("BNAR") && !c.outletHead.isEmpty();
        info(gcat, QCoreApplication::translate("drainage", "Energy dissipator (outlet)"),
             fits ? deb->code : (c.dissipator ? QCoreApplication::translate("drainage", "needs a BNAA or BEAA outlet headwall") : QCoreApplication::translate("drainage", "No")));
    }
    info(gcat, QCoreApplication::translate("drainage", "Skew (°)"), num(c.skew, 1));
    info(gcat, QCoreApplication::translate("drainage", "Length (m)"), num(c.length(), 2));
    info(gcat, QCoreApplication::translate("drainage", "Upstream side"), upstreamLabel(c.upstream));
    info(gcat, QCoreApplication::translate("drainage", "Inlet invert"), num(c.inletInvert(), 3));
    info(gcat, QCoreApplication::translate("drainage", "Outlet invert"), num(c.outletInvert(), 3));
    info(gcat, QCoreApplication::translate("drainage", "Slope (%)"), num(c.slope() * 100, 2));
    // No eixo da rodovia: onde ele cruza o bueiro (distância da boca de montante), greide, fundo e recobrimento.
    info(ccat, QCoreApplication::translate("drainage", "Road axis from the inlet (m)"), num(c.leftIsInlet() ? c.lengthLeft : c.lengthRight, 2));
    info(ccat, QCoreApplication::translate("drainage", "Grade at axis"), chk.hasGrade ? num(c.gradeZ, 3) : QStringLiteral("-"));
    info(ccat, QCoreApplication::translate("drainage", "Invert at road axis"), num(c.invertAtAxis(), 3));
    info(ccat, QCoreApplication::translate("drainage", "Cover at road axis (m)"), chk.hasGrade ? num(chk.fill, 2) : QStringLiteral("-"));
    info(ccat, QCoreApplication::translate("drainage", "Fill height (m)"), chk.hasGrade ? num(chk.fill, 2) : QStringLiteral("-"));
    info(ccat, QCoreApplication::translate("drainage", "Minimum cover (m)"), num(chk.minCover, 2));
    info(ccat, QCoreApplication::translate("drainage", "Status"), chk.status());
    info(ccat, QCoreApplication::translate("drainage", "Raise grade (m)"), chk.raise > 0 ? num(chk.raise, 2) : QStringLiteral("0.00"));
    // Hidrologia e hidráulica (IN 08/2026 e IPR-724).
    const QString hcat = QCoreApplication::translate("drainage", "Hydraulics");
    const ReturnPeriod rp = returnPeriod(c);
    const Hydraulic hy = hydraulics(c);
    info(hcat, QCoreApplication::translate("drainage", "Return period (design / check)"), QStringLiteral("%1 / %2").arg(rp.design).arg(rp.check));
    info(hcat, QCoreApplication::translate("drainage", "IN 08/2026 weights (road + fill + occupation)"),
         QStringLiteral("%1 + %2 + %3 = %4 (%5)").arg(rp.roadWeight).arg(rp.fillWeight).arg(rp.occupationWeight).arg(rp.sum()).arg(classRoman(rp.cls)));
    info(hcat, QCoreApplication::translate("drainage", "Design flow (m³/s)"), c.flowDesign > 0 ? num(c.flowDesign, 3) : QStringLiteral("-"));
    info(hcat, QCoreApplication::translate("drainage", "Check flow (m³/s)"), c.flowCheck > 0 ? num(c.flowCheck, 3) : QStringLiteral("-"));
    info(hcat, QCoreApplication::translate("drainage", "Channel capacity (m³/s)"), num(hy.capacity, 3));
    info(hcat, QCoreApplication::translate("drainage", "Critical slope (%)"), num(hy.ic * 100, 2));
    info(hcat, QCoreApplication::translate("drainage", "Velocity (m/s)"), hy.hasFlow ? num(hy.velocity, 2) : QStringLiteral("-"));
    info(hcat, QCoreApplication::translate("drainage", "Headwater HW (m)"), hy.hasCheck ? num(hy.headwater, 2) : QStringLiteral("-"));
    info(hcat, QCoreApplication::translate("drainage", "Freeboard to the grade (m)"), hy.hasCheck && chk.hasGrade ? num(hy.freeboard, 2) : QStringLiteral("-"));
    info(hcat, QCoreApplication::translate("drainage", "Hydraulic status"), hydraulicStatus(hy));
    QStringList notes = chk.notes;
    notes << hy.notes;
    info(ccat, QCoreApplication::translate("drainage", "Notes"), notes.join(QStringLiteral(" ")));
    // Consumos do catálogo: berço por metro e bocas por unidade.
    double concrete = 0;
    if (c.isBox()) {
        const QJsonObject row = boxRow(c, std::max(1, chk.fillType));
        const double len = c.length();
        double conc = row.value(QStringLiteral("concreto_m3_m")).toDouble() * len, lean = row.value(QStringLiteral("concreto_magro_m3_m")).toDouble() * len;
        double ca50 = row.value(QStringLiteral("aco_CA50_kg_m")).toDouble() * len, ca60 = row.value(QStringLiteral("aco_CA60_kg_m")).toDouble() * len;
        double form = row.value(QStringLiteral("forma_m2_m")).toDouble() * len;
        for (const Head& h : heads) {
            const QJsonObject q = h.dims.value(QStringLiteral("consumos")).toObject();
            conc += q.value(QStringLiteral("concreto_fck30_m3")).toDouble();
            lean += q.value(QStringLiteral("concreto_magro_m3")).toDouble();
            ca50 += q.value(QStringLiteral("aco_CA50_kg")).toDouble();
            form += q.value(QStringLiteral("forma_m2")).toDouble();
        }
        info(qcat, QCoreApplication::translate("drainage", "Box culvert (m)"), num(len, 2));
        info(qcat, QCoreApplication::translate("drainage", "Concrete fck 30 MPa (m³)"), num(conc, 3));
        info(qcat, QCoreApplication::translate("drainage", "Lean concrete (m³)"), num(lean, 3));
        info(qcat, QCoreApplication::translate("drainage", "Steel CA-50 (kg)"), num(ca50, 1));
        info(qcat, QCoreApplication::translate("drainage", "Steel CA-60 (kg)"), num(ca60, 1));
        info(qcat, QCoreApplication::translate("drainage", "Formwork (m²)"), num(form, 2));
        out.push_back(obj);
        return out;
    }
    if (c.bedding != QLatin1String("granular")) {
        const QJsonObject t = bercos.value(QStringLiteral("concreto")).toObject().value(QStringLiteral("tabela")).toObject().value(dnKey).toObject();
        const QJsonArray rest = t.value(QStringLiteral("consumo_resto_raw")).toArray();
        double perM = t.value(QStringLiteral("consumo_simples")).toObject().value(QStringLiteral("concreto_m3_m")).toDouble();
        if (c.lines == 2 && rest.size() >= 2)
            perM = rest[1].toString().replace(QLatin1Char(','), QLatin1Char('.')).toDouble();
        if (c.lines == 3 && rest.size() >= 5)
            perM = rest[4].toString().replace(QLatin1Char(','), QLatin1Char('.')).toDouble();
        concrete += perM * c.length();
        info(qcat, QCoreApplication::translate("drainage", "Bedding concrete (m³)"), num(perM * c.length(), 3));
    }
    double steel = 0;
    for (const Head& h : heads) {
        const QJsonObject q = h.dims.value(QStringLiteral("consumos")).toObject();
        concrete += q.value(QStringLiteral("concreto_fck20_m3")).toDouble();
        steel += q.value(QStringLiteral("aco_CA50_kg")).toDouble();
    }
    info(qcat, QCoreApplication::translate("drainage", "Pipes (m)"), num(c.length() * c.lines, 2));
    info(qcat, QCoreApplication::translate("drainage", "Concrete fck 20 MPa (m³)"), num(concrete, 3));
    info(qcat, QCoreApplication::translate("drainage", "Steel CA-50 (kg)"), num(steel, 1));
    out.push_back(obj);
    return out;
}

landxml::Node summary(const QString& file, const QByteArray& xml)
{
    landxml::Node node{file, QString(), {}};
    Culvert c;
    if (!fromXml(xml, c))
        return node;
    const Check chk = check(c);
    node.text = c.name;
    node.detail = QCoreApplication::translate("drainage", "%1, station %2, %3").arg(c.code(), landxml::estaca(c.station), chk.status());
    node.children.push_back({QCoreApplication::translate("drainage", "Length"), QCoreApplication::translate("drainage", "%1 m, slope %2%").arg(num(c.length(), 2), num(c.slope() * 100, 2)), {}});
    if (chk.hasGrade)
        node.children.push_back({QCoreApplication::translate("drainage", "Fill height"), QCoreApplication::translate("drainage", "%1 m (minimum %2 m)").arg(num(chk.fill, 2), num(chk.minCover, 2)), {}});
    for (const QString& n : chk.notes)
        node.children.push_back({QCoreApplication::translate("drainage", "Note"), n, {}});
    return node;
}

// ---------------------------------------------------------------- Memorial de cálculo

QString reportHtml(const Culvert& c)
{
    const Check chk = check(c);
    const double e = wallThickness(c.dn), de = outerDiameter(c.dn), inv = c.invertAtAxis();
    auto row = [](const QString& a, const QString& b) { return QStringLiteral("<tr><td>%1</td><td><b>%2</b></td></tr>").arg(a.toHtmlEscaped(), b.toHtmlEscaped()); };
    QString h;
    h += QStringLiteral("<h2>%1 — %2</h2>").arg(QCoreApplication::translate("drainage", "Calculation report").toHtmlEscaped(), c.name.toHtmlEscaped());
    h += QStringLiteral("<p>%1</p>").arg(QCoreApplication::translate("drainage", "Reference: DNIT IPR-736, Album of standard drainage devices, 5th ed. 2018, Amendment 3 (drawings 6.1 to 6.9).").toHtmlEscaped());
    h += QStringLiteral("<h3>1. %1</h3><table border=1 cellpadding=4 cellspacing=0>").arg(QCoreApplication::translate("drainage", "Data").toHtmlEscaped());
    h += row(QCoreApplication::translate("drainage", "Device"), c.code());
    h += row(QCoreApplication::translate("drainage", "Alignment / station"), QStringLiteral("%1 / %2 (%3 m)").arg(c.alignment, landxml::estaca(c.station), num(c.station, 3)));
    h += row(QCoreApplication::translate("drainage", "Skew"), num(c.skew, 1) + QStringLiteral("°"));
    h += row(QCoreApplication::translate("drainage", "Lines"), QString::number(c.lines));
    h += row(QCoreApplication::translate("drainage", "DN / DE / wall"), QStringLiteral("%1 / %2 / %3 m").arg(num(c.dn / 100.0, 2), num(de, 3), num(e, 3)));
    h += row(QCoreApplication::translate("drainage", "Bedding"), beddingLabel(c.bedding));
    h += row(QCoreApplication::translate("drainage", "Installation / soil"), QStringLiteral("%1 / γ ≤ %2 kN/m³").arg(installLabel(c.install)).arg(c.soil));
    h += row(QCoreApplication::translate("drainage", "Headwalls (inlet / outlet)"),
             QStringLiteral("%1 / %2").arg(headFor(c, c.inletHead).code.isEmpty() ? QStringLiteral("-") : headFor(c, c.inletHead).code,
                                           headFor(c, c.outletHead).code.isEmpty() ? QStringLiteral("-") : headFor(c, c.outletHead).code));
    h += QStringLiteral("</table>");
    h += QStringLiteral("<h3>2. %1</h3><table border=1 cellpadding=4 cellspacing=0>").arg(QCoreApplication::translate("drainage", "Geometry").toHtmlEscaped());
    h += row(QCoreApplication::translate("drainage", "Length"), num(c.length(), 2) + QStringLiteral(" m"));
    h += row(QCoreApplication::translate("drainage", "Inlet / outlet invert"), QStringLiteral("%1 / %2").arg(num(c.inletInvert(), 3), num(c.outletInvert(), 3)));
    h += row(QCoreApplication::translate("drainage", "Upstream side"), upstreamLabel(c.upstream));
    h += row(QCoreApplication::translate("drainage", "Slope"), QStringLiteral("i = %1 / %2 = %3%").arg(num(std::abs(c.invertLeft - c.invertRight), 3), num(c.length(), 2), num(c.slope() * 100, 2)));
    h += row(QCoreApplication::translate("drainage", "Invert at the axis"), num(inv, 3));
    h += QStringLiteral("</table>");
    h += QStringLiteral("<h3>3. %1</h3>").arg(QCoreApplication::translate("drainage", "Cover and pipe class").toHtmlEscaped());
    if (!chk.hasGrade) {
        h += QStringLiteral("<p>%1</p>").arg(QCoreApplication::translate("drainage", "The alignment has no design profile: the fill over the culvert could not be computed.").toHtmlEscaped());
    } else {
        const double top = inv + c.dn / 100.0 + e;
        h += QStringLiteral("<table border=1 cellpadding=4 cellspacing=0>");
        h += row(QCoreApplication::translate("drainage", "Grade at the axis (G)"), num(c.gradeZ, 3));
        h += row(QCoreApplication::translate("drainage", "Top of pipe (T = invert + DN + e)"), QStringLiteral("%1 + %2 + %3 = %4").arg(num(inv, 3), num(c.dn / 100.0, 2), num(e, 3), num(top, 3)));
        h += row(QCoreApplication::translate("drainage", "Fill height (h = G − T)"), QStringLiteral("%1 m").arg(num(chk.fill, 2)));
        h += row(QCoreApplication::translate("drainage", "Minimum cover (drawings 6.3)"), QStringLiteral("%1 m").arg(num(chk.minCover, 2)));
        h += row(QCoreApplication::translate("drainage", "Pipe class (drawing 6.2, NBR 8890)"), chk.pipeClass.isEmpty() ? QStringLiteral("-") : chk.pipeClass);
        if (chk.raise > 0)
            h += row(QCoreApplication::translate("drainage", "Raise the grade"), QStringLiteral("%1 m").arg(num(chk.raise, 2)));
        h += QStringLiteral("</table>");
    }
    h += QStringLiteral("<h3>4. %1: <span style='color:%2'>%3</span></h3>")
             .arg(QCoreApplication::translate("drainage", "Result").toHtmlEscaped(), chk.ok ? QStringLiteral("#15803d") : QStringLiteral("#b91c1c"), chk.status().toHtmlEscaped());
    if (!chk.notes.isEmpty()) {
        h += QStringLiteral("<ul>");
        for (const QString& n : chk.notes)
            h += QStringLiteral("<li>%1</li>").arg(n.toHtmlEscaped());
        h += QStringLiteral("</ul>");
    }
    h += QStringLiteral("<p><i>%1</i></p>")
             .arg(QCoreApplication::translate("drainage", "Fill measured at the alignment axis. Pipe outer diameter of class PA4 (as in the album drawings); check the manufacturer's NBR 8890 dimensions.").toHtmlEscaped());
    return h;
}

// ---------------------------------------------------------------- Alças (grips)

namespace {

CivilProvider& provider()
{
    static CivilProvider p;
    return p;
}

// Alinhamento e superfície lidos uma vez por versão do LandXML (a prévia pede a cada movimento).
const landxml::Path* cachedPath(const QString& file)
{
    const auto* civil = provider() ? provider()() : nullptr;
    if (!civil)
        return nullptr;
    const auto it = civil->find(file);
    return it != civil->end() ? pathOf(file, it->second) : nullptr;
}

const landxml::Tin* cachedTin(const QString& file)
{
    const auto* civil = provider() ? provider()() : nullptr;
    if (!civil || file.isEmpty())
        return nullptr;
    const auto it = civil->find(file);
    return it != civil->end() ? tinOf(file, it->second) : nullptr;
}

} // namespace

void setCivilProvider(CivilProvider p) { provider() = std::move(p); }

std::vector<double> albumSkews() { return {-45, -30, -15, 0, 15, 30, 45}; }

QString autoName(const Culvert& c) { return QStringLiteral("%1 Est %2").arg(c.code(), landxml::estaca(c.station)); }

QByteArray civil3dNetwork(const QByteArray& culvertXml, double perMeter)
{
    Culvert c;
    if (!fromXml(culvertXml, c) || c.length() <= 0)
        return {};
    QDomDocument doc;
    QDomElement net = doc.createElement(QStringLiteral("PipeNetwork"));
    net.setAttribute(QStringLiteral("name"), c.name);
    net.setAttribute(QStringLiteral("pipeNetType"), QStringLiteral("storm"));
    net.setAttribute(QStringLiteral("desc"), QStringLiteral("%1 - %2").arg(c.code(), c.alignment));
    doc.appendChild(net);
    QDomElement structs = doc.createElement(QStringLiteral("Structs")), pipes = doc.createElement(QStringLiteral("Pipes"));
    net.appendChild(structs);
    net.appendChild(pipes);
    const Dir u = Dir::of(c.direction()), nv = u.left();
    const WorldPoint L = c.leftEnd(), R = c.rightEnd();
    const double wall = c.isBox() ? std::max(0.15, (c.outerRise() - c.rise()) / 2) : wallThickness(c.dn);
    const double step = c.isBox() ? c.span() + 2 * wall + 0.10 : lineSpacing(c.dn);
    auto n = [](double v, int d = 3) { return QString::number(v, 'f', d); };
    for (int k = 0; k < c.lines; ++k) {
        const double off = (k - (c.lines - 1) / 2.0) * step;
        const WorldPoint a{L.x + nv.x * off, L.y + nv.y * off}, b{R.x + nv.x * off, R.y + nv.y * off};
        const bool leftIn = c.leftIsInlet();
        const WorldPoint in = leftIn ? a : b, out = leftIn ? b : a;
        const QString pipe = c.lines > 1 ? QStringLiteral("%1 - %2").arg(c.name).arg(k + 1) : c.name;
        const QString sIn = pipe + QStringLiteral(" - M"), sOut = pipe + QStringLiteral(" - J");
        auto addStruct = [&](const QString& name, const WorldPoint& p, double inv, const char* dir) {
            QDomElement s = doc.createElement(QStringLiteral("Struct"));
            const double rim = inv + c.outerRise();
            s.setAttribute(QStringLiteral("name"), name);
            s.setAttribute(QStringLiteral("elevRim"), n(rim));
            s.setAttribute(QStringLiteral("elevSump"), n(inv));
            QDomElement ctr = doc.createElement(QStringLiteral("Center"));
            ctr.appendChild(doc.createTextNode(QStringLiteral("%1 %2 %3").arg(n(p.y, 4), n(p.x, 4), n(rim))));
            s.appendChild(ctr);
            QDomElement iv = doc.createElement(QStringLiteral("Invert"));
            iv.setAttribute(QStringLiteral("elev"), n(inv));
            iv.setAttribute(QStringLiteral("flowDir"), QLatin1String(dir));
            iv.setAttribute(QStringLiteral("refPipe"), pipe);
            s.appendChild(iv);
            structs.appendChild(s);
        };
        addStruct(sIn, in, c.inletInvert(), "out");
        addStruct(sOut, out, c.outletInvert(), "in");
        QDomElement p = doc.createElement(QStringLiteral("Pipe"));
        p.setAttribute(QStringLiteral("name"), pipe);
        p.setAttribute(QStringLiteral("refStart"), sIn);
        p.setAttribute(QStringLiteral("refEnd"), sOut);
        p.setAttribute(QStringLiteral("length"), n(c.length()));
        p.setAttribute(QStringLiteral("desc"), c.code());
        QDomElement shape = doc.createElement(c.isBox() ? QStringLiteral("RectPipe") : QStringLiteral("CircPipe"));
        if (c.isBox()) {
            shape.setAttribute(QStringLiteral("height"), n(c.rise() * perMeter, 1));
            shape.setAttribute(QStringLiteral("width"), n(c.span() * perMeter, 1));
        } else {
            shape.setAttribute(QStringLiteral("diameter"), n(c.rise() * perMeter, 1));
        }
        shape.setAttribute(QStringLiteral("thickness"), n(wall * perMeter, 1));
        shape.setAttribute(QStringLiteral("material"), QStringLiteral("Reinforced Concrete"));
        p.appendChild(shape);
        pipes.appendChild(p);
    }
    return doc.toByteArray(1);
}

void gripShapes(const CivilEntity& e, std::vector<Entity::GripShape>& out)
{
    Culvert c;
    if (!fromXml(e.source, c))
        return;
    const Dir u = Dir::of(c.direction()), road = Dir::of(c.axisDirection);
    out.push_back({1, {-u.x, -u.y}});    // ponta esquerda: estica para fora
    out.push_back({1, {u.x, u.y}});      // ponta direita
    out.push_back({2, {road.x, road.y}}); // meio: anda ao longo da rodovia
    out.push_back({3, {u.x, u.y}});      // esconsidade: gira
}

void grips(const CivilEntity& e, std::vector<WorldPoint>& out)
{
    Culvert c;
    if (!fromXml(e.source, c))
        return;
    const Dir u = Dir::of(c.direction());
    out.push_back(c.leftEnd());
    out.push_back(c.rightEnd());
    out.push_back(c.axis);
    out.push_back({c.axis.x + u.x * c.lengthRight * 0.5, c.axis.y + u.y * c.lengthRight * 0.5});
}

bool moveGrip(CivilEntity& e, int index, const WorldPoint& p)
{
    Culvert c;
    if (!fromXml(e.source, c))
        return false;
    const bool named = c.name == autoName(c);
    const Dir u = Dir::of(c.direction());
    const double along = (p.x - c.axis.x) * u.x + (p.y - c.axis.y) * u.y;
    // Cotas: mantém a cota no eixo e a declividade.
    const double ia = c.invertAtAxis(), g = c.length() > 0 ? (c.invertRight - c.invertLeft) / c.length() : 0.0;
    if (index == 0 || index == 1) {
        const double len = index == 0 ? -along : along;
        if (len < 1.0)
            return false;
        (index == 0 ? c.lengthLeft : c.lengthRight) = len;
        c.invertLeft = ia - g * c.lengthLeft;
        c.invertRight = ia + g * c.lengthRight;
    } else if (index == 2) {
        const landxml::Path* path = cachedPath(c.alignmentFile);
        if (!path)
            return false;
        double st = 0, off = 0;
        if (!path->stationOf(p, st, off))
            return false;
        // Com superfície, as pontas ficam na mesma profundidade abaixo do terreno.
        const landxml::Tin* tin = cachedTin(c.surfaceFile);
        double gl = 0, gr = 0, dl = 0, dr = 0;
        const bool hadGround = tin && tin->elevation(c.leftEnd().x, c.leftEnd().y, gl) && tin->elevation(c.rightEnd().x, c.rightEnd().y, gr);
        if (hadGround) {
            dl = gl - c.invertLeft;
            dr = gr - c.invertRight;
        }
        c.station = st;
        if (!locate(c, *path))
            return false;
        roadLevel(c, cachedTin(c.roadSurfaceFile));
        if (hadGround && tin->elevation(c.leftEnd().x, c.leftEnd().y, gl) && tin->elevation(c.rightEnd().x, c.rightEnd().y, gr)) {
            c.invertLeft = gl - dl;
            c.invertRight = gr - dr;
        }
    } else if (index == 3) {
        // Giro: o ângulo da alça com a normal ao eixo, encaixado nas esconsidades do álbum.
        const double normal = c.axisDirection - kPiD / 2;
        double a = std::atan2(p.y - c.axis.y, p.x - c.axis.x) - normal;
        a = std::remainder(a, 2 * kPiD) * 180 / kPiD;
        if (a > 90)
            a -= 180;
        if (a < -90)
            a += 180;
        double best = 0, bd = 1e9;
        for (double s : albumSkews())
            if (std::abs(s - a) < bd) {
                bd = std::abs(s - a);
                best = s;
            }
        c.skew = best;
        // Bocas do ângulo: esconsa (BEAA) fora de 0°, normal em 0°.
        for (QString* h : {&c.inletHead, &c.outletHead}) {
            if (h->isEmpty() || c.isBox())
                continue;
            if (best != 0 && (*h == QLatin1String("BNAR") || *h == QLatin1String("BNAA")))
                *h = QStringLiteral("BEAA");
            else if (best == 0 && *h == QLatin1String("BEAA"))
                *h = QStringLiteral("BNAA");
        }
    } else {
        return false;
    }
    if (named)
        c.name = autoName(c);
    const QByteArray xml = toXml(c);
    const auto ents = entities(fileName(c), xml, false);
    if (ents.size() != 1)
        return false;
    e = static_cast<const CivilEntity&>(*ents.front());
    return true;
}

// Eixo e superfície lidos uma vez (os arquivos são grandes): refeitos só quando o conteúdo muda.
const landxml::Path* pathOf(const QString& file, const QByteArray& xml)
{
    static std::map<QString, std::pair<size_t, std::unique_ptr<landxml::Path>>> cache;
    const size_t h = qHash(xml);
    auto& slot = cache[file];
    if (!slot.second || slot.first != h) {
        auto p = std::make_unique<landxml::Path>();
        if (!landxml::path(xml, *p))
            return nullptr;
        slot = {h, std::move(p)};
    }
    return slot.second.get();
}

const landxml::Tin* tinOf(const QString& file, const QByteArray& xml)
{
    static std::map<QString, std::pair<size_t, std::unique_ptr<landxml::Tin>>> cache;
    const size_t h = qHash(xml);
    auto& slot = cache[file];
    if (!slot.second || slot.first != h) {
        auto t = std::make_unique<landxml::Tin>();
        if (!landxml::tin(xml, *t))
            return nullptr;
        slot = {h, std::move(t)};
    }
    return slot.second.get();
}

} // namespace drainage
