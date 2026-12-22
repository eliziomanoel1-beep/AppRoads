#include "ObjectViewer.h"

#include "CivilEntity.h"
#include "Document.h"
#include "Modeler.h"

#include <QComboBox>
#include <QDoubleSpinBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>
#include <limits>
#include <array>
#include <QImage>

namespace objectviewer {

namespace {

constexpr double kPi = 3.14159265358979323846;

struct P3
{
    double x = 0, y = 0, z = 0;
};

struct Tri
{
    P3 a, b, c;
    QColor color;
};

struct Seg
{
    P3 a, b;
    QColor color;
};

class View : public QWidget
{
public:
    enum Style { Conceptual, ShadedEdges, Wireframe };

    View(std::vector<Tri> tris, std::vector<Seg> segs, QWidget* parent)
        : QWidget(parent), m_tris(std::move(tris)), m_segs(std::move(segs))
    {
        setMinimumSize(640, 460);
        setMouseTracking(false);
        setFocusPolicy(Qt::StrongFocus);
        // Centro e tamanho do conjunto.
        P3 lo{1e300, 1e300, 1e300}, hi{-1e300, -1e300, -1e300};
        auto add = [&](const P3& p) {
            lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)};
            hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)};
        };
        for (const Tri& t : m_tris)
            for (const P3& p : {t.a, t.b, t.c})
                add(p);
        for (const Seg& s : m_segs)
            for (const P3& p : {s.a, s.b})
                add(p);
        if (lo.x > hi.x)
            lo = hi = {};
        m_center = {(lo.x + hi.x) / 2, (lo.y + hi.y) / 2, (lo.z + hi.z) / 2};
        m_size = std::max({hi.x - lo.x, hi.y - lo.y, hi.z - lo.z, 1e-3});
        setPreset(QStringLiteral("SWISO"));
    }

    void setStyle(int s)
    {
        m_style = Style(s);
        update();
    }
    void setExaggeration(double z)
    {
        m_zScale = z;
        update();
    }
    void setPreset(const QString& name)
    {
        // Ângulos como os das vistas prontas do AutoCAD (azimute da câmera, inclinação).
        const struct
        {
            const char* key;
            double az, el;
        } presets[] = {{"TOP", -90, 90},   {"BOTTOM", -90, -90}, {"FRONT", -90, 0}, {"BACK", 90, 0},
                       {"LEFT", 180, 0},   {"RIGHT", 0, 0},      {"SWISO", 225, 35.264}, {"SEISO", 315, 35.264},
                       {"NEISO", 45, 35.264}, {"NWISO", 135, 35.264}};
        for (const auto& p : presets)
            if (name == QLatin1String(p.key)) {
                m_az = p.az;
                m_el = p.el;
            }
        zoomExtents();
    }
    void zoomExtents()
    {
        m_pan = {};
        m_zoom = 0.8 * std::min(width(), height()) / m_size;
        update();
    }

