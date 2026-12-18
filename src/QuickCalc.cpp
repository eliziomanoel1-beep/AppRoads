#include "QuickCalc.h"

#include "Calc.h"
#include "Icons.h"

#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QRegularExpression>
#include <QSignalBlocker>
#include <QScrollArea>
#include <QToolButton>
#include <QVBoxLayout>

#include <cmath>

namespace {

struct Unit
{
    const char* name;
    double factor; // para a unidade base (m, m², m³, grau)
};

const std::vector<Unit>& unitsOf(int type)
{
    static const std::vector<Unit> length = {
        {QT_TRANSLATE_NOOP("QuickCalc", "Meters"), 1.0},
        {QT_TRANSLATE_NOOP("QuickCalc", "Kilometers"), 1000.0},
        {QT_TRANSLATE_NOOP("QuickCalc", "Centimeters"), 0.01},
        {QT_TRANSLATE_NOOP("QuickCalc", "Millimeters"), 0.001},
        {QT_TRANSLATE_NOOP("QuickCalc", "Feet"), 0.3048},
        {QT_TRANSLATE_NOOP("QuickCalc", "US Survey Feet"), 1200.0 / 3937.0},
        {QT_TRANSLATE_NOOP("QuickCalc", "Inches"), 0.0254},
        {QT_TRANSLATE_NOOP("QuickCalc", "Yards"), 0.9144},
        {QT_TRANSLATE_NOOP("QuickCalc", "Miles"), 1609.344},
        {QT_TRANSLATE_NOOP("QuickCalc", "Nautical miles"), 1852.0},
    };
    static const std::vector<Unit> area = {
        {QT_TRANSLATE_NOOP("QuickCalc", "Square meters"), 1.0},
        {QT_TRANSLATE_NOOP("QuickCalc", "Hectares"), 10000.0},
        {QT_TRANSLATE_NOOP("QuickCalc", "Square kilometers"), 1e6},
        {QT_TRANSLATE_NOOP("QuickCalc", "Square centimeters"), 1e-4},
        {QT_TRANSLATE_NOOP("QuickCalc", "Square millimeters"), 1e-6},
        {QT_TRANSLATE_NOOP("QuickCalc", "Square feet"), 0.09290304},
        {QT_TRANSLATE_NOOP("QuickCalc", "Square inches"), 0.00064516},
        {QT_TRANSLATE_NOOP("QuickCalc", "Acres"), 4046.8564224},
        {QT_TRANSLATE_NOOP("QuickCalc", "Alqueire paulista (24,200 m2)"), 24200.0},
        {QT_TRANSLATE_NOOP("QuickCalc", "Alqueire mineiro (48,400 m2)"), 48400.0},
    };
    static const std::vector<Unit> volume = {
        {QT_TRANSLATE_NOOP("QuickCalc", "Cubic meters"), 1.0},
        {QT_TRANSLATE_NOOP("QuickCalc", "Liters"), 0.001},
        {QT_TRANSLATE_NOOP("QuickCalc", "Cubic centimeters"), 1e-6},
        {QT_TRANSLATE_NOOP("QuickCalc", "Cubic feet"), 0.028316846592},
        {QT_TRANSLATE_NOOP("QuickCalc", "Cubic yards"), 0.764554857984},
        {QT_TRANSLATE_NOOP("QuickCalc", "US gallons"), 0.003785411784},
    };
    static const std::vector<Unit> angle = {
        {QT_TRANSLATE_NOOP("QuickCalc", "Degrees"), 1.0},
        {QT_TRANSLATE_NOOP("QuickCalc", "Radians"), 180.0 / 3.14159265358979323846},
        {QT_TRANSLATE_NOOP("QuickCalc", "Grads"), 0.9},
        {QT_TRANSLATE_NOOP("QuickCalc", "Minutes"), 1.0 / 60.0},
        {QT_TRANSLATE_NOOP("QuickCalc", "Seconds"), 1.0 / 3600.0},
    };
    switch (type) {
    case 1: return area;
    case 2: return volume;
    case 3: return angle;
    default: return length;
    }
}

QToolButton* toolButton(QWidget* parent, const QString& text, const QString& tip)
{
    auto* b = new QToolButton(parent);
    b->setText(text);
    b->setToolTip(tip);
    b->setAutoRaise(false);
    b->setFocusPolicy(Qt::NoFocus);
    b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    b->setMinimumHeight(26);
    return b;
}

} // namespace

