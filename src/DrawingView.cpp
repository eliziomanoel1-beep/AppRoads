#include "DrawingView.h"

#include <QDebug>
#include <QEnterEvent>
#include <QMouseEvent>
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

// Vista inicial: um ponto típico de coordenada UTM no Brasil.
constexpr WorldPoint kHomeCenter{500000.0, 7500000.0};
constexpr double kHomePixelsPerMeter = 1.0;

const QColor kBackground(33, 40, 48);
const QColor kGridMinor(44, 52, 61);
const QColor kGridMajor(62, 73, 85);
const QColor kCursorColor(230, 230, 230);

} // namespace

DrawingView::DrawingView(QWidget* parent)
    : QOpenGLWidget(parent)
    , m_center(kHomeCenter)
    , m_pixelsPerMeter(kHomePixelsPerMeter)
{
    setMouseTracking(true);
    setFocusPolicy(Qt::NoFocus); // o teclado fica sempre na linha de comando
    setCursor(Qt::BlankCursor);  // a cruz do cursor é desenhada por nós
}

DrawingView::~DrawingView()
{
    makeCurrent();
    m_vbo.destroy();
    m_vao.destroy();
    delete m_program;
    doneCurrent();
}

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
    notifyCursor();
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
    notifyCursor();
    update();
}

void DrawingView::panTo(const WorldPoint& center)
{
    m_center = center;
    emit viewChanged(m_pixelsPerMeter);
    notifyCursor();
    update();
}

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

    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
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

    std::vector<Vertex> vertices;
    vertices.reserve(8192);
    buildGrid(vertices);
    if (m_mouseInside)
        buildCursor(vertices);
    if (vertices.empty())
        return;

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

void DrawingView::addLine(std::vector<Vertex>& out, const WorldPoint& a, const WorldPoint& b,
                          const QColor& color) const
{
    const float r = color.redF(), g = color.greenF(), bl = color.blueF(), al = color.alphaF();
    // Subtração em double, depois conversão para float: números pequenos na GPU.
    out.push_back({float(a.x - m_center.x), float(a.y - m_center.y), r, g, bl, al});
    out.push_back({float(b.x - m_center.x), float(b.y - m_center.y), r, g, bl, al});
}

void DrawingView::buildGrid(std::vector<Vertex>& out) const
{
    const WorldPoint topLeft = screenToWorld(QPointF(0, 0));
    const WorldPoint bottomRight = screenToWorld(QPointF(width(), height()));
    const double minX = topLeft.x, maxX = bottomRight.x;
    const double minY = bottomRight.y, maxY = topLeft.y;

    // Espaçamento em potência de 10 com pelo menos 12 pixels entre linhas.
    const double minor = std::pow(10.0, std::ceil(std::log10(12.0 / m_pixelsPerMeter)));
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
    // Cruz de 25 px para cada lado e um quadradinho de 4 px de raio.
    const double arm = 25.0, box = 4.0;
    const double mx = m_mouse.x(), my = m_mouse.y();
    auto w = [&](double sx, double sy) { return screenToWorld(QPointF(sx, sy)); };

    addLine(out, w(mx - arm, my), w(mx - box, my), kCursorColor);
    addLine(out, w(mx + box, my), w(mx + arm, my), kCursorColor);
    addLine(out, w(mx, my - arm), w(mx, my - box), kCursorColor);
    addLine(out, w(mx, my + box), w(mx, my + arm), kCursorColor);

    addLine(out, w(mx - box, my - box), w(mx + box, my - box), kCursorColor);
    addLine(out, w(mx + box, my - box), w(mx + box, my + box), kCursorColor);
    addLine(out, w(mx + box, my + box), w(mx - box, my + box), kCursorColor);
    addLine(out, w(mx - box, my + box), w(mx - box, my - box), kCursorColor);
}

void DrawingView::notifyCursor()
{
    if (!m_mouseInside)
        return;
    const WorldPoint p = screenToWorld(m_mouse);
    emit cursorMoved(p.x, p.y);
}

void DrawingView::mousePressEvent(QMouseEvent* event)
{
    // Por enquanto (sem seleção ainda), botão do meio ou esquerdo arrastam a vista.
    // Quando houver seleção, o pan fica só no botão do meio.
    if (event->button() == Qt::MiddleButton || event->button() == Qt::LeftButton) {
        m_panning = true;
        m_lastMouse = event->position();
    }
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

    notifyCursor();
    update();
}

void DrawingView::mouseReleaseEvent(QMouseEvent* event)
{
    if (event->button() == Qt::MiddleButton || event->button() == Qt::LeftButton)
        m_panning = false;
}

void DrawingView::mouseDoubleClickEvent(QMouseEvent* event)
{
    if (event->button() == Qt::MiddleButton)
        zoomHome();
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
    notifyCursor();
    update();
}

void DrawingView::leaveEvent(QEvent*)
{
    m_mouseInside = false;
    update();
}
