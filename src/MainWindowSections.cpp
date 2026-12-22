// Sample lines e vistas de seção (CREATESAMPLELINES, EDITSAMPLELINES, CREATESECTIONVIEW,
// CREATEMULTIPLESECTIONVIEW, EDITSECTIONVIEW). Os objetos e o desenho ficam em CivilSections.cpp.
#include "MainWindow.h"

#include "CivilDesign.h"
#include "CivilSections.h"
#include "CivilStyles.h"
#include "CommandLine.h"
#include "Document.h"
#include "LandXml.h"
#include "ToolManager.h"

#include <QCheckBox>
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
#include <QListWidget>
#include <QPushButton>
#include <QSpinBox>
#include <QTableWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <memory>

namespace {
QDoubleSpinBox* dspin(QWidget* parent, double lo, double hi, int decimals, double value, const QString& suffix = QString())
{
    auto* s = new QDoubleSpinBox(parent);
    QLocale c = QLocale::c();
    c.setNumberOptions(QLocale::OmitGroupSeparator);
    s->setLocale(c);
    s->setRange(lo, hi);
    s->setDecimals(decimals);
    s->setValue(value);
    if (!suffix.isEmpty())
        s->setSuffix(suffix);
    s->setMinimumWidth(110);
    return s;
}
QDialogButtonBox* buttons(QDialog* dlg)
{
    auto* b = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, dlg);
    QObject::connect(b, &QDialogButtonBox::accepted, dlg, &QDialog::accept);
    QObject::connect(b, &QDialogButtonBox::rejected, dlg, &QDialog::reject);
    return b;
}
// Estaca digitada: "200+10.00" ou metros.
QLineEdit* stationEdit(QWidget* parent, double s)
{
    auto* e = new QLineEdit(civildesign::stationText(s), parent);
    e->setToolTip(QCoreApplication::translate("MainWindow", "Station as 200+10.00 or in meters"));
    return e;
}
double stationOf(const QLineEdit* e, double def)
{
    double s = def;
    return civildesign::parseStation(e->text(), s) ? s : def;
}
} // namespace

QString MainWindow::civPickSampleGroup(const QString& command)
{
    const auto groups = civItemList(QStringLiteral("SampleLines"));
    if (groups.empty()) {
        m_commandLine->print(tr("%1: the drawing has no sample line groups (CREATESAMPLELINES).").arg(command));
        return QString();
    }
    const QString selected = selectedCivilFile(QStringLiteral("SampleLines"));
    if (!selected.isEmpty())
        return selected;
    if (groups.size() == 1)
        return groups.front().first;
    QDialog dlg(this);
    dlg.setWindowTitle(tr("Sample Line Group"));
    auto* form = new QFormLayout(&dlg);
    auto* which = new QComboBox(&dlg);
    for (const auto& [file, n] : groups)
        which->addItem(n, file);
    form->addRow(tr("Sample line group:"), which);
    form->addRow(buttons(&dlg));
    return dlg.exec() == QDialog::Accepted ? which->currentData().toString() : QString();
}

