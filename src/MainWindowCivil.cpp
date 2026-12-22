// InfoModel 3D (civil): importação de LandXML e o Prospector.
// Os dados de civil ficam dentro do desenho (.im3d); para levar a outro programa: Arquivo > Exportar.
// Por enquanto só o que foi importado: mostrar e listar (sem ferramentas de criação).
#include "MainWindow.h"

#include <QCoreApplication>

#include "CommandLine.h"
#include "Document.h"
#include "DrawingView.h"
#include "Dxf.h"
#include "CivilEntity.h"
#include "CivilStyles.h"
#include "Export3D.h"
#include "ObjectViewer.h"
#include "Icons.h"
#include "Ribbon.h"
#include "LandXml.h"
#include "SurfaceDrainage.h"
#include "CivilGrading.h"
#include "LayerStandard.h"
#include "LinkedData.h"

#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QPushButton>
#include <QRegularExpression>
#include <QSplitter>
#include <QTabWidget>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QDesktopServices>
#include <QDir>
#include <QDockWidget>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QMenu>
#include <QMessageBox>
#include <QSettings>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidget>
#include <QUrl>

namespace {
// Rótulos da aba Drenagem no contexto "drainage" (podem ficar em português com o programa em inglês).
struct DrainageText
{
    Q_DECLARE_TR_FUNCTIONS(drainage)
};
} // namespace
void applyDrainageLanguage(); // MainWindowDrainage.cpp

namespace {
QString lastFolder()
{
    const QString folder = QSettings().value(QStringLiteral("lastFolder")).toString();
    return folder.isEmpty() ? QDir::homePath() : folder;
}

} // namespace

void MainWindow::importLandXml(QString path)
{
    path = path.trimmed();
    if (path.size() >= 2 && path.startsWith(QLatin1Char('"')) && path.endsWith(QLatin1Char('"')))
        path = path.mid(1, path.size() - 2);
    if (path.isEmpty()) {
        path = QFileDialog::getOpenFileName(this, tr("Import LandXML"), QSettings().value(QStringLiteral("lastLandXmlFolder"), lastFolder()).toString(),
                                            tr("LandXML (*.xml)"));
        if (path.isEmpty())
            return;
    }
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        m_commandLine->print(tr("Could not open %1.").arg(QDir::toNativeSeparators(path)));
        return;
    }
    QSettings().setValue(QStringLiteral("lastLandXmlFolder"), QFileInfo(path).absolutePath());
    std::vector<landxml::Item> items;
    QString error;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const bool ok = landxml::split(f.readAll(), items, &error);
    QApplication::restoreOverrideCursor();
    if (!ok) {
        m_commandLine->print(tr("LandXML not imported: %1").arg(error));
        QMessageBox::warning(this, QStringLiteral("InfoModel 3D"), tr("LandXML not imported:\n%1").arg(error));
        return;
    }
    showDrawing();
    QApplication::setOverrideCursor(Qt::WaitCursor);
    std::vector<Layer> layers = m_doc->layers();
    bool newLayers = false;
    // Importar de novo o mesmo item troca o que já estava.
    auto civil = m_doc->civilData();
    std::set<QString> files;
    std::vector<EntityPtr> add;
    std::map<QString, int> count;
    const linkeddata::Index links = linkeddata::load(civil);
    for (const landxml::Item& it : items) {
        if (links.reference(it.file) && civil.count(it.file)) {
            m_commandLine->print(tr("%1 not imported: it is a Linked Data reference in this drawing.").arg(it.name));
            continue;
        }
        civil[it.file] = it.xml;
        files.insert(it.file);
        ++count[it.kind];
        for (EntityPtr& e : landxml::entities(it.file, it.xml, &civil))
            add.push_back(std::move(e));
    }
    // Só os layers que estes objetos usam: os que o usuário apagou não voltam à toa.
    if (layerstd::addMissing(layers, add, &civil))
        newLayers = true;
    std::vector<std::pair<quint64, EntityPtr>> gone;
    for (const auto& [id, e] : m_doc->entities())
        if (files.count(landxml::fileOfTag(e->xinfo)))
            gone.push_back({id, nullptr});
    const QString what = tr("Import LandXML");
    m_doc->beginUndoGroup();
    if (newLayers)
        m_doc->setLayers(layers, m_doc->currentLayer(), {}, what);
    m_doc->modifyEntities(gone, add, what);
    m_doc->setCivilData(std::move(civil), what);
    m_doc->endUndoGroup();
    QApplication::restoreOverrideCursor();
    m_view->zoomExtents();
    QStringList parts;
    auto part = [&](const char* kind) { return count[QString::fromLatin1(kind)]; };
    if (int n = part("Alignment"))
        parts << tr("%n alignment(s)", nullptr, n);
    if (int n = part("Surface"))
        parts << tr("%n surface(s)", nullptr, n);
    if (int n = part("Points"))
        parts << tr("%n point group(s)", nullptr, n);
    if (int n = part("Parcels"))
        parts << tr("%n parcel group(s)", nullptr, n);
    if (int n = part("PipeNetwork"))
        parts << tr("%n pipe network(s)", nullptr, n);
    if (int n = part("Other"))
        parts << tr("%n other item(s)", nullptr, n);
    m_commandLine->print(tr("LandXML imported from %1: %2.").arg(QFileInfo(path).fileName(), parts.join(QStringLiteral(", "))));
    m_prospectorDock->show();
    m_prospectorDock->raise();
}

void MainWindow::objectViewer(const QString& names)
{
    // Object Viewer: os objetos selecionados em 3D (como no Civil 3D, botão direito > Object Viewer).
    // OBJECTVIEWER nome1,nome2: escolhe antes os objetos de civil com esses nomes.
    if (!names.trimmed().isEmpty()) {
        const QStringList wanted = names.split(QLatin1Char(','), Qt::SkipEmptyParts);
        std::vector<quint64> ids;
        for (const auto& [id, e] : m_doc->entities())
            if (e->type() == EntityType::Civil)
                for (const QString& w : wanted)
                    if (static_cast<const CivilEntity&>(*e).name.compare(w.trimmed(), Qt::CaseInsensitive) == 0)
                        ids.push_back(id);
        m_doc->clearSelection();
        m_doc->select(ids);
    }
    std::vector<EntityPtr> list;
    for (quint64 id : m_doc->selection())
        if (const EntityPtr e = m_doc->entity(id))
            list.push_back(e);
    if (list.empty()) {
        m_commandLine->print(tr("Object Viewer: select the objects first (a surface, an alignment, pipes, solids...)."));
        return;
    }
    objectviewer::show(this, *m_doc, list);
}

namespace {
// Papel dos itens da árvore: chave do objeto (xinfo "CV;arquivo|nome") ou do arquivo.
constexpr int kKeyRole = Qt::UserRole;
constexpr int kFileRole = Qt::UserRole + 1;

QTreeWidgetItem* node(QTreeWidgetItem* parent, const QString& text, const char* icon = nullptr, const QString& detail = QString())
{
    auto* item = new QTreeWidgetItem(parent, {text, detail});
    if (icon)
        item->setIcon(0, Icons::get(QString::fromLatin1(icon)));
    if (!detail.isEmpty())
        item->setToolTip(1, detail);
    return item;
}

// Pasta (coleção) com a contagem ao lado; vazia aparece apagada, como no Civil 3D.
void finishCollection(QTreeWidgetItem* item)
{
    if (item->childCount() > 0)
        item->setText(1, QString::number(item->childCount()));
    else
        item->setForeground(0, QColor(0x8a, 0x94, 0xa6));
}
} // namespace

