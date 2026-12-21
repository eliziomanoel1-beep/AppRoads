#pragma once

#include "Entity.h"
#include "Dimension.h"
#include "MLeader.h"
#include "Table.h"
#include "Constraint.h"
#include "Units.h"

#include <QObject>
#include <memory>
#include <QUndoStack>

#include <functional>
#include <map>
#include <optional>
#include <set>
#include <utility>
#include <vector>

// Configuração de página (PAGESETUP / PLOT), guardada em cada layout e no Model.
struct PlotSettings
{
    enum class Area { Layout, Extents, Display, Window };
    QString device = QStringLiteral("PDF");  // "PDF" ou nome de uma impressora do Windows
    QString paper = QStringLiteral("A3");    // só no Model (o layout usa o papel dele)
    double paperWidth = 420.0;               // mm, já na orientação escolhida (Model)
    double paperHeight = 297.0;
    Area area = Area::Layout;                // Model: Extents
    WorldPoint window1, window2;             // área "Janela"
    bool fit = false;                        // ajustar ao papel
    double scaleDenominator = 1.0;           // 1:N (Model em metros: 1 mm no papel = N/1000 m)
    bool center = true;
    double offsetX = 0.0, offsetY = 0.0;     // mm
    QString penTable = QStringLiteral("monochrome.ctb"); // tabela de penas (CTB)
    bool usePenTable = true;
    bool lineweights = true;                 // imprimir com espessuras de linha
    bool operator==(const PlotSettings&) const = default;
};
PlotSettings defaultModelPlot();

// Folha de impressão (layout): tamanho do papel em milímetros e margem.
struct LayoutDef
{
    int id = 1;
    QString name = QStringLiteral("Layout1");
    QString paper = QStringLiteral("A3");
    double paperWidth = 420.0;  // já na orientação escolhida
    double paperHeight = 297.0;
    double margin = 10.0;       // área de impressão = papel menos a margem
    bool initialized = false;   // já ganhou a viewport inicial
    PlotSettings plot;          // configuração de página
};

// Tamanhos de papel (ISO A, em mm, retrato).
struct PaperSize
{
    const char* name;
    double width;
    double height;
};
const std::vector<PaperSize>& paperSizes();

// Tabelas do desenho: layers, layer atual, definições de blocos e layouts.
struct DocTables
{
    std::vector<Layer> layers;
    QString currentLayer = QStringLiteral("0");
    std::vector<LayerState> layerStates;
    std::vector<LayerFilter> layerFilters;
    QString coordSystem; // sistema de coordenadas (geo::CoordSystem::key; vazio = não definido)
    std::vector<TextStyle> textStyles{TextStyle()};
    QString currentTextStyle = QStringLiteral("Standard");
    std::vector<DimStyle> dimStyles = DimStyle::defaults();
    QString currentDimStyle = QStringLiteral("ISO-25");
    std::vector<MLeaderStyle> mleaderStyles = {MLeaderStyle()};
    QString currentMLeaderStyle = QStringLiteral("Standard");
    std::vector<TableStyle> tableStyles = {TableStyle()};
    QString currentTableStyle = QStringLiteral("Standard");
    std::vector<gc::Constraint> constraints; // desenho paramétrico (só o Model e a folha)
    std::vector<gc::UserParam> userParams;
    std::map<QString, BlockDefPtr> blocks; // chave: nome em maiúsculas
    std::vector<LayoutDef> layouts{LayoutDef()};
    PlotSettings modelPlot = defaultModelPlot();
    DrawingUnits units; // UNITS (LUNITS, AUNITS, ANGBASE, INSUNITS...)
    int geoMap = 0;     // GEOMAP: 0 desligado, 1 ruas (OpenStreetMap); precisa do COORDSYS
    int xclipFrame = 2; // XCLIPFRAME: 0 escondido, 1 mostra e plota, 2 mostra e não plota
    // Dados de civil (alinhamentos, perfis, superfícies...) em LandXML, por nome de arquivo.
    // O DXF não guarda: um desenho com eles é salvo em .im3d.
    std::map<QString, QByteArray> civil;
    // Pasta do projeto: cada item de civil fica lá como um arquivo LandXML (atalhos de dados).
    QString projectFolder;
};

// Uma alteração de objeto: before nulo = não existia; after nulo = foi apagado.
struct EntityChange
{
    quint64 id;
    EntityPtr before;
    EntityPtr after;
};