// Janela comum de criar/editar um grupo: alinhamento, nome, superfícies, linhas.
bool MainWindow::civSampleGroupDialog(sections::Group& g, bool create)
{
    const auto aligns = civItemList(QStringLiteral("Alignment"));
    const auto surfaces = civItemList(QStringLiteral("Surface"));
    QDialog dlg(this);
    dlg.setWindowTitle(create ? tr("Create Sample Lines") : tr("Edit Sample Lines"));
    dlg.resize(620, 620);
    auto* lay = new QVBoxLayout(&dlg);
    auto* form = new QFormLayout;
    lay->addLayout(form);
    auto* which = new QComboBox(&dlg);
    for (const auto& [file, n] : aligns)
        which->addItem(n, file);
    which->setCurrentIndex(std::max(0, which->findData(g.alignmentFile)));
    which->setEnabled(create);
    form->addRow(tr("Alignment:"), which);
    auto* name = new QLineEdit(g.name, &dlg);
    form->addRow(tr("Group name:"), name);
    auto* surf = new QListWidget(&dlg);
    surf->setMaximumHeight(90);
    for (const auto& [file, n] : surfaces) {
        auto* it = new QListWidgetItem(n, surf);
        it->setData(Qt::UserRole, file);
        it->setFlags(it->flags() | Qt::ItemIsUserCheckable);
        it->setCheckState(g.surfaceFiles.contains(file) || (create && g.surfaceFiles.isEmpty()) ? Qt::Checked : Qt::Unchecked);
    }
    form->addRow(tr("Sampled surfaces:"), surf);

    // Gerar linhas por intervalo de estacas.
    auto* gen = new QGroupBox(create ? tr("Stations") : tr("Add or replace lines by station range"), &dlg);
    auto* gf = new QFormLayout(gen);
    landxml::Path path;
    auto loadPath = [&] {
        path = landxml::Path();
        const auto it = m_doc->civilData().find(which->currentData().toString());
        if (it != m_doc->civilData().end())
            landxml::path(it->second, path);
    };
    loadPath();
    auto* from = stationEdit(gen, path.staStart);
    auto* to = stationEdit(gen, path.staEnd());
    auto* inc = dspin(gen, 0, 100000, 2, civildesign::kStationLength, QStringLiteral(" m"));
    inc->setToolTip(tr("20 m = every station; 0 = only the range ends"));
    auto* ends = new QCheckBox(tr("Lines at the start and end of the range"), gen);
    ends->setChecked(true);
    auto* left = dspin(gen, 0, 10000, 2, 20, QStringLiteral(" m"));
    auto* right = dspin(gen, 0, 10000, 2, 20, QStringLiteral(" m"));
    gf->addRow(tr("From station:"), from);
    gf->addRow(tr("To station:"), to);
    gf->addRow(tr("Increment:"), inc);
    gf->addRow(QString(), ends);
    gf->addRow(tr("Swath width left:"), left);
    gf->addRow(tr("Swath width right:"), right);
    lay->addWidget(gen);
    connect(which, &QComboBox::currentIndexChanged, &dlg, [&] {
        loadPath();
        from->setText(civildesign::stationText(path.staStart));
        to->setText(civildesign::stationText(path.staEnd()));
    });

    // Tabela das linhas (edição).
    QTableWidget* table = nullptr;
    auto fillTable = [&](const std::vector<sections::SampleLine>& lines) {
        table->setRowCount(0);
        for (const sections::SampleLine& l : lines) {
            const int r = table->rowCount();
            table->insertRow(r);
            table->setItem(r, 0, new QTableWidgetItem(l.name));
            table->setItem(r, 1, new QTableWidgetItem(civildesign::stationText(l.station)));
            table->setItem(r, 2, new QTableWidgetItem(QString::number(l.left, 'f', 2)));
            table->setItem(r, 3, new QTableWidgetItem(QString::number(l.right, 'f', 2)));
            table->item(r, 0)->setData(Qt::UserRole, l.hasView);
            table->item(r, 0)->setData(Qt::UserRole + 1, l.view.x);
            table->item(r, 0)->setData(Qt::UserRole + 2, l.view.y);
        }
    };
    auto readTable = [&] {
        std::vector<sections::SampleLine> out;
        for (int r = 0; r < table->rowCount(); ++r) {
            sections::SampleLine l;
            double s = 0;
            if (!civildesign::parseStation(table->item(r, 1) ? table->item(r, 1)->text() : QString(), s))
                continue;
            l.station = s;
            l.name = table->item(r, 0) ? table->item(r, 0)->text().trimmed() : QString();
            if (l.name.isEmpty())
                l.name = civildesign::stationText(s);
            l.left = std::max(0.0, table->item(r, 2) ? QLocale::c().toDouble(table->item(r, 2)->text()) : 20.0);
            l.right = std::max(0.0, table->item(r, 3) ? QLocale::c().toDouble(table->item(r, 3)->text()) : 20.0);
            if (table->item(r, 0)) {
                l.hasView = table->item(r, 0)->data(Qt::UserRole).toBool();
                l.view = {table->item(r, 0)->data(Qt::UserRole + 1).toDouble(), table->item(r, 0)->data(Qt::UserRole + 2).toDouble()};
            }
            out.push_back(l);
        }
        sections::sortLines(out);
        return out;
    };
    if (!create) {
        auto* lines = new QGroupBox(tr("Sample lines"), &dlg);
        auto* ll = new QVBoxLayout(lines);
        table = new QTableWidget(0, 4, lines);
        table->setHorizontalHeaderLabels({tr("Name"), tr("Station"), tr("Left (m)"), tr("Right (m)")});
        table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
        ll->addWidget(table, 1);
        auto* row = new QHBoxLayout;
        auto* add = new QPushButton(tr("Add"), lines);
        auto* del = new QPushButton(tr("Remove"), lines);
        auto* addRange = new QPushButton(tr("Add Range"), lines);
        auto* replace = new QPushButton(tr("Replace by Range"), lines);
        row->addWidget(add);
        row->addWidget(del);
        row->addStretch();
        row->addWidget(addRange);
        row->addWidget(replace);
        ll->addLayout(row);
        lay->addWidget(lines, 1);
        fillTable(g.lines);
        connect(add, &QPushButton::clicked, &dlg, [&] {
            auto cur = readTable();
            const double s = cur.empty() ? path.staStart : std::min(path.staEnd(), cur.back().station + inc->value());
            cur.push_back({civildesign::stationText(s), s, left->value(), right->value(), false, {}});
            fillTable(cur);
            table->scrollToBottom();
        });
        connect(del, &QPushButton::clicked, &dlg, [&] {
            std::vector<int> rows;
            for (const QModelIndex& i : table->selectionModel()->selectedRows())
                rows.push_back(i.row());
            if (rows.empty() && table->currentRow() >= 0)
                rows.push_back(table->currentRow());
            std::sort(rows.rbegin(), rows.rend());
            for (int r : rows)
                table->removeRow(r);
        });
        auto range = [&] {
            return sections::stationLines(stationOf(from, path.staStart), stationOf(to, path.staEnd()), inc->value(), left->value(), right->value(),
                                          ends->isChecked());
        };
        connect(addRange, &QPushButton::clicked, &dlg, [&] {
            auto cur = readTable();
            for (const sections::SampleLine& l : range())
                if (std::none_of(cur.begin(), cur.end(), [&](const sections::SampleLine& c) { return std::abs(c.station - l.station) < 1e-4; }))
                    cur.push_back(l);
            sections::sortLines(cur);
            fillTable(cur);
        });
        connect(replace, &QPushButton::clicked, &dlg, [&] { fillTable(range()); });
    } else {
        lay->addStretch();
    }
    lay->addWidget(buttons(&dlg));
    if (dlg.exec() != QDialog::Accepted)
        return false;
    g.alignmentFile = which->currentData().toString();
    g.name = name->text().trimmed();
    if (g.name.isEmpty())
        g.name = civildesign::uniqueName(tr("Sample Line Group"), civNameList(QStringLiteral("SampleLines")));
    g.surfaceFiles.clear();
    for (int i = 0; i < surf->count(); ++i)
        if (surf->item(i)->checkState() == Qt::Checked)
            g.surfaceFiles << surf->item(i)->data(Qt::UserRole).toString();
    if (create)
        g.lines = sections::stationLines(stationOf(from, path.staStart), stationOf(to, path.staEnd()), inc->value(), left->value(), right->value(),
                                         ends->isChecked());
    else
        g.lines = readTable();
    return true;
}

