// Drenagem (aba Drainage do InfoModel 3D): bueiros tubulares DNIT IPR-736 como objetos de civil.
// Janela de criação/edição (estaca, esconsidade, DN, berço, bocas, cotas), verificação do
// recobrimento, nota de serviço, memorial de cálculo e a biblioteca DNIT. Veja Drainage.h.
#include "MainWindow.h"

#include "CivilEntity.h"
#include "CommandLine.h"
#include "Document.h"
#include "Drainage.h"
#include "LandXml.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QLabel>
#include <QLineEdit>
#include <QPrinter>
#include <QPushButton>
#include <QSettings>
#include <QTextBrowser>
#include <QTextDocument>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace {

QString num(double v, int d) { return QString::number(v, 'f', d); }

// Itens de civil de um tipo (alinhamentos, superfícies): arquivo -> nome.
std::vector<std::pair<QString, QString>> civilItems(const std::map<QString, QByteArray>& civil, const QString& kind)
{
    std::vector<std::pair<QString, QString>> out;
    for (const auto& [file, xml] : civil) {
        QString name;
        if (landxml::kindOf(xml, &name) == kind)
            out.push_back({file, name.isEmpty() ? file : name});
    }
    return out;
}

QDoubleSpinBox* spin(double lo, double hi, int decimals, double value, const QString& suffix = QString())
{
    auto* s = new QDoubleSpinBox;
    s->setRange(lo, hi);
    s->setDecimals(decimals);
    s->setValue(value);
    s->setSuffix(suffix);
    s->setKeyboardTracking(false);
    return s;
}

void fillHeads(QComboBox* box, const QString& current)
{
    box->addItem(QCoreApplication::translate("MainWindow", "None"), QString());
    box->addItem(QCoreApplication::translate("MainWindow", "BNAR - straight wings"), QStringLiteral("BNAR"));
    box->addItem(QCoreApplication::translate("MainWindow", "BNAA - flared wings"), QStringLiteral("BNAA"));
    box->addItem(QCoreApplication::translate("MainWindow", "BEAA - skewed, flared wings"), QStringLiteral("BEAA"));
    box->setCurrentIndex(std::max(0, box->findData(current)));
}

} // namespace

bool MainWindow::runDrainageCommand(const QString& name, const QString& args)
{
    Q_UNUSED(args);
    if (name == QLatin1String("CREATEPIPECULVERT") || name == QLatin1String("BUEIROTUBULAR") || name == QLatin1String("BSTC")) {
        pipeCulvertDialog(1, 0);
    } else if (name == QLatin1String("CREATEPIPECULVERT2") || name == QLatin1String("BDTC")) {
        pipeCulvertDialog(2, 0);
    } else if (name == QLatin1String("CREATEPIPECULVERT3") || name == QLatin1String("BTTC")) {
        pipeCulvertDialog(3, 0);
    } else if (name == QLatin1String("EDITCULVERT") || name == QLatin1String("EDITARBUEIRO")) {
        const std::vector<quint64> ids = selectedCulverts();
        if (ids.empty()) {
            m_commandLine->print(tr("EDITCULVERT: select a culvert first."));
            return true;
        }
        pipeCulvertDialog(0, ids.front());
    } else if (name == QLatin1String("CULVERTCHECK") || name == QLatin1String("VERIFICARBUEIROS")) {
        culvertCheck();
    } else if (name == QLatin1String("CULVERTSCHEDULE") || name == QLatin1String("NOTABUEIROS")) {
        civilReport(int(CivilEntity::Kind::Culvert), tr("Culvert Schedule"));
    } else if (name == QLatin1String("CULVERTREPORT") || name == QLatin1String("MEMORIALBUEIROS")) {
        culvertReport();
    } else if (name == QLatin1String("DRAINAGELIBRARY") || name == QLatin1String("BIBLIOTECADNIT")) {
        drainageLibrary();
    } else {
        return false;
    }
    return true;
}

std::vector<quint64> MainWindow::selectedCulverts() const
{
    std::vector<quint64> out;
    for (quint64 id : m_doc->selection()) {
        const Entity* e = m_doc->entity(id).get();
        if (e && e->type() == EntityType::Civil && static_cast<const CivilEntity*>(e)->kind == CivilEntity::Kind::Culvert)
            out.push_back(id);
    }
    return out;
}

