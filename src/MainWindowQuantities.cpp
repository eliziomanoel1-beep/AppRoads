// Volumes entre superfícies (VOLUMESDASHBOARD), materiais do corredor (COMPUTEMATERIALS),
// quantitativos (QUANTITYTAKEOFF) e verificações de projeto (DESIGNCHECKS).
#include "MainWindow.h"

#include "CivilCorridor.h"
#include "CivilDesign.h"
#include "CivilGrading.h"
#include "CivilQuantities.h"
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
#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QTableWidget>
#include <QTextStream>
#include <QVBoxLayout>

#include <cmath>
#include <set>

namespace {
QString q2(double v) { return QString::number(v, 'f', 2); }
QString q3(double v) { return QString::number(v, 'f', 3); }
QDoubleSpinBox* qspin(QWidget* p, double lo, double hi, double v, int dec, const QString& suffix = QString())
{
    auto* s = new QDoubleSpinBox(p);
    s->setRange(lo, hi);
    s->setDecimals(dec);
    s->setValue(v);
    s->setSuffix(suffix);
    return s;
}
QString tableText(const QTableWidget* t, const QString& sep)
{
    QStringList lines;
    QStringList h;
    for (int c = 0; c < t->columnCount(); ++c)
        h << t->horizontalHeaderItem(c)->text();
    lines << h.join(sep);
    for (int r = 0; r < t->rowCount(); ++r) {
        QStringList row;
        for (int c = 0; c < t->columnCount(); ++c) {
            QString s;
            if (auto* w = qobject_cast<QComboBox*>(t->cellWidget(r, c)))
                s = w->currentText();
            else if (auto* d = qobject_cast<QDoubleSpinBox*>(t->cellWidget(r, c)))
                s = QString::number(d->value(), 'f', d->decimals());
            else if (t->item(r, c))
                s = t->item(r, c)->text();
            row << s;
        }
        lines << row.join(sep);
    }
    return lines.join(QLatin1Char('\n')) + QLatin1Char('\n');
}
QTableWidgetItem* cell(const QString& s, bool number = false)
{
    auto* it = new QTableWidgetItem(s);
    it->setFlags(it->flags() & ~Qt::ItemIsEditable);
    if (number)
        it->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
    return it;
}
} // namespace

void MainWindow::civExportTable(QTableWidget* t, const QString& suggested)
{
    const QString path = QFileDialog::getSaveFileName(this, tr("Export CSV"), suggested + QStringLiteral(".csv"), tr("CSV (*.csv)"));
    if (path.isEmpty())
        return;
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Text)) {
        m_commandLine->print(tr("Could not write %1.").arg(path));
        return;
    }
    f.write("\xEF\xBB\xBF"); // BOM: o Excel reconhece os acentos
    f.write(tableText(t, QStringLiteral(";")).toUtf8());
    m_commandLine->print(tr("Table exported to %1.").arg(path));
}

