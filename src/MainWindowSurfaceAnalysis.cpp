// Análise de superfície (ANALYZESURFACE) e gota d'água (WATERDROP). O cálculo fica em
// SurfaceAnalysis.cpp; as faixas vão no LandXML da superfície e aparecem pelo estilo dela.
#include "MainWindow.h"

#include "CivilDesign.h"
#include "CivilStyleDialog.h"
#include "CivilStyles.h"
#include "ColorDialog.h"
#include "CommandLine.h"
#include "Document.h"
#include "LandXml.h"
#include "LayerStandard.h"
#include "SurfaceAnalysis.h"
#include "ToolManager.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QSpinBox>
#include <QTabWidget>
#include <QTableWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <memory>

namespace {
QDialogButtonBox* okCancelBox(QDialog* dlg)
{
    auto* b = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, dlg);
    QObject::connect(b, &QDialogButtonBox::accepted, dlg, &QDialog::accept);
    QObject::connect(b, &QDialogButtonBox::rejected, dlg, &QDialog::reject);
    return b;
}

// Tabela de faixas: De, Até, Cor (ACI), com a cor pintada na célula.
void fillRanges(QTableWidget* t, const std::vector<surfanalysis::Range>& rs, int decimals)
{
    t->setRowCount(0);
    for (const auto& r : rs) {
        const int row = t->rowCount();
        t->insertRow(row);
        t->setItem(row, 0, new QTableWidgetItem(QString::number(r.from, 'f', decimals)));
        t->setItem(row, 1, new QTableWidgetItem(QString::number(r.to, 'f', decimals)));
        auto* c = new QTableWidgetItem(QString::number(r.color));
        c->setBackground(Color::fromIndex(r.color).toQColor());
        c->setFlags(c->flags() & ~Qt::ItemIsEditable);
        t->setItem(row, 2, c);
    }
}
std::vector<surfanalysis::Range> readRanges(const QTableWidget* t)
{
    std::vector<surfanalysis::Range> out;
    for (int r = 0; r < t->rowCount(); ++r) {
        bool a = false, b = false;
        const double from = QLocale::c().toDouble(t->item(r, 0) ? t->item(r, 0)->text() : QString(), &a);
        const double to = QLocale::c().toDouble(t->item(r, 1) ? t->item(r, 1)->text() : QString(), &b);
        if (a && b)
            out.push_back({std::min(from, to), std::max(from, to), t->item(r, 2) ? t->item(r, 2)->text().toInt() : 7});
    }
    return out;
}
} // namespace

