// Rede de tubulação: CREATENETWORK (regras + lançamento por cliques) e EDITNETWORK (tabelas de
// estruturas e tubos, regras, continuar o lançamento).
#include "MainWindow.h"

#include "CivilDesign.h"
#include "CivilPipes.h"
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
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTabWidget>
#include <QTableWidget>
#include <QVBoxLayout>

#include <cmath>
#include <memory>

namespace {
QDoubleSpinBox* pspin(QWidget* parent, double lo, double hi, double v, int dec, const QString& suffix)
{
    auto* s = new QDoubleSpinBox(parent);
    s->setRange(lo, hi);
    s->setDecimals(dec);
    s->setValue(v);
    s->setSuffix(suffix);
    return s;
}
QString ptext(const QTableWidget* t, int r, int c) { return t->item(r, c) ? t->item(r, c)->text().trimmed() : QString(); }
double pnum(const QTableWidget* t, int r, int c, double def)
{
    bool ok = false;
    const double v = QLocale::c().toDouble(ptext(t, r, c), &ok);
    return ok ? v : def;
}
QString f3(double v) { return QString::number(v, 'f', 3); }
QTableWidgetItem* readOnly(const QString& s)
{
    auto* it = new QTableWidgetItem(s);
    it->setFlags(it->flags() & ~Qt::ItemIsEditable);
    return it;
}
} // namespace