void MainWindow::civCreateSampleLines()
{
    if (civItemList(QStringLiteral("Alignment")).empty()) {
        m_commandLine->print(tr("CREATESAMPLELINES: the drawing has no alignments."));
        return;
    }
    sections::Group g;
    g.alignmentFile = selectedCivilFile(QStringLiteral("Alignment"));
    if (g.alignmentFile.isEmpty())
        g.alignmentFile = civItemList(QStringLiteral("Alignment")).front().first;
    landxml::kindOf(m_doc->civilData().at(g.alignmentFile), &g.name);
    g.name = civildesign::uniqueName(g.name + QStringLiteral(" - SL"), civNameList(QStringLiteral("SampleLines")));
    if (!civSampleGroupDialog(g, true))
        return;
    QStringList taken = civNameList(QStringLiteral("SampleLines"));
    if (taken.contains(g.name, Qt::CaseInsensitive))
        g.name = civildesign::uniqueName(g.name, taken);
    if (!applyCivil({{sections::groupFile(g.name), sections::toXml(g)}}, tr("Create Sample Lines"), true))
        return;
    m_commandLine->print(tr("Sample line group \"%1\" created: %n line(s). Section views: CREATEMULTIPLESECTIONVIEW.", nullptr, int(g.lines.size())).arg(g.name));
}

