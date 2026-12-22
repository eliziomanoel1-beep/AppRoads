#include "DrawingView.h"

#include "CivilEntity.h"
#include "Geodesy.h"
#include "ImageDetail.h"
#include "MapTiles.h"
#include "Theme.h"

#include "AppOptions.h"
#include "Modeler.h"

#include <QOpenGLTexture>
#include <set>

#include "Document.h"
#include "PathArray.h"
#include "ToolManager.h"

#include <QDateTime>
#include <QDropEvent>
#include <QMimeData>
#include <QFrame>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QDebug>
#include <QPolygonF>
#include <QEnterEvent>
#include <QFontMetricsF>
#include <QLocale>
#include <QMenu>
#include <QMouseEvent>
#include <QVariantAnimation>
#include <QPainter>
#include <QPainterPath>
#include <QVector2D>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace {

const char* kVertexShader = R"(#version 330 core
layout(location = 0) in vec2 aPos;
layout(location = 1) in vec4 aColor;
layout(location = 2) in float aDepth;
uniform vec2 uScale;
uniform vec2 uDepth; // (0, 0): sem profundidade (2D)
out vec4 vColor;
void main()
{
    vColor = aColor;
    gl_Position = vec4(aPos * uScale, clamp(aDepth * uDepth.x + uDepth.y, -1.0, 1.0), 1.0);
}
)";

const char* kImageVertexShader = R"(#version 330 core
layout(location = 0) in vec2 aPos;
layout(location = 1) in vec2 aUV;
uniform vec2 uScale;
out vec2 vUV;
void main()
{
    vUV = aUV;
    gl_Position = vec4(aPos * uScale, 0.0, 1.0);
}
)";

const char* kImageFragmentShader = R"(#version 330 core
in vec2 vUV;
uniform sampler2D uTex;
uniform float uOpacity;
uniform float uBrightness; // -0.5..0.5 (ADJUST: brilho 0..100, 50 = normal)
uniform float uContrast;   // 0..2 (ADJUST: contraste 0..100, 50 = normal)
out vec4 fragColor;
void main()
{
    vec4 c = texture(uTex, vUV);
    vec3 rgb = clamp((c.rgb - 0.5) * uContrast + 0.5 + uBrightness, 0.0, 1.0);
    fragColor = vec4(rgb, c.a * uOpacity);
}
)";

const char* kFragmentShader = R"(#version 330 core
in vec4 vColor;
out vec4 fragColor;
void main()
{
    fragColor = vColor;
}
)";

constexpr double kMinPixelsPerMeter = 1e-4; // ~10 km por pixel
constexpr double kMaxPixelsPerMeter = 1e4;  // 0,1 mm por pixel
// Tamanhos da janela OPTIONS (Selection > Pickbox, Drafting > Aperture).
#define kPickTolerancePx double(appOptions().pickbox)
#define kSnapAperturePx double(appOptions().apertureSize)

// Vista inicial: um ponto típico de coordenada UTM no Brasil.
constexpr WorldPoint kHomeCenter{500000.0, 7500000.0};
constexpr double kHomePixelsPerMeter = 1.0;

int s_lockFade = 50;
int s_xrefFade = 50;
// Fundo claro (ex.: branco): as cores padrão, pensadas para o fundo escuro, viram
// tons suaves de cinza (grade) e escuros (cursor, rótulos). Cor escolhida pelo usuário fica como está.
// Tema Claro: o fundo padrão do Model fica branco e o de fora da folha, cinza claro.
QColor modelBackground()
{
    const QColor c = drawColors().background;
    return Theme::lightDrawing() && c == DrawColors().background ? QColor(Qt::white) : c;
}
QColor sheetBackground()
{
    const QColor c = drawColors().sheetBackground;
    return Theme::lightDrawing() && c == DrawColors().sheetBackground ? QColor(0xd5, 0xda, 0xe1) : c;
}
#define kBackground (modelBackground()) // OPTIONS > Display > Colors (e o tema)
bool lightBackground() { return kBackground.lightness() > 140; }
QColor adaptive(const QColor DrawColors::*field, double towardBlack)
{
    const QColor c = drawColors().*field;
    if (!lightBackground() || c != DrawColors().*field)
        return c;
    const QColor bg = kBackground;
    const double k = 1.0 - towardBlack;
    return QColor(int(bg.red() * k), int(bg.green() * k), int(bg.blue() * k));
}
#define kGridMinor (adaptive(&DrawColors::gridMinor, 0.05))
#define kGridMajor (adaptive(&DrawColors::gridMajor, 0.12))
#define kGridLabel (adaptive(&DrawColors::gridLabel, 0.55))
#define kCursorColor (adaptive(&DrawColors::cursor, 0.94)) // fundo claro: cruz preta
const QColor kEntityColor(235, 235, 235);
#define kSelectedColor (drawColors().selection)
const QColor kCycleColor(255, 210, 60); // objeto sob o mouse na lista do ciclo de seleção
#define kPreviewColor (drawColors().preview)
#define kSnapColor (lightBackground() && drawColors().snap == DrawColors().snap ? QColor(0xd9, 0x8a, 0x00) : drawColors().snap)


} // namespace

DrawingView::DrawingView(Document* doc, ToolManager* tools, QWidget* parent)
    : QOpenGLWidget(parent)
    , m_doc(doc)
    , m_tools(tools)
    , m_center(kHomeCenter)
    , m_pixelsPerMeter(kHomePixelsPerMeter)
{
    m_osnapModes = defaultOsnapModes();
    setMouseTracking(true);
    setAcceptDrops(true); // itens do DesignCenter
    setFocusPolicy(Qt::NoFocus); // o teclado fica sempre na linha de comando
    setCursor(Qt::BlankCursor);  // a cruz do cursor é desenhada por nós

    connect(m_doc, &Document::changed, this, qOverload<>(&QWidget::update));
    connect(m_doc, &Document::selectionChanged, this, qOverload<>(&QWidget::update));
    connect(m_tools, &ToolManager::previewChanged, this, qOverload<>(&QWidget::update));
    connect(m_doc, &Document::tablesChanged, this, qOverload<>(&QWidget::update));
    connect(m_doc, &Document::changed, this, [this] { invalidateFaces(false); });
    connect(m_doc, &Document::tablesChanged, this, [this] { invalidateFaces(true); });
    connect(m_doc, &Document::spaceChanged, this, &DrawingView::onSpaceChanged);
    connect(this, &DrawingView::viewChanged, this, [this] { syncActiveViewport(); });
    m_tools->setPicker([this](const WorldPoint& p) { return entityAt(p); });
    m_tileStore = new TileStore(this);
    connect(m_tileStore, &TileStore::tileReady, this, qOverload<>(&QWidget::update));
    m_imageDetail = new ImageDetail(this);
    connect(m_imageDetail, &ImageDetail::ready, this, qOverload<>(&QWidget::update));
}

DrawingView::~DrawingView()
{
    makeCurrent();
    m_vbo.destroy();
    m_vao.destroy();
    delete m_program;
    m_textures.clear();
    m_imageDetail->clear();
    m_tileTextures.clear();
    m_imageVbo.destroy();
    m_imageVao.destroy();
    delete m_imageProgram;
    releaseFaces();
    doneCurrent();
}

// ---------------------------------------------------------------- vista

WorldPoint DrawingView::screenToWorld(const QPointF& screen) const
{
    const double vx = (screen.x() - width() / 2.0) / m_pixelsPerMeter;
    const double vy = -(screen.y() - height() / 2.0) / m_pixelsPerMeter;
    // Ponto na tela (no plano que passa pelo alvo), depois desce pelo raio da vista até Z = 0.
    // Direita r = (cos, sin, 0); frente g = (-sin, cos, 0); cima u = g·tcos + Z·tsin; raio w = -g·tsin + Z·tcos.
    const double px = m_center.x + vx * m_cos - vy * m_sin * m_tcos;
    const double py = m_center.y + vx * m_sin + vy * m_cos * m_tcos;
    const double pz = m_centerZ + vy * m_tsin;
    if (std::abs(m_tcos) < 1e-3)
        return {px, py};
    const double t = -pz / m_tcos;
    return {px + t * m_sin * m_tsin, py - t * m_cos * m_tsin};
}

WorldPoint DrawingView::screenToWorldZ(const QPointF& screen, double z) const
{
    const double vx = (screen.x() - width() / 2.0) / m_pixelsPerMeter;
    const double vy = -(screen.y() - height() / 2.0) / m_pixelsPerMeter;
    const double px = m_center.x + vx * m_cos - vy * m_sin * m_tcos;
    const double py = m_center.y + vx * m_sin + vy * m_cos * m_tcos;
    const double pz = m_centerZ + vy * m_tsin;
    if (std::abs(m_tcos) < 1e-3)
        return {px, py};
    const double t = (z - pz) / m_tcos;
    return {px + t * m_sin * m_tsin, py - t * m_cos * m_tsin};
}

QPointF DrawingView::worldToScreen(const WorldPoint& world) const
{
    float vx = 0.0f, vy = 0.0f;
    project(world.x, world.y, 0.0, vx, vy);
    return {width() / 2.0 + vx * m_pixelsPerMeter, height() / 2.0 - vy * m_pixelsPerMeter};
}

void DrawingView::shiftCenter(double sx, double sy)
{
    m_center.x += sx * m_cos - sy * m_sin * m_tcos;
    m_center.y += sx * m_sin + sy * m_cos * m_tcos;
    m_centerZ += sy * m_tsin;
}

void DrawingView::setViewAngle(double angle)
{
    if (inPaper() && angle != 0.0 && !viewportOpen3D())
        return; // a folha não gira (dentro de uma viewport aberta, gira a vista dela)
    // Gira em volta do centro da tela.
    m_viewAngle = normalizeAngle(angle);
    if (m_viewAngle > kPi)
        m_viewAngle -= 2.0 * kPi;
    if (std::abs(m_viewAngle) < 1e-12)
        m_viewAngle = 0.0;
    m_cos = std::cos(m_viewAngle);
    m_sin = std::sin(m_viewAngle);
    if (std::abs(m_cos) < 1e-15)
        m_cos = 0.0;
    if (std::abs(m_sin) < 1e-15)
        m_sin = 0.0;
    emit viewChanged(m_pixelsPerMeter);
    emit viewRotated(upAzimuthDegrees());
    updateCursorPoint();
    update();
}

double DrawingView::upAzimuthDegrees() const
{
    double az = -m_viewAngle * 180.0 / kPi;
    while (az < 0.0)
        az += 360.0;
    while (az >= 360.0)
        az -= 360.0;
    return std::abs(az - 360.0) < 1e-9 ? 0.0 : az;
}

void DrawingView::animateToAzimuth(double azimuthDegrees)
{
    const double target = -azimuthDegrees * kPi / 180.0;
    double delta = std::remainder(target - m_viewAngle, 2.0 * kPi); // caminho mais curto
    if (!m_rotationAnimation) {
        m_rotationAnimation = new QVariantAnimation(this);
        m_rotationAnimation->setDuration(350);
        m_rotationAnimation->setEasingCurve(QEasingCurve::InOutCubic);
        connect(m_rotationAnimation, &QVariantAnimation::valueChanged, this,
                [this](const QVariant& v) { setViewAngle(v.toDouble()); });
    }
    m_rotationAnimation->stop();
    m_rotationAnimation->setStartValue(m_viewAngle);
    m_rotationAnimation->setEndValue(m_viewAngle + delta);
    m_rotationAnimation->start();
}

void DrawingView::zoomAt(const QPointF& screen, double factor)
{
    // Mantém o ponto sob o cursor parado na tela.
    const double x0 = (screen.x() - width() / 2.0) / m_pixelsPerMeter;
    const double y0 = -(screen.y() - height() / 2.0) / m_pixelsPerMeter;
    m_pixelsPerMeter = std::clamp(m_pixelsPerMeter * factor, kMinPixelsPerMeter, kMaxPixelsPerMeter);
    const double x1 = (screen.x() - width() / 2.0) / m_pixelsPerMeter;
    const double y1 = -(screen.y() - height() / 2.0) / m_pixelsPerMeter;
    shiftCenter(x0 - x1, y0 - y1);

    emit viewChanged(m_pixelsPerMeter);
    updateCursorPoint();
    update();
}

void DrawingView::zoomIn()
{
    zoomAt(QPointF(width() / 2.0, height() / 2.0), 1.5);
}

void DrawingView::zoomOut()
{
    zoomAt(QPointF(width() / 2.0, height() / 2.0), 1.0 / 1.5);
}

void DrawingView::zoomHome()
{
    m_center = kHomeCenter;
    m_pixelsPerMeter = kHomePixelsPerMeter;
    emit viewChanged(m_pixelsPerMeter);
    updateCursorPoint();
    update();
}

void DrawingView::zoomExtents()
{
    if (viewportZoomExtents())
        return;
    if (inPaper() && !m_doc->activeViewport()) {
        // Folha inteira na tela; se há objetos fora da folha (ex.: XREF em UTM colocada na
        // folha), mostra eles também, como o ZOOM Extents do AutoCAD.
        const LayoutDef* def = m_doc->layoutDef(m_doc->currentSpace());
        const Box objects = m_doc->bounds(m_pixelsPerMeter);
        const bool outside = def && objects.valid()
                             && (objects.minX < -def->paperWidth || objects.minY < -def->paperHeight
                                 || objects.maxX > 2 * def->paperWidth || objects.maxY > 2 * def->paperHeight);
        if (def && !outside) {
            m_center = {def->paperWidth / 2.0, def->paperHeight / 2.0};
            m_pixelsPerMeter = std::min(width() / (def->paperWidth * 1.08), height() / (def->paperHeight * 1.12));
            emit viewChanged(m_pixelsPerMeter);
            updateCursorPoint();
            update();
            return;
        }
    }
    if (m_tilt != 0.0 && zoomExtents3D(false))
        return;
    Box box = m_doc->bounds(m_pixelsPerMeter);
    if (inPaper() && !m_doc->activeViewport())
        if (const LayoutDef* def = m_doc->layoutDef(m_doc->currentSpace()))
            box.add(Box::fromCorners({0, 0}, {def->paperWidth, def->paperHeight}));
    if (!box.valid()) {
        zoomHome();
        return;
    }
    m_center = {(box.minX + box.maxX) / 2.0, (box.minY + box.maxY) / 2.0};
    // Tamanho do desenho na direção da vista (a vista pode estar girada).
    const double bw = box.maxX - box.minX, bh = box.maxY - box.minY;
    double w = std::abs(bw * m_cos) + std::abs(bh * m_sin);
    double h = std::abs(bw * m_sin) + std::abs(bh * m_cos);
    if (w > 0.0 || h > 0.0) {
        const double sx = w > 0.0 ? width() / w : kMaxPixelsPerMeter;
        const double sy = h > 0.0 ? height() / h : kMaxPixelsPerMeter;
        m_pixelsPerMeter = std::clamp(0.9 * std::min(sx, sy), kMinPixelsPerMeter, kMaxPixelsPerMeter);
    }
    emit viewChanged(m_pixelsPerMeter);
    updateCursorPoint();
    update();
}

void DrawingView::zoomToBox(const Box& box, double margin)
{
    if (!box.valid())
        return;
    m_center = {(box.minX + box.maxX) / 2.0, (box.minY + box.maxY) / 2.0};
    const double bw = std::max(box.maxX - box.minX, 1e-6) * margin, bh = std::max(box.maxY - box.minY, 1e-6) * margin;
    const double w = std::abs(bw * m_cos) + std::abs(bh * m_sin);
    const double h = std::abs(bw * m_sin) + std::abs(bh * m_cos);
    m_pixelsPerMeter = std::clamp(std::min(width() / w, height() / h), kMinPixelsPerMeter, kMaxPixelsPerMeter);
    emit viewChanged(m_pixelsPerMeter);
    updateCursorPoint();
    update();
}

void DrawingView::panTo(const WorldPoint& center)
{
    m_center = center;
    emit viewChanged(m_pixelsPerMeter);
    updateCursorPoint();
    update();
}

void DrawingView::setGridVisible(bool on) { m_gridVisible = on; update(); }
void DrawingView::setGridLabelsVisible(bool on) { m_gridLabelsVisible = on; update(); }
void DrawingView::setSnapEnabled(bool on) { m_snapEnabled = on; updateCursorPoint(); update(); }
void DrawingView::setSnapSpacing(double spacing) { if (spacing > 0.0) m_snapSpacing = spacing; updateCursorPoint(); update(); }
void DrawingView::setOrthoEnabled(bool on) { m_orthoEnabled = on; updateCursorPoint(); update(); }
void DrawingView::setOsnapEnabled(bool on) { m_osnapEnabled = on; updateCursorPoint(); update(); }

// ---------------------------------------------------------------- snaps

void DrawingView::updateCursorPoint()
{
    // Arrastando a alça de um objeto elevado: o mouse anda no plano da altura dele (vista 3D),
    // como se estivesse na cota zero.
    const double dragZ = m_hotGrip ? m_hotGrip->z : m_gripDrag ? m_gripDrag->z : 0.0;
    const WorldPoint raw = dragZ != 0.0 ? screenToWorldZ(m_mouse, dragZ) : screenToWorld(m_mouse);
    m_activeSnap.reset();
    WorldPoint p = raw;
    // Escolher objeto (TRIM, OFFSET...): sem OSNAP, SNAP nem ORTO.
    const bool picking = (m_tools->wantsPoint() && !m_tools->wantsObjectPick()) || m_hotGrip || m_gripDrag;
    const std::optional<WorldPoint> ref = m_hotGrip ? std::optional<WorldPoint>(m_hotGrip->world) : m_tools->referencePoint();

    m_activeSnapFrom.reset();
    const bool snapOn = (m_osnapEnabled || m_snapOverride) && !m_snapOverrideNone;
    if (picking && snapOn && m_mouseInside) {
        const quint32 modes = m_snapOverride ? (1u << int(*m_snapOverride)) : m_osnapModes;
        auto on = [modes](SnapType t) { return (modes & (1u << int(t))) != 0; };
        const double aperture = kSnapAperturePx / m_pixelsPerMeter;
        const Box box = Box::fromCorners(raw - WorldPoint{aperture, aperture}, raw + WorldPoint{aperture, aperture});

        struct Candidate { SnapPoint snap; std::optional<WorldPoint> from; };
        std::vector<Candidate> candidates;
        std::vector<SnapPoint> pts;
        std::vector<std::pair<size_t, Segment>> nearSegments; // (objeto, segmento)
        std::vector<double> nearZ;                            // altura de cada segmento (objeto elevado)
        std::vector<Segment> straight;                        // retas perto do cursor
        size_t index = 0;
        // Objetos do desenho e os trechos já feitos do comando atual (ex.: os
        // vértices da polilinha que está sendo desenhada), como no AutoCAD.
        std::vector<EntityPtr> snapSources;
        snapSources.reserve(m_doc->entities().size() + 2);
        const bool ignoreHatch = appOptions().ignoreHatch; // OPTIONS > Drafting
        for (const auto& [id, e] : m_doc->entities())
            if (m_doc->isVisible(*e) && !(ignoreHatch && e->type() == EntityType::Hatch))
                snapSources.push_back(e);
        for (const EntityPtr& e : m_tools->snapGeometry())
            snapSources.push_back(e);
        // Vista 3D inclinada: o cursor não está no plano Z=0 do objeto; os pontos são
        // comparados na tela, cada um na altura (elevação) do seu objeto.
        const bool tilted = std::abs(m_tsin) > 1e-9;
        for (const EntityPtr& e : snapSources) {
            ++index;
            // Objeto elevado numa vista 3D: o "perto do cursor" é medido no plano da altura dele.
            const Box eb = e->bounds(m_pixelsPerMeter);
            double ez = 0.0;
            Box ebox = box;
            if (tilted && std::isfinite(eb.minX)) {
                ez = e->zAt({(eb.minX + eb.maxX) / 2.0, (eb.minY + eb.maxY) / 2.0});
                if (ez != 0.0) {
                    const WorldPoint rz = screenToWorldZ(m_mouse, ez);
                    ebox = Box::fromCorners(rz - WorldPoint{aperture, aperture}, rz + WorldPoint{aperture, aperture});
                }
            }
            const bool near = eb.intersects(ebox);
            if (!near && !tilted)
                continue;
            const size_t firstPt = pts.size();
            e->snapPoints(pts);
            for (size_t k = firstPt; k < pts.size(); ++k)
                pts[k].z = e->zAt(pts[k].point);
            if (!near)
                continue;
            std::vector<Segment> segs;
            if (e->type() == EntityType::Hatch) {
                e->hitSegments(segs, m_pixelsPerMeter);
            } else if (e->type() == EntityType::Civil) {
                // Objeto de civil: só as partes que aparecem (layer ligado), sem os textos.
                // Ex.: superfície mostrando contorno e curvas de nível: o Nearest não pega os triângulos ocultos.
                for (const EntityPtr& part : static_cast<const CivilEntity&>(*e).items) {
                    if (part->type() == EntityType::Text)
                        continue;
                    const Layer* l = m_doc->layer(part->props.layer);
                    if (!l || l->visible())
                        part->segments(segs, m_pixelsPerMeter);
                }
            } else {
                e->segments(segs, m_pixelsPerMeter);
            }
            const bool isStraight = e->type() == EntityType::Line || e->type() == EntityType::Polyline;
            for (const Segment& s : segs)
                if (segmentIntersectsBox(s, ebox)) {
                    nearSegments.emplace_back(index, s);
                    nearZ.push_back(ez);
                    if (isStraight)
                        straight.push_back(s);
                }

            // Tangente a círculo/arco a partir do último ponto.
            if (ref && on(SnapType::Tangent)
                && (e->type() == EntityType::Circle || e->type() == EntityType::Arc)) {
                WorldPoint c;
                double r = 0.0, a0 = 0.0, sw = 2.0 * kPi;
                if (e->type() == EntityType::Circle) {
                    const auto& ci = static_cast<const CircleEntity&>(*e);
                    c = ci.center;
                    r = ci.radius;
                } else {
                    const auto& ar = static_cast<const ArcEntity&>(*e);
                    c = ar.center;
                    r = ar.radius;
                    a0 = ar.startAngle;
                    sw = ar.sweep;
                }
                const double d = distance(*ref, c);
                if (d > r && r > 0.0) {
                    const double base = std::atan2(ref->y - c.y, ref->x - c.x);
                    const double alpha = std::acos(r / d);
                    for (double a : {base + alpha, base - alpha})
                        if (normalizeAngle(a - a0) <= sw + 1e-12)
                            candidates.push_back({{SnapType::Tangent, {c.x + r * std::cos(a), c.y + r * std::sin(a)}}, {}});
                }
            }
        }
        for (const SnapPoint& sp : pts)
            if (on(sp.type))
                candidates.push_back({sp, {}});

        // Interseções entre objetos diferentes perto do cursor.
        if (on(SnapType::Intersection) && nearSegments.size() <= 400) {
            for (size_t i = 0; i < nearSegments.size(); ++i)
                for (size_t j = i + 1; j < nearSegments.size(); ++j) {
                    if (nearSegments[i].first == nearSegments[j].first)
                        continue;
                    const Segment& a = nearSegments[i].second;
                    const Segment& b = nearSegments[j].second;
                    if (nearZ[i] != nearZ[j])
                        continue; // em alturas diferentes não se cruzam
                    if (auto x = segmentIntersection(a.a, a.b, b.a, b.b)) {
                        SnapPoint sp{SnapType::Intersection, *x};
                        sp.z = nearZ[i];
                        candidates.push_back({sp, {}});
                    }
                }
        }

        // Perpendicular e mais próximo.
        for (size_t n = 0; n < nearSegments.size(); ++n) {
            const Segment& s = nearSegments[n].second;
            const double sz = nearZ[n];
            if (ref && on(SnapType::Perpendicular))
                if (auto foot = perpendicularFoot(*ref, s.a, s.b)) {
                    SnapPoint sp{SnapType::Perpendicular, *foot};
                    sp.z = sz;
                    candidates.push_back({sp, {}});
                }
            if (on(SnapType::Nearest)) {
                const WorldPoint q = sz != 0.0 ? screenToWorldZ(m_mouse, sz) : raw;
                const WorldPoint d = s.b - s.a;
                const double len2 = d.x * d.x + d.y * d.y;
                double t = len2 > 0.0 ? ((q.x - s.a.x) * d.x + (q.y - s.a.y) * d.y) / len2 : 0.0;
                t = std::clamp(t, 0.0, 1.0);
                SnapPoint sp{SnapType::Nearest, {s.a.x + d.x * t, s.a.y + d.y * t}};
                sp.z = sz;
                candidates.push_back({sp, {}});
            }
        }

        // Retas "marcadas" (como o AutoCAD: passar o cursor por cima):
        // extensão, paralelo e interseção aparente (prolongamentos).
        for (const Segment& s : straight) {
            const bool known = std::any_of(m_acquired.begin(), m_acquired.end(), [&](const Segment& a) {
                return distance(a.a, s.a) < 1e-9 && distance(a.b, s.b) < 1e-9;
            });
            if (!known) {
                m_acquired.push_back(s);
                if (m_acquired.size() > 4)
                    m_acquired.erase(m_acquired.begin());
            }
        }
        auto unit = [](const Segment& s) {
            const WorldPoint d = s.b - s.a;
            const double len = std::hypot(d.x, d.y);
            return len > 0.0 ? WorldPoint{d.x / len, d.y / len} : WorldPoint{0.0, 0.0};
        };
        for (const Segment& s : m_acquired) {
            const WorldPoint u = unit(s);
            if (u.x == 0.0 && u.y == 0.0)
                continue;
            if (on(SnapType::Extension)) {
                for (const auto& [end, sign] : {std::pair{s.b, 1.0}, std::pair{s.a, -1.0}}) {
                    const double t = ((raw.x - end.x) * u.x + (raw.y - end.y) * u.y) * sign;
                    if (t <= 0.0)
                        continue;
                    const WorldPoint foot{end.x + u.x * t * sign, end.y + u.y * t * sign};
                    if (distance(foot, raw) < aperture)
                        candidates.push_back({{SnapType::Extension, foot}, end});
                }
            }
            if (ref && on(SnapType::Parallel)) {
                const double t = (raw.x - ref->x) * u.x + (raw.y - ref->y) * u.y;
                const WorldPoint foot{ref->x + u.x * t, ref->y + u.y * t};
                if (distance(foot, raw) < aperture && std::abs(t) > aperture)
                    candidates.push_back({{SnapType::Parallel, foot}, *ref});
            }
        }
        if (on(SnapType::ApparentIntersection)) {
            std::vector<Segment> lines = m_acquired;
            for (size_t i = 0; i < lines.size(); ++i)
                for (size_t j = i + 1; j < lines.size(); ++j) {
                    const WorldPoint p0 = lines[i].a, r = lines[i].b - lines[i].a;
                    const WorldPoint q = lines[j].a, s = lines[j].b - lines[j].a;
                    const double rxs = r.x * s.y - r.y * s.x;
                    if (std::abs(rxs) < 1e-12 * (std::hypot(r.x, r.y) * std::hypot(s.x, s.y) + 1e-30))
                        continue;
                    const double t = ((q.x - p0.x) * s.y - (q.y - p0.y) * s.x) / rxs;
                    const WorldPoint x{p0.x + r.x * t, p0.y + r.y * t};
                    if (distance(x, raw) < aperture)
                        candidates.push_back({{SnapType::ApparentIntersection, x}, {}});
                }
        }

        // O mais perto ganha; pontos "fortes" têm preferência sobre os "fracos".
        double best = std::numeric_limits<double>::infinity();
        for (const Candidate& c : candidates) {
            double d = distance(c.snap.point, raw);
            if (tilted && c.snap.z != 0.0) {
                const QPointF sp = worldToScreenZ(c.snap.point, c.snap.z);
                d = std::hypot(sp.x() - m_mouse.x(), sp.y() - m_mouse.y()) / m_pixelsPerMeter;
            }
            if (d > aperture)
                continue;
            switch (c.snap.type) {
            case SnapType::Perpendicular:
            case SnapType::Tangent: d += 0.3 * aperture; break;
            case SnapType::Extension:
            case SnapType::Parallel: d += 0.5 * aperture; break;
            case SnapType::Nearest: d += 0.8 * aperture; break;
            default: break;
            }
            if (d < best) {
                best = d;
                m_activeSnap = c.snap;
                m_activeSnapFrom = c.from;
            }
        }
        if (m_activeSnap)
            p = m_activeSnap->point;
    }

    if (picking && !m_activeSnap) {
        if (m_snapEnabled && m_snapSpacing > 0.0) {
            p.x = std::round(p.x / m_snapSpacing) * m_snapSpacing;
            p.y = std::round(p.y / m_snapSpacing) * m_snapSpacing;
        }
        const std::optional<WorldPoint> orthoRef =
            m_hotGrip ? std::optional<WorldPoint>(m_hotGrip->world) : m_tools->orthoReference();
        m_polarTrack.reset();
        if (m_orthoEnabled && orthoRef && m_isoEnabled) {
            // Isométrico: só 30°, 90° e 150° (e os opostos).
            const WorldPoint d = p - *orthoRef;
            double bestDot = -1;
            WorldPoint bestDir{1, 0};
            for (double deg : {30.0, 90.0, 150.0}) {
                const WorldPoint u{std::cos(deg * kPi / 180), std::sin(deg * kPi / 180)};
                const double dt = std::abs(d.x * u.x + d.y * u.y);
                if (dt > bestDot) {
                    bestDot = dt;
                    bestDir = u;
                }
            }
            const double t = d.x * bestDir.x + d.y * bestDir.y;
            p = *orthoRef + bestDir * t;
        } else if (m_orthoEnabled && orthoRef) {
            if (std::abs(p.x - orthoRef->x) >= std::abs(p.y - orthoRef->y))
                p.y = orthoRef->y;
            else
                p.x = orthoRef->x;
        } else if (m_polarEnabled && orthoRef && distance(p, *orthoRef) > 0) {
            // Polar: perto de um múltiplo do ângulo, prende na linha (como no CAD).
            const double inc = std::max(1.0, m_polarIncrement) * kPi / 180;
            const double ang = std::atan2(p.y - orthoRef->y, p.x - orthoRef->x);
            const double snapped = std::round(ang / inc) * inc;
            const WorldPoint u{std::cos(snapped), std::sin(snapped)};
            const WorldPoint d = p - *orthoRef;
            const double along = d.x * u.x + d.y * u.y;
            const double off = std::abs(d.x * u.y - d.y * u.x);
            if (along > 0 && off * m_pixelsPerMeter < 10.0) {
                p = *orthoRef + u * along;
                m_polarTrack = std::make_pair(*orthoRef, snapped);
            }
        }
    }

    // Alças: o cursor gruda na alça embaixo dele (qualquer objeto), como no CAD.
    double cursorZ = m_activeSnap && p.x == m_activeSnap->point.x && p.y == m_activeSnap->point.y ? m_activeSnap->z : 0.0;
    if (!m_tools->isActive() && !m_hotGrip && !m_gripDrag)
        if (const std::optional<ObjGrip> g = gripUnderMouse()) {
            p = g->world;
            cursorZ = g->z;
        }
    m_cursorPoint = p;
    m_cursorZ = cursorZ;
    m_tools->setViewScale(m_pixelsPerMeter);
    m_tools->setCursorZ(cursorZ);
    m_tools->setCursor(p);
    if (m_mouseInside)
        emit cursorMoved(p.x, p.y);
}

