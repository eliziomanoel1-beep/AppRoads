#pragma once

#include <QDateTime>
#include <QWidget>

class QListWidget;
class QListWidgetItem;
class QToolButton;
class QLabel;

// Tela "Start": abrir, novo e os projetos recentes (em miniaturas ou em lista),
// com a data e a hora em que cada um foi aberto pela última vez.
class StartPage : public QWidget
{
    Q_OBJECT

public:
    explicit StartPage(QWidget* parent = nullptr);

    struct Recent
    {
        QString path;
        QDateTime opened;
    };
    // Lista de recentes (a mais nova primeiro), guardada nas configurações.
    static QList<Recent> recentFiles();
    static void addRecent(const QString& path);
    static void removeRecent(const QString& path);
    // Miniatura guardada de um desenho (pasta de dados do app).
    static QString thumbnailPath(const QString& drawingPath);

    void refresh();

signals:
    void newRequested();
    void openRequested();
    void openRecentRequested(const QString& path);

protected:
    void showEvent(QShowEvent* event) override;
    void changeEvent(QEvent* event) override;

private:
    void setGridMode(bool grid);
    void retranslate();
    void showItemMenu(const QPoint& pos);

    QLabel* m_title = nullptr;
    QLabel* m_recentTitle = nullptr;
    QToolButton* m_newButton = nullptr;
    QToolButton* m_openButton = nullptr;
    QToolButton* m_gridButton = nullptr;
    QToolButton* m_listButton = nullptr;
    QLabel* m_empty = nullptr;
    QListWidget* m_list = nullptr;
    bool m_grid = true;
};
