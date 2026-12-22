// Feature lines (CREATEFEATURELINES, EDITFEATURELINE) e gradings (GRADINGTOOLS, EDITGRADING).
// O cálculo fica em CivilGrading.cpp.
#include "MainWindow.h"

#include "CivilDesign.h"
#include "CivilEntity.h"
#include "CivilGrading.h"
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
#include <QRadioButton>
#include <QTableWidget>
#include <QVBoxLayout>

#include <cmath>
#include <memory>
#include <set>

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
const QString kFlPrefix = QStringLiteral("Feature Lines - ");

// Pontos (e cotas) de um objeto do desenho para virar feature line; arcos viram trechos curtos.
bool objectPoints(const Entity& e, std::vector<WorldPoint>& pts, std::vector<double>& zs)
{
    pts.clear();
    zs.clear();
    auto arc = [&](const WorldPoint& c, double r, double a0, double sw, double z0, double z1, bool skipFirst) {
        const int n = std::max(2, int(std::ceil(std::abs(sw) / (5.0 * 3.14159265358979323846 / 180))));
        for (int k = skipFirst ? 1 : 0; k <= n; ++k) {
            const double a = a0 + sw * k / n;
            pts.push_back({c.x + r * std::cos(a), c.y + r * std::sin(a)});
            zs.push_back(z0 + (z1 - z0) * k / n);
        }
    };
    if (e.type() == EntityType::Line) {
        const auto& l = static_cast<const LineEntity&>(e);
        pts = {l.start, l.end};
        zs = {l.elevation, l.elevation};
        return true;
    }
    if (e.type() == EntityType::Arc) {
        const auto& a = static_cast<const ArcEntity&>(e);
        arc(a.center, a.radius, a.startAngle, a.sweep, a.elevation, a.elevation, false);
        return true;
    }
    if (e.type() == EntityType::Polyline) {
        const auto& pl = static_cast<const PolylineEntity&>(e);
        if (pl.points.size() < 2)
            return false;
        pts.push_back(pl.points[0]);
        zs.push_back(pl.vertexZ(0));
        for (size_t s = 0; s < pl.segmentCount(); ++s) {
            const size_t j = (s + 1) % pl.points.size();
            WorldPoint c;
            double r = 0, a0 = 0, sw = 0;
            if (pl.segmentArc(s, c, r, a0, sw)) {
                arc(c, r, a0, sw, pl.vertexZ(s), pl.vertexZ(j), true);
            } else {
                pts.push_back(pl.points[j]);
                zs.push_back(pl.vertexZ(j));
            }
        }
        return true;
    }
    return false;
}
} // namespace

std::vector<std::pair<QString, QString>> MainWindow::civFeatureLines() const
{
    std::vector<std::pair<QString, QString>> out; // arquivo, nome
    for (const auto& [file, xml] : m_doc->civilData())
        if (grading::isFeatureLines(xml))
            for (const grading::FeatureLine& f : grading::featureLinesOf(xml))
                out.push_back({file, f.name});
    return out;
}

bool MainWindow::civSelectedFeatureLine(QString& file, QString& name) const
{
    for (quint64 id : m_doc->selection())
        if (const EntityPtr e = m_doc->entity(id); e && e->type() == EntityType::Civil) {
            const auto& c = static_cast<const CivilEntity&>(*e);
            if (c.file.startsWith(kFlPrefix)) {
                file = c.file;
                name = c.name;
                return true;
            }
        }
    return false;
}

