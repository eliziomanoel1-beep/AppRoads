// Vista 3D do Model: estilos visuais (VSCURRENT), faces sombreadas com profundidade,
// clique nas faces e enquadramento das vistas prontas na cota real dos objetos.
#include "DrawingView.h"

#include "CivilEntity.h"
#include "Document.h"
#include "Modeler.h"

#include <QCoreApplication>
#include <QDebug>
#include <QMatrix3x3>
#include <QVector2D>
#include <QVector3D>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>

namespace {

// Posição relativa à origem de cada objeto (float), normal e cor. O deslocamento da origem até
// o centro da vista é calculado em double: coordenadas UTM não perdem precisão na GPU.
const char* kFaceVertexShader = R"(#version 330 core
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec4 aColor;
uniform mat3 uView;    // linhas: direita, cima, para o olho
uniform vec3 uOffset;  // origem do objeto na vista (metros)
uniform vec2 uScale;
uniform vec2 uDepth;
out vec3 vNormal;
out vec4 vColor;
void main()
{
    vec3 p = uView * aPos + uOffset;
    vNormal = uView * aNormal;
    vColor = aColor;
    gl_Position = vec4(p.xy * uScale, clamp(p.z * uDepth.x + uDepth.y, -1.0, 1.0), 1.0);
}
)";

const char* kFaceFragmentShader = R"(#version 330 core
in vec3 vNormal;
in vec4 vColor;
uniform int uStyle;      // DrawingView::VisualStyle
uniform vec3 uBackground;
uniform float uSelected; // 1 = objeto selecionado: face esverdeada
out vec4 fragColor;
void main()
{
    if (uStyle == 2 || uStyle == 8) { // Hidden e Sketchy: a face só esconde o que está atrás
        fragColor = vec4(mix(uBackground, vec3(0.17, 0.77, 0.42), 0.25 * uSelected), 1.0);
        return;
    }
    float len = length(vNormal);
    vec3 n = len > 0.0 ? vNormal / len : vec3(0.0, 0.0, 1.0);
    if (n.z < 0.0)
        n = -n; // as duas faces iluminadas
    vec3 light = normalize(vec3(-0.45, 0.60, 0.75));
    float diff = max(dot(n, light), 0.0);
    float fill = max(dot(n, normalize(vec3(0.7, -0.2, 0.5))), 0.0);
    vec3 c = vColor.rgb;
    vec3 rgb;
    if (uStyle == 4) { // Conceptual: tons frios na sombra e quentes na luz (Gooch)
        float t = 0.5 + 0.5 * dot(n, light);
        vec3 cool = vec3(0.05, 0.10, 0.26) + 0.42 * c;
        vec3 warm = vec3(0.17, 0.14, 0.03) + 0.80 * c;
        rgb = mix(cool, warm, smoothstep(0.45, 1.0, t));
    } else if (uStyle == 7) { // Shades of Gray
        float l = dot(c, vec3(0.299, 0.587, 0.114));
        rgb = vec3(mix(0.62, 0.92, l) * (0.35 + 0.60 * diff + 0.12 * fill));
    } else {
        rgb = c * (0.32 + 0.62 * diff + 0.16 * fill);
        if (uStyle == 3) { // Realistic: com brilho
            vec3 h = normalize(light + vec3(0.0, 0.0, 1.0));
            rgb += vec3(0.22) * pow(max(dot(n, h), 0.0), 40.0);
        }
    }
    rgb = mix(rgb, vec3(0.17, 0.77, 0.42) * (0.45 + 0.55 * diff), 0.45 * uSelected);
    fragColor = vec4(clamp(rgb, 0.0, 1.0), uStyle == 9 ? vColor.a * 0.42 : vColor.a);
}
)";

using V3 = ModelerEntity::V3;

struct FaceColor
{
    QColor color;
    int transparency = 0;
};

} // namespace

struct DrawingView::FaceMesh
{
    struct V
    {
        float x, y, z, nx, ny, nz;
        unsigned char r, g, b, a;
    };
    quint64 id = 0;
    EntityPtr source;
    double ox = 0.0, oy = 0.0, oz = 0.0; // origem do objeto
    double radius = 0.0;                 // maior distância até a origem
    bool transparent = false;
    int first = 0; // no VBO
    std::vector<V> v;
};