std::vector<std::pair<quint64, drainage::Culvert>> MainWindow::culverts(bool selectedOnly) const
{
    std::vector<std::pair<quint64, drainage::Culvert>> out;
    const auto& civil = m_doc->civilData();
    for (const auto& [id, e] : m_doc->entities()) {
        if (e->type() != EntityType::Civil || static_cast<const CivilEntity&>(*e).kind != CivilEntity::Kind::Culvert)
            continue;
        if (selectedOnly && !m_doc->isSelected(id))
            continue;
        const auto it = civil.find(static_cast<const CivilEntity&>(*e).file);
        drainage::Culvert c;
        if (it != civil.end() && drainage::fromXml(it->second, c))
            out.push_back({id, c});
    }
    std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) {
        return a.second.alignment != b.second.alignment ? a.second.alignment < b.second.alignment : a.second.station < b.second.station;
    });
    return out;
}

void MainWindow::pipeCulvertDialog(int lines, quint64 editId)
{
    const auto& civil = m_doc->civilData();
    const auto alignments = civilItems(civil, QStringLiteral("Alignment"));
    const auto surfaces = civilItems(civil, QStringLiteral("Surface"));
    if (alignments.empty()) {
        m_commandLine->print(tr("Culvert: the drawing has no alignment. Import one with LANDXMLIN (alignment with its design profile)."));
        return;
    }
    drainage::Culvert c;
    QString oldFile;
    if (editId) {
        const Entity* e = m_doc->entity(editId).get();
        oldFile = static_cast<const CivilEntity&>(*e).file;
        const auto it = civil.find(oldFile);
        if (it == civil.end() || !drainage::fromXml(it->second, c)) {
            m_commandLine->print(tr("EDITCULVERT: the culvert data was not found in the drawing."));
            return;
        }
    } else {
        c.lines = std::clamp(lines, 1, 3);
        c.alignmentFile = alignments.front().first;
        QSettings s;
        c.dn = s.value(QStringLiteral("drainage/dn"), 100).toInt();
        c.bedding = s.value(QStringLiteral("drainage/bedding"), c.bedding).toString();
        c.install = s.value(QStringLiteral("drainage/install"), c.install).toString();
        c.soil = s.value(QStringLiteral("drainage/soil"), 19).toInt();
        c.inletHead = s.value(QStringLiteral("drainage/inletHead"), c.inletHead).toString();
        c.outletHead = s.value(QStringLiteral("drainage/outletHead"), c.outletHead).toString();
        if (!surfaces.empty())
            c.surfaceFile = surfaces.front().first;
        const std::vector<int> dns = drainage::diameters(c.lines);
        if (std::find(dns.begin(), dns.end(), c.dn) == dns.end())
            c.dn = dns.front();
    }

    QDialog dlg(this);
    dlg.setWindowTitle(editId ? tr("Edit Culvert") : tr("Pipe Culvert (DNIT IPR-736)"));
    auto* lay = new QVBoxLayout(&dlg);

    // ---- Localização
    auto* where = new QGroupBox(tr("Location"));
    auto* wf = new QFormLayout(where);
    auto* alignBox = new QComboBox;
    for (const auto& [file, nm] : alignments)
        alignBox->addItem(nm, file);
    alignBox->setCurrentIndex(std::max(0, alignBox->findData(c.alignmentFile)));
    auto* station = spin(-1e7, 1e7, 3, c.station, QStringLiteral(" m"));
    auto* estacaLabel = new QLabel;
    auto* stRow = new QHBoxLayout;
    stRow->addWidget(station, 1);
    stRow->addWidget(estacaLabel);
    auto* skew = spin(-60, 60, 1, c.skew, QStringLiteral("°"));
    auto* lenL = spin(0.5, 500, 2, c.lengthLeft, QStringLiteral(" m"));
    auto* lenR = spin(0.5, 500, 2, c.lengthRight, QStringLiteral(" m"));
    wf->addRow(tr("Alignment:"), alignBox);
    wf->addRow(tr("Station:"), stRow);
    wf->addRow(tr("Skew (0 = square to the road):"), skew);
    wf->addRow(tr("Length to the left of the axis:"), lenL);
    wf->addRow(tr("Length to the right of the axis:"), lenR);
    lay->addWidget(where);

    // ---- Dispositivo
    auto* dev = new QGroupBox(tr("Device"));
    auto* df = new QFormLayout(dev);
    auto* linesBox = new QComboBox;
    linesBox->addItem(tr("Single (BSTC)"), 1);
    linesBox->addItem(tr("Double (BDTC)"), 2);
    linesBox->addItem(tr("Triple (BTTC)"), 3);
    linesBox->setCurrentIndex(c.lines - 1);
    auto* dnBox = new QComboBox;
    auto fillDn = [dnBox](int lns, int current) {
        dnBox->clear();
        for (int d : drainage::diameters(lns))
            dnBox->addItem(QStringLiteral("DN %1 (Ø %2 m)").arg(d).arg(num(d / 100.0, 2)), d);
        dnBox->setCurrentIndex(std::max(0, dnBox->findData(current)));
    };
    fillDn(c.lines, c.dn);
    auto* bedBox = new QComboBox;
    bedBox->addItem(tr("Concrete fck 20 MPa (drawing 6.1 a)"), QStringLiteral("concrete"));
    bedBox->addItem(tr("Granular: crushed stone 1 or sand (drawing 6.1 b)"), QStringLiteral("granular"));
    bedBox->setCurrentIndex(std::max(0, bedBox->findData(c.bedding)));
    auto* instBox = new QComboBox;
    instBox->addItem(tr("Embankment"), QStringLiteral("embankment"));
    instBox->addItem(tr("Trench with vertical walls"), QStringLiteral("trench"));
    instBox->setCurrentIndex(std::max(0, instBox->findData(c.install)));
    auto* soilBox = new QComboBox;
    soilBox->addItem(tr("Soil γ ≤ 19 kN/m³"), 19);
    soilBox->addItem(tr("Soil γ ≤ 21 kN/m³"), 21);
    soilBox->setCurrentIndex(c.soil >= 21 ? 1 : 0);
    auto* inBox = new QComboBox;
    fillHeads(inBox, c.inletHead);
    auto* outBox = new QComboBox;
    fillHeads(outBox, c.outletHead);
    df->addRow(tr("Lines:"), linesBox);
    df->addRow(tr("Diameter:"), dnBox);
    df->addRow(tr("Bedding:"), bedBox);
    df->addRow(tr("Installation:"), instBox);
    df->addRow(tr("Soil:"), soilBox);
    df->addRow(tr("Inlet headwall:"), inBox);
    df->addRow(tr("Outlet headwall:"), outBox);
    lay->addWidget(dev);

    // ---- Cotas
    auto* elev = new QGroupBox(tr("Invert elevations"));
    auto* ef = new QFormLayout(elev);
    auto* surfBox = new QComboBox;
    surfBox->addItem(tr("(none)"), QString());
    for (const auto& [file, nm] : surfaces)
        surfBox->addItem(nm, file);
    surfBox->setCurrentIndex(std::max(0, surfBox->findData(c.surfaceFile)));
    auto* fromSurface = new QPushButton(tr("Read from the surface"));
    auto* sRow = new QHBoxLayout;
    sRow->addWidget(surfBox, 1);
    sRow->addWidget(fromSurface);
    auto* invL = spin(-1e5, 1e5, 3, c.invertLeft);
    auto* invR = spin(-1e5, 1e5, 3, c.invertRight);
    auto* depth = spin(0, 10, 2, 0.0, QStringLiteral(" m"));
    depth->setToolTip(tr("How much the invert stays below the ground at each end when read from the surface."));
    ef->addRow(tr("Ground surface:"), sRow);
    ef->addRow(tr("Below the ground:"), depth);
    ef->addRow(tr("Invert at the left end:"), invL);
    ef->addRow(tr("Invert at the right end:"), invR);
    lay->addWidget(elev);

    // ---- Verificação (ao vivo)
    auto* chkBox = new QGroupBox(tr("Check (DNIT IPR-736, drawings 6.2 and 6.3)"));
    auto* cl = new QVBoxLayout(chkBox);
    auto* result = new QLabel;
    result->setWordWrap(true);
    result->setTextFormat(Qt::RichText);
    cl->addWidget(result);
    lay->addWidget(chkBox);

    auto* nameEdit = new QLineEdit(c.name);
    auto* nf = new QFormLayout;
    nf->addRow(tr("Name:"), nameEdit);
    lay->addLayout(nf);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    lay->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);

    landxml::Path path;
    QString locateError;
    auto read = [&]() {
        drainage::Culvert r = c;
        r.alignmentFile = alignBox->currentData().toString();
        r.station = station->value();
        r.skew = skew->value();
        r.lengthLeft = lenL->value();
        r.lengthRight = lenR->value();
        r.lines = linesBox->currentData().toInt();
        r.dn = dnBox->currentData().toInt();
        r.bedding = bedBox->currentData().toString();
        r.install = instBox->currentData().toString();
        r.soil = soilBox->currentData().toInt();
        r.inletHead = inBox->currentData().toString();
        r.outletHead = outBox->currentData().toString();
        r.surfaceFile = surfBox->currentData().toString();
        r.invertLeft = invL->value();
        r.invertRight = invR->value();
        locateError.clear();
        const auto it = m_doc->civilData().find(r.alignmentFile);
        if (it == m_doc->civilData().end() || !landxml::path(it->second, path) || !drainage::locate(r, path, &locateError)) {
            if (locateError.isEmpty())
                locateError = tr("The alignment could not be read.");
        }
        r.name = nameEdit->text().trimmed().isEmpty() ? QStringLiteral("%1 Est %2").arg(r.code(), landxml::estaca(r.station)) : nameEdit->text().trimmed();
        return r;
    };
    auto readSurface = [&]() {
        drainage::Culvert r = read();
        const auto it = m_doc->civilData().find(r.surfaceFile);
        landxml::Tin t;
        if (it == m_doc->civilData().end() || !landxml::tin(it->second, t)) {
            result->setText(tr("<b>Choose a ground surface first.</b>"));
            return;
        }
        double zl = 0, zr = 0;
        const WorldPoint a = r.leftEnd(), b = r.rightEnd();
        const bool okL = t.elevation(a.x, a.y, zl), okR = t.elevation(b.x, b.y, zr);
        if (okL)
            invL->setValue(zl - depth->value());
        if (okR)
            invR->setValue(zr - depth->value());
        if (!okL || !okR)
            m_commandLine->print(tr("Culvert: an end is outside the surface %1; type that invert.").arg(t.name));
    };
    auto refresh = [&]() {
        const drainage::Culvert r = read();
        estacaLabel->setText(tr("Est. %1").arg(landxml::estaca(r.station)));
        if (!locateError.isEmpty()) {
            result->setText(QStringLiteral("<b style='color:#ef4444'>%1</b>").arg(locateError.toHtmlEscaped()));
            buttons->button(QDialogButtonBox::Ok)->setEnabled(false);
            return;
        }
        buttons->button(QDialogButtonBox::Ok)->setEnabled(true);
        const drainage::Check k = drainage::check(r);
        QString html = QStringLiteral("%1: <b>%2</b> &nbsp; L = %3 m &nbsp; i = %4%<br>")
                           .arg(tr("Device"), r.code(), num(r.length(), 2), num(r.slope() * 100, 2));
        if (k.hasGrade)
            html += tr("Grade %1 &nbsp; fill over the pipe <b>%2 m</b> (minimum %3 m) &nbsp; pipe class <b>%4</b><br>")
                        .arg(num(r.gradeZ, 3), num(k.fill, 2), num(k.minCover, 2), k.pipeClass.isEmpty() ? QStringLiteral("-") : k.pipeClass);
        html += QStringLiteral("<b style='color:%1'>%2</b>").arg(k.ok ? QStringLiteral("#22c55e") : QStringLiteral("#ef4444"), k.status().toHtmlEscaped());
        if (k.raise > 0)
            html += tr(" &nbsp; raise the grade <b>%1 m</b>").arg(num(k.raise, 2));
        for (const QString& n : k.notes)
            html += QStringLiteral("<br>• ") + n.toHtmlEscaped();
        result->setText(html);
    };
    for (QDoubleSpinBox* s : {station, skew, lenL, lenR, invL, invR})
        connect(s, &QDoubleSpinBox::valueChanged, &dlg, refresh);
    for (QComboBox* b : {alignBox, dnBox, bedBox, instBox, soilBox, inBox, outBox, surfBox})
        connect(b, &QComboBox::currentIndexChanged, &dlg, refresh);
    connect(linesBox, &QComboBox::currentIndexChanged, &dlg, [&] {
        fillDn(linesBox->currentData().toInt(), dnBox->currentData().toInt());
        refresh();
    });
    connect(fromSurface, &QPushButton::clicked, &dlg, readSurface);
    connect(nameEdit, &QLineEdit::textChanged, &dlg, refresh);
    if (!editId && !c.surfaceFile.isEmpty()) {
        // Novo bueiro numa superfície: começa com as cotas do terreno nas pontas.
        station->setValue(path.staStart);
        if (const auto it = civil.find(c.alignmentFile); it != civil.end() && landxml::path(it->second, path))
            station->setValue(path.staStart + path.length / 2);
        readSurface();
    }
    refresh();
    if (dlg.exec() != QDialog::Accepted)
        return;
    drainage::Culvert r = read();
    if (!locateError.isEmpty())
        return;
    // Nome único (outro bueiro com o mesmo nome seria trocado).
    QString base = r.name;
    for (int k = 2; civil.count(drainage::fileName(r)) && drainage::fileName(r) != oldFile; ++k)
        r.name = QStringLiteral("%1 (%2)").arg(base).arg(k);
    QSettings s;
    s.setValue(QStringLiteral("drainage/dn"), r.dn);
    s.setValue(QStringLiteral("drainage/bedding"), r.bedding);
    s.setValue(QStringLiteral("drainage/install"), r.install);
    s.setValue(QStringLiteral("drainage/soil"), r.soil);
    s.setValue(QStringLiteral("drainage/inletHead"), r.inletHead);
    s.setValue(QStringLiteral("drainage/outletHead"), r.outletHead);
    saveCulvert(r, oldFile, editId ? tr("Edit Culvert") : tr("Create Culvert"));
}

