#pragma once

#include "Entity.h"

#include <QWidget>
#include <functional>
#include <map>
#include <memory>

struct DocTables;
class Document;
class QCheckBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QListWidgetItem;
class QTabWidget;

// Paleta Blocks (INSERT, como no AutoCAD 2020+): abas Current Drawing, Recent, Favorites e
// Libraries com as miniaturas dos blocos, filtro e as opções de inserção (ponto, escala,
// rotação, repetir a colocação e explodir). Um clique no bloco começa a inserção.
class BlocksPalette : public QWidget
{
    Q_OBJECT

public:
    struct Options
    {
        bool pointOnScreen = true;
        WorldPoint point;
        bool scaleOnScreen = false;
        double scaleX = 1.0, scaleY = 1.0;
        bool rotationOnScreen = false;
        double rotationDeg = 0.0;
        bool repeat = false;
        bool explode = false;
    };
    struct Callbacks
    {
        std::function<Document*()> target;
        // Começa a inserção do bloco (já no desenho atual) com estas opções.
        std::function<void(const QString& block, const Options& options)> insert;
        std::function<void(const QString& text)> message;
    };
    explicit BlocksPalette(Callbacks callbacks, QWidget* parent = nullptr);

    void refresh();
    void showTab(int index); // 0 atual, 1 recentes, 2 favoritos, 3 bibliotecas
    // Para os testes de tela: insere o bloco com este nome da aba atual.
    bool insertByName(const QString& name);
    Options options() const;

private:
    struct Source
    {
        QString file;   // vazio = desenho atual
        QString block;  // vazio = o arquivo inteiro como bloco
    };
    struct FileContent
    {
        std::shared_ptr<const DocTables> tables;
        std::vector<EntityPtr> modelEntities;
    };
    void fill(QListWidget* list, const std::vector<std::pair<Source, BlockDefPtr>>& items);
    void fillCurrent();
    void fillRecent();
    void fillFavorites();
    void fillLibrary();
    void applyFilter();
    void activate(QListWidgetItem* item);
    void contextMenu(QListWidget* list, const QPoint& pos);
    void chooseLibrary();
    void remember(const Source& s);
    BlockDefPtr resolve(const Source& s);
    const FileContent* load(const QString& file);
    QString importIntoDrawing(const Source& s);

    Callbacks m_cb;
    QLineEdit* m_filter = nullptr;
    QTabWidget* m_tabs = nullptr;
    QListWidget* m_current = nullptr;
    QListWidget* m_recent = nullptr;
    QListWidget* m_favorites = nullptr;
    QListWidget* m_library = nullptr;
    QLabel* m_libraryPath = nullptr;
    QCheckBox* m_pointOnScreen = nullptr;
    QLineEdit* m_px = nullptr;
    QLineEdit* m_py = nullptr;
    QCheckBox* m_scaleOnScreen = nullptr;
    QLineEdit* m_sx = nullptr;
    QLineEdit* m_sy = nullptr;
    QCheckBox* m_rotationOnScreen = nullptr;
    QLineEdit* m_angle = nullptr;
    QCheckBox* m_repeat = nullptr;
    QCheckBox* m_explode = nullptr;
    std::map<QString, std::shared_ptr<FileContent>> m_files; // caminho|data -> conteúdo lido
};
