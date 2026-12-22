#pragma once

#include <set>

#include "MLeader.h"
#include "Table.h"
#include "Document.h"
#include "Entity.h"
#include "Dimension.h"
#include "Modify.h"

#include <QObject>

#include <functional>

#include <optional>
#include <map>
#include <vector>

class Document;

// Comandos interativos de desenho e edição (LINHA, CIRCULO, MOVER...).
// Recebe pontos clicados ou digitados e cria/modifica objetos no documento.
// Nomes e atalhos seguem o AutoCAD (em português e em inglês).
struct PathArrayParams;

class ToolManager : public QObject
{
    Q_OBJECT

public:
    // Logo depois de começar o INSERT: escala e rotação já definidas (sem perguntar),
    // como no AutoCAD com "Specify On-screen" desmarcado nesses grupos.
    void presetInsert(bool askScale, double scaleX, double scaleY, bool askRotation, double rotationRad);
    void presetInsertPlacement(bool explode, bool repeat); // paleta Blocks: Explode e Repeat Placement
    explicit ToolManager(Document* doc, QObject* parent = nullptr);

    // Tenta iniciar um comando pelo nome. Retorna falso se não for um comando de ferramenta.
    bool start(const QString& name);
    // IMAGEATTACH depois de escolher o arquivo: ponto de inserção e escala
    // (ou as coordenadas do arquivo de georreferência .jgw/.pgw/.tfw, se houver).
    void startImageAttach(const QString& path);
    // VPCLIP: recorta a viewport com um objeto fechado ou um polígono (Delete tira o recorte).
    void startViewportClip(quint64 viewportId);
    // Lê o arquivo de georreferência (world file) da imagem: canto de baixo, lados u e v.
    static bool readWorldFile(const QString& imagePath, const QSize& pixels, WorldPoint& origin, WorldPoint& u, WorldPoint& v);
    // Georreferência de qualquer tipo (GeoTIFF ou world file), no sistema de coordenadas do desenho.
    bool imagePlacement(const QString& path, WorldPoint& origin, WorldPoint& u, WorldPoint& v) const;

    bool isActive() const { return m_tool != Tool::None; }
    bool isSelecting() const { return m_selecting; }
    bool isPanMode() const { return m_tool == Tool::Pan; }
    bool wantsPoint() const
    {
        return isActive() && !m_selecting && m_tool != Tool::Pan && !expectsText() && !isValueStep();
    }
    // O clique é para escolher um objeto (sem OSNAP; cursor de seleção).
    bool wantsObjectPick() const;
    // O passo atual pede só um número ou uma opção (sem clique).
    bool isValueStep() const;
    // O passo atual espera um texto livre (nome, valor de atributo...)?
    bool expectsText() const;
    // Espaço faz parte do que se digita (conteúdo de texto, valores)? Senão é Enter.
    bool spaceIsText() const;
    // Escala da tela (pixels por metro), para achar contornos com a precisão vista.
    void setViewScale(double pixelsPerMeter) { m_viewScale = pixelsPerMeter; }
    // Como achar o objeto sob um ponto (dado pela área de desenho; usado pelo MA).
    void setPicker(std::function<quint64(const WorldPoint&)> picker) { m_picker = std::move(picker); }
    // Abre a caixa de texto no desenho (TEXT/MTEXT); sem isto, o texto é pela linha de comando.
    // Chamado ao apagar objetos (no mesmo passo de desfazer): recebe os objetos apagados.
    void setErased(std::function<void(const std::vector<EntityPtr>&)> f) { m_erased = std::move(f); }
    void setTextEditor(std::function<void(const WorldPoint&)> editor) { m_textEditor = std::move(editor); }
    // Caixa de texto do MLEADER: open(canto superior esquerdo, altura, fonte, ângulo); close fecha
    // sem gravar (o texto veio pela linha de comando). O texto volta por mleaderText().
    void setMLeaderTextEditor(std::function<void(const WorldPoint&, double, const QString&, double)> open, std::function<void()> close)
    {
        m_mlEditorOpen = std::move(open);
        m_mlEditorClose = std::move(close);
    }
    void mleaderText(const QString& text);
    // Escrever numa célula de tabela (id, linha, coluna): depois do TABLE e no TABLEDIT.
    void setTableCellEditor(std::function<void(quint64, int, int)> open) { m_tbCellEditor = std::move(open); }
    // TABLE (depois da caixa Inserir tabela): já pede o ponto de inserção.
    void startTableInsert(const QString& style, int cols, int dataRows, double colWidth, int rowLines);
    // Tabela nova com título e cabeçalho do estilo, linhas com altura de rowLines linhas de texto.
    static std::shared_ptr<TableEntity> buildTable(const TableStyle& style, int dataRows, int cols, double colWidth, int rowLines,
                                                   const QString& font);
    int lastTableColumns() const { return m_tbCols; }
    int lastTableRows() const { return m_tbRows; }
    double lastTableColumnWidth() const { return m_tbColWidth; }
    int lastTableRowLines() const { return m_tbRowLines; }
    // Pede dois cantos de janela (ex.: área de impressão) e chama done.
    void startPickWindow(std::function<void(const WorldPoint&, const WorldPoint&)> done);
    // Pede pontos (um por mensagem) e chama done com todos (ex.: calculadora).
    void startPickPoints(const QStringList& prompts, std::function<void(const std::vector<WorldPoint>&)> done);
    // Pede para selecionar objetos (clique ou janela) e, no Enter, chama done com a seleção feita.
    void startSelectObjects(std::function<void()> done);
    // Comandos do InfoModel 3D (MainWindowCivilTools.cpp): pontos e textos em sequência, com prévia.
    struct CivilPick
    {
        std::function<QString()> prompt;
        std::function<bool()> valueStep;                     // o passo atual pede só texto (sem clique)
        std::function<void(const WorldPoint&, double)> point; // ponto clicado (cota do OSNAP) ou digitado (E,N[,Z])
        std::function<bool(const QString&)> text;            // texto digitado; falso = não entendeu
        std::function<void()> enter;                         // Enter vazio (sem função: termina)
        std::function<void(const WorldPoint&, std::vector<EntityPtr>&)> preview;
    };
    void startCivilPick(CivilPick pick);
    void endCivilPick(); // termina sem mensagem (o comando acabou)
    bool civilPickActive() const;
    // Pede um objeto (clique) ou um texto/opção; onText devolve false se não aceitou; Enter chama onEnter (ou termina).
    void startPickObject(const QString& promptText, std::function<void(quint64)> onPick,
                         std::function<bool(const QString&)> onText = {}, std::function<void()> onEnter = {});
    // Último ponto do comando (para ORTO e perpendicular).
    std::optional<WorldPoint> referencePoint() const;
    // Ponto de referência do ORTO (o retângulo não usa ORTO, como no AutoCAD).
    std::optional<WorldPoint> orthoReference() const;