void MainWindow::civAnalyzeSurface()
{
    const auto surfaces = civItemList(QStringLiteral("Surface"));
    if (surfaces.empty()) {
        m_commandLine->print(tr("ANALYZESURFACE: the drawing has no surfaces."));
        return;
    }
    QDialog dlg(this);
    dlg.setWindowTitle(tr("Surface Analysis"));
    dlg.resize(560, 560);
    auto* lay = new QVBoxLayout(&dlg);
    auto* top = new QFormLayout;
    auto* which = new QComboBox(&dlg);
    for (const auto& [f, n] : surfaces)
        which->addItem(n, f);
    which->setCurrentIndex(std::max(0, which->findData(selectedCivilFile(QStringLiteral("Surface")))));
    top->addRow(tr("Surface:"), which);
    lay->addLayout(top);
    auto* tabs = new QTabWidget(&dlg);
    lay->addWidget(tabs, 1);
    struct Tab
    {
        QTableWidget* table;
        QSpinBox* count;
        QCheckBox* show;
    };
    double lo = 0, hi = 1;
    auto makeTab = [&](const QString& title, bool slopes) {
        auto* w = new QWidget(tabs);
        auto* v = new QVBoxLayout(w);
        auto* row = new QHBoxLayout;
        row->addWidget(new QLabel(tr("Number of ranges:"), w));
        auto* count = new QSpinBox(w);
        count->setRange(1, 64);
        count->setValue(8);
        row->addWidget(count);
        auto* run = new QPushButton(slopes ? tr("Default Ranges") : tr("Equal Intervals"), w);
        row->addWidget(run);
        row->addStretch();
        v->addLayout(row);
        auto* table = new QTableWidget(0, 3, w);
        table->setHorizontalHeaderLabels({slopes ? tr("From (%)") : tr("From (m)"), slopes ? tr("To (%)") : tr("To (m)"), tr("Color")});
        table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
        v->addWidget(table, 1);
        auto* show = new QCheckBox(slopes ? tr("Show the slope bands (surface style)") : tr("Show the elevation bands (surface style)"), w);
        v->addWidget(show);
        tabs->addTab(w, title);
        connect(run, &QPushButton::clicked, &dlg, [&, table, count, slopes] {
            if (slopes && count->value() == 8)
                fillRanges(table, surfanalysis::defaultSlopeRanges(), 2);
            else if (slopes)
                fillRanges(table, surfanalysis::equalRanges(0, 100, count->value(), true), 2);
            else
                fillRanges(table, surfanalysis::equalRanges(lo, hi, count->value(), false), 3);
        });
        // Duplo clique na cor: escolhe outra (ACI).
        connect(table, &QTableWidget::cellDoubleClicked, &dlg, [table, &dlg](int r, int c) {
            if (c != 2)
                return;
            ColorDialog cd(Color::fromIndex(table->item(r, 2)->text().toInt()), false, &dlg);
            if (cd.exec() != QDialog::Accepted || cd.color().kind != Color::Kind::Index)
                return;
            table->item(r, 2)->setText(QString::number(cd.color().index));
            table->item(r, 2)->setBackground(cd.color().toQColor());
        });
        return Tab{table, count, show};
    };
    Tab elev = makeTab(tr("Elevations"), false);
    Tab slope = makeTab(tr("Slopes"), true);
    auto* arrows = new QCheckBox(tr("Show slope arrows (surface style)"), &dlg);
    lay->addWidget(arrows);
    auto* note = new QLabel(&dlg);
    note->setWordWrap(true);
    lay->addWidget(note);
    lay->addWidget(okCancelBox(&dlg));
    auto load = [&] {
        const QByteArray& xml = m_doc->civilData().at(which->currentData().toString());
        landxml::Tin tin;
        landxml::tin(xml, tin);
        lo = 1e300;
        hi = -1e300;
        for (const auto& p : tin.v) {
            lo = std::min(lo, p.z);
            hi = std::max(hi, p.z);
        }
        if (lo > hi)
            lo = hi = 0;
        const surfanalysis::Analysis a = surfanalysis::read(xml);
        fillRanges(elev.table, a.elevations.empty() ? surfanalysis::equalRanges(lo, hi, 8, false) : a.elevations, 3);
        fillRanges(slope.table, a.slopes.empty() ? surfanalysis::defaultSlopeRanges() : a.slopes, 2);
        const civilstyle::Style st = civilstyle::find(&m_doc->civilData(), QStringLiteral("Surface"), civilstyle::objectStyle(xml).style);
        elev.show->setChecked(st.visible(QStringLiteral("elevations")));
        slope.show->setChecked(st.visible(QStringLiteral("slopes")));
        arrows->setChecked(st.visible(QStringLiteral("slopeArrows")));
        note->setText(tr("Elevations %1 to %2. The bands are shown by the surface style \"%3\" (every surface with this style shows them).")
                          .arg(QString::number(lo, 'f', 3), QString::number(hi, 'f', 3), st.name));
    };
    connect(which, &QComboBox::currentIndexChanged, &dlg, load);
    load();
    if (dlg.exec() != QDialog::Accepted)
        return;
    const QString file = which->currentData().toString();
    const QByteArray xml = m_doc->civilData().at(file);
    surfanalysis::Analysis a;
    a.elevations = readRanges(elev.table);
    a.slopes = readRanges(slope.table);
    std::map<QString, QByteArray> changes;
    changes[file] = surfanalysis::withAnalysis(xml, a);
    // Liga/desliga os componentes no estilo da superfície.
    std::vector<civilstyle::Style> all = civilstyle::load(&m_doc->civilData());
    const QString styleName = civilstyle::find(&m_doc->civilData(), QStringLiteral("Surface"), civilstyle::objectStyle(xml).style).name;
    for (civilstyle::Style& s : all)
        if (s.kind == QLatin1String("Surface") && s.name == styleName) {
            bool changed = false;
            for (const auto& [key, on] : {std::pair<const char*, bool>{"elevations", elev.show->isChecked()},
                                          {"slopes", slope.show->isChecked()},
                                          {"slopeArrows", arrows->isChecked()}})
                if (civilstyle::Component* c = s.component(QString::fromLatin1(key)); c && c->visible != on) {
                    c->visible = on;
                    changed = true;
                }
            if (changed)
                changes[civilstyle::kFile] = civilstyle::save(all);
        }
    if (!applyCivil(changes, tr("Surface Analysis"), false))
        return;
    m_commandLine->print(tr("Surface analysis updated: %1 elevation and %2 slope range(s).").arg(a.elevations.size()).arg(a.slopes.size()));
}

