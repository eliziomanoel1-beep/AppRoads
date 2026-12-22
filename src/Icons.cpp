#include "Icons.h"

#include "Theme.h"

#include <QApplication>
#include <QIconEngine>
#include <QImage>
#include <QStyle>
#include <QStyleOption>

#include <QHash>
#include <QPainter>
#include <QLinearGradient>
#include <QPainterPath>
#include <QFile>
#include <QPixmap>
#include <QSvgRenderer>

#include <algorithm>
#include <cmath>

bool paintIcon3D(QPainter& p, const QString& name); // Icons3D.cpp
bool paintIconCivil(QPainter& p, const QString& name); // IconsCivil.cpp

namespace {

const QColor kStroke(0xcb, 0xd5, 0xe1); // traço (identidade visual)
const QColor kAccent(0x2b, 0xc4, 0x6a); // detalhe verde
const QColor kAccent2(0xff, 0xd2, 0x1f);
const QColor kRed(0xf8, 0x71, 0x71);

constexpr int kSize = 64;
constexpr double kIconPi = 3.14159265358979323846;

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
    if (paintIcon3D(p, name) || paintIconCivil(p, name))
        return;
    p.setPen(QPen(kStroke, 4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(Qt::NoBrush);

    // Variantes de Círculo, Arco e Elipse (menus da faixa): o desenho mostra como cada opção
    // constrói o objeto, como no AutoCAD. Pontos verdes = pontos que você indica,
    // amarelo = o centro quando ele é o primeiro ponto, verde tracejado/linha = a medida pedida.
    if (name.startsWith(QLatin1String("cv_"))) {
        const QPen thin(kStroke, 2, Qt::DashLine, Qt::RoundCap);
        const QPen measure(kAccent, 3, Qt::SolidLine, Qt::RoundCap);
        auto pt = [](double cx, double cy, double r, double deg) {
            return QPointF(cx + r * std::cos(deg * kIconPi / 180), cy - r * std::sin(deg * kIconPi / 180));
        };
        const QString v = name.mid(3);
        if (v.startsWith(QLatin1String("c_"))) {
            const QPointF c(32, 32);
            const double r = 20;
            if (v == QLatin1String("c_ttt")) {
                const QPointF ci(32, 36);
                const double ri = 13;
                QPolygonF tri;
                for (double a : {90.0, 210.0, 330.0})
                    tri << pt(ci.x(), ci.y(), 2 * ri, a);
                p.save();
                p.setPen(QPen(kStroke, 2));
                p.drawPolygon(tri);
                p.restore();
                p.drawEllipse(ci, ri, ri);
                for (double a : {270.0, 30.0, 150.0})
                    dot(p, pt(ci.x(), ci.y(), ri, a));
                return;
            }
            if (v == QLatin1String("c_ttr")) {
                const QPointF ci(30, 30);
                p.save();
                p.setPen(QPen(kStroke, 2));
                p.drawLine(QPointF(4, 50), QPointF(60, 50));
                p.drawLine(QPointF(10, 60), QPointF(10, 4));
                p.restore();
                p.drawEllipse(ci, r, r);
                p.save();
                p.setPen(measure);
                p.drawLine(ci, pt(ci.x(), ci.y(), r, 45));
                p.restore();
                dot(p, {30, 50});
                dot(p, {10, 30});
                return;
            }
            p.drawEllipse(c, r, r);
            if (v == QLatin1String("c_cr")) {
                p.save();
                p.setPen(measure);
                p.drawLine(c, pt(c.x(), c.y(), r, 30));
                p.restore();
                dot(p, c, kAccent2);
                dot(p, pt(c.x(), c.y(), r, 30));
            } else if (v == QLatin1String("c_cd")) {
                p.save();
                p.setPen(measure);
                p.drawLine(pt(c.x(), c.y(), r, 210), pt(c.x(), c.y(), r, 30));
                p.restore();
                dot(p, c, kAccent2);
                dot(p, pt(c.x(), c.y(), r, 30));
            } else if (v == QLatin1String("c_2p")) {
                p.save();
                p.setPen(thin);
                p.drawLine(pt(c.x(), c.y(), r, 180), pt(c.x(), c.y(), r, 0));
                p.restore();
                dot(p, pt(c.x(), c.y(), r, 180));
                dot(p, pt(c.x(), c.y(), r, 0));
            } else { // c_3p
                for (double a : {200.0, 340.0, 90.0})
                    dot(p, pt(c.x(), c.y(), r, a));
            }
            return;
        }
        if (v.startsWith(QLatin1String("a_"))) {
            const QPointF c(30, 40);
            const double r = 22;
            const double a0 = 0, a1 = 140;
            const QPointF s = pt(c.x(), c.y(), r, a0), e = pt(c.x(), c.y(), r, a1);
            const QRectF box(c.x() - r, c.y() - r, 2 * r, 2 * r);
            if (v == QLatin1String("a_cont")) {
                p.save();
                p.setPen(QPen(kStroke, 2));
                p.drawLine(QPointF(s.x(), 62), s);
                p.restore();
            }
            p.drawArc(box, int(a0 * 16), int((a1 - a0) * 16));
            const bool centerFirst = v.startsWith(QLatin1String("a_cs"));
            auto centerDot = [&] { dot(p, c, centerFirst ? kAccent2 : kAccent); };
            auto dashed = [&](QPointF a, QPointF b) {
                p.save();
                p.setPen(thin);
                p.drawLine(a, b);
                p.restore();
            };
            auto angleMark = [&] {
                p.save();
                p.setPen(measure);
                p.drawArc(QRectF(c.x() - 9, c.y() - 9, 18, 18), int(a0 * 16), int((a1 - a0) * 16));
                p.restore();
                dashed(c, s);
                dashed(c, e);
            };
            if (v == QLatin1String("a_3p")) {
                dot(p, s);
                dot(p, pt(c.x(), c.y(), r, 70));
                dot(p, e);
            } else if (v == QLatin1String("a_sce") || v == QLatin1String("a_cse")) {
                dashed(c, s);
                dashed(c, e);
                dot(p, s);
                centerDot();
                dot(p, e);
            } else if (v == QLatin1String("a_sca") || v == QLatin1String("a_csa")) {
                angleMark();
                dot(p, s);
                centerDot();
            } else if (v == QLatin1String("a_scl") || v == QLatin1String("a_csl")) {
                p.save();
                p.setPen(measure);
                p.drawLine(s, e);
                p.restore();
                dot(p, s);
                centerDot();
            } else if (v == QLatin1String("a_sea")) {
                angleMark();
                dot(p, s);
                dot(p, e);
            } else if (v == QLatin1String("a_sed")) {
                arrow(p, s, s + QPointF(0, -20), kAccent);
                dot(p, s);
                dot(p, e);
            } else if (v == QLatin1String("a_ser")) {
                p.save();
                p.setPen(measure);
                p.drawLine(c, e);
                p.restore();
                dot(p, s);
                dot(p, e);
            } else if (v == QLatin1String("a_cont")) {
                dot(p, s);
                dot(p, e);
            }
            return;
        }
        if (v.startsWith(QLatin1String("e_"))) {
            const QPointF c(32, 32);
            const QRectF box(8, 18, 48, 28);
            if (v == QLatin1String("e_arc")) {
                p.drawArc(box, 0, 220 * 16);
                p.save();
                p.setPen(QPen(kStroke, 2, Qt::DotLine));
                p.drawArc(box, 220 * 16, 140 * 16);
                p.restore();
                dot(p, {56, 32});
                dot(p, {8, 32});
                return;
            }
            p.drawEllipse(box);
            p.save();
            p.setPen(thin);
            p.drawLine(QPointF(8, 32), QPointF(56, 32));
            p.drawLine(QPointF(32, 18), QPointF(32, 46));
            p.restore();
            if (v == QLatin1String("e_center")) {
                dot(p, c, kAccent2);
                dot(p, {56, 32});
                dot(p, {32, 18});
            } else { // e_axis
                dot(p, {8, 32});
                dot(p, {56, 32});
                dot(p, {32, 18});
            }
            return;
        }
    }

    if (name.startsWith(QLatin1String("arr_"))) {
        // Matrizes: quadradinhos em grade, ao longo de uma curva e em volta de um centro.
        auto item = [&](QPointF c, double ang = 0.0) {
            p.save();
            p.translate(c);
            p.rotate(ang);
            p.drawRect(QRectF(-5, -5, 10, 10));
            p.restore();
        };
        p.save();
        p.setPen(QPen(kStroke, 3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        if (name == QLatin1String("arr_rect")) {
            for (int r = 0; r < 3; ++r)
                for (int c = 0; c < 3; ++c)
                    item(QPointF(14 + c * 18, 14 + r * 18));
        } else if (name == QLatin1String("arr_path")) {
            QPainterPath path(QPointF(6, 52));
            path.cubicTo(QPointF(20, 4), QPointF(44, 60), QPointF(60, 12));
            p.setPen(QPen(kAccent, 2, Qt::DashLine));
            p.drawPath(path);
            p.setPen(QPen(kStroke, 3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            for (double t : {0.08, 0.36, 0.64, 0.92}) {
                const QPointF pt = path.pointAtPercent(t);
                item(pt, -path.angleAtPercent(t));
            }
        } else {
            p.setPen(QPen(kAccent, 2, Qt::DashLine));
            p.drawEllipse(QPointF(32, 32), 21, 21);
            p.setPen(QPen(kStroke, 3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            for (int i = 0; i < 6; ++i) {
                const double a = i * 60.0;
                item(QPointF(32 + 21 * std::cos(a * kIconPi / 180), 32 + 21 * std::sin(a * kIconPi / 180)), a);
            }
            p.restore();
            dot(p, {32, 32}, kAccent2);
            return;
        }
        p.restore();
        return;
    }
    if (name == QLatin1String("align")) {
        // Peça inclinada (origem) indo encostar na linha de destino.
        p.save();
        p.setPen(QPen(kStroke, 2, Qt::DashLine));
        p.drawPolygon(QPolygonF({QPointF(10, 30), QPointF(26, 14), QPointF(38, 26), QPointF(22, 42)}));
        p.restore();
        p.drawLine(QPointF(6, 56), QPointF(58, 56));
        p.drawRect(QRectF(34, 36, 20, 20));
        arrow(p, QPointF(22, 42), QPointF(32, 54), kAccent);
        dot(p, {34, 56});
        dot(p, {54, 56});
        return;
    }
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
            poly << QPointF(32 + 24 * std::cos(i * kIconPi / 3), 32 + 24 * std::sin(i * kIconPi / 3));
        p.drawPolygon(poly);
        dot(p, {32, 32});
    } else if (name == QLatin1String("arc")) {
        p.drawArc(QRectF(10, 14, 44, 44), 0 * 16, 180 * 16);
        dot(p, {10, 36});
        dot(p, {32, 14});
        dot(p, {54, 36});
    } else if (name == QLatin1String("wipeout")) {
        p.drawLine(QPointF(4, 20), QPointF(60, 20));
        p.drawLine(QPointF(4, 44), QPointF(60, 44));
        QPolygonF poly({QPointF(14, 10), QPointF(52, 14), QPointF(46, 54), QPointF(18, 50)});
        p.setBrush(QColor(40, 44, 52));
        p.drawPolygon(poly);
        p.setBrush(Qt::NoBrush);
    } else if (name == QLatin1String("coordsys") || name == QLatin1String("convcoord")) {
        // Globo com meridianos.
        p.drawEllipse(QPointF(32, 32), 22, 22);
        p.drawEllipse(QPointF(32, 32), 10, 22);
        p.drawLine(QPointF(10, 32), QPointF(54, 32));
        p.drawLine(QPointF(14, 21), QPointF(50, 21));
        p.drawLine(QPointF(14, 43), QPointF(50, 43));
        QPen accent = p.pen();
        accent.setColor(QColor(0x2b, 0xc4, 0x6a));
        p.setPen(accent);
        if (name == QLatin1String("convcoord")) {
            p.drawLine(QPointF(40, 56), QPointF(60, 56));
            p.drawLine(QPointF(54, 50), QPointF(60, 56));
            p.drawLine(QPointF(54, 62), QPointF(60, 56));
        } else {
            p.drawLine(QPointF(32, 10), QPointF(32, 54));
        }
    } else if (name == QLatin1String("mapimport") || name == QLatin1String("mapexport") || name == QLatin1String("mapiinsert")) {
        // Mapa dobrado em três; a seta entra (importar) ou sai (exportar). Imagem: morros e sol.
        const QPolygonF map({QPointF(6, 18), QPointF(23, 10), QPointF(40, 18), QPointF(57, 10), QPointF(57, 42), QPointF(40, 50), QPointF(23, 42), QPointF(6, 50)});
        p.drawPolygon(map);
        QPen accent = p.pen();
        accent.setColor(QColor(0x2b, 0xc4, 0x6a));
        accent.setWidthF(accent.widthF() * 1.3);
        if (name == QLatin1String("mapiinsert")) {
            p.setPen(accent);
            const QPointF hills[] = {{10, 42}, {22, 26}, {32, 38}, {42, 24}, {54, 38}};
            p.drawPolyline(hills, 5);
            p.drawEllipse(QPointF(33, 21), 3.5, 3.5);
        } else {
            p.drawLine(QPointF(23, 10), QPointF(23, 42));
            p.drawLine(QPointF(40, 18), QPointF(40, 50));
            p.setPen(accent);
            const bool in = name == QLatin1String("mapimport");
            p.drawLine(QPointF(32, 34), QPointF(32, 61));
            const double tip = in ? 34 : 61, side = in ? 42 : 53;
            p.drawLine(QPointF(32, tip), QPointF(25, side));
            p.drawLine(QPointF(32, tip), QPointF(39, side));
        }
    } else if (name == QLatin1String("designcenter")) {
        // Pasta aberta com um bloco saindo dela.
        QPainterPath folder;
        folder.moveTo(8, 22);
        folder.lineTo(8, 52);
        folder.lineTo(50, 52);
        folder.lineTo(50, 24);
        folder.lineTo(30, 24);
        folder.lineTo(26, 18);
        folder.lineTo(8, 18);
        folder.closeSubpath();
        p.drawPath(folder);
        QPen accent = p.pen();
        accent.setColor(QColor(0x2b, 0xc4, 0x6a));
        p.setPen(accent);
        p.drawRect(QRectF(36, 8, 18, 18));
        p.drawLine(QPointF(36, 8), QPointF(54, 26));
    } else if (name == QLatin1String("xattach") || name == QLatin1String("xref")) {
        // Folha com um clipe: desenho de outro arquivo.
        p.drawRect(QRectF(12, 10, 34, 44));
        p.drawLine(QPointF(18, 22), QPointF(40, 22));
        p.drawLine(QPointF(18, 30), QPointF(40, 30));
        p.drawLine(QPointF(18, 38), QPointF(32, 38));
        QPen accent = p.pen();
        accent.setColor(QColor(0x2b, 0xc4, 0x6a));
        p.setPen(accent);
        if (name == QLatin1String("xattach")) {
            p.drawLine(QPointF(48, 40), QPointF(48, 58));
            p.drawLine(QPointF(39, 49), QPointF(57, 49));
        } else {
            p.drawRect(QRectF(38, 40, 18, 14));
            p.drawLine(QPointF(41, 45), QPointF(53, 45));
            p.drawLine(QPointF(41, 50), QPointF(53, 50));
        }
    } else if (name == QLatin1String("xclip")) {
        // Desenho cortado por um contorno tracejado (recorte de referência).
        p.drawRect(QRectF(8, 14, 30, 30));
        p.drawLine(QPointF(8, 14), QPointF(38, 44));
        QPen accent = p.pen();
        accent.setColor(QColor(0x2b, 0xc4, 0x6a));
        accent.setStyle(Qt::DashLine);
        p.setPen(accent);
        p.drawRect(QRectF(22, 26, 32, 28));
    } else if (name == QLatin1String("refedit")) {
        // Bloco com um lápis: editar no lugar.
        p.drawRect(QRectF(8, 18, 30, 30));
        p.drawLine(QPointF(8, 18), QPointF(38, 48));
        QPen accent = p.pen();
        accent.setColor(QColor(0x2b, 0xc4, 0x6a));
        accent.setWidthF(accent.widthF() * 1.3);
        p.setPen(accent);
        p.drawLine(QPointF(30, 40), QPointF(54, 14));
        p.drawLine(QPointF(30, 40), QPointF(28, 46));
        p.drawLine(QPointF(28, 46), QPointF(34, 44));
    } else if (name == QLatin1String("image")) {
        p.drawRoundedRect(QRectF(8, 12, 48, 40), 3, 3);
        QPainterPath m;
        m.moveTo(12, 48);
        m.lineTo(26, 30);
        m.lineTo(36, 40);
        m.lineTo(42, 34);
        m.lineTo(52, 48);
        p.setBrush(QColor(0x2b, 0xc4, 0x6a, 110));
        p.drawPath(m);
        p.setBrush(QColor(0xff, 0xd2, 0x1f));
        p.drawEllipse(QPointF(42, 22), 4, 4);
        p.setBrush(Qt::NoBrush);
    } else if (name == QLatin1String("gradient")) {
        QLinearGradient g(QPointF(8, 8), QPointF(56, 56));
        g.setColorAt(0, QColor(0x2b, 0xc4, 0x6a));
        g.setColorAt(1, QColor(0xff, 0xd2, 0x1f));
        p.setBrush(g);
        p.drawRoundedRect(QRectF(8, 10, 48, 44), 4, 4);
        p.setBrush(Qt::NoBrush);
    } else if (name == QLatin1String("region")) {
        QPainterPath path;
        path.moveTo(10, 50);
        path.lineTo(10, 22);
        path.quadTo(32, 4, 54, 22);
        path.lineTo(54, 50);
        path.closeSubpath();
        p.setBrush(QColor(0x2b, 0xc4, 0x6a, 70));
        p.drawPath(path);
        p.setBrush(Qt::NoBrush);
    } else if (name == QLatin1String("dxffile")) {
        // Folha com o canto dobrado e "DXF".
        QPainterPath page;
        page.moveTo(14, 6);
        page.lineTo(40, 6);
        page.lineTo(52, 18);
        page.lineTo(52, 58);
        page.lineTo(14, 58);
        page.closeSubpath();
        p.drawPath(page);
        p.drawPolyline(QPolygonF({QPointF(40, 6), QPointF(40, 18), QPointF(52, 18)}));
        QFont f = p.font();
        f.setPixelSize(13);
        f.setBold(true);
        p.save();
        p.setFont(f);
        p.drawText(QRectF(14, 28, 38, 22), Qt::AlignCenter, QStringLiteral("DXF"));
        p.restore();
    } else if (name == QLatin1String("options")) {
        // Janela com caixinhas marcadas (configurações).
        p.drawRoundedRect(QRectF(8, 10, 48, 44), 4, 4);
        p.drawLine(QPointF(8, 20), QPointF(56, 20));
        for (int k = 0; k < 3; ++k) {
            const double y = 27 + k * 9;
            p.drawRect(QRectF(14, y, 6, 6));
            p.drawLine(QPointF(25, y + 3), QPointF(50, y + 3));
        }
        p.drawPolyline(QPolygonF({QPointF(15, 30), QPointF(17, 32), QPointF(20, 27)}));
    } else if (name == QLatin1String("poly3d")) {
        // Polilinha 3D: base no chão (tracejada) e a linha subindo e descendo.
        QPen dash = p.pen();
        dash.setStyle(Qt::DashLine);
        dash.setWidthF(dash.widthF() * 0.6);
        p.save();
        p.setPen(dash);
        p.drawLine(QPointF(6, 56), QPointF(58, 40));
        for (const auto& [x, y] : std::initializer_list<std::pair<double, double>>{{6, 56}, {24, 50.5}, {42, 45}, {58, 40}})
            p.drawLine(QPointF(x, y), QPointF(x, y - (x == 24 ? 34 : x == 42 ? 14 : x == 58 ? 30 : 8)));
        p.restore();
        const QPointF pts[] = {{6, 48}, {24, 16.5}, {42, 31}, {58, 10}};
        p.drawPolyline(pts, 4);
        for (const QPointF& pt : pts)
            dot(p, pt);
    } else if (name == QLatin1String("wrench")) {
        // Chave inglesa (Customize da linha de comando).
        p.save();
        p.translate(32, 32);
        p.rotate(-45);
        QPainterPath w;
        w.addRoundedRect(QRectF(-5, -4, 10, 34), 4, 4);            // cabo
        QPainterPath head;
        head.addEllipse(QPointF(0, -14), 13, 13);                    // cabeça
        QPainterPath jaw;
        jaw.addRect(QRectF(-5, -30, 10, 14));                       // abertura
        p.setBrush(kStroke);
        p.setPen(Qt::NoPen);
        p.drawPath(w.united(head).subtracted(jaw));
        p.restore();
    } else if (name == QLatin1String("buffer")) {
        // Linha no meio e o contorno de distância em volta (pontas redondas).
        QPainterPath outline;
        outline.addRoundedRect(QRectF(6, 18, 52, 28), 14, 14);
        p.save();
        QPen pen = p.pen();
        pen.setColor(kAccent);
        p.setPen(pen);
        p.setBrush(QColor(kAccent.red(), kAccent.green(), kAccent.blue(), 45));
        p.drawPath(outline);
        p.restore();
        p.drawLine(QPointF(20, 32), QPointF(44, 32));
        dot(p, {20, 32}, kStroke);
        dot(p, {44, 32}, kStroke);
    } else if (name == QLatin1String("helix")) {
        QPainterPath path(QPointF(32, 32));
        for (int i = 1; i <= 60; ++i) {
            const double a = i * 0.3, r = 1.0 + i * 0.42;
            path.lineTo(32 + r * std::cos(a), 32 + r * std::sin(a));
        }
        p.drawPath(path);
    } else if (name == QLatin1String("break")) {
        p.drawLine(QPointF(4, 40), QPointF(24, 26));
        p.drawLine(QPointF(40, 18), QPointF(60, 4));
        dot(p, {24, 26});
        dot(p, {40, 18});
        p.drawLine(QPointF(20, 54), QPointF(44, 54));
    } else if (name == QLatin1String("breakatpoint")) {
        p.drawLine(QPointF(4, 44), QPointF(60, 20));
        dot(p, {32, 32});
        p.drawLine(QPointF(32, 46), QPointF(32, 60));
    } else if (name == QLatin1String("join")) {
        p.drawLine(QPointF(4, 46), QPointF(28, 46));
        p.drawLine(QPointF(36, 46), QPointF(60, 46));
        p.drawLine(QPointF(24, 22), QPointF(32, 34));
        p.drawLine(QPointF(40, 22), QPointF(32, 34));
        p.drawLine(QPointF(32, 8), QPointF(32, 34));
    } else if (name == QLatin1String("lengthen")) {
        p.drawLine(QPointF(4, 32), QPointF(40, 32));
        QPen dash = p.pen();
        dash.setStyle(Qt::DashLine);
        p.setPen(dash);
        p.drawLine(QPointF(40, 32), QPointF(60, 32));
        dash.setStyle(Qt::SolidLine);
        p.setPen(dash);
        p.drawLine(QPointF(52, 24), QPointF(60, 32));
        p.drawLine(QPointF(52, 40), QPointF(60, 32));
    } else if (name == QLatin1String("reverse")) {
        p.drawLine(QPointF(6, 22), QPointF(58, 22));
        p.drawLine(QPointF(48, 14), QPointF(58, 22));
        p.drawLine(QPointF(48, 30), QPointF(58, 22));
        p.drawLine(QPointF(6, 44), QPointF(58, 44));
        p.drawLine(QPointF(16, 36), QPointF(6, 44));
        p.drawLine(QPointF(16, 52), QPointF(6, 44));
    } else if (name == QLatin1String("pedit")) {
        p.drawPolyline(QPolygonF({QPointF(4, 52), QPointF(20, 18), QPointF(40, 40), QPointF(60, 10)}));
        p.drawRect(QRectF(16, 14, 8, 8));
        p.drawRect(QRectF(36, 36, 8, 8));
    } else if (name == QLatin1String("overkill")) {
        p.drawLine(QPointF(4, 24), QPointF(60, 24));
        p.drawLine(QPointF(4, 30), QPointF(60, 30));
        p.drawLine(QPointF(20, 42), QPointF(44, 62));
        p.drawLine(QPointF(44, 42), QPointF(20, 62));
    } else if (name == QLatin1String("draworder")) {
        p.drawRect(QRectF(6, 6, 30, 30));
        p.setBrush(QColor(47, 111, 214));
        p.drawRect(QRectF(26, 26, 32, 32));
        p.setBrush(Qt::NoBrush);
    } else if (name == QLatin1String("bylayer")) {
        p.drawRect(QRectF(6, 10, 52, 12));
        p.drawRect(QRectF(6, 28, 52, 12));
        p.drawRect(QRectF(6, 46, 52, 12));
        p.drawLine(QPointF(40, 52), QPointF(46, 58));
    } else if (name == QLatin1String("spline")) {
        QPainterPath path(QPointF(6, 46));
        path.cubicTo(QPointF(18, 4), QPointF(40, 62), QPointF(58, 16));
        p.drawPath(path);
        dot(p, {6, 46});
        dot(p, {58, 16});
    } else if (name == QLatin1String("revcloud")) {
        for (int i = 0; i < 4; ++i) {
            p.drawArc(QRectF(6 + i * 13, 10, 14, 14), 0, 180 * 16);
            p.drawArc(QRectF(6 + i * 13, 40, 14, 14), 180 * 16, 180 * 16);
        }
        p.drawArc(QRectF(0, 22, 14, 20), 90 * 16, 180 * 16);
        p.drawArc(QRectF(50, 22, 14, 20), -90 * 16, 180 * 16);
    } else if (name == QLatin1String("donut")) {
        QPainterPath ring;
        ring.addEllipse(QPointF(32, 32), 24, 24);
        ring.addEllipse(QPointF(32, 32), 12, 12);
        p.fillPath(ring, p.pen().color());
    } else if (name == QLatin1String("divide") || name == QLatin1String("measure")) {
        p.drawLine(QPointF(6, 40), QPointF(58, 40));
        for (int i = 0; i < 4; ++i)
            dot(p, {6.0 + i * (name == QLatin1String("divide") ? 17.3 : 14.0) + (name == QLatin1String("divide") ? 0 : 6), 40});
        if (name == QLatin1String("measure"))
            p.drawLine(QPointF(6, 24), QPointF(20, 24));
    } else if (name == QLatin1String("boundary")) {
        p.drawRect(QRectF(10, 12, 44, 40));
        p.drawRect(QRectF(24, 24, 16, 16));
    } else if (name == QLatin1String("xline")) {
        p.drawLine(QPointF(2, 50), QPointF(62, 14));
        dot(p, {32, 32});
    } else if (name == QLatin1String("ray")) {
        p.drawLine(QPointF(14, 46), QPointF(62, 14));
        dot(p, {14, 46});
    } else if (name == QLatin1String("ellipse")) {
        p.drawEllipse(QPointF(32, 32), 26, 15);
        dot(p, {32, 32});
    } else if (name == QLatin1String("ellipsearc")) {
        p.drawArc(QRectF(6, 17, 52, 30), 0, 200 * 16);
        dot(p, {32, 32});
    } else if (name == QLatin1String("circle")) {
        p.drawEllipse(QPointF(32, 32), 22, 22);
        dot(p, {32, 32});
    } else if (name.startsWith(QLatin1String("dim")) && name != QLatin1String("dimstyle")) {
        // Cotas: linha de cota com setas e o número.
        auto twoArrows = [&](QPointF a, QPointF b) {
            const QPointF m = (a + b) / 2.0;
            arrow(p, m, a, kAccent);
            arrow(p, m, b, kAccent);
        };
        QFont f(QStringLiteral("Arial"));
        f.setPixelSize(18);
        f.setBold(true);
        p.setFont(f);
        if (name == QLatin1String("dimlinear") || name == QLatin1String("dim")) {
            p.drawLine(QPointF(10, 56), QPointF(10, 22));
            p.drawLine(QPointF(54, 56), QPointF(54, 22));
            twoArrows({10, 30}, {54, 30});
            p.drawText(QRectF(10, 2, 44, 24), Qt::AlignCenter, name == QLatin1String("dim") ? QStringLiteral("D") : QStringLiteral("10"));
        } else if (name == QLatin1String("dimaligned")) {
            p.drawLine(QPointF(10, 58), QPointF(4, 46));
            p.drawLine(QPointF(58, 30), QPointF(52, 18));
            twoArrows({6, 48}, {53, 21});
            p.drawText(QRectF(4, 2, 40, 24), Qt::AlignCenter, QStringLiteral("10"));
        } else if (name == QLatin1String("dimangular")) {
            p.drawLine(QPointF(8, 56), QPointF(58, 56));
            p.drawLine(QPointF(8, 56), QPointF(44, 14));
            p.setPen(QPen(kAccent, 4, Qt::SolidLine, Qt::RoundCap));
            p.drawArc(QRectF(-24, 24, 64, 64), 0, 50 * 16);
            p.setPen(QPen(kStroke, 4));
            p.drawText(QRectF(34, 22, 30, 24), Qt::AlignCenter, QStringLiteral("°"));
        } else if (name == QLatin1String("dimradius") || name == QLatin1String("dimdiameter")) {
            p.drawEllipse(QPointF(30, 36), 22, 22);
            if (name == QLatin1String("dimradius"))
                arrow(p, {30, 36}, {45, 21}, kAccent);
            else
                twoArrows({15, 51}, {45, 21});
            p.drawText(QRectF(38, 0, 26, 22), Qt::AlignCenter, name == QLatin1String("dimradius") ? QStringLiteral("R") : QStringLiteral("Ø"));
        } else if (name == QLatin1String("dimarc")) {
            p.drawArc(QRectF(10, 30, 44, 44), 20 * 16, 140 * 16);
            p.setPen(QPen(kAccent, 4, Qt::SolidLine, Qt::RoundCap));
            p.drawArc(QRectF(2, 22, 60, 60), 20 * 16, 140 * 16);
            p.setPen(QPen(kStroke, 4));
            p.drawArc(QRectF(22, 2, 20, 14), 0, 180 * 16);
        } else if (name == QLatin1String("dimjogged")) {
            p.drawArc(QRectF(-30, 6, 76, 76), -40 * 16, 80 * 16);
            p.setPen(QPen(kAccent, 4, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(QPointF(58, 60), QPointF(58, 46));
            p.drawLine(QPointF(58, 46), QPointF(46, 40));
            p.drawLine(QPointF(46, 40), QPointF(46, 30));
            arrow(p, {46, 30}, {44, 20}, kAccent);
            p.setPen(QPen(kStroke, 4));
            p.drawText(QRectF(2, 0, 30, 22), Qt::AlignCenter, QStringLiteral("R"));
        } else if (name == QLatin1String("dimordinate")) {
            p.drawLine(QPointF(8, 58), QPointF(58, 58));
            p.drawLine(QPointF(8, 58), QPointF(8, 8));
            p.setPen(QPen(kAccent, 4, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(QPointF(30, 50), QPointF(30, 20));
            p.drawLine(QPointF(48, 50), QPointF(48, 20));
            dot(p, {30, 54});
            dot(p, {48, 54});
        } else if (name == QLatin1String("dimcontinue") || name == QLatin1String("dimbaseline")) {
            p.drawLine(QPointF(6, 58), QPointF(6, 18));
            p.drawLine(QPointF(32, 58), QPointF(32, 18));
            p.drawLine(QPointF(58, 58), QPointF(58, 18));
            if (name == QLatin1String("dimcontinue")) {
                twoArrows({6, 30}, {32, 30});
                twoArrows({32, 30}, {58, 30});
            } else {
                twoArrows({6, 40}, {32, 40});
                twoArrows({6, 24}, {58, 24});
            }
        }
    } else if (name.startsWith(QLatin1String("gc")) || name == QLatin1String("autoconstrain")
               || name == QLatin1String("delconstraint") || name == QLatin1String("parameters")
               || name.startsWith(QLatin1String("cbar")) || name == QLatin1String("dcdisplay")) {
        // Paramétrico: o desenho da restrição, com o detalhe verde.
        auto lock = [&](QPointF c, const QColor& color) {
            p.save();
            p.setPen(QPen(color, 3.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.drawRect(QRectF(c.x() - 9, c.y() - 2, 18, 14));
            p.drawArc(QRectF(c.x() - 6, c.y() - 12, 12, 18), 0, 180 * 16);
            p.restore();
        };
        auto accent = [&] { p.setPen(QPen(kAccent, 4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin)); };
        if (name == QLatin1String("gccoincident")) {
            p.drawLine(QPointF(8, 52), QPointF(32, 30));
            p.drawLine(QPointF(32, 30), QPointF(58, 44));
            p.fillRect(QRectF(26, 24, 12, 12), kAccent);
        } else if (name == QLatin1String("gccollinear")) {
            p.drawLine(QPointF(6, 54), QPointF(26, 38));
            accent();
            p.drawLine(QPointF(36, 30), QPointF(58, 12));
        } else if (name == QLatin1String("gcconcentric")) {
            p.drawEllipse(QPointF(32, 32), 24, 24);
            accent();
            p.drawEllipse(QPointF(32, 32), 11, 11);
        } else if (name == QLatin1String("gcfix")) {
            lock({32, 36}, kAccent);
        } else if (name == QLatin1String("gcparallel")) {
            p.drawLine(QPointF(8, 50), QPointF(36, 10));
            accent();
            p.drawLine(QPointF(28, 54), QPointF(56, 14));
        } else if (name == QLatin1String("gcperpendicular")) {
            p.drawLine(QPointF(8, 52), QPointF(56, 52));
            accent();
            p.drawLine(QPointF(32, 52), QPointF(32, 8));
        } else if (name == QLatin1String("gchorizontal")) {
            p.drawLine(QPointF(8, 20), QPointF(8, 44));
            p.drawLine(QPointF(56, 20), QPointF(56, 44));
            accent();
            p.drawLine(QPointF(8, 32), QPointF(56, 32));
        } else if (name == QLatin1String("gcvertical")) {
            p.drawLine(QPointF(20, 8), QPointF(44, 8));
            p.drawLine(QPointF(20, 56), QPointF(44, 56));
            accent();
            p.drawLine(QPointF(32, 8), QPointF(32, 56));
        } else if (name == QLatin1String("gctangent")) {
            p.drawEllipse(QPointF(32, 38), 18, 18);
            accent();
            p.drawLine(QPointF(4, 20), QPointF(60, 20));
        } else if (name == QLatin1String("gcsymmetric")) {
            p.setPen(QPen(kStroke, 3, Qt::DashLine));
            p.drawLine(QPointF(32, 4), QPointF(32, 60));
            dot(p, {12, 32});
            dot(p, {52, 32});
        } else if (name == QLatin1String("gcequal")) {
            p.drawLine(QPointF(10, 24), QPointF(54, 24));
            accent();
            p.drawLine(QPointF(10, 40), QPointF(54, 40));
        } else if (name == QLatin1String("autoconstrain")) {
            p.drawRect(QRectF(6, 10, 40, 30));
            lock({48, 46}, kAccent);
        } else if (name == QLatin1String("delconstraint")) {
            lock({26, 34}, kStroke);
            p.setPen(QPen(kRed, 4, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(QPointF(40, 40), QPointF(58, 58));
            p.drawLine(QPointF(58, 40), QPointF(40, 58));
        } else if (name == QLatin1String("parameters")) {
            QFont f = p.font();
            f.setPixelSize(30);
            f.setItalic(true);
            f.setBold(true);
            p.setFont(f);
            p.setPen(kAccent);
            p.drawText(QRectF(0, 0, 64, 64), Qt::AlignCenter, QStringLiteral("fx"));
        } else if (name == QLatin1String("dcdisplay")) {
            p.drawLine(QPointF(8, 20), QPointF(8, 52));
            p.drawLine(QPointF(56, 20), QPointF(56, 52));
            arrow(p, {32, 30}, {10, 30}, kStroke);
            arrow(p, {32, 30}, {54, 30}, kStroke);
            lock({32, 46}, kAccent);
        } else {
            // Barras de restrição: três quadradinhos; esconder = riscado.
            for (int k = 0; k < 3; ++k)
                p.drawRect(QRectF(6 + k * 18, 22, 15, 15));
            if (name == QLatin1String("cbarhide")) {
                p.setPen(QPen(kRed, 4, Qt::SolidLine, Qt::RoundCap));
                p.drawLine(QPointF(6, 54), QPointF(58, 8));
            }
        }
    } else if (name.startsWith(QLatin1String("table"))) {
        // Tabela: grade com a linha de título; as operações marcam a linha ou coluna.
        const double x0 = 6, x1 = 58, y0 = 10, y1 = 56;
        p.drawRect(QRectF(x0, y0, x1 - x0, y1 - y0));
        p.drawLine(QPointF(x0, 22), QPointF(x1, 22));
        p.drawLine(QPointF(x0, 34), QPointF(x1, 34));
        p.drawLine(QPointF(x0, 45), QPointF(x1, 45));
        p.drawLine(QPointF(23, 22), QPointF(23, y1));
        p.drawLine(QPointF(41, 22), QPointF(41, y1));
        p.setPen(QPen(kAccent, 4, Qt::SolidLine, Qt::RoundCap));
        if (name == QLatin1String("table")) {
            p.drawLine(QPointF(20, 16), QPointF(44, 16));
        } else if (name == QLatin1String("tablestyle")) {
            p.drawEllipse(QPointF(48, 48), 9, 9);
            p.drawLine(QPointF(48, 34), QPointF(48, 38));
            p.drawLine(QPointF(48, 58), QPointF(48, 62));
            p.drawLine(QPointF(34, 48), QPointF(38, 48));
        } else if (name == QLatin1String("tablerowabove") || name == QLatin1String("tablerowbelow")) {
            const double y = name == QLatin1String("tablerowabove") ? 28 : 51;
            p.fillRect(QRectF(x0, y - 5, x1 - x0, 10), QColor(kAccent.red(), kAccent.green(), kAccent.blue(), 90));
            p.drawLine(QPointF(26, y), QPointF(38, y));
            p.drawLine(QPointF(32, y - 6), QPointF(32, y + 6));
        } else if (name == QLatin1String("tablecolleft") || name == QLatin1String("tablecolright")) {
            const double x = name == QLatin1String("tablecolleft") ? 14 : 50;
            p.fillRect(QRectF(x - 7, 22, 14, y1 - 22), QColor(kAccent.red(), kAccent.green(), kAccent.blue(), 90));
            p.drawLine(QPointF(x - 5, 40), QPointF(x + 5, 40));
            p.drawLine(QPointF(x, 35), QPointF(x, 45));
        } else if (name == QLatin1String("tablerowdelete") || name == QLatin1String("tablecoldelete")) {
            p.setPen(QPen(QColor(220, 70, 60), 5, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(QPointF(24, 28), QPointF(40, 44));
            p.drawLine(QPointF(40, 28), QPointF(24, 44));
        } else if (name == QLatin1String("tablemerge")) {
            p.fillRect(QRectF(x0 + 2, 24, x1 - x0 - 4, 9), Qt::white);
            p.drawLine(QPointF(16, 29), QPointF(48, 29));
            p.drawLine(QPointF(16, 29), QPointF(21, 25));
            p.drawLine(QPointF(48, 29), QPointF(43, 25));
        } else if (name == QLatin1String("tableunmerge")) {
            p.drawLine(QPointF(14, 29), QPointF(28, 29));
            p.drawLine(QPointF(36, 29), QPointF(50, 29));
        } else if (name == QLatin1String("tableexport")) {
            arrow(p, {32, 40}, {60, 40}, kAccent);
        }
    } else if (name.startsWith(QLatin1String("mleader"))) {
        // Multileader: seta, linha até o patamar e as linhas do texto.
        const bool style = name == QLatin1String("mleaderstyle");
        const bool align = name == QLatin1String("mleaderalign");
        if (name == QLatin1String("mleadercollect")) {
            // Collect: uma seta só e três blocos lado a lado.
            arrow(p, {22, 40}, {6, 60}, kStroke);
            p.drawLine(QPointF(22, 40), QPointF(28, 40));
            p.setPen(QPen(kAccent, 3));
            for (int i = 0; i < 3; ++i)
                p.drawRect(QRectF(30 + i * 11, 34, 9, 12));
            p.setPen(QPen(kStroke, 3, Qt::DashLine));
            p.drawLine(QPointF(36, 8), QPointF(36, 26));
            p.drawLine(QPointF(50, 8), QPointF(50, 26));
            return;
        }
        if (!align) {
            arrow(p, {30, 26}, {8, 54}, kStroke);
            p.drawLine(QPointF(30, 26), QPointF(40, 26));
            p.setPen(QPen(kAccent, 4, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(QPointF(44, 22), QPointF(60, 22));
            p.drawLine(QPointF(44, 32), QPointF(56, 32));
        } else {
            for (int i = 0; i < 3; ++i) {
                const double y = 12 + i * 20;
                arrow(p, {30, y + 6}, {6, y + 14}, kStroke);
                p.drawLine(QPointF(30, y + 6), QPointF(38, y + 6));
            }
            p.setPen(QPen(kAccent, 4, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(QPointF(42, 6), QPointF(42, 60));
        }
        p.setPen(QPen(kAccent, 5, Qt::SolidLine, Qt::RoundCap));
        if (name == QLatin1String("mleaderadd")) {
            p.drawLine(QPointF(14, 14), QPointF(26, 14));
            p.drawLine(QPointF(20, 8), QPointF(20, 20));
        } else if (name == QLatin1String("mleaderremove")) {
            p.drawLine(QPointF(14, 14), QPointF(26, 14));
        } else if (style) {
            p.setPen(QPen(kAccent, 4, Qt::SolidLine, Qt::RoundCap));
            p.drawEllipse(QPointF(48, 50), 8, 8);
            p.drawLine(QPointF(48, 37), QPointF(48, 40));
            p.drawLine(QPointF(48, 60), QPointF(48, 63));
            p.drawLine(QPointF(35, 50), QPointF(38, 50));
            p.drawLine(QPointF(58, 50), QPointF(61, 50));
        }
    } else if (name == QLatin1String("dimstyle")) {
        p.drawLine(QPointF(8, 50), QPointF(8, 24));
        p.drawLine(QPointF(40, 50), QPointF(40, 24));
        arrow(p, {24, 32}, {8, 32}, kStroke);
        arrow(p, {24, 32}, {40, 32}, kStroke);
        p.setPen(QPen(kAccent, 4, Qt::SolidLine, Qt::RoundCap));
        p.drawEllipse(QPointF(48, 48), 9, 9);
        p.drawLine(QPointF(48, 34), QPointF(48, 38));
        p.drawLine(QPointF(48, 58), QPointF(48, 62));
        p.drawLine(QPointF(34, 48), QPointF(38, 48));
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
    } else if (name == QLatin1String("trim")) {
        p.drawLine(QPointF(20, 6), QPointF(20, 58));
        p.drawLine(QPointF(44, 6), QPointF(44, 58));
        p.drawLine(QPointF(6, 32), QPointF(20, 32));
        p.drawLine(QPointF(44, 32), QPointF(58, 32));
        p.setPen(QPen(kRed, 4, Qt::DashLine));
        p.drawLine(QPointF(22, 32), QPointF(42, 32));
    } else if (name == QLatin1String("extend")) {
        p.drawLine(QPointF(50, 6), QPointF(50, 58));
        p.drawLine(QPointF(8, 32), QPointF(26, 32));
        arrow(p, {28, 32}, {47, 32}, kAccent);
    } else if (name == QLatin1String("offset")) {
        p.drawLine(QPointF(8, 44), QPointF(56, 20));
        p.setPen(QPen(kAccent, 4));
        p.drawLine(QPointF(8, 58), QPointF(56, 34));
        arrow(p, {26, 34}, {32, 46}, kAccent2);
    } else if (name == QLatin1String("fillet")) {
        p.drawLine(QPointF(10, 54), QPointF(10, 30));
        p.drawLine(QPointF(34, 8), QPointF(56, 8));
        p.setPen(QPen(kAccent, 4));
        p.drawArc(QRectF(10, 8, 48, 46), 90 * 16, 90 * 16);
    } else if (name == QLatin1String("chamfer")) {
        p.drawLine(QPointF(10, 56), QPointF(10, 30));
        p.drawLine(QPointF(34, 8), QPointF(56, 8));
        p.setPen(QPen(kAccent, 4));
        p.drawLine(QPointF(10, 30), QPointF(34, 8));
    } else if (name == QLatin1String("array")) {
        for (int r = 0; r < 3; ++r)
            for (int c = 0; c < 3; ++c) {
                p.setPen(QPen(r == 0 && c == 0 ? kStroke : kAccent, 3));
                p.drawRect(QRectF(8 + c * 18, 8 + r * 18, 12, 12));
            }
    } else if (name == QLatin1String("excel")) {
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(33, 115, 70));
        p.drawRoundedRect(QRectF(10, 8, 44, 48), 5, 5);
        p.setPen(QPen(Qt::white, 6, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(22, 20), QPointF(42, 44));
        p.drawLine(QPointF(42, 20), QPointF(22, 44));
        p.setBrush(Qt::NoBrush);
    } else if (name == QLatin1String("calc")) {
        p.setPen(QPen(QColor(200, 205, 215), 3));
        p.setBrush(QColor(55, 62, 75));
        p.drawRoundedRect(QRectF(14, 6, 36, 52), 5, 5);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(120, 200, 140));
        p.drawRect(QRectF(19, 11, 26, 11));
        for (int r = 0; r < 3; ++r)
            for (int c = 0; c < 3; ++c) {
                p.setBrush(r == 2 && c == 2 ? QColor(240, 170, 60) : QColor(200, 205, 215));
                p.drawRect(QRectF(19 + c * 9.5, 27 + r * 9.5, 7, 7));
            }
        p.setBrush(Qt::NoBrush);
    } else if (name == QLatin1String("northarrow")) {
        // Norte: seta com metade cheia e o N.
        p.drawPolygon(QPolygonF({QPointF(32, 18), QPointF(20, 58), QPointF(32, 48), QPointF(44, 58)}));
        p.setBrush(kAccent);
        p.drawPolygon(QPolygonF({QPointF(32, 18), QPointF(32, 48), QPointF(44, 58)}));
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(kAccent, 3.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPolyline(QPolygonF({QPointF(26, 14), QPointF(26, 3), QPointF(38, 14), QPointF(38, 3)}));
    } else if (name == QLatin1String("scalebar")) {
        // Barra de escala: faixas alternadas e marcas.
        p.drawRect(QRectF(6, 30, 52, 10));
        p.setBrush(kAccent);
        p.drawRect(QRectF(6, 30, 13, 10));
        p.drawRect(QRectF(32, 30, 13, 10));
        p.setBrush(Qt::NoBrush);
        p.drawLine(QPointF(6, 22), QPointF(6, 28));
        p.drawLine(QPointF(32, 24), QPointF(32, 28));
        p.drawLine(QPointF(58, 22), QPointF(58, 28));
    } else if (name == QLatin1String("lock") || name == QLatin1String("unlock")) {
        const bool closed = name == QLatin1String("lock");
        p.setPen(QPen(closed ? QColor(240, 170, 60) : QColor(200, 205, 215), 6, Qt::SolidLine, Qt::RoundCap));
        QPainterPath sh;
        sh.moveTo(20, 30);
        sh.lineTo(20, closed ? 20 : 14);
        sh.arcTo(QRectF(20, closed ? 6 : 0, 24, 26), 180, -180);
        sh.lineTo(44, closed ? 30 : 18);
        p.drawPath(sh);
        p.setPen(Qt::NoPen);
        p.setBrush(closed ? QColor(240, 170, 60) : QColor(200, 205, 215));
        p.drawRoundedRect(QRectF(12, 28, 40, 30), 5, 5);
        p.setBrush(QColor(40, 45, 55));
        p.drawEllipse(QPointF(32, 41), 4, 4);
        p.setBrush(Qt::NoBrush);
    } else if (name == QLatin1String("plot")) {
        // Impressora com folha saindo.
        p.setBrush(QColor(90, 100, 115));
        p.drawRoundedRect(QRectF(6, 24, 52, 22), 4, 4);
        p.setBrush(Qt::white);
        p.drawRect(QRectF(16, 6, 32, 18));
        p.drawRect(QRectF(16, 40, 32, 18));
        p.setPen(QPen(kAccent, 3));
        p.drawLine(QPointF(21, 48), QPointF(43, 48));
        p.drawLine(QPointF(21, 53), QPointF(36, 53));
        p.setBrush(Qt::NoBrush);
    } else if (name == QLatin1String("pdf")) {
        p.setBrush(Qt::white);
        p.drawPolygon(QPolygonF({QPointF(12, 4), QPointF(42, 4), QPointF(54, 16), QPointF(54, 60), QPointF(12, 60)}));
        p.setBrush(kRed);
        p.setPen(Qt::NoPen);
        p.drawRect(QRectF(6, 30, 44, 18));
        QFont f(QStringLiteral("Arial"));
        f.setPixelSize(15);
        f.setBold(true);
        p.setFont(f);
        p.setPen(Qt::white);
        p.drawText(QRectF(6, 30, 44, 18), Qt::AlignCenter, QStringLiteral("PDF"));
        p.setBrush(Qt::NoBrush);
    } else if (name == QLatin1String("pagesetup")) {
        p.setBrush(Qt::white);
        p.drawRect(QRectF(8, 12, 48, 36));
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(kAccent2, 2, Qt::DashLine));
        p.drawRect(QRectF(13, 17, 38, 26));
        p.setPen(QPen(kAccent, 4));
        p.drawLine(QPointF(14, 56), QPointF(50, 56));
    } else if (name == QLatin1String("publish")) {
        p.setBrush(Qt::white);
        for (int i = 2; i >= 0; --i)
            p.drawRect(QRectF(8 + i * 7, 8 + i * 7, 34, 26));
        p.setBrush(kRed);
        p.setPen(Qt::NoPen);
        p.drawRect(QRectF(30, 44, 28, 14));
        p.setBrush(Qt::NoBrush);
    } else if (name == QLatin1String("stretch")) {
        p.drawPolyline(QPolygonF({QPointF(8, 20), QPointF(30, 20), QPointF(30, 50), QPointF(8, 50)}));
        p.setPen(QPen(kAccent, 4));
        p.drawPolyline(QPolygonF({QPointF(30, 20), QPointF(54, 20), QPointF(54, 50), QPointF(30, 50)}));
        p.setPen(QPen(kAccent2, 2, Qt::DashLine));
        p.drawRect(QRectF(24, 12, 16, 46));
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
    } else if (name == QLatin1String("geomap")) {
        // Mapa dobrado com um marcador de lugar.
        QPolygonF map;
        map << QPointF(6, 18) << QPointF(22, 12) << QPointF(42, 18) << QPointF(58, 12) << QPointF(58, 52) << QPointF(42, 58)
            << QPointF(22, 52) << QPointF(6, 58);
        p.drawPolygon(map);
        p.drawLine(QPointF(22, 12), QPointF(22, 52));
        p.drawLine(QPointF(42, 18), QPointF(42, 58));
        p.save();
        p.setPen(QPen(kAccent, 3));
        p.setBrush(kAccent);
        QPainterPath pin;
        pin.moveTo(32, 46);
        pin.cubicTo(20, 32, 22, 18, 32, 18);
        pin.cubicTo(42, 18, 44, 32, 32, 46);
        p.drawPath(pin);
        p.setBrush(Qt::white);
        p.setPen(Qt::NoPen);
        p.drawEllipse(QPointF(32, 27), 4, 4);
        p.restore();
    } else if (name == QLatin1String("units")) {
        // Régua com marcas e "0.00".
        p.drawRect(QRectF(6, 36, 52, 16));
        for (int k = 0; k <= 8; ++k)
            p.drawLine(QPointF(10 + k * 5.5, 36), QPointF(10 + k * 5.5, k % 2 ? 42 : 46));
        QFont f(QStringLiteral("Arial"));
        f.setPixelSize(19);
        f.setBold(true);
        p.setFont(f);
        p.setPen(kAccent);
        p.drawText(QRectF(0, 4, 64, 28), Qt::AlignCenter, QStringLiteral("0.00"));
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
    } else if (name == QLatin1String("layers") || name == QLatin1String("layernew")
               || name == QLatin1String("layercurrent")) {
        // Folhas empilhadas
        const QColor fills[3] = {QColor(90, 170, 255), QColor(110, 200, 110), QColor(255, 196, 80)};
        for (int i = 2; i >= 0; --i) {
            QPolygonF sheet({QPointF(32, 14 + i * 12), QPointF(58, 26 + i * 12), QPointF(32, 38 + i * 12),
                             QPointF(6, 26 + i * 12)});
            p.setPen(QPen(kStroke, 2.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.setBrush(fills[i]);
            p.drawPolygon(sheet);
        }
        if (name == QLatin1String("layernew")) {
            p.setPen(QPen(kAccent2, 6, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(QPointF(50, 4), QPointF(50, 22));
            p.drawLine(QPointF(41, 13), QPointF(59, 13));
        } else if (name == QLatin1String("layercurrent")) {
            p.setPen(QPen(QColor(120, 230, 120), 6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.drawPolyline(QPolygonF({QPointF(40, 12), QPointF(47, 20), QPointF(60, 4)}));
        }
    } else if (name.startsWith(QLatin1String("lay")) && name.size() > 3 && name != QLatin1String("layers")) {
        // Ferramentas de layer: duas folhas + um sinal no canto.
        for (int i = 1; i >= 0; --i) {
            QPolygonF sheet({QPointF(26, 22 + i * 14), QPointF(48, 32 + i * 14), QPointF(26, 42 + i * 14),
                             QPointF(4, 32 + i * 14)});
            p.setPen(QPen(kStroke, 2.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.setBrush(i ? QColor(110, 200, 110) : QColor(90, 170, 255));
            p.drawPolygon(sheet);
        }
        p.setBrush(Qt::NoBrush);
        const QPointF b(48, 16);
        if (name == QLatin1String("layiso") || name == QLatin1String("layuniso")) {
            p.setPen(QPen(kAccent2, 4));
            p.drawEllipse(b, 10, 10);
            if (name == QLatin1String("layuniso"))
                p.drawLine(b + QPointF(-8, 8), b + QPointF(8, -8));
        } else if (name == QLatin1String("layoff") || name == QLatin1String("layon")) {
            p.setPen(Qt::NoPen);
            p.setBrush(name == QLatin1String("layon") ? QColor(255, 220, 90) : QColor(110, 118, 130));
            p.drawEllipse(b, 10, 10);
        } else if (name == QLatin1String("layfrz") || name == QLatin1String("laythw")) {
            p.setPen(QPen(name == QLatin1String("layfrz") ? QColor(130, 200, 255) : kAccent2, 3.5, Qt::SolidLine, Qt::RoundCap));
            for (int i = 0; i < 3; ++i) {
                const double ang = i * kIconPi / 3;
                const QPointF d(std::cos(ang) * 11, std::sin(ang) * 11);
                p.drawLine(b - d, b + d);
            }
        } else if (name == QLatin1String("laylck") || name == QLatin1String("layulk")) {
            p.setPen(QPen(kAccent2, 3.5));
            p.drawRect(QRectF(b.x() - 9, b.y() - 2, 18, 13));
            QPainterPath shackle;
            shackle.moveTo(b.x() - 6, b.y() - 2);
            shackle.arcTo(QRectF(b.x() - 6, b.y() - 14, 12, 14), 180, -180);
            if (name == QLatin1String("laylck"))
                shackle.lineTo(b.x() + 6, b.y() - 2);
            p.drawPath(shackle);
        } else if (name == QLatin1String("laymch") || name == QLatin1String("laycur")) {
            // Seta curva entrando na folha (mudar para o layer de destino / atual).
            p.setPen(QPen(name == QLatin1String("laycur") ? QColor(120, 230, 120) : kAccent2, 4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.drawLine(b + QPointF(-10, -8), b + QPointF(8, 8));
            p.drawPolyline(QPolygonF({b + QPointF(-2, 8), b + QPointF(8, 8), b + QPointF(8, -2)}));
        } else if (name == QLatin1String("laycopy")) {
            p.setPen(QPen(kAccent2, 3.5));
            p.drawRect(QRectF(b.x() - 10, b.y() - 10, 13, 13));
            p.drawRect(QRectF(b.x() - 3, b.y() - 3, 13, 13));
        } else if (name == QLatin1String("laywalk")) {
            p.setPen(QPen(kAccent2, 3.5, Qt::SolidLine, Qt::RoundCap));
            for (int i = 0; i < 3; ++i)
                p.drawLine(b + QPointF(-10, -8 + i * 8), b + QPointF(10, -8 + i * 8));
        } else if (name == QLatin1String("laydel")) {
            p.setPen(QPen(QColor(240, 90, 90), 4.5, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(b + QPointF(-9, -9), b + QPointF(9, 9));
            p.drawLine(b + QPointF(-9, 9), b + QPointF(9, -9));
        } else if (name == QLatin1String("layerp")) {
            p.setPen(QPen(kAccent2, 4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.drawArc(QRectF(b.x() - 10, b.y() - 10, 20, 20), 30 * 16, 260 * 16);
            p.drawPolyline(QPolygonF({b + QPointF(10, -12), b + QPointF(9, -4), b + QPointF(1, -5)}));
        }
    } else if (name.startsWith(QLatin1String("v3d_")) || name == QLatin1String("orbit")) {
        // Cubo em isométrica; a face da vista fica azul.
        const QString c = name.mid(4);
        const QPointF top[4] = {{32, 8}, {54, 20}, {32, 32}, {10, 20}};
        const QPointF left[4] = {{10, 20}, {32, 32}, {32, 56}, {10, 44}};
        const QPointF right[4] = {{32, 32}, {54, 20}, {54, 44}, {32, 56}};
        auto face = [&](const QPointF* f, bool on) {
            p.setBrush(on ? QBrush(kAccent) : QBrush(QColor(70, 80, 95)));
            p.drawPolygon(f, 4);
        };
        p.setPen(QPen(kStroke, 2.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        const bool iso = c.endsWith(QLatin1String("iso"));
        face(top, c == QLatin1String("top") || c == QLatin1String("bottom") || iso);
        face(left, c == QLatin1String("front") || c == QLatin1String("left") || iso);
        face(right, c == QLatin1String("right") || c == QLatin1String("back") || iso);
        if (name == QLatin1String("orbit")) {
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(kAccent2, 3.5));
            p.drawArc(QRectF(2, 14, 60, 36), 200 * 16, 280 * 16);
        }
    } else if (name == QLatin1String("list")) {
        p.setPen(QPen(kStroke, 3.5));
        p.drawRoundedRect(QRectF(10, 6, 44, 52), 4, 4);
        p.setPen(QPen(kAccent, 4, Qt::SolidLine, Qt::RoundCap));
        for (int i = 0; i < 4; ++i)
            p.drawLine(QPointF(18, 18 + i * 10), QPointF(46 - (i % 2) * 8, 18 + i * 10));
    } else if (name.startsWith(QLatin1String("st_"))) {
        // Barra de status (ícones compactos).
        const QString c = name.mid(3);
        if (c == QLatin1String("grid")) {
            p.setPen(QPen(kStroke, 3));
            for (int i = 0; i < 4; ++i) {
                p.drawLine(QPointF(10 + i * 14.7, 8), QPointF(10 + i * 14.7, 56));
                p.drawLine(QPointF(8, 10 + i * 14.7), QPointF(56, 10 + i * 14.7));
            }
        } else if (c == QLatin1String("snap")) {
            for (int i = 0; i < 4; ++i)
                for (int j = 0; j < 4; ++j)
                    dot(p, {11 + i * 14.0, 11 + j * 14.0}, kStroke);
        } else if (c == QLatin1String("ortho")) {
            p.setPen(QPen(kStroke, 5, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
            p.drawPolyline(QPolygonF({QPointF(12, 8), QPointF(12, 52), QPointF(56, 52)}));
        } else if (c == QLatin1String("osnap")) {
            p.setPen(QPen(kStroke, 4));
            p.drawRect(QRectF(18, 18, 28, 28));
            p.drawLine(QPointF(32, 4), QPointF(32, 60));
            p.drawLine(QPointF(4, 32), QPointF(60, 32));
        } else if (c == QLatin1String("lwt")) {
            for (int i = 0; i < 3; ++i) {
                p.setPen(QPen(kStroke, 3 + i * 4, Qt::SolidLine, Qt::FlatCap));
                p.drawLine(QPointF(8, 14 + i * 16), QPointF(56, 14 + i * 16));
            }
        } else if (c == QLatin1String("polar")) {
            p.setPen(QPen(kStroke, 4));
            p.drawLine(QPointF(8, 54), QPointF(56, 54));
            p.setPen(QPen(kAccent, 4, Qt::DashLine));
            p.drawLine(QPointF(8, 54), QPointF(52, 10));
            p.setPen(QPen(kStroke, 3));
            p.drawArc(QRectF(-14, 32, 44, 44), 0, 45 * 16);
        } else if (c == QLatin1String("iso")) {
            p.setPen(QPen(kStroke, 4));
            p.drawPolygon(QPolygonF({QPointF(32, 6), QPointF(56, 20), QPointF(56, 46), QPointF(32, 60), QPointF(8, 46), QPointF(8, 20)}));
            p.drawLine(QPointF(32, 34), QPointF(32, 60));
            p.drawLine(QPointF(32, 34), QPointF(8, 20));
            p.drawLine(QPointF(32, 34), QPointF(56, 20));
        } else if (c == QLatin1String("dyn")) {
            p.setPen(QPen(kStroke, 4));
            p.drawLine(QPointF(10, 6), QPointF(10, 30));
            p.drawLine(QPointF(0, 18), QPointF(22, 18));
            p.setPen(QPen(kAccent, 4));
            p.drawRoundedRect(QRectF(24, 34, 36, 22), 4, 4);
        } else if (c == QLatin1String("cycle")) {
            p.setPen(QPen(kStroke, 4));
            p.drawRect(QRectF(8, 8, 30, 30));
            p.setPen(QPen(kAccent, 4));
            p.drawRect(QRectF(24, 24, 32, 32));
        }
    } else if (name.startsWith(QLatin1String("vp_"))) {
        // Tela dividida: retângulo com as divisões.
        const QRectF r(6, 10, 52, 44);
        p.setPen(QPen(kStroke, 3.5));
        p.drawRoundedRect(r, 3, 3);
        p.setPen(QPen(kAccent, 3));
        const QString c = name.mid(3);
        const double cx = r.center().x(), cy = r.center().y();
        if (c == QLatin1String("2v")) {
            p.drawLine(QPointF(cx, r.top()), QPointF(cx, r.bottom()));
        } else if (c == QLatin1String("2h")) {
            p.drawLine(QPointF(r.left(), cy), QPointF(r.right(), cy));
        } else if (c == QLatin1String("3v")) {
            p.drawLine(QPointF(r.left() + r.width() / 3, r.top()), QPointF(r.left() + r.width() / 3, r.bottom()));
            p.drawLine(QPointF(r.left() + 2 * r.width() / 3, r.top()), QPointF(r.left() + 2 * r.width() / 3, r.bottom()));
        } else if (c == QLatin1String("3h")) {
            p.drawLine(QPointF(r.left(), r.top() + r.height() / 3), QPointF(r.right(), r.top() + r.height() / 3));
            p.drawLine(QPointF(r.left(), r.top() + 2 * r.height() / 3), QPointF(r.right(), r.top() + 2 * r.height() / 3));
        } else if (c == QLatin1String("3l") || c == QLatin1String("3r")) {
            p.drawLine(QPointF(cx, r.top()), QPointF(cx, r.bottom()));
            const double x0 = c == QLatin1String("3l") ? cx : r.left(), x1 = c == QLatin1String("3l") ? r.right() : cx;
            p.drawLine(QPointF(x0, cy), QPointF(x1, cy));
        } else if (c == QLatin1String("3a") || c == QLatin1String("3b")) {
            p.drawLine(QPointF(r.left(), cy), QPointF(r.right(), cy));
            const double y0 = c == QLatin1String("3a") ? cy : r.top(), y1 = c == QLatin1String("3a") ? r.bottom() : cy;
            p.drawLine(QPointF(cx, y0), QPointF(cx, y1));
        } else if (c == QLatin1String("4")) {
            p.drawLine(QPointF(cx, r.top()), QPointF(cx, r.bottom()));
            p.drawLine(QPointF(r.left(), cy), QPointF(r.right(), cy));
        }
    } else if (name == QLatin1String("paste") || name == QLatin1String("pasteorig") || name == QLatin1String("pasteblock")) {
        p.drawRoundedRect(QRectF(10, 10, 36, 46), 4, 4);
        p.setBrush(QColor(60, 70, 85));
        p.drawRoundedRect(QRectF(19, 5, 18, 10), 3, 3);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(kAccent, 3.5));
        p.drawRect(QRectF(28, 26, 28, 32));
        if (name == QLatin1String("pasteorig"))
            dot(p, {42, 42}, kAccent2);
    } else if (name == QLatin1String("copyclip") || name == QLatin1String("copybase")) {
        p.drawRoundedRect(QRectF(8, 8, 30, 36), 3, 3);
        p.setPen(QPen(kAccent, 4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawRoundedRect(QRectF(24, 22, 30, 36), 3, 3);
        if (name == QLatin1String("copybase"))
            dot(p, {24, 58}, kAccent2);
    } else if (name == QLatin1String("cut")) {
        p.drawEllipse(QPointF(20, 46), 9, 9);
        p.drawEllipse(QPointF(44, 46), 9, 9);
        p.setPen(QPen(kAccent, 4, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(26, 39), QPointF(46, 8));
        p.drawLine(QPointF(38, 39), QPointF(18, 8));
    } else if (name == QLatin1String("selectall")) {
        p.setPen(QPen(kAccent, 3, Qt::DashLine));
        p.drawRect(QRectF(8, 8, 48, 48));
        p.setPen(QPen(kStroke, 4, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(16, 44), QPointF(30, 20));
        p.drawEllipse(QPointF(40, 38), 8, 8);
    } else if (name == QLatin1String("count")) {
        QFont f(QStringLiteral("Segoe UI"));
        f.setPixelSize(30);
        f.setBold(true);
        p.setFont(f);
        p.drawRoundedRect(QRectF(6, 10, 52, 44), 6, 6);
        p.setPen(kAccent);
        p.drawText(QRectF(6, 10, 52, 44), Qt::AlignCenter, QStringLiteral("123"));
    } else if (name == QLatin1String("close") || name == QLatin1String("bclose")) {
        p.setPen(QPen(kRed, 6, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(16, 16), QPointF(48, 48));
        p.drawLine(QPointF(48, 16), QPointF(16, 48));
    } else if (name == QLatin1String("bedit") || name == QLatin1String("basepoint") || name.startsWith(QLatin1String("bparam"))
               || name.startsWith(QLatin1String("bv"))) {
        // Bloco (quadrado com triângulo) + marca do que faz.
        p.drawRect(QRectF(8, 14, 34, 34));
        p.setPen(QPen(kAccent, 3));
        p.drawPolygon(QPolygonF({QPointF(14, 42), QPointF(25, 20), QPointF(36, 42)}));
        if (name == QLatin1String("bedit")) {
            p.setPen(QPen(kAccent2, 5, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(QPointF(40, 52), QPointF(58, 30));
        } else if (name == QLatin1String("basepoint")) {
            dot(p, {42, 48}, kAccent2);
        } else if (name.startsWith(QLatin1String("bv"))) {
            p.setPen(QPen(kAccent2, 3));
            p.drawEllipse(QRectF(36, 40, 24, 14));
            if (name == QLatin1String("bvhide"))
                p.drawLine(QPointF(36, 56), QPointF(60, 38));
        } else {
            p.setPen(QPen(kAccent2, 3));
            p.drawLine(QPointF(44, 54), QPointF(60, 54));
            dot(p, {44, 54}, kAccent2);
            dot(p, {60, 54}, kAccent2);
        }
    } else if (name == QLatin1String("properties")) {
        p.drawRoundedRect(QRectF(8, 6, 48, 52), 4, 4);
        for (int i = 0; i < 4; ++i) {
            p.setPen(QPen(kAccent, 4, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(QPointF(16, 18 + i * 10), QPointF(26, 18 + i * 10));
            p.setPen(QPen(kStroke, 4, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(QPointF(32, 18 + i * 10), QPointF(48, 18 + i * 10));
        }
    } else if (name == QLatin1String("matchprop")) {
        // Pincel
        p.setPen(QPen(kStroke, 4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(kAccent2);
        p.drawRoundedRect(QRectF(10, 8, 40, 16), 4, 4);
        p.setBrush(Qt::NoBrush);
        p.drawPolyline(QPolygonF({QPointF(50, 16), QPointF(58, 16), QPointF(58, 32), QPointF(32, 32), QPointF(32, 40)}));
        p.setBrush(kStroke);
        p.drawRect(QRectF(28, 40, 8, 18));
    } else if (name == QLatin1String("blockcreate") || name == QLatin1String("insert")) {
        // Bloco: retângulo com conteúdo e ponto base
        p.drawRect(QRectF(10, 16, 40, 36));
        p.setPen(QPen(kAccent, 3));
        p.drawEllipse(QPointF(30, 34), 10, 10);
        p.drawLine(QPointF(10, 16), QPointF(50, 52));
        dot(p, {10, 52}, kAccent2);
        if (name == QLatin1String("blockcreate")) {
            p.setPen(QPen(kAccent2, 6, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(QPointF(52, 2), QPointF(52, 18));
            p.drawLine(QPointF(44, 10), QPointF(60, 10));
        } else {
            arrow(p, {60, 4}, {44, 18}, kAccent2);
        }
    } else if (name == QLatin1String("attdef")) {
        p.drawRoundedRect(QRectF(6, 18, 52, 28), 4, 4);
        QFont f(QStringLiteral("Arial"));
        f.setPixelSize(18);
        f.setBold(true);
        p.setFont(f);
        p.setPen(kAccent);
        p.drawText(QRectF(6, 18, 52, 28), Qt::AlignCenter, QStringLiteral("TAG"));
    } else if (name == QLatin1String("explode")) {
        for (int i = 0; i < 8; ++i) {
            const double a = i * kIconPi / 4;
            const QPointF d(std::cos(a), std::sin(a));
            p.setPen(QPen(i % 2 ? kAccent2 : kStroke, 4, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(QPointF(32, 32) + d * 10, QPointF(32, 32) + d * 26);
        }
        dot(p, {32, 32}, kRed);
    } else if (name == QLatin1String("hatch")) {
        p.drawRect(QRectF(10, 14, 44, 36));
        p.save();
        p.setClipRect(QRectF(10, 14, 44, 36));
        p.setPen(QPen(kAccent, 2.5));
        for (int x = -40; x < 64; x += 9)
            p.drawLine(QPointF(x, 54), QPointF(x + 40, 14));
        p.restore();
    } else if (name == QLatin1String("new")) {
        p.drawPolygon(QPolygonF({QPointF(16, 8), QPointF(40, 8), QPointF(50, 18), QPointF(50, 56), QPointF(16, 56)}));
        p.drawPolyline(QPolygonF({QPointF(40, 8), QPointF(40, 18), QPointF(50, 18)}));
    } else if (name == QLatin1String("open")) {
        p.drawPolygon(QPolygonF({QPointF(8, 16), QPointF(24, 16), QPointF(28, 22), QPointF(52, 22), QPointF(52, 52), QPointF(8, 52)}));
        p.setPen(QPen(kAccent, 3));
        p.drawPolygon(QPolygonF({QPointF(14, 30), QPointF(58, 30), QPointF(52, 52), QPointF(8, 52)}));
    } else if (name == QLatin1String("save")) {
        p.drawRect(QRectF(10, 10, 44, 44));
        p.drawRect(QRectF(20, 10, 22, 14));
        p.setPen(QPen(kAccent, 3));
        p.drawRect(QRectF(18, 34, 28, 20));
    } else if (name == QLatin1String("purge")) {
        p.drawPolyline(QPolygonF({QPointF(12, 18), QPointF(52, 18)}));
        p.drawPolygon(QPolygonF({QPointF(16, 18), QPointF(20, 58), QPointF(44, 58), QPointF(48, 18)}));
        p.drawLine(QPointF(26, 10), QPointF(38, 10));
        p.setPen(QPen(kAccent, 3));
        p.drawLine(QPointF(27, 26), QPointF(28, 50));
        p.drawLine(QPointF(37, 26), QPointF(36, 50));
    } else if (name == QLatin1String("language")) {
        p.drawEllipse(QPointF(32, 32), 24, 24);
        p.drawEllipse(QRectF(22, 8, 20, 48));
        p.drawLine(QPointF(8, 32), QPointF(56, 32));
        p.drawLine(QPointF(12, 20), QPointF(52, 20));
        p.drawLine(QPointF(12, 44), QPointF(52, 44));
    } else if (name == QLatin1String("cmdline")) {
        p.drawRoundedRect(QRectF(4, 16, 56, 32), 4, 4);
        p.setPen(QPen(kAccent, 4, Qt::SolidLine, Qt::RoundCap));
        p.drawPolyline(QPolygonF({QPointF(12, 24), QPointF(20, 32), QPointF(12, 40)}));
        p.drawLine(QPointF(26, 40), QPointF(40, 40));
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

namespace {

// Ícone que acompanha o tema: no Claro, os traços claros (cinza) viram escuros.
class ThemedIconEngine : public QIconEngine
{
public:
    explicit ThemedIconEngine(const QPixmap& dark) : m_dark(dark) {}
    QIconEngine* clone() const override { return new ThemedIconEngine(*this); }
    void paint(QPainter* painter, const QRect& rect, QIcon::Mode mode, QIcon::State state) override
    {
        painter->drawPixmap(rect, pixmap(rect.size(), mode, state));
    }
    QPixmap pixmap(const QSize& size, QIcon::Mode mode, QIcon::State) override
    {
        QPixmap pm = (Theme::light() ? light() : m_dark).scaled(size, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        if (mode == QIcon::Disabled) {
            QStyleOption opt;
            opt.palette = QApplication::palette();
            return QApplication::style()->generatedIconPixmap(QIcon::Disabled, pm, &opt);
        }
        return pm;
    }

private:
    const QPixmap& light()
    {
        if (m_light.isNull()) {
            QImage img = m_dark.toImage().convertToFormat(QImage::Format_ARGB32);
            const int w = img.width(), h = img.height();
            // Tema claro: traços cinza claros viram cinza médio-escuro (não preto); das cores, só
            // as claras demais para o fundo branco (amarelo, verde-claro...) escurecem um pouco.
            for (int y = 0; y < h; ++y) {
                auto* line = reinterpret_cast<QRgb*>(img.scanLine(y));
                for (int x = 0; x < w; ++x) {
                    const QColor c = QColor::fromRgba(line[x]);
                    if (c.alpha() == 0)
                        continue;
                    const int hue = c.hslHue() < 0 ? 0 : c.hslHue();
                    if (c.hslSaturation() <= 120) {
                        if (c.lightness() >= 110)
                            line[x] = qRgba(0x55, 0x60, 0x70, c.alpha());
                    } else if (c.lightness() > 130) {
                        const bool yellow = hue >= 35 && hue <= 70; // amarelo some no branco: vira âmbar
                        const int l = yellow ? 105 : std::min(120, c.lightness());
                        line[x] = QColor::fromHsl(hue, std::max(c.hslSaturation(), 200), l, c.alpha()).rgba();
                    }
                }
            }
            m_light = QPixmap::fromImage(img);
        }
        return m_light;
    }
    QPixmap m_dark, m_light;
};

} // namespace

QIcon Icons::get(const QString& name)
{
    static QHash<QString, QIcon> cache;
    if (const auto it = cache.constFind(name); it != cache.constEnd())
        return *it;

    QPixmap pixmap(kSize, kSize);
    pixmap.fill(Qt::transparent);
    // Ícones do pacote de identidade visual (SVG); o resto é desenhado aqui no mesmo estilo.
    static const QHash<QString, QString> brand = {
        {QStringLiteral("line"), QStringLiteral("line")},       {QStringLiteral("pline"), QStringLiteral("polyline")},
        {QStringLiteral("arc"), QStringLiteral("arc")},         {QStringLiteral("circle"), QStringLiteral("circle")},
        {QStringLiteral("text"), QStringLiteral("text")},       {QStringLiteral("layers"), QStringLiteral("layers")},
        {QStringLiteral("insert"), QStringLiteral("block")},    {QStringLiteral("properties"), QStringLiteral("properties")},
        {QStringLiteral("pdf"), QStringLiteral("plot-pdf")},
    };
    bool drawn = false;
    // Logotipo IFC (buildingSMART), colorido: imagem, sem a cor do tema.
    if (name == QLatin1String("ifc")) {
        const QImage img(QStringLiteral(":/brand/ifc.png"));
        if (!img.isNull()) {
            QPainter p(&pixmap);
            p.setRenderHint(QPainter::SmoothPixmapTransform);
            p.drawImage(QRectF(2, 2, kSize - 4, kSize - 4), img);
            drawn = true;
        }
    }
    if (const auto it = brand.constFind(name); !drawn && it != brand.constEnd()) {
        QFile file(QStringLiteral(":/brand/icons/%1.svg").arg(*it));
        if (file.open(QIODevice::ReadOnly)) {
            QByteArray svg = file.readAll();
            svg.replace("currentColor", kStroke.name().toLatin1());
            QSvgRenderer renderer(svg);
            if (renderer.isValid()) {
                QPainter p(&pixmap);
                p.setRenderHint(QPainter::Antialiasing);
                renderer.render(&p, QRectF(0, 0, kSize, kSize));
                drawn = true;
            }
        }
    }
    if (!drawn) {
        QPainter p(&pixmap);
        p.setRenderHint(QPainter::Antialiasing);
        paint(p, name);
    }
    // O logotipo IFC fica com as cores dele nos dois temas.
    QIcon icon = name == QLatin1String("ifc") ? QIcon(pixmap) : QIcon(new ThemedIconEngine(pixmap));
    cache.insert(name, icon);
    return icon;
}
