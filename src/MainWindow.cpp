#include "Im3d.h"
#include "MainWindow.h"

#include "Drainage.h"
#include "SurfaceDrainage.h"
#include "UnitsDialog.h"
#include "Theme.h"

#include "FindReplaceDialog.h"
#include "BlocksPalette.h"
#include "DesignCenter.h"
#include "CoordSysDialogs.h"
#include "Geodesy.h"
#include "StartPage.h"
#include <QStackedWidget>
#include <QGraphicsOpacityEffect>
#include "PlotDialog.h"
#include "Calc.h"
#include "QuickCalc.h"

#include "ColorDialog.h"
#include "CommandLine.h"
#include "Document.h"
#include "DrawingView.h"
#include "Dxf.h"
#include "Icons.h"
#include "LayerDialog.h"
#include "LayerStatesDialog.h"
#include "BlockDialogs.h"
#include "TextStyleDialog.h"
#include "DimStyleDialog.h"
#include "MLeaderStyleDialog.h"
#include "TableStyleDialog.h"
#include "OsnapDialog.h"
#include "OptionsDialog.h"
#include "AppOptions.h"
#include "LayerStandard.h"
#include "PropertiesPanel.h"
#include "Ribbon.h"
#include "TextEditor.h"
#include "ToolManager.h"

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QComboBox>
#include <QAbstractItemView>
#include <QGuiApplication>
#include <QClipboard>
#include <QStyle>
#include <QSplitter>
#include <QCheckBox>
#include <QDoubleSpinBox>
#include <QCloseEvent>
#include <QDialogButtonBox>
#include <QDockWidget>
#include <QTimer>
#include <QUrl>
#include <QDesktopServices>
#include <QFormLayout>
#include <QLineEdit>
#include <QFileDialog>
#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>
#include <QGridLayout>
#include <QInputDialog>
#include <QMenu>
#include <QProxyStyle>
#include <QStyleFactory>
#include <QTabBar>
#include <QPainter>
#include <QFile>
#include <QKeySequence>
#include <QLabel>
#include <QLocale>
#include <QMenuBar>
#include <QKeyEvent>
#include <QAbstractSpinBox>
#include <QPlainTextEdit>
#include <QTextEdit>
#include <QDialog>
#include <QHBoxLayout>
#include <QPushButton>
#include <QListWidget>
#include <QMouseEvent>
#include <QMessageBox>
#include <QProcess>
#include <QRegularExpression>
#include <QSettings>
#include <QSignalBlocker>
#include <QStatusBar>
#include <QTextStream>
#include <QToolButton>
#include <QToolBar>

#include <functional>
#include <QUndoStack>
#include <QVBoxLayout>

// User interface texts are written in English (the default language, like
// AutoCAD). The Portuguese translation lives in translations/approads_pt_BR.ts.

namespace {
// Abas de layout: as marcadas com Ctrl/Shift + clique ficam realçadas (o estilo da faixa ignora a cor do texto).
class LayoutTabBar : public QTabBar
{
public:
    using QTabBar::QTabBar;
    std::function<bool(int)> marked;

protected:
    void paintEvent(QPaintEvent* event) override
    {
        QTabBar::paintEvent(event);
        if (!marked)
            return;
        QPainter p(this);
        for (int i = 0; i < count(); ++i)
            if (marked(i)) {
                const QRect r = tabRect(i).adjusted(1, 1, -1, -1);
                p.fillRect(r, QColor(43, 196, 106, 60));
                p.setPen(QPen(QColor(43, 196, 106), 2));
                p.drawRect(r.adjusted(1, 1, -1, -1));
            }
    }
};
} // namespace

namespace {

// Reads "E,N" or "E N" (dot as decimal separator, as in CAD programs).
bool parseCoordinate(const QString& text, double& east, double& north)
{
    const QStringList parts =
        text.split(QRegularExpression(QStringLiteral("[,;\\s]+")), Qt::SkipEmptyParts);
    if (parts.size() != 2)
        return false;
    bool okE = false, okN = false;
    east = QLocale::c().toDouble(parts[0], &okE);
    north = QLocale::c().toDouble(parts[1], &okN);
    return okE && okN;
}

bool isOneOf(const QString& name, std::initializer_list<const char*> names)
{
    for (const char* n : names)
        if (name == QLatin1String(n))
            return true;
    return false;
}

} // namespace

int fillModelerFromAcad(const QString& file, DxfDrawing& drawing); // MainWindowEdit.cpp

MainWindow::MainWindow(QWidget* parent)
    : QMainWindow(parent)
{
    setWindowTitle(QStringLiteral("InfoModel 3D"));

    m_doc = new Document(this);
    drainage::setCivilProvider([this]() { return &m_doc->civilData(); });
    surfdrain::setCivilProvider([this]() { return &m_doc->civilData(); });
    surfdrain::registerStyles();
    m_tools = new ToolManager(m_doc, this);
    m_view = new DrawingView(m_doc, m_tools, this);
    m_mainView = m_view;
    m_views = {m_view};
    setWindowIcon(QIcon(QStringLiteral(":/brand/icone-256.png"))); // ícone novo da identidade visual

    // Área de desenho com a linha de comando flutuando por cima, embaixo.
    auto* canvas = new QWidget(this);
    auto* grid = new QGridLayout(canvas);
    grid->setContentsMargins(0, 0, 0, 0);
    // Área das janelas de desenho (tela dividida com VPORTS).
    m_viewArea = new QWidget(canvas);
    auto* viewLayout = new QVBoxLayout(m_viewArea);
    viewLayout->setContentsMargins(0, 0, 0, 0);
    viewLayout->addWidget(m_view);
    grid->addWidget(m_viewArea, 0, 0);
    m_commandLine = new CommandLine(canvas);
    connect(m_commandLine, &CommandLine::optionsRequested, this, [this] { openOptions(0); });
    m_commandLine->makeFloating();
    m_canvas = canvas;

    // Faixa de cima numa barra fixa: ocupa a largura toda, e os painéis laterais
    // (Propriedades) ficam só na área de desenho, abaixo dela.
    m_ribbon = new Ribbon(this);
    qApp->installEventFilter(this);
    auto* ribbonBar = new QToolBar(tr("Ribbon"), this);
    ribbonBar->setObjectName(QStringLiteral("RibbonBar"));
    ribbonBar->setMovable(false);
    ribbonBar->setFloatable(false);
    ribbonBar->setAllowedAreas(Qt::TopToolBarArea);
    ribbonBar->setContentsMargins(0, 0, 0, 0);
    ribbonBar->layout()->setContentsMargins(0, 0, 0, 0);
    ribbonBar->layout()->setSpacing(0);
    ribbonBar->toggleViewAction()->setVisible(false);
    ribbonBar->addWidget(m_ribbon);
    addToolBar(Qt::TopToolBarArea, ribbonBar);
    createFileTabs(canvas);

    // Painel de propriedades à direita (PR / Ctrl+1)
    m_properties = new PropertiesPanel(m_doc, this);
    m_properties->setViewInfo([this] {
        PropertiesPanel::ViewInfo v;
        if (!m_view)
            return v;
        const WorldPoint a = m_view->screenToWorld(QPointF(0, 0));
        const WorldPoint b = m_view->screenToWorld(QPointF(m_view->width(), m_view->height()));
        v.center = {(a.x + b.x) / 2.0, (a.y + b.y) / 2.0};
        v.width = std::abs(b.x - a.x);
        v.height = std::abs(b.y - a.y);
        return v;
    });
    m_properties->setPageSetupAction([this] { runFromMenu(QStringLiteral("PAGESETUP")); });
    connect(m_properties, &PropertiesPanel::vertexMarker, this, [this](bool show, const WorldPoint& at) {
        for (DrawingView* v : findChildren<DrawingView*>())
            v->setVertexMarker(show ? std::optional<WorldPoint>(at) : std::nullopt);
    });
    m_propertiesDock = new QDockWidget(tr("Properties"), this);
    m_propertiesDock->setObjectName(QStringLiteral("PropertiesDock"));
    m_propertiesDock->setWidget(m_properties);
    m_propertiesDock->setMinimumWidth(240);
    m_propertiesDock->setAllowedAreas(Qt::LeftDockWidgetArea | Qt::RightDockWidgetArea | Qt::TopDockWidgetArea
                                      | Qt::BottomDockWidgetArea);
    m_propertiesDock->setFeatures(QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetFloatable
                                  | QDockWidget::DockWidgetClosable);
    addDockWidget(Qt::RightDockWidgetArea, m_propertiesDock);

    // Calculadora (QUICKCALC / Ctrl+8), junto do painel de propriedades.
    m_quickCalc = new QuickCalc(this);
    m_quickCalcDock = new QDockWidget(tr("QuickCalc"), this);
    m_quickCalcDock->setObjectName(QStringLiteral("QuickCalcDock"));
    m_quickCalcDock->setWidget(m_quickCalc);
    m_quickCalcDock->setMinimumWidth(240);
    m_quickCalcDock->setAllowedAreas(Qt::AllDockWidgetAreas);
    addDockWidget(Qt::RightDockWidgetArea, m_quickCalcDock);
    tabifyDockWidget(m_propertiesDock, m_quickCalcDock);

    // DesignCenter (ADCENTER / Ctrl+2): blocos, layers e estilos de outros desenhos.
    DesignCenter::Callbacks dc;
    dc.target = [this] { return m_doc; };
    dc.openDrawings = [this] {
        std::vector<DesignCenter::OpenDrawing> list;
        for (int i = 0; i < int(m_docTabs.size()); ++i) {
            const DocTab& t = m_docTabs[size_t(i)];
            const Document* d = i == m_currentDoc ? m_doc : t.store.get();
            if (!d)
                continue;
            const QString name = t.path.isEmpty() ? t.untitled : QFileInfo(t.path).fileName();
            list.push_back({name, t.path, d});
        }
        return list;
    };
    dc.insertBlock = [this](const QString& block) {
        runFromMenu(QStringLiteral("-INSERT"));
        runCommand(block);
        m_view->setFocus();
    };
    dc.insertBlockAt = [this](const QString& block, const WorldPoint& at) {
        // Soltar o bloco no desenho: INSERT no ponto, escala 1 e rotação 0 (como no AutoCAD).
        runFromMenu(QStringLiteral("-INSERT"));
        runCommand(block);
        runCommand(QStringLiteral("%1,%2").arg(at.x, 0, 'f', 6).arg(at.y, 0, 'f', 6));
        for (int i = 0; i < 3 && m_tools->isActive(); ++i)
            runCommand(i == 2 ? QStringLiteral("0") : QStringLiteral("1"));
        m_view->setFocus();
    };
    dc.showLayout = [this](const QString& name) {
        if (const LayoutDef* l = m_doc->layoutByName(name))
            switchToSpace(l->id);
    };
    dc.open = [this](const QString& f) { openDrawing(f); };
    dc.attachXref = [this](const QString& f) { attachXref(f, true); };
    dc.message = [this](const QString& text) { m_commandLine->print(text); };
    m_designCenter = new DesignCenter(dc, this);
    m_designCenterDock = new QDockWidget(tr("DesignCenter"), this);
    m_designCenterDock->setObjectName(QStringLiteral("DesignCenterDock"));
    m_designCenterDock->setWidget(m_designCenter);
    m_designCenterDock->setMinimumWidth(260);
    m_designCenterDock->setAllowedAreas(Qt::AllDockWidgetAreas);
    addDockWidget(Qt::RightDockWidgetArea, m_designCenterDock);
    tabifyDockWidget(m_propertiesDock, m_designCenterDock);
    m_designCenterDock->hide();

    // Paleta Blocks (INSERT): miniaturas dos blocos e opções de inserção (como no AutoCAD).
    BlocksPalette::Callbacks bp;
    bp.target = [this] { return m_doc; };
    bp.insert = [this](const QString& block, const BlocksPalette::Options& o) {
        runFromMenu(QStringLiteral("-INSERT"));
        if (!m_tools->isActive())
            return;
        m_tools->presetInsert(o.scaleOnScreen, o.scaleX, o.scaleY, o.rotationOnScreen, o.rotationDeg * kPi / 180.0);
        m_tools->presetInsertPlacement(o.explode, o.repeat);
        runCommand(block);
        if (!o.pointOnScreen && m_tools->isActive())
            runCommand(QStringLiteral("%1,%2").arg(o.point.x, 0, 'f', 6).arg(o.point.y, 0, 'f', 6));
        m_view->setFocus();
    };
    bp.message = [this](const QString& text) { m_commandLine->print(text); };
    m_blocksPalette = new BlocksPalette(bp, this);
    m_blocksPalette->setObjectName(QStringLiteral("BlocksPalette"));
    m_blocksDock = new QDockWidget(tr("Blocks"), this);
    m_blocksDock->setObjectName(QStringLiteral("BlocksDock"));
    m_blocksDock->setWidget(m_blocksPalette);
    m_blocksDock->setMinimumWidth(330);
    m_blocksDock->setAllowedAreas(Qt::AllDockWidgetAreas);
    addDockWidget(Qt::RightDockWidgetArea, m_blocksDock);
    tabifyDockWidget(m_propertiesDock, m_blocksDock);
    m_blocksDock->hide();
    connect(m_doc, &Document::tablesChanged, this, [this] {
        if (m_blocksDock->isVisible())
            m_blocksPalette->refresh();
    });
    m_propertiesDock->raise();
    m_quickCalcDock->hide();
    m_quickCalc->setPointPicker([this](const QStringList& prompts, QuickCalc::PointsCallback done) {
        if (m_tools->isActive())
            m_tools->cancel();
        m_tools->startPickPoints(prompts, [this, done](const std::vector<WorldPoint>& pts) {
            done(pts);
            showQuickCalc();
        });
        m_commandLine->focusInput();
    });
    connect(m_quickCalc, &QuickCalc::pasteToCommandLine, this, [this](const QString& value) {
        m_commandLine->print(tr("QuickCalc: %1").arg(value));
        if (m_tools->isActive())
            runCommand(value);
        else
            m_commandLine->insertText(value);
        m_commandLine->focusInput();
    });

    connect(m_doc->drawingUndoStack(), &QUndoStack::cleanChanged, this, &MainWindow::updateTitle);
    for (DrawingView* v : m_views)
            v->setOsnapModes(QSettings().value(QStringLiteral("osnapModes"), DrawingView::defaultOsnapModes()).toUInt());
    // Caixa de texto no desenho (TEXT/MTEXT) e duplo clique para editar.
    m_textEditor = new TextEditor(m_view);
    m_tools->setTextEditor([this](const WorldPoint& p) { startTextEditor(p, 0); });
    m_tools->setMLeaderTextEditor(
        [this](const WorldPoint& topLeft, double height, const QString& font, double angle) {
            TextEditor::Result initial;
            initial.family = font;
            initial.height = height;
            m_mleaderEditing = true;
            m_editingTextId = 0;
            m_commandLine->print(tr("Type the text in the box. Enter = new line, Ctrl+Enter or click outside = finish, Esc = cancel."));
            m_textEditor->open(topLeft - WorldPoint{-std::sin(angle) * height, std::cos(angle) * height}, angle, initial);
        },
        [this] {
            if (!m_mleaderEditing)
                return;
            m_mleaderClosing = true;
            m_textEditor->cancel();
            m_mleaderClosing = false;
            m_mleaderEditing = false;
        });
    m_tools->setTableCellEditor([this](quint64 id, int row, int col) { editTableCell(id, row, col); });
    m_view->setClickInterceptor([this] {
        if (!m_textEditor->isOpen())
            return false;
        m_textEditor->commit();
        return true;
    });
    connect(m_view, &DrawingView::viewChanged, m_textEditor, [this] { m_textEditor->reposition(); });
    connect(m_textEditor, &TextEditor::canceled, this, [this] {
        m_textEditor->setTabNavigation(false);
        if (m_tableEditId) {
            m_tableEditId = 0;
            m_commandLine->focusInput();
            return;
        }
        if (m_mleaderEditing) {
            m_mleaderEditing = false;
            if (!m_mleaderClosing)
                m_tools->cancel();
            m_commandLine->focusInput();
            return;
        }
        m_editingTextId = 0;
        for (DrawingView* v : m_views)
            v->setHiddenEntity(0);
        m_commandLine->focusInput();
    });
    connect(m_textEditor, &TextEditor::finished, this, [this](const TextEditor::Result& r) {
        m_textEditor->setTabNavigation(false);
        if (m_tableEditId) {
            // Célula de tabela: grava e, com Tab, vai para a próxima (na última, cria uma linha).
            const quint64 id = m_tableEditId;
            m_tableEditId = 0;
            const EntityPtr old = m_doc->entity(id);
            if (!old || old->type() != EntityType::Table)
                return;
            auto copy = std::static_pointer_cast<TableEntity>(old->clone());
            int row = std::clamp(m_tableRow, 0, copy->rows() - 1), col = std::clamp(m_tableCol, 0, copy->cols() - 1);
            copy->cell(row, col).text = r.text;
            if (r.navigate != 0) {
                int index = row * copy->cols() + col;
                const int total = copy->rows() * copy->cols();
                do {
                    index += r.navigate;
                    if (index >= total) {
                        copy->insertRow(copy->rows());
                        index = (copy->rows() - 1) * copy->cols();
                        break;
                    }
                } while (index >= 0 && copy->cells[size_t(index)].covered);
                if (index >= 0) {
                    row = index / copy->cols();
                    col = index % copy->cols();
                }
            }
            const auto& before = static_cast<const TableEntity&>(*old);
            if (copy->cells != before.cells || copy->rowHeights != before.rowHeights)
                m_doc->replaceEntities({{id, copy}}, tr("Edit Table"));
            if (r.navigate != 0)
                editTableCell(id, row, col);
            else
                m_commandLine->focusInput();
            return;
        }
        if (m_mleaderEditing) {
            m_mleaderEditing = false;
            m_tools->mleaderText(r.text);
            m_commandLine->focusInput();
            return;
        }
        if (m_editingTextId) {
            // Texto de um multileader (duplo clique).
            if (const EntityPtr old = m_doc->entity(m_editingTextId); old && old->type() == EntityType::MLeader) {
                const quint64 id = m_editingTextId;
                m_editingTextId = 0;
                for (DrawingView* v : m_views)
                    v->setHiddenEntity(0);
                auto copy = std::static_pointer_cast<MLeaderEntity>(old->clone());
                copy->text = r.text;
                if (copy->text != static_cast<const MLeaderEntity&>(*old).text)
                    m_doc->replaceEntities({{id, copy}}, tr("Edit Multileader"));
                m_commandLine->focusInput();
                return;
            }
        }
        m_lastFont = r.family;
        m_lastTextHeight = r.height;
        m_lastBold = r.bold;
        m_lastItalic = r.italic;
        const quint64 id = m_editingTextId;
        m_editingTextId = 0;
        for (DrawingView* v : m_views)
            v->setHiddenEntity(0);
        if (id) {
            const EntityPtr old = m_doc->entity(id);
            if (old && old->type() == EntityType::Text) {
                if (r.text.trimmed().isEmpty()) {
                    m_doc->removeEntities({id}, tr("Edit Text"));
                } else {
                    auto copy = std::static_pointer_cast<TextEntity>(old->clone());
                    copy->text = r.text;
                    copy->fontFamily = r.family;
                    copy->bold = r.bold;
                    copy->italic = r.italic;
                    copy->height = r.height;
                    m_doc->replaceEntities({{id, copy}}, tr("Edit Text"));
                }
            }
        } else if (!r.text.trimmed().isEmpty()) {
            auto text = std::make_shared<TextEntity>(m_textPosition, r.height, 0.0, r.text);
            m_doc->applyCurrentTextStyle(*text);
            text->height = r.height;
            text->fontFamily = r.family;
            text->bold = r.bold;
            text->italic = r.italic;
            m_doc->addNewEntities({text}, tr("Text"));
        }
        m_commandLine->focusInput();
    });
    connectView(m_view);
    updateTitle();

    createActions();
    createMenus();
    createRibbon();
    createStatusBar();
    createCivil();
    setWorkspace(QSettings().value(QStringLiteral("ui/workspace"), 0).toInt());

    connect(m_commandLine, &CommandLine::shortcutCommand, this, [this](const QString& c) { runCommand(c); });
    connect(m_commandLine, &CommandLine::clicked, this, [this] {
        for (DrawingView* v : findChildren<DrawingView*>())
            v->cancelPointerState();
    });
    connect(m_commandLine, &CommandLine::commandEntered, this, &MainWindow::runCommand);
    // Linha inteligente: sugestões só fora de um comando; o pedido do comando com opções clicáveis.
    m_commandLine->setSuggestWhen([this] { return !m_tools->isActive() && !m_calPending; });
    auto syncPrompt = [this] {
        if (!m_tools->isActive())
            m_commandLine->setActivePrompt(QString());
    };
    connect(m_tools, &ToolManager::message, this, [this](const QString& text) {
        const QString t = text.trimmed();
        if (m_tools->isActive() && (t.endsWith(QLatin1Char(':')) || t.endsWith(QLatin1Char('?'))))
            m_commandLine->setActivePrompt(t);
        else if (!m_tools->isActive())
            m_commandLine->setActivePrompt(QString());
    });
    connect(m_commandLine, &CommandLine::commandEntered, this, [syncPrompt, this] { QTimer::singleShot(0, this, syncPrompt); });
    QTimer::singleShot(0, this, [this] { applyOptions(true); }); // OPTIONS: aplica o que está gravado
    connect(m_commandLine, &CommandLine::escapePressed, this, [syncPrompt, this] { QTimer::singleShot(0, this, syncPrompt); });
    connect(m_doc, &Document::changed, this, [syncPrompt, this] { QTimer::singleShot(0, this, syncPrompt); });
    m_commandLine->setSpaceAsEnter([this] {
        return !m_tools->spaceIsText() && m_pendingCommand != QLatin1String("-LAYER");
    });
    connect(m_commandLine, &CommandLine::escapePressed, this, &MainWindow::onEscape);
    connect(m_commandLine, &CommandLine::undoPressed, this, &MainWindow::undo);
    connect(m_commandLine, &CommandLine::redoPressed, this, &MainWindow::redo);
    connect(m_commandLine, &CommandLine::deletePressed, this, [this] {
        if (!m_tools->isActive() && m_view->selectedConstraint() >= 0) {
            deleteConstraint(m_view->selectedConstraint());
            return;
        }
        if (!m_tools->isActive() && !m_doc->selection().empty())
            runCommand(QStringLiteral("ERASE"));
    });
    m_tools->setErased([this](const std::vector<EntityPtr>& erased) { surfaceDrainsErased(erased); });
    connect(m_tools, &ToolManager::message, m_commandLine, &CommandLine::print);
    connect(m_tools, &ToolManager::constraintBars, this, [this](const std::vector<quint64>& ids, int mode) {
        for (DrawingView* v : m_views)
            v->setConstraintBars(ids, mode);
    });
    connect(m_doc, &Document::selectionChanged, this, &MainWindow::updateSelectionLabel);
    connect(m_doc, &Document::tablesChanged, this, &MainWindow::refreshLayerCombo);
    connect(m_doc, &Document::selectionChanged, this, &MainWindow::refreshLayerCombo);
    connect(m_doc, &Document::changed, this, &MainWindow::refreshLayerCombo);
    connect(m_doc, &Document::changed, this, &MainWindow::updateNorthArrows);
    connect(m_doc, &Document::changed, this, &MainWindow::updatePathArrays);
    connect(m_doc, &Document::currentPropsChanged, this, &MainWindow::refreshPropertyCombos);
    connect(m_doc, &Document::selectionChanged, this, &MainWindow::refreshPropertyCombos);
    connect(m_doc, &Document::changed, this, &MainWindow::refreshPropertyCombos);
    refreshLayerCombo();
    refreshPropertyCombos();

    m_commandLine->print(tr("InfoModel 3D %1 — type HELP to list the commands.").arg(QApplication::applicationVersion()));
    m_commandLine->focusInput();
}

namespace {
// Menus com ícones grandes (Círculo, Arco, Elipse): o desenho de cada opção fica legível, como no AutoCAD.
class BigMenuIconStyle : public QProxyStyle
{
public:
    // Base própria (Fusion): usar o estilo do aplicativo (com folha de estilo) como base dá recursão.
    BigMenuIconStyle() : QProxyStyle(QStyleFactory::create(QStringLiteral("Fusion"))) {}
    int pixelMetric(PixelMetric metric, const QStyleOption* option, const QWidget* widget) const override
    {
        if (metric == PM_SmallIconSize)
            return 32;
        return QProxyStyle::pixelMetric(metric, option, widget);
    }
};
void bigMenuIcons(QMenu* menu)
{
    auto* style = new BigMenuIconStyle;
    style->setParent(menu);
    menu->setStyle(style);
}
} // namespace

void MainWindow::createActions()
{
    auto makeToggle = [this](const QString& text, const QKeySequence& key, bool on,
                             void (DrawingView::*setter)(bool), const QString& name) {
        auto* action = new QAction(text, this);
        action->setCheckable(true);
        action->setChecked(on);
        action->setShortcut(key);
        action->setShortcutContext(Qt::ApplicationShortcut);
        action->setToolTip(QStringLiteral("%1 (%2)").arg(name, key.toString(QKeySequence::NativeText)));
        connect(action, &QAction::toggled, this, [this, setter](bool on) {
            for (DrawingView* v : m_views)
                (v->*setter)(on);
        });
        connect(action, &QAction::toggled, this, [this, name](bool checked) {
            m_commandLine->print(checked ? tr("<%1 on>").arg(name) : tr("<%1 off>").arg(name));
        });
        return action;
    };

    m_gridAction = makeToggle(tr("GRID"), QKeySequence(Qt::Key_F7), m_view->gridVisible(),
                              &DrawingView::setGridVisible, tr("Grid"));
    m_snapAction = makeToggle(tr("SNAP"), QKeySequence(Qt::Key_F9), m_view->snapEnabled(),
                              &DrawingView::setSnapEnabled, tr("Grid snap"));
    m_orthoAction = makeToggle(tr("ORTHO"), QKeySequence(Qt::Key_F8), m_view->orthoEnabled(),
                               &DrawingView::setOrthoEnabled, tr("Ortho"));
    m_osnapAction = makeToggle(tr("OSNAP"), QKeySequence(Qt::Key_F3), m_view->osnapEnabled(),
                               &DrawingView::setOsnapEnabled, tr("Object snap"));
    m_lwtAction = makeToggle(tr("LWT"), QKeySequence(), false, &DrawingView::setLineweightsShown, tr("Lineweight"));
    m_lwtAction->setToolTip(tr("Show lineweights on screen (LWT)"));
    m_polarAction = makeToggle(tr("POLAR"), QKeySequence(Qt::Key_F10), false, &DrawingView::setPolarEnabled, tr("Polar tracking"));
    m_isoAction = makeToggle(tr("ISO"), QKeySequence(), false, &DrawingView::setIsoEnabled, tr("Isometric drafting"));
    m_isoAction->setToolTip(tr("Isometric drafting: with ORTHO, lines go at 30, 90 and 150 degrees"));
    m_dynAction = makeToggle(tr("DYN"), QKeySequence(Qt::Key_F12), false, &DrawingView::setDynamicInput, tr("Dynamic input"));
    m_dynAction->setToolTip(tr("Dynamic input (F12): the prompt, distance and angle next to the cursor"));
    m_cycleAction = makeToggle(tr("CYCLE"), QKeySequence(), false, &DrawingView::setSelectionCycling, tr("Selection cycling"));
    m_cycleAction->setToolTip(tr("Selection cycling: click again on the same spot to pick the next overlapping object"));
    connect(m_tools, &ToolManager::message, this, [this](const QString& text) {
        for (DrawingView* v : m_views)
            v->setDynamicPrompt(text);
    });

    m_gridLabelsAction = new QAction(tr("N/E coordinates on grid"), this);
    m_gridLabelsAction->setCheckable(true);
    m_view->setGridLabelsVisible(QSettings().value(QStringLiteral("gridLabels"), false).toBool());
    m_gridLabelsAction->setChecked(m_view->gridLabelsVisible());
    connect(m_gridLabelsAction, &QAction::toggled, this, [this](bool on) {
        for (DrawingView* v : m_views)
            v->setGridLabelsVisible(on);
    });
    connect(m_gridLabelsAction, &QAction::toggled, this,
            [](bool on) { QSettings().setValue(QStringLiteral("gridLabels"), on); });
    m_gridLabelsAction->setIcon(Icons::get(QStringLiteral("grid")));
    m_gridAction->setIcon(Icons::get(QStringLiteral("grid")));

    m_commandLineAction = new QAction(Icons::get(QStringLiteral("cmdline")), tr("Command Line"), this);
    m_commandLineAction->setCheckable(true);
    m_commandLineAction->setChecked(true);
    m_commandLineAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_9));
    m_commandLineAction->setShortcutContext(Qt::ApplicationShortcut);
    connect(m_commandLineAction, &QAction::toggled, m_commandLine, &QWidget::setVisible);

    QAction* propertiesToggle = m_propertiesDock->toggleViewAction();
    propertiesToggle->setText(tr("Properties"));
    propertiesToggle->setIcon(Icons::get(QStringLiteral("properties")));
    propertiesToggle->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_1));
    propertiesToggle->setShortcutContext(Qt::ApplicationShortcut);
    addAction(propertiesToggle);
    auto* designCenterShortcut = new QAction(this);
    designCenterShortcut->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_2));
    designCenterShortcut->setShortcutContext(Qt::ApplicationShortcut);
    connect(designCenterShortcut, &QAction::triggered, this, [this] {
        if (m_designCenterDock->isVisible() && !m_designCenterDock->visibleRegion().isEmpty())
            m_designCenterDock->hide();
        else
            showDesignCenter();
    });
    addAction(designCenterShortcut);
    auto* quickCalcShortcut = new QAction(this);
    quickCalcShortcut->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_8));
    quickCalcShortcut->setShortcutContext(Qt::ApplicationShortcut);
    connect(quickCalcShortcut, &QAction::triggered, this, [this] {
        if (m_quickCalcDock->isVisible() && !m_quickCalcDock->visibleRegion().isEmpty())
            m_quickCalcDock->hide();
        else
            showQuickCalc();
    });
    addAction(quickCalcShortcut);

    const QString current = QSettings().value(QStringLiteral("language"), QStringLiteral("en")).toString();
    auto* languageGroup = new QActionGroup(this);
    const std::pair<QString, QString> languages[] = {
        {QStringLiteral("English"), QStringLiteral("en")},
        {QStringLiteral("Português (Brasil)"), QStringLiteral("pt_BR")},
    };
    for (const auto& [label, code] : languages) {
        auto* action = new QAction(label, this);
        action->setCheckable(true);
        action->setChecked(code == current);
        languageGroup->addAction(action);
        connect(action, &QAction::triggered, this, [this, code = code] { changeLanguage(code); });
        m_languageActions << action;
    }
}

void MainWindow::createMenus()
{
    createQuickAccess();
    QMenu* fileMenu = menuBar()->addMenu(tr("&File"));
    fileMenu->addAction(Icons::get(QStringLiteral("new")), tr("&New"), this, &MainWindow::newDrawing)->setShortcut(QKeySequence::New);
    fileMenu->addAction(Icons::get(QStringLiteral("open")), tr("&Open..."), this, [this] { openDrawing(); })->setShortcut(QKeySequence::Open);
    fileMenu->addAction(Icons::get(QStringLiteral("save")), tr("&Save"), this, &MainWindow::saveDrawing)->setShortcut(QKeySequence::Save);
    fileMenu->addAction(tr("Save &As..."), this, [this] { saveDrawingAs(); })
        ->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+S")));
    // Salvar como DXF de uma versão (como o menu do AutoCAD): 2018 ... R12.
    QMenu* asDxf = fileMenu->addMenu(Icons::get(QStringLiteral("dxffile")), tr("Save As DXF Version"));
    for (DxfVersion v : dxfVersions()) {
        const QString label = v == DxfVersion::R12 ? QStringLiteral("R12") : dxfVersionLabel(v).section(QLatin1Char(' '), 1, 1);
        asDxf->addAction(Icons::get(QStringLiteral("dxffile")), label, this, [this, v] { saveDrawingAsVersion(QString(), v); });
    }
    fileMenu->addSeparator();
    fileMenu->addAction(Icons::get(QStringLiteral("pagesetup")), tr("Page Set&up..."), this, [this] { runFromMenu(QStringLiteral("PAGESETUP")); });
    fileMenu->addAction(Icons::get(QStringLiteral("plot")), tr("&Plot..."), this, [this] { runFromMenu(QStringLiteral("PLOT")); })
        ->setShortcut(QKeySequence::Print);
    fileMenu->addAction(Icons::get(QStringLiteral("publish")), tr("Pu&blish (several sheets in one PDF)..."), this,
                        [this] { runFromMenu(QStringLiteral("PUBLISH")); });
    // Exportar PDF direto, com a configuração de página salva em cada layout (sem a caixa do PLOT).
    QMenu* exportMenu = fileMenu->addMenu(Icons::get(QStringLiteral("pdf")), tr("&Export to PDF"));
    exportMenu->addAction(tr("Current Layout"), this, [this] { runFromMenu(QStringLiteral("EXPORTPDF")); });
    exportMenu->addAction(tr("All Layouts"), this, [this] { runFromMenu(QStringLiteral("-PUBLISH")); });
    fileMenu->addSeparator();
    // Importar (como o Civil 3D): LandXML com alinhamentos, perfis, superfícies, pontos, lotes e redes.
    QMenu* exportAll = fileMenu->addMenu(tr("E&xport"));
    exportAll->addAction(tr("DXF..."), this, [this] { runFromMenu(QStringLiteral("DXFOUT")); });
    exportAll->addAction(tr("STEP (3D solids)..."), this, [this] { runFromMenu(QStringLiteral("STEPOUT")); });
    exportAll->addAction(tr("STL (3D solids and surfaces)..."), this, [this] { runFromMenu(QStringLiteral("STLOUT")); });
    exportAll->addAction(Icons::get(QStringLiteral("ifc")), tr("IFC (BIM)..."), this, [this] { runFromMenu(QStringLiteral("IFCEXPORT")); });
    exportAll->addAction(tr("LandXML (civil data)..."), this, [this] { runFromMenu(QStringLiteral("LANDXMLOUT")); });
    exportAll->addAction(tr("GIS: Shapefile, GeoPackage, KML, GeoJSON..."), this, [this] { runFromMenu(QStringLiteral("MAPEXPORT")); });
    exportAll->addSeparator();
    exportAll->addAction(tr("Export to Civil 3D (DXF + LandXML)..."), this, [this] { runFromMenu(QStringLiteral("EXPORTCIVIL3D")); });
    QMenu* importMenu = fileMenu->addMenu(tr("&Import"));
    importMenu->addAction(tr("LandXML..."), this, [this] { runFromMenu(QStringLiteral("LANDXMLIN")); });
    importMenu->addAction(tr("GIS: Shapefile, GeoPackage, KML, GeoJSON, GPX..."), this, [this] { runFromMenu(QStringLiteral("MAPIMPORT")); });
    importMenu->addAction(tr("Georeferenced image: GeoTIFF, ECW, JPG..."), this, [this] { runFromMenu(QStringLiteral("MAPIINSERT")); });
    fileMenu->addAction(tr("Pro&ject Explorer"), this, [this] { runFromMenu(QStringLiteral("PROJECTEXPLORER")); });
    fileMenu->addSeparator();
    QAction* quit = fileMenu->addAction(tr("E&xit"), this, &QWidget::close);
    quit->setShortcut(QKeySequence::Quit);

    // Ctrl+Z / Ctrl+Y are handled by the command line; the text only shows the shortcut.
    QMenu* editMenu = menuBar()->addMenu(tr("&Edit"));
    editMenu->addAction(tr("Undo\tCtrl+Z"), this, &MainWindow::undo);
    editMenu->addAction(tr("Redo\tCtrl+Y"), this, &MainWindow::redo);
    editMenu->addSeparator();
    editMenu->addAction(tr("Clear selection\tEsc"), this, &MainWindow::onEscape);

    QMenu* viewMenu = menuBar()->addMenu(tr("&View"));
    QAction* zoomIn = viewMenu->addAction(tr("Zoom in"), m_view, &DrawingView::zoomIn);
    zoomIn->setShortcut(QKeySequence::ZoomIn);
    QAction* zoomOut = viewMenu->addAction(tr("Zoom out"), m_view, &DrawingView::zoomOut);
    zoomOut->setShortcut(QKeySequence::ZoomOut);
    viewMenu->addAction(tr("Zoom extents (Z E)"), m_view, &DrawingView::zoomExtents);
    viewMenu->addAction(tr("Initial view"), m_view, &DrawingView::zoomHome);
    viewMenu->addAction(tr("Pan (P)"), this, [this] { runFromMenu(QStringLiteral("PAN")); });
    QMenu* rotateMenu = viewMenu->addMenu(tr("Rotate view (compass)"));
    rotateMenu->addAction(tr("North up"), this, [this] { rotateViewTo(QStringLiteral("N")); });
    rotateMenu->addAction(tr("East up"), this, [this] { rotateViewTo(QStringLiteral("E")); });
    rotateMenu->addAction(tr("South up"), this, [this] { rotateViewTo(QStringLiteral("S")); });
    rotateMenu->addAction(tr("West up"), this, [this] { rotateViewTo(QStringLiteral("W")); });
    rotateMenu->addAction(tr("Rotate to angle..."), this, [this] { runFromMenu(QStringLiteral("COMPASS")); });
    viewMenu->addSeparator();
    viewMenu->addAction(m_gridAction);
    viewMenu->addAction(m_gridLabelsAction);
    viewMenu->addSeparator();
    viewMenu->addAction(m_propertiesDock->toggleViewAction());
    viewMenu->addAction(Icons::get(QStringLiteral("calc")), tr("QuickCalc\tCtrl+8"), this, &MainWindow::showQuickCalc);
    viewMenu->addAction(m_commandLineAction);

    QMenu* drawMenu = menuBar()->addMenu(tr("&Draw"));
    const std::pair<QString, QString> drawItems[] = {
        {tr("Point (PO)"), QStringLiteral("POINT")},
        {tr("Line (L)"), QStringLiteral("LINE")},
        {tr("Polyline (PL)"), QStringLiteral("PLINE")},
        {tr("3D Polyline (3P)"), QStringLiteral("3DPOLY")},
        {tr("Rectangle (REC)"), QStringLiteral("RECTANG")},
        {tr("Polygon (POL)"), QStringLiteral("POLYGON")},
        {tr("Arc, 3 points (A)"), QStringLiteral("ARC")},
        {tr("Circle (C)"), QStringLiteral("CIRCLE")},
        {tr("Ellipse (EL)"), QStringLiteral("ELLIPSE")},
        {tr("Spline (SPL)"), QStringLiteral("SPLINE")},
        {tr("Construction Line (XL)"), QStringLiteral("XLINE")},
        {tr("Donut (DO)"), QStringLiteral("DONUT")},
        {tr("Revision Cloud"), QStringLiteral("REVCLOUD")},
        {tr("Divide (DIV)"), QStringLiteral("DIVIDE")},
        {tr("Measure (ME)"), QStringLiteral("MEASURE")},
        {tr("Boundary (BO)"), QStringLiteral("BOUNDARY")},
        {tr("Buffer (BUF)"), QStringLiteral("BUFFER")},
        {tr("Wipeout"), QStringLiteral("WIPEOUT")},
        {tr("Ray"), QStringLiteral("RAY")},
        {tr("Text (T)"), QStringLiteral("TEXT")},
        {tr("Hatch (H)"), QStringLiteral("HATCH")},
    };
    for (const auto& [label, command] : drawItems)
        drawMenu->addAction(label, this, [this, command] { runFromMenu(command); });

    QMenu* insertMenu = menuBar()->addMenu(tr("&Insert"));
    insertMenu->addAction(Icons::get(QStringLiteral("insert")), tr("Block... (I)"), this, &MainWindow::insertBlockFromRibbon);
    insertMenu->addAction(Icons::get(QStringLiteral("blockcreate")), tr("Create Block (B)"), this,
                          [this] { runFromMenu(QStringLiteral("BLOCK")); });
    insertMenu->addAction(Icons::get(QStringLiteral("attdef")), tr("Define Attributes (ATT)"), this,
                          [this] { runFromMenu(QStringLiteral("ATTDEF")); });

    QMenu* formatMenu = menuBar()->addMenu(tr("F&ormat"));
    formatMenu->addAction(Icons::get(QStringLiteral("layers")), tr("Layer... (LA)"), this, &MainWindow::openLayerManager);
    formatMenu->addAction(tr("Rename... (REN)"), this, [this] { runFromMenu(QStringLiteral("RENAME")); });
    formatMenu->addAction(Icons::get(QStringLiteral("units")), tr("Units... (UN)"), this, [this] { runFromMenu(QStringLiteral("UNITS")); });
    formatMenu->addAction(tr("Linetype scale (LTS)..."), this, [this] {
        bool ok = false;
        const double v = QInputDialog::getDouble(this, tr("Linetype scale"), tr("Global linetype scale (LTSCALE):"),
                                                 m_doc->linetypeScale(), 0.0001, 1e6, 4, &ok);
        if (ok)
            runCommand(QStringLiteral("LTSCALE %1").arg(QLocale::c().toString(v, 'g', 10)));
    });

    QMenu* modifyMenu = menuBar()->addMenu(tr("&Modify"));
    const std::pair<QString, QString> modifyItems[] = {
        {tr("Move (M)"), QStringLiteral("MOVE")},
        {tr("Copy (CO)"), QStringLiteral("COPY")},
        {tr("Rotate (RO)"), QStringLiteral("ROTATE")},
        {tr("Mirror (MI)"), QStringLiteral("MIRROR")},
        {tr("Scale (SC)"), QStringLiteral("SCALE")},
        {tr("Erase (E / Delete)"), QStringLiteral("ERASE")},
        {tr("Explode (X)"), QStringLiteral("EXPLODE")},
        {tr("Match Properties (MA)"), QStringLiteral("MATCHPROP")},
        {QString(), QString()},
        {tr("Trim (TR)"), QStringLiteral("TRIM")},
        {tr("Extend (EX)"), QStringLiteral("EXTEND")},
        {tr("Offset (O)"), QStringLiteral("OFFSET")},
        {tr("Fillet (F)"), QStringLiteral("FILLET")},
        {tr("Chamfer (CHA)"), QStringLiteral("CHAMFER")},
        {tr("Rectangular array (AR)"), QStringLiteral("ARRAYRECT")},
        {tr("Path array"), QStringLiteral("ARRAYPATH")},
        {tr("Polar array"), QStringLiteral("ARRAYPOLAR")},
        {tr("Stretch (S)"), QStringLiteral("STRETCH")},
        {tr("Align (AL)"), QStringLiteral("ALIGN")},
    };
    for (const auto& [label, command] : modifyItems) {
        if (command.isEmpty())
            modifyMenu->addSeparator();
        else
            modifyMenu->addAction(label, this, [this, command] { runFromMenu(command); });
    }

    QMenu* toolsMenu = menuBar()->addMenu(tr("&Tools"));
    toolsMenu->addAction(tr("Distance (DI)"), this, [this] { runFromMenu(QStringLiteral("DIST")); });
    toolsMenu->addAction(tr("Purge unused blocks and layers (PU)"), this, [this] { runFromMenu(QStringLiteral("PURGE")); });
    toolsMenu->addAction(tr("Audit (AUDIT)"), this, [this] { runFromMenu(QStringLiteral("AUDIT")); });
    toolsMenu->addSeparator();
    toolsMenu->addAction(m_osnapAction);
    toolsMenu->addAction(tr("Object Snap Settings..."), this, &MainWindow::openOsnapSettings);
    toolsMenu->addSeparator();
    toolsMenu->addAction(Icons::get(QStringLiteral("options")), tr("Options... (OP)"), this, [this] { runFromMenu(QStringLiteral("OPTIONS")); });
    toolsMenu->addAction(m_orthoAction);
    toolsMenu->addAction(m_snapAction);
    toolsMenu->addSeparator();

    // Language: English is the default; Portuguese is optional.
    QMenu* languageMenu = toolsMenu->addMenu(Icons::get(QStringLiteral("language")), tr("Language / Idioma"));
    languageMenu->addActions(m_languageActions);

    QMenu* helpMenu = menuBar()->addMenu(tr("&Help"));
    helpMenu->addAction(tr("Commands"), this, &MainWindow::showHelp);
    helpMenu->addAction(tr("About InfoModel 3D"), this, [this] {
        QMessageBox::about(this, tr("About InfoModel 3D"),
                           tr("InfoModel 3D %1\nDesign of highways, streets and infrastructure.")
                               .arg(QApplication::applicationVersion()));
    });
}

