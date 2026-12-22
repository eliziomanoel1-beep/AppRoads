// Comandos de criação e edição do InfoModel 3D (como no Civil 3D): pontos COGO e grupos,
// superfícies TIN, alinhamentos e perfis (perfil do terreno, vista de perfil e greide).
// Cada objeto é guardado como LandXML (Document::civilData, gravado no .im3d); o cálculo
// fica em CivilDesign.cpp e o desenho em LandXml.cpp / CivilViews.cpp.
#include "MainWindow.h"

#include "CivilDesign.h"
#include "CivilEntity.h"
#include "CivilSections.h"
#include "CivilStyles.h"
#include "CommandLine.h"
#include "Document.h"
#include "Drainage.h"
#include "SurfaceDrainage.h"
#include "SurfaceFlow.h"
#include "DrawingView.h"
#include "CivilAnnotations.h"
#include "CivilGrading.h"
#include "CivilCorridor.h"
#include "CivilPipes.h"
#include "LandXml.h"
#include "LayerStandard.h"
#include "LinkedData.h"
#include "ToolManager.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpression>
#include <QSettings>
#include <QStringDecoder>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>

#include <set>

using namespace civildesign;

namespace {

QDoubleSpinBox* spin(QWidget* parent, double lo, double hi, int decimals, double value, const QString& suffix = QString())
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

QDialogButtonBox* okCancel(QDialog* dlg)
{
    auto* b = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, dlg);
    QObject::connect(b, &QDialogButtonBox::accepted, dlg, &QDialog::accept);
    QObject::connect(b, &QDialogButtonBox::rejected, dlg, &QDialog::reject);
    return b;
}


bool parseNumber(const QString& t, double& v)
{
    bool ok = false;
    v = QLocale::c().toDouble(t.trimmed(), &ok);
    return ok && std::isfinite(v);
}

// Elementos do alinhamento como uma polilinha (retas e arcos), para a prévia.
std::shared_ptr<PolylineEntity> elementsPolyline(const std::vector<Element>& elems)
{
    std::vector<WorldPoint> pts;
    std::vector<double> bulges;
    for (const Element& e : elems) {
        if (pts.empty() || distance(pts.back(), e.s) > 1e-9) {
            pts.push_back(e.s);
            bulges.resize(pts.size(), 0.0);
        }
        bulges.back() = e.curve ? std::tan(e.sweep() / 4) * (e.cw ? -1 : 1) : 0.0;
        pts.push_back(e.e);
        bulges.resize(pts.size(), 0.0);
    }
    if (!pts.empty())
        bulges.resize(pts.size() - 1);
    auto pl = std::make_shared<PolylineEntity>(pts, false);
    pl->bulges = bulges;
    return pl;
}

bool wildcard(const QString& pattern, const QString& text)
{
    const QRegularExpression re(QRegularExpression::wildcardToRegularExpression(pattern, QRegularExpression::UnanchoredWildcardConversion),
                                QRegularExpression::CaseInsensitiveOption);
    return QRegularExpression(QRegularExpression::anchoredPattern(re.pattern()), QRegularExpression::CaseInsensitiveOption).match(text).hasMatch();
}

} // namespace

// ---------------------------------------------------------------- ligação com o desenho

std::vector<std::pair<QString, QString>> MainWindow::civItemList(const QString& kind) const
{
    std::vector<std::pair<QString, QString>> out; // arquivo, nome
    for (const auto& [file, xml] : m_doc->civilData()) {
        if (kind == QLatin1String("ProfileView")) {
            ProfileView v;
            if (isProfileView(xml) && profileViewOf(xml, v))
                out.push_back({file, v.name});
            continue;
        }
        QString name;
        if (landxml::kindOf(xml, &name) == kind)
            out.push_back({file, name});
    }
    std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return QString::localeAwareCompare(a.second, b.second) < 0; });
    return out;
}

QString MainWindow::selectedCivilFile(const QString& kind) const
{
    for (quint64 id : m_doc->selection())
        if (const EntityPtr e = m_doc->entity(id); e && e->type() == EntityType::Civil) {
            const QString file = static_cast<const CivilEntity&>(*e).file;
            const auto it = m_doc->civilData().find(file);
            if (it == m_doc->civilData().end())
                continue;
            if (kind == QLatin1String("ProfileView") ? isProfileView(it->second) : landxml::kindOf(it->second) == kind)
                return file;
        }
    return QString();
}

bool MainWindow::applyCivil(const std::map<QString, QByteArray>& wanted, const QString& what, bool zoom)
{
    // Linked Data: o que é referência só muda no desenho de origem.
    std::map<QString, QByteArray> changes = wanted;
    if (const QStringList linked = linkeddata::guard(m_doc->civilData(), changes); !linked.isEmpty()) {
        m_commandLine->print(tr("%1: not changed. %2 is a Linked Data reference: edit it in the original drawing, or use Promote to make it part of this one.")
                                 .arg(what, linked.join(QStringLiteral(", "))));
        return false;
    }
    showDrawing();
    auto civil = m_doc->civilData();
    std::set<QString> files;
    std::set<QString> layersOn; // layers a ligar (componentes que o estilo passou a mostrar)
    for (const auto& [file, xml] : changes) {
        if (xml.isEmpty()) {
            civil.erase(file);
        } else {
            // Os editores refazem o LandXML do zero: o estilo (e o tipo) do objeto continuam.
            const auto old = civil.find(file);
            const bool keep = old != civil.end() && !civilstyle::isStylesFile(file) && !xml.contains("InfoModelStyle")
                              && old->second.contains("InfoModelStyle");
            const QByteArray previous = old != civil.end() ? old->second : QByteArray();
            civil[file] = keep ? civilstyle::carry(old->second, xml) : xml;
            // Objeto que trocou de estilo: liga os layers do que o estilo novo mostra.
            if (!previous.isEmpty() && !civilstyle::isStylesFile(file)) {
                const QString was = civilstyle::objectStyle(previous).style, now = civilstyle::objectStyle(civil[file]).style;
                if (was.compare(now, Qt::CaseInsensitive) != 0) {
                    const auto stylesIt = changes.find(civilstyle::kFile);
                    const auto all = stylesIt != changes.end() ? civilstyle::load(stylesIt->second) : civilstyle::load(&m_doc->civilData());
                    const QString kind = civilstyle::kindOfItem(civil[file]);
                    for (const civilstyle::Style& st : all)
                        if (st.kind == kind && st.name.compare(now, Qt::CaseInsensitive) == 0)
                            for (const civilstyle::Component& c : st.components)
                                if (c.visible)
                                    layersOn.insert(c.props.layer.toUpper());
                }
            }
        }
        files.insert(file);
    }
    // Gradings com superfície: a superfície do grading acompanha a feature line (e o terreno).
    for (const auto& [file, xml] : std::map<QString, QByteArray>(civil)) {
        grading::Grading g;
        if (!grading::isGrading(xml) || !grading::gradingOf(xml, g) || g.resultSurface.isEmpty() || changes.count(g.resultSurface)
            || !(files.count(file) || files.count(g.featureFile) || files.count(g.surfaceFile)))
            continue;
        const auto fit = civil.find(g.featureFile);
        if (fit == civil.end())
            continue;
        const auto lines = grading::featureLinesOf(fit->second);
        const grading::FeatureLine* base = grading::findLine(lines, g.featureName);
        if (!base)
            continue;
        landxml::Tin ground;
        const auto sit = civil.find(g.surfaceFile);
        const bool hasGround = sit != civil.end() && landxml::tin(sit->second, ground);
        const QByteArray sx = grading::resultSurfaceXml(g, grading::compute(g, *base, hasGround ? &ground : nullptr));
        const auto old = civil.find(g.resultSurface);
        civil[g.resultSurface] = old != civil.end() ? civilstyle::carry(old->second, sx) : sx;
        files.insert(g.resultSurface);
    }
    // Corredores com superfície: a superfície do topo acompanha o corredor.
    for (const auto& [file, xml] : std::map<QString, QByteArray>(civil)) {
        corridor::Corridor cd;
        if (!corridor::isCorridor(xml) || !corridor::corridorOf(xml, cd) || cd.resultSurface.isEmpty() || changes.count(cd.resultSurface)
            || !(files.count(file) || corridor::dependsOn(xml, files, civil)))
            continue;
        const corridor::Result r = corridor::compute(cd, civil);
        if (!r.ok)
            continue;
        const QByteArray sx = corridor::resultSurfaceXml(cd, r);
        const auto old = civil.find(cd.resultSurface);
        civil[cd.resultSurface] = old != civil.end() ? civilstyle::carry(old->second, sx) : sx;
        files.insert(cd.resultSurface);
    }
    // Redes de tubulação com superfície: tampas (e cotas, pelas regras) acompanham a superfície.
    for (const auto& [file, xml] : std::map<QString, QByteArray>(civil)) {
        pipes::Network net;
        if (changes.count(file) || !pipes::isNetwork(xml) || !pipes::networkOf(xml, net) || net.surface.isEmpty() || !files.count(net.surface))
            continue;
        landxml::Tin ground;
        const auto sit = civil.find(net.surface);
        if (sit == civil.end() || !landxml::tin(sit->second, ground))
            continue;
        pipes::design(net, &ground);
        civil[file] = civilstyle::carry(xml, pipes::networkXml(net));
        files.insert(file);
    }
    // Estilos mudaram: refaz os objetos dos tipos cujos estilos mudaram.
    if (const auto st = changes.find(civilstyle::kFile); st != changes.end()) {
        const auto before = civilstyle::load(&m_doc->civilData());
        const auto after = civilstyle::load(st->second);
        std::set<QString> kinds;
        for (const civilstyle::KindDef& k : civilstyle::kinds())
            if (civilstyle::save(civilstyle::ofKind(before, k.kind)) != civilstyle::save(civilstyle::ofKind(after, k.kind)))
                kinds.insert(k.kind);
        // Estilo de label mudou: refaz os objetos dos tipos que têm esse label.
        for (const civilstyle::KindDef& k : civilstyle::kinds())
            for (const civilstyle::LabelSlot& sl : k.labelSlots)
                if (kinds.count(sl.labelKind))
                    kinds.insert(k.kind);
        bool labelKinds = false;
        for (const QString& k : kinds)
            labelKinds = labelKinds || civilstyle::isLabelKind(k);
        for (const auto& [file, xml] : civil)
            if (!civilstyle::isStylesFile(file) && (kinds.count(civilstyle::kindOfItem(xml)) || (labelKinds && annotations::isLabels(xml))))
                files.insert(file);
        // Componente que passou a aparecer: liga o layer dele (senão o estilo "não muda nada").
        std::set<QString> turnOn;
        // (de cada estilo editado: os componentes visíveis)
        for (const civilstyle::Style& a : after) {
            bool edited = true;
            for (const civilstyle::Style& b : before)
                if (b.kind == a.kind && b.name == a.name)
                    edited = civilstyle::save({a}) != civilstyle::save({b});
            if (edited)
                for (const civilstyle::Component& c : a.components)
                    if (c.visible)
                        turnOn.insert(c.props.layer.toUpper());
        }
        layersOn = turnOn;
    }
    // Vistas de perfil do alinhamento que mudou (ou de uma superfície: a linha do terreno segue o
    // estilo dela): refeitas também.
    bool surfaceChanged = false;
    for (const QString& f : files) {
        const auto it = civil.find(f);
        surfaceChanged = surfaceChanged || (it != civil.end() && civilstyle::kindOfItem(it->second) == QLatin1String("Surface"));
    }
    for (const auto& [file, xml] : civil) {
        ProfileView v;
        if (isProfileView(xml) && profileViewOf(xml, v) && (surfaceChanged || files.count(v.alignmentFile)))
            files.insert(file);
    }
    // Sample lines e vistas de seção: refeitas quando o alinhamento ou uma superfície amostrada mudam.
    for (const auto& [file, xml] : civil) {
        sections::Group sg;
        if (sections::isGroup(xml) && sections::fromXml(xml, sg)) {
            bool dep = files.count(sg.alignmentFile) > 0;
            for (const QString& s : sg.surfaceFiles)
                dep = dep || files.count(s) > 0;
            if (dep)
                files.insert(file);
        }
    }
    // Rótulos avulsos e tabelas: refeitos quando o objeto a que se referem muda.
    for (const auto& [file, xml] : civil)
        if (annotations::dependsOn(xml, files) || grading::dependsOn(xml, files) || corridor::dependsOn(xml, files, civil))
            files.insert(file);
    // Seções dos bueiros (drenagem): refeitas quando o alinhamento, a superfície ou um bueiro mudam.
    bool culvertChanged = false;
    for (const QString& f : files) {
        const auto it = civil.find(f);
        culvertChanged = culvertChanged || it == civil.end() || drainage::isDrainage(it->second);
    }
    for (const auto& [file, xml] : civil) {
        drainage::SectionSet ss;
        if (drainage::isSections(xml) && drainage::sectionsFromXml(xml, ss)
            && (culvertChanged || files.count(ss.alignmentFile) || files.count(ss.surfaceFile)))
            files.insert(file);
    }
    // Drenagem superficial: os dispositivos seguem a superfície deles.
    for (const auto& [file, xml] : civil) {
        surfdrain::Drain sd;
        if (surfaceChanged && surfdrain::isSurfaceDrain(xml) && surfdrain::fromXml(xml, sd) && files.count(sd.surfaceFile))
            files.insert(file);
    }
    // A vazão e a verificação dependem dos dispositivos ligados, antes e depois da mudança.
    for (const QString& f : surfdrain::connected(files, m_doc->civilData()))
        if (civil.count(f))
            files.insert(f);
    files.merge(surfdrain::connected(files, civil));
    std::vector<std::pair<quint64, EntityPtr>> gone;
    for (const auto& [id, e] : m_doc->entities())
        if (files.count(landxml::fileOfTag(e->xinfo)))
            gone.push_back({id, nullptr});
    std::vector<EntityPtr> add;
    Box box;
    for (const QString& file : files) {
        const auto it = civil.find(file);
        if (it == civil.end())
            continue;
        for (EntityPtr& e : landxml::entities(file, it->second, &civil)) {
            if (changes.count(file))
                box.add(e->bounds(m_view->pixelsPerMeter()));
            add.push_back(std::move(e));
        }
    }
    // Layers que os objetos usam e que não existem (os apagados pelo usuário não voltam à toa).
    std::vector<Layer> layers = m_doc->layers();
    bool newLayers = layerstd::addMissing(layers, add, &civil) > 0;
    const auto layerNames = layerstd::names(&civil);
    std::set<QString> on;
    for (const QString& n : layersOn)
        on.insert(layerstd::mapped(n, layerNames).toUpper());
    for (Layer& l : layers)
        if (on.count(l.name.toUpper()) && (!l.on || l.frozen)) {
            l.on = true;
            l.frozen = false;
            newLayers = true;
        }
    m_doc->beginUndoGroup();
    if (newLayers)
        m_doc->setLayers(layers, m_doc->currentLayer(), {}, what);
    m_doc->modifyEntities(gone, add, what);
    m_doc->setCivilData(std::move(civil), what);
    m_doc->endUndoGroup();
    if (zoom && box.minX <= box.maxX)
        m_view->zoomToBox(box);
    return true;
}