    void pointPicked(const WorldPoint& p);
    // Texto digitado enquanto o comando está ativo. Retorna falso se for o nome de
    // outro comando (quem chamou deve cancelar este e rodar o outro).
    bool input(const QString& raw);
    static bool isCommandName(const QString& name);
    void enter(); // Enter vazio ou botão direito
    void cancel(); // Esc

    void setCursor(const WorldPoint& p);
    // Z do ponto do cursor (OSNAP num objeto com elevação), para o 3DPOLY.
    void setCursorZ(double z) { m_cursorZ = z; }
    std::vector<EntityPtr> preview() const;
    // Partes já fixadas do comando em andamento (para o OSNAP achar os pontos delas).
    std::vector<EntityPtr> snapGeometry() const;

signals:
    void message(const QString& text);
    void previewChanged();
    // LIST: mostrar as informações dos objetos selecionados.
    void listRequested();
    void attributeEditRequested(quint64 id); // ATTEDIT / EATTEDIT: abre o editor de atributos
    // CONSTRAINTBAR: mode 0 mostra, 1 esconde, 4 volta ao normal as barras destes objetos.
    void constraintBars(const std::vector<quint64>& ids, int mode);

private:
    enum class Tool {
        None, Point, Line, Polyline, Circle, Arc, Text, Rectangle, Polygon,
        Move, Copy, Rotate, Erase, Mirror, Scale, Distance, Pan,
        Block, Insert, AttDef, Explode, MatchProp, Hatch,
        Trim, Extend, Offset, Fillet, Chamfer, Array, Stretch, Viewport, PickWindow, PickPoints, PickOne,
        BParameter, BAction, BVisHide, BVisShow, BBase, // Editor de blocos (ToolManagerBlock.cpp)
        List, Ellipse, XLine, Ray, Donut, Divide, Measure, Revcloud, Boundary, Spline, Wipeout,
        Break, BreakAtPoint, Join, Lengthen, Reverse, Pedit, Overkill, Buffer, DrawOrder, SetByLayer, TextToFront, Region, Helix, LayMrg, AttSync, AttEdit, ImageAttach, Dim,
        MLeader, MLeaderEdit, MLeaderAlign, MLeaderCollect,
        Table, TableCell,
        SelectThen, // "Selecione objetos" de um comando da janela; no Enter chama a função
        Constraint, DelConstraint, AutoConstrain, ConstraintBar, // paramétrico (ToolManagerConstraint.cpp)
        MeasureGeom, // MEASUREGEOM, DIST, ID, AREA (ToolManagerMeasureGeom.cpp)
        XClip, // XCLIP (ToolManagerXClip.cpp)
        Align, // ALIGN (ToolManagerAlign.cpp)
        ArrayPath, // ARRAYPATH (ToolManagerArrayPath.cpp)
        Poly3D, // 3DPOLY (ToolManager3DPoly.cpp)
        Solid, // sólidos 3D: BOX, EXTRUDE, UNION... (ToolManagerSolid.cpp)
        CivilPick // comandos do InfoModel 3D (ToolManagerCivil.cpp)
    };
    static Tool toolFromName(const QString& name);
    static bool needsSelection(Tool tool);