void MainWindow::changeLanguage(const QString& code)
{
    QSettings settings;
    if (settings.value(QStringLiteral("language"), QStringLiteral("en")).toString() == code)
        return;
    settings.setValue(QStringLiteral("language"), code);
    settings.sync();

    const auto answer = QMessageBox::question(
        this, tr("Language / Idioma"),
        tr("The new language will be used after InfoModel 3D restarts.\nRestart now?\n\n"
           "O novo idioma será usado depois de reiniciar o InfoModel 3D.\nReiniciar agora?"));
    if (answer == QMessageBox::Yes) {
        QProcess::startDetached(QApplication::applicationFilePath(), {});
        QApplication::quit();
    }
}

void MainWindow::createStatusBar()
{
    m_coordLabel = new QLabel(this);
    m_coordLabel->setObjectName(QStringLiteral("CoordLabel"));
    m_coordLabel->setMinimumWidth(250);
    m_coordLabel->setToolTip(tr("Click to switch: E/N, E/N + latitude/longitude, latitude/longitude (COORDSYS sets the datum and zone)"));
    m_coordLabel->setCursor(Qt::PointingHandCursor);
    m_coordLabel->installEventFilter(this);
    m_coordMode = QSettings().value(QStringLiteral("coordMode"), 0).toInt();
    m_selectionLabel = new QLabel(this);
    m_scaleLabel = new QLabel(this);

    // Abas Model / Layouts (folhas de impressão) / + (novo layout), como no AutoCAD.
    auto* layoutTabBar = new LayoutTabBar(this);
    layoutTabBar->marked = [this](int i) {
        return i >= 0 && i < m_layoutTabs->count() && m_selectedLayouts.count(m_layoutTabs->tabData(i).toInt()) > 0;
    };
    m_layoutTabs = layoutTabBar;
    m_layoutTabs->setObjectName(QStringLiteral("ModelTabs"));
    m_layoutTabs->setFocusPolicy(Qt::NoFocus);
    m_layoutTabs->setDrawBase(false);
    m_layoutTabs->setUsesScrollButtons(true); // muitas folhas: setas para rolar
    m_layoutTabs->setExpanding(false);
    m_layoutTabs->setElideMode(Qt::ElideNone);
    m_layoutTabs->setContextMenuPolicy(Qt::CustomContextMenu);
    m_layoutTabs->setMovable(true); // arrastar a aba muda a ordem
    m_layoutTabs->installEventFilter(this);
    connect(m_layoutTabs, &QTabBar::tabMoved, this, [this](int from, int to) {
        if (m_updatingTabs)
            return;
        const int id = m_layoutTabs->tabData(to).toInt();
        (void)from;
        QTimer::singleShot(0, this, [this, id, to] { m_doc->moveLayout(id, to); });
    });
    connect(m_layoutTabs, &QTabBar::tabBarClicked, this, [this](int index) {
        if (m_updatingTabs || index < 0)
            return;
        switchToSpace(m_layoutTabs->tabData(index).toInt());
    });
    connect(m_layoutTabs, &QTabBar::customContextMenuRequested, this, &MainWindow::showLayoutTabMenu);
    connect(m_doc, &Document::tablesChanged, this, &MainWindow::refreshLayoutTabs);
    connect(m_doc, &Document::selectionChanged, this, [this] {
        if (m_doc->currentSpace() != 0)
            refreshViewportScale();
    });
    connect(m_doc, &Document::spaceChanged, this, [this] {
        refreshLayoutTabs();
        refreshViewportScale();
        // Tela dividida só no Model; nas folhas fica uma janela (as viewports são do MVIEW).
        if (m_views.size() > 1) {
            const bool model = m_doc->currentSpace() == 0;
            for (size_t i = 1; i < m_views.size(); ++i)
                m_views[i]->setVisible(model);
            for (QSplitter* sp : m_viewArea->findChildren<QSplitter*>())
                sp->setVisible(true);
            if (!model)
                setActiveView(m_mainView);
            for (DrawingView* v : m_views)
                v->setActiveFrame(model && v == m_view);
        }
        updateScaleLabel(m_view->pixelsPerMeter());
    });
    connect(m_doc, &Document::selectionChanged, this, &MainWindow::refreshViewportScale);
    connect(m_doc, &Document::changed, this, &MainWindow::refreshViewportScale);
    // [lista de todas as folhas] [abas que rolam] [+]: o "+" fica sempre à vista
    // e as abas nunca cobrem as coordenadas.
    auto* tabsBox = new QWidget(this);
    auto* tabsLayout = new QHBoxLayout(tabsBox);
    tabsLayout->setContentsMargins(0, 0, 0, 0);
    tabsLayout->setSpacing(2);
    auto* listButton = new QToolButton(tabsBox);
    listButton->setText(QStringLiteral("\u2261"));
    listButton->setAutoRaise(true);
    listButton->setFocusPolicy(Qt::NoFocus);
    listButton->setToolTip(tr("All layouts: click to go to any of them"));
    listButton->setPopupMode(QToolButton::InstantPopup);
    auto* listMenu = new QMenu(listButton);
    listButton->setMenu(listMenu);
    connect(listMenu, &QMenu::aboutToShow, this, [this, listMenu] { fillLayoutListMenu(listMenu); });
    auto* plusButton = new QToolButton(tabsBox);
    plusButton->setText(QStringLiteral("+"));
    plusButton->setAutoRaise(true);
    plusButton->setFocusPolicy(Qt::NoFocus);
    plusButton->setToolTip(tr("New layout"));
    connect(plusButton, &QToolButton::clicked, this, [this] { switchToSpace(m_doc->addLayout(QString(), tr("New Layout"))); });
    // Model fixo à esquerda; depois as folhas (rolam se não couberem), a lista ≡ e o +, colados.
    m_modelTab = new QToolButton(tabsBox);
    m_modelTab->setObjectName(QStringLiteral("ModelTab"));
    m_modelTab->setText(tr("Model"));
    m_modelTab->setCheckable(true);
    m_modelTab->setFocusPolicy(Qt::NoFocus);
    m_modelTab->setToolTip(tr("Model: where the project is drawn"));
    connect(m_modelTab, &QToolButton::clicked, this, [this] { switchToSpace(0); });
    tabsLayout->addWidget(m_modelTab);
    tabsLayout->addWidget(m_layoutTabs, 1);
    tabsLayout->addWidget(listButton);
    tabsLayout->addWidget(plusButton);
    // As abas usam todo o espaço livre; o resto só sobra quando todas couberem.
    tabsLayout->addStretch(0);
    for (QToolButton* b : {listButton, plusButton}) {
        QFont f = b->font();
        f.setPointSizeF(f.pointSizeF() * 1.6);
        f.setBold(true);
        b->setFont(f);
        b->setFixedSize(30, 26);
    }
    statusBar()->addWidget(tabsBox, 1);
    statusBar()->installEventFilter(this);

    // Escala da viewport (só nas folhas): da viewport ativa ou selecionada.
    m_vpScaleCombo = new QComboBox(this);
    m_vpScaleCombo->setEditable(true);
    m_vpScaleCombo->setFocusPolicy(Qt::ClickFocus);
    m_vpScaleCombo->setToolTip(tr("Viewport scale (double-click inside a viewport or select one)"));
    m_vpScaleCombo->setMinimumWidth(150);
    m_vpScaleCombo->setMaxVisibleItems(30);
    m_vpScaleCombo->setInsertPolicy(QComboBox::NoInsert);
    connect(m_vpScaleCombo, &QComboBox::activated, this, [this](int i) { onScaleComboActivated(m_vpScaleCombo, i); });
    // Escala digitada na caixa (Enter).
    connect(m_vpScaleCombo->lineEdit(), &QLineEdit::returnPressed, this, [this] { applyViewportScale(m_vpScaleCombo->currentText()); });
    m_vpScaleCombo->setVisible(false);
    // Cadeado: trava a vista da viewport (como o "Viewport lock" do AutoCAD).
    {
        // Versões antigas gravavam "escondido" para o cadeado e a escala da viewport;
        // limpa uma vez, para eles voltarem a aparecer nos layouts.
        QSettings st;
        if (!st.value(QStringLiteral("statusBar/vpItemsReset")).toBool()) {
            st.remove(QStringLiteral("statusBar/vplock"));
            st.remove(QStringLiteral("statusBar/vpscale"));
            st.setValue(QStringLiteral("statusBar/vpItemsReset"), true);
        }
    }
    m_vpLockButton = new QToolButton(this);
    m_vpLockButton->setAutoRaise(true);
    m_vpLockButton->setFocusPolicy(Qt::NoFocus);
    m_vpLockButton->setIcon(Icons::get(QStringLiteral("unlock")));
    m_vpLockButton->setToolTip(tr("Lock / unlock the viewport (VPLOCK)"));
    m_vpLockButton->setVisible(false);
    connect(m_vpLockButton, &QToolButton::clicked, this, [this] { toggleViewportLock(-1); });
    statusBar()->addWidget(m_coordLabel);
    statusBar()->addWidget(m_selectionLabel);

    // MODEL / PAPER: na folha, entra e sai da viewport; no Model, vai para a folha.
    m_modelButton = new QToolButton(this);
    m_modelButton->setObjectName(QStringLiteral("StatusToggle"));
    m_modelButton->setFocusPolicy(Qt::NoFocus);
    m_modelButton->setToolTip(tr("Model or paper space (MSPACE / PSPACE)"));
    connect(m_modelButton, &QToolButton::clicked, this, [this] {
        if (m_doc->currentSpace() == 0) {
            if (!m_doc->layouts().empty())
                switchToSpace(m_doc->layouts().front().id);
        } else {
            runCommand(m_doc->activeViewport() ? QStringLiteral("PSPACE") : QStringLiteral("MSPACE"));
        }
    });
    auto refreshModelButton = [this] {
        const bool model = m_doc->currentSpace() == 0 || m_doc->activeViewport();
        m_modelButton->setText(model ? tr("MODEL") : tr("PAPER"));
    };
    connect(m_doc, &Document::spaceChanged, this, refreshModelButton);
    connect(m_doc, &Document::changed, this, refreshModelButton);
    refreshModelButton();
    statusBar()->addPermanentWidget(m_modelButton);

    // On/off buttons, like the status bar of CAD programs.
    for (QAction* action : {m_gridAction, m_snapAction, m_orthoAction, m_osnapAction, m_lwtAction, m_polarAction,
                            m_isoAction, m_dynAction, m_cycleAction}) {
        auto* button = new QToolButton(this);
        m_statusToggles.push_back(button);
        button->setDefaultAction(action);
        if (action == m_polarAction) {
            // Setinha do POLAR: o ângulo de incremento.
            auto* menu = new QMenu(button);
            for (double inc : {90.0, 45.0, 30.0, 22.5, 18.0, 15.0, 10.0, 5.0}) {
                QAction* a = menu->addAction(QStringLiteral("%1°").arg(QLocale().toString(inc, 'g', 4)));
                a->setCheckable(true);
                connect(a, &QAction::triggered, this, [this, inc] {
                    for (DrawingView* v : m_views)
                        v->setPolarIncrement(inc);
                    m_polarAction->setChecked(true);
                    m_commandLine->print(tr("Polar angle: %1°").arg(QLocale().toString(inc, 'g', 4)));
                });
            }
            connect(menu, &QMenu::aboutToShow, this, [this, menu] {
                for (QAction* a : menu->actions())
                    a->setChecked(a->text() == QStringLiteral("%1°").arg(QLocale().toString(m_view->polarIncrement(), 'g', 4)));
            });
            button->setMenu(menu);
            button->setPopupMode(QToolButton::MenuButtonPopup);
        }
        if (action == m_osnapAction) {
            // Setinha ao lado do OSNAP com os modos (como no AutoCAD).
            button->setMenu(createOsnapMenu(false));
            button->setPopupMode(QToolButton::MenuButtonPopup);
        }
        button->setFocusPolicy(Qt::NoFocus);
        button->setToolButtonStyle(Qt::ToolButtonTextOnly);
        button->setObjectName(QStringLiteral("StatusToggle"));
        statusBar()->addPermanentWidget(button);
    }
    statusBar()->addPermanentWidget(m_vpLockButton);
    statusBar()->addPermanentWidget(m_vpScaleCombo);
    // Escala de anotação (guardada; usada pelas cotas e textos anotativos).
    m_annoScaleCombo = new QComboBox(this);
    m_annoScaleCombo->setFocusPolicy(Qt::ClickFocus);
    m_annoScaleCombo->setToolTip(tr("Annotation scale of the Model"));
    m_annoScaleCombo->setMaxVisibleItems(30);
    // A caixa fica estreita; a lista aberta é larga o bastante para "Editar lista de escalas...".
    m_annoScaleCombo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_annoScaleCombo->setMinimumContentsLength(8);
    m_annoScaleCombo->view()->setMinimumWidth(220);
    fillScaleCombos();
    connect(m_annoScaleCombo, &QComboBox::activated, this, [this](int i) { onScaleComboActivated(m_annoScaleCombo, i); });
    statusBar()->addPermanentWidget(m_annoScaleCombo);
    // Unidades: casas decimais das coordenadas.
    m_unitsButton = new QToolButton(this);
    m_unitsButton->setObjectName(QStringLiteral("StatusToggle"));
    m_unitsButton->setFocusPolicy(Qt::NoFocus);
    m_unitsButton->setPopupMode(QToolButton::InstantPopup);
    m_unitsButton->setToolTip(tr("Drawing units (UNITS). Click to choose the decimal places or open Drawing Units"));
    auto* unitsMenu = new QMenu(m_unitsButton);
    for (int d = 0; d <= 8; ++d)
        unitsMenu->addAction(tr("Decimal - %1 decimal places").arg(d), this, [this, d] {
            DrawingUnits u = m_doc->units();
            u.lunits = 2;
            u.luprec = d;
            m_doc->setUnits(u, tr("Units"));
        });
    unitsMenu->addSeparator();
    unitsMenu->addAction(Icons::get(QStringLiteral("units")), tr("Drawing Units..."), this, [this] { runFromMenu(QStringLiteral("UNITS")); });
    m_unitsButton->setMenu(unitsMenu);
    updateUnitsButton();
    connect(m_doc, &Document::changed, this, &MainWindow::updateUnitsButton);
    connect(m_doc, &Document::tablesChanged, this, &MainWindow::updateUnitsButton);
    statusBar()->addPermanentWidget(m_unitsButton);
    statusBar()->addPermanentWidget(m_scaleLabel);

    // ☰ Personalizar: escolhe o que aparece na barra (como no AutoCAD).
    m_statusItems = {
        {QStringLiteral("coords"), tr("Coordinates"), m_coordLabel},
        {QStringLiteral("model"), tr("Model Space"), m_modelButton},
        {QStringLiteral("grid"), tr("Grid"), m_statusToggles[0]},
        {QStringLiteral("snap"), tr("Snap Mode"), m_statusToggles[1]},
        {QStringLiteral("ortho"), tr("Ortho Mode"), m_statusToggles[2]},
        {QStringLiteral("osnap"), tr("2D Object Snap"), m_statusToggles[3]},
        {QStringLiteral("polar"), tr("Polar Tracking"), m_statusToggles[5]},
        {QStringLiteral("lwt"), tr("LineWeight"), m_statusToggles[4]},
        {QStringLiteral("iso"), tr("Isometric Drafting"), m_statusToggles[6]},
        {QStringLiteral("dyn"), tr("Dynamic Input"), m_statusToggles[7]},
        {QStringLiteral("cycle"), tr("Selection Cycling"), m_statusToggles[8]},
        {QStringLiteral("selection"), tr("Selection Count"), m_selectionLabel},
        {QStringLiteral("vplock"), tr("Viewport Lock"), m_vpLockButton, true},
        {QStringLiteral("vpscale"), tr("Viewport Scale"), m_vpScaleCombo, true},
        {QStringLiteral("annoscale"), tr("Annotation Scale"), m_annoScaleCombo},
        {QStringLiteral("units"), tr("Units"), m_unitsButton},
        {QStringLiteral("pixel"), tr("Screen Scale (1 pixel = ...)"), m_scaleLabel},
    };
    auto* custom = new QToolButton(this);
    custom->setObjectName(QStringLiteral("StatusToggle"));
    custom->setText(QStringLiteral("\u2630"));
    custom->setToolTip(tr("Customization: choose what the status bar shows"));
    custom->setFocusPolicy(Qt::NoFocus);
    custom->setPopupMode(QToolButton::InstantPopup);
    auto* customMenu = new QMenu(custom);
    custom->setMenu(customMenu);
    connect(customMenu, &QMenu::aboutToShow, this, [this, customMenu] {
        customMenu->clear();
        for (const StatusItem& item : m_statusItems) {
            QAction* a = customMenu->addAction(item.label);
            a->setCheckable(true);
            a->setChecked(statusItemShown(item.key));
            const QString key = item.key;
            connect(a, &QAction::toggled, this, [this, key](bool on) {
                QSettings().setValue(QStringLiteral("statusBar/") + key, on);
                applyStatusItems();
            });
        }
        customMenu->addSeparator();
        QAction* compact = customMenu->addAction(tr("Compact Icons"));
        compact->setCheckable(true);
        compact->setChecked(QSettings().value(QStringLiteral("statusBar/compact"), false).toBool());
        connect(compact, &QAction::toggled, this, [this](bool on) {
            QSettings().setValue(QStringLiteral("statusBar/compact"), on);
            setCompactStatus(on);
        });
    });
    statusBar()->addPermanentWidget(custom);
    {
        // Frase do autor, discreta no canto de baixo (a mesma em qualquer idioma).
        auto* faith = new QLabel(QStringLiteral("Deus é fiel"), this);
        faith->setObjectName(QStringLiteral("faithLabel"));
        Theme::setStyleSheet(faith, QStringLiteral("color: #6b7a90; font-size: 10px; font-style: italic; padding: 0 6px 0 4px;"));
        statusBar()->addPermanentWidget(faith);
    }
    setCompactStatus(QSettings().value(QStringLiteral("statusBar/compact"), false).toBool());
    applyStatusItems();
    refreshLayoutTabs();

    updateCursorLabel(500000.0, 7500000.0);
    updateScaleLabel(m_view->pixelsPerMeter());
    updateSelectionLabel();
}

void MainWindow::updateCursorLabel(double east, double north)
{
    updateStationTracker(east, north);
    const QLocale locale;
    if (m_doc->currentSpace() != 0 && !m_doc->activeViewport()) {
        m_coordLabel->setText(tr("X: %1   Y: %2 mm (sheet)").arg(locale.toString(east, 'f', 1), locale.toString(north, 'f', 1)));
        return;
    }
    const QString en = tr("E: %1   N: %2").arg(units::formatLength(east), units::formatLength(north));
    geo::CoordSystem cs;
    if (m_coordMode == 0 || !geo::CoordSystem::fromKey(m_doc->coordSystem(), cs)) {
        m_coordLabel->setText(m_coordMode == 0 ? en : en + tr("   (lat/long: set COORDSYS)"));
        return;
    }
    double lat = 0, lon = 0;
    geo::toGeographic(cs, {east, north}, lat, lon);
    const QString ll = std::isfinite(lat) && std::abs(lat) <= 90
                           ? QStringLiteral("%1  %2").arg(geo::formatDms(lat, true, 2), geo::formatDms(lon, false, 2))
                           : QStringLiteral("--");
    m_coordLabel->setText(m_coordMode == 1 ? en + QStringLiteral("   ") + ll : ll + QStringLiteral("   (") + cs.name() + QLatin1Char(')'));
}

void MainWindow::coordSystemDialog()
{
    if (m_tools->isActive())
        m_tools->cancel();
    const Box b = m_view->visibleBox();
    const WorldPoint sample = b.valid() ? WorldPoint{(b.minX + b.maxX) / 2, (b.minY + b.maxY) / 2} : WorldPoint{500000, 7500000};
    CoordSysDialog dialog(m_doc->coordSystem(), sample, this);
    if (dialog.exec() != QDialog::Accepted) {
        m_commandLine->focusInput();
        return;
    }
    const geo::CoordSystem cs = dialog.system();
    if (dialog.convertDrawing()) {
        geo::CoordSystem old;
        geo::CoordSystem::fromKey(m_doc->coordSystem(), old);
        m_doc->reproject([old, cs](const WorldPoint& p) { return geo::transform(old, cs, p); }, cs.key(),
                         tr("Convert Coordinates"));
        m_commandLine->print(tr("Drawing converted from %1 to %2.").arg(old.name(), cs.name()));
        m_view->zoomExtents();
    } else {
        m_doc->setCoordSystem(cs.key(), tr("Coordinate System"));
        m_commandLine->print(tr("Drawing coordinate system: %1").arg(cs.name()));
    }
    m_commandLine->focusInput();
}

void MainWindow::convertCoordsDialog(const WorldPoint* picked)
{
    geo::CoordSystem cs;
    const bool has = geo::CoordSystem::fromKey(m_doc->coordSystem(), cs);
    CoordConvertDialog::Actions actions;
    actions.pick = [this] {
        m_tools->startPickPoints({tr("Specify point:")}, [this](const std::vector<WorldPoint>& pts) {
            if (!pts.empty()) {
                const WorldPoint p = pts.front();
                QTimer::singleShot(0, this, [this, p] { convertCoordsDialog(&p); });
            }
        });
    };
    actions.addPoint = [this](const WorldPoint& p) {
        m_doc->addNewEntities({std::make_shared<PointEntity>(p)}, tr("Point"));
        m_commandLine->print(tr("Point added at E %1  N %2").arg(QLocale().toString(p.x, 'f', 3), QLocale().toString(p.y, 'f', 3)));
    };
    CoordConvertDialog dialog(has ? &cs : nullptr, actions, this);
    if (has && picked)
        dialog.setInput(cs, *picked);
    dialog.exec();
    m_commandLine->focusInput();
}

void MainWindow::updateScaleLabel(double pixelsPerMeter)
{
    if (m_doc->currentSpace() != 0 && !m_doc->activeViewport())
        m_scaleLabel->setText(tr("1 pixel = %1 mm").arg(QLocale().toString(1.0 / pixelsPerMeter, 'g', 4)));
    else
        m_scaleLabel->setText(tr("1 pixel = %1 m").arg(QLocale().toString(1.0 / pixelsPerMeter, 'g', 4)));
}

void MainWindow::updateSelectionLabel()
{
    const int n = int(m_doc->selection().size());
    m_selectionLabel->setText(n ? tr("%n object(s) selected", nullptr, n) : tr("0 selected"));
}

void MainWindow::showHelp()
{
    const QStringList lines = {
        tr("DRAW:  POINT (PO)  LINE (L)  PLINE (PL)  RECTANG (REC)  POLYGON (POL)  ARC (A)  CIRCLE (C)  TEXT (T)"),
        tr("MODIFY:  MOVE (M)  COPY (CO)  ROTATE (RO)  MIRROR (MI)  SCALE (SC)  ERASE (E or Delete)  EXPLODE (X)"),
        tr("BLOCKS:  BLOCK (B)  INSERT (I)  ATTDEF (ATT)      PROPERTIES:  LAYER (LA)  PROPERTIES (PR or Ctrl+1)"
           "  MATCHPROP (MA)  LTSCALE (LTS)  PURGE (PU)"),
        tr("INQUIRY:  DIST (DI)      EDIT:  UNDO (U or Ctrl+Z)  REDO (Ctrl+Y)   Esc = cancel / clear selection"),
        tr("VIEW:  ZOOM E (extents)  ZOOM +  ZOOM -  ZOOM I (initial)  PAN (P)  GOTO E,N"),
        tr("MODES:  GRID (F7)  ORTHO (F8)  SNAP [spacing] (F9)  OSNAP (F3)"),
        tr("Points: click on screen or type E,N  (absolute)   @dE,dN  (relative)   @distance<angle  (polar)."),
        tr("Enter or right click = finish. Mouse wheel = zoom; drag with middle button = pan;"
           " double click middle button = zoom extents."),
        tr("Selection: click an object, or drag a window (left to right: only what is fully inside;"
           " right to left: everything it touches). Shift + click removes from the selection."),
        tr("Portuguese command names also work (LINHA, CIRCULO, MOVER...)."),
    };
    for (const QString& line : lines)
        m_commandLine->print(line);
}

bool MainWindow::runScript(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        m_commandLine->print(tr("Could not open the script: %1").arg(path));
        return false;
    }
    QTextStream in(&file);
    in.setEncoding(QStringConverter::Utf8);
    while (!in.atEnd()) {
        const QString line = in.readLine().trimmed();
        if (line.startsWith(QLatin1Char(';')))
            continue; // comment
        if (line.startsWith(QLatin1String("@TYPE "))) {
            m_commandLine->simulateTyping(line.mid(6));
            continue;
        }
        if (line.startsWith(QLatin1Char('@'))) {
            // Teste: @PRESS x y / @MOVE x y / @RELEASE x y / @DBL x y (mouse esquerdo, pixels da vista).
            const QStringList f = line.mid(1).split(QLatin1Char(' '), Qt::SkipEmptyParts);
            if (f.size() == 3) {
                const QPointF pos(f[1].toDouble(), f[2].toDouble());
                const QString kind = f[0].toUpper();
                const QEvent::Type type = kind == QLatin1String("PRESS")     ? QEvent::MouseButtonPress
                                          : kind == QLatin1String("RELEASE") ? QEvent::MouseButtonRelease
                                          : kind == QLatin1String("DBL")     ? QEvent::MouseButtonDblClick
                                                                             : QEvent::MouseMove;
                const Qt::MouseButton button = type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton;
                const Qt::MouseButtons buttons = type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::MouseButtons(m_scriptButtons);
                QMouseEvent ev(type, pos, m_view->mapToGlobal(pos), button,
                               type == QEvent::MouseButtonPress ? Qt::LeftButton : buttons, Qt::NoModifier);
                m_scriptButtons = type == QEvent::MouseButtonPress ? 1 : type == QEvent::MouseButtonRelease ? 0 : m_scriptButtons;
                QCoreApplication::sendEvent(m_view, &ev);
            }
            continue;
        }
        ++m_scriptDepth;
        runCommand(line);
        --m_scriptDepth;
    }
    return true;
}

void MainWindow::runFromMenu(const QString& command)
{
    if (m_tools->isActive())
        m_tools->cancel();
    runCommand(command);
}

void MainWindow::undo()
{
    if (m_tools->isActive())
        m_tools->cancel();
    QUndoStack* stack = m_doc->undoStack();
    if (!stack->canUndo()) {
        m_commandLine->print(tr("Nothing to undo."));
        return;
    }
    m_commandLine->print(tr("Undo: %1").arg(stack->undoText()));
    stack->undo();
}

void MainWindow::redo()
{
    if (m_tools->isActive())
        m_tools->cancel();
    QUndoStack* stack = m_doc->undoStack();
    if (!stack->canRedo()) {
        m_commandLine->print(tr("Nothing to redo."));
        return;
    }
    m_commandLine->print(tr("Redo: %1").arg(stack->redoText()));
    stack->redo();
}

void MainWindow::onEscape()
{
    if (!m_pendingCommand.isEmpty()) {
        m_pendingCommand.clear();
        m_commandLine->print(tr("*Cancel*"));
        return;
    }
    if (m_view->cancelSelectionWindow())
        return;
    if (m_tools->isActive()) {
        m_tools->cancel();
    } else if (m_doc->selection().empty() && m_doc->activeViewport()) {
        // Esc sem nada selecionado dentro da viewport: volta para a folha (como PS).
        m_doc->setActiveViewport(0);
        m_commandLine->print(tr("Back to the sheet (PSPACE)."));
    } else {
        m_doc->clearSelection();
    }
}

bool MainWindow::runModeCommand(const QString& name, const QString& args)
{
    if (isOneOf(name, {"REGEN", "RE", "REGENALL", "REA", "REGERAR", "REGERARTUDO"})) {
        const bool all = isOneOf(name, {"REGENALL", "REA", "REGERARTUDO"});
        m_commandLine->print(all ? tr("Regenerating drawing.") : (m_doc->currentSpace() == 0 ? tr("Regenerating model.") : tr("Regenerating layout.")));
        m_doc->regen();
        for (DrawingView* v : m_views)
            if (all || v == m_view)
                v->regen();
        if (!all)
            m_view->regen();
        refreshLayerCombo();
        refreshLayoutTabs();
        if (m_properties)
            m_properties->refreshNow();
        return true;
    }
    const QString a = args.toUpper();
    auto toggle = [&](QAction* action) {
        if (isOneOf(a, {"ON", "LIGA"}))
            action->setChecked(true);
        else if (isOneOf(a, {"OFF", "DESLIGA"}))
            action->setChecked(false);
        else
            action->setChecked(!action->isChecked());
    };

    if (isOneOf(name, {"GRID", "GRADE"})) {
        toggle(m_gridAction);
    } else if (isOneOf(name, {"ORTHO", "ORTO"})) {
        toggle(m_orthoAction);
    } else if (isOneOf(name, {"LWT", "LWDISPLAY"})) {
        toggle(m_lwtAction);
    } else if (isOneOf(name, {"SELECTIONCYCLING", "CICLO"})) {
        toggle(m_cycleAction);
    } else if (isOneOf(name, {"OSNAP", "OS", "DDOSNAP", "-OSNAP"})) {
        openOsnapSettings();
    } else if (isOneOf(name, {"ZOOMFACTOR", "FATORZOOM"})) {
        bool ok = false;
        int v = args.trimmed().toInt(&ok);
        if (!ok)
            v = QInputDialog::getInt(this, QStringLiteral("ZOOMFACTOR"), tr("Mouse wheel zoom speed (3 to 100, AutoCAD default 60):"),
                                     appOptions().zoomFactor, 3, 100, 1, &ok);
        if (ok) {
            appOptions().zoomFactor = std::clamp(v, 3, 100);
            appOptions().save();
            m_commandLine->print(tr("ZOOMFACTOR = %1").arg(appOptions().zoomFactor));
        }
    } else if (isOneOf(name, {"OPTIONS", "OP", "PREFERENCES", "CONFIG", "OPCOES", "OPÇÕES"})) {
        bool ok = false;
        const int tab = args.toInt(&ok); // "OPTIONS 3": abre já na 3ª aba
        openOptions(ok ? tab - 1 : -1);
    } else if (name == QLatin1String("SNAP")) {
        bool ok = false;
        const double spacing = QLocale::c().toDouble(args, &ok);
        if (ok && spacing > 0.0) {
            for (DrawingView* v : m_views)
            v->setSnapSpacing(spacing);
            m_snapAction->setChecked(true);
            m_commandLine->print(tr("Snap spacing: %1 m").arg(QLocale().toString(spacing, 'g', 6)));
        } else {
            toggle(m_snapAction);
        }
    } else {
        return false;
    }
    return true;
}