// O desenho: todos os objetos, layers, blocos, a seleção atual e o histórico
// de desfazer.
class Document : public QObject
{
    Q_OBJECT

public:
    explicit Document(QObject* parent = nullptr);

    // Ordenado por id = ordem em que foram criados (ordem de desenho).
    const std::map<quint64, EntityPtr>& entities() const { return m_entities; }
    EntityPtr entity(quint64 id) const;
    Box bounds(double pixelsPerMeter) const;

    // Ordem de desenho (DRAWORDER): quem vem depois fica por cima. Sem mudança é a ordem
    // de criação (id); Front/Back/Above/Under guardam uma chave à parte, sem trocar o objeto.
    using EntityItem = std::pair<const quint64, EntityPtr>;
    const std::vector<const EntityItem*>& drawOrdered() const;
    double drawKey(quint64 id) const;
    // Para "for (const auto& [id, e] : doc.inDrawOrder())", como em entities().
    struct DrawRange
    {
        const std::vector<const EntityItem*>* list;
        struct It
        {
            std::vector<const EntityItem*>::const_iterator i;
            const EntityItem& operator*() const { return **i; }
            It& operator++() { ++i; return *this; }
            bool operator!=(const It& o) const { return i != o.i; }
        };
        It begin() const { return {list->begin()}; }
        It end() const { return {list->end()}; }
    };
    DrawRange inDrawOrder() const { return {&drawOrdered()}; }
    // option: 0 = acima da referência, 1 = abaixo, 2 = frente, 3 = trás. Um passo de desfazer.
    // Os escolhidos mantêm a ordem entre si.
    bool setDrawOrder(int option, std::vector<quint64> ids, quint64 reference, const QString& description);
    // Uso interno do desfazer.
    void applyDrawKeys(const std::map<quint64, double>& keys);
    const std::map<quint64, double>& drawKeys() const { return m_drawKey; }

    // No Editor de blocos o desfazer é só da edição do bloco (como no AutoCAD).
    QUndoStack* undoStack() { return m_blockEditing ? m_editorStack.get() : m_undoStack.get(); }
    QUndoStack* drawingUndoStack() { return m_undoStack.get(); }
    // Abas de arquivos: troca todo o conteúdo (objetos, tabelas, desfazer...) com outro
    // documento guardado e avisa a tela. Os comandos de desfazer apontam sempre para o
    // documento ativo, por isso a troca é segura.
    void swapContents(Document& other);
    // Um comando inteiro (ex.: LINE com vários segmentos) vira um passo só no Ctrl+Z.
    void beginUndoGroup() { m_groupWanted = true; }
    void endUndoGroup();

    // Cada operação abaixo vira um passo de desfazer.
    std::vector<quint64> addEntities(const std::vector<EntityPtr>& list, const QString& description);
    // Igual, mas aplica as propriedades atuais (layer, cor...) aos objetos novos.
    std::vector<quint64> addNewEntities(const std::vector<EntityPtr>& list, const QString& description);
    void replaceEntities(const std::vector<std::pair<quint64, EntityPtr>>& list,
                         const QString& description);
    void removeEntities(const std::vector<quint64>& ids, const QString& description);
    // Num passo só de desfazer: troca (ou apaga, se nulo) objetos e acrescenta outros.
    // Os novos objetos mantêm as propriedades que já têm.
    std::vector<quint64> modifyEntities(const std::vector<std::pair<quint64, EntityPtr>>& replace,
                                        const std::vector<EntityPtr>& add, const QString& description);

    // ---- seleção
    const std::set<quint64>& selection() const { return m_selection; }
    bool isSelected(quint64 id) const { return m_selection.count(id) > 0; }
    void select(const std::vector<quint64>& ids, bool remove = false);
    void clearSelection();

