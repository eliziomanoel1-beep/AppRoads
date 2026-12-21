#pragma once
// Configurações do programa (janela OPTIONS), como no AutoCAD. Ficam no registro
// (QSettings, grupo "options/"), por perfil.
#include <QColor>
#include <QString>
#include <QStringList>

#include <vector>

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
    int zoomFactor = 60; // ZOOMFACTOR (3 a 100): quanto cada passo da rodinha aproxima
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

// Cores da área de desenho (OPTIONS > Display > Colors), como o "Drawing Window Colors".
struct DrawColors {
    // 2D model space
    QColor background{0x0d, 0x13, 0x20};
    QColor cursor{230, 230, 230};
    QColor gridMajor{0x26, 0x32, 0x4a};
    QColor gridMinor{0x17, 0x20, 0x33};
    QColor gridLabel{0x9a, 0xa8, 0xbd};
    QColor snap{0xff, 0xd2, 0x1f};
    QColor selection{0x2b, 0xc4, 0x6a};
    QColor preview{255, 196, 80};
    // Sheet / layout
    QColor sheetBackground{0x1a, 0x24, 0x38};
    QColor sheetCursor{25, 25, 25};

    struct Item {
        int context; // 0 = model, 1 = layout
        const char* key;
        const char* label;
        QColor DrawColors::*field;
    };
    static const std::vector<Item>& items();
    void load();
    void save() const;
};
DrawColors& drawColors();
QString currentProfile();