void MainWindow::runCommand(const QString& text)
{
    if (startShown()) {
        if (text.trimmed().compare(QLatin1String("START"), Qt::CaseInsensitive) == 0)
            return;
        showDrawing();
    }
    // Calculadora: CAL esperando a expressão, ou 'CAL dentro de um comando (transparente).
    if (m_renameStep && renameInput(text))
        return;
    if (m_auditStep && auditInput(text))
        return;
    if (m_calPending) {
        m_calPending = false;
        if (!text.isEmpty()) {
            m_commandLine->print(QStringLiteral(">> ") + text);
            runCal(text);
        }
        return;
    }
    {
        const QString up = text.trimmed().toUpper();
        if (up == QLatin1String("'CAL") || (m_tools->isActive() && up == QLatin1String("CAL"))) {
            m_calPending = true;
            m_commandLine->print(tr(">> Expression:"));
            return;
        }
        if (up.startsWith(QLatin1String("'CAL ")) || (m_tools->isActive() && up.startsWith(QLatin1String("CAL ")))) {
            m_commandLine->print(QStringLiteral("> ") + text);
            runCal(text.trimmed().mid(up.indexOf(QLatin1Char(' ')) + 1));
            return;
        }
        if (up == QLatin1String("'QUICKCALC") || up == QLatin1String("'QC")) {
            showQuickCalc();
            return;
        }
    }

    // Snap só para este ponto: END, MID, CEN... (como no AutoCAD).
    if (m_tools->wantsPoint() && trySnapOverride(text))
        return;

    // A command is running: the input goes to it.
    if (m_tools->isActive()) {
        if (text.isEmpty()) {
            m_tools->enter();
        } else {
            m_commandLine->print(QStringLiteral("> ") + text);
            if (m_tools->input(text))
                return;
            m_tools->cancel(); // it was another command: cancel this one and run it below
        }
        if (text.isEmpty() || m_tools->isActive())
            return;
    }

    QString command;
    if (!m_pendingCommand.isEmpty()) {
        // Resposta à pergunta de um comando (ex.: a opção do ZOOM).
        const QString pending = m_pendingCommand;
        m_pendingCommand.clear();
        if (text.isEmpty()) {
            if (pending == QLatin1String("ZOOM"))
                m_view->zoomExtents();
            else if (pending == QLatin1String("SNAP"))
                m_snapAction->toggle();
            else if (pending == QLatin1String("REFCLOSE"))
                refClose(true); // <Save>
            else if (pending == QLatin1String("REFSET"))
                refSet(true); // <Add>
            return;
        }
        m_commandLine->print(QStringLiteral("> ") + text);
        command = pending + QLatin1Char(' ') + text;
    } else {
        // Empty Enter repeats the last command, as in CAD programs.
        command = text.isEmpty() ? m_lastCommand : text;
        if (command.isEmpty())
            return;
        m_lastCommand = command;
        m_commandLine->print(tr("Command: %1").arg(command));
    }

    const QString name = command.section(QLatin1Char(' '), 0, 0).toUpper();
    const QString args = command.section(QLatin1Char(' '), 1).trimmed();
    const QString argsUpper = args.toUpper();

    // BLOCK abre a janela Block Definition (o -BLOCK continua na linha de comando).
    if (isOneOf(name, {"BLOCK", "B", "BMAKE", "BLOCO"})) {
        blockDefinition(true);
        return;
    }
    if (isOneOf(name, {"RENAME", "REN", "RENOMEAR"})) {
        renameDialog();
        return;
    }
    if (isOneOf(name, {"AUDIT", "AUDITAR", "VERIFICAR"})) {
        startAuditCommand();
        if (!args.isEmpty())
            auditInput(args);
        return;
    }
    if (isOneOf(name, {"-RENAME", "-REN", "-RENOMEAR"})) {
        startRenameCommand();
        if (!args.isEmpty())
            for (const QString& part : args.split(QLatin1Char(' '), Qt::SkipEmptyParts))
                renameInput(part);
        return;
    }
    // INSERT abre a paleta Blocks (o -INSERT e os scripts continuam na linha de comando).
    if ((isOneOf(name, {"INSERT", "I", "INSERIR", "DDINSERT"}) && args.isEmpty() && m_scriptDepth == 0)
        || isOneOf(name, {"BLOCKSPALETTE", "PALETABLOCOS"})) {
        // BLOCKSPALETTE 1/2/3: abre nos recentes, favoritos ou bibliotecas.
        const bool tabArg = args.size() == 1 && args[0] >= QLatin1Char('0') && args[0] <= QLatin1Char('3');
        showBlocksPalette(tabArg ? args.toInt() : args.isEmpty() ? 0 : -1); // com nome: na aba que está aberta
        if (!args.isEmpty() && !tabArg && !m_blocksPalette->insertByName(args)) // BLOCKSPALETTE nome: clica no bloco
            m_commandLine->print(tr("Block \"%1\" not found.").arg(args));
        return;
    }
    if (isOneOf(name, {"BLOCKSPALETTECLOSE"})) {
        m_blocksDock->hide();
        return;
    }
    if (m_tools->start(name))
        return;
    // Comandos com opção: sem a opção na mesma linha, perguntam (o espaço vira Enter).
    if (args.isEmpty()) {
        QString question;
        if (isOneOf(name, {"Z", "ZOOM"}))
            question = tr("Enter an option [Extents/Initial/+/-] <Extents>:");
        else if (name == QLatin1String("SNAP"))
            question = tr("Specify snap spacing or [ON/OFF] <toggle>:");
        else if (isOneOf(name, {"GOTO", "IR"}))
            question = tr("Enter the point to center the view (E,N):");
        else if (isOneOf(name, {"LTSCALE", "LTS"}))
            question = tr("Enter new linetype scale factor <%1>:").arg(QLocale().toString(m_doc->linetypeScale(), 'g', 6));
        else if (isOneOf(name, {"COMPASS", "BUSSOLA", "ROSA", "VIEWTWIST", "GIRARVISTA"}))
            question = tr("Direction to put at the top of the screen [N/S/E/W] or angle in degrees (0 = North, 90 = East) <%1>:")
                           .arg(QLocale().toString(m_view->upAzimuthDegrees(), 'f', 1));
        else if (name == QLatin1String("-LAYER"))
            question = tr("Enter an option: NEW name [color] [linetype]  or  SET name:");
        else if (name == QLatin1String("XDWGFADECTL"))
            question = tr("Enter new value for XDWGFADECTL <%1>:").arg(DrawingView::xrefFade());
        else if (name == QLatin1String("LAYLOCKFADECTL"))
            question = tr("Enter new value for LAYLOCKFADECTL <%1>:").arg(DrawingView::lockFade());
        else if (name == QLatin1String("XCLIPFRAME"))
            question = tr("Enter new value for XCLIPFRAME <%1>:").arg(m_doc->xclipFrame());
        else if (name == QLatin1String("REFCLOSE") && m_refEdit.active)
            question = tr("Enter option [Save/Discard reference changes] <Save>:");
        else if (name == QLatin1String("REFSET") && m_refEdit.active)
            question = tr("Transfer objects between the RefEdit working set and host drawing...\nEnter an option [Add/Remove] <Add>:");
        else if (isOneOf(name, {"GEOMAP", "MAPA"}))
            question = tr("Enter map type [Aerial/Road/Hybrid/Off] <%1>:").arg(m_doc->geoMap() ? tr("Road") : tr("Off"));
        else if (name == QLatin1String("-COLOR"))
            question = tr("Enter default object color [Truecolor/COlorbook] <%1>:").arg(m_doc->currentProps().color.displayName());
        else if (name == QLatin1String("CETRANSPARENCY"))
            question = tr("Enter new value for CETRANSPARENCY <\"%1\">:").arg(transparencyName(m_doc->currentProps().transparency));
        if (!question.isEmpty()) {
            m_pendingCommand = isOneOf(name, {"Z", "ZOOM"}) ? QStringLiteral("ZOOM")
                               : isOneOf(name, {"GOTO", "IR"}) ? QStringLiteral("GOTO")
                               : isOneOf(name, {"LTSCALE", "LTS"}) ? QStringLiteral("LTSCALE")
                               : isOneOf(name, {"GEOMAP", "MAPA"}) ? QStringLiteral("GEOMAP")
                               : isOneOf(name, {"COMPASS", "BUSSOLA", "ROSA", "VIEWTWIST", "GIRARVISTA"}) ? QStringLiteral("COMPASS")
                                                                   : name;
            m_commandLine->print(question);
            return;
        }
    }

    if (runModeCommand(name, args))
        return;
    if (runLayoutCommand(name, args))
        return;
    if (runEditCommand(name, args))
        return;

    if (isOneOf(name, {"HELP", "AJUDA", "?"})) {
        showHelp();
    } else if (isOneOf(name, {"Z", "ZOOM"})) {
        if (args.isEmpty() || argsUpper == QLatin1String("E"))
            m_view->zoomExtents();
        else if (argsUpper == QLatin1String("I"))
            m_view->zoomHome();
        else if (args == QLatin1String("+"))
            m_view->zoomIn();
        else if (args == QLatin1String("-"))
            m_view->zoomOut();
        else
            m_commandLine->print(tr("Unknown ZOOM option. Use ZOOM E, ZOOM I, ZOOM + or ZOOM -."));
    } else if (isOneOf(name, {"GOTO", "IR"})) {
        double east = 0.0, north = 0.0;
        if (parseCoordinate(args, east, north)) {
            m_view->panTo({east, north});
            const QLocale locale;
            m_commandLine->print(tr("View centered at E %1, N %2.")
                                     .arg(locale.toString(east, 'f', 3), locale.toString(north, 'f', 3)));
        } else {
            m_commandLine->print(tr("Usage: GOTO E,N   (example: GOTO 712345.5,7456789.25)"));
        }
    } else if (isOneOf(name, {"COMPASS", "BUSSOLA", "ROSA", "VIEWTWIST", "GIRARVISTA"})) {
        if (!rotateViewTo(args))
            m_commandLine->print(tr("Invalid direction. Use N, S, E, W or an angle in degrees."));
    } else if (isOneOf(name, {"ED", "DDEDIT", "TEXTEDIT"})) {
        quint64 target = 0;
        for (quint64 id : m_doc->selection()) {
            const EntityPtr e = m_doc->entity(id);
            if (e && (e->type() == EntityType::Text || e->type() == EntityType::BlockReference)) {
                target = id;
                break;
            }
        }
        if (target)
            editEntity(target);
        else if (m_doc->selection().empty())
            askSelection([this, name] { runCommand(name); });
        else
            m_commandLine->print(tr("Double-click a text or a block with attributes to edit it (or select one object and run ED)."));
    } else if (isOneOf(name, {"NEW", "QNEW", "NOVO"})) {
        newDrawing();
    } else if (isOneOf(name, {"OPEN", "ABRIR"})) {
        openDrawing(args);
    } else if (isOneOf(name, {"SAVE", "QSAVE", "SALVAR"})) {
        if (!args.isEmpty())
            saveDrawingAs(args);
        else
            saveDrawing();
    } else if (isOneOf(name, {"SAVEAS", "SALVARCOMO"})) {
        saveDrawingAs(args);
    } else if (isOneOf(name, {"UNDO", "U", "DESFAZER"})) {
        undo();
    } else if (isOneOf(name, {"REDO", "REFAZER"})) {
        redo();
    } else if (name == QLatin1String("-LAYER") && !args.isEmpty()) {
        // Versão de linha de comando: -LAYER NEW nome [cor] [tipo de linha] | -LAYER SET nome
        const QStringList parts = args.split(QLatin1Char(' '), Qt::SkipEmptyParts);
        const QString op = parts.value(0).toUpper();
        const QString layerName = parts.value(1);
        if (isOneOf(op, {"N", "NEW", "M", "MAKE", "NOVO"}) && isValidName(layerName)) {
            std::vector<Layer> layers = m_doc->layers();
            if (!m_doc->layer(layerName)) {
                Layer l;
                l.name = layerName;
                Color c;
                if (parts.size() > 2 && Color::parse(parts[2], c) && c.kind != Color::Kind::ByLayer && c.kind != Color::Kind::ByBlock)
                    l.color = c;
                if (parts.size() > 3 && findLinetype(parts[3]))
                    l.linetype = findLinetype(parts[3])->name;
                layers.push_back(l);
            }
            const QString current = isOneOf(op, {"M", "MAKE"}) ? layerName : m_doc->currentLayer();
            m_doc->setLayers(layers, current, {}, tr("Layer changes"));
            m_commandLine->print(tr("Current layer: %1").arg(m_doc->currentLayer()));
        } else if (isOneOf(op, {"S", "SET", "ATUAL"}) && m_doc->layer(layerName)) {
            m_doc->setCurrentLayer(layerName);
            m_commandLine->print(tr("Current layer: %1").arg(m_doc->currentLayer()));
        } else {
            m_commandLine->print(tr("Usage: -LAYER NEW name [color] [linetype]   or   -LAYER SET name"));
        }
    } else if (isOneOf(name, {"SELECTALL", "AI_SELALL"})) {
        std::vector<quint64> ids;
        for (const auto& [id, e] : m_doc->entities())
            if (m_doc->isSelectable(*e))
                ids.push_back(id);
        m_doc->select(ids);
    } else if (isOneOf(name, {"LA", "LAYER", "CAMADA", "-LAYER"})) {
        openLayerManager();
    } else if (isOneOf(name, {"PR", "PROPERTIES", "PROPRIEDADES", "CH", "PROPS"})) {
        showProperties();
    } else if (isOneOf(name, {"BEDIT", "BE", "EDITARBLOCO"})) {
        blockEditor(args);
    } else if (isOneOf(name, {"BSAVE", "BSALVAR"})) {
        blockSave();
    } else if (isOneOf(name, {"BSAVEAS"})) {
        if (!m_doc->inBlockEditor()) {
            m_commandLine->print(tr("BSAVEAS works inside the Block Editor."));
        } else {
            bool ok = false;
            const QString newName = args.isEmpty()
                                        ? QInputDialog::getText(this, tr("Save Block As"), tr("Block name:"), QLineEdit::Normal,
                                                                m_doc->blockEditorName() + QStringLiteral("_2"), &ok)
                                        : args;
            if (!newName.trimmed().isEmpty())
                blockSave(newName.trimmed());
        }
    } else if (isOneOf(name, {"BCLOSE", "BFECHAR"})) {
        blockClose();
    } else if (isOneOf(name, {"BVSTATE"})) {
        blockVisibilityStates();
    } else if (isOneOf(name, {"UNITS", "UN", "DDUNITS", "UNIDADES"})) {
        unitsDialog();
    } else if (isOneOf(name, {"COORDSYS", "SISCOORD", "SISTEMACOORD"})) {
        coordSystemDialog();
    } else if (isOneOf(name, {"GEOGRAPHICLOCATION", "GEO", "GEOLOCALIZACAO", "GEOLOCALIZAÇÃO"})) {
        geographicLocation();
    } else if (isOneOf(name, {"LANDXMLIN", "IMPORTLANDXML", "LANDXML", "IMPORTARLANDXML"})) {
        importLandXml(args);
    } else if (isOneOf(name, {"EXPORT", "EXP", "EXPORTAR"})) {
        exportDrawing(QString(), args);
    } else if (isOneOf(name, {"DXFOUT", "DXFOUTPUT"})) {
        exportDrawing(QStringLiteral("DXF"), args);
    } else if (isOneOf(name, {"STEPOUT", "EXPORTSTEP"})) {
        exportDrawing(QStringLiteral("STEP"), args);
    } else if (isOneOf(name, {"STLOUT", "EXPORTSTL"})) {
        exportDrawing(QStringLiteral("STL"), args);
    } else if (isOneOf(name, {"IFCEXPORT", "IFCOUT", "EXPORTIFC"})) {
        exportDrawing(QStringLiteral("IFC"), args);
    } else if (isOneOf(name, {"LANDXMLOUT", "EXPORTLANDXML"})) {
        exportDrawing(QStringLiteral("LANDXML"), args);
    } else if (isOneOf(name, {"EXPORTCIVIL3D", "EXPORTARCIVIL3D", "CIVIL3DOUT"})) {
        exportDrawing(QStringLiteral("CIVIL3D"), args);
    } else if (isOneOf(name, {"OBJECTVIEWER", "VIEWOBJECT", "OBJVIEWER", "VISUALIZADOR"})) {
        objectViewer(args);
    } else if (isOneOf(name, {"PROSPECTOR", "TOOLSPACE", "SHOWTS", "PROJECTEXPLORER", "EXPLORER", "EXPLORADOR"})) {
        m_prospectorDock->show();
        m_prospectorDock->raise();
    } else if (isOneOf(name, {"GEOMAP", "MAPA"})) {
        geoMap(argsUpper);
    } else if (isOneOf(name, {"CONVCOORD", "CONVERTCOORD", "CONVERTERCOORD"})) {
        convertCoordsDialog();
    } else if (isOneOf(name, {"ADCENTER", "ADC", "DC", "DCENTER", "CENTRODEPROJETO"})) {
        showDesignCenter();
        // ADCENTER arquivo: já mostra o conteúdo dele. Em scripts também
        // ADCENTER "arquivo" Categoria nome1|nome2: traz esses itens (ex.: Layouts PRANCHA-01).
        QString file = args.trimmed(), rest;
        if (file.startsWith(QLatin1Char('"'))) {
            const int close = file.indexOf(QLatin1Char('"'), 1);
            rest = close > 0 ? file.mid(close + 1).trimmed() : QString();
            file = close > 0 ? file.mid(1, close - 1) : file.mid(1);
        }
        if (!file.isEmpty())
            m_designCenter->showFile(file);
        if (const int sp = rest.indexOf(QLatin1Char(' ')); sp > 0) {
            if (m_designCenter->selectItems(rest.left(sp), rest.mid(sp + 1).trimmed().split(QLatin1Char('|'))))
                m_designCenter->addSelectedItems();
            else
                m_commandLine->print(tr("DesignCenter: nothing found for \"%1\".").arg(rest));
        }
    } else if (isOneOf(name, {"ADCCLOSE"})) {
        m_designCenterDock->hide();
    } else if (isOneOf(name, {"FIND", "LOCALIZAR", "PROCURAR"})) {
        showFindReplace(args.trimmed());
    } else if (isOneOf(name, {"QUICKCALC", "QC", "CALCULADORA"})) {
        showQuickCalc();
    } else if (isOneOf(name, {"CAL"})) {
        if (args.trimmed().isEmpty()) {
            m_calPending = true;
            m_commandLine->print(tr(">> Expression:"));
        } else {
            runCal(args);
        }
    } else if (isOneOf(name, {"LTSCALE", "LTS"})) {
        bool ok = false;
        const double v = QLocale::c().toDouble(args, &ok);
        if (ok && v > 0.0) {
            m_doc->setLinetypeScale(v);
            m_commandLine->print(tr("LTSCALE = %1").arg(QLocale().toString(v, 'g', 6)));
        } else {
            m_commandLine->print(tr("LTSCALE = %1   (usage: LTSCALE 0.5)").arg(QLocale().toString(m_doc->linetypeScale(), 'g', 6)));
        }
    } else if (isOneOf(name, {"PURGE", "PU", "LIMPAR"})) {
        const auto [blocks, layers] = m_doc->purge();
        m_commandLine->print(tr("Purged: %1 block(s), %2 layer(s).").arg(blocks).arg(layers));
    } else if (name == QLatin1String("SCRIPT")) {
        runScript(args);
    } else if (isOneOf(name, {"EXIT", "QUIT", "SAIR"})) {
        close();
    } else if (isOneOf(name, {"WSCURRENT", "WORKSPACE", "WS"})) {
        const QString a = args.trimmed().toUpper();
        if (a.startsWith(QLatin1String("3D")) || a.startsWith(QLatin1String("M")))
            setWorkspace(1);
        else if (a.startsWith(QLatin1String("I")) || a.startsWith(QLatin1String("C")))
            setWorkspace(2);
        else if (a.startsWith(QLatin1String("D")) || a.startsWith(QLatin1String("2D")))
            setWorkspace(0);
        else
            m_commandLine->print(tr("Current workspace: %1. Use WSCURRENT DRAFTING, WSCURRENT 3D or WSCURRENT INFOMODEL.")
                                     .arg(m_workspace == 2 ? tr("InfoModel 3D") : m_workspace == 1 ? tr("3D Modeling") : tr("Drafting & Annotation")));
    } else if (gisCommand(name, args)) {
        // GIS: MainWindowGis.cpp
    } else if (runSurfaceDrainageCommand(name, args)) {
        // Drenagem superficial: MainWindowSurfaceDrainage.cpp
    } else if (runDrainageCommand(name, args)) {
        // Drenagem: MainWindowDrainage.cpp
    } else if (visualStyleCommand(name, args)) {
        // Estilos visuais: MainWindow3D.cpp
    } else if (is3DPending(name)) {
        m_commandLine->print(tr("%1: 3D modeling command not available yet. It is being built.").arg(name));
    } else if (linkedCommand(name, args)) {
        // Linked Data: MainWindowLinkedData.cpp
    } else if (civilCommand(name, args)) {
        // InfoModel 3D: pontos, superfícies, alinhamentos, perfis (MainWindowCivilTools.cpp)
    } else if (isCivilPending(name)) {
        m_commandLine->print(tr("%1: InfoModel 3D (civil) command not available yet. It is being built.").arg(name));
    } else {
        m_commandLine->print(tr("Unknown command: %1. Type HELP.").arg(name));
        if (appOptions().beepOnError)
            QApplication::beep();
    }
}

// ---------------------------------------------------------------- faixa de ferramentas

