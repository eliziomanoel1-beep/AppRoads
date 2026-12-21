#include "AppOptions.h"

#include <QCoreApplication>
#include <QDir>
#include <QSettings>
#include <QStandardPaths>

#include <algorithm>

namespace {

// Uma tabela só: chave, e como ler/gravar o campo.
template <typename F>
void eachField(AppOptions& o, F&& f)
{
    f("autosavePath", o.autosavePath);
    f("plotFilePath", o.plotFilePath);
    f("qnewTemplate", o.qnewTemplate);
    f("crosshairSize", o.crosshairSize);
    f("fileTabs", o.fileTabs);
    f("layoutTabs", o.layoutTabs);
    f("showTooltips", o.showTooltips);
    f("autosave", o.autosave);
    f("autosaveMinutes", o.autosaveMinutes);
    f("backup", o.backup);
    f("recentCount", o.recentCount);
    f("fullPathTitle", o.fullPathTitle);
    f("defaultDevice", o.defaultDevice);
    f("beepOnError", o.beepOnError);
    f("showStart", o.showStart);
    f("dblClickEdit", o.dblClickEdit);
    f("shortcutMenus", o.shortcutMenus);
    f("rightRepeat", o.rightRepeat);
    f("snapMarker", o.snapMarker);
    f("snapMagnet", o.snapMagnet);
    f("snapTooltip", o.snapTooltip);
    f("apertureBox", o.apertureBox);
    f("markerSize", o.markerSize);
    f("apertureSize", o.apertureSize);
    f("ignoreHatch", o.ignoreHatch);
    f("viewCube", o.viewCube);
    f("ucsIcon", o.ucsIcon);
    f("reverseWheel", o.reverseWheel);
    f("zoomFactor", o.zoomFactor);
    f("pickbox", o.pickbox);
    f("gripSize", o.gripSize);
    f("shiftToAdd", o.shiftToAdd);
    f("impliedWindow", o.impliedWindow);
    f("showGrips", o.showGrips);
    f("gripLimit", o.gripLimit);
}

void readValue(const QSettings& s, const QString& key, QString& v) { v = s.value(key, v).toString(); }
void readValue(const QSettings& s, const QString& key, int& v) { v = s.value(key, v).toInt(); }
void readValue(const QSettings& s, const QString& key, bool& v) { v = s.value(key, v).toBool(); }

} // namespace

AppOptions& appOptions()
{
    static AppOptions o = [] {
        AppOptions x;
        x.load();
        return x;
    }();
    return o;
}

QString currentProfile()
{
    const QString p = QSettings().value(QStringLiteral("options/profile")).toString();
    return p.isEmpty() ? QStringLiteral("<<Unnamed Profile>>") : p;
}

QString AppOptions::defaultAutosavePath()
{
    return QDir::toNativeSeparators(QStandardPaths::writableLocation(QStandardPaths::TempLocation));
}

void AppOptions::load()
{
    const QSettings s;
    *this = AppOptions();
    eachField(*this, [&](const char* key, auto& v) { readValue(s, QStringLiteral("options/") + QLatin1String(key), v); });
    crosshairSize = std::clamp(crosshairSize, 1, 100);
    autosaveMinutes = std::clamp(autosaveMinutes, 1, 600);
    recentCount = std::clamp(recentCount, 1, 50);
    markerSize = std::clamp(markerSize, 3, 20);
    apertureSize = std::clamp(apertureSize, 3, 50);
    pickbox = std::clamp(pickbox, 2, 20);
    gripSize = std::clamp(gripSize, 2, 15);
    gripLimit = std::clamp(gripLimit, 1, 32767);
}

void AppOptions::save() const
{
    QSettings s;
    AppOptions copy = *this;
    eachField(copy, [&](const char* key, auto& v) { s.setValue(QStringLiteral("options/") + QLatin1String(key), v); });
}

QStringList AppOptions::keys()
{
    QStringList out;
    AppOptions o;
    eachField(o, [&](const char* key, auto&) { out << QStringLiteral("options/") + QLatin1String(key); });
    out << QStringLiteral("options/saveVersion") << QStringLiteral("xrefFade") << QStringLiteral("layLockFade")
        << QStringLiteral("osnapModes") << QStringLiteral("designCenterFolder") << QStringLiteral("blocksPalette/library")
        << QStringLiteral("options/theme");
    for (const DrawColors::Item& it : DrawColors::items())
        out << QStringLiteral("colors/") + QLatin1String(it.key);
    return out;
}

// ---------------------------------------------------------------- cores da área de desenho

const std::vector<DrawColors::Item>& DrawColors::items()
{
    static const std::vector<Item> list = {
        {0, "background", QT_TRANSLATE_NOOP("Options", "Uniform background"), &DrawColors::background},
        {0, "cursor", QT_TRANSLATE_NOOP("Options", "Crosshairs"), &DrawColors::cursor},
        {0, "gridMajor", QT_TRANSLATE_NOOP("Options", "Grid major lines"), &DrawColors::gridMajor},
        {0, "gridMinor", QT_TRANSLATE_NOOP("Options", "Grid minor lines"), &DrawColors::gridMinor},
        {0, "gridLabel", QT_TRANSLATE_NOOP("Options", "Grid coordinates"), &DrawColors::gridLabel},
        {0, "snap", QT_TRANSLATE_NOOP("Options", "Autosnap marker"), &DrawColors::snap},
        {0, "selection", QT_TRANSLATE_NOOP("Options", "Selection highlight"), &DrawColors::selection},
        {0, "preview", QT_TRANSLATE_NOOP("Options", "Command preview"), &DrawColors::preview},
        {1, "sheetBackground", QT_TRANSLATE_NOOP("Options", "Uniform background"), &DrawColors::sheetBackground},
        {1, "sheetCursor", QT_TRANSLATE_NOOP("Options", "Crosshairs"), &DrawColors::sheetCursor},
    };
    return list;
}

void DrawColors::load()
{
    const QSettings s;
    *this = DrawColors();
    for (const Item& it : items()) {
        const QColor c(s.value(QStringLiteral("colors/") + QLatin1String(it.key)).toString());
        if (c.isValid())
            this->*it.field = c;
    }
}

void DrawColors::save() const
{
    QSettings s;
    const DrawColors def;
    for (const Item& it : items()) {
        const QString key = QStringLiteral("colors/") + QLatin1String(it.key);
        if (this->*it.field == def.*it.field)
            s.remove(key);
        else
            s.setValue(key, (this->*it.field).name());
    }
}

DrawColors& drawColors()
{
    static DrawColors c = [] {
        DrawColors x;
        x.load();
        return x;
    }();
    return c;
}
