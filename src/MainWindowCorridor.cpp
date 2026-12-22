// Seção-tipo (CREATEASSEMBLY, EDITASSEMBLY), superelevação (SUPERELEVATION), corredor
// (CREATECORRIDOR, EDITCORRIDOR) e interseção (CREATEINTERSECTION, EDITINTERSECTION).
#include "MainWindow.h"

#include "CivilCorridor.h"
#include "CivilDesign.h"
#include "CivilEntity.h"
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
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTabWidget>
#include <QTableWidget>
#include <QVBoxLayout>

#include <cmath>
#include <functional>

namespace {
QDialogButtonBox* okCancelBox(QDialog* dlg)
{
    auto* b = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, dlg);
    QObject::connect(b, &QDialogButtonBox::accepted, dlg, &QDialog::accept);
    QObject::connect(b, &QDialogButtonBox::rejected, dlg, &QDialog::reject);
    return b;
}
QDoubleSpinBox* spin(QWidget* parent, double lo, double hi, double v, int dec, const QString& suffix = QString())
{
    auto* s = new QDoubleSpinBox(parent);
    s->setRange(lo, hi);
    s->setDecimals(dec);
    s->setValue(v);
    if (!suffix.isEmpty())
        s->setSuffix(suffix);
    return s;
}
QString cellText(const QTableWidget* t, int r, int c) { return t->item(r, c) ? t->item(r, c)->text().trimmed() : QString(); }
double cellNum(const QTableWidget* t, int r, int c, double def)
{
    bool ok = false;
    const double v = QLocale::c().toDouble(cellText(t, r, c), &ok);
    return ok ? v : def;
}
QString n3(double v) { return QString::number(v, 'f', 3); }
} // namespace

QString MainWindow::civChooseItem(const QString& title, const std::function<bool(const QByteArray&)>& is)
{
    // O selecionado no desenho, ou o único, ou escolher numa lista.
    for (quint64 id : m_doc->selection())
        if (const EntityPtr e = m_doc->entity(id); e && e->type() == EntityType::Civil) {
            const QString f = static_cast<const CivilEntity&>(*e).file;
            if (const auto it = m_doc->civilData().find(f); it != m_doc->civilData().end() && is(it->second))
                return f;
        }
    std::vector<std::pair<QString, QString>> all;
    for (const auto& [f, x] : m_doc->civilData())
        if (is(x)) {
            QString name;
            landxml::kindOf(x, &name);
            all.push_back({f, name.isEmpty() ? f : name});
        }
    if (all.empty())
        return QString();
    if (all.size() == 1)
        return all.front().first;
    QStringList names;
    for (const auto& a : all)
        names << a.second;
    bool ok = false;
    const QString pick = QInputDialog::getItem(this, title, tr("Object:"), names, 0, false, &ok);
    return ok ? all[size_t(names.indexOf(pick))].first : QString();
}

// ---------------------------------------------------------------- Seção-tipo

