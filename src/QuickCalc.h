#pragma once

#include "Geometry.h"

#include <QWidget>

#include <functional>
#include <vector>

class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QToolButton;

// Paleta da calculadora (QUICKCALC / Ctrl+8), como a do AutoCAD: histórico,
// teclado numérico, funções científicas, conversão de unidades, variáveis e
// botões que pegam pontos, distâncias e ângulos do desenho.
class QuickCalc : public QWidget
{
    Q_OBJECT

public:
    explicit QuickCalc(QWidget* parent = nullptr);

    using PointsCallback = std::function<void(const std::vector<WorldPoint>&)>;
    // Quem abre a paleta diz como pegar pontos no desenho.
    void setPointPicker(std::function<void(const QStringList&, PointsCallback)> picker) { m_picker = std::move(picker); }

    void focusInput();

signals:
    void pasteToCommandLine(const QString& text);

private:
    void evaluate();
    void insert(const QString& text);
    void wrap(const QString& function); // f(expressão atual)
    void showResult(const QString& expression, const QString& result);
    void refreshVariables();
    void refreshUnits();
    void convertUnits();
    void editVariable(const QString& name);

    QLineEdit* m_input = nullptr;
    QLabel* m_result = nullptr;
    QListWidget* m_history = nullptr;
    QListWidget* m_variables = nullptr;
    QComboBox* m_unitType = nullptr;
    QComboBox* m_unitFrom = nullptr;
    QComboBox* m_unitTo = nullptr;
    QLineEdit* m_unitValue = nullptr;
    QLineEdit* m_unitResult = nullptr;
    QString m_lastResult;
    double m_memory = 0.0;
    std::function<void(const QStringList&, PointsCallback)> m_picker;
};
