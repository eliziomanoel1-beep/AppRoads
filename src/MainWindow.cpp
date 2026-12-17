#include "MainWindow.h"

#include "CommandLine.h"
#include "Document.h"
#include "DrawingView.h"
#include "ToolManager.h"

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QFile>
#include <QKeySequence>
#include <QLabel>
#include <QLocale>
#include <QMenuBar>
#include <QMessageBox>
#include <QProcess>
#include <QRegularExpression>
#include <QSettings>
#include <QStatusBar>
#include <QTextStream>
#include <QToolButton>
#include <QUndoStack>
#include <QVBoxLayout>

// User interface texts are written in English (the default language, like
// AutoCAD). The Portuguese translation lives in translations/approads_pt_BR.ts.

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

MainWindow::MainWindow(QWidget* parent)
    : QMainWindow(parent)
{
    setWindowTitle(QStringLiteral("AppRoads"));

    m_doc = new Document(this);
    m_tools = new ToolManager(m_doc, this);
    m_view = new DrawingView(m_doc, m_tools, this);
    m_commandLine = new CommandLine(this);

    auto* central = new QWidget(this);
    auto* layout = new QVBoxLayout(central);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(m_view, 1);
    layout->addWidget(m_commandLine);
    setCentralWidget(central);

    createActions();
    createMenus();
    createStatusBar();

    connect(m_view, &DrawingView::cursorMoved, this, &MainWindow::updateCursorLabel);
    connect(m_view, &DrawingView::viewChanged, this, &MainWindow::updateScaleLabel);
    connect(m_view, &DrawingView::enterRequested, this, [this] { runCommand(QString()); });
    connect(m_commandLine, &CommandLine::commandEntered, this, &MainWindow::runCommand);
    connect(m_commandLine, &CommandLine::escapePressed, this, &MainWindow::onEscape);
    connect(m_commandLine, &CommandLine::undoPressed, this, &MainWindow::undo);
    connect(m_commandLine, &CommandLine::redoPressed, this, &MainWindow::redo);
    connect(m_commandLine, &CommandLine::deletePressed, this, [this] {
        if (!m_tools->isActive() && !m_doc->selection().empty())
            runCommand(QStringLiteral("ERASE"));
    });
    connect(m_tools, &ToolManager::message, m_commandLine, &CommandLine::print);
    connect(m_doc, &Document::selectionChanged, this, &MainWindow::updateSelectionLabel);

    m_commandLine->print(tr("AppRoads %1 — type HELP to list the commands.").arg(QApplication::applicationVersion()));
    m_commandLine->focusInput();
}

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
        connect(action, &QAction::toggled, m_view, setter);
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

    m_gridLabelsAction = new QAction(tr("N/E coordinates on grid"), this);
    m_gridLabelsAction->setCheckable(true);
    m_gridLabelsAction->setChecked(m_view->gridLabelsVisible());
    connect(m_gridLabelsAction, &QAction::toggled, m_view, &DrawingView::setGridLabelsVisible);
}