void MainWindow::saveCulvert(const drainage::Culvert& c, const QString& oldFile, const QString& what)
{
    const QString file = drainage::fileName(c);
    const QByteArray xml = drainage::toXml(c);
    auto civil = m_doc->civilData();
    if (!oldFile.isEmpty())
        civil.erase(oldFile);
    civil[file] = xml;
    std::vector<std::pair<quint64, EntityPtr>> gone;
    for (const auto& [id, e] : m_doc->entities()) {
        const QString f = landxml::fileOfTag(e->xinfo);
        if (!f.isEmpty() && (f == file || f == oldFile))
            gone.push_back({id, nullptr});
    }
    std::vector<Layer> layers = m_doc->layers();
    bool newLayers = false;
    for (const landxml::LayerSpec& sp : drainage::layers()) {
        if (std::any_of(layers.begin(), layers.end(), [&](const Layer& l) { return l.name.compare(sp.name, Qt::CaseInsensitive) == 0; }))
            continue;
        Layer l;
        l.name = sp.name;
        l.color = Color::fromIndex(sp.color);
        l.on = sp.on;
        layers.push_back(l);
        newLayers = true;
    }
    m_doc->beginUndoGroup();
    if (newLayers)
        m_doc->setLayers(layers, m_doc->currentLayer(), {}, what);
    const std::vector<quint64> ids = m_doc->modifyEntities(gone, drainage::entities(file, xml), what);
    m_doc->setCivilData(std::move(civil), what);
    m_doc->endUndoGroup();
    m_doc->select(ids);
    const drainage::Check k = drainage::check(c);
    m_commandLine->print(tr("%1: %2 at station %3, L = %4 m, i = %5% - %6%7")
                             .arg(c.name, c.code(), landxml::estaca(c.station), num(c.length(), 2), num(c.slope() * 100, 2), k.status(),
                                  k.raise > 0 ? tr(" (raise the grade %1 m)").arg(num(k.raise, 2)) : QString()));
}