bool MainWindow::civAssemblyDialog(corridor::Assembly& a, const QString& title)
{
    QDialog dlg(this);
    dlg.setWindowTitle(title);
    dlg.resize(1180, 540);
    auto* lay = new QVBoxLayout(&dlg);
    auto* top = new QFormLayout;
    auto* name = new QLineEdit(a.name, &dlg);
    auto* sym = new QCheckBox(tr("Symmetric (the left side mirrors the right side)"), &dlg);
    sym->setChecked(a.symmetric);
    top->addRow(tr("Name:"), name);
    top->addRow(QString(), sym);
    lay->addLayout(top);
    auto* tabs = new QTabWidget(&dlg);
    const QStringList headers = {tr("Component"),      tr("Width (m)"),        tr("Slope (%)"),       tr("Depth (m)"), tr("Curb height (m)"),
                                 tr("Ditch fore (H:V)"), tr("Ditch back (H:V)"), tr("Cut slope (H:V)"), tr("Fill slope (H:V)"), tr("Max. width (m)")};
    auto makeTable = [&](const std::vector<corridor::Component>& list) {
        auto* t = new QTableWidget(0, int(headers.size()), tabs);
        t->setHorizontalHeaderLabels(headers);
        t->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
        t->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
        auto addRow = [t](int r, const corridor::Component& c) {
            t->insertRow(r);
            auto* type = new QComboBox(t);
            for (const QString& k : corridor::componentTypes())
                type->addItem(corridor::componentName(k), k);
            type->setCurrentIndex(std::max(0, type->findData(c.type)));
            t->setCellWidget(r, 0, type);
            const double v[] = {c.width, c.slope, c.depth, c.height, c.foreSlope, c.backSlope, c.cutSlope, c.fillSlope, c.maxWidth};
            for (int k = 0; k < 9; ++k)
                t->setItem(r, k + 1, new QTableWidgetItem(QString::number(v[k], 'f', 3)));
        };
        for (const auto& c : list)
            addRow(t->rowCount(), c);
        return std::make_pair(t, addRow);
    };
    auto [right, addRight] = makeTable(a.right);
    auto [left, addLeft] = makeTable(a.left.empty() ? a.right : a.left);
    tabs->addTab(right, tr("Right side (from the centerline out)"));
    tabs->addTab(left, tr("Left side"));
    lay->addWidget(tabs, 1);
    auto updateLeft = [&] { tabs->setTabEnabled(1, !sym->isChecked()); };
    connect(sym, &QCheckBox::toggled, &dlg, updateLeft);
    updateLeft();
    auto* help = new QLabel(tr("Slopes in % (negative falls away from the centerline). Lane slopes follow the superelevation when the corridor uses it. "
                               "Depth: pavement thickness (lanes, shoulders) or ditch depth. Daylight goes last: cut or fill slope to the target surface."),
                            &dlg);
    help->setWordWrap(true);
    lay->addWidget(help);
    auto* row = new QHBoxLayout;
    auto current = [&] { return tabs->currentIndex() == 0 ? right : left; };
    auto button = [&](const QString& text, auto fn) {
        auto* b = new QPushButton(text, &dlg);
        row->addWidget(b);
        connect(b, &QPushButton::clicked, &dlg, fn);
    };
    button(tr("Add Component"), [&] {
        QTableWidget* t = current();
        const int r = t->currentRow() < 0 ? t->rowCount() : t->currentRow() + 1;
        corridor::Component c;
        c.type = QStringLiteral("Shoulder");
        c.width = 2.5;
        c.slope = -5;
        (t == right ? addRight : addLeft)(r, c);
    });
    button(tr("Remove Component"), [&] {
        QTableWidget* t = current();
        if (t->currentRow() >= 0)
            t->removeRow(t->currentRow());
    });
    row->addStretch();
    lay->addLayout(row);
    lay->addWidget(okCancelBox(&dlg));
    if (dlg.exec() != QDialog::Accepted)
        return false;
    auto read = [](QTableWidget* t) {
        std::vector<corridor::Component> out;
        for (int r = 0; r < t->rowCount(); ++r) {
            corridor::Component c;
            if (auto* cb = qobject_cast<QComboBox*>(t->cellWidget(r, 0)))
                c.type = cb->currentData().toString();
            c.width = std::max(0.0, cellNum(t, r, 1, c.width));
            c.slope = cellNum(t, r, 2, c.slope);
            c.depth = std::max(0.0, cellNum(t, r, 3, c.depth));
            c.height = cellNum(t, r, 4, c.height);
            c.foreSlope = std::max(0.0, cellNum(t, r, 5, c.foreSlope));
            c.backSlope = std::max(0.0, cellNum(t, r, 6, c.backSlope));
            c.cutSlope = std::max(0.01, cellNum(t, r, 7, c.cutSlope));
            c.fillSlope = std::max(0.01, cellNum(t, r, 8, c.fillSlope));
            c.maxWidth = std::max(1.0, cellNum(t, r, 9, c.maxWidth));
            out.push_back(c);
        }
        return out;
    };
    a.name = name->text().trimmed().isEmpty() ? tr("Assembly") : name->text().trimmed();
    a.symmetric = sym->isChecked();
    a.right = read(right);
    a.left = a.symmetric ? std::vector<corridor::Component>{} : read(left);
    return true;
}

void MainWindow::civCreateAssembly()
{
    corridor::Assembly a = corridor::defaultAssembly();
    QStringList taken = civNameList(QStringLiteral("Assembly"));
    a.name = civildesign::uniqueName(tr("Assembly"), taken);
    if (!civAssemblyDialog(a, tr("Create Assembly")))
        return;
    if (m_doc->civilData().count(corridor::assemblyFile(a.name))) {
        m_commandLine->print(tr("There is already an assembly named \"%1\".").arg(a.name));
        return;
    }
    ToolManager::CivilPick pick;
    pick.prompt = [] { return tr("Assembly: pick the baseline location:"); };
    pick.point = [this, a](const WorldPoint& p, double) {
        m_tools->endCivilPick();
        corridor::Assembly placed = a;
        placed.at = p;
        if (applyCivil({{corridor::assemblyFile(a.name), corridor::assemblyXml(placed)}}, tr("Create Assembly"), false))
            m_commandLine->print(tr("Assembly \"%1\" created. Use it in CREATECORRIDOR.").arg(a.name));
    };
    showDrawing();
    m_tools->startCivilPick(std::move(pick));
}

