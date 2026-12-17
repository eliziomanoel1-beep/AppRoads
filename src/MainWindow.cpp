#include "MainWindow.h"

#include "CommandLine.h"
#include "Document.h"
#include "DrawingView.h"
#include "ToolManager.h"

#include <QAction>
#include <QApplication>
#include <QFile>
#include <QTextStream>
#include <QKeySequence>
#include <QLabel>
#include <QLocale>
#include <QMenuBar>
#include <QMessageBox>
#include <QRegularExpression>
#include <QStatusBar>
#include <QToolButton>
#include <QUndoStack>
#include <QVBoxLayout>

namespace {

const QLocale kLocale(QLocale::Portuguese, QLocale::Brazil);

// Lê "E,N" ou "E N" (ponto como separador decimal, como nos programas CAD).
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

} // namespace

MainWindow::MainWindow(QWidget* parent)
    : QMainWindow(parent)
{
    setWindowTitle(tr("AppRoads"));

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
            runCommand(QStringLiteral("APAGAR"));
    });
    connect(m_tools, &ToolManager::message, m_commandLine, &CommandLine::print);
    connect(m_doc, &Document::selectionChanged, this, &MainWindow::updateSelectionLabel);

    m_commandLine->print(tr("AppRoads 0.2 — digite AJUDA para ver os comandos."));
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
        action->setToolTip(tr("%1 (%2)").arg(text, key.toString(QKeySequence::NativeText)));
        connect(action, &QAction::toggled, m_view, setter);
        connect(action, &QAction::toggled, this, [this, name](bool checked) {
            m_commandLine->print(checked ? tr("<%1 ligado>").arg(name) : tr("<%1 desligado>").arg(name));
        });
        return action;
    };

    m_gridAction = makeToggle(tr("GRADE"), QKeySequence(Qt::Key_F7), m_view->gridVisible(),
                              &DrawingView::setGridVisible, tr("Grade"));
    m_snapAction = makeToggle(tr("SNAP"), QKeySequence(Qt::Key_F9), m_view->snapEnabled(),
                              &DrawingView::setSnapEnabled, tr("Snap na grade"));
    m_orthoAction = makeToggle(tr("ORTO"), QKeySequence(Qt::Key_F8), m_view->orthoEnabled(),
                               &DrawingView::setOrthoEnabled, tr("Orto"));
    m_osnapAction = makeToggle(tr("OSNAP"), QKeySequence(Qt::Key_F3), m_view->osnapEnabled(),
                               &DrawingView::setOsnapEnabled, tr("Snap de objeto"));

    m_gridLabelsAction = new QAction(tr("Coordenadas N/E na grade"), this);
    m_gridLabelsAction->setCheckable(true);
    m_gridLabelsAction->setChecked(m_view->gridLabelsVisible());
    connect(m_gridLabelsAction, &QAction::toggled, m_view, &DrawingView::setGridLabelsVisible);
}

