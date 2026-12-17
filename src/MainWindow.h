#pragma once

#include <QMainWindow>

class CommandLine;
class DrawingView;
class QLabel;

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(QWidget* parent = nullptr);

private:
    void createMenus();
    void createStatusBar();
    void runCommand(const QString& text);
    void updateCursorLabel(double east, double north);
    void updateScaleLabel(double pixelsPerMeter);
    void showHelp();

    DrawingView* m_view = nullptr;
    CommandLine* m_commandLine = nullptr;
    QLabel* m_coordLabel = nullptr;
    QLabel* m_scaleLabel = nullptr;
};
