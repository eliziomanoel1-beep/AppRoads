#pragma once

#include "Plot.h"

#include <QDialog>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QListWidget;
class QPushButton;
class QTableWidget;
class QTimer;

// Caixa de PLOT / PAGESETUP: impressora ou PDF, papel, área, escala, tabela de
// penas (CTB), espessuras e prévia ao vivo.
class PlotDialog : public QDialog
{
    Q_OBJECT

public:
    enum Mode { Plot, PageSetup };
    // Resultado extra: o usuário quer escolher a janela no desenho.
    static constexpr int PickWindow = 2;

    PlotDialog(Document* doc, int space, const Box& displayBox, Mode mode, QWidget* parent = nullptr);
    void setSettings(const PlotSettings& s);
    PlotSettings settings() const;
    bool applyToLayout() const; // guardar no layout ao imprimir

private:
    void updatePreview();
    void schedulePreview();
    void refreshPenTables(const QString& select);
    void editPenTable();

    Document* m_doc;
    int m_space;
    Box m_display;
    Mode m_mode;
    PlotSettings m_base;
    QComboBox* m_device = nullptr;
    QComboBox* m_paper = nullptr;
    QComboBox* m_orientation = nullptr;
    QComboBox* m_area = nullptr;
    QPushButton* m_windowButton = nullptr;
    QCheckBox* m_center = nullptr;
    QDoubleSpinBox* m_offsetX = nullptr;
    QDoubleSpinBox* m_offsetY = nullptr;
    QCheckBox* m_fit = nullptr;
    QComboBox* m_scale = nullptr;
    QComboBox* m_penTable = nullptr;
    QCheckBox* m_usePens = nullptr;
    QCheckBox* m_lineweights = nullptr;
    QCheckBox* m_apply = nullptr;
    QLabel* m_preview = nullptr;
    QLabel* m_info = nullptr;
    QTimer* m_timer = nullptr;
};

// Editor de tabela de penas (cor e espessura por cor do objeto); grava .ctb.
class PenTableDialog : public QDialog
{
    Q_OBJECT

public:
    PenTableDialog(const PenTable& table, QWidget* parent = nullptr);
    QString savedName() const { return m_saved; }

private:
    void fillRow(int row);
    bool save();

    PenTable m_table;
    QTableWidget* m_grid = nullptr;
    QString m_saved;
};

// PUBLISH: várias folhas num PDF só.
class PublishDialog : public QDialog
{
    Q_OBJECT

public:
    PublishDialog(Document* doc, QWidget* parent = nullptr);
    std::vector<int> selectedSpaces() const;

private:
    Document* m_doc;
    QListWidget* m_list = nullptr;
};
