// Lotes (parcels): CREATEPARCELFROMOBJECTS, CREATEPARCELBYLAYOUT e EDITPARCEL. Cada site é um item
// "Parcels - site.xml" do civil (LandXML <Parcels>), desenhado por LandXml.cpp com o estilo Parcel.
#include "MainWindow.h"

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
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QSplitter>
#include <QTableWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <memory>
#include <set>

namespace {
QDialogButtonBox* okButtons(QDialog* dlg)
{
    auto* b = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, dlg);
    QObject::connect(b, &QDialogButtonBox::accepted, dlg, &QDialog::accept);
    QObject::connect(b, &QDialogButtonBox::rejected, dlg, &QDialog::reject);
    return b;
}
QString n3(double v) { return QString::number(v, 'f', 3); }
double dist(const WorldPoint& a, const WorldPoint& b) { return std::hypot(b.x - a.x, b.y - a.y); }

// Próximo número livre de "prefixo N".
int nextNumber(const std::vector<landxml::ParcelDef>& parcels, const QString& prefix)
{
    int n = 0;
    for (const auto& p : parcels)
        if (p.name.startsWith(prefix)) {
            bool ok = false;
            const int v = p.name.mid(prefix.size()).trimmed().toInt(&ok);
            if (ok)
                n = std::max(n, v);
        }
    return n + 1;
}
} // namespace

std::vector<landxml::ParcelDef> MainWindow::civSiteParcels(const QString& site) const
{
    const auto it = m_doc->civilData().find(civildesign::fileName(QStringLiteral("Parcels"), site));
    return it == m_doc->civilData().end() ? std::vector<landxml::ParcelDef>() : landxml::parcelsOf(it->second);
}

// Site, prefixo e número inicial dos lotes novos. Falso se cancelou.
bool MainWindow::civParcelNaming(const QString& title, QString& site, QString& prefix, int& start, QString& desc, bool* erase)
{
    QDialog dlg(this);
    dlg.setWindowTitle(title);
    auto* form = new QFormLayout(&dlg);
    auto* siteBox = new QComboBox(&dlg);
    siteBox->setEditable(true);
    for (const auto& [file, n] : civItemList(QStringLiteral("Parcels")))
        siteBox->addItem(n);
    if (siteBox->count() == 0)
        siteBox->addItem(tr("Site 1"));
    const QString selFile = selectedCivilFile(QStringLiteral("Parcels"));
    if (!selFile.isEmpty()) {
        QString n;
        landxml::kindOf(m_doc->civilData().at(selFile), &n);
        siteBox->setCurrentText(n);
    }
    form->addRow(tr("Site:"), siteBox);
    auto* pre = new QLineEdit(prefix, &dlg);
    form->addRow(tr("Name prefix:"), pre);
    auto* num = new QSpinBox(&dlg);
    num->setRange(1, 1000000);
    auto updateNum = [&] { num->setValue(nextNumber(civSiteParcels(siteBox->currentText().trimmed()), pre->text())); };
    updateNum();
    connect(siteBox, &QComboBox::currentTextChanged, &dlg, updateNum);
    connect(pre, &QLineEdit::textChanged, &dlg, updateNum);
    form->addRow(tr("Start number:"), num);
    auto* d = new QLineEdit(&dlg);
    form->addRow(tr("Description:"), d);
    QCheckBox* er = nullptr;
    if (erase) {
        er = new QCheckBox(tr("Erase the source objects"), &dlg);
        form->addRow(QString(), er);
    }
    form->addRow(okButtons(&dlg));
    if (dlg.exec() != QDialog::Accepted)
        return false;
    site = siteBox->currentText().trimmed();
    if (site.isEmpty())
        site = tr("Site 1");
    prefix = pre->text();
    start = num->value();
    desc = d->text().trimmed();
    if (erase)
        *erase = er->isChecked();
    return true;
}

