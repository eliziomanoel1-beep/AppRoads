#include "DrawingView.h"
#include "Document.h"
#include "Icons.h"
#include "MainWindow.h"
#include "Theme.h"

#include <QApplication>
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QStandardPaths>
#include <QDirIterator>
#include <QFontDatabase>
#include <QFontInfo>
#include <QIcon>
#include <QPainter>
#include <QSplashScreen>
#include <QPalette>
#include <QStyleFactory>
#include <QCommandLineParser>
#include <QLocale>
#include <QSettings>
#include <QTabWidget>
#include <QTranslator>
#include <QSurfaceFormat>
#include <QTimer>

#include <algorithm>

#include <memory>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shlobj.h>
#endif

namespace {
// Arquivos .im3d no Windows: ícone próprio (índice 1 do .exe) e abrir com dois cliques.
// Só para o usuário atual (HKCU), sem pedir administrador; refeito se o programa mudar de lugar.
void registerIm3dFiles()
{
#ifdef Q_OS_WIN
    const QString exe = QDir::toNativeSeparators(QCoreApplication::applicationFilePath());
    QSettings classes(QStringLiteral("HKEY_CURRENT_USER\\Software\\Classes"), QSettings::NativeFormat);
    const QString progId = QStringLiteral("InfoModel3D.Drawing");
    const QString command = QStringLiteral("\"%1\" \"%2\"").arg(exe, QStringLiteral("%1"));
    if (classes.value(QStringLiteral(".im3d/Default")).toString() == progId
        && classes.value(progId + QStringLiteral("/shell/open/command/Default")).toString() == command)
        return;
    classes.setValue(QStringLiteral(".im3d/Default"), progId);
    classes.setValue(progId + QStringLiteral("/Default"), QStringLiteral("InfoModel 3D Drawing"));
    classes.setValue(progId + QStringLiteral("/DefaultIcon/Default"), QStringLiteral("\"%1\",1").arg(exe));
    classes.setValue(progId + QStringLiteral("/shell/open/command/Default"), command);
    classes.sync();
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
#endif
}
} // namespace

