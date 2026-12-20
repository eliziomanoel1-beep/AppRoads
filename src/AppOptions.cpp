#include "AppOptions.h"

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
        << QStringLiteral("osnapModes") << QStringLiteral("designCenterFolder") << QStringLiteral("blocksPalette/library");
    return out;
}