    void begin(Tool tool);
    void finish();
    void prompt();
    void eraseSelection();
    void commitPolyline(bool closed);
    void applyRotation(double angle);
    void applyScale(double factor);
    void applyMirror(bool eraseOriginals);
    void reportDistance(const WorldPoint& a, const WorldPoint& b);
    std::vector<EntityPtr> transformedSelection(double dx, double dy, double angle) const;
    std::vector<EntityPtr> scaledSelection(double factor) const;
    std::vector<EntityPtr> mirroredSelection(const WorldPoint& a, const WorldPoint& b) const;
    void replaceSelection(const std::vector<EntityPtr>& replacements, const QString& description);
    std::shared_ptr<PolylineEntity> rectangle(const WorldPoint& a, const WorldPoint& b) const;
    std::shared_ptr<PolylineEntity> polygon(const WorldPoint& center, double radius, double angle) const;
    bool textInput(const QString& text); // passos de texto livre
    void createBlock();
    void explodeSelection();
    std::shared_ptr<BlockReference> insertPreview(const WorldPoint& at, double rotation) const;
    void nextInsertStep();
    void commitInsert();
    void applyMatchProps();
    void addHatchLoopsFromSelection();
    void commitHatch();

    // Variantes de CIRCLE e ARC (ToolManagerDraw.cpp)
    enum class CircleMode { CenterRadius, CenterDiameter, TwoPoints, ThreePoints, TTR, TTT };
    enum class ArcMode {
        ThreePoints, StartCenter, StartCenterAngle, StartCenterLength, CenterStart,
        StartEnd, StartEndRadius, StartEndAngle, StartEndDirection, Continue
    };
    CircleMode m_circleMode = CircleMode::CenterRadius;
    ArcMode m_arcMode = ArcMode::ThreePoints;
    std::vector<quint64> m_tanIds;
    std::vector<WorldPoint> m_tanPicks;
    WorldPoint m_arcDir;
    double m_lastCircleRadius = 1.0;
    void drawBegin();
    QString m_arcPlan; // escolha do menu: C, CA, CL, EA, ED, ER, CSA, CSL
public:
    // Itens do menu Arco: depois dos pontos, já entra na opção certa.
    // Menu Elipse: "C" = centro, "A" = arco de elipse (padrão: eixo, fim).
    void setEllipseMode(const QString& mode) { m_ellipseMode = mode == QLatin1String("C") ? 1 : mode == QLatin1String("A") ? 2 : 0; prompt(); }
    void setArcStartMode(const QString& plan) { m_arcPlan = plan; if (plan.startsWith(QLatin1Char('C')) && plan.size() == 3) { m_arcMode = ArcMode::CenterStart; prompt(); } }
private:
    bool drawPrompt(QString& text) const;
    bool drawPointPicked(const WorldPoint& p);
    bool drawInput(const QString& text, const QString& upper);
    bool drawEnter();
    bool drawPreview(std::vector<EntityPtr>& out) const;
    bool drawWantsObjectPick() const;
    bool drawIsValueStep() const;
    void addDrawn(const EntityPtr& e, const QString& description);
    void applyArcPlan();
    // Elipse (ToolManagerDraw.cpp): 0 = eixo e fim, 1 = centro, 2 = arco de elipse.
    int m_ellipseMode = 0;
    bool m_ellipseRotation = false;   // "Rotação" em vez da distância do outro eixo
    bool m_ellipseIncluded = false;   // ângulo final como ângulo incluído
    double m_ellipseStartParam = 0.0;
    std::shared_ptr<EllipseEntity> ellipseFrom(const WorldPoint& c, const WorldPoint& axisEnd, double other) const;
    std::shared_ptr<EllipseEntity> ellipseBase() const; // elipse já definida (arco: antes dos ângulos)
    double ellipseParamAt(const EllipseEntity& e, const WorldPoint& p) const;
    bool ellipsePrompt(QString& text) const;
    bool ellipsePoint(const WorldPoint& p);
    bool ellipseInput(const QString& upper, double value, bool number);
    void ellipsePreview(std::vector<EntityPtr>& out) const;
    // XLINE / RAY (ToolManagerDraw.cpp). Modo: 0 = ponto, 1 = Hor, 2 = Ver, 3 = Ang, 4 = Bissetriz, 5 = Deslocar.
    int m_xlMode = 0;
    double m_xlAngle = 0.0;
    double m_xlOffset = 1.0;
    quint64 m_xlSource = 0;
    bool xlinePrompt(QString& text) const;
    bool xlinePoint(const WorldPoint& p);
    bool xlineInput(const QString& upper, double value, bool number);
    void xlinePreview(std::vector<EntityPtr>& out) const;
    void addConstruction(const WorldPoint& base, const WorldPoint& dir);
    // DONUT, DIVIDE, MEASURE, REVCLOUD, BOUNDARY (ToolManagerDraw2.cpp).
    double m_donutInner = 0.5, m_donutOuter = 1.0;
    double m_revArc = 0.0; // comprimento do arco da nuvem (0 = automático)
    int m_revMode = 0;     // 0 = retangular, 1 = poligonal, 2 = objeto, 3 = à mão livre, 4 = modificar
    static inline int s_revType = 0;        // tipo da última nuvem (REVCLOUDCREATEMODE)
    static inline bool s_revCalligraphy = false; // estilo Caligrafia
    int m_revSub = 0;      // 0 normal; 20 estilo; 30 inverter?; 40 lado para apagar
    quint64 m_revTarget = 0;
    std::shared_ptr<PolylineEntity> m_revPending; // nuvem esperando "Reverse direction"
    bool m_revPendingReplace = false;
    double revArcLength(double perimeter) const;
    std::vector<WorldPoint> cloudPoints(const std::vector<WorldPoint>& path, bool closed, double arc) const;
    void revFinish(std::shared_ptr<PolylineEntity> cloud, quint64 replaceId);
    void revFreehandMove(const WorldPoint& p);
    quint64 m_divideId = 0;
    bool m_splineCV = false;
    int m_wipeMode = 0; // 0 = pontos, 1 = escolher polilinha, 2 = molduras // SPLINE pelos vértices de controle (senão, passa pelos pontos)
    std::shared_ptr<SplineEntity> splineFromPoints(bool closed) const;
    // Menu Spline: "CV" = vértices de controle, "FIT" = pontos de ajuste.
public:
    void setSplineMethod(bool cv) { m_splineCV = cv; prompt(); }
private:
    bool draw2Prompt(QString& text) const;
    bool draw2Point(const WorldPoint& p);
    bool draw2Input(const QString& upper, double value, bool number);
    bool draw2Enter();
    void draw2Preview(std::vector<EntityPtr>& out) const;
    void placeAlong(const Entity& e, double step, int count);
    std::shared_ptr<PolylineEntity> cloudFrom(const std::vector<WorldPoint>& loop) const;