void MainWindow::civCreateFeatureLines()
{
    // Objetos selecionados que podem virar feature line.
    std::vector<quint64> source;
    for (quint64 id : m_doc->selection())
        if (const EntityPtr e = m_doc->entity(id)) {
            std::vector<WorldPoint> p;
            std::vector<double> z;
            if (objectPoints(*e, p, z) && p.size() >= 2)
                source.push_back(id);
        }
    QDialog dlg(this);
    dlg.setWindowTitle(tr("Create Feature Lines"));
    dlg.setMinimumWidth(460);
    auto* form = new QFormLayout(&dlg);
    auto* site = new QComboBox(&dlg);
    site->setEditable(true);
    std::set<QString> sites;
    for (const auto& [f, x] : m_doc->civilData())
        if (grading::isFeatureLines(x) && f.startsWith(kFlPrefix))
            sites.insert(f.mid(kFlPrefix.size()).chopped(4));
    for (const QString& s : sites)
        site->addItem(s);
    if (site->count() == 0)
        site->addItem(tr("Site 1"));
    auto* prefix = new QLineEdit(tr("Feature Line") + QLatin1Char(' '), &dlg);
    auto* style = new QComboBox(&dlg);
    style->addItems(civilstyle::names(&m_doc->civilData(), QStringLiteral("FeatureLine")));
    style->setCurrentIndex(std::max(0, style->findText(civilstyle::kStandard)));
    auto* fromObj = new QRadioButton(source.empty() ? tr("From the picked points (OSNAP elevation)") : tr("From the objects"), &dlg);
    auto* fromSurf = new QRadioButton(tr("From the surface:"), &dlg);
    auto* fixed = new QRadioButton(tr("Constant elevation:"), &dlg);
    auto* surface = new QComboBox(&dlg);
    for (const auto& [f, n] : civItemList(QStringLiteral("Surface")))
        surface->addItem(n, f);
    auto* elev = spin(&dlg, -100000, 100000, 0, 3, QStringLiteral(" m"));
    auto* erase = new QCheckBox(tr("Erase the source objects"), &dlg);
    erase->setEnabled(!source.empty());
    (surface->count() ? fromSurf : fromObj)->setChecked(true);
    fromSurf->setEnabled(surface->count() > 0);
    form->addRow(new QLabel(source.empty() ? tr("No objects selected: the feature line is drawn by picking its vertices.")
                                           : tr("%n object(s) selected (lines, arcs, polylines, 3D polylines).", nullptr, int(source.size())),
                            &dlg));
    form->addRow(tr("Site:"), site);
    form->addRow(tr("Name prefix:"), prefix);
    form->addRow(tr("Style:"), style);
    form->addRow(tr("Elevations:"), fromObj);
    auto* r1 = new QHBoxLayout;
    r1->addWidget(fromSurf);
    r1->addWidget(surface, 1);
    form->addRow(QString(), r1);
    auto* r2 = new QHBoxLayout;
    r2->addWidget(fixed);
    r2->addWidget(elev, 1);
    form->addRow(QString(), r2);
    form->addRow(QString(), erase);
    form->addRow(okCancelBox(&dlg));
    if (dlg.exec() != QDialog::Accepted)
        return;
    const QString siteName = site->currentText().trimmed().isEmpty() ? tr("Site 1") : site->currentText().trimmed();
    const QString file = grading::featureFile(siteName);
    const QString pre = prefix->text();
    const QString styleName = style->currentText() == civilstyle::kStandard ? QString() : style->currentText();
    const int mode = fromSurf->isChecked() ? 1 : fixed->isChecked() ? 2 : 0;
    const double constZ = elev->value();
    auto tin = std::make_shared<landxml::Tin>();
    if (mode == 1 && !landxml::tin(m_doc->civilData().at(surface->currentData().toString()), *tin)) {
        m_commandLine->print(tr("Could not read the surface."));
        return;
    }
    auto finish = [this, file, siteName, pre, styleName, mode, constZ, tin](std::vector<grading::FeatureLine> made, const std::vector<quint64>& erase) {
        const auto it = m_doc->civilData().find(file);
        std::vector<grading::FeatureLine> lines = it == m_doc->civilData().end() ? std::vector<grading::FeatureLine>{} : grading::featureLinesOf(it->second);
        std::set<QString> taken;
        for (const auto& f : lines)
            taken.insert(f.name);
        int n = 1, outside = 0;
        for (grading::FeatureLine& f : made) {
            do
                f.name = pre + QString::number(n++);
            while (taken.count(f.name));
            taken.insert(f.name);
            f.style = styleName;
            if (mode == 1)
                outside += int(f.pts.size()) - grading::elevationsFromSurface(f, *tin);
            else if (mode == 2)
                f.zs.assign(f.pts.size(), constZ);
            lines.push_back(f);
        }
        m_doc->beginUndoGroup();
        const bool ok = applyCivil({{file, grading::featureLinesXml(siteName, lines)}}, tr("Create Feature Lines"), false);
        if (ok && !erase.empty()) {
            std::vector<std::pair<quint64, EntityPtr>> gone;
            for (quint64 id : erase)
                gone.push_back({id, nullptr});
            m_doc->modifyEntities(gone, {}, tr("Create Feature Lines"));
        }
        m_doc->endUndoGroup();
        if (!ok)
            return;
        m_commandLine->print(tr("%n feature line(s) created in site \"%1\".", nullptr, int(made.size())).arg(siteName));
        if (outside)
            m_commandLine->print(tr("%n vertex(es) outside the surface kept their elevation.", nullptr, outside));
    };
    if (!source.empty()) {
        std::vector<grading::FeatureLine> made;
        for (quint64 id : source) {
            grading::FeatureLine f;
            if (objectPoints(*m_doc->entity(id), f.pts, f.zs) && f.pts.size() >= 2)
                made.push_back(std::move(f));
        }
        finish(made, erase->isChecked() ? source : std::vector<quint64>{});
        return;
    }
    // Desenhar: vértice a vértice.
    auto line = std::make_shared<grading::FeatureLine>();
    ToolManager::CivilPick pick;
    pick.prompt = [line] {
        return line->pts.empty() ? tr("Feature line: first vertex:")
                                 : tr("Feature line: next vertex (%1 so far), U to undo, Enter to finish:").arg(line->pts.size());
    };
    pick.point = [line](const WorldPoint& p, double z) {
        line->pts.push_back(p);
        line->zs.push_back(z);
    };
    pick.text = [line](const QString& t) {
        if (t.trimmed().compare(QLatin1String("U"), Qt::CaseInsensitive) == 0 && !line->pts.empty()) {
            line->pts.pop_back();
            line->zs.pop_back();
            return true;
        }
        return false;
    };
    pick.enter = [this, line, finish] {
        m_tools->endCivilPick();
        if (line->pts.size() < 2) {
            m_commandLine->print(tr("A feature line needs at least 2 vertices."));
            return;
        }
        finish({*line}, {});
    };
    pick.preview = [line](const WorldPoint& cursor, std::vector<EntityPtr>& out) {
        if (line->pts.empty())
            return;
        auto pts = line->pts;
        pts.push_back(cursor);
        out.push_back(std::make_shared<PolylineEntity>(pts, false));
    };
    showDrawing();
    m_tools->startCivilPick(std::move(pick));
}

