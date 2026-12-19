#include "DrawingView.h"
#include "Document.h"
#include "MainWindow.h"

#include <QApplication>
#include <QFontInfo>
#include <QPalette>
#include <QStyleFactory>
#include <QCommandLineParser>
#include <QLocale>
#include <QSettings>
#include <QTranslator>
#include <QSurfaceFormat>
#include <QTimer>

namespace {

// Tema escuro moderno: superfícies em camadas, cantos arredondados, um só azul de destaque.
void applyDarkTheme(QApplication& app)
{
    app.setStyle(QStyleFactory::create(QStringLiteral("Fusion")));
    QFont font(QStringLiteral("Segoe UI Variable Text"));
    if (!QFontInfo(font).exactMatch())
        font = QFont(QStringLiteral("Segoe UI"));
    font.setPointSizeF(9.0);
    app.setFont(font);

    QPalette p;
    const QColor window(35, 40, 47), base(28, 32, 38), text(226, 231, 238), disabled(112, 120, 132);
    p.setColor(QPalette::Window, window);
    p.setColor(QPalette::WindowText, text);
    p.setColor(QPalette::Base, base);
    p.setColor(QPalette::AlternateBase, QColor(33, 38, 45));
    p.setColor(QPalette::ToolTipBase, QColor(24, 28, 33));
    p.setColor(QPalette::ToolTipText, text);
    p.setColor(QPalette::Text, text);
    p.setColor(QPalette::Button, QColor(47, 54, 63));
    p.setColor(QPalette::ButtonText, text);
    p.setColor(QPalette::BrightText, Qt::white);
    p.setColor(QPalette::Highlight, QColor(59, 130, 246));
    p.setColor(QPalette::HighlightedText, Qt::white);
    p.setColor(QPalette::PlaceholderText, QColor(130, 138, 150));
    p.setColor(QPalette::Link, QColor(96, 165, 250));
    p.setColor(QPalette::Mid, QColor(58, 66, 77));
    p.setColor(QPalette::Dark, QColor(22, 25, 30));
    for (auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText})
        p.setColor(QPalette::Disabled, role, disabled);
    app.setPalette(p);