// ---------------------------------------------------------------- seleção

bool DrawingView::cancelSelectionWindow()
{
    if (m_orbitMode) {
        setOrbitMode(false);
        return true;
    }
    if (m_gripMenu && m_gripMenu->isVisible()) {
        hideGripMenu();
        return true;
    }
    if (m_cycleList) {
        hideCycleList();
        return true;
    }
    if (m_hotGrip || m_gripDrag) { // Esc solta a alça
        m_hotGrip.reset();
        m_gripDrag.reset();
        m_hiddenEntity = 0;
        update();
        return true;
    }
    if (!m_dragging && !m_windowPending)
        return false;
    m_dragging = m_windowPending = false;
    update();
    return true;
}

QPointF DrawingView::worldToScreenZ(const WorldPoint& world, double z) const
{
    float vx = 0.0f, vy = 0.0f;
    project(world.x, world.y, z, vx, vy);
    return {width() / 2.0 + vx * m_pixelsPerMeter, height() / 2.0 - vy * m_pixelsPerMeter};
}

void DrawingView::screenSegments(const Entity& e, std::vector<std::pair<QPointF, QPointF>>& out) const
{
    if (e.type() == EntityType::Civil && !inPaper() && m_tilt != 0.0) {
        for (const EntityPtr& part : *partsFor(e)) // o que está desenhado na vista 3D
            screenSegments(*part, out);
        return;
    }
    if (e.type() == EntityType::Modeler) {
        std::vector<std::pair<ModelerEntity::V3, ModelerEntity::V3>> edges;
        static_cast<const ModelerEntity&>(e).edges3d(edges);
        for (const auto& [a, b] : edges)
            out.push_back({worldToScreenZ({a.x, a.y}, a.z), worldToScreenZ({b.x, b.y}, b.z)});
        return;
    }
    std::vector<Segment> segs;
    e.hitSegments(segs, m_pixelsPerMeter);
    out.reserve(out.size() + segs.size());
    for (const Segment& s : segs)
        out.push_back({worldToScreenZ(s.a, e.zAt(s.a)), worldToScreenZ(s.b, e.zAt(s.b))});
}

double DrawingView::screenDistance(const Entity& e, const QPointF& s) const
{
    // Filtro rápido: os cantos da caixa do objeto, na altura dele.
    // Sólidos e objetos de civil têm altura: a caixa na cota de um ponto só não serve.
    const Box b = e.bounds(m_pixelsPerMeter);
    if (b.valid() && e.type() != EntityType::Modeler && e.type() != EntityType::Civil) {
        QRectF r;
        bool first = true;
        for (const WorldPoint c : {WorldPoint{b.minX, b.minY}, WorldPoint{b.maxX, b.minY}, WorldPoint{b.maxX, b.maxY}, WorldPoint{b.minX, b.maxY}}) {
            const QPointF q = worldToScreenZ(c, e.zAt(c));
            r = first ? QRectF(q, q) : r.united(QRectF(q, q));
            first = false;
        }
        // Z pode variar no objeto (linha 3D): a folga cobre o resto pelo cálculo exato abaixo.
        if (dynamic_cast<const LineEntity*>(&e) == nullptr && !r.adjusted(-kPickTolerancePx - 2, -kPickTolerancePx - 2, kPickTolerancePx + 2, kPickTolerancePx + 2).contains(s))
            return std::numeric_limits<double>::infinity();
    }
    std::vector<std::pair<QPointF, QPointF>> segs;
    screenSegments(e, segs);
    double best = std::numeric_limits<double>::infinity();
    for (const auto& [a, q] : segs)
        best = std::min(best, distanceToSegment(WorldPoint{s.x(), s.y()}, WorldPoint{a.x(), a.y()}, WorldPoint{q.x(), q.y()}));
    return best;
}

quint64 DrawingView::entityAt(const WorldPoint& p) const
{
    if (screenPicking()) {
        const QPointF s = worldToScreen(p);
        quint64 bestId = 0;
        double best = kPickTolerancePx;
        for (const auto& [id, e] : m_doc->entities()) {
            if (!m_doc->isSelectable(*e))
                continue;
            const double d = screenDistance(*e, s);
            if (d <= best) {
                best = d;
                bestId = id;
            }
        }
        return bestId ? bestId : faceAt(s); // estilos com faces: clicar na face também pega o objeto
    }
    const double tolerance = kPickTolerancePx / m_pixelsPerMeter;
    const Box box = Box::fromCorners(p - WorldPoint{tolerance, tolerance}, p + WorldPoint{tolerance, tolerance});
    quint64 bestId = 0;
    double best = tolerance;
    for (const auto& [id, e] : m_doc->entities()) {
        if (!m_doc->isSelectable(*e) || !e->bounds(m_pixelsPerMeter).intersects(box))
            continue;
        const double d = e->distanceTo(p, m_pixelsPerMeter);
        if (d <= best) {
            best = d;
            bestId = id;
        }
    }
    return bestId ? bestId : faceAt(worldToScreen(p));
}

std::vector<quint64> DrawingView::entitiesAt(const WorldPoint& p) const
{
    if (screenPicking()) {
        const QPointF s = worldToScreen(p);
        std::vector<std::pair<double, quint64>> found;
        for (const auto& [id, e] : m_doc->entities())
            if (m_doc->isSelectable(*e))
                if (const double d = screenDistance(*e, s); d <= kPickTolerancePx)
                    found.push_back({d, id});
        std::sort(found.begin(), found.end());
        std::vector<quint64> ids;
        for (const auto& f : found)
            ids.push_back(f.second);
        return ids;
    }
    const double tolerance = kPickTolerancePx / m_pixelsPerMeter;
    const Box box = Box::fromCorners(p - WorldPoint{tolerance, tolerance}, p + WorldPoint{tolerance, tolerance});
    std::vector<std::pair<double, quint64>> found;
    for (const auto& [id, e] : m_doc->entities()) {
        if (!m_doc->isSelectable(*e) || !e->bounds(m_pixelsPerMeter).intersects(box))
            continue;
        const double d = e->distanceTo(p, m_pixelsPerMeter);
        if (d <= tolerance)
            found.push_back({d, id});
    }
    std::sort(found.begin(), found.end());
    std::vector<quint64> ids;
    for (const auto& f : found)
        ids.push_back(f.second);
    return ids;
}

bool DrawingView::selectionRemoves(Qt::KeyboardModifiers mods)
{
    // OPTIONS > Selection > "Use Shift to add to selection" (PICKADD 0): sem Shift a seleção nova
    // substitui a anterior; com Shift, soma. Desligado (padrão): soma sempre; Shift tira.
    const bool shift = mods & Qt::ShiftModifier;
    if (!appOptions().shiftToAdd || m_tools->isActive())
        return shift;
    if (!shift)
        m_doc->clearSelection();
    return false;
}

void DrawingView::pickAt(const QPointF& screen, bool remove)
{
    // Ciclo de seleção: com objetos sobrepostos, abre a lista "Seleção" para escolher qual.
    if (m_selCycling) {
        const std::vector<quint64> ids = entitiesAt(screenToWorld(screen));
        if (ids.empty())
            return;
        if (ids.size() > 1) {
            showCycleList(screen, ids, remove);
            return;
        }
        if (QLineF(screen, m_cycleScreen).length() < 4 && ids == m_cycleIds) {
            const quint64 previous = m_cycleIds[m_cycleIndex % m_cycleIds.size()];
            m_cycleIndex = (m_cycleIndex + 1) % ids.size();
            if (!remove)
                m_doc->select({previous}, true);
        } else {
            m_cycleIds = ids;
            m_cycleIndex = 0;
        }
        m_cycleScreen = screen;
        m_doc->select({ids[m_cycleIndex]}, remove);
        return;
    }
    if (const quint64 id = entityAt(screenToWorld(screen)))
        m_doc->select({id}, remove);
}

void DrawingView::selectWindow(const QPointF& a, const QPointF& b, bool remove)
{
    if (screenPicking()) {
        // Vista girada ou em 3D: testa na tela (a janela é um retângulo da tela), com o Z de cada objeto.
        const QRectF rect = QRectF(a, b).normalized();
        const Box screenBox{rect.left(), rect.top(), rect.right(), rect.bottom()};
        const bool crossing = b.x() < a.x();
        std::vector<quint64> ids;
        for (const auto& [id, e] : m_doc->entities()) {
            if (!m_doc->isSelectable(*e))
                continue;
            std::vector<std::pair<QPointF, QPointF>> segs;
            screenSegments(*e, segs);
            if (segs.empty())
                continue;
            bool allInside = true, anyCross = false;
            for (const auto& [p, q] : segs) {
                const Segment s{{p.x(), p.y()}, {q.x(), q.y()}};
                if (!rect.contains(p) || !rect.contains(q))
                    allInside = false;
                if (segmentIntersectsBox(s, screenBox))
                    anyCross = true;
            }
            if (allInside || (crossing && anyCross))
                ids.push_back(id);
        }
        m_doc->select(ids, remove);
        return;
    }
    const Box box = Box::fromCorners(screenToWorld(a), screenToWorld(b));
    const bool crossing = b.x() < a.x(); // da direita para a esquerda: seleção cruzada
    std::vector<quint64> ids;
    for (const auto& [id, e] : m_doc->entities()) {
        if (!m_doc->isSelectable(*e))
            continue;
        const bool hit = crossing ? (e->insideBox(box, m_pixelsPerMeter) || e->crossesBox(box, m_pixelsPerMeter))
                                  : e->insideBox(box, m_pixelsPerMeter);
        if (hit)
            ids.push_back(id);
    }
    m_doc->select(ids, remove);
}

// ---------------------------------------------------------------- OpenGL

void DrawingView::initializeGL()
{
    initializeOpenGLFunctions();

    m_program = new QOpenGLShaderProgram;
    if (!m_program->addShaderFromSourceCode(QOpenGLShader::Vertex, kVertexShader)
        || !m_program->addShaderFromSourceCode(QOpenGLShader::Fragment, kFragmentShader)
        || !m_program->link()) {
        qWarning() << "Falha ao compilar os shaders:" << m_program->log();
    }
    m_uScale = m_program->uniformLocation("uScale");
    m_uDepth = m_program->uniformLocation("uDepth");

    m_vao.create();
    QOpenGLVertexArrayObject::Binder vaoBinder(&m_vao);

    m_vbo.create();
    m_vbo.setUsagePattern(QOpenGLBuffer::DynamicDraw);
    m_vbo.bind();

    m_program->bind();
    m_program->enableAttributeArray(0);
    m_program->setAttributeBuffer(0, GL_FLOAT, offsetof(Vertex, x), 2, sizeof(Vertex));
    m_program->enableAttributeArray(1);
    m_program->setAttributeBuffer(1, GL_FLOAT, offsetof(Vertex, r), 4, sizeof(Vertex));
    m_program->enableAttributeArray(2);
    m_program->setAttributeBuffer(2, GL_FLOAT, offsetof(Vertex, w), 1, sizeof(Vertex));
    m_program->release();

    m_vbo.release();

    m_imageProgram = new QOpenGLShaderProgram;
    if (!m_imageProgram->addShaderFromSourceCode(QOpenGLShader::Vertex, kImageVertexShader)
        || !m_imageProgram->addShaderFromSourceCode(QOpenGLShader::Fragment, kImageFragmentShader)
        || !m_imageProgram->link())
        qWarning() << "Falha ao compilar os shaders de imagem:" << m_imageProgram->log();
    m_imageVao.create();
    QOpenGLVertexArrayObject::Binder imageBinder(&m_imageVao);
    m_imageVbo.create();
    m_imageVbo.setUsagePattern(QOpenGLBuffer::DynamicDraw);
    m_imageVbo.bind();
    m_imageProgram->bind();
    m_imageProgram->enableAttributeArray(0);
    m_imageProgram->setAttributeBuffer(0, GL_FLOAT, 0, 2, 4 * sizeof(float));
    m_imageProgram->enableAttributeArray(1);
    m_imageProgram->setAttributeBuffer(1, GL_FLOAT, 2 * sizeof(float), 2, 4 * sizeof(float));
    m_imageProgram->release();
    m_imageVbo.release();
}

void DrawingView::resizeGL(int, int)
{
    emit viewChanged(m_pixelsPerMeter);
}

void DrawingView::paintGL()
{
    const qreal dpr = devicePixelRatioF();
    glViewport(0, 0, int(width() * dpr), int(height() * dpr));
    const bool paper = inPaper();
    const QColor background = paper ? sheetBackground() : kBackground;
    glClearColor(background.redF(), background.greenF(), background.blueF(), 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    if (width() <= 0 || height() <= 0 || !m_program || !m_program->isLinked())
        return;

    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    m_mapDrawn = false;
    if (!paper)
        drawBaseMap(); // o mapa fica embaixo até da grade
    if (!paper && m_gridVisible && std::abs(m_tcos) > 0.35) {
        // A grade vem primeiro: fica embaixo de tudo (imagens, hachuras, linhas).
        // De lado, a grade vira uma linha: não desenha.
        std::vector<Vertex> grid;
        buildGrid(grid);
        if (!grid.empty()) {
            m_program->bind();
            m_program->setUniformValue(m_uScale, QVector2D(float(2.0 * m_pixelsPerMeter / width()),
                                                           float(2.0 * m_pixelsPerMeter / height())));
            QOpenGLVertexArrayObject::Binder vaoBinder(&m_vao);
            m_vbo.bind();
            m_vbo.allocate(grid.data(), int(grid.size() * sizeof(Vertex)));
            glDrawArrays(GL_LINES, 0, GLsizei(grid.size()));
            m_vbo.release();
            m_program->release();
        }
    }
    if (!paper)
        drawImages(); // embaixo das linhas
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    std::vector<Vertex> vertices;
    std::vector<Vertex> triangles;
    vertices.reserve(16384);
    m_texts.clear();
    m_thick = &triangles;
    const DrawContext top;
    std::vector<std::pair<quint64, const Entity*>> selectedList;
    if (paper) {
        std::vector<Vertex> sheetTris;
        buildPaper(vertices, triangles, &sheetTris);
        // Papel primeiro, depois as imagens (da folha e das viewports), depois as linhas por cima.
        if (!sheetTris.empty()) {
            m_program->bind();
            m_program->setUniformValue(m_uScale, QVector2D(float(2.0 * m_pixelsPerMeter / width()),
                                                           float(2.0 * m_pixelsPerMeter / height())));
            QOpenGLVertexArrayObject::Binder vaoBinder(&m_vao);
            m_vbo.bind();
            m_vbo.allocate(sheetTris.data(), int(sheetTris.size() * sizeof(Vertex)));
            glDrawArrays(GL_TRIANGLES, 0, GLsizei(sheetTris.size()));
            m_vbo.release();
            m_program->release();
        }
        drawPaperImages();
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    } else {
        const int space = m_doc->editSpace();
        const std::set<quint64> stateHidden = m_doc->inBlockEditor() ? m_doc->blockEditorHidden() : std::set<quint64>();
        static const QColor dimmed(95, 100, 110);
        // Selecionados numa passada à parte, desenhada por último: aparecem inteiros por
        // cima de tudo (hachuras, sólidos e linhas), como no AutoCAD.
        for (const auto& [id, e] : m_doc->inDrawOrder())
            if (id != m_hiddenEntity && e->space == space && !m_doc->isTempHidden(e.get())) {
                m_extraFade = m_doc->isRefEditFaded(id) ? 50 : 0; // XFADECTL do REFEDIT
                if (id != m_cycleHighlight && m_doc->isSelected(id))
                    selectedList.push_back({id, e.get()});
                else
                    addEntity(vertices, *e, top,
                              id == m_cycleHighlight ? &kCycleColor : stateHidden.count(id) ? &dimmed : nullptr);
            }
        m_extraFade = 0;
        if (m_doc->inBlockEditor()) {
            // Ponto base do bloco: cruz e quadrado.
            const WorldPoint b = m_doc->blockEditorBase();
            const double s = 12.0 / m_pixelsPerMeter;
            static const QColor baseColor(240, 170, 60);
            addLine(vertices, {b.x - s, b.y}, {b.x + s, b.y}, baseColor);
            addLine(vertices, {b.x, b.y - s}, {b.x, b.y + s}, baseColor);
            const double q = s * 0.4;
            addLine(vertices, {b.x - q, b.y - q}, {b.x + q, b.y - q}, baseColor);
            addLine(vertices, {b.x + q, b.y - q}, {b.x + q, b.y + q}, baseColor);
            addLine(vertices, {b.x + q, b.y + q}, {b.x - q, b.y + q}, baseColor);
            addLine(vertices, {b.x - q, b.y + q}, {b.x - q, b.y - q}, baseColor);
        }
    }
    // Nos estilos com faces, o que está sendo desenhado fica por cima (não some dentro do terreno).
    const size_t depthLines = vertices.size(), depthTriangles = triangles.size();
    // O que está sendo desenhado já aparece com a cor, o tipo de linha e a espessura
    // atuais (do layer atual ou ByLayer), como no CAD. Cópias de objetos mantêm as suas.
    for (const EntityPtr& e : m_tools->preview()) {
        if (e->props == EntityProps()) {
            auto stamped = e->clone();
            stamped->props = m_doc->currentProps();
            stamped->props.layer = m_doc->currentLayer();
            addEntity(vertices, *stamped, top, nullptr);
        } else {
            addEntity(vertices, *e, top, nullptr);
        }
    }
    m_paperColors = false;
    m_thick = nullptr;
    m_lineWidthPx = 0.0;
    // Arraste de grip e cursor: por cima de tudo, até dos selecionados.
    std::vector<Vertex> overlay;
    if (m_gripDrag)
        if (const EntityPtr g = dynGripDragged(m_cursorPoint))
            addEntity(overlay, *g, top, &kPreviewColor);
    if (m_hotGrip)
        if (const EntityPtr g = hotGripPreview(m_cursorPoint))
            addEntity(overlay, *g, top, &kPreviewColor);
    if (m_mouseInside)
        buildCursor(overlay);

    const bool faces = showsFaces();
    if (faces) {
        updateFaces();
        const QVector2D depth = depthRange(vertices, triangles);
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_LEQUAL);
        glDepthMask(GL_TRUE);
        glClear(GL_DEPTH_BUFFER_BIT);
        drawFaces(depth, background);
        m_program->bind();
        m_program->setUniformValue(m_uScale, QVector2D(float(2.0 * m_pixelsPerMeter / width()),
                                                       float(2.0 * m_pixelsPerMeter / height())));
        m_program->setUniformValue(m_uDepth, depth);
        QOpenGLVertexArrayObject::Binder vaoBinder(&m_vao);
        m_vbo.bind();
        if (depthTriangles > 0) {
            m_vbo.allocate(triangles.data(), int(depthTriangles * sizeof(Vertex)));
            glDrawArrays(GL_TRIANGLES, 0, GLsizei(depthTriangles));
        }
        if (depthLines > 0) {
            m_vbo.allocate(vertices.data(), int(depthLines * sizeof(Vertex)));
            glDrawArrays(GL_LINES, 0, GLsizei(depthLines));
        }
        m_vbo.release();
        m_program->setUniformValue(m_uDepth, QVector2D());
        m_program->release();
        glDisable(GL_DEPTH_TEST);
        vertices.erase(vertices.begin(), vertices.begin() + std::ptrdiff_t(depthLines));
        triangles.erase(triangles.begin(), triangles.begin() + std::ptrdiff_t(depthTriangles));
    }
    if (!vertices.empty() || !triangles.empty()) {
        m_program->bind();
        m_program->setUniformValue(m_uScale, QVector2D(float(2.0 * m_pixelsPerMeter / width()),
                                                       float(2.0 * m_pixelsPerMeter / height())));
        QOpenGLVertexArrayObject::Binder vaoBinder(&m_vao);
        m_vbo.bind();
        if (!triangles.empty()) {
            m_vbo.allocate(triangles.data(), int(triangles.size() * sizeof(Vertex)));
            glDrawArrays(GL_TRIANGLES, 0, GLsizei(triangles.size()));
        }
        if (!vertices.empty()) {
            m_vbo.allocate(vertices.data(), int(vertices.size() * sizeof(Vertex)));
            glDrawArrays(GL_LINES, 0, GLsizei(vertices.size()));
        }
        m_vbo.release();
        m_program->release();
    }
    if (!selectedList.empty() || !overlay.empty()) {
        std::vector<Vertex> selLines, selTris;
        m_thick = &selTris;
        for (const auto& [id, e] : selectedList) {
            m_extraFade = m_doc->isRefEditFaded(id) ? 50 : 0;
            addSelected(selLines, *e, top);
        }
        m_extraFade = 0;
        m_thick = nullptr;
        m_lineWidthPx = 0.0;
        m_program->bind();
        m_program->setUniformValue(m_uScale, QVector2D(float(2.0 * m_pixelsPerMeter / width()),
                                                       float(2.0 * m_pixelsPerMeter / height())));
        QOpenGLVertexArrayObject::Binder vaoBinder(&m_vao);
        m_vbo.bind();
        if (!selTris.empty()) {
            m_vbo.allocate(selTris.data(), int(selTris.size() * sizeof(Vertex)));
            glDrawArrays(GL_TRIANGLES, 0, GLsizei(selTris.size()));
        }
        selLines.insert(selLines.end(), overlay.begin(), overlay.end());
        if (!selLines.empty()) {
            m_vbo.allocate(selLines.data(), int(selLines.size() * sizeof(Vertex)));
            glDrawArrays(GL_LINES, 0, GLsizei(selLines.size()));
        }
        m_vbo.release();
        m_program->release();
    }

    // Camada 2D por cima: textos, rótulos da grade, seta do Norte, marcadores.
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setRenderHint(QPainter::TextAntialiasing);
    drawTexts(painter);
    if (!paper) {
        if (m_gridVisible && m_gridLabelsVisible && m_viewAngle == 0.0 && m_tilt == 0.0)
            drawGridLabels(painter);
        if (appOptions().viewCube) {
            drawCompass(painter);
            drawViewCube(painter);
        }
        if (appOptions().ucsIcon)
            drawUcsIcon(painter);
        drawViewportControls(painter);
    }
    if (m_mapDrawn)
        drawMapAttribution(painter);
    if (paper)
        drawActiveViewport(painter);
    drawConstraints(painter);
    drawDynGrips(painter);
    if (m_polarTrack && m_mouseInside) {
        // Linha de rastreamento polar pontilhada e a dica com distância e ângulo.
        const QPointF a = worldToScreen(m_polarTrack->first);
        const QPointF dir(std::cos(m_polarTrack->second), -std::sin(m_polarTrack->second));
        const QPointF far = a + QPointF(dir.x() * m_cos - dir.y() * -m_sin, dir.y() * m_cos + dir.x() * -m_sin) * 4000;
        painter.setPen(QPen(QColor(120, 200, 120), 1, Qt::DashLine));
        painter.drawLine(a, far);
        const QPointF c = worldToScreen(m_cursorPoint);
        const QString tip = tr("Polar: %1 < %2°").arg(QLocale().toString(distance(m_cursorPoint, m_polarTrack->first), 'f', 3),
                                                       QLocale().toString(m_polarTrack->second * 180 / kPi, 'f', 0));
        const QRectF r = QRectF(painter.fontMetrics().boundingRect(tip).adjusted(-6, -3, 6, 3)).translated(c + QPointF(18, 34));
        painter.fillRect(r, QColor(30, 34, 40, 230));
        painter.setPen(QColor(220, 225, 232));
        painter.drawText(r, Qt::AlignCenter, tip);
    }
    if (m_dynInput && m_mouseInside)
        drawDynamicInput(painter);
    if (m_doc->inBlockEditor()) {
        // Faixa no topo: qual bloco está aberto.
        painter.save();
        QFont f = painter.font();
        f.setPixelSize(13);
        f.setBold(true);
        painter.setFont(f);
        const QString text = tr("BLOCK EDITOR: %1%2   -   BCLOSE to close").arg(m_doc->blockEditorName(),
                                                                                m_doc->blockEditorModified() ? QStringLiteral(" *") : QString());
        const double tw = QFontMetricsF(f).horizontalAdvance(text);
        const QRectF r((width() - tw) / 2 - 14, 8, tw + 28, 26);
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(230, 150, 40));
        painter.drawRoundedRect(r, 5, 5);
        painter.setPen(Qt::white);
        painter.drawText(r, Qt::AlignCenter, text);
        painter.restore();
    }
    drawSelectionWindow(painter);
    drawVertexMarker(painter);
    drawSnapMarker(painter);
    if (m_activeFrame) {
        painter.setPen(QPen(QColor(59, 130, 246), 3.0));
        painter.setBrush(Qt::NoBrush);
        painter.drawRect(QRectF(1.5, 1.5, width() - 3.0, height() - 3.0));
    }
}

