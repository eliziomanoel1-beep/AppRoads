#include "CoordSysDialogs.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QPushButton>
#include <QRadioButton>
#include <QSpinBox>
#include <QVBoxLayout>

#include <cmath>

using namespace geo;

namespace {
QString num(double v, int dec)
{
    return QLocale().toString(v, 'f', dec);
}
bool readNumber(const QString& text, double& v)
{
    QString t = text.trimmed();
    t.remove(QLatin1Char(' '));
    bool ok = false;
    v = QLocale().toDouble(t, &ok);
    if (!ok)
        v = QLocale::c().toDouble(t.replace(QLatin1Char(','), QLatin1Char('.')), &ok);
    return ok;
}
} // namespace

// ---------------------------------------------------------------- editor

CoordSystemEditor::CoordSystemEditor(bool allowGeographic, QWidget* parent)
    : QWidget(parent), m_allowGeographic(allowGeographic)
{
    auto* form = new QFormLayout(this);
    form->setContentsMargins(0, 0, 0, 0);
    m_datum = new QComboBox;
    m_datum->addItems(datumNames());
    m_projection = new QComboBox;
    m_projection->addItem(tr("UTM (6° zones)"));
    m_projection->addItem(tr("LTM (1° zones)"));
    if (allowGeographic)
        m_projection->addItem(tr("Latitude / Longitude"));
    m_zone = new QSpinBox;
    m_zone->setRange(1, 60);
    m_hemisphere = new QComboBox;
    m_hemisphere->addItems({tr("South"), tr("North")});
    m_cm = new QDoubleSpinBox;
    m_cm->setRange(-179.5, 179.5);
    m_cm->setDecimals(1);
    m_cm->setSingleStep(1.0);
    m_cm->setSuffix(QStringLiteral("°"));
    m_info = new QLabel;
    m_info->setWordWrap(true);
    form->addRow(tr("Datum:"), m_datum);
    form->addRow(tr("Projection:"), m_projection);
    form->addRow(tr("UTM zone:"), m_zone);
    form->addRow(tr("Central meridian:"), m_cm);
    form->addRow(tr("Hemisphere:"), m_hemisphere);
    form->addRow(m_info);
    for (QComboBox* c : {m_datum, m_projection, m_hemisphere})
        connect(c, &QComboBox::currentIndexChanged, this, [this] {
            updateEnabled();
            emit changed();
        });
    connect(m_zone, &QSpinBox::valueChanged, this, [this] {
        updateEnabled();
        emit changed();
    });
    connect(m_cm, &QDoubleSpinBox::valueChanged, this, [this] {
        updateEnabled();
        emit changed();
    });
    setSystem(CoordSystem());
}

void CoordSystemEditor::setSystem(const CoordSystem& cs)
{
    const QSignalBlocker b1(m_datum), b2(m_projection), b3(m_zone), b4(m_hemisphere), b5(m_cm);
    m_datum->setCurrentIndex(int(cs.datum));
    m_projection->setCurrentIndex(cs.projection == Projection::Geographic && !m_allowGeographic ? 0 : int(cs.projection));
    m_zone->setValue(cs.zone);
    m_hemisphere->setCurrentIndex(cs.south ? 0 : 1);
    m_cm->setValue(cs.centralMeridian);
    updateEnabled();
}

CoordSystem CoordSystemEditor::system() const
{
    CoordSystem cs;
    cs.datum = Datum(m_datum->currentIndex());
    cs.projection = Projection(m_projection->currentIndex());
    cs.zone = m_zone->value();
    cs.south = m_hemisphere->currentIndex() == 0;
    cs.centralMeridian = m_cm->value();
    return cs;
}

void CoordSystemEditor::suggestFromLongitude(double lonDeg)
{
    m_zone->setValue(utmZoneFor(lonDeg));
    m_cm->setValue(ltmCentralMeridianFor(lonDeg));
}

void CoordSystemEditor::updateEnabled()
{
    const CoordSystem cs = system();
    m_zone->setEnabled(cs.projection == Projection::Utm);
    m_cm->setEnabled(cs.projection == Projection::Ltm);
    m_hemisphere->setEnabled(cs.projection != Projection::Geographic);
    if (cs.projection == Projection::Geographic) {
        m_info->setText(tr("Coordinates in degrees (latitude and longitude)."));
        return;
    }
    m_info->setText(tr("Central meridian %1°, scale factor %2, false easting %3 m, false northing %4 m")
                        .arg(num(cs.centralMeridianDeg(), 1), QLocale().toString(cs.scaleFactor(), 'f', 6),
                             num(cs.falseEasting(), 0), num(cs.falseNorthing(), 0)));
}