void MainWindow::createCivil()
{
    // Project Explorer (no lugar do Toolspace do Civil 3D): abas na lateral direita.
    auto* tabs = new QTabWidget(this);
    tabs->setTabPosition(QTabWidget::East);
    tabs->setDocumentMode(true);

    // ---- Aba Objects: a árvore do desenho (Points, Surfaces, Alignments...) e o quadro de informações.
    auto* objects = new QWidget(tabs);
    auto* lay = new QVBoxLayout(objects);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(2);
    auto* viewCombo = new QComboBox(objects);
    viewCombo->addItem(tr("Active Drawing View"));
    lay->addWidget(viewCombo);
    m_prospector = new QTreeWidget(objects);
    m_prospector->setColumnCount(2);
    m_prospector->setHeaderLabels({tr("Name"), tr("Information")});
    m_prospector->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_prospector->setContextMenuPolicy(Qt::CustomContextMenu);
    m_prospector->setIconSize(QSize(18, 18));
    auto* split = new QSplitter(Qt::Vertical, objects);
    split->addWidget(m_prospector);
    m_explorerInfo = new QTreeWidget(objects);
    m_explorerInfo->setColumnCount(2);
    m_explorerInfo->setHeaderLabels({tr("Property"), tr("Value")});
    m_explorerInfo->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_explorerInfo->setRootIsDecorated(true);
    split->addWidget(m_explorerInfo);
    split->setStretchFactor(0, 3);
    split->setStretchFactor(1, 1);
    lay->addWidget(split, 1);
    tabs->addTab(objects, tr("Objects"));

    // ---- Aba Settings: estilos e padrões de cada tipo de objeto.
    auto* settings = new QTreeWidget(tabs);
    m_civilSettings = settings;
    settings->setHeaderLabels({tr("Name"), tr("Information")});
    settings->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    settings->setIconSize(QSize(18, 18));
    settings->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(settings, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem* item) {
        if (!item || !item->data(0, kKeyRole).isValid())
            return;
        const QString kind = item->data(0, kKeyRole).toString();
        const QString style = item->data(0, kFileRole).toString();
        if (style.isEmpty()) {
            civStyles(kind);
            return;
        }
        std::map<QString, QByteArray> changes;
        if (!civEditStyle(kind, style, changes).isEmpty())
            applyCivil(changes, tr("Edit Style"), false);
    });
    connect(settings, &QWidget::customContextMenuRequested, this, [this, settings](const QPoint& at) {
        QTreeWidgetItem* item = settings->itemAt(at);
        if (!item || !item->data(0, kKeyRole).isValid())
            return;
        const QString kind = item->data(0, kKeyRole).toString();
        const QString style = item->data(0, kFileRole).toString();
        QMenu menu(this);
        if (!style.isEmpty())
            menu.addAction(Icons::get(QStringLiteral("properties")), tr("Edit..."), this, [this, kind, style] {
                std::map<QString, QByteArray> changes;
                if (!civEditStyle(kind, style, changes).isEmpty())
                    applyCivil(changes, tr("Edit Style"), false);
            });
        menu.addAction(tr("New, Copy, Delete..."), this, [this, kind] { civStyles(kind); });
        menu.exec(settings->viewport()->mapToGlobal(at));
    });
    refreshCivilSettings();
    tabs->addTab(settings, tr("Settings"));

    // ---- Aba Survey: bancos de levantamento (em construção).
    auto* survey = new QTreeWidget(tabs);
    survey->setHeaderLabels({tr("Name"), tr("Information")});
    for (const QString& t : {tr("Survey Databases"), tr("Equipment Databases"), tr("Figure Prefix Databases")}) {
        auto* item = new QTreeWidgetItem(survey, {t});
        item->setIcon(0, Icons::get(QStringLiteral("civ_survey")));
        item->setForeground(0, QColor(0x8a, 0x94, 0xa6));
    }
    tabs->addTab(survey, tr("Survey"));

    // ---- Aba Toolbox: relatórios.
    auto* toolbox = new QTreeWidget(tabs);
    toolbox->setHeaderLabels({tr("Name"), tr("Information")});
    toolbox->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    {
        auto* reports = new QTreeWidgetItem(toolbox, {tr("Reports Manager")});
        reports->setIcon(0, Icons::get(QStringLiteral("civ_tables")));
        const struct
        {
            const char* group;
            const char* report;
            CivilEntity::Kind kind;
        } list[] = {{QT_TR_NOOP("Alignment"), QT_TR_NOOP("Alignment Report"), CivilEntity::Kind::Alignment},
                    {QT_TR_NOOP("Points"), QT_TR_NOOP("Point List"), CivilEntity::Kind::Point},
                    {QT_TR_NOOP("Surface"), QT_TR_NOOP("Surface Statistics"), CivilEntity::Kind::Surface},
                    {QT_TR_NOOP("Parcel"), QT_TR_NOOP("Parcel Area Report"), CivilEntity::Kind::Parcel},
                    {QT_TR_NOOP("Pipe Network"), QT_TR_NOOP("Pipes Report"), CivilEntity::Kind::Pipe},
                    {QT_TR_NOOP("Pipe Network"), QT_TR_NOOP("Structures Report"), CivilEntity::Kind::Structure},
                    {QT_TR_NOOP("Drainage"), QT_TR_NOOP("Culvert Schedule"), CivilEntity::Kind::Culvert},
                    {QT_TR_NOOP("Drainage"), QT_TR_NOOP("Surface Drainage Schedule"), CivilEntity::Kind::SurfaceDrain}};
        std::map<QString, QTreeWidgetItem*> groups;
        for (const auto& r : list) {
            QTreeWidgetItem*& g = groups[QString::fromLatin1(r.group)];
            if (!g)
                g = new QTreeWidgetItem(reports, {tr(r.group)});
            auto* item = new QTreeWidgetItem(g, {tr(r.report), tr("Double-click to create")});
            item->setData(0, kKeyRole, int(r.kind));
        }
        reports->setExpanded(true);
        for (auto& [k, g] : groups)
            g->setExpanded(true);
        connect(toolbox, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem* item) {
            if (item && item->data(0, kKeyRole).isValid())
                civilReport(item->data(0, kKeyRole).toInt(), item->text(0));
        });
    }
    tabs->addTab(toolbox, tr("Toolbox"));

    m_prospectorDock = new QDockWidget(tr("Project Explorer"), this);
    m_prospectorDock->setObjectName(QStringLiteral("ProspectorDock"));
    m_prospectorDock->setWidget(tabs);
    m_prospectorDock->setMinimumWidth(300);
    m_prospectorDock->setAllowedAreas(Qt::AllDockWidgetAreas);
    addDockWidget(Qt::LeftDockWidgetArea, m_prospectorDock);
    m_prospectorDock->hide();
    connect(m_prospectorDock, &QDockWidget::visibilityChanged, this, [this](bool on) {
        if (on)
            refreshCivil();
    });

    connect(m_prospector, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem* item) { showCivilInfo(item); });
    connect(m_prospector, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem* item) {
        const QString key = item ? item->data(0, kKeyRole).toString() : QString();
        if (!key.isEmpty())
            civilZoom(key, true);
    });
    connect(m_prospector, &QWidget::customContextMenuRequested, this, [this](const QPoint& at) {
        QTreeWidgetItem* item = m_prospector->itemAt(at);
        if (linkedMenu(item, m_prospector->viewport()->mapToGlobal(at)))
            return;
        const QString key = item ? item->data(0, kKeyRole).toString() : QString();
        const QString file = item ? item->data(0, kFileRole).toString() : QString();
        if (key.isEmpty() && file.isEmpty())
            return;
        QMenu menu(this);
        if (!key.isEmpty()) {
            menu.addAction(Icons::get(QStringLiteral("zoomext")), tr("Zoom to"), this, [this, key] { civilZoom(key, false); });
            menu.addAction(tr("Select"), this, [this, key] { civilZoom(key, true); });
            menu.addAction(Icons::get(QStringLiteral("civ_surface")), tr("Object Viewer..."), this, [this, key] {
                civilZoom(key, true);
                runFromMenu(QStringLiteral("OBJECTVIEWER"));
            });
            menu.addAction(Icons::get(QStringLiteral("properties")), tr("Properties..."), this, [this, key] {
                civilZoom(key, true);
                showProperties();
            });
            const auto data = m_doc->civilData().find(file);
            const QString styleKind = data == m_doc->civilData().end() ? QString() : civilstyle::kindOfItem(data->second);
            if (styleKind == QLatin1String("Alignment"))
                menu.addAction(Icons::get(QStringLiteral("civ_alignment")), tr("Alignment Properties..."), this, [this, key] {
                    civilZoom(key, true);
                    civAlignmentProperties();
                });
            if (!styleKind.isEmpty()) {
                menu.addAction(tr("Object Style..."), this, [this, file] { civObjectStyle(file, false); });
                menu.addAction(tr("Edit Object Style..."), this, [this, file] { civObjectStyle(file, true); });
                menu.addAction(tr("Edit Labels..."), this, [this, file] { civEditLabels(file); });
            }
            linkedObjectMenu(menu, file);
            menu.addSeparator();
        }
        if (!file.isEmpty()) {
            menu.addAction(tr("Remove %1 from drawing").arg(file), this, [this, file] {
                std::vector<std::pair<quint64, EntityPtr>> gone;
                for (const auto& [id, e] : m_doc->entities())
                    if (landxml::fileOfTag(e->xinfo) == file)
                        gone.push_back({id, nullptr});
                auto civil = m_doc->civilData();
                civil.erase(file);
                m_doc->beginUndoGroup();
                m_doc->modifyEntities(gone, {}, tr("Remove %1").arg(file));
                m_doc->setCivilData(std::move(civil), tr("Remove %1").arg(file));
                m_doc->endUndoGroup();
            });
        }
        menu.exec(m_prospector->viewport()->mapToGlobal(at));
    });

    auto later = [this] {
        if (!m_civilRefreshQueued) {
            m_civilRefreshQueued = true;
            QTimer::singleShot(0, this, &MainWindow::refreshCivil);
        }
    };
    connect(m_doc, &Document::changed, this, later);
    connect(m_doc, &Document::tablesChanged, this, later);
    createLinkedData();
    refreshCivil();
}