bool DrawingView::viewportOpen3D() const
{
    // Viewport aberta (MSPACE) e destravada: a vista dela pode girar e ficar em 3D.
    const quint64 id = m_doc->activeViewport();
    if (!inPaper() || !id || id != m_viewViewport)
        return false;
    const auto vp = std::dynamic_pointer_cast<const ViewportEntity>(m_doc->entity(id));
    return vp && !vp->locked;
}

void DrawingView::setView3D(double angle, double tilt)
{
    if (inPaper() && !viewportOpen3D())
        return;
    if (inPaper()) // na viewport, nunca de lado (a folha viraria uma linha)
        tilt = std::clamp(tilt, 0.0, 89.0 * kPi / 180.0);
    tilt = std::clamp(tilt, 0.0, kPi);
    m_tilt = tilt < 1e-9 ? 0.0 : tilt;
    m_tcos = std::cos(m_tilt);
    m_tsin = std::sin(m_tilt);
    if (std::abs(m_tcos) < 1e-12)
        m_tcos = 0.0;
    if (std::abs(m_tsin) < 1e-12)
        m_tsin = 0.0;
    if (m_tilt == 0.0 && !m_orbiting) // orbitando: guarda a cota em volta da qual a vista gira
        m_centerZ = 0.0;
    setViewAngle(angle); // atualiza a tela e avisa
}

void DrawingView::setPresetView(Preset preset)
{
    const double iso = std::atan(std::sqrt(2.0)); // 54,74°: isométrica
    const double h = kPi / 2.0;
    switch (preset) {
    case Preset::Top: setView3D(0.0, 0.0); break;
    case Preset::Bottom: setView3D(0.0, kPi); break;
    case Preset::Front: setView3D(0.0, h); break;
    case Preset::Back: setView3D(kPi, h); break;
    case Preset::Left: setView3D(-h, h); break;
    case Preset::Right: setView3D(h, h); break;
    case Preset::SWIso: setView3D(-kPi / 4.0, iso); break;
    case Preset::SEIso: setView3D(kPi / 4.0, iso); break;
    case Preset::NEIso: setView3D(3.0 * kPi / 4.0, iso); break;
    case Preset::NWIso: setView3D(-3.0 * kPi / 4.0, iso); break;
    }
    // Como no AutoCAD, a vista pronta já mostra tudo (ou o que está selecionado), na cota real.
    if (!inPaper() && (m_doc->selection().empty() || !zoomExtents3D(true)))
        zoomExtents();
}

void DrawingView::setOrbitMode(bool on)
{
    if (m_orbitMode == on)
        return;
    m_orbitMode = on;
    m_orbiting = false;
    setCursor(on ? Qt::SizeAllCursor : Qt::BlankCursor);
    emit orbitModeChanged(on);
    if (on)
        emit message(tr("3DORBIT: drag with the left button to orbit. Esc or Enter to exit."));
    update();
}

// ViewCube: cubo no centro da bússola que mostra para onde se olha; clicar numa face vai para aquela vista.
std::vector<std::pair<QPolygonF, int>> DrawingView::viewCubeFaces() const
{
    const QPointF c = compassCenter();
    const double s = 17.0;
    auto proj = [&](double x, double y, double z) {
        const double vx = x * m_cos + y * m_sin;
        const double vy = (-x * m_sin + y * m_cos) * m_tcos + z * m_tsin;
        return QPointF(c.x() + vx * s, c.y() - vy * s);
    };
    // Faces: 0 cima, 1 baixo, 2 frente (sul), 3 trás (norte), 4 esquerda (oeste), 5 direita (leste).
    struct Face
    {
        double nx, ny, nz;
        double pts[4][3];
    };
    static const Face faces[6] = {
        {0, 0, 1, {{-1, -1, 1}, {1, -1, 1}, {1, 1, 1}, {-1, 1, 1}}},
        {0, 0, -1, {{-1, -1, -1}, {-1, 1, -1}, {1, 1, -1}, {1, -1, -1}}},
        {0, -1, 0, {{-1, -1, -1}, {1, -1, -1}, {1, -1, 1}, {-1, -1, 1}}},
        {0, 1, 0, {{1, 1, -1}, {-1, 1, -1}, {-1, 1, 1}, {1, 1, 1}}},
        {-1, 0, 0, {{-1, 1, -1}, {-1, -1, -1}, {-1, -1, 1}, {-1, 1, 1}}},
        {1, 0, 0, {{1, -1, -1}, {1, 1, -1}, {1, 1, 1}, {1, -1, 1}}},
    };
    // Direção para quem olha: w = (sin·tsin, -cos·tsin, tcos).
    const double wx = m_sin * m_tsin, wy = -m_cos * m_tsin, wz = m_tcos;
    std::vector<std::pair<QPolygonF, int>> out;
    for (int i = 0; i < 6; ++i) {
        const Face& f = faces[i];
        if (f.nx * wx + f.ny * wy + f.nz * wz <= 1e-6)
            continue;
        QPolygonF poly;
        for (const auto& p : f.pts)
            poly << proj(p[0], p[1], p[2]);
        out.push_back({poly, i});
    }
    return out;
}

void DrawingView::drawViewCube(QPainter& painter) const
{
    static const char* names[6] = {QT_TR_NOOP("TOP"), QT_TR_NOOP("BOTTOM"), QT_TR_NOOP("FRONT"),
                                   QT_TR_NOOP("BACK"), QT_TR_NOOP("LEFT"), QT_TR_NOOP("RIGHT")};
    painter.save();
    QFont f = painter.font();
    f.setPixelSize(8);
    f.setBold(true);
    painter.setFont(f);
    for (const auto& [poly, face] : viewCubeFaces()) {
        const bool hover = poly.containsPoint(m_mouse, Qt::OddEvenFill) && m_mouseInside;
        painter.setPen(QPen(QColor(150, 162, 178), 1.2));
        painter.setBrush(hover ? QColor(59, 130, 246, 200) : QColor(70, 80, 95, 215));
        painter.drawPolygon(poly);
        const QRectF r = poly.boundingRect();
        if (r.width() > 18 && r.height() > 9) {
            painter.setPen(QColor(230, 235, 242));
            painter.drawText(r, Qt::AlignCenter, tr(names[face]));
        }
    }
    painter.restore();
}

bool DrawingView::viewCubePress(const QPointF& pos)
{
    static const Preset presets[6] = {Preset::Top, Preset::Bottom, Preset::Front, Preset::Back, Preset::Left, Preset::Right};
    const auto faces = viewCubeFaces();
    for (auto it = faces.rbegin(); it != faces.rend(); ++it)
        if (it->first.containsPoint(pos, Qt::OddEvenFill)) {
            setPresetView(presets[it->second]);
            return true;
        }
    return false;
}

void DrawingView::copySettingsFrom(const DrawingView& o)
{
    m_center = o.m_center;
    m_pixelsPerMeter = o.m_pixelsPerMeter;
    m_viewAngle = o.m_viewAngle;
    m_cos = o.m_cos;
    m_sin = o.m_sin;
    m_tilt = o.m_tilt;
    m_tcos = o.m_tcos;
    m_tsin = o.m_tsin;
    m_centerZ = o.m_centerZ;
    m_visualStyle = o.m_visualStyle;
    m_gridVisible = o.m_gridVisible;
    m_gridLabelsVisible = o.m_gridLabelsVisible;
    m_snapEnabled = o.m_snapEnabled;
    m_snapSpacing = o.m_snapSpacing;
    m_orthoEnabled = o.m_orthoEnabled;
    m_polarEnabled = o.m_polarEnabled;
    m_polarIncrement = o.m_polarIncrement;
    m_isoEnabled = o.m_isoEnabled;
    m_dynInput = o.m_dynInput;
    m_selCycling = o.m_selCycling;
    m_showLineweights = o.m_showLineweights;
    m_osnapEnabled = o.m_osnapEnabled;
    m_osnapModes = o.m_osnapModes;
    update();
}

void DrawingView::addLine(std::vector<Vertex>& out, const WorldPoint& a, const WorldPoint& b,
                          const QColor& color) const
{
    if (!m_blockClips.empty()) {
        // XCLIP: só os pedaços dentro do recorte de cada bloco (do mais de dentro ao de fora).
        std::vector<WorldPoint> poly = std::move(m_blockClips.back());
        m_blockClips.pop_back();
        std::vector<Segment> pieces;
        clipSegmentToPolygon(a, b, poly, pieces);
        for (const Segment& s : pieces)
            addLine(out, s.a, s.b, color);
        m_blockClips.push_back(std::move(poly));
        return;
    }
    if (m_clipPoly && m_clipPoly->size() >= 3) {
        // Viewport poligonal: pedaços da linha que ficam dentro do contorno.
        const auto& poly = *m_clipPoly;
        std::vector<double> ts{0.0, 1.0};
        const WorldPoint d = b - a;
        for (size_t i = 0; i < poly.size(); ++i) {
            const WorldPoint& p = poly[i];
            const WorldPoint e = poly[(i + 1) % poly.size()] - p;
            const double den = d.x * e.y - d.y * e.x;
            if (std::abs(den) < 1e-18)
                continue;
            const double t = ((p.x - a.x) * e.y - (p.y - a.y) * e.x) / den;
            const double u = ((p.x - a.x) * d.y - (p.y - a.y) * d.x) / den;
            if (t > 0.0 && t < 1.0 && u >= 0.0 && u <= 1.0)
                ts.push_back(t);
        }
        std::sort(ts.begin(), ts.end());
        auto inside = [&](const WorldPoint& q) {
            bool in = false;
            for (size_t i = 0, j = poly.size() - 1; i < poly.size(); j = i++)
                if ((poly[i].y > q.y) != (poly[j].y > q.y)
                    && q.x < (poly[j].x - poly[i].x) * (q.y - poly[i].y) / (poly[j].y - poly[i].y) + poly[i].x)
                    in = !in;
            return in;
        };
        const auto* keepPoly = m_clipPoly;
        const Box* keepBox = m_clip;
        m_clipPoly = nullptr;
        m_clip = nullptr;
        for (size_t k = 0; k + 1 < ts.size(); ++k) {
            if (ts[k + 1] - ts[k] < 1e-12)
                continue;
            const WorldPoint p0 = a + d * ts[k], p1 = a + d * ts[k + 1];
            if (inside((p0 + p1) * 0.5))
                addLine(out, p0, p1, color);
        }
        m_clipPoly = keepPoly;
        m_clip = keepBox;
        return;
    }
    const float r = color.redF(), g = color.greenF(), bl = color.blueF(), al = color.alphaF();
    WorldPoint pa = a, pb = b;
    if (m_clip) {
        // Recorte de Liang-Barsky no retângulo da viewport.
        double t0 = 0.0, t1 = 1.0;
        const double dx = b.x - a.x, dy = b.y - a.y;
        const double p[4] = {-dx, dx, -dy, dy};
        const double q[4] = {a.x - m_clip->minX, m_clip->maxX - a.x, a.y - m_clip->minY, m_clip->maxY - a.y};
        for (int i = 0; i < 4; ++i) {
            if (p[i] == 0.0) {
                if (q[i] < 0.0)
                    return;
            } else {
                const double t = q[i] / p[i];
                if (p[i] < 0.0)
                    t0 = std::max(t0, t);
                else
                    t1 = std::min(t1, t);
                if (t0 > t1)
                    return;
            }
        }
        pa = {a.x + t0 * dx, a.y + t0 * dy};
        pb = {a.x + t1 * dx, a.y + t1 * dy};
    }
    const double widthPx = m_glowPx > 0.0 ? m_glowPx : m_lineWidthPx;
    if (m_thick && widthPx > 1.5) {
        // Linha grossa (LWT, ou o sombreado da seleção): retângulo de dois triângulos.
        const double len = distance(pa, pb);
        if (len > 0.0) {
            const double hw = widthPx / 2.0 / m_pixelsPerMeter;
            const WorldPoint n{-(pb.y - pa.y) / len * hw, (pb.x - pa.x) / len * hw};
            const WorldPoint q[4] = {pa + n, pb + n, pb - n, pa - n};
            auto v = [&](const WorldPoint& w) {
                float x = 0.0f, y = 0.0f;
                project(w.x, w.y, zFor(w), x, y);
                m_thick->push_back({x, y, r, g, bl, al, lineDepth(w.x, w.y, zFor(w))});
            };
            v(q[0]), v(q[1]), v(q[2]), v(q[0]), v(q[2]), v(q[3]);
            if (!m_flatCaps && widthPx > 2.5) {
                // Lineweight: pontas e cantos arredondados, como no AutoCAD (meio disco em cada ponta).
                const int steps = std::clamp(int(widthPx), 6, 16);
                for (int end = 0; end < 2; ++end) {
                    const WorldPoint c = end == 0 ? pa : pb;
                    const double base = std::atan2(n.y, n.x) + (end == 0 ? 0.0 : kPi);
                    for (int k = 0; k < steps; ++k) {
                        const double a0 = base + kPi * k / steps, a1 = base + kPi * (k + 1) / steps;
                        v(c), v({c.x + hw * std::cos(a0), c.y + hw * std::sin(a0)}), v({c.x + hw * std::cos(a1), c.y + hw * std::sin(a1)});
                    }
                }
            }
            return;
        }
    }
    // Subtração em double, depois conversão para float: números pequenos na GPU.
    float ax = 0.0f, ay = 0.0f, bx = 0.0f, by = 0.0f;
    project(pa.x, pa.y, zFor(pa), ax, ay);
    project(pb.x, pb.y, zFor(pb), bx, by);
    out.push_back({ax, ay, r, g, bl, al, lineDepth(pa.x, pa.y, zFor(pa))});
    out.push_back({bx, by, r, g, bl, al, lineDepth(pb.x, pb.y, zFor(pb))});
}

void DrawingView::addSegments(std::vector<Vertex>& out, const std::vector<Segment>& segs,
                              const LinetypeDef* linetype, double scale, const QColor& color) const
{
    bool continuous = !linetype || linetype->pattern.empty() || scale <= 0.0;
    double patternLength = 0.0;
    if (!continuous) {
        for (double v : linetype->pattern)
            patternLength += std::abs(v) * scale;
        double total = 0.0;
        for (const Segment& s : segs)
            total += distance(s.a, s.b);
        // Traços pequenos demais para ver (ou demais para desenhar): linha contínua.
        continuous = patternLength * m_pixelsPerMeter < 4.0 || total / patternLength > 20000.0;
    }
    if (continuous) {
        for (const Segment& s : segs)
            addLine(out, s.a, s.b, color);
        return;
    }

    // O padrão continua de um segmento para o outro do mesmo objeto.
    const std::vector<double>& pattern = linetype->pattern;
    size_t index = 0;
    double remaining = std::abs(pattern[0]) * scale;
    const double dot = 1.0 / m_pixelsPerMeter;
    for (const Segment& s : segs) {
        const double len = distance(s.a, s.b);
        if (len <= 0.0)
            continue;
        const WorldPoint dir = (s.b - s.a) * (1.0 / len);
        auto at = [&](double t) { return s.a + dir * t; };
        double t = 0.0;
        for (int guard = 0; guard < 100000; ++guard) {
            const double element = pattern[index];
            if (element == 0.0) {
                addLine(out, at(t), at(std::min(len, t + dot)), color); // ponto
                index = (index + 1) % pattern.size();
                remaining = std::abs(pattern[index]) * scale;
                if (t >= len)
                    break;
                continue;
            }
            const double step = std::min(remaining, len - t);
            if (element > 0.0 && step > 0.0)
                addLine(out, at(t), at(t + step), color);
            t += step;
            remaining -= step;
            if (remaining <= 1e-12) {
                index = (index + 1) % pattern.size();
                remaining = std::abs(pattern[index]) * scale;
            }
            if (t >= len - 1e-12)
                break;
        }
    }
}

int DrawingView::lockFade() { return s_lockFade; }
int DrawingView::xrefFade() { return s_xrefFade; }
void DrawingView::setXrefFade(int percent) { s_xrefFade = std::clamp(percent, -90, 90); }

void DrawingView::setLockFade(int percent) { s_lockFade = std::clamp(percent, -90, 90); }

void DrawingView::addSelected(std::vector<Vertex>& out, const Entity& e, const DrawContext& ctx) const
{
    // Primeiro o sombreado largo e translúcido (vai para os triângulos, desenhados por baixo
    // das linhas), depois o objeto na cor dele.
    if (m_thick) {
        static const QColor glow(0x2b, 0xc4, 0x6a, 110);
        m_glowPx = 4.0; // fino, só um contorno em volta da linha
        if (e.type() == EntityType::Polyline) // largura global: o realce contorna a faixa
            m_glowPx += static_cast<const PolylineEntity&>(e).width * ctx.transform.maxScale() * m_pixelsPerMeter;
        addEntity(out, e, ctx, &glow);
        m_glowPx = 0.0;
    }
    m_selectedDraw = true;
    addEntity(out, e, ctx, m_thick ? nullptr : &kSelectedColor);
    m_selectedDraw = false;
}

