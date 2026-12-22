// Estilos dos objetos de civil e propriedades do alinhamento: o gerenciador de estilos
// (CIVILSTYLES), a troca do estilo de um objeto (OBJECTSTYLE / EDITOBJECTSTYLE) e a janela
// de propriedades do alinhamento (ALIGNMENTPROPERTIES: nome, descrição, tipo, estilo,
// estaca inicial e elementos).
#include "MainWindow.h"

#include "CivilDesign.h"
#include "CivilEntity.h"
#include "CivilStyleDialog.h"
#include "CivilStyles.h"
#include "CommandLine.h"
#include "Document.h"
#include "LandXml.h"
#include "LayerStandard.h"

#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDomDocument>
#include <QFormLayout>
#include <QGridLayout>
#include <QSignalBlocker>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpression>
#include <QTabWidget>
#include <QTableWidget>
#include <QVBoxLayout>

#include <cmath>

using namespace civildesign;

namespace {
QString numText(double v, int d) { return QString::number(v, 'f', d); }

// Os objetos que usam o estilo renomeado passam para o nome novo.
void renameInObjects(const std::map<QString, QByteArray>& civil, const QString& kind, const QString& from, const QString& to,
                     std::map<QString, QByteArray>& changes)
{
    for (const auto& [file, xml0] : civil) {
        const QByteArray& xml = changes.count(file) ? changes.at(file) : xml0;
        if (civilstyle::isStylesFile(file) || xml.isEmpty() || civilstyle::kindOfItem(xml) != kind)
            continue;
        civilstyle::ObjectStyle os = civilstyle::objectStyle(xml);
        if (os.style.compare(from, Qt::CaseInsensitive) == 0) {
            os.style = to;
            changes[file] = civilstyle::withObjectStyle(xml, os);
        }
    }
}

// Estacas dos perfis (terreno e greide) andam junto quando a estaca inicial muda.
void shiftProfiles(QDomElement al, double delta)
{
    auto shiftPairs = [delta](const QString& text) {
        const QStringList parts = text.split(QRegularExpression(QStringLiteral("[\\s,]+")), Qt::SkipEmptyParts);
        QStringList out;
        for (int i = 0; i < parts.size(); ++i)
            out << (i % 2 == 0 ? QString::number(parts[i].toDouble() + delta, 'f', 6) : parts[i]);
        return out.join(QLatin1Char(' '));
    };
    auto setText = [](QDomElement e, const QString& t) {
        while (e.hasChildNodes())
            e.removeChild(e.firstChild());
        e.appendChild(e.ownerDocument().createTextNode(t));
    };
    for (QDomElement pr = al.firstChildElement(QStringLiteral("Profile")); !pr.isNull(); pr = pr.nextSiblingElement(QStringLiteral("Profile"))) {
        for (QDomElement ps = pr.firstChildElement(QStringLiteral("ProfSurf")); !ps.isNull(); ps = ps.nextSiblingElement(QStringLiteral("ProfSurf"))) {
            QDomElement pl = ps.firstChildElement(QStringLiteral("PntList2D"));
            if (!pl.isNull())
                setText(pl, shiftPairs(pl.text()));
        }
        for (QDomElement pa = pr.firstChildElement(QStringLiteral("ProfAlign")); !pa.isNull(); pa = pa.nextSiblingElement(QStringLiteral("ProfAlign")))
            for (QDomElement v = pa.firstChildElement(); !v.isNull(); v = v.nextSiblingElement())
                setText(v, shiftPairs(v.text()));
    }
}
} // namespace

QStringList MainWindow::civLayerNames() const
{
    QStringList out;
    for (const Layer& l : m_doc->layers())
        out << l.name;
    const auto renames = layerstd::names(&m_doc->civilData());
    for (const Layer& s : layerstd::layers())
        if (const QString n = layerstd::mapped(s.name, renames); !out.contains(n, Qt::CaseInsensitive))
            out << n;
    out.sort(Qt::CaseInsensitive);
    return out;
}

