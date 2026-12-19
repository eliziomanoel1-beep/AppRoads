#pragma once

#include "Entity.h"
#include "Xref.h"

#include <QDialog>
#include <functional>

class Document;
class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QRadioButton;
class QTreeWidget;

// XATTACH: anexar um DXF como referência externa.
class XattachDialog : public QDialog
{
    Q_OBJECT

public:
    struct Settings
    {
        QString file;
        QString name;
        bool overlay = false;
        xref::PathType pathType = xref::PathType::Full;
        bool onScreen = true;
        WorldPoint point;
        double scale = 1.0;
        double rotationDeg = 0.0;
    };
    XattachDialog(Document* doc, const QString& file, const QString& hostDir, QWidget* parent = nullptr);
    Settings settings() const;

private:
    void browse();
    Document* m_doc;
    QString m_hostDir;
    QLineEdit* m_name = nullptr;
    QLineEdit* m_file = nullptr;
    QRadioButton* m_attach = nullptr;
    QRadioButton* m_overlay = nullptr;
    QComboBox* m_pathType = nullptr;
    QCheckBox* m_onScreen = nullptr;
    QDoubleSpinBox* m_x = nullptr;
    QDoubleSpinBox* m_y = nullptr;
    QDoubleSpinBox* m_scale = nullptr;
    QDoubleSpinBox* m_rotation = nullptr;
    QLabel* m_found = nullptr;
};

// Gerenciador de referências externas (XREF / IMAGE): desenhos anexados e imagens.
class XrefManager : public QDialog
{
    Q_OBJECT

public:
    struct Actions
    {
        std::function<void()> attachDrawing;
        std::function<void()> attachImage;
        std::function<bool(const QString& name)> reload;
        std::function<void(const QString& file)> open;
    };
    XrefManager(Document* doc, const QString& hostDir, Actions actions, QWidget* parent = nullptr);
    void refresh();

private:
    struct Row
    {
        bool image = false;
        QString name; // XREF: nome do bloco; imagem: caminho
    };
    const Row* current() const;
    void detach();
    void bind();
    void changePath();
    void reloadSelected();

    Document* m_doc;
    QString m_hostDir;
    Actions m_actions;
    QTreeWidget* m_list = nullptr;
    QLabel* m_details = nullptr;
    std::vector<Row> m_rows;
};