protected:
    void resizeEvent(QResizeEvent*) override
    {
        if (!m_zoomed)
            zoomExtents();
    }

    void mousePressEvent(QMouseEvent* e) override
    {
        m_last = e->position();
        m_button = e->button();
    }
    void mouseMoveEvent(QMouseEvent* e) override
    {
        const QPointF d = e->position() - m_last;
        m_last = e->position();
        if (m_button == Qt::LeftButton && !(e->modifiers() & Qt::ShiftModifier)) {
            m_az -= d.x() * 0.4;
            m_el = std::clamp(m_el + d.y() * 0.4, -90.0, 90.0);
        } else {
            m_pan += d;
        }
        m_zoomed = true;
        update();
    }
    void mouseReleaseEvent(QMouseEvent*) override
    {
        m_button = Qt::NoButton;
        update(); // redesenha suavizado
    }
    void mouseDoubleClickEvent(QMouseEvent* e) override
    {
        if (e->button() == Qt::MiddleButton)
            zoomExtents();
    }
    void wheelEvent(QWheelEvent* e) override
    {
        const double f = std::pow(1.0015, e->angleDelta().y());
        // Aproxima no ponto do cursor.
        const QPointF c = e->position() - QPointF(width() / 2.0, height() / 2.0) - m_pan;
        m_pan -= c * (f - 1);
        m_zoom *= f;
        m_zoomed = true;
        update();
    }

    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        QLinearGradient bg(0, 0, 0, height());
        bg.setColorAt(0, QColor(0x3a, 0x4a, 0x60));
        bg.setColorAt(1, QColor(0x12, 0x18, 0x22));
        p.fillRect(rect(), bg);

        const double az = m_az * kPi / 180, el = m_el * kPi / 180;
        // Câmera: direção de vista (do olho para o alvo) e eixos da tela.
        const double cx = std::cos(el) * std::cos(az), cy = std::cos(el) * std::sin(az), cz = std::sin(el);
        const P3 eye{cx, cy, cz};                     // do alvo para o olho
        const P3 right{-std::sin(az), std::cos(az), 0}; // horizontal na tela
        const P3 up{-std::sin(el) * std::cos(az), -std::sin(el) * std::sin(az), std::cos(el)};
        const QPointF mid(width() / 2.0 + m_pan.x(), height() / 2.0 + m_pan.y());
        auto rel = [&](const P3& q) { return P3{q.x - m_center.x, q.y - m_center.y, (q.z - m_center.z) * m_zScale}; };
        auto dot = [](const P3& a, const P3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; };
        auto proj = [&](const P3& q, double& depth) {
            const P3 r = rel(q);
            depth = dot(r, eye);
            return QPointF(mid.x() + dot(r, right) * m_zoom, mid.y() - dot(r, up) * m_zoom);
        };

        // Z-buffer: cada pixel mostra a face mais próxima. Ordenar os triângulos pelo meio errava nas
        // faces grandes ao lado das pequenas (caixas, grelhas, degraus). Suavizado em 2x com a vista parada.
        const double scale = devicePixelRatioF() * (m_button == Qt::NoButton ? 2 : 1);
        const int w = std::max(1, int(std::ceil(width() * scale))), h = std::max(1, int(std::ceil(height() * scale)));
        QImage img(w, h, QImage::Format_ARGB32_Premultiplied);
        img.fill(Qt::transparent);
        QRgb* px = reinterpret_cast<QRgb*>(img.bits());
        const size_t stride = size_t(img.bytesPerLine()) / sizeof(QRgb);
        std::vector<float> zbuf(size_t(w) * size_t(h), -std::numeric_limits<float>::max());
        struct Pixel
        {
            double x, y, z; // z cresce para perto do olho
        };
        auto pixel = [&](const P3& q) {
            double depth = 0;
            const QPointF at = proj(q, depth);
            return Pixel{at.x() * scale, at.y() * scale, depth};
        };
        const P3 light{eye.x * 0.6 + 0.3, eye.y * 0.6 + 0.2, eye.z * 0.6 + 0.7};
        const double ll = std::sqrt(dot(light, light));
        auto line = [&](const Pixel& a, const Pixel& b, QRgb color, double thick, double bias) {
            // Recorta à imagem antes de andar: com muito zoom a linha pode ter milhões de pixels.
            double t0 = 0, t1 = 1;
            for (const auto& [p0, d, hi] : {std::array{a.x, b.x - a.x, double(w)}, std::array{a.y, b.y - a.y, double(h)}}) {
                if (std::abs(d) < 1e-12) {
                    if (p0 < 0 || p0 > hi)
                        return;
                    continue;
                }
                const double u = -p0 / d, v = (hi - p0) / d;
                t0 = std::max(t0, std::min(u, v));
                t1 = std::min(t1, std::max(u, v));
            }
            if (t0 > t1)
                return;
            const double len = std::max(std::abs(b.x - a.x), std::abs(b.y - a.y)) * (t1 - t0);
            const int steps = std::max(1, int(std::ceil(len))), r = std::max(1, int(std::lround(thick * scale)));
            for (int i = 0; i <= steps; ++i) {
                const double t = t0 + (t1 - t0) * i / steps;
                const float z = float(a.z + (b.z - a.z) * t + bias);
                const int x = int(std::floor(a.x + (b.x - a.x) * t - (r - 1) / 2.0)), y = int(std::floor(a.y + (b.y - a.y) * t - (r - 1) / 2.0));
                for (int yy = std::max(0, y); yy < std::min(h, y + r); ++yy)
                    for (int xx = std::max(0, x); xx < std::min(w, x + r); ++xx)
                        if (float& zb = zbuf[size_t(yy) * size_t(w) + size_t(xx)]; z >= zb) {
                            zb = z;
                            px[size_t(yy) * stride + size_t(xx)] = color;
                        }
            }
        };
        if (m_style != Wireframe)
            for (const Tri& t : m_tris) {
                const Pixel a = pixel(t.a), b = pixel(t.b), c = pixel(t.c);
                const double area = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
                if (std::abs(area) < 1e-9)
                    continue; // de perfil: a face vizinha cobre
                const P3 ra = rel(t.a), rb = rel(t.b), rc = rel(t.c);
                const P3 u{rb.x - ra.x, rb.y - ra.y, rb.z - ra.z}, v{rc.x - ra.x, rc.y - ra.y, rc.z - ra.z};
                P3 n{u.y * v.z - u.z * v.y, u.z * v.x - u.x * v.z, u.x * v.y - u.y * v.x};
                const double nl = std::sqrt(dot(n, n));
                double shade = 0.55;
                if (nl > 0) {
                    n = {n.x / nl, n.y / nl, n.z / nl};
                    shade = 0.35 + 0.65 * std::abs(dot(n, light)) / ll; // as duas faces iluminadas
                }
                const QRgb color = qRgb(std::min(255, int(t.color.red() * shade)), std::min(255, int(t.color.green() * shade)), std::min(255, int(t.color.blue() * shade)));
                const int y0 = int(std::max(0.0, std::ceil(std::min({a.y, b.y, c.y}) - 0.5))), y1 = int(std::min(double(h - 1), std::floor(std::max({a.y, b.y, c.y}) - 0.5)));
                const double zx = ((b.z - a.z) * (c.y - a.y) - (c.z - a.z) * (b.y - a.y)) / area, zy = ((c.z - a.z) * (b.x - a.x) - (b.z - a.z) * (c.x - a.x)) / area;
                for (int y = y0; y <= y1; ++y) {
                    const double yc = y + 0.5;
                    double lo = 1e300, hi = -1e300;
                    for (const auto& [p0, p1] : {std::pair{&a, &b}, std::pair{&b, &c}, std::pair{&c, &a}})
                        if ((p0->y <= yc) != (p1->y <= yc)) {
                            const double x = p0->x + (p1->x - p0->x) * (yc - p0->y) / (p1->y - p0->y);
                            lo = std::min(lo, x);
                            hi = std::max(hi, x);
                        }
                    const int x0 = int(std::max(0.0, std::ceil(std::min(lo, 1e9) - 0.5))), x1 = int(std::min(double(w), std::ceil(std::max(hi, -1.0) - 0.5)));
                    double z = a.z + zx * (x0 + 0.5 - a.x) + zy * (yc - a.y);
                    float* zb = &zbuf[size_t(y) * size_t(w)];
                    QRgb* row = px + size_t(y) * stride;
                    for (int x = x0; x < x1; ++x, z += zx)
                        if (float(z) > zb[x]) {
                            zb[x] = float(z);
                            row[x] = color;
                        }
                }
                if (m_style == ShadedEdges) {
                    const QRgb dark = qRgb(qRed(color) * 2 / 3, qGreen(color) * 2 / 3, qBlue(color) * 2 / 3);
                    for (const auto& [p0, p1] : {std::pair{&a, &b}, std::pair{&b, &c}, std::pair{&c, &a}})
                        line(*p0, *p1, dark, 0.6, m_size * 5e-4);
                }
            }
        for (const Seg& s : m_segs) // um pouco à frente: a linha sobre a superfície aparece
            line(pixel(s.a), pixel(s.b), s.color.rgb(), m_style == Wireframe ? 1.0 : 1.4, m_size * 1e-3);
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        p.drawImage(QRectF(0, 0, width(), height()), img, QRectF(0, 0, width() * scale, height() * scale));
        // Eixos (canto de baixo à esquerda): X vermelho, Y verde, Z azul.
        const QPointF o(46, height() - 46);
        const struct
        {
            P3 v;
            QColor c;
            const char* t;
        } axes[] = {{{1, 0, 0}, QColor(0xef, 0x44, 0x44), "X"}, {{0, 1, 0}, QColor(0x22, 0xc5, 0x5e), "Y"}, {{0, 0, 1}, QColor(0x3b, 0x82, 0xf6), "Z"}};
        for (const auto& a : axes) {
            const QPointF tip = o + QPointF(dot(a.v, right) * 30, -dot(a.v, up) * 30);
            p.setPen(QPen(a.c, 2.5));
            p.drawLine(o, tip);
            p.drawText(tip + QPointF(3, -3), QString::fromLatin1(a.t));
        }
        p.setPen(QColor(0xcb, 0xd5, 0xe1));
        p.drawText(QRectF(10, 8, width() - 20, 20), Qt::AlignLeft,
                   QCoreApplication::translate("ObjectViewer", "Drag: orbit   Shift+drag or middle button: pan   Wheel: zoom"));
    }

