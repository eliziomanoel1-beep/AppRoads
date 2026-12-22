#pragma once

#include "Entity.h"

#include <set>
#include <QColor>
#include <QIcon>
#include <QOpenGLBuffer>
#include <QOpenGLFunctions>
#include <QOpenGLShaderProgram>
#include <QOpenGLVertexArrayObject>
#include <QOpenGLWidget>
#include <QPointF>
#include <QRectF>
#include <QVector2D>

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <vector>

class Document;
class ModelerEntity;
class QPainter;
class ToolManager;

// Área de desenho: grade, objetos, seleção, zoom, pan e precisão (snaps).
//
// Precisão: a GPU trabalha em float. Para não perder precisão com
// coordenadas grandes, cada vértice é enviado relativo ao centro da vista
// (calculado em double no processador), então os números que chegam à GPU
// são sempre pequenos.
class DrawingView : public QOpenGLWidget, protected QOpenGLFunctions
{
    Q_OBJECT

public:
    // LAYLOCKFADECTL: quanto (0 a 90%) os objetos de layers travados ficam apagados; negativo = desligado.
    static int lockFade();
    static int xrefFade();
    static void setXrefFade(int percent);

    static void setLockFade(int percent);

    struct ViewState
    {
        WorldPoint center;
        double pixelsPerMeter = 1.0;
        double angle = 0.0;
        double tilt = 0.0;    // 3D: 0 = de cima (planta), 90° = de lado, 180° = de baixo
        double centerZ = 0.0;
        int style = 0; // VisualStyle
    };
    // Vistas guardadas de um desenho (abas de arquivos).
    struct ViewMemo
    {
        std::map<int, ViewState> views;
        int space = 0;
        ViewState current;
        bool valid = false;
    };
    ViewMemo viewMemo() const;
    // Depois de trocar o documento: volta as vistas guardadas (ou mostra tudo se não houver).
    void restoreViewMemo(const ViewMemo& memo);

    explicit DrawingView(Document* doc, ToolManager* tools, QWidget* parent = nullptr);
    ~DrawingView() override;

    WorldPoint screenToWorld(const QPointF& screen) const;
    // Igual, mas no plano horizontal da altura z (objetos elevados numa vista 3D).
    WorldPoint screenToWorldZ(const QPointF& screen, double z) const;
    QPointF worldToScreen(const WorldPoint& world) const;

    void zoomAt(const QPointF& screen, double factor);
    void zoomIn();
    void zoomOut();
    void zoomHome();
    // Área visível na tela, em coordenadas do espaço aberto.
    Box visibleBox() const;
    void zoomExtents();
    void panTo(const WorldPoint& center);
    // Mostra a área dada (com folga em volta): usado pelo FIND para ir ao texto achado.
    void zoomToBox(const Box& box, double margin = 3.0);

    // Rotação da vista (girar pela bússola): ângulo da vista em radianos.
    // 0 = Norte para cima. A direção que fica para cima tem azimute -angle.
    double viewAngle() const { return m_viewAngle; }
    void setViewAngle(double angle);
    // Gira suavemente até deixar o azimute dado (graus, 0 = N, 90 = L...) para cima.
    void animateToAzimuth(double azimuthDegrees);
    double upAzimuthDegrees() const;