void MainWindow::civEditAssembly()
{
    const QString file = civChooseItem(tr("Edit Assembly"), corridor::isAssembly);
    if (file.isEmpty()) {
        m_commandLine->print(tr("EDITASSEMBLY: the drawing has no assemblies (CREATEASSEMBLY)."));
        return;
    }
    corridor::Assembly a;
    if (!corridor::assemblyOf(m_doc->civilData().at(file), a))
        return;
    const QString oldName = a.name;
    if (!civAssemblyDialog(a, tr("Edit Assembly - %1").arg(oldName)))
        return;
    const QString newFile = corridor::assemblyFile(a.name);
    std::map<QString, QByteArray> changes;
    if (newFile != file) {
        if (m_doc->civilData().count(newFile)) {
            m_commandLine->print(tr("There is already an assembly named \"%1\".").arg(a.name));
            return;
        }
        changes[file] = QByteArray();
        // Corredores que usam a seção-tipo acompanham o nome novo.
        for (const auto& [f, x] : m_doc->civilData()) {
            corridor::Corridor c;
            if (corridor::isCorridor(x) && corridor::corridorOf(x, c) && c.assemblyFile == file) {
                c.assemblyFile = newFile;
                changes[f] = civilstyle::carry(x, corridor::corridorXml(c));
            }
        }
    }
    changes[newFile] = civilstyle::carry(m_doc->civilData().at(file), corridor::assemblyXml(a));
    if (applyCivil(changes, tr("Edit Assembly"), false))
        m_commandLine->print(tr("Assembly \"%1\" updated; the corridors that use it were rebuilt.").arg(a.name));
}

// ---------------------------------------------------------------- Superelevação

