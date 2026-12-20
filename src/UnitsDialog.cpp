#include "UnitsDialog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QRadioButton>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace {

constexpr double kPiD = 3.14159265358979323846;

// Direction Control: direção do ângulo zero (ANGBASE).
bool editDirection(double& angbase, QWidget* parent)
{
    QDialog d(parent);
    d.setWindowTitle(QObject::tr("Direction Control"));
    auto* lay = new QVBoxLayout(&d);
    auto* box = new QGroupBox(QObject::tr("Base Angle"), &d);
    auto* g = new QVBoxLayout(box);
    const char* names[] = {QT_TR_NOOP("East"), QT_TR_NOOP("North"), QT_TR_NOOP("West"), QT_TR_NOOP("South"), QT_TR_NOOP("Other")};
    QRadioButton* r[5];
    for (int k = 0; k < 5; ++k) {
        r[k] = new QRadioButton(QObject::tr(names[k]), box);
        g->addWidget(r[k]);
    }
    auto* other = new QDoubleSpinBox(box);
    other->setRange(-360.0, 360.0);
    other->setDecimals(6);
    other->setSuffix(QStringLiteral("°"));
    g->addWidget(other);
    lay->addWidget(box);
    const double deg = angbase * 180.0 / kPiD;
    int pick = 4;
    for (int k = 0; k < 4; ++k)
        if (std::abs(deg - 90.0 * k) < 1e-9)
            pick = k;
    r[pick]->setChecked(true);
    other->setValue(deg);
    other->setEnabled(pick == 4);
    QObject::connect(r[4], &QRadioButton::toggled, other, &QWidget::setEnabled);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &d);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    lay->addWidget(buttons);
    if (d.exec() != QDialog::Accepted)
        return false;
    double out = other->value();
    for (int k = 0; k < 4; ++k)
        if (r[k]->isChecked())
            out = 90.0 * k;
    angbase = out * kPiD / 180.0;
    return true;
}

} // namespace