bool MainWindow::civilCommand(const QString& name, const QString& args)
{
    auto is = [&](std::initializer_list<const char*> names) {
        for (const char* n : names)
            if (name == QLatin1String(n))
                return true;
        return false;
    };
    if (is({"CREATEPOINTS", "CRIARPONTOS", "PONTOCOGO"}))
        civCreatePoints();
    else if (is({"IMPORTPOINTS", "IMPORTARPONTOS"}))
        civImportPoints(args);
    else if (is({"CREATEPOINTGROUP", "CRIARGRUPOPONTOS"}))
        civCreatePointGroup();
    else if (is({"EDITPOINTS", "EDITARPONTOS"}))
        civEditPoints();
    else if (is({"EDITPOINTGROUP", "EDITARGRUPOPONTOS"}))
        civEditPointGroups();
    else if (is({"CREATESURFACE", "CRIARSUPERFICIE"}))
        civCreateSurface(false);
    else if (is({"CREATESURFACEFROMPOINTS"}))
        civCreateSurface(true);
    else if (is({"EDITSURFACE", "EDITARSUPERFICIE"}))
        civEditSurface();
    else if (is({"CREATEALIGNMENTLAYOUT", "CRIARALINHAMENTO"}))
        civAlignmentLayout();
    else if (is({"CREATEALIGNMENTENTITIES", "ALINHAMENTODEOBJETO"}))
        civAlignmentFromObject();
    else if (is({"CREATEOFFSETALIGNMENT", "ALINHAMENTOPARALELO"}))
        civOffsetAlignment();
    else if (is({"EDITALIGNMENT", "EDITARALINHAMENTO"}))
        civEditAlignment();
    else if (is({"CREATEPROFILEFROMSURFACE", "PERFILTERRENO"}))
        civSurfaceProfile();
    else if (is({"CREATEPROFILEVIEW", "VISTAPERFIL"}))
        civProfileView(QString());
    else if (is({"CREATEPROFILELAYOUT", "CRIARGREIDE"}))
        civProfileLayout();
    else if (is({"EDITPROFILE", "EDITARPERFIL", "EDITARGREIDE"}))
        civEditProfile();
    else if (is({"EDITPROFILEVIEW", "EDITARVISTAPERFIL"}))
        civEditProfileView();
    else if (is({"CIVILSTYLES", "ESTILOSCIVIL", "ESTILOS"}))
        civStyles(args.trimmed());
    else if (is({"ALIGNMENTPROPERTIES", "PROPRIEDADESALINHAMENTO"}))
        civAlignmentProperties();
    else if (is({"OBJECTSTYLE", "ESTILOOBJETO"}))
        civObjectStyle(QString(), false);
    else if (is({"EDITOBJECTSTYLE", "EDITARESTILOOBJETO"}))
        civObjectStyle(QString(), true);
    else if (is({"CREATESAMPLELINES", "CRIARSAMPLELINES"}))
        civCreateSampleLines();
    else if (is({"EDITSAMPLELINES", "EDITARSAMPLELINES"}))
        civEditSampleLines();
    else if (is({"CREATESECTIONVIEW", "CRIARVISTASECAO"}))
        civCreateSectionViews(false);
    else if (is({"CREATEMULTIPLESECTIONVIEW", "CRIARVISTASSECAO"}))
        civCreateSectionViews(true);
    else if (is({"EDITSECTIONVIEW", "EDITARVISTASECAO"}))
        civEditSectionView();
    else if (is({"CREATEPARCELFROMOBJECTS", "LOTEDEOBJETOS"}))
        civParcelsFromObjects();
    else if (is({"CREATEPARCELBYLAYOUT", "CRIARLOTE"}))
        civParcelByLayout();
    else if (is({"EDITPARCEL", "EDITARLOTE"}))
        civEditParcel();
    else if (is({"ANALYZESURFACE", "ANALISARSUPERFICIE"}))
        civAnalyzeSurface();
    else if (is({"WATERDROP", "GOTADAGUA"}))
        civWaterDrop();
    else if (is({"ADDLABELS", "ADICIONARROTULOS"}))
        civAddLabels();
    else if (is({"ADDTABLES", "ADICIONARTABELAS"}))
        civAddTables();
    else if (is({"INQUIRYTOOL", "CONSULTAR"}))
        civInquiry();
    else if (is({"CREATEFEATURELINES", "CRIARFEATURELINES"}))
        civCreateFeatureLines();
    else if (is({"EDITFEATURELINE", "EDITARFEATURELINE"}))
        civEditFeatureLine();
    else if (is({"GRADINGTOOLS", "TERRAPLENAGEM"}))
        civGradingTools();
    else if (is({"EDITGRADING", "EDITARTERRAPLENAGEM"}))
        civEditGrading();
    else if (is({"SURVEYTOOLS", "TOPOGRAFIA"}))
        civSurveyTools();
    else if (is({"CREATEASSEMBLY", "CRIARSECAOTIPO"}))
        civCreateAssembly();
    else if (is({"EDITASSEMBLY", "EDITARSECAOTIPO"}))
        civEditAssembly();
    else if (is({"SUPERELEVATION", "SUPERELEVACAO"}))
        civSuperelevation();
    else if (is({"CREATECORRIDOR", "CRIARCORREDOR"}))
        civCreateCorridor();
    else if (is({"EDITCORRIDOR", "EDITARCORREDOR"}))
        civEditCorridor();
    else if (is({"CREATEINTERSECTION", "CRIARINTERSECAO"}))
        civCreateIntersection();
    else if (is({"EDITINTERSECTION", "EDITARINTERSECAO"}))
        civEditIntersection();
    else if (is({"CREATENETWORK", "CRIARREDE"}))
        civCreateNetwork();
    else if (is({"EDITNETWORK", "EDITARREDE"}))
        civEditNetwork();
    else if (is({"VOLUMESDASHBOARD", "PAINELVOLUMES"}))
        civVolumesDashboard();
    else if (is({"COMPUTEMATERIALS", "CALCULARMATERIAIS"}))
        civComputeMaterials();
    else if (is({"QUANTITYTAKEOFF", "QUANTITATIVOS"}))
        civQuantityTakeoff();
    else if (is({"DESIGNCHECKS", "VERIFICACOESPROJETO"}))
        civDesignChecks();
    else if (is({"STATIONTRACKER", "RASTREADORESTACAS"}))
        civStationTracker(args);
    else if (is({"EDITLABELS", "EDITARLABELS"}))
        civEditLabels(QString());
    else
        return false;
    return true;
}

// ---------------------------------------------------------------- Pontos COGO

namespace {
// Arquivo do grupo (existente ou novo).
QString groupFile(const std::map<QString, QByteArray>& civil, const QString& group)
{
    for (const auto& [file, xml] : civil) {
        QString g;
        if (landxml::kindOf(xml, &g) == QLatin1String("Points") && g.compare(group, Qt::CaseInsensitive) == 0)
            return file;
    }
    return fileName(QStringLiteral("Points"), group);
}
} // namespace

void MainWindow::civAddPoints(const QString& group, std::vector<CogoPoint> pts, const QString& what)
{
    const auto& civil = m_doc->civilData();
    const QString file = groupFile(civil, group);
    std::vector<CogoPoint> all;
    if (const auto it = civil.find(file); it != civil.end())
        all = pointsOf(it->second);
    all.insert(all.end(), pts.begin(), pts.end());
    applyCivil({{file, pointsXml(group, all)}}, what, false);
}