void MainWindow::civSuperelevation()
{
    const auto aligns = civItemList(QStringLiteral("Alignment"));
    if (aligns.empty()) {
        m_commandLine->print(tr("SUPERELEVATION: the drawing has no alignments."));
        return;
    }
    QDialog dlg(this);
    dlg.setWindowTitle(tr("Superelevation"));
    dlg.resize(820, 560);
    auto* lay = new QVBoxLayout(&dlg);
    auto* form = new QFormLayout;
    auto* which = new QComboBox(&dlg);
    for (const auto& [f, n] : aligns)
        which->addItem(n, f);
    which->setCurrentIndex(std::max(0, which->findData(selectedCivilFile(QStringLiteral("Alignment")))));
    auto* speed = spin(&dlg, 20, 150, 80, 0, QStringLiteral(" km/h"));
    auto* emax = spin(&dlg, 0, 20, 8, 1, QStringLiteral(" %"));
    auto* normal = spin(&dlg, 0, 10, 2, 2, QStringLiteral(" %"));
    auto* width = spin(&dlg, 0.5, 30, 3.6, 2, QStringLiteral(" m"));
    auto* share = spin(&dlg, 0, 100, 60, 0, QStringLiteral(" %"));
    form->addRow(tr("Alignment:"), which);
    form->addRow(tr("Design speed:"), speed);
    form->addRow(tr("Maximum superelevation:"), emax);
    form->addRow(tr("Normal crown slope:"), normal);
    form->addRow(tr("Rotated width (lane):"), width);
    form->addRow(tr("Transition on the tangent:"), share);
    lay->addLayout(form);
    auto* info = new QLabel(&dlg);
    info->setWordWrap(true);
    lay->addWidget(info);
    auto* table = new QTableWidget(0, 7, &dlg);
    table->setHorizontalHeaderLabels({tr("PC"), tr("PT"), tr("Radius (m)"), tr("Side"), tr("e (%)"), tr("Runoff (m)"), tr("Runout (m)")});
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    lay->addWidget(table, 1);
    auto* calc = new QPushButton(tr("Calculate (DNIT)"), &dlg);
    lay->addWidget(calc);
    lay->addWidget(okCancelBox(&dlg));
    corridor::Superelevation sup;
    auto fill = [&] {
        table->setRowCount(int(sup.curves.size()));
        for (int r = 0; r < int(sup.curves.size()); ++r) {
            const auto& c = sup.curves[size_t(r)];
            auto ro = [](const QString& t) {
                auto* it = new QTableWidgetItem(t);
                it->setFlags(it->flags() & ~Qt::ItemIsEditable);
                return it;
            };
            table->setItem(r, 0, ro(civildesign::stationText(c.pc)));
            table->setItem(r, 1, ro(civildesign::stationText(c.pt)));
            table->setItem(r, 2, ro(n3(c.radius)));
            table->setItem(r, 3, ro(c.right ? tr("Right") : tr("Left")));
            table->setItem(r, 4, new QTableWidgetItem(QString::number(c.e, 'f', 2)));
            table->setItem(r, 5, new QTableWidgetItem(QString::number(c.runoff, 'f', 2)));
            table->setItem(r, 6, new QTableWidgetItem(QString::number(c.runout, 'f', 2)));
        }
        info->setText(tr("Minimum radius for %1 km/h with e max %2%: %3 m (f max %4). %5 curve(s) with superelevation; e = e max (2 Rmin / R - Rmin² / R²).")
                          .arg(speed->value())
                          .arg(emax->value())
                          .arg(QString::number(corridor::minRadius(speed->value(), emax->value()), 'f', 1),
                               QString::number(corridor::fmax(speed->value()), 'f', 3))
                          .arg(sup.curves.size()));
    };
    auto compute = [&] {
        civildesign::Alignment a;
        if (!civildesign::alignmentOf(m_doc->civilData().at(which->currentData().toString()), a))
            return;
        sup = corridor::computeSuper(a, speed->value(), emax->value(), normal->value(), width->value());
        sup.tangentShare = share->value() / 100;
        fill();
    };
    auto load = [&] {
        const QString f = which->currentData().toString();
        bool found = false;
        for (const auto& [sf, x] : m_doc->civilData())
            if (corridor::isSuper(x) && corridor::superOf(x, sup) && sup.alignmentFile == f) {
                found = true;
                break;
            }
        if (found) {
            speed->setValue(sup.speed);
            emax->setValue(sup.emax);
            normal->setValue(sup.normal);
            width->setValue(sup.width);
            share->setValue(sup.tangentShare * 100);
            fill();
        } else {
            compute();
        }
    };
    connect(calc, &QPushButton::clicked, &dlg, compute);
    connect(which, &QComboBox::currentIndexChanged, &dlg, load);
    load();
    if (dlg.exec() != QDialog::Accepted)
        return;
    for (int r = 0; r < table->rowCount() && r < int(sup.curves.size()); ++r) {
        auto& c = sup.curves[size_t(r)];
        c.e = cellNum(table, r, 4, c.e);
        c.runoff = std::max(0.0, cellNum(table, r, 5, c.runoff));
        c.runout = std::max(0.0, cellNum(table, r, 6, c.runout));
    }
    sup.alignmentFile = which->currentData().toString();
    sup.speed = speed->value();
    sup.emax = emax->value();
    sup.normal = normal->value();
    sup.width = width->value();
    sup.tangentShare = share->value() / 100;
    // Um arquivo por alinhamento (o que já existe é trocado).
    QString file = corridor::superFile(which->currentText());
    for (const auto& [sf, x] : m_doc->civilData()) {
        corridor::Superelevation o;
        if (corridor::isSuper(x) && corridor::superOf(x, o) && o.alignmentFile == sup.alignmentFile)
            file = sf;
    }
    if (applyCivil({{file, corridor::superXml(sup)}}, tr("Superelevation"), false))
        m_commandLine->print(tr("Superelevation of \"%1\": %2 curve(s). Corridors on this alignment were rebuilt.").arg(which->currentText()).arg(sup.curves.size()));
}

// ---------------------------------------------------------------- Corredor

