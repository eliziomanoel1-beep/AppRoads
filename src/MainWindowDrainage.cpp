// Drenagem (aba Drainage do InfoModel 3D): bueiros tubulares DNIT IPR-736 como objetos de civil.
// Janela de criação/edição (estaca, esconsidade, DN, berço, bocas, cotas), verificação do
// recobrimento, nota de serviço, memorial de cálculo e a biblioteca DNIT. Veja Drainage.h.
#include "MainWindow.h"

#include "CivilDesign.h"
#include "CivilEntity.h"
#include "CommandLine.h"
#include "Document.h"
#include "Drainage.h"
#include "DrainageCatchment.h"
#include "Gis.h"
#include "DrawingView.h"
#include "LandXml.h"
#include "LayerStandard.h"
#include "Spreadsheet.h"
#include "ToolManager.h"

#include <QApplication>
#include <QCheckBox>
#include <QCoreApplication>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QLabel>
#include <QLineEdit>
#include <QPrinter>
#include <QProgressDialog>
#include <QPushButton>
#include <QTranslator>
#include <QSettings>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTableWidget>
#include <QTextBrowser>
#include <QTextDocument>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <set>

// Textos da drenagem no contexto "drainage": podem aparecer em português com o programa em inglês
// (DRAINAGELANGUAGE, veja applyDrainageLanguage).
namespace {
struct Dr
{
    Q_DECLARE_TR_FUNCTIONS(drainage)
};
} // namespace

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

// Drenagem em português com o programa em inglês: um tradutor que só responde aos textos da
// drenagem (contextos "drainage" e "Spreadsheet"), ligado pela configuração drainage/portuguese.
namespace {
class DrainageTranslator : public QTranslator
{
public:
    bool loadPt() { return m_pt.load(QStringLiteral(":/i18n/approads_pt_BR.qm")); }
    bool isEmpty() const override { return m_pt.isEmpty(); }
    QString translate(const char* context, const char* source, const char* disambiguation, int n) const override
    {
        if (qstrcmp(context, "drainage") != 0 && qstrcmp(context, "Spreadsheet") != 0)
            return QString();
        return m_pt.translate(context, source, disambiguation, n);
    }

private:
    QTranslator m_pt;
};
DrainageTranslator* g_drainageTranslator = nullptr;
} // namespace

bool drainagePortuguese() { return QSettings().value(QStringLiteral("drainage/portuguese"), false).toBool(); }

void applyDrainageLanguage()
{
    // Com o programa todo em português não precisa de nada.
    const bool appPt = QSettings().value(QStringLiteral("language"), QStringLiteral("en")).toString() == QLatin1String("pt_BR");
    const bool on = drainagePortuguese() && !appPt;
    if (on && !g_drainageTranslator) {
        g_drainageTranslator = new DrainageTranslator;
        if (g_drainageTranslator->loadPt())
            QCoreApplication::installTranslator(g_drainageTranslator);
    } else if (!on && g_drainageTranslator) {
        QCoreApplication::removeTranslator(g_drainageTranslator);
        delete g_drainageTranslator;
        g_drainageTranslator = nullptr;
    }
}