struct DrawingView::FaceCache
{
    std::vector<std::shared_ptr<FaceMesh>> meshes;
    int space = -1;
    bool uploaded = false;
    QOpenGLShaderProgram program;
    QOpenGLBuffer vbo{QOpenGLBuffer::VertexBuffer};
    QOpenGLVertexArrayObject vao;
    bool ready = false, failed = false;
};

QString DrawingView::visualStyleName(VisualStyle style)
{
    switch (style) {
    case VisualStyle::Wireframe: return tr("Wireframe");
    case VisualStyle::Hidden: return tr("Hidden");
    case VisualStyle::Realistic: return tr("Realistic");
    case VisualStyle::Conceptual: return tr("Conceptual");
    case VisualStyle::Shaded: return tr("Shaded");
    case VisualStyle::ShadedEdges: return tr("Shaded with edges");
    case VisualStyle::Gray: return tr("Shades of Gray");
    case VisualStyle::Sketchy: return tr("Sketchy");
    case VisualStyle::XRay: return tr("X-Ray");
    default: return tr("2D Wireframe");
    }
}

void DrawingView::setVisualStyle(VisualStyle style)
{
    if (inPaper())
        return;
    m_visualStyle = style;
    emit visualStyleChanged();
    update();
}

bool DrawingView::showsFaces() const
{
    return !inPaper() && m_visualStyle != VisualStyle::Wireframe2D && m_visualStyle != VisualStyle::Wireframe;
}

// ---------------------------------------------------------------- pontos dos objetos em 3D

const std::vector<EntityPtr>* DrawingView::partsFor(const Entity& e) const
{
    // Objeto de civil fora da planta: o que o estilo dele mostra na direção Model.
    if (e.type() == EntityType::Civil && !inPaper() && m_tilt != 0.0)
        return &static_cast<const CivilEntity&>(e).model3d();
    return e.parts();
}

void DrawingView::visitPoints3D(const Entity& e, const Affine& t, double z,
                                const std::function<void(double, double, double)>& f, int depth) const
{
    if (const Layer* l = m_doc->layer(e.props.layer); l && !l->visible() && e.type() != EntityType::BlockReference && !e.parts())
        return;
    auto point = [&](const WorldPoint& p, double pz) {
        const WorldPoint q = t.apply(p);
        f(q.x, q.y, pz + z);
    };
    if (depth > 32)
        return;
    if (e.type() == EntityType::BlockReference) {
        const auto& ref = static_cast<const BlockReference&>(e);
        if (ref.block)
            for (const EntityPtr& c : ref.content())
                visitPoints3D(*c, t * ref.transform(), z + ref.elevation, f, depth + 1);
        return;
    }
    // Civil: sempre o modelo (na planta, eixo e textos estão na cota 0 e o modelo na cota real).
    const auto* parts = e.type() == EntityType::Civil ? &static_cast<const CivilEntity&>(e).model3d() : e.parts();
    if (parts) {
        for (const EntityPtr& c : *parts)
            visitPoints3D(*c, t, z + e.elevation, f, depth + 1);
        return;
    }
    if (e.type() == EntityType::Modeler) {
        const auto& m = static_cast<const ModelerEntity&>(e);
        for (const V3& v : m.verts)
            point({v.x, v.y}, v.z);
        for (const V3& v : m.fverts)
            point({v.x, v.y}, v.z);
        return;
    }
    if (e.type() == EntityType::Polyline && static_cast<const PolylineEntity&>(e).is3D()) {
        const auto& pl = static_cast<const PolylineEntity&>(e);
        for (size_t i = 0; i < pl.points.size(); ++i)
            point(pl.points[i], pl.vertexZ(i));
        return;
    }
    if (e.type() == EntityType::Line) {
        std::vector<Segment> s;
        e.segments(s, m_pixelsPerMeter);
        for (const Segment& g : s) {
            point(g.a, e.zAt(g.a));
            point(g.b, e.zAt(g.b));
        }
        return;
    }
    const Box b = e.bounds(m_pixelsPerMeter);
    if (b.valid())
        for (const WorldPoint c : {WorldPoint{b.minX, b.minY}, WorldPoint{b.maxX, b.minY}, WorldPoint{b.maxX, b.maxY}, WorldPoint{b.minX, b.maxY}})
            point(c, e.elevation);
}