void MainWindow::createRibbon()
{
    auto icon = [](const char* name) { return Icons::get(QString::fromLatin1(name)); };
    auto run = [this](const char* command) {
        const QString c = QString::fromLatin1(command);
        return [this, c] { runFromMenu(c); };
    };
    // Menu dos tipos de cota (seta do botão).
    // Botão de cota com lista: o tipo escolhido fica no botão (ícone, nome e comando), como no AutoCAD.
    auto addDimensionMenu = [this, icon](QToolButton* button) {
        auto* menu = new QMenu(button);
        const std::pair<const char*, QString> items[] = {
            {"DIMLINEAR", tr("Linear")},     {"DIMALIGNED", tr("Aligned")},       {"DIMANGULAR", tr("Angular")},
            {"DIMARC", tr("Arc Length")},    {"DIMRADIUS", tr("Radius")},         {"DIMDIAMETER", tr("Diameter")},
            {"DIMJOGGED", tr("Jogged")},     {"DIMORDINATE", tr("Ordinate")}};
        const bool showsLabel = !button->text().isEmpty() && button->text() != tr("Dimension");
        QObject::disconnect(button, &QToolButton::clicked, nullptr, nullptr);
        button->setProperty("dimCommand", QStringLiteral("DIMLINEAR"));
        connect(button, &QToolButton::clicked, this, [this, button] { runFromMenu(button->property("dimCommand").toString()); });
        for (const auto& [cmd, label] : items) {
            const QString c = QString::fromLatin1(cmd);
            const QString l = label;
            menu->addAction(Icons::get(c.toLower()), label, this, [this, c, l, button, showsLabel] {
                button->setProperty("dimCommand", c);
                button->setIcon(Icons::get(c.toLower()));
                if (showsLabel)
                    button->setText(l);
                button->setToolTip(QStringLiteral("%1 (%2)").arg(l, c));
                runFromMenu(c);
            });
        }
        button->setMenu(menu);
        button->setPopupMode(QToolButton::MenuButtonPopup);
    };
    // Lista do estilo de cota atual (com cotas selecionadas, troca o estilo delas).
    auto makeDimStyleCombo = [this]() {
        auto* combo = new QComboBox(this);
        combo->setMinimumWidth(150);
        combo->setToolTip(tr("Current dimension style. With dimensions selected, changes their style."));
        m_dimStyleCombos.push_back(combo);
        connect(combo, &QComboBox::activated, this, [this, combo](int index) {
            const QString name = combo->itemData(index).toString();
            if (name == QLatin1String("#manage")) {
                openDimStyles();
                return;
            }
            const DimStyle* st = m_doc->dimStyle(name);
            if (!st)
                return;
            std::vector<std::pair<quint64, EntityPtr>> list;
            for (quint64 id : m_doc->selection())
                if (const EntityPtr e = m_doc->entity(id); e && e->type() == EntityType::Dimension) {
                    auto copy = std::static_pointer_cast<DimensionEntity>(e->clone());
                    m_doc->applyDimStyle(*copy, *st);
                    list.push_back({id, copy});
                }
            if (!list.empty())
                m_doc->replaceEntities(list, tr("Dimension Style"));
            else
                m_doc->setCurrentDimStyle(name);
            refreshDimStyleCombo();
        });
        return combo;
    };

    // Menu do multileader (acrescentar, remover, alinhar).
    auto addMLeaderMenu = [this](QToolButton* button) {
        auto* menu = new QMenu(button);
        const std::tuple<const char*, const char*, QString> items[] = {
            {"MLEADER", "mleader", tr("Multileader")},
            {"AIMLEADEREDITADD", "mleaderadd", tr("Add Leader")},
            {"AIMLEADEREDITREMOVE", "mleaderremove", tr("Remove Leader")},
            {"MLEADERALIGN", "mleaderalign", tr("Align")}};
        for (const auto& [cmd, ic, label] : items) {
            const QString c = QString::fromLatin1(cmd);
            menu->addAction(Icons::get(QString::fromLatin1(ic)), label, this, [this, c] { runFromMenu(c); });
        }
        button->setMenu(menu);
        button->setPopupMode(QToolButton::MenuButtonPopup);
    };
    // Lista do estilo de multileader atual (com multileaders selecionados, troca o estilo deles).
    auto makeMLeaderStyleCombo = [this]() {
        auto* combo = new QComboBox(this);
        combo->setMinimumWidth(150);
        combo->setToolTip(tr("Current multileader style. With multileaders selected, changes their style."));
        m_mleaderStyleCombos.push_back(combo);
        connect(combo, &QComboBox::activated, this, [this, combo](int index) {
            const QString name = combo->itemData(index).toString();
            if (name == QLatin1String("#manage")) {
                openMLeaderStyles();
                return;
            }
            const MLeaderStyle* st = m_doc->mleaderStyle(name);
            if (!st)
                return;
            std::vector<std::pair<quint64, EntityPtr>> list;
            for (quint64 id : m_doc->selection())
                if (const EntityPtr e = m_doc->entity(id); e && e->type() == EntityType::MLeader) {
                    auto copy = std::static_pointer_cast<MLeaderEntity>(e->clone());
                    m_doc->applyMLeaderStyle(*copy, *st);
                    list.push_back({id, copy});
                }
            if (!list.empty())
                m_doc->replaceEntities(list, tr("Multileader Style"));
            else
                m_doc->setCurrentMLeaderStyle(name);
            refreshMLeaderStyleCombo();
        });
        return combo;
    };

    // Lista do estilo de tabela atual (com tabelas selecionadas, troca o estilo delas).
    auto makeTableStyleCombo = [this]() {
        auto* combo = new QComboBox(this);
        combo->setMinimumWidth(150);
        combo->setToolTip(tr("Current table style. With tables selected, changes their style."));
        m_tableStyleCombos.push_back(combo);
        connect(combo, &QComboBox::activated, this, [this, combo](int index) {
            const QString name = combo->itemData(index).toString();
            if (name == QLatin1String("#manage")) {
                openTableStyles();
                return;
            }
            const TableStyle* st = m_doc->tableStyle(name);
            if (!st)
                return;
            std::vector<std::pair<quint64, EntityPtr>> list;
            for (quint64 id : m_doc->selection())
                if (const EntityPtr e = m_doc->entity(id); e && e->type() == EntityType::Table) {
                    auto copy = std::static_pointer_cast<TableEntity>(e->clone());
                    m_doc->applyTableStyle(*copy, *st);
                    list.push_back({id, copy});
                }
            if (!list.empty())
                m_doc->replaceEntities(list, tr("Table Style"));
            else
                m_doc->setCurrentTableStyle(name);
            refreshTableStyleCombo();
        });
        return combo;
    };

    const QString home = tr("Home");
    RibbonPanel* draw = m_ribbon->addPanel(home, tr("Draw"));
    draw->addLarge(icon("line"), tr("Line"), tr("Line (L)"), run("LINE"));
    draw->addLarge(icon("pline"), tr("Polyline"), tr("Polyline (PL)"), run("PLINE"));
    // Comando + opções já digitadas (como os itens dos menus do CAD).
    auto runSeq = [this](const QStringList& seq) {
        return [this, seq] {
            runFromMenu(seq.front());
            for (int i = 1; i < seq.size(); ++i)
                runCommand(seq[i]);
        };
    };
    QToolButton* circleButton = draw->addLarge(icon("circle"), tr("Circle"), tr("Circle (C)"), run("CIRCLE"));
    auto* circleMenu = new QMenu(circleButton);
    circleMenu->addAction(icon("cv_c_cr"), tr("Center, Radius"), this, runSeq({QStringLiteral("CIRCLE")}));
    circleMenu->addAction(icon("cv_c_cd"), tr("Center, Diameter"), this, runSeq({QStringLiteral("CIRCLE"), QStringLiteral("CD")}));
    circleMenu->addSeparator();
    circleMenu->addAction(icon("cv_c_2p"), tr("2-Point"), this, runSeq({QStringLiteral("CIRCLE"), QStringLiteral("2P")}));
    circleMenu->addAction(icon("cv_c_3p"), tr("3-Point"), this, runSeq({QStringLiteral("CIRCLE"), QStringLiteral("3P")}));
    circleMenu->addSeparator();
    circleMenu->addAction(icon("cv_c_ttr"), tr("Tan, Tan, Radius"), this, runSeq({QStringLiteral("CIRCLE"), QStringLiteral("TTR")}));
    circleMenu->addAction(icon("cv_c_ttt"), tr("Tan, Tan, Tan"), this, runSeq({QStringLiteral("CIRCLE"), QStringLiteral("TTT")}));
    bigMenuIcons(circleMenu);
    circleButton->setMenu(circleMenu);
    circleButton->setPopupMode(QToolButton::MenuButtonPopup);
    QToolButton* arcButton = draw->addLarge(icon("arc"), tr("Arc"), tr("Arc, 3 points (A)"), run("ARC"));
    auto* arcMenu = new QMenu(arcButton);
    const QString A = QStringLiteral("ARC");
    arcMenu->addAction(icon("cv_a_3p"), tr("3-Point"), this, runSeq({A}));
    arcMenu->addSeparator();
    arcMenu->addAction(icon("cv_a_sce"), tr("Start, Center, End"), this, [this, A] { runFromMenu(A); m_tools->setArcStartMode(QStringLiteral("C")); });
    arcMenu->addAction(icon("cv_a_sca"), tr("Start, Center, Angle"), this, [this, A] { runFromMenu(A); m_tools->setArcStartMode(QStringLiteral("CA")); });
    arcMenu->addAction(icon("cv_a_scl"), tr("Start, Center, Length"), this, [this, A] { runFromMenu(A); m_tools->setArcStartMode(QStringLiteral("CL")); });
    arcMenu->addSeparator();
    arcMenu->addAction(icon("cv_a_sea"), tr("Start, End, Angle"), this, [this, A] { runFromMenu(A); m_tools->setArcStartMode(QStringLiteral("EA")); });
    arcMenu->addAction(icon("cv_a_sed"), tr("Start, End, Direction"), this, [this, A] { runFromMenu(A); m_tools->setArcStartMode(QStringLiteral("ED")); });
    arcMenu->addAction(icon("cv_a_ser"), tr("Start, End, Radius"), this, [this, A] { runFromMenu(A); m_tools->setArcStartMode(QStringLiteral("ER")); });
    arcMenu->addSeparator();
    arcMenu->addAction(icon("cv_a_cse"), tr("Center, Start, End"), this, runSeq({A, QStringLiteral("C")}));
    arcMenu->addAction(icon("cv_a_csa"), tr("Center, Start, Angle"), this, [this, A] { runFromMenu(A); m_tools->setArcStartMode(QStringLiteral("CSA")); });
    arcMenu->addAction(icon("cv_a_csl"), tr("Center, Start, Length"), this, [this, A] { runFromMenu(A); m_tools->setArcStartMode(QStringLiteral("CSL")); });
    arcMenu->addSeparator();
    arcMenu->addAction(icon("cv_a_cont"), tr("Continue"), this, runSeq({A, QStringLiteral("CONTINUE")}));
    bigMenuIcons(arcMenu);
    arcButton->setMenu(arcMenu);
    arcButton->setPopupMode(QToolButton::MenuButtonPopup);
    draw->addSmall(icon("rect"), tr("Rectangle"), tr("Rectangle (REC)"), run("RECTANG"));
    draw->addSmall(icon("polygon"), tr("Polygon"), tr("Polygon (POL)"), run("POLYGON"));
    {
        // Elipse: Centro / Eixo, Fim / Arco elíptico.
        QToolButton* el = draw->addSmall(icon("ellipse"), tr("Ellipse"), tr("Ellipse (EL)"), run("ELLIPSE"));
        auto* menu = new QMenu(el);
        menu->addAction(icon("cv_e_center"), tr("Center"), this, [this] { runFromMenu(QStringLiteral("ELLIPSE")); m_tools->setEllipseMode(QStringLiteral("C")); });
        menu->addAction(icon("cv_e_axis"), tr("Axis, End"), this, [this] { runFromMenu(QStringLiteral("ELLIPSE")); });
        menu->addAction(icon("cv_e_arc"), tr("Elliptical Arc"), this, [this] { runFromMenu(QStringLiteral("ELLIPSE")); m_tools->setEllipseMode(QStringLiteral("A")); });
        bigMenuIcons(menu);
        el->setMenu(menu);
        el->setPopupMode(QToolButton::MenuButtonPopup);
    }
    {
        QToolButton* sp = draw->addSmall(icon("spline"), tr("Spline"), tr("Spline (SPL): smooth curve"), run("SPLINE"));
        auto* menu = new QMenu(sp);
        menu->addAction(icon("spline"), tr("Spline Fit"), this, [this] { runFromMenu(QStringLiteral("SPLINE")); });
        menu->addAction(icon("spline"), tr("Spline CV"), this, [this] { runFromMenu(QStringLiteral("SPLINE")); m_tools->setSplineMethod(true); });
        sp->setMenu(menu);
        sp->setPopupMode(QToolButton::MenuButtonPopup);
    }
    draw->addSmall(icon("xline"), tr("Construction Line"), tr("Construction Line (XL): infinite line; options Hor, Ver, Ang, Bisect, Offset"), run("XLINE"));
    draw->addSmall(icon("ray"), tr("Ray"), tr("Ray: line from a point to infinity"), run("RAY"));
    {
        // Mais ferramentas do painel Desenho (como a parte que abre para baixo no CAD).
        QToolButton* more = draw->addSmall(icon("revcloud"), tr("More"), tr("More drawing tools"), [] {});
        auto* menu = new QMenu(more);
        menu->addAction(icon("revcloud"), tr("Revision Cloud"), this, [this] { runFromMenu(QStringLiteral("REVCLOUD")); });
        menu->addAction(icon("donut"), tr("Donut"), this, [this] { runFromMenu(QStringLiteral("DONUT")); });
        menu->addAction(icon("point"), tr("Multiple Points"), this, [this] { runFromMenu(QStringLiteral("POINT")); });
        menu->addAction(icon("divide"), tr("Divide"), this, [this] { runFromMenu(QStringLiteral("DIVIDE")); });
        menu->addAction(icon("measure"), tr("Measure"), this, [this] { runFromMenu(QStringLiteral("MEASURE")); });
        menu->addAction(icon("boundary"), tr("Boundary"), this, [this] { runFromMenu(QStringLiteral("BOUNDARY")); });
        menu->addAction(icon("buffer"), tr("Buffer"), this, [this] { runFromMenu(QStringLiteral("BUFFER")); });
        menu->addAction(icon("wipeout"), tr("Wipeout"), this, [this] { runFromMenu(QStringLiteral("WIPEOUT")); });
        menu->addAction(icon("region"), tr("Region"), this, [this] { runFromMenu(QStringLiteral("REGION")); });
        menu->addAction(icon("helix"), tr("Helix"), this, [this] { runFromMenu(QStringLiteral("HELIX")); });
        menu->addAction(icon("poly3d"), tr("3D Polyline"), this, [this] { runFromMenu(QStringLiteral("3DPOLY")); });
        more->setMenu(menu);
        more->setPopupMode(QToolButton::InstantPopup);
    }
    draw->addSmall(icon("point"), tr("Point"), tr("Point (PO)"), run("POINT"));
    {
        QToolButton* hb = draw->addSmall(icon("hatch"), tr("Hatch"), tr("Hatch (H)"), run("HATCH"));
        auto* menu = new QMenu(hb);
        menu->addAction(icon("hatch"), tr("Hatch"), this, [this] { runFromMenu(QStringLiteral("HATCH")); });
        menu->addAction(icon("gradient"), tr("Gradient"), this, [this] { runFromMenu(QStringLiteral("GRADIENT")); });
        menu->addAction(icon("boundary"), tr("Boundary"), this, [this] { runFromMenu(QStringLiteral("BOUNDARY")); });
        hb->setMenu(menu);
        hb->setPopupMode(QToolButton::MenuButtonPopup);
    }

    RibbonPanel* modify = m_ribbon->addPanel(home, tr("Modify"));
    modify->addSmall(icon("move"), tr("Move"), tr("Move (M)"), run("MOVE"));
    modify->addSmall(icon("copy"), tr("Copy"), tr("Copy (CO)"), run("COPY"));
    modify->addSmall(icon("erase"), tr("Erase"), tr("Erase (E / Delete)"), run("ERASE"));
    modify->addSmall(icon("rotate"), tr("Rotate"), tr("Rotate (RO)"), run("ROTATE"));
    modify->addSmall(icon("mirror"), tr("Mirror"), tr("Mirror (MI)"), run("MIRROR"));
    modify->addSmall(icon("scale"), tr("Scale"), tr("Scale (SC)"), run("SCALE"));
    modify->addSmall(icon("explode"), tr("Explode"), tr("Explode (X)"), run("EXPLODE"));
    modify->addSmall(icon("trim"), tr("Trim"), tr("Trim (TR): click the part to remove"), run("TRIM"));
    modify->addSmall(icon("extend"), tr("Extend"), tr("Extend (EX): click near the end"), run("EXTEND"));
    modify->addSmall(icon("offset"), tr("Offset"), tr("Offset (O)"), run("OFFSET"));
    modify->addSmall(icon("fillet"), tr("Fillet"), tr("Fillet (F)"), run("FILLET"));
    modify->addSmall(icon("chamfer"), tr("Chamfer"), tr("Chamfer (CHA)"), run("CHAMFER"));
    {
        // Matriz: o botão faz a retangular; a seta tem Retangular, Caminho e Polar (como no AutoCAD).
        QToolButton* arr = modify->addSmall(icon("arr_rect"), tr("Array"), tr("Array (AR)"), run("ARRAYRECT"));
        auto* menu = new QMenu(arr);
        menu->addAction(icon("arr_rect"), tr("Rectangular Array"), this, [this] { runFromMenu(QStringLiteral("ARRAYRECT")); });
        menu->addAction(icon("arr_path"), tr("Path Array"), this, [this] { runFromMenu(QStringLiteral("ARRAYPATH")); });
        menu->addAction(icon("arr_polar"), tr("Polar Array"), this, [this] { runFromMenu(QStringLiteral("ARRAYPOLAR")); });
        bigMenuIcons(menu);
        arr->setMenu(menu);
        arr->setPopupMode(QToolButton::MenuButtonPopup);
    }
    modify->addSmall(icon("stretch"), tr("Stretch"), tr("Stretch (S)"), run("STRETCH"));
    {
        // Parte que abre para baixo no painel Modificar.
        QToolButton* more = modify->addSmall(icon("pedit"), tr("More"), tr("More modify tools"), [] {});
        auto* menu = new QMenu(more);
        auto item = [this, menu, icon](const char* ic, const QString& text, const char* cmd) {
            const QString c = QString::fromLatin1(cmd);
            menu->addAction(icon(ic), text, this, [this, c] { runFromMenu(c); });
        };
        item("draworder", tr("Bring to Front"), "DRAWORDER F");
        item("draworder", tr("Send to Back"), "DRAWORDER B");
        item("draworder", tr("Bring Above Objects"), "DRAWORDER A");
        item("draworder", tr("Send Under Objects"), "DRAWORDER U");
        item("text", tr("Bring Text and Dimensions to Front"), "TEXTTOFRONT");
        item("hatch", tr("Send Hatches to Back"), "HATCHTOBACK");
        item("align", tr("Align"), "ALIGN");
        item("lengthen", tr("Lengthen"), "LENGTHEN");
        item("pedit", tr("Edit Polyline"), "PEDIT");
        menu->addSeparator();
        item("breakatpoint", tr("Break at Point"), "BREAKATPOINT");
        item("break", tr("Break"), "BREAK");
        item("join", tr("Join"), "JOIN");
        item("reverse", tr("Reverse"), "REVERSE");
        menu->addSeparator();
        item("bylayer", tr("Set to ByLayer"), "SETBYLAYER");
        item("overkill", tr("Delete Duplicate Objects"), "OVERKILL");
        more->setMenu(menu);
        more->setPopupMode(QToolButton::InstantPopup);
    }

    RibbonPanel* annotation = m_ribbon->addPanel(home, tr("Annotation"));
    annotation->addLarge(icon("text"), tr("Text"), tr("Text (T)"), run("TEXT"));
    // Estilo de texto atual (STYLE).
    m_textStyleCombo = new QComboBox(this);
    m_textStyleCombo->setMinimumWidth(150);
    m_textStyleCombo->setToolTip(tr("Current text style. With texts selected, changes their style."));
    annotation->addWidget(m_textStyleCombo, 2);
    annotation->addSmall(icon("text"), tr("Text Style"), tr("Text Style manager (STYLE)"), [this] { openTextStyles(); });
    addDimensionMenu(annotation->addSmall(icon("dimlinear"), tr("Dimension"), tr("Linear dimension (DIMLINEAR); the arrow shows the other types"), run("DIMLINEAR")));
    annotation->addSmall(icon("dimstyle"), tr("Dimension Style"), tr("Dimension Style Manager (DIMSTYLE)"), [this] { openDimStyles(); });
    annotation->addWidget(makeDimStyleCombo(), 2);
    addMLeaderMenu(annotation->addSmall(icon("mleader"), tr("Multileader"), tr("Multileader (MLEADER); the arrow shows add, remove and align"), run("MLEADER")));
    annotation->addSmall(icon("mleaderstyle"), tr("Multileader Style"), tr("Multileader Style Manager (MLEADERSTYLE)"), [this] { openMLeaderStyles(); });
    annotation->addWidget(makeMLeaderStyleCombo(), 2);
    annotation->addSmall(icon("table"), tr("Table"), tr("Insert a table (TABLE)"), run("TABLE"));
    annotation->addSmall(icon("tablestyle"), tr("Table Style"), tr("Table Style manager (TABLESTYLE)"), [this] { openTableStyles(); });
    annotation->addWidget(makeTableStyleCombo(), 2);
    connect(m_textStyleCombo, &QComboBox::activated, this, [this](int index) {
        const QString name = m_textStyleCombo->itemData(index).toString();
        if (name == QLatin1String("#manage")) {
            openTextStyles();
            return;
        }
        std::vector<std::pair<quint64, EntityPtr>> list;
        const TextStyle* st = m_doc->textStyle(name);
        for (quint64 id : m_doc->selection())
            if (const EntityPtr e = m_doc->entity(id); e && e->type() == EntityType::Text && st) {
                auto copy = std::static_pointer_cast<TextEntity>(e->clone());
                copy->style = st->name;
                copy->fontFamily = st->font;
                copy->bold = st->bold;
                copy->italic = st->italic;
                copy->widthFactor = st->widthFactor;
                copy->oblique = st->oblique;
                if (st->height > 0.0)
                    copy->height = st->height;
                list.emplace_back(id, copy);
            }
        if (!list.empty())
            m_doc->replaceEntities(list, tr("Text Style"));
        else
            m_doc->setCurrentTextStyle(name);
        refreshTextStyleCombo();
    });
    connect(m_doc, &Document::tablesChanged, this, &MainWindow::refreshTextStyleCombo);
    connect(m_doc, &Document::tablesChanged, this, &MainWindow::refreshDimStyleCombo);
    connect(m_doc, &Document::selectionChanged, this, &MainWindow::refreshDimStyleCombo);
    connect(m_doc, &Document::tablesChanged, this, &MainWindow::refreshMLeaderStyleCombo);
    connect(m_doc, &Document::selectionChanged, this, &MainWindow::refreshMLeaderStyleCombo);
    refreshDimStyleCombo();
    refreshMLeaderStyleCombo();
    connect(m_doc, &Document::tablesChanged, this, &MainWindow::refreshTableStyleCombo);
    connect(m_doc, &Document::selectionChanged, this, &MainWindow::refreshTableStyleCombo);
    refreshTableStyleCombo();
    connect(m_doc, &Document::selectionChanged, this, &MainWindow::refreshTextStyleCombo);
    refreshTextStyleCombo();

    RibbonPanel* layers = m_ribbon->addPanel(home, tr("Layers"));
    layers->setPriority(1); // muito usado: fica aberto, os outros grupos recolhem antes
    layers->addLarge(icon("layers"), tr("Layer Properties"), tr("Layer Properties Manager (LA)"),
                     [this] { openLayerManager(); });
    m_layerCombo = new QComboBox(this);
    m_layerCombo->setMinimumWidth(190);
    m_layerCombo->setToolTip(tr("Current layer. With objects selected, moves them to the chosen layer."));
    layers->addWidget(m_layerCombo);
    layers->addSmall(icon("layercurrent"), tr("Make Current"), tr("Make the layer of the selected object current"),
                     [this] {
                         if (m_doc->selection().size() == 1) {
                             const EntityPtr e = m_doc->entity(*m_doc->selection().begin());
                             if (e) {
                                 m_doc->setCurrentLayer(e->props.layer);
                                 m_commandLine->print(tr("Current layer: %1").arg(m_doc->currentLayer()));
                             }
                         } else {
                             m_commandLine->print(tr("Select one object to make its layer current."));
                         }
                     });
    layers->addSmall(icon("layernew"), tr("New Layer"), tr("Opens the Layer Properties Manager"),
                     [this] { openLayerManager(); });
    layers->addSmall(icon("layiso"), QString(), tr("Isolate") + QStringLiteral("\n") + tr("Keep only the layers of the selected objects on (LAYISO)"), run("LAYISO"));
    layers->addSmall(icon("layuniso"), QString(), tr("Unisolate") + QStringLiteral("\n") + tr("Bring back the layers turned off by Isolate (LAYUNISO)"), run("LAYUNISO"));
    layers->addSmall(icon("layoff"), QString(), tr("Off") + QStringLiteral("\n") + tr("Turn off the layers of the selected objects (LAYOFF)"), run("LAYOFF"));
    layers->addSmall(icon("layon"), QString(), tr("All On") + QStringLiteral("\n") + tr("Turn all layers on (LAYON)"), run("LAYON"));
    layers->addSmall(icon("layfrz"), QString(), tr("Freeze") + QStringLiteral("\n") + tr("Freeze the layers of the selected objects (LAYFRZ)"), run("LAYFRZ"));
    layers->addSmall(icon("laythw"), QString(), tr("Thaw All") + QStringLiteral("\n") + tr("Thaw all layers (LAYTHW)"), run("LAYTHW"));
    layers->addSmall(icon("laylck"), QString(), tr("Lock") + QStringLiteral("\n") + tr("Lock the layers of the selected objects (LAYLCK)"), run("LAYLCK"));
    layers->addSmall(icon("layulk"), QString(), tr("Unlock") + QStringLiteral("\n") + tr("Unlock the layers of the selected objects (LAYULK)"), run("LAYULK"));
    layers->addSmall(icon("laymch"), QString(), tr("Match Layer") + QStringLiteral("\n") + tr("Change the layer of selected objects to match a destination layer (LAYMCH)"), run("LAYMCH"));
    layers->addSmall(icon("laycur"), QString(), tr("Change to Current Layer") + QStringLiteral("\n") + tr("Move the selected objects to the current layer (LAYCUR)"), run("LAYCUR"));
    layers->addSmall(icon("laycopy"), QString(), tr("Copy Objects to New Layer") + QStringLiteral("\n") + tr("Copy the selected objects to another layer (COPYTOLAYER)"), run("COPYTOLAYER"));
    layers->addSmall(icon("laywalk"), QString(), tr("Layer Walk") + QStringLiteral("\n") + tr("Show only the layers picked in a list (LAYWALK)"), run("LAYWALK"));
    layers->addSmall(icon("layerp"), QString(), tr("Previous") + QStringLiteral("\n") + tr("Undo the last change to layer settings (LAYERP)"), run("LAYERP"));
    layers->addSmall(icon("laydel"), QString(), tr("Delete") + QStringLiteral("\n") + tr("Delete a layer and all objects on it (LAYDEL)"), run("LAYDEL"));
    layers->addSmall(icon("join"), QString(), tr("Merge") + QStringLiteral("\n") + tr("Merge layers into one (LAYMRG)"), run("LAYMRG"));
    // Estados de layer (LAYERSTATE) e o apagado dos layers travados (LAYLOCKFADECTL).
    m_layerStateCombo = new QComboBox(this);
    m_layerStateCombo->setMinimumWidth(190);
    m_layerStateCombo->setToolTip(tr("Layer state: choose one to restore it (LAYERSTATE)"));
    layers->addSlideOut(m_layerStateCombo); // Layer State e o apagado: na seta do título
    {
        auto* fade = new QWidget(this);
        auto* row = new QHBoxLayout(fade);
        row->setContentsMargins(0, 0, 0, 0);
        row->setSpacing(4);
        m_fadeButton = new QToolButton(fade);
        m_fadeButton->setIcon(icon("laylck"));
        m_fadeButton->setCheckable(true);
        m_fadeButton->setAutoRaise(true);
        m_fadeButton->setToolTip(tr("Locked Layer Fading: objects on locked layers look faded (LAYLOCKFADECTL)"));
        m_fadeSlider = new QSlider(Qt::Horizontal, fade);
        m_fadeSlider->setRange(0, 90);
        m_fadeSlider->setFixedWidth(110);
        m_fadeSlider->setToolTip(m_fadeButton->toolTip());
        auto* value = new QLabel(fade);
        value->setMinimumWidth(30);
        row->addWidget(m_fadeButton);
        row->addWidget(m_fadeSlider);
        row->addWidget(value);
        layers->addSlideOut(fade);
        const int saved = QSettings().value(QStringLiteral("layLockFade"), 50).toInt();
        auto show = [this, value] {
            const int v = DrawingView::lockFade();
            QSignalBlocker b1(m_fadeSlider), b2(m_fadeButton);
            m_fadeSlider->setValue(std::abs(v));
            m_fadeSlider->setEnabled(v > 0);
            m_fadeButton->setChecked(v > 0);
            value->setText(QStringLiteral("%1%").arg(std::abs(v)));
        };
        DrawingView::setLockFade(saved);
        show();
        connect(m_fadeSlider, &QSlider::valueChanged, this, [this, show](int v) {
            setLockFade(std::max(v, 1));
            show();
        });
        connect(m_fadeButton, &QToolButton::toggled, this, [this, show](bool on) {
            const int v = std::max(1, std::abs(DrawingView::lockFade()));
            setLockFade(on ? v : -v);
            show();
        });
        connect(this, &MainWindow::lockFadeChanged, this, show);
    }
    connect(m_layerStateCombo, &QComboBox::activated, this, [this](int index) {
        const QString data = m_layerStateCombo->itemData(index).toString();
        if (data == QLatin1String("#new")) {
            const QString name = LayerStatesDialog::newState(m_doc, this);
            if (!name.isEmpty())
                m_commandLine->print(tr("Layer state saved: %1").arg(name));
        } else if (data == QLatin1String("#manage")) {
            openLayerStates();
        } else if (!data.isEmpty()) {
            if (m_doc->restoreLayerState(data))
                m_commandLine->print(tr("Layer state restored: %1").arg(data));
        }
        refreshLayerStateCombo();
    });
    connect(m_doc, &Document::tablesChanged, this, &MainWindow::refreshLayerStateCombo);
    refreshLayerStateCombo();
    connect(m_layerCombo, &QComboBox::activated, this, [this](int index) {
        const QString layer = m_layerCombo->itemData(index).toString();
        if (layer.isEmpty())
            return;
        if (!m_doc->selection().empty()) {
            std::vector<std::pair<quint64, EntityPtr>> list;
            for (quint64 id : m_doc->selection()) {
                if (const EntityPtr e = m_doc->entity(id)) {
                    auto copy = e->clone();
                    copy->props.layer = layer;
                    list.emplace_back(id, copy);
                }
            }
            m_doc->replaceEntities(list, tr("Layer"));
        } else {
            m_doc->setCurrentLayer(layer);
        }
        refreshLayerCombo();
    });

    RibbonPanel* block = m_ribbon->addPanel(home, tr("Block"));
    auto insertMenu = [this](QToolButton* b) {
        // Como no AutoCAD: a seta do Insert abre os blocos recentes, favoritos ou de bibliotecas.
        auto* m = new QMenu(b);
        m->addAction(tr("Current Drawing Blocks..."), this, [this] { showBlocksPalette(0); });
        m->addAction(tr("Recent Blocks..."), this, [this] { showBlocksPalette(1); });
        m->addAction(tr("Favorite Blocks..."), this, [this] { showBlocksPalette(2); });
        m->addAction(tr("Blocks from Libraries..."), this, [this] { showBlocksPalette(3); });
        b->setMenu(m);
        b->setPopupMode(QToolButton::MenuButtonPopup);
    };
    insertMenu(block->addLarge(icon("insert"), tr("Insert"), tr("Insert a block (I)"), [this] { insertBlockFromRibbon(); }));
    block->addSmall(icon("blockcreate"), tr("Create"), tr("Create a block from objects (B)"), run("BLOCK"));
    block->addSmall(icon("attdef"), tr("Define Attributes"), tr("Attribute definition (ATT)"), run("ATTDEF"));
    block->addSmall(icon("bedit"), tr("Edit"), tr("Block Editor: edit a block and make it dynamic (BEDIT)"), [this] { blockEditor(); });
    block->addSmall(icon("attdef"), tr("Edit Attributes"), tr("Edit the attribute values of a block (EATTEDIT)"), run("EATTEDIT"));
    block->addSmall(icon("properties"), tr("Manage Attributes"), tr("Block Attribute Manager (BATTMAN)"), run("BATTMAN"));
    block->addSmall(icon("reverse"), tr("Synchronize"), tr("Update the attributes of the block references (ATTSYNC)"), run("ATTSYNC"));
    block->addSmall(icon("blockcreate"), tr("Write Block"), tr("Save objects or a block as a new DXF file (WBLOCK)"), run("WBLOCK"));

    RibbonPanel* props = m_ribbon->addPanel(home, tr("Properties"));
    props->addLarge(icon("matchprop"), tr("Match Properties"), tr("Match Properties (MA)"), run("MATCHPROP"));
    m_colorCombo = new QComboBox(this);
    m_linetypeCombo = new QComboBox(this);
    m_lineweightCombo = new QComboBox(this);
    for (QComboBox* c : {m_colorCombo, m_linetypeCombo, m_lineweightCombo}) {
        c->setMinimumWidth(150);
        props->addWidget(c);
    }
    m_colorCombo->setToolTip(tr("Color"));
    m_linetypeCombo->setToolTip(tr("Linetype"));
    m_lineweightCombo->setToolTip(tr("Lineweight"));

    // Aplica nas seleções; sem seleção, vale para os próximos objetos.
    auto applyProps = [this](const QString& description, const std::function<void(EntityProps&)>& fn) {
        if (m_doc->selection().empty()) {
            EntityProps p = m_doc->currentProps();
            fn(p);
            m_doc->setCurrentProps(p);
            return;
        }
        std::vector<std::pair<quint64, EntityPtr>> list;
        for (quint64 id : m_doc->selection()) {
            if (const EntityPtr e = m_doc->entity(id)) {
                auto copy = e->clone();
                fn(copy->props);
                list.emplace_back(id, copy);
            }
        }
        m_doc->replaceEntities(list, description);
    };
    connect(m_colorCombo, &QComboBox::activated, this, [this, applyProps](int index) {
        const QVariant data = m_colorCombo->itemData(index);
        if (!data.isValid())
            return;
        Color c;
        const int code = data.toInt();
        if (code == -1)
            c = Color::byLayer();
        else if (code == -2)
            c = Color::byBlock();
        else if (code == -3) {
            c = m_doc->currentProps().color;
            if (!ColorDialog::choose(c, true, this)) {
                refreshPropertyCombos();
                return;
            }
        } else
            c = Color::fromIndex(code);
        applyProps(tr("Color"), [c](EntityProps& p) { p.color = c; });
        refreshPropertyCombos();
    });
    connect(m_linetypeCombo, &QComboBox::activated, this, [this, applyProps](int index) {
        const QString lt = m_linetypeCombo->itemData(index).toString();
        if (lt.isEmpty())
            return;
        applyProps(tr("Linetype"), [lt](EntityProps& p) { p.linetype = lt; });
        refreshPropertyCombos();
    });
    connect(m_lineweightCombo, &QComboBox::activated, this, [this, applyProps](int index) {
        const QVariant data = m_lineweightCombo->itemData(index);
        if (!data.isValid())
            return;
        const int lw = data.toInt();
        applyProps(tr("Lineweight"), [lw](EntityProps& p) { p.lineweight = lw; });
        refreshPropertyCombos();
    });

    RibbonPanel* utilities = m_ribbon->addPanel(home, tr("Utilities"));
    {
        // Medir, como no AutoCAD: o botão mede distância; a setinha tem as outras medidas.
        QToolButton* measure = utilities->addLarge(icon("dist"), tr("Measure"), tr("Measure distance, radius, angle, area and volume (MEASUREGEOM / MEA)"), run("DIST"));
        auto* menu = new QMenu(measure);
        const std::pair<QString, QString> items[] = {
            {tr("Distance"), QStringLiteral("D")}, {tr("Radius"), QStringLiteral("R")},
            {tr("Angle"), QStringLiteral("A")},     {tr("Area"), QStringLiteral("AR")},
            {tr("Volume"), QStringLiteral("V")},    {tr("Quick"), QStringLiteral("Q")},
            {tr("ID Point"), QStringLiteral("ID")}};
        for (const auto& [label, cmd] : items)
            menu->addAction(icon("dist"), label, this, [this, cmd] {
                if (cmd == QLatin1String("ID")) {
                    runFromMenu(cmd);
                    return;
                }
                runFromMenu(QStringLiteral("MEASUREGEOM"));
                if (m_tools->isActive())
                    m_tools->input(cmd);
            });
        measure->setMenu(menu);
        measure->setPopupMode(QToolButton::MenuButtonPopup);
    }
    utilities->addSmall(icon("calc"), QString(), tr("Calculator") + QStringLiteral("\n") + tr("QuickCalc (Ctrl+8)"), run("QUICKCALC"));
    utilities->addSmall(icon("selectall"), QString(), tr("Select All") + QStringLiteral("\n") + tr("Select all objects (Ctrl+A)"), run("SELECTALL"));
    utilities->addSmall(icon("count"), QString(), tr("Count") + QStringLiteral("\n") + tr("Count the selected objects by type (COUNT)"), run("COUNT"));
    utilities->addSmall(icon("list"), QString(), tr("List") + QStringLiteral("\n") + tr("Information about the selected objects (LIST / LI)"), run("LIST"));

    RibbonPanel* clip = m_ribbon->addPanel(home, tr("Clipboard"));
    QToolButton* paste = clip->addLarge(icon("paste"), tr("Paste"), tr("Paste (Ctrl+V)"), run("PASTECLIP"));
    auto* pasteMenu = new QMenu(paste);
    pasteMenu->addAction(icon("paste"), tr("Paste"), this, [this] { runFromMenu(QStringLiteral("PASTECLIP")); });
    pasteMenu->addAction(icon("pasteorig"), tr("Paste to Original Coordinates"), this,
                         [this] { runFromMenu(QStringLiteral("PASTEORIG")); });
    pasteMenu->addAction(icon("pasteblock"), tr("Paste as Block"), this, [this] { runFromMenu(QStringLiteral("PASTEBLOCK")); });
    pasteMenu->addAction(icon("paste"), tr("Paste Special"), this, [this] { runFromMenu(QStringLiteral("PASTESPEC")); });
    paste->setMenu(pasteMenu);
    paste->setPopupMode(QToolButton::MenuButtonPopup);
    clip->addSmall(icon("cut"), QString(), tr("Cut") + QStringLiteral("\n") + tr("Cut (Ctrl+X)"), run("CUTCLIP"));
    clip->addSmall(icon("copyclip"), QString(), tr("Copy Clip") + QStringLiteral("\n") + tr("Copy to the clipboard (Ctrl+C)"), run("COPYCLIP"));
    clip->addSmall(icon("copybase"), QString(), tr("Copy with Base Point") + QStringLiteral("\n") + tr("Copy with a base point (Ctrl+Shift+C)"), run("COPYBASE"));

    // Aba Insert
    const QString insertTab = tr("Insert");
    RibbonPanel* blockDef = m_ribbon->addPanel(insertTab, tr("Block"));
    insertMenu(blockDef->addLarge(icon("insert"), tr("Insert"), tr("Insert a block (I)"), [this] { insertBlockFromRibbon(); }));
    blockDef->addLarge(icon("blockcreate"), tr("Create Block"), tr("Create a block from objects (B)"), run("BLOCK"));
    blockDef->addLarge(icon("attdef"), tr("Define Attributes"), tr("Attribute definition (ATT)"), run("ATTDEF"));
    blockDef->addLarge(icon("explode"), tr("Explode"), tr("Explode (X)"), run("EXPLODE"));
    blockDef->addLarge(icon("bedit"), tr("Block Editor"), tr("Edit a block and make it dynamic (BEDIT)"), [this] { blockEditor(); });
    {
        RibbonPanel* gisPanel = m_ribbon->addPanel(insertTab, tr("GIS"));
        gisPanel->addLarge(icon("mapimport"), tr("Map Import"), tr("Import Shapefile, GeoPackage, KML/KMZ, GeoJSON and GPX with their data (MAPIMPORT)"), run("MAPIMPORT"));
        gisPanel->addLarge(icon("mapexport"), tr("Map Export"), tr("Export to Shapefile, GeoPackage, KML/KMZ or GeoJSON (MAPEXPORT)"), run("MAPEXPORT"));
        gisPanel->addLarge(icon("mapiinsert"), tr("Map Image"), tr("Insert georeferenced images at their coordinates: GeoTIFF, world file, ECW (MAPIINSERT)"), run("MAPIINSERT"));
    }
    m_referencePanel = m_ribbon->addPanel(insertTab, tr("Reference"));
    m_referencePanel->addLarge(icon("image"), tr("Attach Image"),
                               tr("Attach an image (IMAGEATTACH). Georeferenced images (.jgw, .pgw, .tfw) go to their coordinates. "
                                  "Ctrl+V pastes a copied image."),
                               run("IMAGEATTACH"));
    m_referencePanel->addLarge(icon("xattach"), tr("Attach DXF"), tr("Attach a drawing as an external reference (XATTACH)"), run("XATTACH"));
    m_referencePanel->addLarge(icon("designcenter"), tr("DesignCenter"),
                               tr("Bring layouts, blocks, layers and styles from other drawings (ADCENTER, Ctrl+2)"), [this] { showDesignCenter(); });
    m_referencePanel->addLarge(icon("xref"), tr("External References"),
                               tr("Manage the attached drawings and images: reload, detach, bind, change path (XREF)"), run("XREF"));
    m_referencePanel->addLarge(icon("xclip"), tr("Clip"),
                               tr("Clip a block or external reference with a rectangle, a polygon or a polyline; "
                                  "Invert hides what is inside (XCLIP)"),
                               run("XCLIP"));
    m_referencePanel->addSmall(icon("refedit"), tr("Edit Reference"), tr("Edit a block in place, in this drawing (REFEDIT)"), run("REFEDIT"));
    m_referencePanel->addSmall(icon("adjust"), tr("Adjust"), tr("Brightness, contrast and fade of an image (ADJUST)"), run("ADJUST"));
    {
        // Frames: como o botão do AutoCAD (vary / hide / display and plot / display not plot).
        QToolButton* frames = m_referencePanel->addSmall(icon("imageframe"), tr("Frames"), tr("Image frames (FRAME)"), {});
        auto* menu = new QMenu(frames);
        menu->addAction(tr("Hide Frames"), this, [this] { runCommand(QStringLiteral("FRAME 0")); });
        menu->addAction(tr("Display and Plot Frames"), this, [this] { runCommand(QStringLiteral("FRAME 1")); });
        menu->addAction(tr("Display but Don't Plot Frames"), this, [this] { runCommand(QStringLiteral("FRAME 2")); });
        frames->setMenu(menu);
        frames->setPopupMode(QToolButton::InstantPopup);
    }
    {
        // Esmaecimento das referências externas (XDWGFADECTL), com o botão liga/desliga e a barra.
        auto* fade = new QWidget(this);
        auto* rowLayout = new QHBoxLayout(fade);
        rowLayout->setContentsMargins(0, 0, 0, 0);
        rowLayout->setSpacing(4);
        auto* button = new QToolButton(fade);
        button->setIcon(icon("xref"));
        button->setCheckable(true);
        button->setAutoRaise(true);
        button->setToolTip(tr("Xref fading: objects of external references look faded (XDWGFADECTL)"));
        auto* slider = new QSlider(Qt::Horizontal, fade);
        slider->setRange(0, 90);
        slider->setFixedWidth(110);
        slider->setToolTip(button->toolTip());
        auto* value = new QLabel(fade);
        value->setMinimumWidth(30);
        rowLayout->addWidget(button);
        rowLayout->addWidget(slider);
        rowLayout->addWidget(value);
        m_referencePanel->addWidget(fade, 3);
        DrawingView::setXrefFade(QSettings().value(QStringLiteral("xrefFade"), 50).toInt());
        BlockDefinition::imageFrame() = std::clamp(QSettings().value(QStringLiteral("imageFrame"), 1).toInt(), 0, 2);
        auto show = [button, slider, value] {
            const int v = DrawingView::xrefFade();
            QSignalBlocker b1(slider), b2(button);
            slider->setValue(std::abs(v));
            slider->setEnabled(v > 0);
            button->setChecked(v > 0);
            value->setText(QStringLiteral("%1%").arg(std::abs(v)));
        };
        show();
        connect(slider, &QSlider::valueChanged, this, [this, show](int v) {
            setXrefFade(std::max(v, 1));
            show();
        });
        connect(button, &QToolButton::toggled, this, [this, show](bool on) {
            const int v = std::max(1, std::abs(DrawingView::xrefFade()));
            setXrefFade(on ? v : -v);
            show();
        });
        connect(this, &MainWindow::xrefFadeChanged, this, show);
    }

    // Aba de contexto: Edit Reference (REFEDIT, editar bloco no próprio desenho)
    m_refEditTab = tr("Edit Reference");
    RibbonPanel* refPanel = m_ribbon->addPanel(m_refEditTab, tr("Edit Reference"));
    refPanel->addLarge(icon("save"), tr("Save Changes"), tr("Save the changes to the block (REFCLOSE Save)"), [this] { refClose(true); });
    refPanel->addLarge(icon("bclose"), tr("Discard Changes"), tr("Discard the changes (REFCLOSE Discard)"), [this] { refClose(false); });
    refPanel->addSmall(icon("laycur"), tr("Add to Working Set"), tr("Objects you pick go into the block (REFSET Add)"), [this] { refSet(true); });
    refPanel->addSmall(icon("laydel"), tr("Remove from Working Set"), tr("Objects you pick leave the block (REFSET Remove)"), [this] { refSet(false); });
    m_ribbon->setTabShown(m_refEditTab, false);

    // Aba de contexto: Editor de blocos (só aparece com o BEDIT aberto)
    m_blockEditorTab = tr("Block Editor");
    RibbonPanel* beOpen = m_ribbon->addPanel(m_blockEditorTab, tr("Open/Save"));
    beOpen->addLarge(icon("save"), tr("Save Block"), tr("Save the block; every insertion is updated (BSAVE)"), run("BSAVE"));
    beOpen->addSmall(icon("save"), tr("Save As"), tr("Save as another block (BSAVEAS)"), run("BSAVEAS"));
    beOpen->addSmall(icon("bedit"), tr("Edit Block"), tr("Open another block (BEDIT)"), [this] { blockEditor(); });
    RibbonPanel* beGeometry = m_ribbon->addPanel(m_blockEditorTab, tr("Geometry"));
    beGeometry->addLarge(icon("basepoint"), tr("Base Point"), tr("Base point of the block (BASE)"), run("BASE"));
    beGeometry->addSmall(icon("attdef"), tr("Attribute"), tr("Attribute definition (ATT)"), run("ATTDEF"));
    RibbonPanel* beParams = m_ribbon->addPanel(m_blockEditorTab, tr("Parameters"));
    beParams->addSmall(icon("bparamlinear"), tr("Linear"), tr("Linear parameter: a distance (BPARAMETER Linear)"), run("BPARAMLINEAR"));
    beParams->addSmall(icon("bparampoint"), tr("Point"), tr("Point parameter: a position (BPARAMETER Point)"), run("BPARAMPOINT"));
    beParams->addSmall(icon("bparampolar"), tr("Polar"), tr("Polar parameter: distance and angle (BPARAMETER Polar)"), run("BPARAMPOLAR"));
    beParams->addSmall(icon("bparamxy"), tr("XY"), tr("XY parameter: width and height (BPARAMETER XY)"), run("BPARAMXY"));
    beParams->addSmall(icon("bparamrotation"), tr("Rotation"), tr("Rotation parameter: an angle (BPARAMETER Rotation)"), run("BPARAMROTATION"));
    beParams->addSmall(icon("bparamflip"), tr("Flip"), tr("Flip parameter: mirror (BPARAMETER Flip)"), run("BPARAMFLIP"));
    beParams->addSmall(icon("bparamvisibility"), tr("Visibility"), tr("Visibility parameter: states that show or hide objects (BPARAMETER Visibility)"), run("BPARAMVISIBILITY"));
    RibbonPanel* beActions = m_ribbon->addPanel(m_blockEditorTab, tr("Actions"));
    beActions->addSmall(icon("move"), tr("Move"), tr("Move action: select objects, then the parameter (BACTION Move)"), run("BACTIONMOVE"));
    beActions->addSmall(icon("stretch"), tr("Stretch"), tr("Stretch action: select objects, the parameter and the stretch frame (BACTION Stretch)"), run("BACTIONSTRETCH"));
    beActions->addSmall(icon("scale"), tr("Scale"), tr("Scale action (BACTION Scale)"), run("BACTIONSCALE"));
    beActions->addSmall(icon("rotate"), tr("Rotate"), tr("Rotate action, with a rotation parameter (BACTION Rotate)"), run("BACTIONROTATE"));
    beActions->addSmall(icon("mirror"), tr("Flip"), tr("Flip action, with a flip parameter (BACTION Flip)"), run("BACTIONFLIP"));
    beActions->addSmall(icon("array"), tr("Array"), tr("Array action: repeats objects along the parameter (BACTION Array)"), run("BACTIONARRAY"));
    RibbonPanel* beVisibility = m_ribbon->addPanel(m_blockEditorTab, tr("Visibility"));
    m_visStateCombo = new QComboBox(this);
    m_visStateCombo->setMinimumWidth(150);
    m_visStateCombo->setToolTip(tr("Visibility state being edited"));
    beVisibility->addWidget(m_visStateCombo, 2);
    beVisibility->addSmall(icon("bvhide"), tr("Make Invisible"), tr("Hide the selected objects in this state (BVHIDE)"), run("BVHIDE"));
    beVisibility->addSmall(icon("bvshow"), tr("Make Visible"), tr("Show the selected objects in this state (BVSHOW)"), run("BVSHOW"));
    beVisibility->addSmall(icon("bvstate"), tr("States"), tr("New, rename and delete visibility states (BVSTATE)"), [this] { blockVisibilityStates(); });
    connect(m_visStateCombo, &QComboBox::activated, this, [this](int index) { m_doc->setBlockEditorState(index); });
    RibbonPanel* beClose = m_ribbon->addPanel(m_blockEditorTab, tr("Close"));
    beClose->addLarge(icon("bclose"), tr("Close Block Editor"), tr("Close the Block Editor (BCLOSE)"), run("BCLOSE"));
    m_ribbon->setTabShown(m_blockEditorTab, false);

    // Aba Annotate
    const QString annotate = tr("Annotate");
    RibbonPanel* text = m_ribbon->addPanel(annotate, tr("Text"));
    QToolButton* textButton = text->addLarge(icon("text"), tr("Multiline Text"), tr("Multiline text (MTEXT / T)"), run("MTEXT"));
    auto* textMenu = new QMenu(textButton);
    textMenu->addAction(icon("text"), tr("Multiline Text"), this, [this] { runFromMenu(QStringLiteral("MTEXT")); });
    textMenu->addAction(icon("text"), tr("Single Line"), this, [this] { runFromMenu(QStringLiteral("TEXT")); });
    textButton->setMenu(textMenu);
    textButton->setPopupMode(QToolButton::MenuButtonPopup);
    text->addSmall(icon("text"), tr("Edit Text"), tr("Edit a text you pick (TEXTEDIT)"), run("TEXTEDIT"));
    text->addSmall(icon("list"), tr("Find text"), tr("Find and replace text (FIND)"), run("FIND"));
    text->addSmall(icon("text"), tr("Text Style"), tr("Text Style manager (STYLE)"), [this] { openTextStyles(); });
    RibbonPanel* dims = m_ribbon->addPanel(annotate, tr("Dimensions"));
    dims->addLarge(icon("dim"), tr("Dimension"), tr("Dimension by the object: line, arc, circle or two points (DIM)"), run("DIM"));
    addDimensionMenu(dims->addLarge(icon("dimlinear"), tr("Linear"), tr("Linear dimension (DIMLINEAR)"), run("DIMLINEAR")));
    dims->addSmall(icon("dimcontinue"), tr("Continue"), tr("Continue from the last dimension (DIMCONTINUE)"), run("DIMCONTINUE"));
    dims->addSmall(icon("dimbaseline"), tr("Baseline"), tr("Baseline dimension (DIMBASELINE)"), run("DIMBASELINE"));
    dims->addSmall(icon("dimstyle"), tr("Dimension Style"), tr("Dimension Style Manager (DIMSTYLE)"), [this] { openDimStyles(); });
    dims->addWidget(makeDimStyleCombo(), 2);
    RibbonPanel* leaders = m_ribbon->addPanel(annotate, tr("Leaders"));
    addMLeaderMenu(leaders->addLarge(icon("mleader"), tr("Multileader"), tr("Multileader (MLEADER)"), run("MLEADER")));
    leaders->addSmall(icon("mleaderadd"), tr("Add Leader"), tr("Add leader lines to a multileader (MLEADEREDIT)"), run("AIMLEADEREDITADD"));
    leaders->addSmall(icon("mleaderremove"), tr("Remove Leader"), tr("Remove leader lines of a multileader (MLEADEREDIT)"), run("AIMLEADEREDITREMOVE"));
    leaders->addSmall(icon("mleaderalign"), tr("Align"), tr("Align multileaders (MLEADERALIGN)"), run("MLEADERALIGN"));
    leaders->addSmall(icon("mleadercollect"), tr("Collect"),
                      tr("Gather the blocks of several multileaders into one multileader (MLEADERCOLLECT)"), run("MLEADERCOLLECT"));
    leaders->addSmall(icon("mleaderstyle"), tr("Multileader Style"), tr("Multileader Style Manager (MLEADERSTYLE)"), [this] { openMLeaderStyles(); });
    leaders->addWidget(makeMLeaderStyleCombo(), 2);
    RibbonPanel* tables = m_ribbon->addPanel(annotate, tr("Tables"));
    tables->addLarge(icon("table"), tr("Table"), tr("Insert a table (TABLE)"), run("TABLE"));
    tables->addSmall(icon("tablerowabove"), tr("Row Above"), tr("Insert a row above the cell you pick"), run("TABLEROWABOVE"));
    tables->addSmall(icon("tablerowbelow"), tr("Row Below"), tr("Insert a row below the cell you pick"), run("TABLEROWBELOW"));
    tables->addSmall(icon("tablerowdelete"), tr("Delete Row"), tr("Delete the row of the cell you pick"), run("TABLEROWDELETE"));
    tables->addSmall(icon("tablecolleft"), tr("Column Left"), tr("Insert a column to the left of the cell you pick"), run("TABLECOLLEFT"));
    tables->addSmall(icon("tablecolright"), tr("Column Right"), tr("Insert a column to the right of the cell you pick"), run("TABLECOLRIGHT"));
    tables->addSmall(icon("tablecoldelete"), tr("Delete Column"), tr("Delete the column of the cell you pick"), run("TABLECOLDELETE"));
    tables->addSmall(icon("tablemerge"), tr("Merge Cells"), tr("Merge cells: pick one corner cell, then the opposite"), run("TABLEMERGE"));
    tables->addSmall(icon("tableunmerge"), tr("Unmerge"), tr("Unmerge the cell you pick"), run("TABLEUNMERGE"));
    tables->addSmall(icon("tableexport"), tr("Export"), tr("Export a table to a CSV file (TABLEEXPORT)"), run("TABLEEXPORT"));
    tables->addSmall(icon("tablestyle"), tr("Table Style"), tr("Table Style manager (TABLESTYLE)"), [this] { openTableStyles(); });
    tables->addWidget(makeTableStyleCombo(), 2);
    RibbonPanel* markup = m_ribbon->addPanel(annotate, tr("Markup"));
    QToolButton* cloud = markup->addLarge(icon("revcloud"), tr("Revision Cloud"), tr("Revision cloud (REVCLOUD)"), run("REVCLOUD"));
    auto* cloudMenu = new QMenu(cloud);
    const std::pair<const char*, QString> cloudTypes[] = {{"R", tr("Rectangular")}, {"P", tr("Polygonal")}, {"F", tr("Freehand")}};
    for (const auto& [opt, label] : cloudTypes) {
        const QString o = QString::fromLatin1(opt);
        cloudMenu->addAction(icon("revcloud"), label, this, [this, o] {
            runFromMenu(QStringLiteral("REVCLOUD"));
            if (m_tools->isActive())
                m_tools->input(o);
        });
    }
    cloud->setMenu(cloudMenu);
    cloud->setPopupMode(QToolButton::MenuButtonPopup);
    markup->addSmall(icon("wipeout"), tr("Wipeout"), tr("Hide what is behind an area (WIPEOUT)"), run("WIPEOUT"));

    // Aba Parametric (restrições geométricas e de cota)
    const QString parametric = tr("Parametric");
    RibbonPanel* geo = m_ribbon->addPanel(parametric, tr("Geometric"));
    geo->addLarge(icon("autoconstrain"), tr("Auto Constrain"), tr("Apply the constraints that the selected objects already follow (AUTOCONSTRAIN)"), run("AUTOCONSTRAIN"));
    geo->addSmall(icon("gccoincident"), QString(), tr("Coincident") + QStringLiteral("\n") + tr("Two points stay together, or a point stays on an object (GCCOINCIDENT)"), run("GCCOINCIDENT"));
    geo->addSmall(icon("gccollinear"), QString(), tr("Collinear") + QStringLiteral("\n") + tr("Two lines on the same straight line (GCCOLLINEAR)"), run("GCCOLLINEAR"));
    geo->addSmall(icon("gcconcentric"), QString(), tr("Concentric") + QStringLiteral("\n") + tr("Circles and arcs with the same center (GCCONCENTRIC)"), run("GCCONCENTRIC"));
    geo->addSmall(icon("gcfix"), QString(), tr("Fix") + QStringLiteral("\n") + tr("A point or an object stays where it is (GCFIX)"), run("GCFIX"));
    geo->addSmall(icon("gcparallel"), QString(), tr("Parallel") + QStringLiteral("\n") + tr("Two lines stay parallel (GCPARALLEL)"), run("GCPARALLEL"));
    geo->addSmall(icon("gcperpendicular"), QString(), tr("Perpendicular") + QStringLiteral("\n") + tr("Two lines at 90 degrees (GCPERPENDICULAR)"), run("GCPERPENDICULAR"));
    geo->addSmall(icon("gchorizontal"), QString(), tr("Horizontal") + QStringLiteral("\n") + tr("A line or two points stay horizontal (GCHORIZONTAL)"), run("GCHORIZONTAL"));
    geo->addSmall(icon("gcvertical"), QString(), tr("Vertical") + QStringLiteral("\n") + tr("A line or two points stay vertical (GCVERTICAL)"), run("GCVERTICAL"));
    geo->addSmall(icon("gctangent"), QString(), tr("Tangent") + QStringLiteral("\n") + tr("A line or curve touches a circle or arc (GCTANGENT)"), run("GCTANGENT"));
    geo->addSmall(icon("gcsymmetric"), QString(), tr("Symmetric") + QStringLiteral("\n") + tr("Two objects or points mirror each other about a line (GCSYMMETRIC)"), run("GCSYMMETRIC"));
    geo->addSmall(icon("gcequal"), QString(), tr("Equal") + QStringLiteral("\n") + tr("Same length (lines) or same radius (circles and arcs) (GCEQUAL)"), run("GCEQUAL"));
    geo->addSmall(icon("cbarshow"), tr("Show All"), tr("Show all constraint bars"), [this] {
        for (DrawingView* v : m_views)
            v->setConstraintBars({}, 2);
    });
    geo->addSmall(icon("cbarhide"), tr("Hide All"), tr("Hide all constraint bars"), [this] {
        for (DrawingView* v : m_views)
            v->setConstraintBars({}, 3);
    });
    geo->addSmall(icon("cbarshow"), tr("Show/Hide"), tr("Show or hide the constraint bars of the objects you select (CONSTRAINTBAR)"), run("CONSTRAINTBAR"));
    RibbonPanel* dimc = m_ribbon->addPanel(parametric, tr("Dimensional"));
    dimc->addLarge(icon("dimlinear"), tr("Linear"), tr("Horizontal or vertical distance that drives the geometry (DCLINEAR)"), run("DCLINEAR"));
    dimc->addSmall(icon("dimaligned"), tr("Aligned"), tr("Distance between two points (DCALIGNED)"), run("DCALIGNED"));
    dimc->addSmall(icon("dimangular"), tr("Angular"), tr("Angle between two lines or of an arc (DCANGULAR)"), run("DCANGULAR"));
    dimc->addSmall(icon("dimradius"), tr("Radius"), tr("Radius of a circle or arc (DCRADIUS)"), run("DCRADIUS"));
    dimc->addSmall(icon("dimdiameter"), tr("Diameter"), tr("Diameter of a circle or arc (DCDIAMETER)"), run("DCDIAMETER"));
    dimc->addSmall(icon("dcdisplay"), tr("Show Dynamic"), tr("Show or hide the dimensional constraints (DCDISPLAY)"), run("DCDISPLAY"));
    RibbonPanel* pmanage = m_ribbon->addPanel(parametric, tr("Manage"));
    pmanage->addLarge(icon("delconstraint"), tr("Delete Constraints"), tr("Remove all constraints of the selected objects (DELCONSTRAINT)"), run("DELCONSTRAINT"));
    pmanage->addLarge(icon("parameters"), tr("Parameters Manager"), tr("Names, values and expressions of the dimensional constraints (PARAMETERS)"), run("PARAMETERS"));

    // Aba View
    const QString viewTab = tr("View");
    RibbonPanel* navigate = m_ribbon->addPanel(viewTab, tr("Navigate"));
    navigate->addLarge(icon("zoomext"), tr("Extents"), tr("Zoom extents (Z E)"), [this] { m_view->zoomExtents(); });
    navigate->addLarge(icon("pan"), tr("Pan"), tr("Pan (P)"), run("PAN"));
    navigate->addSmall(icon("zoomin"), tr("Zoom In"), tr("Zoom in"), [this] { m_view->zoomIn(); });
    navigate->addSmall(icon("zoomout"), tr("Zoom Out"), tr("Zoom out"), [this] { m_view->zoomOut(); });
    navigate->addSmall(icon("home"), tr("Initial View"), tr("Initial view"), [this] { m_view->zoomHome(); });
    RibbonPanel* views = m_ribbon->addPanel(viewTab, tr("Views"));
    QToolButton* viewsButton = views->addLarge(icon("v3d_swiso"), tr("Views"), tr("Ready views: top, sides and isometric"), [] {});
    auto* viewsMenu = new QMenu(viewsButton);
    const std::pair<const char*, QString> viewList[] = {
        {"TOP", tr("Top")},     {"BOTTOM", tr("Bottom")}, {"LEFT", tr("Left")},          {"RIGHT", tr("Right")},
        {"FRONT", tr("Front")}, {"BACK", tr("Back")},     {"SWISO", tr("SW Isometric")}, {"SEISO", tr("SE Isometric")},
        {"NEISO", tr("NE Isometric")}, {"NWISO", tr("NW Isometric")}};
    for (const auto& [code, label] : viewList) {
        const QString c = QString::fromLatin1(code);
        if (c == QLatin1String("SWISO"))
            viewsMenu->addSeparator();
        viewsMenu->addAction(Icons::get(QStringLiteral("v3d_") + c.toLower()), label, this,
                             [this, c] { runFromMenu(QStringLiteral("-VIEW ") + c); });
    }
    viewsButton->setMenu(viewsMenu);
    viewsButton->setPopupMode(QToolButton::InstantPopup);
    views->addLarge(icon("orbit"), tr("Orbit"), tr("Orbit in 3D (3DORBIT). Also Shift + middle button"), run("3DORBIT"));
    QToolButton* stylesButton = views->addLarge(icon("s3_visualstyles"), tr("Visual Styles"),
                                                tr("How the Model is shown: wireframe, hidden, conceptual, shaded... (VSCURRENT)"), [] {});
    QObject::disconnect(stylesButton, &QToolButton::clicked, nullptr, nullptr);
    connect(stylesButton, &QToolButton::clicked, this, [this, stylesButton] {
        if (m_doc->currentSpace() != 0)
            runFromMenu(QStringLiteral("VSCURRENT")); // avisa que é no Model
        else
            showViewportControlMenu(2, stylesButton->mapToGlobal(QPoint(0, stylesButton->height())));
    });
    views->addSmall(icon("v3d_top"), tr("Top"), tr("Back to the plan view (PLAN)"), run("PLAN"));
    RibbonPanel* modelVp = m_ribbon->addPanel(viewTab, tr("Model Viewports"));
    QToolButton* vpConfig = modelVp->addLarge(icon("vp_4"), tr("Viewport Configuration"),
                                              tr("Split the Model screen in 1, 2, 3 or 4 windows (VPORTS)"), [] {});
    auto* vpMenu = new QMenu(vpConfig);
    const std::pair<const char*, QString> vpConfigs[] = {
        {"1", tr("Single")},          {"2V", tr("Two: Vertical")},  {"2H", tr("Two: Horizontal")},
        {"3R", tr("Three: Right")},   {"3L", tr("Three: Left")},    {"3A", tr("Three: Above")},
        {"3B", tr("Three: Below")},   {"3V", tr("Three: Vertical")}, {"3H", tr("Three: Horizontal")},
        {"4", tr("Four: Equal")}};
    for (const auto& [code, label] : vpConfigs) {
        const QString c = QString::fromLatin1(code);
        vpMenu->addAction(Icons::get(QStringLiteral("vp_") + c.toLower()), label, this,
                          [this, c] { runFromMenu(QStringLiteral("VPORTS ") + c); });
    }
    vpMenu->addSeparator();
    vpMenu->addAction(Icons::get(QStringLiteral("vp_4")), tr("Viewports..."), this, [this] { runFromMenu(QStringLiteral("VPORTS")); });
    vpConfig->setMenu(vpMenu);
    vpConfig->setPopupMode(QToolButton::InstantPopup);
    modelVp->addSmall(icon("vp_1"), tr("Join"), tr("Back to one window (VPORTS 1)"), run("VPORTS 1"));
    RibbonPanel* palettes = m_ribbon->addPanel(viewTab, tr("Palettes"));
    palettes->addLarge(icon("properties"), tr("Properties"), tr("Properties (Ctrl+1)"), [this] { showProperties(); });
    palettes->addLarge(icon("calc"), tr("QuickCalc"), tr("Calculator (QUICKCALC, Ctrl+8; CAL on the command line)"),
                       [this] { showQuickCalc(); });
    palettes->addLarge(icon("layers"), tr("Layer Properties"), tr("Layer Properties Manager (LA)"),
                       [this] { openLayerManager(); });
    palettes->addLarge(icon("designcenter"), tr("DesignCenter"),
                       tr("Bring layouts, blocks, layers and styles from other drawings (ADCENTER, Ctrl+2)"), [this] { showDesignCenter(); });
    palettes->addAction(m_commandLineAction);
    RibbonPanel* display = m_ribbon->addPanel(viewTab, tr("Display"));
    display->addAction(m_gridAction);
    display->addAction(m_gridLabelsAction);

    // Aba Output (impressão)
    const QString output = tr("Output");
    RibbonPanel* plotPanel = m_ribbon->addPanel(output, tr("Plot"));
    plotPanel->addLarge(icon("plot"), tr("Plot"), tr("Plot to PDF or printer (Ctrl+P)"), run("PLOT"));
    plotPanel->addLarge(icon("pagesetup"), tr("Page Setup"), tr("Page setup of this sheet (PAGESETUP)"), run("PAGESETUP"));
    plotPanel->addLarge(icon("publish"), tr("Publish"), tr("Several sheets in one PDF (PUBLISH)"), run("PUBLISH"));
    RibbonPanel* exportPanel = m_ribbon->addPanel(output, tr("Export"));
    QToolButton* exportPdf = exportPanel->addLarge(icon("pdf"), tr("Export PDF"),
                                                   tr("PDF of this sheet with its page setup (EXPORTPDF)"), run("EXPORTPDF"));
    auto* exportPdfMenu = new QMenu(exportPdf);
    exportPdfMenu->addAction(tr("Current Layout"), this, [this] { runFromMenu(QStringLiteral("EXPORTPDF")); });
    exportPdfMenu->addAction(tr("All Layouts"), this, [this] { runFromMenu(QStringLiteral("-PUBLISH")); });
    exportPdf->setMenu(exportPdfMenu);
    exportPdf->setPopupMode(QToolButton::MenuButtonPopup);

    // Aba Manage
    const QString manage = tr("Manage");
    RibbonPanel* cleanup = m_ribbon->addPanel(manage, tr("Cleanup"));
    cleanup->addLarge(icon("purge"), tr("Purge"), tr("Remove unused blocks and layers (PU)"), run("PURGE"));
    RibbonPanel* geoPanel = m_ribbon->addPanel(manage, tr("Coordinates"));
    geoPanel->addLarge(icon("coordsys"), tr("Coordinate System"),
                       tr("Datum (SIRGAS 2000, WGS 84, SAD 69, Córrego Alegre) and zone (UTM 1-60 N/S, LTM) of the drawing; "
                          "can convert the whole drawing (COORDSYS)"), run("COORDSYS"));
    geoPanel->addLarge(icon("convcoord"), tr("Convert Coordinates"),
                       tr("Convert a point between datums, zones and latitude/longitude (CONVCOORD)"), run("CONVCOORD"));
    {
        QToolButton* geoButton = geoPanel->addLarge(icon("geomap"), tr("Geolocation"),
                                                    tr("Geographic location and online map under the drawing (GEOGRAPHICLOCATION / GEOMAP)"),
                                                    run("GEOGRAPHICLOCATION"));
        auto* geoMenu = new QMenu(geoButton);
        geoMenu->addAction(icon("coordsys"), tr("Geographic Location..."), this, [this] { runFromMenu(QStringLiteral("GEOGRAPHICLOCATION")); });
        geoMenu->addSeparator();
        geoMenu->addAction(icon("geomap"), tr("Map: Road (OpenStreetMap)"), this, [this] { runFromMenu(QStringLiteral("GEOMAP ROAD")); });
        geoMenu->addAction(tr("Map: Off"), this, [this] { runFromMenu(QStringLiteral("GEOMAP OFF")); });
        geoButton->setMenu(geoMenu);
        geoButton->setPopupMode(QToolButton::MenuButtonPopup);
    }
    RibbonPanel* settings = m_ribbon->addPanel(manage, tr("Settings"));
    settings->addLarge(icon("units"), tr("Units"), tr("Drawing units: length, angle, direction and insertion units (UNITS / UN)"), run("UNITS"));
    QToolButton* language = settings->addLarge(icon("language"), tr("Language"), tr("Language / Idioma"), [] {});
    auto* languageMenu = new QMenu(language);
    languageMenu->addActions(m_languageActions);
    language->setMenu(languageMenu);
    language->setPopupMode(QToolButton::InstantPopup);

    // Aba de contexto da hachura: aparece no HATCH ou com hachura selecionada (depois do Manage).
    m_hatchTab = tr("Hatch");
    RibbonPanel* hBoundary = m_ribbon->addPanel(m_hatchTab, tr("Boundaries"));
    hBoundary->addLarge(icon("hatch"), tr("Pick Points"), tr("Click inside closed areas"), [this] { m_tools->hatchPickMode(); });
    hBoundary->addLarge(icon("pline"), tr("Select Objects"), tr("Select closed polylines, rectangles, polygons or circles"),
                        [this] { m_tools->hatchSelectMode(); });
    RibbonPanel* hPattern = m_ribbon->addPanel(m_hatchTab, tr("Pattern"));
    m_hatchPatternCombo = new QComboBox(this);
    m_hatchPatternCombo->setMinimumWidth(130);
    for (const HatchPattern& p : hatchPatterns())
        m_hatchPatternCombo->addItem(p.name);
    m_hatchPatternCombo->insertSeparator(m_hatchPatternCombo->count());
    for (const QString& g : HatchEntity::gradientNames()) // gradientes (GRADIENT)
        m_hatchPatternCombo->addItem(g);
    m_hatchPatternCombo->setToolTip(tr("Hatch pattern"));
    hPattern->addWidget(m_hatchPatternCombo, 2);
    RibbonPanel* hProps = m_ribbon->addPanel(m_hatchTab, tr("Properties"));
    m_hatchScaleSpin = new QDoubleSpinBox(this);
    m_hatchScaleSpin->setDecimals(4);
    m_hatchScaleSpin->setRange(0.0001, 1e6);
    m_hatchScaleSpin->setPrefix(tr("Scale "));
    m_hatchScaleSpin->setToolTip(tr("Pattern scale"));
    m_hatchScaleSpin->setKeyboardTracking(false); // aplica no Enter, nas setas e ao sair
    hProps->addWidget(m_hatchScaleSpin, 2);
    m_hatchAngleSpin = new QDoubleSpinBox(this);
    m_hatchAngleSpin->setDecimals(2);
    m_hatchAngleSpin->setRange(-360, 360);
    m_hatchAngleSpin->setPrefix(tr("Angle "));
    m_hatchAngleSpin->setSuffix(QStringLiteral("\u00B0"));
    m_hatchAngleSpin->setToolTip(tr("Pattern angle"));
    m_hatchAngleSpin->setKeyboardTracking(false);
    hProps->addWidget(m_hatchAngleSpin, 2);
    RibbonPanel* hGradient = m_ribbon->addPanel(m_hatchTab, tr("Gradient"));
    for (int k = 0; k < 2; ++k) {
        m_gradButtons[k] = hGradient->addSmall(QIcon(), k == 0 ? tr("Color 1") : tr("Color 2"),
                                               k == 0 ? tr("Hatch color (first gradient color in GR_... patterns)")
                                                      : tr("Second gradient color (two-color gradients GR_...)"),
                                               [this, k] { pickGradientColor(k); });
    }
    RibbonPanel* hOrigin = m_ribbon->addPanel(m_hatchTab, tr("Origin"));
    hOrigin->addLarge(icon("point"), tr("Set Origin"), tr("Click the point where the pattern starts"), [this] {
        const std::vector<quint64> ids = selectedHatches();
        if (ids.empty()) {
            m_commandLine->print(tr("Select a hatch first."));
            return;
        }
        m_tools->startPickPoints({tr("Specify the new origin of the pattern:")}, [this, ids](const std::vector<WorldPoint>& pts) {
            std::vector<std::pair<quint64, EntityPtr>> changes;
            for (quint64 id : ids)
                if (const EntityPtr e = m_doc->entity(id)) {
                    auto h = std::static_pointer_cast<HatchEntity>(e->clone());
                    h->origin = pts.front();
                    changes.push_back({id, h});
                }
            m_doc->replaceEntities(changes, tr("Hatch origin"));
            m_doc->select(ids);
        });
    });
    RibbonPanel* hOptions = m_ribbon->addPanel(m_hatchTab, tr("Options"));
    m_hatchAssocCheck = new QCheckBox(tr("Associative"), this);
    m_hatchAssocCheck->setToolTip(tr("The hatch follows its boundary when the boundary is moved or edited"));
    hOptions->addWidget(m_hatchAssocCheck, 2);
    RibbonPanel* hClose = m_ribbon->addPanel(m_hatchTab, tr("Close"));
    hClose->addLarge(icon("bclose"), tr("Close Hatch"), tr("Finish the hatch (Enter)"), [this] {
        if (m_tools->hatchActive())
            m_tools->finishHatch();
        else
            m_doc->clearSelection();
    });
    m_ribbon->setTabShown(m_hatchTab, false);
    connect(m_hatchPatternCombo, &QComboBox::activated, this, [this] { applyHatchOptions(); });
    connect(m_hatchScaleSpin, &QDoubleSpinBox::valueChanged, this, [this] { applyHatchOptions(); });
    connect(m_hatchAngleSpin, &QDoubleSpinBox::valueChanged, this, [this] { applyHatchOptions(); });
    connect(m_hatchScaleSpin, &QDoubleSpinBox::editingFinished, this, [this] { applyHatchOptions(); });
    connect(m_hatchAngleSpin, &QDoubleSpinBox::editingFinished, this, [this] { applyHatchOptions(); });
    connect(m_hatchAssocCheck, &QCheckBox::toggled, this, [this] { applyHatchOptions(); });
    connect(m_doc, &Document::selectionChanged, this, &MainWindow::refreshHatchUi);
    connect(m_doc, &Document::changed, this, &MainWindow::refreshHatchUi);
    connect(m_tools, &ToolManager::previewChanged, this, &MainWindow::refreshHatchUi);
    connect(m_tools, &ToolManager::message, this, &MainWindow::refreshHatchUi);
    connect(m_tools, &ToolManager::listRequested, this, &MainWindow::listSelection);
    connect(m_tools, &ToolManager::attributeEditRequested, this, &MainWindow::editAttributes);

    // Abas de contexto da folha (no fim da faixa, como no AutoCAD): Layout e Layout Tools
    createLayoutRibbon();

    // Workspaces: Drafting & Annotation (as abas acima) e 3D Modeling (MainWindow3D.cpp).
    m_tabs2D = {home, insertTab, annotate, parametric, viewTab, manage, output};
    create3DRibbon();
    m_tabs3D << parametric << insertTab << annotate << viewTab << manage << output;
    // InfoModel 3D (civil, como o Civil 3D): MainWindowCivil.cpp.
    createCivilRibbon();
}