QuickCalc::QuickCalc(QWidget* parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("QuickCalc"));
    auto* inner = new QWidget;
    auto* layout = new QVBoxLayout(inner);
    layout->setContentsMargins(6, 6, 6, 6);
    layout->setSpacing(6);

    // Botões que pegam valores do desenho.
    auto* tools = new QHBoxLayout;
    tools->setSpacing(2);
    auto addTool = [&](const QString& text, const QString& tip, std::function<void()> fn) {
        QToolButton* b = toolButton(inner, text, tip);
        connect(b, &QToolButton::clicked, this, fn);
        tools->addWidget(b);
    };
    addTool(tr("Clear"), tr("Clear the expression"), [this] {
        m_input->clear();
        m_result->clear();
    });
    addTool(tr("Point"), tr("Get coordinates: pick a point in the drawing"), [this] {
        if (m_picker)
            m_picker({tr("QuickCalc - pick a point:")}, [this](const std::vector<WorldPoint>& p) {
                insert(QStringLiteral("[%1,%2]").arg(p[0].x, 0, 'f', 4).arg(p[0].y, 0, 'f', 4));
            });
    });
    addTool(tr("Dist"), tr("Distance between two points of the drawing"), [this] {
        if (m_picker)
            m_picker({tr("QuickCalc - first point:"), tr("QuickCalc - second point:")},
                     [this](const std::vector<WorldPoint>& p) {
                         insert(QString::number(std::hypot(p[1].x - p[0].x, p[1].y - p[0].y), 'f', 4));
                     });
    });
    addTool(tr("Angle"), tr("Angle of a line given by two points (degrees from East, counterclockwise)"), [this] {
        if (m_picker)
            m_picker({tr("QuickCalc - first point of the line:"), tr("QuickCalc - second point of the line:")},
                     [this](const std::vector<WorldPoint>& p) {
                         insert(QStringLiteral("ang([%1,%2],[%3,%4])")
                                    .arg(p[0].x, 0, 'f', 4)
                                    .arg(p[0].y, 0, 'f', 4)
                                    .arg(p[1].x, 0, 'f', 4)
                                    .arg(p[1].y, 0, 'f', 4));
                         evaluate();
                     });
    });
    addTool(tr("Inters."), tr("Intersection of two lines given by four points"), [this] {
        if (m_picker)
            m_picker({tr("QuickCalc - first point of line 1:"), tr("QuickCalc - second point of line 1:"),
                      tr("QuickCalc - first point of line 2:"), tr("QuickCalc - second point of line 2:")},
                     [this](const std::vector<WorldPoint>& p) {
                         const double d1x = p[1].x - p[0].x, d1y = p[1].y - p[0].y;
                         const double d2x = p[3].x - p[2].x, d2y = p[3].y - p[2].y;
                         const double den = d1x * d2y - d1y * d2x;
                         if (std::abs(den) < 1e-12) {
                             m_result->setText(tr("The lines are parallel."));
                             return;
                         }
                         const double t = ((p[2].x - p[0].x) * d2y - (p[2].y - p[0].y) * d2x) / den;
                         insert(QStringLiteral("[%1,%2]")
                                    .arg(p[0].x + d1x * t, 0, 'f', 4)
                                    .arg(p[0].y + d1y * t, 0, 'f', 4));
                     });
    });
    addTool(tr("Paste"), tr("Paste the result into the command line"), [this] {
        if (!m_lastResult.isEmpty())
            emit pasteToCommandLine(m_lastResult);
    });
    layout->addLayout(tools);

    // Histórico.
    m_history = new QListWidget(inner);
    m_history->setObjectName(QStringLiteral("QuickCalcHistory"));
    m_history->setMinimumHeight(90);
    m_history->setToolTip(tr("History. Double-click to use the expression again."));
    connect(m_history, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem* item) {
        m_input->setText(item->data(Qt::UserRole).toString());
        m_input->setFocus();
    });
    layout->addWidget(m_history, 1);

    // Expressão e resultado.
    m_input = new QLineEdit(inner);
    m_input->setPlaceholderText(tr("Expression, e.g. 2*(3+4)  or  dist([0,0],[3,4])"));
    connect(m_input, &QLineEdit::returnPressed, this, &QuickCalc::evaluate);
    layout->addWidget(m_input);
    m_result = new QLabel(inner);
    m_result->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_result->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    QFont big = m_result->font();
    big.setPointSizeF(big.pointSizeF() * 1.4);
    big.setBold(true);
    m_result->setFont(big);
    layout->addWidget(m_result);

    // Teclado numérico.
    auto* pad = new QGroupBox(tr("Number Pad"), inner);
    auto* grid = new QGridLayout(pad);
    grid->setSpacing(2);
    const QStringList keys = {QStringLiteral("C"), QStringLiteral("<-"), QStringLiteral("sqrt"), QStringLiteral("/"),
                              QStringLiteral("1/x"), QStringLiteral("7"), QStringLiteral("8"), QStringLiteral("9"),
                              QStringLiteral("*"), QStringLiteral("x^2"), QStringLiteral("4"), QStringLiteral("5"),
                              QStringLiteral("6"), QStringLiteral("-"), QStringLiteral("x^y"), QStringLiteral("1"),
                              QStringLiteral("2"), QStringLiteral("3"), QStringLiteral("+"), QStringLiteral("pi"),
                              QStringLiteral("0"), QStringLiteral("."), QStringLiteral("("), QStringLiteral(")"),
                              QStringLiteral("="), QStringLiteral("MS"), QStringLiteral("M+"), QStringLiteral("MR"),
                              QStringLiteral("MC"), QStringLiteral("ans")};
    for (int i = 0; i < keys.size(); ++i) {
        const QString k = keys[i];
        QToolButton* b = toolButton(pad, k, QString());
        if (k == QLatin1String("MS"))
            b->setToolTip(tr("Store the result in memory"));
        else if (k == QLatin1String("M+"))
            b->setToolTip(tr("Add the result to the memory"));
        else if (k == QLatin1String("MR"))
            b->setToolTip(tr("Recall the memory"));
        else if (k == QLatin1String("MC"))
            b->setToolTip(tr("Clear the memory"));
        else if (k == QLatin1String("ans"))
            b->setToolTip(tr("Last result"));
        connect(b, &QToolButton::clicked, this, [this, k] {
            if (k == QLatin1String("C")) {
                m_input->clear();
                m_result->clear();
            } else if (k == QLatin1String("<-")) {
                m_input->backspace();
            } else if (k == QLatin1String("=")) {
                evaluate();
            } else if (k == QLatin1String("sqrt")) {
                wrap(QStringLiteral("sqrt"));
            } else if (k == QLatin1String("1/x")) {
                m_input->setText(QStringLiteral("1/(%1)").arg(m_input->text()));
                evaluate();
            } else if (k == QLatin1String("x^2")) {
                m_input->setText(QStringLiteral("(%1)^2").arg(m_input->text()));
                evaluate();
            } else if (k == QLatin1String("x^y")) {
                insert(QStringLiteral("^"));
            } else if (k == QLatin1String("MS") || k == QLatin1String("M+")) {
                const auto v = Calc::shared().evaluate(m_input->text().isEmpty() ? QStringLiteral("ans") : m_input->text());
                if (v && !v->point)
                    m_memory = (k == QLatin1String("M+") ? m_memory : 0.0) + v->x;
                m_result->setText(tr("Memory: %1").arg(Calc::format(CalcValue::number(m_memory))));
            } else if (k == QLatin1String("MR")) {
                insert(Calc::format(CalcValue::number(m_memory)));
            } else if (k == QLatin1String("MC")) {
                m_memory = 0.0;
                m_result->setText(tr("Memory cleared."));
            } else {
                insert(k);
            }
            m_input->setFocus();
        });
        grid->addWidget(b, i / 5, i % 5);
    }
    layout->addWidget(pad);

    // Científica.
    auto* sci = new QGroupBox(tr("Scientific (angles in degrees)"), inner);
    auto* sgrid = new QGridLayout(sci);
    sgrid->setSpacing(2);
    const QStringList fns = {QStringLiteral("sin"),  QStringLiteral("cos"),   QStringLiteral("tan"),
                             QStringLiteral("log"),  QStringLiteral("exp10"), QStringLiteral("asin"),
                             QStringLiteral("acos"), QStringLiteral("atan"),  QStringLiteral("ln"),
                             QStringLiteral("exp"),  QStringLiteral("r2d"),   QStringLiteral("d2r"),
                             QStringLiteral("abs"),  QStringLiteral("round"), QStringLiteral("trunc")};
    for (int i = 0; i < fns.size(); ++i) {
        const QString f = fns[i];
        QToolButton* b = toolButton(sci, f, QString());
        connect(b, &QToolButton::clicked, this, [this, f] { wrap(f); });
        sgrid->addWidget(b, i / 5, i % 5);
    }
    layout->addWidget(sci);

    // Conversão de unidades.
    auto* units = new QGroupBox(tr("Units Conversion"), inner);
    auto* form = new QFormLayout(units);
    m_unitType = new QComboBox(units);
    m_unitType->addItems({tr("Length"), tr("Area"), tr("Volume"), tr("Angular")});
    m_unitFrom = new QComboBox(units);
    m_unitTo = new QComboBox(units);
    m_unitValue = new QLineEdit(QStringLiteral("1"), units);
    m_unitResult = new QLineEdit(units);
    m_unitResult->setReadOnly(true);
    auto* useButton = toolButton(units, tr("Use in calculator"), tr("Put the converted value in the expression"));
    connect(useButton, &QToolButton::clicked, this, [this] { insert(m_unitResult->text()); });
    form->addRow(tr("Units type"), m_unitType);
    form->addRow(tr("Convert from"), m_unitFrom);
    form->addRow(tr("Convert to"), m_unitTo);
    form->addRow(tr("Value to convert"), m_unitValue);
    form->addRow(tr("Converted value"), m_unitResult);
    form->addRow(QString(), useButton);
    connect(m_unitType, &QComboBox::currentIndexChanged, this, &QuickCalc::refreshUnits);
    connect(m_unitFrom, &QComboBox::currentIndexChanged, this, &QuickCalc::convertUnits);
    connect(m_unitTo, &QComboBox::currentIndexChanged, this, &QuickCalc::convertUnits);
    connect(m_unitValue, &QLineEdit::textChanged, this, &QuickCalc::convertUnits);
    layout->addWidget(units);
    refreshUnits();

    // Variáveis.
    auto* vars = new QGroupBox(tr("Variables"), inner);
    auto* vlayout = new QVBoxLayout(vars);
    m_variables = new QListWidget(vars);
    m_variables->setMinimumHeight(80);
    m_variables->setToolTip(tr("Double-click to use the variable in the expression."));
    connect(m_variables, &QListWidget::itemDoubleClicked, this,
            [this](QListWidgetItem* item) { insert(item->data(Qt::UserRole).toString().toLower()); });
    vlayout->addWidget(m_variables);
    auto* vbuttons = new QHBoxLayout;
    QToolButton* add = toolButton(vars, tr("New"), tr("New variable"));
    QToolButton* edit = toolButton(vars, tr("Edit"), tr("Edit the selected variable"));
    QToolButton* del = toolButton(vars, tr("Delete"), tr("Delete the selected variable"));
    connect(add, &QToolButton::clicked, this, [this] { editVariable(QString()); });
    connect(edit, &QToolButton::clicked, this, [this] {
        if (QListWidgetItem* it = m_variables->currentItem())
            editVariable(it->data(Qt::UserRole).toString());
    });
    connect(del, &QToolButton::clicked, this, [this] {
        if (QListWidgetItem* it = m_variables->currentItem()) {
            Calc::shared().variables().erase(it->data(Qt::UserRole).toString());
            Calc::shared().save();
            refreshVariables();
        }
    });
    vbuttons->addWidget(add);
    vbuttons->addWidget(edit);
    vbuttons->addWidget(del);
    vlayout->addLayout(vbuttons);
    layout->addWidget(vars);
    refreshVariables();

    auto* scroll = new QScrollArea(this);
    scroll->setWidget(inner);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->addWidget(scroll);
}

