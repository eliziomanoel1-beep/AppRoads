#pragma once

#include <QMainWindow>

class CommandLine;
class Document;
class DrawingView;
class QAction;
class QLabel;
class ToolManager;

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(QWidget* parent = nullptr);

    // Roda um arquivo de script: um comando ou entrada por linha (linha vazia = Enter).
    bool runScript(const QString& path);
    DrawingView* view() const { return m_view; }

private:
    void createActions();
    void createMenus();
    void createStatusBar();
    void runCommand(const QString& text);
    void runFromMenu(const QString& command);
    bool runModeCommand(const QString& name, const QString& args);
    void undo();
    void redo();
    void onEscape();
    void updateCursorLabel(double east, double north);
    void updateScaleLabel(double pixelsPerMeter);
    void updateSelectionLabel();
    void showHelp();
    void changeLanguage(const QString& code);

    Document* m_doc = nullptr;
    ToolManager* m_tools = nullptr;
    DrawingView* m_view = nullptr;
    CommandLine* m_commandLine = nullptr;

    QLabel* m_coordLabel = nullptr;
    QLabel* m_scaleLabel = nullptr;
    QLabel* m_selectionLabel = nullptr;

    QAction* m_gridAction = nullptr;
    QAction* m_gridLabelsAction = nullptr;
    QAction* m_snapAction = nullptr;
    QAction* m_orthoAction = nullptr;
    QAction* m_osnapAction = nullptr;

    QString m_lastCommand;
};
