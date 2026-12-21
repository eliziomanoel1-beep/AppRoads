// Ícones da modelagem 3D (abas Home 3D, Solid, Surface, Mesh e Visualize). Sólidos em azul
// com três tons (topo claro, lados mais escuros), como os do AutoCAD, no traço do InfoModel.
#include <QHash>
#include <QPainter>
#include <QPainterPath>
#include <QPolygonF>
#include <QString>

#include <cmath>

namespace {

const QColor kTop(0x9c, 0xcc, 0xf4), kLeft(0x4e, 0x96, 0xdc), kRight(0x2f, 0x74, 0xbc);
const QColor kLine(0xcb, 0xd5, 0xe1), kGreen(0x2b, 0xc4, 0x6a), kYellow(0xff, 0xd2, 0x1f), kRedC(0xf8, 0x71, 0x71);
const QColor kSurf(0xe8, 0x9a, 0x4a), kSurfDark(0xc0, 0x6c, 0x22); // superfícies em laranja
const QColor kMeshC(0xe8, 0xc4, 0x4a), kMeshDark(0xb8, 0x92, 0x22); // malhas em amarelo
constexpr double kPi3 = 3.14159265358979323846;

QPen edge(double w = 2.0) { return QPen(QColor(0x1e, 0x3a, 0x5c), w, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin); }

void poly(QPainter& p, std::initializer_list<QPointF> pts, const QColor& fill)
{
    p.setBrush(fill);
    p.drawPolygon(QPolygonF(QVector<QPointF>(pts)));
}

// Caixa isométrica: canto da frente embaixo em (cx, cy), tamanhos em pixels.
void box(QPainter& p, double cx, double cy, double w, double d, double h, const QColor& top = kTop, const QColor& left = kLeft,
         const QColor& right = kRight)
{
    p.setPen(edge());
    const double c = std::cos(kPi3 / 6), s = 0.5;
    const QPointF f(cx, cy), l(cx - w * c, cy - w * s), r(cx + d * c, cy - d * s), b(cx - w * c + d * c, cy - w * s - d * s);
    const QPointF up(0, -h);
    poly(p, {f, l, l + up, f + up}, left);
    poly(p, {f, r, r + up, f + up}, right);
    poly(p, {f + up, l + up, b + up, r + up}, top);
}

void cylinder(QPainter& p, double cx, double top, double rx, double ry, double h, const QColor& side = kLeft,
              const QColor& cap = kTop)
{
    p.setPen(edge());
    QPainterPath body;
    body.moveTo(cx - rx, top);
    body.lineTo(cx - rx, top + h);
    body.arcTo(QRectF(cx - rx, top + h - ry, 2 * rx, 2 * ry), 180, 180);
    body.lineTo(cx + rx, top);
    body.closeSubpath();
    QLinearGradient g(cx - rx, 0, cx + rx, 0);
    g.setColorAt(0, side.lighter(115));
    g.setColorAt(1, side.darker(130));
    p.setBrush(g);
    p.drawPath(body);
    p.setBrush(cap);
    p.drawEllipse(QRectF(cx - rx, top - ry, 2 * rx, 2 * ry));
}

void sphere(QPainter& p, QPointF c, double r, const QColor& col = kLeft)
{
    p.setPen(edge());
    QRadialGradient g(c + QPointF(-r * 0.35, -r * 0.35), r * 1.3);
    g.setColorAt(0, col.lighter(160));
    g.setColorAt(1, col.darker(130));
    p.setBrush(g);
    p.drawEllipse(c, r, r);
}

void arrowTo(QPainter& p, QPointF a, QPointF b, const QColor& col, double w = 3)
{
    p.setPen(QPen(col, w, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.drawLine(a, b);
    const double ang = std::atan2(b.y() - a.y(), b.x() - a.x());
    const double L = 8;
    p.setBrush(col);
    poly(p, {b, b - QPointF(L * std::cos(ang - 0.45), L * std::sin(ang - 0.45)), b - QPointF(L * std::cos(ang + 0.45), L * std::sin(ang + 0.45))}, col);
}

// Retângulo plano (perfil 2D) em perspectiva.
void flat(QPainter& p, double cx, double cy, double w, double d, const QColor& col, bool dashed = false)
{
    const double c = std::cos(kPi3 / 6), s = 0.5;
    const QPointF f(cx, cy), l(cx - w * c, cy - w * s), r(cx + d * c, cy - d * s), b(cx - w * c + d * c, cy - w * s - d * s);
    p.setPen(QPen(dashed ? kLine : QColor(0x1e, 0x3a, 0x5c), 2, dashed ? Qt::DashLine : Qt::SolidLine));
    poly(p, {f, l, b, r}, col);
}

void axes(QPainter& p, QPointF o, double L, bool labels)
{
    arrowTo(p, o, o + QPointF(L, 0), kRedC);
    arrowTo(p, o, o + QPointF(-L * 0.55, -L * 0.75), kGreen);
    arrowTo(p, o, o + QPointF(0, -L), QColor(0x60, 0xa5, 0xfa));
    if (labels) {
        QFont f(QStringLiteral("Arial"));
        f.setPixelSize(13);
        f.setBold(true);
        p.setFont(f);
        p.setPen(kLine);
        p.drawText(QPointF(o.x() + L - 4, o.y() + 14), QStringLiteral("X"));
    }
}

void badge(QPainter& p, QPointF c, const QString& t, const QColor& col)
{
    p.setPen(Qt::NoPen);
    p.setBrush(col);
    p.drawEllipse(c, 10, 10);
    QFont f(QStringLiteral("Arial"));
    f.setPixelSize(14);
    f.setBold(true);
    p.setFont(f);
    p.setPen(QColor(15, 23, 42));
    p.drawText(QRectF(c.x() - 10, c.y() - 10, 20, 20), Qt::AlignCenter, t);
}

void label(QPainter& p, const QRectF& r, const QString& t, int px, const QColor& col)
{
    QFont f(QStringLiteral("Arial"));
    f.setPixelSize(px);
    f.setBold(true);
    p.setFont(f);
    p.setPen(col);
    p.drawText(r, Qt::AlignCenter, t);
}

void meshGrid(QPainter& p, double cx, double cy, double w, double d, double h)
{
    box(p, cx, cy, w, d, h, kMeshC.lighter(120), kMeshC, kMeshDark);
    p.setPen(QPen(QColor(0x5a, 0x40, 0x0a), 1.2));
    const double c = std::cos(kPi3 / 6), s = 0.5;
    for (int k = 1; k < 3; ++k) {
        const double t = k / 3.0;
        p.drawLine(QPointF(cx - w * c * t, cy - w * s * t), QPointF(cx - w * c * t, cy - w * s * t - h));
        p.drawLine(QPointF(cx + d * c * t, cy - d * s * t), QPointF(cx + d * c * t, cy - d * s * t - h));
        p.drawLine(QPointF(cx, cy - h * t), QPointF(cx - w * c, cy - w * s - h * t));
        p.drawLine(QPointF(cx, cy - h * t), QPointF(cx + d * c, cy - d * s - h * t));
    }
}

void ucsBase(QPainter& p) { axes(p, QPointF(18, 50), 34, false); }

} // namespace

// Desenha o ícone 3D (nomes "s3_...", "gear", "group"). Falso se o nome não é daqui.
bool paintIcon3D(QPainter& p, const QString& name)
{
    p.save();
    const QString n = name.startsWith(QLatin1String("s3_")) ? name.mid(3) : name;
    bool ok = true;
    if (name == QLatin1String("gear")) {
        p.setPen(QPen(kLine, 4));
        p.setBrush(Qt::NoBrush);
        for (int k = 0; k < 8; ++k) {
            const double a = k * kPi3 / 4;
            p.drawLine(QPointF(32 + 16 * std::cos(a), 32 + 16 * std::sin(a)), QPointF(32 + 25 * std::cos(a), 32 + 25 * std::sin(a)));
        }
        p.drawEllipse(QPointF(32, 32), 15, 15);
        p.setBrush(kGreen);
        p.setPen(Qt::NoPen);
        p.drawEllipse(QPointF(32, 32), 6, 6);
    } else if (name == QLatin1String("group")) {
        p.setPen(QPen(kLine, 2, Qt::DashLine));
        p.drawRect(QRectF(6, 8, 52, 48));
        box(p, 26, 50, 10, 10, 16);
        sphere(p, QPointF(44, 34), 10);
    } else if (!name.startsWith(QLatin1String("s3_"))) {
        ok = false;
    } else if (n == QLatin1String("box")) {
        box(p, 30, 58, 22, 24, 26);
    } else if (n == QLatin1String("cylinder")) {
        cylinder(p, 32, 16, 20, 8, 34);
    } else if (n == QLatin1String("cone")) {
        p.setPen(edge());
        QPainterPath c;
        c.moveTo(32, 6);
        c.lineTo(12, 48);
        c.arcTo(QRectF(12, 40, 40, 16), 180, 180);
        c.closeSubpath();
        QLinearGradient g(12, 0, 52, 0);
        g.setColorAt(0, kLeft.lighter(120));
        g.setColorAt(1, kRight.darker(110));
        p.setBrush(g);
        p.drawPath(c);
    } else if (n == QLatin1String("sphere")) {
        sphere(p, QPointF(32, 32), 24);
    } else if (n == QLatin1String("pyramid")) {
        p.setPen(edge());
        poly(p, {QPointF(32, 6), QPointF(10, 46), QPointF(30, 58)}, kLeft);
        poly(p, {QPointF(32, 6), QPointF(30, 58), QPointF(56, 44)}, kRight);
    } else if (n == QLatin1String("wedge")) {
        p.setPen(edge());
        poly(p, {QPointF(30, 58), QPointF(8, 46), QPointF(8, 18)}, kLeft);
        poly(p, {QPointF(30, 58), QPointF(56, 44), QPointF(34, 32), QPointF(8, 18), QPointF(8, 46)}, kRight);
        poly(p, {QPointF(8, 18), QPointF(34, 32), QPointF(56, 44), QPointF(30, 58)}, kTop);
    } else if (n == QLatin1String("torus")) {
        p.setPen(edge());
        QPainterPath t;
        t.addEllipse(QRectF(4, 18, 56, 32));
        t.addEllipse(QRectF(20, 28, 24, 10));
        QLinearGradient g(0, 18, 0, 50);
        g.setColorAt(0, kTop);
        g.setColorAt(1, kRight);
        p.setBrush(g);
        p.drawPath(t);
    } else if (n == QLatin1String("polysolid")) {
        box(p, 18, 58, 8, 30, 26);
        box(p, 44, 45, 22, 8, 26);
    } else if (n == QLatin1String("extrude")) {
        flat(p, 30, 60, 20, 22, QColor(0x2b, 0xc4, 0x6a, 120), true);
        box(p, 30, 50, 20, 22, 22);
        arrowTo(p, QPointF(30, 24), QPointF(30, 4), kGreen);
    } else if (n == QLatin1String("presspull")) {
        flat(p, 30, 60, 22, 22, QColor(0x2b, 0xc4, 0x6a, 140));
        box(p, 30, 46, 12, 12, 12);
        arrowTo(p, QPointF(48, 40), QPointF(48, 10), kGreen);
        arrowTo(p, QPointF(48, 26), QPointF(48, 50), kGreen);
    } else if (n == QLatin1String("revolve")) {
        p.setPen(QPen(kLine, 2, Qt::DashDotLine));
        p.drawLine(QPointF(32, 2), QPointF(32, 62));
        p.setPen(edge());
        QPainterPath vase;
        vase.moveTo(12, 14);
        vase.cubicTo(24, 26, 6, 44, 16, 56);
        vase.lineTo(48, 56);
        vase.cubicTo(58, 44, 40, 26, 52, 14);
        vase.closeSubpath();
        QLinearGradient g(12, 0, 52, 0);
        g.setColorAt(0, kLeft.lighter(130));
        g.setColorAt(1, kRight);
        p.setBrush(g);
        p.drawPath(vase);
        p.setBrush(kTop);
        p.drawEllipse(QRectF(12, 10, 40, 8));
    } else if (n == QLatin1String("sweep")) {
        p.setPen(QPen(kLine, 2, Qt::DashLine));
        QPainterPath path;
        path.moveTo(8, 54);
        path.cubicTo(20, 10, 44, 60, 56, 12);
        p.drawPath(path);
        p.setPen(QPen(kLeft, 9, Qt::SolidLine, Qt::RoundCap));
        p.drawPath(path);
        p.setPen(QPen(kTop, 3, Qt::SolidLine, Qt::RoundCap));
        p.drawPath(path);
        p.setPen(edge());
        p.setBrush(kGreen);
        p.drawEllipse(QPointF(8, 54), 7, 5);
    } else if (n == QLatin1String("loft")) {
        p.setPen(edge());
        poly(p, {QPointF(10, 56), QPointF(22, 10), QPointF(42, 10), QPointF(54, 56)}, kLeft);
        p.setBrush(kTop);
        p.drawEllipse(QRectF(22, 6, 20, 8));
        p.setPen(QPen(kGreen, 3));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(QRectF(10, 50, 44, 12));
        p.drawEllipse(QRectF(16, 30, 32, 10));
    } else if (n == QLatin1String("union") || n == QLatin1String("subtract") || n == QLatin1String("intersect")) {
        p.setPen(edge());
        const QRectF a(6, 18, 32, 32), b(26, 14, 32, 32);
        QPainterPath pa, pb;
        pa.addRect(a);
        pb.addEllipse(b);
        QPainterPath result = n == QLatin1String("union") ? pa.united(pb) : n == QLatin1String("subtract") ? pa.subtracted(pb) : pa.intersected(pb);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(kLine, 1.5, Qt::DashLine));
        p.drawRect(a);
        p.drawEllipse(b);
        p.setPen(edge());
        QLinearGradient g(0, 14, 0, 50);
        g.setColorAt(0, kTop);
        g.setColorAt(1, kRight);
        p.setBrush(g);
        p.drawPath(result);
    } else if (n == QLatin1String("slice")) {
        box(p, 30, 60, 22, 22, 24);
        p.setPen(QPen(kRedC, 2));
        poly(p, {QPointF(4, 30), QPointF(42, 12), QPointF(60, 32), QPointF(22, 50)}, QColor(0xf8, 0x71, 0x71, 110));
    } else if (n == QLatin1String("thicken")) {
        box(p, 32, 56, 24, 24, 8, kSurf.lighter(115), kSurf, kSurfDark);
        arrowTo(p, QPointF(32, 30), QPointF(32, 6), kGreen);
    } else if (n == QLatin1String("imprint")) {
        box(p, 30, 60, 22, 22, 24);
        p.setPen(QPen(kGreen, 3));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(QRectF(22, 20, 18, 9));
    } else if (n == QLatin1String("interfere")) {
        box(p, 24, 58, 16, 16, 24);
        box(p, 42, 50, 16, 16, 24, kTop, QColor(0xf8, 0x71, 0x71), QColor(0xc0, 0x40, 0x40));
    } else if (n == QLatin1String("extractedges")) {
        p.setPen(QPen(kLine, 2, Qt::DashLine));
        p.setBrush(Qt::NoBrush);
        p.drawRect(QRectF(10, 22, 30, 30));
        p.setPen(QPen(kGreen, 3));
        p.drawLine(QPointF(10, 22), QPointF(26, 10));
        p.drawLine(QPointF(26, 10), QPointF(56, 10));
        p.drawLine(QPointF(56, 10), QPointF(56, 40));
        p.drawLine(QPointF(56, 40), QPointF(40, 52));
    } else if (n == QLatin1String("offsetedge")) {
        flat(p, 32, 60, 24, 24, kTop);
        p.setPen(QPen(kGreen, 3));
        p.setBrush(Qt::NoBrush);
        p.drawPolygon(QPolygonF({QPointF(32, 52), QPointF(14, 42), QPointF(32, 32), QPointF(50, 42)}));
    } else if (n == QLatin1String("filletedge") || n == QLatin1String("chamferedge")) {
        p.setPen(edge());
        QPainterPath s;
        s.moveTo(10, 58);
        s.lineTo(10, 26);
        if (n == QLatin1String("filletedge"))
            s.quadTo(10, 10, 26, 10);
        else
            s.lineTo(26, 10);
        s.lineTo(56, 10);
        s.lineTo(56, 58);
        s.closeSubpath();
        QLinearGradient g(0, 10, 64, 58);
        g.setColorAt(0, kTop);
        g.setColorAt(1, kRight);
        p.setBrush(g);
        p.drawPath(s);
        p.setPen(QPen(kGreen, 3));
        p.setBrush(Qt::NoBrush);
        QPainterPath e;
        e.moveTo(10, 26);
        if (n == QLatin1String("filletedge"))
            e.quadTo(10, 10, 26, 10);
        else
            e.lineTo(26, 10);
        p.drawPath(e);
    } else if (n == QLatin1String("taperfaces")) {
        p.setPen(edge());
        poly(p, {QPointF(14, 58), QPointF(22, 14), QPointF(50, 14), QPointF(54, 58)}, kLeft);
        arrowTo(p, QPointF(14, 30), QPointF(24, 18), kGreen);
    } else if (n == QLatin1String("extrudefaces")) {
        box(p, 30, 60, 22, 22, 18);
        poly(p, {QPointF(30, 24), QPointF(11, 13), QPointF(30, 2), QPointF(49, 13)}, QColor(0x2b, 0xc4, 0x6a, 170));
    } else if (n == QLatin1String("shell")) {
        box(p, 30, 60, 22, 22, 26);
        p.setPen(edge(1.5));
        poly(p, {QPointF(30, 30), QPointF(15, 22), QPointF(30, 14), QPointF(45, 22)}, QColor(0x1e, 0x3a, 0x5c));
    } else if (n == QLatin1String("separate")) {
        box(p, 22, 58, 14, 14, 20);
        box(p, 46, 44, 12, 12, 18);
    } else if (n == QLatin1String("sectionplane") || n == QLatin1String("livesection") || n == QLatin1String("gensection")
               || n == QLatin1String("jog")) {
        box(p, 30, 60, 20, 22, 24);
        p.setPen(QPen(QColor(0x60, 0xa5, 0xfa), 2));
        poly(p, {QPointF(20, 4), QPointF(44, 16), QPointF(44, 60), QPointF(20, 48)}, QColor(0x60, 0xa5, 0xfa, 120));
        if (n == QLatin1String("livesection"))
            badge(p, QPointF(52, 12), QStringLiteral("L"), kGreen);
        else if (n == QLatin1String("gensection"))
            badge(p, QPointF(52, 12), QStringLiteral("2D"), kYellow);
        else if (n == QLatin1String("jog"))
            badge(p, QPointF(52, 12), QStringLiteral("+"), kGreen);
    } else if (n == QLatin1String("history")) {
        box(p, 30, 58, 20, 20, 24);
        p.setPen(QPen(kGreen, 3));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(QPointF(48, 16), 12, 12);
        p.drawLine(QPointF(48, 16), QPointF(48, 9));
        p.drawLine(QPointF(48, 16), QPointF(53, 19));
    } else if (n.startsWith(QLatin1String("3d"))) {
        box(p, 30, 58, 16, 16, 18);
        const QPointF o(36, 34);
        if (n == QLatin1String("3dmove") || n == QLatin1String("3dscale")) {
            arrowTo(p, o, o + QPointF(24, 6), kRedC);
            arrowTo(p, o, o + QPointF(-4, -28), QColor(0x60, 0xa5, 0xfa));
            arrowTo(p, o, o + QPointF(-22, 8), kGreen);
            if (n == QLatin1String("3dscale"))
                badge(p, QPointF(52, 54), QStringLiteral("S"), kYellow);
        } else if (n == QLatin1String("3drotate")) {
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(kRedC, 3));
            p.drawEllipse(QRectF(10, 20, 44, 18));
            p.setPen(QPen(kGreen, 3));
            p.drawEllipse(QRectF(24, 6, 18, 44));
        } else if (n == QLatin1String("3dalign")) {
            arrowTo(p, QPointF(46, 54), QPointF(54, 18), kGreen);
        } else if (n == QLatin1String("3dmirror")) {
            p.setPen(QPen(QColor(0x60, 0xa5, 0xfa), 2));
            poly(p, {QPointF(44, 4), QPointF(60, 12), QPointF(60, 56), QPointF(44, 48)}, QColor(0x60, 0xa5, 0xfa, 110));
        } else if (n == QLatin1String("3darray")) {
            box(p, 50, 46, 10, 10, 14);
            box(p, 50, 26, 10, 10, 14);
        }
    } else if (n == QLatin1String("ucs") || n.startsWith(QLatin1String("ucs"))) {
        ucsBase(p);
        const QString v = n.mid(3);
        if (v == QLatin1String("world"))
            badge(p, QPointF(48, 16), QStringLiteral("W"), kYellow);
        else if (v == QLatin1String("3p"))
            badge(p, QPointF(48, 16), QStringLiteral("3"), kYellow);
        else if (v == QLatin1String("face"))
            poly(p, {QPointF(36, 8), QPointF(58, 8), QPointF(58, 28), QPointF(36, 28)}, kTop);
        else if (v == QLatin1String("object"))
            sphere(p, QPointF(48, 18), 10);
        else if (v == QLatin1String("view"))
            badge(p, QPointF(48, 16), QStringLiteral("V"), kYellow);
        else if (!v.isEmpty())
            badge(p, QPointF(48, 16), v.toUpper(), kGreen);
    } else if (n == QLatin1String("smooth") || n == QLatin1String("smoothmore") || n == QLatin1String("smoothless")) {
        p.setPen(edge());
        QRadialGradient g(QPointF(26, 24), 34);
        g.setColorAt(0, kMeshC.lighter(140));
        g.setColorAt(1, kMeshDark);
        p.setBrush(g);
        p.drawEllipse(QPointF(32, 34), 24, 24);
        p.setPen(QPen(QColor(0x5a, 0x40, 0x0a), 1.2));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(QRectF(8, 26, 48, 16));
        p.drawEllipse(QRectF(20, 10, 24, 48));
        if (n != QLatin1String("smooth"))
            badge(p, QPointF(52, 12), n == QLatin1String("smoothmore") ? QStringLiteral("+") : QStringLiteral("−"), kGreen);
    } else if (n == QLatin1String("refine") || n == QLatin1String("split") || n == QLatin1String("merge") || n == QLatin1String("cap")
               || n == QLatin1String("collapse") || n == QLatin1String("spin") || n == QLatin1String("crease")
               || n == QLatin1String("uncrease") || n == QLatin1String("tomesh")) {
        meshGrid(p, 30, 58, 20, 22, 26);
        const QString tag = n == QLatin1String("refine") ? QStringLiteral("+") : n == QLatin1String("split") ? QStringLiteral("/")
                          : n == QLatin1String("merge") ? QStringLiteral("M") : n == QLatin1String("cap") ? QStringLiteral("C")
                          : n == QLatin1String("collapse") ? QStringLiteral("•") : n == QLatin1String("spin") ? QStringLiteral("↻")
                          : n == QLatin1String("crease") ? QStringLiteral("∧") : n == QLatin1String("uncrease") ? QStringLiteral("×")
                                                                                  : QStringLiteral("⇢");
        badge(p, QPointF(52, 12), tag, n == QLatin1String("uncrease") ? kRedC : kGreen);
    } else if (n == QLatin1String("tosolid")) {
        meshGrid(p, 22, 58, 14, 14, 18);
        box(p, 46, 40, 12, 12, 16);
    } else if (n == QLatin1String("tosurface")) {
        meshGrid(p, 22, 58, 14, 14, 18);
        flat(p, 48, 40, 14, 14, kSurf);
    } else if (n == QLatin1String("revsurf") || n == QLatin1String("edgesurf") || n == QLatin1String("rulesurf")
               || n == QLatin1String("tabsurf") || n == QLatin1String("network") || n == QLatin1String("planar")
               || n == QLatin1String("blend") || n == QLatin1String("patch") || n == QLatin1String("offsetsurf")
               || n == QLatin1String("surffillet") || n == QLatin1String("untrim") || n == QLatin1String("sculpt")
               || n == QLatin1String("nurbs") || n == QLatin1String("associativity") || n == QLatin1String("isolines")
               || n == QLatin1String("autotrim") || n.startsWith(QLatin1String("proj")) || n.startsWith(QLatin1String("cv"))) {
        const bool mesh = n == QLatin1String("revsurf") || n == QLatin1String("edgesurf") || n == QLatin1String("rulesurf")
                          || n == QLatin1String("tabsurf");
        const QColor a = mesh ? kMeshC : kSurf, b = mesh ? kMeshDark : kSurfDark;
        p.setPen(edge());
        QPainterPath s;
        s.moveTo(6, 44);
        s.cubicTo(20, 30, 34, 56, 46, 40);
        s.lineTo(58, 22);
        s.cubicTo(46, 34, 34, 12, 20, 26);
        s.closeSubpath();
        QLinearGradient g(0, 20, 0, 56);
        g.setColorAt(0, a.lighter(115));
        g.setColorAt(1, b);
        p.setBrush(g);
        p.drawPath(s);
        if (n == QLatin1String("network") || n == QLatin1String("isolines") || mesh) {
            p.setPen(QPen(mesh ? QColor(0x5a, 0x40, 0x0a) : kGreen, 1.5));
            p.drawLine(QPointF(18, 40), QPointF(30, 24));
            p.drawLine(QPointF(32, 46), QPointF(42, 30));
        }
        if (n.startsWith(QLatin1String("cv"))) {
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(0xc0, 0x84, 0xfc));
            for (const QPointF& q : {QPointF(10, 40), QPointF(24, 30), QPointF(38, 42), QPointF(52, 26)})
                p.drawRect(QRectF(q.x() - 3, q.y() - 3, 6, 6));
            if (n == QLatin1String("cvhide"))
                badge(p, QPointF(52, 52), QStringLiteral("×"), kRedC);
            else if (n == QLatin1String("cvadd"))
                badge(p, QPointF(52, 52), QStringLiteral("+"), kGreen);
            else if (n == QLatin1String("cvremove"))
                badge(p, QPointF(52, 52), QStringLiteral("−"), kRedC);
            else if (n == QLatin1String("cvrebuild"))
                badge(p, QPointF(52, 52), QStringLiteral("↻"), kGreen);
            else if (n == QLatin1String("cvbar"))
                arrowTo(p, QPointF(38, 42), QPointF(38, 10), kGreen);
        } else if (n.startsWith(QLatin1String("proj")) || n == QLatin1String("autotrim")) {
            arrowTo(p, QPointF(32, 4), QPointF(32, 30), kGreen);
        } else if (n == QLatin1String("untrim") || n == QLatin1String("sculpt") || n == QLatin1String("nurbs")
                   || n == QLatin1String("associativity") || n == QLatin1String("blend") || n == QLatin1String("patch")
                   || n == QLatin1String("offsetsurf") || n == QLatin1String("surffillet") || n == QLatin1String("planar")) {
            static const QHash<QString, QString> tags = {{"untrim", "U"}, {"sculpt", "S"}, {"nurbs", "N"}, {"associativity", "∞"},
                                                         {"blend", "B"}, {"patch", "P"}, {"offsetsurf", "O"}, {"surffillet", "F"},
                                                         {"planar", "□"}};
            badge(p, QPointF(14, 14), tags.value(n), kGreen);
        }
    } else if (n == QLatin1String("culling")) {
        p.setPen(QPen(kLine, 2));
        p.setBrush(Qt::NoBrush);
        for (int k = 0; k < 3; ++k)
            p.drawRect(QRectF(10 + k * 8, 26 - k * 8, 28, 28));
        poly(p, {QPointF(10, 26), QPointF(38, 26), QPointF(38, 54), QPointF(10, 54)}, QColor(0x60, 0xa5, 0xfa, 140));
    } else if (n == QLatin1String("nofilter")) {
        box(p, 30, 58, 22, 22, 26, QColor(0xbf, 0xdb, 0xfe), QColor(0x93, 0xc5, 0xfd), QColor(0x60, 0xa5, 0xfa));
    } else if (n == QLatin1String("camera")) {
        p.setPen(edge());
        p.setBrush(kLeft);
        p.drawRoundedRect(QRectF(8, 22, 36, 26), 4, 4);
        poly(p, {QPointF(44, 30), QPointF(58, 22), QPointF(58, 48), QPointF(44, 40)}, kRight);
    } else if (n == QLatin1String("motionpath") || n == QLatin1String("fly")) {
        p.setPen(QPen(kLine, 2, Qt::DashLine));
        QPainterPath path;
        path.moveTo(6, 54);
        path.cubicTo(20, 20, 40, 60, 56, 16);
        p.setBrush(Qt::NoBrush);
        p.drawPath(path);
        if (n == QLatin1String("fly")) {
            p.setPen(edge());
            poly(p, {QPointF(56, 12), QPointF(36, 22), QPointF(44, 26), QPointF(40, 36)}, kTop);
        } else {
            p.setPen(edge());
            p.setBrush(kLeft);
            p.drawRoundedRect(QRectF(22, 22, 22, 16), 3, 3);
            poly(p, {QPointF(44, 26), QPointF(54, 20), QPointF(54, 40), QPointF(44, 34)}, kRight);
        }
    } else if (n == QLatin1String("walk")) {
        p.setPen(QPen(kLine, 4, Qt::SolidLine, Qt::RoundCap));
        p.drawEllipse(QPointF(32, 10), 5, 5);
        p.drawLine(QPointF(32, 16), QPointF(30, 36));
        p.drawLine(QPointF(30, 36), QPointF(20, 56));
        p.drawLine(QPointF(30, 36), QPointF(42, 56));
        p.drawLine(QPointF(31, 22), QPointF(18, 30));
        p.drawLine(QPointF(31, 22), QPointF(44, 28));
    } else if (n == QLatin1String("visualstyles") || n == QLatin1String("xray") || n == QLatin1String("shadows")
               || n == QLatin1String("materialmode")) {
        if (n == QLatin1String("shadows")) {
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(0, 0, 0, 90));
            p.drawEllipse(QRectF(12, 46, 44, 12));
        }
        const QColor alpha = n == QLatin1String("xray") ? QColor(0x60, 0xa5, 0xfa, 90) : kLeft;
        sphere(p, QPointF(30, 30), 20, alpha);
        if (n == QLatin1String("visualstyles"))
            box(p, 48, 60, 10, 10, 14);
        if (n == QLatin1String("materialmode")) {
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(0xc0, 0x84, 0xfc));
            p.drawRect(QRectF(22, 22, 8, 8));
            p.drawRect(QRectF(30, 30, 8, 8));
        }
    } else if (n == QLatin1String("pointlight") || n == QLatin1String("spotlight") || n == QLatin1String("distantlight")
               || n == QLatin1String("lightlist") || n == QLatin1String("sun") || n == QLatin1String("sunprops")) {
        const bool sunIcon = n.startsWith(QLatin1String("sun"));
        p.setPen(QPen(kYellow, 3, Qt::SolidLine, Qt::RoundCap));
        for (int k = 0; k < 8; ++k) {
            const double a = k * kPi3 / 4;
            p.drawLine(QPointF(30 + 16 * std::cos(a), 30 + 16 * std::sin(a)), QPointF(30 + 24 * std::cos(a), 30 + 24 * std::sin(a)));
        }
        p.setPen(Qt::NoPen);
        p.setBrush(sunIcon ? QColor(0xfb, 0xbf, 0x24) : kYellow);
        p.drawEllipse(QPointF(30, 30), 12, 12);
        if (n == QLatin1String("spotlight"))
            poly(p, {QPointF(30, 30), QPointF(14, 62), QPointF(46, 62)}, QColor(0xff, 0xd2, 0x1f, 90));
        else if (n == QLatin1String("distantlight"))
            arrowTo(p, QPointF(44, 44), QPointF(60, 60), kYellow);
        else if (n == QLatin1String("lightlist") || n == QLatin1String("sunprops"))
            badge(p, QPointF(52, 52), QStringLiteral("≡"), kGreen);
    } else if (n.startsWith(QLatin1String("material"))) {
        sphere(p, QPointF(30, 30), 20, QColor(0xc0, 0x84, 0xfc));
        if (n == QLatin1String("materialedit"))
            badge(p, QPointF(52, 52), QStringLiteral("✎"), kGreen);
        else if (n == QLatin1String("materialattach"))
            badge(p, QPointF(52, 52), QStringLiteral("L"), kGreen);
        else if (n == QLatin1String("materialmap"))
            badge(p, QPointF(52, 52), QStringLiteral("#"), kGreen);
    } else if (n.startsWith(QLatin1String("render"))) {
        p.setPen(edge());
        p.setBrush(QColor(0x33, 0x41, 0x55));
        p.drawRect(QRectF(6, 12, 52, 40));
        sphere(p, QPointF(32, 32), 13, QColor(0xfb, 0x92, 0x3c));
        if (n == QLatin1String("renderpresets"))
            badge(p, QPointF(52, 52), QStringLiteral("Q"), kGreen);
        else if (n == QLatin1String("renderwindow"))
            badge(p, QPointF(52, 52), QStringLiteral("⚙"), kGreen);
    } else if (n == QLatin1String("analysis") || n == QLatin1String("zebra") || n == QLatin1String("curvature") || n == QLatin1String("draft")) {
        p.setPen(edge());
        QPainterPath s;
        s.addEllipse(QRectF(8, 12, 48, 40));
        p.setClipPath(s);
        if (n == QLatin1String("zebra")) {
            for (int k = 0; k < 8; ++k) {
                p.fillRect(QRectF(8 + k * 6, 0, 3, 64), QColor(20, 20, 20));
                p.fillRect(QRectF(11 + k * 6, 0, 3, 64), QColor(240, 240, 240));
            }
        } else {
            QLinearGradient g(8, 0, 56, 0);
            g.setColorAt(0, QColor(0x3b, 0x82, 0xf6));
            g.setColorAt(0.5, QColor(0x22, 0xc5, 0x5e));
            g.setColorAt(1, QColor(0xef, 0x44, 0x44));
            p.fillRect(QRectF(0, 0, 64, 64), g);
        }
        p.setClipping(false);
        p.setBrush(Qt::NoBrush);
        p.drawPath(s);
    } else {
        // Sem desenho próprio: cubo com a inicial.
        box(p, 30, 58, 20, 20, 24);
        label(p, QRectF(0, 0, 64, 20), n.left(3).toUpper(), 12, kLine);
    }
    p.restore();
    return ok;
}