QString MainWindow::civSelectedObjectFile() const
{
    for (quint64 id : m_doc->selection())
        if (const EntityPtr e = m_doc->entity(id); e && e->type() == EntityType::Civil) {
            const QString file = static_cast<const CivilEntity&>(*e).file;
            const auto it = m_doc->civilData().find(file);
            if (it != m_doc->civilData().end() && !civilstyle::kindOfItem(it->second).isEmpty())
                return file;
        }
    return QString();
}

void MainWindow::civStyles(const QString& kindArg)
{
    QString kind = kindArg;
    if (!kind.isEmpty() && !civilstyle::kindDef(kind))
        for (const civilstyle::KindDef& k : civilstyle::kinds())
            if (k.kind.compare(kind, Qt::CaseInsensitive) == 0)
                kind = k.kind;
    const auto civil = m_doc->civilData();
    CivilStylesDialog dlg(civilstyle::load(&civil), civLayerNames(),
                          [civil](const QString& k, const QString& n) { return civilstyle::usage(civil, k, n); }, kind, this);
    if (dlg.exec() != QDialog::Accepted)
        return;
    std::map<QString, QByteArray> changes;
    for (const auto& [key, to] : dlg.renamed())
        renameInObjects(civil, key.first, key.second, to, changes);
    const QByteArray xml = civilstyle::save(dlg.styles());
    const auto old = civil.find(civilstyle::kFile);
    if (old != civil.end() ? old->second == xml : xml == civilstyle::save(civilstyle::load(nullptr))) {
        if (changes.empty())
            return;
    }
    changes[civilstyle::kFile] = xml;
    applyCivil(changes, tr("Edit Civil Styles"), false);
    m_commandLine->print(tr("Civil object styles updated."));
}

QString MainWindow::civEditStyle(const QString& kind, const QString& name, std::map<QString, QByteArray>& changes)
{
    const auto& civil = m_doc->civilData();
    std::vector<civilstyle::Style> all = changes.count(civilstyle::kFile) ? civilstyle::load(changes.at(civilstyle::kFile)) : civilstyle::load(&civil);
    int index = -1;
    QStringList taken;
    for (int i = 0; i < int(all.size()); ++i) {
        if (all[size_t(i)].kind != kind)
            continue;
        if (all[size_t(i)].name.compare(name, Qt::CaseInsensitive) == 0)
            index = i;
        else
            taken << all[size_t(i)].name;
    }
    if (index < 0) {
        all.push_back(civilstyle::find(&civil, kind, name));
        index = int(all.size()) - 1;
    }
    CivilStyleDialog dlg(all[size_t(index)], civLayerNames(), taken, civilstyle::labelNames(all), this);
    if (dlg.exec() != QDialog::Accepted)
        return QString();
    const civilstyle::Style edited = dlg.style();
    if (edited.name != all[size_t(index)].name) {
        renameInObjects(civil, kind, all[size_t(index)].name, edited.name, changes);
        if (civilstyle::isLabelKind(kind))
            for (civilstyle::Style& o : all)
                for (auto& [slot, name] : o.labels)
                    if (name == all[size_t(index)].name)
                        if (const civilstyle::KindDef* k = civilstyle::kindDef(o.kind))
                            for (const civilstyle::LabelSlot& sl : k->labelSlots)
                                if (sl.key == slot && sl.labelKind == kind)
                                    name = edited.name;
    }
    all[size_t(index)] = edited;
    changes[civilstyle::kFile] = civilstyle::save(all);
    return edited.name;
}