    double pixelsPerMeter() const { return m_pixelsPerMeter; }
    // Vértice escolhido em Propriedades > Geometria (marcado com um X).
    void setVertexMarker(std::optional<WorldPoint> at);
    // REGEN: refaz as imagens (texturas) e larga qualquer estado preso do mouse.
    void regen();
    // Larga o que estava seguindo o mouse (janela de seleção começada, pan).
    void cancelPointerState();
    // Uma folha (layout) aberta? Unidades da folha: milímetros.
    bool inPaper() const;
    // Viewport da folha que contém o ponto da folha (0 = nenhuma).
    quint64 viewportAt(const WorldPoint& paperPoint) const;
    // Ponto da vista atual (Model dentro da viewport ativa) para a folha.
    WorldPoint viewToPaper(const WorldPoint& p) const;
    // Objeto selecionável mais próximo do ponto (0 = nenhum).
    quint64 entityAt(const WorldPoint& p) const;
    // Ponto do último duplo clique num objeto (a célula da tabela).
    WorldPoint lastDoubleClickPoint() const { return m_lastDoubleClick; }
    // Esc durante a janela de seleção: cancela. Devolve falso se não havia janela.
    bool cancelSelectionWindow();
    // Chamado antes de cada clique; se devolver verdadeiro, o clique é consumido
    // (ex.: clicar fora da caixa de texto termina o texto).
    void setClickInterceptor(std::function<bool()> f) { m_clickInterceptor = std::move(f); }
    // Edição por alça de um objeto paramétrico (bueiro): quem grava (definição + objeto) é a janela.
    void setGripCommit(std::function<bool(quint64, const EntityPtr&)> f) { m_gripCommit = std::move(f); }
    // Objeto que não é desenhado (o texto que está sendo editado na caixa).
    void setHiddenEntity(quint64 id) { m_hiddenEntity = id; m_facesDirty = true; update(); }
    bool selectionRemoves(Qt::KeyboardModifiers mods); // Shift: tirar ou somar (OPTIONS)

    // Modos de desenho (como na barra de status dos programas CAD)
    bool gridVisible() const { return m_gridVisible; }
    bool gridLabelsVisible() const { return m_gridLabelsVisible; }
    bool snapEnabled() const { return m_snapEnabled; }
    double snapSpacing() const { return m_snapSpacing; }
    bool orthoEnabled() const { return m_orthoEnabled; }
    // Rastreamento polar (F10), isométrico, entrada dinâmica (F12), ciclo de seleção.
    void setPolarEnabled(bool on) { m_polarEnabled = on; update(); }
    bool polarEnabled() const { return m_polarEnabled; }
    void setPolarIncrement(double degrees) { m_polarIncrement = degrees; update(); }
    double polarIncrement() const { return m_polarIncrement; }
    void setIsoEnabled(bool on) { m_isoEnabled = on; update(); }
    bool isoEnabled() const { return m_isoEnabled; }
    void setDynamicInput(bool on) { m_dynInput = on; update(); }
    bool dynamicInput() const { return m_dynInput; }
    void setDynamicPrompt(const QString& text) { m_dynPrompt = text; if (m_dynInput) update(); }
    void setSelectionCycling(bool on) { m_selCycling = on; }
    bool selectionCycling() const { return m_selCycling; }
    bool lineweightsShown() const { return m_showLineweights; }
    bool osnapEnabled() const { return m_osnapEnabled; }

    // Modos de OSNAP ligados (um bit por SnapType).
    quint32 osnapModes() const { return m_osnapModes; }
    bool osnapMode(SnapType t) const { return m_osnapModes & (1u << int(t)); }
    void setOsnapModes(quint32 modes);
    static quint32 defaultOsnapModes();
    // Snap só para o próximo ponto (END, MID... digitado ou Shift+botão direito).
    // nullopt com "none" = próximo ponto sem snap.
    void setSnapOverride(std::optional<SnapType> type, bool none = false);