private:
    std::vector<Tri> m_tris;
    std::vector<Seg> m_segs;
    P3 m_center;
    double m_size = 1;
    double m_az = 225, m_el = 35.264, m_zoom = 1, m_zScale = 1;
    QPointF m_pan, m_last;
    Qt::MouseButton m_button = Qt::NoButton;
    Style m_style = Conceptual;
    bool m_zoomed = false;
};

QColor colorOf(const Document& doc, const Entity& e, const QString& parentLayer)
{
    QString layerName = e.props.layer;
    if (layerName == QLatin1String("0") && !parentLayer.isEmpty())
        layerName = parentLayer;
    const Layer* layer = doc.layer(layerName);
    QColor c = e.props.color.isByLayer() || e.props.color.isByBlock() ? (layer ? layer->color.toQColor() : QColor(Qt::white))
                                                                      : e.props.color.toQColor();
    if (c.lightness() > 230)
        c = QColor(0xd8, 0xdc, 0xe2);
    return c;
}

void collect(const Document& doc, const Entity& e, const QString& parentLayer, std::vector<Tri>& tris, std::vector<Seg>& segs,
             const QColor* fill = nullptr)
{
    if (e.type() == EntityType::Civil) {
        const auto& c = static_cast<const CivilEntity&>(e);
        // Superfície: cor de terreno; tubos e estruturas: na cor do layer.
        static const QColor terrain(0x9c, 0xa8, 0x6e);
        for (const EntityPtr& part : c.model3d())
            if (part->type() != EntityType::Text)
                collect(doc, *part, c.props.layer, tris, segs,
                        c.kind == CivilEntity::Kind::Surface && part->props.color.isByLayer() ? &terrain : nullptr); // cor do estilo, se tiver
        return;
    }
    if (const auto* parts = e.parts()) {
        for (const EntityPtr& part : *parts)
            collect(doc, *part, e.props.layer, tris, segs);
        return;
    }
    const QColor color = colorOf(doc, e, parentLayer);
    if (e.type() == EntityType::Modeler) {
        const QColor face = fill ? *fill : color;
        const auto& m = static_cast<const ModelerEntity&>(e);
        if (!m.tris.empty() && !m.fverts.empty()) {
            for (const auto& t : m.tris) {
                const auto& a = m.fverts[size_t(t[0])];
                const auto& b = m.fverts[size_t(t[1])];
                const auto& c = m.fverts[size_t(t[2])];
                tris.push_back({{a.x, a.y, a.z}, {b.x, b.y, b.z}, {c.x, c.y, c.z}, face});
            }
            return;
        }
        std::vector<std::pair<ModelerEntity::V3, ModelerEntity::V3>> edges;
        m.edges3d(edges);
        for (const auto& [a, b] : edges)
            segs.push_back({{a.x, a.y, a.z}, {b.x, b.y, b.z}, color});
        return;
    }
    if (e.type() == EntityType::Text)
        return;
    if (e.type() == EntityType::Polyline) {
        const auto& pl = static_cast<const PolylineEntity&>(e);
        if (pl.is3D()) {
            for (size_t i = 0; i + 1 < pl.points.size(); ++i)
                segs.push_back({{pl.points[i].x, pl.points[i].y, pl.vertexZ(i)}, {pl.points[i + 1].x, pl.points[i + 1].y, pl.vertexZ(i + 1)}, color});
            return;
        }
    }
    std::vector<Segment> s;
    e.segments(s, 50.0);
    for (const Segment& g : s)
        segs.push_back({{g.a.x, g.a.y, e.zAt(g.a)}, {g.b.x, g.b.y, e.zAt(g.b)}, color});
}

} // namespace