    // TRIM, EXTEND, OFFSET, FILLET, CHAMFER, ARRAY, STRETCH (ToolManagerModify.cpp)
    void modifyBegin();
    bool modifyPrompt(QString& text) const;
    bool modifyPointPicked(const WorldPoint& p);
    bool modifyInput(const QString& text, const QString& upper);
    bool modifyEnter();
    void modifyPreview(std::vector<EntityPtr>& out) const;
    quint64 pickAt(const WorldPoint& p) const;
    void trimOrExtendAt(const WorldPoint& p);
    void applyCorner(quint64 secondId, const WorldPoint& secondPick);
    modify::CornerResult cornerResult(quint64 secondId, const WorldPoint& secondPick, bool zero) const;
    void cornerPreview(std::vector<EntityPtr>& out) const;
    void applyCornerPolyline(quint64 id);
    void commitArray();
    void commitStretch(const WorldPoint& to);

    // Editor de blocos: parâmetros, ações, visibilidade e ponto base (ToolManagerBlock.cpp)
    bool blockBegin();
    bool blockPrompt(QString& text) const;
    bool blockPointPicked(const WorldPoint& p);
    bool blockInput(const QString& text, const QString& upper);
    bool blockEnter();
    void blockPreview(std::vector<EntityPtr>& out) const;
    void createParameter();
    // MVIEW: viewport com esse contorno na folha (polygonal = guarda o contorno).
    void createViewport(const std::vector<WorldPoint>& outline, bool polygonal = true);
    quint64 m_vpClipTarget = 0; // VPCLIP: viewport que recebe o contorno (0 = MVIEW cria uma nova)
    void createAction();
    void applyVisibility(bool hide);
    QString uniqueEditorName(const QString& prefix) const;

    Document* m_doc;
    Tool m_tool = Tool::None;
    bool m_selecting = false;
    int m_step = 0;
    std::vector<WorldPoint> m_points;
    WorldPoint m_cursor;
    double m_textHeight = 2.5;
    double m_textAngle = 0.0;
    int m_polygonSides = 4;
    bool m_polygonInscribed = true;
    double m_plineWidth = 0.0;   // PLINE Width (fica para a próxima, como o PLINEWID)
    bool m_plineWidthAsk = false;

    // BLOCK
    QString m_blockName;
    // INSERT
    BlockDefPtr m_insertBlock;
    double m_insertScaleX = 1.0;
    double m_insertScaleY = 1.0;
    double m_insertRotation = 0.0;
    bool m_insertAskScale = true;    // XATTACH/INSERT com "Specify on-screen" desmarcado: não pergunta
    bool m_insertAskRotation = true;
    bool m_insertExplode = false; // paleta Blocks: Explode
    bool m_insertRepeat = false;  // paleta Blocks: Repeat Placement (até o Esc)
    std::vector<const AttributeDefinition*> m_insertAttributes;
    std::vector<AttributeValue> m_insertValues;
    // ATTDEF
    QString m_attTag;
    QString m_attPrompt;
    QString m_attDefault;
    // MATCHPROP
    EntityProps m_matchProps;
    bool m_applyingMatch = false;

    // HATCH (padrão, escala e ângulo ficam para o próximo uso, como no AutoCAD)
    QString m_hatchPattern = QStringLiteral("ANSI31");
    double m_hatchScale = 1.0;
    double m_hatchAngle = 0.0;
    std::vector<std::vector<WorldPoint>> m_hatchLoops;
    std::vector<quint64> m_hatchBoundaryIds; // objetos do contorno (hachura associativa)
    std::vector<WorldPoint> m_hatchSeeds;    // pontos clicados dentro
    bool m_hatchBySelection = false;
public:
    // Opções da hachura (aba de criação/edição de hachura no ribbon).
    QString hatchPattern() const { return m_hatchPattern; }
    double hatchScale() const { return m_hatchScale; }
    double hatchAngle() const { return m_hatchAngle; }
    bool hatchAssociative() const { return m_hatchAssociative; }
    void setHatchOptions(const QString& pattern, double scale, double angle, bool associative);
    void hatchSelectMode(); // botão "Selecionar objetos"
    void hatchPickMode();   // botão "Clicar dentro"
    bool hatchActive() const { return m_tool == Tool::Hatch; }
    // Cores do gradiente (GRADIENT): ficam para o próximo uso.
    Color gradColor1 = Color::fromIndex(5);
    // Cor da hachura de padrão escolhida na aba Hatch (Color 1); vazio = a cor atual (ByLayer...).
    std::optional<Color> hatchColor;
    Color gradColor2 = Color::fromIndex(2);
    void finishHatch() { if (m_tool == Tool::Hatch) commitHatch(); }
private:
    bool m_hatchAssociative = true;
    double m_viewScale = 1.0;