void MainWindow::civCreatePoints()
{
    // Como o "Point Creation Tools > Manual" do Civil 3D: local, cota e descrição de cada ponto.
    struct State
    {
        int step = 0; // 0 local, 1 cota, 2 descrição, 3 nome do grupo
        WorldPoint at;
        double snapZ = 0, z = 0;
        QString desc, group;
        int added = 0;
    };
    auto st = std::make_shared<State>();
    QSettings settings;
    st->group = settings.value(QStringLiteral("civil/pointGroup"), tr("Survey Points")).toString();
    st->desc = settings.value(QStringLiteral("civil/pointDesc")).toString();
    auto commit = [this, st] {
        CogoPoint p;
        p.number = QString::number(nextPointNumber(m_doc->civilData()));
        p.e = st->at.x;
        p.n = st->at.y;
        p.z = st->z;
        p.desc = st->desc;
        civAddPoints(st->group, {p}, tr("Create Point"));
        ++st->added;
        m_commandLine->print(tr("Point %1: E %2  N %3  Z %4  %5").arg(p.number, QString::number(p.e, 'f', 3), QString::number(p.n, 'f', 3),
                                                                     QString::number(p.z, 'f', 3), p.desc));
        QSettings().setValue(QStringLiteral("civil/pointDesc"), st->desc);
        st->step = 0;
    };
    ToolManager::CivilPick pick;
    pick.prompt = [this, st] {
        switch (st->step) {
        case 1: return tr("Specify point elevation <%1>:").arg(QString::number(st->snapZ, 'f', 3));
        case 2: return tr("Enter point description <%1>:").arg(st->desc.isEmpty() ? QStringLiteral(".") : st->desc);
        case 3: return tr("Point group name <%1>:").arg(st->group);
        default: return tr("Specify location (E,N or E,N,Z) or [Group] (group \"%1\", Enter = finish):").arg(st->group);
        }
    };
    pick.valueStep = [st] { return st->step != 0; };
    pick.point = [st](const WorldPoint& p, double z) {
        st->at = p;
        st->snapZ = z;
        st->step = 1;
    };
    pick.text = [this, st, commit](const QString& t) {
        const QString u = t.trimmed().toUpper();
        if (st->step == 0) {
            if (u == QLatin1String("G") || u == QLatin1String("GROUP") || u == QLatin1String("GRUPO")) {
                st->step = 3;
                return true;
            }
            // E,N,Z digitado: já tem a cota.
            const QStringList parts = t.split(QRegularExpression(QStringLiteral("[,;\\s]+")), Qt::SkipEmptyParts);
            double x = 0, y = 0, z = 0;
            if (parts.size() == 3 && parseNumber(parts[0], x) && parseNumber(parts[1], y) && parseNumber(parts[2], z)) {
                st->at = {x, y};
                st->z = z;
                st->step = 2;
                return true;
            }
            return false; // E,N: vira clique
        }
        if (st->step == 1) {
            double z = 0;
            if (!parseNumber(t, z))
                return false;
            st->z = z;
            st->step = 2;
            return true;
        }
        if (st->step == 2) {
            st->desc = t.trimmed() == QLatin1String(".") ? QString() : t.trimmed();
            commit();
            return true;
        }
        if (st->step == 3 && !t.trimmed().isEmpty()) {
            st->group = t.trimmed();
            QSettings().setValue(QStringLiteral("civil/pointGroup"), st->group);
            st->step = 0;
            return true;
        }
        return false;
    };
    pick.enter = [this, st, commit] {
        if (st->step == 1) {
            st->z = st->snapZ;
            st->step = 2;
        } else if (st->step == 2) {
            commit();
        } else if (st->step == 3) {
            st->step = 0;
        } else {
            m_tools->endCivilPick();
            m_commandLine->print(tr("%n point(s) created.", nullptr, st->added));
        }
    };
    pick.preview = [st](const WorldPoint& cursor, std::vector<EntityPtr>& out) {
        const WorldPoint p = st->step == 0 ? cursor : st->at;
        for (int k = 0; k < 2; ++k) {
            const double s = k ? -0.35 : 0.35;
            out.push_back(std::make_shared<LineEntity>(WorldPoint{p.x - 0.35, p.y - s}, WorldPoint{p.x + 0.35, p.y + s}));
        }
    };
    showDrawing();
    m_tools->startCivilPick(std::move(pick));
}

void MainWindow::civImportPoints(QString path)
{
    path = path.trimmed();
    if (path.size() >= 2 && path.startsWith(QLatin1Char('"')) && path.endsWith(QLatin1Char('"')))
        path = path.mid(1, path.size() - 2);
    QSettings settings;
    if (path.isEmpty()) {
        path = QFileDialog::getOpenFileName(this, tr("Import Points"), settings.value(QStringLiteral("civil/pointsFolder")).toString(),
                                            tr("Point files (*.txt *.csv *.prn *.xyz *.pnt);;All files (*)"));
        if (path.isEmpty())
            return;
    }
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        m_commandLine->print(tr("Could not open %1.").arg(QDir::toNativeSeparators(path)));
        return;
    }
    settings.setValue(QStringLiteral("civil/pointsFolder"), QFileInfo(path).absolutePath());
    const QByteArray raw = f.readAll();
    QStringDecoder utf8(QStringDecoder::Utf8);
    QString text = utf8.decode(raw);
    if (utf8.hasError())
        text = QString::fromLatin1(raw); // arquivo do Windows (ANSI)

    QDialog dlg(this);
    dlg.setWindowTitle(tr("Import Points"));
    auto* lay = new QVBoxLayout(&dlg);
    auto* form = new QFormLayout;
    auto* fileLabel = new QLabel(QDir::toNativeSeparators(path), &dlg);
    fileLabel->setWordWrap(true);
    form->addRow(tr("File:"), fileLabel);
    auto* format = new QComboBox(&dlg);
    const QString guess = guessPointFormat(text);
    for (const PointFormat& pf : pointFormats())
        format->addItem(pf.name + QStringLiteral(" (") + tr("auto-detected delimiter") + QLatin1Char(')'), pf.fields);
    format->setCurrentIndex(std::max(0, format->findData(guess)));
    form->addRow(tr("Point file format:"), format);
    auto* group = new QComboBox(&dlg);
    group->setEditable(true);
    for (const auto& [file, name] : civItemList(QStringLiteral("Points")))
        group->addItem(name);
    group->setCurrentText(QFileInfo(path).completeBaseName());
    form->addRow(tr("Add points to point group:"), group);
    auto* renumber = new QCheckBox(tr("Renumber points whose number already exists"), &dlg);
    renumber->setChecked(true);
    form->addRow(QString(), renumber);
    lay->addLayout(form);
    auto* table = new QTableWidget(&dlg);
    table->setColumnCount(5);
    table->setHorizontalHeaderLabels({tr("Number"), tr("Easting"), tr("Northing"), tr("Elevation"), tr("Description")});
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setMinimumSize(620, 220);
    lay->addWidget(table);
    auto* status = new QLabel(&dlg);
    lay->addWidget(status);
    lay->addWidget(okCancel(&dlg));
    std::vector<CogoPoint> pts;
    auto refresh = [&] {
        int skipped = 0;
        pts = parsePoints(text, format->currentData().toString(), &skipped);
        const int rows = int(std::min<size_t>(pts.size(), 200));
        table->setRowCount(rows);
        for (int r = 0; r < rows; ++r) {
            const CogoPoint& p = pts[size_t(r)];
            const QStringList cells = {p.number, QString::number(p.e, 'f', 3), QString::number(p.n, 'f', 3), QString::number(p.z, 'f', 3), p.desc};
            for (int c = 0; c < 5; ++c)
                table->setItem(r, c, new QTableWidgetItem(cells[c]));
        }
        status->setText(tr("%n point(s) read", nullptr, int(pts.size())) + (skipped ? tr(", %n line(s) skipped", nullptr, skipped) : QString()));
    };
    connect(format, &QComboBox::currentIndexChanged, &dlg, refresh);
    refresh();
    if (dlg.exec() != QDialog::Accepted || pts.empty())
        return;
    const QString groupName = group->currentText().trimmed().isEmpty() ? tr("Survey Points") : group->currentText().trimmed();
    // Números repetidos: o próximo número livre (como o Civil 3D faz com "Renumber").
    int renumbered = 0;
    if (renumber->isChecked()) {
        std::set<QString> used;
        for (const auto& [g, p] : allPoints(m_doc->civilData()))
            used.insert(p.number);
        int next = nextPointNumber(m_doc->civilData());
        for (CogoPoint& p : pts) {
            bool ok = false;
            const int n = p.number.toInt(&ok);
            if (ok)
                next = std::max(next, n + 1);
        }
        for (CogoPoint& p : pts) {
            if (p.number.isEmpty() || used.count(p.number)) {
                p.number = QString::number(next++);
                ++renumbered;
            }
            used.insert(p.number);
        }
    }
    QApplication::setOverrideCursor(Qt::WaitCursor);
    civAddPoints(groupName, pts, tr("Import Points"));
    QApplication::restoreOverrideCursor();
    Box box;
    for (const CogoPoint& p : pts)
        box.add(WorldPoint{p.e, p.n});
    if (box.minX <= box.maxX)
        m_view->zoomToBox(box);
    m_commandLine->print(tr("%1 point(s) imported to the group \"%2\" from %3.").arg(pts.size()).arg(groupName, QFileInfo(path).fileName())
                         + (renumbered ? tr(" %n point(s) renumbered.", nullptr, renumbered) : QString()));
}

void MainWindow::civCreatePointGroup()
{
    // Os pontos selecionados no desenho (ou os da descrição) passam para o grupo novo.
    std::set<QString> selected;
    for (quint64 id : m_doc->selection())
        if (const EntityPtr e = m_doc->entity(id); e && e->type() == EntityType::Civil
                                                   && static_cast<const CivilEntity&>(*e).kind == CivilEntity::Kind::Point)
            selected.insert(static_cast<const CivilEntity&>(*e).name);
    QStringList taken;
    for (const auto& [f, n] : civItemList(QStringLiteral("Points")))
        taken << n;
    QDialog dlg(this);
    dlg.setWindowTitle(tr("Create Point Group"));
    auto* form = new QFormLayout(&dlg);
    auto* name = new QLineEdit(uniqueName(tr("Point Group"), taken), &dlg);
    form->addRow(tr("Name:"), name);
    auto* filter = new QLineEdit(&dlg);
    filter->setPlaceholderText(tr("e.g. BORDO* or EIXO,CERCA"));
    form->addRow(tr("Raw description matching:"), filter);
    auto* note = new QLabel(selected.empty() ? tr("No points selected: the points whose description matches go to the new group.")
                                             : tr("%n selected point(s) go to the new group (plus the ones whose description matches).", nullptr,
                                                  int(selected.size())),
                            &dlg);
    note->setWordWrap(true);
    form->addRow(note);
    form->addRow(okCancel(&dlg));
    if (dlg.exec() != QDialog::Accepted || name->text().trimmed().isEmpty())
        return;
    const QString group = name->text().trimmed();
    const QStringList patterns = filter->text().split(QLatin1Char(','), Qt::SkipEmptyParts);
    std::map<QString, QByteArray> changes;
    std::vector<CogoPoint> moved;
    const QString target = groupFile(m_doc->civilData(), group);
    for (const auto& [file, xml] : m_doc->civilData()) {
        QString g;
        if (landxml::kindOf(xml, &g) != QLatin1String("Points"))
            continue;
        std::vector<CogoPoint> keep;
        for (const CogoPoint& p : pointsOf(xml)) {
            bool take = selected.count(p.number) > 0;
            for (const QString& pat : patterns)
                take = take || wildcard(pat.trimmed(), p.desc);
            (take && file != target ? moved : keep).push_back(p);
        }
        if (file == target)
            moved.insert(moved.begin(), keep.begin(), keep.end());
        else if (keep.size() != pointsOf(xml).size())
            changes[file] = pointsXml(g, keep);
    }
    changes[target] = pointsXml(group, moved);
    applyCivil(changes, tr("Create Point Group"), false);
    m_commandLine->print(tr("Point group \"%1\" created with %n point(s).", nullptr, int(moved.size())).arg(group));
}