void MainWindow::refreshCivilSettings()
{
    // Aba Settings: os estilos do desenho, por tipo de objeto (duplo clique edita).
    if (!m_civilSettings)
        return;
    QSet<QString> open;
    for (int i = 0; m_civilSettings->topLevelItemCount() && i < m_civilSettings->topLevelItem(0)->childCount(); ++i) {
        QTreeWidgetItem* k = m_civilSettings->topLevelItem(0)->child(i);
        if (k->isExpanded())
            open.insert(k->text(0));
        for (int j = 0; j < k->childCount(); ++j) {
            QTreeWidgetItem* c = k->child(j);
            if (c->isExpanded())
                open.insert(k->text(0) + QLatin1Char('/') + c->text(0));
            for (int m = 0; m < c->childCount(); ++m)
                if (c->child(m)->isExpanded())
                    open.insert(k->text(0) + QLatin1Char('/') + c->text(0) + QLatin1Char('/') + c->child(m)->text(0));
        }
    }
    m_civilSettings->clear();
    auto* root = new QTreeWidgetItem(m_civilSettings, {tr("Drawing")});
    root->setIcon(0, Icons::get(QStringLiteral("civ_folder")));
    const auto& civil = m_doc->civilData();
    const std::vector<civilstyle::Style> all = civilstyle::load(&civil);
    for (const civilstyle::KindDef& k : civilstyle::kinds()) {
        if (k.isLabel)
            continue; // ficam dentro do tipo de objeto que os usa
        auto* item = new QTreeWidgetItem(root, {civilstyle::tr(k.label)});
        item->setIcon(0, Icons::get(QString::fromLatin1(k.icon)));
        item->setData(0, kKeyRole, k.kind);
        auto* styles = new QTreeWidgetItem(item, {tr("Styles")});
        styles->setData(0, kKeyRole, k.kind);
        for (const civilstyle::Style& s : civilstyle::ofKind(all, k.kind)) {
            const int n = civilstyle::usage(civil, k.kind, s.name);
            auto* st = new QTreeWidgetItem(styles, {s.name, n ? tr("%n object(s)", nullptr, n) : s.desc});
            st->setData(0, kKeyRole, k.kind);
            st->setData(0, kFileRole, s.name);
            st->setToolTip(0, s.desc);
        }
        styles->setText(1, QString::number(styles->childCount()));
        // Estilos de label dos labels deste tipo de objeto.
        if (!k.labelSlots.empty()) {
            auto* labels = new QTreeWidgetItem(item, {tr("Label Styles")});
            for (const civilstyle::LabelSlot& sl : k.labelSlots) {
                const civilstyle::KindDef* lk = civilstyle::kindDef(sl.labelKind);
                auto* g = new QTreeWidgetItem(labels, {civilstyle::tr(sl.label)});
                g->setIcon(0, Icons::get(QStringLiteral("text")));
                g->setData(0, kKeyRole, sl.labelKind);
                for (const civilstyle::Style& ls : civilstyle::ofKind(all, sl.labelKind)) {
                    const int n = civilstyle::usage(civil, sl.labelKind, ls.name);
                    auto* li = new QTreeWidgetItem(g, {ls.name, n ? tr("%n style(s)", nullptr, n) : ls.desc});
                    li->setData(0, kKeyRole, sl.labelKind);
                    li->setData(0, kFileRole, ls.name);
                    li->setToolTip(0, ls.content);
                }
                g->setText(1, lk ? QString::number(g->childCount()) : QString());
                g->setExpanded(open.contains(item->text(0) + QLatin1Char('/') + labels->text(0) + QLatin1Char('/') + g->text(0)));
            }
            labels->setExpanded(open.contains(item->text(0) + QLatin1Char('/') + labels->text(0)));
        }
        item->setExpanded(open.contains(item->text(0)));
        styles->setExpanded(open.contains(item->text(0) + QLatin1Char('/') + styles->text(0)));
    }
    root->setExpanded(true);
}

void MainWindow::showCivilInfo(QTreeWidgetItem* item)
{
    // Quadro de baixo: as informações do objeto escolhido na árvore.
    m_explorerInfo->clear();
    const QString key = item ? item->data(0, kKeyRole).toString() : QString();
    if (key.isEmpty())
        return;
    for (const auto& [id, e] : m_doc->entities())
        if (e->type() == EntityType::Civil && e->xinfo == key) {
            std::map<QString, QTreeWidgetItem*> cats;
            for (const CivilEntity::Info& i : static_cast<const CivilEntity&>(*e).info) {
                QTreeWidgetItem*& cat = cats[i.category];
                if (!cat) {
                    cat = new QTreeWidgetItem(m_explorerInfo, {i.category});
                    QFont f = cat->font(0);
                    f.setBold(true);
                    cat->setFont(0, f);
                    cat->setExpanded(true);
                }
                auto* row = new QTreeWidgetItem(cat, {i.label, i.value});
                row->setToolTip(1, i.value);
            }
            return;
        }
}

void MainWindow::civilZoom(const QString& key, bool select)
{
    Box box;
    std::vector<quint64> ids;
    const double ppm = m_view->pixelsPerMeter();
    for (const auto& [id, e] : m_doc->entities())
        if (!e->xinfo.isEmpty() && (e->xinfo == key || landxml::fileOfTag(e->xinfo) == key)) {
            box.add(e->bounds(ppm));
            ids.push_back(id);
        }
    if (box.minX <= box.maxX)
        m_view->zoomToBox(box);
    if (select) {
        m_doc->clearSelection();
        m_doc->select(ids);
    }
}

void MainWindow::civilReport(int kind, const QString& title)
{
    // Relatório (Toolbox): uma tabela com as informações de cada objeto do tipo.
    QStringList cols;
    std::vector<QStringList> rows;
    for (const auto& [id, e] : m_doc->entities()) {
        if (e->type() != EntityType::Civil || int(static_cast<const CivilEntity&>(*e).kind) != kind)
            continue;
        const auto& c = static_cast<const CivilEntity&>(*e);
        QStringList row(cols.size());
        for (const CivilEntity::Info& i : c.info) {
            int k = int(cols.indexOf(i.label));
            if (k < 0) {
                cols << i.label;
                row << QString();
                k = int(cols.size()) - 1;
            }
            row[k] = i.value;
        }
        rows.push_back(row);
    }
    if (rows.empty()) {
        m_commandLine->print(tr("%1: there are no objects of this type in the drawing.").arg(title));
        return;
    }
    auto* dlg = new QDialog(this);
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    dlg->setWindowTitle(title);
    dlg->resize(900, 520);
    auto* table = new QTableWidget(int(rows.size()), int(cols.size()), dlg);
    table->setHorizontalHeaderLabels(cols);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    for (int r = 0; r < int(rows.size()); ++r)
        for (int c = 0; c < int(cols.size()); ++c)
            table->setItem(r, c, new QTableWidgetItem(rows[size_t(r)].value(c)));
    table->resizeColumnsToContents();
    auto* save = new QPushButton(tr("Save as CSV..."), dlg);
    connect(save, &QPushButton::clicked, dlg, [this, dlg, cols, rows, title] {
        const QString path = QFileDialog::getSaveFileName(dlg, tr("Save Report"), QDir(lastFolder()).filePath(title + QStringLiteral(".csv")),
                                                          tr("CSV (*.csv)"));
        if (path.isEmpty())
            return;
        QFile f(path);
        if (!f.open(QIODevice::WriteOnly | QIODevice::Text)) {
            m_commandLine->print(tr("Could not write %1.").arg(QDir::toNativeSeparators(path)));
            return;
        }
        auto csv = [](QStringList l) {
            for (QString& s : l)
                s = QLatin1Char('"') + QString(s).replace(QLatin1Char('"'), QStringLiteral("\"\"")) + QLatin1Char('"');
            return l.join(QLatin1Char(';'));
        };
        QByteArray out = "\xEF\xBB\xBF" + csv(cols).toUtf8() + '\n';
        for (const QStringList& r : rows)
            out += csv(r).toUtf8() + '\n';
        f.write(out);
        m_commandLine->print(tr("Report saved: %1").arg(QDir::toNativeSeparators(path)));
    });
    auto* lay = new QVBoxLayout(dlg);
    lay->addWidget(table, 1);
    auto* bar = new QHBoxLayout;
    bar->addStretch();
    bar->addWidget(save);
    lay->addLayout(bar);
    dlg->show();
}

