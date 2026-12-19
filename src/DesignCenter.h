#pragma once

#include "Entity.h"
#include "Document.h"
#include "Properties.h"

#include <QWidget>
#include <functional>
#include <map>
#include <memory>

class Document;
class QFileSystemModel;
class QLabel;
class QListWidget;
class QPushButton;
class QStackedWidget;
class QTabBar;
class QTreeView;
class QTreeWidget;
class QTreeWidgetItem;

// DesignCenter (ADCENTER, Ctrl+2): olhar outros desenhos (pastas, desenhos abertos,
// histórico) e trazer blocos, estilos de cota, layers, layouts, tipos de linha, estilos de
// multileader, de tabela e de texto e xrefs para o desenho atual (botão, clique direito ou
// arrastar para o desenho).
class DesignCenter : public QWidget
{
    Q_OBJECT

public:
    struct OpenDrawing
    {
        QString name;
        QString path;
        const Document* doc = nullptr;
    };
    struct Callbacks
    {
        std::function<Document*()> target;                      // desenho atual
        std::function<std::vector<OpenDrawing>()> openDrawings; // abas abertas
        std::function<void(const QString& block)> insertBlock;  // começa o INSERT
        std::function<void(const QString& block, const WorldPoint& at)> insertBlockAt; // arrastado para o desenho
        std::function<void(const QString& layout)> showLayout;  // abre a aba do layout trazido
        std::function<void(const QString& file)> open;
        std::function<void(const QString& file)> attachXref;
        std::function<void(const QString& text)> message;
    };
    explicit DesignCenter(Callbacks callbacks, QWidget* parent = nullptr);

    void refresh(); // desenhos abertos e histórico
    // Mostra o conteúdo de um arquivo (usado também pelos testes de tela).
    void showFile(const QString& path);
    // Itens arrastados da lista e soltos no desenho (no ponto at).
    void dropAt(const WorldPoint& at);
    // Para os testes: marca os itens com estes nomes (categoria = "Layouts", "Layers"...) e traz.
    bool selectItems(const QString& category, const QStringList& names);
    void addSelectedItems() { addSelected(false); }
    static constexpr const char* kContentName = "DesignCenterContent";

private:
    struct Content
    {
        QString title;
        QString path;
        std::shared_ptr<const DocTables> tables; // tudo do outro desenho
        std::vector<EntityPtr> entities;         // para copiar os layouts
        std::vector<BlockDefPtr> blocks;
        std::vector<BlockDefPtr> xrefs;
        QStringList linetypes;
    };
    static std::shared_ptr<Content> makeContent(const QString& title, const QString& path, const DocTables& tables,
                                                std::vector<EntityPtr> entities);
    void contextMenu(const QPoint& pos);
    void addCategory(QTreeWidgetItem* category);
    void showContent(const Content& c);
    void addSelected(bool insert, const WorldPoint* at = nullptr);
    void updateButtons();

    Callbacks m_cb;
    QTabBar* m_tabs = nullptr;
    QStackedWidget* m_sources = nullptr;
    QFileSystemModel* m_fsModel = nullptr;
    QTreeView* m_folders = nullptr;
    QListWidget* m_open = nullptr;
    QListWidget* m_history = nullptr;
    QTreeWidget* m_content = nullptr;
    QLabel* m_title = nullptr;
    QPushButton* m_add = nullptr;
    QPushButton* m_insert = nullptr;
    QPushButton* m_openButton = nullptr;
    QPushButton* m_xrefButton = nullptr;
    Content m_current;
    std::map<QString, std::shared_ptr<Content>> m_cache; // arquivo lido (caminho + data)
};