bool MainWindow::civCorridorDialog(corridor::Corridor& c, bool& makeSurface, const QString& title)
{
    const auto aligns = civItemList(QStringLiteral("Alignment"));
    const auto assemblies = civItemList(QStringLiteral("Assembly"));
    if (aligns.empty() || assemblies.empty()) {
        m_commandLine->print(tr("A corridor needs an alignment with a design profile and an assembly (CREATEASSEMBLY)."));
        return false;
    }
    QDialog dlg(this);
    dlg.setWindowTitle(title);
    dlg.setMinimumWidth(480);
    auto* form = new QFormLayout(&dlg);
    auto* name = new QLineEdit(c.name, &dlg);
    auto* align = new QComboBox(&dlg);
    for (const auto& [f, n] : aligns)
        align->addItem(n, f);
    align->setCurrentIndex(std::max(0, align->findData(c.alignmentFile.isEmpty() ? selectedCivilFile(QStringLiteral("Alignment")) : c.alignmentFile)));
    auto* profile = new QComboBox(&dlg);
    auto* assembly = new QComboBox(&dlg);
    for (const auto& [f, n] : assemblies)
        assembly->addItem(n, f);
    assembly->setCurrentIndex(std::max(0, assembly->findData(c.assemblyFile)));
    auto* surface = new QComboBox(&dlg);
    surface->addItem(tr("<none>"), QString());
    for (const auto& [f, n] : civItemList(QStringLiteral("Surface")))
        if (f != c.resultSurface)
            surface->addItem(n, f);
    surface->setCurrentIndex(std::max(0, surface->findData(c.surfaceFile)));
    if (c.surfaceFile.isEmpty() && surface->count() > 1)
        surface->setCurrentIndex(1);
    auto* start = new QLineEdit(c.startSta > 0 || c.endSta > 0 ? civildesign::stationText(c.startSta) : QString(), &dlg);
    auto* end = new QLineEdit(c.endSta > 0 ? civildesign::stationText(c.endSta) : QString(), &dlg);
    start->setPlaceholderText(tr("start of the alignment"));
    end->setPlaceholderText(tr("end of the alignment"));
    auto* stepT = spin(&dlg, 0.5, 1000, c.stepTangent, 2, QStringLiteral(" m"));
    auto* stepC = spin(&dlg, 0.5, 1000, c.stepCurve, 2, QStringLiteral(" m"));
    auto* sup = new QCheckBox(tr("Apply the alignment superelevation (SUPERELEVATION)"), &dlg);
    sup->setChecked(c.useSuper);
    auto* surf = new QCheckBox(tr("Create/update the corridor top surface"), &dlg);
    surf->setChecked(makeSurface);
    form->addRow(tr("Name:"), name);
    form->addRow(tr("Alignment:"), align);
    form->addRow(tr("Design profile:"), profile);
    form->addRow(tr("Assembly:"), assembly);
    form->addRow(tr("Target surface (daylight):"), surface);
    form->addRow(tr("Start station:"), start);
    form->addRow(tr("End station:"), end);
    form->addRow(tr("Frequency on tangents:"), stepT);
    form->addRow(tr("Frequency on curves:"), stepC);
    form->addRow(QString(), sup);
    form->addRow(QString(), surf);
    form->addRow(okCancelBox(&dlg));
    auto loadProfiles = [&] {
        profile->clear();
        const auto p = civildesign::profilesOf(m_doc->civilData().at(align->currentData().toString()));
        for (const auto& [n, v] : p.design)
            profile->addItem(n);
        profile->setCurrentIndex(std::max(0, profile->findText(c.profile)));
    };
    connect(align, &QComboBox::currentIndexChanged, &dlg, loadProfiles);
    loadProfiles();
    if (dlg.exec() != QDialog::Accepted)
        return false;
    if (profile->count() == 0) {
        m_commandLine->print(tr("The alignment has no design profile (CREATEPROFILELAYOUT)."));
        return false;
    }
    c.name = name->text().trimmed().isEmpty() ? tr("Corridor") : name->text().trimmed();
    c.alignmentFile = align->currentData().toString();
    c.profile = profile->currentText();
    c.assemblyFile = assembly->currentData().toString();
    c.surfaceFile = surface->currentData().toString();
    double s = 0;
    c.startSta = !start->text().trimmed().isEmpty() && civildesign::parseStation(start->text(), s) ? s : 0;
    c.endSta = !end->text().trimmed().isEmpty() && civildesign::parseStation(end->text(), s) ? s : 0;
    c.stepTangent = stepT->value();
    c.stepCurve = stepC->value();
    c.useSuper = sup->isChecked();
    makeSurface = surf->isChecked();
    return true;
}