    // Desenho do símbolo de cada snap (marcador amarelo, ícones do menu).
    static void drawSnapGlyph(QPainter& painter, SnapType type, const QPointF& p, double s);
    static QIcon snapIcon(SnapType type);
    static QString snapName(SnapType type);

public slots:
    void setGridVisible(bool on);
    void setGridLabelsVisible(bool on);
    void setSnapEnabled(bool on);
    void setSnapSpacing(double spacing);
    void setOrthoEnabled(bool on);
    void setLineweightsShown(bool on); // LWT: espessura de linha na tela
    void setOsnapEnabled(bool on);

private:
    WorldPoint m_lastDoubleClick;

signals:
    void cursorMoved(double east, double north);
    void viewChanged(double pixelsPerMeter);
    void enterRequested();
    void contextMenuRequested(const QPoint& globalPos);
    void snapMenuRequested(const QPoint& globalPos); // Shift + botão direito
    void entityDoubleClicked(quint64 id);
    void compassMenuRequested(const QPoint& globalPos);
    void viewportControlRequested(int which, const QPoint& globalPos); // [-] [vista] [estilo visual]
    void viewRotated(double upAzimuthDegrees);
    void message(const QString& text);
    void activated(); // clicou nesta janela (tela dividida: vira a ativa)
    void orbitModeChanged(bool on);
    void visualStyleChanged();
    void constraintDoubleClicked(int index); // cota paramétrica: editar o valor
    void designCenterDropped(const WorldPoint& at); // itens arrastados do DesignCenter

public:
    // Tela dividida (VPORTS): copia vista e ajustes de outra janela; moldura da ativa.
    void copySettingsFrom(const DrawingView& other);
    // 3D: vistas prontas e órbita.
    enum class Preset { Top, Bottom, Left, Right, Front, Back, SWIso, SEIso, NEIso, NWIso };
    void setPresetView(Preset preset);
    // Estilo visual (VSCURRENT) desta janela do Model. A ordem é a das listas da faixa e do menu.
    enum class VisualStyle { Wireframe2D, Wireframe, Hidden, Realistic, Conceptual, Shaded, ShadedEdges, Gray, Sketchy, XRay };
    static constexpr int kVisualStyleCount = 10;
    static QString visualStyleName(VisualStyle style);
    void setVisualStyle(VisualStyle style);
    VisualStyle visualStyle() const { return inPaper() ? VisualStyle::Wireframe2D : m_visualStyle; }
    void setView3D(double angle, double tilt);
    bool viewportOpen3D() const;
    double tilt() const { return m_tilt; }
    void setOrbitMode(bool on);
    bool orbitMode() const { return m_orbitMode; }
    void setActiveFrame(bool shown) { m_activeFrame = shown; update(); }
    // Paramétrico: barras de restrição (mode 0 mostra, 1 esconde, 2 todas, 3 nenhuma, 4 normal)
    // e as cotas paramétricas na tela.
    void setConstraintBars(const std::vector<quint64>& ids, int mode);
    bool constraintBarsShown() const { return m_barsAll; }
    void setDynamicConstraintsShown(bool on) { m_dynConstraints = on; update(); }
    bool dynamicConstraintsShown() const { return m_dynConstraints; }
    int selectedConstraint() const { return m_selConstraint; }
    void clearSelectedConstraint() { m_selConstraint = -1; update(); }

protected:
    void initializeGL() override;
    void resizeGL(int w, int h) override;
    void paintGL() override;

    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dragMoveEvent(QDragMoveEvent* event) override;
    void dropEvent(QDropEvent* event) override;
    void enterEvent(QEnterEvent* event) override;
    void leaveEvent(QEvent* event) override;

private:
    struct Vertex
    {
        float x, y;
        float r, g, b, a;
        float w = 0.0f; // profundidade, para o lado do olho (estilos com faces)
    };

    // Contexto ao desenhar o conteúdo de blocos: transformação acumulada e
    // as propriedades que os objetos "ByBlock" e do layer 0 herdam.
    struct DrawContext
    {
        Affine transform;
        bool inBlock = false;
        QString insertLayer;
        QColor byBlockColor{255, 255, 255};
        QString byBlockLinetype = QStringLiteral("Continuous");
        int byBlockLineweight = 25;
        int byBlockTransparency = 0;
        bool xref = false;  // dentro de uma referência externa (XDWGFADECTL)
        bool paper = false; // desenhando numa folha (espessura em mm do papel)
        double z = 0.0;     // Z da inserção (blocos)
        int depth = 0;
        // Viewport em 3D: deslocamento na tela por metro de altura (vazio = vista de planta).
        WorldPoint zView{0.0, 0.0};
    };
    struct TextDraw
    {
        TextPlacement placement;
        QColor color;
        QRectF clip; // vazio = sem recorte (texto dentro de viewport)
        QPolygonF clipPoly; // viewport poligonal (tela)
    };