void MainWindow::createMenus()
{
    QMenu* fileMenu = menuBar()->addMenu(tr("&Arquivo"));
    QAction* quit = fileMenu->addAction(tr("&Sair"), this, &QWidget::close);
    quit->setShortcut(QKeySequence::Quit);

    // Ctrl+Z / Ctrl+Y são tratados pela linha de comando; o texto só mostra o atalho.
    QMenu* editMenu = menuBar()->addMenu(tr("&Editar"));
    editMenu->addAction(tr("Desfazer\tCtrl+Z"), this, &MainWindow::undo);
    editMenu->addAction(tr("Refazer\tCtrl+Y"), this, &MainWindow::redo);
    editMenu->addSeparator();
    editMenu->addAction(tr("Limpar seleção\tEsc"), this, &MainWindow::onEscape);

    QMenu* viewMenu = menuBar()->addMenu(tr("E&xibir"));
    QAction* zoomIn = viewMenu->addAction(tr("Aproximar"), m_view, &DrawingView::zoomIn);
    zoomIn->setShortcut(QKeySequence::ZoomIn);
    QAction* zoomOut = viewMenu->addAction(tr("Afastar"), m_view, &DrawingView::zoomOut);
    zoomOut->setShortcut(QKeySequence::ZoomOut);
    viewMenu->addAction(tr("Zoom em tudo (ZOOM E)"), m_view, &DrawingView::zoomExtents);
    viewMenu->addAction(tr("Vista inicial"), m_view, &DrawingView::zoomHome);
    viewMenu->addSeparator();
    viewMenu->addAction(m_gridAction);
    viewMenu->addAction(m_gridLabelsAction);

    QMenu* drawMenu = menuBar()->addMenu(tr("&Desenho"));
    const std::pair<QString, QString> drawItems[] = {
        {tr("Ponto (PO)"), QStringLiteral("PONTO")},
        {tr("Linha (L)"), QStringLiteral("LINHA")},
        {tr("Polilinha (PL)"), QStringLiteral("POLILINHA")},
        {tr("Arco por 3 pontos (A)"), QStringLiteral("ARCO")},
        {tr("Círculo (C)"), QStringLiteral("CIRCULO")},
        {tr("Texto (T)"), QStringLiteral("TEXTO")},
    };
    for (const auto& [label, command] : drawItems)
        drawMenu->addAction(label, this, [this, command] { runFromMenu(command); });

    QMenu* modifyMenu = menuBar()->addMenu(tr("&Modificar"));
    const std::pair<QString, QString> modifyItems[] = {
        {tr("Mover (M)"), QStringLiteral("MOVER")},
        {tr("Copiar (CO)"), QStringLiteral("COPIAR")},
        {tr("Girar (RO)"), QStringLiteral("GIRAR")},
        {tr("Apagar (E / Delete)"), QStringLiteral("APAGAR")},
    };
    for (const auto& [label, command] : modifyItems)
        modifyMenu->addAction(label, this, [this, command] { runFromMenu(command); });

    QMenu* toolsMenu = menuBar()->addMenu(tr("&Ferramentas"));
    toolsMenu->addAction(m_osnapAction);
    toolsMenu->addAction(m_orthoAction);
    toolsMenu->addAction(m_snapAction);

    QMenu* helpMenu = menuBar()->addMenu(tr("A&juda"));
    helpMenu->addAction(tr("Comandos"), this, &MainWindow::showHelp);
    helpMenu->addAction(tr("Sobre o AppRoads"), this, [this] {
        QMessageBox::about(this, tr("Sobre o AppRoads"),
                           tr("AppRoads %1\nProjeto de rodovias, ruas e infraestrutura.")
                               .arg(QApplication::applicationVersion()));
    });
}

void MainWindow::createStatusBar()
{
    m_coordLabel = new QLabel(this);
    m_coordLabel->setMinimumWidth(320);
    m_selectionLabel = new QLabel(this);
    m_scaleLabel = new QLabel(this);

    statusBar()->addWidget(m_coordLabel);
    statusBar()->addWidget(m_selectionLabel);

    // Botões liga/desliga, como na barra de status dos programas CAD.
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
    m_coordLabel->setText(tr("E: %1   N: %2")
                              .arg(kLocale.toString(east, 'f', 3))
                              .arg(kLocale.toString(north, 'f', 3)));
}

void MainWindow::updateScaleLabel(double pixelsPerMeter)
{
    const double metersPerPixel = 1.0 / pixelsPerMeter;
    m_scaleLabel->setText(tr("1 pixel = %1 m").arg(kLocale.toString(metersPerPixel, 'g', 4)));
}

void MainWindow::updateSelectionLabel()
{
    const int n = int(m_doc->selection().size());
    m_selectionLabel->setText(n ? tr("%n objeto(s) selecionado(s)", nullptr, n) : QString());
}

void MainWindow::showHelp()
{
    const QStringList lines = {
        tr("DESENHO:  PONTO (PO)  LINHA (L)  POLILINHA (PL)  ARCO (A)  CIRCULO (C)  TEXTO (T)"),
        tr("MODIFICAR:  MOVER (M)  COPIAR (CO)  GIRAR (RO)  APAGAR (E ou Delete)"),
        tr("EDITAR:  DESFAZER (U ou Ctrl+Z)  REFAZER (Ctrl+Y)   Esc = cancelar / limpar seleção"),
        tr("VISTA:  ZOOM E (tudo)  ZOOM +  ZOOM -  ZOOM I (inicial)  IR E,N"),
        tr("MODOS:  GRADE (F7)  ORTO (F8)  SNAP [espaçamento] (F9)  OSNAP (F3)"),
        tr("Pontos: clique na tela ou digite E,N (ex.: 712345.5,7456789.25). Enter ou botão direito = terminar."),
        tr("Mouse: roda = zoom; arrastar com botão do meio = mover a vista; duplo clique no botão do meio = zoom em tudo."),
        tr("Seleção: clique no objeto, ou arraste uma janela (esquerda→direita: só o que estiver dentro;"
           " direita→esquerda: tudo que tocar). Shift + clique tira da seleção."),
    };
    for (const QString& line : lines)
        m_commandLine->print(line);
}