namespace {

// Tema escuro moderno: superfícies em camadas, cantos arredondados, um só azul de destaque.
void applyDarkTheme(QApplication& app)
{
    app.setStyle(QStyleFactory::create(QStringLiteral("Fusion")));
    // Fontes da identidade visual (licença OFL): Inter na interface, Space Grotesk nos
    // títulos e JetBrains Mono na linha de comando e nas coordenadas.
    for (const char* f : {"Inter-opsz-wght.ttf", "SpaceGrotesk-wght.ttf", "JetBrainsMono-wght.ttf"})
        QFontDatabase::addApplicationFont(QStringLiteral(":/brand/fonts/") + QLatin1String(f));
    QFont font(QStringLiteral("Inter"));
    if (!QFontInfo(font).exactMatch())
        font = QFont(QStringLiteral("Segoe UI"));
    font.setPointSizeF(9.0);
    app.setFont(font);

    Theme::setAppStyle(QStringLiteral(R"(
        QMainWindow { background: #0a0f1a; }
        QMenuBar { background: #0a0f1a; padding: 2px 4px; }
        QMenuBar::item { padding: 4px 10px; border-radius: 6px; }
        QMenuBar::item:selected { background: #1a2438; }
        QMenu { background: #1a2438; border: 1px solid #26324a; border-radius: 8px; padding: 5px; }
        QMenu::item { padding: 6px 26px 6px 12px; border-radius: 5px; }
        QMenu::item:checked { background: #173a2b; color: white; border-left: 3px solid #2bc46a; }
        QMenu::item:selected { background: #00843d; color: white; }
        QMenu::separator { height: 1px; background: #26324a; margin: 4px 8px; }
        QMenu::icon { padding-left: 6px; }
        QToolTip { background: #1a2438; color: #e6edf7; border: 1px solid #26324a; border-radius: 6px; padding: 5px 8px; }

        QTabWidget#Ribbon::pane { border: none; background: #131b2b; border-top: 1px solid #26324a; }
        QTabWidget#Ribbon > QTabBar { background: #0a0f1a; }
        QTabWidget#Ribbon > QTabBar::tab { background: transparent; color: #9aa8bd; padding: 7px 18px 6px 18px;
                                           border: none; border-bottom: 2px solid transparent; margin: 0 1px; }
        QTabWidget#Ribbon > QTabBar::tab:selected { color: #ffffff; border-bottom: 2px solid #2bc46a; font-weight: 600; }
        QTabWidget#Ribbon > QTabBar::tab:hover:!selected { color: #e6edf7; border-bottom: 2px solid #33415e; }
        QWidget#RibbonPage { background: #131b2b; }
        QFrame#RibbonPanel { background: #131b2c; border: 1px solid #26324a; border-radius: 8px; }
        QFrame#RibbonPopup { background: #131b2b; border: 1px solid #33415e; border-radius: 8px; }
        QLabel#RibbonPanelTitle { color: #9aa8bd; background: transparent; padding: 1px 2px 2px 2px; font-size: 8pt; }
        QToolButton#RibbonPanelTitle { color: #9aa8bd; background: transparent; border: none; border-radius: 4px; padding: 0px 2px 1px 2px; font-size: 8pt; }
        QToolButton#RibbonPanelTitle:hover { color: #e6edf7; background: #1a2438; }
        QToolButton#RibbonLarge, QToolButton#RibbonSmall { color: #e6edf7; padding: 3px 4px; border: 1px solid transparent; border-radius: 6px; }
        QToolButton#RibbonLarge:hover, QToolButton#RibbonSmall:hover { background: #1a2438; border-color: #33415e; }
        QToolButton#RibbonLarge:pressed, QToolButton#RibbonSmall:pressed { background: #00843d; }
        QToolButton#RibbonSmall:checked { background: #00843d; border-color: #2bc46a; }
        QToolButton::menu-button { border: none; border-left: 1px solid #33415e; width: 12px; border-top-right-radius: 6px; border-bottom-right-radius: 6px; }
        QToolButton::menu-button:hover { background: #22304a; }
        QToolBar#RibbonBar { border: none; padding: 0px; spacing: 0px; background: #0a0f1a; }

        QComboBox, QDoubleSpinBox, QSpinBox, QLineEdit { background: #0d1320; border: 1px solid #26324a; border-radius: 5px;
                                                          padding: 2px 6px; min-height: 18px; selection-background-color: #2bc46a; }
        QComboBox:hover, QDoubleSpinBox:hover, QSpinBox:hover, QLineEdit:hover { border-color: #33415e; }
        QComboBox:focus, QDoubleSpinBox:focus, QSpinBox:focus, QLineEdit:focus { border-color: #2bc46a; }
        QComboBox::drop-down { border: none; width: 18px; }
        QAbstractSpinBox { padding-right: 18px; }
        QAbstractSpinBox::up-button, QAbstractSpinBox::down-button { subcontrol-origin: border; width: 16px; background: #1a2438;
                                                                     border-left: 1px solid #26324a; }
        QAbstractSpinBox::up-button { subcontrol-position: top right; border-top-right-radius: 5px; border-bottom: 1px solid #26324a; }
        QAbstractSpinBox::down-button { subcontrol-position: bottom right; border-bottom-right-radius: 5px; }
        QAbstractSpinBox::up-button:hover, QAbstractSpinBox::down-button:hover { background: #22304a; }
        QAbstractSpinBox::up-button:pressed, QAbstractSpinBox::down-button:pressed { background: #00843d; }
        QAbstractSpinBox::up-arrow { image: url(:/brand/arrow-up.png); width: 9px; height: 6px; }
        QAbstractSpinBox::down-arrow { image: url(:/brand/arrow-down.png); width: 9px; height: 6px; }
        QAbstractSpinBox::up-arrow:disabled, QAbstractSpinBox::up-arrow:off { image: url(:/brand/arrow-up-off.png); }
        QAbstractSpinBox::down-arrow:disabled, QAbstractSpinBox::down-arrow:off { image: url(:/brand/arrow-down-off.png); }
        QComboBox QAbstractItemView { background: #1a2438; border: 1px solid #26324a; selection-background-color: #00843d; outline: 0; }
        QPushButton { background: #1a2438; border: 1px solid #26324a; border-radius: 6px; padding: 5px 14px; }
        QPushButton:hover { background: #22304a; }
        QPushButton:pressed { background: #00843d; }
        QPushButton:default { border-color: #2bc46a; }
        QCheckBox::indicator { width: 15px; height: 15px; }

        QWidget#CommandGrip { background: qlineargradient(x1:0, y1:0, x2:1, y2:0, stop:0 #33415e, stop:0.3 #33415e, stop:0.31 transparent, stop:0.69 transparent, stop:0.7 #33415e, stop:1 #33415e); margin: 2px 2px; }
        QWidget#CommandLine { background: rgba(19, 27, 43, 235); border: 1px solid #26324a; border-radius: 10px; }
        QPlainTextEdit#CommandHistory { background: transparent; border: none; color: #9aa8bd; }
        QWidget#CommandLine QLineEdit#CommandInput { background: #0d1320; border: 1px solid #00843d; border-radius: 6px; color: white; padding: 2px 6px; selection-background-color: #2bc46a; }
        QWidget#CommandLine QLineEdit#CommandInput:focus { border: 1px solid #3b82f6; background: #0d1320; }
        QListWidget#CommandSuggest { background: #1a2438; border: 1px solid #2bc46a; border-radius: 8px; color: #e6edf7; padding: 3px; outline: none; }
        QListWidget#CommandSuggest::item { padding: 3px 6px; border-radius: 5px; }
        QListWidget#CommandSuggest::item:selected, QListWidget#CommandSuggest::item:hover { background: #00843d; color: white; }
        QWidget#CommandLine QLabel { color: #e6edf7; }
        QWidget#CommandLine QLineEdit#CommandInput, QPlainTextEdit#CommandHistory, QListWidget#CommandSuggest, QLabel#CoordLabel {
            font-family: "JetBrains Mono", "Consolas"; }

        QStatusBar { background: #0a0f1a; border-top: 1px solid #131b2b; }
        QStatusBar::item { border: none; }
        QToolButton#StatusToggle { color: #9aa8bd; padding: 3px 9px; border-radius: 10px; margin: 1px; }
        QToolButton#StatusToggle:hover { background: #1a2438; color: #e6edf7; }
        QToolButton#StatusToggle:checked { color: white; background: #00843d; }
        QTabBar#ModelTabs::tab { background: #1a2438; color: #9aa8bd; padding: 3px 12px; margin-right: 3px; border-radius: 6px; }
        QTabBar#ModelTabs::tab:hover { background: #1a2438; }
        QTabBar#ModelTabs::tab:selected { background: #2bc46a; color: white; }
        QTabBar#ModelTabs::tab:disabled { color: #64748b; }
        QTabBar#ModelTabs[modelActive="true"]::tab:selected { background: #1a2438; color: #9aa8bd; }
        QToolButton#ModelTab { background: #1a2438; color: #9aa8bd; padding: 3px 12px; border-radius: 6px; border: none; margin-right: 3px; }
        QToolButton#ModelTab:hover { background: #1a2438; }
        QToolButton#ModelTab:checked { background: #2bc46a; color: white; }

        QDockWidget { titlebar-close-icon: none; }
        QDockWidget::title { background: #0a0f1a; padding: 6px 8px; }
        QLabel#PropertiesHeader { font-weight: 600; padding: 6px 8px; background: #131b2b; border-radius: 6px; }
        QTreeWidget, QTreeView, QListWidget, QTableWidget { background: #131b2b; alternate-background-color: #162034;
                                                            border: 1px solid #26324a; border-radius: 6px; }
        QTreeWidget::item:selected, QListWidget::item:selected, QTableWidget::item:selected { background: #00843d; }
        QTreeWidget QLineEdit, QTreeWidget QComboBox { background: #0d1320; }
        QHeaderView::section { background: #0a0f1a; color: #9aa8bd; padding: 4px 6px; border: none; border-right: 1px solid #26324a; }

        QScrollBar:vertical { background: transparent; width: 10px; margin: 2px; }
        QScrollBar:horizontal { background: transparent; height: 10px; margin: 2px; }
        QScrollBar::handle { background: #26324a; border-radius: 3px; min-height: 24px; min-width: 24px; }
        QScrollBar::handle:hover { background: #33415e; }
        QScrollBar::add-line, QScrollBar::sub-line { width: 0; height: 0; }
        QScrollBar::add-page, QScrollBar::sub-page { background: transparent; }
        QSplitter::handle { background: #0a0f1a; }
        QDialog { background: #131b2b; }
        QGroupBox { border: 1px solid #26324a; border-radius: 8px; margin-top: 14px; padding-top: 6px; }
        QGroupBox::title { subcontrol-origin: margin; left: 10px; padding: 0 4px; color: #9aa8bd; }
    )"));
}

} // namespace

namespace {

// Move uma pasta inteira (ou o que der, arquivo por arquivo) para o nome novo.
void moveFolder(const QString& from, const QString& to)
{
    if (!QFileInfo::exists(from) || from == to)
        return;
    QDir().mkpath(QFileInfo(to).absolutePath());
    if (!QFileInfo::exists(to) && QDir().rename(from, to))
        return;
    QDirIterator it(from, QDir::Files | QDir::Hidden | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString file = it.next();
        const QString target = to + file.mid(from.size());
        QDir().mkpath(QFileInfo(target).absolutePath());
        if (!QFileInfo::exists(target))
            QFile::rename(file, target);
    }
    QDir(from).removeRecursively();
}

// Do nome antigo "AppRoads" para "InfoModel 3D": configurações (registro) e pastas de dados.
// Roda uma vez; depois não sobra nada com o nome antigo.
void migrateOldName()
{
    QSettings fresh;
    QSettings old(QStringLiteral("AppRoads"), QStringLiteral("AppRoads"));
    const QStringList keys = old.allKeys();
    if (!keys.isEmpty()) {
        if (fresh.allKeys().isEmpty())
            for (const QString& k : keys)
                fresh.setValue(k, old.value(k));
        fresh.sync();
        QSettings(QStringLiteral("HKEY_CURRENT_USER\\Software"), QSettings::NativeFormat).remove(QStringLiteral("AppRoads"));
    }
    for (const auto type : {QStandardPaths::AppDataLocation, QStandardPaths::AppLocalDataLocation, QStandardPaths::CacheLocation}) {
        const QString now = QStandardPaths::writableLocation(type);
        if (now.isEmpty())
            continue;
        // .../InfoModel 3D/InfoModel 3D[/cache] -> .../AppRoads/AppRoads[/cache]
        QString before = now;
        before.replace(QStringLiteral("InfoModel 3D/InfoModel 3D"), QStringLiteral("AppRoads/AppRoads"));
        if (before == now)
            continue;
        moveFolder(before, now);
        const QString oldRoot = before.left(before.indexOf(QStringLiteral("AppRoads/AppRoads")) + QStringLiteral("AppRoads").size());
        if (QDir(oldRoot).isEmpty())
            QDir().rmdir(oldRoot);
        else if (QDir(oldRoot + QStringLiteral("/AppRoads")).isEmpty()) {
            QDir().rmdir(oldRoot + QStringLiteral("/AppRoads"));
            QDir().rmdir(oldRoot);
        }
    }
    // Pasta reserva antiga na pasta do usuário (quando o Windows não deu a de dados).
    moveFolder(QDir::homePath() + QStringLiteral("/AppRoads"), QDir::homePath() + QStringLiteral("/InfoModel 3D"));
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
    // Configurações e pastas de dados com o nome do programa (antes era "AppRoads").
    QApplication::setApplicationName(QStringLiteral("InfoModel 3D"));
    QApplication::setApplicationDisplayName(QStringLiteral("InfoModel 3D"));
    QApplication::setApplicationVersion(QStringLiteral("0.3.0"));
    QApplication::setOrganizationName(QStringLiteral("InfoModel 3D"));
    migrateOldName();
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
    // Teste: APPROADS_ICON_SHEET=arquivo.png|nome1,nome2,... desenha esses ícones numa folha e sai.
    if (const QString sheet = qEnvironmentVariable("APPROADS_ICON_SHEET"); !sheet.isEmpty()) {
        const QStringList names = sheet.section(QLatin1Char('|'), 1).split(QLatin1Char(','), Qt::SkipEmptyParts);
        QPixmap out(int(names.size()) * 72, 72);
        out.fill(QColor(0x1a, 0x24, 0x38));
        QPainter p(&out);
        for (int i = 0; i < names.size(); ++i)
            p.drawPixmap(i * 72 + 4, 4, Icons::get(names[i]).pixmap(64, 64));
        p.end();
        out.save(sheet.section(QLatin1Char('|'), 0, 0));
        return 0;
    }

    // Idioma: inglês é o padrão (como o AutoCAD); português é opcional
    // (menu Tools > Language). A escolha fica salva nas configurações.
    QTranslator translator;
    const QString language = parser.isSet(QStringLiteral("lang"))
                                 ? parser.value(QStringLiteral("lang"))
                                 : QSettings().value(QStringLiteral("language"), QStringLiteral("en")).toString();
    // Números como no CAD, nos dois idiomas: ponto decimal e sem separador de milhar (7456123.456).
    QLocale numbers(QLocale::English, QLocale::UnitedStates);
    numbers.setNumberOptions(QLocale::OmitGroupSeparator);
    QLocale::setDefault(numbers);
    QTranslator qtTranslator; // textos das janelas do Qt (cor, arquivo...)
    if (language == QLatin1String("pt_BR")) {
        if (translator.load(QStringLiteral(":/i18n/approads_pt_BR.qm")))
            QApplication::installTranslator(&translator);
        if (qtTranslator.load(QStringLiteral(":/i18n/qtbase_pt_BR.qm")))
            QApplication::installTranslator(&qtTranslator);
    }

    QApplication::setWindowIcon(QIcon(QStringLiteral(":/brand/icone-256.png")));

    // Tela de abertura (não aparece nos testes automáticos).
    const bool automated = parser.isSet(QStringLiteral("screenshot")) || parser.isSet(QStringLiteral("script"));
    std::unique_ptr<QSplashScreen> splash;
    if (!automated) {
        QPixmap art(QStringLiteral(":/brand/splash-1440x840.png"));
        art.setDevicePixelRatio(2.0);
        {
            QPainter p(&art);
            p.setRenderHint(QPainter::Antialiasing);
            QFont version(QStringLiteral("Inter"));
            version.setPixelSize(13);
            p.setFont(version);
            p.setPen(QColor(0x9a, 0xa8, 0xbd));
            p.drawText(QPointF(44, 136), QObject::tr("Version %1").arg(QApplication::applicationVersion()));
            QFont mono(QStringLiteral("JetBrains Mono"));
            mono.setPixelSize(12);
            p.setFont(mono);
            p.drawText(QPointF(44, 340), QObject::tr("Loading..."));
            p.fillRect(QRectF(44, 348, 300, 4), QColor(0x1a, 0x24, 0x38));
            p.fillRect(QRectF(44, 348, 210, 4), QColor(0x2b, 0xc4, 0x6a));
        }
        splash = std::make_unique<QSplashScreen>(art);
        splash->show();
        app.processEvents();
    }

    MainWindow window;
    window.resize(1280, 800);
    if (const QByteArray w = qgetenv("APPROADS_SHOT_WIDTH"); !w.isEmpty())
        window.resize(w.toInt(), 800); // teste de tela larga
    if (parser.isSet(QStringLiteral("screenshot")))
        window.setAttribute(Qt::WA_ShowWithoutActivating); // teste automático: não rouba o foco
    window.show();
    if (splash)
        QTimer::singleShot(700, splash.get(), [&] { splash->finish(&window); });
    if (!parser.isSet(QStringLiteral("script")) && !parser.isSet(QStringLiteral("screenshot")))
        registerIm3dFiles();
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
                // APPROADS_SHOT_DELAY=ms: espera mais (ex.: tiles do mapa chegando da internet).
                const int delay = std::max(500, qEnvironmentVariableIntValue("APPROADS_SHOT_DELAY"));
                QTimer::singleShot(delay, &window, [&] {
                    // Teste: APPROADS_SHOT_TAB=nome mostra essa aba da faixa na imagem.
                    if (const QString tab = qEnvironmentVariable("APPROADS_SHOT_TAB"); !tab.isEmpty())
                        for (QTabWidget* t : window.findChildren<QTabWidget*>())
                            for (int i = 0; i < t->count(); ++i)
                                if (t->isTabVisible(i) && t->tabText(i).compare(tab, Qt::CaseInsensitive) == 0)
                                    t->setCurrentIndex(i);
                    const QString file = parser.value(QStringLiteral("screenshot"));
                    window.grab().save(file);
                    // Object Viewer aberto pelo script: imagem "-objview".
                    for (QWidget* w : QApplication::topLevelWidgets())
                        if (w->isVisible() && w->objectName() == QLatin1String("ObjectViewerDialog")) {
                            QString f = file;
                            f.insert(f.lastIndexOf(QLatin1Char('.')), QStringLiteral("-objview"));
                            w->grab().save(f);
                        }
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