void DrawingView::addEntity(std::vector<Vertex>& out, const Entity& e, const DrawContext& ctx,
                            const QColor* overrideColor) const
{
    if ((ctx.zView.x != 0.0 || ctx.zView.y != 0.0) && e.type() != EntityType::BlockReference && !e.parts()
        && e.type() != EntityType::Modeler) {
        // Viewport em 3D: a altura do objeto vira um deslocamento na folha (projeção da vista).
        // Blocos e cotas passam a altura para dentro; cada objeto de dentro soma a sua.
        const double h = ctx.z + e.elevation;
        DrawContext flat = ctx;
        flat.zView = {0.0, 0.0};
        flat.z = -e.elevation; // a altura já está no deslocamento
        Affine shift;
        shift.tx = ctx.zView.x * h;
        shift.ty = ctx.zView.y * h;
        flat.transform = shift * ctx.transform;
        addEntity(out, e, flat, overrideColor);
        return;
    }
    // Layer efetivo: objetos do layer 0 dentro de bloco ficam no layer da inserção.
    QString layerName = e.props.layer;
    if (ctx.inBlock && layerName == QLatin1String("0"))
        layerName = ctx.insertLayer;
    const Layer* layer = m_doc->layer(layerName);
    if (layer && !layer->visible())
        return;

    QColor color;
    switch (e.props.color.kind) {
    case Color::Kind::ByLayer: color = layer ? layer->color.toQColor() : kEntityColor; break;
    case Color::Kind::ByBlock: color = ctx.inBlock ? ctx.byBlockColor : kEntityColor; break;
    default: color = e.props.color.toQColor(); break;
    }
    QString linetypeName = e.props.linetype;
    if (linetypeName.compare(QLatin1String(kByLayer), Qt::CaseInsensitive) == 0)
        linetypeName = layer ? layer->linetype : QStringLiteral("Continuous");
    else if (linetypeName.compare(QLatin1String(kByBlock), Qt::CaseInsensitive) == 0)
        linetypeName = ctx.inBlock ? ctx.byBlockLinetype : QStringLiteral("Continuous");

    QColor drawColor = overrideColor ? *overrideColor : color;
    if ((m_paperColors || lightBackground()) && !overrideColor && drawColor.lightness() > 215 && drawColor.saturation() < 40)
        drawColor = QColor(20, 20, 20); // cor 7 (branco) sai preta no papel branco e no fundo claro
    if (layer && layer->locked && !overrideColor && s_lockFade > 0)
        drawColor.setAlphaF(drawColor.alphaF() * float(1.0 - std::min(s_lockFade, 90) / 100.0)); // layer travado: mais apagado
    // Transparência do objeto (ou do layer / do bloco) e esmaecimento das referências externas.
    int transparency = e.props.transparency;
    if (transparency == kTransparencyByLayer)
        transparency = layer ? layer->transparency : 0;
    else if (transparency == kTransparencyByBlock)
        transparency = ctx.inBlock ? ctx.byBlockTransparency : 0;
    transparency = std::clamp(transparency, 0, 90);
    if (!overrideColor) {
        if (transparency > 0)
            drawColor.setAlphaF(drawColor.alphaF() * float(1.0 - transparency / 100.0));
        if (ctx.xref && s_xrefFade > 0)
            drawColor.setAlphaF(drawColor.alphaF() * float(1.0 - std::min(s_xrefFade, 90) / 100.0));
        if (m_extraFade > 0)
            drawColor.setAlphaF(drawColor.alphaF() * float(1.0 - m_extraFade / 100.0));
    }

    // Espessura (LWT na tela).
    int lw = e.props.lineweight;
    if (lw == kLineweightByLayer)
        lw = layer ? layer->lineweight : kLineweightDefault;
    else if (lw == kLineweightByBlock)
        lw = ctx.inBlock ? ctx.byBlockLineweight : kLineweightDefault;
    if (lw < 0)
        lw = 25;
    if (m_showLineweights && !overrideColor) {
        const double mm = lw / 100.0;
        if (ctx.paper)
            m_lineWidthPx = mm * (m_viewViewport ? m_paperView.pixelsPerMeter : m_pixelsPerMeter);
        else
            m_lineWidthPx = mm / 0.25; // Model: 0,25 mm = 1 pixel, como no AutoCAD
    } else {
        m_lineWidthPx = 0.0;
    }

    if (e.type() == EntityType::BlockReference) {
        const auto& ref = static_cast<const BlockReference&>(e);
        if (!ref.block || ctx.depth > 32)
            return;
        DrawContext inner;
        inner.paper = ctx.paper;
        inner.byBlockLineweight = lw;
        inner.transform = ctx.transform * ref.transform();
        inner.inBlock = true;
        inner.byBlockTransparency = transparency;
        inner.xref = ctx.xref || ref.block->isXref();
        inner.z = ctx.z + ref.elevation;
        inner.insertLayer = layerName;
        inner.byBlockColor = color;
        inner.byBlockLinetype = linetypeName;
        inner.depth = ctx.depth + 1;
        inner.zView = ctx.zView;
        const bool clipped = ref.clipped();
        if (clipped) {
            std::vector<WorldPoint> poly;
            for (const WorldPoint& q : ref.clipPolygon())
                poly.push_back(inner.transform.apply(q));
            m_blockClips.push_back(std::move(poly));
        }
        for (const EntityPtr& child : ref.content()) {
            if (child->type() == EntityType::AttributeDefinition) {
                const auto& def = static_cast<const AttributeDefinition&>(*child);
                if (!def.invisible)
                    addEntity(out, def.asText(ref.attributeValue(def)), inner, overrideColor);
            } else {
                addEntity(out, *child, inner, overrideColor);
            }
        }
        if (clipped) {
            m_blockClips.pop_back();
            // Contorno do recorte (XCLIPFRAME), na cor da inserção; selecionado: na cor da seleção.
            if (m_doc->xclipFrame() > 0) {
                const auto& c = ref.clip;
                for (size_t i = 0; i < c.size(); ++i)
                    addLine(out, inner.transform.apply(c[i]), inner.transform.apply(c[(i + 1) % c.size()]), drawColor);
            }
        }
        return;
    }
    // Objeto de civil num viewport em 3D: o que o estilo mostra na direção Model.
    // Na vista 3D do Model também (partsFor).
    const std::vector<EntityPtr>* parts = partsFor(e);
    if (parts && e.type() == EntityType::Civil && (ctx.zView.x != 0.0 || ctx.zView.y != 0.0))
        parts = &static_cast<const CivilEntity&>(e).model3d();
    if (parts) {
        // Cota: as partes ficam no layer 0 com cor PorBloco (pegam as da cota).
        DrawContext inner = ctx;
        inner.byBlockLineweight = lw;
        inner.byBlockTransparency = transparency;
        inner.inBlock = true;
        inner.z = ctx.z + e.elevation;
        inner.insertLayer = layerName;
        inner.byBlockColor = color;
        inner.byBlockLinetype = linetypeName;
        inner.depth = ctx.depth + 1;
        for (const EntityPtr& child : *parts)
            addEntity(out, *child, inner, overrideColor);
        return;
    }
    if (e.type() == EntityType::Modeler) {
        // Sólido 3D: as arestas da malha, cada ponta na sua altura (vistas giradas mostram o volume).
        if (addStyledEdges(out, static_cast<const ModelerEntity&>(e), ctx, drawColor))
            return;
        std::vector<std::pair<ModelerEntity::V3, ModelerEntity::V3>> edges;
        static_cast<const ModelerEntity&>(e).edges3d(edges);
        const float r = drawColor.redF(), g = drawColor.greenF(), bl = drawColor.blueF(), al = drawColor.alphaF();
        for (const auto& [a, b] : edges) {
            WorldPoint pa = ctx.transform.apply({a.x, a.y}), pb = ctx.transform.apply({b.x, b.y});
            if (ctx.zView.x != 0.0 || ctx.zView.y != 0.0) { // viewport em 3D: Z vira deslocamento
                pa = pa + ctx.zView * (a.z + ctx.z);
                pb = pb + ctx.zView * (b.z + ctx.z);
                float ax = 0.0f, ay = 0.0f, bx = 0.0f, by = 0.0f;
                project(pa.x, pa.y, 0.0, ax, ay);
                project(pb.x, pb.y, 0.0, bx, by);
                out.push_back({ax, ay, r, g, bl, al});
                out.push_back({bx, by, r, g, bl, al});
                continue;
            }
            float ax = 0.0f, ay = 0.0f, bx = 0.0f, by = 0.0f;
            project(pa.x, pa.y, a.z + ctx.z, ax, ay);
            project(pb.x, pb.y, b.z + ctx.z, bx, by);
            out.push_back({ax, ay, r, g, bl, al, viewDepth(pa.x, pa.y, a.z + ctx.z)});
            out.push_back({bx, by, r, g, bl, al, viewDepth(pb.x, pb.y, b.z + ctx.z)});
        }
        return;
    }

    const bool identity = ctx.transform.isIdentity();
    // Z de cada ponto (3D); volta a zero no fim, para a grade e o resto.
    struct ZGuard
    {
        const DrawingView* v;
        ~ZGuard() { v->m_zEntity = nullptr, v->m_zBase = 0.0; }
    } zGuard{this};
    m_zEntity = identity ? &e : nullptr;
    m_zBase = identity ? ctx.z : ctx.z + e.elevation;
    if (e.type() == EntityType::Hatch) {
        const auto& hatch = static_cast<const HatchEntity&>(e);
        m_lineWidthPx = 0.0;
        if (hatch.wipeout) {
            // Cor do fundo (do Model ou da folha); a moldura na cor do objeto.
            const QColor bg = inPaper() ? QColor(255, 255, 255) : kBackground;
            addSolidFill(out, hatch, ctx.transform, bg);
            if (hatch.wipeoutFrame || overrideColor) {
                std::vector<Segment> frame;
                for (const auto& loop : hatch.loops)
                    for (size_t i = 0; i < loop.size(); ++i)
                        frame.push_back({ctx.transform.apply(loop[i]), ctx.transform.apply(loop[(i + 1) % loop.size()])});
                addSegments(out, frame, nullptr, 1.0, drawColor);
            }
            return;
        }
        if (hatch.isGradient() && !overrideColor) {
            addGradientFill(out, hatch, ctx.transform);
            return;
        }
        if (hatch.isSolid()) {
            addSolidFill(out, hatch, ctx.transform, drawColor);
            return;
        }
        std::vector<Segment> segs;
        e.segments(segs, m_pixelsPerMeter * (identity ? 1.0 : std::max(ctx.transform.maxScale(), 1e-12)));
        if (!identity)
            for (Segment& s : segs)
                s = {ctx.transform.apply(s.a), ctx.transform.apply(s.b)};
        addSegments(out, segs, nullptr, 1.0, drawColor); // hachura não usa tipo de linha
        return;
    }
    std::vector<Segment> segs;
    e.segments(segs, m_pixelsPerMeter * (identity ? 1.0 : std::max(ctx.transform.maxScale(), 1e-12)));
    if (!identity)
        for (Segment& s : segs)
            s = {ctx.transform.apply(s.a), ctx.transform.apply(s.b)};
    if (e.type() == EntityType::Polyline && static_cast<const PolylineEntity&>(e).width > 0.0 && m_thick && m_glowPx <= 0.0
        && !segs.empty()) {
        // Largura global: faixa com a largura do objeto, pontas retas e cantos em quina (miter),
        // como no AutoCAD.
        const double scale = identity ? 1.0 : ctx.transform.maxScale();
        const double hw = static_cast<const PolylineEntity&>(e).width * scale / 2.0;
        const double saved = m_lineWidthPx;
        m_lineWidthPx = std::max(2.0 * hw * m_pixelsPerMeter, 1.6);
        m_flatCaps = true;
        auto joined = [](const WorldPoint& a, const WorldPoint& b) { return std::hypot(a.x - b.x, a.y - b.y) < 1e-9; };
        const float cr = drawColor.redF(), cg = drawColor.greenF(), cb = drawColor.blueF(), ca = drawColor.alphaF();
        auto tri = [&](const WorldPoint& p, const WorldPoint& q, const WorldPoint& t) {
            for (const WorldPoint* w : {&p, &q, &t}) {
                float x = 0.0f, y = 0.0f;
                project(w->x, w->y, zFor(*w), x, y);
                m_thick->push_back({x, y, cr, cg, cb, ca, lineDepth(w->x, w->y, zFor(*w))});
            }
        };
        auto normalOf = [&](const Segment& sg) {
            const double len = std::hypot(sg.b.x - sg.a.x, sg.b.y - sg.a.y);
            return len > 0.0 ? WorldPoint{-(sg.b.y - sg.a.y) / len * hw, (sg.b.x - sg.a.x) / len * hw} : WorldPoint{0.0, 0.0};
        };
        const bool loop = segs.size() > 2 && joined(segs.front().a, segs.back().b);
        for (size_t i = 0; i < segs.size(); ++i) {
            addLine(out, segs[i].a, segs[i].b, drawColor);
            // Canto com o próximo trecho: preenche a cunha do lado de fora até a quina.
            const bool hasNext = i + 1 < segs.size() ? joined(segs[i].b, segs[i + 1].a) : loop;
            if (!hasNext || !m_blockClips.empty() || m_clipPoly || m_clip)
                continue;
            const Segment& nx = segs[(i + 1) % segs.size()];
            const WorldPoint n1 = normalOf(segs[i]), n2 = normalOf(nx), v = segs[i].b;
            const double cross = n1.x * n2.y - n1.y * n2.x;
            if (std::abs(cross) < 1e-12 * hw * hw)
                continue;
            const double side = cross > 0.0 ? -1.0 : 1.0; // lado de fora da curva
            const WorldPoint o1 = v + n1 * side, o2 = v + n2 * side;
            const WorldPoint sum = n1 + n2;
            const double sl = std::hypot(sum.x, sum.y);
            const double cosHalf = sl / (2.0 * hw);
            if (cosHalf > 0.25) { // quina até 4x a meia largura, senão chanfra
                const WorldPoint m = v + sum * (side * hw / (cosHalf * sl));
                tri(v, o1, m), tri(v, m, o2);
            } else {
                tri(v, o1, o2);
            }
        }
        m_flatCaps = false;
        m_lineWidthPx = saved;
    } else if (!segs.empty())
        addSegments(out, segs, findLinetype(linetypeName),
                    m_doc->linetypeScale() * e.props.linetypeScale * (identity ? 1.0 : ctx.transform.maxScale()),
                    drawColor);

    std::vector<TextPlacement> placements;
    e.texts(placements);
    for (TextPlacement& p : placements) {
        if (!identity)
            p.transform(ctx.transform);
        bool hidden = false;
        for (const auto& poly : m_blockClips)
            hidden |= !pointInPolygon(p.origin, poly); // texto fora do XCLIP
        if (hidden)
            continue;
        QRectF clip;
        if (m_clip)
            clip = QRectF(worldToScreen({m_clip->minX, m_clip->maxY}), worldToScreen({m_clip->maxX, m_clip->minY}))
                       .normalized();
        QPolygonF clipPoly;
        if (m_clipPoly)
            for (const WorldPoint& q : *m_clipPoly)
                clipPoly << worldToScreen(q);
        if (m_glowPx > 0.0)
            continue; // texto: o realce é a cor da seleção na passada normal
        m_texts.push_back({p, m_selectedDraw ? kSelectedColor : drawColor, clip, clipPoly});
    }
}

void DrawingView::addSolidFill(std::vector<Vertex>& out, const HatchEntity& hatch, const Affine& transform,
                               const QColor& color) const
{
    // Preenchimento por linhas horizontais, uma por pixel da tela (só a parte visível).
    std::vector<std::vector<WorldPoint>> loops = hatch.loops;
    Box box;
    for (auto& loop : loops)
        for (WorldPoint& p : loop) {
            if (!transform.isIdentity())
                p = transform.apply(p);
            box.add(p);
        }
    if (!box.valid())
        return;
    Box view;
    for (const QPointF& corner : {QPointF(0, 0), QPointF(width(), 0), QPointF(0, height()), QPointF(width(), height())})
        view.add(screenToWorld(corner));
    const double y0 = std::max(box.minY, view.minY), y1 = std::min(box.maxY, view.maxY);
    if (y1 < y0)
        return;
    // Com a lista de triângulos ativa, cada faixa vira um retângulo de 2 px de altura (vai junto
    // com as linhas grossas, na ordem de desenho: o que vem depois fica por cima).
    const bool asBands = m_thick && m_glowPx <= 0.0;
    const double step = asBands ? 2.0 / m_pixelsPerMeter : 1.0 / (m_pixelsPerMeter * std::max(devicePixelRatioF(), 1.0));
    std::vector<Segment> segs;
    std::vector<double> xs;
    for (double y = y0 + step / 2.0; y <= y1; y += step) {
        xs.clear();
        for (const auto& loop : loops) {
            const size_t n = loop.size();
            for (size_t i = 0, j = n - 1; i < n; j = i++) {
                const WorldPoint& a = loop[j];
                const WorldPoint& b = loop[i];
                if ((a.y > y) != (b.y > y))
                    xs.push_back(a.x + (y - a.y) * (b.x - a.x) / (b.y - a.y));
            }
        }
        std::sort(xs.begin(), xs.end());
        for (size_t i = 0; i + 1 < xs.size(); i += 2)
            segs.push_back({{xs[i], y}, {xs[i + 1], y}});
    }
    if (asBands) {
        const double saved = m_lineWidthPx;
        m_lineWidthPx = 2.0;
        m_flatCaps = true;
        addSegments(out, segs, nullptr, 1.0, color);
        segs.clear();
        for (const auto& loop : loops)
            for (size_t i = 0; i < loop.size(); ++i)
                segs.push_back({loop[i], loop[(i + 1) % loop.size()]});
        m_lineWidthPx = 1.6; // contorno também como faixa, para não passar por cima das linhas grossas
        addSegments(out, segs, nullptr, 1.0, color);
        m_flatCaps = false;
        m_lineWidthPx = saved;
        return;
    }
    // Contorno também, para as bordas ficarem nítidas.
    for (const auto& loop : loops)
        for (size_t i = 0; i < loop.size(); ++i)
            segs.push_back({loop[i], loop[(i + 1) % loop.size()]});
    addSegments(out, segs, nullptr, 1.0, color);
}

void DrawingView::drawImages()
{
    const int space = m_doc->editSpace();
    std::vector<PlacedImage> list;
    for (const auto& [id, e] : m_doc->entities())
        if (e->type() == EntityType::Image && e->space == space && id != m_hiddenEntity && m_doc->isVisible(*e)
            && !m_doc->isTempHidden(e.get()))
            list.push_back({static_cast<const ImageEntity*>(e.get()), Affine(), std::nullopt});
    drawImageList(list);
}

void DrawingView::drawPaperImages()
{
    std::vector<PlacedImage> list;
    const int sheet = m_doc->currentSpace();
    // Não usa Document::isVisible: ela só aceita o espaço em edição, e com a viewport
    // fechada as imagens do Model sumiam. Aqui vale só o layer ligado.
    auto visible = [&](quint64 id, const Entity& e) {
        if (id == m_hiddenEntity || m_doc->isTempHidden(&e))
            return false;
        const Layer* l = m_doc->layer(e.props.layer);
        return !l || l->visible();
    };
    for (const auto& [id, e] : m_doc->entities()) {
        if (e->space != sheet)
            continue;
        if (e->type() == EntityType::Image && visible(id, *e)) {
            list.push_back({static_cast<const ImageEntity*>(e.get()), m_paperToView, std::nullopt});
        } else if (e->type() == EntityType::Viewport) {
            const Layer* layer = m_doc->layer(e->props.layer);
            if (layer && !layer->visible())
                continue;
            const auto& vp = static_cast<const ViewportEntity&>(*e);
            // A viewport recorta: as imagens do Model só aparecem dentro do retângulo dela.
            const Box pb = vp.paperBox();
            QRectF clip;
            if (vp.clip.size() >= 3) {
                Box b;
                for (const WorldPoint& q : vp.clip)
                    b.add(q);
                clip = QRectF(worldToScreen(m_paperToView.apply({b.minX, b.maxY})), worldToScreen(m_paperToView.apply({b.maxX, b.minY})));
            } else {
                clip = QRectF(worldToScreen(m_paperToView.apply({pb.minX, pb.maxY})), worldToScreen(m_paperToView.apply({pb.maxX, pb.minY})));
            }
            const Affine t = m_paperToView * vp.modelToPaper();
            for (const auto& [mid, me] : m_doc->entities())
                if (me->space == 0 && me->type() == EntityType::Image && visible(mid, *me))
                    list.push_back({static_cast<const ImageEntity*>(me.get()), t, clip.normalized()});
        }
    }
    drawImageList(list);
}

void DrawingView::drawImageList(const std::vector<PlacedImage>& placed)
{
    if (!m_imageProgram || !m_imageProgram->isLinked() || placed.empty())
        return;
    m_imageProgram->bind();
    m_imageProgram->setUniformValue("uScale", QVector2D(float(2.0 * m_pixelsPerMeter / width()),
                                                         float(2.0 * m_pixelsPerMeter / height())));
    m_imageProgram->setUniformValue("uTex", 0);
    QOpenGLVertexArrayObject::Binder binder(&m_imageVao);
    m_imageVbo.bind();
    std::set<qint64> used;
    std::map<qint64, int> places; // a mesma imagem em vários lugares (viewports)
    const qreal dpr = devicePixelRatioF();
    for (const PlacedImage& pi : placed) {
        const ImageEntity* img = pi.image;
        const QImage* image = img->image();
        if (!image)
            continue;
        const qint64 key = image->cacheKey();
        used.insert(key);
        auto& tex = m_textures[key];
        if (!tex) {
            tex = std::make_unique<QOpenGLTexture>(image->convertToFormat(QImage::Format_RGBA8888));
            tex->setMinificationFilter(QOpenGLTexture::LinearMipMapLinear);
            tex->setMagnificationFilter(QOpenGLTexture::Linear);
            tex->setWrapMode(QOpenGLTexture::ClampToEdge);
        }
        float x[4], y[4];
        const WorldPoint c[4] = {img->origin, img->origin + img->u, img->origin + img->u + img->v, img->origin + img->v};
        for (int i = 0; i < 4; ++i) {
            const WorldPoint q = pi.transform.isIdentity() ? c[i] : pi.transform.apply(c[i]);
            project(q.x, q.y, pi.transform.isIdentity() ? img->elevation : 0.0, x[i], y[i]);
        }
        // UV: (0,0) = pixel de cima à esquerda. A vista não tem perspectiva: um ponto da
        // imagem na tela é o canto de cima à esquerda mais uma parte de cada lado.
        const QPointF corner(x[3], y[3]), across(x[2] - x[3], y[2] - y[3]), down(x[0] - x[3], y[0] - y[3]);
        ImageDetail::Patch detail;
        if (const double det = across.x() * down.y() - across.y() * down.x(); std::abs(det) > 1e-12) {
            QRectF window(0, 0, width(), height());
            if (pi.clip)
                window = window.intersected(*pi.clip);
            Box seen;
            for (const QPointF& s : {window.topLeft(), window.topRight(), window.bottomRight(), window.bottomLeft()}) {
                const QPointF q = QPointF((s.x() - width() / 2.0) / m_pixelsPerMeter, (height() / 2.0 - s.y()) / m_pixelsPerMeter) - corner;
                seen.add(WorldPoint{(q.x() * down.y() - q.y() * down.x()) / det, (across.x() * q.y() - across.y() * q.x()) / det});
            }
            const QSize file = img->pixelSize();
            const double dots = std::max(std::hypot(across.x(), across.y()) / std::max(1, file.width()), std::hypot(down.x(), down.y()) / std::max(1, file.height()))
                                * m_pixelsPerMeter * dpr;
            if (!window.isEmpty() && dots > 0)
                detail = m_imageDetail->patch(QStringLiteral("%1|%2").arg(key).arg(++places[key]), img->path, file, image->size(),
                                              QRectF(QPointF(seen.minX, seen.minY), QPointF(seen.maxX, seen.maxY)), 1.0 / dots);
        }
        auto drawPart = [&](const QRectF& part, const QRectF& inTexture) {
            if (part.width() <= 0 || part.height() <= 0)
                return;
            const QPointF at[4] = {part.bottomLeft(), part.bottomRight(), part.topRight(), part.topLeft()};
            const QPointF uv[4] = {inTexture.bottomLeft(), inTexture.bottomRight(), inTexture.topRight(), inTexture.topLeft()};
            float data[6 * 4];
            const int order[6] = {0, 1, 2, 0, 2, 3};
            for (int k = 0; k < 6; ++k) {
                const int i = order[k];
                const QPointF p = corner + across * at[i].x() + down * at[i].y();
                data[k * 4 + 0] = float(p.x());
                data[k * 4 + 1] = float(p.y());
                data[k * 4 + 2] = float(uv[i].x());
                data[k * 4 + 3] = float(uv[i].y());
            }
            m_imageVbo.allocate(data, int(sizeof(data)));
            glDrawArrays(GL_TRIANGLES, 0, 6);
        };
        double opacity = 1.0 - std::clamp(img->fade, 0, 100) / 100.0;
        const Layer* imgLayer = m_doc->layer(img->props.layer);
        if (imgLayer && imgLayer->locked && s_lockFade > 0)
            opacity *= 1.0 - std::min(s_lockFade, 90) / 100.0;
        int transparency = img->props.transparency;
        if (transparency == kTransparencyByLayer)
            transparency = imgLayer ? imgLayer->transparency : 0;
        if (transparency > 0)
            opacity *= 1.0 - std::min(transparency, 90) / 100.0;
        m_imageProgram->setUniformValue("uOpacity", float(opacity));
        m_imageProgram->setUniformValue("uBrightness", float((std::clamp(img->brightness, 0, 100) - 50) / 100.0));
        const int contrast = std::clamp(img->contrast, 0, 100);
        m_imageProgram->setUniformValue("uContrast", float(contrast <= 50 ? contrast / 50.0 : 1.0 + (contrast - 50) / 25.0));
        if (pi.clip) {
            const QRectF r = *pi.clip;
            glEnable(GL_SCISSOR_TEST);
            glScissor(int(std::floor(r.left() * dpr)), int(std::floor((height() - r.bottom()) * dpr)),
                      std::max(0, int(std::ceil(r.width() * dpr))), std::max(0, int(std::ceil(r.height() * dpr))));
        }
        tex->bind(0);
        const QRectF whole(0, 0, 1, 1);
        if (detail.texture) {
            // A imagem reduzida só em volta do pedaço com detalhe, sem sobrepor (transparência).
            const QRectF& d = detail.part;
            for (const QRectF& r : {QRectF(0, 0, 1, d.top()), QRectF(0, d.bottom(), 1, 1 - d.bottom()), QRectF(0, d.top(), d.left(), d.height()),
                                    QRectF(d.right(), d.top(), 1 - d.right(), d.height())})
                drawPart(r, r);
        } else {
            drawPart(whole, whole);
        }
        tex->release(0);
        if (detail.texture) {
            detail.texture->bind(0);
            drawPart(detail.part, whole);
            detail.texture->release(0);
        }
        if (pi.clip)
            glDisable(GL_SCISSOR_TEST);
    }
    m_imageVbo.release();
    m_imageProgram->release();
    // Imagens que saíram do desenho: libera a memória da placa de vídeo.
    for (auto it = m_textures.begin(); it != m_textures.end();)
        it = used.count(it->first) ? std::next(it) : m_textures.erase(it);
    m_imageDetail->endFrame();
}

void DrawingView::addGradientFill(std::vector<Vertex>& out, const HatchEntity& source, const Affine& transform) const
{
    // Como o preenchimento sólido (uma linha por pixel), mas cada linha em pedacinhos
    // com a cor do gradiente naquele ponto.
    HatchEntity hatch = source;
    if (!transform.isIdentity())
        for (auto& loop : hatch.loops)
            for (WorldPoint& p : loop)
                p = transform.apply(p);
    Box box;
    for (const auto& loop : hatch.loops)
        for (const WorldPoint& p : loop)
            box.add(p);
    if (!box.valid())
        return;
    Box view;
    for (const QPointF& corner : {QPointF(0, 0), QPointF(width(), 0), QPointF(0, height()), QPointF(width(), height())})
        view.add(screenToWorld(corner));
    const double y0 = std::max(box.minY, view.minY), y1 = std::min(box.maxY, view.maxY);
    if (y1 < y0)
        return;
    const HatchEntity::GradientFrame frame = hatch.gradientFrame();
    const QColor c1 = hatch.gradColor1.toQColor(), c2 = hatch.gradColor2.toQColor();
    auto mix = [&](double t) {
        return QColor::fromRgbF(float(c1.redF() + (c2.redF() - c1.redF()) * t), float(c1.greenF() + (c2.greenF() - c1.greenF()) * t),
                                float(c1.blueF() + (c2.blueF() - c1.blueF()) * t));
    };
    const double step = 1.0 / (m_pixelsPerMeter * std::max(devicePixelRatioF(), 1.0));
    const double chunk = 4.0 * step;
    std::vector<double> xs;
    for (double y = y0 + step / 2.0; y <= y1; y += step) {
        xs.clear();
        for (const auto& loop : hatch.loops) {
            const size_t n = loop.size();
            for (size_t i = 0, j = n - 1; i < n; j = i++) {
                const WorldPoint& a = loop[j];
                const WorldPoint& b = loop[i];
                if ((a.y > y) != (b.y > y))
                    xs.push_back(a.x + (y - a.y) * (b.x - a.x) / (b.y - a.y));
            }
        }
        std::sort(xs.begin(), xs.end());
        for (size_t i = 0; i + 1 < xs.size(); i += 2) {
            const double xa = std::max(xs[i], view.minX), xb = std::min(xs[i + 1], view.maxX);
            for (double x = xa; x < xb; x += chunk) {
                const double xe = std::min(x + chunk, xb);
                addLine(out, {x, y}, {xe, y}, mix(hatch.gradientValue(frame, {(x + xe) / 2.0, y})));
            }
        }
    }
}

double DrawingView::gridMinorSpacing() const
{
    // Potência de 10 com pelo menos 12 pixels entre linhas.
    return std::pow(10.0, std::ceil(std::log10(12.0 / m_pixelsPerMeter)));
}

void DrawingView::buildGrid(std::vector<Vertex>& out) const
{
    Box visible;
    for (const QPointF& corner : {QPointF(0, 0), QPointF(width(), 0), QPointF(0, height()), QPointF(width(), height())})
        visible.add(screenToWorld(corner));
    const double minX = visible.minX, maxX = visible.maxX;
    const double minY = visible.minY, maxY = visible.maxY;

    const double minor = gridMinorSpacing();
    const double major = minor * 10.0;

    auto drawLines = [&](double step, const QColor& color) {
        const long long x0 = (long long)std::floor(minX / step);
        const long long x1 = (long long)std::ceil(maxX / step);
        const long long y0 = (long long)std::floor(minY / step);
        const long long y1 = (long long)std::ceil(maxY / step);
        if (x1 - x0 > 4000 || y1 - y0 > 4000)
            return;
        for (long long i = x0; i <= x1; ++i)
            addLine(out, {i * step, minY}, {i * step, maxY}, color);
        for (long long j = y0; j <= y1; ++j)
            addLine(out, {minX, j * step}, {maxX, j * step}, color);
    };

    drawLines(minor, kGridMinor);
    drawLines(major, kGridMajor);
}

