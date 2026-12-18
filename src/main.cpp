#include "DrawingView.h"
#include "Document.h"
#include "MainWindow.h"

#include <QApplication>
#include <QPalette>
#include <QStyleFactory>
#include <QCommandLineParser>
#include <QLocale>
#include <QSettings>
#include <QTranslator>
#include <QSurfaceFormat>
#include <QTimer>

namespace {

// Tema escuro, no estilo dos programas CAD.
void applyDarkTheme(QApplication& app)
{
    app.setStyle(QStyleFactory::create(QStringLiteral("Fusion")));
    QPalette p;
    const QColor window(52, 61, 75), base(40, 47, 58), text(225, 230, 238), disabled(120, 128, 140);
    p.setColor(QPalette::Window, window);
    p.setColor(QPalette::WindowText, text);
    p.setColor(QPalette::Base, base);
    p.setColor(QPalette::AlternateBase, QColor(47, 55, 67));
    p.setColor(QPalette::ToolTipBase, QColor(30, 35, 43));
    p.setColor(QPalette::ToolTipText, text);
    p.setColor(QPalette::Text, text);
    p.setColor(QPalette::Button, QColor(60, 70, 85));
    p.setColor(QPalette::ButtonText, text);
    p.setColor(QPalette::BrightText, Qt::white);
    p.setColor(QPalette::Highlight, QColor(42, 130, 218));
    p.setColor(QPalette::HighlightedText, Qt::white);
    p.setColor(QPalette::PlaceholderText, QColor(150, 158, 170));
    p.setColor(QPalette::Link, QColor(90, 170, 255));
    for (auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText})
        p.setColor(QPalette::Disabled, role, disabled);
    app.setPalette(p);