void MainWindow::civParcelsFromObjects()
{
    auto ids = std::make_shared<std::vector<quint64>>();
    auto closedPolyline = [this](quint64 id) {
        const EntityPtr e = m_doc->entity(id);
        if (!e)
            return false;
        if (e->type() == EntityType::Polyline) {
            const auto& pl = static_cast<const PolylineEntity&>(*e);
            return pl.points.size() >= 3 && (pl.closed || dist(pl.points.front(), pl.points.back()) < 1e-6);
        }
        return e->type() == EntityType::Circle;
    };
    auto finish = [this, ids] {
        m_tools->endCivilPick();
        if (ids->empty()) {
            m_commandLine->print(tr("CREATEPARCELFROMOBJECTS: no closed polyline selected."));
            return;
        }
        QString site, prefix = tr("Lot") + QLatin1Char(' '), desc;
        int start = 1;
        bool erase = false;
        if (!civParcelNaming(tr("Create Parcels from Objects"), site, prefix, start, desc, &erase))
            return;
        std::vector<landxml::ParcelDef> parcels = civSiteParcels(site);
        std::set<QString> taken;
        for (const auto& p : parcels)
            taken.insert(p.name);
        int made = 0;
        std::vector<std::pair<quint64, EntityPtr>> gone;
        for (quint64 id : *ids) {
            const EntityPtr e = m_doc->entity(id);
            if (!e)
                continue;
            landxml::ParcelDef p;
            if (e->type() == EntityType::Polyline) {
                const auto& pl = static_cast<const PolylineEntity&>(*e);
                p.pts = pl.points;
                p.bulges = pl.bulges;
                p.bulges.resize(p.pts.size(), 0.0);
                if (!pl.closed && dist(p.pts.front(), p.pts.back()) < 1e-6) {
                    p.pts.pop_back();
                    p.bulges.pop_back();
                }
            } else if (e->type() == EntityType::Circle) {
                const auto& c = static_cast<const CircleEntity&>(*e);
                p.pts = {{c.center.x + c.radius, c.center.y}, {c.center.x - c.radius, c.center.y}};
                p.bulges = {1.0, 1.0};
                p.pts.insert(p.pts.begin() + 1, {c.center.x, c.center.y + c.radius}); // 3 vértices (meios-círculos em 2 arcos de 90 + 1 de 180)
                p.bulges = {std::tan(kPi / 8), std::tan(kPi / 8), 1.0};
            }
            if (p.pts.size() < 3)
                continue;
            QString name;
            int n = start;
            do
                name = prefix + QString::number(n++);
            while (taken.count(name));
            start = n;
            taken.insert(name);
            p.name = name;
            p.desc = desc;
            parcels.push_back(p);
            ++made;
            if (erase)
                gone.push_back({id, nullptr});
        }
        m_doc->beginUndoGroup();
        const bool ok = applyCivil({{civildesign::fileName(QStringLiteral("Parcels"), site), landxml::parcelsXml(site, parcels)}}, tr("Create Parcels"), false);
        if (ok && !gone.empty())
            m_doc->modifyEntities(gone, {}, tr("Create Parcels"));
        m_doc->endUndoGroup();
        if (!ok)
            return;
        m_commandLine->print(tr("%n parcel(s) created in site \"%1\".", nullptr, made).arg(site));
    };
    for (quint64 id : m_doc->selection())
        if (closedPolyline(id))
            ids->push_back(id);
    if (!ids->empty()) {
        finish();
        return;
    }
    showDrawing();
    // Um por vez; Enter termina.
    auto again = std::make_shared<std::function<void()>>();
    *again = [this, ids, closedPolyline, finish, again] {
        m_tools->startPickObject(
            tr("Select closed polylines for the parcels (%1 selected), Enter to finish:").arg(ids->size()),
            [this, ids, closedPolyline, again](quint64 id) {
                if (closedPolyline(id) && std::find(ids->begin(), ids->end(), id) == ids->end())
                    ids->push_back(id);
                else
                    m_commandLine->print(tr("Not a closed polyline."));
                (*again)();
            },
            {}, finish);
    };
    (*again)();
}