void DrawingView::buildCursor(std::vector<Vertex>& out) const
{
    if (m_overVpControls)
        return;
    const QColor cursorColor = inPaper() ? drawColors().sheetCursor : kCursorColor;
    // Fora da folha: claro sobre o fundo escuro, preto sobre o fundo claro (tema Claro).
    const QColor offSheet = sheetBackground().lightness() > 140 ? QColor(15, 15, 15) : QColor(235, 235, 235);
    // Na folha o cursor fica escuro sobre o papel branco e claro sobre o fundo escuro em volta,
    // para nunca sumir (cada pedaço da cruz pega a cor certa para o que está embaixo).
    const LayoutDef* sheetDef = inPaper() ? m_doc->layoutDef(m_doc->currentSpace()) : nullptr;
    const Affine viewToPaper = sheetDef ? m_paperToView.inverted() : Affine();
    auto addLine = [&](std::vector<Vertex>& o, const WorldPoint& a, const WorldPoint& b, const QColor& c) {
        if (!sheetDef) {
            DrawingView::addLine(o, a, b, c);
            return;
        }
        const int pieces = 16;
        for (int i = 0; i < pieces; ++i) {
            const WorldPoint p0 = a + (b - a) * (double(i) / pieces), p1 = a + (b - a) * (double(i + 1) / pieces);
            const WorldPoint mid = viewToPaper.apply((p0 + p1) * 0.5);
            const bool onSheet = mid.x >= 0.0 && mid.y >= 0.0 && mid.x <= sheetDef->paperWidth && mid.y <= sheetDef->paperHeight;
            DrawingView::addLine(o, p0, p1, onSheet ? c : offSheet);
        }
    };
    // Cruz de 25 px; quadradinho de seleção só quando não está pedindo ponto.
    // Tamanho da cruz em % da tela e do quadradinho (OPTIONS > Display / Selection).
    const AppOptions& opt = appOptions();
    const double arm = std::max(4.0, std::max(width(), height()) * opt.crosshairSize / 200.0);
    const double box = std::max(2.0, opt.pickbox * 0.7);
    // Grudado num ponto de objeto elevado: a cruz vai para onde o ponto aparece (vista 3D).
    // Sem o "ímã" (Magnet) a cruz fica com o mouse; o ponto pego continua o do snap.
    const QPointF m = opt.snapMagnet || !m_activeSnap ? worldToScreenZ(m_cursorPoint, m_cursorZ) : m_mouse;
    const double mx = m.x(), my = m.y();
    auto w = [&](double sx, double sy) { return screenToWorld(QPointF(sx, sy)); };

    if (m_tools->wantsPoint() && !m_tools->wantsObjectPick()) {
        addLine(out, w(mx - arm, my), w(mx + arm, my), cursorColor);
        addLine(out, w(mx, my - arm), w(mx, my + arm), cursorColor);
        if (opt.apertureBox && (m_osnapEnabled || m_snapOverride) && !m_snapOverrideNone) {
            const double a = opt.apertureSize, ax = m_mouse.x(), ay = m_mouse.y();
            addLine(out, w(ax - a, ay - a), w(ax + a, ay - a), cursorColor);
            addLine(out, w(ax + a, ay - a), w(ax + a, ay + a), cursorColor);
            addLine(out, w(ax + a, ay + a), w(ax - a, ay + a), cursorColor);
            addLine(out, w(ax - a, ay + a), w(ax - a, ay - a), cursorColor);
        }
        return;
    }
    // Comando pedindo "Select objects" (ou um objeto): só o quadradinho, sem a cruz, como no AutoCAD.
    const bool onlyBox = m_tools->isActive() && (m_tools->isSelecting() || m_tools->wantsObjectPick());
    if (!onlyBox) {
        addLine(out, w(mx - arm, my), w(mx - box, my), cursorColor);
        addLine(out, w(mx + box, my), w(mx + arm, my), cursorColor);
        addLine(out, w(mx, my - arm), w(mx, my - box), cursorColor);
        addLine(out, w(mx, my + box), w(mx, my + arm), cursorColor);
    }
    addLine(out, w(mx - box, my - box), w(mx + box, my - box), cursorColor);
    addLine(out, w(mx + box, my - box), w(mx + box, my + box), cursorColor);
    addLine(out, w(mx + box, my + box), w(mx - box, my + box), cursorColor);
    addLine(out, w(mx - box, my + box), w(mx - box, my - box), cursorColor);
}

// ---------------------------------------------------------------- camada 2D

void DrawingView::drawText(QPainter& painter, const TextPlacement& t, const QColor& color) const
{
    if (t.text.isEmpty())
        return;
    const double unitPx = std::hypot(t.yAxis.x, t.yAxis.y) * m_pixelsPerMeter; // pixels de tela por pixel da fonte
    const double sizePx = unitPx * TextEntity::kFontPixelSize;
    const QPointF origin = worldToScreen(t.origin);
    const QFont textFont = TextEntity::font(t.family, t.bold, t.italic);
    const double advance = QFontMetricsF(textFont).horizontalAdvance(t.text);

    // Fora da tela? (com folga do tamanho do texto)
    const double reach = (std::hypot(t.xAxis.x, t.xAxis.y) * advance + std::hypot(t.yAxis.x, t.yAxis.y) * 150.0)
                         * m_pixelsPerMeter;
    if (origin.x() < -reach || origin.y() < -reach || origin.x() > width() + reach || origin.y() > height() + reach)
        return;

    painter.save();
    if (sizePx < 3.0) {
        // Muito pequeno para ler: mostra só uma linha do comprimento do texto.
        painter.setPen(QPen(color, 1));
        painter.drawLine(origin, worldToScreen(t.origin + t.xAxis * advance));
    } else if (sizePx < 20000.0) {
        const double k = m_pixelsPerMeter;
        const QPointF xs = screenDirection(t.xAxis) * k;
        const QPointF ys = screenDirection(t.yAxis) * k;
        // Eixo y da fonte aponta para baixo na tela: usa -ys.
        painter.setTransform(QTransform(xs.x(), xs.y(), -ys.x(), -ys.y(), origin.x(), origin.y()));
        painter.setFont(textFont);
        painter.setPen(color);
        painter.drawText(QPointF(0, 0), t.text);
    }
    painter.restore();
}

void DrawingView::drawTexts(QPainter& painter) const
{
    for (const TextDraw& t : m_texts) {
        if (!t.clipPoly.isEmpty()) {
            painter.save();
            QPainterPath path;
            path.addPolygon(t.clipPoly);
            path.closeSubpath();
            painter.setClipPath(path);
            drawText(painter, t.placement, t.color);
            painter.restore();
        } else if (!t.clip.isNull()) {
            painter.save();
            painter.setClipRect(t.clip);
            drawText(painter, t.placement, t.color);
            painter.restore();
        } else {
            drawText(painter, t.placement, t.color);
        }
    }
}

void DrawingView::drawGridLabels(QPainter& painter) const
{
    // Coordenadas Norte (borda direita) e Este (borda de cima) das linhas da grade.
    const double minor = gridMinorSpacing();
    const double step = minor * m_pixelsPerMeter >= 100.0 ? minor : minor * 10.0;
    const int decimals = step >= 1.0 ? 0 : int(std::ceil(-std::log10(step)));

    const WorldPoint topLeft = screenToWorld(QPointF(0, 0));
    const WorldPoint bottomRight = screenToWorld(QPointF(width(), height()));

    QFont font = painter.font();
    font.setPointSizeF(8.5);
    painter.setFont(font);
    const QFontMetricsF fm(font);
    painter.setPen(kGridLabel);
    const double compassBottom = 150.0; // não escreve por cima da bússola
    const double compassLeft = width() - 150.0;

    const long long j0 = (long long)std::ceil(bottomRight.y / step);
    const long long j1 = (long long)std::floor(topLeft.y / step);
    if (j1 - j0 < 200) {
        for (long long j = j0; j <= j1; ++j) {
            const double n = j * step;
            const QString label = QStringLiteral("N ") + QLocale().toString(n, 'f', decimals);
            const double y = worldToScreen({0.0, n}).y();
            if (y < compassBottom)
                continue;
            const double w = fm.horizontalAdvance(label);
            painter.drawText(QPointF(width() - w - 6, y - 3), label);
        }
    }

    const long long i0 = (long long)std::ceil(topLeft.x / step);
    const long long i1 = (long long)std::floor(bottomRight.x / step);
    if (i1 - i0 < 200) {
        for (long long i = i0; i <= i1; ++i) {
            const double e = i * step;
            const QString label = QStringLiteral("E ") + QLocale().toString(e, 'f', decimals);
            const double x = worldToScreen({e, 0.0}).x();
            if (x > compassLeft)
                continue;
            painter.save();
            painter.translate(x - 3, 6 + fm.horizontalAdvance(label));
            painter.rotate(-90);
            painter.drawText(QPointF(0, 0), label);
            painter.restore();
        }
    }
}

void DrawingView::drawCompass(QPainter& painter) const
{
    // Bússola no canto superior direito: anel com N, L(E), S, O(W) e a seta do
    // Norte. Gira junto com a vista; clicar numa letra ou arrastar o anel gira a vista.
    const QPointF c = compassCenter();
    const double r = 40.0;
    painter.save();
    painter.setPen(QPen(m_compassDrag ? QColor(90, 170, 255) : QColor(120, 132, 148), 6));
    painter.setBrush(Qt::NoBrush);
    painter.drawEllipse(c, r, r);
    painter.setPen(QPen(QColor(70, 80, 94), 1));
    painter.drawEllipse(c, r - 4, r - 4);

    const QPointF north = screenDirection({0.0, 1.0});
    const QPointF east = screenDirection({1.0, 0.0});

    // Seta do Norte (metade cheia, metade vazada)
    const double h = 24.0, w = 9.0;
    QPainterPath left, right;
    left.moveTo(c + north * h);
    left.lineTo(c - north * (h * 0.55) - east * w);
    left.lineTo(c);
    left.closeSubpath();
    right.moveTo(c + north * h);
    right.lineTo(c - north * (h * 0.55) + east * w);
    right.lineTo(c);
    right.closeSubpath();
    painter.setPen(QPen(lightBackground() ? QColor(40, 48, 60) : QColor(230, 230, 230), 1.2));
    painter.setBrush(QColor(230, 90, 80));
    painter.drawPath(left);
    painter.setBrush(Qt::NoBrush);
    painter.drawPath(right);

    QFont font = painter.font();
    font.setPointSizeF(9.5);
    font.setBold(true);
    painter.setFont(font);
    const QString letters[4] = {tr("N"), tr("E"), tr("S"), tr("W")};
    const QPointF dirs[4] = {north, east, -north, -east};
    for (int i = 0; i < 4; ++i) {
        const QPointF p = c + dirs[i] * r;
        const QRectF box(p.x() - 9, p.y() - 9, 18, 18);
        painter.setPen(Qt::NoPen);
        painter.setBrush(kBackground);
        painter.drawEllipse(box);
        // Fundo claro: letras escuras (o N mais forte), senão somem no branco.
        if (lightBackground())
            painter.setPen(i == 0 ? QColor(17, 24, 39) : QColor(59, 71, 90));
        else
            painter.setPen(i == 0 ? QColor(255, 255, 255) : QColor(170, 180, 195));
        painter.drawText(box, Qt::AlignCenter, letters[i]);
    }
    // Ângulo da vista, quando girada.
    if (m_viewAngle != 0.0) {
        QFont small = painter.font();
        small.setPointSizeF(8.0);
        small.setBold(false);
        painter.setFont(small);
        painter.setPen(lightBackground() ? QColor(59, 71, 90) : QColor(170, 180, 195));
        painter.drawText(QRectF(c.x() - 50, c.y() + r + 10, 100, 16), Qt::AlignCenter,
                         QStringLiteral("%1°").arg(QLocale().toString(upAzimuthDegrees(), 'f', 1)));
    }
    painter.restore();
}

int DrawingView::presetIndex() const
{
    const double iso = std::atan(std::sqrt(2.0));
    const double h = kPi / 2.0;
    const struct { double angle, tilt; } presets[] = {
        {0.0, 0.0}, {0.0, kPi}, {-h, h}, {h, h}, {0.0, h}, {kPi, h},
        {-kPi / 4.0, iso}, {kPi / 4.0, iso}, {3.0 * kPi / 4.0, iso}, {-3.0 * kPi / 4.0, iso}};
    if (std::abs(m_tilt) < 1e-6)
        return 0; // planta (mesmo girada, como no AutoCAD continua "Top")
    auto same = [](double a, double b) {
        const double d = std::remainder(a - b, 2.0 * kPi);
        return std::abs(d) < 1e-4;
    };
    for (int i = 1; i < 10; ++i)
        if (same(m_viewAngle, presets[i].angle) && std::abs(m_tilt - presets[i].tilt) < 1e-4)
            return i;
    return -1;
}

QString DrawingView::viewName() const
{
    const QString names[] = {tr("Top"), tr("Bottom"), tr("Left"), tr("Right"), tr("Front"), tr("Back"),
                             tr("SW Isometric"), tr("SE Isometric"), tr("NE Isometric"), tr("NW Isometric")};
    const int i = presetIndex();
    return i < 0 ? tr("Custom View") : names[i];
}

// Controles da viewport no canto superior esquerdo, como no AutoCAD: [-][Top][2D Wireframe].
// Cada parte abre o seu menu (clique esquerdo ou direito).
void DrawingView::drawViewportControls(QPainter& painter)
{
    painter.save();
    QFont f = font();
    f.setPointSizeF(9.0);
    painter.setFont(f);
    const QFontMetricsF fm(f);
    const QString parts[3] = {QStringLiteral("[-]"), QStringLiteral("[") + viewName() + QStringLiteral("]"),
                              QStringLiteral("[") + visualStyleName(visualStyle()) + QStringLiteral("]")};
    const bool darkBg = kBackground.lightness() < 128;
    const QColor normal = darkBg ? QColor(200, 208, 220) : QColor(40, 48, 60);
    double x = 6.0;
    const double y = 4.0;
    for (int i = 0; i < 3; ++i) {
        const double w = fm.horizontalAdvance(parts[i]);
        m_vpControls[i] = QRectF(x, y, w, fm.height() + 2.0);
        const bool hover = m_mouseInside && m_vpControls[i].contains(m_mouse);
        painter.setPen(hover ? kSelectedColor : normal);
        painter.drawText(m_vpControls[i], Qt::AlignLeft | Qt::AlignVCenter, parts[i]);
        x += w;
    }
    painter.restore();
}

bool DrawingView::viewportControlPress(QMouseEvent* event)
{
    if (event->button() != Qt::LeftButton && event->button() != Qt::RightButton)
        return false;
    for (int i = 0; i < 3; ++i) {
        if (m_vpControls[i].contains(event->position())) {
            const QPoint below = mapToGlobal(m_vpControls[i].bottomLeft().toPoint() + QPoint(0, 2));
            emit viewportControlRequested(i, below);
            return true;
        }
    }
    return false;
}

bool DrawingView::compassPress(QMouseEvent* event)
{
    const QPointF c = compassCenter();
    const QPointF d = event->position() - c;
    const double dist = std::hypot(d.x(), d.y());
    const double r = 40.0;
    if (dist > r + 14.0)
        return false;
    if (event->button() == Qt::RightButton) {
        emit compassMenuRequested(event->globalPosition().toPoint());
        return true;
    }
    if (event->button() != Qt::LeftButton)
        return true;
    // Letra: deixa essa direção para cima.
    const QPointF north = screenDirection({0.0, 1.0});
    const QPointF east = screenDirection({1.0, 0.0});
    const QPointF dirs[4] = {north, east, -north, -east};
    for (int i = 0; i < 4; ++i) {
        const QPointF p = c + dirs[i] * r;
        if (std::hypot(event->position().x() - p.x(), event->position().y() - p.y()) <= 12.0) {
            animateToAzimuth(i * 90.0);
            return true;
        }
    }
    // Anel: arrasta para girar livremente.
    m_compassDrag = true;
    m_compassDragStart = std::atan2(-d.y(), d.x());
    m_compassViewStart = m_viewAngle;
    if (m_rotationAnimation)
        m_rotationAnimation->stop();
    update();
    return true;
}

void DrawingView::drawUcsIcon(QPainter& painter) const
{
    // Ícone dos eixos no canto inferior esquerdo: X = Este, Y = Norte.
    const QPointF o(m_tilt > 1e-6 ? 40.0 : 26.0, height() - (m_tilt > 1e-6 ? 40.0 : 26.0)); // no canto, como no AutoCAD
    const double len = 48.0;
    painter.save();
    auto axis = [&](const QPointF& tip, const QColor& color, const QString& label, const QPointF& labelOffset) {
        painter.setPen(QPen(color, 2.5, Qt::SolidLine, Qt::RoundCap));
        painter.drawLine(o, tip);
        const double tl = std::max(1e-6, std::hypot(tip.x() - o.x(), tip.y() - o.y()));
        const QPointF d = (tip - o) / tl;
        const QPointF n(-d.y(), d.x());
        QPainterPath head;
        head.moveTo(tip + d * 4);
        head.lineTo(tip - d * 8 + n * 5);
        head.lineTo(tip - d * 8 - n * 5);
        head.closeSubpath();
        painter.setPen(Qt::NoPen);
        painter.setBrush(color);
        painter.drawPath(head);
        painter.setPen(color);
        painter.drawText(tip + labelOffset, label);
    };
    QFont font = painter.font();
    font.setPointSizeF(9.0);
    font.setBold(true);
    painter.setFont(font);
    if (m_tilt > 1e-6) {
        // 3D: os três eixos projetados como a vista (X vermelho, Y verde, Z azul), como no CAD.
        const QPointF ex(m_cos, m_sin * m_tcos), ey(m_sin, -m_cos * m_tcos), ez(0.0, -m_tsin);
        auto unitOf = [](const QPointF& v) { const double l = std::hypot(v.x(), v.y()); return l > 1e-6 ? v / l : QPointF(0, 0); };
        if (std::hypot(ex.x(), ex.y()) > 0.15)
            axis(o + ex * len, QColor(230, 90, 80), QStringLiteral("X"), unitOf(ex) * 10 + QPointF(-4, 5));
        if (std::hypot(ey.x(), ey.y()) > 0.15)
            axis(o + ey * len, QColor(110, 200, 110), QStringLiteral("Y"), unitOf(ey) * 10 + QPointF(-4, 5));
        if (std::hypot(ez.x(), ez.y()) > 0.15)
            axis(o + ez * len, QColor(90, 150, 240), QStringLiteral("Z"), unitOf(ez) * 10 + QPointF(-4, 5));
    } else {
        const QPointF ex = screenDirection({1.0, 0.0}), ey = screenDirection({0.0, 1.0});
        axis(o + ex * len, QColor(230, 90, 80), QStringLiteral("X"), ex * 10 + QPointF(-4, 5));
        axis(o + ey * len, QColor(110, 200, 110), QStringLiteral("Y"), ey * 10 + QPointF(-4, 5));
    }
    painter.setPen(QPen(QColor(200, 200, 200), 1.5));
    painter.setBrush(Qt::NoBrush);
    painter.drawRect(QRectF(o.x() - 4, o.y() - 4, 8, 8));
    painter.restore();
}

void DrawingView::drawSelectionWindow(QPainter& painter) const
{
    if (!m_dragging)
        return;
    if (!m_windowPending) {
        // Arrastando: laço (como no AutoCAD). Desenhado de novo a cada quadro, sem rastro.
        if (m_lasso.size() < 3 || m_dragFarthest < 8.0)
            return;
        const bool crossing = lassoCrossing();
        QPolygonF poly = m_lasso;
        poly << m_mouse;
        painter.save();
        painter.setRenderHint(QPainter::Antialiasing, true);
        if (crossing) {
            painter.setPen(QPen(QColor(110, 220, 110), 1, Qt::DashLine));
            painter.setBrush(QColor(110, 220, 110, 40));
        } else {
            painter.setPen(QPen(QColor(90, 160, 255), 1));
            painter.setBrush(QColor(90, 160, 255, 40));
        }
        painter.drawPolygon(poly, Qt::OddEvenFill);
        painter.restore();
        return;
    }
    const QRectF rect = QRectF(worldToScreen(m_dragStartWorld), m_mouse).normalized();
    const bool crossing = m_mouse.x() < worldToScreen(m_dragStartWorld).x();
    if (crossing) {
        painter.setPen(QPen(QColor(110, 220, 110), 1, Qt::DashLine));
        painter.setBrush(QColor(110, 220, 110, 40));
    } else {
        painter.setPen(QPen(QColor(90, 160, 255), 1));
        painter.setBrush(QColor(90, 160, 255, 40));
    }
    painter.drawRect(rect);
}

QString DrawingView::snapName(SnapType t)
{
    switch (t) {
    case SnapType::Endpoint: return tr("Endpoint");
    case SnapType::Midpoint: return tr("Midpoint");
    case SnapType::Center: return tr("Center");
    case SnapType::GeometricCenter: return tr("Geometric Center");
    case SnapType::Node: return tr("Node");
    case SnapType::Quadrant: return tr("Quadrant");
    case SnapType::Intersection: return tr("Intersection");
    case SnapType::Extension: return tr("Extension");
    case SnapType::Insertion: return tr("Insertion");
    case SnapType::Perpendicular: return tr("Perpendicular");
    case SnapType::Tangent: return tr("Tangent");
    case SnapType::Nearest: return tr("Nearest");
    case SnapType::ApparentIntersection: return tr("Apparent Intersection");
    case SnapType::Parallel: return tr("Parallel");
    }
    return {};
}

void DrawingView::drawSnapGlyph(QPainter& painter, SnapType type, const QPointF& p, double s)
{
    const double x = p.x(), y = p.y();
    switch (type) {
    case SnapType::Endpoint:
        painter.drawRect(QRectF(x - s, y - s, 2 * s, 2 * s));
        break;
    case SnapType::Midpoint: {
        const QPointF tri[3] = {{x, y - s}, {x - s, y + s}, {x + s, y + s}};
        painter.drawPolygon(tri, 3);
        break;
    }
    case SnapType::Center:
        painter.drawEllipse(p, s, s);
        break;
    case SnapType::GeometricCenter: {
        QPointF star[10];
        for (int k = 0; k < 10; ++k) {
            const double a = -kPi / 2.0 + k * kPi / 5.0;
            const double r = k % 2 ? s * 0.45 : s;
            star[k] = {x + r * std::cos(a), y + r * std::sin(a)};
        }
        painter.drawPolygon(star, 10);
        break;
    }
    case SnapType::Node:
        painter.drawEllipse(p, s, s);
        painter.drawLine(QPointF(x - s * 0.7, y - s * 0.7), QPointF(x + s * 0.7, y + s * 0.7));
        painter.drawLine(QPointF(x - s * 0.7, y + s * 0.7), QPointF(x + s * 0.7, y - s * 0.7));
        break;
    case SnapType::Quadrant: {
        const QPointF dia[4] = {{x, y - s}, {x + s, y}, {x, y + s}, {x - s, y}};
        painter.drawPolygon(dia, 4);
        break;
    }
    case SnapType::Intersection:
        painter.drawLine(QPointF(x - s, y - s), QPointF(x + s, y + s));
        painter.drawLine(QPointF(x - s, y + s), QPointF(x + s, y - s));
        break;
    case SnapType::Extension:
        painter.drawLine(QPointF(x - s, y), QPointF(x - s * 0.5, y));
        painter.drawLine(QPointF(x - s * 0.15, y), QPointF(x + s * 0.15, y));
        painter.drawLine(QPointF(x + s * 0.5, y), QPointF(x + s, y));
        painter.drawLine(QPointF(x, y - s * 0.4), QPointF(x, y + s * 0.4));
        break;
    case SnapType::Insertion:
        painter.drawPolyline(QPolygonF({QPointF(x - s, y - s), QPointF(x, y - s), QPointF(x, y), QPointF(x + s, y),
                                        QPointF(x + s, y + s), QPointF(x - s, y + s), QPointF(x - s, y - s)}));
        break;
    case SnapType::Perpendicular:
        painter.drawLine(QPointF(x - s, y + s), QPointF(x + s, y + s));
        painter.drawLine(QPointF(x - s, y + s), QPointF(x - s, y - s));
        painter.drawLine(QPointF(x - s, y), QPointF(x, y));
        painter.drawLine(QPointF(x, y), QPointF(x, y + s));
        break;
    case SnapType::Tangent:
        painter.drawEllipse(QPointF(x, y + s * 0.2), s * 0.8, s * 0.8);
        painter.drawLine(QPointF(x - s, y - s * 0.6), QPointF(x + s, y - s * 0.6));
        break;
    case SnapType::Nearest:
        painter.drawPolygon(QPolygonF({QPointF(x - s, y - s), QPointF(x + s, y - s), QPointF(x - s, y + s),
                                       QPointF(x + s, y + s)}));
        break;
    case SnapType::ApparentIntersection:
        painter.drawRect(QRectF(x - s, y - s, 2 * s, 2 * s));
        painter.drawLine(QPointF(x - s, y - s), QPointF(x + s, y + s));
        painter.drawLine(QPointF(x - s, y + s), QPointF(x + s, y - s));
        break;
    case SnapType::Parallel:
        painter.drawLine(QPointF(x - s, y + s * 0.3), QPointF(x - s * 0.1, y - s));
        painter.drawLine(QPointF(x + s * 0.1, y + s), QPointF(x + s, y - s * 0.3));
        break;
    }
}

QIcon DrawingView::snapIcon(SnapType type)
{
    QPixmap pm(32, 32);
    pm.fill(Qt::transparent);
    QPainter painter(&pm);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(QColor(255, 210, 0), 2.4));
    painter.setBrush(Qt::NoBrush);
    drawSnapGlyph(painter, type, QPointF(16, 16), 10);
    return QIcon(pm);
}

void DrawingView::setOsnapModes(quint32 modes)
{
    m_osnapModes = modes;
    updateCursorPoint();
    update();
}

quint32 DrawingView::defaultOsnapModes()
{
    quint32 m = 0;
    for (SnapType t : {SnapType::Endpoint, SnapType::Midpoint, SnapType::Center, SnapType::Node, SnapType::Quadrant,
                       SnapType::Intersection, SnapType::Extension, SnapType::Insertion, SnapType::Perpendicular})
        m |= 1u << int(t);
    return m;
}

void DrawingView::setSnapOverride(std::optional<SnapType> type, bool none)
{
    m_snapOverride = type;
    m_snapOverrideNone = none;
    updateCursorPoint();
    update();
}

void DrawingView::drawSnapMarker(QPainter& painter) const
{
    if (!m_activeSnap || !m_mouseInside)
        return;
    const QPointF p = worldToScreenZ(m_activeSnap->point, m_activeSnap->z);
    const double s = appOptions().markerSize;
    if (m_activeSnapFrom) {
        // Linha de rastreamento pontilhada (extensão, paralelo).
        painter.setPen(QPen(QColor(120, 200, 120), 1, Qt::DotLine));
        painter.drawLine(worldToScreen(*m_activeSnapFrom), p);
    }
    painter.setPen(QPen(kSnapColor, 2));
    painter.setBrush(Qt::NoBrush);
    if (appOptions().snapMarker)
        drawSnapGlyph(painter, m_activeSnap->type, p, s);
    if (!appOptions().snapTooltip)
        return;

    QFont font = painter.font();
    font.setPointSizeF(8.5);
    font.setBold(false);
    painter.setFont(font);
    painter.drawText(p + QPointF(s + 6, s + 14), snapName(m_activeSnap->type));
}

// ---------------------------------------------------------------- mouse