QString MainWindow::civCopyStyle(const QString& kind, const QString& from, std::map<QString, QByteArray>& changes, QWidget* parent)
{
    std::vector<civilstyle::Style> all =
        changes.count(civilstyle::kFile) ? civilstyle::load(changes.at(civilstyle::kFile)) : civilstyle::load(&m_doc->civilData());
    civilstyle::Style base = civilstyle::find(&m_doc->civilData(), kind, from);
    for (const civilstyle::Style& s : all)
        if (s.kind == kind && s.name == from)
            base = s;
    QStringList taken;
    for (const civilstyle::Style& s : all)
        if (s.kind == kind)
            taken << s.name;
    QString name = tr("%1 (copy)").arg(base.name);
    for (int n = 2; taken.contains(name, Qt::CaseInsensitive); ++n)
        name = tr("%1 (copy)").arg(base.name) + QStringLiteral(" %1").arg(n);
    base.name = name;
    CivilStyleDialog sd(base, civLayerNames(), taken, civilstyle::labelNames(all), parent);
    if (sd.exec() != QDialog::Accepted)
        return QString();
    all.push_back(sd.style());
    changes[civilstyle::kFile] = civilstyle::save(all);
    return sd.style().name;
}

void MainWindow::civObjectStyle(const QString& fileArg, bool editStyle)
{
    const QString file = fileArg.isEmpty() ? civSelectedObjectFile() : fileArg;
    const auto it = m_doc->civilData().find(file);
    if (file.isEmpty() || it == m_doc->civilData().end()) {
        m_commandLine->print(tr("Select a civil object first (alignment, surface, point, profile view, parcel or pipe network)."));
        return;
    }
    const QByteArray xml = it->second;
    const QString kind = civilstyle::kindOfItem(xml);
    const civilstyle::KindDef* kd = civilstyle::kindDef(kind);
    if (!kd)
        return;
    civilstyle::ObjectStyle os = civilstyle::objectStyle(xml);
    const QString current = civilstyle::find(&m_doc->civilData(), kind, os.style).name;
    std::map<QString, QByteArray> changes;
    if (editStyle) {
        if (civEditStyle(kind, current, changes).isEmpty())
            return;
        applyCivil(changes, tr("Edit Style"), false);
        return;
    }
    QString objName;
    landxml::kindOf(xml, &objName);
    if (kind == QLatin1String("ProfileView")) {
        ProfileView v;
        if (profileViewOf(xml, v))
            objName = v.name;
    }
    QDialog dlg(this);
    dlg.setWindowTitle(tr("Object Style"));
    auto* lay = new QVBoxLayout(&dlg);
    auto* form = new QFormLayout;
    form->addRow(tr("Object:"), new QLabel(QStringLiteral("%1 (%2)").arg(objName, civilstyle::tr(kd->label)), &dlg));
    auto* styleRow = new QHBoxLayout;
    auto* combo = new QComboBox(&dlg);
    auto fill = [&](const QString& select) {
        combo->clear();
        const std::vector<civilstyle::Style> all =
            changes.count(civilstyle::kFile) ? civilstyle::load(changes.at(civilstyle::kFile)) : civilstyle::load(&m_doc->civilData());
        for (const civilstyle::Style& s : civilstyle::ofKind(all, kind))
            combo->addItem(s.name);
        combo->setCurrentIndex(std::max(0, combo->findText(select)));
    };
    fill(current);
    styleRow->addWidget(combo, 1);
    auto* edit = new QPushButton(tr("Edit..."), &dlg);
    edit->setToolTip(tr("Edit the chosen style"));
    styleRow->addWidget(edit);
    auto* copy = new QPushButton(tr("Copy..."), &dlg);
    copy->setToolTip(tr("Create a new style from the chosen one"));
    styleRow->addWidget(copy);
    form->addRow(tr("Style:"), styleRow);
    QComboBox* type = nullptr;
    if (kind == QLatin1String("Alignment")) {
        type = new QComboBox(&dlg);
        for (const QString& t : civilstyle::alignmentTypes())
            type->addItem(civilstyle::alignmentTypeLabel(t), t);
        type->setCurrentIndex(std::max(0, type->findData(os.type.isEmpty() ? QStringLiteral("Centerline") : os.type)));
        form->addRow(tr("Alignment type:"), type);
    }
    lay->addLayout(form);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    lay->addWidget(buttons);
    connect(edit, &QPushButton::clicked, &dlg, [&] {
        const QString n = civEditStyle(kind, combo->currentText(), changes);
        if (!n.isEmpty())
            fill(n);
    });
    connect(copy, &QPushButton::clicked, &dlg, [&] {
        const QString n = civCopyStyle(kind, combo->currentText(), changes, &dlg);
        if (!n.isEmpty())
            fill(n);
    });
    if (dlg.exec() != QDialog::Accepted)
        return;
    os.style = combo->currentText();
    if (type)
        os.type = type->currentData().toString();
    const QByteArray base = changes.count(file) ? changes.at(file) : xml;
    changes[file] = civilstyle::withObjectStyle(base, os);
    applyCivil(changes, tr("Object Style"), false);
    m_commandLine->print(tr("\"%1\" now uses the style \"%2\".").arg(objName, os.style));
}