void MainWindow::civEditSampleLines()
{
    const QString file = civPickSampleGroup(QStringLiteral("EDITSAMPLELINES"));
    if (file.isEmpty())
        return;
    const QByteArray xml = m_doc->civilData().at(file);
    sections::Group g;
    if (!sections::fromXml(xml, g))
        return;
    const QString oldName = g.name;
    if (!civSampleGroupDialog(g, false))
        return;
    std::map<QString, QByteArray> changes;
    QString newFile = file;
    if (g.name != oldName) {
        QStringList taken = civNameList(QStringLiteral("SampleLines"));
        taken.removeAll(oldName);
        if (taken.contains(g.name, Qt::CaseInsensitive))
            g.name = civildesign::uniqueName(g.name, taken);
        newFile = sections::groupFile(g.name);
        changes[file] = QByteArray();
    }
    changes[newFile] = civilstyle::carry(xml, sections::toXml(g));
    if (!applyCivil(changes, tr("Edit Sample Lines"), false))
        return;
    m_commandLine->print(tr("Sample line group \"%1\": %n line(s).", nullptr, int(g.lines.size())).arg(g.name));
}

void MainWindow::civCreateSectionViews(bool multiple)
{
    const QString cmd = multiple ? QStringLiteral("CREATEMULTIPLESECTIONVIEW") : QStringLiteral("CREATESECTIONVIEW");
    const QString file = civPickSampleGroup(cmd);
    if (file.isEmpty())
        return;
    auto g = std::make_shared<sections::Group>();
    if (!sections::fromXml(m_doc->civilData().at(file), *g) || g->lines.empty()) {
        m_commandLine->print(tr("%1: the group has no sample lines.").arg(cmd));
        return;
    }
    QDialog dlg(this);
    dlg.setWindowTitle(multiple ? tr("Create Multiple Section Views") : tr("Create Section View"));
    auto* form = new QFormLayout(&dlg);
    form->addRow(tr("Sample line group:"), new QLabel(g->name, &dlg));
    QComboBox* line = nullptr;
    if (!multiple) {
        line = new QComboBox(&dlg);
        for (const sections::SampleLine& l : g->lines)
            line->addItem(l.name);
        form->addRow(tr("Sample line:"), line);
    }
    auto* columns = new QSpinBox(&dlg);
    columns->setRange(1, 100);
    columns->setValue(g->columns);
    if (multiple)
        form->addRow(tr("Views per row:"), columns);
    auto* vexag = dspin(&dlg, 0.1, 100, 2, g->vexag);
    form->addRow(tr("Vertical exaggeration:"), vexag);
    auto* gap = dspin(&dlg, 0, 1000, 2, g->gap, QStringLiteral(" m"));
    if (multiple)
        form->addRow(tr("Space between views:"), gap);
    auto* margin = dspin(&dlg, 0, 1000, 2, g->margin, QStringLiteral(" m"));
    form->addRow(tr("Elevation margin above and below:"), margin);
    auto* style = new QComboBox(&dlg);
    style->addItems(civilstyle::names(&m_doc->civilData(), QStringLiteral("SectionView")));
    style->setCurrentIndex(std::max(0, style->findText(g->viewStyle.isEmpty() ? civilstyle::kStandard : g->viewStyle)));
    form->addRow(tr("Section view style:"), style);
    form->addRow(buttons(&dlg));
    if (dlg.exec() != QDialog::Accepted)
        return;
    g->columns = columns->value();
    g->vexag = vexag->value();
    g->gap = gap->value();
    g->margin = margin->value();
    g->viewStyle = style->currentText() == civilstyle::kStandard ? QString() : style->currentText();
    const int index = line ? line->currentIndex() : -1;
    const QByteArray original = m_doc->civilData().at(file);
    ToolManager::CivilPick pick;
    pick.prompt = [multiple] {
        return multiple ? tr("Select the upper left corner of the section views:") : tr("Select the section view origin (lower left corner):");
    };
    auto place = [g, index, multiple](const WorldPoint& p) {
        sections::Group t = *g;
        if (multiple) {
            t.placed = true;
            t.origin = p;
            for (sections::SampleLine& l : t.lines)
                l.hasView = false;
        } else {
            t.lines[size_t(index)].hasView = true;
            t.lines[size_t(index)].view = p;
        }
        return t;
    };
    pick.point = [this, file, original, place, multiple](const WorldPoint& p, double) {
        m_tools->endCivilPick();
        const sections::Group t = place(p);
        if (!applyCivil({{file, civilstyle::carry(original, sections::toXml(t))}},
                        multiple ? tr("Create Multiple Section Views") : tr("Create Section View"), true))
            return;
        m_commandLine->print(tr("Section views of \"%1\" placed.").arg(t.name));
    };
    pick.preview = [this, place](const WorldPoint& cursor, std::vector<EntityPtr>& out) {
        const sections::Group t = place(cursor);
        for (const auto& [corner, v] : sections::views(t, m_doc->civilData())) {
            const double w = v.left + v.right, h = sections::viewHeight(v);
            out.push_back(std::make_shared<PolylineEntity>(
                std::vector<WorldPoint>{corner, {corner.x + w, corner.y}, {corner.x + w, corner.y + h}, {corner.x, corner.y + h}}, true));
            if (out.size() > 400)
                break;
        }
    };
    showDrawing();
    m_tools->startCivilPick(std::move(pick));
}