void DrawingView::mousePressEvent(QMouseEvent* event)
{
    emit activated();
    m_mouse = event->position();
    if (m_cycleList) // clicar fora da lista fecha a lista
        hideCycleList();
    if (m_clickInterceptor && m_clickInterceptor())
        return;
    if (!m_dragging && !m_panning && !inPaper() && viewportControlPress(event))
        return;
    if (event->button() == Qt::LeftButton && !inPaper() && appOptions().viewCube && viewCubePress(event->position()))
        return;
    if (!m_dragging && !m_panning && !inPaper() && appOptions().viewCube && compassPress(event))
        return;
    // Cadeado da viewport ativa: trava/destrava a vista (escala e posição).
    if (event->button() == Qt::LeftButton && inPaper() && m_doc->activeViewport() && m_lockRect.contains(m_mouse)) {
        const quint64 id = m_doc->activeViewport();
        if (const auto vp = std::dynamic_pointer_cast<const ViewportEntity>(m_doc->entity(id))) {
            auto copy = std::static_pointer_cast<ViewportEntity>(vp->clone());
            copy->locked = !vp->locked;
            m_doc->replaceEntities({{id, copy}}, copy->locked ? tr("Lock Viewport") : tr("Unlock Viewport"));
            emit message(copy->locked ? tr("Viewport locked: zoom and pan move the whole sheet, the scale stays.")
                                      : tr("Viewport unlocked: zoom and pan change the view inside it."));
        }
        update();
        return;
    }
    if (event->button() == Qt::LeftButton && !m_windowPending && dynGripPress(event)) {
        update();
        return;
    }
    // Clique num ícone de restrição: ela fica marcada (Delete apaga).
    if (event->button() == Qt::LeftButton && !m_tools->isActive() && !m_windowPending && !m_hotGrip) {
        const int c = constraintAt(event->position());
        if (c != m_selConstraint) {
            m_selConstraint = c;
            update();
        }
        if (c >= 0) {
            const gc::Constraint& k = m_doc->constraints()[size_t(c)];
            emit message(gc::isDimensional(k.kind) ? tr("%1: %2 = %3 (double-click to change, Delete to remove)")
                                                         .arg(gc::kindLabel(k.kind), k.name, k.expression)
                                                   : tr("%1 constraint (Delete to remove)").arg(gc::kindLabel(k.kind)));
            return;
        }
    }
    if (event->button() == Qt::LeftButton && m_hotGrip) {
        // Segundo clique: a alça vai para o ponto (com OSNAP, ORTO...).
        updateCursorPoint();
        const ObjGrip g = *m_hotGrip;
        const EntityPtr result = hotGripPreview(m_cursorPoint);
        m_hotGrip.reset();
        m_hiddenEntity = 0;
        if (result && m_gripCommit && m_gripCommit(g.id, result)) {
        } else if (result)
            m_doc->replaceEntities({{g.id, result}}, tr("Grip edit"));
        else
            emit message(tr("That position is not valid for this grip."));
        update();
        return;
    }
    if (event->button() == Qt::LeftButton && !m_windowPending && !m_tools->isActive()) {
        if (const std::optional<ObjGrip> g = gripUnderMouse()) {
            startHotGrip(*g, 0);
            return;
        }
    }
    if ((event->button() == Qt::MiddleButton && (event->modifiers() & Qt::ShiftModifier))
        || (event->button() == Qt::LeftButton && m_orbitMode)) {
        if (!inPaper() || viewportOpen3D()) { // Shift + botão do meio (ou 3DORBIT): gira em 3D
            orbitAroundObjects();
            m_orbiting = true;
            m_orbitLast = m_mouse;
        }
        return;
    }
    if (event->button() == Qt::MiddleButton) {
        m_panning = true;
        m_lastMouse = m_mouse;
    } else if (event->button() == Qt::RightButton) {
        if (event->modifiers() & (Qt::ShiftModifier | Qt::ControlModifier))
            emit snapMenuRequested(event->globalPosition().toPoint());
        else if (m_tools->isActive() || !appOptions().shortcutMenus
                 || (appOptions().rightRepeat && m_doc->selection().empty()))
            emit enterRequested(); // Enter (sem comando: repete o último)
        else
            emit contextMenuRequested(event->globalPosition().toPoint()); // menu do botão direito
    } else if (event->button() == Qt::LeftButton) {
        updateCursorPoint();
        if (m_tools->isPanMode()) {
            m_panning = true;
            m_lastMouse = m_mouse;
        } else if (m_tools->wantsPoint()) {
            m_dragging = m_windowPending = false;
            m_tools->pointPicked(m_cursorPoint);
            m_snapOverride.reset();
            m_snapOverrideNone = false;
            updateCursorPoint();
        } else if (m_windowPending) {
            // Segundo clique da janela de seleção (clique, solta, move, clique).
            m_dragging = m_windowPending = false;
            selectWindow(worldToScreen(m_dragStartWorld), m_mouse, selectionRemoves(event->modifiers()));
        } else {
            m_dragging = true;
            m_dragStart = m_mouse;
            m_dragStartWorld = screenToWorld(m_mouse);
            m_lasso.clear();
            m_lasso << m_mouse;
            m_dragFarthest = 0.0;
            m_pressTime = QDateTime::currentMSecsSinceEpoch();
        }
    }
    update();
}

void DrawingView::mouseMoveEvent(QMouseEvent* event)
{
    m_mouse = event->position();
    m_mouseInside = true;
    {
        bool over = false;
        if (!inPaper() && !(event->buttons() & (Qt::LeftButton | Qt::MiddleButton)))
            for (const QRectF& r : m_vpControls)
                over = over || r.contains(m_mouse);
        if (over != m_overVpControls) {
            m_overVpControls = over;
            if (!m_orbitMode)
                setCursor(over ? Qt::ArrowCursor : Qt::BlankCursor);
            update();
        }
    }

    // Menu da alça: aparece parado em cima de uma alça de polilinha; some ao sair.
    if (!m_gripHoverTimer) {
        m_gripHoverTimer = new QTimer(this);
        m_gripHoverTimer->setSingleShot(true);
        m_gripHoverTimer->setInterval(350);
        connect(m_gripHoverTimer, &QTimer::timeout, this, &DrawingView::showGripMenu);
    }
    if (event->buttons() == Qt::NoButton && !m_hotGrip && !m_tools->isActive()) {
        const std::optional<ObjGrip> g = gripUnderMouse();
        const bool same = g && m_gripMenuFor && g->id == m_gripMenuFor->id && g->index == m_gripMenuFor->index;
        if (!same) {
            if (m_gripMenu && m_gripMenu->isVisible()) {
                const QRectF zone = QRectF(m_gripMenu->geometry()).adjusted(-30, -30, 30, 30)
                                        .united(QRectF(worldToScreenZ(m_gripMenuFor->world, m_gripMenuFor->z) - QPointF(12, 12), QSizeF(24, 24)));
                if (!zone.contains(m_mouse))
                    hideGripMenu();
            }
            if (g && g->vertex + g->segment > -2 && !(m_gripMenu && m_gripMenu->isVisible()))
                m_gripHoverTimer->start();
            else if (!g)
                m_gripHoverTimer->stop();
        }
    }

    // Botão já solto sem a área de desenho ter recebido o "soltar" (ex.: soltou em cima da
    // linha de comando): não deixa o desenho/a janela grudados no mouse.
    if (!(event->buttons() & (Qt::LeftButton | Qt::MiddleButton))) {
        m_panning = false;
        m_orbiting = false;
        m_compassDrag = false;
        if (m_dragging && !m_windowPending) {
            m_dragging = false;
            m_lasso.clear();
        }
    }
    if (m_compassDrag) {
        const QPointF d = m_mouse - compassCenter();
        const double a = std::atan2(-d.y(), d.x());
        setViewAngle(m_compassViewStart - (a - m_compassDragStart));
        return;
    }

    if (m_orbiting) {
        const QPointF d = m_mouse - m_orbitLast;
        m_orbitLast = m_mouse;
        setView3D(m_viewAngle - d.x() * 0.008, m_tilt - d.y() * 0.008);
        return;
    }
    if (m_panning) {
        const QPointF delta = m_mouse - m_lastMouse;
        const double vx = delta.x() / m_pixelsPerMeter, vy = -delta.y() / m_pixelsPerMeter;
        shiftCenter(-vx, -vy);
        m_lastMouse = m_mouse;
        emit viewChanged(m_pixelsPerMeter);
    }

    if (m_dragging && !m_windowPending) {
        const QPointF d = m_mouse - m_dragStart;
        m_dragFarthest = std::max(m_dragFarthest, std::hypot(d.x(), d.y()));
        const QPointF last = m_lasso.isEmpty() ? m_dragStart : m_lasso.back();
        if (std::hypot(m_mouse.x() - last.x(), m_mouse.y() - last.y()) >= 3.0)
            m_lasso << m_mouse;
    }

    updateCursorPoint();
    update();
}

void DrawingView::mouseReleaseEvent(QMouseEvent* event)
{
    if (m_compassDrag && event->button() == Qt::LeftButton) {
        m_compassDrag = false;
        // Arredonda para o grau inteiro mais próximo.
        setViewAngle(-std::round(upAzimuthDegrees()) * kPi / 180.0);
        return;
    }
    if (m_orbiting && (event->button() == Qt::MiddleButton || event->button() == Qt::LeftButton)) {
        m_orbiting = false;
        return;
    }
    if (event->button() == Qt::MiddleButton || (event->button() == Qt::LeftButton && m_panning))
        m_panning = false;
    if (event->button() == Qt::LeftButton && m_gripDrag) {
        updateCursorPoint();
        finishDynGripDrag(m_cursorPoint);
        return;
    }

    if (event->button() == Qt::LeftButton && m_dragging) {
        m_dragging = false;
        const Qt::KeyboardModifiers mods = event->modifiers();
        const QPointF d = event->position() - m_dragStart;
        m_dragFarthest = std::max(m_dragFarthest, std::hypot(d.x(), d.y()));
        // Clique (mesmo com a mão mexendo um pouco no touchpad) ou arrasto de verdade?
        const qint64 held = QDateTime::currentMSecsSinceEpoch() - m_pressTime;
        const bool click = m_dragFarthest < 8.0 || (held < 220 && m_dragFarthest < 20.0);
        if (click) {
            // Clique sobre um objeto seleciona; clique no vazio começa uma
            // janela que termina no próximo clique (como no AutoCAD).
            if (entityAt(screenToWorld(event->position()))) {
                pickAt(event->position(), selectionRemoves(mods));
            } else if (appOptions().impliedWindow || m_tools->isActive()) {
                m_dragging = true;
                m_windowPending = true;
            } else if (appOptions().shiftToAdd && !(mods & Qt::ShiftModifier)) {
                m_doc->clearSelection(); // clique no vazio (sem janela implícita): limpa
            }
        } else {
            m_lasso << event->position();
            if (m_lasso.size() >= 3)
                selectLasso(m_lasso, lassoCrossing(), selectionRemoves(mods));
            m_lasso.clear();
        }
        update();
    }
}

void DrawingView::mouseDoubleClickEvent(QMouseEvent* event)
{
    if (event->button() == Qt::MiddleButton)
        zoomExtents();
    else if (event->button() == Qt::LeftButton) {
        // Duplo clique num objeto (sem comando ativo) abre a edição dele.
        const QPointF cd = event->position() - compassCenter();
        if (!inPaper() && appOptions().viewCube && std::hypot(cd.x(), cd.y()) <= 54.0)
            return; // duplo clique na bússola: nada
        if (inPaper() && !m_tools->isActive()) {
            m_dragging = m_windowPending = false;
            const WorldPoint p = screenToWorld(event->position());
            if (const quint64 active = m_doc->activeViewport()) {
                // Duplo clique fora da viewport ativa: volta para a folha (PSPACE).
                const auto vp = std::dynamic_pointer_cast<const ViewportEntity>(m_doc->entity(active));
                if (!vp || !vp->containsPaper(viewToPaper(p))) {
                    m_doc->setActiveViewport(0);
                    return;
                }
            } else {
                const quint64 id = entityAt(p);
                const EntityPtr e = id ? m_doc->entity(id) : nullptr;
                if (e && e->type() != EntityType::Viewport) {
                    m_lastDoubleClick = p;
                    emit entityDoubleClicked(id);
                    return;
                }
                // Duplo clique dentro de uma viewport: entra nela (MSPACE).
                if (const quint64 vp = viewportAt(p)) {
                    m_doc->setActiveViewport(vp);
                    return;
                }
                return;
            }
        }
        if (!m_tools->isActive() && appOptions().dblClickEdit) {
            m_dragging = m_windowPending = false;
            if (const int c = constraintAt(event->position()); c >= 0) {
                emit constraintDoubleClicked(c);
                return;
            }
            if (const quint64 id = entityAt(screenToWorld(event->position()))) {
                m_lastDoubleClick = screenToWorld(event->position());
                emit entityDoubleClicked(id);
                return;
            }
        }
        mousePressEvent(event); // duplo clique conta como mais um clique
    }
}

void DrawingView::wheelEvent(QWheelEvent* event)
{
    double steps = event->angleDelta().y() / 120.0;
    if (appOptions().reverseWheel)
        steps = -steps;
    if (steps != 0.0)
        // ZOOMFACTOR como no AutoCAD: 3 a 100 (60 por padrão); cada passo aproxima 1 + ZOOMFACTOR/100.
        zoomAt(event->position(), std::pow(1.0 + std::clamp(appOptions().zoomFactor, 3, 100) / 100.0, steps));
    event->accept();
}

void DrawingView::enterEvent(QEnterEvent* event)
{
    m_mouseInside = true;
    m_mouse = event->position();
    updateCursorPoint();
    update();
}

void DrawingView::leaveEvent(QEvent*)
{
    m_mouseInside = false;
    m_activeSnap.reset();
    update();
}

// ---------------------------------------------------------------- folhas (layouts) e viewports

bool DrawingView::inPaper() const
{
    return m_doc->currentSpace() != 0;
}

WorldPoint DrawingView::viewToPaper(const WorldPoint& p) const
{
    if (const quint64 active = m_doc->activeViewport())
        if (const auto vp = std::dynamic_pointer_cast<const ViewportEntity>(m_doc->entity(active)))
            return vp->modelToPaper().apply(p);
    return p;
}

quint64 DrawingView::viewportAt(const WorldPoint& paperPoint) const
{
    quint64 found = 0;
    for (const auto& [id, e] : m_doc->entities()) {
        if (e->space != m_doc->currentSpace() || e->type() != EntityType::Viewport)
            continue;
        const Layer* l = m_doc->layer(e->props.layer);
        if (l && !l->visible())
            continue;
        if (static_cast<const ViewportEntity&>(*e).containsPaper(paperPoint))
            found = id; // a de cima (criada por último) ganha
    }
    return found;
}

void DrawingView::buildPaper(std::vector<Vertex>& lines, std::vector<Vertex>& triangles, std::vector<Vertex>* sheetOut) const
{
    const LayoutDef* def = m_doc->layoutDef(m_doc->currentSpace());
    if (!def)
        return;
    const Affine& toView = m_paperToView;
    // A folha (sombra e papel) vai separada quando pedido: as imagens são desenhadas entre ela e as linhas.
    std::vector<Vertex>& sheetTris = sheetOut ? *sheetOut : triangles;
    auto quad = [&](const Box& b, const QColor& c, std::vector<Vertex>& triangles) {
        const WorldPoint p[4] = {toView.apply({b.minX, b.minY}), toView.apply({b.maxX, b.minY}),
                                 toView.apply({b.maxX, b.maxY}), toView.apply({b.minX, b.maxY})};
        const float r = c.redF(), g = c.greenF(), bl = c.blueF(), a = c.alphaF();
        auto v = [&](const WorldPoint& q) {
            float x = 0.0f, y = 0.0f;
            project(q.x, q.y, 0.0, x, y); // dentro de uma viewport em 3D, a folha segue a vista
            triangles.push_back({x, y, r, g, bl, a});
        };
        v(p[0]), v(p[1]), v(p[2]), v(p[0]), v(p[2]), v(p[3]);
    };
    // Sombra e papel.
    const double shadow = 4.0 / std::max(m_pixelsPerMeter * std::max(toView.maxScale(), 1e-12), 1e-12);
    const Box sheet = Box::fromCorners({0.0, 0.0}, {def->paperWidth, def->paperHeight});
    quad(Box::fromCorners({shadow, -shadow}, {def->paperWidth + shadow, def->paperHeight - shadow}),
         QColor(20, 22, 26, 160), sheetTris);
    quad(sheet, QColor(255, 255, 255), sheetTris);

    // Área de impressão (tracejada).
    const double m = def->margin;
    const WorldPoint c[4] = {{m, m}, {def->paperWidth - m, m}, {def->paperWidth - m, def->paperHeight - m},
                             {m, def->paperHeight - m}};
    const QColor dashColor(150, 150, 150);
    const double dash = 3.0 / std::max(m_pixelsPerMeter * std::max(toView.maxScale(), 1e-12), 1e-12);
    for (int i = 0; i < 4; ++i) {
        const WorldPoint a = c[i], b = c[(i + 1) % 4];
        const double len = distance(a, b);
        for (double t = 0.0; t < len; t += 2.0 * dash)
            addLine(lines, toView.apply(a + (b - a) * (t / len)),
                    toView.apply(a + (b - a) * (std::min(t + dash, len) / len)), dashColor);
    }

    m_paperColors = true;
    DrawContext paperCtx;
    paperCtx.transform = toView;
    paperCtx.paper = true;
    const quint64 active = m_doc->activeViewport();
    for (const auto& [id, e] : m_doc->inDrawOrder()) {
        if (e->space != m_doc->currentSpace() || id == m_hiddenEntity)
            continue;
        const Layer* layer = m_doc->layer(e->props.layer);
        if (layer && !layer->visible())
            continue;
        if (e->type() == EntityType::Viewport) {
            const auto& vp = static_cast<const ViewportEntity&>(*e);
            // Conteúdo do Model recortado no retângulo da viewport.
            const Box pb = vp.paperBox();
            Box clip;
            clip.add(toView.apply({pb.minX, pb.minY}));
            clip.add(toView.apply({pb.maxX, pb.maxY}));
            clip.add(toView.apply({pb.minX, pb.maxY}));
            clip.add(toView.apply({pb.maxX, pb.minY}));
            DrawContext modelCtx;
            modelCtx.transform = toView * vp.modelToPaper();
            modelCtx.paper = true;
            modelCtx.zView = toView.applyVector(vp.zToPaper());
            m_clip = &clip;
            std::vector<WorldPoint> poly;
            if (vp.clip.size() >= 3) {
                for (const WorldPoint& q : vp.clip)
                    poly.push_back(toView.apply(q));
                m_clipPoly = &poly;
            } else if (std::abs(toView.b) > 1e-12 || std::abs(toView.c) > 1e-12
                       || std::abs(std::abs(toView.a) - std::abs(toView.d)) > 1e-9 * std::abs(toView.a)) {
                // Dentro de uma viewport aberta em 3D/girada, o retângulo vira um paralelogramo.
                for (const WorldPoint& q : {WorldPoint{pb.minX, pb.minY}, WorldPoint{pb.maxX, pb.minY},
                                            WorldPoint{pb.maxX, pb.maxY}, WorldPoint{pb.minX, pb.maxY}})
                    poly.push_back(toView.apply(q));
                m_clipPoly = &poly;
            }
            for (const auto& [mid, me] : m_doc->inDrawOrder()) {
                if (me->space != 0 || mid == m_hiddenEntity)
                    continue;
                const bool selected = active == id && m_doc->isSelected(mid);
                if (selected)
                    addSelected(lines, *me, modelCtx);
                else
                    addEntity(lines, *me, modelCtx, nullptr);
            }
            m_clip = nullptr;
            m_clipPoly = nullptr;
            const QColor border(90, 170, 255);
            addEntity(lines, vp, paperCtx, m_doc->isSelected(id) ? &kSelectedColor : active == id ? &border : nullptr);
            continue;
        }
        if (!active && m_doc->isSelected(id))
            addSelected(lines, *e, paperCtx);
        else
            addEntity(lines, *e, paperCtx, nullptr);
    }
    (void)sheet;
}

void DrawingView::applyView(const ViewState& v)
{
    m_center = v.center;
    m_pixelsPerMeter = v.pixelsPerMeter;
    m_viewAngle = v.angle;
    m_cos = std::cos(m_viewAngle);
    m_sin = std::sin(m_viewAngle);
    if (m_viewAngle == 0.0) {
        m_cos = 1.0;
        m_sin = 0.0;
    }
    m_tilt = v.tilt;
    m_centerZ = v.centerZ;
    m_visualStyle = VisualStyle(std::clamp(v.style, 0, kVisualStyleCount - 1));
    emit visualStyleChanged();
    m_tcos = m_tilt == 0.0 ? 1.0 : std::cos(m_tilt);
    m_tsin = m_tilt == 0.0 ? 0.0 : std::sin(m_tilt);
}

DrawingView::ViewMemo DrawingView::viewMemo() const
{
    ViewMemo m;
    m.views = m_views;
    m.space = m_viewSpace;
    m.current = m_viewViewport ? m_paperView : currentView();
    m.valid = true;
    return m;
}

void DrawingView::restoreViewMemo(const ViewMemo& memo)
{
    m_viewViewport = 0;
    m_paperToView = Affine();
    if (!memo.valid) {
        m_views.clear();
        m_viewSpace = m_doc->currentSpace();
        m_visualStyle = VisualStyle::Wireframe2D;
        emit visualStyleChanged();
        zoomExtents();
        return;
    }
    m_views = memo.views;
    m_viewSpace = memo.space;
    applyView(memo.current);
    update();
}

void DrawingView::onSpaceChanged()
{
    const int space = m_doc->currentSpace();
    const quint64 vpId = m_doc->activeViewport();
    m_syncing = true;
    // Sai da viewport ativa: volta a vista da folha.
    if (m_viewViewport && (vpId != m_viewViewport || space != m_viewSpace))
        applyView(m_paperView);
    m_paperToView = Affine();
    if (space != m_viewSpace) {
        m_views[m_viewSpace] = currentView();
        const auto it = m_views.find(space);
        if (it != m_views.end()) {
            applyView(it->second);
        } else if (space != 0) {
            applyView({{0.0, 0.0}, 1.0, 0.0});
            m_syncing = false;
            m_viewSpace = space;
            m_viewViewport = 0;
            zoomExtents(); // folha inteira
            m_syncing = true;
        }
    }
    m_viewSpace = space;
    // Entra numa viewport (MSPACE): a vista passa a ser do Model, alinhada com a folha.
    if (vpId && vpId != m_viewViewport) {
        if (const auto vp = std::dynamic_pointer_cast<const ViewportEntity>(m_doc->entity(vpId))) {
            m_paperView = currentView();
            const double s = vp->viewScale;
            // A vista passa a ser a da viewport (giro e inclinação 3D inclusive).
            m_viewAngle = vp->viewAngle;
            m_cos = std::cos(m_viewAngle);
            m_sin = std::sin(m_viewAngle);
            m_tilt = vp->viewTilt;
            m_tcos = m_tilt == 0.0 ? 1.0 : std::cos(m_tilt);
            m_tsin = m_tilt == 0.0 ? 0.0 : std::sin(m_tilt);
            m_centerZ = 0.0;
            m_paperToView = vp->paperToModel();
            m_center = m_paperToView.apply(m_paperView.center);
            m_pixelsPerMeter = m_paperView.pixelsPerMeter * s;
        }
    } else if (vpId) {
        if (const auto vp = std::dynamic_pointer_cast<const ViewportEntity>(m_doc->entity(vpId)))
            m_paperToView = vp->paperToModel();
    }
    m_viewViewport = vpId;
    m_syncing = false;
    emit viewChanged(m_pixelsPerMeter);
    emit viewRotated(upAzimuthDegrees());
    updateCursorPoint();
    update();
}

void DrawingView::syncActiveViewport()
{
    if (m_syncing)
        return;
    const quint64 id = m_doc->activeViewport();
    if (!id || id != m_viewViewport)
        return;
    const auto vp = std::dynamic_pointer_cast<const ViewportEntity>(m_doc->entity(id));
    if (!vp || m_paperView.pixelsPerMeter <= 0.0)
        return;
    // Ponto do Model (na cota zero) que está no meio da tela.
    const WorldPoint mid = screenToWorld(QPointF(width() / 2.0, height() / 2.0));
    if (vp->locked) {
        // Viewport travada: a escala e a vista ficam; o zoom/pan move a folha inteira.
        const double s = vp->viewScale;
        m_paperView.pixelsPerMeter = m_pixelsPerMeter / s;
        m_paperView.center = vp->modelToPaper().apply(mid);
        return;
    }
    // A folha fica parada; a viewport ganha a nova escala, o novo centro e a vista 3D (ORBIT).
    const double s = m_pixelsPerMeter / m_paperView.pixelsPerMeter;
    auto copy = std::static_pointer_cast<ViewportEntity>(vp->clone());
    copy->viewScale = s;
    copy->viewAngle = m_viewAngle;
    copy->viewTilt = m_tilt;
    // Centro da vista: o ponto "mid" tem de cair no meio da folha na tela.
    copy->viewCenter = mid;
    const WorldPoint off = copy->modelToPaper().apply(mid) - m_paperView.center;
    copy->viewCenter = mid + copy->modelToPaper().inverted().applyVector(off);
    m_paperToView = copy->paperToModel();
    m_doc->updateQuietly(id, copy);
}

bool DrawingView::viewportZoomExtents()
{
    const quint64 id = m_doc->activeViewport();
    if (!id || id != m_viewViewport)
        return false;
    const auto vp = std::dynamic_pointer_cast<const ViewportEntity>(m_doc->entity(id));
    const Box box = m_doc->bounds(m_pixelsPerMeter); // Model (espaço de edição = 0)
    if (!vp || !box.valid())
        return true;
    const double mw = std::max(box.maxX - box.minX, 1e-6), mh = std::max(box.maxY - box.minY, 1e-6);
    const double s = std::min(vp->width / mw, vp->height / mh) * 0.95;
    const WorldPoint view{(box.minX + box.maxX) / 2.0, (box.minY + box.maxY) / 2.0};
    m_pixelsPerMeter = m_paperView.pixelsPerMeter * s;
    m_center = view + (m_paperView.center - vp->center) * (1.0 / s);
    emit viewChanged(m_pixelsPerMeter);
    updateCursorPoint();
    update();
    return true;
}

Box DrawingView::visibleBox() const
{
    Box b;
    for (const QPointF& c : {QPointF(0, 0), QPointF(width(), 0), QPointF(0, height()), QPointF(width(), height())})
        b.add(screenToWorld(c));
    return b;
}

void DrawingView::setLineweightsShown(bool on)
{
    m_showLineweights = on;
    update();
}

QRectF DrawingView::activeViewportScreenRect() const
{
    const quint64 id = m_doc->activeViewport();
    const auto vp = id ? std::dynamic_pointer_cast<const ViewportEntity>(m_doc->entity(id)) : nullptr;
    if (!vp || id != m_viewViewport)
        return {};
    const Box b = vp->paperBox();
    const QPointF a = worldToScreen(m_paperToView.apply({b.minX, b.maxY}));
    const QPointF c = worldToScreen(m_paperToView.apply({b.maxX, b.minY}));
    return QRectF(a, c).normalized();
}