bool DrawingView::viewBounds3D(bool onlySelected, double lo[3], double hi[3]) const
{
    // Limites na própria vista: direita, cima e profundidade (metros, a partir do alvo).
    for (int k = 0; k < 3; ++k)
        lo[k] = std::numeric_limits<double>::infinity(), hi[k] = -lo[k];
    const int space = m_doc->editSpace();
    auto add = [&](double x, double y, double z) {
        const double dx = x - m_center.x, dy = y - m_center.y, dz = z - m_centerZ;
        const double g = -dx * m_sin + dy * m_cos;
        const double v[3] = {dx * m_cos + dy * m_sin, g * m_tcos + dz * m_tsin, -g * m_tsin + dz * m_tcos};
        for (int k = 0; k < 3; ++k)
            lo[k] = std::min(lo[k], v[k]), hi[k] = std::max(hi[k], v[k]);
    };
    for (const auto& [id, e] : m_doc->entities())
        if (e->space == space && !m_doc->isTempHidden(e.get()) && (!onlySelected || m_doc->isSelected(id)))
            visitPoints3D(*e, Affine(), 0.0, add, 0);
    return lo[0] <= hi[0];
}

void DrawingView::moveTarget(double right, double up, double toEye)
{
    m_center.x += right * m_cos - up * m_sin * m_tcos + toEye * m_sin * m_tsin;
    m_center.y += right * m_sin + up * m_cos * m_tcos - toEye * m_cos * m_tsin;
    m_centerZ += up * m_tsin + toEye * m_tcos;
}

bool DrawingView::zoomExtents3D(bool onlySelected)
{
    double lo[3], hi[3];
    if (inPaper() || !viewBounds3D(onlySelected, lo, hi))
        return false;
    // O alvo vai para o meio do que aparece, na cota real: a órbita gira em volta dele.
    moveTarget((lo[0] + hi[0]) / 2, (lo[1] + hi[1]) / 2, (lo[2] + hi[2]) / 2);
    const double w = hi[0] - lo[0], h = hi[1] - lo[1];
    if (w > 1e-9 || h > 1e-9) {
        const double sx = w > 1e-9 ? width() / w : 1e30, sy = h > 1e-9 ? height() / h : 1e30;
        m_pixelsPerMeter = std::clamp((onlySelected ? 0.6 : 0.85) * std::min(sx, sy), 1e-4, 1e4);
    }
    emit viewChanged(m_pixelsPerMeter);
    updateCursorPoint();
    update();
    return true;
}

void DrawingView::orbitAroundObjects()
{
    // Antes de girar: o alvo anda pelo raio da vista até a cota dos objetos (a imagem não muda).
    // Sem isso, um terreno a 700 m de altura sairia da tela ao orbitar em volta da cota zero.
    if (inPaper())
        return;
    double depth = 0.0;
    if (faceAt(QPointF(width() / 2.0, height() / 2.0), &depth, true)) {
        moveTarget(0.0, 0.0, depth);
        return;
    }
    // Sem face no meio da tela: a cota mais comum do que aparece (mediana). O que está solto na
    // cota 0 (um eixo sem greide) não puxa o centro para longe do terreno.
    const double hw = width() / 2.0 / m_pixelsPerMeter, hh = height() / 2.0 / m_pixelsPerMeter;
    const int space = m_doc->editSpace();
    std::vector<double> seen, all;
    for (const auto& [id, e] : m_doc->entities())
        if (e->space == space && !m_doc->isTempHidden(e.get()))
            visitPoints3D(*e, Affine(), 0.0, [&](double x, double y, double z) {
                const double dx = x - m_center.x, dy = y - m_center.y, dz = z - m_centerZ;
                const double g = -dx * m_sin + dy * m_cos, w = -g * m_tsin + dz * m_tcos;
                all.push_back(w);
                if (std::abs(dx * m_cos + dy * m_sin) <= hw && std::abs(g * m_tcos + dz * m_tsin) <= hh)
                    seen.push_back(w);
            }, 0);
    std::vector<double>& list = seen.empty() ? all : seen;
    if (list.empty())
        return;
    std::nth_element(list.begin(), list.begin() + std::ptrdiff_t(list.size() / 2), list.end());
    moveTarget(0.0, 0.0, list[list.size() / 2]);
}

// ---------------------------------------------------------------- faces