// ---------------------------------------------------------------- COORDSYS

CoordSysDialog::CoordSysDialog(const QString& currentKey, const WorldPoint& sample, QWidget* parent)
    : QDialog(parent), m_sample(sample)
{
    setWindowTitle(tr("Drawing Coordinate System"));
    auto* layout = new QVBoxLayout(this);
    m_hadSystem = CoordSystem::fromKey(currentKey, m_old);
    auto* current = new QLabel(m_hadSystem ? tr("Current: <b>%1</b>").arg(m_old.name().toHtmlEscaped())
                                           : tr("Current: not set (the drawing has plain coordinates)"));
    layout->addWidget(current);
    m_editor = new CoordSystemEditor(false, this);
    if (m_hadSystem)
        m_editor->setSystem(m_old);
    layout->addWidget(m_editor);

    auto* hint = new QHBoxLayout;
    auto* lonEdit = new QLineEdit;
    lonEdit->setPlaceholderText(tr("e.g. -46.6 or 46°38'W"));
    auto* lonButton = new QPushButton(tr("Find zone"));
    hint->addWidget(new QLabel(tr("Longitude of the area:")));
    hint->addWidget(lonEdit, 1);
    hint->addWidget(lonButton);
    layout->addLayout(hint);
    connect(lonButton, &QPushButton::clicked, this, [this, lonEdit] {
        double lon = 0;
        if (parseAngle(lonEdit->text(), lon))
            m_editor->suggestFromLongitude(lon);
    });

    auto* box = new QGroupBox(tr("When changing the system"));
    auto* boxLayout = new QVBoxLayout(box);
    m_keep = new QRadioButton(tr("Only set the system (the coordinates of the objects stay as they are)"));
    m_convert = new QRadioButton(tr("Convert the drawing to the new system (moves every object: datum or zone change)"));
    m_keep->setChecked(true);
    boxLayout->addWidget(m_keep);
    boxLayout->addWidget(m_convert);
    box->setEnabled(m_hadSystem);
    layout->addWidget(box);
    m_preview = new QLabel;
    m_preview->setWordWrap(true);
    layout->addWidget(m_preview);

    auto update = [this] {
        const CoordSystem cs = m_editor->system();
        double lat = 0, lon = 0;
        toGeographic(cs, m_sample, lat, lon);
        QString text = tr("Center of the view: %1  %2").arg(formatDms(lat, true, 2), formatDms(lon, false, 2));
        if (std::abs(lat) > 85 || std::isnan(lat))
            text = tr("The coordinates of the view do not fit this zone.");
        if (m_hadSystem && m_convert->isChecked() && cs != m_old) {
            const WorldPoint to = transform(m_old, cs, m_sample);
            text += QLatin1Char('\n') + tr("A point at the center moves %1 m E and %2 m N.")
                                            .arg(num(to.x - m_sample.x, 3), num(to.y - m_sample.y, 3));
        }
        m_preview->setText(text);
    };
    connect(m_editor, &CoordSystemEditor::changed, this, update);
    connect(m_convert, &QRadioButton::toggled, this, update);
    update();

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);
}

CoordSystem CoordSysDialog::system() const
{
    return m_editor->system();
}

bool CoordSysDialog::convertDrawing() const
{
    return m_hadSystem && m_convert->isChecked() && m_editor->system() != m_old;
}

// ---------------------------------------------------------------- CONVCOORD