    app.setStyleSheet(QStringLiteral(R"(
        QMenuBar { background: #2b323d; }
        QMenuBar::item:selected { background: #3d4757; }
        QTabWidget#Ribbon::pane { border: none; background: #3b4453; }
        QTabWidget#Ribbon > QTabBar::tab { background: #2b323d; color: #c9d1dc; padding: 5px 16px; border: none; }
        QTabWidget#Ribbon > QTabBar::tab:selected { background: #3b4453; color: white; border-top: 2px solid #2a82da; }
        QTabWidget#Ribbon > QTabBar::tab:hover { color: white; }
        QWidget#RibbonPage { background: #3b4453; }
        QFrame#RibbonPanel { background: #343c4a; border: 1px solid #2a313c; border-radius: 3px; }
        QWidget#CommandGrip { background: qlineargradient(x1:0, y1:0, x2:1, y2:0, stop:0 #5b6577, stop:0.3 #5b6577, stop:0.31 transparent, stop:0.69 transparent, stop:0.7 #5b6577, stop:1 #5b6577); margin: 2px 2px; }
        QToolBar#RibbonBar { border: none; padding: 0px; spacing: 0px; background: #2b323d; }
        QFrame#RibbonPopup { background: #343c4a; border: 1px solid #5b6577; }
        QLabel#RibbonPanelTitle { color: #aab3c0; background: #2e3542; padding: 1px; font-size: 8pt; }
        QToolButton#RibbonLarge, QToolButton#RibbonSmall { color: #e1e6ee; padding: 2px; border: 1px solid transparent; border-radius: 3px; }
        QToolButton#RibbonLarge:hover, QToolButton#RibbonSmall:hover { background: #4a5568; border-color: #5b6577; }
        QToolButton#RibbonSmall:checked { background: #2a5d8f; }
        QWidget#CommandLine { background: rgba(32, 38, 46, 225); border: 1px solid #56606e; border-radius: 4px; }
        QPlainTextEdit#CommandHistory { background: transparent; border: none; color: #c3cad4; }
        QWidget#CommandLine QLineEdit { background: rgba(20, 24, 30, 200); border: 1px solid #4b5563; border-radius: 2px; color: white; }
        QWidget#CommandLine QLabel { color: #e8edf3; }
        QStatusBar { background: #2b323d; }
        QToolButton#StatusToggle { color: #9aa4b2; padding: 2px 6px; border-radius: 2px; }
        QToolButton#StatusToggle:checked { color: white; background: #2a5d8f; }
        QTabBar#ModelTabs::tab { background: #3b4453; color: #c9d1dc; padding: 3px 12px; margin-right: 2px; }
        QTabBar#ModelTabs::tab:selected { background: #2a82da; color: white; }
        QTabBar#ModelTabs::tab:disabled { color: #727b88; }
        QDockWidget::title { background: #2b323d; padding: 4px; }
        QLabel#PropertiesHeader { font-weight: bold; padding: 4px; background: #2b323d; }
        QTreeWidget { background: #343c4a; alternate-background-color: #3a4352; }
        QTreeWidget QLineEdit, QTreeWidget QComboBox { background: #2a313c; }
        QHeaderView::section { background: #2b323d; color: #c9d1dc; padding: 3px; border: none; border-right: 1px solid #3b4453; }
    )"));
}

} // namespace

int main(int argc, char* argv[])
{
    // O formato OpenGL precisa ser definido antes de criar a QApplication.
    QSurfaceFormat format;
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CoreProfile);
    format.setSamples(4); // suaviza as linhas (antialiasing)
    QSurfaceFormat::setDefaultFormat(format);

    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("AppRoads"));
    QApplication::setApplicationVersion(QStringLiteral("0.3.0"));
    QApplication::setOrganizationName(QStringLiteral("AppRoads"));
    applyDarkTheme(app);

    // Opções para testes automáticos:
    //   --script arquivo.txt      roda os comandos do arquivo ao abrir
    //   --screenshot imagem.png   salva a janela em imagem e fecha
    QCommandLineParser parser;
    parser.addOption({QStringLiteral("script"), QStringLiteral("Script de comandos."), QStringLiteral("arquivo")});
    parser.addOption({QStringLiteral("screenshot"), QStringLiteral("Salva a janela e fecha."), QStringLiteral("imagem")});
    parser.addOption({QStringLiteral("lang"), QStringLiteral("Idioma só desta vez (en ou pt_BR)."), QStringLiteral("codigo")});
    //   --lang pt_BR              idioma só desta vez
    parser.addPositionalArgument(QStringLiteral("arquivo"), QStringLiteral("Desenho DXF para abrir."));
    parser.process(app);

    // Idioma: inglês é o padrão (como o AutoCAD); português é opcional
    // (menu Tools > Language). A escolha fica salva nas configurações.
    QTranslator translator;
    const QString language = parser.isSet(QStringLiteral("lang"))
                                 ? parser.value(QStringLiteral("lang"))
                                 : QSettings().value(QStringLiteral("language"), QStringLiteral("en")).toString();
    if (language == QLatin1String("pt_BR")) {
        QLocale::setDefault(QLocale(QLocale::Portuguese, QLocale::Brazil));
        if (translator.load(QStringLiteral(":/i18n/approads_pt_BR.qm")))
            QApplication::installTranslator(&translator);
    } else {
        QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
    }

    MainWindow window;
    window.resize(1280, 800);
    if (parser.isSet(QStringLiteral("screenshot")))
        window.setAttribute(Qt::WA_ShowWithoutActivating); // teste automático: não rouba o foco
    window.show();
    if (!parser.positionalArguments().isEmpty())
        window.openDrawing(parser.positionalArguments().constFirst());

    if (parser.isSet(QStringLiteral("screenshot"))) {
        // Teste automático: janela modal aberta pelo script (ex.: LA) vira
        // imagem "-dialog" e é fechada para o script continuar.
        auto* dialogTimer = new QTimer(&window);
        QObject::connect(dialogTimer, &QTimer::timeout, &window, [&] {
            if (QWidget* modal = QApplication::activeModalWidget()) {
                QString file = parser.value(QStringLiteral("screenshot"));
                static int dialogCount = 0;
                ++dialogCount;
                file.insert(file.lastIndexOf(QLatin1Char('.')),
                            dialogCount == 1 ? QStringLiteral("-dialog") : QStringLiteral("-dialog%1").arg(dialogCount));
                modal->grab().save(file);
                modal->close();
            }
        });
        dialogTimer->start(1500);
    }

    if (parser.isSet(QStringLiteral("script")) || parser.isSet(QStringLiteral("screenshot"))) {
        QTimer::singleShot(500, &window, [&] {
            if (parser.isSet(QStringLiteral("script")))
                window.runScript(parser.value(QStringLiteral("script")));
            if (parser.isSet(QStringLiteral("screenshot"))) {
                QTimer::singleShot(500, &window, [&] {
                    const QString file = parser.value(QStringLiteral("screenshot"));
                    window.grab().save(file);
                    // A área de desenho (com textos, bússola etc.) em arquivo separado.
                    QString viewFile = file;
                    viewFile.insert(viewFile.lastIndexOf(QLatin1Char('.')), QStringLiteral("-view"));
                    window.view()->grabFramebuffer().save(viewFile);
                    window.document()->undoStack()->setClean(); // teste: fecha sem perguntar
                    app.quit();
                });
            }
        });
    }

    return app.exec();
}