void MainWindow::civEditFeatureLine()
{
    QString file, name;
    if (!civSelectedFeatureLine(file, name)) {
        const auto all = civFeatureLines();
        if (all.empty()) {
            m_commandLine->print(tr("EDITFEATURELINE: the drawing has no feature lines (CREATEFEATURELINES)."));
            return;
        }
        if (all.size() == 1) {
            file = all.front().first;
            name = all.front().second;
        } else {
            m_tools->startPickObject(tr("Select the feature line:"), [this](quint64 id) {
                m_doc->clearSelection();
                m_doc->select({id});
                QString f, n;
                if (civSelectedFeatureLine(f, n))
                    civEditFeatureLine();
                else
                    m_commandLine->print(tr("That is not a feature line."));
            });
            return;
        }
    }
    QString site;
    std::vector<grading::FeatureLine> lines = grading::featureLinesOf(m_doc->civilData().at(file), &site);
    size_t index = 0;
    while (index < lines.size() && lines[index].name != name)
        ++index;
    if (index == lines.size())
        return;
    grading::FeatureLine f = lines[index];

    QDialog dlg(this);
    dlg.setWindowTitle(tr("Feature Line Elevations - %1").arg(f.name));
    dlg.resize(720, 560);
    auto* lay = new QVBoxLayout(&dlg);
    auto* top = new QFormLayout;
    auto* nameEdit = new QLineEdit(f.name, &dlg);
    auto* style = new QComboBox(&dlg);
    style->addItems(civilstyle::names(&m_doc->civilData(), QStringLiteral("FeatureLine")));
    style->setCurrentIndex(std::max(0, style->findText(f.style.isEmpty() ? civilstyle::kStandard : f.style)));
    top->addRow(tr("Name:"), nameEdit);
    top->addRow(tr("Style:"), style);
    lay->addLayout(top);
    auto* table = new QTableWidget(0, 6, &dlg);
    table->setHorizontalHeaderLabels({tr("Easting"), tr("Northing"), tr("Elevation"), tr("Length (m)"), tr("Grade ahead (%)"), tr("Grade back (%)")});
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    lay->addWidget(table, 1);
    auto* info = new QLabel(&dlg);
    lay->addWidget(info);
    bool filling = false;
    auto fill = [&] {
        filling = true;
        table->setRowCount(int(f.pts.size()));
        const auto gr = f.grades();
        for (int i = 0; i < int(f.pts.size()); ++i) {
            auto set = [&](int col, const QString& t, bool editable) {
                auto* it = new QTableWidgetItem(t);
                if (!editable)
                    it->setFlags(it->flags() & ~Qt::ItemIsEditable);
                table->setItem(i, col, it);
            };
            set(0, QString::number(f.pts[size_t(i)].x, 'f', 3), true);
            set(1, QString::number(f.pts[size_t(i)].y, 'f', 3), true);
            set(2, QString::number(f.zs[size_t(i)], 'f', 3), true);
            const double len = i + 1 < int(f.pts.size()) ? std::hypot(f.pts[size_t(i) + 1].x - f.pts[size_t(i)].x, f.pts[size_t(i) + 1].y - f.pts[size_t(i)].y) : 0;
            set(3, i + 1 < int(f.pts.size()) ? QString::number(len, 'f', 3) : QString(), false);
            set(4, i < int(gr.size()) ? QString::number(gr[size_t(i)], 'f', 3) : QString(), i < int(gr.size()));
            set(5, i > 0 ? QString::number(-gr[size_t(i) - 1], 'f', 3) : QString(), false);
        }
        info->setText(tr("%1 vertices, 2D length %2 m, 3D length %3 m. Edit the elevation or the grade ahead (it moves the next vertex).")
                          .arg(f.pts.size())
                          .arg(QString::number(f.length2d(), 'f', 3), QString::number(f.length3d(), 'f', 3)));
        filling = false;
    };
    connect(table, &QTableWidget::cellChanged, &dlg, [&](int r, int c) {
        if (filling)
            return;
        bool ok = false;
        const double v = QLocale::c().toDouble(table->item(r, c)->text().trimmed(), &ok);
        if (ok && r >= 0 && r < int(f.pts.size())) {
            if (c == 0)
                f.pts[size_t(r)].x = v;
            else if (c == 1)
                f.pts[size_t(r)].y = v;
            else if (c == 2)
                f.zs[size_t(r)] = v;
            else if (c == 4 && r + 1 < int(f.pts.size())) {
                const double len = std::hypot(f.pts[size_t(r) + 1].x - f.pts[size_t(r)].x, f.pts[size_t(r) + 1].y - f.pts[size_t(r)].y);
                f.zs[size_t(r) + 1] = f.zs[size_t(r)] + len * v / 100;
            }
        }
        fill();
    });
    auto selectedRows = [&] {
        std::vector<int> rows;
        for (const QModelIndex& i : table->selectionModel()->selectedRows())
            rows.push_back(i.row());
        std::sort(rows.begin(), rows.end());
        return rows;
    };
    auto* buttons = new QHBoxLayout;
    auto button = [&](const QString& text, auto fn) {
        auto* b = new QPushButton(text, &dlg);
        buttons->addWidget(b);
        connect(b, &QPushButton::clicked, &dlg, fn);
    };
    button(tr("From Surface..."), [&] {
        const auto surfaces = civItemList(QStringLiteral("Surface"));
        if (surfaces.empty())
            return;
        QStringList names;
        for (const auto& s : surfaces)
            names << s.second;
        bool ok = false;
        const QString pickName = QInputDialog::getItem(&dlg, tr("Elevations from Surface"), tr("Surface:"), names, 0, false, &ok);
        if (!ok)
            return;
        landxml::Tin tin;
        if (landxml::tin(m_doc->civilData().at(surfaces[size_t(names.indexOf(pickName))].first), tin)) {
            const auto rows = selectedRows();
            if (rows.size() >= 1) { // só as linhas escolhidas
                for (int r : rows) {
                    double z = 0;
                    if (tin.elevation(f.pts[size_t(r)].x, f.pts[size_t(r)].y, z))
                        f.zs[size_t(r)] = z;
                }
            } else {
                grading::elevationsFromSurface(f, tin);
            }
        }
        fill();
    });
    button(tr("Raise/Lower..."), [&] {
        bool ok = false;
        const double dz = QInputDialog::getDouble(&dlg, tr("Raise/Lower"), tr("Change in elevation (m, selected rows or all):"), 0, -10000, 10000, 3, &ok);
        if (!ok)
            return;
        auto rows = selectedRows();
        if (rows.empty())
            for (int i = 0; i < int(f.pts.size()); ++i)
                rows.push_back(i);
        for (int r : rows)
            f.zs[size_t(r)] += dz;
        fill();
    });
    button(tr("Grade Between"), [&] {
        const auto rows = selectedRows();
        if (rows.size() >= 2)
            grading::gradeBetween(f, size_t(rows.front()), size_t(rows.back()));
        else
            grading::gradeBetween(f, 0, f.pts.size() - 1);
        fill();
    });
    button(tr("Insert Vertex"), [&] {
        const auto rows = selectedRows();
        const size_t r = rows.empty() ? 0 : size_t(rows.front());
        if (r + 1 >= f.pts.size())
            return;
        const WorldPoint m{(f.pts[r].x + f.pts[r + 1].x) / 2, (f.pts[r].y + f.pts[r + 1].y) / 2};
        grading::insertVertex(f, m);
        fill();
    });
    button(tr("Delete Vertex"), [&] {
        auto rows = selectedRows();
        std::reverse(rows.begin(), rows.end());
        for (int r : rows)
            if (f.pts.size() > 2) {
                f.pts.erase(f.pts.begin() + r);
                f.zs.erase(f.zs.begin() + r);
            }
        fill();
    });
    button(tr("Densify..."), [&] {
        bool ok = false;
        const double step = QInputDialog::getDouble(&dlg, tr("Densify"), tr("Maximum distance between vertices (m):"), 5, 0.1, 10000, 2, &ok);
        if (ok)
            grading::densify(f, step);
        fill();
    });
    button(tr("Reverse"), [&] {
        grading::reverse(f);
        fill();
    });
    lay->addLayout(buttons);
    lay->addWidget(okCancelBox(&dlg));
    fill();
    if (dlg.exec() != QDialog::Accepted)
        return;
    const QString newName = nameEdit->text().trimmed().isEmpty() ? f.name : nameEdit->text().trimmed();
    for (size_t i = 0; i < lines.size(); ++i)
        if (i != index && lines[i].name == newName) {
            m_commandLine->print(tr("There is already a feature line named \"%1\" in this site.").arg(newName));
            return;
        }
    std::map<QString, QByteArray> changes;
    // Gradings que usam a feature line acompanham o nome novo.
    if (newName != f.name)
        for (const auto& [gf, gx] : m_doc->civilData()) {
            grading::Grading g;
            if (grading::isGrading(gx) && grading::gradingOf(gx, g) && g.featureFile == file && g.featureName == f.name) {
                g.featureName = newName;
                changes[gf] = civilstyle::carry(gx, grading::gradingXml(g));
            }
        }
    f.name = newName;
    f.style = style->currentText() == civilstyle::kStandard ? QString() : style->currentText();
    lines[index] = f;
    changes[file] = grading::featureLinesXml(site, lines);
    if (!applyCivil(changes, tr("Edit Feature Line"), false))
        return;
    m_commandLine->print(tr("Feature line \"%1\" updated: %2 vertices.").arg(f.name).arg(f.pts.size()));
}