void MainWindow::refreshCivil()
{
    m_civilRefreshQueued = false;
    if (!m_prospectorDock)
        return;
    const auto& civil = m_doc->civilData();
    // LandXML mudou? (compara pelo compartilhamento dos dados: sem ler megabytes a cada mudança do desenho)
    auto same = [](const std::map<QString, QByteArray>& a, const std::map<QString, QByteArray>& b) {
        if (a.size() != b.size())
            return false;
        for (auto i = a.begin(), j = b.begin(); i != a.end(); ++i, ++j)
            if (i->first != j->first || (i->second.constData() != j->second.constData() && i->second != j->second))
                return false;
        return true;
    };
    if (!same(civil, m_civilShown)) {
        m_civilShown = civil;
        ++m_civilVersion;
        refreshCivilSettings();
    }
    // A árvore só é feita com o painel aberto (abrir o painel a atualiza).
    if (!m_prospectorDock->isVisible())
        return;
    // Objetos de civil do desenho (a árvore só é refeita quando eles mudam).
    std::vector<std::pair<quint64, const CivilEntity*>> objs;
    QString signature = currentDocName();
    for (const auto& [id, e] : m_doc->entities())
        if (e->type() == EntityType::Civil) {
            objs.push_back({id, static_cast<const CivilEntity*>(e.get())});
            signature += e->xinfo + QLatin1Char('\n');
        }
    signature += QStringLiteral("#%1").arg(m_civilVersion);
    if (signature == m_civilSignature)
        return;
    m_civilSignature = signature;

    // Árvore como no Civil 3D: o desenho e os seus objetos de civil.
    QSet<QString> expanded;
    std::function<void(QTreeWidgetItem*, const QString&)> remember = [&](QTreeWidgetItem* it, const QString& path) {
        const QString p = path + QLatin1Char('/') + it->text(0);
        if (it->isExpanded())
            expanded.insert(p);
        for (int i = 0; i < it->childCount(); ++i)
            remember(it->child(i), p);
    };
    for (int i = 0; i < m_prospector->topLevelItemCount(); ++i)
        remember(m_prospector->topLevelItem(i), QString());
    const bool first = m_prospector->topLevelItemCount() == 0;
    m_prospector->clear();

    auto* drawing = new QTreeWidgetItem(m_prospector, {currentDocName()});
    drawing->setIcon(0, Icons::get(QStringLiteral("dxffile")));
    QFont bold = drawing->font(0);
    bold.setBold(true);
    drawing->setFont(0, bold);
    auto* points = node(drawing, tr("Points"), "civ_points");
    auto* groups = node(drawing, tr("Point Groups"), "civ_pointgroup");
    auto* clouds = node(drawing, tr("Point Clouds"), "civ_points");
    auto* surfaces = node(drawing, tr("Surfaces"), "civ_surface");
    auto* alignments = node(drawing, tr("Alignments"), "civ_alignment");
    auto* centerline = node(alignments, tr("Centerline Alignments"), "civ_alignment");
    auto* offsetAl = node(alignments, tr("Offset Alignments"), "civ_alignment");
    auto* curbAl = node(alignments, tr("Curb Return Alignments"), "civ_alignment");
    auto* railAl = node(alignments, tr("Rail Alignments"), "civ_alignment");
    auto* miscAl = node(alignments, tr("Miscellaneous Alignments"), "civ_alignment");
    auto* sites = node(drawing, tr("Sites"), "civ_parcel");
    auto* catchments = node(drawing, tr("Catchments"), "civ_hydrology");
    auto* pipeNets = node(drawing, tr("Pipe Networks"), "civ_pipes");
    auto* networks = node(pipeNets, tr("Networks"), "civ_pipes");
    auto* pressure = node(drawing, tr("Pressure Networks"), "civ_pipes");
    auto* culvertsNode = node(drawing, tr("Culverts"), "civ_culvert");
    auto* surfaceDrains = node(drawing, tr("Surface Drainage"), "civ_gutter");
    auto* corridors = node(drawing, tr("Corridors"), "civ_corridor");
    auto* assemblies = node(drawing, tr("Assemblies"), "civ_assembly");
    auto* subassemblies = node(drawing, tr("Subassemblies"), "civ_assembly");
    auto* intersections = node(drawing, tr("Intersections"), "civ_intersection");
    auto* surveyNode = node(drawing, tr("Survey"), "civ_survey");
    auto* viewFrames = node(drawing, tr("View Frame Groups"), "civ_profileview");

    auto objectItem = [&](QTreeWidgetItem* parent, const CivilEntity& c, const char* icon, const QString& detail) {
        QTreeWidgetItem* item = node(parent, c.name, icon, detail);
        item->setData(0, kKeyRole, c.xinfo);
        item->setData(0, kFileRole, c.file);
        return item;
    };
    auto infoOf = [](const CivilEntity& c, const QString& label) {
        for (const CivilEntity::Info& i : c.info)
            if (i.label == label)
                return i.value;
        return QString();
    };
    std::map<QString, QTreeWidgetItem*> groupItems, siteItems, netItems;
    // Site: alinhamentos, feature lines, gradings e lotes (como no Civil 3D).
    auto siteItem = [&](const QString& site) {
        QTreeWidgetItem*& si = siteItems[site];
        if (!si) {
            si = node(sites, site, "civ_parcel");
            finishCollection(node(si, tr("Alignments"), "civ_alignment"));
            node(si, tr("Feature Lines"), "civ_featureline");
            node(si, tr("Grading Groups"), "civ_grading");
            node(si, tr("Parcels"), "civ_parcel");
        }
        return si;
    };
    for (const auto& [id, cp] : objs) {
        const CivilEntity& c = *cp;
        switch (c.kind) {
        case CivilEntity::Kind::Point: {
            objectItem(points, c, "civ_points",
                       QStringLiteral("N %1  E %2  Z %3  %4")
                           .arg(infoOf(c, tr("Northing")), infoOf(c, tr("Easting")), infoOf(c, tr("Point elevation")), infoOf(c, tr("Raw description"))));
            const QString g = infoOf(c, tr("Point group")).isEmpty() ? c.file : infoOf(c, tr("Point group"));
            QTreeWidgetItem*& gi = groupItems[g];
            if (!gi) {
                gi = node(groups, g, "civ_pointgroup");
                gi->setData(0, kKeyRole, landxml::tag(c.file));
                gi->setData(0, kFileRole, c.file);
            }
            break;
        }
        case CivilEntity::Kind::Surface: {
            QTreeWidgetItem* s = objectItem(surfaces, c, "civ_surface",
                                            tr("TIN surface: %1 points, %2 triangles")
                                                .arg(infoOf(c, tr("Number of points")), infoOf(c, tr("Number of triangles"))));
            QTreeWidgetItem* defn = node(s, tr("Definition"), "civ_contours");
            for (const QString& t : {tr("Breaklines"), tr("Contours"), tr("DEM Files"), tr("Drawing Objects"), tr("Edits"), tr("Point Files"),
                                     tr("Point Groups"), tr("Point Survey Queries")})
                finishCollection(node(defn, t));
            finishCollection(node(s, tr("Masks")));
            finishCollection(node(s, tr("Watersheds")));
            break;
        }
        case CivilEntity::Kind::Alignment: {
            // Cada tipo no seu grupo (Centerline, Offset, Curb Return, Rail, Miscellaneous).
            QTreeWidgetItem* parent = centerline;
            if (const auto d = civil.find(c.file); d != civil.end()) {
                const QString t = civilstyle::objectStyle(d->second).type;
                parent = t == QLatin1String("Offset")        ? offsetAl
                         : t == QLatin1String("Curb Return") ? curbAl
                         : t == QLatin1String("Rail")        ? railAl
                         : t == QLatin1String("Miscellaneous") ? miscAl
                                                               : centerline;
            }
            QTreeWidgetItem* a = objectItem(parent, c, "civ_alignment",
                                            tr("Length %1, stations %2 to %3")
                                                .arg(infoOf(c, tr("Length")), infoOf(c, tr("Start station")), infoOf(c, tr("End station"))));
            QTreeWidgetItem* profiles = node(a, tr("Profiles"), "civ_profile");
            for (const CivilEntity::Info& i : c.info)
                if (i.category == tr("Profiles") && i.label != tr("Profiles") && i.label != tr("Maximum grade")) {
                    QTreeWidgetItem* p = node(profiles, i.label, "civ_profile", i.value);
                    p->setData(0, kKeyRole, c.xinfo);
                    p->setData(0, kFileRole, c.file);
                }
            finishCollection(profiles);
            finishCollection(node(a, tr("Profile Views"), "civ_profileview"));
            finishCollection(node(a, tr("Sample Line Groups"), "civ_samplelines"));
            break;
        }
        case CivilEntity::Kind::Parcel: {
            const QString site = infoOf(c, tr("Site")).isEmpty() ? tr("Site 1") : infoOf(c, tr("Site"));
            QTreeWidgetItem* parcels = siteItem(site)->child(3);
            objectItem(parcels, c, "civ_parcel", tr("Area %1, perimeter %2").arg(infoOf(c, tr("Area")), infoOf(c, tr("Perimeter"))));
            break;
        }
        case CivilEntity::Kind::Pipe:
        case CivilEntity::Kind::Structure: {
            const QString net = infoOf(c, tr("Network")).isEmpty() ? c.file : infoOf(c, tr("Network"));
            QTreeWidgetItem*& ni = netItems[net];
            if (!ni) {
                ni = node(networks, net, "civ_pipes");
                ni->setData(0, kKeyRole, landxml::tag(c.file));
                ni->setData(0, kFileRole, c.file);
                node(ni, tr("Pipes"), "civ_pipes");
                node(ni, tr("Structures"), "civ_pipes");
            }
            if (c.kind == CivilEntity::Kind::Pipe)
                objectItem(ni->child(0), c, "civ_pipes",
                           tr("%1 to %2, %3, slope %4")
                               .arg(infoOf(c, tr("Start structure")), infoOf(c, tr("End structure")), infoOf(c, tr("Inner diameter")),
                                    infoOf(c, tr("Slope"))));
            else
                objectItem(ni->child(1), c, "civ_pipes",
                           tr("rim %1, sump %2").arg(infoOf(c, tr("Rim elevation")), infoOf(c, tr("Sump elevation"))));
            break;
        }
        case CivilEntity::Kind::Culvert: {
            QString detail;
            for (const CivilEntity::Info& i : c.info)
                if (i.label == QCoreApplication::translate("drainage", "Device") || i.label == QCoreApplication::translate("drainage", "Station")
                    || i.label == QCoreApplication::translate("drainage", "Status"))
                    detail += (detail.isEmpty() ? QString() : QStringLiteral(", ")) + i.value;
            objectItem(culvertsNode, c, "civ_culvert", detail);
            break;
        }
        case CivilEntity::Kind::SurfaceDrain:
            objectItem(surfaceDrains, c, "civ_gutter",
                       (QStringList{infoOf(c, QCoreApplication::translate("drainage", "Description")),
                                    infoOf(c, QCoreApplication::translate("drainage", "Length (m)"))}
                            .filter(QRegularExpression(QStringLiteral("."))))
                           .join(QStringLiteral(", ")));
            break;
        case CivilEntity::Kind::Other: {
            // Feature lines e gradings: no site da feature line.
            const QString fl = QStringLiteral("Feature Lines - "), gd = QStringLiteral("Grading - ");
            if (c.file.startsWith(fl)) {
                objectItem(siteItem(c.file.mid(fl.size()).chopped(4))->child(1), c, "civ_featureline",
                           tr("Length %1").arg(c.info.size() > 3 ? c.info[3].value : QString()));
            } else if (c.file.startsWith(QLatin1String("Corridor - "))) {
                objectItem(corridors, c, "civ_corridor", c.info.size() > 1 ? c.info[1].value : QString());
            } else if (c.file.startsWith(QLatin1String("Assembly - "))) {
                objectItem(assemblies, c, "civ_assembly", QString());
            } else if (c.file.startsWith(QLatin1String("Intersection - "))) {
                objectItem(intersections, c, "civ_intersection", QString());
            } else if (c.file.startsWith(QLatin1String("Survey - "))) {
                objectItem(surveyNode, c, "civ_survey", c.info.size() > 1 ? tr("%1 stations").arg(c.info[1].value) : QString());
            } else if (c.file.startsWith(gd)) {
                QString site = tr("Site 1");
                if (const auto d = civil.find(c.file); d != civil.end()) {
                    grading::Grading g;
                    if (grading::gradingOf(d->second, g) && g.featureFile.startsWith(fl))
                        site = g.featureFile.mid(fl.size()).chopped(4);
                }
                objectItem(siteItem(site)->child(2), c, "civ_grading", c.info.size() > 2 ? c.info[2].value : QString());
            }
            break;
        }
        }
    }
    for (auto& [n, ni] : netItems) {
        finishCollection(ni->child(0));
        finishCollection(ni->child(1));
    }
    for (auto& [n, si] : siteItems)
        for (int k = 1; k <= 3; ++k)
            finishCollection(si->child(k));
    for (QTreeWidgetItem* c : {points, groups, clouds, surfaces, centerline, offsetAl, curbAl, railAl, miscAl, sites, catchments, networks,
                               pressure, culvertsNode, surfaceDrains, corridors, assemblies, subassemblies, intersections, surveyNode, viewFrames})
        finishCollection(c);
    finishCollection(alignments);
    finishCollection(pipeNets);
    alignments->setText(1, QString::number(centerline->childCount() + offsetAl->childCount() + curbAl->childCount() + railAl->childCount()
                                           + miscAl->childCount()));
    pipeNets->setText(1, QString::number(networks->childCount()));

    // Linked Data: objetos compartilhados com outros desenhos (MainWindowLinkedData.cpp).
    fillLinkedTree();
    QTreeWidgetItem* linked = m_prospector->topLevelItem(m_prospector->topLevelItemCount() - 1);

    // Volta o que estava aberto (na primeira vez: o desenho e os grupos com objetos).
    std::function<void(QTreeWidgetItem*, const QString&)> restore = [&](QTreeWidgetItem* it, const QString& path) {
        const QString p = path + QLatin1Char('/') + it->text(0);
        if (first ? (it == drawing || it == alignments || it == centerline || it == pipeNets || it == networks || it == sites
                     || it == surfaces || it == linked)
                  : expanded.contains(p))
            it->setExpanded(true);
        for (int i = 0; i < it->childCount(); ++i)
            restore(it->child(i), p);
    };
    restore(drawing, QString());
    restore(linked, QString());
    if (first) {
        drawing->setExpanded(true);
        linked->setExpanded(true);
    }
    m_explorerInfo->clear();
}

