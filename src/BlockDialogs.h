#pragma once

#include "Entity.h"

#include <QDialog>
#include <QPixmap>

#include <map>
#include <vector>

class Document;
class QComboBox;
class QLabel;
class QTreeWidget;
class QTableWidget;
class QRadioButton;
class QLineEdit;
class QDoubleSpinBox;

// Gerenciador de atributos de bloco (BATTMAN): editar, ordenar e remover as
// definições de atributo de um bloco; as inserções acompanham (sincroniza).
class BlockAttributeManager : public QDialog
{
    Q_OBJECT

public:
    BlockAttributeManager(Document* doc, const QString& block, QWidget* parent = nullptr);

private:
    void loadBlock();
    void rebuild();
    int selectedRow() const;
    void editAttribute();
    void move(int delta);
    void removeAttribute();
    bool apply();

    Document* m_doc;
    QComboBox* m_blockCombo = nullptr;
    QTreeWidget* m_list = nullptr;
    QLabel* m_found = nullptr;
    std::vector<AttributeDefinition> m_attrs;
    std::map<QString, QString> m_renames; // tag original -> tag novo
    bool m_dirty = false;
};

// Editor de atributos (EATTEDIT / ATTEDIT): os valores de uma inserção.
class AttributeEditor : public QDialog
{
    Q_OBJECT

public:
    AttributeEditor(Document* doc, quint64 id, QWidget* parent = nullptr);

private:
    bool apply();
    Document* m_doc;
    quint64 m_id;
    QTableWidget* m_table = nullptr;
    std::vector<QString> m_tags;
};

// Gravar bloco (WBLOCK): de onde vêm os objetos e para qual arquivo.
class WblockDialog : public QDialog
{
    Q_OBJECT

public:
    enum class Source { Block, Drawing, Objects };
    enum class Keep { Retain, Convert, Delete };
    struct Settings
    {
        Source source = Source::Objects;
        QString block;
        WorldPoint base;
        Keep keep = Keep::Retain;
        QString path;
    };
    WblockDialog(Document* doc, const Settings& initial, int selectedCount, QWidget* parent = nullptr);
    Settings settings() const;
    bool pickRequested() const { return m_pick; } // fechou para indicar o ponto base

private:
    void updateEnabled();
    Document* m_doc;
    QRadioButton* m_srcBlock = nullptr;
    QRadioButton* m_srcDrawing = nullptr;
    QRadioButton* m_srcObjects = nullptr;
    QComboBox* m_blocks = nullptr;
    QDoubleSpinBox* m_baseX = nullptr;
    QDoubleSpinBox* m_baseY = nullptr;
    QRadioButton* m_retain = nullptr;
    QRadioButton* m_convert = nullptr;
    QRadioButton* m_delete = nullptr;
    QLineEdit* m_path = nullptr;
    QLabel* m_count = nullptr;
    bool m_pick = false;
};

// Desenho pequeno de uns objetos (prévia do bloco nas janelas Block Definition e Edit Block Definition).
QPixmap entitiesPreview(const std::vector<EntityPtr>& entities, const QSize& size);

// Janela Block Definition do AutoCAD (BLOCK): nome, ponto base, objetos e comportamento.
// Pick point e Select objects fecham a janela, pedem no desenho e ela volta (done(Pick...)).
struct BlockDefinitionState
{
    QString name;
    WorldPoint base;
    double baseZ = 0.0;
    bool baseOnScreen = false;
    bool objectsOnScreen = false;
    int objectMode = 1; // 0 = manter, 1 = converter em bloco, 2 = apagar
    std::vector<quint64> objects;
    bool annotative = false;
    bool matchOrientation = false;
    bool scaleUniformly = false;
    bool allowExploding = true;
    int units = 0;
    QString description;
    bool openEditor = false;
};

class BlockDefinitionDialog : public QDialog
{
    Q_OBJECT

public:
    enum Result { PickPoint = 10, SelectObjects = 11, QuickSelect = 12 };
    BlockDefinitionDialog(Document* doc, BlockDefinitionState& state, QWidget* parent = nullptr);

private:
    void read();
    Document* m_doc;
    BlockDefinitionState& m_state;
    QComboBox* m_name = nullptr;
    QLabel* m_preview = nullptr;
    QLineEdit* m_x = nullptr;
    QLineEdit* m_y = nullptr;
    QLineEdit* m_z = nullptr;
};
