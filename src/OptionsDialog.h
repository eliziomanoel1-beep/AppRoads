#pragma once
// Janela OPTIONS (OP), como a do AutoCAD: Files, Display, Open and Save, Plot and Publish,
// System, User Preferences, Drafting, 3D Modeling, Selection e Profiles.
#include "AppOptions.h"

#include <QDialog>
#include <functional>
#include <vector>

class QTabWidget;
class QListWidget;
class QTreeWidget;
class QLabel;

class OptionsDialog : public QDialog
{
    Q_OBJECT
public:
    OptionsDialog(const QString& drawingName, int tab, QWidget* parent = nullptr);
    int currentTab() const;
    // Perfil trocado/zerado/importado: a janela fecha com este código e abre de novo.
    static constexpr int kReopen = 2;

signals:
    void applied();

private:
    void apply();
    QWidget* filesTab();
    QWidget* displayTab();
    QWidget* openSaveTab();
    QWidget* plotTab();
    QWidget* systemTab();
    QWidget* userTab();
    QWidget* draftingTab();
    QWidget* modelingTab();
    QWidget* selectionTab();
    QWidget* profilesTab();
    void refreshProfiles();

    void editColors();

    AppOptions m_o;
    DrawColors m_colors;
    bool m_light = false;
    int m_xrefFade = 50;
    int m_lockFade = 50;
    int m_saveVersion = 0;
    QString m_library, m_dcFolder, m_plotStylePath;
    QTabWidget* m_tabs = nullptr;
    QTreeWidget* m_paths = nullptr;
    QListWidget* m_profiles = nullptr;
    QLabel* m_profileLabel = nullptr;
};