    // OFFSET (distância < 0 = "Através"), FILLET, CHAMFER, ARRAY, STRETCH
    double m_offsetDistance = -1.0;
    quint64 m_offsetSource = 0;
    quint64 m_offsetPre = 0;        // objeto já selecionado antes do comando (PICKFIRST)
    bool m_offsetErase = false;     // Apagar o original
    bool m_offsetLayerCurrent = false; // Layer: atual (senão, o do original)
    bool m_offsetMultiple = false;
    std::vector<quint64> m_offsetCreated; // para a opção Desfazer
    void offsetDistanceSet();

    // Desfazer dentro do comando (opção U de TRIM/EXTEND/FILLET/CHAMFER): guarda como
    // estavam os objetos antes de cada passo.
    std::vector<std::vector<EntityChange>> m_stepUndo;
    std::map<quint64, EntityPtr> snapshot(const std::vector<quint64>& ids) const;
    void recordStep(const std::map<quint64, EntityPtr>& before, const std::vector<quint64>& added);
    bool undoStep();
    bool m_cornerTrim = true;      // FILLET/CHAMFER: Aparar (TRIMMODE)
    bool m_cornerMultiple = false; // FILLET/CHAMFER: Múltiplo
    bool m_trimErase = false;      // TRIM/EXTEND: opção Apagar (clicar apaga)
    // TRIM/EXTEND como no AutoCAD 2021+: modo Quick (tudo corta) ou Standard (arestas escolhidas),
    // Shift troca aparar/estender, cerca (clicar no vazio), Crossing, Project, Edge.
    std::set<quint64> m_trimEdges;        // arestas escolhidas (vazio = todos os objetos)
    static inline bool s_trimStandard = false; // mOde (fica para a próxima vez, como no AutoCAD)
    static inline bool s_trimEdgeExtend = false; // Edge = Extend (só Standard)
    static inline int s_trimProjection = 1;      // 0 None, 1 UCS, 2 View
    bool m_trimChoosingEdges = false;     // selecionando arestas (cuTting edges / Boundary edges)
    int m_trimSub = 0;                    // 0 objeto; 1 opção mOde; 2 Project; 3 Edge; 10 cerca; 20/21 Crossing
    void trimBeginEdges();
    void trimApplyAt(quint64 id, const WorldPoint& p, bool extend, std::vector<quint64>* touched = nullptr);
    std::vector<modify::Prim> trimEdgesFor(quint64 target, const Box& near, bool extend) const;
    void trimFence(const std::vector<WorldPoint>& fence);
    void trimCrossing(const Box& box);
    QString trimSettingsText() const;
    void trimHoverPreview(std::vector<EntityPtr>& out) const;
    mutable quint64 m_trimCacheId = 0;
    mutable bool m_trimCacheExtend = false;
    mutable EntityPtr m_trimCacheTarget;
    mutable WorldPoint m_trimCachePoint;
    mutable std::vector<EntityPtr> m_trimCache;

    // BREAK, JOIN, LENGTHEN, REVERSE, PEDIT, OVERKILL, DRAWORDER... (ToolManagerEdit.cpp)
    bool editTool() const;
    bool editPickStep() const;
    bool editValueStep() const;
    bool editPrompt(QString& text) const;
    bool editAfterSelection();
    bool editPoint(const WorldPoint& p);
    bool editInput(const QString& text, const QString& upper);
    bool editEnter();
    bool editPeditOption(const QString& upper);
    void editJoin(const std::vector<quint64>& ids);
    void editOverkill(const std::vector<quint64>& ids);
    void editBuffer();
    double m_bufDist = 5.0;
    int m_bufSegs = 5, m_bufCap = 0, m_bufJoin = 0;
    bool m_bufDissolve = false;
    void editDrawOrder(int option, quint64 reference);
    void editLengthenApply(quint64 id, const WorldPoint& pick, std::optional<WorldPoint> dynamicEnd);
    quint64 m_editId = 0;
    WorldPoint m_breakFirst;
    int m_lenMode = 2;            // 0 = Delta, 1 = Percentual, 2 = Total, 3 = Dinâmico
    bool m_lenAngle = false;
    double m_lenDelta = 0.0, m_lenPercent = 100.0, m_lenTotal = 1.0, m_lenAngleDeg = 0.0;
    std::vector<quint64> m_peditJoin;
    int m_drawOrderOption = 3;    // 0 = acima, 1 = abaixo, 2 = frente, 3 = trás
    // HELIX: raios, altura, voltas e sentido (ficam para o próximo uso, como no CAD).
    double m_helixBase = 1.0, m_helixTop = 1.0, m_helixHeight = 1.0, m_helixTurns = 3.0;
    bool m_helixCCW = true;
    bool m_helixDiameter = false;
    void editRegion(const std::vector<quint64>& ids);
    // LAYMRG: layers a juntar e o layer de destino.
    QString m_syncBlock;
    QString m_imagePath;
    double m_imageScale = 1.0;
    std::shared_ptr<ImageEntity> imagePreview(const WorldPoint& at, double scale) const;
    QStringList m_mergeFrom;
    QString m_mergeTo;
    bool addMergeLayer(const QString& name);
    void editHelix(double height);