void MainWindow::createMenus()
{
    QMenu* fileMenu = menuBar()->addMenu(tr("&File"));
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
    viewMenu->addSeparator();
    viewMenu->addAction(m_gridAction);
    viewMenu->addAction(m_gridLabelsAction);

    QMenu* drawMenu = menuBar()->addMenu(tr("&Draw"));
    const std::pair<QString, QString> drawItems[] = {
        {tr("Point (PO)"), QStringLiteral("POINT")},
        {tr("Line (L)"), QStringLiteral("LINE")},
        {tr("Polyline (PL)"), QStringLiteral("PLINE")},
        {tr("Rectangle (REC)"), QStringLiteral("RECTANG")},
        {tr("Polygon (POL)"), QStringLiteral("POLYGON")},
        {tr("Arc, 3 points (A)"), QStringLiteral("ARC")},
        {tr("Circle (C)"), QStringLiteral("CIRCLE")},
        {tr("Text (T)"), QStringLiteral("TEXT")},
    };
    for (const auto& [label, command] : drawItems)
        drawMenu->addAction(label, this, [this, command] { runFromMenu(command); });

    QMenu* modifyMenu = menuBar()->addMenu(tr("&Modify"));
    const std::pair<QString, QString> modifyItems[] = {
        {tr("Move (M)"), QStringLiteral("MOVE")},
        {tr("Copy (CO)"), QStringLiteral("COPY")},
        {tr("Rotate (RO)"), QStringLiteral("ROTATE")},
        {tr("Mirror (MI)"), QStringLiteral("MIRROR")},
        {tr("Scale (SC)"), QStringLiteral("SCALE")},
        {tr("Erase (E / Delete)"), QStringLiteral("ERASE")},
    };
    for (const auto& [label, command] : modifyItems)
        modifyMenu->addAction(label, this, [this, command] { runFromMenu(command); });

    QMenu* toolsMenu = menuBar()->addMenu(tr("&Tools"));
    toolsMenu->addAction(tr("Distance (DI)"), this, [this] { runFromMenu(QStringLiteral("DIST")); });
    toolsMenu->addSeparator();
    toolsMenu->addAction(m_osnapAction);
    toolsMenu->addAction(m_orthoAction);
    toolsMenu->addAction(m_snapAction);
    toolsMenu->addSeparator();

    // Language: English is the default; Portuguese is optional.
    QMenu* languageMenu = toolsMenu->addMenu(tr("Language / Idioma"));
    auto* languageGroup = new QActionGroup(this);
    const QString current = QSettings().value(QStringLiteral("language"), QStringLiteral("en")).toString();
    const std::pair<QString, QString> languages[] = {
        {QStringLiteral("English"), QStringLiteral("en")},
        {QStringLiteral("Português (Brasil)"), QStringLiteral("pt_BR")},
    };
    for (const auto& [label, code] : languages) {
        QAction* action = languageMenu->addAction(label);
        action->setCheckable(true);
        action->setChecked(code == current);
        languageGroup->addAction(action);
        connect(action, &QAction::triggered, this, [this, code = code] { changeLanguage(code); });
    }

    QMenu* helpMenu = menuBar()->addMenu(tr("&Help"));
    helpMenu->addAction(tr("Commands"), this, &MainWindow::showHelp);
    helpMenu->addAction(tr("About AppRoads"), this, [this] {
        QMessageBox::about(this, tr("About AppRoads"),
                           tr("AppRoads %1\nDesign of highways, streets and infrastructure.")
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
        tr("The new language will be used after AppRoads restarts.\nRestart now?\n\n"
           "O novo idioma será usado depois de reiniciar o AppRoads.\nReiniciar agora?"));
    if (answer == QMessageBox::Yes) {
        QProcess::startDetached(QApplication::applicationFilePath(), {});
        QApplication::quit();
    }
}

void MainWindow::createStatusBar()
{
    m_coordLabel = new QLabel(this);
    m_coordLabel->setMinimumWidth(320);
    m_selectionLabel = new QLabel(this);
    m_scaleLabel = new QLabel(this);

    statusBar()->addWidget(m_coordLabel);
    statusBar()->addWidget(m_selectionLabel);

    // On/off buttons, like the status bar of CAD programs.
    for (QAction* action : {m_gridAction, m_snapAction, m_orthoAction, m_osnapAction}) {
        auto* button = new QToolButton(this);
        button->setDefaultAction(action);
        button->setFocusPolicy(Qt::NoFocus);
        button->setToolButtonStyle(Qt::ToolButtonTextOnly);
        statusBar()->addPermanentWidget(button);
    }
    statusBar()->addPermanentWidget(m_scaleLabel);

    updateCursorLabel(500000.0, 7500000.0);
    updateScaleLabel(m_view->pixelsPerMeter());
    updateSelectionLabel();
}

void MainWindow::updateCursorLabel(double east, double north)
{
    const QLocale locale;
    m_coordLabel->setText(tr("E: %1   N: %2").arg(locale.toString(east, 'f', 3), locale.toString(north, 'f', 3)));
}

void MainWindow::updateScaleLabel(double pixelsPerMeter)
{
    m_scaleLabel->setText(tr("1 pixel = %1 m").arg(QLocale().toString(1.0 / pixelsPerMeter, 'g', 4)));
}

void MainWindow::updateSelectionLabel()
{
    const int n = int(m_doc->selection().size());
    m_selectionLabel->setText(n ? tr("%n object(s) selected", nullptr, n) : QString());
}

void MainWindow::showHelp()
{
    const QStringList lines = {
        tr("DRAW:  POINT (PO)  LINE (L)  PLINE (PL)  RECTANG (REC)  POLYGON (POL)  ARC (A)  CIRCLE (C)  TEXT (T)"),
        tr("MODIFY:  MOVE (M)  COPY (CO)  ROTATE (RO)  MIRROR (MI)  SCALE (SC)  ERASE (E or Delete)"),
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
        runCommand(line);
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
    if (m_tools->isActive())
        m_tools->cancel();
    else
        m_doc->clearSelection();
}

bool MainWindow::runModeCommand(const QString& name, const QString& args)
{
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
    } else if (name == QLatin1String("OSNAP")) {
        toggle(m_osnapAction);
    } else if (name == QLatin1String("SNAP")) {
        bool ok = false;
        const double spacing = QLocale::c().toDouble(args, &ok);
        if (ok && spacing > 0.0) {
            m_view->setSnapSpacing(spacing);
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

    // Empty Enter repeats the last command, as in CAD programs.
    const QString command = text.isEmpty() ? m_lastCommand : text;
    if (command.isEmpty())
        return;
    m_lastCommand = command;
    m_commandLine->print(tr("Command: %1").arg(command));

    const QString name = command.section(QLatin1Char(' '), 0, 0).toUpper();
    const QString args = command.section(QLatin1Char(' '), 1).trimmed();
    const QString argsUpper = args.toUpper();

    if (m_tools->start(name))
        return;
    if (runModeCommand(name, args))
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
    } else if (isOneOf(name, {"UNDO", "U", "DESFAZER"})) {
        undo();
    } else if (isOneOf(name, {"REDO", "REFAZER"})) {
        redo();
    } else if (name == QLatin1String("SCRIPT")) {
        runScript(args);
    } else if (isOneOf(name, {"EXIT", "QUIT", "SAIR"})) {
        close();
    } else {
        m_commandLine->print(tr("Unknown command: %1. Type HELP.").arg(name));
    }
}