// Janela do grading (criar ou editar).
bool MainWindow::civGradingDialog(grading::Grading& g, bool& makeSurface, const QString& title)
{
    const auto lines = civFeatureLines();
    if (lines.empty()) {
        m_commandLine->print(tr("Grading needs a feature line as the base (CREATEFEATURELINES)."));
        return false;
    }
    QDialog dlg(this);
    dlg.setWindowTitle(title);
    dlg.setMinimumWidth(480);
    auto* form = new QFormLayout(&dlg);
    auto* name = new QLineEdit(g.name, &dlg);
    auto* base = new QComboBox(&dlg);
    for (const auto& [f, n] : lines)
        base->addItem(QStringLiteral("%1 (%2)").arg(n, f.mid(kFlPrefix.size()).chopped(4)), QStringList{f, n});
    for (int i = 0; i < base->count(); ++i)
        if (base->itemData(i).toStringList() == QStringList{g.featureFile, g.featureName})
            base->setCurrentIndex(i);
    auto* style = new QComboBox(&dlg);
    style->addItems(civilstyle::names(&m_doc->civilData(), QStringLiteral("Grading")));
    style->setCurrentIndex(std::max(0, style->findText(g.style.isEmpty() ? civilstyle::kStandard : g.style)));
    auto* side = new QComboBox(&dlg);
    side->addItems({tr("Left"), tr("Right"), tr("Both sides")});
    side->setCurrentIndex(int(g.side));
    auto* criteria = new QComboBox(&dlg);
    criteria->addItems({tr("Surface (daylight)"), tr("Distance at grade"), tr("Elevation at slope")});
    criteria->setCurrentIndex(int(g.criteria));
    auto* surface = new QComboBox(&dlg);
    surface->addItem(tr("<none>"), QString());
    for (const auto& [f, n] : civItemList(QStringLiteral("Surface")))
        if (f != g.resultSurface)
            surface->addItem(n, f);
    surface->setCurrentIndex(std::max(0, surface->findData(g.surfaceFile)));
    if (g.surfaceFile.isEmpty() && surface->count() > 1)
        surface->setCurrentIndex(1);
    auto* cut = spin(&dlg, 0.01, 100, g.cutSlope, 2, QStringLiteral(" : 1"));
    auto* fillS = spin(&dlg, 0.01, 100, g.fillSlope, 2, QStringLiteral(" : 1"));
    auto* dist = spin(&dlg, 0, 10000, g.distance, 3, QStringLiteral(" m"));
    auto* grade = spin(&dlg, -1000, 1000, g.grade, 3, QStringLiteral(" %"));
    auto* elevation = spin(&dlg, -100000, 100000, g.elevation, 3, QStringLiteral(" m"));
    auto* maxD = spin(&dlg, 1, 100000, g.maxDistance, 2, QStringLiteral(" m"));
    auto* step = spin(&dlg, 0.1, 1000, g.step, 2, QStringLiteral(" m"));
    auto* infill = new QCheckBox(tr("Closed base: surface also inside the base (pad)"), &dlg);
    infill->setChecked(g.infill);
    auto* surf = new QCheckBox(tr("Create/update the grading surface (for volumes and profiles)"), &dlg);
    surf->setChecked(makeSurface);
    form->addRow(tr("Name:"), name);
    form->addRow(tr("Base feature line:"), base);
    form->addRow(tr("Style:"), style);
    form->addRow(tr("Side:"), side);
    form->addRow(tr("Criteria:"), criteria);
    form->addRow(tr("Existing ground surface:"), surface);
    form->addRow(tr("Cut slope (H:V):"), cut);
    form->addRow(tr("Fill slope (H:V):"), fillS);
    form->addRow(tr("Distance:"), dist);
    form->addRow(tr("Grade:"), grade);
    form->addRow(tr("Target elevation:"), elevation);
    form->addRow(tr("Daylight search up to:"), maxD);
    form->addRow(tr("Projection line spacing:"), step);
    form->addRow(QString(), infill);
    form->addRow(QString(), surf);
    auto enable = [&] {
        const int c = criteria->currentIndex();
        dist->setEnabled(c == 1);
        grade->setEnabled(c == 1);
        elevation->setEnabled(c == 2);
        maxD->setEnabled(c == 0);
        cut->setEnabled(c != 1);
        fillS->setEnabled(c != 1);
    };
    connect(criteria, &QComboBox::currentIndexChanged, &dlg, enable);
    enable();
    form->addRow(okCancelBox(&dlg));
    if (dlg.exec() != QDialog::Accepted)
        return false;
    const QStringList b = base->currentData().toStringList();
    g.name = name->text().trimmed().isEmpty() ? tr("Grading") : name->text().trimmed();
    g.featureFile = b.value(0);
    g.featureName = b.value(1);
    g.style = style->currentText() == civilstyle::kStandard ? QString() : style->currentText();
    g.side = grading::Side(side->currentIndex());
    g.criteria = grading::Criteria(criteria->currentIndex());
    g.surfaceFile = surface->currentData().toString();
    g.cutSlope = cut->value();
    g.fillSlope = fillS->value();
    g.distance = dist->value();
    g.grade = grade->value();
    g.elevation = elevation->value();
    g.maxDistance = maxD->value();
    g.step = step->value();
    g.infill = infill->isChecked();
    makeSurface = surf->isChecked();
    if (g.criteria == grading::Criteria::Surface && g.surfaceFile.isEmpty()) {
        m_commandLine->print(tr("Daylight to surface needs the existing ground surface."));
        return false;
    }
    return true;
}