void MainWindow::civWaterDrop()
{
    const auto surfaces = civItemList(QStringLiteral("Surface"));
    if (surfaces.empty()) {
        m_commandLine->print(tr("WATERDROP: the drawing has no surfaces."));
        return;
    }
    QString file = selectedCivilFile(QStringLiteral("Surface"));
    if (file.isEmpty() && surfaces.size() == 1)
        file = surfaces.front().first;
    if (file.isEmpty()) {
        QDialog dlg(this);
        dlg.setWindowTitle(tr("Water Drop"));
        auto* form = new QFormLayout(&dlg);
        auto* which = new QComboBox(&dlg);
        for (const auto& [f, n] : surfaces)
            which->addItem(n, f);
        form->addRow(tr("Surface:"), which);
        form->addRow(okCancelBox(&dlg));
        if (dlg.exec() != QDialog::Accepted)
            return;
        file = which->currentData().toString();
    }
    auto tin = std::make_shared<landxml::Tin>();
    if (!landxml::tin(m_doc->civilData().at(file), *tin)) {
        m_commandLine->print(tr("WATERDROP: could not read the surface."));
        return;
    }
    ToolManager::CivilPick pick;
    pick.prompt = [] { return tr("Water drop: select a start point on the surface (Enter to finish):"); };
    pick.point = [this, tin](const WorldPoint& p, double) {
        std::vector<WorldPoint> pts;
        std::vector<double> zs;
        surfanalysis::waterDrop(*tin, p, pts, zs);
        if (pts.size() < 2) {
            m_commandLine->print(pts.empty() ? tr("The point is outside the surface.") : tr("The point is already a low point (no slope)."));
            return;
        }
        auto pl = std::make_shared<PolylineEntity>(pts, false);
        pl->zs = zs;
        pl->props.layer = QStringLiteral("IM-TOPO-WDRP");
        auto start = std::make_shared<CircleEntity>(pts.front(), 0.5);
        start->elevation = zs.front();
        start->props.layer = pl->props.layer;
        std::vector<EntityPtr> add{pl, start};
        layerstd::applyNames(add, &m_doc->civilData());
        std::vector<Layer> layers = m_doc->layers();
        m_doc->beginUndoGroup();
        if (layerstd::addMissing(layers, add, &m_doc->civilData()) > 0)
            m_doc->setLayers(layers, m_doc->currentLayer(), {}, tr("Water Drop"));
        double len = 0;
        for (size_t i = 1; i < pts.size(); ++i)
            len += std::hypot(pts[i].x - pts[i - 1].x, pts[i].y - pts[i - 1].y);
        m_doc->modifyEntities({}, add, tr("Water Drop"));
        m_doc->endUndoGroup();
        m_commandLine->print(tr("Water drop: length %1 m, from elevation %2 to %3 (drop %4 m).")
                                 .arg(QString::number(len, 'f', 2), QString::number(zs.front(), 'f', 3), QString::number(zs.back(), 'f', 3),
                                      QString::number(zs.front() - zs.back(), 'f', 3)));
    };
    pick.enter = [this] { m_tools->endCivilPick(); };
    pick.preview = [tin](const WorldPoint& cursor, std::vector<EntityPtr>& out) {
        std::vector<WorldPoint> pts;
        std::vector<double> zs;
        surfanalysis::waterDrop(*tin, cursor, pts, zs);
        if (pts.size() >= 2)
            out.push_back(std::make_shared<PolylineEntity>(pts, false));
    };
    showDrawing();
    m_tools->startCivilPick(std::move(pick));
}