    // ---- layers
    const DocTables& tables() const { return m_tables; }
    const std::vector<Layer>& layers() const { return m_tables.layers; }
    const Layer* layer(const QString& name) const;
    QString currentLayer() const { return m_tables.currentLayer; }
    void setCurrentLayer(const QString& name);
    // Troca a tabela inteira de layers. renames: nome antigo -> novo (os
    // objetos nesses layers, inclusive dentro de blocos, acompanham).
    bool setLayers(const std::vector<Layer>& layers, const QString& current,
                   const std::map<QString, QString>& renames, const QString& description);
    bool isLayerUsed(const QString& name) const;
    // Troca só o estado dos layers (ligado, congelado...) sem desfazer: LAYWALK enquanto a janela está aberta.
    void setLayersQuiet(const std::vector<Layer>& layers);
    // REGEN/REGENALL: refaz o que os objetos guardam calculado (também dentro dos blocos).
    void regen();
    // LAYMRG: os objetos dos layers "from" (também dentro de blocos) passam para "to"
    // e os layers "from" deixam de existir.
    bool mergeLayers(const QStringList& from, const QString& to, const QString& description);
    // Estilos de texto (STYLE). setTextStyles troca a lista (renames: nome antigo -> novo)
    // e os textos desses estilos acompanham a fonte, largura e inclinação.
    const std::vector<TextStyle>& textStyles() const { return m_tables.textStyles; }
    const TextStyle* textStyle(const QString& name) const;
    QString currentTextStyle() const { return m_tables.currentTextStyle; }
    void setCurrentTextStyle(const QString& name);
    bool setTextStyles(const std::vector<TextStyle>& styles, const QString& current,
                       const std::map<QString, QString>& renames, const QString& description);
    // Põe no texto o estilo atual (fonte, negrito, itálico, largura, inclinação).
    void applyCurrentTextStyle(TextEntity& text) const;
    // Estilos de cota (DIMSTYLE). setDimStyles troca a lista e atualiza as cotas
    // (renames: nome antigo -> novo); um estilo usado não pode sumir.
    const std::vector<DimStyle>& dimStyles() const { return m_tables.dimStyles; }
    const DimStyle* dimStyle(const QString& name) const;
    QString currentDimStyle() const { return m_tables.currentDimStyle; }
    void setCurrentDimStyle(const QString& name);
    bool setDimStyles(const std::vector<DimStyle>& styles, const QString& current,
                      const std::map<QString, QString>& renames, const QString& description);
    bool isDimStyleUsed(const QString& name) const;
    // Cota nova: estilo atual e a fonte do estilo de texto dele.
    void applyCurrentDimStyle(DimensionEntity& dim) const;
    void applyDimStyle(DimensionEntity& dim, const DimStyle& style) const;
    // Estilos de multileader (MLEADERSTYLE), como os de cota.
    const std::vector<MLeaderStyle>& mleaderStyles() const { return m_tables.mleaderStyles; }
    const MLeaderStyle* mleaderStyle(const QString& name) const;
    QString currentMLeaderStyle() const { return m_tables.currentMLeaderStyle; }
    void setCurrentMLeaderStyle(const QString& name);
    bool setMLeaderStyles(const std::vector<MLeaderStyle>& styles, const QString& current, const QString& description);
    bool isMLeaderStyleUsed(const QString& name) const;
    void applyMLeaderStyle(MLeaderEntity& ml, const MLeaderStyle& style) const;
    void applyCurrentMLeaderStyle(MLeaderEntity& ml) const;
    // Estilos de tabela (TABLESTYLE).
    const std::vector<TableStyle>& tableStyles() const { return m_tables.tableStyles; }
    const TableStyle* tableStyle(const QString& name) const;
    QString currentTableStyle() const { return m_tables.currentTableStyle; }
    void setCurrentTableStyle(const QString& name);
    bool setTableStyles(const std::vector<TableStyle>& styles, const QString& current, const QString& description);
    bool isTableStyleUsed(const QString& name) const;
    void applyTableStyle(TableEntity& t, const TableStyle& style) const;
    bool isTextStyleUsed(const QString& name) const;
    // Estados de layer (LAYERSTATE): ficam no DXF.
    const std::vector<LayerState>& layerStates() const { return m_tables.layerStates; }
    void setLayerStates(const std::vector<LayerState>& states, const QString& description);
    const std::vector<LayerFilter>& layerFilters() const { return m_tables.layerFilters; }
    void setLayerFilters(const std::vector<LayerFilter>& filters, const QString& description);
    // Sistema de coordenadas (COORDSYS). reproject passa todo o Model por f (ex.: trocar
    // de datum ou de fuso) e grava o sistema novo, num passo de desfazer.
    QString coordSystem() const { return m_tables.coordSystem; }
    // UNITS: um passo de desfazer; a barra de status e as medições acompanham.
    const DrawingUnits& units() const { return m_tables.units; }
    void setUnits(const DrawingUnits& u, const QString& description);
    int geoMap() const { return m_tables.geoMap; }
    void setGeoMap(int mode, const QString& description);
    const std::map<QString, QByteArray>& civilData() const { return m_tables.civil; }
    void setCivilData(std::map<QString, QByteArray> civil, const QString& description);
    const QString& projectFolder() const { return m_tables.projectFolder; }
    void setProjectFolder(const QString& folder, const QString& description);
    int xclipFrame() const { return m_tables.xclipFrame; }
    void setXclipFrame(int mode) { m_tables.xclipFrame = std::clamp(mode, 0, 2); emit changed(); }
    void setCoordSystem(const QString& key, const QString& description);
    void reproject(const std::function<WorldPoint(const WorldPoint&)>& f, const QString& key, const QString& description);
    // Volta os layers ao estado guardado (o que o "restore" dele manda).
    bool restoreLayerState(const QString& name);
    // Estado com a configuração atual dos layers.
    LayerState captureLayerState(const QString& name, const QString& description) const;
    // Nome do estado igual à configuração atual (vazio = nenhum).
    QString matchingLayerState() const;
    // Objeto visível (layer ligado e não congelado)?
    bool isVisible(const Entity& e) const;
    // Pode ser selecionado (visível e layer destravado)?
    bool isSelectable(const Entity& e) const;
    // Isolar / esconder objetos (HIDEOBJECTS, ISOLATEOBJECTS): só na tela, não vai para o arquivo.
    void setTempHidden(const std::vector<EntityPtr>& hidden);
    bool isTempHidden(const Entity* e) const { return m_tempHidden.count(e) > 0; }
    // REFEDIT (editar bloco no próprio desenho): os objetos fora do conjunto de trabalho ficam apagados.
    void setRefEditFaded(std::set<quint64> faded) { m_refEditFaded = std::move(faded); emit changed(); }
    bool isRefEditFaded(quint64 id) const { return m_refEditFaded.count(id) > 0; }
    bool refEditActive() const { return !m_refEditFaded.empty() || m_refEditOn; }
    void setRefEditOn(bool on) { m_refEditOn = on; }
    bool hasTempHidden() const { return !m_tempHidden.empty(); }