void MainWindow::civApplyGrading(const grading::Grading& gIn, bool makeSurface, const QString& oldFile, const QString& what)
{
    grading::Grading g = gIn;
    const QString file = grading::gradingFile(g.name);
    std::map<QString, QByteArray> changes;
    if (!oldFile.isEmpty() && oldFile != file)
        changes[oldFile] = QByteArray(); // renomeado
    if (makeSurface && g.resultSurface.isEmpty()) {
        QStringList taken = civNameList(QStringLiteral("Surface"));
        g.resultSurface = civildesign::fileName(QStringLiteral("Surface"), taken.contains(g.name) ? civildesign::uniqueName(g.name, taken) : g.name);
    } else if (!makeSurface) {
        g.resultSurface.clear();
    }
    const auto fit = m_doc->civilData().find(g.featureFile);
    const auto lines = fit == m_doc->civilData().end() ? std::vector<grading::FeatureLine>{} : grading::featureLinesOf(fit->second);
    const grading::FeatureLine* base = grading::findLine(lines, g.featureName);
    if (!base) {
        m_commandLine->print(tr("The base feature line was not found."));
        return;
    }
    landxml::Tin ground;
    const auto sit = m_doc->civilData().find(g.surfaceFile);
    const bool hasGround = sit != m_doc->civilData().end() && landxml::tin(sit->second, ground);
    const grading::Result r = grading::compute(g, *base, hasGround ? &ground : nullptr);
    const auto old = m_doc->civilData().find(oldFile.isEmpty() ? file : oldFile);
    changes[file] = old != m_doc->civilData().end() ? civilstyle::carry(old->second, grading::gradingXml(g)) : grading::gradingXml(g);
    if (!g.resultSurface.isEmpty())
        changes[g.resultSurface] = grading::resultSurfaceXml(g, r);
    if (!applyCivil(changes, what, false))
        return;
    QString msg = tr("Grading \"%1\": %2 projection line(s).").arg(g.name).arg(r.base.size());
    if (hasGround)
        msg += tr(" Cut %1 m³, fill %2 m³ (net %3 m³).")
                   .arg(QString::number(r.cut, 'f', 2), QString::number(r.fill, 'f', 2), QString::number(r.fill - r.cut, 'f', 2));
    if (r.missed)
        msg += tr(" %n line(s) did not reach the ground within the search distance.", nullptr, r.missed);
    m_commandLine->print(msg);
}