void MainWindow::civEditPoints()
{
    // Tabela de todos os pontos (como o Point Editor): número, coordenadas, cota, descrição e grupo.
    std::set<QString> selected;
    for (quint64 id : m_doc->selection())
        if (const EntityPtr e = m_doc->entity(id); e && e->type() == EntityType::Civil
                                                   && static_cast<const CivilEntity&>(*e).kind == CivilEntity::Kind::Point)
            selected.insert(static_cast<const CivilEntity&>(*e).name);
    const auto points = allPoints(m_doc->civilData());
    if (points.empty()) {
        m_commandLine->print(tr("EDITPOINTS: the drawing has no COGO points. Use CREATEPOINTS or IMPORTPOINTS."));
        return;
    }
    QDialog dlg(this);
    dlg.setWindowTitle(tr("Edit Points"));
    auto* lay = new QVBoxLayout(&dlg);
    auto* top = new QHBoxLayout;
    auto* groupFilter = new QComboBox(&dlg);
    groupFilter->addItem(tr("All points"), QString());
    if (!selected.empty())
        groupFilter->addItem(tr("Selected points"), QStringLiteral("\x01sel"));
    for (const auto& [f, n] : civItemList(QStringLiteral("Points")))
        groupFilter->addItem(n, n);
    if (!selected.empty())
        groupFilter->setCurrentIndex(1);
    top->addWidget(new QLabel(tr("Show:"), &dlg));
    top->addWidget(groupFilter, 1);
    auto* remove = new QPushButton(tr("Delete Selected Rows"), &dlg);
    top->addWidget(remove);
    lay->addLayout(top);
    auto* table = new QTableWidget(int(points.size()), 6, &dlg);
    table->setHorizontalHeaderLabels({tr("Number"), tr("Easting"), tr("Northing"), tr("Elevation"), tr("Raw Description"), tr("Point Group")});
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    table->setMinimumSize(760, 380);
    for (int r = 0; r < int(points.size()); ++r) {
        const auto& [g, p] = points[size_t(r)];
        const QStringList cells = {p.number, QString::number(p.e, 'f', 4), QString::number(p.n, 'f', 4), QString::number(p.z, 'f', 4), p.desc, g};
        for (int c = 0; c < 6; ++c)
            table->setItem(r, c, new QTableWidgetItem(cells[c]));
    }
    auto applyFilter = [&] {
        const QString f = groupFilter->currentData().toString();
        for (int r = 0; r < table->rowCount(); ++r) {
            const bool show = f.isEmpty() || (f == QLatin1String("\x01sel") ? selected.count(table->item(r, 0)->text()) > 0
                                                                              : table->item(r, 5)->text() == f);
            table->setRowHidden(r, !show);
        }
    };
    connect(groupFilter, &QComboBox::currentIndexChanged, &dlg, applyFilter);
    applyFilter();
    connect(remove, &QPushButton::clicked, &dlg, [&] {
        std::set<int> rows;
        for (const QModelIndex& i : table->selectionModel()->selectedIndexes())
            rows.insert(i.row());
        for (auto it = rows.rbegin(); it != rows.rend(); ++it)
            table->removeRow(*it);
    });
    auto* note = new QLabel(tr("Type a new group name in Point Group to move a point. Numbers use a dot as the decimal separator."), &dlg);
    note->setWordWrap(true);
    lay->addWidget(note);
    lay->addWidget(okCancel(&dlg));
    if (dlg.exec() != QDialog::Accepted)
        return;
    std::map<QString, std::vector<CogoPoint>> byGroup;
    int bad = 0;
    for (int r = 0; r < table->rowCount(); ++r) {
        CogoPoint p;
        p.number = table->item(r, 0)->text().trimmed();
        const bool ok = parseNumber(table->item(r, 1)->text(), p.e) && parseNumber(table->item(r, 2)->text(), p.n)
                        && parseNumber(table->item(r, 3)->text(), p.z) && !p.number.isEmpty();
        if (!ok) {
            ++bad;
            continue;
        }
        p.desc = table->item(r, 4)->text().trimmed();
        QString g = table->item(r, 5)->text().trimmed();
        byGroup[g.isEmpty() ? tr("Survey Points") : g].push_back(p);
    }
    if (bad && QMessageBox::question(this, tr("Edit Points"), tr("%n row(s) have invalid numbers and will be left out. Continue?", nullptr, bad))
                   != QMessageBox::Yes)
        return;
    std::map<QString, QByteArray> changes;
    for (const auto& [file, name] : civItemList(QStringLiteral("Points")))
        changes[file] = QByteArray(); // grupos que ficarem vazios saem
    for (const auto& [g, pts] : byGroup)
        changes[groupFile(m_doc->civilData(), g)] = pointsXml(g, pts);
    // Só o que mudou.
    for (auto it = changes.begin(); it != changes.end();) {
        const auto old = m_doc->civilData().find(it->first);
        if (old != m_doc->civilData().end() && old->second == it->second)
            it = changes.erase(it);
        else
            ++it;
    }
    if (!changes.empty())
        if (!applyCivil(changes, tr("Edit Points"), false))
            return;
    m_commandLine->print(tr("Points updated."));
}

void MainWindow::civEditPointGroups()
{
    const auto groups = civItemList(QStringLiteral("Points"));
    if (groups.empty()) {
        m_commandLine->print(tr("EDITPOINTGROUP: the drawing has no point groups."));
        return;
    }
    QDialog dlg(this);
    dlg.setWindowTitle(tr("Point Groups"));
    auto* lay = new QHBoxLayout(&dlg);
    auto* list = new QListWidget(&dlg);
    list->setMinimumSize(320, 240);
    for (const auto& [file, name] : groups) {
        auto* item = new QListWidgetItem(tr("%1  (%n point(s))", nullptr, int(pointsOf(m_doc->civilData().at(file)).size())).arg(name), list);
        item->setData(Qt::UserRole, file);
        item->setData(Qt::UserRole + 1, name);
    }
    list->setCurrentRow(0);
    lay->addWidget(list);
    auto* buttons = new QVBoxLayout;
    auto* rename = new QPushButton(tr("Rename..."), &dlg);
    auto* del = new QPushButton(tr("Delete Group and Points"), &dlg);
    auto* edit = new QPushButton(tr("Edit Points..."), &dlg);
    auto* close = new QPushButton(tr("Close"), &dlg);
    for (QPushButton* b : {rename, del, edit})
        buttons->addWidget(b);
    buttons->addStretch();
    buttons->addWidget(close);
    lay->addLayout(buttons);
    connect(close, &QPushButton::clicked, &dlg, &QDialog::accept);
    connect(rename, &QPushButton::clicked, &dlg, [&] {
        QListWidgetItem* it = list->currentItem();
        if (!it)
            return;
        const QString file = it->data(Qt::UserRole).toString(), old = it->data(Qt::UserRole + 1).toString();
        bool ok = false;
        const QString nn = QInputDialog::getText(&dlg, tr("Rename Point Group"), tr("Name:"), QLineEdit::Normal, old, &ok).trimmed();
        if (!ok || nn.isEmpty() || nn == old)
            return;
        const QString newFile = fileName(QStringLiteral("Points"), nn);
        if (m_doc->civilData().count(newFile)) {
            QMessageBox::warning(&dlg, tr("Rename Point Group"), tr("There is already a group with this name."));
            return;
        }
        applyCivil({{file, QByteArray()},
                    {newFile, civilstyle::carry(m_doc->civilData().at(file), pointsXml(nn, pointsOf(m_doc->civilData().at(file))))}},
                   tr("Rename Point Group"), false);
        it->setData(Qt::UserRole, newFile);
        it->setData(Qt::UserRole + 1, nn);
        it->setText(nn);
    });
    connect(del, &QPushButton::clicked, &dlg, [&] {
        QListWidgetItem* it = list->currentItem();
        if (!it || QMessageBox::question(&dlg, tr("Delete Point Group"), tr("Delete the group \"%1\" and its points?").arg(it->data(Qt::UserRole + 1).toString()))
                       != QMessageBox::Yes)
            return;
        applyCivil({{it->data(Qt::UserRole).toString(), QByteArray()}}, tr("Delete Point Group"), false);
        delete it;
    });
    connect(edit, &QPushButton::clicked, &dlg, [&] {
        dlg.accept();
        QTimer::singleShot(0, this, [this] { civEditPoints(); });
    });
    dlg.exec();
}

// ---------------------------------------------------------------- Superfícies

namespace {
// Pontos com cota dos objetos selecionados (pontos, linhas, polilinhas 3D, pontos COGO).
void collectObjectPoints(const Entity& e, std::vector<P3>& out)
{
    switch (e.type()) {
    case EntityType::Point: {
        const auto& p = static_cast<const PointEntity&>(e);
        out.push_back({p.position.x, p.position.y, p.elevation});
        break;
    }
    case EntityType::Line: {
        const auto& l = static_cast<const LineEntity&>(e);
        out.push_back({l.start.x, l.start.y, l.elevation});
        out.push_back({l.end.x, l.end.y, l.endZ});
        break;
    }
    case EntityType::Polyline: {
        const auto& pl = static_cast<const PolylineEntity&>(e);
        for (size_t i = 0; i < pl.points.size(); ++i)
            out.push_back({pl.points[i].x, pl.points[i].y, pl.vertexZ(i)});
        break;
    }
    case EntityType::Civil: {
        const auto& c = static_cast<const CivilEntity&>(e);
        if (c.kind == CivilEntity::Kind::Point)
            for (const EntityPtr& part : c.items)
                if (part->type() == EntityType::Point)
                    collectObjectPoints(*part, out);
        break;
    }
    default: break;
    }
}
} // namespace

void MainWindow::civCreateSurface(bool fromPoints)
{
    const auto groups = civItemList(QStringLiteral("Points"));
    std::vector<P3> objectPts;
    for (quint64 id : m_doc->selection())
        if (const EntityPtr e = m_doc->entity(id))
            collectObjectPoints(*e, objectPts);
    if (groups.empty() && objectPts.size() < 3) {
        m_commandLine->print(tr("CREATESURFACE: there are no COGO points. Import or create points, or select 3D polylines, lines or points "
                                "with elevation, and run the command again."));
        return;
    }
    QStringList taken;
    for (const auto& [f, n] : civItemList(QStringLiteral("Surface")))
        taken << n;
    QDialog dlg(this);
    dlg.setWindowTitle(tr("Create Surface"));
    auto* lay = new QVBoxLayout(&dlg);
    auto* form = new QFormLayout;
    auto* name = new QLineEdit(uniqueName(tr("Surface"), taken), &dlg);
    form->addRow(tr("Name:"), name);
    auto* desc = new QLineEdit(&dlg);
    form->addRow(tr("Description:"), desc);
    auto* maxEdge = spin(&dlg, 0, 1e6, 2, QSettings().value(QStringLiteral("civil/maxEdge"), 0.0).toDouble(), QStringLiteral(" m"));
    maxEdge->setSpecialValueText(tr("No limit"));
    form->addRow(tr("Maximum triangle side:"), maxEdge);
    auto* minor = spin(&dlg, 0, 1000, 2, 0, QStringLiteral(" m"));
    minor->setSpecialValueText(tr("Automatic"));
    auto* major = spin(&dlg, 0, 10000, 2, 0, QStringLiteral(" m"));
    major->setSpecialValueText(tr("5 x minor"));
    form->addRow(tr("Minor contour interval:"), minor);
    form->addRow(tr("Major contour interval:"), major);
    lay->addLayout(form);
    auto* box = new QGroupBox(tr("Definition: point groups"), &dlg);
    auto* boxLay = new QVBoxLayout(box);
    std::vector<std::pair<QCheckBox*, QString>> checks;
    for (const auto& [file, n] : groups) {
        auto* cb = new QCheckBox(tr("%1  (%n point(s))", nullptr, int(pointsOf(m_doc->civilData().at(file)).size())).arg(n), box);
        cb->setChecked(fromPoints || groups.size() == 1 || objectPts.empty());
        boxLay->addWidget(cb);
        checks.push_back({cb, file});
    }
    auto* useObjects = new QCheckBox(tr("Selected drawing objects: %n vertex(es) with elevation", nullptr, int(objectPts.size())), box);
    useObjects->setChecked(!objectPts.empty());
    useObjects->setEnabled(!objectPts.empty());
    boxLay->addWidget(useObjects);
    lay->addWidget(box);
    lay->addWidget(okCancel(&dlg));
    if (dlg.exec() != QDialog::Accepted)
        return;
    std::vector<P3> pts;
    for (const auto& [cb, file] : checks)
        if (cb->isChecked())
            for (const CogoPoint& p : pointsOf(m_doc->civilData().at(file)))
                pts.push_back({p.e, p.n, p.z});
    if (useObjects->isChecked())
        pts.insert(pts.end(), objectPts.begin(), objectPts.end());
    if (pts.size() < 3) {
        m_commandLine->print(tr("CREATESURFACE: at least 3 points are needed."));
        return;
    }
    QSettings().setValue(QStringLiteral("civil/maxEdge"), maxEdge->value());
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const QString surfName = name->text().trimmed().isEmpty() ? uniqueName(tr("Surface"), taken) : name->text().trimmed();
    Mesh m = buildSurface(surfName, pts, maxEdge->value());
    m.desc = desc->text().trimmed();
    m.minorInterval = minor->value();
    m.majorInterval = major->value();
    QApplication::restoreOverrideCursor();
    if (m.tris.empty()) {
        m_commandLine->print(tr("CREATESURFACE: no triangles (points in a line, or the maximum side is too small)."));
        return;
    }
    QApplication::setOverrideCursor(Qt::WaitCursor);
    applyCivil({{fileName(QStringLiteral("Surface"), surfName), surfaceXml(m)}}, tr("Create Surface"), true);
    QApplication::restoreOverrideCursor();
    m_commandLine->print(tr("Surface \"%1\" created: %2 points, %3 triangles.").arg(surfName).arg(pts.size()).arg(m.tris.size()));
}

