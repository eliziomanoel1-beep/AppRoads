#include "DrawingView.h"

#include "Document.h"
#include "ToolManager.h"

#include <QDebug>
#include <QEnterEvent>
#include <QFontMetricsF>
#include <QLocale>
#include <QMouseEvent>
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
uniform vec2 uScale;
out vec4 vColor;
void main()
{
    vColor = aColor;
    gl_Position = vec4(aPos * uScale, 0.0, 1.0);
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
constexpr double kPickTolerancePx = 6.0;
constexpr double kSnapAperturePx = 10.0;

// Vista inicial: um ponto típico de coordenada UTM no Brasil.
constexpr WorldPoint kHomeCenter{500000.0, 7500000.0};
constexpr double kHomePixelsPerMeter = 1.0;

const QColor kBackground(33, 40, 48);
const QColor kGridMinor(44, 52, 61);
const QColor kGridMajor(62, 73, 85);
const QColor kGridLabel(140, 155, 172);
const QColor kCursorColor(230, 230, 230);
const QColor kEntityColor(235, 235, 235);
const QColor kSelectedColor(90, 170, 255);
const QColor kPreviewColor(255, 196, 80);
const QColor kSnapColor(255, 220, 0);


QString snapName(SnapType t)
{
    switch (t) {
    case SnapType::Endpoint: return QObject::tr("Endpoint");
    case SnapType::Midpoint: return QObject::tr("Midpoint");
    case SnapType::Center: return QObject::tr("Center");
    case SnapType::Quadrant: return QObject::tr("Quadrant");
    case SnapType::Intersection: return QObject::tr("Intersection");
    case SnapType::Perpendicular: return QObject::tr("Perpendicular");
    case SnapType::Node: return QObject::tr("Node");
    }
    return {};
}

} // namespace

DrawingView::DrawingView(Document* doc, ToolManager* tools, QWidget* parent)
    : QOpenGLWidget(parent)
    , m_doc(doc)
    , m_tools(tools)
    , m_center(kHomeCenter)
    , m_pixelsPerMeter(kHomePixelsPerMeter)
{
    setMouseTracking(true);
    setFocusPolicy(Qt::NoFocus); // o teclado fica sempre na linha de comando
    setCursor(Qt::BlankCursor);  // a cruz do cursor é desenhada por nós

    connect(m_doc, &Document::changed, this, qOverload<>(&QWidget::update));
    connect(m_doc, &Document::selectionChanged, this, qOverload<>(&QWidget::update));
    connect(m_tools, &ToolManager::previewChanged, this, qOverload<>(&QWidget::update));
}

DrawingView::~DrawingView()
{
    makeCurrent();
    m_vbo.destroy();
    m_vao.destroy();
    delete m_program;
    doneCurrent();
}

// ---------------------------------------------------------------- vista

WorldPoint DrawingView::screenToWorld(const QPointF& screen) const
{
    return {m_center.x + (screen.x() - width() / 2.0) / m_pixelsPerMeter,
            m_center.y - (screen.y() - height() / 2.0) / m_pixelsPerMeter};
}

QPointF DrawingView::worldToScreen(const WorldPoint& world) const
{
    return {width() / 2.0 + (world.x - m_center.x) * m_pixelsPerMeter,
            height() / 2.0 - (world.y - m_center.y) * m_pixelsPerMeter};
}