    // MOVE/COPY/ROTATE/SCALE com as opções do CAD (ToolManagerXform.cpp).
    bool xformTool() const;
    void xformBegin();
    bool xformPrompt(QString& text);
    bool xformInput(const QString& text, const QString& upper);
    bool xformEnter();
    bool xformPoint(const WorldPoint& p);
    bool xformPreview(std::vector<EntityPtr>& out) const;
    void xformMoveBy(const WorldPoint& d);
    void xformCopyBy(const WorldPoint& d, int items, bool fit);
    void xformRotate(double radians);
    void xformScale(double factor);
    bool m_xfSettingsShown = false;
    bool m_xfCopy = false;           // ROTATE/SCALE: opção Cópia
    double m_lastRotateDeg = 0.0;
    double m_lastScale = 1.0;
    double m_rotRefDeg = 0.0;
    double m_scaleRefLen = 1.0;
    bool m_rotRefSet = false;
    bool m_scaleRefSet = false;
    WorldPoint m_refA, m_refB;
    WorldPoint m_lastDisp{0.0, 0.0};
    bool m_copySingle = false;
    int m_copyArrayN = 3;
    bool m_copyArrayFit = false;
    std::vector<std::vector<quint64>> m_copyBatches;
    double m_filletRadius = 0.0;
    double m_chamferD1 = 0.0;
    double m_chamferD2 = 0.0;
    double m_chamferLen = 0.0;      // CHAMFER Angle: comprimento na primeira linha (CHAMFERC)
    double m_chamferAng = 0.0;      // CHAMFER Angle: ângulo em graus (CHAMFERD)
    bool m_chamferByAngle = false;  // CHAMMODE: Distance (falso) ou Angle
    int m_cornerBack = 0;           // passo a que volta depois de digitar raio/distância
    mutable quint64 m_cornerCacheId = 0;
    mutable WorldPoint m_cornerCachePoint;
    mutable bool m_cornerCacheShift = false;
    mutable std::vector<EntityPtr> m_cornerCache;
    quint64 m_firstId = 0;
    WorldPoint m_firstPick;
    bool m_arrayPolar = false;
    int m_arrayRows = 3;
    int m_arrayColumns = 4;
    double m_arrayRowSpacing = 0.0;
    double m_arrayColumnSpacing = 0.0;
    int m_arrayItems = 6;
    double m_arrayFill = 360.0;

    std::function<quint64(const WorldPoint&)> m_picker;
    std::function<void(const std::vector<EntityPtr>&)> m_erased;
    std::function<void(const WorldPoint&)> m_textEditor;
    std::function<void(const WorldPoint&, const WorldPoint&)> m_windowDone;
    std::function<void(const std::vector<WorldPoint>&)> m_pointsDone;
    QStringList m_pickPrompts;
    // Editor de blocos
    BlockParameter::Kind m_paramKind = BlockParameter::Kind::Linear;
    bool m_paramKindSet = false;
    BlockAction::Kind m_actionKind = BlockAction::Kind::Move;
    bool m_actionKindSet = false;
    quint64 m_actionParam = 0;
    double m_actionColumnSpacing = 0.0;
    double m_actionRowSpacing = 0.0;
    bool m_textByCommandLine = false;
    std::function<void()> m_selectDone;
    QString m_pickOnePrompt;
    std::function<void(quint64)> m_pickOneDone;
    std::function<bool(const QString&)> m_pickOneText;
    std::function<void()> m_pickOneEnter;
    // Seleção feita antes do comando (PICKFIRST) nos comandos de um objeto só.
    bool pickfirstBegin();

    // Multileader (ToolManagerMLeader.cpp): MLEADER, MLEADEREDIT, MLEADERALIGN.
    void mlBegin(const QString& upperName);
    bool mlPickStep() const;
    bool mlValueStep() const;
    bool mlExpectsText() const;
    bool mlPrompt(QString& text) const;
    bool mlPoint(const WorldPoint& p);
    bool mlInput(const QString& text, const QString& upper);
    bool mlTextInput(const QString& text);
    bool mlEnter();
    void mlPreview(std::vector<EntityPtr>& out) const;
    std::shared_ptr<MLeaderEntity> mlBuild(const WorldPoint& cursor) const;
    WorldPoint mlConstrain(const WorldPoint& from, const WorldPoint& p, size_t segment) const;
    void mlAskContent();
    void mlCommit(const QString& text);
    std::function<void(const WorldPoint&, double, const QString&, double)> m_mlEditorOpen;
    std::function<void()> m_mlEditorClose;
    int m_mlMode = 0;            // 0 = seta primeiro, 1 = patamar primeiro, 2 = conteúdo primeiro (fica para a próxima)
    int m_mlRemove = 0;          // MLEADEREDIT: 0 = acrescentar, 1 = remover
    MLeaderStyle m_mlStyle;      // estilo do comando (com as opções)
    std::vector<WorldPoint> m_mlLeader;
    std::optional<WorldPoint> m_mlLanding;
    std::optional<WorldPoint> m_mlCorner;
    QString m_mlTextValue;
    bool m_mlHasText = false;
    bool m_mlPreText = false;    // opção "pre enter Text": o texto vem antes da seta
    quint64 m_mlTarget = 0;      // MLEADEREDIT/ALIGN: multileader escolhido
    int m_mlReturn = 0;
    // MLEADERCOLLECT: 0 = horizontal, 1 = vertical, 2 = em linhas (Wrap).
    int m_mlCollectMode = 0;
    double m_mlCollectWidth = 0.0; // Wrap: largura máxima (0 = pelo número)
    int m_mlCollectNumber = 0;     // Wrap: blocos por linha (0 = pela largura)
    struct MlCollectResult
    {
        BlockDefinition def;
        quint64 baseId = 0;
        std::shared_ptr<MLeaderEntity> leader;
        std::vector<quint64> others;
    };
    std::optional<MlCollectResult> mlCollectBuild(const WorldPoint& at) const;