void MainWindow::culvertCheck()
{
    const auto list = culverts(false);
    if (list.empty()) {
        m_commandLine->print(tr("CULVERTCHECK: there are no culverts in the drawing."));
        return;
    }
    int bad = 0;
    for (const auto& [id, c] : list) {
        const drainage::Check k = drainage::check(c);
        bad += k.hasGrade && !k.ok;
        m_commandLine->print(tr("%1 | Est. %2 | %3 | fill %4 m | class %5 | %6%7")
                                 .arg(c.name, landxml::estaca(c.station), c.code(), k.hasGrade ? num(k.fill, 2) : QStringLiteral("-"),
                                      k.pipeClass.isEmpty() ? QStringLiteral("-") : k.pipeClass, k.status(),
                                      k.raise > 0 ? tr(" | raise the grade %1 m").arg(num(k.raise, 2)) : QString()));
    }
    m_commandLine->print(tr("CULVERTCHECK: %1 culvert(s), %2 do not meet.").arg(list.size()).arg(bad));
}

void MainWindow::culvertReport()
{
    auto list = culverts(true);
    if (list.empty())
        list = culverts(false);
    if (list.empty()) {
        m_commandLine->print(tr("CULVERTREPORT: there are no culverts in the drawing."));
        return;
    }
    QString html = QStringLiteral("<html><body style='font-family:Arial'>");
    for (size_t i = 0; i < list.size(); ++i) {
        if (i)
            html += QStringLiteral("<div style='page-break-before:always'></div>");
        html += drainage::reportHtml(list[i].second);
    }
    html += QStringLiteral("</body></html>");
    auto* dlg = new QDialog(this);
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    dlg->setWindowTitle(tr("Calculation Report"));
    dlg->resize(820, 700);
    auto* view = new QTextBrowser(dlg);
    view->setHtml(html);
    auto* pdf = new QPushButton(tr("Save as PDF..."), dlg);
    connect(pdf, &QPushButton::clicked, dlg, [this, dlg, html] {
        const QString folder = QSettings().value(QStringLiteral("lastFolder")).toString();
        const QString path = QFileDialog::getSaveFileName(dlg, tr("Save Calculation Report"), folder + QStringLiteral("/Memorial bueiros.pdf"), tr("PDF (*.pdf)"));
        if (path.isEmpty())
            return;
        QPrinter printer(QPrinter::HighResolution);
        printer.setOutputFormat(QPrinter::PdfFormat);
        printer.setOutputFileName(path);
        printer.setPageSize(QPageSize(QPageSize::A4));
        QTextDocument doc;
        doc.setHtml(html);
        doc.print(&printer);
        m_commandLine->print(tr("Report saved: %1").arg(QDir::toNativeSeparators(path)));
    });
    auto* lay = new QVBoxLayout(dlg);
    lay->addWidget(view, 1);
    auto* bar = new QHBoxLayout;
    bar->addStretch();
    bar->addWidget(pdf);
    lay->addLayout(bar);
    dlg->show();
}