    void addLine(std::vector<Vertex>& out, const WorldPoint& a, const WorldPoint& b,
                 const QColor& color) const;
    void addSolidFill(std::vector<Vertex>& out, const HatchEntity& hatch, const Affine& transform,
                      const QColor& color) const;
    void addGradientFill(std::vector<Vertex>& out, const HatchEntity& hatch, const Affine& transform) const;
    void addSegments(std::vector<Vertex>& out, const std::vector<Segment>& segs, const LinetypeDef* linetype,
                     double scale, const QColor& color) const;
    void addEntity(std::vector<Vertex>& out, const Entity& e, const DrawContext& ctx,
                   const QColor* overrideColor) const;
    void buildGrid(std::vector<Vertex>& out) const;
    void buildCursor(std::vector<Vertex>& out) const;

    void drawTexts(QPainter& painter) const;
    void drawImages(); // imagens (IMAGEATTACH), embaixo das linhas
    void drawBaseMap(); // GEOMAP: mapa (OpenStreetMap) embaixo de tudo
    void drawMapAttribution(QPainter& painter);
    // Imagens com uma transformação (folha: papel -> tela; viewport: Model -> papel -> tela)
    // e, se dado, só dentro do retângulo (pixels da tela) da viewport.
    struct PlacedImage
    {
        const ImageEntity* image;
        Affine transform;
        std::optional<QRectF> clip;
    };
    void drawImageList(const std::vector<PlacedImage>& list);
    void drawPaperImages(); // layout: imagens da folha e as do Model vistas pelas viewports
    void drawText(QPainter& painter, const TextPlacement& text, const QColor& color) const;
    void drawGridLabels(QPainter& painter) const;
    void drawCompass(QPainter& painter) const;
    void drawUcsIcon(QPainter& painter) const;
    void drawSnapMarker(QPainter& painter) const;
    void drawVertexMarker(QPainter& painter) const;
    void drawSelectionWindow(QPainter& painter) const;
    void buildPaper(std::vector<Vertex>& lines, std::vector<Vertex>& triangles, std::vector<Vertex>* sheet = nullptr) const;
    void drawActiveViewport(QPainter& painter) const;