    // Paramétrico (ToolManagerConstraint.cpp).
    bool gcTool() const;
    void gcPlan();
    void gcBegin(const QString& upperName);
    bool gcAfterSelection();
    bool gcPickStep() const;
    bool gcValueStep() const;
    bool gcExpectsText() const;
    bool gcPrompt(QString& text) const;
    bool gcPoint(const WorldPoint& p);
    bool gcInput(const QString& text, const QString& upper);
    bool gcText(const QString& text);
    bool gcEnter();
    void gcPreview(std::vector<EntityPtr>& out) const;
    void gcCommit();
    void gcFill(quint64 id, std::optional<gc::CurveRef> curve, std::optional<gc::PointRef> point, const WorldPoint& at);
    std::optional<gc::PointRef> gcPickPoint(const WorldPoint& p, quint64* entityId) const;
    std::optional<gc::CurveRef> gcPickCurve(const WorldPoint& p, int slot) const;
    gc::Kind m_gcKind = gc::Kind::Coincident;
    gc::Constraint m_gcNew;
    std::vector<std::pair<int, QString>> m_gcSlots;
    int m_gcMode = 0;          // 1 = opção 2Points / Object
    bool m_gcPickKind = false; // GEOMCONSTRAINT: falta o tipo
    bool m_gcDimMenu = false;  // DIMCONSTRAINT
    bool m_gcLinear = false;   // DCLINEAR: horizontal ou vertical pela posição
    QString m_gcCmdName;

    // Medições (ToolManagerMeasureGeom.cpp).
    enum class MsMode { Ask, Distance, Radius, Angle, Area, Volume, Id, Quick };
    QString m_msCmd;
    MsMode m_msMode = MsMode::Ask;
    int m_msStep = 0;
    int m_msAdd = 0;            // 1 somar, 2 subtrair (AREA/Volume)
    double m_msTotal = 0.0;
    double m_msBaseArea = 0.0;
    bool m_msObject = false;
    bool m_msMultiple = false;
    bool m_msLengthNext = false;
    quint64 m_msLine1 = 0;
    Segment m_msSeg1;
    WorldPoint m_msCenter;
    double m_lastArea = 0.0;
    WorldPoint m_lastIdPoint;
    bool msTool() const;
    bool msSingle() const;
    void msBegin(const QString& upperName);
    bool msPickStep() const;
    bool msValueStep() const;
    bool msPrompt(QString& text) const;
    bool msPoint(const WorldPoint& p);
    bool msInput(const QString& text, const QString& upper);
    bool msEnter();
    void msPreview(std::vector<EntityPtr>& out) const;
    // XCLIP (ToolManagerXClip.cpp)
    bool apTool() const;
    bool apPickStep() const;
    bool apValueStep() const;
    bool apAfterSelection();
    bool apPrompt(QString& text) const;
    bool apPoint(const WorldPoint& p);
    bool apInput(const QString& text, const QString& upper);
    bool apEnter();
    void apPreview(std::vector<EntityPtr>& out) const;
    std::vector<EntityPtr> apItems(bool includeFirst) const;
    PathArrayParams apParams() const;
    void apApply();
    void apApplyAssociative();
    void apDefaults();
    void apFill();
    quint64 m_apPath = 0;
    std::optional<WorldPoint> m_apBase;
    bool m_apDivide = false;
    bool m_apAlign = true;
    bool m_apAssoc = true;
    // 3DPOLY
    bool p3Tool() const;
    bool p3Prompt(QString& text) const;
    bool p3Point(const WorldPoint& p);
    bool p3Input(const QString& text, const QString& upper);
    bool p3Enter();
    void p3Preview(std::vector<EntityPtr>& out) const;
    void p3Commit(bool close);
    // InfoModel 3D (ToolManagerCivil.cpp)
    CivilPick m_civ;
    bool cvPrompt(QString& text) const;
    bool cvPoint(const WorldPoint& p);
    bool cvInput(const QString& text);
    bool cvEnter();
    void cvPreview(std::vector<EntityPtr>& out) const;
    bool cvValueStep() const;
    std::vector<double> m_p3z;
    std::optional<double> m_p3NextZ;
    // Sólidos 3D (ToolManagerSolid.cpp)
    bool soTool() const;
    bool soBegin();
    bool soPrompt(QString& text) const;
    bool soPoint(const WorldPoint& p);
    bool soInput(const QString& text, const QString& upper);
    bool soEnter();
    bool soAfterSelection();
    bool soPickStep() const;
    void soPreview(std::vector<EntityPtr>& out) const;
    void soCreate(const std::shared_ptr<Entity>& e, const QString& undoName);
    void soSelect(const QString& promptText);
    void soNext(int step);
    void soFinishCommand();
    bool soValue(double v);
    std::vector<quint64> soSolids(const std::vector<quint64>& ids) const;
    QString m_soCmd;
    std::vector<double> m_soVals;
    std::vector<quint64> m_soSetA, m_soSetB;
    std::vector<std::pair<quint64, WorldPoint>> m_soPicks;
    std::optional<double> m_soNextZ;
    double m_soZ = 0.0;
    int m_soMode = 0;
    quint64 m_soObject = 0;
    double m_cursorZ = 0.0;
    int m_apCount = 0;
    double m_apSpacing = 0.0;
    bool alTool() const;
    bool alValueStep() const;
    bool alAfterSelection();
    bool alPrompt(QString& text) const;
    bool alPoint(const WorldPoint& p);
    bool alInput(const QString& text, const QString& upper);
    bool alEnter();
    void alPreview(std::vector<EntityPtr>& out) const;
    void alApply(bool scaleObjects);
    bool xcTool() const;
    bool xcPickStep() const;
    bool xcValueStep() const;
    bool xcAfterSelection();
    bool xcPrompt(QString& text) const;
    bool xcPoint(const WorldPoint& p);
    bool xcInput(const QString& text, const QString& upper);
    bool xcEnter();
    void xcPreview(std::vector<EntityPtr>& out) const;
    void xcApply(const std::vector<WorldPoint>& world);
    std::vector<quint64> m_xcRefs;
    bool m_xcInvert = false;
    void msDone();
    void msReportDistance(const WorldPoint& a, const WorldPoint& b);
    void msReportArea(double area, double perimeter);
    bool msObjectArea(const Entity& e, double& area, double& perimeter) const;
    void msFinishPolygon();
    std::vector<quint64> m_gcBarIds;
    double m_acTolerance = 0.05; // AUTOCONSTRAIN: tolerâncias (como o CAD)
    double m_acAngle = 1.0;

