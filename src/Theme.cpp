#include "Theme.h"

#include <QApplication>
#include <QHash>
#include <QPalette>
#include <QRegularExpression>
#include <QSettings>
#include <QWidget>

#include <algorithm>

namespace {

int s_mode = 0;
bool s_loaded = false;
QString s_appCss;

// Par de cada cor do tema escuro no tema claro.
const QHash<QString, QString>& lightMap()
{
    static const QHash<QString, QString> m = {
        {QStringLiteral("#0a0f1a"), QStringLiteral("#dde3eb")}, // fundo mais escuro (barra de menus)
        {QStringLiteral("#0d1320"), QStringLiteral("#ffffff")}, // campos
        {QStringLiteral("#0f2a1f"), QStringLiteral("#dcefe3")},
        {QStringLiteral("#131b2b"), QStringLiteral("#e4e8ee")}, // janelas e faixa (cinza leve, como o CAD claro)
        {QStringLiteral("#131b2c"), QStringLiteral("#f8f9fb")}, // grupos da faixa: um pouco mais claros que o fundo
        {QStringLiteral("#162034"), QStringLiteral("#e8ecf2")},
        {QStringLiteral("#173a2b"), QStringLiteral("#cdebd8")},
        {QStringLiteral("#1a2438"), QStringLiteral("#ffffff")}, // botões e menus
        {QStringLiteral("#22304a"), QStringLiteral("#dbe3ee")}, // passar o mouse
        {QStringLiteral("#26324a"), QStringLiteral("#b9c3d0")}, // bordas
        {QStringLiteral("#33415e"), QStringLiteral("#98a6b9")},
        {QStringLiteral("#e6edf7"), QStringLiteral("#1b2433")}, // texto
        {QStringLiteral("#dfe6ee"), QStringLiteral("#1b2433")},
        {QStringLiteral("#cbd5e1"), QStringLiteral("#334155")},
        {QStringLiteral("#9aa8bd"), QStringLiteral("#3b475a")}, // texto secundário (forte o bastante no claro)
        {QStringLiteral("#6b7a90"), QStringLiteral("#6b7a90")},
        {QStringLiteral("#ffffff"), QStringLiteral("#0f172a")}, // texto branco de destaque
        {QStringLiteral("#2bc46a"), QStringLiteral("#139a4c")}, // verde de destaque (mais fechado no claro)
    };
    return m;
}

void load()
{
    if (s_loaded)
        return;
    s_loaded = true;
    const QString v = QSettings().value(QStringLiteral("options/theme")).toString();
    s_mode = v == QLatin1String("light") ? 2 : v == QLatin1String("lightdark") ? 1 : 0;
}

QPalette palette()
{
    using Theme::color;
    QPalette p;
    const QColor text = color(QColor(0xe6, 0xed, 0xf7));
    const QColor disabled(0x64, 0x74, 0x8b);
    p.setColor(QPalette::Window, color(QColor(0x13, 0x1b, 0x2b)));
    p.setColor(QPalette::WindowText, text);
    p.setColor(QPalette::Base, color(QColor(0x0d, 0x13, 0x20)));
    p.setColor(QPalette::AlternateBase, color(QColor(0x16, 0x20, 0x34)));
    p.setColor(QPalette::ToolTipBase, color(QColor(0x1a, 0x24, 0x38)));
    p.setColor(QPalette::ToolTipText, text);
    p.setColor(QPalette::Text, text);
    p.setColor(QPalette::Button, color(QColor(0x1a, 0x24, 0x38)));
    p.setColor(QPalette::ButtonText, text);
    p.setColor(QPalette::BrightText, Qt::white);
    p.setColor(QPalette::Highlight, QColor(0x00, 0x84, 0x3d));
    p.setColor(QPalette::HighlightedText, Qt::white);
    p.setColor(QPalette::PlaceholderText, disabled);
    p.setColor(QPalette::Link, QColor(0x3b, 0x82, 0xf6));
    p.setColor(QPalette::Mid, color(QColor(0x26, 0x32, 0x4a)));
    p.setColor(QPalette::Dark, color(QColor(0x0a, 0x0f, 0x1a)));
    p.setColor(QPalette::Light, color(QColor(0x33, 0x41, 0x5e)));
    for (auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText})
        p.setColor(QPalette::Disabled, role, disabled);
    return p;
}

const char* kDarkCssProperty = "themeDarkCss";

} // namespace

bool Theme::light()
{
    load();
    return s_mode != 0;
}

int Theme::mode()
{
    load();
    return s_mode;
}

bool Theme::lightDrawing()
{
    load();
    return s_mode == 2;
}

QString Theme::css(const QString& darkCss)
{
    if (!light())
        return darkCss;
    static const QRegularExpression hex(QStringLiteral("#[0-9a-fA-F]{6}\\b"));
    static const QRegularExpression rgba(QStringLiteral("rgba\\((\\d+),\\s*(\\d+),\\s*(\\d+),\\s*(\\d+)\\)"));
    QString out;
    qsizetype last = 0;
    auto it = hex.globalMatch(darkCss);
    while (it.hasNext()) {
        const auto m = it.next();
        out += darkCss.mid(last, m.capturedStart() - last);
        const QString key = m.captured().toLower();
        out += lightMap().value(key, key);
        last = m.capturedEnd();
    }
    out += darkCss.mid(last);
    // rgba(...) das superfícies semitransparentes (ex.: linha de comando).
    QString res;
    last = 0;
    auto it2 = rgba.globalMatch(out);
    while (it2.hasNext()) {
        const auto m = it2.next();
        res += out.mid(last, m.capturedStart() - last);
        const QColor c = Theme::color(QColor(m.captured(1).toInt(), m.captured(2).toInt(), m.captured(3).toInt()));
        res += QStringLiteral("rgba(%1, %2, %3, %4)").arg(c.red()).arg(c.green()).arg(c.blue()).arg(m.captured(4));
        last = m.capturedEnd();
    }
    res += out.mid(last);
    return res;
}

QColor Theme::color(const QColor& dark)
{
    if (!light())
        return dark;
    const QString key = dark.name().toLower();
    if (const auto it = lightMap().constFind(key); it != lightMap().constEnd()) {
        QColor c(*it);
        c.setAlpha(dark.alpha());
        return c;
    }
    return dark;
}

void Theme::setAppStyle(const QString& darkCss)
{
    s_appCss = darkCss;
    qApp->setPalette(palette());
    qApp->setStyleSheet(css(darkCss));
}

void Theme::setStyleSheet(QWidget* w, const QString& darkCss)
{
    w->setProperty(kDarkCssProperty, darkCss);
    w->setStyleSheet(css(darkCss));
}

void Theme::setMode(int mode)
{
    load();
    mode = std::clamp(mode, 0, 2);
    static const char* names[] = {"dark", "lightdark", "light"};
    QSettings().setValue(QStringLiteral("options/theme"), QLatin1String(names[mode]));
    if (mode == s_mode)
        return;
    const bool uiChanged = (mode != 0) != (s_mode != 0);
    s_mode = mode;
    if (uiChanged)
        apply();
    else
        for (QWidget* w : QApplication::allWidgets())
            w->update();
}

void Theme::apply()
{
    qApp->setPalette(palette());
    qApp->setStyleSheet(css(s_appCss));
    for (QWidget* w : QApplication::allWidgets()) {
        const QVariant dark = w->property(kDarkCssProperty);
        if (dark.isValid())
            w->setStyleSheet(css(dark.toString()));
        w->update();
    }
}