void DrawingView::invalidateFaces(bool everything)
{
    m_facesDirty = true;
    if (everything && m_faces)
        m_faces->meshes.clear(); // layers, blocos: cor e visibilidade podem ter mudado
}

namespace {

// Triângulos soltos de um objeto (coordenadas do desenho, em double) com a cor de cada um.
struct Collected
{
    std::vector<V3> p; // três por triângulo
    std::vector<FaceColor> colors;
    std::vector<std::pair<size_t, int>> runs; // primeiro triângulo de cada sólido e a sua cor
};

struct FaceContext
{
    Affine t;
    double z = 0.0;
    QString layer;     // o que o layer 0 herda
    QColor byBlock{235, 235, 235};
    int byBlockTransparency = 0;
    bool inBlock = false;
    int depth = 0;
    const QColor* terrain = nullptr;
};

void collectFaces(const Document& doc, const Entity& e, const FaceContext& ctx, Collected& out)
{
    if (ctx.depth > 32)
        return;
    QString layerName = e.props.layer;
    if (ctx.inBlock && layerName == QLatin1String("0"))
        layerName = ctx.layer;
    const Layer* layer = doc.layer(layerName);
    if (layer && !layer->visible())
        return;
    QColor color;
    switch (e.props.color.kind) {
    case Color::Kind::ByLayer: color = layer ? layer->color.toQColor() : QColor(235, 235, 235); break;
    case Color::Kind::ByBlock: color = ctx.byBlock; break;
    default: color = e.props.color.toQColor(); break;
    }
    int transparency = e.props.transparency;
    if (transparency == kTransparencyByLayer)
        transparency = layer ? layer->transparency : 0;
    else if (transparency == kTransparencyByBlock)
        transparency = ctx.byBlockTransparency;
    transparency = std::clamp(transparency, 0, 90);

    if (e.type() == EntityType::Modeler) {
        const auto& m = static_cast<const ModelerEntity&>(e);
        if (m.tris.empty() || m.fverts.empty())
            return;
        FaceColor fc{ctx.terrain && e.props.color.isByLayer() ? *ctx.terrain : color, transparency};
        if (fc.color.lightness() > 230)
            fc.color = QColor(0xd8, 0xdc, 0xe2); // branco puro não deixa ver o sombreado
        out.runs.push_back({out.p.size() / 3, int(out.colors.size())});
        out.colors.push_back(fc);
        const int n = int(m.fverts.size());
        out.p.reserve(out.p.size() + m.tris.size() * 3);
        const bool identity = ctx.t.isIdentity();
        for (const auto& tri : m.tris) {
            if (tri[0] < 0 || tri[1] < 0 || tri[2] < 0 || tri[0] >= n || tri[1] >= n || tri[2] >= n)
                continue;
            for (int i : tri) {
                V3 v = m.fverts[size_t(i)];
                if (!identity) {
                    const WorldPoint q = ctx.t.apply({v.x, v.y});
                    v.x = q.x, v.y = q.y;
                }
                v.z += ctx.z;
                out.p.push_back(v);
            }
        }
        return;
    }
    FaceContext inner = ctx;
    inner.inBlock = true;
    inner.layer = layerName;
    inner.byBlock = color;
    inner.byBlockTransparency = transparency;
    inner.z = ctx.z + e.elevation;
    inner.depth = ctx.depth + 1;
    if (e.type() == EntityType::BlockReference) {
        const auto& ref = static_cast<const BlockReference&>(e);
        if (!ref.block)
            return;
        inner.t = ctx.t * ref.transform();
        for (const EntityPtr& c : ref.content())
            collectFaces(doc, *c, inner, out);
    } else if (e.type() == EntityType::Civil) {
        // Também na planta: as linhas são as da planta, mas as faces são as do modelo.
        static const QColor terrain(0x9c, 0xa8, 0x6e);
        const auto& c = static_cast<const CivilEntity&>(e);
        inner.terrain = c.kind == CivilEntity::Kind::Surface ? &terrain : nullptr;
        for (const EntityPtr& part : c.model3d())
            collectFaces(doc, *part, inner, out);
    } else if (const auto* parts = e.parts()) {
        for (const EntityPtr& part : *parts)
            collectFaces(doc, *part, inner, out);
    }
}

} // namespace