void MainWindow::civEditSurface()
{
    const auto surfaces = civItemList(QStringLiteral("Surface"));
    if (surfaces.empty()) {
        m_commandLine->print(tr("EDITSURFACE: the drawing has no surfaces. Use CREATESURFACE."));
        return;
    }
    QDialog dlg(this);
    dlg.setWindowTitle(tr("Surface Properties"));
    auto* lay = new QVBoxLayout(&dlg);
    auto* form = new QFormLayout;
    auto* which = new QComboBox(&dlg);
    for (const auto& [file, n] : surfaces)
        which->addItem(n, file);
    which->setCurrentIndex(std::max(0, which->findData(selectedCivilFile(QStringLiteral("Surface")))));
    form->addRow(tr("Surface:"), which);
    auto* name = new QLineEdit(&dlg);
    form->addRow(tr("Name:"), name);
    auto* desc = new QLineEdit(&dlg);
    form->addRow(tr("Description:"), desc);
    auto* maxEdge = spin(&dlg, 0, 1e6, 2, 0, QStringLiteral(" m"));
    maxEdge->setSpecialValueText(tr("No limit"));
    form->addRow(tr("Maximum triangle side:"), maxEdge);
    auto* minor = spin(&dlg, 0, 1000, 2, 0, QStringLiteral(" m"));
    minor->setSpecialValueText(tr("Automatic"));
    auto* major = spin(&dlg, 0, 10000, 2, 0, QStringLiteral(" m"));
    major->setSpecialValueText(tr("5 x minor"));
    form->addRow(tr("Minor contour interval:"), minor);
    form->addRow(tr("Major contour interval:"), major);
    auto* stats = new QLabel(&dlg);
    form->addRow(tr("Statistics:"), stats);
    lay->addLayout(form);
    auto* add = new QGroupBox(tr("Add points from groups"), &dlg);
    auto* addLay = new QVBoxLayout(add);
    std::vector<std::pair<QCheckBox*, QString>> checks;
    for (const auto& [file, n] : civItemList(QStringLiteral("Points"))) {
        auto* cb = new QCheckBox(n, add);
        addLay->addWidget(cb);
        checks.push_back({cb, file});
    }
    if (checks.empty())
        addLay->addWidget(new QLabel(tr("No point groups in the drawing."), add));
    lay->addWidget(add);
    auto* removeWindow = new QCheckBox(tr("Then remove the points inside a window that I pick"), &dlg);
    lay->addWidget(removeWindow);
    lay->addWidget(okCancel(&dlg));
    Mesh mesh;
    auto load = [&] {
        surfaceOf(m_doc->civilData().at(which->currentData().toString()), mesh);
        name->setText(mesh.name);
        desc->setText(mesh.desc);
        maxEdge->setValue(mesh.maxEdge);
        minor->setValue(mesh.minorInterval);
        major->setValue(mesh.majorInterval);
        stats->setText(tr("%1 points, %2 triangles").arg(mesh.pts.size()).arg(mesh.tris.size()));
    };
    connect(which, &QComboBox::currentIndexChanged, &dlg, load);
    load();
    if (dlg.exec() != QDialog::Accepted)
        return;
    const QString oldFile = which->currentData().toString();
    mesh.name = name->text().trimmed().isEmpty() ? mesh.name : name->text().trimmed();
    mesh.desc = desc->text().trimmed();
    mesh.minorInterval = minor->value();
    mesh.majorInterval = major->value();
    std::vector<P3> pts = mesh.pts;
    for (const auto& [cb, file] : checks)
        if (cb->isChecked())
            for (const CogoPoint& p : pointsOf(m_doc->civilData().at(file)))
                pts.push_back({p.e, p.n, p.z});
    const bool rebuild = pts.size() != mesh.pts.size() || maxEdge->value() != mesh.maxEdge;
    auto save = [this, oldFile](Mesh m, const std::vector<P3>& points, double edge, bool retriangulate) {
        if (retriangulate) {
            const Mesh fresh = buildSurface(m.name, points, edge);
            m.pts = fresh.pts;
            m.tris = fresh.tris;
            m.maxEdge = edge;
        }
        if (m.tris.empty()) {
            m_commandLine->print(tr("EDITSURFACE: the surface would have no triangles; not changed."));
            return;
        }
        std::map<QString, QByteArray> changes;
        const QString newFile = fileName(QStringLiteral("Surface"), m.name);
        if (newFile != oldFile)
            changes[oldFile] = QByteArray();
        changes[newFile] = civilstyle::carry(m_doc->civilData().at(oldFile), surfaceXml(m));
        QApplication::setOverrideCursor(Qt::WaitCursor);
        const bool done = applyCivil(changes, tr("Edit Surface"), false);
        QApplication::restoreOverrideCursor();
        if (!done)
            return;
        m_commandLine->print(tr("Surface \"%1\": %2 points, %3 triangles.").arg(m.name).arg(m.pts.size()).arg(m.tris.size()));
    };
    if (!removeWindow->isChecked()) {
        save(mesh, pts, maxEdge->value(), rebuild);
        return;
    }
    const double edge = maxEdge->value();
    m_commandLine->print(tr("Pick two corners of the window: the surface points inside it are removed."));
    showDrawing();
    m_tools->startPickWindow([save, mesh, pts, edge](const WorldPoint& a, const WorldPoint& b) {
        const Box w = Box::fromCorners(a, b);
        std::vector<P3> keep;
        for (const P3& p : pts)
            if (p.x < w.minX || p.x > w.maxX || p.y < w.minY || p.y > w.maxY)
                keep.push_back(p);
        save(mesh, keep, edge, true);
    });
}

// ---------------------------------------------------------------- Alinhamentos

namespace {
struct AlignmentForm
{
    QLineEdit* name;
    QLineEdit* desc;
    QDoubleSpinBox* sta;
};
AlignmentForm alignmentFields(QDialog* dlg, QFormLayout* form, const QString& name, double staStart)
{
    AlignmentForm f;
    f.name = new QLineEdit(name, dlg);
    form->addRow(MainWindow::tr("Name:"), f.name);
    f.desc = new QLineEdit(dlg);
    form->addRow(MainWindow::tr("Description:"), f.desc);
    f.sta = spin(dlg, -1e7, 1e7, 3, staStart, QStringLiteral(" m"));
    form->addRow(MainWindow::tr("Start station:"), f.sta);
    return f;
}
} // namespace

QStringList MainWindow::civNameList(const QString& kind) const
{
    QStringList out;
    for (const auto& [f, n] : civItemList(kind))
        out << n;
    return out;
}

void MainWindow::civAlignmentLayout()
{
    QDialog dlg(this);
    dlg.setWindowTitle(tr("Create Alignment - Layout"));
    auto* form = new QFormLayout(&dlg);
    const AlignmentForm f = alignmentFields(&dlg, form, uniqueName(tr("Alignment"), civNameList(QStringLiteral("Alignment"))), 0);
    auto* radius = spin(&dlg, 0, 1e6, 3, QSettings().value(QStringLiteral("civil/curveRadius"), 200.0).toDouble(), QStringLiteral(" m"));
    radius->setSpecialValueText(tr("No curve"));
    form->addRow(tr("Default curve radius:"), radius);
    auto* note = new QLabel(tr("Click the PIs (tangent intersections). Each PI gets a circular curve with the current radius; type R to change "
                               "the radius, U to undo the last PI, Enter to finish."),
                            &dlg);
    note->setWordWrap(true);
    form->addRow(note);
    form->addRow(okCancel(&dlg));
    if (dlg.exec() != QDialog::Accepted)
        return;
    QSettings().setValue(QStringLiteral("civil/curveRadius"), radius->value());
    struct State
    {
        Alignment a;
        std::vector<WorldPoint> pis;
        std::vector<double> radii;
        double radius = 0;
        bool askRadius = false;
    };
    auto st = std::make_shared<State>();
    st->a.name = f.name->text().trimmed().isEmpty() ? uniqueName(tr("Alignment"), civNameList(QStringLiteral("Alignment"))) : f.name->text().trimmed();
    st->a.desc = f.desc->text().trimmed();
    st->a.staStart = f.sta->value();
    st->radius = radius->value();
    ToolManager::CivilPick pick;
    pick.prompt = [st] {
        if (st->askRadius)
            return tr("Curve radius <%1> (0 = no curve):").arg(QString::number(st->radius, 'f', 3));
        if (st->pis.empty())
            return tr("Specify start point:");
        return tr("Specify next PI or [Radius/Undo] (radius %1, Enter = finish):").arg(QString::number(st->radius, 'f', 3));
    };
    pick.valueStep = [st] { return st->askRadius; };
    pick.point = [st](const WorldPoint& p, double) {
        st->pis.push_back(p);
        st->radii.push_back(st->radius);
    };
    pick.text = [st](const QString& t) {
        const QString u = t.trimmed().toUpper();
        if (st->askRadius) {
            double r = 0;
            if (!parseNumber(t, r) || r < 0)
                return false;
            st->radius = r;
            st->askRadius = false;
            QSettings().setValue(QStringLiteral("civil/curveRadius"), r);
            return true;
        }
        if (u == QLatin1String("R") || u == QLatin1String("RADIUS") || u == QLatin1String("RAIO")) {
            st->askRadius = true;
            return true;
        }
        if (u == QLatin1String("U") || u == QLatin1String("UNDO") || u == QLatin1String("D") || u == QLatin1String("DESFAZER")) {
            if (!st->pis.empty()) {
                st->pis.pop_back();
                st->radii.pop_back();
            }
            return true;
        }
        return false;
    };
    pick.enter = [this, st] {
        if (st->askRadius) {
            st->askRadius = false;
            return;
        }
        m_tools->endCivilPick();
        if (st->pis.size() < 2) {
            m_commandLine->print(tr("Alignment not created: at least 2 points are needed."));
            return;
        }
        QStringList warnings;
        st->a.elems = fromPIs(st->pis, st->radii, &warnings);
        for (const QString& w : warnings)
            m_commandLine->print(tr("Curve reduced to fit between the tangents: %1").arg(w));
        applyCivil({{fileName(QStringLiteral("Alignment"), st->a.name), alignmentXml(st->a)}}, tr("Create Alignment"), false);
        m_commandLine->print(tr("Alignment \"%1\" created: length %2 m, %3 to %4.")
                                 .arg(st->a.name, QString::number(st->a.length(), 'f', 3), stationText(st->a.staStart),
                                      stationText(st->a.staStart + st->a.length())));
    };
    pick.preview = [st](const WorldPoint& cursor, std::vector<EntityPtr>& out) {
        if (st->pis.empty() || st->askRadius)
            return;
        std::vector<WorldPoint> pis = st->pis;
        std::vector<double> radii = st->radii;
        pis.push_back(cursor);
        radii.push_back(st->radius);
        out.push_back(elementsPolyline(fromPIs(pis, radii)));
        auto tangents = std::make_shared<PolylineEntity>(pis, false); // linhas dos PIs
        tangents->props.color = Color::fromIndex(8);
        out.push_back(tangents);
    };
    showDrawing();
    m_tools->startCivilPick(std::move(pick));
}