void QuickCalc::focusInput()
{
    refreshVariables();
    m_input->setFocus();
    m_input->selectAll();
}

void QuickCalc::insert(const QString& text)
{
    m_input->insert(text);
    m_input->setFocus();
}

void QuickCalc::wrap(const QString& function)
{
    const QString e = m_input->text().trimmed();
    m_input->setText(QStringLiteral("%1(%2)").arg(function, e.isEmpty() ? QStringLiteral("ans") : e));
    evaluate();
}

void QuickCalc::evaluate()
{
    const QString expression = m_input->text().trimmed();
    if (expression.isEmpty())
        return;
    QString error;
    const auto v = Calc::shared().evaluate(expression, &error);
    if (!v) {
        m_result->setText(tr("Error: %1").arg(error));
        return;
    }
    showResult(expression, Calc::format(*v));
    m_lastResult = Calc::formatInput(*v);
    if (expression.contains(QLatin1Char('='))) {
        Calc::shared().save();
        refreshVariables();
    }
}

void QuickCalc::showResult(const QString& expression, const QString& result)
{
    m_result->setText(result);
    auto* item = new QListWidgetItem(QStringLiteral("%1\n    = %2").arg(expression, result));
    item->setData(Qt::UserRole, expression);
    m_history->addItem(item);
    m_history->scrollToBottom();
    m_input->setText(result);
    m_input->selectAll();
}