void DrawingView::updateFaces() const
{
    if (!m_faces)
        m_faces = std::make_shared<FaceCache>();
    const int space = m_doc->editSpace();
    if (!m_facesDirty && m_faces->space == space)
        return;
    m_facesDirty = false;
    m_faces->space = space;
    // Objeto que não mudou (mesmo ponteiro) reaproveita a malha: editar uma linha não refaz o terreno.
    std::map<quint64, std::shared_ptr<FaceMesh>> old;
    for (const auto& m : m_faces->meshes)
        old[m->id] = m;
    std::vector<std::shared_ptr<FaceMesh>> next;
    for (const auto& [id, e] : m_doc->entities()) {
        if (e->space != space || id == m_hiddenEntity || m_doc->isTempHidden(e.get()))
            continue;
        if (e->type() != EntityType::Modeler && e->type() != EntityType::BlockReference && !e->parts())
            continue;
        if (const auto it = old.find(id); it != old.end() && it->second->source == e && e->type() != EntityType::BlockReference) {
            next.push_back(it->second);
            continue;
        }
        Collected c;
        collectFaces(*m_doc, *e, FaceContext(), c);
        auto mesh = std::make_shared<FaceMesh>();
        mesh->id = id;
        mesh->source = e;
        next.push_back(mesh); // mesmo vazia: não coleta de novo a cada mudança
        if (c.p.empty())
            continue;
        V3 lo = c.p.front(), hi = lo;
        for (const V3& p : c.p) {
            lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)};
            hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)};
        }
        mesh->ox = (lo.x + hi.x) / 2, mesh->oy = (lo.y + hi.y) / 2, mesh->oz = (lo.z + hi.z) / 2;
        mesh->radius = std::hypot(hi.x - lo.x, hi.y - lo.y, hi.z - lo.z) / 2;

        const size_t nt = c.p.size() / 3;
        std::vector<QVector3D> normal(nt); // comprimento = 2x a área: a média pesa pela área
        for (size_t i = 0; i < nt; ++i) {
            const V3 &a = c.p[i * 3], &b = c.p[i * 3 + 1], &d = c.p[i * 3 + 2];
            const double ux = b.x - a.x, uy = b.y - a.y, uz = b.z - a.z, vx = d.x - a.x, vy = d.y - a.y, vz = d.z - a.z;
            normal[i] = QVector3D(float(uy * vz - uz * vy), float(uz * vx - ux * vz), float(ux * vy - uy * vx));
        }
        // Normal suave: junta os triângulos vizinhos que dobram menos de 30° (cilindro liso, quina viva).
        const double q = std::max(mesh->radius * 1e-7, 1e-6);
        struct Corner
        {
            long long x, y, z;
            size_t i;
        };
        std::vector<Corner> corners(c.p.size());
        for (size_t i = 0; i < c.p.size(); ++i)
            corners[i] = {std::llround((c.p[i].x - mesh->ox) / q), std::llround((c.p[i].y - mesh->oy) / q),
                          std::llround((c.p[i].z - mesh->oz) / q), i};
        std::sort(corners.begin(), corners.end(), [](const Corner& a, const Corner& b) {
            return a.x != b.x ? a.x < b.x : a.y != b.y ? a.y < b.y : a.z != b.z ? a.z < b.z : a.i < b.i;
        });
        std::vector<QVector3D> smooth(c.p.size());
        for (size_t s = 0; s < corners.size();) {
            size_t end = s + 1;
            while (end < corners.size() && corners[end].x == corners[s].x && corners[end].y == corners[s].y && corners[end].z == corners[s].z)
                ++end;
            for (size_t k = s; k < end; ++k) {
                const QVector3D own = normal[corners[k].i / 3];
                const float ol = own.length();
                QVector3D sum = own;
                if (end - s <= 256 && ol > 0.0f) {
                    sum = {};
                    for (size_t j = s; j < end; ++j) {
                        const QVector3D& other = normal[corners[j].i / 3];
                        const float d = QVector3D::dotProduct(own, other);
                        if (std::abs(d) >= 0.866f * ol * other.length())
                            sum += d < 0.0f ? -other : other; // orientação trocada não anula
                    }
                }
                smooth[corners[k].i] = sum.normalized();
            }
            s = end;
        }
        mesh->v.resize(c.p.size());
        size_t run = 0;
        for (size_t i = 0; i < c.p.size(); ++i) {
            while (run + 1 < c.runs.size() && i / 3 >= c.runs[run + 1].first)
                ++run;
            const FaceColor& fc = c.colors[size_t(c.runs[run].second)];
            const int alpha = 255 - fc.transparency * 255 / 100;
            mesh->transparent = mesh->transparent || alpha < 255;
            mesh->v[i] = {float(c.p[i].x - mesh->ox), float(c.p[i].y - mesh->oy), float(c.p[i].z - mesh->oz),
                          smooth[i].x(), smooth[i].y(), smooth[i].z(),
                          (unsigned char)fc.color.red(), (unsigned char)fc.color.green(), (unsigned char)fc.color.blue(), (unsigned char)alpha};
        }
    }
    m_faces->meshes = std::move(next);
    m_faces->uploaded = false;
}