void MainWindow::civAlignmentFromObject()
{
    auto create = [this](quint64 id) {
        const EntityPtr e = m_doc->entity(id);
        if (!e)
            return;
        std::vector<Element> elems;
        if (e->type() == EntityType::Polyline) {
            const auto& pl = static_cast<const PolylineEntity&>(*e);
            std::vector<WorldPoint> pts = pl.points;
            std::vector<double> bulges = pl.bulges;
            if (pl.closed && pts.size() > 2) {
                bulges.resize(pts.size(), 0.0);
                pts.push_back(pts.front());
            }
            elems = fromPolyline(pts, bulges);
        } else if (e->type() == EntityType::Line) {
            const auto& l = static_cast<const LineEntity&>(*e);
            elems = fromPolyline({l.start, l.end}, {});
        } else if (e->type() == EntityType::Arc) {
            const auto& a = static_cast<const ArcEntity&>(*e);
            const WorldPoint s = a.pointAt(a.startAngle), en = a.pointAt(a.startAngle + a.sweep);
            elems = fromPolyline({s, en}, {std::tan(a.sweep / 4)});
        }
        if (elems.empty()) {
            m_commandLine->print(tr("Select a line, arc or polyline."));
            return;
        }
        QDialog dlg(this);
        dlg.setWindowTitle(tr("Create Alignment from Objects"));
        auto* form = new QFormLayout(&dlg);
        const AlignmentForm f = alignmentFields(&dlg, form, uniqueName(tr("Alignment"), civNameList(QStringLiteral("Alignment"))), 0);
        auto* reverse = new QCheckBox(tr("Reverse direction"), &dlg);
        form->addRow(QString(), reverse);
        auto* erase = new QCheckBox(tr("Erase the source object"), &dlg);
        form->addRow(QString(), erase);
        form->addRow(okCancel(&dlg));
        if (dlg.exec() != QDialog::Accepted)
            return;
        if (reverse->isChecked()) {
            std::reverse(elems.begin(), elems.end());
            for (Element& x : elems) {
                std::swap(x.s, x.e);
                x.cw = !x.cw;
            }
        }
        Alignment a;
        a.name = f.name->text().trimmed().isEmpty() ? uniqueName(tr("Alignment"), civNameList(QStringLiteral("Alignment"))) : f.name->text().trimmed();
        a.desc = f.desc->text().trimmed();
        a.staStart = f.sta->value();
        a.elems = elems;
        m_doc->beginUndoGroup();
        if (erase->isChecked())
            m_doc->modifyEntities({{id, nullptr}}, {}, tr("Create Alignment"));
        applyCivil({{fileName(QStringLiteral("Alignment"), a.name), alignmentXml(a)}}, tr("Create Alignment"), false);
        m_doc->endUndoGroup();
        m_commandLine->print(tr("Alignment \"%1\" created: length %2 m.").arg(a.name, QString::number(a.length(), 'f', 3)));
    };
    for (quint64 id : m_doc->selection())
        if (const EntityPtr e = m_doc->entity(id);
            e && (e->type() == EntityType::Polyline || e->type() == EntityType::Line || e->type() == EntityType::Arc)) {
            create(id);
            return;
        }
    showDrawing();
    m_tools->startPickObject(tr("Select a line, arc or polyline for the alignment:"), create);
}

void MainWindow::civOffsetAlignment()
{
    const auto aligns = civItemList(QStringLiteral("Alignment"));
    if (aligns.empty()) {
        m_commandLine->print(tr("CREATEOFFSETALIGNMENT: the drawing has no alignments."));
        return;
    }
    QDialog dlg(this);
    dlg.setWindowTitle(tr("Create Offset Alignments"));
    auto* form = new QFormLayout(&dlg);
    auto* which = new QComboBox(&dlg);
    for (const auto& [file, n] : aligns)
        which->addItem(n, file);
    which->setCurrentIndex(std::max(0, which->findData(selectedCivilFile(QStringLiteral("Alignment")))));
    form->addRow(tr("Alignment:"), which);
    auto* left = spin(&dlg, 0, 1e5, 3, 3.5, QStringLiteral(" m"));
    left->setSpecialValueText(tr("None"));
    auto* right = spin(&dlg, 0, 1e5, 3, 3.5, QStringLiteral(" m"));
    right->setSpecialValueText(tr("None"));
    form->addRow(tr("Offset to the left:"), left);
    form->addRow(tr("Offset to the right:"), right);
    form->addRow(okCancel(&dlg));
    if (dlg.exec() != QDialog::Accepted)
        return;
    Alignment base;
    if (!alignmentOf(m_doc->civilData().at(which->currentData().toString()), base))
        return;
    std::map<QString, QByteArray> changes;
    for (const auto& [off, side] : {std::pair{-left->value(), tr("Left")}, std::pair{right->value(), tr("Right")}}) {
        if (off == 0)
            continue;
        Alignment o;
        if (!offsetElements(base.elems, off, o.elems)) {
            m_commandLine->print(tr("Offset %1 m to the %2: a curve radius is smaller than the offset; not created.")
                                     .arg(QString::number(std::abs(off), 'f', 3), side.toLower()));
            continue;
        }
        o.name = QStringLiteral("%1 - %2 %3").arg(base.name, side, QString::number(std::abs(off), 'f', 3));
        o.desc = tr("Offset of %1").arg(base.name);
        o.staStart = base.staStart;
        changes[fileName(QStringLiteral("Alignment"), o.name)] = civilstyle::withObjectStyle(
            alignmentXml(o), {civilstyle::objectStyle(m_doc->civilData().at(which->currentData().toString())).style, QStringLiteral("Offset")});
    }
    if (changes.empty())
        return;
    applyCivil(changes, tr("Create Offset Alignment"), false);
    m_commandLine->print(tr("%n offset alignment(s) created.", nullptr, int(changes.size())));
}

void MainWindow::civEditAlignment()
{
    const auto aligns = civItemList(QStringLiteral("Alignment"));
    if (aligns.empty()) {
        m_commandLine->print(tr("EDITALIGNMENT: the drawing has no alignments."));
        return;
    }
    QDialog dlg(this);
    dlg.setWindowTitle(tr("Alignment Geometry Editor"));
    auto* lay = new QVBoxLayout(&dlg);
    auto* form = new QFormLayout;
    auto* which = new QComboBox(&dlg);
    for (const auto& [file, n] : aligns)
        which->addItem(n, file);
    which->setCurrentIndex(std::max(0, which->findData(selectedCivilFile(QStringLiteral("Alignment")))));
    form->addRow(tr("Alignment:"), which);
    const AlignmentForm f = alignmentFields(&dlg, form, QString(), 0);
    lay->addLayout(form);
    auto* table = new QTableWidget(0, 3, &dlg);
    table->setHorizontalHeaderLabels({tr("PI Easting"), tr("PI Northing"), tr("Curve Radius")});
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    table->setMinimumSize(520, 260);
    lay->addWidget(table);
    auto* rows = new QHBoxLayout;
    auto* addRow = new QPushButton(tr("Insert PI"), &dlg);
    auto* delRow = new QPushButton(tr("Delete PI"), &dlg);
    rows->addWidget(addRow);
    rows->addWidget(delRow);
    rows->addStretch();
    lay->addLayout(rows);
    auto* warn = new QLabel(&dlg);
    warn->setWordWrap(true);
    lay->addWidget(warn);
    lay->addWidget(okCancel(&dlg));
    auto setRow = [&](int r, const WorldPoint& p, double rad) {
        table->setItem(r, 0, new QTableWidgetItem(QString::number(p.x, 'f', 4)));
        table->setItem(r, 1, new QTableWidgetItem(QString::number(p.y, 'f', 4)));
        table->setItem(r, 2, new QTableWidgetItem(QString::number(rad, 'f', 3)));
    };
    auto load = [&] {
        Alignment a;
        const QByteArray& xml = m_doc->civilData().at(which->currentData().toString());
        alignmentOf(xml, a);
        f.name->setText(a.name);
        f.desc->setText(a.desc);
        f.sta->setValue(a.staStart);
        std::vector<WorldPoint> pis;
        std::vector<double> radii;
        alignmentPIs(a, pis, radii);
        table->setRowCount(int(pis.size()));
        for (int r = 0; r < int(pis.size()); ++r)
            setRow(r, pis[size_t(r)], radii[size_t(r)]);
        warn->setText(xml.contains("<Spiral") ? tr("This alignment has spirals: they become circular curves when saved here.") : QString());
    };
    connect(which, &QComboBox::currentIndexChanged, &dlg, load);
    load();
    connect(addRow, &QPushButton::clicked, &dlg, [&] {
        // PI novo no meio do trecho escolhido.
        const int r = std::max(1, table->currentRow() < 0 ? table->rowCount() - 1 : table->currentRow() + 1);
        double x0 = 0, y0 = 0, x1 = 0, y1 = 0;
        if (r - 1 < table->rowCount() && r < table->rowCount() && parseNumber(table->item(r - 1, 0)->text(), x0)
            && parseNumber(table->item(r - 1, 1)->text(), y0) && parseNumber(table->item(r, 0)->text(), x1) && parseNumber(table->item(r, 1)->text(), y1)) {
            table->insertRow(r);
            setRow(r, {(x0 + x1) / 2, (y0 + y1) / 2}, 0);
        }
    });
    connect(delRow, &QPushButton::clicked, &dlg, [&] {
        if (table->rowCount() > 2 && table->currentRow() >= 0)
            table->removeRow(table->currentRow());
    });
    if (dlg.exec() != QDialog::Accepted)
        return;
    std::vector<WorldPoint> pis;
    std::vector<double> radii;
    for (int r = 0; r < table->rowCount(); ++r) {
        WorldPoint p;
        double rad = 0;
        if (!parseNumber(table->item(r, 0)->text(), p.x) || !parseNumber(table->item(r, 1)->text(), p.y))
            continue;
        parseNumber(table->item(r, 2)->text(), rad);
        pis.push_back(p);
        radii.push_back(std::max(0.0, rad));
    }
    if (pis.size() < 2) {
        m_commandLine->print(tr("EDITALIGNMENT: at least 2 PIs are needed; not changed."));
        return;
    }
    const QString oldFile = which->currentData().toString();
    Alignment a;
    a.name = f.name->text().trimmed().isEmpty() ? which->currentText() : f.name->text().trimmed();
    a.desc = f.desc->text().trimmed();
    a.staStart = f.sta->value();
    QStringList warnings;
    a.elems = fromPIs(pis, radii, &warnings);
    for (const QString& w : warnings)
        m_commandLine->print(tr("Curve reduced to fit between the tangents: %1").arg(w));
    std::map<QString, QByteArray> changes;
    const QString newFile = fileName(QStringLiteral("Alignment"), a.name);
    QByteArray xml = civilstyle::carry(m_doc->civilData().at(oldFile), alignmentXml(a, m_doc->civilData().at(oldFile)));
    if (newFile != oldFile) {
        changes[oldFile] = QByteArray();
        // As vistas de perfil passam a apontar para o arquivo novo.
        for (const auto& [file, vx] : m_doc->civilData()) {
            ProfileView v;
            if (isProfileView(vx) && profileViewOf(vx, v) && v.alignmentFile == oldFile) {
                v.alignmentFile = newFile;
                changes[file] = profileViewXml(v);
            }
        }
    }
    changes[newFile] = xml;
    if (!applyCivil(changes, tr("Edit Alignment"), false))
        return;
    m_commandLine->print(tr("Alignment \"%1\" updated: length %2 m.").arg(a.name, QString::number(a.length(), 'f', 3)));
}

