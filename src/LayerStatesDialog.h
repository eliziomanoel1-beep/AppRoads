#pragma once

#include "Properties.h"

#include <QDialog>

#include <vector>

class Document;
class QCheckBox;
class QLabel;
class QTreeWidget;

// Gerenciador de estados de layer (LAYERSTATE / LAS): guarda a configuração dos
// layers com um nome e volta a ela depois. Cada mudança é um passo de desfazer.
class LayerStatesDialog : public QDialog
{
    Q_OBJECT

public:
    explicit LayerStatesDialog(Document* doc, QWidget* parent = nullptr);
    // Pergunta nome e descrição e guarda a configuração atual. Retorna o nome (vazio = cancelou).
    static QString newState(Document* doc, QWidget* parent);

private:
    void reload();
    void showOptions();
    int selectedIndex() const;
    void saveStates(const std::vector<LayerState>& states, const QString& description);
    void updateState();
    void renameState();
    void deleteState();
    void importStates();
    void exportStates();
    void restore();
    void optionsChanged();

    Document* m_doc;
    QTreeWidget* m_list = nullptr;
    QLabel* m_currentLabel = nullptr;
    std::vector<QCheckBox*> m_restoreChecks;
    QCheckBox* m_turnOff = nullptr;
    bool m_updating = false;
};