quint64 DrawingView::faceAt(const QPointF& screen, double* depth, bool anyStyle) const
{
    if (!anyStyle && !showsFaces())
        return 0;
    updateFaces();
    const double sx = (screen.x() - width() / 2.0) / m_pixelsPerMeter, sy = -(screen.y() - height() / 2.0) / m_pixelsPerMeter;
    quint64 best = 0;
    double bestDepth = -std::numeric_limits<double>::infinity();
    for (const auto& m : m_faces->meshes) {
        if (m->v.empty() || !m_doc->isSelectable(*m->source))
            continue;
        const double dx = m->ox - m_center.x, dy = m->oy - m_center.y, dz = m->oz - m_centerZ;
        const double g = -dx * m_sin + dy * m_cos;
        const double ox = dx * m_cos + dy * m_sin - sx, oy = g * m_tcos + dz * m_tsin - sy, ow = -g * m_tsin + dz * m_tcos;
        if (std::hypot(ox, oy) > m->radius * 1.001 + 1e-6)
            continue;
        double p[3][3];
        for (size_t i = 0; i + 2 < m->v.size(); i += 3) {
            for (size_t k = 0; k < 3; ++k) {
                const FaceMesh::V& v = m->v[i + k];
                const double h = -v.x * m_sin + v.y * m_cos;
                p[k][0] = v.x * m_cos + v.y * m_sin + ox;
                p[k][1] = h * m_tcos + v.z * m_tsin + oy;
                p[k][2] = -h * m_tsin + v.z * m_tcos + ow;
            }
            // Coordenadas baricêntricas do cursor (que está na origem).
            const double c0 = p[1][0] * p[2][1] - p[1][1] * p[2][0];
            const double c1 = p[2][0] * p[0][1] - p[2][1] * p[0][0];
            const double c2 = p[0][0] * p[1][1] - p[0][1] * p[1][0];
            const double area = c0 + c1 + c2;
            if (std::abs(area) < 1e-18 || !((c0 >= 0 && c1 >= 0 && c2 >= 0) || (c0 <= 0 && c1 <= 0 && c2 <= 0)))
                continue;
            const double w = (c0 * p[0][2] + c1 * p[1][2] + c2 * p[2][2]) / area;
            if (w > bestDepth) {
                bestDepth = w;
                best = m->id;
            }
        }
    }
    if (best && depth)
        *depth = bestDepth;
    return best;
}

QVector2D DrawingView::depthRange(const std::vector<Vertex>& lines, const std::vector<Vertex>& triangles) const
{
    // Profundidade (metros na direção do olho) -> -0.99 (perto) a 0.99 (longe).
    double lo = std::numeric_limits<double>::infinity(), hi = -lo;
    for (const auto& m : m_faces->meshes)
        if (!m->v.empty()) {
            const double dx = m->ox - m_center.x, dy = m->oy - m_center.y, dz = m->oz - m_centerZ;
            const double w = -(-dx * m_sin + dy * m_cos) * m_tsin + dz * m_tcos;
            lo = std::min(lo, w - m->radius), hi = std::max(hi, w + m->radius);
        }
    for (const auto* list : {&lines, &triangles})
        for (const Vertex& v : *list)
            if (v.w < kFrontDepth / 2)
                lo = std::min(lo, double(v.w)), hi = std::max(hi, double(v.w));
    if (lo > hi)
        lo = 0.0, hi = 1.0;
    const double span = std::max(hi - lo, 1e-3);
    return QVector2D(float(-1.98 / span), float(0.99 + 1.98 * lo / span));
}