// ---------------------------------------------------------------- labels de um objeto

// Como o "Edit Label" do Civil: cada label do objeto com o seu estilo de label (o do estilo do
// objeto ou um só deste objeto), e copiar/editar/criar estilos de label dali mesmo.
void MainWindow::civEditLabels(const QString& fileArg)
{
    const QString file = fileArg.isEmpty() ? civSelectedObjectFile() : fileArg;
    const auto it = m_doc->civilData().find(file);
    if (file.isEmpty() || it == m_doc->civilData().end()) {
        m_commandLine->print(tr("Select a civil object first (alignment, surface, point, profile view, parcel or pipe network)."));
        return;
    }
    const QByteArray xml = it->second;
    const QString kind = civilstyle::kindOfItem(xml);
    const civilstyle::KindDef* kd = civilstyle::kindDef(kind);
    if (!kd)
        return;
    QString objName;
    landxml::kindOf(xml, &objName);
    if (kind == QLatin1String("ProfileView")) {
        ProfileView v;
        if (profileViewOf(xml, v))
            objName = v.name;
    }
    if (kd->labelSlots.empty()) {
        m_commandLine->print(tr("\"%1\" has no labels.").arg(objName));
        return;
    }
    civilstyle::ObjectStyle os = civilstyle::objectStyle(xml);
    std::map<QString, QByteArray> changes;
    auto allStyles = [&] {
        return changes.count(civilstyle::kFile) ? civilstyle::load(changes.at(civilstyle::kFile)) : civilstyle::load(&m_doc->civilData());
    };
    // Estilo de label que o estilo do objeto dá para o lugar.
    auto byObjectStyle = [&](const QString& slot) {
        civilstyle::Style st = civilstyle::find(&m_doc->civilData(), kind, os.style);
        for (const civilstyle::Style& s : allStyles())
            if (s.kind == kind && s.name == st.name)
                st = s;
        const auto l = st.labels.find(slot);
        return l == st.labels.end() ? civilstyle::kStandard : l->second;
    };

    QDialog dlg(this);
    dlg.setWindowTitle(tr("Edit Labels"));
    auto* lay = new QVBoxLayout(&dlg);
    lay->addWidget(new QLabel(QStringLiteral("<b>%1</b> (%2) - %3").arg(objName.toHtmlEscaped(), civilstyle::tr(kd->label),
                                                                     tr("style %1").arg(civilstyle::find(&m_doc->civilData(), kind, os.style).name)),
                              &dlg));
    lay->addWidget(new QLabel(tr("Label style of each label of this object. \"By object style\" follows the object style; "
                                 "another choice applies only to this object."),
                              &dlg));
    auto* grid = new QGridLayout;
    lay->addLayout(grid);
    grid->addWidget(new QLabel(QStringLiteral("<b>%1</b>").arg(tr("Label")), &dlg), 0, 0);
    grid->addWidget(new QLabel(QStringLiteral("<b>%1</b>").arg(tr("Label style")), &dlg), 0, 1);
    struct Row
    {
        civilstyle::LabelSlot slot;
        QComboBox* combo;
    };
    std::vector<Row> rows;
    auto fill = [&](Row& r, const QString& select) {
        // select: "" = pelo estilo do objeto; kNoLabel; ou um nome.
        const QSignalBlocker b(r.combo);
        r.combo->clear();
        const QString inherited = byObjectStyle(r.slot.key);
        r.combo->addItem(tr("By object style (%1)").arg(inherited == civilstyle::kNoLabel ? tr("<none>") : inherited), QString());
        r.combo->addItem(tr("<none>"), civilstyle::kNoLabel);
        for (const civilstyle::Style& s : allStyles())
            if (s.kind == r.slot.labelKind)
                r.combo->addItem(s.name, s.name);
        r.combo->setCurrentIndex(std::max(0, r.combo->findData(select)));
    };
    auto effective = [&](const Row& r) {
        const QString d = r.combo->currentData().toString();
        return d.isEmpty() ? byObjectStyle(r.slot.key) : d;
    };
    rows.reserve(kd->labelSlots.size());
    int line = 1;
    for (const civilstyle::LabelSlot& sl : kd->labelSlots) {
        rows.push_back({sl, new QComboBox(&dlg)});
        Row& r = rows.back();
        r.combo->setMinimumWidth(260);
        const auto o = os.labels.find(sl.key);
        fill(r, o == os.labels.end() ? QString() : o->second);
        auto* edit = new QPushButton(tr("Edit..."), &dlg);
        edit->setToolTip(tr("Edit the label style (text, fields, format, height, color...)"));
        auto* copy = new QPushButton(tr("Copy..."), &dlg);
        copy->setToolTip(tr("Create a new label style from this one and use it on this object"));
        grid->addWidget(new QLabel(civilstyle::tr(sl.label), &dlg), line, 0);
        grid->addWidget(r.combo, line, 1);
        grid->addWidget(edit, line, 2);
        grid->addWidget(copy, line, 3);
        auto enable = [&r, edit, effective] { edit->setEnabled(effective(r) != civilstyle::kNoLabel); };
        connect(r.combo, &QComboBox::currentIndexChanged, &dlg, enable);
        enable();
        const size_t index = rows.size() - 1;
        connect(edit, &QPushButton::clicked, &dlg, [&, index] {
            Row& row = rows[index];
            const QString keep = row.combo->currentData().toString();
            const QString n = civEditStyle(row.slot.labelKind, effective(row), changes);
            if (n.isEmpty())
                return;
            for (Row& other : rows) // nome trocado: atualiza todas as listas
                fill(other, &other == &row && !keep.isEmpty() ? n : other.combo->currentData().toString());
        });
        connect(copy, &QPushButton::clicked, &dlg, [&, index] {
            Row& row = rows[index];
            const QString from = effective(row) == civilstyle::kNoLabel ? civilstyle::kStandard : effective(row);
            const QString n = civCopyStyle(row.slot.labelKind, from, changes, &dlg);
            if (n.isEmpty())
                return;
            for (Row& other : rows)
                fill(other, &other == &row ? n : other.combo->currentData().toString());
        });
        ++line;
    }
    auto* objStyle = new QPushButton(tr("Edit Object Style..."), &dlg);
    objStyle->setToolTip(tr("Edit the object style, including its label styles for every object that uses it"));
    connect(objStyle, &QPushButton::clicked, &dlg, [&] {
        const QString st = civilstyle::find(&m_doc->civilData(), kind, os.style).name;
        if (civEditStyle(kind, st, changes).isEmpty())
            return;
        for (Row& r : rows)
            fill(r, r.combo->currentData().toString());
    });
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    buttons->addButton(objStyle, QDialogButtonBox::ResetRole);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    lay->addWidget(buttons);
    if (dlg.exec() != QDialog::Accepted)
        return;
    os.labels.clear();
    for (const Row& r : rows)
        if (const QString d = r.combo->currentData().toString(); !d.isEmpty())
            os.labels[r.slot.key] = d;
    // O estilo do objeto pode ter sido renomeado aqui: vale o que está no XML já mudado.
    const QByteArray base = changes.count(file) ? changes.at(file) : xml;
    const civilstyle::ObjectStyle now = civilstyle::objectStyle(base);
    os.style = now.style;
    os.type = now.type;
    changes[file] = civilstyle::withObjectStyle(base, os);
    applyCivil(changes, tr("Edit Labels"), false);
    m_commandLine->print(tr("Labels of \"%1\" updated.").arg(objName));
}