void MainWindow::pickGradientColor(int which)
{
    const std::vector<quint64> ids = m_tools->hatchActive() ? std::vector<quint64>{} : selectedHatches();
    const QString pattern = ids.empty() ? m_tools->hatchPattern()
                                        : static_cast<const HatchEntity&>(*m_doc->entity(ids.front())).pattern;
    if (which == 0 && !pattern.startsWith(QLatin1String("GR_"), Qt::CaseInsensitive)) {
        // Hachura de padrão: Color 1 é a cor da hachura (ByLayer, índice ou RGB), como no AutoCAD.
        Color c = m_tools->hatchColor.value_or(m_doc->currentProps().color);
        if (!ids.empty())
            c = m_doc->entity(ids.front())->props.color;
        if (!ColorDialog::choose(c, true, this))
            return;
        if (ids.empty()) {
            m_tools->hatchColor = c;
            emit m_tools->previewChanged();
        } else {
            std::vector<std::pair<quint64, EntityPtr>> changes;
            for (quint64 id : ids) {
                auto h = m_doc->entity(id)->clone();
                h->props.color = c;
                changes.push_back({id, EntityPtr(h)});
            }
            m_doc->replaceEntities(changes, tr("Hatch color"));
            m_doc->select(ids);
        }
        refreshHatchUi();
        return;
    }
    Color c = which == 0 ? m_tools->gradColor1 : m_tools->gradColor2;
    if (!ids.empty()) {
        const auto& h = static_cast<const HatchEntity&>(*m_doc->entity(ids.front()));
        c = which == 0 ? h.gradColor1 : h.gradColor2;
    }
    if (!ColorDialog::choose(c, false, this))
        return;
    (which == 0 ? m_tools->gradColor1 : m_tools->gradColor2) = c;
    std::vector<std::pair<quint64, EntityPtr>> changes;
    for (quint64 id : ids) {
        auto h = std::static_pointer_cast<HatchEntity>(m_doc->entity(id)->clone());
        (which == 0 ? h->gradColor1 : h->gradColor2) = c;
        changes.push_back({id, h});
    }
    if (!changes.empty()) {
        m_doc->replaceEntities(changes, tr("Gradient color"));
        m_doc->select(ids);
    }
    refreshHatchUi();
}

std::vector<quint64> MainWindow::selectedHatches() const
{
    std::vector<quint64> ids;
    for (quint64 id : m_doc->selection()) {
        const EntityPtr e = m_doc->entity(id);
        if (!e || e->type() != EntityType::Hatch)
            return {};
        ids.push_back(id);
    }
    return ids;
}

void MainWindow::refreshHatchUi()
{
    if (!m_hatchPatternCombo || m_updatingHatchUi)
        return;
    const bool creating = m_tools->hatchActive();
    const std::vector<quint64> ids = creating ? std::vector<quint64>{} : selectedHatches();
    const bool show = creating || !ids.empty();
    if (show != m_hatchTabShown) {
        m_hatchTabShown = show;
        m_ribbon->setTabShown(m_hatchTab, show, show);
    }
    if (!show)
        return;
    m_updatingHatchUi = true;
    QString pattern = m_tools->hatchPattern();
    double scale = m_tools->hatchScale(), angle = m_tools->hatchAngle();
    bool assoc = m_tools->hatchAssociative();
    if (!ids.empty()) {
        const auto& h = static_cast<const HatchEntity&>(*m_doc->entity(ids.front()));
        pattern = h.pattern;
        scale = h.patternScale;
        angle = h.patternAngle;
        assoc = h.associative;
    }
    m_hatchPatternCombo->setCurrentIndex(std::max(0, m_hatchPatternCombo->findText(pattern, Qt::MatchFixedString)));
    // Não troca o número enquanto a pessoa está digitando nele.
    if (!m_hatchScaleSpin->hasFocus())
        m_hatchScaleSpin->setValue(scale);
    if (!m_hatchAngleSpin->hasFocus())
        m_hatchAngleSpin->setValue(angle * 180.0 / 3.14159265358979323846);
    m_hatchAssocCheck->setChecked(assoc);
    {
        Color g[2] = {m_tools->gradColor1, m_tools->gradColor2};
        if (!ids.empty()) {
            const auto& h = static_cast<const HatchEntity&>(*m_doc->entity(ids.front()));
            g[0] = h.gradColor1;
            g[1] = h.gradColor2;
        }
        const bool gradient = pattern.startsWith(QLatin1String("GR_"), Qt::CaseInsensitive);
        if (!gradient) {
            // Padrão: Color 1 mostra a cor da hachura (a do layer quando ByLayer).
            Color c = m_tools->hatchColor.value_or(m_doc->currentProps().color);
            QString layerName = m_doc->currentLayer();
            if (!ids.empty()) {
                c = m_doc->entity(ids.front())->props.color;
                layerName = m_doc->entity(ids.front())->props.layer;
            }
            if (c.isByLayer() || c.isByBlock()) {
                const Layer* l = m_doc->layer(layerName);
                c = l ? l->color : Color::fromIndex(7);
            }
            g[0] = c;
        }
        for (int k = 0; k < 2; ++k) {
            QPixmap swatch(32, 32);
            swatch.fill(k == 1 && !gradient ? QColor(0, 0, 0, 0) : g[k].toQColor());
            m_gradButtons[k]->setIcon(QIcon(swatch));
            // Color 2 só existe no gradiente de duas cores.
            m_gradButtons[k]->setEnabled(k == 0 || gradient);
        }
    }
    // Uma hachura que perdeu o contorno não volta a ser associativa por aqui.
    m_hatchAssocCheck->setEnabled(creating || assoc);
    m_updatingHatchUi = false;
}

void MainWindow::applyHatchOptions()
{
    if (m_updatingHatchUi)
        return;
    const QString pattern = m_hatchPatternCombo->currentText();
    const double scale = m_hatchScaleSpin->value();
    const double angle = m_hatchAngleSpin->value() * 3.14159265358979323846 / 180.0;
    const bool assoc = m_hatchAssocCheck->isChecked();
    if (m_tools->hatchActive()) {
        m_tools->setHatchOptions(pattern, scale, angle, assoc);
        return;
    }
    const std::vector<quint64> ids = selectedHatches();
    std::vector<std::pair<quint64, EntityPtr>> changes;
    for (quint64 id : ids) {
        const auto& old = static_cast<const HatchEntity&>(*m_doc->entity(id));
        if (old.pattern == pattern && old.patternScale == scale && std::abs(old.patternAngle - angle) < 1e-12
            && old.associative == assoc)
            continue;
        auto h = std::static_pointer_cast<HatchEntity>(old.clone());
        h->pattern = pattern;
        h->patternScale = scale;
        h->patternAngle = angle;
        if (!assoc) {
            h->associative = false;
            h->boundaryIds.clear();
            h->seeds.clear();
        }
        changes.push_back({id, h});
    }
    if (!changes.empty()) {
        m_doc->replaceEntities(changes, tr("Hatch Edit"));
        m_doc->select(ids);
    }
}

void MainWindow::refreshLayerCombo()
{
    if (!m_layerCombo)
        return;
    m_updatingCombos = true;
    m_layerCombo->clear();
    // Com seleção, mostra o layer dos objetos; sem seleção, o layer atual.
    QString shown = m_doc->currentLayer();
    bool varies = false;
    bool first = true;
    for (quint64 id : m_doc->selection()) {
        if (const EntityPtr e = m_doc->entity(id)) {
            if (first)
                shown = e->props.layer;
            else if (e->props.layer.compare(shown, Qt::CaseInsensitive) != 0)
                varies = true;
            first = false;
        }
    }
    if (varies)
        m_layerCombo->addItem(QStringLiteral("*VARIES*"));
    for (const Layer& l : m_doc->layers()) {
        QString label = l.name;
        if (!l.on)
            label += tr("  (off)");
        if (l.frozen)
            label += tr("  (frozen)");
        if (l.locked)
            label += tr("  (locked)");
        m_layerCombo->addItem(colorSwatch(l.color.toQColor()), label, l.name);
        if (!varies && l.name.compare(shown, Qt::CaseInsensitive) == 0)
            m_layerCombo->setCurrentIndex(m_layerCombo->count() - 1);
    }
    if (varies)
        m_layerCombo->setCurrentIndex(0);
    m_updatingCombos = false;
}

void MainWindow::refreshPropertyCombos()
{
    if (!m_colorCombo)
        return;
    EntityProps shown = m_doc->currentProps();
    bool first = true, variesColor = false, variesLinetype = false, variesWeight = false;
    for (quint64 id : m_doc->selection()) {
        if (const EntityPtr e = m_doc->entity(id)) {
            if (first) {
                shown = e->props;
            } else {
                variesColor |= e->props.color != shown.color;
                variesLinetype |= e->props.linetype.compare(shown.linetype, Qt::CaseInsensitive) != 0;
                variesWeight |= e->props.lineweight != shown.lineweight;
            }
            first = false;
        }
    }

    m_colorCombo->clear();
    if (variesColor)
        m_colorCombo->addItem(QStringLiteral("*VARIES*"));
    m_colorCombo->addItem(QStringLiteral("ByLayer"), -1);
    m_colorCombo->addItem(QStringLiteral("ByBlock"), -2);
    for (int i = 1; i <= 7; ++i)
        m_colorCombo->addItem(colorSwatch(aciColor(i)), Color::fromIndex(i).displayName(), i);
    if (shown.color.kind == Color::Kind::Index && shown.color.index > 7)
        m_colorCombo->addItem(colorSwatch(shown.color.toQColor()), shown.color.displayName(), shown.color.index);
    m_colorCombo->addItem(tr("More Colors..."), -3);
    int colorIndex = 0;
    if (!variesColor) {
        const int code = shown.color.isByLayer() ? -1 : shown.color.isByBlock() ? -2
                         : shown.color.kind == Color::Kind::Index ? shown.color.index : -99;
        colorIndex = std::max(0, m_colorCombo->findData(code));
        if (code == -99) {
            m_colorCombo->insertItem(m_colorCombo->count() - 1, colorSwatch(shown.color.toQColor()),
                                     shown.color.displayName());
            colorIndex = m_colorCombo->count() - 2;
        }
    }
    m_colorCombo->setCurrentIndex(colorIndex);

    m_linetypeCombo->clear();
    if (variesLinetype)
        m_linetypeCombo->addItem(QStringLiteral("*VARIES*"));
    m_linetypeCombo->addItem(QStringLiteral("ByLayer"), QStringLiteral("ByLayer"));
    m_linetypeCombo->addItem(QStringLiteral("ByBlock"), QStringLiteral("ByBlock"));
    for (const LinetypeDef& lt : linetypes())
        m_linetypeCombo->addItem(QStringLiteral("%1   %2").arg(lt.name, lt.description), lt.name);
    if (!variesLinetype)
        for (int i = 0; i < m_linetypeCombo->count(); ++i)
            if (m_linetypeCombo->itemData(i).toString().compare(shown.linetype, Qt::CaseInsensitive) == 0)
                m_linetypeCombo->setCurrentIndex(i);

    m_lineweightCombo->clear();
    if (variesWeight)
        m_lineweightCombo->addItem(QStringLiteral("*VARIES*"));
    std::vector<int> weights = {kLineweightByLayer, kLineweightByBlock, kLineweightDefault};
    weights.insert(weights.end(), standardLineweights().begin(), standardLineweights().end());
    for (int w : weights)
        m_lineweightCombo->addItem(lineweightName(w), w);
    if (!variesWeight)
        m_lineweightCombo->setCurrentIndex(std::max(0, m_lineweightCombo->findData(shown.lineweight)));
}

void MainWindow::refreshLayerStateCombo()
{
    if (!m_layerStateCombo)
        return;
    QSignalBlocker block(m_layerStateCombo);
    m_layerStateCombo->clear();
    const QString matching = m_doc->matchingLayerState();
    m_layerStateCombo->addItem(tr("Unsaved Layer State"), QString());
    for (const LayerState& s : m_doc->layerStates()) {
        m_layerStateCombo->addItem(s.name, s.name);
        if (s.name == matching)
            m_layerStateCombo->setCurrentIndex(m_layerStateCombo->count() - 1);
    }
    m_layerStateCombo->insertSeparator(m_layerStateCombo->count());
    m_layerStateCombo->addItem(tr("New Layer State..."), QStringLiteral("#new"));
    m_layerStateCombo->addItem(tr("Manage Layer States..."), QStringLiteral("#manage"));
}

void MainWindow::refreshTextStyleCombo()
{
    if (!m_textStyleCombo)
        return;
    QSignalBlocker block(m_textStyleCombo);
    m_textStyleCombo->clear();
    // Com textos selecionados mostra o estilo deles; senão, o atual.
    QString shown = m_doc->currentTextStyle();
    for (quint64 id : m_doc->selection())
        if (const EntityPtr e = m_doc->entity(id); e && e->type() == EntityType::Text) {
            shown = static_cast<const TextEntity&>(*e).style;
            break;
        }
    for (const TextStyle& s : m_doc->textStyles()) {
        m_textStyleCombo->addItem(Icons::get(QStringLiteral("text")), s.name, s.name);
        if (s.name.compare(shown, Qt::CaseInsensitive) == 0)
            m_textStyleCombo->setCurrentIndex(m_textStyleCombo->count() - 1);
    }
    m_textStyleCombo->insertSeparator(m_textStyleCombo->count());
    m_textStyleCombo->addItem(tr("Manage Text Styles..."), QStringLiteral("#manage"));
}

void MainWindow::openTextStyles()
{
    if (m_tools->isActive())
        m_tools->cancel();
    TextStyleDialog dialog(m_doc, this);
    dialog.exec();
    refreshTextStyleCombo();
    m_commandLine->focusInput();
}

void MainWindow::openDimStyles()
{
    if (m_tools->isActive())
        m_tools->cancel();
    DimStyleDialog dialog(m_doc, this);
    dialog.exec();
    refreshDimStyleCombo();
    m_commandLine->focusInput();
}

void MainWindow::editTableCell(quint64 id, int row, int col)
{
    const EntityPtr e = m_doc->entity(id);
    if (!e || e->type() != EntityType::Table)
        return;
    const auto& t = static_cast<const TableEntity&>(*e);
    if (row < 0 || col < 0 || row >= t.rows() || col >= t.cols())
        return;
    m_doc->clearSelection();
    m_tableEditId = id;
    m_tableRow = row;
    m_tableCol = col;
    TextEditor::Result initial;
    initial.text = t.cell(row, col).text;
    initial.family = t.fontFamily;
    initial.height = t.cellTextHeight(row, col);
    const WorldPoint ux{std::cos(t.angle), std::sin(t.angle)}, uy{-ux.y, ux.x};
    const WorldPoint at = t.cellCorner(row, col) + ux * t.style.hMargin - uy * (t.style.vMargin + initial.height);
    m_commandLine->print(tr("Type the cell text. Tab = next cell, Shift+Tab = previous, Ctrl+Enter or click outside = finish, Esc = cancel."));
    m_textEditor->setTabNavigation(true);
    m_textEditor->open(at, t.angle, initial);
}

void MainWindow::insertTable()
{
    if (m_tools->isActive())
        m_tools->cancel();
    InsertTableDialog dialog(m_doc, m_tools->lastTableColumns(), m_tools->lastTableRows(), m_tools->lastTableColumnWidth(),
                             m_tools->lastTableRowLines(), this);
    if (dialog.exec() != QDialog::Accepted) {
        m_commandLine->focusInput();
        return;
    }
    m_tools->startTableInsert(dialog.styleName(), dialog.columns(), dialog.dataRows(), dialog.columnWidth(), dialog.rowLines());
    m_commandLine->focusInput();
}

void MainWindow::openTableStyles()
{
    if (m_tools->isActive())
        m_tools->cancel();
    runTableStyleManager(m_doc, this);
    refreshTableStyleCombo();
    m_commandLine->focusInput();
}

void MainWindow::refreshTableStyleCombo()
{
    QString shown = m_doc->currentTableStyle();
    for (quint64 id : m_doc->selection())
        if (const EntityPtr e = m_doc->entity(id); e && e->type() == EntityType::Table) {
            shown = static_cast<const TableEntity&>(*e).style.name;
            break;
        }
    for (QComboBox* combo : m_tableStyleCombos) {
        QSignalBlocker block(combo);
        combo->clear();
        for (const TableStyle& s : m_doc->tableStyles()) {
            combo->addItem(Icons::get(QStringLiteral("table")), s.name, s.name);
            if (s.name.compare(shown, Qt::CaseInsensitive) == 0)
                combo->setCurrentIndex(combo->count() - 1);
        }
        combo->insertSeparator(combo->count());
        combo->addItem(tr("Manage Table Styles..."), QStringLiteral("#manage"));
    }
}

void MainWindow::exportTable()
{
    // TABLEEXPORT: escolher a tabela e gravar em CSV (abre no Excel).
    auto save = [this](quint64 id) {
        const EntityPtr e = m_doc->entity(id);
        if (!e || e->type() != EntityType::Table) {
            m_commandLine->print(tr("Object selected is not a table."));
            return;
        }
        const QString path = QFileDialog::getSaveFileName(this, tr("Export Table"), QString(), tr("Comma separated (*.csv)"));
        if (path.isEmpty())
            return;
        const auto& t = static_cast<const TableEntity&>(*e);
        QStringList lines;
        for (int r = 0; r < t.rows(); ++r) {
            QStringList row;
            for (int c = 0; c < t.cols(); ++c) {
                QString v = t.cell(r, c).text;
                v.replace(QLatin1Char('"'), QStringLiteral("\"\""));
                row << (v.contains(QLatin1Char(',')) || v.contains(QLatin1Char('"')) || v.contains(QLatin1Char('\n'))
                            ? QStringLiteral("\"%1\"").arg(v)
                            : v);
            }
            lines << row.join(QLatin1Char(','));
        }
        QFile f(path);
        if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            m_commandLine->print(tr("Could not write %1.").arg(path));
            return;
        }
        f.write("\xEF\xBB\xBF");
        f.write(lines.join(QStringLiteral("\r\n")).toUtf8());
        m_commandLine->print(tr("Table exported to %1.").arg(QDir::toNativeSeparators(path)));
    };
    if (m_doc->selection().size() == 1) {
        save(*m_doc->selection().begin());
        return;
    }
    m_tools->startPickPoints({tr("Select a table:")}, [this, save](const std::vector<WorldPoint>& pts) {
        if (!pts.empty())
            save(m_view->entityAt(pts.front()));
    });
}

void MainWindow::openMLeaderStyles()
{
    if (m_tools->isActive())
        m_tools->cancel();
    runMLeaderStyleManager(m_doc, this);
    refreshMLeaderStyleCombo();
    m_commandLine->focusInput();
}

void MainWindow::refreshMLeaderStyleCombo()
{
    QString shown = m_doc->currentMLeaderStyle();
    for (quint64 id : m_doc->selection())
        if (const EntityPtr e = m_doc->entity(id); e && e->type() == EntityType::MLeader) {
            shown = static_cast<const MLeaderEntity&>(*e).style.name;
            break;
        }
    for (QComboBox* combo : m_mleaderStyleCombos) {
        QSignalBlocker block(combo);
        combo->clear();
        for (const MLeaderStyle& s : m_doc->mleaderStyles()) {
            combo->addItem(Icons::get(QStringLiteral("mleader")), s.name, s.name);
            if (s.name.compare(shown, Qt::CaseInsensitive) == 0)
                combo->setCurrentIndex(combo->count() - 1);
        }
        combo->insertSeparator(combo->count());
        combo->addItem(tr("Manage Multileader Styles..."), QStringLiteral("#manage"));
    }
}

void MainWindow::refreshDimStyleCombo()
{
    // Com cotas selecionadas mostra o estilo delas; senão, o atual.
    QString shown = m_doc->currentDimStyle();
    for (quint64 id : m_doc->selection())
        if (const EntityPtr e = m_doc->entity(id); e && e->type() == EntityType::Dimension) {
            shown = static_cast<const DimensionEntity&>(*e).style.name;
            break;
        }
    for (QComboBox* combo : m_dimStyleCombos) {
        QSignalBlocker block(combo);
        combo->clear();
        for (const DimStyle& s : m_doc->dimStyles()) {
            combo->addItem(Icons::get(QStringLiteral("dimlinear")), s.name, s.name);
            if (s.name.compare(shown, Qt::CaseInsensitive) == 0)
                combo->setCurrentIndex(combo->count() - 1);
        }
        combo->insertSeparator(combo->count());
        combo->addItem(tr("Manage Dimension Styles..."), QStringLiteral("#manage"));
    }
}

void MainWindow::openLayerStates()
{
    if (m_tools->isActive())
        m_tools->cancel();
    LayerStatesDialog dialog(m_doc, this);
    dialog.exec();
    refreshLayerStateCombo();
    m_commandLine->focusInput();
}

void MainWindow::setXrefFade(int percent)
{
    DrawingView::setXrefFade(percent);
    QSettings().setValue(QStringLiteral("xrefFade"), DrawingView::xrefFade());
    for (DrawingView* v : m_views)
        v->update();
    emit xrefFadeChanged();
}

void MainWindow::setLockFade(int percent)
{
    DrawingView::setLockFade(percent);
    QSettings().setValue(QStringLiteral("layLockFade"), DrawingView::lockFade());
    for (DrawingView* v : m_views)
        v->update();
    emit lockFadeChanged();
}

void MainWindow::openLayerManager()
{
    if (m_tools->isActive())
        m_tools->cancel();
    LayerDialog dialog(m_doc, this);
    dialog.exec();
    m_commandLine->focusInput();
}

void MainWindow::showProperties()
{
    m_propertiesDock->show();
    m_propertiesDock->raise();
}

void MainWindow::insertBlockFromRibbon()
{
    if (m_tools->isActive())
        m_tools->cancel();
    showBlocksPalette(0);
}

// ---------------------------------------------------------------- arquivos

void MainWindow::updateTitle()
{
    const QString name = currentDocName();
    const bool modified = !m_doc->undoStack()->isClean();
    setWindowTitle(startShown() ? QStringLiteral("InfoModel 3D - Start")
                                : QStringLiteral("InfoModel 3D - [%1%2]").arg(appOptions().fullPathTitle && !m_filePath.isEmpty() ? QDir::toNativeSeparators(m_filePath) : name,
                                                                             modified ? QStringLiteral("*") : QString()));
    setWindowModified(modified && !startShown());
    refreshFileTabs();
}

bool MainWindow::maybeSave()
{
    if (m_doc->undoStack()->isClean())
        return true;
    showDrawing();
    const QString name = currentDocName();
    const auto answer = QMessageBox::question(this, QStringLiteral("InfoModel 3D"),
                                              tr("Save changes to %1?").arg(name),
                                              QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel);
    if (answer == QMessageBox::Yes)
        return saveDrawing();
    return answer == QMessageBox::No;
}

