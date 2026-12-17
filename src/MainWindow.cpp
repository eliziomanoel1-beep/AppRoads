#include "MainWindow.h"

#include "CommandLine.h"
#include "DrawingView.h"

#include <QApplication>
#include <QKeySequence>
#include <QLabel>
#include <QLocale>
#include <QMenuBar>
#include <QMessageBox>
#include <QRegularExpression>
#include <QStatusBar>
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
    east = parts[0].toDouble(&okE);
    north = parts[1].toDouble(&okN);
    return okE && okN;
}

} // namespace

MainWindow::MainWindow(QWidget* parent)
    : QMainWindow(parent)
{
    setWindowTitle(tr("AppRoads"));

    m_view = new DrawingView(this);
    m_commandLine = new CommandLine(this);

    auto* central = new QWidget(this);
    auto* layout = new QVBoxLayout(central);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(m_view, 1);
    layout->addWidget(m_commandLine);
    setCentralWidget(central);

    createMenus();
    createStatusBar();

    connect(m_view, &DrawingView::cursorMoved, this, &MainWindow::updateCursorLabel);
    connect(m_view, &DrawingView::viewChanged, this, &MainWindow::updateScaleLabel);
    connect(m_commandLine, &CommandLine::commandEntered, this, &MainWindow::runCommand);

    m_commandLine->print(tr("AppRoads 0.1 — esqueleto. Digite AJUDA para ver os comandos."));
    m_commandLine->focusInput();
}

void MainWindow::createMenus()
{
    QMenu* fileMenu = menuBar()->addMenu(tr("&Arquivo"));
    QAction* quit = fileMenu->addAction(tr("&Sair"), this, &QWidget::close);
    quit->setShortcut(QKeySequence::Quit);

    QMenu* viewMenu = menuBar()->addMenu(tr("&Exibir"));
    QAction* zoomIn = viewMenu->addAction(tr("Aproximar"), m_view, &DrawingView::zoomIn);
    zoomIn->setShortcut(QKeySequence::ZoomIn);
    QAction* zoomOut = viewMenu->addAction(tr("Afastar"), m_view, &DrawingView::zoomOut);
    zoomOut->setShortcut(QKeySequence::ZoomOut);
    viewMenu->addAction(tr("Vista inicial"), m_view, &DrawingView::zoomHome);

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
    m_scaleLabel = new QLabel(this);

    statusBar()->addWidget(m_coordLabel);
    statusBar()->addPermanentWidget(m_scaleLabel);

    updateCursorLabel(500000.0, 7500000.0);
    updateScaleLabel(m_view->pixelsPerMeter());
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

void MainWindow::showHelp()
{
    m_commandLine->print(tr("Comandos disponíveis:"));
    m_commandLine->print(tr("  ZOOM E (ou Z)  volta à vista inicial"));
    m_commandLine->print(tr("  ZOOM +  /  ZOOM -   aproxima / afasta"));
    m_commandLine->print(tr("  IR E,N         centraliza a vista na coordenada (ex.: IR 712345.5,7456789.25)"));
    m_commandLine->print(tr("  AJUDA          mostra esta lista"));
    m_commandLine->print(tr("  SAIR           fecha o programa"));
    m_commandLine->print(tr("Mouse: roda = zoom; arrastar (botão esquerdo ou do meio) = mover a vista;"
                            " duplo clique no botão do meio = vista inicial."));
}

void MainWindow::runCommand(const QString& text)
{
    const QString name = text.section(QLatin1Char(' '), 0, 0).toUpper();
    const QString args = text.section(QLatin1Char(' '), 1).trimmed();
    const QString argsUpper = args.toUpper();

    if (name == QLatin1String("AJUDA") || name == QLatin1String("?")) {
        showHelp();
    } else if (name == QLatin1String("Z") || name == QLatin1String("ZOOM")) {
        if (args.isEmpty() || argsUpper == QLatin1String("E")) {
            m_view->zoomHome();
        } else if (args == QLatin1String("+")) {
            m_view->zoomIn();
        } else if (args == QLatin1String("-")) {
            m_view->zoomOut();
        } else {
            m_commandLine->print(tr("Opção de ZOOM não reconhecida. Use ZOOM E, ZOOM + ou ZOOM -."));
        }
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
    } else if (name == QLatin1String("SAIR")) {
        close();
    } else {
        m_commandLine->print(tr("Comando desconhecido: %1. Digite AJUDA.").arg(name));
    }
}