void MainWindow::civEditSectionView()
{
    const QString file = civPickSampleGroup(QStringLiteral("EDITSECTIONVIEW"));
    if (file.isEmpty())
        return;
    const QByteArray xml = m_doc->civilData().at(file);
    sections::Group g;
    if (!sections::fromXml(xml, g))
        return;
    QDialog dlg(this);
    dlg.setWindowTitle(tr("Section View Properties"));
    auto* form = new QFormLayout(&dlg);
    form->addRow(tr("Sample line group:"), new QLabel(g.name, &dlg));
    auto* placed = new QCheckBox(tr("Show the section views"), &dlg);
    placed->setChecked(g.placed || std::any_of(g.lines.begin(), g.lines.end(), [](const sections::SampleLine& l) { return l.hasView; }));
    form->addRow(QString(), placed);
    auto* columns = new QSpinBox(&dlg);
    columns->setRange(1, 100);
    columns->setValue(g.columns);
    form->addRow(tr("Views per row:"), columns);
    auto* vexag = dspin(&dlg, 0.1, 100, 2, g.vexag);
    form->addRow(tr("Vertical exaggeration:"), vexag);
    auto* gap = dspin(&dlg, 0, 1000, 2, g.gap, QStringLiteral(" m"));
    form->addRow(tr("Space between views:"), gap);
    auto* margin = dspin(&dlg, 0, 1000, 2, g.margin, QStringLiteral(" m"));
    form->addRow(tr("Elevation margin above and below:"), margin);
    auto* style = new QComboBox(&dlg);
    style->addItems(civilstyle::names(&m_doc->civilData(), QStringLiteral("SectionView")));
    style->setCurrentIndex(std::max(0, style->findText(g.viewStyle.isEmpty() ? civilstyle::kStandard : g.viewStyle)));
    auto* styleRow = new QHBoxLayout;
    styleRow->addWidget(style, 1);
    auto* editStyle = new QPushButton(tr("Edit..."), &dlg);
    styleRow->addWidget(editStyle);
    form->addRow(tr("Section view style:"), styleRow);
    auto* resetViews = new QCheckBox(tr("Put views moved one by one back in the grid"), &dlg);
    form->addRow(QString(), resetViews);
    form->addRow(buttons(&dlg));
    std::map<QString, QByteArray> changes;
    connect(editStyle, &QPushButton::clicked, &dlg, [&] {
        const QString n = civEditStyle(QStringLiteral("SectionView"), style->currentText(), changes);
        if (n.isEmpty())
            return;
        style->clear();
        style->addItems(civilstyle::names(&m_doc->civilData(), QStringLiteral("SectionView")));
        for (const civilstyle::Style& s : civilstyle::load(changes.at(civilstyle::kFile)))
            if (s.kind == QLatin1String("SectionView") && style->findText(s.name) < 0)
                style->addItem(s.name);
        style->setCurrentIndex(std::max(0, style->findText(n)));
    });
    if (dlg.exec() != QDialog::Accepted)
        return;
    g.columns = columns->value();
    g.vexag = vexag->value();
    g.gap = gap->value();
    g.margin = margin->value();
    g.viewStyle = style->currentText() == civilstyle::kStandard ? QString() : style->currentText();
    if (!placed->isChecked()) {
        g.placed = false;
        for (sections::SampleLine& l : g.lines)
            l.hasView = false;
    } else if (resetViews->isChecked()) {
        for (sections::SampleLine& l : g.lines)
            l.hasView = false;
    }
    if (placed->isChecked() && !g.placed && std::none_of(g.lines.begin(), g.lines.end(), [](const sections::SampleLine& l) { return l.hasView; })) {
        m_commandLine->print(tr("EDITSECTIONVIEW: the views were not placed yet. Use CREATEMULTIPLESECTIONVIEW."));
    }
    changes[file] = civilstyle::carry(xml, sections::toXml(g));
    applyCivil(changes, tr("Section View Properties"), false);
}
