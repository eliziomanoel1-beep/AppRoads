#pragma once

#include <functional>

#include "CivilDesign.h"

#include "BlockDialogs.h"
#include "Document.h"
#include "Dxf.h"
#include "DrawingView.h"
#include "Geometry.h"

#include <QMainWindow>
#include <QSet>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <vector>

class CommandLine;
class Document;
class DrawingView;
class PropertiesPanel;
class QAction;
class QComboBox;
class QDoubleSpinBox;
class QCheckBox;
class QDockWidget;
class QLabel;
class QTableWidget;
namespace sections {
struct Group;
}
namespace landxml {
struct ParcelDef;
}
class QMenu;
class QTabBar;
class QTimer;
class QToolButton;
class Ribbon;
class QStackedWidget;
class StartPage;
class TextEditor;
class ToolManager;

class QHBoxLayout;
class QFileSystemWatcher;
class QTreeWidget;
class QTreeWidgetItem;
namespace surfdrain {
struct Drain;
}
namespace drainage {
struct Culvert;
}
namespace linkeddata {
struct Shortcut;
}

namespace grading {
struct Grading;
}
namespace pipes {
struct Network;
}
namespace corridor {
struct Assembly;
struct Corridor;
struct Intersection;
}

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(QWidget* parent = nullptr);

    // Roda um arquivo de script: um comando ou entrada por linha (linha vazia = Enter).
    bool runScript(const QString& path);
    DrawingView* view() const { return m_view; }
    Document* document() const { return m_doc; }

    // Arquivos (DXF)
    void newDrawing();
    bool openDrawing(QString path = QString());
    bool saveDrawing();
    bool saveDrawingAs(QString path = QString());
    bool saveDrawingAsVersion(QString path, std::optional<DxfVersion> version);
    void showStartPage() { showStart(); }

signals:
    void lockFadeChanged();
    void xrefFadeChanged();

protected:
    // Teclas digitadas fora de um campo de texto vão para a linha de comando.
    bool eventFilter(QObject* watched, QEvent* event) override;
    void closeEvent(QCloseEvent* event) override;