void QuickCalc::refreshVariables()
{
    m_variables->clear();
    for (const auto& [name, v] : Calc::shared().variables()) {
        if (name == QLatin1String("ANS"))
            continue;
        auto* item = new QListWidgetItem(QStringLiteral("%1 = %2").arg(name.toLower(), Calc::format(v, 6)));
        item->setData(Qt::UserRole, name);
        m_variables->addItem(item);
    }
}

void QuickCalc::editVariable(const QString& name)
{
    QDialog dialog(this);
    dialog.setWindowTitle(name.isEmpty() ? tr("New Variable") : tr("Edit Variable"));
    auto* form = new QFormLayout(&dialog);
    auto* nameEdit = new QLineEdit(name.toLower(), &dialog);
    auto* valueEdit = new QLineEdit(&dialog);
    if (!name.isEmpty()) {
        const auto it = Calc::shared().variables().find(name);
        if (it != Calc::shared().variables().end())
            valueEdit->setText(Calc::format(it->second));
    }
    valueEdit->setPlaceholderText(tr("Number, point [E,N] or expression"));
    form->addRow(tr("Name"), nameEdit);
    form->addRow(tr("Value"), valueEdit);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted)
        return;
    const QString newName = nameEdit->text().trimmed();
    static const QRegularExpression valid(QStringLiteral("^[A-Za-z_][A-Za-z0-9_]*$"));
    if (!valid.match(newName).hasMatch()) {
        QMessageBox::warning(this, tr("Variables"), tr("Use letters, digits and _ in the name (start with a letter)."));
        return;
    }
    QString error;
    const auto v = Calc::shared().evaluate(valueEdit->text(), &error);
    if (!v) {
        QMessageBox::warning(this, tr("Variables"), tr("Error: %1").arg(error));
        return;
    }
    if (!name.isEmpty())
        Calc::shared().variables().erase(name);
    Calc::shared().variables()[newName.toUpper()] = *v;
    Calc::shared().save();
    refreshVariables();
}

void QuickCalc::refreshUnits()
{
    const auto& list = unitsOf(m_unitType->currentIndex());
    const QSignalBlocker b1(m_unitFrom), b2(m_unitTo);
    m_unitFrom->clear();
    m_unitTo->clear();
    for (const Unit& u : list) {
        m_unitFrom->addItem(tr(u.name));
        m_unitTo->addItem(tr(u.name));
    }
    m_unitTo->setCurrentIndex(list.size() > 1 ? 1 : 0);
    convertUnits();
}

void QuickCalc::convertUnits()
{
    const auto& list = unitsOf(m_unitType->currentIndex());
    const int from = m_unitFrom->currentIndex(), to = m_unitTo->currentIndex();
    if (from < 0 || to < 0 || from >= int(list.size()) || to >= int(list.size()))
        return;
    QString text = m_unitValue->text().trimmed();
    text.replace(QLatin1Char(','), QLatin1Char('.'));
    Calc scratch; // não mexe no ANS da calculadora
    const auto v = scratch.evaluate(text);
    if (!v || v->point) {
        m_unitResult->clear();
        return;
    }
    m_unitResult->setText(Calc::format(CalcValue::number(v->x * list[from].factor / list[to].factor), 8));
}