    // Alças (grips) dos blocos dinâmicos: arrastar muda distância, ângulo, posição;
    // clique no triângulo espelha; clique na seta da visibilidade abre a lista.
    struct DynGrip
    {
        quint64 ref = 0;
        QString param;
        BlockParameter::Kind kind = BlockParameter::Kind::Linear;
        WorldPoint world;
        double z = 0.0; // elevação do bloco (vista 3D)
        WorldPoint dir{1.0, 0.0}; // direção da seta (matriz no caminho: tangente do caminho)
    };
    std::vector<DynGrip> dynGrips() const;
    void drawDynGrips(QPainter& painter) const;
    bool dynGripPress(QMouseEvent* event);
    EntityPtr dynGripDragged(const WorldPoint& cursor) const;
    void finishDynGripDrag(const WorldPoint& cursor);
    QRectF activeViewportScreenRect() const;
    void onSpaceChanged();
    void syncActiveViewport();
    ViewState currentView() const { return {m_center, m_pixelsPerMeter, m_viewAngle, m_tilt, m_centerZ, int(m_visualStyle)}; }
    // 3D: projeta (x, y, z) na tela, em metros a partir do centro.
    void project(double x, double y, double z, float& vx, float& vy) const
    {
        const double dx = x - m_center.x, dy = y - m_center.y;
        vx = float(dx * m_cos + dy * m_sin);
        vy = float((-dx * m_sin + dy * m_cos) * m_tcos + (z - m_centerZ) * m_tsin);
    }
    // Profundidade de um ponto na vista: maior = mais perto do olho.
    static constexpr float kFrontDepth = 1e30f; // sempre na frente
    float viewDepth(double x, double y, double z) const
    {
        const double g = -(x - m_center.x) * m_sin + (y - m_center.y) * m_cos;
        return float(-g * m_tsin + (z - m_centerZ) * m_tcos);
    }
    // Linhas comuns: na planta ficam sempre por cima das faces (eixo na cota 0 sobre o terreno).
    float lineDepth(double x, double y, double z) const { return m_tilt == 0.0 ? kFrontDepth : viewDepth(x, y, z); }
    // Vista 3D e estilos visuais: DrawingView3D.cpp.
    struct FaceMesh;
    struct FaceCache;
    VisualStyle m_visualStyle = VisualStyle::Wireframe2D;
    mutable std::shared_ptr<FaceCache> m_faces;
    mutable bool m_facesDirty = true;
    bool showsFaces() const; // o estilo tem faces (tudo menos os dois Wireframe)
    void invalidateFaces(bool everything);
    void updateFaces() const;
    void drawFaces(const QVector2D& depth, const QColor& background);
    void releaseFaces();
    QVector2D depthRange(const std::vector<Vertex>& lines, const std::vector<Vertex>& triangles) const;
    bool addStyledEdges(std::vector<Vertex>& out, const ModelerEntity& m, const DrawContext& ctx, const QColor& color) const;
    quint64 faceAt(const QPointF& screen, double* depth = nullptr, bool anyStyle = false) const;
    const std::vector<EntityPtr>* partsFor(const Entity& e) const;
    void visitPoints3D(const Entity& e, const Affine& t, double z, const std::function<void(double, double, double)>& f, int depth) const;
    bool viewBounds3D(bool onlySelected, double lo[3], double hi[3]) const;
    void moveTarget(double right, double up, double toEye);
    bool zoomExtents3D(bool onlySelected);
    void orbitAroundObjects();
    double zFor(const WorldPoint& p) const { return m_zEntity ? m_zEntity->zAt(p) + m_zBase : m_zBase; }
    // Move o alvo da vista pelo deslocamento (sx, sy) em metros na tela.
    void shiftCenter(double sx, double sy);
    double m_tilt = 0.0, m_tcos = 1.0, m_tsin = 0.0;
    double m_centerZ = 0.0;
    mutable int m_extraFade = 0; // REFEDIT: % a mais de apagado no objeto sendo desenhado
    mutable const Entity* m_zEntity = nullptr; // objeto sendo desenhado (Z de cada ponto)
    mutable double m_zBase = 0.0;              // Z da inserção do bloco
    bool m_orbiting = false;                   // Shift + botão do meio, ou 3DORBIT
    bool m_orbitMode = false;
    QPointF m_orbitLast;
    void drawViewCube(QPainter& painter) const;
    bool viewCubePress(const QPointF& pos);
    std::vector<std::pair<QPolygonF, int>> viewCubeFaces() const;
    void applyView(const ViewState& v);
    bool viewportZoomExtents();

    double gridMinorSpacing() const;
    void updateCursorPoint();
    void pickAt(const QPointF& screen, bool remove);
    void selectWindow(const QPointF& a, const QPointF& b, bool remove);
    void selectLasso(const QPolygonF& lasso, bool crossing, bool remove); // laço (arrastar), como no AutoCAD
    bool lassoCrossing() const;

    Document* m_doc;
    ToolManager* m_tools;

    WorldPoint m_center;
    double m_pixelsPerMeter = 1.0;

