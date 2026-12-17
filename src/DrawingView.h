#pragma once

#include <QColor>
#include <QOpenGLBuffer>
#include <QOpenGLFunctions>
#include <QOpenGLShaderProgram>
#include <QOpenGLVertexArrayObject>
#include <QOpenGLWidget>
#include <QPointF>

#include <vector>

// Coordenada do mundo (metros). Sempre em double: coordenadas UTM chegam
// a 10.000.000 m e float não teria precisão suficiente.
struct WorldPoint
{
    double x = 0.0; // Este (E)
    double y = 0.0; // Norte (N)
};

// Área de desenho: grade, zoom e pan.
//
// Precisão: a GPU trabalha em float. Para não perder precisão com
// coordenadas grandes, cada vértice é enviado relativo ao centro da vista
// (calculado em double no processador), então os números que chegam à GPU
// são sempre pequenos.
class DrawingView : public QOpenGLWidget, protected QOpenGLFunctions
{
    Q_OBJECT

public:
    explicit DrawingView(QWidget* parent = nullptr);
    ~DrawingView() override;

    WorldPoint screenToWorld(const QPointF& screen) const;
    QPointF worldToScreen(const WorldPoint& world) const;

    void zoomAt(const QPointF& screen, double factor);
    void zoomIn();
    void zoomOut();
    void zoomHome();
    void panTo(const WorldPoint& center);

    double pixelsPerMeter() const { return m_pixelsPerMeter; }

signals:
    void cursorMoved(double east, double north);
    void viewChanged(double pixelsPerMeter);

protected:
    void initializeGL() override;
    void resizeGL(int w, int h) override;
    void paintGL() override;

    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void enterEvent(QEnterEvent* event) override;
    void leaveEvent(QEvent* event) override;

private:
    struct Vertex
    {
        float x, y;
        float r, g, b, a;
    };

    void addLine(std::vector<Vertex>& out, const WorldPoint& a, const WorldPoint& b,
                 const QColor& color) const;
    void buildGrid(std::vector<Vertex>& out) const;
    void buildCursor(std::vector<Vertex>& out) const;
    void notifyCursor();

    WorldPoint m_center;
    double m_pixelsPerMeter = 1.0;

    bool m_panning = false;
    bool m_mouseInside = false;
    QPointF m_lastMouse;
    QPointF m_mouse;

    QOpenGLShaderProgram* m_program = nullptr;
    QOpenGLBuffer m_vbo{QOpenGLBuffer::VertexBuffer};
    QOpenGLVertexArrayObject m_vao;
    int m_uScale = -1;
};