bool MainWindow::civNetworkDialog(pipes::Network& n, const QString& title, bool full, bool* layout)
{
    QDialog dlg(this);
    dlg.setWindowTitle(title);
    auto* lay = new QVBoxLayout(&dlg);
    auto* tabs = new QTabWidget(&dlg);
    lay->addWidget(tabs);

    auto* page = new QWidget(tabs);
    auto* form = new QFormLayout(page);
    auto* name = new QLineEdit(n.name, page);
    auto* surface = new QComboBox(page);
    surface->addItem(tr("<none: type the rim elevations>"), QString());
    for (const auto& [f, s] : civItemList(QStringLiteral("Surface")))
        surface->addItem(s, f);
    surface->setCurrentIndex(std::max(0, surface->findData(n.surface)));
    auto* pipeDia = pspin(page, 100, 5000, n.pipeDia * 1000, 0, QStringLiteral(" mm"));
    pipeDia->setSingleStep(100);
    auto* structDia = pspin(page, 0.3, 10, n.structDia, 2, QStringLiteral(" m"));
    auto* material = new QComboBox(page);
    material->setEditable(true);
    material->addItems(pipes::materials());
    material->setCurrentText(n.material);
    auto* cover = pspin(page, 0, 20, n.rules.minCover, 2, QStringLiteral(" m"));
    auto* minSlope = pspin(page, 0, 100, n.rules.minSlope, 3, QStringLiteral(" %"));
    auto* maxSlope = pspin(page, 0, 100, n.rules.maxSlope, 3, QStringLiteral(" %"));
    auto* drop = pspin(page, 0, 5, n.rules.drop, 3, QStringLiteral(" m"));
    auto* sump = pspin(page, 0, 5, n.rules.sumpDepth, 3, QStringLiteral(" m"));
    auto* maxDepth = pspin(page, 0.5, 50, n.rules.maxDepth, 2, QStringLiteral(" m"));
    auto* autoDesign = new QCheckBox(tr("Calculate the inverts by the rules (clear to keep the typed inverts)"), page);
    autoDesign->setChecked(n.autoDesign);
    form->addRow(tr("Name:"), name);
    form->addRow(tr("Surface (rim elevations):"), surface);
    form->addRow(tr("Pipe diameter (new pipes):"), pipeDia);
    form->addRow(tr("Structure diameter (new structures):"), structDia);
    form->addRow(tr("Material:"), material);
    form->addRow(new QLabel(tr("<b>Design rules</b>"), page));
    form->addRow(tr("Minimum cover (over the pipe top):"), cover);
    form->addRow(tr("Minimum slope:"), minSlope);
    form->addRow(tr("Maximum slope:"), maxSlope);
    form->addRow(tr("Drop across the structure:"), drop);
    form->addRow(tr("Sump below the lowest pipe:"), sump);
    form->addRow(tr("Maximum structure depth (check):"), maxDepth);
    form->addRow(autoDesign);
    tabs->addTab(page, tr("Network"));

    QTableWidget* st = nullptr;
    QTableWidget* pt = nullptr;
    QPushButton* layoutBtn = nullptr;
    if (full) {
        auto table = [&](const QStringList& headers, const QString& label, QPushButton*& remove, QPushButton** extra, const QString& extraText) {
            auto* w = new QWidget(tabs);
            auto* v = new QVBoxLayout(w);
            auto* t = new QTableWidget(0, int(headers.size()), w);
            t->setHorizontalHeaderLabels(headers);
            t->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
            t->horizontalHeader()->setStretchLastSection(true);
            t->verticalHeader()->setVisible(false);
            v->addWidget(t);
            auto* row = new QHBoxLayout;
            remove = new QPushButton(tr("Remove"), w);
            row->addWidget(remove);
            if (extra) {
                *extra = new QPushButton(extraText, w);
                row->addWidget(*extra);
            }
            row->addStretch();
            v->addLayout(row);
            tabs->addTab(w, label);
            return t;
        };
        QPushButton *remS = nullptr, *remP = nullptr, *reverse = nullptr;
        st = table({tr("Name"), tr("Easting"), tr("Northing"), tr("Rim"), tr("Sump"), tr("Diameter (m)"), tr("Depth (m)")}, tr("Structures"), remS,
                   nullptr, QString());
        pt = table({tr("Name"), tr("Start (upstream)"), tr("End (downstream)"), tr("Diameter (mm)"), tr("Start invert"), tr("End invert"),
                    tr("Material"), tr("Length (m)"), tr("Slope (%)")},
                   tr("Pipes"), remP, &reverse, tr("Reverse Flow"));
        st->setRowCount(int(n.structs.size()));
        for (int r = 0; r < st->rowCount(); ++r) {
            const pipes::Structure& s = n.structs[size_t(r)];
            auto* it = new QTableWidgetItem(s.name);
            it->setData(Qt::UserRole, s.name);
            st->setItem(r, 0, it);
            st->setItem(r, 1, new QTableWidgetItem(f3(s.c.x)));
            st->setItem(r, 2, new QTableWidgetItem(f3(s.c.y)));
            st->setItem(r, 3, new QTableWidgetItem(f3(s.rim)));
            st->setItem(r, 4, new QTableWidgetItem(f3(s.sump)));
            st->setItem(r, 5, new QTableWidgetItem(QString::number(s.dia, 'f', 2)));
            st->setItem(r, 6, readOnly(f3(s.rim - s.sump)));
        }
        pt->setRowCount(int(n.pipes.size()));
        for (int r = 0; r < pt->rowCount(); ++r) {
            const pipes::Pipe& p = n.pipes[size_t(r)];
            pt->setItem(r, 0, new QTableWidgetItem(p.name));
            pt->setItem(r, 1, new QTableWidgetItem(p.start));
            pt->setItem(r, 2, new QTableWidgetItem(p.end));
            pt->setItem(r, 3, new QTableWidgetItem(QString::number(p.dia * 1000, 'f', 0)));
            pt->setItem(r, 4, new QTableWidgetItem(f3(p.inv0)));
            pt->setItem(r, 5, new QTableWidgetItem(f3(p.inv1)));
            pt->setItem(r, 6, new QTableWidgetItem(p.material));
            const pipes::Structure* a = n.structure(p.start);
            const pipes::Structure* b = n.structure(p.end);
            const double L = a && b ? std::hypot(b->c.x - a->c.x, b->c.y - a->c.y) : 0;
            pt->setItem(r, 7, readOnly(f3(L)));
            pt->setItem(r, 8, readOnly(L > 0 ? f3((p.inv0 - p.inv1) / L * 100) : QString()));
        }
        QObject::connect(remS, &QPushButton::clicked, &dlg, [st, pt] {
            const int r = st->currentRow();
            if (r < 0)
                return;
            const QString gone = ptext(st, r, 0);
            st->removeRow(r);
            for (int i = pt->rowCount() - 1; i >= 0; --i)
                if (ptext(pt, i, 1) == gone || ptext(pt, i, 2) == gone)
                    pt->removeRow(i);
        });
        QObject::connect(remP, &QPushButton::clicked, &dlg, [pt] {
            if (pt->currentRow() >= 0)
                pt->removeRow(pt->currentRow());
        });
        QObject::connect(reverse, &QPushButton::clicked, &dlg, [pt] {
            const int r = pt->currentRow();
            if (r < 0)
                return;
            const QString a = ptext(pt, r, 1), b = ptext(pt, r, 2), i0 = ptext(pt, r, 4), i1 = ptext(pt, r, 5);
            pt->item(r, 1)->setText(b);
            pt->item(r, 2)->setText(a);
            pt->item(r, 4)->setText(i1);
            pt->item(r, 5)->setText(i0);
        });
        auto* hint = new QLabel(tr("Typed inverts are kept only when \"Calculate the inverts by the rules\" is cleared. Renaming a structure "
                                   "updates its pipes."),
                                &dlg);
        hint->setWordWrap(true);
        lay->addWidget(hint);
        dlg.resize(980, 560);
    }
    auto* box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    if (full && layout) {
        layoutBtn = box->addButton(tr("OK and Add Parts"), QDialogButtonBox::AcceptRole);
        QObject::connect(layoutBtn, &QPushButton::clicked, &dlg, [layout] { *layout = true; });
    }
    QObject::connect(box, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(box, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    lay->addWidget(box);
    if (dlg.exec() != QDialog::Accepted)
        return false;
    n.name = name->text().trimmed().isEmpty() ? n.name : name->text().trimmed();
    n.surface = surface->currentData().toString();
    n.pipeDia = pipeDia->value() / 1000;
    n.structDia = structDia->value();
    n.material = material->currentText().trimmed();
    n.rules.minCover = cover->value();
    n.rules.minSlope = minSlope->value();
    n.rules.maxSlope = maxSlope->value();
    n.rules.drop = drop->value();
    n.rules.sumpDepth = sump->value();
    n.rules.maxDepth = maxDepth->value();
    n.autoDesign = autoDesign->isChecked();
    if (full) {
        std::map<QString, QString> renamed;
        std::vector<pipes::Structure> structs;
        for (int r = 0; r < st->rowCount(); ++r) {
            pipes::Structure s;
            s.name = ptext(st, r, 0);
            const QString old = st->item(r, 0) ? st->item(r, 0)->data(Qt::UserRole).toString() : QString();
            if (s.name.isEmpty())
                s.name = old;
            if (!old.isEmpty() && old != s.name)
                renamed[old] = s.name;
            s.c = {pnum(st, r, 1, 0), pnum(st, r, 2, 0)};
            s.rim = pnum(st, r, 3, 0);
            s.sump = pnum(st, r, 4, s.rim - 1.5);
            s.dia = std::max(0.3, pnum(st, r, 5, n.structDia));
            structs.push_back(s);
        }
        std::vector<pipes::Pipe> ps;
        for (int r = 0; r < pt->rowCount(); ++r) {
            pipes::Pipe p;
            p.name = ptext(pt, r, 0);
            p.start = ptext(pt, r, 1);
            p.end = ptext(pt, r, 2);
            // Nomes de estrutura trocados: o tubo acompanha (a não ser que o nome já tenha sido digitado novo).
            if (renamed.count(p.start))
                p.start = renamed[p.start];
            if (renamed.count(p.end))
                p.end = renamed[p.end];
            p.dia = std::max(0.05, pnum(pt, r, 3, n.pipeDia * 1000) / 1000);
            p.inv0 = pnum(pt, r, 4, 0);
            p.inv1 = pnum(pt, r, 5, 0);
            p.material = ptext(pt, r, 6);
            ps.push_back(p);
        }
        n.structs = structs;
        n.pipes = ps;
    }
    return true;
}

bool MainWindow::civApplyNetwork(pipes::Network n, const QString& oldFile, const QString& what)
{
    landxml::Tin tin;
    const auto sit = m_doc->civilData().find(n.surface);
    const bool hasTin = !n.surface.isEmpty() && sit != m_doc->civilData().end() && landxml::tin(sit->second, tin);
    pipes::design(n, hasTin ? &tin : nullptr);
    const QString file = pipes::networkFile(n.name);
    std::map<QString, QByteArray> changes{{file, pipes::networkXml(n)}};
    if (!oldFile.isEmpty() && oldFile != file) {
        changes[file] = civilstyle::carry(m_doc->civilData().at(oldFile), changes[file]);
        changes[oldFile] = QByteArray();
    }
    if (!applyCivil(changes, what, false))
        return false;
    m_commandLine->print(tr("Pipe network \"%1\": %2 structure(s), %3 pipe(s).").arg(n.name).arg(n.structs.size()).arg(n.pipes.size()));
    const QStringList problems = pipes::check(n);
    for (const QString& p : problems)
        m_commandLine->print(QStringLiteral("  ! ") + p);
    if (problems.isEmpty() && !n.pipes.empty())
        m_commandLine->print(tr("  All pipes and structures meet the design rules."));
    return true;
}

void MainWindow::civLayoutNetwork(const pipes::Network& start, const QString& oldFile)
{
    struct State
    {
        pipes::Network net;
        QString prev; // estrutura de onde sai o próximo tubo
        std::vector<std::pair<pipes::Network, QString>> undo;
        landxml::Tin tin;
        bool hasTin = false;
    };
    auto s = std::make_shared<State>();
    s->net = start;
    if (const auto it = m_doc->civilData().find(start.surface); !start.surface.isEmpty() && it != m_doc->civilData().end())
        s->hasTin = landxml::tin(it->second, s->tin);
    const QString what = oldFile.isEmpty() ? tr("Create Pipe Network") : tr("Edit Pipe Network");
    ToolManager::CivilPick pick;
    pick.prompt = [s] {
        return s->prev.isEmpty() ? tr("Pipe network \"%1\": pick a structure location (or click an existing structure), Enter to finish:").arg(s->net.name)
                                 : tr("Next structure downstream of %1 [N = new branch, U = undo], Enter to finish:").arg(s->prev);
    };
    pick.point = [s](const WorldPoint& p, double z) {
        s->undo.push_back({s->net, s->prev});
        QString hit;
        for (const pipes::Structure& st : s->net.structs)
            if (std::hypot(st.c.x - p.x, st.c.y - p.y) <= std::max(st.dia / 2, 0.5))
                hit = st.name;
        if (hit.isEmpty()) {
            pipes::Structure st;
            st.name = s->net.nextStructureName();
            st.c = p;
            st.dia = s->net.structDia;
            double zg = z;
            if (s->hasTin && s->tin.elevation(p.x, p.y, zg))
                z = zg;
            st.rim = z;
            st.sump = z - 1.5;
            s->net.structs.push_back(st);
            hit = st.name;
        }
        if (!s->prev.isEmpty() && s->prev != hit) {
            pipes::Pipe pp;
            pp.name = s->net.nextPipeName();
            pp.start = s->prev;
            pp.end = hit;
            pp.dia = s->net.pipeDia;
            pp.material = s->net.material;
            s->net.pipes.push_back(pp);
        }
        s->prev = hit;
    };
    pick.text = [s](const QString& t) {
        const QString k = t.trimmed().toUpper();
        if (k == QLatin1String("N")) {
            s->prev.clear();
            return true;
        }
        if (k == QLatin1String("U") && !s->undo.empty()) {
            s->net = s->undo.back().first;
            s->prev = s->undo.back().second;
            s->undo.pop_back();
            return true;
        }
        return false;
    };
    pick.enter = [this, s, oldFile, what] {
        m_tools->endCivilPick();
        if (s->net.structs.empty()) {
            m_commandLine->print(tr("%1: nothing was laid out.").arg(what));
            return;
        }
        civApplyNetwork(s->net, oldFile, what);
    };
    pick.preview = [s](const WorldPoint& cursor, std::vector<EntityPtr>& out) {
        for (const pipes::Structure& st : s->net.structs)
            out.push_back(std::make_shared<CircleEntity>(st.c, std::max(st.dia / 2, 0.3)));
        for (const pipes::Pipe& p : s->net.pipes)
            if (const pipes::Structure *a = s->net.structure(p.start), *b = s->net.structure(p.end); a && b)
                out.push_back(std::make_shared<LineEntity>(a->c, b->c));
        if (const pipes::Structure* a = s->net.structure(s->prev))
            out.push_back(std::make_shared<LineEntity>(a->c, cursor));
    };
    showDrawing();
    m_tools->startCivilPick(std::move(pick));
}

void MainWindow::civCreateNetwork()
{
    pipes::Network n;
    n.name = civildesign::uniqueName(tr("Storm Network"), civNameList(QStringLiteral("PipeNetwork")));
    const auto surfaces = civItemList(QStringLiteral("Surface"));
    if (!surfaces.empty())
        n.surface = surfaces.front().first;
    if (!civNetworkDialog(n, tr("Create Pipe Network"), false, nullptr))
        return;
    if (m_doc->civilData().count(pipes::networkFile(n.name))) {
        m_commandLine->print(tr("There is already a pipe network named \"%1\".").arg(n.name));
        return;
    }
    civLayoutNetwork(n, QString());
}

void MainWindow::civEditNetwork()
{
    const QString file = civChooseItem(tr("Edit Pipe Network"), pipes::isNetwork);
    if (file.isEmpty()) {
        m_commandLine->print(tr("EDITNETWORK: the drawing has no pipe networks (CREATENETWORK)."));
        return;
    }
    pipes::Network n;
    if (!pipes::networkOf(m_doc->civilData().at(file), n))
        return;
    bool layout = false;
    if (!civNetworkDialog(n, tr("Edit Pipe Network - %1").arg(n.name), true, &layout))
        return;
    if (pipes::networkFile(n.name) != file && m_doc->civilData().count(pipes::networkFile(n.name))) {
        m_commandLine->print(tr("There is already a pipe network named \"%1\".").arg(n.name));
        return;
    }
    if (layout) {
        civLayoutNetwork(n, file);
        return;
    }
    civApplyNetwork(n, file, tr("Edit Pipe Network"));
}