void MainWindow::civApplyCorridor(const corridor::Corridor& in, bool makeSurface, const QString& oldFile, const QString& what)
{
    corridor::Corridor c = in;
    const QString file = corridor::corridorFile(c.name);
    std::map<QString, QByteArray> changes;
    if (!oldFile.isEmpty() && oldFile != file)
        changes[oldFile] = QByteArray();
    if (makeSurface && c.resultSurface.isEmpty()) {
        const QStringList taken = civNameList(QStringLiteral("Surface"));
        const QString base = c.name + QStringLiteral(" Top");
        c.resultSurface = civildesign::fileName(QStringLiteral("Surface"), taken.contains(base) ? civildesign::uniqueName(base, taken) : base);
    } else if (!makeSurface) {
        c.resultSurface.clear();
    }
    const corridor::Result r = corridor::compute(c, m_doc->civilData());
    if (!r.ok) {
        m_commandLine->print(tr("Corridor: %1").arg(r.error));
        return;
    }
    const auto old = m_doc->civilData().find(oldFile.isEmpty() ? file : oldFile);
    changes[file] = old != m_doc->civilData().end() ? civilstyle::carry(old->second, corridor::corridorXml(c)) : corridor::corridorXml(c);
    if (!c.resultSurface.isEmpty())
        changes[c.resultSurface] = corridor::resultSurfaceXml(c, r);
    if (!applyCivil(changes, what, false))
        return;
    QString msg = tr("Corridor \"%1\": %2 sections over %3 m; pavement %4 m³.")
                      .arg(c.name)
                      .arg(r.sections.size())
                      .arg(QString::number(r.length, 'f', 2), QString::number(r.pavement, 'f', 2));
    if (!c.surfaceFile.isEmpty())
        msg += tr(" Cut %1 m³, fill %2 m³.").arg(QString::number(r.cut, 'f', 2), QString::number(r.fill, 'f', 2));
    int missed = 0;
    for (const auto& s : r.sections)
        missed += s.daylightMissed ? 1 : 0;
    if (missed)
        msg += tr(" %n section(s) without daylight (outside the surface or beyond the maximum width).", nullptr, missed);
    m_commandLine->print(msg);
}

void MainWindow::civCreateCorridor()
{
    corridor::Corridor c;
    QStringList taken;
    for (const auto& [f, x] : m_doc->civilData()) {
        corridor::Corridor o;
        if (corridor::isCorridor(x) && corridor::corridorOf(x, o))
            taken << o.name;
    }
    c.name = civildesign::uniqueName(tr("Corridor"), taken);
    bool makeSurface = true;
    if (!civCorridorDialog(c, makeSurface, tr("Create Corridor")))
        return;
    if (taken.contains(c.name)) {
        m_commandLine->print(tr("There is already a corridor named \"%1\".").arg(c.name));
        return;
    }
    civApplyCorridor(c, makeSurface, QString(), tr("Create Corridor"));
}

void MainWindow::civEditCorridor()
{
    const QString file = civChooseItem(tr("Edit Corridor"), corridor::isCorridor);
    if (file.isEmpty()) {
        m_commandLine->print(tr("EDITCORRIDOR: the drawing has no corridors (CREATECORRIDOR)."));
        return;
    }
    corridor::Corridor c;
    if (!corridor::corridorOf(m_doc->civilData().at(file), c))
        return;
    bool makeSurface = !c.resultSurface.isEmpty();
    const QString oldName = c.name;
    if (!civCorridorDialog(c, makeSurface, tr("Edit Corridor - %1").arg(oldName)))
        return;
    if (c.name != oldName && m_doc->civilData().count(corridor::corridorFile(c.name))) {
        m_commandLine->print(tr("There is already a corridor named \"%1\".").arg(c.name));
        return;
    }
    civApplyCorridor(c, makeSurface, file, tr("Edit Corridor"));
}

// ---------------------------------------------------------------- Interseção