// ---------------------------------------------------------------- File > Export

void MainWindow::exportDrawing(const QString& format, QString path)
{
    path = path.trimmed();
    if (path.size() >= 2 && path.startsWith(QLatin1Char('"')) && path.endsWith(QLatin1Char('"')))
        path = path.mid(1, path.size() - 2);
    struct Kind
    {
        QString key, filter, ext;
    };
    const std::vector<Kind> kinds = {
        {QStringLiteral("DXF"), tr("DXF drawing (*.dxf)"), QStringLiteral("dxf")},
        {QStringLiteral("STEP"), tr("STEP, 3D solids (*.step *.stp)"), QStringLiteral("step")},
        {QStringLiteral("STL"), tr("STL, 3D solids and surfaces (*.stl)"), QStringLiteral("stl")},
        {QStringLiteral("IFC"), tr("IFC 4, BIM (*.ifc)"), QStringLiteral("ifc")},
        {QStringLiteral("LANDXML"), tr("LandXML, civil data (*.xml)"), QStringLiteral("xml")},
        {QStringLiteral("CIVIL3D"), tr("Civil 3D: DXF + LandXML (*.dxf)"), QStringLiteral("dxf")}};
    QString key = format.toUpper();
    const QString base = m_filePath.isEmpty() ? QDir(lastFolder()).filePath(QFileInfo(currentDocName()).completeBaseName())
                                              : QFileInfo(m_filePath).absolutePath() + QLatin1Char('/') + QFileInfo(m_filePath).completeBaseName();
    if (path.isEmpty()) {
        QStringList filters;
        QString selected;
        for (const Kind& k : kinds)
            if (key.isEmpty() || k.key == key) {
                filters << k.filter;
                if (selected.isEmpty())
                    selected = k.filter;
            }
        const Kind& first = *std::find_if(kinds.begin(), kinds.end(), [&](const Kind& k) { return key.isEmpty() || k.key == key; });
        path = QFileDialog::getSaveFileName(this, key == QLatin1String("CIVIL3D") ? tr("Export to Civil 3D") : tr("Export"),
                                            base + QLatin1Char('.') + first.ext, filters.join(QStringLiteral(";;")), &selected);
        if (path.isEmpty())
            return;
        for (const Kind& k : kinds)
            if (k.filter == selected)
                key = k.key;
    }
    if (key.isEmpty()) {
        const QString ext = QFileInfo(path).suffix().toLower();
        key = ext == QLatin1String("stp") || ext == QLatin1String("step") ? QStringLiteral("STEP")
              : ext == QLatin1String("stl")                               ? QStringLiteral("STL")
              : ext == QLatin1String("ifc")                               ? QStringLiteral("IFC")
              : ext == QLatin1String("xml")                               ? QStringLiteral("LANDXML")
                                                                          : QStringLiteral("DXF");
    }
    for (const Kind& k : kinds)
        if (k.key == key && QFileInfo(path).suffix().isEmpty())
            path += QLatin1Char('.') + k.ext;
    path = QFileInfo(path).absoluteFilePath();
    const QString shown = QDir::toNativeSeparators(path);
    auto landXml = [this] {
        std::vector<QByteArray> items;
        for (const auto& [file, xml] : m_doc->civilData())
            items.push_back(xml);
        return landxml::merge(items);
    };
    auto writeBytes = [](const QString& p, const QByteArray& data) {
        QFile f(p);
        return f.open(QIODevice::WriteOnly) && f.write(data) == data.size();
    };
    QString error;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    if (key == QLatin1String("DXF")) {
        if (writeDxfFile(path, *m_doc, &error, dxfDefaultVersion()))
            m_commandLine->print(tr("Exported %1 (%2).").arg(shown, dxfVersionLabel(dxfDefaultVersion())));
        else
            m_commandLine->print(tr("Could not export %1: %2").arg(shown, error));
    } else if (key == QLatin1String("STL")) {
        const int n = export3d::writeStl(path, *m_doc, &error);
        m_commandLine->print(n > 0 ? tr("Exported %1: %2 triangles.").arg(shown).arg(n) : tr("Could not export %1: %2").arg(shown, error));
    } else if (key == QLatin1String("IFC")) {
        const int n = export3d::writeIfc(path, *m_doc, QFileInfo(path).completeBaseName(), &error);
        m_commandLine->print(n > 0 ? tr("Exported %1: %n object(s) (IFC 4).", nullptr, n).arg(shown) : tr("Could not export %1: %2").arg(shown, error));
    } else if (key == QLatin1String("STEP")) {
        const int n = export3d::writeStep(path, *m_doc, &error);
        m_commandLine->print(n > 0 ? tr("Exported %1: %n solid(s) (STEP AP214, exact shape).", nullptr, n).arg(shown)
                                   : tr("Could not export %1: %2").arg(shown, error));
    } else if (key == QLatin1String("LANDXML")) {
        if (!layerstd::hasCivil(m_doc->civilData()))
            m_commandLine->print(tr("There is no civil data (LandXML) in this drawing."));
        else if (writeBytes(path, landXml()))
            m_commandLine->print(tr("Exported %1 (LandXML).").arg(shown));
        else
            m_commandLine->print(tr("Could not export %1.").arg(shown));
    } else if (key == QLatin1String("CIVIL3D")) {
        // O desenho em DXF e os dados de civil num LandXML com o mesmo nome, lado a lado.
        if (!path.endsWith(QLatin1String(".dxf"), Qt::CaseInsensitive))
            path = QFileInfo(path).absolutePath() + QLatin1Char('/') + QFileInfo(path).completeBaseName() + QStringLiteral(".dxf");
        const QString xml = QFileInfo(path).absolutePath() + QLatin1Char('/') + QFileInfo(path).completeBaseName() + QStringLiteral(".xml");
        setDxfCulvertSolids(true); // bocas e berços dos bueiros como MESH; os tubos vão no LandXML
        const bool dxfOk = writeDxfFile(path, *m_doc, &error, DxfVersion::R2018);
        setDxfCulvertSolids(false);
        if (!dxfOk) {
            m_commandLine->print(tr("Could not export %1: %2").arg(QDir::toNativeSeparators(path), error));
        } else {
            m_commandLine->print(tr("Exported %1 (AutoCAD 2018 DXF).").arg(QDir::toNativeSeparators(path)));
            if (layerstd::hasCivil(m_doc->civilData()) && writeBytes(xml, landXml()))
                m_commandLine->print(tr("Exported %1 (LandXML). In Civil 3D: open the DXF, then Insert > LandXML and choose this file "
                                        "to bring the alignments, profiles and surfaces as Civil 3D objects.")
                                         .arg(QDir::toNativeSeparators(xml)));
        }
    }
    QApplication::restoreOverrideCursor();
}

// ---------------------------------------------------------------- Espaço de trabalho InfoModel 3D

// Comandos de civil que já têm botão mas ainda estão sendo construídos.
bool MainWindow::isCivilPending(const QString& name) const
{
    static const QStringList pending = {
        // Pontos, superfícies, alinhamentos e perfis já funcionam (MainWindowCivilTools.cpp).
        "CREATENETWORK", "EDITNETWORK", "DESIGNCHECKS", "VOLUMESDASHBOARD", "COMPUTEMATERIALS", "QUANTITYTAKEOFF",
        // Drenagem (DNIT IPR-736)
        };
    return pending.contains(name);
}