void MainWindow::closeEvent(QCloseEvent* event)
{
    // Pergunta de cada desenho modificado, um por um.
    const int start = m_currentDoc;
    for (int i = 0; i < int(m_docTabs.size()); ++i) {
        const int idx = (start + i) % int(m_docTabs.size());
        if (idx != m_currentDoc)
            activateDoc(idx);
        if (!maybeSave()) {
            event->ignore();
            return;
        }
    }
    saveThumbnail();
    event->accept();
}

namespace {
// Desenho vazio com o padrão de layers do programa (layers comuns: dá para apagar e mudar).
void loadBlank(Document& doc)
{
    DocTables tables;
    layerstd::addAll(tables.layers);
    doc.load(std::move(tables), {}, 1.0);
    doc.undoStack()->setClean();
}
} // namespace

void MainWindow::newDrawing()
{
    if (m_tools->isActive())
        m_tools->cancel();
    addDocTab();
    // OPTIONS > Files > Default Template File Name for QNEW: o desenho novo começa do modelo.
    const QString tpl = appOptions().qnewTemplate;
    if (!tpl.isEmpty() && QFileInfo::exists(tpl)) {
        DxfDrawing drawing;
        QString error;
        if (readDxfFile(tpl, drawing, &error)) {
            m_doc->load(std::move(drawing.tables), drawing.entities, drawing.ltscale);
            m_doc->undoStack()->setClean();
            m_view->zoomExtents();
            m_commandLine->print(tr("New drawing."));
            return;
        }
    }
    loadBlank(*m_doc);
    m_commandLine->print(tr("New drawing."));
}

void MainWindow::openOptions(int tab)
{
    if (m_tools->isActive())
        m_tools->cancel();
    if (tab < 0)
        tab = m_optionsTab;
    for (;;) {
        OptionsDialog dialog(currentDocName(), tab, this);
        connect(&dialog, &OptionsDialog::applied, this, [this] { applyOptions(); });
        const int result = dialog.exec();
        m_optionsTab = tab = dialog.currentTab();
        if (result != OptionsDialog::kReopen)
            break;
    }
    m_commandLine->focusInput();
}

namespace {
// OPTIONS > Display > Show ToolTips desligado: as dicas não aparecem.
class TooltipBlocker : public QObject
{
public:
    using QObject::QObject;
    bool eventFilter(QObject*, QEvent* e) override { return e->type() == QEvent::ToolTip && !appOptions().showTooltips; }
};
} // namespace

void MainWindow::applyOptions(bool startup)
{
    const AppOptions& o = appOptions();
    static TooltipBlocker* blocker = nullptr;
    if (!blocker) {
        blocker = new TooltipBlocker(qApp);
        qApp->installEventFilter(blocker);
    }
    if (!startup) {
        setXrefFade(QSettings().value(QStringLiteral("xrefFade"), 50).toInt());
        setLockFade(QSettings().value(QStringLiteral("layLockFade"), 50).toInt());
    }
    if (m_fileTabs && m_fileTabs->parentWidget())
        m_fileTabs->parentWidget()->setVisible(o.fileTabs);
    if (m_layoutTabs)
        m_layoutTabs->setVisible(o.layoutTabs);
    if (!m_autosaveTimer) {
        m_autosaveTimer = new QTimer(this);
        connect(m_autosaveTimer, &QTimer::timeout, this, &MainWindow::autosaveNow);
    }
    if (o.autosave)
        m_autosaveTimer->start(o.autosaveMinutes * 60 * 1000);
    else
        m_autosaveTimer->stop();
    if (startup && !o.showStart && startShown())
        showDrawing();
    for (DrawingView* v : m_views)
        v->update();
    updateTitle();
}

// Salvamento automático (como o .sv$ do AutoCAD): uma cópia na pasta de OPTIONS > Files,
// sem mexer no arquivo do usuário nem no "salvo/não salvo" do desenho.
void MainWindow::autosaveNow()
{
    if (startShown() || m_doc->undoStack()->isClean())
        return;
    QString folder = appOptions().autosavePath;
    if (folder.isEmpty())
        folder = AppOptions::defaultAutosavePath();
    QDir().mkpath(folder);
    const QString name = QFileInfo(currentDocName()).completeBaseName() + QStringLiteral("_autosave.dxf");
    QString error;
    if (writeDxfFile(QDir(folder).filePath(name), *m_doc, &error))
        m_commandLine->print(tr("Automatic save to %1").arg(QDir::toNativeSeparators(QDir(folder).filePath(name))));
}

static QString lastFolder()
{
    const QString folder = QSettings().value(QStringLiteral("lastFolder")).toString();
    return folder.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) : folder;
}

bool MainWindow::openDrawing(QString path)
{
    path = path.trimmed();
    if (path.size() >= 2 && path.startsWith(QLatin1Char('"')) && path.endsWith(QLatin1Char('"')))
        path = path.mid(1, path.size() - 2); // caminho com espaços, entre aspas
    if (m_tools->isActive())
        m_tools->cancel();
    if (path.isEmpty()) {
        path = QFileDialog::getOpenFileName(this, tr("Open Drawing"), lastFolder(),
                                            tr("Drawings (*.dxf *.im3d)") + QStringLiteral(";;") + tr("DXF drawing (*.dxf)")
                                                + QStringLiteral(";;") + tr("InfoModel 3D drawing (*.im3d)"));
        if (path.isEmpty())
            return false;
    }
    path = QFileInfo(path).absoluteFilePath();
    // Já aberto numa aba: só vai para ela.
    for (int i = 0; i < int(m_docTabs.size()); ++i) {
        const QString p = i == m_currentDoc ? m_filePath : m_docTabs[size_t(i)].path;
        if (!p.isEmpty() && p.compare(path, Qt::CaseInsensitive) == 0) {
            activateDoc(i);
            showDrawing();
            StartPage::addRecent(path);
            return true;
        }
    }
    DxfDrawing drawing;
    QString error;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const bool native = im3d::isIm3dPath(path);
    QString projectFolder;
    const bool ok = native ? im3d::readFile(path, drawing, &projectFolder, &error) : readDxfFile(path, drawing, &error);
    if (ok && !native) {
        // Sólidos 3D: a malha para mostrar vem do conversor do AutoCAD (quando o arquivo não traz).
        const int solids = fillModelerFromAcad(path, drawing);
        if (solids < 0)
            m_commandLine->print(tr("This drawing has 3D solids. They are kept, but to show them AutoCAD must be installed (its converter makes their shape)."));
    }
    QApplication::restoreOverrideCursor();
    if (!ok) {
        m_commandLine->print(tr("Could not open %1: %2").arg(QFileInfo(path).fileName(), error));
        QMessageBox::warning(this, QStringLiteral("InfoModel 3D"),
                             tr("Could not open %1:\n%2").arg(QFileInfo(path).fileName(), error));
        return false;
    }
    // Abre numa aba nova (a não ser que a aba atual seja um desenho novo vazio).
    if (!currentDocIsBlank())
        addDocTab();
    showDrawing();
    m_doc->load(std::move(drawing.tables), drawing.entities, drawing.ltscale);
    m_filePath = path;
    StartPage::addRecent(path);
    QSettings().setValue(QStringLiteral("lastFolder"), QFileInfo(path).absolutePath());
    m_doc->undoStack()->setClean();
    updateTitle();
    m_view->zoomExtents();
    m_commandLine->print(tr("Opened %1: %n object(s).", nullptr, int(m_doc->entities().size()))
                             .arg(QFileInfo(path).fileName()));
    for (const QString& w : drawing.warnings)
        m_commandLine->print(w);
    return true;
}

bool MainWindow::saveDrawing()
{
    if (m_filePath.isEmpty())
        return saveDrawingAs();
    return saveDrawingAs(m_filePath);
}

bool MainWindow::saveDrawingAs(QString path)
{
    // "SAVEAS 2000 caminho" / "SAVEAS R12 caminho": versão do DXF antes do caminho.
    path = path.trimmed();
    const QString first = path.section(QLatin1Char(' '), 0, 0).toUpper();
    for (DxfVersion v : dxfVersions()) {
        const QString code = v == DxfVersion::R12 ? QStringLiteral("R12") : dxfVersionLabel(v).section(QLatin1Char(' '), 1, 1);
        if (!first.isEmpty() && (first == code || first == dxfVersionCode(v)))
            return saveDrawingAsVersion(path.section(QLatin1Char(' '), 1).trimmed(), v);
    }
    return saveDrawingAsVersion(path, std::nullopt);
}

bool MainWindow::saveDrawingAsVersion(QString path, std::optional<DxfVersion> version)
{
    path = path.trimmed();
    if (path.size() >= 2 && path.startsWith(QLatin1Char('"')) && path.endsWith(QLatin1Char('"')))
        path = path.mid(1, path.size() - 2); // caminho com espaços, entre aspas
    if (path.isEmpty()) {
        const QString suggestion = m_filePath.isEmpty() ? lastFolder() + QStringLiteral("/") + currentDocName()
                                                        : m_filePath;
        // Tipos de arquivo: uma versão de DXF em cada (como o AutoCAD); a padrão já escolhida.
        // O programa confere o desenho: se o DXF guarda tudo, já sugere DXF; senão, .im3d.
        const QStringList losses = im3d::dxfLosses(*m_doc);
        const QString nativeFilter = tr("InfoModel 3D drawing (*.im3d)");
        QStringList filters;
        filters << nativeFilter;
        for (DxfVersion v : dxfVersions())
            filters << dxfVersionLabel(v) + QStringLiteral(" (*.dxf)");
        QString selected = dxfVersionLabel(version.value_or(dxfDefaultVersion())) + QStringLiteral(" (*.dxf)");
        QString start = suggestion;
        if (!losses.isEmpty()) {
            selected = nativeFilter;
            start = QFileInfo(suggestion).absolutePath() + QLatin1Char('/') + QFileInfo(suggestion).completeBaseName() + QStringLiteral(".im3d");
            m_commandLine->print(tr("This drawing has data that DXF does not keep (%1): it will be saved as .im3d.").arg(losses.join(QStringLiteral(", "))));
        } else {
            m_commandLine->print(tr("This drawing can be saved as DXF: nothing is lost."));
        }
        path = QFileDialog::getSaveFileName(this, tr("Save Drawing As"), start, filters.join(QStringLiteral(";;")), &selected);
        if (path.isEmpty())
            return false;
        if (selected == nativeFilter && !im3d::isIm3dPath(path))
            path = QFileInfo(path).absolutePath() + QLatin1Char('/') + QFileInfo(path).completeBaseName() + QStringLiteral(".im3d");
        for (DxfVersion v : dxfVersions())
            if (selected.startsWith(dxfVersionLabel(v)))
                version = v;
    }
    const bool native = im3d::isIm3dPath(path);
    if (!native && !path.endsWith(QLatin1String(".dxf"), Qt::CaseInsensitive))
        path += QStringLiteral(".dxf");
    if (!native) {
        // DXF num desenho com dados que ele não guarda: pergunta antes.
        const QStringList losses = im3d::dxfLosses(*m_doc);
        if (!losses.isEmpty()) {
            QMessageBox box(QMessageBox::Warning, QStringLiteral("InfoModel 3D"),
                            tr("DXF does not keep everything in this drawing:\n%1\n\nSave as .im3d (InfoModel 3D) to keep it all?")
                                .arg(losses.join(QLatin1Char('\n'))),
                            QMessageBox::NoButton, this);
            QPushButton* asNative = box.addButton(tr("Save as .im3d"), QMessageBox::AcceptRole);
            QPushButton* asDxf = box.addButton(tr("Save DXF anyway"), QMessageBox::DestructiveRole);
            box.addButton(QMessageBox::Cancel);
            box.setDefaultButton(asNative);
            box.exec();
            if (box.clickedButton() == asNative)
                return saveDrawingAsVersion(QFileInfo(path).absolutePath() + QLatin1Char('/') + QFileInfo(path).completeBaseName() + QStringLiteral(".im3d"), std::nullopt);
            if (box.clickedButton() != asDxf)
                return false;
        }
    }
    path = QFileInfo(path).absoluteFilePath();
    QString error;
    const DxfVersion saveVersion = version.value_or(dxfDefaultVersion());
    // OPTIONS > Open and Save > Create backup copy: o arquivo anterior vira .bak.
    if (appOptions().backup && QFileInfo::exists(path)) {
        const QString bak = QFileInfo(path).absolutePath() + QLatin1Char('/') + QFileInfo(path).completeBaseName() + QStringLiteral(".bak");
        QFile::remove(bak);
        QFile::copy(path, bak);
    }
    if (native ? !im3d::writeFile(path, *m_doc, QString(), &error) : !writeDxfFile(path, *m_doc, &error, saveVersion)) {
        QMessageBox::warning(this, QStringLiteral("InfoModel 3D"),
                             tr("Could not save %1:\n%2").arg(QFileInfo(path).fileName(), error));
        return false;
    }
    m_filePath = path;
    QSettings().setValue(QStringLiteral("lastFolder"), QFileInfo(path).absolutePath());
    m_doc->undoStack()->setClean();
    updateTitle();
    StartPage::addRecent(path);
    saveThumbnail();
    m_commandLine->print(tr("Saved %1 (%2).").arg(QDir::toNativeSeparators(path), native ? tr("InfoModel 3D drawing") : dxfVersionLabel(saveVersion)));
    linkedPublish();
    if (saveVersion == DxfVersion::R12)
        m_commandLine->print(tr("R12 keeps only the Model: what R12 does not have (MText, dimensions, hatches, splines, tables...) was saved as lines, polylines and texts."));
    return true;
}

// ---------------------------------------------------------------- OSNAP

QMenu* MainWindow::createOsnapMenu(bool override)
{
    auto* menu = new QMenu(this);
    if (override) {
        // Shift + botão direito: snap só para o próximo ponto.
        menu->addAction(tr("None"), this, [this] { m_view->setSnapOverride(std::nullopt, true); });
        menu->addSeparator();
    }
    for (int i = 0; i < kSnapTypeCount; ++i) {
        const auto type = SnapType(i);
        QAction* a = menu->addAction(DrawingView::snapIcon(type), DrawingView::snapName(type));
        if (override) {
            connect(a, &QAction::triggered, this, [this, type] {
                m_view->setSnapOverride(type);
                m_commandLine->print(tr("Snap for the next point: %1").arg(DrawingView::snapName(type)));
            });
        } else {
            a->setCheckable(true);
            connect(a, &QAction::toggled, this, [this, i](bool on) {
                quint32 modes = m_view->osnapModes();
                modes = on ? (modes | (1u << i)) : (modes & ~(1u << i));
                if (modes == m_view->osnapModes())
                    return;
                for (DrawingView* v : m_views)
            v->setOsnapModes(modes);
                QSettings().setValue(QStringLiteral("osnapModes"), modes);
                if (on && !m_osnapAction->isChecked())
                    m_osnapAction->setChecked(true);
            });
        }
    }
    if (!override) {
        menu->addSeparator();
        menu->addAction(tr("Object Snap Settings..."), this, &MainWindow::openOsnapSettings);
        connect(menu, &QMenu::aboutToShow, this, [this, menu] {
            const QList<QAction*> actions = menu->actions();
            for (int i = 0; i < kSnapTypeCount && i < actions.size(); ++i) {
                QSignalBlocker block(actions[i]);
                actions[i]->setChecked(m_view->osnapMode(SnapType(i)));
            }
        });
    }
    return menu;
}

void MainWindow::openOsnapSettings()
{
    OsnapDialog dialog(m_view->osnapEnabled(), m_view->osnapModes(), this);
    if (dialog.exec() != QDialog::Accepted)
        return;
    for (DrawingView* v : m_views)
            v->setOsnapModes(dialog.modes());
    QSettings().setValue(QStringLiteral("osnapModes"), dialog.modes());
    m_osnapAction->setChecked(dialog.osnapEnabled());
}

bool MainWindow::trySnapOverride(const QString& word)
{
    static const std::pair<const char*, SnapType> words[] = {
        {"END", SnapType::Endpoint}, {"ENDP", SnapType::Endpoint}, {"MID", SnapType::Midpoint},
        {"CEN", SnapType::Center}, {"GCE", SnapType::GeometricCenter}, {"GCEN", SnapType::GeometricCenter},
        {"NOD", SnapType::Node}, {"NODE", SnapType::Node}, {"QUA", SnapType::Quadrant}, {"QUAD", SnapType::Quadrant},
        {"INT", SnapType::Intersection}, {"EXT", SnapType::Extension}, {"INS", SnapType::Insertion},
        {"PER", SnapType::Perpendicular}, {"PERP", SnapType::Perpendicular}, {"TAN", SnapType::Tangent},
        {"NEA", SnapType::Nearest}, {"NEAR", SnapType::Nearest}, {"APP", SnapType::ApparentIntersection},
        {"APPINT", SnapType::ApparentIntersection}, {"PAR", SnapType::Parallel},
    };
    const QString w = word.trimmed().toUpper();
    if (w == QLatin1String("NON") || w == QLatin1String("NONE")) {
        m_view->setSnapOverride(std::nullopt, true);
        m_commandLine->print(tr("No snap for the next point."));
        return true;
    }
    for (const auto& [name, type] : words)
        if (w == QLatin1String(name)) {
            m_view->setSnapOverride(type);
            m_commandLine->print(tr("Snap for the next point: %1").arg(DrawingView::snapName(type)));
            return true;
        }
    return false;
}

// ---------------------------------------------------------------- texto e edição por duplo clique

void MainWindow::startTextEditor(const WorldPoint& position, quint64 editId)
{
    m_editingTextId = editId;
    m_textPosition = position;
    TextEditor::Result initial;
    double angle = 0.0;
    initial.family = m_lastFont;
    initial.height = m_lastTextHeight;
    initial.bold = m_lastBold;
    initial.italic = m_lastItalic;
    if (const TextStyle* st = m_doc->textStyle(m_doc->currentTextStyle())) {
        // Texto novo: fonte do estilo atual (STYLE).
        initial.family = st->font;
        initial.bold = st->bold;
        initial.italic = st->italic;
        if (st->height > 0.0)
            initial.height = st->height;
    }
    if (editId) {
        if (const EntityPtr e = m_doc->entity(editId); e && e->type() == EntityType::Text) {
            const auto& t = static_cast<const TextEntity&>(*e);
            initial.text = t.text;
            initial.family = t.fontFamily;
            initial.height = t.height;
            initial.bold = t.bold;
            initial.italic = t.italic;
            angle = t.angle;
            m_textPosition = t.position;
        }
    }
    m_commandLine->print(tr("Type the text in the box. Enter = new line, Ctrl+Enter or click outside = finish, Esc = cancel."));
    for (DrawingView* v : m_views)
            v->setHiddenEntity(editId);
    m_textEditor->open(m_textPosition, angle, initial);
}

void MainWindow::editEntity(quint64 id)
{
    const EntityPtr e = m_doc->entity(id);
    if (!e)
        return;
    if (e->type() == EntityType::Text) {
        m_doc->clearSelection();
        startTextEditor({}, id);
    } else if (e->type() == EntityType::MLeader && static_cast<const MLeaderEntity&>(*e).style.contentType == 2) {
        const auto& ml = static_cast<const MLeaderEntity&>(*e);
        m_doc->clearSelection();
        m_editingTextId = id;
        TextEditor::Result initial;
        initial.text = ml.text;
        initial.family = ml.fontFamily;
        initial.height = ml.style.textHeight * ml.effectiveScale();
        const WorldPoint up{-std::sin(ml.angle), std::cos(ml.angle)};
        m_commandLine->print(tr("Type the text in the box. Enter = new line, Ctrl+Enter or click outside = finish, Esc = cancel."));
        for (DrawingView* v : m_views)
            v->setHiddenEntity(0);
        m_textEditor->open(ml.textTopLeft() - up * initial.height, ml.angle, initial);
    } else if (e->type() == EntityType::Table) {
        int row = 0, col = 0;
        if (static_cast<const TableEntity&>(*e).cellAt(m_view->lastDoubleClickPoint(), row, col))
            editTableCell(id, row, col);
    } else if (e->type() == EntityType::Civil && static_cast<const CivilEntity&>(*e).kind == CivilEntity::Kind::SurfaceDrain) {
        surfaceDrainLibrary(QString(), id);
    } else if (e->type() == EntityType::BlockReference
               && !static_cast<const BlockReference&>(*e).attributes.empty()) {
        editAttributes(id);
    } else if (e->type() == EntityType::BlockReference && static_cast<const BlockReference&>(*e).block
               && !static_cast<const BlockReference&>(*e).block->isXref()) {
        // Como no AutoCAD: duplo clique num bloco pergunta qual bloco editar (Edit Block Definition).
        m_doc->select({id});
        blockEditor(QString(), true);
    } else {
        m_doc->select({id});
        showProperties();
    }
}

void MainWindow::editAttributes(quint64 id)
{
    const EntityPtr e = m_doc->entity(id);
    if (!e || e->type() != EntityType::BlockReference || !static_cast<const BlockReference&>(*e).block)
        return;
    AttributeEditor editor(m_doc, id, this);
    editor.exec();
    m_commandLine->focusInput();
}

// ---------------------------------------------------------------- bússola (girar a vista)

bool MainWindow::rotateViewTo(const QString& value)
{
    const QString v = value.trimmed().toUpper();
    double azimuth = 0.0;
    if (v == QLatin1String("N") || v == QLatin1String("NORTE") || v == QLatin1String("NORTH"))
        azimuth = 0.0;
    else if (v == QLatin1String("E") || v == QLatin1String("L") || v == QLatin1String("LESTE") || v == QLatin1String("EAST"))
        azimuth = 90.0;
    else if (v == QLatin1String("S") || v == QLatin1String("SUL") || v == QLatin1String("SOUTH"))
        azimuth = 180.0;
    else if (v == QLatin1String("W") || v == QLatin1String("O") || v == QLatin1String("OESTE") || v == QLatin1String("WEST"))
        azimuth = 270.0;
    else {
        bool ok = false;
        azimuth = QLocale().toDouble(v, &ok);
        if (!ok)
            azimuth = QLocale::c().toDouble(QString(v).replace(QLatin1Char(','), QLatin1Char('.')), &ok);
        if (!ok)
            return false;
    }
    m_view->animateToAzimuth(azimuth);
    m_commandLine->print(tr("View rotated: %1° at the top of the screen.").arg(QLocale().toString(std::fmod(std::fmod(azimuth, 360.0) + 360.0, 360.0), 'f', 1)));
    return true;
}

void MainWindow::showCompassMenu(const QPoint& globalPos)
{
    QMenu menu(this);
    const struct { const char* key; QString label; } items[] = {
        {"N", tr("North up")}, {"E", tr("East up")}, {"S", tr("South up")}, {"W", tr("West up")}};
    for (const auto& item : items) {
        const QString key = QString::fromLatin1(item.key);
        menu.addAction(item.label, this, [this, key] { rotateViewTo(key); });
    }
    menu.addSeparator();
    menu.addAction(tr("Rotate to angle..."), this, [this] {
        bool ok = false;
        const double a = QInputDialog::getDouble(this, tr("Rotate View"),
                                                 tr("Direction at the top of the screen (degrees, 0 = North, 90 = East):"),
                                                 m_view->upAzimuthDegrees(), -360.0, 360.0, 2, &ok);
        if (ok)
            rotateViewTo(QLocale().toString(a, 'f', 2));
    });
    menu.addSeparator();
    QAction* tip = menu.addAction(tr("Tip: click a letter or drag the ring to rotate"));
    tip->setEnabled(false);
    menu.exec(globalPos);
}

// Menus dos controles da viewport ([-] [vista] [estilo visual]), no canto superior esquerdo.
void MainWindow::showViewportControlMenu(int which, const QPoint& globalPos)
{
    QMenu menu(this);
    if (which == 0) {
        QMenu* config = menu.addMenu(tr("Viewport Configuration List"));
        const std::pair<const char*, QString> vpConfigs[] = {
            {"1", tr("Single")},          {"2V", tr("Two: Vertical")},  {"2H", tr("Two: Horizontal")},
            {"3R", tr("Three: Right")},   {"3L", tr("Three: Left")},    {"3A", tr("Three: Above")},
            {"3B", tr("Three: Below")},   {"3V", tr("Three: Vertical")}, {"3H", tr("Three: Horizontal")},
            {"4", tr("Four: Equal")}};
        for (const auto& [code, label] : vpConfigs) {
            const QString c = QString::fromLatin1(code);
            config->addAction(Icons::get(QStringLiteral("vp_") + c.toLower()), label, this,
                              [this, c] { runFromMenu(QStringLiteral("VPORTS ") + c); });
        }
        config->addSeparator();
        config->addAction(tr("Configure..."), this, [this] { runFromMenu(QStringLiteral("VPORTS")); });
        menu.addSeparator();
        auto toggle = [&](const QString& label, bool AppOptions::*field) {
            QAction* a = menu.addAction(label);
            a->setCheckable(true);
            a->setChecked(appOptions().*field);
            connect(a, &QAction::toggled, this, [this, field](bool on) {
                appOptions().*field = on;
                appOptions().save();
                applyOptions(false);
            });
        };
        toggle(tr("ViewCube"), &AppOptions::viewCube);
        toggle(tr("UCS Icon"), &AppOptions::ucsIcon);
    } else if (which == 1) {
        const std::pair<const char*, QString> viewList[] = {
            {"TOP", tr("Top")},     {"BOTTOM", tr("Bottom")}, {"LEFT", tr("Left")},          {"RIGHT", tr("Right")},
            {"FRONT", tr("Front")}, {"BACK", tr("Back")},     {"SWISO", tr("SW Isometric")}, {"SEISO", tr("SE Isometric")},
            {"NEISO", tr("NE Isometric")}, {"NWISO", tr("NW Isometric")}};
        const int current = m_view->presetIndex();
        int i = 0;
        for (const auto& [code, label] : viewList) {
            const QString c = QString::fromLatin1(code);
            if (c == QLatin1String("SWISO"))
                menu.addSeparator();
            QAction* a = menu.addAction(Icons::get(QStringLiteral("v3d_") + c.toLower()), label, this,
                                        [this, c] { runFromMenu(QStringLiteral("-VIEW ") + c); });
            a->setCheckable(true);
            a->setChecked(i++ == current);
        }
        menu.addSeparator();
        menu.addAction(Icons::get(QStringLiteral("orbit")), tr("Orbit (3DORBIT)"), this, [this] { runFromMenu(QStringLiteral("3DORBIT")); });
    } else {
        const int current = int(m_view->visualStyle());
        for (int i = 0; i < DrawingView::kVisualStyleCount; ++i) {
            static const char* codes[] = {"2", "W", "H", "R", "C", "S", "E", "G", "SK", "X"};
            QAction* a = menu.addAction(DrawingView::visualStyleName(DrawingView::VisualStyle(i)), this,
                                        [this, i] { runFromMenu(QStringLiteral("VSCURRENT ") + QString::fromLatin1(codes[i])); });
            a->setCheckable(true);
            a->setChecked(i == current);
        }
    }
    menu.exec(globalPos);
    m_view->update();
}

// ---------------------------------------------------------------- layouts (folhas de impressão)

void MainWindow::refreshLayoutTabs()
{
    refreshLayoutRibbon();
    if (!m_layoutTabs)
        return;
    m_updatingTabs = true;
    for (auto it = m_selectedLayouts.begin(); it != m_selectedLayouts.end();)
        it = m_doc->layoutDef(*it) ? std::next(it) : m_selectedLayouts.erase(it);
    // Só refaz as abas se a lista mudou (refazer no meio de um arraste cancela o arraste).
    bool same = m_layoutTabs->count() == int(m_doc->layouts().size());
    for (int i = 0; same && i < m_layoutTabs->count(); ++i)
        same = m_layoutTabs->tabData(i).toInt() == m_doc->layouts()[size_t(i)].id
               && m_layoutTabs->tabText(i) == m_doc->layouts()[size_t(i)].name;
    if (!same) {
        while (m_layoutTabs->count() > 0)
            m_layoutTabs->removeTab(0);
        for (const LayoutDef& l : m_doc->layouts()) {
            const int i = m_layoutTabs->addTab(l.name);
            m_layoutTabs->setTabData(i, l.id);
        }
    }
    for (int i = 0; i < m_layoutTabs->count(); ++i) {
        const LayoutDef& l = m_doc->layouts()[size_t(i)];
        m_layoutTabs->setTabToolTip(i, tr("%1 - paper %2 (%3 x %4 mm). Right-click for options.")
                                           .arg(l.name, l.paper).arg(l.paperWidth).arg(l.paperHeight));
    }
    m_layoutTabs->update(); // realce das abas marcadas (Ctrl/Shift)
    // Mostra todas as abas se couberem; se não, rola com as setas (mínimo: Model + uma folha).
    // Usa todo o espaço livre da barra (até as coordenadas); só rola quando acabar.
    int others = 0;
    for (QWidget* w : statusBar()->findChildren<QWidget*>(QString(), Qt::FindDirectChildrenOnly))
        if (w->isVisible() && w != m_layoutTabs->parentWidget() && !w->inherits("QSizeGrip"))
            others += w->sizeHint().width() + 8;
    const int fixed = (m_modelTab ? m_modelTab->sizeHint().width() : 0) + 30 + 30 + 130;
    const int available = std::max(160, statusBar()->width() - others - fixed);
    m_layoutTabs->setMinimumWidth(std::min(m_layoutTabs->sizeHint().width(), available));
    m_layoutTabs->setMaximumWidth(m_layoutTabs->sizeHint().width() + 4);
    const bool model = m_doc->currentSpace() == 0;
    for (int i = 0; i < m_layoutTabs->count(); ++i)
        if (m_layoutTabs->tabData(i).toInt() == m_doc->currentSpace())
            m_layoutTabs->setCurrentIndex(i);
    if (m_modelTab)
        m_modelTab->setChecked(model);
    // No Model nenhuma folha aparece marcada.
    if (m_layoutTabs->property("modelActive").toBool() != model) {
        m_layoutTabs->setProperty("modelActive", model);
        m_layoutTabs->style()->unpolish(m_layoutTabs);
        m_layoutTabs->style()->polish(m_layoutTabs);
    }
    m_updatingTabs = false;
}

void MainWindow::switchToSpace(int space)
{
    m_tools->cancel();
    if (space != m_doc->currentSpace())
        m_previousSpace = m_doc->currentSpace();
    if (space != 0)
        m_doc->initializeLayout(space, m_view->pixelsPerMeter());
    m_doc->setCurrentSpace(space);
    if (space != 0 && m_doc->layoutDef(space))
        m_commandLine->print(tr("Layout %1. Double-click inside a viewport to work in the model through it; "
                                "double-click outside to return to the sheet.")
                                 .arg(m_doc->layoutDef(space)->name));
    m_commandLine->focusInput();
}

void MainWindow::fillLayoutListMenu(QMenu* menu)
{
    menu->clear();
    auto add = [this, menu](const QString& name, int space) {
        QAction* a = menu->addAction(name, this, [this, space] { switchToSpace(space); });
        a->setCheckable(true);
        a->setChecked(m_doc->currentSpace() == space);
    };
    add(tr("Model"), 0);
    menu->addSeparator();
    for (const LayoutDef& l : m_doc->layouts())
        add(l.name, l.id);
}

std::vector<int> MainWindow::layoutsForAction(int clickedId) const
{
    // Clicou numa das selecionadas: vale para todas; senão, só para a clicada.
    std::vector<int> ids;
    if (clickedId > 0 && m_selectedLayouts.count(clickedId)) {
        for (const LayoutDef& l : m_doc->layouts())
            if (m_selectedLayouts.count(l.id))
                ids.push_back(l.id);
    } else if (clickedId > 0) {
        ids.push_back(clickedId);
    }
    return ids;
}

void MainWindow::moveOrCopyLayouts(const std::vector<int>& ids)
{
    if (ids.empty())
        return;
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Move or Copy"));
    auto* layout = new QVBoxLayout(&dialog);
    layout->addWidget(new QLabel(tr("Before layout:"), &dialog));
    auto* list = new QListWidget(&dialog);
    for (const LayoutDef& l : m_doc->layouts())
        list->addItem(l.name);
    list->addItem(tr("(move to end)"));
    list->setCurrentRow(list->count() - 1);
    layout->addWidget(list);
    auto* copy = new QCheckBox(tr("Create a copy"), &dialog);
    layout->addWidget(copy);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    if (dialog.exec() != QDialog::Accepted)
        return;
    const int row = list->currentRow();
    const int beforeId = row >= 0 && row < int(m_doc->layouts().size()) ? m_doc->layouts()[size_t(row)].id : -1;
    m_doc->beginUndoGroup();
    for (int id : ids) {
        int index = int(m_doc->layouts().size());
        if (beforeId > 0)
            for (size_t i = 0; i < m_doc->layouts().size(); ++i)
                if (m_doc->layouts()[i].id == beforeId)
                    index = int(i);
        if (copy->isChecked()) {
            m_doc->copyLayout(id, index);
        } else {
            int from = 0;
            for (size_t i = 0; i < m_doc->layouts().size(); ++i)
                if (m_doc->layouts()[i].id == id)
                    from = int(i);
            if (id != beforeId)
                m_doc->moveLayout(id, from < index ? index - 1 : index);
        }
    }
    m_doc->endUndoGroup();
}

void MainWindow::showLayoutTabMenu(const QPoint& pos)
{
    const int index = m_layoutTabs->tabAt(pos);
    const int id = index >= 0 ? m_layoutTabs->tabData(index).toInt() : -1;
    const std::vector<int> ids = layoutsForAction(id);
    QMenu menu(this);
    QMenu* all = menu.addMenu(tr("Go to layout"));
    fillLayoutListMenu(all);
    menu.addSeparator();
    menu.addAction(tr("New layout"), this, [this] { switchToSpace(m_doc->addLayout(QString(), tr("New Layout"))); });
    if (ids.size() > 1) {
        // Várias selecionadas (Ctrl / Shift + clique).
        menu.addSeparator();
        QAction* del = menu.addAction(tr("Delete %1 Layouts").arg(int(ids.size())), this, [this, ids] {
            if (QMessageBox::question(this, tr("Delete Layout"),
                                      tr("Delete the %1 selected layouts and everything drawn on them?").arg(int(ids.size())))
                == QMessageBox::Yes) {
                m_doc->deleteLayouts(ids);
                m_selectedLayouts.clear();
                refreshLayoutTabs();
            }
        });
        del->setEnabled(ids.size() < m_doc->layouts().size());
        menu.addAction(tr("Move or Copy..."), this, [this, ids] { moveOrCopyLayouts(ids); });
        menu.addAction(tr("Duplicate"), this, [this, ids] {
            m_doc->beginUndoGroup();
            for (int i : ids)
                m_doc->copyLayout(i);
            m_doc->endUndoGroup();
        });
        menu.addAction(tr("Move to End"), this, [this, ids] {
            m_doc->beginUndoGroup();
            for (int i : ids)
                m_doc->moveLayout(i, int(m_doc->layouts().size()));
            m_doc->endUndoGroup();
        });
        menu.addAction(tr("Publish Selected Layouts..."), this, [this, ids] {
            const QString path = QFileDialog::getSaveFileName(this, tr("Save PDF"), suggestedPdfPath(tr("sheets")), tr("PDF file (*.pdf)"));
            if (path.isEmpty())
                return;
            if (m_doc->activeViewport())
                m_doc->setActiveViewport(0);
            plotSpaces(ids, path, false);
        });
        menu.addAction(tr("Clear Layout Selection"), this, [this] {
            m_selectedLayouts.clear();
            refreshLayoutTabs();
        });
    } else if (id > 0) {
        menu.addAction(tr("Rename..."), this, [this, id] {
            bool ok = false;
            const QString name = QInputDialog::getText(this, tr("Rename Layout"), tr("New name:"), QLineEdit::Normal,
                                                       m_doc->layoutDef(id)->name, &ok);
            if (ok && !m_doc->renameLayout(id, name))
                m_commandLine->print(tr("Invalid or repeated layout name."));
        });
        QAction* del = menu.addAction(tr("Delete"), this, [this, id] {
            if (QMessageBox::question(this, tr("Delete Layout"),
                                      tr("Delete layout %1 and everything drawn on it?").arg(m_doc->layoutDef(id)->name))
                == QMessageBox::Yes)
                m_doc->deleteLayout(id);
        });
        del->setEnabled(m_doc->layouts().size() > 1);
        menu.addAction(tr("Move or Copy..."), this, [this, id] { moveOrCopyLayouts({id}); });
        menu.addAction(tr("Duplicate"), this, [this, id] {
            int index = 0;
            for (size_t i = 0; i < m_doc->layouts().size(); ++i)
                if (m_doc->layouts()[i].id == id)
                    index = int(i) + 1;
            switchToSpace(m_doc->copyLayout(id, index));
        });
        menu.addAction(tr("Move to End"), this, [this, id] { m_doc->moveLayout(id, int(m_doc->layouts().size())); });
        menu.addSeparator();
        menu.addAction(tr("Page Setup..."), this, [this, id] { pageSetup(id); });
        menu.addAction(tr("Plot..."), this, [this, id] {
            switchToSpace(id);
            runFromMenu(QStringLiteral("PLOT"));
        });
    }
    menu.addSeparator();
    menu.addAction(tr("Select All Layouts"), this, [this] {
        m_selectedLayouts.clear();
        for (const LayoutDef& l : m_doc->layouts())
            m_selectedLayouts.insert(l.id);
        refreshLayoutTabs();
    });
    menu.addAction(tr("Activate Previous Layout"), this, [this] {
        if (m_previousSpace == 0 || m_doc->layoutDef(m_previousSpace))
            switchToSpace(m_previousSpace);
    });
    menu.addAction(tr("Activate Model Tab"), this, [this] { switchToSpace(0); });
    menu.exec(m_layoutTabs->mapToGlobal(pos));
}

void MainWindow::pageSetup(int layoutId)
{
    plotDialog(layoutId, nullptr, true);
}

QString MainWindow::suggestedPdfPath(const QString& suffix) const
{
    const QFileInfo info(m_filePath.isEmpty() ? QDir::home().filePath(tr("Drawing1.dxf")) : m_filePath);
    const QString folder = appOptions().plotFilePath; // OPTIONS > Plot and Publish
    return (folder.isEmpty() ? info.absolutePath() : folder) + QLatin1Char('/') + info.completeBaseName() + QLatin1Char('-') + suffix + QStringLiteral(".pdf");
}