    // ---- espaços: Model (0) e layouts (folhas)
    // Aba aberta: 0 = Model, outro = id do layout.
    int currentSpace() const { return m_space; }
    void setCurrentSpace(int space);
    // Onde se desenha e seleciona: igual à aba, ou 0 dentro de uma viewport ativa (MSPACE).
    int editSpace() const { return m_blockEditing ? kBlockEditorSpace : (m_activeViewport ? 0 : m_space); }

    // ---- Editor de blocos (BEDIT)
    bool inBlockEditor() const { return m_blockEditing; }
    QString blockEditorName() const { return m_blockEditName; }
    WorldPoint blockEditorBase() const { return m_blockEditBase; }
    void setBlockEditorBase(const WorldPoint& p);
    // Abre o bloco (ou um bloco novo, vazio) para editar. textHeight: altura
    // dos rótulos de parâmetros e ações.
    bool openBlockEditor(const QString& name, double textHeight, QString* error = nullptr);
    // Grava o bloco (redefine; as inserções acompanham). Fica no editor.
    bool saveBlockEditor(const QString& name, QString* error = nullptr);
    void closeBlockEditor(); // sai sem gravar o que não foi salvo
    bool blockEditorModified() const { return m_blockEditing && !m_editorStack->isClean(); }
    double blockEditorTextHeight() const { return m_blockEditTextHeight; }
    // Visibilidade no editor: estado atual e objetos escondidos nele.
    quint64 visibilityParameterId() const;
    int blockEditorState() const { return m_blockEditState; }
    void setBlockEditorState(int state);
    std::set<quint64> blockEditorHidden() const;
    // Monta a definição a partir dos objetos do editor (para gravar e testar).
    BlockDefinition blockEditorDefinition(const QString& name) const;
    quint64 activeViewport() const { return m_activeViewport; }
    void setActiveViewport(quint64 id);
    const std::vector<LayoutDef>& layouts() const { return m_tables.layouts; }
    const LayoutDef* layoutDef(int id) const;
    const LayoutDef* layoutByName(const QString& name) const;
    int addLayout(const QString& name, const QString& description);
    bool renameLayout(int id, const QString& name);
    // RENAME: objetos com nome (como na janela Rename do AutoCAD).
    enum class NamedKind { Block, DimStyle, Layer, MLeaderStyle, TableStyle, TextStyle };
    QStringList namedObjects(NamedKind kind) const;
    // Troca o nome e tudo o que usa esse nome acompanha. Erro em *error (vazio = deu certo).
    // Troca a definição de um bloco sem passo de desfazer (matriz associativa refeita a partir do caminho).
    void setBlockQuietly(const BlockDefinition& def);
    bool renameNamed(NamedKind kind, const QString& oldName, const QString& newName, const QString& description,
                     QString* error = nullptr);
    bool deleteLayout(int id);
    // Vários de uma vez (um só desfazer); sempre fica pelo menos um.
    bool deleteLayouts(const std::vector<int>& ids);
    // Muda a posição do layout nas abas (index = posição entre os layouts, 0 = primeiro).
    bool moveLayout(int id, int index);
    // Cópia do layout com tudo o que está nele, na posição index (-1 = no fim). Devolve o id novo.
    int copyLayout(int id, int index = -1);
    bool setLayoutPaper(int id, const QString& paper, bool landscape);
    // Configuração de página de um espaço (0 = Model). O papel do layout vem do LayoutDef.
    PlotSettings plotSettings(int space) const;
    void setPlotSettings(int space, const PlotSettings& s);
    // Troca um objeto sem passo de desfazer (zoom/pan dentro da viewport ativa).
    void updateQuietly(quint64 id, const EntityPtr& e);
    // Na primeira vez que o layout abre: viewport mostrando todo o Model.
    void initializeLayout(int id, double pixelsPerMeter);
    static double standardScaleBelow(double scale); // escala "redonda" (1:N) que cabe