    // Tabelas (ToolManagerTable.cpp): -TABLE, TABLEDIT e operações de célula.
    void tbBegin(const QString& upperName);
    bool tbPickStep() const;
    bool tbValueStep() const;
    bool tbExpectsText() const;
    bool tbPrompt(QString& text) const;
    bool tbPoint(const WorldPoint& p);
    bool tbInput(const QString& text, const QString& upper);
    bool tbEnter();
    void tbPreview(std::vector<EntityPtr>& out) const;
    std::shared_ptr<TableEntity> tbBuild(const WorldPoint& at) const;
    std::function<void(quint64, int, int)> m_tbCellEditor;
    QString m_tbStyle;
    int m_tbCols = 5;
    int m_tbRows = 1;
    double m_tbColWidth = 63.5;
    int m_tbRowLines = 1;
    int m_tbOp = 0;              // TABLEDIT e operações de célula
    QString m_tbOpName;
    quint64 m_tbTarget = 0;
    int m_tbRow = -1, m_tbCol = -1;

    // Cotas (ToolManagerDim.cpp).
    enum class DimCmd { Linear, Aligned, Angular, Radius, Diameter, Ordinate, Continue, Baseline, Smart, Arc, Jogged };
    bool dimLocationStep() const;
    static DimCmd dimCmdFromName(const QString& upper);
    void dimBegin();
    bool dimPickStep() const;
    bool dimValueStep() const;
    bool dimPrompt(QString& text) const;
    bool dimPoint(const WorldPoint& p);
    bool dimInput(const QString& text, const QString& upper);
    bool dimTextInput(const QString& text);
    bool dimEnter();
    void dimPreview(std::vector<EntityPtr>& out) const;
    void dimCommit(const std::shared_ptr<DimensionEntity>& d);
    void dimUndoLast();
    std::shared_ptr<DimensionEntity> dimAt(const WorldPoint& p) const;
    std::shared_ptr<DimensionEntity> dimChained(const WorldPoint& p) const;
    QString dimMeasuredText(const DimensionEntity& d) const;
    bool dimObjectGeometry(quint64 id, const WorldPoint& pick, int& kind, WorldPoint& a, WorldPoint& b, WorldPoint& c,
                           double& r) const;
    DimCmd m_dimCmd = DimCmd::Linear;
    std::pair<WorldPoint, WorldPoint> m_dimArcFull; // DIMARC: pontas do arco inteiro (opção Parcial)
    std::shared_ptr<DimensionEntity> m_dimProto;
    QString m_dimText;
    bool m_dimHasTextAngle = false;
    double m_dimTextAngle = 0.0;
    int m_dimFixed = 0; // linear: 0 = automático, 1 = horizontal, 2 = vertical, 3 = girada
    double m_dimRotation = 0.0;
    int m_dimOrdMode = 0; // ordenada: 0 = automático, 1 = X, 2 = Y
    std::optional<WorldPoint> m_dimQuadrant;
    bool m_dimAngularLines = false;
    int m_dimReturnStep = 2;
    quint64 m_dimLastId = 0; // última cota criada (para DIMCONTINUE / DIMBASELINE)
    quint64 m_dimBaseId = 0;
    std::vector<quint64> m_dimCreated;
};