void MainWindow::civGradingTools()
{
    grading::Grading g;
    QString f, n;
    if (civSelectedFeatureLine(f, n)) {
        g.featureFile = f;
        g.featureName = n;
    }
    QStringList taken;
    for (const auto& [file, xml] : m_doc->civilData()) {
        grading::Grading o;
        if (grading::isGrading(xml) && grading::gradingOf(xml, o))
            taken << o.name;
    }
    g.name = civildesign::uniqueName(tr("Grading"), taken);
    bool makeSurface = true;
    if (!civGradingDialog(g, makeSurface, tr("Grading Creation Tools")))
        return;
    if (taken.contains(g.name)) {
        m_commandLine->print(tr("There is already a grading named \"%1\".").arg(g.name));
        return;
    }
    civApplyGrading(g, makeSurface, QString(), tr("Create Grading"));
}

void MainWindow::civEditGrading()
{
    QString file;
    for (quint64 id : m_doc->selection())
        if (const EntityPtr e = m_doc->entity(id); e && e->type() == EntityType::Civil) {
            const auto& c = static_cast<const CivilEntity&>(*e);
            const auto it = m_doc->civilData().find(c.file);
            if (it != m_doc->civilData().end() && grading::isGrading(it->second))
                file = c.file;
        }
    if (file.isEmpty()) {
        std::vector<std::pair<QString, QString>> all;
        for (const auto& [f, xml] : m_doc->civilData()) {
            grading::Grading o;
            if (grading::isGrading(xml) && grading::gradingOf(xml, o))
                all.push_back({f, o.name});
        }
        if (all.empty()) {
            m_commandLine->print(tr("EDITGRADING: the drawing has no gradings (GRADINGTOOLS)."));
            return;
        }
        if (all.size() == 1) {
            file = all.front().first;
        } else {
            QStringList names;
            for (const auto& a : all)
                names << a.second;
            bool ok = false;
            const QString pickName = QInputDialog::getItem(this, tr("Edit Grading"), tr("Grading:"), names, 0, false, &ok);
            if (!ok)
                return;
            file = all[size_t(names.indexOf(pickName))].first;
        }
    }
    grading::Grading g;
    if (!grading::gradingOf(m_doc->civilData().at(file), g))
        return;
    bool makeSurface = !g.resultSurface.isEmpty();
    const QString oldName = g.name;
    if (!civGradingDialog(g, makeSurface, tr("Edit Grading - %1").arg(oldName)))
        return;
    if (g.name != oldName && m_doc->civilData().count(grading::gradingFile(g.name))) {
        m_commandLine->print(tr("There is already a grading named \"%1\".").arg(g.name));
        return;
    }
    civApplyGrading(g, makeSurface, file, tr("Edit Grading"));
}