// ---------------------------------------------------------------- Perfis

void MainWindow::civSurfaceProfile()
{
    const auto aligns = civItemList(QStringLiteral("Alignment"));
    const auto surfaces = civItemList(QStringLiteral("Surface"));
    if (aligns.empty() || surfaces.empty()) {
        m_commandLine->print(tr("CREATEPROFILEFROMSURFACE: the drawing needs an alignment and a surface."));
        return;
    }
    QDialog dlg(this);
    dlg.setWindowTitle(tr("Create Profile from Surface"));
    auto* form = new QFormLayout(&dlg);
    auto* which = new QComboBox(&dlg);
    for (const auto& [file, n] : aligns)
        which->addItem(n, file);
    which->setCurrentIndex(std::max(0, which->findData(selectedCivilFile(QStringLiteral("Alignment")))));
    form->addRow(tr("Alignment:"), which);
    std::vector<std::pair<QCheckBox*, QString>> checks;
    auto* box = new QGroupBox(tr("Surfaces"), &dlg);
    auto* boxLay = new QVBoxLayout(box);
    for (const auto& [file, n] : surfaces) {
        auto* cb = new QCheckBox(n, box);
        cb->setChecked(surfaces.size() == 1 || file == selectedCivilFile(QStringLiteral("Surface")));
        boxLay->addWidget(cb);
        checks.push_back({cb, file});
    }
    if (std::none_of(checks.begin(), checks.end(), [](const auto& c) { return c.first->isChecked(); }))
        checks.front().first->setChecked(true);
    form->addRow(box);
    auto* step = spin(&dlg, 0.1, 100, 2, 1.0, QStringLiteral(" m"));
    form->addRow(tr("Sampling interval:"), step);
    auto* draw = new QCheckBox(tr("Draw in a profile view"), &dlg);
    draw->setChecked(true);
    form->addRow(QString(), draw);
    form->addRow(okCancel(&dlg));
    if (dlg.exec() != QDialog::Accepted)
        return;
    const QString file = which->currentData().toString();
    Alignment a;
    if (!alignmentOf(m_doc->civilData().at(file), a))
        return;
    QByteArray xml = m_doc->civilData().at(file);
    QStringList made;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    for (const auto& [cb, sf] : checks) {
        if (!cb->isChecked())
            continue;
        Mesh m;
        if (!surfaceOf(m_doc->civilData().at(sf), m))
            continue;
        const auto pts = sampleSurface(a, m, step->value());
        if (pts.size() < 2) {
            m_commandLine->print(tr("Surface \"%1\" does not cross the alignment \"%2\".").arg(m.name, a.name));
            continue;
        }
        const QString pname = a.name + QStringLiteral(" - ") + m.name;
        xml = withSurfaceProfile(xml, pname, m.name, pts);
        made << pname;
    }
    QApplication::restoreOverrideCursor();
    if (made.isEmpty())
        return;
    if (!applyCivil({{file, xml}}, tr("Create Surface Profile"), false))
        return;
    m_commandLine->print(tr("Profile(s) created: %1.").arg(made.join(QStringLiteral(", "))));
    // Já existe vista para este alinhamento? Ela foi refeita. Senão, coloca uma nova.
    bool hasView = false;
    for (const auto& [f, vx] : m_doc->civilData()) {
        ProfileView v;
        hasView = hasView || (isProfileView(vx) && profileViewOf(vx, v) && v.alignmentFile == file);
    }
    if (draw->isChecked() && !hasView)
        civProfileView(file);
}

namespace {
// Faixa de cotas dos perfis (para a vista), com folga e arredondada.
void profileRange(const Profiles& p, double& lo, double& hi)
{
    lo = 1e300;
    hi = -1e300;
    for (const auto& [n, pts] : p.surface)
        for (const auto& [s, z] : pts) {
            lo = std::min(lo, z);
            hi = std::max(hi, z);
        }
    for (const auto& [n, pv] : p.design)
        for (const Pvi& v : pv) {
            lo = std::min(lo, v.z);
            hi = std::max(hi, v.z);
        }
    if (lo > hi) {
        lo = 0;
        hi = 10;
    }
    const double pad = std::max(1.0, (hi - lo) * 0.15);
    lo = std::floor((lo - pad) / 1.0) * 1.0;
    hi = std::ceil((hi + pad) / 1.0) * 1.0;
}
} // namespace

void MainWindow::civProfileView(const QString& alignmentFile)
{
    const auto aligns = civItemList(QStringLiteral("Alignment"));
    if (aligns.empty()) {
        m_commandLine->print(tr("CREATEPROFILEVIEW: the drawing has no alignments."));
        return;
    }
    QDialog dlg(this);
    dlg.setWindowTitle(tr("Create Profile View"));
    auto* form = new QFormLayout(&dlg);
    auto* which = new QComboBox(&dlg);
    for (const auto& [file, n] : aligns)
        which->addItem(n, file);
    which->setCurrentIndex(std::max(0, which->findData(alignmentFile.isEmpty() ? selectedCivilFile(QStringLiteral("Alignment")) : alignmentFile)));
    form->addRow(tr("Alignment:"), which);
    auto* name = new QLineEdit(&dlg);
    form->addRow(tr("Profile view name:"), name);
    auto* vexag = spin(&dlg, 1, 100, 1, QSettings().value(QStringLiteral("civil/vexag"), 10.0).toDouble());
    form->addRow(tr("Vertical exaggeration:"), vexag);
    auto* zlo = spin(&dlg, -1e5, 1e5, 2, 0, QStringLiteral(" m"));
    auto* zhi = spin(&dlg, -1e5, 1e5, 2, 10, QStringLiteral(" m"));
    form->addRow(tr("Minimum elevation:"), zlo);
    form->addRow(tr("Maximum elevation:"), zhi);
    auto load = [&] {
        const QByteArray& xml = m_doc->civilData().at(which->currentData().toString());
        double lo = 0, hi = 0;
        profileRange(profilesOf(xml), lo, hi);
        zlo->setValue(lo);
        zhi->setValue(hi);
        name->setText(uniqueName(tr("Profile View"), civNameList(QStringLiteral("ProfileView"))));
    };
    connect(which, &QComboBox::currentIndexChanged, &dlg, load);
    load();
    form->addRow(okCancel(&dlg));
    if (dlg.exec() != QDialog::Accepted)
        return;
    QSettings().setValue(QStringLiteral("civil/vexag"), vexag->value());
    Alignment a;
    alignmentOf(m_doc->civilData().at(which->currentData().toString()), a);
    auto v = std::make_shared<ProfileView>();
    v->name = name->text().trimmed().isEmpty() ? uniqueName(tr("Profile View"), civNameList(QStringLiteral("ProfileView"))) : name->text().trimmed();
    v->alignmentFile = which->currentData().toString();
    v->staStart = a.staStart;
    v->staEnd = a.staStart + a.length();
    v->zBase = std::min(zlo->value(), zhi->value());
    v->zTop = std::max(zhi->value(), v->zBase + 1);
    v->vexag = vexag->value();
    ToolManager::CivilPick pick;
    pick.prompt = [] { return tr("Select profile view origin (lower left corner):"); };
    pick.point = [this, v](const WorldPoint& p, double) {
        m_tools->endCivilPick();
        v->origin = p;
        applyCivil({{fileName(QStringLiteral("Profile View"), v->name), profileViewXml(*v)}}, tr("Create Profile View"), true);
        m_commandLine->print(tr("Profile view \"%1\" created.").arg(v->name));
    };
    pick.preview = [v](const WorldPoint& cursor, std::vector<EntityPtr>& out) {
        ProfileView t = *v;
        t.origin = cursor;
        out.push_back(std::make_shared<PolylineEntity>(
            std::vector<WorldPoint>{viewPoint(t, t.staStart, t.zBase), viewPoint(t, t.staEnd, t.zBase), viewPoint(t, t.staEnd, t.zTop),
                                    viewPoint(t, t.staStart, t.zTop)},
            true));
    };
    showDrawing();
    m_tools->startCivilPick(std::move(pick));
}