void DrawingView::drawFaces(const QVector2D& depth, const QColor& background)
{
    FaceCache& f = *m_faces;
    if (!f.ready && !f.failed) {
        if (!f.program.addShaderFromSourceCode(QOpenGLShader::Vertex, kFaceVertexShader)
            || !f.program.addShaderFromSourceCode(QOpenGLShader::Fragment, kFaceFragmentShader) || !f.program.link()) {
            qWarning() << "Falha ao compilar os shaders das faces:" << f.program.log();
            f.failed = true;
        } else {
            f.vao.create();
            QOpenGLVertexArrayObject::Binder binder(&f.vao);
            f.vbo.create();
            f.vbo.bind();
            const int stride = int(sizeof(FaceMesh::V));
            f.program.bind();
            f.program.enableAttributeArray(0);
            f.program.setAttributeBuffer(0, GL_FLOAT, int(offsetof(FaceMesh::V, x)), 3, stride);
            f.program.enableAttributeArray(1);
            f.program.setAttributeBuffer(1, GL_FLOAT, int(offsetof(FaceMesh::V, nx)), 3, stride);
            // Cor em bytes normalizados (o setAttributeBuffer do Qt também normaliza).
            f.program.enableAttributeArray(2);
            f.program.setAttributeBuffer(2, GL_UNSIGNED_BYTE, int(offsetof(FaceMesh::V, r)), 4, stride);
            f.program.release();
            f.vbo.release();
            f.ready = true;
        }
    }
    if (f.failed)
        return;
    if (!f.uploaded) {
        size_t total = 0;
        for (const auto& m : f.meshes) {
            m->first = int(total);
            total += m->v.size();
        }
        f.vbo.bind();
        f.vbo.allocate(int(total * sizeof(FaceMesh::V)));
        for (const auto& m : f.meshes)
            if (!m->v.empty())
                f.vbo.write(int(size_t(m->first) * sizeof(FaceMesh::V)), m->v.data(), int(m->v.size() * sizeof(FaceMesh::V)));
        f.vbo.release();
        f.uploaded = true;
    }
    const float rows[9] = {float(m_cos),           float(m_sin),           0.0f,
                           float(-m_sin * m_tcos), float(m_cos * m_tcos),  float(m_tsin),
                           float(m_sin * m_tsin),  float(-m_cos * m_tsin), float(m_tcos)};
    f.program.bind();
    f.program.setUniformValue("uView", QMatrix3x3(rows));
    f.program.setUniformValue("uScale", QVector2D(float(2.0 * m_pixelsPerMeter / width()), float(2.0 * m_pixelsPerMeter / height())));
    f.program.setUniformValue("uDepth", depth);
    f.program.setUniformValue("uStyle", int(m_visualStyle));
    f.program.setUniformValue("uBackground", QVector3D(background.redF(), background.greenF(), background.blueF()));
    const int offset = f.program.uniformLocation("uOffset");
    const int selected = f.program.uniformLocation("uSelected");
    QOpenGLVertexArrayObject::Binder binder(&f.vao);
    // As faces um pouco para trás: as linhas que estão em cima delas aparecem inteiras.
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(1.0f, 2.0f);
    const bool xray = m_visualStyle == VisualStyle::XRay;
    const bool solid = m_visualStyle == VisualStyle::Hidden || m_visualStyle == VisualStyle::Sketchy;
    for (const bool transparent : {false, true}) {
        // Transparentes por último, sem esconder o que está atrás.
        glDepthMask(xray || transparent ? GL_FALSE : GL_TRUE);
        for (const auto& m : f.meshes) {
            if (m->v.empty() || (m->transparent && !solid) != transparent)
                continue;
            const double dx = m->ox - m_center.x, dy = m->oy - m_center.y, dz = m->oz - m_centerZ;
            const double g = -dx * m_sin + dy * m_cos;
            const double x = dx * m_cos + dy * m_sin, y = g * m_tcos + dz * m_tsin;
            // Fora da tela?
            if (std::abs(x) - m->radius > width() / m_pixelsPerMeter / 2 || std::abs(y) - m->radius > height() / m_pixelsPerMeter / 2)
                continue;
            f.program.setUniformValue(offset, QVector3D(float(x), float(y), float(-g * m_tsin + dz * m_tcos)));
            f.program.setUniformValue(selected, m_doc->isSelected(m->id) ? 1.0f : 0.0f);
            glDrawArrays(GL_TRIANGLES, m->first, GLsizei(m->v.size()));
        }
    }
    glDepthMask(GL_TRUE);
    glDisable(GL_POLYGON_OFFSET_FILL);
    f.program.release();
}