void MainWindow::plotDialog(int space, const PlotSettings* restore, bool pageSetupMode)
{
    m_tools->cancel();
    if (m_doc->activeViewport())
        m_doc->setActiveViewport(0); // a janela e a área "Display" são da folha
    if (space != m_doc->currentSpace())
        switchToSpace(space);
    PlotDialog dialog(m_doc, space, m_view->visibleBox(), pageSetupMode ? PlotDialog::PageSetup : PlotDialog::Plot, this);
    if (restore)
        dialog.setSettings(*restore);
    const int result = dialog.exec();
    const PlotSettings s = dialog.settings();
    if (result == PlotDialog::PickWindow) {
        m_commandLine->print(tr("Pick the area to plot (two corners)."));
        m_tools->startPickWindow([this, space, s, pageSetupMode](const WorldPoint& a, const WorldPoint& b) {
            PlotSettings w = s;
            w.area = PlotSettings::Area::Window;
            w.window1 = a;
            w.window2 = b;
            QTimer::singleShot(0, this, [this, space, w, pageSetupMode] { plotDialog(space, &w, pageSetupMode); });
        });
        m_commandLine->focusInput();
        return;
    }
    if (result != QDialog::Accepted)
        return;
    if (pageSetupMode || dialog.applyToLayout())
        m_doc->setPlotSettings(space, s);
    if (pageSetupMode) {
        if (space == m_doc->currentSpace() && space != 0)
            m_view->zoomExtents();
        return;
    }
    PlotJob job;
    QString error;
    if (!preparePlot(*m_doc, space, s, m_view->visibleBox(), job, &error)) {
        QMessageBox::warning(this, tr("Plot"), error);
        return;
    }
    if (s.device != QLatin1String("PDF")) {
        if (!plotToPrinter(s.device, *m_doc, {job}, &error))
            QMessageBox::warning(this, tr("Plot"), error);
        else
            m_commandLine->print(tr("Sent to the printer %1.").arg(s.device));
        return;
    }
    const QString path = QFileDialog::getSaveFileName(this, tr("Save PDF"), suggestedPdfPath(job.title),
                                                      tr("PDF file (*.pdf)"));
    if (path.isEmpty())
        return;
    if (!plotToPdf(path, *m_doc, {job}, &error)) {
        QMessageBox::warning(this, tr("Plot"), error);
        return;
    }
    m_commandLine->print(tr("PDF saved: %1").arg(QDir::toNativeSeparators(path)));
    QDesktopServices::openUrl(QUrl::fromLocalFile(path));
}

bool MainWindow::plotSpaces(const std::vector<int>& spaces, const QString& pdfPath, bool)
{
    std::vector<PlotJob> jobs;
    for (int space : spaces) {
        PlotJob job;
        QString error;
        Box display = m_view->visibleBox();
        if (!preparePlot(*m_doc, space, m_doc->plotSettings(space), display, job, &error)) {
            const LayoutDef* l = m_doc->layoutDef(space);
            m_commandLine->print(tr("%1 skipped: %2").arg(l ? l->name : tr("Model"), error));
            continue;
        }
        jobs.push_back(job);
    }
    if (jobs.empty()) {
        m_commandLine->print(tr("Nothing to plot."));
        return false;
    }
    QString error;
    if (!plotToPdf(pdfPath, *m_doc, jobs, &error)) {
        m_commandLine->print(error);
        return false;
    }
    m_commandLine->print(tr("PDF saved with %n sheet(s): %1", nullptr, int(jobs.size())).arg(QDir::toNativeSeparators(pdfPath)));
    return true;
}

void MainWindow::publishDialog()
{
    m_tools->cancel();
    PublishDialog dialog(m_doc, this);
    if (dialog.exec() != QDialog::Accepted)
        return;
    const std::vector<int> spaces = dialog.selectedSpaces();
    if (spaces.empty())
        return;
    const QString path = QFileDialog::getSaveFileName(this, tr("Publish to PDF"), suggestedPdfPath(tr("sheets")),
                                                      tr("PDF file (*.pdf)"));
    if (path.isEmpty())
        return;
    if (plotSpaces(spaces, path, false))
        QDesktopServices::openUrl(QUrl::fromLocalFile(path));
}

void MainWindow::refreshViewportScale()
{
    if (!m_vpScaleCombo)
        return;
    const bool paper = m_doc->currentSpace() != 0;
    // Só aparecem nos layouts, quando uma viewport foi clicada (selecionada ou ativa),
    // e se estiverem marcados no ☰.
    const bool hasVp = paper && targetViewport() != 0;
    m_vpScaleCombo->setVisible(hasVp && statusItemShown(QStringLiteral("vpscale")));
    m_vpLockButton->setVisible(hasVp && statusItemShown(QStringLiteral("vplock")));
    if (!paper) {
        m_vpScaleCombo->setEnabled(false);
        m_vpLockButton->setEnabled(false);
        const QSignalBlocker block(m_vpScaleCombo);
        m_vpScaleCombo->setEditText(tr("(no viewport)"));
        m_vpLockButton->setToolTip(tr("Viewport lock: works on the layouts"));
        return;
    }
    const quint64 id = targetViewport();
    const auto vp = id ? std::dynamic_pointer_cast<const ViewportEntity>(m_doc->entity(id)) : nullptr;
    m_vpScaleCombo->setEnabled(vp != nullptr);
    m_vpLockButton->setEnabled(vp != nullptr);
    m_vpLockButton->setIcon(Icons::get(vp && vp->locked ? QStringLiteral("lock") : QStringLiteral("unlock")));
    m_vpLockButton->setToolTip(vp ? (vp->locked ? tr("Viewport locked - click to unlock (VPLOCK)")
                                                : tr("Viewport unlocked - click to lock (VPLOCK)"))
                                  : tr("Lock / unlock the viewport: double-click inside one or select its border"));
    const QSignalBlocker block(m_vpScaleCombo);
    m_vpScaleCombo->setEditText(vp ? QStringLiteral("1:%1").arg(QLocale::c().toString(vp->scaleDenominator(), 'g', 8))
                                   : tr("(no viewport)"));
}

// ---------------------------------------------------------------- lista de escalas

namespace {
const QStringList& defaultScales()
{
    static const QStringList list = {
        QStringLiteral("1:1"), QStringLiteral("1:10"), QStringLiteral("1:20"), QStringLiteral("1:25"), QStringLiteral("1:50"),
        QStringLiteral("1:100"), QStringLiteral("1:200"), QStringLiteral("1:250"), QStringLiteral("1:500"),
        QStringLiteral("1:750"), QStringLiteral("1:1000"), QStringLiteral("1:1250"), QStringLiteral("1:1500"),
        QStringLiteral("1:2000"), QStringLiteral("1:2500"), QStringLiteral("1:3000"), QStringLiteral("1:4000"),
        QStringLiteral("1:5000"), QStringLiteral("1:7500"), QStringLiteral("1:10000"), QStringLiteral("1:20000"),
        QStringLiteral("1:25000"), QStringLiteral("1:50000")};
    return list;
}

// "750", "1:750", "1/750", "1 : 750" -> "1:750" (vazio se não for uma escala).
QString normalizeScale(QString t)
{
    t = t.trimmed();
    t.replace(QLatin1Char(','), QLatin1Char('.'));
    t.remove(QLatin1Char(' '));
    double a = 1.0, b = 0.0;
    bool ok1 = true, ok2 = false;
    const QRegularExpressionMatch m = QRegularExpression(QStringLiteral("^([0-9.]+)[:/=]([0-9.]+)$")).match(t);
    if (m.hasMatch()) {
        a = m.captured(1).toDouble(&ok1);
        b = m.captured(2).toDouble(&ok2);
    } else {
        b = t.toDouble(&ok2);
    }
    if (!ok1 || !ok2 || a <= 0.0 || b <= 0.0)
        return {};
    const double n = b / a;
    return QStringLiteral("1:") + QLocale::c().toString(n, 'g', 10);
}

double scaleDenominator(const QString& s) { return s.section(QLatin1Char(':'), 1).toDouble(); }
} // namespace

QStringList MainWindow::scaleList() const
{
    const QStringList saved = QSettings().value(QStringLiteral("scaleList")).toStringList();
    return saved.isEmpty() ? defaultScales() : saved;
}

void MainWindow::fillScaleCombos()
{
    for (QComboBox* combo : {m_annoScaleCombo, m_vpScaleCombo}) {
        if (!combo)
            continue;
        const QString current = combo == m_annoScaleCombo
                                    ? QSettings().value(QStringLiteral("annoScale"), QStringLiteral("1:1000")).toString()
                                    : combo->currentText();
        const QSignalBlocker block(combo);
        combo->clear();
        for (const QString& s : scaleList())
            combo->addItem(s);
        combo->insertSeparator(combo->count());
        combo->addItem(tr("Custom..."), QStringLiteral("custom"));
        combo->addItem(tr("Edit Scale List..."), QStringLiteral("edit"));
        if (combo->isEditable())
            combo->setEditText(current);
        else {
            if (combo->findText(current) < 0)
                combo->insertItem(0, current); // escala atual que saiu da lista
            combo->setCurrentText(current);
        }
    }
}

bool MainWindow::askCustomScale(QString& out)
{
    bool ok = false;
    const QString text = QInputDialog::getText(this, tr("Custom scale"),
                                               tr("Type the scale (examples: 1:750, 1:2500 or just 750):"),
                                               QLineEdit::Normal, QStringLiteral("1:"), &ok);
    if (!ok)
        return false;
    out = normalizeScale(text);
    if (out.isEmpty()) {
        m_commandLine->print(tr("Type the scale as 1:N (example 1:1000)."));
        return false;
    }
    // Entra na lista, em ordem.
    QStringList list = scaleList();
    if (!list.contains(out)) {
        list << out;
        std::sort(list.begin(), list.end(), [](const QString& a, const QString& b) { return scaleDenominator(a) < scaleDenominator(b); });
        QSettings().setValue(QStringLiteral("scaleList"), list);
    }
    return true;
}

void MainWindow::onScaleComboActivated(QComboBox* combo, int index)
{
    const QString kind = combo->itemData(index).toString();
    QString scale = combo->itemText(index);
    if (kind == QLatin1String("edit")) {
        fillScaleCombos(); // volta a mostrar a escala atual
        editScaleList();
        return;
    }
    if (kind == QLatin1String("custom")) {
        fillScaleCombos();
        if (!askCustomScale(scale))
            return;
    }
    if (combo == m_annoScaleCombo) {
        QSettings().setValue(QStringLiteral("annoScale"), scale);
        fillScaleCombos();
        m_commandLine->print(tr("Annotation scale: %1").arg(scale));
    } else {
        fillScaleCombos();
        applyViewportScale(scale);
    }
}

void MainWindow::editScaleList()
{
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Edit Scale List"));
    auto* layout = new QHBoxLayout(&dialog);
    auto* list = new QListWidget(&dialog);
    list->addItems(scaleList());
    list->setMinimumSize(220, 320);
    layout->addWidget(list, 1);
    auto* buttons = new QVBoxLayout;
    auto button = [&](const QString& text) {
        auto* b = new QPushButton(text, &dialog);
        buttons->addWidget(b);
        return b;
    };
    QPushButton* add = button(tr("Add..."));
    QPushButton* edit = button(tr("Edit..."));
    QPushButton* remove = button(tr("Delete"));
    QPushButton* up = button(tr("Move Up"));
    QPushButton* down = button(tr("Move Down"));
    QPushButton* reset = button(tr("Reset"));
    buttons->addStretch(1);
    auto* box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, Qt::Vertical, &dialog);
    buttons->addWidget(box);
    layout->addLayout(buttons);
    connect(box, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    auto ask = [&](const QString& start) -> QString {
        bool ok = false;
        const QString t = QInputDialog::getText(&dialog, tr("Scale"), tr("Scale (1:N):"), QLineEdit::Normal, start, &ok);
        return ok ? normalizeScale(t) : QString();
    };
    connect(add, &QPushButton::clicked, &dialog, [&] {
        const QString s = ask(QStringLiteral("1:"));
        if (s.isEmpty() || !list->findItems(s, Qt::MatchExactly).isEmpty())
            return;
        int row = 0;
        while (row < list->count() && scaleDenominator(list->item(row)->text()) < scaleDenominator(s))
            ++row;
        list->insertItem(row, s);
        list->setCurrentRow(row);
    });
    connect(edit, &QPushButton::clicked, &dialog, [&] {
        if (QListWidgetItem* it = list->currentItem())
            if (const QString s = ask(it->text()); !s.isEmpty())
                it->setText(s);
    });
    connect(list, &QListWidget::itemDoubleClicked, edit, &QPushButton::click);
    connect(remove, &QPushButton::clicked, &dialog, [&] {
        if (list->count() > 1)
            delete list->takeItem(list->currentRow());
    });
    auto move = [&](int delta) {
        const int row = list->currentRow(), to = row + delta;
        if (row < 0 || to < 0 || to >= list->count())
            return;
        list->insertItem(to, list->takeItem(row));
        list->setCurrentRow(to);
    };
    connect(up, &QPushButton::clicked, &dialog, [&] { move(-1); });
    connect(down, &QPushButton::clicked, &dialog, [&] { move(1); });
    connect(reset, &QPushButton::clicked, &dialog, [&] {
        list->clear();
        list->addItems(defaultScales());
    });
    if (dialog.exec() != QDialog::Accepted)
        return;
    QStringList out;
    for (int i = 0; i < list->count(); ++i)
        out << list->item(i)->text();
    QSettings().setValue(QStringLiteral("scaleList"), out);
    fillScaleCombos();
    m_commandLine->print(tr("Scale list updated (%n scale(s)).", nullptr, int(out.size())));
}

void MainWindow::applyViewportScale(const QString& text)
{
    QString t = text.trimmed();
    t.replace(QLatin1Char(','), QLatin1Char('.'));
    if (t.contains(QLatin1Char(':')))
        t = t.section(QLatin1Char(':'), 1);
    bool ok = false;
    const double denominator = t.toDouble(&ok);
    if (!ok || denominator <= 0.0) {
        m_commandLine->print(tr("Type the scale as 1:N (example 1:1000)."));
        refreshViewportScale();
        return;
    }
    quint64 id = m_doc->activeViewport();
    if (!id)
        for (quint64 sel : m_doc->selection())
            if (const EntityPtr e = m_doc->entity(sel); e && e->type() == EntityType::Viewport)
                id = sel;
    const auto vp = id ? std::dynamic_pointer_cast<const ViewportEntity>(m_doc->entity(id)) : nullptr;
    if (!vp) {
        m_commandLine->print(tr("Double-click inside a viewport (or select its border) to set its scale."));
        return;
    }
    const bool wasActive = m_doc->activeViewport() == id;
    auto copy = std::static_pointer_cast<ViewportEntity>(vp->clone());
    copy->viewScale = 1000.0 / denominator;
    if (wasActive)
        m_doc->setActiveViewport(0);
    m_doc->replaceEntities({{id, copy}}, tr("Viewport Scale"));
    if (wasActive)
        m_doc->setActiveViewport(id);
    m_commandLine->print(tr("Viewport scale: 1:%1").arg(QLocale().toString(denominator, 'g', 8)));
    m_commandLine->focusInput();
}

bool MainWindow::runLayoutCommand(const QString& name, const QString& args)
{
    if (isOneOf(name, {"MODEL", "MODELO"})) {
        switchToSpace(0);
        return true;
    }
    if (isOneOf(name, {"MSPACE", "MS"})) {
        if (m_doc->currentSpace() == 0) {
            m_commandLine->print(tr("Already in the Model."));
            return true;
        }
        quint64 last = 0;
        for (const auto& [id, e] : m_doc->entities())
            if (e->space == m_doc->currentSpace() && e->type() == EntityType::Viewport)
                last = id;
        if (!last)
            m_commandLine->print(tr("This layout has no viewport. Use MVIEW to create one."));
        else
            m_doc->setActiveViewport(last);
        return true;
    }
    if (isOneOf(name, {"START", "INICIO", "INÍCIO"})) {
        showStart();
        return true;
    }
    if (isOneOf(name, {"CLOSE", "FECHAR"})) {
        closeDocTab(m_currentDoc);
        return true;
    }
    if (isOneOf(name, {"PSPACE", "PS"})) {
        m_doc->setActiveViewport(0);
        return true;
    }
    if (isOneOf(name, {"PAGESETUP", "CONFIGPAGINA"})) {
        pageSetup(m_doc->currentSpace());
        return true;
    }
    if (isOneOf(name, {"PLOT", "PRINT", "IMPRIMIR", "PLOTAR"})) {
        plotDialog(m_doc->currentSpace());
        return true;
    }
    if (isOneOf(name, {"PUBLISH", "PUBLICAR"})) {
        publishDialog();
        return true;
    }
    if (isOneOf(name, {"EXPORTPDF", "-PLOT", "-PUBLISH"})) {
        // Sem caixa (scripts): -PLOT arquivo.pdf (folha aberta) / -PUBLISH arquivo.pdf (todos os layouts).
        QString path = args.trimmed();
        if (path.startsWith(QLatin1Char('"')))
            path = path.mid(1).chopped(path.endsWith(QLatin1Char('"')) ? 1 : 0);
        std::vector<int> spaces;
        if (name.compare(QLatin1String("-PUBLISH"), Qt::CaseInsensitive) == 0)
            for (const LayoutDef& l : m_doc->layouts())
                spaces.push_back(l.id);
        else
            spaces.push_back(m_doc->currentSpace());
        if (path.isEmpty())
            path = QFileDialog::getSaveFileName(this, tr("Save PDF"), suggestedPdfPath(tr("sheets")), tr("PDF file (*.pdf)"));
        if (!path.isEmpty()) {
            if (m_doc->activeViewport())
                m_doc->setActiveViewport(0);
            plotSpaces(spaces, path, false);
        }
        return true;
    }
    if (isOneOf(name, {"3DORBIT", "3DO", "ORBIT", "ORBITA"})) {
        if (m_doc->currentSpace() != 0 && !m_view->viewportOpen3D()) {
            m_commandLine->print(tr("On a layout, double-click inside a viewport (unlocked) to orbit its view."));
            return true;
        }
        m_view->setOrbitMode(!m_view->orbitMode());
        return true;
    }
    if (isOneOf(name, {"PLAN", "PLANTA"})) {
        m_view->setPresetView(DrawingView::Preset::Top);
        return true;
    }
    if (isOneOf(name, {"-VIEW", "VIEW", "VISTA"}) && !args.trimmed().isEmpty()) {
        static const std::pair<const char*, DrawingView::Preset> presets[] = {
            {"TOP", DrawingView::Preset::Top},       {"BOTTOM", DrawingView::Preset::Bottom},
            {"LEFT", DrawingView::Preset::Left},     {"RIGHT", DrawingView::Preset::Right},
            {"FRONT", DrawingView::Preset::Front},   {"BACK", DrawingView::Preset::Back},
            {"SWISO", DrawingView::Preset::SWIso},   {"SEISO", DrawingView::Preset::SEIso},
            {"NEISO", DrawingView::Preset::NEIso},   {"NWISO", DrawingView::Preset::NWIso},
            {"SUPERIOR", DrawingView::Preset::Top},  {"INFERIOR", DrawingView::Preset::Bottom},
            {"ESQUERDA", DrawingView::Preset::Left}, {"DIREITA", DrawingView::Preset::Right},
            {"FRENTE", DrawingView::Preset::Front},  {"TRAS", DrawingView::Preset::Back}};
        QString a = args.trimmed().toUpper();
        if (a.startsWith(QLatin1Char('_')))
            a = a.mid(1);
        for (const auto& [n, p] : presets)
            if (a == QLatin1String(n)) {
                if (m_doc->currentSpace() != 0 && !m_doc->activeViewport()) {
                    m_commandLine->print(tr("3D views work in the Model."));
                    return true;
                }
                m_view->setPresetView(p);
                return true;
            }
        m_commandLine->print(tr("Views: TOP, BOTTOM, LEFT, RIGHT, FRONT, BACK, SWISO, SEISO, NEISO, NWISO"));
        return true;
    }
    if (isOneOf(name, {"VPORTS", "-VPORTS", "VIEWPORTS", "JANELAS"})) {
        const QString a = args.trimmed();
        if (a.isEmpty() && name.compare(QLatin1String("-VPORTS"), Qt::CaseInsensitive) == 0) {
            m_commandLine->print(tr("Enter an option [SIngle/2/3/4] <3>: type -VPORTS followed by the option, e.g. -VPORTS 2 H or -VPORTS 3 L"));
            return true;
        }
        if (a.isEmpty()) {
            viewportsDialog();
            return true;
        }
        if (setViewportConfig(a))
            return true;
        if (name.compare(QLatin1String("VPORTS"), Qt::CaseInsensitive) == 0) {
            m_commandLine->print(tr("VPORTS options: 1, 2V, 2H, 3R, 3L, 3A, 3B, 3V, 3H, 4. Example: VPORTS 4"));
            return true;
        }
    }
    if (isOneOf(name, {"VPLOCK", "TRAVARVP", "-VPORTS"})) {
        const QString a = args.trimmed().toUpper();
        toggleViewportLock(isOneOf(a, {"ON", "LIGA", "S", "SIM"}) ? 1 : isOneOf(a, {"OFF", "DESLIGA", "N", "NAO"}) ? 0 : -1);
        return true;
    }
    if (isOneOf(name, {"VPSCALE", "ESCALAVP"})) {
        if (args.isEmpty())
            m_commandLine->print(tr("Usage: VPSCALE 1:1000 (with a viewport active or selected)"));
        else
            applyViewportScale(args);
        return true;
    }
    if (isOneOf(name, {"NORTHARROWLINK", "NORTHLINK", "LIGARNORTE", "NORTHARROWUNLINK", "NORTHUNLINK", "DESLIGARNORTE"})) {
        const bool link = !name.toUpper().contains(QLatin1String("UNLINK")) && !name.toUpper().startsWith(QLatin1String("DESLIGAR"));
        quint64 arrow = 0;
        for (quint64 id : m_doc->selection())
            if (const auto ref = std::dynamic_pointer_cast<const BlockReference>(m_doc->entity(id));
                ref && ref->block && ref->block->name.startsWith(QLatin1String("_NorthArrow"), Qt::CaseInsensitive))
                arrow = id;
        if (arrow) {
            linkNorthArrow(arrow, link);
        } else {
            m_tools->startPickObject(tr("Select the north arrow:"), [this, link](quint64 id) {
                const auto ref = std::dynamic_pointer_cast<const BlockReference>(m_doc->entity(id));
                if (!ref || !ref->block || !ref->block->name.startsWith(QLatin1String("_NorthArrow"), Qt::CaseInsensitive)) {
                    m_commandLine->print(tr("That is not a north arrow (Layout Tools > North Arrow)."));
                    return;
                }
                linkNorthArrow(id, link);
            });
        }
        return true;
    }
    if (isOneOf(name, {"NORTHARROW", "NORTH", "NORTE"})) {
        northArrow(std::clamp(args.toInt(), 0, 3) == 0 ? 1 : std::clamp(args.toInt(), 1, 3));
        return true;
    }
    if (isOneOf(name, {"SCALEBAR", "BARRAESCALA"})) {
        scaleBar(args.trimmed() == QLatin1String("2") ? 2 : 1);
        return true;
    }
    if (isOneOf(name, {"LEGEND", "LEGENDA"})) {
        layerLegend();
        return true;
    }
    if (isOneOf(name, {"VPCLIP", "RECORTARVP"})) {
        viewportClip();
        return true;
    }
    if (isOneOf(name, {"LAYOUT", "LO", "-LAYOUT"})) {
        const QString opt = args.section(QLatin1Char(' '), 0, 0).toUpper();
        const QString rest = args.section(QLatin1Char(' '), 1).trimmed();
        if (isOneOf(opt, {"N", "NEW", "NOVO"})) {
            switchToSpace(m_doc->addLayout(rest, tr("New Layout")));
        } else if (isOneOf(opt, {"S", "SET", "ABRIR"})) {
            if (const LayoutDef* l = m_doc->layoutByName(rest))
                switchToSpace(l->id);
            else if (isOneOf(rest.toUpper(), {"MODEL", "MODELO"}))
                switchToSpace(0);
            else
                m_commandLine->print(tr("Layout not found: %1").arg(rest));
        } else if (isOneOf(opt, {"R", "RENAME", "RENOMEAR"})) {
            const QString oldName = rest.section(QLatin1Char(' '), 0, 0);
            const QString newName = rest.section(QLatin1Char(' '), 1).trimmed();
            const LayoutDef* l = m_doc->layoutByName(oldName);
            if (!l || !m_doc->renameLayout(l->id, newName))
                m_commandLine->print(tr("Usage: LAYOUT R old_name new_name"));
        } else if (isOneOf(opt, {"D", "DELETE", "APAGAR"})) {
            const LayoutDef* l = m_doc->layoutByName(rest);
            if (!l || !m_doc->deleteLayout(l->id))
                m_commandLine->print(tr("Cannot delete that layout (it must exist and one layout always remains)."));
        } else {
            QStringList names;
            for (const LayoutDef& l : m_doc->layouts())
                names << l.name;
            m_commandLine->print(tr("Layouts: %1").arg(names.join(QStringLiteral(", "))));
            m_commandLine->print(tr("Usage: LAYOUT N [name] | S name | R old new | D name"));
        }
        return true;
    }
    return false;
}

quint64 MainWindow::targetViewport() const
{
    if (const quint64 id = m_doc->activeViewport())
        return id;
    quint64 id = 0;
    for (quint64 sel : m_doc->selection())
        if (const EntityPtr e = m_doc->entity(sel); e && e->type() == EntityType::Viewport)
            id = sel;
    return id;
}

void MainWindow::toggleViewportLock(int mode)
{
    const quint64 id = targetViewport();
    const auto vp = id ? std::dynamic_pointer_cast<const ViewportEntity>(m_doc->entity(id)) : nullptr;
    if (!vp) {
        m_commandLine->print(tr("Double-click inside a viewport (or select its border) first."));
        return;
    }
    const bool lock = mode < 0 ? !vp->locked : mode == 1;
    if (lock != vp->locked) {
        auto copy = std::static_pointer_cast<ViewportEntity>(vp->clone());
        copy->locked = lock;
        m_doc->replaceEntities({{id, copy}}, lock ? tr("Lock Viewport") : tr("Unlock Viewport"));
    }
    m_commandLine->print(lock ? tr("Viewport locked: zoom and pan move the whole sheet, the scale stays.")
                              : tr("Viewport unlocked: zoom and pan change the view inside it."));
    refreshViewportScale();
}

// Barra de acesso rápido (lá em cima, à direita do menu): Desfazer e Refazer com
// a lista do histórico, como no AutoCAD. Clicar num item volta o desenho até ali.
void MainWindow::createQuickAccess()
{
    auto* bar = new QWidget(this);
    auto* row = new QHBoxLayout(bar);
    row->setContentsMargins(0, 0, 6, 0);
    row->setSpacing(2);
    createWorkspaceButton(bar, row);
    auto makeButton = [&](const QString& iconName, const QString& tip, bool undoSide) {
        auto* b = new QToolButton(bar);
        b->setIcon(Icons::get(iconName));
        b->setToolTip(tip);
        b->setAutoRaise(true);
        b->setFocusPolicy(Qt::NoFocus);
        b->setPopupMode(QToolButton::MenuButtonPopup);
        auto* menu = new QMenu(b);
        b->setMenu(menu);
        connect(b, &QToolButton::clicked, this, [this, undoSide] { undoSide ? undo() : redo(); });
        connect(menu, &QMenu::aboutToShow, this, [this, menu, undoSide] {
            menu->clear();
            QUndoStack* stack = m_doc->undoStack();
            const int index = stack->index();
            int shown = 0;
            if (undoSide) {
                for (int i = index - 1; i >= 0 && shown < 40; --i, ++shown) {
                    const int steps = index - i;
                    QAction* a = menu->addAction(tr("%1  (undo %n)", nullptr, steps).arg(stack->text(i)));
                    connect(a, &QAction::triggered, this, [this, i] { undoTo(i); });
                }
                if (!shown)
                    menu->addAction(tr("Nothing to undo."))->setEnabled(false);
            } else {
                for (int i = index; i < stack->count() && shown < 40; ++i, ++shown) {
                    const int steps = i - index + 1;
                    QAction* a = menu->addAction(tr("%1  (redo %n)", nullptr, steps).arg(stack->text(i)));
                    connect(a, &QAction::triggered, this, [this, i] { undoTo(i + 1); });
                }
                if (!shown)
                    menu->addAction(tr("Nothing to redo."))->setEnabled(false);
            }
        });
        row->addWidget(b);
        return b;
    };
    makeButton(QStringLiteral("undo"), tr("Undo (Ctrl+Z) - arrow: history"), true);
    makeButton(QStringLiteral("redo"), tr("Redo (Ctrl+Y) - arrow: history"), false);
    menuBar()->setCornerWidget(bar, Qt::TopRightCorner);
}

void MainWindow::undoTo(int index)
{
    if (m_tools->isActive())
        m_tools->cancel();
    QUndoStack* stack = m_doc->undoStack();
    index = std::clamp(index, 0, stack->count());
    const int from = stack->index();
    if (index == from)
        return;
    stack->setIndex(index);
    if (index < from)
        m_commandLine->print(tr("Undo: %n command(s), back to before \"%1\".", nullptr, from - index)
                                 .arg(stack->text(index)));
    else
        m_commandLine->print(tr("Redo: %n command(s).", nullptr, index - from));
}

bool MainWindow::runCal(const QString& expression)
{
    QString error;
    const auto v = Calc::shared().evaluate(expression, &error);
    if (!v) {
        m_commandLine->print(tr("CAL: %1").arg(error));
        return false;
    }
    if (expression.contains(QLatin1Char('=')))
        Calc::shared().save();
    m_commandLine->print(Calc::format(*v));
    // Transparente: o resultado vira a resposta do comando que está esperando.
    if (m_tools->isActive())
        runCommand(Calc::formatInput(*v));
    return true;
}

void MainWindow::showBlocksPalette(int tab)
{
    m_blocksDock->show();
    m_blocksDock->raise();
    m_blocksPalette->showTab(tab);
    m_commandLine->print(tr("Insert a block from the Blocks palette"));
}

void MainWindow::showDesignCenter()
{
    m_designCenter->refresh();
    m_designCenterDock->show();
    m_designCenterDock->raise();
}

void MainWindow::showFindReplace(const QString& text)
{
    if (m_tools->isActive())
        m_tools->cancel();
    if (!m_findDialog) {
        m_findDialog = new FindReplaceDialog(m_doc, this);
        m_findDialog->setZoomTo([this](quint64 id) {
            const EntityPtr e = m_doc->entity(id);
            if (!e)
                return;
            if (e->space >= 0 && e->space != m_doc->currentSpace())
                switchToSpace(e->space);
            m_doc->select({id});
            m_view->zoomToBox(e->bounds(m_view->pixelsPerMeter()), 4.0);
        });
        m_findDialog->setPickObjects([this] {
            m_findDialog->hide();
            m_doc->clearSelection();
            m_tools->startSelectObjects([this] {
                m_findDialog->useSelection();
                m_findDialog->show();
                m_findDialog->raise();
            });
        });
    }
    m_findDialog->setFindText(text);
    m_findDialog->show();
    m_findDialog->raise();
    m_findDialog->activateWindow();
}

void MainWindow::showQuickCalc()
{
    m_quickCalcDock->show();
    m_quickCalcDock->raise();
    m_quickCalc->focusInput();
}

// ---------------------------------------------------------------- Editor de blocos (BEDIT)

void MainWindow::blockEditor(const QString& requested, bool ask)
{
    if (m_tools->isActive())
        m_tools->cancel();
    QString name = requested.trimmed();
    if (m_doc->inBlockEditor()) {
        if (name.isEmpty() || name.compare(m_doc->blockEditorName(), Qt::CaseInsensitive) == 0) {
            if (name.isEmpty())
                m_commandLine->print(tr("Block Editor: %1 is open.").arg(m_doc->blockEditorName()));
            return;
        }
        if (!blockClose())
            return;
    }
    QString selected;
    for (quint64 id : m_doc->selection())
        if (const auto ref = std::dynamic_pointer_cast<const BlockReference>(m_doc->entity(id)); ref && ref->block)
            selected = ref->block->name;
    if (name.isEmpty() && !ask)
        name = selected;
    if (name.isEmpty()) {
        // Janela Edit Block Definition: lista com prévia e descrição; o bloco selecionado já vem marcado.
        QDialog dialog(this);
        dialog.setWindowTitle(tr("Edit Block Definition"));
        auto* layout = new QVBoxLayout(&dialog);
        layout->addWidget(new QLabel(tr("Block to create or edit:"), &dialog));
        auto* nameEdit = new QLineEdit(&dialog);
        layout->addWidget(nameEdit);
        auto* row = new QHBoxLayout;
        auto* list = new QListWidget(&dialog);
        for (const auto& [key, def] : m_doc->blocks()) {
            if (def->isXref() || def->name.startsWith(QLatin1Char('*')))
                continue;
            auto* item = new QListWidgetItem(Icons::get(def->isDynamic() ? QStringLiteral("bedit") : QStringLiteral("insert")),
                                             def->name, list);
            item->setToolTip(def->isDynamic() ? tr("Dynamic block") : def->description);
        }
        row->addWidget(list, 1);
        auto* side = new QVBoxLayout;
        side->addWidget(new QLabel(tr("Preview"), &dialog));
        auto* preview = new QLabel(&dialog);
        preview->setFixedSize(180, 180);
        preview->setFrameShape(QFrame::StyledPanel);
        side->addWidget(preview);
        side->addWidget(new QLabel(tr("Description"), &dialog));
        auto* description = new QLabel(&dialog);
        description->setWordWrap(true);
        description->setMinimumHeight(48);
        description->setAlignment(Qt::AlignTop | Qt::AlignLeft);
        side->addWidget(description);
        side->addStretch();
        row->addLayout(side);
        layout->addLayout(row, 1);
        connect(list, &QListWidget::currentTextChanged, &dialog, [this, nameEdit, preview, description](const QString& n) {
            nameEdit->setText(n);
            const BlockDefPtr def = m_doc->block(n);
            preview->setPixmap(entitiesPreview(def ? def->entities : std::vector<EntityPtr>(), preview->size()));
            description->setText(def ? def->description : QString());
        });
        connect(list, &QListWidget::itemDoubleClicked, &dialog, &QDialog::accept);
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
        connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        layout->addWidget(buttons);
        int pre = 0;
        for (int i = 0; i < list->count(); ++i)
            if (list->item(i)->text().compare(selected, Qt::CaseInsensitive) == 0)
                pre = i;
        if (list->count() > 0)
            list->setCurrentRow(pre);
        dialog.resize(520, 420);
        if (dialog.exec() != QDialog::Accepted)
            return;
        name = nameEdit->text().trimmed();
        if (name.isEmpty())
            return;
    }
    QString error;
    if (!m_doc->openBlockEditor(name, 14.0 / m_view->pixelsPerMeter(), &error)) {
        m_commandLine->print(error);
        return;
    }
    m_commandLine->print(m_doc->block(name) ? tr("Block Editor: %1. Edit, add parameters and actions, then BSAVE and BCLOSE.").arg(m_doc->blockEditorName())
                                            : tr("Block Editor: new block %1. Draw it, then BSAVE.").arg(name));
    m_ribbon->setTabShown(m_blockEditorTab, true, true);
    refreshBlockEditorUi();
    if (m_doc->block(name))
        m_view->zoomExtents();
}

bool MainWindow::blockSave(const QString& saveAsName)
{
    if (!m_doc->inBlockEditor()) {
        m_commandLine->print(tr("BSAVE works inside the Block Editor."));
        return false;
    }
    if (m_tools->isActive())
        m_tools->cancel();
    const QString name = saveAsName.isEmpty() ? m_doc->blockEditorName() : saveAsName;
    if (!saveAsName.isEmpty() && m_doc->block(name)
        && QMessageBox::question(this, tr("Save Block As"), tr("Block %1 already exists. Replace it?").arg(name))
               != QMessageBox::Yes)
        return false;
    QString error;
    if (!m_doc->saveBlockEditor(name, &error)) {
        m_commandLine->print(tr("The block was not saved: %1").arg(error));
        return false;
    }
    const BlockDefPtr def = m_doc->block(name);
    m_commandLine->print(def && def->isDynamic()
                             ? tr("Block %1 saved: %2 parameter(s), %3 action(s).").arg(name).arg(def->parameters.size()).arg(def->actions.size())
                             : tr("Block %1 saved.").arg(name));
    refreshBlockEditorUi();
    return true;
}

bool MainWindow::blockClose(bool askToSave)
{
    if (!m_doc->inBlockEditor())
        return true;
    if (m_tools->isActive())
        m_tools->cancel();
    if (askToSave && m_doc->blockEditorModified()) {
        const auto answer = QMessageBox::question(
            this, tr("Block Editor"), tr("Save the changes to %1?").arg(m_doc->blockEditorName()),
            QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Save);
        if (answer == QMessageBox::Cancel)
            return false;
        if (answer == QMessageBox::Save && !blockSave())
            return false;
    }
    m_doc->closeBlockEditor();
    m_ribbon->setTabShown(m_blockEditorTab, false);
    m_commandLine->print(tr("Block Editor closed."));
    m_view->update();
    return true;
}

void MainWindow::refreshBlockEditorUi()
{
    if (!m_visStateCombo)
        return;
    m_visStateCombo->clear();
    const quint64 vis = m_doc->visibilityParameterId();
    if (vis) {
        const auto& pe = static_cast<const BlockParameterEntity&>(*m_doc->entity(vis));
        m_visStateCombo->addItems(pe.param.states);
        m_visStateCombo->setCurrentIndex(std::min(m_doc->blockEditorState(), int(pe.param.states.size()) - 1));
    }
    m_visStateCombo->setEnabled(vis != 0);
}

void MainWindow::blockVisibilityStates()
{
    if (!m_doc->inBlockEditor()) {
        m_commandLine->print(tr("BVSTATE works inside the Block Editor."));
        return;
    }
    const quint64 vis = m_doc->visibilityParameterId();
    if (!vis) {
        m_commandLine->print(tr("Add a visibility parameter first (Parameters > Visibility)."));
        return;
    }
    auto pe = std::static_pointer_cast<BlockParameterEntity>(m_doc->entity(vis)->clone());
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Visibility States"));
    auto* layout = new QHBoxLayout(&dialog);
    auto* list = new QListWidget(&dialog);
    list->addItems(pe->param.states);
    list->setCurrentRow(std::min(m_doc->blockEditorState(), list->count() - 1));
    layout->addWidget(list, 1);
    auto* side = new QVBoxLayout;
    auto* newButton = new QPushButton(tr("New..."), &dialog);
    auto* renameButton = new QPushButton(tr("Rename..."), &dialog);
    auto* deleteButton = new QPushButton(tr("Delete"), &dialog);
    auto* upButton = new QPushButton(tr("Move Up"), &dialog);
    side->addWidget(newButton);
    side->addWidget(renameButton);
    side->addWidget(deleteButton);
    side->addWidget(upButton);
    side->addStretch();
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, Qt::Vertical, &dialog);
    side->addWidget(buttons);
    layout->addLayout(side);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    auto sync = [&] {
        list->clear();
        list->addItems(pe->param.states);
    };
    connect(newButton, &QPushButton::clicked, &dialog, [&] {
        bool ok = false;
        const QString n = QInputDialog::getText(&dialog, tr("New Visibility State"), tr("State name:"), QLineEdit::Normal,
                                                QStringLiteral("VisibilityState%1").arg(pe->param.states.size()), &ok).trimmed();
        if (!ok || n.isEmpty() || pe->param.states.contains(n, Qt::CaseInsensitive))
            return;
        // O novo estado começa igual ao estado selecionado (mesmos objetos escondidos).
        const int from = std::max(0, list->currentRow());
        pe->param.states.append(n);
        pe->hiddenIds.resize(size_t(pe->param.states.size() - 1));
        pe->hiddenIds.push_back(from < int(pe->hiddenIds.size()) ? pe->hiddenIds[size_t(from)] : std::vector<quint64>());
        sync();
        list->setCurrentRow(list->count() - 1);
    });
    connect(renameButton, &QPushButton::clicked, &dialog, [&] {
        const int row = list->currentRow();
        if (row < 0)
            return;
        bool ok = false;
        const QString n = QInputDialog::getText(&dialog, tr("Rename State"), tr("State name:"), QLineEdit::Normal,
                                                pe->param.states[row], &ok).trimmed();
        if (!ok || n.isEmpty())
            return;
        pe->param.states[row] = n;
        sync();
        list->setCurrentRow(row);
    });
    connect(deleteButton, &QPushButton::clicked, &dialog, [&] {
        const int row = list->currentRow();
        if (row < 0 || pe->param.states.size() <= 1)
            return;
        pe->param.states.removeAt(row);
        if (row < int(pe->hiddenIds.size()))
            pe->hiddenIds.erase(pe->hiddenIds.begin() + row);
        sync();
        list->setCurrentRow(std::max(0, row - 1));
    });
    connect(upButton, &QPushButton::clicked, &dialog, [&] {
        const int row = list->currentRow();
        if (row <= 0)
            return;
        pe->param.states.swapItemsAt(row, row - 1);
        if (row < int(pe->hiddenIds.size()))
            std::swap(pe->hiddenIds[size_t(row)], pe->hiddenIds[size_t(row - 1)]);
        sync();
        list->setCurrentRow(row - 1);
    });
    dialog.resize(420, 300);
    if (dialog.exec() != QDialog::Accepted)
        return;
    pe->hiddenIds.resize(size_t(pe->param.states.size()));
    m_doc->replaceEntities({{vis, pe}}, tr("Visibility States"));
    m_doc->setBlockEditorState(std::max(0, list->currentRow()));
    refreshBlockEditorUi();
}