void MainWindow::civParcelByLayout()
{
    QString site, prefix = tr("Lot") + QLatin1Char(' '), desc;
    int start = 1;
    if (!civParcelNaming(tr("Parcel Creation Tools"), site, prefix, start, desc, nullptr))
        return;
    auto pts = std::make_shared<std::vector<WorldPoint>>();
    ToolManager::CivilPick pick;
    pick.prompt = [pts] {
        return pts->empty() ? tr("Parcel: first vertex:")
                            : tr("Parcel: next vertex (%1 so far), U to undo, Enter to close the parcel:").arg(pts->size());
    };
    pick.point = [pts](const WorldPoint& p, double) { pts->push_back(p); };
    pick.text = [pts](const QString& t) {
        if (t.trimmed().compare(QLatin1String("U"), Qt::CaseInsensitive) == 0 && !pts->empty()) {
            pts->pop_back();
            return true;
        }
        return false;
    };
    pick.enter = [this, pts, site, prefix, start, desc] {
        m_tools->endCivilPick();
        if (pts->size() < 3) {
            m_commandLine->print(tr("A parcel needs at least 3 vertices."));
            return;
        }
        std::vector<landxml::ParcelDef> parcels = civSiteParcels(site);
        std::set<QString> taken;
        for (const auto& p : parcels)
            taken.insert(p.name);
        landxml::ParcelDef p;
        int n = start;
        do
            p.name = prefix + QString::number(n++);
        while (taken.count(p.name));
        p.desc = desc;
        p.pts = *pts;
        p.bulges.assign(p.pts.size(), 0.0);
        parcels.push_back(p);
        if (!applyCivil({{civildesign::fileName(QStringLiteral("Parcels"), site), landxml::parcelsXml(site, parcels)}}, tr("Create Parcel"), false))
            return;
        m_commandLine->print(tr("Parcel \"%1\" created: area %2 m².").arg(p.name, QString::number(p.area(), 'f', 2)));
    };
    pick.preview = [pts](const WorldPoint& cursor, std::vector<EntityPtr>& out) {
        if (pts->empty())
            return;
        std::vector<WorldPoint> v = *pts;
        v.push_back(cursor);
        out.push_back(std::make_shared<PolylineEntity>(v, v.size() >= 3));
    };
    showDrawing();
    m_tools->startCivilPick(std::move(pick));
}

