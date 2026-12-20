#pragma once
// Configurações do programa (janela OPTIONS), como no AutoCAD. Ficam no registro
// (QSettings, grupo "options/"), por perfil.
#include <QString>
#include <QStringList>

struct AppOptions {
    // Files
    QString autosavePath;   // Automatic Save File Location
    QString plotFilePath;   // Plot to file location
    QString qnewTemplate;   // Default template for QNEW
    // Display
    int crosshairSize = 5; // % da tela
    bool fileTabs = true;
    bool layoutTabs = true;
    bool showTooltips = true;
    // Open and Save
    bool autosave = true;
    int autosaveMinutes = 10;
    bool backup = true;
    int recentCount = 9;
    bool fullPathTitle = false;
    // Plot and Publish
    QString defaultDevice; // vazio = PDF
    // System
    bool beepOnError = false;
    bool showStart = true;
    // User Preferences
    bool dblClickEdit = true;
    bool shortcutMenus = true;
    bool rightRepeat = false; // sem nada selecionado: repete o último comando (em vez do menu)
    // Drafting
    bool snapMarker = true;
    bool snapMagnet = true;
    bool snapTooltip = true;
    bool apertureBox = false;
    int markerSize = 6;
    int apertureSize = 10;
    bool ignoreHatch = false;
    // 3D Modeling
    bool viewCube = true;
    bool ucsIcon = true;
    bool reverseWheel = false;
    // Selection
    int pickbox = 6;
    int gripSize = 5;
    bool shiftToAdd = false;
    bool impliedWindow = true;
    bool showGrips = true;
    int gripLimit = 100;

    void load();
    void save() const;
    static QString defaultAutosavePath();
    static QStringList keys(); // todas as chaves (para perfis)
};

AppOptions& appOptions();
QString currentProfile();