void MainWindow::civShowTable(const QString& title, const QStringList& headers, const std::vector<QStringList>& rows, const QString& note,
                              const QString& csvName)
{
    QDialog dlg(this);
    dlg.setWindowTitle(title);
    dlg.resize(1000, 600);
    auto* lay = new QVBoxLayout(&dlg);
    if (!note.isEmpty()) {
        auto* l = new QLabel(note, &dlg);
        l->setWordWrap(true);
        l->setTextInteractionFlags(Qt::TextSelectableByMouse);
        lay->addWidget(l);
    }
    auto* t = new QTableWidget(int(rows.size()), int(headers.size()), &dlg);
    t->setHorizontalHeaderLabels(headers);
    t->verticalHeader()->setVisible(false);
    t->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    t->horizontalHeader()->setStretchLastSection(true);
    for (int r = 0; r < int(rows.size()); ++r)
        for (int c = 0; c < int(headers.size()) && c < rows[size_t(r)].size(); ++c) {
            const QString s = rows[size_t(r)][c];
            bool isNum = false;
            s.toDouble(&isNum);
            t->setItem(r, c, cell(s, isNum));
        }
    lay->addWidget(t);
    auto* box = new QDialogButtonBox(QDialogButtonBox::Close, &dlg);
    auto* copy = box->addButton(tr("Copy"), QDialogButtonBox::ActionRole);
    auto* csv = box->addButton(tr("Export CSV..."), QDialogButtonBox::ActionRole);
    QObject::connect(copy, &QPushButton::clicked, &dlg, [t] { QApplication::clipboard()->setText(tableText(t, QStringLiteral("\t"))); });
    QObject::connect(csv, &QPushButton::clicked, &dlg, [this, t, csvName] { civExportTable(t, csvName); });
    QObject::connect(box, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    QObject::connect(box, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    lay->addWidget(box);
    dlg.exec();
}

// ---------------------------------------------------------------- Volumes entre superfícies

void MainWindow::civVolumesDashboard()
{
    const auto surfaces = civItemList(QStringLiteral("Surface"));
    if (surfaces.size() < 2) {
        m_commandLine->print(tr("VOLUMESDASHBOARD: the drawing needs at least two surfaces (existing ground and design)."));
        return;
    }
    QDialog dlg(this);
    dlg.setWindowTitle(tr("Volumes Dashboard"));
    dlg.resize(1100, 420);
    auto* lay = new QVBoxLayout(&dlg);
    auto* note = new QLabel(tr("Each row compares two surfaces: below the base is cut, above is fill. Factors multiply the volumes "
                               "(for example, the fill factor for compaction)."),
                            &dlg);
    note->setWordWrap(true);
    lay->addWidget(note);
    const QStringList headers = {tr("Base surface"), tr("Comparison surface"), tr("Cut factor"), tr("Fill factor"), tr("Cut (m³)"),
                                 tr("Fill (m³)"), tr("Net (m³)"), tr("Area (m²)")};
    auto* t = new QTableWidget(0, int(headers.size()), &dlg);
    t->setHorizontalHeaderLabels(headers);
    t->verticalHeader()->setVisible(false);
    t->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    lay->addWidget(t);
    auto addRow = [this, t, surfaces](int base, int comp) {
        const int r = t->rowCount();
        t->insertRow(r);
        for (int c = 0; c < 2; ++c) {
            auto* cb = new QComboBox(t);
            for (const auto& [f, n] : surfaces)
                cb->addItem(n, f);
            cb->setCurrentIndex(c == 0 ? base : comp);
            t->setCellWidget(r, c, cb);
        }
        t->setCellWidget(r, 2, qspin(t, 0.01, 10, 1.0, 3));
        t->setCellWidget(r, 3, qspin(t, 0.01, 10, 1.0, 3));
        for (int c = 4; c < 8; ++c)
            t->setItem(r, c, cell(QString(), true));
    };
    // Primeira linha: o terreno contra a superfície de projeto (a do corredor ou do grading, se houver).
    std::set<QString> results;
    for (const auto& [f, x] : m_doc->civilData()) {
        corridor::Corridor cd;
        if (corridor::isCorridor(x) && corridor::corridorOf(x, cd) && !cd.resultSurface.isEmpty())
            results.insert(cd.resultSurface);
        grading::Grading g;
        if (grading::isGrading(x) && grading::gradingOf(x, g) && !g.resultSurface.isEmpty())
            results.insert(g.resultSurface);
    }
    int baseRow = 0, compRow = int(surfaces.size()) - 1;
    for (int i = int(surfaces.size()) - 1; i >= 0; --i)
        if (!results.count(surfaces[size_t(i)].first))
            baseRow = i;
    for (int i = 0; i < int(surfaces.size()); ++i)
        if (results.count(surfaces[size_t(i)].first)) {
            compRow = i;
            break;
        }
    if (compRow == baseRow)
        compRow = baseRow == 0 ? 1 : 0;
    addRow(baseRow, compRow);
    auto* buttons = new QHBoxLayout;
    auto* add = new QPushButton(tr("Add Comparison"), &dlg);
    auto* rem = new QPushButton(tr("Remove"), &dlg);
    auto* calc = new QPushButton(tr("Calculate"), &dlg);
    auto* csv = new QPushButton(tr("Export CSV..."), &dlg);
    buttons->addWidget(add);
    buttons->addWidget(rem);
    buttons->addStretch();
    buttons->addWidget(calc);
    buttons->addWidget(csv);
    lay->addLayout(buttons);
    auto* box = new QDialogButtonBox(QDialogButtonBox::Close, &dlg);
    QObject::connect(box, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    QObject::connect(box, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    lay->addWidget(box);
    QObject::connect(add, &QPushButton::clicked, &dlg, [addRow, baseRow, compRow] { addRow(baseRow, compRow); });
    QObject::connect(rem, &QPushButton::clicked, &dlg, [t] {
        if (t->currentRow() >= 0)
            t->removeRow(t->currentRow());
    });
    auto calculate = [this, t] {
        std::map<QString, landxml::Tin> tins;
        auto tinOf = [&](const QString& f) -> const landxml::Tin* {
            auto it = tins.find(f);
            if (it == tins.end()) {
                landxml::Tin tn;
                const auto x = m_doc->civilData().find(f);
                if (x == m_doc->civilData().end() || !landxml::tin(x->second, tn))
                    return nullptr;
                it = tins.emplace(f, std::move(tn)).first;
            }
            return &it->second;
        };
        double tc = 0, tf = 0;
        for (int r = 0; r < t->rowCount(); ++r) {
            const QString b = qobject_cast<QComboBox*>(t->cellWidget(r, 0))->currentData().toString();
            const QString c = qobject_cast<QComboBox*>(t->cellWidget(r, 1))->currentData().toString();
            const double cf = qobject_cast<QDoubleSpinBox*>(t->cellWidget(r, 2))->value();
            const double ff = qobject_cast<QDoubleSpinBox*>(t->cellWidget(r, 3))->value();
            const landxml::Tin* tb = tinOf(b);
            const landxml::Tin* tcmp = tinOf(c);
            if (b == c || !tb || !tcmp) {
                t->item(r, 4)->setText(tr("choose two different surfaces"));
                continue;
            }
            const quantities::Volume v = quantities::surfaceVolume(*tb, *tcmp, cf, ff);
            t->item(r, 4)->setText(q2(v.cut));
            t->item(r, 5)->setText(q2(v.fill));
            t->item(r, 6)->setText(q2(v.fill - v.cut));
            t->item(r, 7)->setText(q2(v.area));
            tc += v.cut;
            tf += v.fill;
            m_commandLine->print(tr("Volume %1 → %2: cut %3 m³, fill %4 m³, net %5 m³ (grid %6 m).")
                                     .arg(qobject_cast<QComboBox*>(t->cellWidget(r, 0))->currentText(),
                                          qobject_cast<QComboBox*>(t->cellWidget(r, 1))->currentText(), q2(v.cut), q2(v.fill), q2(v.fill - v.cut),
                                          q3(v.step)));
        }
    };
    QObject::connect(calc, &QPushButton::clicked, &dlg, calculate);
    QObject::connect(csv, &QPushButton::clicked, &dlg, [this, t] { civExportTable(t, tr("Volumes")); });
    calculate();
    dlg.exec();
}

// ---------------------------------------------------------------- Materiais do corredor

void MainWindow::civComputeMaterials()
{
    const QString file = civChooseItem(tr("Compute Materials"), corridor::isCorridor);
    if (file.isEmpty()) {
        m_commandLine->print(tr("COMPUTEMATERIALS: the drawing has no corridors (CREATECORRIDOR)."));
        return;
    }
    corridor::Corridor cd;
    if (!corridor::corridorOf(m_doc->civilData().at(file), cd))
        return;
    QDialog ask(this);
    ask.setWindowTitle(tr("Compute Materials - %1").arg(cd.name));
    auto* form = new QFormLayout(&ask);
    auto* factor = qspin(&ask, 0.5, 3, 1.25, 3);
    form->addRow(tr("Fill factor (cut volume per m³ of compacted fill):"), factor);
    auto* box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &ask);
    QObject::connect(box, &QDialogButtonBox::accepted, &ask, &QDialog::accept);
    QObject::connect(box, &QDialogButtonBox::rejected, &ask, &QDialog::reject);
    form->addRow(box);
    if (ask.exec() != QDialog::Accepted)
        return;
    const corridor::Result r = corridor::compute(cd, m_doc->civilData());
    if (!r.ok) {
        m_commandLine->print(tr("COMPUTEMATERIALS: %1").arg(r.error));
        return;
    }
    const double ff = factor->value();
    const auto rows = quantities::materials(r, ff);
    std::vector<QStringList> table;
    for (const quantities::MaterialRow& m : rows)
        table.push_back({civildesign::stationText(m.sta), q2(m.cutArea), q2(m.fillArea), q2(m.pavArea), q2(m.cutVol), q2(m.fillVol), q2(m.pavVol),
                         q2(m.cumCut), q2(m.cumFill), q2(m.mass)});
    const quantities::MaterialRow last = rows.empty() ? quantities::MaterialRow() : rows.back();
    const QString note = tr("Corridor \"%1\": cut %2 m³, fill %3 m³ (× %4 = %5 m³ of cut needed), pavement %6 m³. Final mass ordinate %7 m³ (%8).")
                             .arg(cd.name, q2(last.cumCut), q2(last.cumFill), q3(ff), q2(last.cumFill * ff), q2(last.cumPav), q2(last.mass),
                                  last.mass >= 0 ? tr("surplus: borrow not needed, spoil the excess") : tr("deficit: borrow needed"));
    m_commandLine->print(note);
    civShowTable(tr("Compute Materials - %1").arg(cd.name),
                 {tr("Station"), tr("Cut area (m²)"), tr("Fill area (m²)"), tr("Pavement area (m²)"), tr("Cut vol. (m³)"), tr("Fill vol. (m³)"),
                  tr("Pavement vol. (m³)"), tr("Cumulative cut (m³)"), tr("Cumulative fill (m³)"), tr("Mass ordinate (m³)")},
                 table, note, tr("Materials - %1").arg(cd.name));
}

// ---------------------------------------------------------------- Quantitativos

void MainWindow::civQuantityTakeoff()
{
    const auto q = quantities::takeoff(m_doc->civilData());
    if (q.empty()) {
        m_commandLine->print(tr("QUANTITYTAKEOFF: the drawing has no civil objects with quantities."));
        return;
    }
    std::vector<QStringList> rows;
    for (const quantities::Quantity& x : q)
        rows.push_back({x.category, x.item, q2(x.quantity), x.unit});
    m_commandLine->print(tr("Quantity takeoff: %n item(s).", nullptr, int(q.size())));
    civShowTable(tr("Quantity Takeoff"), {tr("Category"), tr("Item"), tr("Quantity"), tr("Unit")}, rows,
                 tr("Lengths are horizontal; volumes by the average end area of the corridor sections."), tr("Quantities"));
}

// ---------------------------------------------------------------- Verificações de projeto

void MainWindow::civDesignChecks()
{
    QDialog ask(this);
    ask.setWindowTitle(tr("Design Checks"));
    auto* form = new QFormLayout(&ask);
    auto* speed = qspin(&ask, 20, 150, 80, 0, QStringLiteral(" km/h"));
    auto* emax = qspin(&ask, 2, 16, 8, 1, QStringLiteral(" %"));
    auto* maxGrade = qspin(&ask, 0.5, 20, 6, 2, QStringLiteral(" %"));
    auto* minGrade = qspin(&ask, 0, 5, 0.5, 2, QStringLiteral(" %"));
    auto* corridors = new QCheckBox(tr("Check the corridor sections (slower)"), &ask);
    corridors->setChecked(true);
    form->addRow(tr("Design speed (alignments without superelevation):"), speed);
    form->addRow(tr("Maximum superelevation:"), emax);
    form->addRow(tr("Maximum grade:"), maxGrade);
    form->addRow(tr("Minimum grade (0 = do not check):"), minGrade);
    form->addRow(corridors);
    auto* info = new QLabel(tr("Minimum radius by DNIT (e max and f max); minimum K of vertical curves by the stopping sight distance "
                               "(0.7 V + V² / 255 f): crest S² / 412, sag S² / (120 + 3.5 S). Pipe networks by their own rules."),
                            &ask);
    info->setWordWrap(true);
    form->addRow(info);
    auto* box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &ask);
    QObject::connect(box, &QDialogButtonBox::accepted, &ask, &QDialog::accept);
    QObject::connect(box, &QDialogButtonBox::rejected, &ask, &QDialog::reject);
    form->addRow(box);
    if (ask.exec() != QDialog::Accepted)
        return;
    quantities::Criteria c;
    c.speed = speed->value();
    c.emax = emax->value();
    c.maxGrade = maxGrade->value();
    c.minGrade = minGrade->value();
    c.corridors = corridors->isChecked();
    const auto issues = quantities::designChecks(m_doc->civilData(), c);
    if (issues.empty()) {
        m_commandLine->print(tr("Design checks: no problems found."));
        return;
    }
    m_commandLine->print(tr("Design checks: %n problem(s) found.", nullptr, int(issues.size())));
    std::vector<QStringList> rows;
    for (const quantities::Issue& i : issues)
        rows.push_back({i.object, i.where, i.message});
    civShowTable(tr("Design Checks"), {tr("Object"), tr("Where"), tr("Problem")}, rows,
                 tr("Minimum radius for %1 km/h with e max %2%: %3 m. Minimum K: crest %4, sag %5.")
                     .arg(c.speed)
                     .arg(c.emax)
                     .arg(q2(corridor::minRadius(c.speed, c.emax)), q2(quantities::minKCrest(c.speed)), q2(quantities::minKSag(c.speed))),
                 tr("Design checks"));
}