void MainWindow::civEditParcel()
{
    const auto sites = civItemList(QStringLiteral("Parcels"));
    if (sites.empty()) {
        m_commandLine->print(tr("EDITPARCEL: the drawing has no parcels (CREATEPARCELFROMOBJECTS or CREATEPARCELBYLAYOUT)."));
        return;
    }
    QString file = selectedCivilFile(QStringLiteral("Parcels"));
    QString selectedName;
    for (quint64 id : m_doc->selection())
        if (const EntityPtr e = m_doc->entity(id); e && e->type() == EntityType::Civil) {
            const auto& c = static_cast<const CivilEntity&>(*e);
            if (c.kind == CivilEntity::Kind::Parcel) {
                file = c.file;
                selectedName = c.name;
            }
        }
    if (file.isEmpty())
        file = sites.front().first;

    QDialog dlg(this);
    dlg.setWindowTitle(tr("Edit Parcels"));
    dlg.resize(900, 560);
    auto* lay = new QVBoxLayout(&dlg);
    auto* top = new QFormLayout;
    auto* siteBox = new QComboBox(&dlg);
    for (const auto& [f, n] : sites)
        siteBox->addItem(n, f);
    siteBox->setCurrentIndex(std::max(0, siteBox->findData(file)));
    top->addRow(tr("Site:"), siteBox);
    lay->addLayout(top);
    auto* split = new QSplitter(&dlg);
    lay->addWidget(split, 1);
    auto* left = new QWidget(split);
    auto* ll = new QVBoxLayout(left);
    ll->setContentsMargins(0, 0, 0, 0);
    auto* table = new QTableWidget(0, 4, left);
    table->setHorizontalHeaderLabels({tr("Name"), tr("Description"), tr("Area (m²)"), tr("Perimeter (m)")});
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    ll->addWidget(table, 1);
    auto* lb = new QHBoxLayout;
    auto* del = new QPushButton(tr("Delete Parcel"), left);
    auto* renumber = new QPushButton(tr("Renumber..."), left);
    lb->addWidget(del);
    lb->addWidget(renumber);
    lb->addStretch();
    ll->addLayout(lb);
    auto* right = new QWidget(split);
    auto* rl = new QVBoxLayout(right);
    rl->setContentsMargins(0, 0, 0, 0);
    rl->addWidget(new QLabel(tr("Vertices of the selected parcel (bulge: 0 = straight, tan(angle/4) = arc):"), right));
    auto* verts = new QTableWidget(0, 3, right);
    verts->setHorizontalHeaderLabels({tr("Easting"), tr("Northing"), tr("Bulge")});
    verts->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    rl->addWidget(verts, 1);
    auto* vb = new QHBoxLayout;
    auto* addV = new QPushButton(tr("Insert Vertex"), right);
    auto* delV = new QPushButton(tr("Remove Vertex"), right);
    vb->addWidget(addV);
    vb->addWidget(delV);
    vb->addStretch();
    rl->addLayout(vb);
    split->setStretchFactor(0, 3);
    split->setStretchFactor(1, 2);
    lay->addWidget(okButtons(&dlg));

    // Estado: os lotes de cada site mudado.
    std::map<QString, std::vector<landxml::ParcelDef>> edited;
    QString curFile;
    int curRow = -1;
    bool loading = false;
    auto parcelsOfFile = [&](const QString& f) -> std::vector<landxml::ParcelDef>& {
        auto it = edited.find(f);
        if (it == edited.end())
            it = edited.emplace(f, landxml::parcelsOf(m_doc->civilData().at(f))).first;
        return it->second;
    };
    auto saveVerts = [&] {
        if (curFile.isEmpty() || curRow < 0)
            return;
        auto& ps = parcelsOfFile(curFile);
        if (curRow >= int(ps.size()))
            return;
        std::vector<WorldPoint> pts;
        std::vector<double> bul;
        for (int r = 0; r < verts->rowCount(); ++r) {
            bool okx = false, oky = false;
            const double x = QLocale::c().toDouble(verts->item(r, 0) ? verts->item(r, 0)->text() : QString(), &okx);
            const double y = QLocale::c().toDouble(verts->item(r, 1) ? verts->item(r, 1)->text() : QString(), &oky);
            if (!okx || !oky)
                continue;
            pts.push_back({x, y});
            bul.push_back(verts->item(r, 2) ? QLocale::c().toDouble(verts->item(r, 2)->text()) : 0.0);
        }
        if (pts.size() >= 3) {
            ps[size_t(curRow)].pts = pts;
            ps[size_t(curRow)].bulges = bul;
        }
    };
    auto showVerts = [&](int row) {
        saveVerts();
        curRow = row;
        loading = true;
        verts->setRowCount(0);
        auto& ps = parcelsOfFile(curFile);
        if (row >= 0 && row < int(ps.size()))
            for (size_t i = 0; i < ps[size_t(row)].pts.size(); ++i) {
                const int r = verts->rowCount();
                verts->insertRow(r);
                verts->setItem(r, 0, new QTableWidgetItem(n3(ps[size_t(row)].pts[i].x)));
                verts->setItem(r, 1, new QTableWidgetItem(n3(ps[size_t(row)].pts[i].y)));
                verts->setItem(r, 2, new QTableWidgetItem(QString::number(i < ps[size_t(row)].bulges.size() ? ps[size_t(row)].bulges[i] : 0.0, 'g', 8)));
            }
        loading = false;
    };
    auto fill = [&](const QString& f, const QString& select) {
        saveVerts();
        curRow = -1;
        curFile = f;
        loading = true;
        table->setRowCount(0);
        int sel = 0;
        for (const auto& p : parcelsOfFile(f)) {
            const int r = table->rowCount();
            table->insertRow(r);
            table->setItem(r, 0, new QTableWidgetItem(p.name));
            table->setItem(r, 1, new QTableWidgetItem(p.desc));
            auto* a = new QTableWidgetItem(QString::number(p.area(), 'f', 2));
            a->setFlags(a->flags() & ~Qt::ItemIsEditable);
            table->setItem(r, 2, a);
            auto* pe = new QTableWidgetItem(QString::number(p.perimeter(), 'f', 2));
            pe->setFlags(pe->flags() & ~Qt::ItemIsEditable);
            table->setItem(r, 3, pe);
            if (p.name == select)
                sel = r;
        }
        loading = false;
        if (table->rowCount() > 0) {
            table->selectRow(sel);
            showVerts(sel);
        } else {
            verts->setRowCount(0);
        }
    };
    connect(table, &QTableWidget::currentCellChanged, &dlg, [&](int row) {
        if (!loading && row != curRow)
            showVerts(row);
    });
    connect(table, &QTableWidget::itemChanged, &dlg, [&](QTableWidgetItem* it) {
        if (loading)
            return;
        auto& ps = parcelsOfFile(curFile);
        if (it->row() < int(ps.size())) {
            if (it->column() == 0)
                ps[size_t(it->row())].name = it->text().trimmed();
            else if (it->column() == 1)
                ps[size_t(it->row())].desc = it->text().trimmed();
        }
    });
    connect(siteBox, &QComboBox::currentIndexChanged, &dlg, [&] { fill(siteBox->currentData().toString(), QString()); });
    connect(del, &QPushButton::clicked, &dlg, [&] {
        const int r = table->currentRow();
        auto& ps = parcelsOfFile(curFile);
        if (r < 0 || r >= int(ps.size()))
            return;
        curRow = -1;
        ps.erase(ps.begin() + r);
        fill(curFile, QString());
    });
    connect(renumber, &QPushButton::clicked, &dlg, [&] {
        QDialog d(&dlg);
        d.setWindowTitle(tr("Renumber Parcels"));
        auto* f = new QFormLayout(&d);
        auto* pre = new QLineEdit(tr("Lot") + QLatin1Char(' '), &d);
        auto* st = new QSpinBox(&d);
        st->setRange(0, 1000000);
        st->setValue(1);
        auto* inc = new QSpinBox(&d);
        inc->setRange(1, 1000);
        inc->setValue(1);
        f->addRow(tr("Name prefix:"), pre);
        f->addRow(tr("Start number:"), st);
        f->addRow(tr("Increment:"), inc);
        f->addRow(okButtons(&d));
        if (d.exec() != QDialog::Accepted)
            return;
        saveVerts();
        auto& ps = parcelsOfFile(curFile);
        int n = st->value();
        for (auto& p : ps) {
            p.name = pre->text() + QString::number(n);
            n += inc->value();
        }
        curRow = -1;
        fill(curFile, QString());
    });
    connect(addV, &QPushButton::clicked, &dlg, [&] {
        const int r = std::max(0, verts->currentRow());
        if (verts->rowCount() == 0)
            return;
        // Novo vértice no meio do lado que começa na linha atual.
        const int nx = (r + 1) % verts->rowCount();
        auto val = [&](int row, int col) { return verts->item(row, col) ? QLocale::c().toDouble(verts->item(row, col)->text()) : 0.0; };
        const double x = (val(r, 0) + val(nx, 0)) / 2, y = (val(r, 1) + val(nx, 1)) / 2;
        verts->insertRow(r + 1);
        verts->setItem(r + 1, 0, new QTableWidgetItem(n3(x)));
        verts->setItem(r + 1, 1, new QTableWidgetItem(n3(y)));
        verts->setItem(r + 1, 2, new QTableWidgetItem(QStringLiteral("0")));
        if (verts->item(r, 2))
            verts->item(r, 2)->setText(QStringLiteral("0"));
    });
    connect(delV, &QPushButton::clicked, &dlg, [&] {
        if (verts->rowCount() > 3 && verts->currentRow() >= 0)
            verts->removeRow(verts->currentRow());
    });
    fill(file, selectedName);
    if (dlg.exec() != QDialog::Accepted)
        return;
    saveVerts();
    std::map<QString, QByteArray> changes;
    for (const auto& [f, ps] : edited) {
        QString site;
        landxml::parcelsOf(m_doc->civilData().at(f), &site);
        // Nomes repetidos: o segundo ganha um número.
        std::vector<landxml::ParcelDef> out = ps;
        std::set<QString> seen;
        for (auto& p : out) {
            if (p.name.isEmpty())
                p.name = tr("Lot") + QStringLiteral(" 1");
            QString n = p.name;
            for (int k = 2; seen.count(n); ++k)
                n = p.name + QStringLiteral(" (%1)").arg(k);
            p.name = n;
            seen.insert(n);
        }
        const QByteArray xml = landxml::parcelsXml(site, out);
        changes[f] = civilstyle::carry(m_doc->civilData().at(f), xml);
    }
    if (changes.empty())
        return;
    if (!applyCivil(changes, tr("Edit Parcels"), false))
        return;
    m_commandLine->print(tr("Parcels updated."));
}
