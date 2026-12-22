// Ícones do espaço de trabalho InfoModel 3D (civil: pontos, superfícies, alinhamentos, perfis,
// corredores, lotes, redes...). Desenhados num quadro de 64x64, no traço do InfoModel.
#include <QPainter>
#include <QPainterPath>
#include <QPolygonF>
#include <QString>

#include <cmath>

namespace {

const QColor kLine(0xcb, 0xd5, 0xe1), kGreen(0x2b, 0xc4, 0x6a), kYellow(0xff, 0xd2, 0x1f), kRed(0xef, 0x44, 0x44);
const QColor kBlue(0x3b, 0x82, 0xf6), kOrange(0xe8, 0x9a, 0x4a), kBrown(0xa1, 0x62, 0x07), kCyan(0x22, 0xd3, 0xee);
const QColor kTerrain(0x6b, 0x8e, 0x23), kGray(0x64, 0x74, 0x8b);

QPen pen(const QColor& c, double w = 3) { return QPen(c, w, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin); }

void label(QPainter& p, const QRectF& r, const QString& t, int px, const QColor& col)
{
    QFont f(QStringLiteral("Arial"));
    f.setPixelSize(px);
    f.setBold(true);
    p.setFont(f);
    p.setPen(col);
    p.drawText(r, Qt::AlignCenter, t);
}

void points(QPainter& p, const QColor& c = kYellow)
{
    p.setPen(pen(c, 3));
    for (const QPointF q : {QPointF(14, 44), QPointF(30, 22), QPointF(48, 38), QPointF(22, 54), QPointF(52, 14)}) {
        p.drawLine(q + QPointF(-5, -5), q + QPointF(5, 5));
        p.drawLine(q + QPointF(-5, 5), q + QPointF(5, -5));
    }
}

// Superfície (TIN) em perspectiva, com triângulos.
void tin(QPainter& p, bool contours = false)
{
    const QPointF a(6, 46), b(34, 58), c(58, 40), d(30, 26), m(32, 40);
    QPainterPath s;
    s.moveTo(a);
    s.lineTo(b);
    s.lineTo(c);
    s.lineTo(d);
    s.closeSubpath();
    QLinearGradient g(0, 26, 0, 58);
    g.setColorAt(0, kTerrain.lighter(140));
    g.setColorAt(1, kTerrain.darker(120));
    p.setPen(pen(kLine, 1.5));
    p.setBrush(g);
    p.drawPath(s);
    if (contours) {
        p.setPen(pen(kOrange, 2));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(QPointF(32, 41), 14, 6);
        p.drawEllipse(QPointF(32, 41), 7, 3);
    } else {
        p.setPen(pen(kLine, 1.2));
        for (const QPointF q : {a, b, c, d})
            p.drawLine(m, q);
        p.drawLine(QLineF(a, c).center(), m);
    }
}

// Eixo (alinhamento): reta, curva e reta, com estacas.
void alignment(QPainter& p, const QColor& c = kRed)
{
    QPainterPath path;
    path.moveTo(6, 56);
    path.lineTo(24, 38);
    path.quadTo(34, 28, 46, 28);
    path.lineTo(60, 28);
    p.setPen(pen(c, 3.5));
    p.setBrush(Qt::NoBrush);
    p.drawPath(path);
    p.setPen(pen(kLine, 2));
    p.drawLine(QPointF(11, 47), QPointF(19, 55));
    p.drawLine(QPointF(30, 28), QPointF(38, 38));
    p.drawLine(QPointF(52, 22), QPointF(52, 34));
}

// Perfil: grade com o terreno e o greide.
void profile(QPainter& p, bool view = false)
{
    p.setPen(pen(kGray, 1.2));
    p.setBrush(Qt::NoBrush);
    p.drawRect(QRectF(6, 14, 52, 40));
    for (int k = 1; k < 4; ++k)
        p.drawLine(QPointF(6 + 13 * k, 14), QPointF(6 + 13 * k, 54));
    p.setPen(pen(kGreen, 2.5));
    QPainterPath ground;
    ground.moveTo(6, 40);
    ground.cubicTo(20, 30, 30, 50, 58, 34);
    p.drawPath(ground);
    if (!view) {
        p.setPen(pen(kRed, 3));
        p.drawPolyline(QPolygonF({QPointF(6, 44), QPointF(30, 30), QPointF(58, 38)}));
        p.setBrush(kRed);
        p.drawEllipse(QPointF(30, 30), 3, 3);
    }
}

void corridor(QPainter& p)
{
    QPolygonF road({QPointF(4, 58), QPointF(26, 14), QPointF(38, 14), QPointF(60, 58)});
    p.setPen(pen(kLine, 1.5));
    p.setBrush(QColor(0x47, 0x55, 0x69));
    p.drawPolygon(road);
    p.setPen(QPen(kYellow, 2.5, Qt::DashLine));
    p.drawLine(QPointF(32, 56), QPointF(32, 16));
    p.setPen(pen(kTerrain.lighter(130), 3));
    p.drawLine(QPointF(4, 58), QPointF(0, 50));
    p.drawLine(QPointF(60, 58), QPointF(64, 50));
}

void assembly(QPainter& p)
{
    p.setPen(pen(kLine, 2));
    p.setBrush(QColor(0x47, 0x55, 0x69));
    p.drawPolygon(QPolygonF({QPointF(8, 36), QPointF(56, 36), QPointF(56, 42), QPointF(8, 42)}));
    p.setPen(pen(kTerrain.lighter(130), 3));
    p.drawLine(QPointF(8, 42), QPointF(0, 54));
    p.drawLine(QPointF(56, 42), QPointF(64, 54));
    p.setPen(pen(kRed, 3));
    p.drawLine(QPointF(32, 18), QPointF(32, 50));
    p.setBrush(kRed);
    p.drawEllipse(QPointF(32, 18), 4, 4);
}

void parcel(QPainter& p)
{
    p.setPen(pen(kCyan, 2.5));
    p.setBrush(QColor(0x22, 0xd3, 0xee, 40));
    p.drawPolygon(QPolygonF({QPointF(6, 14), QPointF(34, 10), QPointF(36, 34), QPointF(8, 38)}));
    p.drawPolygon(QPolygonF({QPointF(34, 10), QPointF(58, 14), QPointF(56, 36), QPointF(36, 34)}));
    p.drawPolygon(QPolygonF({QPointF(8, 38), QPointF(36, 34), QPointF(38, 56), QPointF(10, 58)}));
    label(p, QRectF(36, 36, 24, 22), QStringLiteral("m²"), 12, kLine);
}

void pipes(QPainter& p)
{
    p.setPen(pen(kBlue, 5));
    p.drawLine(QPointF(14, 48), QPointF(50, 18));
    p.setPen(pen(kLine, 2));
    p.setBrush(QColor(0x1e, 0x3a, 0x5c));
    p.drawEllipse(QPointF(14, 48), 8, 8);
    p.drawEllipse(QPointF(50, 18), 8, 8);
}

void featureLine(QPainter& p)
{
    p.setPen(pen(kGreen, 3));
    p.setBrush(Qt::NoBrush);
    p.drawPolyline(QPolygonF({QPointF(6, 50), QPointF(22, 30), QPointF(40, 40), QPointF(58, 16)}));
    p.setBrush(kGreen);
    for (const QPointF q : {QPointF(6, 50), QPointF(22, 30), QPointF(40, 40), QPointF(58, 16)})
        p.drawEllipse(q, 3.5, 3.5);
}

void grading(QPainter& p)
{
    p.setPen(pen(kLine, 2));
    p.setBrush(kTerrain);
    p.drawPolygon(QPolygonF({QPointF(4, 54), QPointF(20, 24), QPointF(44, 24), QPointF(60, 54)}));
    p.setBrush(QColor(0x47, 0x55, 0x69));
    p.drawRect(QRectF(20, 18, 24, 8));
    p.setPen(pen(kYellow, 2));
    for (int k = 0; k < 3; ++k)
        p.drawLine(QPointF(14 + k * 3, 40 - k * 5), QPointF(20 + k * 3, 40 - k * 5));
}

void section(QPainter& p, bool lines)
{
    if (lines) {
        alignment(p, kRed.darker(120));
        p.setPen(pen(kCyan, 2.5));
        for (int k = 0; k < 3; ++k)
            p.drawLine(QPointF(8 + k * 16, 30 + k * 4), QPointF(24 + k * 16, 54 - k * 8));
        return;
    }
    p.setPen(pen(kGray, 1.2));
    p.setBrush(Qt::NoBrush);
    p.drawRect(QRectF(6, 12, 52, 42));
    p.setPen(pen(kGreen, 2.5));
    p.drawPolyline(QPolygonF({QPointF(6, 40), QPointF(20, 34), QPointF(44, 36), QPointF(58, 28)}));
    p.setPen(pen(kLine, 2.5));
    p.drawPolyline(QPolygonF({QPointF(12, 44), QPointF(22, 32), QPointF(42, 32), QPointF(52, 44)}));
}

void intersection(QPainter& p)
{
    p.setPen(pen(QColor(0x47, 0x55, 0x69), 14));
    p.drawLine(QPointF(32, 4), QPointF(32, 60));
    p.drawLine(QPointF(4, 32), QPointF(60, 32));
    p.setPen(QPen(kYellow, 2, Qt::DashLine));
    p.drawLine(QPointF(32, 4), QPointF(32, 60));
    p.drawLine(QPointF(4, 32), QPointF(60, 32));
}

void toolspace(QPainter& p)
{
    p.setPen(pen(kLine, 2));
    p.setBrush(QColor(0x1a, 0x24, 0x38));
    p.drawRect(QRectF(10, 6, 44, 52));
    p.setPen(pen(kGreen, 2));
    for (int k = 0; k < 5; ++k) {
        p.drawLine(QPointF(16 + (k % 2) * 6, 14 + k * 9), QPointF(22 + (k % 2) * 6, 14 + k * 9));
        p.setPen(pen(kLine, 2));
        p.drawLine(QPointF(26 + (k % 2) * 6, 14 + k * 9), QPointF(48, 14 + k * 9));
        p.setPen(pen(kGreen, 2));
    }
}

void folder(QPainter& p, const QColor& c = kGreen)
{
    p.setPen(pen(c.darker(130), 2));
    p.setBrush(c);
    QPainterPath f;
    f.moveTo(6, 16);
    f.lineTo(24, 16);
    f.lineTo(29, 22);
    f.lineTo(58, 22);
    f.lineTo(58, 54);
    f.lineTo(6, 54);
    f.closeSubpath();
    p.drawPath(f);
}

void xmlDoc(QPainter& p, const QColor& badge)
{
    p.setPen(pen(kLine, 2));
    p.setBrush(QColor(0xf1, 0xf5, 0xf9));
    p.drawPolygon(QPolygonF({QPointF(12, 4), QPointF(42, 4), QPointF(54, 16), QPointF(54, 60), QPointF(12, 60)}));
    p.setBrush(badge);
    p.setPen(Qt::NoPen);
    p.drawRect(QRectF(6, 30, 44, 18));
    label(p, QRectF(6, 30, 44, 18), QStringLiteral("XML"), 13, Qt::white);
}

void magnifier(QPainter& p)
{
    p.setPen(pen(kLine, 4));
    p.setBrush(Qt::NoBrush);
    p.drawEllipse(QPointF(36, 28), 14, 14);
    p.drawLine(QPointF(26, 38), QPointF(10, 54));
}

void volume(QPainter& p)
{
    p.setPen(pen(kLine, 1.5));
    p.setBrush(QColor(0xef, 0x44, 0x44, 170));
    p.drawPolygon(QPolygonF({QPointF(6, 30), QPointF(32, 20), QPointF(58, 30), QPointF(32, 40)}));
    p.setBrush(QColor(0x3b, 0x82, 0xf6, 170));
    p.drawPolygon(QPolygonF({QPointF(6, 42), QPointF(32, 32), QPointF(58, 42), QPointF(32, 52)}));
    p.setPen(pen(kYellow, 2.5));
    p.drawLine(QPointF(32, 8), QPointF(32, 56));
}


// ---------------------------------------------------------------- Drenagem (OAC)
// Aterro da rodovia em corte transversal (trapézio), base para os ícones de bueiro.
void embankment(QPainter& p)
{
    p.setPen(pen(kBrown.lighter(130), 2));
    p.setBrush(QColor(0x5a, 0x3d, 0x1e));
    p.drawPolygon(QPolygonF({QPointF(2, 58), QPointF(20, 18), QPointF(44, 18), QPointF(62, 58)}));
    p.setPen(pen(kGray.lighter(150), 4));
    p.drawLine(QPointF(20, 18), QPointF(44, 18)); // pavimento
}

void culvertPipe(QPainter& p, const QPointF& c, double r)
{
    p.setPen(pen(QColor(0xcb, 0xd5, 0xe1), 3));
    p.setBrush(QColor(0x1e, 0x3a, 0x5c));
    p.drawEllipse(c, r, r);
    p.setPen(Qt::NoPen);
    p.setBrush(kBlue);
    p.drawChord(QRectF(c.x() - r + 2, c.y() - r + 2, 2 * r - 4, 2 * r - 4), 200 * 16, 140 * 16); // água
}

void culvertCover(QPainter& p)
{
    embankment(p);
    culvertPipe(p, QPointF(32, 46), 9);
    p.setPen(pen(kYellow, 2.5));
    p.drawLine(QPointF(32, 20), QPointF(32, 35));
    p.drawLine(QPointF(28, 24), QPointF(32, 20));
    p.drawLine(QPointF(36, 24), QPointF(32, 20));
    p.drawLine(QPointF(28, 31), QPointF(32, 35));
    p.drawLine(QPointF(36, 31), QPointF(32, 35));
}

void headwall(QPainter& p)
{
    p.setPen(pen(kLine, 2));
    p.setBrush(QColor(0x94, 0xa3, 0xb8));
    p.drawPolygon(QPolygonF({QPointF(4, 54), QPointF(4, 44), QPointF(16, 20), QPointF(16, 54)}));  // ala esquerda
    p.drawPolygon(QPolygonF({QPointF(60, 54), QPointF(60, 44), QPointF(48, 20), QPointF(48, 54)})); // ala direita
    p.setBrush(QColor(0x64, 0x74, 0x8b));
    p.drawRect(QRectF(16, 12, 32, 42)); // testa
    p.setBrush(QColor(0x47, 0x55, 0x69));
    p.drawRect(QRectF(2, 54, 60, 6)); // soleira
    culvertPipe(p, QPointF(32, 40), 10);
}

} // namespace