void DrawingView::drawActiveViewport(QPainter& painter) const
{
    m_lockRect = QRectF();
    const quint64 id = m_doc->activeViewport();
    const auto vp = id ? std::dynamic_pointer_cast<const ViewportEntity>(m_doc->entity(id)) : nullptr;
    const QRectF r = activeViewportScreenRect();
    if (!vp || r.isEmpty())
        return;
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);
    // Borda grossa: deixa claro que a viewport está aberta (MSPACE).
    const QColor accent = vp->locked ? QColor(230, 150, 40) : QColor(40, 140, 255);
    painter.setPen(QPen(accent, 3));
    painter.setBrush(Qt::NoBrush);
    painter.drawRect(r.adjusted(-1, -1, 1, 1));

    // Etiqueta com cadeado no canto de cima à esquerda.
    QFont f = painter.font();
    f.setPixelSize(12);
    f.setBold(true);
    painter.setFont(f);
    const QString text = tr("VIEWPORT OPEN  1:%1  -  double-click outside to close")
                             .arg(QLocale().toString(vp->scaleDenominator(), 'g', 8));
    const double tw = QFontMetricsF(f).horizontalAdvance(text);
    QRectF badge(r.left() - 1, r.top() - 26, 30 + tw + 12, 24);
    if (badge.top() < 2)
        badge.moveTop(r.top() + 3);
    painter.setPen(Qt::NoPen);
    painter.setBrush(accent);
    painter.drawRoundedRect(badge, 4, 4);

    // Cadeado (fechado = travada, aberto = destravada).
    const QRectF lock(badge.left() + 6, badge.top() + 3, 18, 18);
    m_lockRect = lock.adjusted(-4, -4, 4, 4);
    painter.setBrush(Qt::white);
    const QRectF body(lock.left() + 2, lock.top() + 8, 14, 10);
    painter.drawRoundedRect(body, 2, 2);
    painter.setPen(QPen(Qt::white, 2.2));
    painter.setBrush(Qt::NoBrush);
    QPainterPath shackle;
    const double sx = body.left() + 3, ex = body.right() - 3, top = lock.top() + 1;
    if (vp->locked) {
        shackle.moveTo(sx, body.top());
        shackle.lineTo(sx, top + 4);
        shackle.arcTo(QRectF(sx, top, ex - sx, 8), 180, -180);
        shackle.lineTo(ex, body.top());
    } else {
        shackle.moveTo(sx, body.top());
        shackle.lineTo(sx, top + 1);
        shackle.arcTo(QRectF(sx, top - 3, ex - sx, 8), 180, -180);
        shackle.lineTo(ex, top + 2);
    }
    painter.drawPath(shackle);

    painter.setPen(Qt::white);
    painter.drawText(QRectF(lock.right() + 8, badge.top(), tw + 8, badge.height()), Qt::AlignVCenter | Qt::AlignLeft,
                     text);
    painter.restore();
}

// Laço: começando para a esquerda = cruzado (verde); para a direita = janela (azul).
bool DrawingView::lassoCrossing() const
{
    for (const QPointF& p : m_lasso)
        if (std::abs(p.x() - m_dragStart.x()) >= 6.0)
            return p.x() < m_dragStart.x();
    return m_mouse.x() < m_dragStart.x();
}

namespace {

bool segmentsCross(const QPointF& a, const QPointF& b, const QPointF& c, const QPointF& d)
{
    auto cross = [](const QPointF& o, const QPointF& p, const QPointF& q) {
        return (p.x() - o.x()) * (q.y() - o.y()) - (p.y() - o.y()) * (q.x() - o.x());
    };
    const double d1 = cross(c, d, a), d2 = cross(c, d, b), d3 = cross(a, b, c), d4 = cross(a, b, d);
    return ((d1 > 0) != (d2 > 0)) && ((d3 > 0) != (d4 > 0));
}

} // namespace

void DrawingView::selectLasso(const QPolygonF& lasso, bool crossing, bool remove)
{
    QPolygonF poly = lasso;
    if (poly.first() != poly.last())
        poly << poly.first();
    const QRectF bounds = poly.boundingRect();
    std::vector<quint64> ids;
    for (const auto& [id, e] : m_doc->entities()) {
        if (!m_doc->isSelectable(*e))
            continue;
        std::vector<Segment> segs;
        e->hitSegments(segs, m_pixelsPerMeter);
        if (segs.empty())
            continue;
        bool allInside = true, anyCross = false;
        for (const Segment& s : segs) {
            const QPointF p = worldToScreen(s.a), q = worldToScreen(s.b);
            const bool pin = poly.containsPoint(p, Qt::OddEvenFill), qin = poly.containsPoint(q, Qt::OddEvenFill);
            if (!pin || !qin)
                allInside = false;
            if (pin || qin) {
                anyCross = true;
            } else if (!anyCross && QRectF(p, q).normalized().adjusted(-1, -1, 1, 1).intersects(bounds)) {
                for (int i = 0; i + 1 < poly.size(); ++i)
                    if (segmentsCross(p, q, poly[i], poly[i + 1])) {
                        anyCross = true;
                        allInside = false;
                        break;
                    }
            }
            if (!allInside && (!crossing || anyCross))
                break;
        }
        if (allInside) {
            // Pontas dentro mas o objeto pode sair do laço (laço côncavo): confere as bordas.
            for (const Segment& s : segs) {
                const QPointF p = worldToScreen(s.a), q = worldToScreen(s.b);
                for (int i = 0; i + 1 < poly.size() && allInside; ++i)
                    if (segmentsCross(p, q, poly[i], poly[i + 1]))
                        allInside = false;
                if (!allInside)
                    break;
            }
        }
        if (allInside || (crossing && anyCross))
            ids.push_back(id);
    }
    m_doc->select(ids, remove);
}

// ---------------------------------------------------------------- Alças dos blocos dinâmicos

namespace {

bool invert(const Affine& t, Affine& out)
{
    const double det = t.determinant();
    if (std::abs(det) < 1e-15)
        return false;
    out.a = t.d / det;
    out.b = -t.b / det;
    out.c = -t.c / det;
    out.d = t.a / det;
    out.tx = -(out.a * t.tx + out.c * t.ty);
    out.ty = -(out.b * t.tx + out.d * t.ty);
    return true;
}

} // namespace

std::vector<DrawingView::DynGrip> DrawingView::dynGrips() const
{
    std::vector<DynGrip> out;
    if (m_tools->isActive() || m_doc->inBlockEditor() || m_doc->selection().size() != 1)
        return out;
    const quint64 id = *m_doc->selection().begin();
    const auto ref = std::dynamic_pointer_cast<const BlockReference>(m_doc->entity(id));
    if (ref && ref->block && ref->space == m_doc->editSpace() && isPathArray(*ref)) {
        // Matriz no caminho: setinha da distância (2º item) e do número de itens (depois do último).
        const std::optional<PathArrayParams> params = PathArrayParams::parse(ref->xinfo);
        const EntityPtr pathEntity = params ? findArrayPath(*m_doc, params->key, ref->space) : nullptr;
        if (!pathEntity)
            return out;
        const PathSamples path = samplePath(*pathEntity);
        const double L = path.length(), step = params->step(path);
        auto add = [&](const QString& name, double s) {
            WorldPoint p;
            double a = 0.0;
            path.at(std::clamp(s, 0.0, L), p, a);
            DynGrip g;
            g.ref = id;
            g.param = name;
            g.kind = BlockParameter::Kind::Linear;
            g.world = p; // os itens estão sempre sobre o caminho
            g.dir = {std::cos(a), std::sin(a)};
            g.z = ref->zAt(g.world);
            out.push_back(g);
        };
        if (params->divide) {
            add(QStringLiteral("@APN"), params->count > 1 ? step : L);
        } else {
            if (params->count > 1)
                add(QStringLiteral("@APS"), step);
            add(QStringLiteral("@APN"), step * (params->count - 1) + step * 0.35);
        }
        return out;
    }
    if (!ref || !ref->block || !ref->block->isDynamic() || ref->space != m_doc->editSpace())
        return out;
    const Affine t = ref->transform();
    for (const BlockParameter& p : ref->block->parameters) {
        // Só alças de parâmetros que têm ação (ou visibilidade/espelho, que agem sozinhos).
        bool used = p.kind == BlockParameter::Kind::Visibility;
        for (const BlockAction& a : ref->block->actions)
            used = used || a.parameter.compare(p.name, Qt::CaseInsensitive) == 0;
        if (!used)
            continue;
        DynGrip g;
        g.ref = id;
        g.param = p.name;
        g.kind = p.kind;
        g.world = t.apply(dynGripPoint(p, ref->value(p)));
        g.z = ref->zAt(g.world);
        out.push_back(g);
    }
    return out;
}

std::vector<DrawingView::ObjGrip> DrawingView::objectGrips() const
{
    std::vector<ObjGrip> out;
    if (m_tools->isActive() || m_doc->selection().empty() || !appOptions().showGrips
        || int(m_doc->selection().size()) > appOptions().gripLimit)
        return out;
    // Bloco dinâmico sozinho: só as alças dele (e a do ponto de inserção).
    for (quint64 id : m_doc->selection()) {
        const EntityPtr e = m_doc->entity(id);
        if (!e || e->space != m_doc->editSpace() || isPathArray(*e)) // matriz no caminho: só as setinhas
            continue;
        std::vector<WorldPoint> pts;
        e->grips(pts);
        const auto* pl = e->type() == EntityType::Polyline ? static_cast<const PolylineEntity*>(e.get()) : nullptr;
        std::vector<Entity::GripShape> shapes;
        e->gripShapes(shapes);
        for (size_t i = 0; i < pts.size(); ++i) {
            ObjGrip g{id, int(i), pts[i]};
            g.z = e->zAt(pts[i]);
            if (i < shapes.size() && shapes[i].shape > 0) {
                g.shape = shapes[i].shape;
                const WorldPoint d = shapes[i].dir;
                const double dl = std::max(1e-12, std::hypot(d.x, d.y));
                const QPointF sd = worldToScreenZ(pts[i] + d * (1.0 / dl / std::max(m_pixelsPerMeter, 1e-12) * 10), g.z) - worldToScreenZ(pts[i], g.z);
                g.dirAngle = std::atan2(sd.y(), sd.x());
            }
            if (pl) {
                const int n = int(pl->points.size());
                if (int(i) < n) {
                    g.vertex = int(i);
                } else {
                    g.segment = int(i) - n;
                    // Direção do trecho no meio (tangente, se for arco), já na tela.
                    WorldPoint c;
                    double r = 0, a0 = 0, sw = 0;
                    WorldPoint d = pl->segmentEnd(size_t(g.segment)) - pl->segmentStart(size_t(g.segment));
                    if (pl->segmentArc(size_t(g.segment), c, r, a0, sw)) {
                        const double t = a0 + sw / 2;
                        d = {-std::sin(t), std::cos(t)};
                    }
                    const QPointF sd = worldToScreen(pts[i] + d * (1.0 / std::max(1e-9, std::hypot(d.x, d.y)) / m_pixelsPerMeter * 10))
                                       - worldToScreen(pts[i]);
                    g.dirAngle = std::atan2(sd.y(), sd.x());
                }
            }
            out.push_back(g);
        }
    }
    return out;
}

std::optional<DrawingView::ObjGrip> DrawingView::gripUnderMouse() const
{
    std::optional<ObjGrip> best;
    double bestD = std::max(8.0, appOptions().gripSize * 1.6);
    for (const ObjGrip& g : objectGrips()) {
        const QPointF s = worldToScreenZ(g.world, g.z);
        const double d = std::hypot(s.x() - m_mouse.x(), s.y() - m_mouse.y());
        if (d <= bestD) {
            bestD = d;
            best = g;
        }
    }
    return best;
}

void DrawingView::startHotGrip(ObjGrip g, int mode)
{
    hideGripMenu();
    g.mode = mode;
    m_hotGrip = g;
    m_hiddenEntity = g.id;
    emit message(mode == 1   ? tr("** ADD VERTEX ** Specify new vertex point (Esc to cancel):")
                 : mode == 2 ? tr("** CONVERT TO ARC ** Specify arc midpoint (Esc to cancel):")
                             : tr("** STRETCH ** Specify stretch point (Esc to cancel):"));
    updateCursorPoint();
    update();
}

void DrawingView::hideGripMenu()
{
    if (m_gripMenu)
        m_gripMenu->hide();
    m_gripMenuFor.reset();
}

void DrawingView::showGripMenu()
{
    if (m_hotGrip || m_tools->isActive() || m_gripDrag)
        return;
    const std::optional<ObjGrip> g = gripUnderMouse();
    if (!g || (g->vertex < 0 && g->segment < 0))
        return;
    const auto pl = std::dynamic_pointer_cast<const PolylineEntity>(m_doc->entity(g->id));
    if (!pl)
        return;
    delete m_gripMenu;
    auto* frame = new QFrame(this);
    frame->setObjectName(QStringLiteral("GripMenu"));
    Theme::setStyleSheet(frame, QStringLiteral(
        "#GripMenu { background: #1a2438; border: 1px solid #2bc46a; border-radius: 6px; }"
        "#GripMenu QPushButton { text-align: left; padding: 4px 12px; border: none; color: #e6edf7; background: transparent; }"
        "#GripMenu QPushButton:hover { background: #2bc46a; border-radius: 4px; }"));
    auto* layout = new QVBoxLayout(frame);
    layout->setContentsMargins(4, 4, 4, 4);
    layout->setSpacing(1);
    auto add = [&](const QString& text, std::function<void()> f) {
        auto* b = new QPushButton(text, frame);
        b->setFocusPolicy(Qt::NoFocus);
        b->setCursor(Qt::PointingHandCursor);
        connect(b, &QPushButton::clicked, this, [this, f] { hideGripMenu(); f(); });
        layout->addWidget(b);
    };
    const ObjGrip grip = *g;
    if (grip.vertex >= 0) {
        add(tr("Stretch Vertex"), [this, grip] { startHotGrip(grip, 0); });
        add(tr("Add Vertex"), [this, grip] { startHotGrip(grip, 1); });
        if (pl->points.size() > 2)
            add(tr("Remove Vertex"), [this, grip] {
                const auto e = std::dynamic_pointer_cast<const PolylineEntity>(m_doc->entity(grip.id));
                if (!e)
                    return;
                auto copy = std::static_pointer_cast<PolylineEntity>(e->clone());
                if (copy->removeVertex(size_t(grip.vertex)))
                    m_doc->replaceEntities({{grip.id, copy}}, tr("Remove Vertex"));
            });
    } else {
        add(tr("Stretch"), [this, grip] { startHotGrip(grip, 0); });
        add(tr("Add Vertex"), [this, grip] {
            ObjGrip gg = grip;
            gg.vertex = grip.segment;
            startHotGrip(gg, 1);
        });
        if (pl->bulge(size_t(grip.segment)) != 0.0)
            add(tr("Convert to Line"), [this, grip] {
                const auto e = std::dynamic_pointer_cast<const PolylineEntity>(m_doc->entity(grip.id));
                if (!e)
                    return;
                auto copy = std::static_pointer_cast<PolylineEntity>(e->clone());
                copy->setBulge(size_t(grip.segment), 0.0);
                m_doc->replaceEntities({{grip.id, copy}}, tr("Convert to Line"));
            });
        else if (!pl->is3D()) // 3D Polyline: só trechos retos (como no AutoCAD)
            add(tr("Convert to Arc"), [this, grip] { startHotGrip(grip, 2); });
    }
    frame->adjustSize();
    const QPointF s = worldToScreenZ(grip.world, grip.z);
    QPoint at(int(s.x()) + 12, int(s.y()) + 12);
    at.setX(std::min(at.x(), width() - frame->width() - 4));
    at.setY(std::min(at.y(), height() - frame->height() - 4));
    frame->move(at);
    frame->show();
    frame->raise();
    m_gripMenu = frame;
    m_gripMenuFor = grip;
}

EntityPtr DrawingView::hotGripPreview(const WorldPoint& cursor) const
{
    if (!m_hotGrip)
        return nullptr;
    const EntityPtr e = m_doc->entity(m_hotGrip->id);
    if (!e)
        return nullptr;
    auto copy = e->clone();
    if (m_hotGrip->mode == 1 || m_hotGrip->mode == 2) {
        auto* pl = dynamic_cast<PolylineEntity*>(copy.get());
        if (!pl)
            return nullptr;
        if (m_hotGrip->mode == 1)
            pl->insertVertex(size_t(m_hotGrip->vertex), cursor);
        else
            pl->setSegmentThrough(size_t(m_hotGrip->segment), cursor);
        return copy;
    }
    return copy->moveGrip(m_hotGrip->index, cursor) ? copy : nullptr;
}

void DrawingView::setConstraintBars(const std::vector<quint64>& ids, int mode)
{
    if (mode == 2 || mode == 3) {
        m_barsAll = mode == 2;
        m_barsShown.clear();
        m_barsHidden.clear();
    }
    for (quint64 id : ids) {
        m_barsShown.erase(id);
        m_barsHidden.erase(id);
        if (mode == 0)
            m_barsShown.insert(id);
        else if (mode == 1)
            m_barsHidden.insert(id);
    }
    update();
}

int DrawingView::constraintAt(const QPointF& screen) const
{
    for (auto it = m_constraintHits.rbegin(); it != m_constraintHits.rend(); ++it)
        if (it->first.contains(screen))
            return it->second;
    return -1;
}

void DrawingView::drawConstraints(QPainter& painter) const
{
    m_constraintHits.clear();
    const auto& list = m_doc->constraints();
    if (list.empty())
        return;
    if (m_selConstraint >= int(list.size()))
        const_cast<DrawingView*>(this)->m_selConstraint = -1;
    const bool paper = inPaper();
    auto get = [this, paper](quint64 id) -> EntityPtr {
        const EntityPtr e = m_doc->entity(id);
        if (!e || (e->space != 0) != paper || !m_doc->isVisible(*e))
            return nullptr;
        return e;
    };
    painter.save();
    // Objetos da restrição marcada: realce tracejado.
    if (m_selConstraint >= 0) {
        painter.setPen(QPen(QColor(255, 200, 60), 2.0, Qt::DashLine));
        for (quint64 id : gc::entityIds(list[size_t(m_selConstraint)]))
            if (const EntityPtr e = get(id)) {
                std::vector<Segment> segs;
                e->segments(segs, m_pixelsPerMeter);
                for (const Segment& s : segs)
                    painter.drawLine(worldToScreen(s.a), worldToScreen(s.b));
            }
    }
    // Cotas paramétricas: linhas azuis claras, texto com cadeado.
    if (m_dynConstraints) {
        const QColor color(110, 190, 255);
        QFont f = painter.font();
        f.setPixelSize(12);
        painter.setFont(f);
        const QFontMetricsF fm(f);
        for (const gc::DimGraphic& g : gc::dimGraphics(list, get, m_pixelsPerMeter, 4)) {
            const bool sel = g.constraint == m_selConstraint;
            painter.setPen(QPen(sel ? QColor(255, 200, 60) : color, 1.0));
            for (const auto& [a, b] : g.lines)
                painter.drawLine(worldToScreen(a), worldToScreen(b));
            painter.setBrush(sel ? QColor(255, 200, 60) : color);
            for (const auto& [tip, ang] : g.arrows) {
                const QPointF t = worldToScreen(tip);
                const QPointF d = worldToScreen({tip.x + std::cos(ang), tip.y + std::sin(ang)}) - t;
                const double l = std::hypot(d.x(), d.y());
                if (l < 1e-9)
                    continue;
                const QPointF u = d / l, n(-u.y(), u.x());
                painter.drawPolygon(QPolygonF{t, t - u * 9 + n * 3, t - u * 9 - n * 3});
            }
            const QPointF c = worldToScreen(g.textPos);
            const QPointF dir = worldToScreen({g.textPos.x + std::cos(g.textAngle), g.textPos.y + std::sin(g.textAngle)}) - c;
            double deg = std::atan2(dir.y(), dir.x()) * 180.0 / kPi;
            if (deg > 90) deg -= 180;
            if (deg < -90) deg += 180;
            const double w = fm.horizontalAdvance(g.text) + 18, h = fm.height() + 2;
            painter.save();
            painter.translate(c);
            painter.rotate(deg);
            const QRectF box(-w / 2, -h - 2, w, h);
            painter.setPen(Qt::NoPen);
            painter.setBrush(QColor(28, 32, 40, 220));
            painter.drawRect(box);
            // Cadeado.
            painter.setPen(QPen(sel ? QColor(255, 200, 60) : color, 1.2));
            painter.setBrush(Qt::NoBrush);
            const QPointF lk(box.left() + 8, box.center().y() + 1);
            painter.drawRect(QRectF(lk.x() - 4, lk.y() - 1, 8, 6));
            painter.drawArc(QRectF(lk.x() - 3, lk.y() - 6, 6, 8), 0, 180 * 16);
            painter.setPen(sel ? QColor(255, 200, 60) : QColor(225, 235, 245));
            painter.drawText(box.adjusted(16, 0, 0, 0), Qt::AlignVCenter | Qt::AlignLeft, g.text);
            painter.restore();
            // Área de clique (sem rotação: a caixa que envolve).
            const double r = std::max(w, h) / 2;
            m_constraintHits.push_back({QRectF(c.x() - r, c.y() - r, 2 * r, 2 * r), g.constraint});
        }
    }
    // Barras de restrição: ícones juntos perto de cada objeto.
    std::map<quint64, std::vector<gc::Badge>> perEntity;
    for (const gc::Badge& b : gc::badges(list, get)) {
        const bool shown = m_barsShown.count(b.entity) || (m_barsAll && !m_barsHidden.count(b.entity));
        if (shown)
            perEntity[b.entity].push_back(b);
    }
    auto icon = [&](const QRectF& r, gc::Kind kind, bool sel) {
        painter.setPen(QPen(sel ? QColor(255, 200, 60) : QColor(120, 130, 145), 1.0));
        painter.setBrush(QColor(50, 56, 66, 235));
        painter.drawRoundedRect(r, 2, 2);
        painter.setPen(QPen(sel ? QColor(255, 200, 60) : QColor(235, 240, 248), 1.4));
        painter.setBrush(Qt::NoBrush);
        const QPointF c = r.center();
        switch (kind) {
        case gc::Kind::Horizontal:
            painter.drawLine(c + QPointF(-5, 0), c + QPointF(5, 0));
            break;
        case gc::Kind::Vertical:
            painter.drawLine(c + QPointF(0, -5), c + QPointF(0, 5));
            break;
        case gc::Kind::Parallel:
            painter.drawLine(c + QPointF(-5, 4), c + QPointF(-1, -4));
            painter.drawLine(c + QPointF(1, 4), c + QPointF(5, -4));
            break;
        case gc::Kind::Perpendicular:
            painter.drawLine(c + QPointF(-5, 4), c + QPointF(5, 4));
            painter.drawLine(c + QPointF(0, 4), c + QPointF(0, -5));
            break;
        case gc::Kind::Tangent:
            painter.drawEllipse(c + QPointF(0, 1.5), 3.5, 3.5);
            painter.drawLine(c + QPointF(-5, -3), c + QPointF(5, -3));
            break;
        case gc::Kind::Concentric:
            painter.drawEllipse(c, 5.0, 5.0);
            painter.drawEllipse(c, 2.0, 2.0);
            break;
        case gc::Kind::Collinear:
            painter.drawLine(c + QPointF(-5, 4), c + QPointF(5, -4));
            painter.setBrush(QColor(235, 240, 248));
            painter.drawEllipse(c + QPointF(-3, 2.4), 1.3, 1.3);
            painter.drawEllipse(c + QPointF(3, -2.4), 1.3, 1.3);
            break;
        case gc::Kind::Equal:
            painter.drawLine(c + QPointF(-5, -2), c + QPointF(5, -2));
            painter.drawLine(c + QPointF(-5, 2), c + QPointF(5, 2));
            break;
        case gc::Kind::Symmetric:
            painter.drawLine(c + QPointF(0, -6), c + QPointF(0, 6));
            painter.drawLine(c + QPointF(-5, -3), c + QPointF(-2, 0));
            painter.drawLine(c + QPointF(-2, 0), c + QPointF(-5, 3));
            painter.drawLine(c + QPointF(5, -3), c + QPointF(2, 0));
            painter.drawLine(c + QPointF(2, 0), c + QPointF(5, 3));
            break;
        case gc::Kind::Fix:
            painter.drawRect(QRectF(c.x() - 4, c.y() - 1, 8, 6));
            painter.drawArc(QRectF(c.x() - 3, c.y() - 6, 6, 8), 0, 180 * 16);
            break;
        default:
            painter.setBrush(QColor(235, 240, 248));
            painter.drawRect(QRectF(c.x() - 2.5, c.y() - 2.5, 5, 5));
            break;
        }
    };
    for (const auto& [id, list2] : perEntity) {
        // Coincidentes: só o quadradinho no ponto (como no CAD); as outras numa barra.
        std::vector<const gc::Badge*> bar;
        WorldPoint anchor{0, 0};
        int n = 0;
        for (const gc::Badge& b : list2) {
            if (b.kind == gc::Kind::Coincident) {
                const QPointF p = worldToScreen(b.anchor);
                const bool sel = b.constraint == m_selConstraint;
                painter.setPen(Qt::NoPen);
                painter.setBrush(sel ? QColor(255, 200, 60) : QColor(70, 140, 255));
                const QRectF r(p.x() - 3, p.y() - 3, 6, 6);
                painter.drawRect(r);
                m_constraintHits.push_back({r.adjusted(-3, -3, 3, 3), b.constraint});
                continue;
            }
            bar.push_back(&b);
            anchor = anchor + b.anchor;
            ++n;
        }
        if (bar.empty())
            continue;
        const QPointF base = worldToScreen(bar.front()->anchor) + QPointF(8, 10);
        for (size_t k = 0; k < bar.size(); ++k) {
            const QRectF r(base.x() + double(k) * 18.0, base.y(), 16, 16);
            const bool sel = bar[k]->constraint == m_selConstraint;
            icon(r, bar[k]->kind, sel);
            m_constraintHits.push_back({r, bar[k]->constraint});
        }
    }
    painter.restore();
}