void DrawingView::releaseFaces()
{
    if (m_faces) {
        m_faces->vbo.destroy();
        m_faces->vao.destroy();
        m_faces.reset();
    }
}

// Arestas de um sólido ou malha conforme o estilo visual. Falso = desenha como no 2D Wireframe.
bool DrawingView::addStyledEdges(std::vector<Vertex>& out, const ModelerEntity& m, const DrawContext& ctx, const QColor& color) const
{
    if (!showsFaces() || m.tris.empty())
        return false;
    const bool highlighted = m_selectedDraw || m_glowPx > 0.0;
    QColor c = color;
    switch (m_visualStyle) {
    case VisualStyle::Realistic:
    case VisualStyle::Shaded:
        if (!highlighted)
            return true; // sem arestas
        break;
    case VisualStyle::Conceptual:
    case VisualStyle::ShadedEdges:
    case VisualStyle::Gray:
        c = QColor(12, 16, 24, 200);
        break;
    default: break;
    }
    if (highlighted)
        c = QColor(0x2b, 0xc4, 0x6a);
    std::vector<std::pair<V3, V3>> edges;
    m.edges3d(edges);
    if (edges.empty() || (highlighted && edges.size() > 2000))
        return true; // malha grande selecionada: quem mostra a seleção é a cor das faces
    if (!highlighted && edges.size() > 2000 && m_visualStyle != VisualStyle::Hidden && m_visualStyle != VisualStyle::Sketchy) {
        // Malha densa vista de longe: as arestas somem aos poucos para não pintar tudo de preto.
        double sum = 0.0;
        const size_t step = edges.size() / 500;
        size_t n = 0;
        for (size_t i = 0; i < edges.size(); i += step, ++n)
            sum += std::hypot(edges[i].second.x - edges[i].first.x, edges[i].second.y - edges[i].first.y, edges[i].second.z - edges[i].first.z);
        const double px = sum / double(n) * m_pixelsPerMeter;
        const double k = std::clamp((px - 6.0) / 50.0, 0.0, 1.0);
        if (k <= 0.0)
            return true;
        c.setAlphaF(float(c.alphaF() * k));
    }
    const float r = c.redF(), g = c.greenF(), b = c.blueF(), a = c.alphaF();
    const bool sketchy = m_visualStyle == VisualStyle::Sketchy && !highlighted;
    unsigned seed = 1;
    auto jitter = [&seed](float px) {
        seed = seed * 1103515245u + 12345u; // sempre igual: o desenho não treme ao mexer o mouse
        return (float((seed >> 16) & 0x7fff) / 16383.5f - 1.0f) * px;
    };
    out.reserve(out.size() + edges.size() * 2);
    for (const auto& [p, q] : edges) {
        const WorldPoint pa = ctx.transform.apply({p.x, p.y}), pb = ctx.transform.apply({q.x, q.y});
        Vertex va{0, 0, r, g, b, a, viewDepth(pa.x, pa.y, p.z + ctx.z)}, vb{0, 0, r, g, b, a, viewDepth(pb.x, pb.y, q.z + ctx.z)};
        project(pa.x, pa.y, p.z + ctx.z, va.x, va.y);
        project(pb.x, pb.y, q.z + ctx.z, vb.x, vb.y);
        if (!sketchy) {
            out.push_back(va);
            out.push_back(vb);
            continue;
        }
        // Sketchy: dois traços por aresta, passando um pouco das pontas, como à mão.
        const float ppm = float(m_pixelsPerMeter);
        const float dx = vb.x - va.x, dy = vb.y - va.y, len = std::hypot(dx, dy) * ppm;
        for (int k = 0; k < 2; ++k) {
            Vertex s = va, e = vb;
            if (len > 24.0f) {
                const float over = (5.0f + jitter(3.0f)) / len;
                s.x += -dx * over + jitter(1.6f) / ppm, s.y += -dy * over + jitter(1.6f) / ppm;
                e.x += dx * over + jitter(1.6f) / ppm, e.y += dy * over + jitter(1.6f) / ppm;
            }
            out.push_back(s);
            out.push_back(e);
        }
    }
    return true;
}