private:
    void createActions();
    void createMenus();
    void createRibbon();
    void createStatusBar();
    void runCommand(const QString& text);
    void runFromMenu(const QString& command);
    bool runModeCommand(const QString& name, const QString& args);
    void undo();
    void undoTo(int index); // volta (ou refaz) até esse ponto do histórico
    void createQuickAccess();
    void redo();
    void onEscape();
    void updateCursorLabel(double east, double north);
    void updateScaleLabel(double pixelsPerMeter);
    void updateSelectionLabel();
    void showHelp();
    void changeLanguage(const QString& code);
    void openLayerManager();
    void showProperties();
    void insertBlockFromRibbon();
    void refreshLayerCombo();
    void refreshPropertyCombos();
    bool maybeSave();
    void openOsnapSettings();
    void openOptions(int tab = -1); // OPTIONS (OP)
    void applyOptions(bool startup = false);
    void autosaveNow();
    QMenu* createOsnapMenu(bool override);
    bool trySnapOverride(const QString& word);
    void startTextEditor(const WorldPoint& position, quint64 editId);
    void editEntity(quint64 id);
    void editAttributes(quint64 id);
    void writeBlock(); // WBLOCK
    // Referências externas (XATTACH, XREF, -XREF).
    QString hostDir() const;
    // dialog: mostra a janela Attach External Reference já com o arquivo (DesignCenter, XATTACH /D arquivo).
    void attachXref(const QString& file = QString(), bool dialog = false);
    bool reloadXref(const QString& name);
    void xrefManager();
    void attachImageDialog();
    void showCompassMenu(const QPoint& globalPos);
    void showViewportControlMenu(int which, const QPoint& globalPos);
    bool visualStyleCommand(const QString& name, const QString& args); // VSCURRENT, VISUALSTYLES, HIDE, XRAY
    void refreshVisualStyleCombo();
    bool rotateViewTo(const QString& value); // "N", "S", "L/E", "O/W" ou graus
    void updateTitle();
    // Layouts (folhas)
    void refreshLayoutTabs();
    void switchToSpace(int space);
    void showLayoutTabMenu(const QPoint& pos);
    void fillLayoutListMenu(QMenu* menu);
    void pageSetup(int layoutId);
    // Impressão
    void plotDialog(int space, const PlotSettings* restore = nullptr, bool pageSetupMode = false);
    void publishDialog();
    bool plotSpaces(const std::vector<int>& spaces, const QString& pdfPath, bool usePrinterOfFirst);
    QString suggestedPdfPath(const QString& suffix) const;
    void refreshViewportScale();
    void applyViewportScale(const QString& text);
    // Lista de escalas (anotação e viewport), com "Personalizada..." e "Editar lista...".
    QStringList scaleList() const;
    void fillScaleCombos();
    void onScaleComboActivated(QComboBox* combo, int index);
    void editScaleList();
    bool askCustomScale(QString& out);
    bool runLayoutCommand(const QString& name, const QString& args);
    // Área de transferência, seleção e menu do botão direito (MainWindowEdit.cpp)
    bool runEditCommand(const QString& name, const QString& args);
    // Ferramentas de layer pelo objeto (LAYISO, LAYOFF, LAYFRZ, LAYLCK...).
    void layerTool(const QString& name);
    // Sem nada selecionado: pede "Selecione objetos" e roda again() no Enter (as duas ordens, como no CAD).
    bool askSelection(std::function<void()> again);
    std::vector<Layer> m_layIsoSaved; // estado antes do LAYISO (para o LAYUNISO)
    std::vector<std::vector<Layer>> m_layerPrevious; // LAYERP: as configurações de layer antes de cada mudança
    void layerCommand(const QString& name);
    void layerWalk();
    void adjustImages();
    std::shared_ptr<std::function<void()>> m_layerDelStep;
    void pushLayerPrevious() { m_layerPrevious.push_back(m_doc->layers()); if (m_layerPrevious.size() > 50) m_layerPrevious.erase(m_layerPrevious.begin()); }
    void showDrawingContextMenu(const QPoint& globalPos);
    void copyToClipboard(bool cut, bool askBase);
    void pasteFromClipboard(int mode); // 0 = no ponto, 1 = coordenadas originais, 2 = como bloco
    void pasteSpecial();               // PASTESPEC: escolhe o formato do que está na área de transferência
    bool pasteImage(const QImage& image); // salva a imagem copiada como PNG e insere
    void selectSimilar();
    void quickSelect();
    void countSelection();
    void isolateObjects(int mode);     // 0 = isolar, 1 = esconder, 2 = mostrar tudo
    void drawOrder(bool front);
    void updateUnitsButton();
    void unitsDialog();
    void geographicLocation();
    // Civil (MainWindowCivil.cpp): LandXML e Prospector.
    void createCivil();
    void importLandXml(QString path);
    void civilZoom(const QString& key, bool select); // key: arquivo LandXML ou a marca de um objeto
    void refreshCivil();
    void showCivilInfo(QTreeWidgetItem* item);
    void civilReport(int kind, const QString& title);
    void objectViewer(const QString& names = QString());
    QTreeWidget* m_explorerInfo = nullptr;
    QString m_civilSignature;
    int m_civilVersion = 0;
    void exportDrawing(const QString& format, QString path);
    // GIS (MainWindowGis.cpp): MAPIMPORT, MAPEXPORT, MAPIINSERT. dialog = falso: direto, sem janela.
    bool gisCommand(const QString& name, const QString& args);
    bool gisModelReady(const QString& command);
    void mapImport(QString path, bool dialog);
    void mapExport(QString path, bool dialog);
    void mapImageInsert(QString path, bool dialog);
    QDockWidget* m_prospectorDock = nullptr;
    QTreeWidget* m_prospector = nullptr;
    std::map<QString, QByteArray> m_civilShown;
    bool m_civilRefreshQueued = false;
    void geoMap(const QString& option);

    Document* m_doc = nullptr;
    ToolManager* m_tools = nullptr;
    DrawingView* m_view = nullptr;     // janela ativa
    DrawingView* m_mainView = nullptr; // a primeira (fica sempre)
    std::vector<DrawingView*> m_views; // todas (tela dividida)
    QWidget* m_viewArea = nullptr;
    QString m_vportsConfig = QStringLiteral("1");
    bool m_quietVports = false;
    void connectView(DrawingView* view);
    void setActiveView(DrawingView* view);
    bool setViewportConfig(const QString& config);
    void viewportsDialog(); // VPORTS sem opção
    CommandLine* m_commandLine = nullptr;
    Ribbon* m_ribbon = nullptr;
    PropertiesPanel* m_properties = nullptr;
    QDockWidget* m_propertiesDock = nullptr;
    QDockWidget* m_quickCalcDock = nullptr;
    class QuickCalc* m_quickCalc = nullptr;
    QDockWidget* m_designCenterDock = nullptr;
    class DesignCenter* m_designCenter = nullptr;
    bool m_calPending = false; // CAL esperando a expressão
    bool runCal(const QString& expression); // calcula e, se um comando espera, entrega o resultado
    void showQuickCalc();
    void showFindReplace(const QString& text = QString());
    class FindReplaceDialog* m_findDialog = nullptr;
    void showDesignCenter(); // ADCENTER / Ctrl+2
    // RENAME / -RENAME (MainWindowRename.cpp)
    void renameDialog();
    void startRenameCommand();
    bool renameInput(const QString& text);
    // AUDIT (MainWindowAudit.cpp)
    void startAuditCommand();
    bool auditInput(const QString& text);
    void runAudit(bool fix);
    int m_auditStep = 0;
    int renameObjects(Document::NamedKind kind, const QString& oldName, const QString& newName);
    int m_renameStep = 0; // -RENAME: 1 tipo, 2 nome antigo, 3 nome novo
    Document::NamedKind m_renameKind = Document::NamedKind::Layer;
    QString m_renameOld;
    QDockWidget* m_blocksDock = nullptr;
    class BlocksPalette* m_blocksPalette = nullptr;
    void showBlocksPalette(int tab); // INSERT / BLOCKSPALETTE: 0 atual, 1 recentes, 2 favoritos, 3 bibliotecas
    int m_scriptDepth = 0;            // rodando um script: INSERT fica na linha de comando (como no AutoCAD)
    // Editor de blocos (BEDIT)
    void blockEditor(const QString& name = QString(), bool ask = true); // sem nome: janela Edit Block Definition (com o selecionado marcado)
    bool blockSave(const QString& saveAsName = QString());
    bool blockClose(bool askToSave = true);
    void blockVisibilityStates();
    void refreshBlockEditorUi();
    QComboBox* m_visStateCombo = nullptr;
    // Aba de contexto da hachura (criar / editar)
    QString m_hatchTab;
    QComboBox* m_hatchPatternCombo = nullptr;
    QDoubleSpinBox* m_hatchScaleSpin = nullptr;
    QDoubleSpinBox* m_hatchAngleSpin = nullptr;
    QCheckBox* m_hatchAssocCheck = nullptr;
    QToolButton* m_gradButtons[2] = {nullptr, nullptr};
    void pickGradientColor(int which);
    bool m_updatingHatchUi = false;
    bool m_hatchTabShown = false;
    void refreshHatchUi();
    void applyHatchOptions();
    std::vector<quint64> selectedHatches() const;
    QString m_blockEditorTab;
    // BLOCK (janela Block Definition) e REFEDIT (editar bloco no próprio desenho).
    BlockDefinitionState m_blockState;
    void blockDefinition(bool fresh);
    void finishBlockDefinition();
    struct RefEditState
    {
        bool active = false;
        quint64 refId = 0;
        EntityPtr ref;
        QString block;
        Affine transform;
        double elevation = 0.0;
        int space = 0;
        std::set<quint64> pieces;
    };
    RefEditState m_refEdit;
    QString m_refEditTab;
    // Abas de contexto da folha (Layout e Layout Tools).
    QString m_layoutTab, m_layoutToolsTab;
    bool m_layoutRibbonShown = false;
    void createLayoutRibbon();
    void refreshLayoutRibbon();
    void withViewport(const QString& prompt, std::function<void(quint64)> then);
    void placeLayoutElement(const QString& baseName, std::vector<EntityPtr> parts, const QString& description,
                            std::function<void(BlockReference&)> setup = nullptr);
    // Norte ligado a uma viewport: gira junto com a vista dela (MainWindowLayoutTools.cpp).
    void linkNorthArrow(quint64 arrowId, bool link);
    void updateNorthArrows();
    bool m_updatingNorth = false;
    // Matriz associativa no caminho (MainWindowArray.cpp): refeita quando o caminho muda.
    void updatePathArrays();
    bool m_updatingArrays = false;
    std::map<QString, std::pair<QByteArray, const void*>> m_arraySig;
    void northArrow(int style);  // NORTHARROW
    void scaleBar(int style);    // SCALEBAR
    void layerLegend();          // LEGEND
    void viewportClip();         // VPCLIP
    void refEdit();
    void refSet(bool add);
    void refClose(bool save);

    QLabel* m_coordLabel = nullptr;
    QLabel* m_scaleLabel = nullptr;
    // Abas de layout: várias selecionadas (Ctrl / Shift + clique), aba anterior.
    std::set<int> m_selectedLayouts;
    int m_layoutAnchor = -1;
    int m_previousSpace = 0;
    QToolButton* m_modelTab = nullptr; // aba Model, fixa à esquerda (não rola)
    std::vector<int> layoutsForAction(int clickedId) const;
    void moveOrCopyLayouts(const std::vector<int>& ids);
    // Barra de status personalizável (menu ☰ no canto direito).
    struct StatusItem
    {
        QString key;
        QString label;
        QWidget* widget = nullptr;
        bool contextual = false; // só aparece quando faz sentido (viewport na folha)
    };
    std::vector<StatusItem> m_statusItems;
    std::vector<QToolButton*> m_statusToggles;
    QToolButton* m_modelButton = nullptr;
    bool statusItemShown(const QString& key) const;
    void applyStatusItems();
    void setCompactStatus(bool compact);
    QLabel* m_selectionLabel = nullptr;
    QTabBar* m_layoutTabs = nullptr;
    QComboBox* m_vpScaleCombo = nullptr;
    QToolButton* m_vpLockButton = nullptr;
    int m_scriptButtons = 0; // teste de mouse por script
    quint64 targetViewport() const; // ativa ou selecionada
    void toggleViewportLock(int mode); // 1 trava, 0 destrava, -1 inverte
    bool m_updatingTabs = false;
    QComboBox* m_layerCombo = nullptr;
    QComboBox* m_layerStateCombo = nullptr;
    QComboBox* m_textStyleCombo = nullptr;
    class RibbonPanel* m_referencePanel = nullptr;
    void refreshTextStyleCombo();
    // Estilos de cota (DIMSTYLE): gerenciador e a lista do estilo atual no ribbon.
    void openDimStyles();
    void refreshDimStyleCombo();
    std::vector<QComboBox*> m_dimStyleCombos;
    void openMLeaderStyles();
    void refreshMLeaderStyleCombo();
    std::vector<QComboBox*> m_mleaderStyleCombos;
    // Tabelas: caixa Inserir tabela, gerenciador de estilos, escrever nas células, exportar.
    void insertTable();
    void openTableStyles();
    void refreshTableStyleCombo();
    void editTableCell(quint64 id, int row, int col);
    void exportTable();
    // Paramétrico: gerenciador de parâmetros e edição do valor de uma cota paramétrica.
    void openParameters();
    void editConstraintValue(int index);
    void deleteConstraint(int index);
    std::vector<QComboBox*> m_tableStyleCombos;
    quint64 m_tableEditId = 0;
    int m_tableRow = 0, m_tableCol = 0;
    void openTextStyles();
    class QSlider* m_fadeSlider = nullptr;
    QToolButton* m_fadeButton = nullptr;
    void refreshLayerStateCombo();
    void openLayerStates();
    void setLockFade(int percent); // negativo = desligado
    void setXrefFade(int percent); // XDWGFADECTL: negativo = desligado
    QComboBox* m_colorCombo = nullptr;
    QComboBox* m_linetypeCombo = nullptr;
    QComboBox* m_lineweightCombo = nullptr;

    QAction* m_gridAction = nullptr;
    QAction* m_gridLabelsAction = nullptr;
    QAction* m_snapAction = nullptr;
    QAction* m_orthoAction = nullptr;
    QAction* m_osnapAction = nullptr;
    QAction* m_lwtAction = nullptr;
    QAction* m_polarAction = nullptr;
    QAction* m_isoAction = nullptr;
    QAction* m_dynAction = nullptr;
    QAction* m_cycleAction = nullptr;
    QComboBox* m_annoScaleCombo = nullptr;
    QToolButton* m_unitsButton = nullptr;
    // Workspaces (Drafting & Annotation / 3D Modeling) e abas 3D (MainWindow3D.cpp).
    void create3DRibbon();
    void createWorkspaceButton(QWidget* bar, QLayout* row);
    void setWorkspace(int workspace);
    bool is3DPending(const QString& name) const;
    int m_workspace = 0;
    QStringList m_tabs2D, m_tabs3D, m_tabsCivil;
    void createCivilRibbon();
    bool isCivilPending(const QString& name) const;
    // Drenagem (MainWindowDrainage.cpp): bueiros DNIT IPR-736.
    bool runDrainageCommand(const QString& name, const QString& args);
    void culvertDialog(const drainage::Culvert* preset, quint64 editId, bool sizing);
    void saveCulvert(const drainage::Culvert& c, const QString& oldFile, const QString& what);
    bool culvertGripCommit(quint64 id, const EntityPtr& result);
    void culvertStudy();
    void culvertSections();
    void culvertExcavation();
    void importCatchments();
    void culvertParts(bool heads);
    std::vector<quint64> selectedCulverts() const;
    std::vector<std::pair<quint64, drainage::Culvert>> culverts(bool selectedOnly) const;
    void culvertCheck();
    void culvertReport();
    void drainageLibrary();
    // Drenagem superficial (MainWindowSurfaceDrainage.cpp): sarjetas, valetas, descidas, caixas... DNIT IPR-736.
    bool runSurfaceDrainageCommand(const QString& name, const QString& args);
    void surfaceDrainLibrary(const QString& start, quint64 editId);
    void sizeSurfaceDrains();
    void saveSurfaceDrain(const surfdrain::Drain& drain, const QString& oldFile, const QString& what);
    bool surfaceDrainGripCommit(quint64 id, const EntityPtr& result);
    void surfaceDrainsErased(const std::vector<EntityPtr>& erased);
    void drawSurfaceDrain(const surfdrain::Drain& start);
    void surfaceDrainFromObject(const surfdrain::Drain& start);
    std::vector<quint64> selectedSurfaceDrains() const;
    // Comandos de criação do InfoModel 3D (MainWindowCivilTools.cpp): pontos, superfícies, alinhamentos, perfis.
    bool civilCommand(const QString& name, const QString& args);
    // Troca itens do civil (LandXML vazio = apaga) e refaz os objetos deles (e as vistas de perfil ligadas).
    // Falso (com aviso) se algum item é uma referência do Linked Data: só muda no desenho de origem.
    bool applyCivil(const std::map<QString, QByteArray>& changes, const QString& what, bool zoom);
    std::vector<std::pair<QString, QString>> civItemList(const QString& kind) const; // arquivo, nome
    QStringList civNameList(const QString& kind) const;
    QString selectedCivilFile(const QString& kind) const;
    void civAddPoints(const QString& group, std::vector<civildesign::CogoPoint> pts, const QString& what);
    void civCreatePoints();
    void civImportPoints(QString path);
    void civCreatePointGroup();
    void civEditPoints();
    void civEditPointGroups();
    void civCreateSurface(bool fromPoints);
    void civEditSurface();
    void civAlignmentLayout();
    void civAlignmentFromObject();
    void civOffsetAlignment();
    void civEditAlignment();
    void civSurfaceProfile();
    void civProfileView(const QString& alignmentFile);
    void civProfileLayout();
    void civEditProfile();
    void civEditProfileView();
    // Estilos dos objetos de civil (MainWindowCivilStyles.cpp).
    void civStyles(const QString& kind);
    void refreshCivilSettings();
    QTreeWidget* m_civilSettings = nullptr;
    void civAlignmentProperties();
    void civObjectStyle(const QString& file, bool editStyle);
    void civEditLabels(const QString& file);
    // Linked Data (MainWindowLinkedData.cpp): objetos compartilhados pela pasta comum do projeto.
    std::shared_ptr<struct LinkedDataState> m_linked;
    void createLinkedData();
    bool linkedCommand(const QString& name, const QString& args);
    QStringList linkedFolders() const;
    void linkedScan(bool wait);
    void linkedScanned(const QStringList& folders, const QString& project, const std::vector<linkeddata::Shortcut>& list);
    void linkedTick();
    void linkedSetFolder(QString path);
    void linkedAssociate(bool on);
    void linkedCreate(const QString& args, QStringList files);
    void linkedPublish(); // ao salvar o desenho
    void linkedReference(const QString& args, QStringList ids);
    void linkedSync(const QStringList& ids, bool automatic);
    void linkedPromote(const QString& file);
    void fillLinkedTree();
    bool linkedMenu(QTreeWidgetItem* item, const QPoint& at);
    void linkedObjectMenu(QMenu& menu, const QString& file);
    std::set<QString> civilFilesShown() const; // itens do civil com objeto no desenho
    void civStationTracker(const QString& arg);
    // Sample lines e vistas de seção (MainWindowSections.cpp).
    QString civPickSampleGroup(const QString& command);
    bool civSampleGroupDialog(sections::Group& g, bool create);
    void civCreateSampleLines();
    void civEditSampleLines();
    void civCreateSectionViews(bool multiple);
    void civEditSectionView();
    // Lotes (MainWindowParcels.cpp).
    std::vector<landxml::ParcelDef> civSiteParcels(const QString& site) const;
    bool civParcelNaming(const QString& title, QString& site, QString& prefix, int& start, QString& desc, bool* erase);
    void civParcelsFromObjects();
    void civParcelByLayout();
    void civEditParcel();
    // Análise de superfície e gota d'água (MainWindowSurfaceAnalysis.cpp).
    void civAnalyzeSurface();
    void civWaterDrop();
    // Rótulos avulsos, tabelas e consultas (MainWindowAnnotations.cpp).
    void civAddLabels();
    void civAddTables();
    void civInquiry();
    int m_inquiryType = 0;
    // Feature lines e gradings (MainWindowGrading.cpp).
    void civCreateFeatureLines();
    void civEditFeatureLine();
    void civGradingTools();
    void civEditGrading();
    std::vector<std::pair<QString, QString>> civFeatureLines() const; // arquivo, nome
    bool civSelectedFeatureLine(QString& file, QString& name) const;
    bool civGradingDialog(grading::Grading& g, bool& makeSurface, const QString& title);
    // Seção-tipo, superelevação, corredor e interseção (MainWindowCorridor.cpp).
    QString civChooseItem(const QString& title, const std::function<bool(const QByteArray&)>& is);
    bool civAssemblyDialog(corridor::Assembly& a, const QString& title);
    void civCreateAssembly();
    void civEditAssembly();
    void civSuperelevation();
    bool civCorridorDialog(corridor::Corridor& c, bool& makeSurface, const QString& title);
    void civApplyCorridor(const corridor::Corridor& c, bool makeSurface, const QString& oldFile, const QString& what);
    void civCreateCorridor();
    void civEditCorridor();
    bool civIntersectionDialog(corridor::Intersection& in, const QString& title);
    void civApplyIntersection(corridor::Intersection in, const QString& oldFile, const QString& what);
    void civCreateIntersection();
    void civEditIntersection();
    bool civNetworkDialog(pipes::Network& n, const QString& title, bool full, bool* layout);
    bool civApplyNetwork(pipes::Network n, const QString& oldFile, const QString& what);
    void civLayoutNetwork(const pipes::Network& start, const QString& oldFile);
    void civCreateNetwork();
    void civEditNetwork();
    void civExportTable(QTableWidget* t, const QString& suggested);
    void civShowTable(const QString& title, const QStringList& headers, const std::vector<QStringList>& rows, const QString& note,
                      const QString& csvName);
    void civVolumesDashboard();
    void civComputeMaterials();
    void civQuantityTakeoff();
    void civDesignChecks();
    // Poligonal e irradiações (MainWindowSurvey.cpp).
    void civSurveyTools();
    void civApplyGrading(const grading::Grading& g, bool makeSurface, const QString& oldFile, const QString& what);
    void updateStationTracker(double east, double north);
    int m_stationTracker = 0;            // 0 desligado, 1 todos os alinhamentos, 2 só o escolhido
    QString m_trackerAlignment;
    QLabel* m_trackerLabel = nullptr;
    std::shared_ptr<struct StationTrackerCache> m_trackerCache;
    QString civCopyStyle(const QString& kind, const QString& from, std::map<QString, QByteArray>& changes, QWidget* parent);
    QString civSelectedObjectFile() const;
    QStringList civLayerNames() const;
    // Abre o editor do estilo (kind, name); devolve o nome final (ou vazio se cancelou).
    QString civEditStyle(const QString& kind, const QString& name, std::map<QString, QByteArray>& changes);
    QToolButton* m_workspaceButton = nullptr;
    QList<QAction*> m_workspaceActions;
    QComboBox* m_visualStyleCombo = nullptr;
    int m_coordMode = 0; // barra de status: 0 = E/N, 1 = E/N e lat/long, 2 = lat/long
    // Sistema de coordenadas (COORDSYS / CONVCOORD).
    void coordSystemDialog();
    void convertCoordsDialog(const WorldPoint* picked = nullptr);
    void listSelection();
    QAction* m_commandLineAction = nullptr;
    QList<QAction*> m_languageActions;

    TextEditor* m_textEditor = nullptr;
    quint64 m_editingTextId = 0; // 0 = texto novo
    bool m_mleaderEditing = false; // a caixa de texto é do MLEADER (o texto volta para o comando)
    bool m_mleaderClosing = false;
    WorldPoint m_textPosition;
    QString m_lastFont = QStringLiteral("Arial");
    double m_lastTextHeight = 2.5;
    bool m_lastBold = false;
    bool m_lastItalic = false;
    QString m_filePath; // arquivo aberto (vazio = desenho novo ainda sem nome)
    QTimer* m_autosaveTimer = nullptr;
    int m_optionsTab = 0;

    // Abas de arquivos (como no CAD): a primeira é a tela Start. O desenho da aba ativa
    // fica sempre em m_doc; os outros ficam guardados em DocTab::store.
    struct DocTab
    {
        std::unique_ptr<Document> store;
        QString path;
        QString untitled; // "Drawing2.dxf" enquanto não foi salvo
        DrawingView::ViewMemo view;
        QString vports = QStringLiteral("1");          // divisão da tela (VPORTS) deste desenho
        std::vector<DrawingView::ViewMemo> otherViews; // vistas das outras janelas da divisão
    };
    std::vector<DocTab> m_docTabs;
    int m_currentDoc = 0;
    int m_untitledCount = 1;
    QTabBar* m_fileTabs = nullptr;
    QStackedWidget* m_centerStack = nullptr;
    StartPage* m_startPage = nullptr;
    QWidget* m_canvas = nullptr;
    bool m_updatingFileTabs = false;
    bool m_propsBeforeStart = true; // painel Propriedades aberto antes da tela Start
    void createFileTabs(QWidget* canvas);
    void refreshFileTabs();
    void showStart();
    void showDrawing();
    bool startShown() const;
    void activateDoc(int index);
    int addDocTab(); // novo desenho vazio numa aba nova; já ativa
    bool closeDocTab(int index);
    QString currentDocName() const;
    bool currentDocIsBlank() const;
    void saveThumbnail();
    QString m_lastCommand;
    QString m_pendingCommand; // comando esperando a opção (ZOOM, SNAP, GOTO...)
    bool m_updatingCombos = false;
};