bool MainWindow::runScript(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        m_commandLine->print(tr("Não foi possível abrir o script: %1").arg(path));
        return false;
    }
    QTextStream in(&file);
    in.setEncoding(QStringConverter::Utf8);
    while (!in.atEnd()) {
        const QString line = in.readLine().trimmed();
        if (line.startsWith(QLatin1Char(';')))
            continue; // comentário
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
        m_commandLine->print(tr("Nada para desfazer."));
        return;
    }
    m_commandLine->print(tr("Desfeito: %1").arg(stack->undoText()));
    stack->undo();
}

void MainWindow::redo()
{
    if (m_tools->isActive())
        m_tools->cancel();
    QUndoStack* stack = m_doc->undoStack();
    if (!stack->canRedo()) {
        m_commandLine->print(tr("Nada para refazer."));
        return;
    }
    m_commandLine->print(tr("Refeito: %1").arg(stack->redoText()));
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
        if (a == QLatin1String("LIGA") || a == QLatin1String("ON"))
            action->setChecked(true);
        else if (a == QLatin1String("DESLIGA") || a == QLatin1String("OFF"))
            action->setChecked(false);
        else
            action->setChecked(!action->isChecked());
    };

    if (name == QLatin1String("GRADE") || name == QLatin1String("GRID")) {
        toggle(m_gridAction);
    } else if (name == QLatin1String("ORTO") || name == QLatin1String("ORTHO")) {
        toggle(m_orthoAction);
    } else if (name == QLatin1String("OSNAP")) {
        toggle(m_osnapAction);
    } else if (name == QLatin1String("SNAP")) {
        bool ok = false;
        const double spacing = QLocale::c().toDouble(args, &ok);
        if (ok && spacing > 0.0) {
            m_view->setSnapSpacing(spacing);
            m_snapAction->setChecked(true);
            m_commandLine->print(tr("Espaçamento do snap: %1 m").arg(kLocale.toString(spacing, 'g', 6)));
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
    // Comando em andamento: a entrada vai para ele.
    if (m_tools->isActive()) {
        if (text.isEmpty()) {
            m_tools->enter();
        } else {
            m_commandLine->print(QStringLiteral("> ") + text);
            if (m_tools->input(text))
                return;
            m_tools->cancel(); // era outro comando: cancela o atual e segue abaixo
        }
        if (text.isEmpty() || m_tools->isActive())
            return;
    }

    // Enter vazio repete o último comando, como nos programas CAD.
    const QString command = text.isEmpty() ? m_lastCommand : text;
    if (command.isEmpty())
        return;
    m_lastCommand = command;
    m_commandLine->print(tr("Comando: %1").arg(command));

    const QString name = command.section(QLatin1Char(' '), 0, 0).toUpper();
    const QString args = command.section(QLatin1Char(' '), 1).trimmed();
    const QString argsUpper = args.toUpper();

    if (m_tools->start(name))
        return;
    if (runModeCommand(name, args))
        return;

    if (name == QLatin1String("AJUDA") || name == QLatin1String("?")) {
        showHelp();
    } else if (name == QLatin1String("Z") || name == QLatin1String("ZOOM")) {
        if (args.isEmpty() || argsUpper == QLatin1String("E"))
            m_view->zoomExtents();
        else if (argsUpper == QLatin1String("I"))
            m_view->zoomHome();
        else if (args == QLatin1String("+"))
            m_view->zoomIn();
        else if (args == QLatin1String("-"))
            m_view->zoomOut();
        else
            m_commandLine->print(tr("Opção de ZOOM não reconhecida. Use ZOOM E, ZOOM I, ZOOM + ou ZOOM -."));
    } else if (name == QLatin1String("IR")) {
        double east = 0.0, north = 0.0;
        if (parseCoordinate(args, east, north)) {
            m_view->panTo({east, north});
            m_commandLine->print(tr("Vista centralizada em E %1, N %2.")
                                     .arg(kLocale.toString(east, 'f', 3))
                                     .arg(kLocale.toString(north, 'f', 3)));
        } else {
            m_commandLine->print(tr("Use: IR E,N   (exemplo: IR 712345.5,7456789.25)"));
        }
    } else if (name == QLatin1String("DESFAZER") || name == QLatin1String("U")) {
        undo();
    } else if (name == QLatin1String("REFAZER")) {
        redo();
    } else if (name == QLatin1String("SCRIPT")) {
        runScript(args);
    } else if (name == QLatin1String("SAIR")) {
        close();
    } else {
        m_commandLine->print(tr("Comando desconhecido: %1. Digite AJUDA.").arg(name));
    }
}