bool MainWindow::runDrainageCommand(const QString& name, const QString& args)
{
    if (name == QLatin1String("CULVERTSECTIONS") || name == QLatin1String("SECOESBUEIROS")) {
        culvertSections();
        return true;
    }
    if (name == QLatin1String("CREATECATCHMENT") || name == QLatin1String("BACIAS") || name == QLatin1String("CATCHMENTS")) {
        importCatchments();
        return true;
    }
    if (name == QLatin1String("CULVERTEXCAVATION") || name == QLatin1String("ESCAVACAOBUEIRO")) {
        culvertExcavation();
        return true;
    }
    if (name == QLatin1String("DRAINAGELANGUAGE") || name == QLatin1String("DRENAGEMIDIOMA")) {
        const bool on = !drainagePortuguese();
        QSettings().setValue(QStringLiteral("drainage/portuguese"), on);
        applyDrainageLanguage();
        m_commandLine->print(on ? QStringLiteral("Drenagem em português: as janelas, tabelas, relatórios e rótulos da drenagem ficam em português "
                                                 "(a aba Drainage muda ao reabrir o programa).")
                                : QStringLiteral("Drainage in English (the Drainage tab changes when the program restarts)."));
        return true;
    }
    Q_UNUSED(args);
    auto create = [this](const QString& shape, int lines, bool sizing) {
        drainage::Culvert preset;
        preset.shape = shape;
        preset.lines = lines;
        preset.bedding.clear(); // usa os últimos (QSettings)
        QSettings s;
        if (shape == QLatin1String("box")) {
            preset.inletHead = preset.outletHead = QStringLiteral("BNAA");
            const auto secs = drainage::boxSections(lines, preset.build);
            if (!secs.empty() && std::find(secs.begin(), secs.end(), preset.section()) == secs.end()) {
                preset.width = secs.front().section(QLatin1Char('x'), 0, 0).toInt();
                preset.height = secs.front().section(QLatin1Char('x'), 1, 1).toInt();
            }
        } else {
            preset.dn = s.value(QStringLiteral("drainage/dn"), 100).toInt();
            const std::vector<int> dns = drainage::diameters(lines);
            if (std::find(dns.begin(), dns.end(), preset.dn) == dns.end())
                preset.dn = dns.front();
            preset.inletHead = s.value(QStringLiteral("drainage/inletHead"), preset.inletHead).toString();
            preset.outletHead = s.value(QStringLiteral("drainage/outletHead"), preset.outletHead).toString();
            // Bueiro novo começa sem esconsidade: boca esconsa lembrada vira a normal (BNAA).
            if (std::abs(preset.skew) < 1e-9) {
                if (preset.inletHead == QLatin1String("BEAA"))
                    preset.inletHead = QStringLiteral("BNAA");
                if (preset.outletHead == QLatin1String("BEAA"))
                    preset.outletHead = QStringLiteral("BNAA");
            }
        }
        const auto surfaces = civilItems(m_doc->civilData(), QStringLiteral("Surface"));
        if (!surfaces.empty())
            preset.surfaceFile = surfaces.front().first;
        preset.alignmentFile.clear();
        // Começa no meio do primeiro alinhamento.
        const auto aligns = civilItems(m_doc->civilData(), QStringLiteral("Alignment"));
        if (!aligns.empty()) {
            landxml::Path p;
            if (landxml::path(m_doc->civilData().at(aligns.front().first), p))
                preset.station = p.staStart + p.length / 2;
        }
        culvertDialog(&preset, 0, sizing);
    };
    if (name == QLatin1String("CREATEPIPECULVERT") || name == QLatin1String("BUEIROTUBULAR") || name == QLatin1String("BSTC")) {
        create(QStringLiteral("pipe"), 1, false);
    } else if (name == QLatin1String("CREATEPIPECULVERT2") || name == QLatin1String("BDTC")) {
        create(QStringLiteral("pipe"), 2, false);
    } else if (name == QLatin1String("CREATEPIPECULVERT3") || name == QLatin1String("BTTC")) {
        create(QStringLiteral("pipe"), 3, false);
    } else if (name == QLatin1String("CREATEBOXCULVERT") || name == QLatin1String("BUEIROCELULAR") || name == QLatin1String("BSCC")) {
        create(QStringLiteral("box"), 1, false);
    } else if (name == QLatin1String("CREATEBOXCULVERT2") || name == QLatin1String("BDCC")) {
        create(QStringLiteral("box"), 2, false);
    } else if (name == QLatin1String("CREATEBOXCULVERT3") || name == QLatin1String("BTCC")) {
        create(QStringLiteral("box"), 3, false);
    } else if (name == QLatin1String("CULVERTSIZE") || name == QLatin1String("DIMENSIONARBUEIRO")) {
        create(QStringLiteral("pipe"), 1, true);
    } else if (name == QLatin1String("CULVERTSTUDY") || name == QLatin1String("ESTUDOBUEIROS")) {
        culvertStudy();
    } else if (name == QLatin1String("EDITCULVERT") || name == QLatin1String("EDITARBUEIRO")) {
        const std::vector<quint64> ids = selectedCulverts();
        if (ids.empty()) {
            m_commandLine->print(Dr::tr("EDITCULVERT: select a culvert first."));
            return true;
        }
        culvertDialog(nullptr, ids.front(), false);
    } else if (name == QLatin1String("CULVERTHEADWALL") || name == QLatin1String("BOCABUEIRO")) {
        culvertParts(true);
    } else if (name == QLatin1String("CULVERTBEDDING") || name == QLatin1String("BERCOBUEIRO")) {
        culvertParts(false);
    } else if (name == QLatin1String("CULVERTCHECK") || name == QLatin1String("VERIFICARBUEIROS")) {
        culvertCheck();
    } else if (name == QLatin1String("CULVERTSCHEDULE") || name == QLatin1String("NOTABUEIROS")) {
        civilReport(int(CivilEntity::Kind::Culvert), Dr::tr("Culvert Schedule"));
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

void MainWindow::culvertDialog(const drainage::Culvert* preset, quint64 editId, bool sizing)
{
    const auto& civil = m_doc->civilData();
    const auto alignments = civilItems(civil, QStringLiteral("Alignment"));
    const auto surfaces = civilItems(civil, QStringLiteral("Surface"));
    if (alignments.empty()) {
        m_commandLine->print(Dr::tr("Culvert: the drawing has no alignment. Import one with LANDXMLIN (alignment with its design profile)."));
        return;
    }
    drainage::Culvert c;
    QString oldFile;
    bool startOnSurface = false;
    if (editId) {
        const Entity* e = m_doc->entity(editId).get();
        oldFile = static_cast<const CivilEntity&>(*e).file;
        const auto it = civil.find(oldFile);
        if (it == civil.end() || !drainage::fromXml(it->second, c)) {
            m_commandLine->print(Dr::tr("EDITCULVERT: the culvert data was not found in the drawing."));
            return;
        }
    } else if (preset) {
        c = *preset;
        if (c.alignmentFile.isEmpty())
            c.alignmentFile = alignments.front().first;
        startOnSurface = !c.surfaceFile.isEmpty() && c.invertLeft == 0.0 && c.invertRight == 0.0;
    } else {
        c.alignmentFile = alignments.front().first;
        if (!surfaces.empty())
            c.surfaceFile = surfaces.front().first;
        startOnSurface = !c.surfaceFile.isEmpty();
    }
    if (!editId) {
        QSettings s;
        if (!preset || preset->bedding.isEmpty()) {
            c.bedding = s.value(QStringLiteral("drainage/bedding"), c.bedding).toString();
            c.install = s.value(QStringLiteral("drainage/install"), c.install).toString();
            c.soil = s.value(QStringLiteral("drainage/soil"), 19).toInt();
        }
        c.roadClassWeight = s.value(QStringLiteral("drainage/roadClassWeight"), c.roadClassWeight).toInt();
        c.upstream = preset ? c.upstream : s.value(QStringLiteral("drainage/upstream"), c.upstream).toString();
    }

    QDialog dlg(this);
    dlg.setWindowTitle(editId ? Dr::tr("Edit Culvert") : c.isBox() ? Dr::tr("Box Culvert (DNIT IPR-736)") : Dr::tr("Pipe Culvert (DNIT IPR-736)"));
    auto* lay = new QVBoxLayout(&dlg);
    auto* cols = new QHBoxLayout;
    auto* left = new QVBoxLayout;
    auto* right = new QVBoxLayout;
    cols->addLayout(left, 0);
    cols->addLayout(right, 1);
    lay->addLayout(cols, 1);

    // ---- Localização
    auto* where = new QGroupBox(Dr::tr("Location"));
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
    auto* upBox = new QComboBox;
    upBox->addItem(Dr::tr("Left of the alignment"), QStringLiteral("left"));
    upBox->addItem(Dr::tr("Right of the alignment"), QStringLiteral("right"));
    upBox->setCurrentIndex(c.upstream == QLatin1String("right") ? 1 : 0);
    auto* skewBox = new QComboBox;
    for (double sk : drainage::albumSkews())
        skewBox->addItem(sk == 0 ? Dr::tr("0° (square to the road)") : QStringLiteral("%1°").arg(sk, 0, 'f', 0), sk);
    if (skewBox->findData(c.skew) < 0)
        skewBox->addItem(QStringLiteral("%1°").arg(c.skew, 0, 'f', 1), c.skew);
    skewBox->setCurrentIndex(std::max(0, skewBox->findData(c.skew)));
    auto* lenL = spin(0.5, 500, 2, c.lengthLeft, QStringLiteral(" m"));
    auto* lenR = spin(0.5, 500, 2, c.lengthRight, QStringLiteral(" m"));
    wf->addRow(Dr::tr("Alignment:"), alignBox);
    wf->addRow(Dr::tr("Station:"), stRow);
    wf->addRow(Dr::tr("Upstream side (inlet):"), upBox);
    wf->addRow(Dr::tr("Skew:"), skewBox);
    wf->addRow(Dr::tr("Length to the left of the axis:"), lenL);
    wf->addRow(Dr::tr("Length to the right of the axis:"), lenR);
    left->addWidget(where);

    // ---- Dispositivo
    auto* dev = new QGroupBox(Dr::tr("Device"));
    auto* df = new QFormLayout(dev);
    auto* shapeBox = new QComboBox;
    shapeBox->addItem(Dr::tr("Pipe culvert (concrete pipes)"), QStringLiteral("pipe"));
    shapeBox->addItem(Dr::tr("Box culvert (concrete cells)"), QStringLiteral("box"));
    shapeBox->setCurrentIndex(c.isBox() ? 1 : 0);
    auto* linesBox = new QComboBox;
    auto* sizeBox = new QComboBox;
    auto* buildBox = new QComboBox;
    buildBox->addItem(Dr::tr("Precast (box sections)"), QStringLiteral("precast"));
    buildBox->addItem(Dr::tr("Cast in place"), QStringLiteral("cast"));
    buildBox->setCurrentIndex(c.build == QLatin1String("cast") ? 1 : 0);
    auto* bedBox = new QComboBox;
    bedBox->addItem(Dr::tr("Concrete fck 20 MPa (drawing 6.1 a)"), QStringLiteral("concrete"));
    bedBox->addItem(Dr::tr("Granular: crushed stone 1 or sand (drawing 6.1 b)"), QStringLiteral("granular"));
    bedBox->setCurrentIndex(std::max(0, bedBox->findData(c.bedding)));
    auto* instBox = new QComboBox;
    instBox->addItem(Dr::tr("Embankment"), QStringLiteral("embankment"));
    instBox->addItem(Dr::tr("Trench with vertical walls"), QStringLiteral("trench"));
    instBox->setCurrentIndex(std::max(0, instBox->findData(c.install)));
    auto* soilBox = new QComboBox;
    soilBox->addItem(Dr::tr("Soil γ ≤ 19 kN/m³"), 19);
    soilBox->addItem(Dr::tr("Soil γ ≤ 21 kN/m³"), 21);
    soilBox->setCurrentIndex(c.soil >= 21 ? 1 : 0);
    auto* inBox = new QComboBox;
    auto* outBox = new QComboBox;
    df->addRow(Dr::tr("Type:"), shapeBox);
    df->addRow(Dr::tr("Lines:"), linesBox);
    df->addRow(Dr::tr("Size:"), sizeBox);
    df->addRow(Dr::tr("Construction:"), buildBox);
    df->addRow(Dr::tr("Bedding:"), bedBox);
    df->addRow(Dr::tr("Installation:"), instBox);
    df->addRow(Dr::tr("Soil:"), soilBox);
    df->addRow(Dr::tr("Inlet headwall:"), inBox);
    df->addRow(Dr::tr("Outlet headwall:"), outBox);
    auto* debCheck = new QCheckBox(Dr::tr("Energy dissipator at the outlet (DEB, drawing 1.20)"));
    debCheck->setChecked(c.dissipator);
    debCheck->setToolTip(Dr::tr("Drawn and fitted at the end of the outlet headwall apron. Only for pipe culverts with BNAA or BEAA outlet headwalls."));
    df->addRow(QString(), debCheck);
    left->addWidget(dev);
    // Listas que dependem do tipo (tubular x celular).
    auto fillDevice = [&](bool box, int lines, const QString& size, const QString& inHead, const QString& outHead) {
        const QSignalBlocker b1(linesBox), b2(sizeBox), b3(inBox), b4(outBox);
        linesBox->clear();
        linesBox->addItem(box ? Dr::tr("Single (BSCC)") : Dr::tr("Single (BSTC)"), 1);
        linesBox->addItem(box ? Dr::tr("Double (BDCC)") : Dr::tr("Double (BDTC)"), 2);
        linesBox->addItem(box ? Dr::tr("Triple (BTCC)") : Dr::tr("Triple (BTTC)"), 3);
        linesBox->setCurrentIndex(std::clamp(lines, 1, 3) - 1);
        sizeBox->clear();
        if (box) {
            for (const QString& s : drainage::boxSections(lines, buildBox->currentData().toString()))
                sizeBox->addItem(QStringLiteral("%1 cm").arg(s), s);
        } else {
            for (int d : drainage::diameters(lines))
                sizeBox->addItem(QStringLiteral("DN %1 (Ø %2 m)").arg(d).arg(num(d / 100.0, 2)), QString::number(d));
        }
        sizeBox->setCurrentIndex(std::max(0, sizeBox->findData(size)));
        for (QComboBox* hb : {inBox, outBox}) {
            const QString cur = hb == inBox ? inHead : outHead;
            hb->clear();
            hb->addItem(Dr::tr("None"), QString());
            if (box) {
                hb->addItem(Dr::tr("BNAA - flared wings"), QStringLiteral("BNAA"));
                hb->setCurrentIndex(cur.isEmpty() ? 0 : 1);
            } else {
                fillHeads(hb, cur);
            }
        }
        df->setRowVisible(buildBox, box);
        df->setRowVisible(bedBox, !box);
        df->setRowVisible(instBox, !box);
        df->setRowVisible(soilBox, !box);
    };
    fillDevice(c.isBox(), c.lines, c.section(), c.inletHead, c.outletHead);

    // ---- Cotas
    auto* elev = new QGroupBox(Dr::tr("Invert elevations"));
    auto* ef = new QFormLayout(elev);
    auto* surfBox = new QComboBox;
    surfBox->addItem(Dr::tr("(none)"), QString());
    for (const auto& [file, nm] : surfaces)
        surfBox->addItem(nm, file);
    surfBox->setCurrentIndex(std::max(0, surfBox->findData(c.surfaceFile)));
    auto* fromSurface = new QPushButton(Dr::tr("Read from the surface"));
    auto* sRow = new QHBoxLayout;
    sRow->addWidget(surfBox, 1);
    sRow->addWidget(fromSurface);
    auto* invL = spin(-1e5, 1e5, 3, c.invertLeft);
    auto* invR = spin(-1e5, 1e5, 3, c.invertRight);
    auto* depth = spin(0, 10, 2, 0.0, QStringLiteral(" m"));
    depth->setToolTip(Dr::tr("How much the invert stays below the ground at each end when read from the surface."));
    ef->addRow(Dr::tr("Ground surface:"), sRow);
    ef->addRow(Dr::tr("Below the ground:"), depth);
    ef->addRow(Dr::tr("Invert at the left end:"), invL);
    ef->addRow(Dr::tr("Invert at the right end:"), invR);
    left->addWidget(elev);
    left->addStretch();

    // ---- Hidrologia e hidráulica (IN 08/2026, IPR-724)
    auto* hyd = new QGroupBox(Dr::tr("Flows and return period (IN DNIT 08/2026, IPR-724)"));
    auto* hf = new QFormLayout(hyd);
    auto* roadBox = new QComboBox;
    roadBox->addItem(Dr::tr("Class III or IV (weight 0)"), 0);
    roadBox->addItem(Dr::tr("Class II (weight 1)"), 1);
    roadBox->addItem(Dr::tr("Class 0, IA or IB (weight 3)"), 3);
    roadBox->setCurrentIndex(std::max(0, roadBox->findData(c.roadClassWeight)));
    auto* occBox = new QComboBox;
    occBox->addItem(Dr::tr("None (weight 0)"), 0);
    occBox->addItem(Dr::tr("Sparse, rural (weight 1)"), 1);
    occBox->addItem(Dr::tr("Urban density (weight 2)"), 2);
    occBox->setCurrentIndex(std::clamp(c.occupation, 0, 2));
    auto* trLabel = new QLabel;
    auto* qd = spin(0, 10000, 3, c.flowDesign, QStringLiteral(" m³/s"));
    auto* qk = spin(0, 10000, 3, c.flowCheck, QStringLiteral(" m³/s"));
    auto* nSpin = spin(0.009, 0.05, 3, c.manningN);
    hf->addRow(Dr::tr("Road class:"), roadBox);
    hf->addRow(Dr::tr("Occupation downstream:"), occBox);
    hf->addRow(Dr::tr("Return period:"), trLabel);
    hf->addRow(Dr::tr("Design flow (channel):"), qd);
    hf->addRow(Dr::tr("Check flow:"), qk);
    hf->addRow(Dr::tr("Manning n:"), nSpin);
    right->addWidget(hyd);

    // ---- Bueiros do álbum que atendem (o indicado primeiro)
    auto* optBox = new QGroupBox(Dr::tr("Album culverts for these flows (best for the grade first)"));
    auto* ol = new QVBoxLayout(optBox);
    auto* opts = new QTreeWidget;
    opts->setRootIsDecorated(false);
    opts->setHeaderLabels({Dr::tr("Device"), Dr::tr("Height (m)"), Dr::tr("Capacity (m³/s)"), Dr::tr("V (m/s)"), Dr::tr("HW (m)"), Dr::tr("Freeboard (m)"),
                           Dr::tr("Class / type"), Dr::tr("Status")});
    opts->header()->setSectionResizeMode(QHeaderView::ResizeToContents);
    opts->setMinimumHeight(220);
    auto* pipesCheck = new QCheckBox(Dr::tr("Pipe culverts"));
    auto* boxesCheck = new QCheckBox(Dr::tr("Box culverts"));
    pipesCheck->setChecked(true);
    boxesCheck->setChecked(true);
    auto* useBtn = new QPushButton(Dr::tr("Use the selected one"));
    auto* ob = new QHBoxLayout;
    ob->addWidget(pipesCheck);
    ob->addWidget(boxesCheck);
    ob->addStretch();
    ob->addWidget(useBtn);
    ol->addWidget(opts, 1);
    ol->addLayout(ob);
    right->addWidget(optBox, 1);
    optBox->setVisible(sizing || c.flowDesign > 0);

    // ---- Verificação (ao vivo)
    auto* chkBox = new QGroupBox(Dr::tr("Check (DNIT IPR-736 and IPR-724)"));
    auto* cl = new QVBoxLayout(chkBox);
    auto* result = new QLabel;
    result->setWordWrap(true);
    result->setTextFormat(Qt::RichText);
    cl->addWidget(result);
    right->addWidget(chkBox);

    auto* nameEdit = new QLineEdit(c.name == drainage::autoName(c) ? QString() : c.name);
    nameEdit->setPlaceholderText(Dr::tr("automatic (device and station)"));
    auto* nf = new QFormLayout;
    nf->addRow(Dr::tr("Name:"), nameEdit);
    lay->addLayout(nf);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    lay->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);

    landxml::Path path;
    QString locateError;
    std::vector<drainage::Option> options;
    auto read = [&]() {
        drainage::Culvert r = c;
        r.alignmentFile = alignBox->currentData().toString();
        r.station = station->value();
        r.upstream = upBox->currentData().toString();
        r.skew = skewBox->currentData().toDouble();
        r.lengthLeft = lenL->value();
        r.lengthRight = lenR->value();
        r.shape = shapeBox->currentData().toString();
        r.lines = linesBox->currentData().toInt();
        if (r.isBox()) {
            const QString s = sizeBox->currentData().toString();
            r.width = s.section(QLatin1Char('x'), 0, 0).toInt();
            r.height = s.section(QLatin1Char('x'), 1, 1).toInt();
        } else {
            r.dn = sizeBox->currentData().toString().toInt();
        }
        r.build = buildBox->currentData().toString();
        r.bedding = bedBox->currentData().toString();
        r.install = instBox->currentData().toString();
        r.soil = soilBox->currentData().toInt();
        r.inletHead = inBox->currentData().toString();
        r.outletHead = outBox->currentData().toString();
        r.dissipator = debCheck->isChecked();
        r.surfaceFile = surfBox->currentData().toString();
        r.invertLeft = invL->value();
        r.invertRight = invR->value();
        r.roadClassWeight = roadBox->currentData().toInt();
        r.occupation = occBox->currentData().toInt();
        r.flowDesign = qd->value();
        r.flowCheck = qk->value();
        r.manningN = nSpin->value();
        locateError.clear();
        const auto it = m_doc->civilData().find(r.alignmentFile);
        if (it == m_doc->civilData().end() || !landxml::path(it->second, path) || !drainage::locate(r, path, &locateError)) {
            if (locateError.isEmpty())
                locateError = Dr::tr("The alignment could not be read.");
        } else if (!r.roadSurfaceFile.isEmpty()) {
            // Pista (datum/topo) no lugar do greide.
            const auto rs = m_doc->civilData().find(r.roadSurfaceFile);
            landxml::Tin road;
            if (rs != m_doc->civilData().end() && landxml::tin(rs->second, road))
                drainage::roadLevel(r, &road);
        }
        r.name = nameEdit->text().trimmed().isEmpty() ? drainage::autoName(r) : nameEdit->text().trimmed();
        return r;
    };
    auto readSurface = [&]() {
        drainage::Culvert r = read();
        const auto it = m_doc->civilData().find(r.surfaceFile);
        landxml::Tin t;
        if (it == m_doc->civilData().end() || !landxml::tin(it->second, t)) {
            result->setText(Dr::tr("<b>Choose a ground surface first.</b>"));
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
            m_commandLine->print(Dr::tr("Culvert: an end is outside the surface %1; type that invert.").arg(t.name));
    };
    auto fillOptions = [&](const drainage::Culvert& r) {
        opts->clear();
        options.clear();
        if (r.flowDesign <= 0 || !locateError.isEmpty()) {
            auto* it = new QTreeWidgetItem(opts, {Dr::tr("Type the design flow to see the album culverts that meet it.")});
            it->setFirstColumnSpanned(true);
            return;
        }
        options = drainage::sizeOptions(r, pipesCheck->isChecked(), boxesCheck->isChecked());
        for (size_t i = 0; i < options.size(); ++i) {
            const drainage::Option& o = options[i];
            const bool best = i == 0 && o.ok;
            const QString cls = o.culvert.isBox() ? (o.check.hasGrade ? Dr::tr("Type %1").arg(o.check.fillType) : QStringLiteral("-"))
                                                  : (o.check.pipeClass.isEmpty() ? QStringLiteral("-") : o.check.pipeClass);
            auto* it = new QTreeWidgetItem(opts, {(best ? QStringLiteral("★ ") : QString()) + o.culvert.code(), num(o.culvert.outerRise(), 2),
                                                  num(o.hydraulic.capacity, 2), num(o.hydraulic.velocity, 2),
                                                  o.hydraulic.hasCheck ? num(o.hydraulic.headwater, 2) : QStringLiteral("-"),
                                                  o.hydraulic.hasCheck && o.check.hasGrade ? num(o.hydraulic.freeboard, 2) : QStringLiteral("-"), cls,
                                                  o.ok ? Dr::tr("Meets") : Dr::tr("Does not meet")});
            it->setData(0, Qt::UserRole, int(i));
            it->setForeground(7, o.ok ? QColor(0x22, 0xc5, 0x5e) : QColor(0xef, 0x44, 0x44));
            QStringList tip = o.check.notes;
            tip << o.hydraulic.notes;
            it->setToolTip(0, tip.join(QLatin1Char('\n')));
            if (best) {
                QFont f = it->font(0);
                f.setBold(true);
                for (int k = 0; k < 8; ++k)
                    it->setFont(k, f);
                it->setToolTip(7, Dr::tr("Indicated: meets with the smallest height (best for the grade)."));
            }
            if (o.culvert.code() == r.code())
                opts->setCurrentItem(it);
        }
    };
    auto refresh = [&]() {
        const drainage::Culvert r = read();
        estacaLabel->setText(Dr::tr("Est. %1").arg(landxml::estaca(r.station)));
        const drainage::ReturnPeriod rp = drainage::returnPeriod(r);
        trLabel->setText(Dr::tr("<b>%1 years</b> as a channel, check with <b>%2 years</b> &nbsp; (weights %3 + %4 + %5 = %6, fill %7 m)")
                             .arg(rp.design).arg(rp.check).arg(rp.roadWeight).arg(rp.fillWeight).arg(rp.occupationWeight).arg(rp.sum())
                             .arg(num(rp.fillHeight, 2)));
        if (!locateError.isEmpty()) {
            result->setText(QStringLiteral("<b style='color:#ef4444'>%1</b>").arg(locateError.toHtmlEscaped()));
            buttons->button(QDialogButtonBox::Ok)->setEnabled(false);
            fillOptions(r);
            return;
        }
        buttons->button(QDialogButtonBox::Ok)->setEnabled(true);
        const drainage::Check k = drainage::check(r);
        const drainage::Hydraulic h = drainage::hydraulics(r);
        QString html = QStringLiteral("%1: <b>%2</b> &nbsp; L = %3 m &nbsp; i = %4%<br>")
                           .arg(Dr::tr("Device"), r.code(), num(r.length(), 2), num(r.slope() * 100, 2));
        if (k.hasGrade)
            html += (r.isBox() ? Dr::tr("Grade %1 &nbsp; fill over the box <b>%2 m</b> (minimum %3 m) &nbsp; fill type <b>%4</b>, e = %5 m<br>")
                                     .arg(num(r.gradeZ, 3), num(k.fill, 2), num(k.minCover, 2)).arg(k.fillType).arg(num(k.slab, 2))
                               : Dr::tr("Grade %1 &nbsp; fill over the pipe <b>%2 m</b> (minimum %3 m) &nbsp; pipe class <b>%4</b><br>")
                                     .arg(num(r.gradeZ, 3), num(k.fill, 2), num(k.minCover, 2), k.pipeClass.isEmpty() ? QStringLiteral("-") : k.pipeClass));
        html += Dr::tr("Structure: ") + QStringLiteral("<b style='color:%1'>%2</b>").arg(k.ok ? QStringLiteral("#22c55e") : QStringLiteral("#ef4444"), k.status().toHtmlEscaped());
        if (k.raise > 0)
            html += Dr::tr(" &nbsp; raise the grade <b>%1 m</b>").arg(num(k.raise, 2));
        if (h.hasFlow) {
            html += QStringLiteral("<br>") + Dr::tr("Hydraulics: capacity %1 m³/s (%2), V = %3 m/s").arg(num(h.capacity, 2),
                                                                                              h.supercritical ? Dr::tr("critical regime") : Dr::tr("subcritical, 80% depth"),
                                                                                              num(h.velocity, 2));
            if (h.hasCheck)
                html += Dr::tr(", HW = %1 m, freeboard %2 m").arg(num(h.headwater, 2), num(h.freeboard, 2));
            html += QStringLiteral(" &nbsp; <b style='color:%1'>%2</b>").arg(h.ok() ? QStringLiteral("#22c55e") : QStringLiteral("#ef4444"),
                                                                           drainage::hydraulicStatus(h).toHtmlEscaped());
        }
        QStringList notes = k.notes;
        notes << h.notes;
        for (const QString& n : notes)
            html += QStringLiteral("<br>• ") + n.toHtmlEscaped();
        result->setText(html);
        optBox->setVisible(sizing || r.flowDesign > 0);
        fillOptions(r);
    };
    auto applyOption = [&](int index) {
        if (index < 0 || index >= int(options.size()))
            return;
        const drainage::Culvert& o = options[size_t(index)].culvert;
        {
            const QSignalBlocker b(shapeBox);
            shapeBox->setCurrentIndex(o.isBox() ? 1 : 0);
        }
        fillDevice(o.isBox(), o.lines, o.section(), o.inletHead, o.outletHead);
        refresh();
    };
    for (QDoubleSpinBox* s : {station, lenL, lenR, invL, invR, qd, qk, nSpin})
        connect(s, &QDoubleSpinBox::valueChanged, &dlg, refresh);
    for (QComboBox* b : {alignBox, upBox, sizeBox, bedBox, instBox, soilBox, inBox, outBox, surfBox, roadBox, occBox})
        connect(b, &QComboBox::currentIndexChanged, &dlg, refresh);
    connect(skewBox, &QComboBox::currentIndexChanged, &dlg, [&] {
        // Bocas do ângulo: esconsa fora de 0°, normal em 0° (tubulares).
        if (shapeBox->currentData().toString() == QLatin1String("pipe")) {
            const bool skewed = std::abs(skewBox->currentData().toDouble()) > 1e-6;
            for (QComboBox* hb : {inBox, outBox}) {
                const QString h = hb->currentData().toString();
                if (skewed && (h == QLatin1String("BNAR") || h == QLatin1String("BNAA")))
                    hb->setCurrentIndex(hb->findData(QStringLiteral("BEAA")));
                else if (!skewed && h == QLatin1String("BEAA"))
                    hb->setCurrentIndex(hb->findData(QStringLiteral("BNAA")));
            }
        }
        refresh();
    });
    connect(shapeBox, &QComboBox::currentIndexChanged, &dlg, [&] {
        const bool box = shapeBox->currentData().toString() == QLatin1String("box");
        const QString head = inBox->currentData().toString();
        fillDevice(box, linesBox->currentData().toInt(), QString(), head, outBox->currentData().toString());
        refresh();
    });
    connect(linesBox, &QComboBox::currentIndexChanged, &dlg, [&] {
        fillDevice(shapeBox->currentData().toString() == QLatin1String("box"), linesBox->currentData().toInt(), sizeBox->currentData().toString(),
                   inBox->currentData().toString(), outBox->currentData().toString());
        refresh();
    });
    connect(buildBox, &QComboBox::currentIndexChanged, &dlg, [&] {
        fillDevice(true, linesBox->currentData().toInt(), sizeBox->currentData().toString(), inBox->currentData().toString(),
                   outBox->currentData().toString());
        refresh();
    });
    connect(pipesCheck, &QCheckBox::toggled, &dlg, refresh);
    connect(boxesCheck, &QCheckBox::toggled, &dlg, refresh);
    connect(useBtn, &QPushButton::clicked, &dlg, [&] {
        if (QTreeWidgetItem* it = opts->currentItem())
            applyOption(it->data(0, Qt::UserRole).toInt());
    });
    connect(opts, &QTreeWidget::itemDoubleClicked, &dlg, [&](QTreeWidgetItem* it) { applyOption(it->data(0, Qt::UserRole).toInt()); });
    connect(fromSurface, &QPushButton::clicked, &dlg, readSurface);
    connect(nameEdit, &QLineEdit::textChanged, &dlg, refresh);
    if (startOnSurface) {
        // Novo bueiro numa superfície: começa com as cotas do terreno nas pontas.
        if (!preset)
            if (const auto it = civil.find(c.alignmentFile); it != civil.end() && landxml::path(it->second, path))
                station->setValue(path.staStart + path.length / 2);
        readSurface();
    }
    refresh();
    if (sizing && !options.empty() && options.front().ok && !editId)
        applyOption(0); // dimensionar: já começa no indicado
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
    if (!r.isBox()) {
        s.setValue(QStringLiteral("drainage/dn"), r.dn);
        s.setValue(QStringLiteral("drainage/bedding"), r.bedding);
        s.setValue(QStringLiteral("drainage/install"), r.install);
        s.setValue(QStringLiteral("drainage/soil"), r.soil);
        s.setValue(QStringLiteral("drainage/inletHead"), r.inletHead);
        s.setValue(QStringLiteral("drainage/outletHead"), r.outletHead);
    }
    s.setValue(QStringLiteral("drainage/upstream"), r.upstream);
    s.setValue(QStringLiteral("drainage/roadClassWeight"), r.roadClassWeight);
    saveCulvert(r, oldFile, editId ? Dr::tr("Edit Culvert") : Dr::tr("Create Culvert"));
}

bool MainWindow::culvertGripCommit(quint64 id, const EntityPtr& result)
{
    const auto* e = dynamic_cast<const CivilEntity*>(result.get());
    if (!e || e->kind != CivilEntity::Kind::Culvert || e->source.isEmpty())
        return false;
    drainage::Culvert c;
    if (!drainage::fromXml(e->source, c))
        return false;
    const Entity* old = m_doc->entity(id).get();
    const QString oldFile = old && old->type() == EntityType::Civil ? static_cast<const CivilEntity*>(old)->file : QString();
    // Outro bueiro com o novo nome automático: mantém um nome único.
    QString base = c.name;
    for (int k = 2; m_doc->civilData().count(drainage::fileName(c)) && drainage::fileName(c) != oldFile; ++k)
        c.name = QStringLiteral("%1 (%2)").arg(base).arg(k);
    saveCulvert(c, oldFile, Dr::tr("Grip edit"));
    return true;
}

void MainWindow::saveCulvert(const drainage::Culvert& c, const QString& oldFile, const QString& what)
{
    const QString file = drainage::fileName(c);
    const QByteArray xml = drainage::toXml(c);
    auto civil = m_doc->civilData();
    // Alinhamento de antes (o bueiro pode ter mudado de eixo): as seções dos dois são refeitas.
    QString oldAlign, oldName;
    if (const auto it = civil.find(oldFile); it != civil.end()) {
        drainage::Culvert before;
        if (drainage::fromXml(it->second, before)) {
            oldAlign = before.alignmentFile;
            oldName = before.name;
        }
    }
    if (!oldFile.isEmpty())
        civil.erase(oldFile);
    civil[file] = xml;
    std::set<QString> sectionFiles;
    for (auto& [f, x] : civil) {
        drainage::SectionSet ss;
        if (drainage::isSections(x) && drainage::sectionsFromXml(x, ss) && (ss.alignmentFile == c.alignmentFile || ss.alignmentFile == oldAlign)) {
            sectionFiles.insert(f);
            // O nome automático muda com a estaca: o greide do canal (escavação) vai junto com o bueiro.
            if (!oldName.isEmpty() && oldName != c.name)
                if (const auto ch = ss.channels.find(oldName); ch != ss.channels.end()) {
                    auto pts = ch->second;
                    ss.channels.erase(ch);
                    ss.channels[c.name] = std::move(pts);
                    x = drainage::sectionsToXml(ss);
                }
        }
    }
    std::vector<std::pair<quint64, EntityPtr>> gone;
    for (const auto& [id, e] : m_doc->entities()) {
        const QString f = landxml::fileOfTag(e->xinfo);
        if (!f.isEmpty() && (f == file || f == oldFile || sectionFiles.count(f)))
            gone.push_back({id, nullptr});
    }
    std::vector<EntityPtr> fresh = drainage::entities(file, xml, true, &civil);
    const size_t own = fresh.size();
    for (const QString& f : sectionFiles)
        for (EntityPtr& e : drainage::sectionEntities(f, civil[f], &civil))
            fresh.push_back(std::move(e));
    layerstd::applyNames(fresh, &civil);
    std::vector<Layer> layers = m_doc->layers();
    const bool newLayers = layerstd::addMissing(layers, fresh, &civil) > 0;
    m_doc->beginUndoGroup();
    if (newLayers)
        m_doc->setLayers(layers, m_doc->currentLayer(), {}, what);
    std::vector<quint64> ids = m_doc->modifyEntities(gone, fresh, what);
    ids.resize(std::min(ids.size(), own)); // seleciona só o bueiro
    m_doc->setCivilData(std::move(civil), what);
    m_doc->endUndoGroup();
    m_doc->select(ids);
    const drainage::Check k = drainage::check(c);
    m_commandLine->print(Dr::tr("%1: %2 at station %3, L = %4 m, i = %5% - %6%7")
                             .arg(c.name, c.code(), landxml::estaca(c.station), num(c.length(), 2), num(c.slope() * 100, 2), k.status(),
                                  k.raise > 0 ? Dr::tr(" (raise the grade %1 m)").arg(num(k.raise, 2)) : QString()));
}

void MainWindow::culvertCheck()
{
    const auto list = culverts(false);
    if (list.empty()) {
        m_commandLine->print(Dr::tr("CULVERTCHECK: there are no culverts in the drawing."));
        return;
    }
    int bad = 0;
    for (const auto& [id, c] : list) {
        const drainage::Check k = drainage::check(c);
        bad += k.hasGrade && !k.ok;
        m_commandLine->print(Dr::tr("%1 | Est. %2 | %3 | fill %4 m | class %5 | %6%7")
                                 .arg(c.name, landxml::estaca(c.station), c.code(), k.hasGrade ? num(k.fill, 2) : QStringLiteral("-"),
                                      k.pipeClass.isEmpty() ? QStringLiteral("-") : k.pipeClass, k.status(),
                                      k.raise > 0 ? Dr::tr(" | raise the grade %1 m").arg(num(k.raise, 2)) : QString()));
    }
    m_commandLine->print(Dr::tr("CULVERTCHECK: %1 culvert(s), %2 do not meet.").arg(list.size()).arg(bad));
}

void MainWindow::culvertReport()
{
    auto list = culverts(true);
    if (list.empty())
        list = culverts(false);
    if (list.empty()) {
        m_commandLine->print(Dr::tr("CULVERTREPORT: there are no culverts in the drawing."));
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
    dlg->setWindowTitle(Dr::tr("Calculation Report"));
    dlg->resize(820, 700);
    auto* view = new QTextBrowser(dlg);
    view->setHtml(html);
    auto* pdf = new QPushButton(Dr::tr("Save as PDF..."), dlg);
    connect(pdf, &QPushButton::clicked, dlg, [this, dlg, html] {
        const QString folder = QSettings().value(QStringLiteral("lastFolder")).toString();
        const QString path = QFileDialog::getSaveFileName(dlg, Dr::tr("Save Calculation Report"), folder + QStringLiteral("/Memorial bueiros.pdf"), Dr::tr("PDF (*.pdf)"));
        if (path.isEmpty())
            return;
        QPrinter printer(QPrinter::HighResolution);
        printer.setOutputFormat(QPrinter::PdfFormat);
        printer.setOutputFileName(path);
        printer.setPageSize(QPageSize(QPageSize::A4));
        QTextDocument doc;
        doc.setHtml(html);
        doc.print(&printer);
        m_commandLine->print(Dr::tr("Report saved: %1").arg(QDir::toNativeSeparators(path)));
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
        m_commandLine->print(Dr::tr("DRAINAGELIBRARY: the DNIT catalog was not found in the program."));
        return;
    }
    auto* dlg = new QDialog(this);
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    dlg->setWindowTitle(Dr::tr("DNIT Library - IPR-736 drainage devices"));
    dlg->resize(900, 640);
    auto* tree = new QTreeWidget(dlg);
    tree->setHeaderLabels({Dr::tr("Device"), Dr::tr("Dimensions (cm) and quantities")});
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
    auto* src = new QTreeWidgetItem(tree, {Dr::tr("Source"), fonte.value(QStringLiteral("publicacao")).toString()});
    for (const QJsonValue& v : fonte.value(QStringLiteral("emendas")).toArray())
        new QTreeWidgetItem(src, {QString(), v.toString()});
    // Tubos
    const QJsonObject tubos = cat.value(QStringLiteral("tubos_concreto")).toObject();
    auto* tub = new QTreeWidgetItem(tree, {Dr::tr("Concrete pipes (TC) - drawing 6.2"), tubos.value(QStringLiteral("norma")).toString()});
    for (const QJsonValue& d : tubos.value(QStringLiteral("DN")).toArray())
        new QTreeWidgetItem(tub, {QStringLiteral("DN %1").arg(d.toInt()),
                                  Dr::tr("outer diameter %1 m (PA4), single/double/triple lines").arg(num(drainage::outerDiameter(d.toInt()), 3))});
    // Berços
    const QJsonObject bercos = cat.value(QStringLiteral("bercos")).toObject();
    auto* ber = new QTreeWidgetItem(tree, {Dr::tr("Beddings - drawings 6.1 a and b")});
    const QJsonObject bc = bercos.value(QStringLiteral("concreto")).toObject().value(QStringLiteral("tabela")).toObject();
    auto* bci = new QTreeWidgetItem(ber, {Dr::tr("Concrete")});
    for (auto it = bc.begin(); it != bc.end(); ++it)
        new QTreeWidgetItem(bci, {QStringLiteral("DN %1").arg(it.key()), dims(it.value().toObject())});
    const QJsonObject bg = bercos.value(QStringLiteral("granular")).toObject().value(QStringLiteral("aterro")).toObject();
    auto* bgi = new QTreeWidgetItem(ber, {Dr::tr("Granular (embankment)")});
    for (auto it = bg.begin(); it != bg.end(); ++it)
        new QTreeWidgetItem(bgi, {QStringLiteral("DN %1").arg(it.key()), dims(it.value().toObject())});
    // Bocas
    const QJsonObject bocas = cat.value(QStringLiteral("bocas_tubulares")).toObject();
    auto* boc = new QTreeWidgetItem(tree, {Dr::tr("Headwalls for pipe culverts - drawings 6.4 to 6.8")});
    for (const char* fam : {"BNAR", "BNAA", "BEAA_15", "BEAA_30", "BEAA_45"}) {
        const QJsonObject f = bocas.value(QLatin1String(fam)).toObject();
        auto* fi = new QTreeWidgetItem(boc, {QString::fromLatin1(fam), f.value(QStringLiteral("descricao")).toString() + QStringLiteral(" - ") + f.value(QStringLiteral("desenho")).toString()});
        const QJsonObject d = f.value(QStringLiteral("dados")).toObject();
        for (auto it = d.begin(); it != d.end(); ++it)
            new QTreeWidgetItem(fi, {it.key(), dims(it.value().toObject())});
    }
    // CCT
    const QJsonObject cct = cat.value(QStringLiteral("caixas_coletoras_talvegue")).toObject();
    auto* cci = new QTreeWidgetItem(tree, {Dr::tr("Stream collector boxes (CCT) - drawing 6.9")});
    const QJsonObject cd = cct.value(QStringLiteral("dados")).toObject();
    for (auto it = cd.begin(); it != cd.end(); ++it)
        new QTreeWidgetItem(cci, {it.key(), dims(it.value().toObject())});
    // Celulares
    const QJsonObject cel = cat.value(QStringLiteral("bueiros_celulares")).toObject();
    auto* cel0 = new QTreeWidgetItem(tree, {Dr::tr("Box culverts - chapter 7 (Amendment 4)"), Dr::tr("fill types 1 to 7, TB-450, fck 30 MPa")});
    for (const char* fam : {"BSCC", "BDCC", "BTCC"}) {
        auto* fi = new QTreeWidgetItem(cel0, {QString::fromLatin1(fam)});
        const QJsonObject mods = cel.value(QLatin1String(fam)).toObject();
        for (auto m = mods.begin(); m != mods.end(); ++m) {
            auto* mi = new QTreeWidgetItem(fi, {m.key() == QLatin1String("in_loco") ? Dr::tr("Cast in place") : Dr::tr("Precast (box sections)"),
                                                m.value().toObject().value(QStringLiteral("desenhos")).toString()});
            const QJsonObject t = m.value().toObject().value(QStringLiteral("tabela")).toObject();
            for (auto s = t.begin(); s != t.end(); ++s) {
                auto* si = new QTreeWidgetItem(mi, {s.key()});
                const QJsonObject tipos = s.value().toObject();
                for (auto k = tipos.begin(); k != tipos.end(); ++k)
                    new QTreeWidgetItem(si, {Dr::tr("Type %1").arg(k.key()), dims(k.value().toObject())});
            }
        }
    }
    const QJsonObject bcel = cat.value(QStringLiteral("bocas_celulares")).toObject().value(QStringLiteral("BNAA")).toObject();
    auto* bci2 = new QTreeWidgetItem(tree, {Dr::tr("Headwalls for box culverts (BNAA) - drawings 7.99 to 7.114")});
    const QJsonObject bd = bcel.value(QStringLiteral("dados")).toObject();
    for (auto it = bd.begin(); it != bd.end(); ++it)
        new QTreeWidgetItem(bci2, {it.key(), dims(it.value().toObject())});
    auto* lay = new QVBoxLayout(dlg);
    lay->addWidget(tree, 1);
    dlg->show();
}

// ---------------------------------------------------------------- Estudo dos bueiros (tabela)

namespace {

enum StudyCol {
    SAlign, SStation, SUp, SOcc, SLenL, SLenR, SQ25, SQ50, SQ100, SQ200, // entradas principais
    SRoad, SGround, SRoadSurf, SSkew, SInvIn, SInvOut, SDevice,           // opcionais (em branco: o programa decide)
    SFill, STr, SQUsed, SIndicated, SAdopted, SInvRes, SCap, SHw, SStatus, SRaise, SNotes, // resultados
    SCount
};

QString upText(const QString& u) { return u == QLatin1String("right") ? Dr::tr("Right") : Dr::tr("Left"); }

QString parseUp(const QString& t)
{
    const QString s = t.trimmed().toUpper();
    return (s.startsWith(QLatin1Char('R')) || s.startsWith(QLatin1Char('D'))) ? QStringLiteral("right") : QStringLiteral("left");
}

// Classe da rodovia (IN 08/2026) pelo nome: III/IV peso 0, II peso 1, 0/IA/IB peso 3; vazio: -1.
QString roadText(int w) { return w == 0 ? QStringLiteral("III/IV") : w == 1 ? QStringLiteral("II") : w == 3 ? QStringLiteral("0/IA/IB") : QString(); }
int parseRoad(const QString& t)
{
    const QString s = t.trimmed().toUpper().remove(QLatin1Char(' '));
    if (s.isEmpty())
        return -1;
    if (s.contains(QLatin1String("IA")) || s.contains(QLatin1String("IB")) || s == QLatin1String("0") || s.startsWith(QLatin1String("0/")))
        return 3;
    if (s.contains(QLatin1String("III")) || s.contains(QLatin1String("IV")))
        return 0;
    if (s == QLatin1String("II"))
        return 1;
    return -1;
}

QString cellNum(double v, int d) { return std::isfinite(v) ? QString::number(v, 'f', d) : QString(); }

} // namespace

void MainWindow::culvertStudy()
{
    const auto alignments = civilItems(m_doc->civilData(), QStringLiteral("Alignment"));
    const auto surfaces = civilItems(m_doc->civilData(), QStringLiteral("Surface"));
    if (alignments.empty()) {
        m_commandLine->print(Dr::tr("Culvert: the drawing has no alignment. Import one with LANDXMLIN (alignment with its design profile)."));
        return;
    }
    auto study = std::make_shared<drainage::Study>();
    if (const auto it = m_doc->civilData().find(drainage::kStudyFile); it == m_doc->civilData().end() || !drainage::studyFromXml(it->second, *study)) {
        study->roadClassWeight = QSettings().value(QStringLiteral("drainage/roadClassWeight"), 0).toInt();
        if (!surfaces.empty())
            study->surfaceFile = surfaces.front().first;
    }

    auto* dlg = new QDialog(this);
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    dlg->setWindowTitle(Dr::tr("Culvert Study - outlet stations (IN DNIT 08/2026, IPR-724, IPR-736)"));
    dlg->resize(1500, 720);
    auto* lay = new QVBoxLayout(dlg);

    // ---- Dados gerais
    auto* top = new QGroupBox(Dr::tr("Study data"));
    auto* tf = new QGridLayout(top);
    auto* roadBox = new QComboBox;
    roadBox->addItem(Dr::tr("Class III or IV (weight 0)"), 0);
    roadBox->addItem(Dr::tr("Class II (weight 1)"), 1);
    roadBox->addItem(Dr::tr("Class 0, IA or IB (weight 3)"), 3);
    roadBox->setCurrentIndex(std::max(0, roadBox->findData(study->roadClassWeight)));
    auto* surfBox = new QComboBox;
    surfBox->addItem(Dr::tr("(none)"), QString());
    for (const auto& [file, nm] : surfaces)
        surfBox->addItem(nm, file);
    surfBox->setCurrentIndex(std::max(0, surfBox->findData(study->surfaceFile)));
    surfBox->setToolTip(Dr::tr("Natural ground (e.g. TN): the inverts at the culvert ends are read from it."));
    auto* roadSurfBox = new QComboBox;
    roadSurfBox->addItem(Dr::tr("Grade of the alignment profile"), QString());
    for (const auto& [file, nm] : surfaces)
        roadSurfBox->addItem(nm, file);
    roadSurfBox->setCurrentIndex(std::max(0, roadSurfBox->findData(study->roadSurfaceFile)));
    roadSurfBox->setToolTip(Dr::tr("Road surface over the culvert (corridor datum or top): the fill over the culvert is measured to it. "
                                   "It only needs to cover the road axis."));
    auto* depth = spin(0, 10, 2, study->depth, QStringLiteral(" m"));
    auto* halfW = spin(1, 60, 2, study->halfWidth, QStringLiteral(" m"));
    auto* slopeH = spin(0.5, 5, 2, study->fillSlope, QStringLiteral(" H:1V"));
    auto* headBox = new QComboBox;
    headBox->addItem(Dr::tr("None"), QString());
    headBox->addItem(Dr::tr("BNAR - straight wings"), QStringLiteral("BNAR"));
    headBox->addItem(Dr::tr("BNAA - flared wings"), QStringLiteral("BNAA"));
    headBox->setCurrentIndex(std::max(0, headBox->findData(study->heads)));
    auto* buildBox = new QComboBox;
    buildBox->addItem(Dr::tr("Precast (box sections)"), QStringLiteral("precast"));
    buildBox->addItem(Dr::tr("Cast in place"), QStringLiteral("cast"));
    buildBox->setCurrentIndex(study->build == QLatin1String("cast") ? 1 : 0);
    auto* nSpin = spin(0.009, 0.05, 3, study->manningN);
    auto* pipesCheck = new QCheckBox(Dr::tr("Pipe culverts"));
    auto* boxesCheck = new QCheckBox(Dr::tr("Box culverts"));
    pipesCheck->setChecked(study->pipes);
    boxesCheck->setChecked(study->boxes);
    int col = 0;
    auto put = [&](const QString& label, QWidget* w, int row) {
        tf->addWidget(new QLabel(label), row, col);
        tf->addWidget(w, row, col + 1);
    };
    put(Dr::tr("Road class:"), roadBox, 0);
    put(Dr::tr("Ground surface (inverts):"), surfBox, 1);
    put(Dr::tr("Road surface (fill):"), roadSurfBox, 2);
    put(Dr::tr("Invert below the ground:"), depth, 3);
    col = 2;
    put(Dr::tr("Half platform width:"), halfW, 0);
    put(Dr::tr("Fill slope:"), slopeH, 1);
    put(Dr::tr("Manning n:"), nSpin, 2);
    col = 4;
    put(Dr::tr("Pipe headwalls:"), headBox, 0);
    put(Dr::tr("Box culverts:"), buildBox, 1);
    auto* kinds = new QHBoxLayout;
    kinds->addWidget(pipesCheck);
    kinds->addWidget(boxesCheck);
    tf->addLayout(kinds, 2, 5);
    lay->addWidget(top);

    // ---- Tabela
    auto* help = new QLabel(Dr::tr("One row per outlet station. Type the alignment, station, upstream side, lengths and the flow of each return period "
                               "(IN DNIT 08/2026): the program picks the design and check pair by the weights, reads the inverts from the ground "
                               "surface and indicates the culvert with the smallest height that meets. The other columns are optional: fill them only "
                               "to force a value (e.g. Device BTTC 100)."));
    help->setWordWrap(true);
    lay->addWidget(help);
    auto* table = new QTableWidget(0, SCount);
    const QStringList headers = {Dr::tr("Alignment"), Dr::tr("Station"), Dr::tr("Upstream side"), Dr::tr("Occupation (0/1/2)"), Dr::tr("Length left (m)"), Dr::tr("Length right (m)"),
                                 Dr::tr("Q 25 years (m³/s)"), Dr::tr("Q 50 years (m³/s)"), Dr::tr("Q 100 years (m³/s)"), Dr::tr("Q 200 years (m³/s)"),
                                 Dr::tr("Road class"), Dr::tr("Ground surface"), Dr::tr("Road surface"), Dr::tr("Skew (°)"), Dr::tr("Inlet invert"), Dr::tr("Outlet invert"), Dr::tr("Device"),
                                 Dr::tr("Fill (m)"), Dr::tr("TR (years)"), Dr::tr("Q design / check"), Dr::tr("Indicated"), Dr::tr("Adopted"), Dr::tr("Inverts in / out"),
                                 Dr::tr("Capacity / V"), Dr::tr("HW / freeboard (m)"), Dr::tr("Status"), Dr::tr("Raise grade (m)"), Dr::tr("Notes")};
    // Os mesmos cabeçalhos em inglês: a planilha importa nos dois idiomas.
    const QStringList headersEn = {QStringLiteral("Alignment"), QStringLiteral("Station"), QStringLiteral("Upstream side"),
                                   QStringLiteral("Occupation (0/1/2)"), QStringLiteral("Length left (m)"), QStringLiteral("Length right (m)"), QStringLiteral("Q 25 years (m³/s)"),
                                   QStringLiteral("Q 50 years (m³/s)"), QStringLiteral("Q 100 years (m³/s)"), QStringLiteral("Q 200 years (m³/s)"),
                                   QStringLiteral("Road class"), QStringLiteral("Ground surface"), QStringLiteral("Road surface"), QStringLiteral("Skew (°)"), QStringLiteral("Inlet invert"),
                                   QStringLiteral("Outlet invert"), QStringLiteral("Device")};
    // E em português, para a planilha modelo abrir com o programa em inglês.
    const QStringList headersPt = {QStringLiteral("Alinhamento"), QStringLiteral("Estaca"), QStringLiteral("Lado de montante"),
                                   QStringLiteral("Ocupação (0/1/2)"), QStringLiteral("Comprimento esquerdo (m)"),
                                   QStringLiteral("Comprimento direito (m)"), QStringLiteral("Q 25 anos (m³/s)"), QStringLiteral("Q 50 anos (m³/s)"),
                                   QStringLiteral("Q 100 anos (m³/s)"), QStringLiteral("Q 200 anos (m³/s)"), QStringLiteral("Classe da rodovia"), QStringLiteral("Superfície do terreno"),
                                   QStringLiteral("Superfície da pista"), QStringLiteral("Esconsidade (°)"),
                                   QStringLiteral("Cota de fundo a montante"), QStringLiteral("Cota de fundo a jusante"), QStringLiteral("Dispositivo")};
    table->setHorizontalHeaderLabels(headers);
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    table->horizontalHeader()->setStretchLastSection(true);
    // Opcionais com o cabeçalho em itálico e a dica de que o programa decide quando em branco.
    for (int c = SRoad; c <= SDevice; ++c)
        if (auto* h = table->horizontalHeaderItem(c)) {
            QFont f = h->font();
            f.setItalic(true);
            h->setFont(f);
            h->setToolTip(Dr::tr("Optional: blank lets the program decide."));
        }
    lay->addWidget(table, 1);

    auto alignName = [alignments](const QString& file) {
        for (const auto& [f, n] : alignments)
            if (f == file)
                return n;
        return alignments.front().second;
    };
    auto alignFile = [alignments](const QString& name) {
        for (const auto& [f, n] : alignments)
            if (n.compare(name.trimmed(), Qt::CaseInsensitive) == 0 || f == name)
                return f;
        return alignments.front().first;
    };
    auto surfName = [surfaces](const QString& file) {
        for (const auto& [f, n] : surfaces)
            if (f == file)
                return n;
        return QString();
    };
    auto surfFile = [surfaces](const QString& name) {
        for (const auto& [f, n] : surfaces)
            if (!name.trimmed().isEmpty() && (n.compare(name.trimmed(), Qt::CaseInsensitive) == 0 || f == name))
                return f;
        return QString();
    };
    auto setText = [table](int r, int c, const QString& t, bool readOnly = false) {
        auto* it = table->item(r, c);
        if (!it) {
            it = new QTableWidgetItem;
            table->setItem(r, c, it);
        }
        it->setText(t);
        if (readOnly) {
            it->setFlags(it->flags() & ~Qt::ItemIsEditable);
            it->setBackground(QColor(0x2a, 0x2f, 0x3a));
        }
    };
    auto text = [table](int r, int c) { return table->item(r, c) ? table->item(r, c)->text().trimmed() : QString(); };
    auto writeRow = [=, this](int r, const drainage::StudyRow& row) {
        setText(r, SAlign, alignName(row.alignmentFile));
        setText(r, SStation, landxml::estaca(row.station));
        setText(r, SUp, upText(row.upstream));
        setText(r, SSkew, std::abs(row.skew) > 1e-9 ? num(row.skew, 0) : QString());
        setText(r, SOcc, QString::number(row.occupation));
        setText(r, SRoad, roadText(row.roadClassWeight));
        setText(r, SGround, surfName(row.surfaceFile));
        setText(r, SRoadSurf, surfName(row.roadSurfaceFile));
        for (int i = 0; i < 4; ++i)
            setText(r, SQ25 + i, cellNum(row.flows[size_t(i)], 3));
        setText(r, SLenL, cellNum(row.lengthLeft, 2));
        setText(r, SLenR, cellNum(row.lengthRight, 2));
        setText(r, SInvIn, cellNum(row.inletInvert, 3));
        setText(r, SInvOut, cellNum(row.outletInvert, 3));
        setText(r, SDevice, row.device);
        for (int c = SFill; c < SCount; ++c)
            setText(r, c, QString(), true);
    };
    auto readRow = [=, this](int r, const drainage::StudyRow& old) {
        drainage::StudyRow row = old;
        row.alignmentFile = alignFile(text(r, SAlign));
        double st = 0;
        QString stt = text(r, SStation);
        stt.remove(QLatin1Char(' '));
        if (civildesign::parseStation(stt, st))
            row.station = st;
        row.upstream = parseUp(text(r, SUp));
        row.skew = sheet::number(text(r, SSkew)).value_or(0.0);
        row.occupation = std::clamp(int(std::lround(sheet::number(text(r, SOcc)).value_or(0.0))), 0, 2);
        row.roadClassWeight = parseRoad(text(r, SRoad));
        row.surfaceFile = surfFile(text(r, SGround));
        row.roadSurfaceFile = surfFile(text(r, SRoadSurf));
        const double nan = std::numeric_limits<double>::quiet_NaN();
        for (int i = 0; i < 4; ++i)
            row.flows[size_t(i)] = sheet::number(text(r, SQ25 + i)).value_or(nan);
        row.lengthLeft = sheet::number(text(r, SLenL)).value_or(nan);
        row.lengthRight = sheet::number(text(r, SLenR)).value_or(nan);
        row.inletInvert = sheet::number(text(r, SInvIn)).value_or(nan);
        row.outletInvert = sheet::number(text(r, SInvOut)).value_or(nan);
        row.device = text(r, SDevice).toUpper();
        return row;
    };
    auto readAll = [=, this]() {
        study->roadClassWeight = roadBox->currentData().toInt();
        study->surfaceFile = surfBox->currentData().toString();
        study->roadSurfaceFile = roadSurfBox->currentData().toString();
        study->depth = depth->value();
        study->halfWidth = halfW->value();
        study->fillSlope = slopeH->value();
        study->heads = headBox->currentData().toString();
        study->build = buildBox->currentData().toString();
        study->manningN = nSpin->value();
        study->pipes = pipesCheck->isChecked();
        study->boxes = boxesCheck->isChecked();
        std::vector<drainage::StudyRow> rows;
        for (int r = 0; r < table->rowCount(); ++r)
            rows.push_back(readRow(r, r < int(study->rows.size()) ? study->rows[size_t(r)] : drainage::StudyRow()));
        study->rows = rows;
    };
    // O bueiro adotado de cada linha (o digitado ou o indicado) e o indicado.
    struct Result
    {
        bool ok = false;
        drainage::Culvert adopted;
        QString indicated, error;
        bool lowFill = false; // indicado só pela vazão: falta aterro (subir o greide)
    };
    auto solve = [this, study](const drainage::StudyRow& row) {
        Result res;
        drainage::Culvert site;
        if (!drainage::siteOf(*study, row, m_doc->civilData(), site, &res.error))
            return res;
        const drainage::ReturnPeriod rp = drainage::returnPeriod(site);
        if (site.flowDesign <= 0) {
            res.error = Dr::tr("Type the flow of %1 years: the IN DNIT 08/2026 asks for TR %1 / %2 at this station.").arg(rp.design).arg(rp.check);
            res.adopted = site;
            return res;
        }
        const auto opts = drainage::sizeOptions(site, study->pipes, study->boxes);
        const drainage::Option* best = !opts.empty() && opts.front().ok ? &opts.front() : nullptr;
        // Nenhum atende tudo, mas há o que dê vazão: indica esse (o menor) e o quanto subir o greide.
        if (!best && !opts.empty() && opts.front().hydraulic.designOk) {
            best = &opts.front();
            res.lowFill = true;
        }
        res.indicated = best ? best->culvert.code() + (res.lowFill ? QStringLiteral(" *") : QString()) : Dr::tr("none meets");
        res.adopted = best ? best->culvert : site;
        if (!row.device.isEmpty()) {
            drainage::Culvert c = site;
            if (!drainage::applyDevice(row.device, c)) {
                res.error = Dr::tr("Device \"%1\" not understood (e.g. BSTC 100, BDCC 200x200).").arg(row.device);
                return res;
            }
            res.adopted = c;
        } else if (!best) {
            res.error = Dr::tr("No album culvert meets these flows: use a bigger work (bridge) or check the data.");
            res.adopted = site;
            return res;
        }
        res.adopted.name = drainage::autoName(res.adopted);
        res.ok = true;
        return res;
    };
    auto calculate = [=, this]() {
        readAll();
        QProgressDialog progress(Dr::tr("Calculating the culverts..."), QString(), 0, table->rowCount(), dlg);
        progress.setWindowTitle(Dr::tr("Culvert Study"));
        progress.setWindowModality(Qt::WindowModal);
        progress.setMinimumDuration(0);
        for (int r = 0; r < table->rowCount(); ++r) {
            progress.setLabelText(Dr::tr("Calculating station %1 (%2 of %3)...")
                                      .arg(landxml::estaca(study->rows[size_t(r)].station)).arg(r + 1).arg(table->rowCount()));
            progress.setValue(r);
            const drainage::StudyRow& row = study->rows[size_t(r)];
            const Result res = solve(row);
            for (int c = SFill; c < SCount; ++c)
                setText(r, c, QString(), true);
            if (!res.ok && res.adopted.alignmentFile.isEmpty()) {
                setText(r, SStatus, Dr::tr("Error"), true);
                setText(r, SNotes, res.error, true);
                table->item(r, SStatus)->setForeground(QColor(0xef, 0x44, 0x44));
                continue;
            }
            const drainage::Culvert& c = res.adopted;
            const drainage::Check k = drainage::check(c);
            const drainage::Hydraulic h = drainage::hydraulics(c);
            const drainage::ReturnPeriod rp = drainage::returnPeriod(c);
            const bool ok = res.ok && h.ok() && (k.ok || !k.hasGrade);
            setText(r, SFill, k.hasGrade ? num(k.fill, 2) : QStringLiteral("-"), true);
            setText(r, STr, QStringLiteral("%1 / %2").arg(rp.design).arg(rp.check), true);
            setText(r, SQUsed, QStringLiteral("%1 / %2").arg(c.flowDesign > 0 ? num(c.flowDesign, 2) : QStringLiteral("-"),
                                                            c.flowCheck > 0 ? num(c.flowCheck, 2) : QStringLiteral("-")), true);
            setText(r, SInvRes, QStringLiteral("%1 / %2").arg(num(c.inletInvert(), 3), num(c.outletInvert(), 3)), true);
            setText(r, SIndicated, res.indicated, true);
            setText(r, SAdopted, res.ok ? c.code() : QStringLiteral("-"), true);
            setText(r, SCap, QStringLiteral("%1 / %2").arg(num(h.capacity, 2), num(h.velocity, 2)), true);
            setText(r, SHw, h.hasCheck ? QStringLiteral("%1 / %2").arg(num(h.headwater, 2), k.hasGrade ? num(h.freeboard, 2) : QStringLiteral("-")) : QStringLiteral("-"), true);
            setText(r, SStatus, ok ? Dr::tr("Meets") : Dr::tr("Does not meet"), true);
            table->item(r, SStatus)->setForeground(ok ? QColor(0x22, 0xc5, 0x5e) : QColor(0xef, 0x44, 0x44));
            setText(r, SRaise, k.raise > 0 ? num(k.raise, 2) : QString(), true);
            QStringList notes;
            if (!res.error.isEmpty())
                notes << res.error;
            if (res.lowFill)
                notes << Dr::tr("* No album culvert meets the cover or the freeboard here: the one indicated carries the flow; raise the grade or lower the culvert.");
            notes << k.notes << h.notes;
            setText(r, SNotes, notes.join(QStringLiteral(" ")), true);
            table->item(r, SNotes)->setToolTip(notes.join(QLatin1Char('\n')));
        }
        progress.setValue(table->rowCount());
    };
    auto save = [=, this](const QString& what) {
        readAll();
        auto civil = m_doc->civilData();
        const QByteArray xml = drainage::studyToXml(*study);
        if (civil[drainage::kStudyFile] == xml)
            return;
        civil[drainage::kStudyFile] = xml;
        m_doc->setCivilData(std::move(civil), what);
    };
    table->setRowCount(int(study->rows.size()));
    for (int r = 0; r < int(study->rows.size()); ++r)
        writeRow(r, study->rows[size_t(r)]);

    // ---- Botões
    auto* bar = new QHBoxLayout;
    auto* addBtn = new QPushButton(Dr::tr("Add station"));
    auto* delBtn = new QPushButton(Dr::tr("Remove rows"));
    auto* impBtn = new QPushButton(Dr::tr("Import spreadsheet..."));
    auto* expBtn = new QPushButton(Dr::tr("Export spreadsheet / template..."));
    auto* calcBtn = new QPushButton(Dr::tr("Calculate"));
    auto* goBtn = new QPushButton(Dr::tr("Place culverts"));
    auto* closeBtn = new QPushButton(Dr::tr("Close"));
    for (QPushButton* b : {addBtn, delBtn, impBtn, expBtn})
        bar->addWidget(b);
    bar->addStretch();
    for (QPushButton* b : {calcBtn, goBtn, closeBtn})
        bar->addWidget(b);
    lay->addLayout(bar);

    connect(addBtn, &QPushButton::clicked, dlg, [=, this] {
        readAll();
        drainage::StudyRow row;
        row.alignmentFile = alignments.front().first;
        if (!study->rows.empty()) {
            row = study->rows.back();
            row.culvertFile.clear();
            row.device.clear();
            row.station += 20;
        }
        study->rows.push_back(row);
        table->setRowCount(table->rowCount() + 1);
        writeRow(table->rowCount() - 1, row);
    });
    connect(delBtn, &QPushButton::clicked, dlg, [=, this] {
        readAll();
        std::vector<int> rows;
        for (const QModelIndex& i : table->selectionModel()->selectedRows())
            rows.push_back(i.row());
        if (rows.empty() && table->currentRow() >= 0)
            rows.push_back(table->currentRow());
        std::sort(rows.rbegin(), rows.rend());
        for (int r : rows) {
            table->removeRow(r);
            study->rows.erase(study->rows.begin() + r);
        }
    });
    // Colunas da planilha (as mesmas da tabela, só as entradas, mais os resultados para conferir).
    auto columns = [=, this]() {
        std::vector<sheet::Column> cols;
        const QString flowHelp = Dr::tr("Basin flow for TR %1 years, m³/s. The program uses the pair the IN DNIT 08/2026 asks for at the station "
                                    "(25/50, 50/100 or 100/200): the first works as a channel, the second is the check (may work as an orifice, freeboard 1 m).");
        const QStringList helps = {
            Dr::tr("Alignment name, as in the drawing (blank: the first one)."),
            Dr::tr("Outlet station: estaca+meters (312+5.00) or meters (6245)."),
            Dr::tr("Side of the alignment where the water comes from (inlet): Left or Right."),
            Dr::tr("Human occupation downstream (IN 08/2026): 0 none, 1 sparse (rural), 2 urban."),
            Dr::tr("Length from the axis to the left end, m (blank: toe of the fill)."),
            Dr::tr("Length from the axis to the right end, m (blank: toe of the fill)."),
            flowHelp.arg(25), flowHelp.arg(50), flowHelp.arg(100), flowHelp.arg(200),
            Dr::tr("Optional. Road class at this station (IN 08/2026): III/IV, II or 0/IA/IB (blank: the one of the study data)."),
            Dr::tr("Optional. Ground surface of this station, by name (several alignments or surveys); blank: the one of the study data."),
            Dr::tr("Optional. Road surface (datum or top) of this station, by name; blank: the one of the study data."),
            Dr::tr("Optional. Skew of the culvert, degrees: 0, 15, 30 or 45, positive or negative (blank: 0, square to the road)."),
            Dr::tr("Optional. Invert at the inlet (upstream), m (blank: ground surface minus the depth)."),
            Dr::tr("Optional. Invert at the outlet (downstream), m (blank: ground surface minus the depth)."),
            Dr::tr("Optional. Device to adopt (blank: the indicated one). E.g. BSTC 100, BDTC 120, BSCC 200x200.")};
        for (int c = 0; c < SCount; ++c) {
            sheet::Column k;
            k.header = headers[c];
            k.width = c == SNotes ? 60 : 16;
            k.help = c < helps.size() ? helps[c] : Dr::tr("Result calculated by InfoModel 3D (ignored when importing).");
            if (c == SUp)
                k.choices = {Dr::tr("Left"), Dr::tr("Right")};
            else if (c == SOcc)
                k.choices = {QStringLiteral("0"), QStringLiteral("1"), QStringLiteral("2")};
            else if (c == SRoad)
                k.choices = {QStringLiteral("III/IV"), QStringLiteral("II"), QStringLiteral("0/IA/IB")};
            else if (c == SGround || c == SRoadSurf)
                for (const auto& [f, n] : surfaces)
                    k.choices << n;
            else if (c == SSkew)
                k.choices = {QStringLiteral("-45"), QStringLiteral("-30"), QStringLiteral("-15"), QStringLiteral("0"), QStringLiteral("15"),
                             QStringLiteral("30"), QStringLiteral("45")};
            cols.push_back(k);
        }
        return cols;
    };
    connect(expBtn, &QPushButton::clicked, dlg, [=, this] {
        calculate();
        const QString folder = QSettings().value(QStringLiteral("lastFolder")).toString();
        const QString path = QFileDialog::getSaveFileName(dlg, Dr::tr("Export Culvert Study"), folder + QStringLiteral("/Estudo de bueiros.xlsx"),
                                                          Dr::tr("Excel spreadsheet (*.xlsx)"));
        if (path.isEmpty())
            return;
        std::vector<std::vector<QVariant>> rows;
        for (int r = 0; r < table->rowCount(); ++r) {
            std::vector<QVariant> row;
            for (int c = 0; c < SCount; ++c) {
                const QString t = text(r, c);
                const bool numeric = c != SRoad && c != SGround && c != SRoadSurf && c >= SOcc && c <= SInvOut && sheet::number(t);
                row.push_back(numeric ? QVariant(*sheet::number(t)) : QVariant(t));
            }
            rows.push_back(row);
        }
        QString error;
        if (!sheet::writeXlsx(path, Dr::tr("Culverts"), columns(), rows, Dr::tr("Instructions"), &error))
            m_commandLine->print(error);
        else
            m_commandLine->print(Dr::tr("Culvert study saved: %1").arg(QDir::toNativeSeparators(path)));
    });
    connect(impBtn, &QPushButton::clicked, dlg, [=, this] {
        const QString folder = QSettings().value(QStringLiteral("lastFolder")).toString();
        const QString path = QFileDialog::getOpenFileName(dlg, Dr::tr("Import Culvert Study"), folder, Dr::tr("Spreadsheets (*.xlsx *.csv)"));
        if (path.isEmpty())
            return;
        QString error;
        const auto t = sheet::read(path, Dr::tr("Culverts"), &error);
        if (!t) {
            m_commandLine->print(error);
            return;
        }
        // Colunas pelo cabeçalho (inglês ou português); sem cabeçalho conhecido, pela ordem.
        std::vector<int> map(SDevice + 1, -1);
        const std::vector<QString>& head = t->empty() ? std::vector<QString>() : t->front();
        for (int c = 0; c <= SDevice; ++c)
            for (int h = 0; h < int(head.size()); ++h) {
                const QString hh = head[size_t(h)].trimmed();
                if (hh.compare(headers[c], Qt::CaseInsensitive) == 0 || (c < headersEn.size() && hh.compare(headersEn[c], Qt::CaseInsensitive) == 0)
                    || (c < headersPt.size() && hh.compare(headersPt[c], Qt::CaseInsensitive) == 0))
                    map[size_t(c)] = h;
            }
        const bool byHeader = std::count(map.begin(), map.end(), -1) < int(map.size()) / 2;
        if (!byHeader)
            for (int c = 0; c <= SDevice; ++c)
                map[size_t(c)] = c;
        readAll();
        int added = 0;
        for (size_t r = byHeader ? 1 : 0; r < t->size(); ++r) {
            const auto& src = (*t)[r];
            auto get = [&](int c) { const int i = map[size_t(c)]; return i >= 0 && i < int(src.size()) ? src[size_t(i)].trimmed() : QString(); };
            if (get(SStation).isEmpty())
                continue;
            double st = 0;
            QString stt = get(SStation);
            stt.remove(QLatin1Char(' '));
            stt.replace(QLatin1Char(','), QLatin1Char('.'));
            if (!civildesign::parseStation(stt, st))
                continue;
            const int row = table->rowCount();
            table->setRowCount(row + 1);
            drainage::StudyRow empty;
            empty.alignmentFile = alignFile(get(SAlign));
            empty.station = st;
            writeRow(row, empty);
            for (int c = 0; c <= SDevice; ++c)
                if (c != SStation && c != SAlign)
                    setText(row, c, get(c));
            if (get(SAlign).isEmpty())
                setText(row, SAlign, alignName(empty.alignmentFile));
            if (get(SUp).isEmpty())
                setText(row, SUp, upText(QStringLiteral("left")));
            ++added;
        }
        calculate();
        m_commandLine->print(Dr::tr("Culvert study: %1 station(s) imported from %2.").arg(added).arg(QDir::toNativeSeparators(path)));
    });
    connect(calcBtn, &QPushButton::clicked, dlg, [=, this] {
        calculate();
        save(Dr::tr("Culvert Study"));
    });
    connect(goBtn, &QPushButton::clicked, dlg, [=, this] {
        calculate();
        int placed = 0;
        QProgressDialog progress(Dr::tr("Placing the culverts..."), QString(), 0, int(study->rows.size()), dlg);
        progress.setWindowTitle(Dr::tr("Culvert Study"));
        progress.setWindowModality(Qt::WindowModal);
        progress.setMinimumDuration(0);
        for (int r = 0; r < int(study->rows.size()); ++r) {
            progress.setLabelText(Dr::tr("Drawing the culvert at station %1 (%2 of %3)...")
                                      .arg(landxml::estaca(study->rows[size_t(r)].station)).arg(r + 1).arg(study->rows.size()));
            progress.setValue(r);
            drainage::StudyRow& row = study->rows[size_t(r)];
            const Result res = solve(row);
            if (!res.ok)
                continue;
            drainage::Culvert c = res.adopted;
            const QString oldFile = m_doc->civilData().count(row.culvertFile) ? row.culvertFile : QString();
            QString base = c.name;
            for (int k = 2; m_doc->civilData().count(drainage::fileName(c)) && drainage::fileName(c) != oldFile; ++k)
                c.name = QStringLiteral("%1 (%2)").arg(base).arg(k);
            saveCulvert(c, oldFile, Dr::tr("Place culverts"));
            row.culvertFile = drainage::fileName(c);
            ++placed;
        }
        progress.setValue(int(study->rows.size()));
        // Guarda a tabela com os bueiros de cada linha (sem reler a tabela, que não sabe deles).
        auto civil = m_doc->civilData();
        civil[drainage::kStudyFile] = drainage::studyToXml(*study);
        m_doc->setCivilData(std::move(civil), Dr::tr("Culvert Study"));
        m_commandLine->print(Dr::tr("Culvert study: %1 culvert(s) placed or updated.").arg(placed));
    });
    connect(closeBtn, &QPushButton::clicked, dlg, [=, this] {
        save(Dr::tr("Culvert Study"));
        dlg->close();
    });
    if (table->rowCount())
        calculate();
    dlg->show();
}

// ---------------------------------------------------------------- Sample lines e seções dos bueiros

void MainWindow::culvertSections()
{
    const auto& civilNow = m_doc->civilData();
    // Alinhamentos que têm bueiros.
    std::vector<std::pair<QString, QString>> aligns;
    for (const auto& [file, name] : civilItems(civilNow, QStringLiteral("Alignment")))
        if (!drainage::culvertsOn(file, civilNow).empty())
            aligns.push_back({file, name});
    if (aligns.empty()) {
        m_commandLine->print(Dr::tr("CULVERTSECTIONS: there are no culverts on an alignment. Place culverts first (CULVERTSTUDY or CREATEPIPECULVERT)."));
        return;
    }
    const auto surfaces = civilItems(civilNow, QStringLiteral("Surface"));
    auto existing = [&](const QString& alignFile, drainage::SectionSet& out, QString& file) {
        for (const auto& [f, x] : m_doc->civilData())
            if (drainage::isSections(x) && drainage::sectionsFromXml(x, out) && out.alignmentFile == alignFile) {
                file = f;
                return true;
            }
        return false;
    };

    QDialog dlg(this);
    dlg.setWindowTitle(Dr::tr("Culvert Sample Lines and Sections"));
    auto* form = new QFormLayout(&dlg);
    auto* alignBox = new QComboBox;
    for (const auto& [f, n] : aligns)
        alignBox->addItem(n, f);
    auto* nameEdit = new QLineEdit;
    auto* surfBox = new QComboBox;
    surfBox->addItem(Dr::tr("(none)"), QString());
    for (const auto& [f, n] : surfaces)
        surfBox->addItem(n, f);
    auto* scaleBox = new QComboBox;
    for (int sc : {100, 200, 250, 500})
        scaleBox->addItem(QStringLiteral("1:%1").arg(sc), sc);
    scaleBox->setCurrentIndex(1);
    auto* extra = spin(0, 100, 1, 10, QStringLiteral(" m"));
    auto* rows = new QSpinBox;
    rows->setRange(1, 100);
    rows->setValue(6);
    auto load = [=, this] {
        drainage::SectionSet ss;
        QString f;
        const QString alignFile = alignBox->currentData().toString();
        if (existing(alignFile, ss, f)) {
            nameEdit->setText(ss.name);
            surfBox->setCurrentIndex(std::max(0, surfBox->findData(ss.surfaceFile)));
            scaleBox->setCurrentIndex(std::max(0, scaleBox->findData(int(ss.scale))));
            extra->setValue(ss.extra);
            rows->setValue(ss.rows);
        } else {
            nameEdit->setText(Dr::tr("%1 - Culverts").arg(alignBox->currentText()));
            // A superfície do estudo, se houver; senão a primeira.
            drainage::Study st;
            const auto it = m_doc->civilData().find(drainage::kStudyFile);
            const QString sf = it != m_doc->civilData().end() && drainage::studyFromXml(it->second, st) ? st.surfaceFile : QString();
            surfBox->setCurrentIndex(std::max(0, surfBox->findData(sf.isEmpty() && !surfaces.empty() ? surfaces.front().first : sf)));
        }
    };
    load();
    connect(alignBox, &QComboBox::currentIndexChanged, &dlg, load);
    form->addRow(Dr::tr("Alignment:"), alignBox);
    form->addRow(Dr::tr("Sample line group:"), nameEdit);
    form->addRow(Dr::tr("Ground surface:"), surfBox);
    form->addRow(Dr::tr("Section view scale:"), scaleBox);
    form->addRow(Dr::tr("Sample line beyond the culvert ends:"), extra);
    form->addRow(Dr::tr("Section views per column:"), rows);
    auto* note = new QLabel(Dr::tr("One sample line per culvert, along the culvert axis (with its skew). They follow the culverts: moving, "
                                   "rotating or editing a culvert updates its sample line and section. Then pick the point of the section views."));
    note->setWordWrap(true);
    form->addRow(note);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    if (dlg.exec() != QDialog::Accepted)
        return;

    auto set = std::make_shared<drainage::SectionSet>();
    QString oldFile;
    existing(alignBox->currentData().toString(), *set, oldFile);
    set->alignmentFile = alignBox->currentData().toString();
    set->name = nameEdit->text().trimmed().isEmpty() ? Dr::tr("%1 - Culverts").arg(alignBox->currentText()) : nameEdit->text().trimmed();
    set->surfaceFile = surfBox->currentData().toString();
    set->scale = scaleBox->currentData().toDouble();
    set->extra = extra->value();
    set->rows = rows->value();
    set->placed = false;
    const QString what = Dr::tr("Culvert Sections");
    // Primeiro as sample lines (já aparecem); depois o ponto das vistas.
    std::map<QString, QByteArray> changes;
    if (!oldFile.isEmpty() && oldFile != drainage::sectionsFile(*set))
        changes[oldFile] = QByteArray();
    changes[drainage::sectionsFile(*set)] = drainage::sectionsToXml(*set);
    applyCivil(changes, what, false);
    const size_t count = drainage::culvertsOn(set->alignmentFile, m_doc->civilData()).size();
    m_commandLine->print(Dr::tr("Sample line group \"%1\": %2 culvert(s).").arg(set->name).arg(count));

    // Contorno das vistas (para a prévia), feito uma vez com a origem em 0,0.
    std::vector<Box> frames;
    {
        drainage::SectionSet t = *set;
        t.placed = true;
        t.origin = {0, 0};
        const auto civil = m_doc->civilData();
        for (const EntityPtr& e : drainage::sectionEntities(drainage::sectionsFile(t), drainage::sectionsToXml(t), &civil))
            if (static_cast<const CivilEntity&>(*e).name != t.name)
                frames.push_back(e->bounds(m_view->pixelsPerMeter()));
    }
    ToolManager::CivilPick pick;
    pick.prompt = [] { return Dr::tr("Pick the upper left corner of the section views (Enter = only the sample lines):"); };
    pick.point = [this, set, what](const WorldPoint& p, double) {
        m_tools->endCivilPick();
        set->origin = p;
        set->placed = true;
        applyCivil({{drainage::sectionsFile(*set), drainage::sectionsToXml(*set)}}, what, false);
        m_commandLine->print(Dr::tr("Culvert sections of \"%1\" placed at 1:%2.").arg(set->name).arg(set->scale, 0, 'f', 0));
    };
    pick.enter = [this] { m_tools->endCivilPick(); };
    pick.preview = [frames](const WorldPoint& cursor, std::vector<EntityPtr>& out) {
        for (const Box& b : frames)
            out.push_back(std::make_shared<PolylineEntity>(
                std::vector<WorldPoint>{{cursor.x + b.minX, cursor.y + b.minY}, {cursor.x + b.maxX, cursor.y + b.minY},
                                        {cursor.x + b.maxX, cursor.y + b.maxY}, {cursor.x + b.minX, cursor.y + b.maxY}},
                true));
    };
    showDrawing();
    m_tools->startCivilPick(std::move(pick));
}

// Escavação do canal na seção do bueiro: o usuário clica o greide do canal dentro de uma vista; entre o
// terreno natural (a superfície das seções) e esse greide sai a hachura marrom-clara, com a área.
void MainWindow::culvertExcavation()
{
    struct State
    {
        QString file;        // arquivo das seções
        drainage::SectionFrame frame;
        std::vector<WorldPoint> pts;
        bool remove = false;
    };
    auto st = std::make_shared<State>();
    const QString what = Dr::tr("Channel Excavation");
    bool any = false;
    for (const auto& [f, x] : m_doc->civilData())
        any = any || drainage::isSections(x);
    if (!any) {
        m_commandLine->print(Dr::tr("CULVERTEXCAVATION: there are no culvert section views. Create them first (CULVERTSECTIONS)."));
        return;
    }
    // A vista (e o bueiro) sob o ponto.
    auto viewAt = [this](const WorldPoint& p, QString& file, drainage::SectionFrame& frame) {
        const auto& civil = m_doc->civilData();
        for (const auto& [f, x] : civil) {
            if (!drainage::isSections(x))
                continue;
            std::vector<drainage::SectionFrame> frames;
            drainage::sectionEntities(f, x, &civil, &frames);
            for (const auto& fr : frames)
                if (fr.contains(p)) {
                    file = f;
                    frame = fr;
                    return true;
                }
        }
        return false;
    };
    auto save = [this, st, what](bool clear) {
        auto civil = m_doc->civilData();
        drainage::SectionSet set;
        if (!drainage::sectionsFromXml(civil[st->file], set))
            return;
        if (clear) {
            set.channels.erase(st->frame.culvert);
        } else {
            std::vector<std::pair<double, double>> pts;
            for (const WorldPoint& p : st->pts)
                pts.push_back({st->frame.uOf(p), st->frame.zOf(p)});
            std::sort(pts.begin(), pts.end());
            set.channels[st->frame.culvert] = pts;
        }
        applyCivil({{st->file, drainage::sectionsToXml(set)}}, what, false);
    };
    ToolManager::CivilPick pick;
    pick.prompt = [st] {
        if (st->remove)
            return Dr::tr("Click inside the section view whose channel you want to remove:");
        if (st->pts.empty())
            return Dr::tr("Click the first point of the channel grade inside a culvert section view, or [Remove]:");
        return Dr::tr("Next point of the channel grade (Enter to finish, %1 point(s)):").arg(st->pts.size());
    };
    pick.point = [this, st, viewAt, save](const WorldPoint& p, double) {
        if (st->pts.empty() || st->remove) {
            QString file;
            drainage::SectionFrame frame;
            if (!viewAt(p, file, frame)) {
                m_commandLine->print(Dr::tr("That point is not inside a culvert section view."));
                return;
            }
            st->file = file;
            st->frame = frame;
            if (st->remove) {
                save(true);
                m_tools->endCivilPick();
                return;
            }
        }
        st->pts.push_back(p);
    };
    pick.text = [st](const QString& t) {
        if (st->pts.empty() && QStringLiteral("REMOVE").startsWith(t.trimmed().toUpper()) && !t.trimmed().isEmpty()) {
            st->remove = true;
            return true;
        }
        if (st->pts.empty() && QStringLiteral("REMOVER").startsWith(t.trimmed().toUpper()) && !t.trimmed().isEmpty()) {
            st->remove = true;
            return true;
        }
        return false;
    };
    pick.enter = [this, st, save] {
        if (st->pts.size() >= 2) {
            save(false);
            m_commandLine->print(Dr::tr("Channel grade saved for %1: the excavation follows the ground and the culvert.").arg(st->frame.culvert));
        }
        m_tools->endCivilPick();
    };
    pick.preview = [st](const WorldPoint& cursor, std::vector<EntityPtr>& out) {
        if (st->pts.empty() || st->remove)
            return;
        std::vector<WorldPoint> pts = st->pts;
        pts.push_back(cursor);
        auto pl = std::make_shared<PolylineEntity>(pts, false);
        pl->props.layer = drainage::kLayerSectionExc;
        out.push_back(pl);
    };
    m_tools->startCivilPick(std::move(pick));
}

// Bacias de contribuição: importa as bacias (polígonos) e os talvegues (linhas) de shapefile ou outro
// vetor do GIS e faz os objetos de bacia (área, talvegue, desnível, declividade, índices, tc).
void MainWindow::importCatchments()
{
    const auto surfaces = civilItems(m_doc->civilData(), QStringLiteral("Surface"));
    QDialog dlg(this);
    dlg.setWindowTitle(Dr::tr("Catchments"));
    auto* form = new QFormLayout;
    auto* name = new QLineEdit(Dr::tr("Basins"), &dlg);
    auto fileRow = [&](QLineEdit*& edit) {
        auto* row = new QHBoxLayout;
        edit = new QLineEdit(&dlg);
        auto* browse = new QPushButton(Dr::tr("Browse..."), &dlg);
        row->addWidget(edit, 1);
        row->addWidget(browse);
        connect(browse, &QPushButton::clicked, &dlg, [edit, &dlg] {
            const QString p = QFileDialog::getOpenFileName(&dlg, Dr::tr("Choose the file"), QSettings().value(QStringLiteral("lastFolder")).toString(), gis::vectorFilter());
            if (!p.isEmpty())
                edit->setText(p);
        });
        return row;
    };
    QLineEdit *basinsPath = nullptr, *talwegPath = nullptr;
    form->addRow(Dr::tr("Name:"), name);
    form->addRow(Dr::tr("Basins (polygons):"), fileRow(basinsPath));
    form->addRow(Dr::tr("Talwegs (lines, optional):"), fileRow(talwegPath));
    auto* nameField = new QComboBox(&dlg);
    nameField->addItem(Dr::tr("(numbered: B-01, B-02...)"), -1);
    form->addRow(Dr::tr("Basin name field:"), nameField);
    auto* surf = new QComboBox(&dlg);
    surf->addItem(Dr::tr("(elevations of the talweg file)"), QString());
    for (const auto& [f, n] : surfaces)
        surf->addItem(n, f);
    for (int i = 0; i < surf->count(); ++i)
        if (surf->itemText(i).contains(QStringLiteral("TN"), Qt::CaseInsensitive))
            surf->setCurrentIndex(i);
    form->addRow(Dr::tr("Ground surface (talweg drop):"), surf);
    auto sets = std::make_shared<std::vector<gis::FeatureSet>>();
    connect(basinsPath, &QLineEdit::textChanged, &dlg, [sets, nameField](const QString& p) {
        sets->clear();
        nameField->clear();
        nameField->addItem(Dr::tr("(numbered: B-01, B-02...)"), -1);
        QString err;
        if (!QFileInfo::exists(p) || !gis::readVector(p, *sets, &err) || sets->empty())
            return;
        int guess = -1;
        for (int i = 0; i < int(sets->front().fields.size()); ++i) {
            const QString f = sets->front().fields[size_t(i)].name;
            nameField->addItem(f, i);
            const QString l = f.toLower();
            if (guess < 0 && (l.contains(QStringLiteral("nome")) || l.contains(QStringLiteral("name")) || l.contains(QStringLiteral("bacia")) || l == QLatin1String("id")))
                guess = i + 1;
        }
        if (guess > 0)
            nameField->setCurrentIndex(guess);
    });
    auto* note = new QLabel(Dr::tr("Each talweg goes to the basin that contains it (the longest one stays). Files in another coordinate system "
                                   "are converted to the drawing's."),
                            &dlg);
    note->setWordWrap(true);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    auto* lay = new QVBoxLayout(&dlg);
    lay->addLayout(form);
    lay->addWidget(note);
    lay->addWidget(buttons);
    dlg.resize(560, dlg.sizeHint().height());
    if (dlg.exec() != QDialog::Accepted || basinsPath->text().isEmpty())
        return;

    geo::CoordSystem drawingCs;
    const bool hasCs = geo::CoordSystem::fromKey(m_doc->coordSystem(), drawingCs);
    auto toDrawing = [&](const gis::FeatureSet& set, const gis::Vertex& v) {
        if (hasCs && set.crs.kind != gis::Crs::Kind::Unknown)
            return gis::toDrawing(set.crs, drawingCs, {v.x, v.y});
        return WorldPoint{v.x, v.y};
    };
    QString err;
    std::vector<gis::FeatureSet> basinSets;
    if (!gis::readVector(basinsPath->text(), basinSets, &err) || basinSets.empty()) {
        m_commandLine->print(Dr::tr("Could not read %1: %2").arg(QDir::toNativeSeparators(basinsPath->text()), err));
        return;
    }
    drainage::CatchmentSet cs;
    cs.name = name->text().trimmed().isEmpty() ? Dr::tr("Basins") : name->text().trimmed();
    cs.surfaceFile = surf->currentData().toString();
    const int nf = nameField->currentData().toInt();
    for (const gis::FeatureSet& set : basinSets)
        for (const gis::Feature& f : set.features) {
            if (f.geometry != gis::Geometry::Polygon)
                continue;
            for (const gis::Part& part : f.parts) {
                if (part.hole || part.points.size() < 3)
                    continue;
                drainage::Catchment b;
                for (const gis::Vertex& v : part.points)
                    b.boundary.push_back(toDrawing(set, v));
                for (size_t i = 0; i < set.fields.size() && i < f.values.size(); ++i)
                    b.attributes[set.fields[i].name] = f.values[i];
                b.name = nf >= 0 && size_t(nf) < f.values.size() && !f.values[size_t(nf)].trimmed().isEmpty()
                             ? f.values[size_t(nf)].trimmed()
                             : QStringLiteral("B-%1").arg(cs.basins.size() + 1, 2, 10, QLatin1Char('0'));
                cs.basins.push_back(std::move(b));
            }
        }
    if (cs.basins.empty()) {
        m_commandLine->print(Dr::tr("%1 has no polygons (basins).").arg(QDir::toNativeSeparators(basinsPath->text())));
        return;
    }
    int talwegs = 0;
    if (!talwegPath->text().isEmpty()) {
        std::vector<gis::FeatureSet> tsets;
        if (!gis::readVector(talwegPath->text(), tsets, &err)) {
            m_commandLine->print(Dr::tr("Could not read %1: %2").arg(QDir::toNativeSeparators(talwegPath->text()), err));
        } else {
            std::vector<std::vector<WorldPoint>> lines;
            std::vector<std::vector<double>> zs;
            for (const gis::FeatureSet& set : tsets)
                for (const gis::Feature& f : set.features) {
                    if (f.geometry != gis::Geometry::Line)
                        continue;
                    for (const gis::Part& part : f.parts) {
                        std::vector<WorldPoint> l;
                        std::vector<double> z;
                        for (const gis::Vertex& v : part.points) {
                            l.push_back(toDrawing(set, v));
                            z.push_back(v.z);
                        }
                        if (!set.hasZ)
                            z.clear();
                        lines.push_back(std::move(l));
                        zs.push_back(std::move(z));
                    }
                }
            drainage::assignTalwegs(cs.basins, lines, zs);
            for (const auto& b : cs.basins)
                talwegs += b.talweg.size() >= 2;
        }
    }
    applyCivil({{drainage::catchmentsFile(cs), drainage::catchmentsToXml(cs)}}, Dr::tr("Catchments"), false);
    m_commandLine->print(Dr::tr("Catchments \"%1\": %2 basin(s), %3 with talweg. Select a basin to see its area, talweg and time of concentration.")
                             .arg(cs.name)
                             .arg(cs.basins.size())
                             .arg(talwegs));
}

// Bocas (BNAR/BNAA/BEAA) ou berço (concreto/granular, aterro/vala) dos bueiros selecionados (ou de um
// bueiro clicado): troca só essa parte, com as verificações e o desenho refeitos.
void MainWindow::culvertParts(bool heads)
{
    const QString what = heads ? Dr::tr("Headwalls") : Dr::tr("Bedding");
    auto run = [this, heads, what](const std::vector<quint64>& ids) {
        std::vector<std::pair<drainage::Culvert, QString>> list;
        const auto& civil = m_doc->civilData();
        for (quint64 id : ids) {
            const Entity* e = m_doc->entity(id).get();
            if (!e || e->type() != EntityType::Civil || static_cast<const CivilEntity*>(e)->kind != CivilEntity::Kind::Culvert)
                continue;
            const QString file = static_cast<const CivilEntity*>(e)->file;
            drainage::Culvert c;
            if (const auto it = civil.find(file); it != civil.end() && drainage::fromXml(it->second, c))
                list.push_back({c, file});
        }
        if (list.empty()) {
            m_commandLine->print(Dr::tr("%1: that is not a culvert.").arg(what));
            return;
        }
        const drainage::Culvert& first = list.front().first;
        QDialog dlg(this);
        dlg.setWindowTitle(list.size() == 1 ? QStringLiteral("%1 - %2").arg(what, first.name) : Dr::tr("%1 - %2 culverts").arg(what).arg(list.size()));
        auto* form = new QFormLayout;
        auto* a = new QComboBox(&dlg);
        auto* b = new QComboBox(&dlg);
        auto* debBox = new QCheckBox(Dr::tr("Energy dissipator at the outlet (DEB, drawing 1.20)"), &dlg);
        if (heads) {
            fillHeads(a, first.inletHead);
            fillHeads(b, first.outletHead);
            form->addRow(Dr::tr("Inlet headwall (upstream):"), a);
            form->addRow(Dr::tr("Outlet headwall (downstream):"), b);
            debBox->setChecked(first.dissipator);
            form->addRow(QString(), debBox);
        } else {
            a->addItem(Dr::tr("Concrete fck 20 MPa"), QStringLiteral("concrete"));
            a->addItem(Dr::tr("Granular (crushed stone 1 or sand)"), QStringLiteral("granular"));
            a->setCurrentIndex(std::max(0, a->findData(first.bedding)));
            b->addItem(Dr::tr("Embankment"), QStringLiteral("embankment"));
            b->addItem(Dr::tr("Trench"), QStringLiteral("trench"));
            b->setCurrentIndex(std::max(0, b->findData(first.install)));
            form->addRow(Dr::tr("Bedding (album drawing 6.1):"), a);
            form->addRow(Dr::tr("Installation:"), b);
        }
        auto* note = new QLabel(heads ? Dr::tr("Skewed culverts fit better with BEAA (headwall parallel to the road). Box culverts use the BNAA of chapter 7.")
                                      : Dr::tr("Box culverts have no bedding (bottom slab); they keep theirs."),
                                &dlg);
        note->setWordWrap(true);
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
        connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
        auto* lay = new QVBoxLayout(&dlg);
        lay->addLayout(form);
        lay->addWidget(note);
        lay->addWidget(buttons);
        if (dlg.exec() != QDialog::Accepted)
            return;
        for (auto& [c, file] : list) {
            if (heads) {
                c.inletHead = a->currentData().toString();
                c.outletHead = b->currentData().toString();
                c.dissipator = debBox->isChecked();
            } else if (!c.isBox()) {
                c.bedding = a->currentData().toString();
                c.install = b->currentData().toString();
            }
            saveCulvert(c, file, what);
        }
        m_commandLine->print(Dr::tr("%1: %2 culvert(s) updated.").arg(what).arg(list.size()));
    };
    const std::vector<quint64> sel = selectedCulverts();
    if (!sel.empty()) {
        run(sel);
        return;
    }
    m_tools->startPickObject(Dr::tr("Select a culvert:"), [run](quint64 id) { run({id}); });
}