bool MainWindow::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == m_coordLabel && event->type() == QEvent::MouseButtonPress) {
        m_coordMode = (m_coordMode + 1) % 3;
        QSettings().setValue(QStringLiteral("coordMode"), m_coordMode);
        const WorldPoint c = m_view->visibleBox().valid() ? WorldPoint{(m_view->visibleBox().minX + m_view->visibleBox().maxX) / 2,
                                                                       (m_view->visibleBox().minY + m_view->visibleBox().maxY) / 2}
                                                          : WorldPoint{};
        updateCursorLabel(c.x, c.y);
        return true;
    }
    // Abas de layout: Ctrl + clique marca/desmarca; Shift + clique marca do último ao clicado.
    if (event->type() == QEvent::Resize && m_layoutTabs && !m_updatingTabs && qobject_cast<QStatusBar*>(watched))
        QTimer::singleShot(0, this, &MainWindow::refreshLayoutTabs);
    if (watched == m_layoutTabs && event->type() == QEvent::MouseButtonPress) {
        auto* me = static_cast<QMouseEvent*>(event);
        const int index = m_layoutTabs->tabAt(me->position().toPoint());
        const int id = index >= 0 ? m_layoutTabs->tabData(index).toInt() : -1;
        if (me->button() == Qt::LeftButton && id > 0 && (me->modifiers() & (Qt::ControlModifier | Qt::ShiftModifier))) {
            if (m_selectedLayouts.empty() && m_doc->currentSpace() > 0)
                m_selectedLayouts.insert(m_doc->currentSpace());
            if (me->modifiers() & Qt::ShiftModifier) {
                int anchor = m_layoutAnchor > 0 && m_doc->layoutDef(m_layoutAnchor) ? m_layoutAnchor
                                                                                      : std::max(m_doc->currentSpace(), 0);
                bool inside = false;
                for (const LayoutDef& l : m_doc->layouts()) {
                    const bool edge = l.id == anchor || l.id == id;
                    if (edge || inside)
                        m_selectedLayouts.insert(l.id);
                    if (edge && anchor != id)
                        inside = !inside;
                }
            } else {
                if (!m_selectedLayouts.erase(id))
                    m_selectedLayouts.insert(id);
                m_layoutAnchor = id;
            }
            refreshLayoutTabs();
            return true;
        }
        if (me->button() == Qt::LeftButton && !m_selectedLayouts.empty()) {
            m_selectedLayouts.clear(); // clique simples: só a aba clicada
            m_layoutAnchor = id;
            QTimer::singleShot(0, this, &MainWindow::refreshLayoutTabs);
        } else if (me->button() == Qt::LeftButton) {
            m_layoutAnchor = id;
        }
    }
    // Como no AutoCAD: com o foco no desenho, na faixa de opções ou num painel,
    // o que se digita (números, comandos) vai para a linha de comando.
    if (event->type() == QEvent::KeyPress && isActiveWindow() && m_commandLine) {
        auto* key = static_cast<QKeyEvent*>(event);
        QWidget* focus = QApplication::focusWidget();
        const bool typing = qobject_cast<QLineEdit*>(focus) || qobject_cast<QTextEdit*>(focus)
                            || qobject_cast<QPlainTextEdit*>(focus) || qobject_cast<QAbstractSpinBox*>(focus)
                            || (qobject_cast<QComboBox*>(focus) && static_cast<QComboBox*>(focus)->isEditable());
        // Esc com o foco no painel Propriedades (ou noutro painel lateral): larga o campo,
        // volta o foco ao desenho e tira a seleção, como no CAD.
        // Esc com o foco em qualquer outro lugar da janela (faixa de opções, abas, listas de layer,
        // botões...): cancela o comando e tira a seleção, como no AutoCAD. O desenho e a linha de
        // comando já cuidam do próprio Esc.
        if (key->key() == Qt::Key_Escape && focus && watched == focus && focus->window() == this
            && !(m_properties && m_properties->isAncestorOf(focus)) && !(m_commandLine && m_commandLine->isAncestorOf(focus))) {
            bool inView = false;
            for (QWidget* w = focus; w; w = w->parentWidget())
                inView |= qobject_cast<DrawingView*>(w) != nullptr;
            const auto* combo = qobject_cast<QComboBox*>(focus);
            if (!inView && !(combo && combo->view() && combo->view()->isVisible())) {
                QTimer::singleShot(0, this, [this] {
                    onEscape();
                    m_commandLine->focusInput(); // o teclado volta para a linha de comando
                });
                return true;
            }
        }
        if (key->key() == Qt::Key_Escape && !focus && watched == this) {
            onEscape();
            m_commandLine->focusInput();
            return true;
        }
        if (key->key() == Qt::Key_Escape && focus && watched == focus && focus->window() == this
            && m_properties && m_properties->isAncestorOf(focus)) {
            if (auto* combo = qobject_cast<QComboBox*>(focus); combo && combo->view() && combo->view()->isVisible())
                return QMainWindow::eventFilter(watched, event); // lista aberta: o Esc só fecha a lista
            // Primeiro tira a seleção (o painel se refaz sem gravar o que estava sendo digitado),
            // depois devolve o foco ao desenho.
            QTimer::singleShot(0, this, [this] {
                onEscape();
                m_commandLine->focusInput();
            });
            return true;
        }
        const QString text = key->text();
        const bool printable = !text.isEmpty() && text.at(0).isPrint()
                               && !(key->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier));
        if (!typing && printable && (focus ? watched == focus && focus->window() == this : watched == this)) {
            m_commandLine->focusInput();
            m_commandLine->insertText(text);
            return true;
        }
    }
    return QMainWindow::eventFilter(watched, event);
}

void MainWindow::connectView(DrawingView* view)
{
    view->setGripCommit([this](quint64 id, const EntityPtr& result) { return culvertGripCommit(id, result) || surfaceDrainGripCommit(id, result); });
    connect(view, &DrawingView::entityDoubleClicked, this, &MainWindow::editEntity);
    connect(view, &DrawingView::compassMenuRequested, this, &MainWindow::showCompassMenu);
    connect(view, &DrawingView::viewportControlRequested, this, &MainWindow::showViewportControlMenu);
    connect(view, &DrawingView::visualStyleChanged, this, &MainWindow::refreshVisualStyleCombo);
    connect(view, &DrawingView::message, this, [this](const QString& t) { m_commandLine->print(t); });
    connect(view, &DrawingView::snapMenuRequested, this, [this](const QPoint& pos) {
        if (!m_tools->wantsPoint())
            return;
        QMenu* menu = createOsnapMenu(true);
        menu->setAttribute(Qt::WA_DeleteOnClose);
        menu->popup(pos);
    });
    connect(view, &DrawingView::cursorMoved, this, &MainWindow::updateCursorLabel);
    connect(view, &DrawingView::viewChanged, this, [this, view](double ppm) {
        if (view == m_view)
            updateScaleLabel(ppm);
    });
    connect(view, &DrawingView::enterRequested, this, [this] { runCommand(QString()); });
    connect(view, &DrawingView::contextMenuRequested, this, &MainWindow::showDrawingContextMenu);
    connect(view, &DrawingView::activated, this, [this, view] { setActiveView(view); });
    connect(view, &DrawingView::constraintDoubleClicked, this, &MainWindow::editConstraintValue);
    connect(view, &DrawingView::viewChanged, this, [this] {
        if (m_doc->selection().empty() && m_properties)
            m_properties->scheduleRefresh(); // categoria View (centro, altura, largura)
    });
    connect(view, &DrawingView::designCenterDropped, this, [this](const WorldPoint& at) { m_designCenter->dropAt(at); });
}

void MainWindow::setActiveView(DrawingView* view)
{
    if (view == m_view)
        return;
    m_view = view;
    m_tools->setViewScale(view->pixelsPerMeter());
    for (DrawingView* v : m_views)
        v->setActiveFrame(m_views.size() > 1 && v == m_view);
    updateScaleLabel(view->pixelsPerMeter());
    refreshVisualStyleCombo();
}

// Janela do VPORTS: escolher a arrumação com uma prévia grande.
void MainWindow::viewportsDialog()
{
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Viewports"));
    auto* layout = new QVBoxLayout(&dialog);
    auto* row = new QHBoxLayout;
    auto* list = new QListWidget;
    list->setIconSize(QSize(24, 24));
    const std::pair<const char*, QString> configs[] = {
        {"1", tr("Single")},          {"2V", tr("Two: Vertical")},  {"2H", tr("Two: Horizontal")},
        {"3R", tr("Three: Right")},   {"3L", tr("Three: Left")},    {"3A", tr("Three: Above")},
        {"3B", tr("Three: Below")},   {"3V", tr("Three: Vertical")}, {"3H", tr("Three: Horizontal")},
        {"4", tr("Four: Equal")}};
    for (const auto& [code, label] : configs) {
        auto* item = new QListWidgetItem(Icons::get(QStringLiteral("vp_") + QString::fromLatin1(code).toLower()), label, list);
        item->setData(Qt::UserRole, QString::fromLatin1(code));
    }
    list->setCurrentRow(m_views.size() == 1 ? 0 : m_views.size() == 2 ? 1 : m_views.size() == 3 ? 3 : 9);
    auto* preview = new QLabel;
    preview->setFixedSize(220, 170);
    preview->setAlignment(Qt::AlignCenter);
    preview->setFrameShape(QFrame::StyledPanel);
    auto update = [&] {
        if (QListWidgetItem* item = list->currentItem())
            preview->setPixmap(Icons::get(QStringLiteral("vp_") + item->data(Qt::UserRole).toString().toLower()).pixmap(150, 150));
    };
    connect(list, &QListWidget::currentRowChanged, &dialog, update);
    connect(list, &QListWidget::itemDoubleClicked, &dialog, &QDialog::accept);
    update();
    auto* left = new QVBoxLayout;
    left->addWidget(new QLabel(tr("Standard viewports:")));
    left->addWidget(list);
    row->addLayout(left);
    auto* right = new QVBoxLayout;
    right->addWidget(new QLabel(tr("Preview")));
    right->addWidget(preview);
    right->addStretch();
    row->addLayout(right);
    layout->addLayout(row);
    auto* note = new QLabel(tr("Each window keeps its own zoom; click a window to make it active."));
    note->setWordWrap(true);
    layout->addWidget(note);
    auto* box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(box, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(box);
    if (dialog.exec() == QDialog::Accepted && list->currentItem())
        setViewportConfig(list->currentItem()->data(Qt::UserRole).toString());
    m_commandLine->focusInput();
}

// VPORTS: 1, 2V, 2H, 3L, 3R, 3A, 3B, 3V, 3H, 4 (como o "Viewport Configuration" do Model).
bool MainWindow::setViewportConfig(const QString& config)
{
    // Também como o -VPORTS: "2" (vertical), "2 H", "3" (direita), "3 L", "SI"/"SINGLE".
    QString c = config.trimmed().toUpper();
    c.remove(QLatin1Char(' '));
    if (c == QLatin1String("SI") || c == QLatin1String("S"))
        c = QStringLiteral("1");
    else if (c == QLatin1String("2"))
        c = QStringLiteral("2V");
    else if (c == QLatin1String("3"))
        c = QStringLiteral("3R");
    else if (c.size() > 2 && (c.startsWith(QLatin1Char('2')) || c.startsWith(QLatin1Char('3'))))
        c = c.left(2); // 2HORIZONTAL, 3LEFT...
    // Português: Esquerda, Direita, aCima, aBaixo.
    if (c == QLatin1String("3E"))
        c = QStringLiteral("3L");
    else if (c == QLatin1String("3D"))
        c = QStringLiteral("3R");
    else if (c == QLatin1String("3C"))
        c = QStringLiteral("3A");
    int n = 0;
    if (c == QLatin1String("1") || c == QLatin1String("SINGLE") || c == QLatin1String("UNICA"))
        n = 1;
    else if (c == QLatin1String("2V") || c == QLatin1String("2H"))
        n = 2;
    else if (c == QLatin1String("3L") || c == QLatin1String("3R") || c == QLatin1String("3A") || c == QLatin1String("3B")
             || c == QLatin1String("3V") || c == QLatin1String("3H"))
        n = 3;
    else if (c == QLatin1String("4"))
        n = 4;
    if (n == 0)
        return false;
    if (m_doc->currentSpace() != 0 && !m_quietVports) {
        m_commandLine->print(tr("Split screen works in the Model. In a layout, use MVIEW to make viewports."));
        return true;
    }
    // Tira as janelas da arrumação antiga (as que sobram são apagadas).
    auto* layout = static_cast<QVBoxLayout*>(m_viewArea->layout());
    for (DrawingView* v : m_views)
        v->setParent(m_viewArea);
    while (QLayoutItem* item = layout->takeAt(0)) {
        if (QWidget* w = item->widget(); w && !qobject_cast<DrawingView*>(w))
            w->deleteLater();
        delete item;
    }
    while (int(m_views.size()) > n) {
        DrawingView* v = m_views.back();
        m_views.pop_back();
        if (v == m_view)
            m_view = m_mainView;
        v->deleteLater();
    }
    while (int(m_views.size()) < n) {
        auto* v = new DrawingView(m_doc, m_tools, m_viewArea);
        v->copySettingsFrom(*m_mainView);
        connectView(v);
        m_views.push_back(v);
    }
    auto split = [](Qt::Orientation o, std::initializer_list<QWidget*> widgets) {
        auto* sp = new QSplitter(o);
        sp->setChildrenCollapsible(false);
        sp->setHandleWidth(4);
        for (QWidget* w : widgets)
            sp->addWidget(w);
        return sp;
    };
    QWidget* root = m_views[0];
    auto& v = m_views;
    if (n == 2)
        root = split(c == QLatin1String("2V") ? Qt::Horizontal : Qt::Vertical, {v[0], v[1]});
    else if (n == 3) {
        if (c == QLatin1String("3V"))
            root = split(Qt::Horizontal, {v[0], v[1], v[2]});
        else if (c == QLatin1String("3H"))
            root = split(Qt::Vertical, {v[0], v[1], v[2]});
        else if (c == QLatin1String("3L")) // grande à esquerda
            root = split(Qt::Horizontal, {v[0], split(Qt::Vertical, {v[1], v[2]})});
        else if (c == QLatin1String("3R")) // grande à direita
            root = split(Qt::Horizontal, {split(Qt::Vertical, {v[1], v[2]}), v[0]});
        else if (c == QLatin1String("3A")) // grande em cima
            root = split(Qt::Vertical, {v[0], split(Qt::Horizontal, {v[1], v[2]})});
        else // 3B: grande embaixo
            root = split(Qt::Vertical, {split(Qt::Horizontal, {v[1], v[2]}), v[0]});
    } else if (n == 4)
        root = split(Qt::Vertical, {split(Qt::Horizontal, {v[0], v[1]}), split(Qt::Horizontal, {v[2], v[3]})});
    layout->addWidget(root);
    // Divide o espaço igualmente.
    for (QSplitter* sp : m_viewArea->findChildren<QSplitter*>()) {
        QList<int> sizes;
        for (int i = 0; i < sp->count(); ++i)
            sizes << 1000;
        sp->setSizes(sizes);
    }
    for (DrawingView* view : m_views) {
        view->show();
        view->setActiveFrame(n > 1 && view == m_view);
    }
    m_vportsConfig = c;
    if (!m_quietVports)
        m_commandLine->print(n == 1 ? tr("One window.") : tr("Screen split in %1 windows. Click a window to make it active.").arg(n));
    return true;
}

bool MainWindow::statusItemShown(const QString& key) const
{
    return QSettings().value(QStringLiteral("statusBar/") + key, true).toBool();
}

void MainWindow::applyStatusItems()
{
    for (const StatusItem& item : m_statusItems)
        if (!item.contextual)
            item.widget->setVisible(statusItemShown(item.key));
    refreshViewportScale();
}

void MainWindow::setCompactStatus(bool compact)
{
    // Ícones pequenos no lugar dos nomes (o nome fica na dica).
    static const char* icons[] = {"st_grid", "st_snap", "st_ortho", "st_osnap", "st_lwt", "st_polar", "st_iso", "st_dyn", "st_cycle"};
    for (size_t i = 0; i < m_statusToggles.size() && i < 9; ++i) {
        QToolButton* b = m_statusToggles[i];
        // O ícone fica na ação: ao ligar/desligar, o botão relê a ação e não perde o ícone.
        if (QAction* act = b->defaultAction())
            act->setIcon(Icons::get(QString::fromLatin1(icons[i])));
        b->setIcon(Icons::get(QString::fromLatin1(icons[i])));
        b->setIconSize(QSize(18, 18));
        b->setToolButtonStyle(compact ? Qt::ToolButtonIconOnly : Qt::ToolButtonTextOnly);
    }
}

// LIST: informações de cada objeto selecionado, numa janela de texto (como no CAD).
void MainWindow::listSelection()
{
    const QLocale loc;
    auto n = [&](double v, int d = 3) { return loc.toString(v, 'f', d); };
    auto pt = [&](const WorldPoint& p, double z = 0.0) {
        return tr("E=%1  N=%2  Z=%3").arg(n(p.x), n(p.y), n(z));
    };
    auto deg = [&](double rad) { double d = rad * 180.0 / kPi; while (d < 0) d += 360; while (d >= 360) d -= 360; return n(d, 4) + QStringLiteral("°"); };
    QStringList out;
    int count = 0;
    for (quint64 id : m_doc->selection()) {
        const EntityPtr e = m_doc->entity(id);
        if (!e)
            continue;
        ++count;
        out << QStringLiteral("──────────────────────────────────────────");
        out << tr("%1      Layer: \"%2\"").arg(e->typeName().toUpper(), e->props.layer);
        out << tr("    Space: %1").arg(e->space == 0 ? tr("Model space") : tr("Paper space (%1)").arg(m_doc->layoutDef(e->space) ? m_doc->layoutDef(e->space)->name : QString()));
        out << tr("    Color: %1    Linetype: %2    Lineweight: %3").arg(e->props.color.displayName(), e->props.linetype, lineweightName(e->props.lineweight));
        out << tr("    Handle = %1").arg(QString::number(id, 16).toUpper());
        if (auto* l = dynamic_cast<const LineEntity*>(e.get())) {
            const double dx = l->end.x - l->start.x, dy = l->end.y - l->start.y, dz = l->endZ - l->elevation;
            out << tr("    from point: %1").arg(pt(l->start, l->elevation));
            out << tr("      to point: %1").arg(pt(l->end, l->endZ));
            out << tr("    Length = %1,  Angle in XY plane = %2").arg(n(std::sqrt(dx * dx + dy * dy + dz * dz)), deg(std::atan2(dy, dx)));
            out << tr("    Delta E = %1,  Delta N = %2,  Delta Z = %3").arg(n(dx), n(dy), n(dz));
        } else if (auto* c = dynamic_cast<const CircleEntity*>(e.get())) {
            out << tr("    center point: %1").arg(pt(c->center, c->elevation));
            out << tr("    radius %1").arg(n(c->radius));
            out << tr("    circumference %1").arg(n(2 * kPi * c->radius));
            out << tr("    area %1").arg(n(kPi * c->radius * c->radius));
        } else if (auto* a = dynamic_cast<const ArcEntity*>(e.get())) {
            out << tr("    center point: %1").arg(pt(a->center, a->elevation));
            out << tr("    radius %1").arg(n(a->radius));
            out << tr("    start angle %1").arg(deg(a->startAngle));
            out << tr("      end angle %1").arg(deg(a->startAngle + a->sweep));
            out << tr("    length %1").arg(n(a->radius * a->sweep));
            out << tr("    total angle %1").arg(n(a->sweep * 180 / kPi, 4) + QStringLiteral("°"));
        } else if (auto* pl = dynamic_cast<const PolylineEntity*>(e.get())) {
            out << (pl->closed ? tr("    Closed") : tr("    Open"));
            out << tr("    Constant width    0.000");
            out << tr("    elevation %1").arg(n(pl->elevation));
            if (pl->closed)
                out << tr("    area %1").arg(n(pl->area()));
            out << tr("    %1 %2").arg(pl->closed ? tr("perimeter") : tr("length"), n(pl->length()));
            for (size_t i = 0; i < pl->points.size(); ++i)
                out << tr("    at point %1  %2").arg(int(i) + 1).arg(pt(pl->points[i], pl->elevation));
        } else if (auto* p = dynamic_cast<const PointEntity*>(e.get())) {
            out << tr("    at point %1").arg(pt(p->position, p->elevation));
        } else if (auto* t = dynamic_cast<const TextEntity*>(e.get())) {
            out << tr("    Text: %1").arg(t->text);
            out << tr("    start point: %1").arg(pt(t->position, t->elevation));
            out << tr("    height %1    rotation angle %2").arg(n(t->height), deg(t->angle));
        } else if (auto* b = dynamic_cast<const BlockReference*>(e.get())) {
            out << tr("    Block Name: \"%1\"").arg(b->block ? b->block->name : QString());
            out << tr("    at point: %1").arg(pt(b->position, b->elevation));
            out << tr("    X scale factor: %1    Y scale factor: %2").arg(n(b->scaleX, 4), n(b->scaleY, 4));
            out << tr("    rotation angle: %1").arg(deg(b->rotation));
        } else if (auto* h = dynamic_cast<const HatchEntity*>(e.get())) {
            out << tr("    Pattern: %1    scale %2    angle %3").arg(h->pattern, n(h->patternScale, 4), deg(h->patternAngle));
            out << tr("    Boundaries: %1").arg(int(h->loops.size()));
            out << tr("    area %1").arg(n(h->area()));
        }
    }
    if (!count) {
        m_commandLine->print(tr("Nothing selected."));
        return;
    }
    out << QStringLiteral("──────────────────────────────────────────");
    m_commandLine->print(tr("LIST: %n object(s). See the text window.", nullptr, count));
    auto* dialog = new QDialog(this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowTitle(tr("Text Window - LIST"));
    auto* layout = new QVBoxLayout(dialog);
    auto* text = new QPlainTextEdit(dialog);
    text->setReadOnly(true);
    QFont f(QStringLiteral("Cascadia Mono"));
    f.setStyleHint(QFont::Monospace);
    f.setPointSizeF(10);
    text->setFont(f);
    text->setPlainText(out.join(QLatin1Char('\n')));
    layout->addWidget(text);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, dialog);
    QPushButton* copy = buttons->addButton(tr("Copy"), QDialogButtonBox::ActionRole);
    connect(copy, &QPushButton::clicked, dialog, [text] { QGuiApplication::clipboard()->setText(text->toPlainText()); });
    connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::close);
    layout->addWidget(buttons);
    dialog->resize(640, 460);
    dialog->show();
}

// ---------------------------------------------------------------- abas de arquivos e Start

void MainWindow::createFileTabs(QWidget* canvas)
{
    auto* central = new QWidget(this);
    auto* col = new QVBoxLayout(central);
    col->setContentsMargins(0, 0, 0, 0);
    col->setSpacing(0);

    auto* bar = new QWidget(central);
    bar->setObjectName(QStringLiteral("FileTabsBar"));
    bar->setAttribute(Qt::WA_StyledBackground, true);
    Theme::setStyleSheet(bar, QStringLiteral(
        "#FileTabsBar { background: #0a0f1a; border-bottom: 1px solid #00843d; }"
        "QTabBar#FileTabs::tab { background: #1a2438; color: #cbd5e1; padding: 5px 14px; margin-right: 2px;"
        "  border-top-left-radius: 5px; border-top-right-radius: 5px; min-width: 60px; }"
        "QTabBar#FileTabs::tab:selected { background: #00843d; color: white; }"
        "QTabBar#FileTabs::tab:hover:!selected { background: #22304a; }"
        "QToolButton#FileTabNew { color: #cbd5e1; font-size: 14pt; font-weight: 600; border: none; padding: 0 10px; }"
        "QToolButton#FileTabNew:hover { color: white; background: #22304a; border-radius: 4px; }"));
    auto* row = new QHBoxLayout(bar);
    row->setContentsMargins(6, 4, 6, 0);
    row->setSpacing(4);
    m_fileTabs = new QTabBar(bar);
    m_fileTabs->setObjectName(QStringLiteral("FileTabs"));
    m_fileTabs->setTabsClosable(true);
    m_fileTabs->setMovable(false);
    m_fileTabs->setExpanding(false);
    m_fileTabs->setDrawBase(false);
    m_fileTabs->setElideMode(Qt::ElideMiddle);
    m_fileTabs->setFocusPolicy(Qt::NoFocus);
    row->addWidget(m_fileTabs);
    auto* plus = new QToolButton(bar);
    plus->setObjectName(QStringLiteral("FileTabNew"));
    plus->setText(QStringLiteral("+"));
    plus->setToolTip(tr("New drawing (Ctrl+N)"));
    plus->setFocusPolicy(Qt::NoFocus);
    connect(plus, &QToolButton::clicked, this, [this] { newDrawing(); });
    row->addWidget(plus);
    row->addStretch();
    col->addWidget(bar);

    m_centerStack = new QStackedWidget(central);
    m_startPage = new StartPage(m_centerStack);
    m_centerStack->addWidget(m_startPage);
    m_centerStack->addWidget(canvas);
    col->addWidget(m_centerStack, 1);
    setCentralWidget(central);

    connect(m_startPage, &StartPage::newRequested, this, [this] { newDrawing(); });
    connect(m_startPage, &StartPage::openRequested, this, [this] { openDrawing(); });
    connect(m_startPage, &StartPage::helpRequested, this, [this] {
        showDrawing();
        runCommand(QStringLiteral("HELP"));
    });
    connect(m_startPage, &StartPage::newFromTemplateRequested, this, [this] {
        // Modelo: um DXF qualquer vira um desenho novo, ainda sem nome.
        const QString path = QFileDialog::getOpenFileName(this, tr("New from a template"), lastFolder(),
                                                          tr("DXF drawing (*.dxf)"));
        if (path.isEmpty())
            return;
        DxfDrawing drawing;
        QString error;
        if (!readDxfFile(path, drawing, &error)) {
            QMessageBox::warning(this, QStringLiteral("InfoModel 3D"),
                                 tr("Could not open %1:\n%2").arg(QFileInfo(path).fileName(), error));
            return;
        }
        fillModelerFromAcad(path, drawing);
        addDocTab();
        m_doc->load(std::move(drawing.tables), drawing.entities, drawing.ltscale);
        m_doc->undoStack()->setClean();
        m_view->zoomExtents();
        updateTitle();
        m_commandLine->print(tr("New drawing from the template %1.").arg(QFileInfo(path).fileName()));
    });
    connect(m_startPage, &StartPage::openRecentRequested, this, [this](const QString& path) {
        if (!QFileInfo::exists(path)) {
            QMessageBox::warning(this, QStringLiteral("InfoModel 3D"), tr("File not found:\n%1").arg(QDir::toNativeSeparators(path)));
            return;
        }
        openDrawing(path);
    });

    m_docTabs.push_back(DocTab{std::make_unique<Document>(), QString(), tr("Drawing1.dxf"), {}});
    loadBlank(*m_doc);
    connect(m_fileTabs, &QTabBar::currentChanged, this, [this](int index) {
        if (m_updatingFileTabs || index < 0)
            return;
        if (index == 0) {
            showStart();
        } else {
            activateDoc(index - 1);
            showDrawing();
        }
    });
    connect(m_fileTabs, &QTabBar::tabCloseRequested, this, [this](int index) {
        if (index > 0)
            closeDocTab(index - 1);
    });
    m_centerStack->setCurrentWidget(canvas);
    QTimer::singleShot(0, this, [this] { refreshFileTabs(); });
}

bool MainWindow::startShown() const
{
    return m_centerStack && m_centerStack->currentWidget() == m_startPage;
}

QString MainWindow::currentDocName() const
{
    if (!m_filePath.isEmpty())
        return QFileInfo(m_filePath).fileName();
    if (m_currentDoc >= 0 && m_currentDoc < int(m_docTabs.size()) && !m_docTabs[size_t(m_currentDoc)].untitled.isEmpty())
        return m_docTabs[size_t(m_currentDoc)].untitled;
    return tr("Drawing1.dxf");
}

bool MainWindow::currentDocIsBlank() const
{
    return m_filePath.isEmpty() && m_doc->entities().empty() && m_doc->drawingUndoStack()->count() == 0;
}

void MainWindow::refreshFileTabs()
{
    if (!m_fileTabs)
        return;
    m_updatingFileTabs = true;
    while (m_fileTabs->count() < int(m_docTabs.size()) + 1)
        m_fileTabs->addTab(QString());
    while (m_fileTabs->count() > int(m_docTabs.size()) + 1)
        m_fileTabs->removeTab(m_fileTabs->count() - 1);
    m_fileTabs->setTabText(0, tr("Start"));
    m_fileTabs->setTabToolTip(0, tr("Start: open, new and recent drawings"));
    if (QWidget* b = m_fileTabs->tabButton(0, QTabBar::RightSide))
        b->hide();
    for (int i = 0; i < int(m_docTabs.size()); ++i) {
        const bool current = i == m_currentDoc;
        const QString path = current ? m_filePath : m_docTabs[size_t(i)].path;
        const QString name = !path.isEmpty() ? QFileInfo(path).fileName() : m_docTabs[size_t(i)].untitled;
        const Document* d = current ? m_doc : m_docTabs[size_t(i)].store.get();
        const bool modified = d && !const_cast<Document*>(d)->drawingUndoStack()->isClean();
        m_fileTabs->setTabText(i + 1, name + (modified ? QStringLiteral("*") : QString()));
        m_fileTabs->setTabToolTip(i + 1, path.isEmpty() ? name : QDir::toNativeSeparators(path));
    }
    m_fileTabs->setCurrentIndex(startShown() ? 0 : m_currentDoc + 1);
    m_updatingFileTabs = false;
}

void MainWindow::showStart()
{
    if (m_tools->isActive())
        m_tools->cancel();
    saveThumbnail();
    if (m_centerStack->currentWidget() != m_startPage) {
        // Tela Start limpa, como no CAD: o painel Propriedades volta ao sair dela.
        m_propsBeforeStart = m_propertiesDock->isVisible();
        m_propertiesDock->hide();
    }
    // Faixa de ferramentas apagada (indisponível) e barra de status escondida, como no CAD.
    m_ribbon->setEnabled(false);
    if (!m_ribbon->graphicsEffect()) {
        auto* fade = new QGraphicsOpacityEffect(m_ribbon);
        fade->setOpacity(0.4);
        m_ribbon->setGraphicsEffect(fade);
    }
    statusBar()->hide();
    m_centerStack->setCurrentWidget(m_startPage);
    updateTitle();
}

void MainWindow::showDrawing()
{
    if (m_centerStack->currentWidget() != m_canvas) {
        m_centerStack->setCurrentWidget(m_canvas);
        m_ribbon->setEnabled(true);
        m_ribbon->setGraphicsEffect(nullptr);
        statusBar()->show();
        if (m_propsBeforeStart)
            m_propertiesDock->show();
        updateTitle();
    }
}

void MainWindow::saveThumbnail()
{
    if (m_filePath.isEmpty() || startShown() || !m_view->isVisible())
        return;
    const QImage img = m_view->grabFramebuffer();
    if (!img.isNull())
        img.scaled(440, 280, Qt::KeepAspectRatio, Qt::SmoothTransformation).save(StartPage::thumbnailPath(m_filePath));
}

void MainWindow::activateDoc(int index)
{
    if (index < 0 || index >= int(m_docTabs.size()) || index == m_currentDoc)
        return;
    if (m_tools->isActive())
        m_tools->cancel();
    if (m_textEditor && m_textEditor->isOpen())
        m_textEditor->commit();
    saveThumbnail();
    // Sai da viewport e guarda a vista e o arquivo da aba atual.
    m_doc->setActiveViewport(0);
    DocTab& cur = m_docTabs[size_t(m_currentDoc)];
    cur.view = m_mainView->viewMemo();
    cur.path = m_filePath;
    // Cada desenho guarda a sua divisão de tela e as vistas de cada janela (como no AutoCAD).
    cur.vports = m_vportsConfig;
    cur.otherViews.clear();
    for (DrawingView* v : m_views)
        if (v != m_mainView)
            cur.otherViews.push_back(v->viewMemo());
    DocTab& next = m_docTabs[size_t(index)];
    disconnect(m_doc->drawingUndoStack(), &QUndoStack::cleanChanged, this, &MainWindow::updateTitle);
    // Troca: o conteúdo atual vai para a caixa da aba que sai; o da nova entra.
    m_doc->swapContents(*next.store);
    std::swap(cur.store, next.store);
    connect(m_doc->drawingUndoStack(), &QUndoStack::cleanChanged, this, &MainWindow::updateTitle);
    m_currentDoc = index;
    m_filePath = next.path;
    m_selectedLayouts.clear();
    if (next.vports != m_vportsConfig) {
        m_quietVports = true;
        setViewportConfig(next.vports);
        m_quietVports = false;
    }
    m_view = m_mainView;
    m_mainView->restoreViewMemo(next.view);
    size_t k = 0;
    for (DrawingView* v : m_views) {
        if (v == m_mainView)
            continue;
        if (k < next.otherViews.size())
            v->restoreViewMemo(next.otherViews[k++]);
        else
            v->zoomExtents();
        v->setActiveFrame(false);
    }
    if (m_views.size() > 1)
        m_mainView->setActiveFrame(true);
    refreshLayoutTabs();
    refreshViewportScale();
    updateTitle();
}

int MainWindow::addDocTab()
{
    QString name;
    for (;;) {
        name = tr("Drawing%1.dxf").arg(++m_untitledCount);
        bool used = false;
        for (const DocTab& t : m_docTabs)
            used = used || t.untitled == name;
        if (!used)
            break;
    }
    m_docTabs.push_back(DocTab{std::make_unique<Document>(), QString(), name, {}});
    activateDoc(int(m_docTabs.size()) - 1);
    showDrawing();
    m_view->zoomHome();
    refreshFileTabs();
    return m_currentDoc;
}

bool MainWindow::closeDocTab(int index)
{
    if (index < 0 || index >= int(m_docTabs.size()))
        return false;
    activateDoc(index);
    if (!maybeSave())
        return false;
    saveThumbnail();
    if (m_docTabs.size() == 1) {
        // Última aba: fica um desenho novo vazio, e mostra a tela Start.
        loadBlank(*m_doc);
        m_doc->drawingUndoStack()->clear();
        m_filePath.clear();
        m_docTabs[0].untitled = tr("Drawing1.dxf");
        m_untitledCount = 1;
        m_view->zoomHome();
        showStart();
        return true;
    }
    const int other = index > 0 ? index - 1 : 1;
    activateDoc(other);
    m_docTabs.erase(m_docTabs.begin() + index);
    if (m_currentDoc > index)
        --m_currentDoc;
    refreshFileTabs();
    updateTitle();
    return true;
}

void MainWindow::unitsDialog()
{
    DrawingUnits u = m_doc->units();
    if (!editDrawingUnits(u, this))
        return;
    m_doc->setUnits(u, tr("Units"));
    m_commandLine->print(tr("Units: %1, %2; angles %3%4.")
                             .arg(units::lengthTypeName(u.lunits), units::formatLength(0.0, u), units::angleTypeName(u.aunits),
                                  u.clockwise ? tr(", clockwise") : QString()));
}

void MainWindow::updateUnitsButton()
{
    if (!m_unitsButton)
        return;
    const DrawingUnits& u = m_doc->units();
    static const char* abbr[] = {"", "in", "ft", "mi", "mm", "cm", "m", "km"};
    const QString unit = u.insunits >= 1 && u.insunits <= 7 ? QString::fromLatin1(abbr[u.insunits]) + QLatin1Char(' ') : QString();
    QString text = u.lunits == 2 ? unit + units::formatLength(0.0, u) : units::lengthTypeName(u.lunits);
    if (m_unitsButton->text() != text)
        m_unitsButton->setText(text);
}

// GEOGRAPHICLOCATION: o desenho já está em coordenadas reais (N/E); basta dizer o
// sistema (datum e fuso). Depois o mapa de fundo (GEOMAP) aparece no lugar certo.
void MainWindow::geographicLocation()
{
    geo::CoordSystem cs;
    if (!geo::CoordSystem::fromKey(m_doc->coordSystem(), cs)) {
        m_commandLine->print(tr("The drawing has no coordinate system yet. Choose the datum and the UTM zone of the drawing."));
        coordSystemDialog();
        if (!geo::CoordSystem::fromKey(m_doc->coordSystem(), cs))
            return;
    }
    const Box b = m_view->visibleBox();
    if (b.valid()) {
        double lat = 0, lon = 0;
        geo::toGeographic(cs, {(b.minX + b.maxX) / 2, (b.minY + b.maxY) / 2}, lat, lon);
        m_commandLine->print(tr("Geographic location: %1. Center of the view: %2, %3")
                                 .arg(cs.name(), geo::formatDms(lat, true, 1), geo::formatDms(lon, false, 1)));
    }
    if (!m_doc->geoMap()) {
        m_doc->setGeoMap(1, tr("Map"));
        m_commandLine->print(tr("Online map on (GEOMAP Road). Type GEOMAP OFF to hide it."));
    }
}

void MainWindow::geoMap(const QString& option)
{
    const QString o = option.trimmed();
    if (o.isEmpty())
        return;
    int mode = -1;
    if (o.startsWith(QLatin1Char('R')) || o == QLatin1String("RUAS") || o == QLatin1String("ESTRADAS"))
        mode = 1;
    else if (o.startsWith(QLatin1String("OF")) || o.startsWith(QLatin1String("DESL")) || o == QLatin1String("D"))
        mode = 0;
    else if (o.startsWith(QLatin1Char('A')) || o.startsWith(QLatin1Char('H')) || o.startsWith(QLatin1String("SAT"))) {
        m_commandLine->print(tr("Aerial and hybrid maps are not available yet; showing the road map (OpenStreetMap)."));
        mode = 1;
    }
    if (mode < 0) {
        m_commandLine->print(tr("Invalid option. Type Road or Off."));
        return;
    }
    geo::CoordSystem cs;
    if (mode == 1 && !geo::CoordSystem::fromKey(m_doc->coordSystem(), cs)) {
        geographicLocation(); // primeiro o sistema de coordenadas
        return;
    }
    m_doc->setGeoMap(mode, tr("Map"));
    m_view->update();
    m_commandLine->print(mode ? tr("Map: Road (OpenStreetMap). The tiles are downloaded from the internet as you move.")
                              : tr("Map: Off."));
}