// ---------------------------------------------------------------- propriedades do alinhamento

void MainWindow::civAlignmentProperties()
{
    const auto aligns = civItemList(QStringLiteral("Alignment"));
    if (aligns.empty()) {
        m_commandLine->print(tr("ALIGNMENTPROPERTIES: the drawing has no alignments."));
        return;
    }
    QDialog dlg(this);
    dlg.setWindowTitle(tr("Alignment Properties"));
    auto* lay = new QVBoxLayout(&dlg);
    auto* top = new QFormLayout;
    auto* which = new QComboBox(&dlg);
    for (const auto& [file, n] : aligns)
        which->addItem(n, file);
    which->setCurrentIndex(std::max(0, which->findData(selectedCivilFile(QStringLiteral("Alignment")))));
    top->addRow(tr("Alignment:"), which);
    lay->addLayout(top);
    auto* tabs = new QTabWidget(&dlg);
    lay->addWidget(tabs);
    std::map<QString, QByteArray> changes; // estilos criados/editados aqui

    // ---- Information
    auto* info = new QWidget(tabs);
    auto* form = new QFormLayout(info);
    auto* name = new QLineEdit(info);
    form->addRow(tr("Name:"), name);
    auto* desc = new QLineEdit(info);
    form->addRow(tr("Description:"), desc);
    auto* type = new QComboBox(info);
    for (const QString& t : civilstyle::alignmentTypes())
        type->addItem(civilstyle::alignmentTypeLabel(t), t);
    form->addRow(tr("Type:"), type);
    auto* styleRow = new QHBoxLayout;
    auto* style = new QComboBox(info);
    styleRow->addWidget(style, 1);
    auto* editStyle = new QPushButton(tr("Edit..."), info);
    editStyle->setToolTip(tr("Edit the chosen style"));
    styleRow->addWidget(editStyle);
    auto* manage = new QPushButton(tr("Styles..."), info);
    manage->setToolTip(tr("New, copy, edit or delete alignment styles"));
    styleRow->addWidget(manage);
    form->addRow(tr("Object style:"), styleRow);
    tabs->addTab(info, tr("Information"));

    // ---- Station Control
    auto* sc = new QWidget(tabs);
    auto* scf = new QFormLayout(sc);
    auto* sta = new QLineEdit(sc);
    sta->setToolTip(tr("Station at the start of the alignment: 200+10.00 or meters (4010.00)"));
    scf->addRow(tr("Reference (start) station:"), sta);
    auto* staMeters = new QLabel(sc);
    scf->addRow(tr("In meters:"), staMeters);
    auto* length = new QLabel(sc);
    scf->addRow(tr("Length:"), length);
    auto* endSta = new QLabel(sc);
    scf->addRow(tr("End station:"), endSta);
    auto* note = new QLabel(tr("Stations: 20 m (Brazilian standard). Profiles and profile views of the alignment move with the start station."), sc);
    note->setWordWrap(true);
    scf->addRow(note);
    tabs->addTab(sc, tr("Station Control"));

    // ---- Elements (geometria, só leitura)
    auto* table = new QTableWidget(0, 6, tabs);
    table->setHorizontalHeaderLabels({tr("No."), tr("Type"), tr("Length"), tr("Radius"), tr("Start station"), tr("End station")});
    table->verticalHeader()->hide();
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    table->setMinimumSize(560, 260);
    tabs->addTab(table, tr("Elements"));

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    auto* geometry = buttons->addButton(tr("Geometry Editor..."), QDialogButtonBox::ActionRole);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    lay->addWidget(buttons);

    auto fillStyles = [&](const QString& select) {
        style->clear();
        const auto all = changes.count(civilstyle::kFile) ? civilstyle::load(changes.at(civilstyle::kFile)) : civilstyle::load(&m_doc->civilData());
        for (const civilstyle::Style& s : civilstyle::ofKind(all, QStringLiteral("Alignment")))
            style->addItem(s.name);
        style->setCurrentIndex(std::max(0, style->findText(select)));
    };
    double lengthM = 0;
    auto showStations = [&] {
        double s = 0;
        if (parseStation(sta->text(), s)) {
            staMeters->setText(numText(s, 3) + QStringLiteral(" m"));
            endSta->setText(stationText(s + lengthM));
        } else {
            staMeters->setText(tr("Invalid station"));
            endSta->clear();
        }
    };
    auto load = [&] {
        const QByteArray& xml = m_doc->civilData().at(which->currentData().toString());
        Alignment a;
        alignmentOf(xml, a);
        const civilstyle::ObjectStyle os = civilstyle::objectStyle(xml);
        name->setText(a.name);
        desc->setText(a.desc);
        type->setCurrentIndex(std::max(0, type->findData(os.type.isEmpty() ? QStringLiteral("Centerline") : os.type)));
        fillStyles(civilstyle::find(&m_doc->civilData(), QStringLiteral("Alignment"), os.style).name);
        lengthM = a.length();
        sta->setText(stationText(a.staStart));
        length->setText(numText(lengthM, 3) + QStringLiteral(" m"));
        showStations();
        // Elementos: do LandXML (espirais aparecem como espirais).
        QDomDocument doc;
        doc.setContent(xml);
        table->setRowCount(0);
        double s = a.staStart;
        const QDomElement al = doc.documentElement().firstChildElement(QStringLiteral("Alignments")).firstChildElement(QStringLiteral("Alignment"));
        int n = 0;
        for (QDomElement e = al.firstChildElement(QStringLiteral("CoordGeom")).firstChildElement(); !e.isNull(); e = e.nextSiblingElement()) {
            const double len = e.attribute(QStringLiteral("length")).toDouble();
            QString t = e.tagName() == QLatin1String("Line") ? tr("Line") : e.tagName() == QLatin1String("Curve") ? tr("Curve") : tr("Spiral");
            QString radius;
            if (e.tagName() == QLatin1String("Curve"))
                radius = numText(e.attribute(QStringLiteral("radius")).toDouble(), 3);
            else if (e.tagName() == QLatin1String("Spiral"))
                radius = numText(e.attribute(QStringLiteral("radiusEnd")).toDouble(), 3);
            const int r = table->rowCount();
            table->insertRow(r);
            const QStringList cells = {QString::number(++n), t, numText(len, 3), radius, stationText(s), stationText(s + len)};
            for (int c = 0; c < cells.size(); ++c)
                table->setItem(r, c, new QTableWidgetItem(cells[c]));
            s += len;
        }
    };
    connect(which, &QComboBox::currentIndexChanged, &dlg, load);
    connect(sta, &QLineEdit::textChanged, &dlg, showStations);
    connect(editStyle, &QPushButton::clicked, &dlg, [&] {
        const QString n = civEditStyle(QStringLiteral("Alignment"), style->currentText(), changes);
        if (!n.isEmpty())
            fillStyles(n);
    });
    connect(manage, &QPushButton::clicked, &dlg, [&] {
        const auto civil = m_doc->civilData();
        const auto all = changes.count(civilstyle::kFile) ? civilstyle::load(changes.at(civilstyle::kFile)) : civilstyle::load(&civil);
        CivilStylesDialog sd(all, civLayerNames(), [civil](const QString& k, const QString& n) { return civilstyle::usage(civil, k, n); },
                             QStringLiteral("Alignment"), &dlg);
        if (sd.exec() != QDialog::Accepted)
            return;
        QString keep = style->currentText();
        for (const auto& [key, to] : sd.renamed()) {
            renameInObjects(civil, key.first, key.second, to, changes);
            if (key.first == QLatin1String("Alignment") && key.second == keep)
                keep = to;
        }
        changes[civilstyle::kFile] = civilstyle::save(sd.styles());
        fillStyles(keep);
    });
    bool openGeometry = false;
    connect(geometry, &QPushButton::clicked, &dlg, [&] {
        openGeometry = true;
        dlg.accept();
    });
    load();
    if (dlg.exec() != QDialog::Accepted)
        return;

    const QString oldFile = which->currentData().toString();
    double start = 0;
    if (!parseStation(sta->text(), start)) {
        m_commandLine->print(tr("ALIGNMENTPROPERTIES: invalid start station; it was not changed."));
        Alignment a;
        alignmentOf(m_doc->civilData().at(oldFile), a);
        start = a.staStart;
    }
    // Muda o LandXML direto (sem refazer a geometria: espirais continuam espirais).
    QByteArray xml = changes.count(oldFile) ? changes.at(oldFile) : m_doc->civilData().at(oldFile);
    QDomDocument doc;
    doc.setContent(xml);
    QDomElement al = doc.documentElement().firstChildElement(QStringLiteral("Alignments")).firstChildElement(QStringLiteral("Alignment"));
    const QString oldName = al.attribute(QStringLiteral("name"));
    const QString newName = name->text().trimmed().isEmpty() ? oldName : name->text().trimmed();
    const double oldStart = al.attribute(QStringLiteral("staStart")).toDouble();
    const double delta = start - oldStart;
    al.setAttribute(QStringLiteral("name"), newName);
    if (desc->text().trimmed().isEmpty())
        al.removeAttribute(QStringLiteral("desc"));
    else
        al.setAttribute(QStringLiteral("desc"), desc->text().trimmed());
    if (std::abs(delta) > 1e-9) {
        al.setAttribute(QStringLiteral("staStart"), QString::number(start, 'f', 6));
        shiftProfiles(al, delta);
    }
    xml = civilstyle::withObjectStyle(doc.toByteArray(1), {style->currentText(), type->currentData().toString()});
    const QString newFile = newName == oldName ? oldFile : fileName(QStringLiteral("Alignment"), newName);
    if (newFile != oldFile && m_doc->civilData().count(newFile)) {
        QMessageBox::warning(this, dlg.windowTitle(), tr("There is already an alignment named \"%1\".").arg(newName));
        return;
    }
    if (newFile != oldFile)
        changes[oldFile] = QByteArray();
    changes[newFile] = xml;
    // Vistas de perfil do alinhamento: apontam para o arquivo novo e andam com as estacas.
    for (const auto& [file, vx] : m_doc->civilData()) {
        ProfileView v;
        if (!isProfileView(vx) || !profileViewOf(vx, v) || v.alignmentFile != oldFile)
            continue;
        if (newFile == oldFile && std::abs(delta) <= 1e-9)
            continue;
        v.alignmentFile = newFile;
        v.staStart += delta;
        v.staEnd += delta;
        changes[file] = civilstyle::carry(vx, profileViewXml(v));
    }
    if (!applyCivil(changes, tr("Alignment Properties"), false))
        return;
    m_commandLine->print(tr("Alignment \"%1\": style \"%2\", start station %3.").arg(newName, style->currentText(), stationText(start)));
    if (openGeometry)
        civEditAlignment();
}