CoordConvertDialog::CoordConvertDialog(const CoordSystem* drawing, Actions actions, QWidget* parent)
    : QDialog(parent), m_drawing(drawing), m_actions(std::move(actions))
{
    setWindowTitle(tr("Convert Coordinates"));
    auto* layout = new QVBoxLayout(this);
    auto* row = new QHBoxLayout;
    auto* fromBox = new QGroupBox(tr("From"));
    auto* fromLayout = new QVBoxLayout(fromBox);
    m_from = new CoordSystemEditor(true);
    fromLayout->addWidget(m_from);
    auto* input = new QFormLayout;
    m_a = new QLineEdit;
    m_b = new QLineEdit;
    m_aLabel = new QLabel;
    m_bLabel = new QLabel;
    input->addRow(m_aLabel, m_a);
    input->addRow(m_bLabel, m_b);
    fromLayout->addLayout(input);
    auto* toBox = new QGroupBox(tr("To"));
    auto* toLayout = new QVBoxLayout(toBox);
    m_to = new CoordSystemEditor(true);
    toLayout->addWidget(m_to);
    m_result = new QLabel;
    m_result->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_result->setWordWrap(true);
    toLayout->addWidget(m_result);
    toLayout->addStretch();
    row->addWidget(fromBox);
    row->addWidget(toBox);
    layout->addLayout(row);

    if (m_drawing) {
        m_from->setSystem(*m_drawing);
        CoordSystem geo = *m_drawing;
        geo.projection = Projection::Geographic;
        geo.datum = Datum::Sirgas2000;
        m_to->setSystem(geo);
    }
    auto labels = [this] {
        const bool g = m_from->system().projection == Projection::Geographic;
        m_aLabel->setText(g ? tr("Latitude:") : tr("E (X):"));
        m_bLabel->setText(g ? tr("Longitude:") : tr("N (Y):"));
        m_a->setPlaceholderText(g ? tr("e.g. -23.55 or 23°33'S") : QString());
        m_b->setPlaceholderText(g ? tr("e.g. -46.63 or 46°38'W") : QString());
    };
    labels();
    connect(m_from, &CoordSystemEditor::changed, this, [this, labels] {
        labels();
        convert();
    });
    connect(m_to, &CoordSystemEditor::changed, this, &CoordConvertDialog::convert);
    connect(m_a, &QLineEdit::textChanged, this, &CoordConvertDialog::convert);
    connect(m_b, &QLineEdit::textChanged, this, &CoordConvertDialog::convert);

    auto* buttons = new QHBoxLayout;
    auto* pick = new QPushButton(tr("Pick point in drawing"));
    pick->setEnabled(m_drawing && m_actions.pick);
    pick->setToolTip(m_drawing ? QString() : tr("Set the drawing coordinate system first (COORDSYS)"));
    auto* add = new QPushButton(tr("Add point to drawing"));
    add->setEnabled(m_drawing && m_actions.addPoint);
    auto* close = new QPushButton(tr("Close"));
    buttons->addWidget(pick);
    buttons->addWidget(add);
    buttons->addStretch();
    buttons->addWidget(close);
    layout->addLayout(buttons);
    connect(close, &QPushButton::clicked, this, &QDialog::reject);
    connect(pick, &QPushButton::clicked, this, [this] {
        accept();
        m_actions.pick();
    });
    connect(add, &QPushButton::clicked, this, [this] {
        WorldPoint p;
        if (!m_drawing || !readInput(p))
            return;
        m_actions.addPoint(transform(m_from->system(), *m_drawing, p));
    });
    convert();
}

void CoordConvertDialog::setInput(const CoordSystem& cs, const WorldPoint& p)
{
    m_from->setSystem(cs);
    if (cs.projection == Projection::Geographic) {
        m_a->setText(formatDms(p.y, true, 4));
        m_b->setText(formatDms(p.x, false, 4));
    } else {
        m_a->setText(num(p.x, 3));
        m_b->setText(num(p.y, 3));
    }
    convert();
}

bool CoordConvertDialog::readInput(WorldPoint& out) const
{
    if (m_from->system().projection == Projection::Geographic) {
        double lat = 0, lon = 0;
        if (!parseAngle(m_a->text(), lat) || !parseAngle(m_b->text(), lon) || std::abs(lat) > 90 || std::abs(lon) > 180)
            return false;
        out = {lon, lat};
        return true;
    }
    return readNumber(m_a->text(), out.x) && readNumber(m_b->text(), out.y);
}

void CoordConvertDialog::convert()
{
    WorldPoint p;
    if (!readInput(p)) {
        m_result->setText(tr("Type the coordinates on the left."));
        return;
    }
    const CoordSystem to = m_to->system();
    const WorldPoint r = transform(m_from->system(), to, p);
    double lat = 0, lon = 0;
    CoordSystem from = m_from->system();
    toGeographic(from, p, lat, lon);
    convertDatum(from.datum, to.datum, lat, lon);
    QString text;
    if (to.projection == Projection::Geographic)
        text = tr("Latitude: <b>%1</b><br>Longitude: <b>%2</b><br>(%3 ; %4)")
                   .arg(formatDms(r.y, true, 4), formatDms(r.x, false, 4), QLocale().toString(r.y, 'f', 8),
                        QLocale().toString(r.x, 'f', 8));
    else
        text = tr("E: <b>%1</b><br>N: <b>%2</b><br>Latitude %3, Longitude %4")
                   .arg(num(r.x, 3), num(r.y, 3), formatDms(lat, true, 3), formatDms(lon, false, 3));
    m_result->setText(text);
}
