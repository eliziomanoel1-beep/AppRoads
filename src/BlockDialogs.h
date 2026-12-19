#pragma once

#include "Entity.h"

#include <QDialog>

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