// Desenha o ícone civil (nomes "civ_..."). Falso se o nome não é daqui.
bool paintIconCivil(QPainter& p, const QString& name)
{
    if (!name.startsWith(QLatin1String("civ_")))
        return false;
    const QString n = name.mid(4);
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    if (n == QLatin1String("points"))
        points(p);
    else if (n == QLatin1String("pointgroup")) {
        points(p);
        p.setPen(QPen(kLine, 2, Qt::DashLine));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(QRectF(4, 6, 56, 54), 8, 8);
    } else if (n == QLatin1String("surface"))
        tin(p);
    else if (n == QLatin1String("contours"))
        tin(p, true);
    else if (n == QLatin1String("alignment"))
        alignment(p);
    else if (n == QLatin1String("alignobjects")) {
        alignment(p, kLine);
        p.setPen(pen(kRed, 2));
        p.drawLine(QPointF(44, 44), QPointF(58, 58));
        p.drawLine(QPointF(58, 44), QPointF(58, 58));
        p.drawLine(QPointF(44, 58), QPointF(58, 58));
    } else if (n == QLatin1String("profile"))
        profile(p);
    else if (n == QLatin1String("profileview"))
        profile(p, true);
    else if (n == QLatin1String("corridor"))
        corridor(p);
    else if (n == QLatin1String("assembly"))
        assembly(p);
    else if (n == QLatin1String("parcel"))
        parcel(p);
    else if (n == QLatin1String("pipes"))
        pipes(p);
    else if (n == QLatin1String("culvert")) {
        embankment(p);
        culvertPipe(p, QPointF(32, 44), 11);
    } else if (n == QLatin1String("boxculvert")) {
        embankment(p);
        p.setPen(pen(kLine, 3));
        p.setBrush(QColor(0x1e, 0x3a, 0x5c));
        p.drawRect(QRectF(19, 34, 26, 20));
        p.setPen(Qt::NoPen);
        p.setBrush(kBlue);
        p.drawRect(QRectF(21, 46, 22, 6));
    } else if (n == QLatin1String("gutter")) {
        p.setPen(pen(kLine, 2)); // sarjeta triangular com agua
        p.setBrush(QColor(0x94, 0xa3, 0xb8));
        p.drawPolygon(QPolygonF({QPointF(4, 18), QPointF(14, 18), QPointF(30, 42), QPointF(50, 14), QPointF(60, 14), QPointF(32, 56)}));
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0x38, 0xbd, 0xf8));
        p.drawPolygon(QPolygonF({QPointF(21, 28), QPointF(40, 28), QPointF(30, 42)}));
    } else if (n == QLatin1String("headwall"))
        headwall(p);
    else if (n == QLatin1String("bedding")) {
        p.setPen(pen(kLine, 2));
        p.setBrush(QColor(0x94, 0xa3, 0xb8));
        p.drawRect(QRectF(8, 38, 48, 20));
        culvertPipe(p, QPointF(32, 32), 18);
    } else if (n == QLatin1String("collectorbox")) {
        p.setPen(pen(kLine, 2));
        p.setBrush(QColor(0x64, 0x74, 0x8b));
        p.drawPolygon(QPolygonF({QPointF(10, 18), QPointF(42, 18), QPointF(54, 10), QPointF(22, 10)}));
        p.setBrush(QColor(0x47, 0x55, 0x69));
        p.drawRect(QRectF(10, 18, 32, 40));
        p.drawPolygon(QPolygonF({QPointF(42, 18), QPointF(54, 10), QPointF(54, 50), QPointF(42, 58)}));
        p.setPen(pen(kLine, 1.5));
        for (int k = 0; k < 4; ++k)
            p.drawLine(QPointF(14 + 8 * k, 17), QPointF(25 + 8 * k, 11)); // grelha
        p.setBrush(QColor(0x1e, 0x3a, 0x5c));
        p.drawRect(QRectF(16, 28, 18, 7)); // abertura
    } else if (n == QLatin1String("drainlib")) {
        p.setPen(pen(kLine, 2));
        p.setBrush(QColor(0x1d, 0x4e, 0x89));
        p.drawRoundedRect(QRectF(10, 6, 44, 52), 4, 4);
        p.setBrush(QColor(0xe2, 0xe8, 0xf0));
        p.drawRect(QRectF(14, 50, 40, 8)); // folhas
        culvertPipe(p, QPointF(32, 24), 9);
        label(p, QRectF(10, 36, 44, 12), QStringLiteral("DNIT"), 10, kYellow);
    } else if (n == QLatin1String("cover"))
        culvertCover(p);
    else if (n == QLatin1String("culvertlist")) {
        p.setPen(pen(kLine, 2));
        p.setBrush(Qt::NoBrush);
        p.drawRect(QRectF(6, 8, 48, 44));
        for (int k = 1; k < 4; ++k)
            p.drawLine(QPointF(6, 8 + k * 11), QPointF(54, 8 + k * 11));
        p.drawLine(QPointF(22, 8), QPointF(22, 52));
        culvertPipe(p, QPointF(50, 50), 10);
    } else if (n == QLatin1String("culvertcalc")) {
        p.setPen(pen(kLine, 2));
        p.setBrush(QColor(0xe2, 0xe8, 0xf0));
        p.drawRect(QRectF(12, 6, 36, 48));
        p.setPen(pen(kGray, 2));
        for (int k = 0; k < 4; ++k)
            p.drawLine(QPointF(18, 16 + k * 8), QPointF(42, 16 + k * 8));
        p.setPen(pen(kGreen, 4));
        p.drawPolyline(QPolygonF({QPointF(34, 50), QPointF(42, 58), QPointF(58, 38)})); // atende
    } else if (n == QLatin1String("culvertstudy")) {
        p.setPen(pen(kLine, 2));
        p.setBrush(QColor(0xe2, 0xe8, 0xf0));
        p.drawRect(QRectF(6, 8, 44, 44));
        p.setPen(pen(kGray, 1.5));
        for (int k = 1; k < 4; ++k)
            p.drawLine(QPointF(6, 8 + k * 11), QPointF(50, 8 + k * 11));
        p.drawLine(QPointF(20, 8), QPointF(20, 52));
        QPainterPath drop; // gota: vazao
        drop.moveTo(48, 30);
        drop.cubicTo(40, 44, 38, 50, 48, 58);
        drop.cubicTo(58, 50, 56, 44, 48, 30);
        p.setPen(pen(kLine, 1.5));
        p.setBrush(QColor(0x38, 0xbd, 0xf8));
        p.drawPath(drop);
    } else if (n == QLatin1String("culvertsize")) {
        embankment(p);
        culvertPipe(p, QPointF(30, 44), 10);
        p.setPen(pen(QColor(0x38, 0xbd, 0xf8), 4));
        p.drawLine(QPointF(4, 44), QPointF(16, 44));
        p.drawPolyline(QPolygonF({QPointF(11, 39), QPointF(16, 44), QPointF(11, 49)}));
        label(p, QRectF(36, 4, 26, 14), QStringLiteral("Q"), 12, kYellow);
    } else if (n == QLatin1String("editculvert")) {
        embankment(p);
        culvertPipe(p, QPointF(26, 44), 10);
        p.setPen(pen(kYellow, 4));
        p.drawLine(QPointF(40, 52), QPointF(58, 30));
    }
    else if (n == QLatin1String("featureline"))
        featureLine(p);
    else if (n == QLatin1String("grading"))
        grading(p);
    else if (n == QLatin1String("samplelines"))
        section(p, true);
    else if (n == QLatin1String("sectionview"))
        section(p, false);
    else if (n == QLatin1String("intersection"))
        intersection(p);
    else if (n == QLatin1String("toolspace"))
        toolspace(p);
    else if (n == QLatin1String("folder"))
        folder(p);
    else if (n == QLatin1String("shortcut")) {
        folder(p, kBlue);
        p.setPen(pen(Qt::white, 3));
        p.drawLine(QPointF(22, 46), QPointF(40, 30));
        p.drawLine(QPointF(40, 30), QPointF(30, 30));
        p.drawLine(QPointF(40, 30), QPointF(40, 40));
    } else if (n == QLatin1String("landxmlin"))
        xmlDoc(p, kGreen);
    else if (n == QLatin1String("landxmlout"))
        xmlDoc(p, kBlue);
    else if (n == QLatin1String("civil3d")) {
        xmlDoc(p, kOrange);
        label(p, QRectF(12, 8, 40, 18), QStringLiteral("C3D"), 11, QColor(0x1e, 0x29, 0x3b));
    } else if (n == QLatin1String("survey")) {
        p.setPen(pen(kLine, 2.5));
        p.drawLine(QPointF(32, 30), QPointF(16, 58));
        p.drawLine(QPointF(32, 30), QPointF(48, 58));
        p.drawLine(QPointF(32, 30), QPointF(32, 58));
        p.setBrush(kYellow);
        p.drawRect(QRectF(22, 14, 20, 14));
    } else if (n == QLatin1String("labels")) {
        alignment(p, kRed.darker(130));
        p.setPen(pen(kLine, 1.5));
        p.setBrush(QColor(0x1a, 0x24, 0x38));
        p.drawRect(QRectF(26, 40, 34, 16));
        label(p, QRectF(26, 40, 34, 16), QStringLiteral("0+20"), 10, kYellow);
    } else if (n == QLatin1String("tables")) {
        p.setPen(pen(kLine, 2));
        p.setBrush(Qt::NoBrush);
        p.drawRect(QRectF(8, 10, 48, 44));
        for (int k = 1; k < 4; ++k)
            p.drawLine(QPointF(8, 10 + k * 11), QPointF(56, 10 + k * 11));
        p.drawLine(QPointF(24, 10), QPointF(24, 54));
    } else if (n == QLatin1String("inquiry"))
        magnifier(p);
    else if (n == QLatin1String("volumes"))
        volume(p);
    else if (n == QLatin1String("hydrology")) {
        tin(p, true);
        p.setPen(pen(kBlue, 3));
        p.drawPolyline(QPolygonF({QPointF(52, 10), QPointF(44, 24), QPointF(34, 40)}));
    } else if (n == QLatin1String("geolocation")) {
        p.setPen(pen(kRed.darker(120), 2));
        p.setBrush(kRed);
        QPainterPath pin;
        pin.moveTo(32, 58);
        pin.cubicTo(16, 36, 14, 26, 18, 18);
        pin.arcTo(QRectF(16, 6, 32, 30), 210, -240);
        pin.cubicTo(50, 26, 48, 36, 32, 58);
        p.drawPath(pin);
        p.setBrush(Qt::white);
        p.drawEllipse(QPointF(32, 21), 6, 6);
    } else {
        label(p, QRectF(0, 0, 64, 64), n.left(3).toUpper(), 16, kLine);
    }
    p.restore();
    return true;
}