bool editDrawingUnits(DrawingUnits& units, QWidget* parent)
{
    DrawingUnits u = units;
    QDialog d(parent);
    d.setWindowTitle(QObject::tr("Drawing Units"));
    auto* lay = new QVBoxLayout(&d);
    auto* top = new QHBoxLayout;
    // Comprimento
    auto* lenBox = new QGroupBox(QObject::tr("Length"), &d);
    auto* lg = new QGridLayout(lenBox);
    auto* lenType = new QComboBox(lenBox);
    for (int k = 1; k <= 5; ++k)
        lenType->addItem(units::lengthTypeName(k), k);
    auto* lenPrec = new QComboBox(lenBox);
    lg->addWidget(new QLabel(QObject::tr("Type:"), lenBox), 0, 0);
    lg->addWidget(lenType, 1, 0);
    lg->addWidget(new QLabel(QObject::tr("Precision:"), lenBox), 2, 0);
    lg->addWidget(lenPrec, 3, 0);
    top->addWidget(lenBox);
    // Ângulo
    auto* angBox = new QGroupBox(QObject::tr("Angle"), &d);
    auto* ag = new QGridLayout(angBox);
    auto* angType = new QComboBox(angBox);
    for (int k = 0; k <= 4; ++k)
        angType->addItem(units::angleTypeName(k), k);
    auto* angPrec = new QComboBox(angBox);
    auto* clockwise = new QCheckBox(QObject::tr("Clockwise"), angBox);
    ag->addWidget(new QLabel(QObject::tr("Type:"), angBox), 0, 0);
    ag->addWidget(angType, 1, 0);
    ag->addWidget(new QLabel(QObject::tr("Precision:"), angBox), 2, 0);
    ag->addWidget(angPrec, 3, 0);
    ag->addWidget(clockwise, 4, 0);
    top->addWidget(angBox);
    lay->addLayout(top);
    // Inserção
    auto* insBox = new QGroupBox(QObject::tr("Insertion scale"), &d);
    auto* ig = new QVBoxLayout(insBox);
    ig->addWidget(new QLabel(QObject::tr("Units to scale inserted content:"), insBox));
    auto* ins = new QComboBox(insBox);
    for (int k = 0; k < units::insUnitsCount(); ++k)
        ins->addItem(units::insUnitsName(k), k);
    ig->addWidget(ins);
    lay->addWidget(insBox);
    // Exemplo
    auto* sampleBox = new QGroupBox(QObject::tr("Sample Output"), &d);
    auto* sg = new QVBoxLayout(sampleBox);
    auto* sample = new QLabel(sampleBox);
    sample->setTextInteractionFlags(Qt::TextSelectableByMouse);
    sg->addWidget(sample);
    lay->addWidget(sampleBox);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &d);
    QPushButton* dir = buttons->addButton(QObject::tr("Direction..."), QDialogButtonBox::ActionRole);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    lay->addWidget(buttons);

    bool filling = false;
    // Cada precisão mostrada como no AutoCAD: 0, 0.0, 0.00... ou 0, 1/2, 1/4...
    auto fillPrecisions = [&] {
        filling = true;
        lenPrec->clear();
        for (int k = 0; k <= 8; ++k) {
            DrawingUnits t = u;
            t.luprec = k;
            const bool fractions = u.lunits == 4 || u.lunits == 5;
            lenPrec->addItem(fractions && k > 0 ? QStringLiteral("0 1/%1").arg(1 << k) : units::formatLength(0.0, t), k);
        }
        lenPrec->setCurrentIndex(std::clamp(u.luprec, 0, 8));
        angPrec->clear();
        for (int k = 0; k <= 8; ++k) {
            DrawingUnits t = u;
            t.auprec = k;
            const QString a = units::formatAngle(0.0, t);
            angPrec->addItem(u.aunits == 4 ? QStringLiteral("N %1 E").arg(a) : a, k);
        }
        angPrec->setCurrentIndex(std::clamp(u.auprec, 0, 8));
        filling = false;
    };
    auto updateSample = [&] {
        sample->setText(QStringLiteral("%1,%2,%3\n%4<%5")
                            .arg(units::formatLength(1.5, u), units::formatLength(2.0039, u), units::formatLength(0.0, u),
                                 units::formatLength(3.0, u), units::formatDirection(45.0 * kPiD / 180.0, u)));
    };
    auto refresh = [&] {
        fillPrecisions();
        updateSample();
    };
    lenType->setCurrentIndex(std::clamp(u.lunits, 1, 5) - 1);
    angType->setCurrentIndex(std::clamp(u.aunits, 0, 4));
    clockwise->setChecked(u.clockwise);
    ins->setCurrentIndex(std::clamp(u.insunits, 0, units::insUnitsCount() - 1));
    refresh();
    QObject::connect(lenType, &QComboBox::currentIndexChanged, &d, [&](int i) { u.lunits = i + 1; refresh(); });
    QObject::connect(angType, &QComboBox::currentIndexChanged, &d, [&](int i) { u.aunits = i; refresh(); });
    QObject::connect(lenPrec, &QComboBox::currentIndexChanged, &d, [&](int i) { if (!filling && i >= 0) { u.luprec = i; updateSample(); } });
    QObject::connect(angPrec, &QComboBox::currentIndexChanged, &d, [&](int i) { if (!filling && i >= 0) { u.auprec = i; updateSample(); } });
    QObject::connect(clockwise, &QCheckBox::toggled, &d, [&](bool on) { u.clockwise = on; updateSample(); });
    QObject::connect(ins, &QComboBox::currentIndexChanged, &d, [&](int i) { u.insunits = i; });
    QObject::connect(dir, &QPushButton::clicked, &d, [&] { if (editDirection(u.angbase, &d)) updateSample(); });
    if (d.exec() != QDialog::Accepted)
        return false;
    units = u;
    return true;
}