bool MainWindow::civIntersectionDialog(corridor::Intersection& in, const QString& title)
{
    const auto aligns = civItemList(QStringLiteral("Alignment"));
    if (aligns.size() < 2) {
        m_commandLine->print(tr("An intersection needs two alignments that cross."));
        return false;
    }
    QDialog dlg(this);
    dlg.setWindowTitle(title);
    dlg.setMinimumWidth(440);
    auto* form = new QFormLayout(&dlg);
    auto* name = new QLineEdit(in.name, &dlg);
    auto* a = new QComboBox(&dlg);
    auto* b = new QComboBox(&dlg);
    for (const auto& [f, n] : aligns) {
        // Curvas de concordância geradas não entram na lista.
        if (n.contains(QLatin1String(" - CR")))
            continue;
        a->addItem(n, f);
        b->addItem(n, f);
    }
    a->setCurrentIndex(std::max(0, a->findData(in.primary)));
    b->setCurrentIndex(std::max(0, in.secondary.isEmpty() ? std::min(1, b->count() - 1) : b->findData(in.secondary)));
    auto* ha = spin(&dlg, 0, 100, in.primaryHalf, 2, QStringLiteral(" m"));
    auto* hb = spin(&dlg, 0, 100, in.secondaryHalf, 2, QStringLiteral(" m"));
    auto* r = spin(&dlg, 0.5, 1000, in.radius, 2, QStringLiteral(" m"));
    auto* t = spin(&dlg, 0, 1000, in.tangent, 2, QStringLiteral(" m"));
    form->addRow(tr("Name:"), name);
    form->addRow(tr("Primary road:"), a);
    form->addRow(tr("Secondary road:"), b);
    form->addRow(tr("Primary half width (to the edge):"), ha);
    form->addRow(tr("Secondary half width (to the edge):"), hb);
    form->addRow(tr("Curb return radius:"), r);
    form->addRow(tr("Tangent before and after:"), t);
    form->addRow(okCancelBox(&dlg));
    if (dlg.exec() != QDialog::Accepted)
        return false;
    if (a->currentData() == b->currentData()) {
        m_commandLine->print(tr("Choose two different alignments."));
        return false;
    }
    in.name = name->text().trimmed().isEmpty() ? tr("Intersection") : name->text().trimmed();
    in.primary = a->currentData().toString();
    in.secondary = b->currentData().toString();
    in.primaryHalf = ha->value();
    in.secondaryHalf = hb->value();
    in.radius = r->value();
    in.tangent = t->value();
    return true;
}

void MainWindow::civApplyIntersection(corridor::Intersection in, const QString& oldFile, const QString& what)
{
    QString error;
    const auto returns = corridor::curbReturns(in, m_doc->civilData(), &error);
    if (returns.empty()) {
        m_commandLine->print(tr("Intersection: %1").arg(error.isEmpty() ? tr("no curb returns could be made.") : error));
        return;
    }
    std::map<QString, QByteArray> changes;
    corridor::Intersection before;
    if (!oldFile.isEmpty() && corridor::intersectionOf(m_doc->civilData().at(oldFile), before))
        for (const QString& f : before.made)
            changes[f] = QByteArray();
    const QString file = corridor::intersectionFile(in.name);
    if (!oldFile.isEmpty() && oldFile != file)
        changes[oldFile] = QByteArray();
    in.made.clear();
    for (const auto& [f, x] : returns) {
        changes[f] = x;
        in.made << f;
    }
    changes[file] = corridor::intersectionXml(in);
    if (applyCivil(changes, what, false))
        m_commandLine->print(tr("Intersection \"%1\": %2 curb return alignment(s) of radius %3 m.")
                                 .arg(in.name)
                                 .arg(returns.size())
                                 .arg(QString::number(in.radius, 'f', 2)));
}

void MainWindow::civCreateIntersection()
{
    corridor::Intersection in;
    QStringList taken;
    for (const auto& [f, x] : m_doc->civilData()) {
        corridor::Intersection o;
        if (corridor::isIntersection(x) && corridor::intersectionOf(x, o))
            taken << o.name;
    }
    in.name = civildesign::uniqueName(tr("Intersection"), taken);
    if (!civIntersectionDialog(in, tr("Create Intersection")))
        return;
    if (taken.contains(in.name)) {
        m_commandLine->print(tr("There is already an intersection named \"%1\".").arg(in.name));
        return;
    }
    civApplyIntersection(in, QString(), tr("Create Intersection"));
}

void MainWindow::civEditIntersection()
{
    const QString file = civChooseItem(tr("Edit Intersection"), corridor::isIntersection);
    if (file.isEmpty()) {
        m_commandLine->print(tr("EDITINTERSECTION: the drawing has no intersections (CREATEINTERSECTION)."));
        return;
    }
    corridor::Intersection in;
    if (!corridor::intersectionOf(m_doc->civilData().at(file), in))
        return;
    if (!civIntersectionDialog(in, tr("Edit Intersection - %1").arg(in.name)))
        return;
    civApplyIntersection(in, file, tr("Edit Intersection"));
}