void MainWindow::createCivilRibbon()
{
    auto ic = [](const char* name) { return Icons::get(QString::fromLatin1(name)); };
    auto run = [this](const char* command) {
        const QString c = QString::fromLatin1(command);
        return [this, c] { runFromMenu(c); };
    };
    // Botão grande com lista (a primeira opção roda no clique; as outras ficam no menu), como no Civil 3D.
    auto dropdown = [this, ic](RibbonPanel* panel, const QString& text, const char* icon, const QString& tip,
                               const std::vector<std::pair<QString, const char*>>& items, bool large = true) {
        QToolButton* b = large ? panel->addLarge(ic(icon), text, tip, [] {}) : panel->addSmall(ic(icon), text, tip, [] {});
        QObject::disconnect(b, &QToolButton::clicked, nullptr, nullptr);
        const QString first = QString::fromLatin1(items.front().second);
        connect(b, &QToolButton::clicked, this, [this, first] { runFromMenu(first); });
        auto* menu = new QMenu(b);
        for (const auto& [label, cmd] : items) {
            const QString c = QString::fromLatin1(cmd);
            menu->addAction(label, this, [this, c] { runFromMenu(c); });
        }
        b->setMenu(menu);
        b->setPopupMode(QToolButton::MenuButtonPopup);
        return b;
    };

    // ---------------------------------------------------------------- Home
    const QString home = QStringLiteral("CivHome");
    RibbonPanel* palettes = m_ribbon->addPanel(home, tr("Palettes"));
    palettes->addLarge(ic("civ_toolspace"), tr("Project Explorer"), tr("Project Explorer: the civil objects of the drawing, settings and reports (PROJECTEXPLORER)"),
                       run("PROJECTEXPLORER"));
    palettes->addSmall(ic("properties"), tr("Properties"), tr("Properties palette (PROPERTIES)"), run("PROPERTIES"));
    palettes->addSmall(ic("layers"), tr("Layers"), tr("Layer Properties Manager (LAYER)"), run("LAYER"));

    RibbonPanel* ground = m_ribbon->addPanel(home, tr("Create Ground Data"));
    dropdown(ground, tr("Points"), "civ_points", tr("Create COGO points (CREATEPOINTS)"),
             {{tr("Point Creation Tools"), "CREATEPOINTS"}, {tr("Points from File"), "IMPORTPOINTS"},
              {tr("Create Point Group"), "CREATEPOINTGROUP"}, {tr("Import LandXML..."), "LANDXMLIN"}});
    dropdown(ground, tr("Surfaces"), "civ_surface", tr("Create a TIN surface (CREATESURFACE)"),
             {{tr("Create Surface"), "CREATESURFACE"}, {tr("Create Surface from Points"), "CREATESURFACEFROMPOINTS"},
              {tr("Import Surface from LandXML..."), "LANDXMLIN"}});
    ground->addSmall(ic("civ_survey"), tr("Survey"), tr("Survey tools (SURVEYTOOLS)"), run("SURVEYTOOLS"));
    ground->addSmall(ic("civ_featureline"), tr("Feature Line"), tr("Create feature lines from objects (CREATEFEATURELINES)"), run("CREATEFEATURELINES"));
    ground->addSmall(ic("civ_grading"), tr("Grading"), tr("Grading creation tools (GRADINGTOOLS)"), run("GRADINGTOOLS"));

    RibbonPanel* design = m_ribbon->addPanel(home, tr("Create Design"));
    dropdown(design, tr("Alignment"), "civ_alignment", tr("Alignment creation tools (CREATEALIGNMENTLAYOUT)"),
             {{tr("Alignment Creation Tools"), "CREATEALIGNMENTLAYOUT"}, {tr("Create Alignment from Objects"), "CREATEALIGNMENTENTITIES"},
              {tr("Create Offset Alignment"), "CREATEOFFSETALIGNMENT"}});
    dropdown(design, tr("Profile"), "civ_profile", tr("Create a profile from a surface (CREATEPROFILEFROMSURFACE)"),
             {{tr("Create Surface Profile"), "CREATEPROFILEFROMSURFACE"}, {tr("Profile Creation Tools"), "CREATEPROFILELAYOUT"}});
    design->addLarge(ic("civ_corridor"), tr("Corridor"), tr("Create a corridor (CREATECORRIDOR)"), run("CREATECORRIDOR"));
    design->addSmall(ic("civ_intersection"), tr("Intersections"), tr("Create an intersection (CREATEINTERSECTION)"), run("CREATEINTERSECTION"));
    design->addSmall(ic("civ_assembly"), tr("Assembly"), tr("Create an assembly (CREATEASSEMBLY)"), run("CREATEASSEMBLY"));
    design->addSmall(ic("civ_pipes"), tr("Pipe Network"), tr("Pipe network creation tools (CREATENETWORK)"), run("CREATENETWORK"));
    dropdown(design, tr("Parcel"), "civ_parcel", tr("Parcel creation tools (CREATEPARCELBYLAYOUT)"),
             {{tr("Parcel Creation Tools"), "CREATEPARCELBYLAYOUT"}, {tr("Create Parcel from Objects"), "CREATEPARCELFROMOBJECTS"}}, false);

    RibbonPanel* views = m_ribbon->addPanel(home, tr("Profile & Section Views"));
    views->addLarge(ic("civ_profileview"), tr("Profile View"), tr("Create a profile view (CREATEPROFILEVIEW)"), run("CREATEPROFILEVIEW"));
    views->addSmall(ic("civ_samplelines"), tr("Sample Lines"), tr("Create sample lines along an alignment (CREATESAMPLELINES)"), run("CREATESAMPLELINES"));
    dropdown(views, tr("Section Views"), "civ_sectionview", tr("Create section views (CREATESECTIONVIEW)"),
             {{tr("Create Section View"), "CREATESECTIONVIEW"}, {tr("Create Multiple Views"), "CREATEMULTIPLESECTIONVIEW"}}, false);

    RibbonPanel* draw = m_ribbon->addPanel(home, tr("Draw"));
    draw->addSmall(ic("line"), QString(), tr("Line (LINE)"), run("LINE"));
    draw->addSmall(ic("pline"), QString(), tr("Polyline (PLINE)"), run("PLINE"));
    draw->addSmall(ic("circle"), QString(), tr("Circle (CIRCLE)"), run("CIRCLE"));
    draw->addSmall(ic("arc"), QString(), tr("Arc (ARC)"), run("ARC"));
    draw->addSmall(ic("rect"), QString(), tr("Rectangle (RECTANG)"), run("RECTANG"));
    draw->addSmall(ic("hatch"), QString(), tr("Hatch (HATCH)"), run("HATCH"));
    RibbonPanel* modify = m_ribbon->addPanel(home, tr("Modify"));
    modify->addSmall(ic("move"), QString(), tr("Move (MOVE)"), run("MOVE"));
    modify->addSmall(ic("copy"), QString(), tr("Copy (COPY)"), run("COPY"));
    modify->addSmall(ic("rotate"), QString(), tr("Rotate (ROTATE)"), run("ROTATE"));
    modify->addSmall(ic("trim"), QString(), tr("Trim (TRIM)"), run("TRIM"));
    modify->addSmall(ic("offset"), QString(), tr("Offset (OFFSET)"), run("OFFSET"));
    modify->addSmall(ic("erase"), QString(), tr("Erase (ERASE)"), run("ERASE"));

    // ---------------------------------------------------------------- Insert
    const QString insert = QStringLiteral("CivInsert");
    RibbonPanel* import = m_ribbon->addPanel(insert, tr("Import"));
    import->addLarge(ic("civ_landxmlin"), tr("LandXML"), tr("Import LandXML: alignments, profiles, surfaces, points, parcels, pipe networks (LANDXMLIN)"),
                     run("LANDXMLIN"));
    import->addLarge(ic("civ_points"), tr("Points from File"), tr("Import points from a text file (IMPORTPOINTS)"), run("IMPORTPOINTS"));
    import->addLarge(Icons::get(QStringLiteral("mapimport")), tr("Map Import"), tr("Import Shapefile, GeoPackage, KML/KMZ, GeoJSON and GPX with their data (MAPIMPORT)"), run("MAPIMPORT"));
    import->addLarge(Icons::get(QStringLiteral("mapexport")), tr("Map Export"), tr("Export to Shapefile, GeoPackage, KML/KMZ or GeoJSON (MAPEXPORT)"), run("MAPEXPORT"));
    import->addLarge(Icons::get(QStringLiteral("mapiinsert")), tr("Map Image"), tr("Insert georeferenced images at their coordinates: GeoTIFF, world file, ECW (MAPIINSERT)"), run("MAPIINSERT"));
    RibbonPanel* data = m_ribbon->addPanel(insert, tr("Linked Data"));
    data->addSmall(ic("civ_shortcut"), tr("Create Linked Data"), tr("Share objects with other drawings (CREATELINKEDDATA)"), run("CREATELINKEDDATA"));
    data->addSmall(ic("civ_landxmlin"), tr("Create Reference"), tr("Bring shared objects to this drawing (CREATEREFERENCE)"), run("CREATEREFERENCE"));
    data->addSmall(ic("civ_toolspace"), tr("Synchronize"), tr("Update the referenced objects (SYNCLINKEDDATA)"), run("SYNCLINKEDDATA"));
    data->addSmall(ic("civ_folder"), tr("Project Folder"), tr("Folder shared by the team (SETPROJECTFOLDER)"), run("SETPROJECTFOLDER"));
    RibbonPanel* location = m_ribbon->addPanel(insert, tr("Location"));
    location->addLarge(ic("civ_geolocation"), tr("Set Location"), tr("Geographic location and map (GEOGRAPHICLOCATION)"), run("GEOGRAPHICLOCATION"));
    location->addSmall(ic("coordsys"), tr("Coordinate System"), tr("Drawing coordinate system (COORDSYS)"), run("COORDSYS"));
    RibbonPanel* reference = m_ribbon->addPanel(insert, tr("Reference"));
    reference->addLarge(ic("xattach"), tr("Attach"), tr("Attach a reference drawing or image (XATTACH)"), run("XATTACH"));
    RibbonPanel* block = m_ribbon->addPanel(insert, tr("Block"));
    block->addLarge(ic("insert"), tr("Insert"), tr("Insert a block (INSERT)"), run("INSERT"));

    // ---------------------------------------------------------------- Annotate
    const QString annotate = QStringLiteral("CivAnnotate");
    RibbonPanel* labels = m_ribbon->addPanel(annotate, tr("Labels & Tables"));
    labels->addLarge(ic("civ_labels"), tr("Add Labels"), tr("Label alignments, profiles, surfaces, points, parcels (ADDLABELS)"), run("ADDLABELS"));
    labels->addLarge(ic("civ_tables"), tr("Add Tables"), tr("Tables of points, segments, parcels (ADDTABLES)"), run("ADDTABLES"));
    RibbonPanel* dims = m_ribbon->addPanel(annotate, tr("Dimensions"));
    dims->addLarge(ic("dimlinear"), tr("Dimension"), tr("Dimension (DIM)"), run("DIM"));
    RibbonPanel* text = m_ribbon->addPanel(annotate, tr("Text"));
    text->addLarge(ic("text"), tr("Multiline Text"), tr("Multiline text (MTEXT)"), run("MTEXT"));
    RibbonPanel* leaders = m_ribbon->addPanel(annotate, tr("Leaders"));
    leaders->addLarge(ic("mleader"), tr("Multileader"), tr("Multileader (MLEADER)"), run("MLEADER"));
    RibbonPanel* tbl = m_ribbon->addPanel(annotate, tr("Table"));
    tbl->addLarge(ic("table"), tr("Table"), tr("Table (TABLE)"), run("TABLE"));

    // ---------------------------------------------------------------- Modify
    const QString modTab = QStringLiteral("CivModify");
    RibbonPanel* mGround = m_ribbon->addPanel(modTab, tr("Ground Data"));
    mGround->addLarge(ic("civ_points"), tr("Point"), tr("Edit COGO points (EDITPOINTS)"), run("EDITPOINTS"));
    mGround->addLarge(ic("civ_pointgroup"), tr("Point Group"), tr("Edit point groups (EDITPOINTGROUP)"), run("EDITPOINTGROUP"));
    mGround->addLarge(ic("civ_surface"), tr("Surface"), tr("Edit a surface (EDITSURFACE)"), run("EDITSURFACE"));
    mGround->addSmall(ic("civ_featureline"), tr("Feature Line"), tr("Edit feature lines (EDITFEATURELINE)"), run("EDITFEATURELINE"));
    mGround->addSmall(ic("civ_grading"), tr("Grading"), tr("Edit gradings (EDITGRADING)"), run("EDITGRADING"));
    RibbonPanel* mDesign = m_ribbon->addPanel(modTab, tr("Design"));
    mDesign->addLarge(ic("civ_alignment"), tr("Alignment"), tr("Edit an alignment (EDITALIGNMENT)"), run("EDITALIGNMENT"));
    mDesign->addLarge(ic("civ_profile"), tr("Profile"), tr("Edit a profile (EDITPROFILE)"), run("EDITPROFILE"));
    mDesign->addSmall(ic("civ_profileview"), tr("Profile View"), tr("Edit a profile view (EDITPROFILEVIEW)"), run("EDITPROFILEVIEW"));
    mDesign->addSmall(ic("civ_parcel"), tr("Parcel"), tr("Edit parcels (EDITPARCEL)"), run("EDITPARCEL"));
    mDesign->addSmall(ic("civ_pipes"), tr("Pipe Network"), tr("Edit a pipe network (EDITNETWORK)"), run("EDITNETWORK"));
    mDesign->addSmall(ic("civ_corridor"), tr("Corridor"), tr("Edit a corridor (EDITCORRIDOR)"), run("EDITCORRIDOR"));
    mDesign->addSmall(ic("civ_assembly"), tr("Assembly"), tr("Edit an assembly (EDITASSEMBLY)"), run("EDITASSEMBLY"));
    mDesign->addSmall(ic("civ_intersection"), tr("Intersection"), tr("Edit an intersection (EDITINTERSECTION)"), run("EDITINTERSECTION"));
    mDesign->addSmall(ic("civ_samplelines"), tr("Sample Line"), tr("Edit sample lines (EDITSAMPLELINES)"), run("EDITSAMPLELINES"));
    mDesign->addSmall(ic("civ_sectionview"), tr("Section View"), tr("Edit section views (EDITSECTIONVIEW)"), run("EDITSECTIONVIEW"));
    RibbonPanel* mStyles = m_ribbon->addPanel(modTab, tr("Styles"));
    mStyles->addLarge(ic("properties"), tr("Object Styles"), tr("Styles of the civil objects: new, copy, edit, delete (CIVILSTYLES)"),
                      run("CIVILSTYLES"));
    mStyles->addSmall(ic("civ_alignment"), tr("Alignment Properties"), tr("Name, type, style and stations of an alignment (ALIGNMENTPROPERTIES)"),
                      run("ALIGNMENTPROPERTIES"));
    mStyles->addSmall(ic("properties"), tr("Object Style"), tr("Change the style of the selected civil object (OBJECTSTYLE)"), run("OBJECTSTYLE"));
    mStyles->addSmall(ic("properties"), tr("Edit Object Style"), tr("Edit the style of the selected civil object (EDITOBJECTSTYLE)"),
                      run("EDITOBJECTSTYLE"));
    mStyles->addSmall(ic("properties"), tr("Edit Labels"), tr("Label styles of the selected civil object: change, copy, edit (EDITLABELS)"),
                      run("EDITLABELS"));
    RibbonPanel* mModify = m_ribbon->addPanel(modTab, tr("Modify"));
    mModify->addSmall(ic("move"), tr("Move"), tr("Move (MOVE)"), run("MOVE"));
    mModify->addSmall(ic("copy"), tr("Copy"), tr("Copy (COPY)"), run("COPY"));
    mModify->addSmall(ic("rotate"), tr("Rotate"), tr("Rotate (ROTATE)"), run("ROTATE"));
    mModify->addSmall(ic("mirror"), tr("Mirror"), tr("Mirror (MIRROR)"), run("MIRROR"));
    mModify->addSmall(ic("scale"), tr("Scale"), tr("Scale (SCALE)"), run("SCALE"));
    mModify->addSmall(ic("erase"), tr("Erase"), tr("Erase (ERASE)"), run("ERASE"));

    // ---------------------------------------------------------------- Analyze
    const QString analyze = QStringLiteral("CivAnalyze");
    RibbonPanel* aGround = m_ribbon->addPanel(analyze, tr("Ground Data"));
    aGround->addLarge(ic("civ_contours"), tr("Surface Analysis"), tr("Elevations, slopes, watersheds (ANALYZESURFACE)"), run("ANALYZESURFACE"));
    RibbonPanel* aDesign = m_ribbon->addPanel(analyze, tr("Design"));
    aDesign->addLarge(ic("civ_alignment"), tr("Design Checks"), tr("Check alignments and profiles against criteria (DESIGNCHECKS)"), run("DESIGNCHECKS"));
    aDesign->addSmall(ic("civ_alignment"), tr("Superelevation"), tr("Calculate superelevation (SUPERELEVATION)"), run("SUPERELEVATION"));
    RibbonPanel* aVolumes = m_ribbon->addPanel(analyze, tr("Volumes and Materials"));
    aVolumes->addLarge(ic("civ_volumes"), tr("Volumes Dashboard"), tr("Cut and fill between surfaces (VOLUMESDASHBOARD)"), run("VOLUMESDASHBOARD"));
    aVolumes->addSmall(ic("civ_sectionview"), tr("Compute Materials"), tr("Earthwork volumes by sections (COMPUTEMATERIALS)"), run("COMPUTEMATERIALS"));
    aVolumes->addSmall(ic("civ_tables"), tr("Quantity Takeoff"), tr("Quantities report (QUANTITYTAKEOFF)"), run("QUANTITYTAKEOFF"));
    RibbonPanel* hydro = m_ribbon->addPanel(analyze, tr("Ground Data Analysis"));
    hydro->addSmall(ic("civ_hydrology"), tr("Water Drop"), tr("Path of water on a surface (WATERDROP)"), run("WATERDROP"));
    hydro->addSmall(ic("civ_hydrology"), tr("Catchment"), tr("Catchment area (CREATECATCHMENT)"), run("CREATECATCHMENT"));
    RibbonPanel* inquiry = m_ribbon->addPanel(analyze, tr("Inquiry"));
    inquiry->addLarge(ic("civ_inquiry"), tr("Inquiry Tool"), tr("Station, offset, elevation, angles (INQUIRYTOOL)"), run("INQUIRYTOOL"));
    inquiry->addLarge(ic("civ_alignment"), tr("Station Tracker"),
                      tr("Shows station, offset and elevation of the cursor on alignments, surfaces and profile views (STATIONTRACKER)"),
                      run("STATIONTRACKER"));
    inquiry->addSmall(ic("measure"), tr("Distance"), tr("Measure distance (DIST)"), run("DIST"));
    inquiry->addSmall(ic("measure"), tr("Area"), tr("Measure area (AREA)"), run("AREA"));
    inquiry->addSmall(ic("measure"), tr("List"), tr("Object information (LIST)"), run("LIST"));

    // ---------------------------------------------------------------- Drainage (drenagem, DNIT IPR-736)
    // Bueiros (OAC) como objetos paramétricos da biblioteca DNIT, verificação de recobrimento e nota de serviço.
    applyDrainageLanguage();
    const QString drainage = QStringLiteral("CivDrainage");
    RibbonPanel* oac = m_ribbon->addPanel(drainage, DrainageText::tr("Culverts"));
    dropdown(oac, DrainageText::tr("Pipe Culvert"), "civ_culvert", DrainageText::tr("Concrete pipe culvert on an alignment station: BSTC, BDTC, BTTC, DN 60 to 150 (CREATEPIPECULVERT)"),
             {{DrainageText::tr("Single Pipe Culvert (BSTC)"), "CREATEPIPECULVERT"}, {DrainageText::tr("Double Pipe Culvert (BDTC)"), "CREATEPIPECULVERT2"},
              {DrainageText::tr("Triple Pipe Culvert (BTTC)"), "CREATEPIPECULVERT3"}});
    dropdown(oac, DrainageText::tr("Box Culvert"), "civ_boxculvert", DrainageText::tr("Concrete box culvert, precast or cast in place: BSCC, BDCC, BTCC, 150x150 to 300x300 (CREATEBOXCULVERT)"),
             {{DrainageText::tr("Single Box Culvert (BSCC)"), "CREATEBOXCULVERT"}, {DrainageText::tr("Double Box Culvert (BDCC)"), "CREATEBOXCULVERT2"},
              {DrainageText::tr("Triple Box Culvert (BTCC)"), "CREATEBOXCULVERT3"}});
    dropdown(oac, DrainageText::tr("Headwalls"), "civ_headwall", DrainageText::tr("Culvert inlet and outlet: BNAR, BNAA, skewed BEAA 15, 30 and 45 degrees (CULVERTHEADWALL)"),
             {{DrainageText::tr("Straight Wings (BNAR)"), "CULVERTHEADWALL"}, {DrainageText::tr("Flared Wings (BNAA)"), "CULVERTHEADWALL"},
              {DrainageText::tr("Skewed Flared Wings (BEAA)"), "CULVERTHEADWALL"}}, false);
    oac->addSmall(ic("civ_bedding"), DrainageText::tr("Bedding"), DrainageText::tr("Concrete or granular bedding of the culvert (CULVERTBEDDING)"), run("CULVERTBEDDING"));
    oac->addSmall(ic("civ_collectorbox"), DrainageText::tr("Collector Box (CCT)"), DrainageText::tr("Stream collector box with concrete or steel grate (CREATECOLLECTORBOX)"),
                  run("CREATECOLLECTORBOX"));
    // Drenagem superficial: um botão grande (a biblioteca toda) e um por grupo do álbum.
    RibbonPanel* surf = m_ribbon->addPanel(drainage, DrainageText::tr("Surface Drainage"));
    surf->addLarge(ic("civ_gutter"), DrainageText::tr("Device Library"),
                   DrainageText::tr("Gutters, ditches, curbs, chutes, inlets and boxes of DNIT IPR-736: choose, draw point by point (SURFACEDRAINAGE)"), run("SURFACEDRAINAGE"));
    QStringList surfGroups;
    for (const surfdrain::Device& d : surfdrain::catalog())
        if (!surfGroups.contains(d.group))
            surfGroups << d.group;
    for (const QString& g : surfGroups)
        surf->addSmall(ic("civ_gutter"), g, DrainageText::tr("Library open at: %1").arg(g), [this, g] { runSurfaceDrainageCommand(QStringLiteral("SURFACEDRAINAGE"), g); });
    surf->addSmall(ic("civ_culvertlist"), DrainageText::tr("Surface Schedule"), DrainageText::tr("List of the surface drainage devices with lengths and quantities (SURFACEDRAINSCHEDULE)"),
                   run("SURFACEDRAINSCHEDULE"));
    surf->addSmall(ic("civ_editculvert"), DrainageText::tr("Edit Device"), DrainageText::tr("Edit the selected surface drainage device; double-click does the same (EDITSURFACEDRAIN)"),
                   run("EDITSURFACEDRAIN"));
    surf->addSmall(ic("civ_culvertsize"), DrainageText::tr("Size Devices"), DrainageText::tr("Replace the devices that do not meet their flow by the smallest one that does: the selected ones, or all (SURFACEDRAINSIZE)"),
                   run("SURFACEDRAINSIZE"));
    RibbonPanel* drLib = m_ribbon->addPanel(drainage, DrainageText::tr("Library"));
    drLib->addLarge(ic("civ_drainlib"), DrainageText::tr("DNIT Library"), DrainageText::tr("Drainage devices of DNIT IPR-736 with their dimensions and quantities (DRAINAGELIBRARY)"),
                    run("DRAINAGELIBRARY"));
    RibbonPanel* drCheck = m_ribbon->addPanel(drainage, DrainageText::tr("Analysis"));
    drCheck->addLarge(ic("civ_cover"), DrainageText::tr("Check Cover"), DrainageText::tr("Fill over each culvert: minimum cover, pipe class and box type; says how much the grade must rise (CULVERTCHECK)"),
                      run("CULVERTCHECK"));
    drCheck->addSmall(ic("civ_culvertlist"), DrainageText::tr("Culvert Schedule"), DrainageText::tr("List of culverts by station along the sample lines, like a service note (CULVERTSCHEDULE)"),
                      run("CULVERTSCHEDULE"));
    drCheck->addSmall(ic("civ_culvertcalc"), DrainageText::tr("Calculation Report"), DrainageText::tr("Calculation report of each culvert: meets or does not meet (CULVERTREPORT)"),
                      run("CULVERTREPORT"));
    RibbonPanel* drHydro = m_ribbon->addPanel(drainage, DrainageText::tr("Hydraulics"));
    drHydro->addLarge(ic("civ_culvertstudy"), DrainageText::tr("Culvert Study"),
                      DrainageText::tr("Study table: one row per outlet station with the basin flow; computes TR (IN DNIT 08/2026), indicates the culvert and places it. Imports/exports XLSX (CULVERTSTUDY)"),
                      run("CULVERTSTUDY"));
    drHydro->addLarge(ic("civ_hydrology"), DrainageText::tr("Catchments"),
                      DrainageText::tr("Import basins and talwegs from a shapefile (or other vector file) as catchment objects: area, "
                                       "talweg length, drop, slope, shape indices and time of concentration (CREATECATCHMENT)"),
                      run("CREATECATCHMENT"));
    drHydro->addLarge(ic("civ_culvertsize"), DrainageText::tr("Size by Flow"),
                      DrainageText::tr("Places one culvert from the design flow: lists every pipe and box that meets and indicates the lowest one (CULVERTSIZE)"),
                      run("CULVERTSIZE"));
    RibbonPanel* drModify = m_ribbon->addPanel(drainage, DrainageText::tr("Modify"));
    drModify->addLarge(ic("civ_editculvert"), DrainageText::tr("Edit Culvert"), DrainageText::tr("Edit a culvert: station, skew, inverts, section, headwalls (EDITCULVERT)"), run("EDITCULVERT"));
    RibbonPanel* drSect = m_ribbon->addPanel(drainage, DrainageText::tr("Sections"));
    drSect->addLarge(ic("civ_sectionview"), DrainageText::tr("Culvert Sections"),
                     DrainageText::tr("Sample line group \"<alignment> - Culverts\": one sample line per culvert along its axis and skew, and the "
                                      "section views at a picked point (1:200). They follow the culverts (CULVERTSECTIONS)"),
                     run("CULVERTSECTIONS"));
    drSect->addLarge(ic("civ_sectionview"), DrainageText::tr("Channel Excavation"),
                     DrainageText::tr("Draw the grade of the inlet/outlet channel in a culvert section view: the excavation between the "
                                      "ground and that grade is hatched light brown, with its area (CULVERTEXCAVATION)"),
                     run("CULVERTEXCAVATION"));
    RibbonPanel* drLang = m_ribbon->addPanel(drainage, DrainageText::tr("Language"));
    drLang->addLarge(ic("civ_drainlib"), QStringLiteral("Português"),
                     QStringLiteral("Drainage in Portuguese with the program in English, and back (DRAINAGELANGUAGE). "
                                    "Drenagem em português com o programa em inglês."),
                     run("DRAINAGELANGUAGE"));

    // ---------------------------------------------------------------- Output (exportar), também nos outros espaços
    const QString output = m_tabs2D.isEmpty() ? QStringLiteral("Output") : m_tabs2D.last();
    RibbonPanel* exportPanel = m_ribbon->addPanel(output, tr("Export"));
    exportPanel->addLarge(ic("civ_civil3d"), tr("Export to Civil 3D"), tr("DXF + LandXML side by side (EXPORTCIVIL3D)"), run("EXPORTCIVIL3D"));
    exportPanel->addSmall(ic("civ_landxmlout"), tr("LandXML"), tr("Export civil data as LandXML (LANDXMLOUT)"), run("LANDXMLOUT"));
    exportPanel->addSmall(ic("ifc"), tr("IFC"), tr("Export IFC 4 for BIM (IFCEXPORT)"), run("IFCEXPORT"));
    exportPanel->addSmall(ic("s3_extrude"), tr("STEP / STL"), tr("Export 3D solids (STEPOUT / STLOUT)"), run("EXPORT"));

    m_ribbon->setTabLabel(home, tr("Home"));
    m_ribbon->setTabLabel(insert, tr("Insert"));
    m_ribbon->setTabLabel(annotate, tr("Annotate"));
    m_ribbon->setTabLabel(modTab, tr("Modify"));
    m_ribbon->setTabLabel(analyze, tr("Analyze"));
    m_ribbon->setTabLabel(drainage, tr("Drainage"));
    m_tabsCivil = {home, insert, annotate, modTab, analyze, drainage};
    for (int k = 4; k < m_tabs2D.size(); ++k)
        m_tabsCivil << m_tabs2D[k]; // View, Manage, Output
}
