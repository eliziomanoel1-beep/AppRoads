#include "DrawingView.h"
#include "MainWindow.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QLocale>
#include <QSettings>
#include <QTranslator>
#include <QSurfaceFormat>
#include <QTimer>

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
    QApplication::setApplicationVersion(QStringLiteral("0.2.0"));
    QApplication::setOrganizationName(QStringLiteral("AppRoads"));

    // Idioma: inglês é o padrão (como o AutoCAD); português é opcional
    // (menu Tools > Language). A escolha fica salva nas configurações.
    QTranslator translator;
    const QString language = QSettings().value(QStringLiteral("language"), QStringLiteral("en")).toString();
    if (language == QLatin1String("pt_BR")) {
        QLocale::setDefault(QLocale(QLocale::Portuguese, QLocale::Brazil));
        if (translator.load(QStringLiteral(":/i18n/approads_pt_BR.qm")))
            QApplication::installTranslator(&translator);
    } else {
        QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
    }

    // Opções para testes automáticos:
    //   --script arquivo.txt      roda os comandos do arquivo ao abrir
    //   --screenshot imagem.png   salva a janela em imagem e fecha
    QCommandLineParser parser;
    parser.addOption({QStringLiteral("script"), QStringLiteral("Script de comandos."), QStringLiteral("arquivo")});
    parser.addOption({QStringLiteral("screenshot"), QStringLiteral("Salva a janela e fecha."), QStringLiteral("imagem")});
    parser.process(app);

    MainWindow window;
    window.resize(1280, 800);
    window.show();

    if (parser.isSet(QStringLiteral("script")) || parser.isSet(QStringLiteral("screenshot"))) {
        QTimer::singleShot(500, &window, [&] {
            if (parser.isSet(QStringLiteral("script")))
                window.runScript(parser.value(QStringLiteral("script")));
            if (parser.isSet(QStringLiteral("screenshot"))) {
                QTimer::singleShot(500, &window, [&] {
                    window.grab().save(parser.value(QStringLiteral("screenshot")));
                    app.quit();
                });
            }
        });
    }

    return app.exec();
}