    // ---- propriedades para objetos novos (cor, tipo de linha...; o layer é o atual)
    const EntityProps& currentProps() const { return m_currentProps; }
    void setCurrentProps(const EntityProps& props);
    double linetypeScale() const { return m_ltscale; } // LTSCALE global
    void setLinetypeScale(double scale);

    // ---- blocos
    const std::map<QString, BlockDefPtr>& blocks() const { return m_tables.blocks; }
    BlockDefPtr block(const QString& name) const;
    // Cria ou redefine um bloco. Os objetos de origem saem do desenho e, se
    // convertToReference, viram uma inserção do bloco no ponto base (como
    // "Converter em bloco" do AutoCAD); retorna o id dessa inserção.
    // Redefinir atualiza todas as inserções, inclusive dentro de outros blocos.
    std::optional<quint64> defineBlock(const BlockDefinition& def, const std::vector<quint64>& sourceIds,
                                       bool convertToReference, const QString& description);
    bool isBlockUsed(const QString& name) const;
    // BATTMAN: nova definição do bloco (atributos mudados). renames: tag antigo -> novo.
    // sync: as inserções acompanham (valores mantidos pelo tag, novos com o padrão).
    bool setBlockAttributes(const BlockDefinition& def, const std::map<QString, QString>& renames, bool sync,
                            const QString& description);
    // ATTSYNC: atualiza os atributos das inserções do bloco. Retorna quantas mudaram.
    int syncAttributes(const QString& blockName, const QString& description);
    // Quantas inserções do bloco existem (no desenho todo e no Model).
    std::pair<int, int> countReferences(const QString& blockName) const;
    // Referências externas (XREF): definir ou recarregar (com os layers "NOME|..."),
    // desanexar (some com as inserções e os layers dela) e unir ao desenho (BIND:
    // vira bloco comum; insert = layers sem prefixo, senão "NOME$0$layer").
    void setXref(const BlockDefinition& def, const std::vector<Layer>& layers, const QString& description);
    // DesignCenter: traz blocos (com os blocos de dentro e os layers que usam),
    // layers e estilos de texto de outro desenho. O que já existe com o mesmo nome fica.
    struct ImportCount
    {
        int blocks = 0, layers = 0, styles = 0, dimStyles = 0, mleaderStyles = 0, tableStyles = 0, layouts = 0;
    };
    // O que o DesignCenter traz de outro desenho. Layouts vêm com tudo o que está neles
    // (viewports, textos, carimbo...), e os layers, blocos e estilos que esses objetos usam.
    struct ImportSet
    {
        std::vector<BlockDefPtr> blocks;
        std::vector<Layer> layers;
        std::vector<TextStyle> textStyles;
        std::vector<DimStyle> dimStyles;
        std::vector<MLeaderStyle> mleaderStyles;
        std::vector<TableStyle> tableStyles;
        struct LayoutCopy
        {
            LayoutDef def;
            std::vector<EntityPtr> entities;
        };
        std::vector<LayoutCopy> layouts;
    };
    // source = tabelas do outro desenho (para achar layers e estilos usados pelos objetos).
    ImportCount importContent(const ImportSet& set, const DocTables& source, const QString& description,
                              std::vector<QString>* layoutNames = nullptr);
    ImportCount importContent(const std::vector<BlockDefPtr>& blocks, const std::vector<Layer>& layers,
                              const std::vector<TextStyle>& styles, const std::vector<Layer>& sourceLayers,
                              const QString& description);
    bool detachXref(const QString& name, const QString& description);
    bool bindXref(const QString& name, bool insert, const QString& description);
    // ---- desenho paramétrico
    const std::vector<gc::Constraint>& constraints() const { return m_tables.constraints; }
    const std::vector<gc::UserParam>& userParams() const { return m_tables.userParams; }
    // Troca a lista de restrições (e parâmetros), ajustando os objetos. Falso (e nada muda)
    // se uma expressão não dá número ou se as restrições não podem valer juntas.
    // drivers: objetos que devem ficar parados (o primeiro escolhido, como no CAD).
    bool setConstraints(std::vector<gc::Constraint> list, std::vector<gc::UserParam> params,
                        const QString& description, QString* error = nullptr, const std::set<quint64>& drivers = {});