    app.setStyleSheet(QStringLiteral(R"(
        QMainWindow { background: #1b1f24; }
        QMenuBar { background: #1b1f24; padding: 2px 4px; }
        QMenuBar::item { padding: 4px 10px; border-radius: 6px; }
        QMenuBar::item:selected { background: #2c333c; }
        QMenu { background: #252a31; border: 1px solid #39414c; border-radius: 8px; padding: 5px; }
        QMenu::item { padding: 6px 26px 6px 12px; border-radius: 5px; }
        QMenu::item:selected { background: #2f5e9e; color: white; }
        QMenu::separator { height: 1px; background: #39414c; margin: 4px 8px; }
        QMenu::icon { padding-left: 6px; }
        QToolTip { background: #181c21; color: #e2e7ee; border: 1px solid #39414c; border-radius: 6px; padding: 5px 8px; }

        QTabWidget#Ribbon::pane { border: none; background: #23282f; border-top: 1px solid #2e353e; }
        QTabWidget#Ribbon > QTabBar { background: #1b1f24; }
        QTabWidget#Ribbon > QTabBar::tab { background: transparent; color: #a9b3c1; padding: 7px 18px 6px 18px;
                                           border: none; border-bottom: 2px solid transparent; margin: 0 1px; }
        QTabWidget#Ribbon > QTabBar::tab:selected { color: #ffffff; border-bottom: 2px solid #3b82f6; font-weight: 600; }
        QTabWidget#Ribbon > QTabBar::tab:hover:!selected { color: #e6ebf2; border-bottom: 2px solid #3a434e; }
        QWidget#RibbonPage { background: #23282f; }
        QFrame#RibbonPanel { background: #2a3038; border: 1px solid #333a44; border-radius: 8px; }
        QFrame#RibbonPopup { background: #2a3038; border: 1px solid #434c58; border-radius: 8px; }
        QLabel#RibbonPanelTitle { color: #8c97a6; background: transparent; padding: 1px 2px 2px 2px; font-size: 8pt; }
        QToolButton#RibbonLarge, QToolButton#RibbonSmall { color: #e3e8ef; padding: 3px 4px; border: 1px solid transparent; border-radius: 6px; }
        QToolButton#RibbonLarge:hover, QToolButton#RibbonSmall:hover { background: #353d48; border-color: #414a56; }
        QToolButton#RibbonLarge:pressed, QToolButton#RibbonSmall:pressed { background: #2f5e9e; }
        QToolButton#RibbonSmall:checked { background: #2f5e9e; border-color: #3b82f6; }
        QToolButton::menu-button { border: none; border-left: 1px solid #414a56; width: 12px; border-top-right-radius: 6px; border-bottom-right-radius: 6px; }
        QToolButton::menu-button:hover { background: #3d4652; }
        QToolBar#RibbonBar { border: none; padding: 0px; spacing: 0px; background: #1b1f24; }

        QComboBox, QDoubleSpinBox, QSpinBox, QLineEdit { background: #1c2026; border: 1px solid #3a424d; border-radius: 5px;
                                                          padding: 2px 6px; min-height: 18px; selection-background-color: #3b82f6; }
        QComboBox:hover, QDoubleSpinBox:hover, QSpinBox:hover, QLineEdit:hover { border-color: #4b5563; }
        QComboBox:focus, QDoubleSpinBox:focus, QSpinBox:focus, QLineEdit:focus { border-color: #3b82f6; }
        QComboBox::drop-down { border: none; width: 18px; }
        QComboBox QAbstractItemView { background: #252a31; border: 1px solid #39414c; selection-background-color: #2f5e9e; outline: 0; }
        QPushButton { background: #2f363f; border: 1px solid #3f4752; border-radius: 6px; padding: 5px 14px; }
        QPushButton:hover { background: #38404a; }
        QPushButton:pressed { background: #2f5e9e; }
        QPushButton:default { border-color: #3b82f6; }
        QCheckBox::indicator { width: 15px; height: 15px; }

        QWidget#CommandGrip { background: qlineargradient(x1:0, y1:0, x2:1, y2:0, stop:0 #56606e, stop:0.3 #56606e, stop:0.31 transparent, stop:0.69 transparent, stop:0.7 #56606e, stop:1 #56606e); margin: 2px 2px; }
        QWidget#CommandLine { background: rgba(27, 31, 36, 232); border: 1px solid #3f4752; border-radius: 10px; }
        QPlainTextEdit#CommandHistory { background: transparent; border: none; color: #b9c2ce; }
        QWidget#CommandLine QLineEdit#CommandInput { background: #10284a; border: 1px solid #2f6fd6; border-radius: 6px; color: white; padding: 2px 6px; selection-background-color: #3b82f6; }
        QWidget#CommandLine QLineEdit#CommandInput:focus { border: 1px solid #60a5fa; background: #12305a; }
        QListWidget#CommandSuggest { background: #1f242b; border: 1px solid #3b82f6; border-radius: 8px; color: #e2e8f0; padding: 3px; outline: none; }
        QListWidget#CommandSuggest::item { padding: 3px 6px; border-radius: 5px; }
        QListWidget#CommandSuggest::item:selected, QListWidget#CommandSuggest::item:hover { background: #2b4f86; color: white; }
        QWidget#CommandLine QLabel { color: #e8edf3; }

        QStatusBar { background: #1b1f24; border-top: 1px solid #2a3038; }
        QStatusBar::item { border: none; }
        QToolButton#StatusToggle { color: #8f99a7; padding: 3px 9px; border-radius: 10px; margin: 1px; }
        QToolButton#StatusToggle:hover { background: #2c333c; color: #dfe5ec; }
        QToolButton#StatusToggle:checked { color: white; background: #2f5e9e; }
        QTabBar#ModelTabs::tab { background: #262b32; color: #b3bcc8; padding: 3px 12px; margin-right: 3px; border-radius: 6px; }
        QTabBar#ModelTabs::tab:hover { background: #2f363f; }
        QTabBar#ModelTabs::tab:selected { background: #3b82f6; color: white; }
        QTabBar#ModelTabs::tab:disabled { color: #6b7380; }
        QTabBar#ModelTabs[modelActive="true"]::tab:selected { background: #262b32; color: #b3bcc8; }
        QToolButton#ModelTab { background: #262b32; color: #b3bcc8; padding: 3px 12px; border-radius: 6px; border: none; margin-right: 3px; }
        QToolButton#ModelTab:hover { background: #2f363f; }
        QToolButton#ModelTab:checked { background: #3b82f6; color: white; }

        QDockWidget { titlebar-close-icon: none; }
        QDockWidget::title { background: #1f2329; padding: 6px 8px; }
        QLabel#PropertiesHeader { font-weight: 600; padding: 6px 8px; background: #2a3038; border-radius: 6px; }
        QTreeWidget, QTreeView, QListWidget, QTableWidget { background: #23282f; alternate-background-color: #272c34;
                                                            border: 1px solid #333a44; border-radius: 6px; }
        QTreeWidget::item:selected, QListWidget::item:selected, QTableWidget::item:selected { background: #2f5e9e; }
        QTreeWidget QLineEdit, QTreeWidget QComboBox { background: #1c2026; }
        QHeaderView::section { background: #1f2329; color: #b3bcc8; padding: 4px 6px; border: none; border-right: 1px solid #2e353e; }

        QScrollBar:vertical { background: transparent; width: 10px; margin: 2px; }
        QScrollBar:horizontal { background: transparent; height: 10px; margin: 2px; }
        QScrollBar::handle { background: #3f4752; border-radius: 3px; min-height: 24px; min-width: 24px; }
        QScrollBar::handle:hover { background: #56606e; }
        QScrollBar::add-line, QScrollBar::sub-line { width: 0; height: 0; }
        QScrollBar::add-page, QScrollBar::sub-page { background: transparent; }
        QSplitter::handle { background: #1b1f24; }
        QDialog { background: #23282f; }
        QGroupBox { border: 1px solid #333a44; border-radius: 8px; margin-top: 14px; padding-top: 6px; }
        QGroupBox::title { subcontrol-origin: margin; left: 10px; padding: 0 4px; color: #aab4c1; }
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
    QApplication::setApplicationDisplayName(QStringLiteral("InfoModel 3D")); // nome que aparece (as configurações continuam em "AppRoads")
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
    if (const QByteArray w = qgetenv("APPROADS_SHOT_WIDTH"); !w.isEmpty())
        window.resize(w.toInt(), 800); // teste de tela larga
    if (parser.isSet(QStringLiteral("screenshot")))
        window.setAttribute(Qt::WA_ShowWithoutActivating); // teste automático: não rouba o foco
    window.show();
    if (!parser.positionalArguments().isEmpty())
        window.openDrawing(parser.positionalArguments().constFirst());
    else if (!parser.isSet(QStringLiteral("script")))
        window.showStartPage(); // como o CAD: abre na tela Start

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
