#pragma once

#include <QDateTime>
#include <QWidget>

class QListWidget;
class QStackedWidget;
class QToolButton;
class QTreeWidget;
class QLabel;

// Tela "Início": Abrir e Novo (com setas de opções), desenhos recentes em lista
// (Nome, Tipo, Aberto por último, Fixado, menu …) ou em miniaturas. Desenhos
// fixados ficam sempre no topo.
class StartPage : public QWidget
{
    Q_OBJECT

public:
    explicit StartPage(QWidget* parent = nullptr);

    struct Recent
    {
        QString path;
        QDateTime opened;
        bool pinned = false;
    };
    // Lista de recentes: fixados primeiro, depois do mais novo para o mais antigo.
    static QList<Recent> recentFiles();
    static void addRecent(const QString& path);
    static void removeRecent(const QString& path);
    static void setPinned(const QString& path, bool pinned);
    // Miniatura guardada de um desenho (pasta de dados do app).
    static QString thumbnailPath(const QString& drawingPath);

    void refresh();

signals:
    void newRequested();
    void newFromTemplateRequested();
    void openRequested();
    void openRecentRequested(const QString& path);
    void helpRequested();

protected:
    void showEvent(QShowEvent* event) override;
    void changeEvent(QEvent* event) override;

private:
    void setGridMode(bool grid);
    void retranslate();
    void showItemMenu(const QString& path, const QPoint& globalPos);

    QToolButton* m_templateButton = nullptr;
    QLabel* m_pinnedTitle = nullptr;
    QListWidget* m_pinned = nullptr;
    QLabel* m_title = nullptr;
    QLabel* m_subtitle = nullptr;
    QLabel* m_recentTitle = nullptr;
    QToolButton* m_openButton = nullptr;
    QToolButton* m_openArrow = nullptr;
    QToolButton* m_newButton = nullptr;
    QToolButton* m_newArrow = nullptr;
    QToolButton* m_recentNav = nullptr;
    QToolButton* m_helpLink = nullptr;
    QToolButton* m_gridButton = nullptr;
    QToolButton* m_listButton = nullptr;
    QLabel* m_empty = nullptr;
    QStackedWidget* m_views = nullptr;
    QTreeWidget* m_table = nullptr;
    QListWidget* m_grid = nullptr;
    bool m_gridMode = false;
};