void DrawingView::zoomAt(const QPointF& screen, double factor)
{
    const WorldPoint anchor = screenToWorld(screen);
    m_pixelsPerMeter = std::clamp(m_pixelsPerMeter * factor, kMinPixelsPerMeter, kMaxPixelsPerMeter);

    // Mantém o ponto sob o cursor parado na tela.
    m_center.x = anchor.x - (screen.x() - width() / 2.0) / m_pixelsPerMeter;
    m_center.y = anchor.y + (screen.y() - height() / 2.0) / m_pixelsPerMeter;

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
    const Box box = m_doc->bounds(m_pixelsPerMeter);
    if (!box.valid()) {
        zoomHome();
        return;
    }
    m_center = {(box.minX + box.maxX) / 2.0, (box.minY + box.maxY) / 2.0};
    const double w = box.maxX - box.minX, h = box.maxY - box.minY;
    if (w > 0.0 || h > 0.0) {
        const double sx = w > 0.0 ? width() / w : kMaxPixelsPerMeter;
        const double sy = h > 0.0 ? height() / h : kMaxPixelsPerMeter;
        m_pixelsPerMeter = std::clamp(0.9 * std::min(sx, sy), kMinPixelsPerMeter, kMaxPixelsPerMeter);
    }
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
    const WorldPoint raw = screenToWorld(m_mouse);
    m_activeSnap.reset();
    WorldPoint p = raw;
    const bool picking = m_tools->wantsPoint();
    const std::optional<WorldPoint> ref = m_tools->referencePoint();

    if (picking && m_osnapEnabled && m_mouseInside) {
        const double aperture = kSnapAperturePx / m_pixelsPerMeter;
        const Box box = Box::fromCorners(raw - WorldPoint{aperture, aperture}, raw + WorldPoint{aperture, aperture});

        std::vector<SnapPoint> candidates;
        std::vector<std::pair<size_t, Segment>> nearSegments; // (objeto, segmento)
        size_t index = 0;
        for (const auto& [id, e] : m_doc->entities()) {
            ++index;
            if (!e->bounds(m_pixelsPerMeter).intersects(box))
                continue;
            e->snapPoints(candidates);
            std::vector<Segment> segs;
            e->segments(segs, m_pixelsPerMeter);
            for (const Segment& s : segs)
                if (segmentIntersectsBox(s, box))
                    nearSegments.emplace_back(index, s);
        }

        // Interseções entre objetos diferentes perto do cursor.
        if (nearSegments.size() <= 400) {
            for (size_t i = 0; i < nearSegments.size(); ++i)
                for (size_t j = i + 1; j < nearSegments.size(); ++j) {
                    if (nearSegments[i].first == nearSegments[j].first)
                        continue;
                    const Segment& a = nearSegments[i].second;
                    const Segment& b = nearSegments[j].second;
                    if (auto x = segmentIntersection(a.a, a.b, b.a, b.b))
                        candidates.push_back({SnapType::Intersection, *x});
                }
        }

        // Perpendicular a partir do último ponto do comando.
        if (ref) {
            for (const auto& [idx, s] : nearSegments)
                if (auto foot = perpendicularFoot(*ref, s.a, s.b))
                    candidates.push_back({SnapType::Perpendicular, *foot});
        }

        double best = aperture;
        for (const SnapPoint& c : candidates) {
            double d = distance(c.point, raw);
            if (c.type == SnapType::Perpendicular)
                d += 0.3 * aperture; // pontos "fortes" ganham da perpendicular
            if (d <= best) {
                best = d;
                m_activeSnap = c;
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
        if (m_orthoEnabled && ref) {
            if (std::abs(p.x - ref->x) >= std::abs(p.y - ref->y))
                p.y = ref->y;
            else
                p.x = ref->x;
        }
    }

    m_cursorPoint = p;
    m_tools->setCursor(p);
    if (m_mouseInside)
        emit cursorMoved(p.x, p.y);
}

// ---------------------------------------------------------------- seleção

void DrawingView::pickAt(const QPointF& screen, bool remove)
{
    const WorldPoint p = screenToWorld(screen);
    const double tolerance = kPickTolerancePx / m_pixelsPerMeter;
    quint64 bestId = 0;
    double best = tolerance;
    for (const auto& [id, e] : m_doc->entities()) {
        const double d = e->distanceTo(p, m_pixelsPerMeter);
        if (d <= best) {
            best = d;
            bestId = id;
        }
    }
    if (bestId)
        m_doc->select({bestId}, remove);
}

void DrawingView::selectWindow(const QPointF& a, const QPointF& b, bool remove)
{
    const Box box = Box::fromCorners(screenToWorld(a), screenToWorld(b));
    const bool crossing = b.x() < a.x(); // da direita para a esquerda: seleção cruzada
    std::vector<quint64> ids;
    for (const auto& [id, e] : m_doc->entities()) {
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
    m_program->release();

    m_vbo.release();
}

void DrawingView::resizeGL(int, int)
{
    emit viewChanged(m_pixelsPerMeter);
}

void DrawingView::paintGL()
{
    const qreal dpr = devicePixelRatioF();
    glViewport(0, 0, int(width() * dpr), int(height() * dpr));
    glClearColor(kBackground.redF(), kBackground.greenF(), kBackground.blueF(), 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    if (width() <= 0 || height() <= 0 || !m_program || !m_program->isLinked())
        return;

    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    std::vector<Vertex> vertices;
    vertices.reserve(16384);
    if (m_gridVisible)
        buildGrid(vertices);
    for (const auto& [id, e] : m_doc->entities())
        addEntity(vertices, *e, m_doc->isSelected(id) ? kSelectedColor : kEntityColor);
    for (const EntityPtr& e : m_tools->preview())
        addEntity(vertices, *e, kPreviewColor);
    if (m_mouseInside)
        buildCursor(vertices);

    if (!vertices.empty()) {
        m_program->bind();
        m_program->setUniformValue(m_uScale, QVector2D(float(2.0 * m_pixelsPerMeter / width()),
                                                       float(2.0 * m_pixelsPerMeter / height())));
        QOpenGLVertexArrayObject::Binder vaoBinder(&m_vao);
        m_vbo.bind();
        m_vbo.allocate(vertices.data(), int(vertices.size() * sizeof(Vertex)));
        glDrawArrays(GL_LINES, 0, GLsizei(vertices.size()));
        m_vbo.release();
        m_program->release();
    }

    // Camada 2D por cima: textos, rótulos da grade, seta do Norte, marcadores.
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setRenderHint(QPainter::TextAntialiasing);
    drawTexts(painter);
    if (m_gridVisible && m_gridLabelsVisible)
        drawGridLabels(painter);
    drawNorthArrow(painter);
    drawSelectionWindow(painter);
    drawSnapMarker(painter);
}

void DrawingView::addLine(std::vector<Vertex>& out, const WorldPoint& a, const WorldPoint& b,
                          const QColor& color) const
{
    const float r = color.redF(), g = color.greenF(), bl = color.blueF(), al = color.alphaF();
    // Subtração em double, depois conversão para float: números pequenos na GPU.
    out.push_back({float(a.x - m_center.x), float(a.y - m_center.y), r, g, bl, al});
    out.push_back({float(b.x - m_center.x), float(b.y - m_center.y), r, g, bl, al});
}

void DrawingView::addEntity(std::vector<Vertex>& out, const Entity& e, const QColor& color) const
{
    std::vector<Segment> segs;
    e.segments(segs, m_pixelsPerMeter);
    for (const Segment& s : segs)
        addLine(out, s.a, s.b, color);
}

double DrawingView::gridMinorSpacing() const
{
    // Potência de 10 com pelo menos 12 pixels entre linhas.
    return std::pow(10.0, std::ceil(std::log10(12.0 / m_pixelsPerMeter)));
}

void DrawingView::buildGrid(std::vector<Vertex>& out) const
{
    const WorldPoint topLeft = screenToWorld(QPointF(0, 0));
    const WorldPoint bottomRight = screenToWorld(QPointF(width(), height()));
    const double minX = topLeft.x, maxX = bottomRight.x;
    const double minY = bottomRight.y, maxY = topLeft.y;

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
    // Cruz de 25 px; quadradinho de seleção só quando não está pedindo ponto.
    const double arm = 25.0, box = 4.0;
    const QPointF m = worldToScreen(m_cursorPoint);
    const double mx = m.x(), my = m.y();
    auto w = [&](double sx, double sy) { return screenToWorld(QPointF(sx, sy)); };

    if (m_tools->wantsPoint()) {
        addLine(out, w(mx - arm, my), w(mx + arm, my), kCursorColor);
        addLine(out, w(mx, my - arm), w(mx, my + arm), kCursorColor);
        return;
    }
    addLine(out, w(mx - arm, my), w(mx - box, my), kCursorColor);
    addLine(out, w(mx + box, my), w(mx + arm, my), kCursorColor);
    addLine(out, w(mx, my - arm), w(mx, my - box), kCursorColor);
    addLine(out, w(mx, my + box), w(mx, my + arm), kCursorColor);
    addLine(out, w(mx - box, my - box), w(mx + box, my - box), kCursorColor);
    addLine(out, w(mx + box, my - box), w(mx + box, my + box), kCursorColor);
    addLine(out, w(mx + box, my + box), w(mx - box, my + box), kCursorColor);
    addLine(out, w(mx - box, my + box), w(mx - box, my - box), kCursorColor);
}

// ---------------------------------------------------------------- camada 2D

void DrawingView::drawText(QPainter& painter, const TextEntity& t, const QColor& color) const
{
    const double scale = t.metersPerFontPixel() * m_pixelsPerMeter;
    const double sizePx = scale * TextEntity::kFontPixelSize;
    const QPointF origin = worldToScreen(t.position);

    painter.save();
    painter.translate(origin);
    painter.rotate(-t.angle * 180.0 / kPi);
    if (sizePx < 3.0) {
        // Muito pequeno para ler: mostra só uma linha do comprimento do texto.
        painter.setPen(QPen(color, 1));
        painter.drawLine(QPointF(0, 0), QPointF(t.width() * m_pixelsPerMeter, 0));
    } else if (sizePx < 20000.0) {
        painter.scale(scale, scale);
        painter.setFont(TextEntity::font());
        painter.setPen(color);
        painter.drawText(QPointF(0, 0), t.text);
    }
    painter.restore();
}

void DrawingView::drawTexts(QPainter& painter) const
{
    const Box view = Box::fromCorners(screenToWorld(QPointF(0, 0)), screenToWorld(QPointF(width(), height())));
    for (const auto& [id, e] : m_doc->entities()) {
        if (e->type() != EntityType::Text)
            continue;
        if (!e->bounds(m_pixelsPerMeter).intersects(view))
            continue;
        drawText(painter, static_cast<const TextEntity&>(*e),
                 m_doc->isSelected(id) ? kSelectedColor : kEntityColor);
    }
}

void DrawingView::drawGridLabels(QPainter& painter) const
{
    // Coordenadas Norte (borda direita) e Este (borda de baixo) das linhas da grade.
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

    const long long j0 = (long long)std::ceil(bottomRight.y / step);
    const long long j1 = (long long)std::floor(topLeft.y / step);
    if (j1 - j0 < 200) {
        for (long long j = j0; j <= j1; ++j) {
            const double n = j * step;
            const QString label = QStringLiteral("N ") + QLocale().toString(n, 'f', decimals);
            const double y = worldToScreen({0.0, n}).y();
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
            painter.save();
            painter.translate(x - 3, height() - 6);
            painter.rotate(-90);
            painter.drawText(QPointF(0, 0), label);
            painter.restore();
        }
    }
}

void DrawingView::drawNorthArrow(QPainter& painter) const
{
    // Seta do Norte no canto superior direito.
    const QPointF c(width() - 45.0, 70.0);
    const double h = 28.0, w = 11.0;

    QPainterPath left, right;
    left.moveTo(c + QPointF(0, -h));
    left.lineTo(c + QPointF(-w, h * 0.6));
    left.lineTo(c);
    left.closeSubpath();
    right.moveTo(c + QPointF(0, -h));
    right.lineTo(c + QPointF(w, h * 0.6));
    right.lineTo(c);
    right.closeSubpath();

    painter.setPen(QPen(QColor(220, 220, 220), 1.2));
    painter.setBrush(QColor(220, 220, 220));
    painter.drawPath(left);
    painter.setBrush(Qt::NoBrush);
    painter.drawPath(right);

    QFont font = painter.font();
    font.setPointSizeF(12.0);
    font.setBold(true);
    painter.setFont(font);
    const QFontMetricsF fm(font);
    painter.drawText(QPointF(c.x() - fm.horizontalAdvance(QStringLiteral("N")) / 2.0, c.y() - h - 6.0),
                     QStringLiteral("N"));
}

void DrawingView::drawSelectionWindow(QPainter& painter) const
{
    if (!m_dragging)
        return;
    const QRectF rect = QRectF(m_dragStart, m_mouse).normalized();
    const bool crossing = m_mouse.x() < m_dragStart.x();
    if (crossing) {
        painter.setPen(QPen(QColor(110, 220, 110), 1, Qt::DashLine));
        painter.setBrush(QColor(110, 220, 110, 40));
    } else {
        painter.setPen(QPen(QColor(90, 160, 255), 1));
        painter.setBrush(QColor(90, 160, 255, 40));
    }
    painter.drawRect(rect);
}

void DrawingView::drawSnapMarker(QPainter& painter) const
{
    if (!m_activeSnap || !m_mouseInside)
        return;
    const QPointF p = worldToScreen(m_activeSnap->point);
    const double s = 6.0;
    painter.setPen(QPen(kSnapColor, 2));
    painter.setBrush(Qt::NoBrush);

    switch (m_activeSnap->type) {
    case SnapType::Endpoint:
        painter.drawRect(QRectF(p.x() - s, p.y() - s, 2 * s, 2 * s));
        break;
    case SnapType::Midpoint: {
        const QPointF tri[3] = {{p.x(), p.y() - s}, {p.x() - s, p.y() + s}, {p.x() + s, p.y() + s}};
        painter.drawPolygon(tri, 3);
        break;
    }
    case SnapType::Center:
        painter.drawEllipse(p, s, s);
        break;
    case SnapType::Quadrant: {
        const QPointF dia[4] = {{p.x(), p.y() - s}, {p.x() + s, p.y()}, {p.x(), p.y() + s}, {p.x() - s, p.y()}};
        painter.drawPolygon(dia, 4);
        break;
    }
    case SnapType::Intersection:
        painter.drawLine(QPointF(p.x() - s, p.y() - s), QPointF(p.x() + s, p.y() + s));
        painter.drawLine(QPointF(p.x() - s, p.y() + s), QPointF(p.x() + s, p.y() - s));
        break;
    case SnapType::Perpendicular:
        painter.drawLine(QPointF(p.x() - s, p.y() + s), QPointF(p.x() + s, p.y() + s));
        painter.drawLine(QPointF(p.x() - s, p.y() + s), QPointF(p.x() - s, p.y() - s));
        painter.drawLine(QPointF(p.x() - s, p.y()), QPointF(p.x(), p.y()));
        painter.drawLine(QPointF(p.x(), p.y()), QPointF(p.x(), p.y() + s));
        break;
    case SnapType::Node:
        painter.drawEllipse(p, s, s);
        painter.drawLine(QPointF(p.x() - s, p.y() - s), QPointF(p.x() + s, p.y() + s));
        painter.drawLine(QPointF(p.x() - s, p.y() + s), QPointF(p.x() + s, p.y() - s));
        break;
    }

    QFont font = painter.font();
    font.setPointSizeF(8.5);
    font.setBold(false);
    painter.setFont(font);
    painter.drawText(p + QPointF(s + 6, s + 14), snapName(m_activeSnap->type));
}

// ---------------------------------------------------------------- mouse

void DrawingView::mousePressEvent(QMouseEvent* event)
{
    m_mouse = event->position();
    if (event->button() == Qt::MiddleButton) {
        m_panning = true;
        m_lastMouse = m_mouse;
    } else if (event->button() == Qt::RightButton) {
        emit enterRequested();
    } else if (event->button() == Qt::LeftButton) {
        updateCursorPoint();
        if (m_tools->isPanMode()) {
            m_panning = true;
            m_lastMouse = m_mouse;
        } else if (m_tools->wantsPoint()) {
            m_tools->pointPicked(m_cursorPoint);
            updateCursorPoint();
        } else {
            m_dragging = true;
            m_dragStart = m_mouse;
        }
    }
    update();
}

void DrawingView::mouseMoveEvent(QMouseEvent* event)
{
    m_mouse = event->position();
    m_mouseInside = true;

    if (m_panning) {
        const QPointF delta = m_mouse - m_lastMouse;
        m_center.x -= delta.x() / m_pixelsPerMeter;
        m_center.y += delta.y() / m_pixelsPerMeter;
        m_lastMouse = m_mouse;
        emit viewChanged(m_pixelsPerMeter);
    }

    updateCursorPoint();
    update();
}

void DrawingView::mouseReleaseEvent(QMouseEvent* event)
{
    if (event->button() == Qt::MiddleButton || (event->button() == Qt::LeftButton && m_panning))
        m_panning = false;

    if (event->button() == Qt::LeftButton && m_dragging) {
        m_dragging = false;
        const bool remove = event->modifiers() & Qt::ShiftModifier;
        const QPointF d = event->position() - m_dragStart;
        if (std::abs(d.x()) + std::abs(d.y()) < 5.0)
            pickAt(event->position(), remove);
        else
            selectWindow(m_dragStart, event->position(), remove);
        update();
    }
}

void DrawingView::mouseDoubleClickEvent(QMouseEvent* event)
{
    if (event->button() == Qt::MiddleButton)
        zoomExtents();
    else if (event->button() == Qt::LeftButton)
        mousePressEvent(event); // duplo clique conta como mais um clique
}

void DrawingView::wheelEvent(QWheelEvent* event)
{
    const double steps = event->angleDelta().y() / 120.0;
    if (steps != 0.0)
        zoomAt(event->position(), std::pow(1.2, steps));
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