    // Remove blocos e layers sem uso. Retorna quantos foram removidos.
    std::pair<int, int> purge();

    // Troca o desenho inteiro (abrir arquivo, novo desenho). Limpa o histórico.
    void load(DocTables tables, const std::vector<EntityPtr>& entities, double ltscale);
    void clear();

    // Aplica alterações de objetos e (opcional) novas tabelas como um passo de desfazer.
    void commit(std::vector<EntityChange> changes, std::optional<DocTables> newTables,
                const QString& description);

    // Uso interno do desfazer/refazer.
    void apply(quint64 id, const EntityPtr& entity);
    void applyTables(const DocTables& tables);
    void notifyChanged(bool tablesChanged);
    // Hachuras associativas acompanham os objetos do contorno (na mesma etapa de desfazer).
    void updateAssociativeHatches(std::vector<EntityChange>& changes) const;
    // Restrições: os objetos ligados aos que mudaram se ajustam (na mesma etapa de desfazer).
    bool enforceConstraints(std::vector<EntityChange>& changes, std::optional<DocTables>& newTables);
    std::set<quint64> m_constraintDrivers;
    bool m_constraintsBusy = false;
    std::set<const Entity*> m_tempHidden;
    std::vector<EntityPtr> m_tempHiddenRefs;

signals:
    void changed();
    void selectionChanged();
    void tablesChanged();     // layers, layer atual ou blocos
    void currentPropsChanged();
    void spaceChanged();

private:
    // Reescreve todos os objetos (do desenho e de dentro dos blocos) com
    // rewrite (que devolve nulo se não mudou) e religa as inserções às
    // definições atuais de tables.
    void rewriteAll(DocTables& tables, const std::function<std::shared_ptr<Entity>(const Entity&)>& rewrite,
                    std::vector<EntityChange>& changes) const;

    EntityPtr inEditSpace(const EntityPtr& e) const;

    std::map<quint64, EntityPtr> m_entities;
    std::map<quint64, double> m_drawKey; // só os que saíram da ordem de criação
    mutable std::vector<const EntityItem*> m_drawOrdered;
    mutable bool m_drawDirty = true;
    std::set<quint64> m_selection;
    quint64 m_nextId = 1;
    DocTables m_tables;
    EntityProps m_currentProps;
    std::set<quint64> m_refEditFaded;
    bool m_refEditOn = false;
    double m_ltscale = 1.0;
    int m_space = 0;
    quint64 m_activeViewport = 0;
    std::unique_ptr<QUndoStack> m_undoStack = std::make_unique<QUndoStack>();
    std::unique_ptr<QUndoStack> m_editorStack = std::make_unique<QUndoStack>();
    bool m_blockEditing = false;
    QString m_blockEditName;
    WorldPoint m_blockEditBase;
    double m_blockEditTextHeight = 1.0;
    int m_blockEditState = 0;
    bool m_groupWanted = false;
    bool m_groupOpen = false;
};