    bool m_activeFrame = false;
    bool m_barsAll = true;
    std::set<quint64> m_barsShown, m_barsHidden;
    bool m_dynConstraints = true;
    int m_selConstraint = -1;
    mutable std::vector<std::pair<QRectF, int>> m_constraintHits; // ícones e textos (tela)
    int constraintAt(const QPointF& screen) const;
    void drawConstraints(QPainter& painter) const;
    bool m_gridVisible = true;
    bool m_gridLabelsVisible = false; // coordenadas E/N nas bordas (opção)
    bool m_snapEnabled = false;
    double m_snapSpacing = 1.0;
    bool m_orthoEnabled = false;
    bool m_polarEnabled = false;
    double m_polarIncrement = 45.0;
    bool m_isoEnabled = false;
    bool m_dynInput = false;
    QString m_dynPrompt;
    bool m_selCycling = false;
    std::optional<std::pair<WorldPoint, double>> m_polarTrack; // origem e ângulo da linha de rastreamento
    QPointF m_cycleScreen{-1e9, -1e9};
    std::vector<quint64> m_cycleIds;
    size_t m_cycleIndex = 0;
    std::vector<quint64> entitiesAt(const WorldPoint& p) const;
    // Vista girada ou em 3D: a seleção é feita na tela, com o objeto na altura (Z) em que está.
    bool screenPicking() const { return m_viewAngle != 0.0 || std::abs(m_tsin) > 1e-9; }
    QPointF worldToScreenZ(const WorldPoint& w, double z) const;
    double screenDistance(const Entity& e, const QPointF& s) const; // pixels; infinito se longe
    void screenSegments(const Entity& e, std::vector<std::pair<QPointF, QPointF>>& out) const;
    void drawDynamicInput(QPainter& painter) const;
    bool m_showLineweights = false;
    mutable bool m_flatCaps = false;               // largura global: pontas e cantos retos
    mutable double m_lineWidthPx = 0.0;            // espessura da linha sendo desenhada
    // Seleção como no AutoCAD: o objeto fica na cor dele e ganha um sombreado (faixa larga
    // translúcida) por baixo. m_glowPx > 0 = desenhando o sombreado; m_selectedDraw = passada normal do selecionado.
    mutable double m_glowPx = 0.0;
    mutable bool m_selectedDraw = false;
    void addSelected(std::vector<Vertex>& out, const Entity& e, const DrawContext& ctx) const;
    mutable std::vector<Vertex>* m_thick = nullptr; // triângulos das linhas grossas
    bool m_osnapEnabled = true;

    bool m_panning = false;
    bool m_dragging = false;
    bool m_windowPending = false; // janela começada com um clique, esperando o segundo
    bool m_mouseInside = false;
    QPointF m_lastMouse;
    QPointF m_dragStart;
    QPolygonF m_lasso;          // caminho do arrasto (laço)
    double m_dragFarthest = 0;  // maior distância do ponto inicial durante o arrasto
    qint64 m_pressTime = 0;
    WorldPoint m_dragStartWorld; // canto inicial da janela (fica no lugar com zoom/pan)
    QPointF m_mouse;

