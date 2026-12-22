// SURVEYTOOLS: caderneta de campo da poligonal e das irradiações; calcula o fechamento, ajusta
// e gera os pontos COGO (CivilSurvey.cpp faz o cálculo).
#include "MainWindow.h"

#include "CivilDesign.h"
#include "CivilSurvey.h"
#include "CommandLine.h"
#include "Document.h"
#include "LandXml.h"

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSplitter>
#include <QTabWidget>
#include <QTableWidget>
#include <QVBoxLayout>

namespace {
QDoubleSpinBox* coord(QWidget* parent, double v)
{
    auto* s = new QDoubleSpinBox(parent);
    s->setRange(-1e8, 1e8);
    s->setDecimals(3);
    s->setValue(v);
    return s;
}
QString cell(const QTableWidget* t, int r, int c) { return t->item(r, c) ? t->item(r, c)->text().trimmed() : QString(); }
double cellNum(const QTableWidget* t, int r, int c)
{
    bool ok = false;
    const double v = QLocale::c().toDouble(cell(t, r, c), &ok);
    return ok ? v : 0;
}
void setRow(QTableWidget* t, int r, const QStringList& values)
{
    for (int c = 0; c < values.size() && c < t->columnCount(); ++c)
        t->setItem(r, c, new QTableWidgetItem(values[c]));
}
QString num(double v) { return v == 0 ? QString() : QString::number(v, 'f', 3); }
} // namespace

