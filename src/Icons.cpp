#include "Icons.h"

#include <QHash>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>

#include <cmath>

namespace {

const QColor kStroke(220, 226, 235);
const QColor kAccent(90, 170, 255);
const QColor kAccent2(255, 196, 80);
const QColor kRed(235, 95, 85);

constexpr int kSize = 64;

void dot(QPainter& p, QPointF c, const QColor& color = kAccent)
{
    p.save();
    p.setPen(Qt::NoPen);
    p.setBrush(color);
    p.drawEllipse(c, 5, 5);
    p.restore();
}

void arrow(QPainter& p, QPointF from, QPointF to, const QColor& color)
{
    p.save();
    p.setPen(QPen(color, 4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.drawLine(from, to);
    const double a = std::atan2(to.y() - from.y(), to.x() - from.x());
    const double s = 10;
    p.drawLine(to, to - QPointF(s * std::cos(a - 0.5), s * std::sin(a - 0.5)));
    p.drawLine(to, to - QPointF(s * std::cos(a + 0.5), s * std::sin(a + 0.5)));
    p.restore();
}

void paint(QPainter& p, const QString& name)
{
    p.setPen(QPen(kStroke, 4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(Qt::NoBrush);

    if (name == QLatin1String("point")) {
        p.drawLine(QPointF(20, 20), QPointF(44, 44));
        p.drawLine(QPointF(20, 44), QPointF(44, 20));
        dot(p, {32, 32});
    } else if (name == QLatin1String("line")) {
        p.drawLine(QPointF(12, 52), QPointF(52, 12));
        dot(p, {12, 52});
        dot(p, {52, 12});
    } else if (name == QLatin1String("pline")) {
        const QPointF pts[] = {{8, 50}, {24, 22}, {40, 42}, {56, 14}};
        p.drawPolyline(pts, 4);
        for (const QPointF& pt : pts)
            dot(p, pt);
    } else if (name == QLatin1String("rect")) {
        p.drawRect(QRectF(10, 16, 44, 32));
        dot(p, {10, 48});
        dot(p, {54, 16});
    } else if (name == QLatin1String("polygon")) {
        QPolygonF poly;
        for (int i = 0; i < 6; ++i)
            poly << QPointF(32 + 24 * std::cos(i * M_PI / 3), 32 + 24 * std::sin(i * M_PI / 3));
        p.drawPolygon(poly);
        dot(p, {32, 32});
    } else if (name == QLatin1String("arc")) {
        p.drawArc(QRectF(10, 14, 44, 44), 0 * 16, 180 * 16);
        dot(p, {10, 36});
        dot(p, {32, 14});
        dot(p, {54, 36});
    } else if (name == QLatin1String("circle")) {
        p.drawEllipse(QPointF(32, 32), 22, 22);
        dot(p, {32, 32});
    } else if (name == QLatin1String("text")) {
        QFont f(QStringLiteral("Arial"));
        f.setPixelSize(44);
        f.setBold(true);
        p.setFont(f);
        p.drawText(QRectF(0, 0, 64, 60), Qt::AlignCenter, QStringLiteral("A"));
        p.setPen(QPen(kAccent, 4));
        p.drawLine(QPointF(12, 56), QPointF(52, 56));
    } else if (name == QLatin1String("move")) {
        arrow(p, {32, 32}, {32, 6}, kStroke);
        arrow(p, {32, 32}, {32, 58}, kStroke);
        arrow(p, {32, 32}, {6, 32}, kStroke);
        arrow(p, {32, 32}, {58, 32}, kStroke);
        dot(p, {32, 32});
    } else if (name == QLatin1String("copy")) {
        p.drawRect(QRectF(8, 8, 30, 30));
        p.setPen(QPen(kAccent, 4));
        p.drawRect(QRectF(26, 26, 30, 30));
    } else if (name == QLatin1String("rotate")) {
        p.drawArc(QRectF(12, 12, 40, 40), 30 * 16, 280 * 16);
        arrow(p, {46, 16}, {50, 24}, kStroke);
        dot(p, {32, 32});
    } else if (name == QLatin1String("mirror")) {
        p.drawPolygon(QPolygonF({QPointF(8, 50), QPointF(26, 50), QPointF(26, 18)}));
        p.setPen(QPen(kAccent, 4));
        p.drawPolygon(QPolygonF({QPointF(56, 50), QPointF(38, 50), QPointF(38, 18)}));
        p.setPen(QPen(kAccent2, 3, Qt::DashLine));
        p.drawLine(QPointF(32, 6), QPointF(32, 58));
    } else if (name == QLatin1String("scale")) {
        p.drawRect(QRectF(8, 30, 20, 20));
        p.setPen(QPen(kAccent, 4));
        p.drawRect(QRectF(8, 10, 44, 40));
        arrow(p, {28, 30}, {48, 14}, kAccent2);
    } else if (name == QLatin1String("erase")) {
        p.drawLine(QPointF(10, 50), QPointF(54, 14));
        p.setPen(QPen(kRed, 6, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(18, 18), QPointF(46, 46));
        p.drawLine(QPointF(46, 18), QPointF(18, 46));
    } else if (name == QLatin1String("dist")) {
        p.drawLine(QPointF(8, 44), QPointF(56, 44));
        p.drawLine(QPointF(8, 34), QPointF(8, 54));
        p.drawLine(QPointF(56, 34), QPointF(56, 54));
        QFont f(QStringLiteral("Arial"));
        f.setPixelSize(20);
        f.setBold(true);
        p.setFont(f);
        p.setPen(kAccent);
        p.drawText(QRectF(0, 6, 64, 28), Qt::AlignCenter, QStringLiteral("12.5"));
    } else if (name == QLatin1String("undo") || name == QLatin1String("redo")) {
        p.save();
        if (name == QLatin1String("redo")) {
            p.translate(64, 0);
            p.scale(-1, 1);
        }
        p.drawArc(QRectF(14, 18, 40, 34), 90 * 16, -200 * 16);
        arrow(p, {30, 18}, {14, 18}, kStroke);
        p.restore();
    } else if (name == QLatin1String("zoomext") || name == QLatin1String("zoomin")
               || name == QLatin1String("zoomout")) {
        p.drawEllipse(QPointF(26, 26), 16, 16);
        p.setPen(QPen(kStroke, 7, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(38, 38), QPointF(54, 54));
        p.setPen(QPen(kAccent, 4, Qt::SolidLine, Qt::RoundCap));
        if (name == QLatin1String("zoomext")) {
            p.drawRect(QRectF(18, 18, 16, 16));
        } else {
            p.drawLine(QPointF(18, 26), QPointF(34, 26));
            if (name == QLatin1String("zoomin"))
                p.drawLine(QPointF(26, 18), QPointF(26, 34));
        }
    } else if (name == QLatin1String("pan")) {
        // Mão estilizada: palma e quatro dedos
        p.drawRoundedRect(QRectF(18, 30, 30, 26), 8, 8);
        for (int i = 0; i < 4; ++i)
            p.drawLine(QPointF(21 + i * 8, 32), QPointF(21 + i * 8, 12 + (i == 0 || i == 3 ? 6 : 0)));
        p.drawLine(QPointF(18, 40), QPointF(8, 30));
    } else if (name == QLatin1String("home")) {
        p.drawPolyline(QPolygonF({QPointF(8, 32), QPointF(32, 10), QPointF(56, 32)}));
        p.drawRect(QRectF(16, 30, 32, 24));
        p.setPen(QPen(kAccent, 4));
        p.drawRect(QRectF(28, 40, 8, 14));
    } else if (name == QLatin1String("grid")) {
        p.setPen(QPen(kStroke, 2));
        for (int i = 0; i <= 4; ++i) {
            p.drawLine(QPointF(8 + i * 12, 8), QPointF(8 + i * 12, 56));
            p.drawLine(QPointF(8, 8 + i * 12), QPointF(56, 8 + i * 12));
        }
    } else if (name == QLatin1String("app")) {
        // Marca do AppRoads: estrada em perspectiva
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(60, 70, 85));
        p.drawRoundedRect(QRectF(2, 2, 60, 60), 12, 12);
        QPainterPath road;
        road.moveTo(26, 10);
        road.lineTo(38, 10);
        road.lineTo(56, 58);
        road.lineTo(8, 58);
        road.closeSubpath();
        p.setBrush(QColor(30, 34, 40));
        p.drawPath(road);
        p.setPen(QPen(kAccent2, 3, Qt::DashLine));
        p.drawLine(QPointF(32, 12), QPointF(32, 56));
    }
}

} // namespace

QIcon Icons::get(const QString& name)
{
    static QHash<QString, QIcon> cache;
    if (const auto it = cache.constFind(name); it != cache.constEnd())
        return *it;

    QPixmap pixmap(kSize, kSize);
    pixmap.fill(Qt::transparent);
    {
        QPainter p(&pixmap);
        p.setRenderHint(QPainter::Antialiasing);
        paint(p, name);
    }
    QIcon icon(pixmap);
    cache.insert(name, icon);
    return icon;
}