void MainWindow::civProfileLayout()
{
    const auto views = civItemList(QStringLiteral("ProfileView"));
    if (views.empty()) {
        m_commandLine->print(tr("CREATEPROFILELAYOUT: create a profile view first (CREATEPROFILEVIEW)."));
        return;
    }
    QDialog dlg(this);
    dlg.setWindowTitle(tr("Create Profile - Layout"));
    auto* form = new QFormLayout(&dlg);
    auto* which = new QComboBox(&dlg);
    for (const auto& [file, n] : views)
        which->addItem(n, file);
    which->setCurrentIndex(std::max(0, which->findData(selectedCivilFile(QStringLiteral("ProfileView")))));
    form->addRow(tr("Profile view:"), which);
    auto* name = new QLineEdit(tr("Design Profile"), &dlg);
    form->addRow(tr("Profile name:"), name);
    auto* curve = spin(&dlg, 0, 1e5, 2, QSettings().value(QStringLiteral("civil/vcurve"), 40.0).toDouble(), QStringLiteral(" m"));
    curve->setSpecialValueText(tr("No curve"));
    form->addRow(tr("Vertical curve length:"), curve);
    auto* note = new QLabel(tr("Click the PVIs inside the profile view, or type station,elevation (e.g. 6+0.00,512.5). L changes the curve "
                               "length, U undoes the last PVI, Enter finishes. A profile with the same name is replaced."),
                            &dlg);
    note->setWordWrap(true);
    form->addRow(note);
    form->addRow(okCancel(&dlg));
    if (dlg.exec() != QDialog::Accepted)
        return;
    QSettings().setValue(QStringLiteral("civil/vcurve"), curve->value());
    struct State
    {
        ProfileView view;
        QString name;
        std::vector<Pvi> pvis;
        double len = 0;
        bool askLen = false;
    };
    auto st = std::make_shared<State>();
    if (!profileViewOf(m_doc->civilData().at(which->currentData().toString()), st->view) || !m_doc->civilData().count(st->view.alignmentFile)) {
        m_commandLine->print(tr("The alignment of this profile view is not in the drawing."));
        return;
    }
    st->name = name->text().trimmed().isEmpty() ? tr("Design Profile") : name->text().trimmed();
    st->len = curve->value();
    auto addPvi = [st](double sta, double z) {
        if (!st->pvis.empty() && sta <= st->pvis.back().sta + 1e-6)
            return false; // sempre para a frente
        st->pvis.push_back({sta, z, st->len});
        return true;
    };
    ToolManager::CivilPick pick;
    pick.prompt = [st] {
        if (st->askLen)
            return tr("Vertical curve length <%1> (0 = no curve):").arg(QString::number(st->len, 'f', 2));
        if (st->pvis.empty())
            return tr("Specify start point (station,elevation or click in the view):");
        const Pvi& p = st->pvis.back();
        return tr("Specify next PVI or [Length/Undo] (last %1, %2; curve %3 m; Enter = finish):")
            .arg(stationText(p.sta), QString::number(p.z, 'f', 3), QString::number(st->len, 'f', 2));
    };
    pick.valueStep = [st] { return st->askLen; };
    pick.point = [this, st, addPvi](const WorldPoint& p, double) {
        const double sta = viewStation(st->view, p), z = viewElevation(st->view, p);
        if (!addPvi(sta, z))
            m_commandLine->print(tr("The PVI must be after the previous one."));
        else
            m_commandLine->print(tr("PVI %1: station %2, elevation %3").arg(st->pvis.size()).arg(stationText(sta), QString::number(z, 'f', 3)));
    };
    pick.text = [this, st, addPvi](const QString& t) {
        const QString u = t.trimmed().toUpper();
        if (st->askLen) {
            double l = 0;
            if (!parseNumber(t, l) || l < 0)
                return false;
            st->len = l;
            st->askLen = false;
            QSettings().setValue(QStringLiteral("civil/vcurve"), l);
            return true;
        }
        if (u == QLatin1String("L") || u == QLatin1String("LENGTH") || u == QLatin1String("COMPRIMENTO")) {
            st->askLen = true;
            return true;
        }
        if (u == QLatin1String("U") || u == QLatin1String("UNDO") || u == QLatin1String("D") || u == QLatin1String("DESFAZER")) {
            if (!st->pvis.empty())
                st->pvis.pop_back();
            return true;
        }
        // estaca,cota
        const QStringList parts = t.split(QRegularExpression(QStringLiteral("[,;\\s]+")), Qt::SkipEmptyParts);
        double sta = 0, z = 0;
        if (parts.size() == 2 && parseStation(parts[0], sta) && parseNumber(parts[1], z)) {
            if (!addPvi(sta, z))
                m_commandLine->print(tr("The PVI must be after the previous one."));
            return true;
        }
        return false;
    };
    pick.enter = [this, st] {
        if (st->askLen) {
            st->askLen = false;
            return;
        }
        m_tools->endCivilPick();
        if (st->pvis.size() < 2) {
            m_commandLine->print(tr("Profile not created: at least 2 PVIs are needed."));
            return;
        }
        // Curva vertical que não cabe: reduzida à metade dos trechos vizinhos.
        for (size_t i = 1; i + 1 < st->pvis.size(); ++i) {
            const double room = 2 * std::min(st->pvis[i].sta - st->pvis[i - 1].sta, st->pvis[i + 1].sta - st->pvis[i].sta);
            if (st->pvis[i].len > room) {
                m_commandLine->print(tr("PVI %1: curve length reduced from %2 to %3 m.").arg(i + 1).arg(st->pvis[i].len, 0, 'f', 2).arg(room, 0, 'f', 2));
                st->pvis[i].len = room;
            }
        }
        st->pvis.front().len = st->pvis.back().len = 0;
        const QByteArray xml = withDesignProfile(m_doc->civilData().at(st->view.alignmentFile), st->name, st->pvis);
        if (!applyCivil({{st->view.alignmentFile, xml}}, tr("Create Design Profile"), false))
            return;
        m_commandLine->print(tr("Design profile \"%1\" created with %n PVI(s).", nullptr, int(st->pvis.size())).arg(st->name));
    };
    pick.preview = [st](const WorldPoint& cursor, std::vector<EntityPtr>& out) {
        if (st->askLen || st->pvis.empty())
            return;
        std::vector<WorldPoint> pts;
        for (const Pvi& p : st->pvis)
            pts.push_back(viewPoint(st->view, p.sta, p.z));
        pts.push_back(cursor);
        out.push_back(std::make_shared<PolylineEntity>(pts, false));
    };
    showDrawing();
    m_tools->startCivilPick(std::move(pick));
}

void MainWindow::civEditProfile()
{
    const auto aligns = civItemList(QStringLiteral("Alignment"));
    QDialog dlg(this);
    dlg.setWindowTitle(tr("Profile Grid View"));
    auto* lay = new QVBoxLayout(&dlg);
    auto* form = new QFormLayout;
    auto* which = new QComboBox(&dlg);
    // Alinhamento e greide de cada um.
    for (const auto& [file, n] : aligns)
        for (const auto& [pname, pv] : profilesOf(m_doc->civilData().at(file)).design)
            which->addItem(n + QStringLiteral(" / ") + pname, QStringList{file, pname});
    if (which->count() == 0) {
        m_commandLine->print(tr("EDITPROFILE: there are no design profiles. Use CREATEPROFILELAYOUT."));
        return;
    }
    const QString sel = selectedCivilFile(QStringLiteral("Alignment"));
    for (int i = 0; i < which->count(); ++i)
        if (which->itemData(i).toStringList().value(0) == sel) {
            which->setCurrentIndex(i);
            break;
        }
    form->addRow(tr("Profile:"), which);
    lay->addLayout(form);
    auto* table = new QTableWidget(0, 4, &dlg);
    table->setHorizontalHeaderLabels({tr("PVI Station"), tr("PVI Elevation"), tr("Curve Length"), tr("Grade Out (%)")});
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    table->setMinimumSize(560, 280);
    lay->addWidget(table);
    auto* rows = new QHBoxLayout;
    auto* addRow = new QPushButton(tr("Insert PVI"), &dlg);
    auto* delRow = new QPushButton(tr("Delete PVI"), &dlg);
    rows->addWidget(addRow);
    rows->addWidget(delRow);
    rows->addStretch();
    lay->addLayout(rows);
    lay->addWidget(okCancel(&dlg));
    bool filling = false;
    auto read = [&] {
        std::vector<Pvi> out;
        for (int r = 0; r < table->rowCount(); ++r) {
            Pvi p;
            if (!table->item(r, 0) || !parseStation(table->item(r, 0)->text(), p.sta) || !parseNumber(table->item(r, 1)->text(), p.z))
                continue;
            parseNumber(table->item(r, 2)->text(), p.len);
            out.push_back(p);
        }
        std::sort(out.begin(), out.end(), [](const Pvi& a, const Pvi& b) { return a.sta < b.sta; });
        return out;
    };
    auto fill = [&](const std::vector<Pvi>& pv) {
        filling = true;
        table->setRowCount(int(pv.size()));
        for (int r = 0; r < int(pv.size()); ++r) {
            table->setItem(r, 0, new QTableWidgetItem(stationText(pv[size_t(r)].sta)));
            table->setItem(r, 1, new QTableWidgetItem(QString::number(pv[size_t(r)].z, 'f', 3)));
            table->setItem(r, 2, new QTableWidgetItem(QString::number(pv[size_t(r)].len, 'f', 2)));
            auto* g = new QTableWidgetItem(r + 1 < int(pv.size()) ? QString::number((pv[size_t(r) + 1].z - pv[size_t(r)].z)
                                                                                     / std::max(pv[size_t(r) + 1].sta - pv[size_t(r)].sta, 1e-9) * 100, 'f', 3)
                                                                   : QString());
            g->setFlags(g->flags() & ~Qt::ItemIsEditable);
            table->setItem(r, 3, g);
        }
        filling = false;
    };
    auto load = [&] {
        const QStringList d = which->currentData().toStringList();
        fill(profilesOf(m_doc->civilData().at(d.value(0))).design[d.value(1)]);
    };
    connect(which, &QComboBox::currentIndexChanged, &dlg, load);
    connect(table, &QTableWidget::itemChanged, &dlg, [&](QTableWidgetItem* it) {
        if (!filling && it->column() < 3)
            QTimer::singleShot(0, &dlg, [&] { fill(read()); });
    });
    connect(addRow, &QPushButton::clicked, &dlg, [&] {
        std::vector<Pvi> pv = read();
        const int r = std::clamp(table->currentRow(), 0, std::max(0, int(pv.size()) - 2));
        if (pv.size() >= 2)
            pv.insert(pv.begin() + r + 1, {(pv[size_t(r)].sta + pv[size_t(r) + 1].sta) / 2, (pv[size_t(r)].z + pv[size_t(r) + 1].z) / 2, 0});
        fill(pv);
    });
    connect(delRow, &QPushButton::clicked, &dlg, [&] {
        if (table->rowCount() > 2 && table->currentRow() >= 0) {
            table->removeRow(table->currentRow());
            fill(read());
        }
    });
    load();
    if (dlg.exec() != QDialog::Accepted)
        return;
    std::vector<Pvi> pv = read();
    if (pv.size() < 2) {
        m_commandLine->print(tr("EDITPROFILE: at least 2 PVIs are needed; not changed."));
        return;
    }
    pv.front().len = pv.back().len = 0;
    const QStringList d = which->currentData().toStringList();
    if (!applyCivil({{d.value(0), withDesignProfile(m_doc->civilData().at(d.value(0)), d.value(1), pv)}}, tr("Edit Profile"), false))
        return;
    m_commandLine->print(tr("Profile \"%1\" updated.").arg(d.value(1)));
}

void MainWindow::civEditProfileView()
{
    const auto views = civItemList(QStringLiteral("ProfileView"));
    if (views.empty()) {
        m_commandLine->print(tr("EDITPROFILEVIEW: the drawing has no profile views."));
        return;
    }
    QDialog dlg(this);
    dlg.setWindowTitle(tr("Profile View Properties"));
    auto* form = new QFormLayout(&dlg);
    auto* which = new QComboBox(&dlg);
    for (const auto& [file, n] : views)
        which->addItem(n, file);
    which->setCurrentIndex(std::max(0, which->findData(selectedCivilFile(QStringLiteral("ProfileView")))));
    form->addRow(tr("Profile view:"), which);
    auto* s0 = new QLineEdit(&dlg);
    auto* s1 = new QLineEdit(&dlg);
    form->addRow(tr("Start station:"), s0);
    form->addRow(tr("End station:"), s1);
    auto* zlo = spin(&dlg, -1e5, 1e5, 2, 0, QStringLiteral(" m"));
    auto* zhi = spin(&dlg, -1e5, 1e5, 2, 0, QStringLiteral(" m"));
    form->addRow(tr("Minimum elevation:"), zlo);
    form->addRow(tr("Maximum elevation:"), zhi);
    auto* vexag = spin(&dlg, 1, 100, 1, 10);
    form->addRow(tr("Vertical exaggeration:"), vexag);
    auto* fit = new QPushButton(tr("Fit Elevations to the Profiles"), &dlg);
    form->addRow(QString(), fit);
    form->addRow(okCancel(&dlg));
    ProfileView v;
    auto load = [&] {
        profileViewOf(m_doc->civilData().at(which->currentData().toString()), v);
        s0->setText(stationText(v.staStart));
        s1->setText(stationText(v.staEnd));
        zlo->setValue(v.zBase);
        zhi->setValue(v.zTop);
        vexag->setValue(v.vexag);
    };
    connect(which, &QComboBox::currentIndexChanged, &dlg, load);
    connect(fit, &QPushButton::clicked, &dlg, [&] {
        const auto it = m_doc->civilData().find(v.alignmentFile);
        if (it == m_doc->civilData().end())
            return;
        double lo = 0, hi = 0;
        profileRange(profilesOf(it->second), lo, hi);
        zlo->setValue(lo);
        zhi->setValue(hi);
    });
    load();
    if (dlg.exec() != QDialog::Accepted)
        return;
    double a = v.staStart, b = v.staEnd;
    parseStation(s0->text(), a);
    parseStation(s1->text(), b);
    if (b <= a) {
        m_commandLine->print(tr("EDITPROFILEVIEW: the end station must be after the start station; not changed."));
        return;
    }
    v.staStart = a;
    v.staEnd = b;
    v.zBase = std::min(zlo->value(), zhi->value());
    v.zTop = std::max(zlo->value(), zhi->value());
    if (v.zTop - v.zBase < 0.5)
        v.zTop = v.zBase + 0.5;
    v.vexag = vexag->value();
    applyCivil({{which->currentData().toString(), profileViewXml(v)}}, tr("Edit Profile View"), false);
}