void MainWindow::drainageLibrary()
{
    const QJsonObject cat = drainage::catalog();
    if (cat.isEmpty()) {
        m_commandLine->print(tr("DRAINAGELIBRARY: the DNIT catalog was not found in the program."));
        return;
    }
    auto* dlg = new QDialog(this);
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    dlg->setWindowTitle(tr("DNIT Library - IPR-736 drainage devices"));
    dlg->resize(900, 640);
    auto* tree = new QTreeWidget(dlg);
    tree->setHeaderLabels({tr("Device"), tr("Dimensions (cm) and quantities")});
    tree->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    auto dims = [](const QJsonObject& o) {
        QStringList parts;
        for (auto it = o.begin(); it != o.end(); ++it) {
            if (it.key().startsWith(QLatin1Char('_')))
                continue;
            if (it.value().isObject()) {
                QStringList sub;
                const QJsonObject q = it.value().toObject();
                for (auto j = q.begin(); j != q.end(); ++j)
                    sub << QStringLiteral("%1 %2").arg(j.key(), j.value().toVariant().toString());
                parts << QStringLiteral("[%1]").arg(sub.join(QStringLiteral(", ")));
            } else if (!it.value().isArray()) {
                parts << QStringLiteral("%1=%2").arg(it.key(), it.value().toVariant().toString());
            }
        }
        return parts.join(QStringLiteral("  "));
    };
    const QJsonObject fonte = cat.value(QStringLiteral("fonte")).toObject();
    auto* src = new QTreeWidgetItem(tree, {tr("Source"), fonte.value(QStringLiteral("publicacao")).toString()});
    for (const QJsonValue& v : fonte.value(QStringLiteral("emendas")).toArray())
        new QTreeWidgetItem(src, {QString(), v.toString()});
    // Tubos
    const QJsonObject tubos = cat.value(QStringLiteral("tubos_concreto")).toObject();
    auto* tub = new QTreeWidgetItem(tree, {tr("Concrete pipes (TC) - drawing 6.2"), tubos.value(QStringLiteral("norma")).toString()});
    for (const QJsonValue& d : tubos.value(QStringLiteral("DN")).toArray())
        new QTreeWidgetItem(tub, {QStringLiteral("DN %1").arg(d.toInt()),
                                  tr("outer diameter %1 m (PA4), single/double/triple lines").arg(num(drainage::outerDiameter(d.toInt()), 3))});
    // Berços
    const QJsonObject bercos = cat.value(QStringLiteral("bercos")).toObject();
    auto* ber = new QTreeWidgetItem(tree, {tr("Beddings - drawings 6.1 a and b")});
    const QJsonObject bc = bercos.value(QStringLiteral("concreto")).toObject().value(QStringLiteral("tabela")).toObject();
    auto* bci = new QTreeWidgetItem(ber, {tr("Concrete")});
    for (auto it = bc.begin(); it != bc.end(); ++it)
        new QTreeWidgetItem(bci, {QStringLiteral("DN %1").arg(it.key()), dims(it.value().toObject())});
    const QJsonObject bg = bercos.value(QStringLiteral("granular")).toObject().value(QStringLiteral("aterro")).toObject();
    auto* bgi = new QTreeWidgetItem(ber, {tr("Granular (embankment)")});
    for (auto it = bg.begin(); it != bg.end(); ++it)
        new QTreeWidgetItem(bgi, {QStringLiteral("DN %1").arg(it.key()), dims(it.value().toObject())});
    // Bocas
    const QJsonObject bocas = cat.value(QStringLiteral("bocas_tubulares")).toObject();
    auto* boc = new QTreeWidgetItem(tree, {tr("Headwalls for pipe culverts - drawings 6.4 to 6.8")});
    for (const char* fam : {"BNAR", "BNAA", "BEAA_15", "BEAA_30", "BEAA_45"}) {
        const QJsonObject f = bocas.value(QLatin1String(fam)).toObject();
        auto* fi = new QTreeWidgetItem(boc, {QString::fromLatin1(fam), f.value(QStringLiteral("descricao")).toString() + QStringLiteral(" - ") + f.value(QStringLiteral("desenho")).toString()});
        const QJsonObject d = f.value(QStringLiteral("dados")).toObject();
        for (auto it = d.begin(); it != d.end(); ++it)
            new QTreeWidgetItem(fi, {it.key(), dims(it.value().toObject())});
    }
    // CCT
    const QJsonObject cct = cat.value(QStringLiteral("caixas_coletoras_talvegue")).toObject();
    auto* cci = new QTreeWidgetItem(tree, {tr("Stream collector boxes (CCT) - drawing 6.9")});
    const QJsonObject cd = cct.value(QStringLiteral("dados")).toObject();
    for (auto it = cd.begin(); it != cd.end(); ++it)
        new QTreeWidgetItem(cci, {it.key(), dims(it.value().toObject())});
    // Celulares
    const QJsonObject cel = cat.value(QStringLiteral("bueiros_celulares")).toObject();
    auto* cel0 = new QTreeWidgetItem(tree, {tr("Box culverts - chapter 7 (Amendment 4)"), tr("fill types 1 to 7, TB-450, fck 30 MPa")});
    for (const char* fam : {"BSCC", "BDCC", "BTCC"}) {
        auto* fi = new QTreeWidgetItem(cel0, {QString::fromLatin1(fam)});
        const QJsonObject mods = cel.value(QLatin1String(fam)).toObject();
        for (auto m = mods.begin(); m != mods.end(); ++m) {
            auto* mi = new QTreeWidgetItem(fi, {m.key() == QLatin1String("in_loco") ? tr("Cast in place") : tr("Precast (box sections)"),
                                                m.value().toObject().value(QStringLiteral("desenhos")).toString()});
            const QJsonObject t = m.value().toObject().value(QStringLiteral("tabela")).toObject();
            for (auto s = t.begin(); s != t.end(); ++s) {
                auto* si = new QTreeWidgetItem(mi, {s.key()});
                const QJsonObject tipos = s.value().toObject();
                for (auto k = tipos.begin(); k != tipos.end(); ++k)
                    new QTreeWidgetItem(si, {tr("Type %1").arg(k.key()), dims(k.value().toObject())});
            }
        }
    }
    const QJsonObject bcel = cat.value(QStringLiteral("bocas_celulares")).toObject().value(QStringLiteral("BNAA")).toObject();
    auto* bci2 = new QTreeWidgetItem(tree, {tr("Headwalls for box culverts (BNAA) - drawings 7.99 to 7.114")});
    const QJsonObject bd = bcel.value(QStringLiteral("dados")).toObject();
    for (auto it = bd.begin(); it != bd.end(); ++it)
        new QTreeWidgetItem(bci2, {it.key(), dims(it.value().toObject())});
    auto* lay = new QVBoxLayout(dlg);
    lay->addWidget(tree, 1);
    dlg->show();
}