void DrawingView::drawDynGrips(QPainter& painter) const
{
    // Alças comuns: quadradinhos azuis; a "quente" em vermelho.
    {
        const auto grips = objectGrips();
        painter.save();
        painter.setPen(QPen(QColor(10, 40, 90), 1.0));
        for (const ObjGrip& g : grips) {
            const QPointF c = worldToScreenZ(g.world, g.z);
            const bool hot = m_hotGrip && m_hotGrip->id == g.id && m_hotGrip->index == g.index;
            const bool hover = std::hypot(c.x() - m_mouse.x(), c.y() - m_mouse.y()) <= 8.0;
            painter.setBrush(hot ? QColor(230, 60, 50) : hover ? QColor(240, 120, 110) : QColor(60, 130, 240));
            if (g.shape > 0) {
                // Alças com função própria (bueiro): seta = esticar, seta dupla = mover ao longo, círculo = girar.
                painter.save();
                painter.setRenderHint(QPainter::Antialiasing, true);
                painter.translate(c);
                painter.rotate(g.dirAngle * 180.0 / kPi);
                const double s = appOptions().gripSize * 1.3;
                if (g.shape == 1) {
                    painter.drawPolygon(QPolygonF{QPointF(s * 1.2, 0), QPointF(-s * 0.6, -s * 0.9), QPointF(-s * 0.6, s * 0.9)});
                } else if (g.shape == 2) {
                    painter.drawPolygon(QPolygonF{QPointF(s * 1.5, 0), QPointF(s * 0.4, -s * 0.85), QPointF(s * 0.4, -s * 0.3),
                                                  QPointF(-s * 0.4, -s * 0.3), QPointF(-s * 0.4, -s * 0.85), QPointF(-s * 1.5, 0),
                                                  QPointF(-s * 0.4, s * 0.85), QPointF(-s * 0.4, s * 0.3), QPointF(s * 0.4, s * 0.3),
                                                  QPointF(s * 0.4, s * 0.85)});
                } else {
                    painter.drawEllipse(QPointF(0, 0), s * 0.75, s * 0.75);
                    QPen arc = painter.pen();
                    arc.setWidthF(1.6);
                    painter.setPen(arc);
                    painter.setBrush(Qt::NoBrush);
                    painter.drawArc(QRectF(-s * 1.35, -s * 1.35, s * 2.7, s * 2.7), 20 * 16, 140 * 16);
                    painter.drawArc(QRectF(-s * 1.35, -s * 1.35, s * 2.7, s * 2.7), 200 * 16, 140 * 16);
                }
                painter.restore();
            } else if (g.segment >= 0) {
                // Meio de trecho de polilinha: retângulo deitado na direção do trecho.
                painter.save();
                painter.translate(c);
                painter.rotate(g.dirAngle * 180.0 / kPi);
                const double g = appOptions().gripSize;
                painter.drawRect(QRectF(-g * 1.5, -g * 0.65, g * 3.0, g * 1.3));
                painter.restore();
            } else {
                const double g = appOptions().gripSize * 0.9;
                painter.drawRect(QRectF(c.x() - g, c.y() - g, 2 * g, 2 * g));
            }
        }
        if (m_hotGrip) {
            painter.setPen(QPen(QColor(230, 60, 50), 1.0, Qt::DashLine));
            painter.drawLine(worldToScreenZ(m_hotGrip->world, m_hotGrip->z), worldToScreen(m_cursorPoint));
        }
        painter.restore();
    }
    const auto grips = dynGrips();
    if (grips.empty())
        return;
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);
    const QColor fill(40, 200, 230), edge(10, 60, 90);
    painter.setPen(QPen(edge, 1.0));
    painter.setBrush(fill);
    for (const DynGrip& g : grips) {
        const QPointF c = worldToScreenZ(g.world, g.z);
        const double r = 6.0;
        QPolygonF shape;
        switch (g.kind) {
        case BlockParameter::Kind::Linear: // seta (na direção dela, já na tela)
        case BlockParameter::Kind::Polar: {
            const QPointF tip = worldToScreenZ(g.world + g.dir * (10.0 / std::max(m_pixelsPerMeter, 1e-12)), g.z);
            QPointF u(tip.x() - c.x(), tip.y() - c.y());
            const double len = std::hypot(u.x(), u.y());
            u = len > 1e-9 ? u / len : QPointF(1.0, 0.0);
            const QPointF v(-u.y(), u.x());
            shape << c + u * r << c - u * (r * 0.7) - v * r << c - u * (r * 0.7) + v * r;
            break;
        }
        case BlockParameter::Kind::Flip: // seta de espelhar
            shape << QPointF(c.x(), c.y() - r) << QPointF(c.x() + r, c.y() + r * 0.6) << QPointF(c.x() - r, c.y() + r * 0.6);
            break;
        case BlockParameter::Kind::Visibility: // seta para baixo (lista)
            shape << QPointF(c.x() - r, c.y() - r * 0.5) << QPointF(c.x() + r, c.y() - r * 0.5) << QPointF(c.x(), c.y() + r * 0.8);
            break;
        case BlockParameter::Kind::Rotation:
            painter.drawEllipse(c, r, r);
            continue;
        default: // ponto e XY: quadrado
            shape << QPointF(c.x() - r * 0.8, c.y() - r * 0.8) << QPointF(c.x() + r * 0.8, c.y() - r * 0.8)
                  << QPointF(c.x() + r * 0.8, c.y() + r * 0.8) << QPointF(c.x() - r * 0.8, c.y() + r * 0.8);
            break;
        }
        painter.drawPolygon(shape);
    }
    if (m_gripDrag) {
        painter.setPen(QPen(fill, 1.0, Qt::DashLine));
        painter.drawLine(worldToScreenZ(m_gripDrag->world, m_gripDrag->z), worldToScreen(m_cursorPoint));
    }
    painter.restore();
}

bool DrawingView::dynGripPress(QMouseEvent* event)
{
    if (m_gripDrag) {
        updateCursorPoint();
        finishDynGripDrag(m_cursorPoint);
        return true;
    }
    for (const DynGrip& g : dynGrips()) {
        const QPointF s = worldToScreenZ(g.world, g.z);
        if (std::hypot(s.x() - m_mouse.x(), s.y() - m_mouse.y()) > 9.0)
            continue;
        if (g.param.startsWith(QLatin1Char('@'))) { // setinha da matriz no caminho
            m_gripDrag = g;
            m_hiddenEntity = g.ref;
            emit message(g.param == QLatin1String("@APS")
                             ? tr("Drag along the path to change the distance between items (or type it in Properties > Array).")
                             : tr("Drag along the path to change the number of items (or type it in Properties > Array)."));
            return true;
        }
        const auto ref = std::dynamic_pointer_cast<const BlockReference>(m_doc->entity(g.ref));
        const BlockParameter* p = ref && ref->block ? ref->block->parameter(g.param) : nullptr;
        if (!p)
            return false;
        if (g.kind == BlockParameter::Kind::Flip || g.kind == BlockParameter::Kind::Visibility) {
            DynValue v = ref->value(*p);
            if (g.kind == BlockParameter::Kind::Flip) {
                v.a = v.a != 0.0 ? 0.0 : 1.0;
            } else {
                QMenu menu(this);
                for (const QString& st : p->states) {
                    QAction* a = menu.addAction(st);
                    a->setCheckable(true);
                    a->setChecked(st.compare(v.state, Qt::CaseInsensitive) == 0);
                }
                QAction* chosen = menu.exec(event->globalPosition().toPoint());
                if (!chosen)
                    return true;
                v.state = chosen->text();
            }
            auto copy = std::static_pointer_cast<BlockReference>(ref->clone());
            copy->setValue(*p, v);
            m_doc->replaceEntities({{g.ref, copy}}, tr("Change block parameter"));
            return true;
        }
        m_gripDrag = g;
        m_hiddenEntity = g.ref;
        emit message(tr("Stretch the grip and click (or type the value in Properties > Custom)."));
        return true;
    }
    return false;
}

EntityPtr DrawingView::dynGripDragged(const WorldPoint& cursor) const
{
    if (!m_gripDrag)
        return nullptr;
    const auto ref = std::dynamic_pointer_cast<const BlockReference>(m_doc->entity(m_gripDrag->ref));
    if (ref && m_gripDrag->param.startsWith(QLatin1Char('@'))) {
        std::optional<PathArrayParams> params = PathArrayParams::parse(ref->xinfo);
        const EntityPtr pathEntity = params ? findArrayPath(*m_doc, params->key, ref->space) : nullptr;
        if (!pathEntity)
            return nullptr;
        const PathSamples path = samplePath(*pathEntity);
        const double L = path.length();
        const double s = path.project(cursor);
        if (m_gripDrag->param == QLatin1String("@APS")) {
            params->spacing = std::max(s, L * 1e-6);
        } else if (params->divide) {
            const double d = std::max(s, L * 1e-6);
            params->count = int(std::lround(L / d)) + (path.closed() ? 0 : 1);
        } else {
            params->count = int(std::floor(s / std::max(params->spacing, 1e-12) - 0.35 + 0.5)) + 1;
        }
        params->count = std::clamp(params->count, 1, 10000);
        return rebuiltPathArray(*m_doc, *ref, *params);
    }
    const BlockParameter* p = ref && ref->block ? ref->block->parameter(m_gripDrag->param) : nullptr;
    Affine inv;
    if (!p || !invert(ref->transform(), inv))
        return nullptr;
    const DynValue v = dynValueFromPoint(*p, inv.apply(cursor), ref->value(*p));
    auto copy = std::static_pointer_cast<BlockReference>(ref->clone());
    copy->setValue(*p, v);
    return copy;
}

void DrawingView::finishDynGripDrag(const WorldPoint& cursor)
{
    const EntityPtr result = dynGripDragged(cursor);
    const quint64 id = m_gripDrag ? m_gripDrag->ref : 0;
    const bool array = m_gripDrag && m_gripDrag->param.startsWith(QLatin1Char('@'));
    m_gripDrag.reset();
    m_hiddenEntity = 0;
    if (result && id && array) {
        // Só os parâmetros mudam; os itens são refeitos a partir do caminho.
        const auto ref = std::static_pointer_cast<BlockReference>(result->clone());
        if (const auto cur = std::dynamic_pointer_cast<const BlockReference>(m_doc->entity(id)))
            ref->block = cur->block;
        m_doc->replaceEntities({{id, ref}}, tr("Edit array"));
    } else if (result && id) {
        m_doc->replaceEntities({{id, result}}, tr("Change block parameter"));
    }
    update();
}

// Entrada dinâmica: o pedido do comando e as medidas ao lado do cursor.
void DrawingView::drawDynamicInput(QPainter& painter) const
{
    const QPointF c = worldToScreen(m_cursorPoint);
    QStringList lines;
    if (m_tools->isActive() && !m_dynPrompt.isEmpty())
        lines << m_dynPrompt;
    if (const std::optional<WorldPoint> ref = m_tools->referencePoint(); ref && m_tools->wantsPoint()) {
        const double ang = std::atan2(m_cursorPoint.y - ref->y, m_cursorPoint.x - ref->x) * 180 / kPi;
        lines << tr("Distance: %1   Angle: %2°").arg(QLocale().toString(distance(*ref, m_cursorPoint), 'f', 3),
                                                     QLocale().toString(ang < 0 ? ang + 360 : ang, 'f', 1));
    } else if (m_tools->wantsPoint() || !m_tools->isActive()) {
        lines << QStringLiteral("E %1   N %2").arg(QLocale().toString(m_cursorPoint.x, 'f', 3), QLocale().toString(m_cursorPoint.y, 'f', 3));
    }
    if (lines.isEmpty())
        return;
    const QFontMetrics fm = painter.fontMetrics();
    int w = 0;
    for (const QString& l : lines)
        w = std::max(w, fm.horizontalAdvance(l));
    const QRectF r(c + QPointF(20, 18), QSizeF(w + 14, lines.size() * (fm.height() + 2) + 6));
    painter.setPen(QColor(59, 130, 246));
    painter.setBrush(QColor(28, 32, 38, 235));
    painter.drawRoundedRect(r, 4, 4);
    painter.setPen(QColor(226, 232, 240));
    for (int i = 0; i < lines.size(); ++i)
        painter.drawText(QPointF(r.left() + 7, r.top() + 3 + fm.ascent() + i * (fm.height() + 2)), lines[i]);
}

// ---------------------------------------------------------------- Ciclo de seleção

void DrawingView::hideCycleList()
{
    if (m_cycleList) {
        m_cycleList->deleteLater();
        m_cycleList = nullptr;
    }
    if (m_cycleHighlight) {
        m_cycleHighlight = 0;
        update();
    }
}

void DrawingView::showCycleList(const QPointF& screen, const std::vector<quint64>& ids, bool remove)
{
    hideCycleList();
    // Filha da janela (fica por cima da linha de comando flutuante).
    auto* frame = new QFrame(window());
    frame->setObjectName(QStringLiteral("CycleList"));
    Theme::setStyleSheet(frame, QStringLiteral(
        "#CycleList { background: #1a2438; border: 1px solid #2bc46a; border-radius: 6px; }"
        "#CycleList QLabel { color: #e6edf7; font-weight: 600; padding: 2px 4px; }"
        "#CycleList QListWidget { background: transparent; border: none; color: #e6edf7; outline: none; }"
        "#CycleList QListWidget::item { padding: 3px 6px; border-radius: 4px; }"
        "#CycleList QListWidget::item:hover, #CycleList QListWidget::item:selected { background: #2bc46a; color: white; }"
        "#CycleList QPushButton { border: none; color: #cbd5e1; background: transparent; padding: 0 4px; }"
        "#CycleList QPushButton:hover { color: white; background: #b91c1c; border-radius: 3px; }"));
    auto* layout = new QVBoxLayout(frame);
    layout->setContentsMargins(6, 4, 6, 6);
    layout->setSpacing(2);
    auto* head = new QHBoxLayout;
    head->addWidget(new QLabel(tr("Selection"), frame));
    head->addStretch(1);
    auto* close = new QPushButton(QStringLiteral("✕"), frame);
    close->setFocusPolicy(Qt::NoFocus);
    close->setCursor(Qt::PointingHandCursor);
    connect(close, &QPushButton::clicked, this, [this] { hideCycleList(); });
    head->addWidget(close);
    layout->addLayout(head);
    auto* list = new QListWidget(frame);
    list->setMouseTracking(true);
    list->setFocusPolicy(Qt::NoFocus);
    list->setIconSize(QSize(12, 12));
    list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    int widest = 160;
    const QFontMetrics fm(list->font());
    for (const quint64 id : ids) {
        const EntityPtr e = m_doc->entity(id);
        if (!e)
            continue;
        // Cor: a do objeto, ou a do layer quando é ByLayer.
        QColor c = e->props.color.toQColor();
        QString colorText = e->props.color.displayName();
        if (e->props.color == Color::byLayer() || e->props.color == Color::byBlock()) {
            if (const Layer* l = m_doc->layer(e->props.layer))
                c = l->color.toQColor();
        }
        QPixmap swatch(12, 12);
        swatch.fill(c.isValid() ? c : QColor(Qt::white));
        const QString text = e->typeName() + QStringLiteral("   ·   ") + e->props.layer + QStringLiteral("   ·   ") + colorText;
        auto* item = new QListWidgetItem(QIcon(swatch), text, list);
        item->setData(Qt::UserRole, QVariant::fromValue<quint64>(id));
        widest = std::max(widest, fm.horizontalAdvance(text) + 50);
    }
    // Passar o mouse destaca o objeto no desenho; clicar seleciona.
    connect(list, &QListWidget::itemEntered, this, [this](QListWidgetItem* item) {
        m_cycleHighlight = item->data(Qt::UserRole).value<quint64>();
        update();
    });
    connect(list, &QListWidget::itemClicked, this, [this, remove](QListWidgetItem* item) {
        const quint64 id = item->data(Qt::UserRole).value<quint64>();
        hideCycleList();
        m_doc->select({id}, remove);
        setFocus();
    });
    layout->addWidget(list);
    const int rowH = std::max(20, list->sizeHintForRow(0));
    list->setFixedHeight(std::min(10, list->count()) * rowH + 4);
    frame->setFixedWidth(std::min(widest + 16, std::max(200, width() - 8)));
    frame->adjustSize();
    QPoint at(int(screen.x()) + 16, int(screen.y()) + 16);
    if (at.y() + frame->height() > height() - 4) // perto de baixo: abre para cima do cursor
        at.setY(int(screen.y()) - 16 - frame->height());
    at.setX(std::max(4, std::min(at.x(), width() - frame->width() - 4)));
    at.setY(std::max(4, at.y()));
    frame->move(mapTo(window(), at));
    frame->show();
    frame->raise();
    m_cycleList = frame;
}

// Arrastar do DesignCenter: só a lista dele (objectName), nada de fora.
static bool fromDesignCenter(const QDropEvent* event)
{
    const QObject* src = event->source();
    return src && (src->objectName() == QLatin1String("DesignCenterContent")
                   || (src->parent() && src->parent()->objectName() == QLatin1String("DesignCenterContent")));
}

void DrawingView::dragEnterEvent(QDragEnterEvent* event)
{
    if (fromDesignCenter(event))
        event->acceptProposedAction();
    else
        event->ignore();
}

void DrawingView::dragMoveEvent(QDragMoveEvent* event)
{
    if (fromDesignCenter(event))
        event->acceptProposedAction();
    else
        event->ignore();
}

void DrawingView::dropEvent(QDropEvent* event)
{
    if (!fromDesignCenter(event))
        return event->ignore();
    event->acceptProposedAction();
    emit activated();
    emit designCenterDropped(screenToWorld(event->position()));
}

void DrawingView::regen()
{
    makeCurrent();
    m_textures.clear();
    m_imageDetail->clear();
    doneCurrent();
    m_dragging = m_windowPending = m_panning = false;
    m_lasso.clear();
    update();
}

void DrawingView::setVertexMarker(std::optional<WorldPoint> at)
{
    m_vertexMarker = at;
    update();
}

void DrawingView::drawVertexMarker(QPainter& painter) const
{
    if (!m_vertexMarker)
        return;
    const QPointF c = worldToScreen(*m_vertexMarker);
    // Só um X pequeno na cor 7 (branco no fundo escuro), como no AutoCAD.
    const double r = 4.0;
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setPen(QPen(Qt::white, 1.4));
    painter.drawLine(c + QPointF(-r, -r), c + QPointF(r, r));
    painter.drawLine(c + QPointF(-r, r), c + QPointF(r, -r));
    painter.restore();
}

void DrawingView::cancelPointerState()
{
    if (!m_dragging && !m_windowPending && !m_panning)
        return;
    m_dragging = m_windowPending = m_panning = false;
    m_lasso.clear();
    update();
}

// ---------------------------------------------------------------- mapa de fundo (GEOMAP)

void DrawingView::drawBaseMap()
{
    geo::CoordSystem cs;
    if (m_doc->geoMap() == 0 || !geo::CoordSystem::fromKey(m_doc->coordSystem(), cs) || !m_imageProgram
        || !m_imageProgram->isLinked() || width() <= 0 || height() <= 0)
        return;
    // Desenho (N/E do sistema) <-> lat/long WGS84 dos tiles.
    auto toLatLon = [&](const WorldPoint& p, double& lat, double& lon) {
        geo::toGeographic(cs, p, lat, lon);
        if (cs.datum != geo::Datum::Wgs84 && cs.datum != geo::Datum::Sirgas2000)
            geo::convertDatum(cs.datum, geo::Datum::Wgs84, lat, lon);
    };
    auto fromLatLon = [&](double lat, double lon) {
        if (cs.datum != geo::Datum::Wgs84 && cs.datum != geo::Datum::Sirgas2000)
            geo::convertDatum(geo::Datum::Wgs84, cs.datum, lat, lon);
        return geo::fromGeographic(cs, lat, lon);
    };
    // Área da tela em lat/long (cantos e meio das bordas: a vista pode estar girada).
    double latMin = 90, latMax = -90, lonMin = 180, lonMax = -180;
    for (int i = 0; i <= 2; ++i)
        for (int j = 0; j <= 2; ++j) {
            double lat = 0, lon = 0;
            toLatLon(screenToWorld(QPointF(width() * i / 2.0, height() * j / 2.0)), lat, lon);
            if (!std::isfinite(lat) || !std::isfinite(lon))
                return;
            latMin = std::min(latMin, lat);
            latMax = std::max(latMax, lat);
            lonMin = std::min(lonMin, lon);
            lonMax = std::max(lonMax, lon);
        }
    if (latMax < -85.0 || latMin > 85.0 || lonMax - lonMin > 360.0)
        return;
    const MapSource& source = m_tileStore->source();
    // Zoom do tile: um pixel do tile perto de um pixel da tela.
    const double dpr = std::max(devicePixelRatioF(), 1.0);
    const double latMid = (latMin + latMax) / 2.0 * 3.14159265358979323846 / 180.0;
    int z = int(std::lround(std::log2(156543.03392 * std::cos(latMid) * m_pixelsPerMeter * dpr)));
    z = std::clamp(z, 0, source.maxZoom);
    double x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    for (;;) {
        maptiles::latLonToTile(z, latMax, lonMin, x0, y0);
        maptiles::latLonToTile(z, latMin, lonMax, x1, y1);
        if ((std::floor(x1) - std::floor(x0) + 1) * (std::floor(y1) - std::floor(y0) + 1) <= 96 || z == 0)
            break;
        --z; // vista muito grande: menos tiles, mais borrados (a política do OSM pede pouco tráfego)
    }
    const int n = 1 << z;
    const int tx0 = std::max(0, int(std::floor(x0))), tx1 = std::min(n - 1, int(std::floor(x1)));
    const int ty0 = std::max(0, int(std::floor(y0))), ty1 = std::min(n - 1, int(std::floor(y1)));
    m_tileStore->dropQueued();

    m_imageProgram->bind();
    m_imageProgram->setUniformValue("uScale", QVector2D(float(2.0 * m_pixelsPerMeter / width()), float(2.0 * m_pixelsPerMeter / height())));
    m_imageProgram->setUniformValue("uTex", 0);
    m_imageProgram->setUniformValue("uOpacity", 1.0f);
    m_imageProgram->setUniformValue("uBrightness", 0.0f);
    m_imageProgram->setUniformValue("uContrast", 1.0f);
    QOpenGLVertexArrayObject::Binder binder(&m_imageVao);
    m_imageVbo.bind();
    std::set<qint64> used;
    constexpr int kGrid = 8; // cada tile em 8x8 pedaços: a projeção do desenho (UTM) não é a do mapa
    std::vector<float> data;
    // Do centro para fora: os tiles do meio da tela chegam primeiro.
    std::vector<std::pair<int, int>> order;
    for (int ty = ty0; ty <= ty1; ++ty)
        for (int tx = tx0; tx <= tx1; ++tx)
            order.push_back({tx, ty});
    const double cx = (x0 + x1) / 2.0, cy = (y0 + y1) / 2.0;
    std::sort(order.begin(), order.end(), [&](const auto& a, const auto& b) {
        return std::hypot(a.first + 0.5 - cx, a.second + 0.5 - cy) > std::hypot(b.first + 0.5 - cx, b.second + 0.5 - cy);
    });
    for (const auto& [tx, ty] : order) {
        // Tile ainda não chegou: usa um maior (de zoom menor) que já esteja guardado.
        const QImage* img = m_tileStore->tile({z, tx, ty});
        double u0 = 0, v0 = 0, span = 1;
        for (int up = 1; !img && up <= 6 && z - up >= 0; ++up) {
            img = m_tileStore->tile({z - up, tx >> up, ty >> up}, false);
            if (img) {
                span = 1.0 / double(1 << up);
                u0 = (tx & ((1 << up) - 1)) * span;
                v0 = (ty & ((1 << up) - 1)) * span;
            }
        }
        if (!img || img->isNull())
            continue;
        const qint64 key = img->cacheKey();
        used.insert(key);
        auto& tex = m_tileTextures[key];
        if (!tex) {
            tex = std::make_unique<QOpenGLTexture>(img->convertToFormat(QImage::Format_RGBA8888));
            tex->setMinificationFilter(QOpenGLTexture::LinearMipMapLinear);
            tex->setMagnificationFilter(QOpenGLTexture::Linear);
            tex->setWrapMode(QOpenGLTexture::ClampToEdge);
        }
        float px[kGrid + 1][kGrid + 1], py[kGrid + 1][kGrid + 1];
        bool ok = true;
        for (int i = 0; i <= kGrid && ok; ++i)
            for (int j = 0; j <= kGrid; ++j) {
                double lat = 0, lon = 0;
                maptiles::tileToLatLon(z, tx + double(i) / kGrid, ty + double(j) / kGrid, lat, lon);
                const WorldPoint w = fromLatLon(lat, lon);
                if (!std::isfinite(w.x) || !std::isfinite(w.y)) {
                    ok = false;
                    break;
                }
                project(w.x, w.y, 0.0, px[i][j], py[i][j]);
            }
        if (!ok)
            continue;
        data.clear();
        auto put = [&](int i, int j) {
            data.push_back(px[i][j]);
            data.push_back(py[i][j]);
            data.push_back(float(u0 + span * double(i) / kGrid));
            data.push_back(float(v0 + span * double(j) / kGrid));
        };
        for (int i = 0; i < kGrid; ++i)
            for (int j = 0; j < kGrid; ++j) {
                put(i, j), put(i + 1, j), put(i + 1, j + 1);
                put(i, j), put(i + 1, j + 1), put(i, j + 1);
            }
        tex->bind(0);
        m_imageVbo.allocate(data.data(), int(data.size() * sizeof(float)));
        glDrawArrays(GL_TRIANGLES, 0, GLsizei(data.size() / 4));
        tex->release(0);
        m_mapDrawn = true;
    }
    m_imageVbo.release();
    m_imageProgram->release();
    for (auto it = m_tileTextures.begin(); it != m_tileTextures.end();)
        it = used.count(it->first) ? std::next(it) : m_tileTextures.erase(it);
    if (!used.empty() || m_doc->geoMap())
        m_mapDrawn = true; // a atribuição aparece enquanto o mapa está ligado
}

void DrawingView::drawMapAttribution(QPainter& painter)
{
    // Obrigatória pela licença do OpenStreetMap (ODbL), sempre visível com o mapa.
    const QString text = m_tileStore->source().attribution;
    QFont f = painter.font();
    f.setPixelSize(11);
    painter.setFont(f);
    const QFontMetrics fm(f);
    const QRect r(width() - fm.horizontalAdvance(text) - 14, height() - fm.height() - 8, fm.horizontalAdvance(text) + 10, fm.height() + 4);
    painter.fillRect(r, QColor(255, 255, 255, 200));
    painter.setPen(QColor(40, 40, 40));
    painter.drawText(r, Qt::AlignCenter, text);
}