void MainWindow::civSurveyTools()
{
    // Levantamentos do desenho (para editar) ou um novo.
    std::vector<std::pair<QString, QString>> existing;
    for (const auto& [f, x] : m_doc->civilData())
        if (survey::isSurvey(x)) {
            survey::Survey s;
            if (survey::surveyOf(x, s))
                existing.push_back({f, s.name});
        }
    QDialog dlg(this);
    dlg.setWindowTitle(tr("Survey Tools - Traverse and Shots"));
    dlg.resize(900, 720);
    auto* lay = new QVBoxLayout(&dlg);
    auto* head = new QHBoxLayout;
    auto* which = new QComboBox(&dlg);
    which->addItem(tr("<new traverse>"), QString());
    for (const auto& [f, n] : existing)
        which->addItem(n, f);
    auto* name = new QLineEdit(&dlg);
    head->addWidget(new QLabel(tr("Survey:"), &dlg));
    head->addWidget(which, 1);
    head->addWidget(new QLabel(tr("Name:"), &dlg));
    head->addWidget(name, 1);
    lay->addLayout(head);

    auto* known = new QGroupBox(tr("Known data"), &dlg);
    auto* kf = new QFormLayout(known);
    auto* mode = new QComboBox(known);
    mode->addItems({tr("Closed loop (returns to the first station)"), tr("Open (optionally ending on a known point)")});
    auto* sE = coord(known, 0), *sN = coord(known, 0), *sZ = coord(known, 0);
    auto* startRow = new QHBoxLayout;
    for (auto* w : {sE, sN, sZ})
        startRow->addWidget(w);
    auto* az = new QLineEdit(known);
    az->setPlaceholderText(QStringLiteral("123°45'30\""));
    auto* hasEnd = new QCheckBox(tr("Known end point (E, N, Z):"), known);
    auto* eE = coord(known, 0), *eN = coord(known, 0), *eZ = coord(known, 0);
    auto* endRow = new QHBoxLayout;
    endRow->addWidget(hasEnd);
    for (auto* w : {eE, eN, eZ})
        endRow->addWidget(w);
    auto* adjust = new QCheckBox(tr("Adjust (angles evenly, coordinates by the compass rule)"), known);
    kf->addRow(tr("Traverse:"), mode);
    kf->addRow(tr("First station (E, N, Z):"), startRow);
    kf->addRow(tr("Azimuth first → second station:"), az);
    kf->addRow(QString(), endRow);
    kf->addRow(QString(), adjust);
    lay->addWidget(known);

    auto* split = new QSplitter(Qt::Vertical, &dlg);
    auto* tabs = new QTabWidget(split);
    auto* stations = new QTableWidget(0, 7, tabs);
    stations->setHorizontalHeaderLabels({tr("Station"), tr("Horizontal angle"), tr("Distance to next (m)"), tr("Zenith angle"), tr("Instr. height"),
                                         tr("Target height"), tr("Description")});
    auto* shots = new QTableWidget(0, 9, tabs);
    shots->setHorizontalHeaderLabels({tr("Point"), tr("Station"), tr("Backsight"), tr("Horizontal angle"), tr("Distance (m)"), tr("Zenith angle"),
                                      tr("Instr. height"), tr("Target height"), tr("Description")});
    for (auto* t : {stations, shots})
        t->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    tabs->addTab(stations, tr("Traverse stations"));
    tabs->addTab(shots, tr("Shots (radiations)"));
    auto* report = new QPlainTextEdit(split);
    report->setReadOnly(true);
    split->addWidget(tabs);
    split->addWidget(report);
    split->setStretchFactor(0, 3);
    split->setStretchFactor(1, 1);
    lay->addWidget(split, 1);
    auto* help = new QLabel(tr("Angles clockwise from the backsight (the previous station; at the first station of a closed loop, from the last one). "
                               "Distance is horizontal, or slope when a zenith angle is given. Angles as 123°45'30\" or decimal degrees."),
                            &dlg);
    help->setWordWrap(true);
    lay->addWidget(help);

    auto* rowButtons = new QHBoxLayout;
    auto addButton = [&](const QString& text, auto fn) {
        auto* b = new QPushButton(text, &dlg);
        rowButtons->addWidget(b);
        connect(b, &QPushButton::clicked, &dlg, fn);
        return b;
    };
    auto current = [&] { return tabs->currentIndex() == 0 ? stations : shots; };
    addButton(tr("Add Row"), [&] {
        QTableWidget* t = current();
        const int r = t->currentRow() < 0 ? t->rowCount() : t->currentRow() + 1;
        t->insertRow(r);
        if (t == stations)
            setRow(t, r, {QStringLiteral("E%1").arg(t->rowCount())});
        else
            setRow(t, r, {QString::number(r + 1), r > 0 ? cell(t, r - 1, 1) : cell(stations, 0, 0)});
    });
    addButton(tr("Delete Row"), [&] {
        QTableWidget* t = current();
        if (t->currentRow() >= 0)
            t->removeRow(t->currentRow());
    });
    addButton(tr("Paste from Spreadsheet"), [&] {
        // Linhas separadas por tabulação (Excel), na ordem das colunas, a partir da linha atual.
        QTableWidget* t = current();
        int r = std::max(0, t->currentRow());
        for (const QString& line : QApplication::clipboard()->text().split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
            if (r >= t->rowCount())
                t->insertRow(r);
            setRow(t, r++, line.split(QLatin1Char('\t')));
        }
    });
    rowButtons->addStretch();
    auto* calc = addButton(tr("Calculate"), [] {});
    lay->addLayout(rowButtons);
    auto* box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    connect(box, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    lay->addWidget(box);

    auto read = [&] {
        survey::Survey s;
        s.name = name->text().trimmed().isEmpty() ? tr("Traverse") : name->text().trimmed();
        s.closedLoop = mode->currentIndex() == 0;
        s.startE = sE->value();
        s.startN = sN->value();
        s.startZ = sZ->value();
        s.startAzimuth = az->text();
        s.hasEnd = hasEnd->isChecked();
        s.endE = eE->value();
        s.endN = eN->value();
        s.endZ = eZ->value();
        s.adjust = adjust->isChecked();
        for (int r = 0; r < stations->rowCount(); ++r) {
            if (cell(stations, r, 0).isEmpty())
                continue;
            survey::Observation o;
            o.name = cell(stations, r, 0);
            o.angle = cell(stations, r, 1);
            o.distance = cellNum(stations, r, 2);
            o.zenith = cell(stations, r, 3);
            o.hi = cellNum(stations, r, 4);
            o.ht = cellNum(stations, r, 5);
            o.desc = cell(stations, r, 6);
            s.stations.push_back(o);
        }
        for (int r = 0; r < shots->rowCount(); ++r) {
            if (cell(shots, r, 0).isEmpty())
                continue;
            survey::Observation o;
            o.name = cell(shots, r, 0);
            o.station = cell(shots, r, 1);
            o.backsight = cell(shots, r, 2);
            o.angle = cell(shots, r, 3);
            o.distance = cellNum(shots, r, 4);
            o.zenith = cell(shots, r, 5);
            o.hi = cellNum(shots, r, 6);
            o.ht = cellNum(shots, r, 7);
            o.desc = cell(shots, r, 8);
            s.shots.push_back(o);
        }
        return s;
    };
    auto load = [&](const survey::Survey& s) {
        name->setText(s.name);
        mode->setCurrentIndex(s.closedLoop ? 0 : 1);
        sE->setValue(s.startE);
        sN->setValue(s.startN);
        sZ->setValue(s.startZ);
        az->setText(s.startAzimuth);
        hasEnd->setChecked(s.hasEnd);
        eE->setValue(s.endE);
        eN->setValue(s.endN);
        eZ->setValue(s.endZ);
        adjust->setChecked(s.adjust);
        stations->setRowCount(int(s.stations.size()));
        for (int r = 0; r < int(s.stations.size()); ++r) {
            const auto& o = s.stations[size_t(r)];
            setRow(stations, r, {o.name, o.angle, num(o.distance), o.zenith, num(o.hi), num(o.ht), o.desc});
        }
        shots->setRowCount(int(s.shots.size()));
        for (int r = 0; r < int(s.shots.size()); ++r) {
            const auto& o = s.shots[size_t(r)];
            setRow(shots, r, {o.name, o.station, o.backsight, o.angle, num(o.distance), o.zenith, num(o.hi), num(o.ht), o.desc});
        }
    };
    auto calculate = [&] {
        const survey::Result r = survey::compute(read());
        report->setPlainText(r.ok ? r.report.join(QLatin1Char('\n')) : r.error);
    };
    connect(calc, &QPushButton::clicked, &dlg, calculate);
    auto pick = [&] {
        const QString f = which->currentData().toString();
        survey::Survey s;
        if (f.isEmpty() || !survey::surveyOf(m_doc->civilData().at(f), s)) {
            QStringList taken;
            for (const auto& e : existing)
                taken << e.second;
            s = survey::Survey();
            s.name = civildesign::uniqueName(tr("Traverse"), taken);
            s.startAzimuth = QStringLiteral("0°00'00\"");
            for (int i = 1; i <= 4; ++i)
                s.stations.push_back({QStringLiteral("E%1").arg(i), {}, {}, {}, 0, {}, 0, 0, {}});
        }
        load(s);
        calculate();
    };
    connect(which, &QComboBox::currentIndexChanged, &dlg, pick);
    which->setCurrentIndex(existing.empty() ? 0 : 1);
    pick();
    if (dlg.exec() != QDialog::Accepted)
        return;
    const survey::Survey s = read();
    const survey::Result r = survey::compute(s);
    if (!r.ok) {
        m_commandLine->print(tr("SURVEYTOOLS: %1").arg(r.error));
        return;
    }
    const QString old = which->currentData().toString();
    const QString file = survey::surveyFile(s.name);
    if (file != old && m_doc->civilData().count(file)) {
        m_commandLine->print(tr("There is already a survey named \"%1\".").arg(s.name));
        return;
    }
    std::map<QString, QByteArray> changes;
    if (!old.isEmpty() && old != file) {
        changes[old] = QByteArray();
        survey::Survey before;
        if (survey::surveyOf(m_doc->civilData().at(old), before))
            changes[civildesign::fileName(QStringLiteral("Points"), before.name)] = QByteArray();
    }
    changes[file] = survey::surveyXml(s);
    std::vector<civildesign::CogoPoint> pts;
    for (const survey::Point& p : r.points)
        pts.push_back({p.name, p.e, p.n, p.hasZ ? p.z : 0.0, p.desc});
    changes[civildesign::fileName(QStringLiteral("Points"), s.name)] = civildesign::pointsXml(s.name, pts);
    if (!applyCivil(changes, tr("Survey Tools"), true))
        return;
    for (const QString& line : r.report)
        m_commandLine->print(line);
    m_commandLine->print(tr("Point group \"%1\": %2 point(s).").arg(s.name).arg(pts.size()));
}