void show(QWidget* parent, const Document& doc, const std::vector<EntityPtr>& entities)
{
    std::vector<Tri> tris;
    std::vector<Seg> segs;
    QStringList names;
    for (const EntityPtr& e : entities) {
        collect(doc, *e, QString(), tris, segs);
        if (e->type() == EntityType::Civil)
            names << QStringLiteral("%1 %2").arg(e->typeName(), static_cast<const CivilEntity&>(*e).name);
        else
            names << e->typeName();
    }
    names.removeDuplicates();
    auto* dlg = new QDialog(parent);
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    dlg->setWindowTitle(QCoreApplication::translate("ObjectViewer", "Object Viewer") + QStringLiteral(" - ")
                        + (names.size() > 3 ? QCoreApplication::translate("ObjectViewer", "%n object(s)", nullptr, int(entities.size()))
                                            : names.join(QStringLiteral(", "))));
    dlg->resize(1000, 720);
    auto* view = new View(std::move(tris), std::move(segs), dlg);
    auto* bar = new QHBoxLayout;
    auto* preset = new QComboBox(dlg);
    const std::pair<const char*, const char*> views[] = {
        {"SWISO", QT_TRANSLATE_NOOP("ObjectViewer", "SW Isometric")}, {"SEISO", QT_TRANSLATE_NOOP("ObjectViewer", "SE Isometric")},
        {"NEISO", QT_TRANSLATE_NOOP("ObjectViewer", "NE Isometric")}, {"NWISO", QT_TRANSLATE_NOOP("ObjectViewer", "NW Isometric")},
        {"TOP", QT_TRANSLATE_NOOP("ObjectViewer", "Top")},           {"FRONT", QT_TRANSLATE_NOOP("ObjectViewer", "Front")},
        {"BACK", QT_TRANSLATE_NOOP("ObjectViewer", "Back")},         {"LEFT", QT_TRANSLATE_NOOP("ObjectViewer", "Left")},
        {"RIGHT", QT_TRANSLATE_NOOP("ObjectViewer", "Right")},       {"BOTTOM", QT_TRANSLATE_NOOP("ObjectViewer", "Bottom")}};
    for (const auto& [key, label] : views)
        preset->addItem(QCoreApplication::translate("ObjectViewer", label), QString::fromLatin1(key));
    QObject::connect(preset, &QComboBox::activated, dlg, [view, preset](int i) { view->setPreset(preset->itemData(i).toString()); });
    auto* style = new QComboBox(dlg);
    style->addItems({QCoreApplication::translate("ObjectViewer", "Conceptual"), QCoreApplication::translate("ObjectViewer", "Shaded with edges"),
                     QCoreApplication::translate("ObjectViewer", "Wireframe")});
    QObject::connect(style, &QComboBox::currentIndexChanged, dlg, [view](int i) { view->setStyle(i); });
    auto* zs = new QDoubleSpinBox(dlg);
    zs->setRange(0.1, 50);
    zs->setDecimals(1);
    zs->setSingleStep(0.5);
    zs->setValue(1.0);
    zs->setSuffix(QStringLiteral(" x"));
    zs->setToolTip(QCoreApplication::translate("ObjectViewer", "Vertical exaggeration (only in this window)"));
    QObject::connect(zs, &QDoubleSpinBox::valueChanged, dlg, [view](double v) { view->setExaggeration(v); });
    auto* extents = new QPushButton(QCoreApplication::translate("ObjectViewer", "Zoom Extents"), dlg);
    QObject::connect(extents, &QPushButton::clicked, dlg, [view] { view->zoomExtents(); });
    bar->addWidget(new QLabel(QCoreApplication::translate("ObjectViewer", "View:"), dlg));
    bar->addWidget(preset);
    bar->addSpacing(10);
    bar->addWidget(new QLabel(QCoreApplication::translate("ObjectViewer", "Visual style:"), dlg));
    bar->addWidget(style);
    bar->addSpacing(10);
    bar->addWidget(new QLabel(QCoreApplication::translate("ObjectViewer", "Z exaggeration:"), dlg));
    bar->addWidget(zs);
    bar->addStretch();
    bar->addWidget(extents);
    auto* lay = new QVBoxLayout(dlg);
    lay->addLayout(bar);
    lay->addWidget(view, 1);
    dlg->setObjectName(QStringLiteral("ObjectViewerDialog"));
    dlg->show();
}

} // namespace objectviewer