    // Ponto efetivo do cursor (depois de snap/orto) e o snap encontrado.
    WorldPoint m_cursorPoint;
    double m_cursorZ = 0.0; // altura do ponto em que o cursor grudou (snap/alça de objeto elevado)
    std::optional<SnapPoint> m_activeSnap;
    std::optional<WorldPoint> m_activeSnapFrom; // origem da linha pontilhada (extensão, paralelo)
    quint32 m_osnapModes = 0;
    std::optional<SnapType> m_snapOverride;
    std::function<bool()> m_clickInterceptor;
    std::function<bool(quint64, const EntityPtr&)> m_gripCommit;
    quint64 m_hiddenEntity = 0;
    std::optional<DynGrip> m_gripDrag;
    // Alças comuns dos objetos selecionados (vértices, pontas, cantos da viewport...).
    struct ObjGrip
    {
        quint64 id = 0;
        int index = 0;
        WorldPoint world;
        double z = 0.0; // altura do objeto neste ponto (vista 3D: a alça fica na cota certa)
        // Polilinha: vértice (-1 = não é polilinha) ou meio de trecho (segment >= 0).
        int vertex = -1;
        int segment = -1;
        double dirAngle = 0.0; // direção do trecho na tela (alça retangular do meio) ou da seta (shape)
        int shape = 0;         // Entity::GripShape::shape: 0 quadrado, 1 seta, 2 seta dupla, 3 girar
        // O que a alça quente faz: 0 = esticar, 1 = adicionar vértice depois de "vertex",
        // 2 = transformar o trecho "segment" num arco pelo cursor.
        int mode = 0;
    };
    std::vector<ObjGrip> objectGrips() const;
    std::optional<ObjGrip> gripUnderMouse() const;
    // Menu da alça da polilinha (como o menu multifuncional do CAD).
    QWidget* m_gripMenu = nullptr;
    // Ciclo de seleção: janelinha "Seleção" com os objetos sobrepostos.
    QWidget* m_cycleList = nullptr;
    quint64 m_cycleHighlight = 0;
    void showCycleList(const QPointF& screen, const std::vector<quint64>& ids, bool remove);
    void hideCycleList();
    std::optional<ObjGrip> m_gripMenuFor;
    QTimer* m_gripHoverTimer = nullptr;
    void showGripMenu();
    void hideGripMenu();
    void startHotGrip(ObjGrip g, int mode);
    std::optional<ObjGrip> m_hotGrip; // alça "quente": segue o cursor até o próximo clique
    EntityPtr hotGripPreview(const WorldPoint& cursor) const;
    double m_viewAngle = 0.0;
    double m_cos = 1.0, m_sin = 0.0;
    bool m_compassDrag = false;
    double m_compassDragStart = 0.0;
    double m_compassViewStart = 0.0;
    class QVariantAnimation* m_rotationAnimation = nullptr;
    QPointF compassCenter() const { return QPointF(width() - 72.0, 72.0); }
    // Vetor do mundo -> direção na tela (pixels, y para baixo), sem escala.
    QPointF screenDirection(const WorldPoint& v) const
    {
        return {v.x * m_cos + v.y * m_sin, -(-v.x * m_sin + v.y * m_cos)};
    }
    bool compassPress(QMouseEvent* event);
    void drawViewportControls(QPainter& painter);
    bool viewportControlPress(QMouseEvent* event);
public:
    QString viewName() const; // Top, Front, SW Isometric... ou Custom View
    int presetIndex() const;  // índice em Preset, -1 se for uma vista livre
private:
    QRectF m_vpControls[3];
    bool m_overVpControls = false; // mouse em cima de [-][Top][...]: seta em vez da cruz
    bool m_snapOverrideNone = false;
    std::vector<Segment> m_acquired; // retas "marcadas" ao passar o cursor (extensão, paralelo)

    QOpenGLShaderProgram* m_program = nullptr;
    QOpenGLBuffer m_vbo{QOpenGLBuffer::VertexBuffer};
    QOpenGLVertexArrayObject m_vao;
    int m_uScale = -1;
    int m_uDepth = -1;
    // Imagens (IMAGEATTACH): texturas, uma por imagem carregada.
    QOpenGLShaderProgram* m_imageProgram = nullptr;
    QOpenGLBuffer m_imageVbo{QOpenGLBuffer::VertexBuffer};
    QOpenGLVertexArrayObject m_imageVao;
    std::map<qint64, std::unique_ptr<class QOpenGLTexture>> m_textures;
    std::map<qint64, std::unique_ptr<class QOpenGLTexture>> m_tileTextures;
    class TileStore* m_tileStore = nullptr;
    class ImageDetail* m_imageDetail = nullptr; // pedaços das imagens grandes com todo o detalhe
    bool m_mapDrawn = false;

    mutable std::vector<TextDraw> m_texts; // textos juntados em paintGL

    // Folhas (layouts): vista guardada de cada espaço, vista da folha enquanto
    // uma viewport está ativa, e a transformação folha -> vista atual.
    std::map<int, ViewState> m_views;
    int m_viewSpace = 0;
    quint64 m_viewViewport = 0;
    ViewState m_paperView;
    Affine m_paperToView;
    mutable const Box* m_clip = nullptr; // recorte das linhas (conteúdo de viewport)
    mutable const std::vector<WorldPoint>* m_clipPoly = nullptr; // viewport poligonal (coordenadas da vista)
    mutable std::vector<std::vector<WorldPoint>> m_blockClips; // XCLIP dos blocos sendo desenhados (coordenadas da vista)
    mutable bool m_paperColors = false;  // branco vira preto (papel branco)
    bool m_syncing = false;
    mutable QRectF m_lockRect; // cadeado da viewport ativa (clique troca travar/destravar)
    std::optional<WorldPoint> m_vertexMarker;
};
