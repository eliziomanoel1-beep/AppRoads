// InfoModel 3D (civil): pasta do projeto, importação de LandXML e o Prospector.
// Por enquanto só o que foi importado: mostrar e listar (sem ferramentas de criação).
#include "MainWindow.h"

#include "CommandLine.h"
#include "Document.h"
#include "DrawingView.h"
#include "Dxf.h"
#include "CivilEntity.h"
#include "Export3D.h"
#include "ObjectViewer.h"
#include "Icons.h"
#include "Ribbon.h"
#include "LandXml.h"

#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QPushButton>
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
QString lastFolder()
{
    const QString folder = QSettings().value(QStringLiteral("lastFolder")).toString();
    return folder.isEmpty() ? QDir::homePath() : folder;
}

QString civilDir(const QString& projectFolder) { return QDir(projectFolder).filePath(QStringLiteral("Civil")); }
} // namespace

void MainWindow::createProjectButton(QWidget* bar, QHBoxLayout* row)
{
    // Pasta do projeto: bem à vista, ao lado das abas dos desenhos.
    m_projectButton = new QToolButton(bar);
    m_projectButton->setObjectName(QStringLiteral("ProjectFolderButton"));
    m_projectButton->setPopupMode(QToolButton::InstantPopup);
    m_projectButton->setToolButtonStyle(Qt::ToolButtonTextOnly);
    m_projectButton->setFocusPolicy(Qt::NoFocus);
    auto* menu = new QMenu(m_projectButton);
    menu->addAction(tr("Set Project Folder..."), this, [this] { chooseProjectFolder(QString(), false); });
    menu->addAction(tr("Open Project Folder"), this, [this] {
        if (!m_doc->projectFolder().isEmpty())
            QDesktopServices::openUrl(QUrl::fromLocalFile(m_doc->projectFolder()));
    });
    menu->addSeparator();
    menu->addAction(tr("Import LandXML..."), this, [this] { runFromMenu(QStringLiteral("LANDXMLIN")); });
    menu->addAction(tr("Project Explorer"), this, [this] { runFromMenu(QStringLiteral("PROJECTEXPLORER")); });
    m_projectButton->setMenu(menu);
    row->addWidget(m_projectButton);
    row->addSpacing(6);
}

bool MainWindow::chooseProjectFolder(QString folder, bool forImport)
{
    folder = folder.trimmed();
    if (folder.size() >= 2 && folder.startsWith(QLatin1Char('"')) && folder.endsWith(QLatin1Char('"')))
        folder = folder.mid(1, folder.size() - 2);
    if (folder.isEmpty()) {
        if (forImport)
            QMessageBox::information(this, QStringLiteral("InfoModel 3D"),
                                     tr("Choose the project folder.\n\nEach alignment, profile and surface is kept there as a "
                                        "LandXML file (in the Civil folder), saved on every change, and reloaded when the file "
                                        "changes outside InfoModel 3D."));
        const QString start = !m_doc->projectFolder().isEmpty() ? m_doc->projectFolder()
                              : !m_filePath.isEmpty()           ? QFileInfo(m_filePath).absolutePath()
                                                                : lastFolder();
        folder = QFileDialog::getExistingDirectory(this, tr("Project Folder"), start);
        if (folder.isEmpty())
            return false;
    }
    if (!QDir().mkpath(folder)) {
        m_commandLine->print(tr("Could not create the folder %1.").arg(QDir::toNativeSeparators(folder)));
        return false;
    }
    folder = QDir::cleanPath(QFileInfo(folder).absoluteFilePath());
    m_doc->setProjectFolder(folder, tr("Project folder"));
    m_commandLine->print(tr("Project folder: %1").arg(QDir::toNativeSeparators(folder)));
    return true;
}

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
    if (m_doc->projectFolder().isEmpty())
        chooseProjectFolder(QString(), true);
    showDrawing();
    QApplication::setOverrideCursor(Qt::WaitCursor);
    // Layers do Civil (como no modelo do Civil 3D), se ainda não existem.
    std::vector<Layer> layers = m_doc->layers();
    bool newLayers = false;
    for (const landxml::LayerSpec& s : landxml::layers()) {
        if (std::any_of(layers.begin(), layers.end(), [&](const Layer& l) { return l.name.compare(s.name, Qt::CaseInsensitive) == 0; }))
            continue;
        Layer l;
        l.name = s.name;
        l.color = Color::fromIndex(s.color);
        l.on = s.on;
        layers.push_back(l);
        newLayers = true;
    }
    // Importar de novo o mesmo item troca o que já estava.
    auto civil = m_doc->civilData();
    std::set<QString> files;
    std::vector<EntityPtr> add;
    std::map<QString, int> count;
    for (const landxml::Item& it : items) {
        civil[it.file] = it.xml;
        files.insert(it.file);
        ++count[it.kind];
        for (EntityPtr& e : landxml::entities(it.file, it.xml))
            add.push_back(std::move(e));
    }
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
    settings->setHeaderLabels({tr("Name"), tr("Information")});
    settings->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    settings->setIconSize(QSize(18, 18));
    {
        auto* root = new QTreeWidgetItem(settings, {tr("Drawing")});
        root->setIcon(0, Icons::get(QStringLiteral("civ_folder")));
        const struct
        {
            const char* text;
            const char* icon;
            const char* layer;
        } kinds[] = {{QT_TR_NOOP("General"), nullptr, "0"},
                     {QT_TR_NOOP("Point"), "civ_points", "V-NODE"},
                     {QT_TR_NOOP("Surface"), "civ_surface", "C-TOPO"},
                     {QT_TR_NOOP("Alignment"), "civ_alignment", "C-ROAD"},
                     {QT_TR_NOOP("Profile"), "civ_profile", "C-ROAD-PROF"},
                     {QT_TR_NOOP("Profile View"), "civ_profileview", "C-ROAD-PROF-VIEW"},
                     {QT_TR_NOOP("Sample Line"), "civ_samplelines", "C-ROAD-SAMP"},
                     {QT_TR_NOOP("Section View"), "civ_sectionview", "C-ROAD-SCTN"},
                     {QT_TR_NOOP("Parcel"), "civ_parcel", "C-PROP"},
                     {QT_TR_NOOP("Grading"), "civ_grading", "C-TOPO-GRAD"},
                     {QT_TR_NOOP("Pipe Network"), "civ_pipes", "C-UTIL-PIPE"},
                     {QT_TR_NOOP("Corridor"), "civ_corridor", "C-ROAD-CORR"},
                     {QT_TR_NOOP("Assembly"), "civ_assembly", "C-ROAD-ASSM"},
                     {QT_TR_NOOP("Intersection"), "civ_intersection", "C-ROAD-INTS"},
                     {QT_TR_NOOP("Quantity Takeoff"), "civ_tables", "0"}};
        for (const auto& k : kinds) {
            auto* item = new QTreeWidgetItem(root, {tr(k.text)});
            if (k.icon)
                item->setIcon(0, Icons::get(QString::fromLatin1(k.icon)));
            auto* styles = new QTreeWidgetItem(item, {tr("Styles")});
            new QTreeWidgetItem(styles, {tr("Standard"), tr("Layer %1").arg(QString::fromLatin1(k.layer))});
            auto* labels = new QTreeWidgetItem(item, {tr("Label Styles")});
            new QTreeWidgetItem(labels, {tr("Standard")});
            new QTreeWidgetItem(item, {tr("Commands")});
        }
        root->setExpanded(true);
    }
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
                    {QT_TR_NOOP("Drainage"), QT_TR_NOOP("Culvert Schedule"), CivilEntity::Kind::Culvert}};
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
            menu.addSeparator();
        }
        if (!file.isEmpty()) {
            if (!m_doc->projectFolder().isEmpty())
                menu.addAction(tr("Show LandXML file in the project folder"), this, [this] {
                    QDesktopServices::openUrl(QUrl::fromLocalFile(civilDir(m_doc->projectFolder())));
                });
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

    m_civilWatcher = new QFileSystemWatcher(this);
    m_civilTimer = new QTimer(this);
    m_civilTimer->setSingleShot(true);
    m_civilTimer->setInterval(500);
    connect(m_civilWatcher, &QFileSystemWatcher::fileChanged, this, [this](const QString& path) {
        m_civilChanged.insert(path);
        m_civilTimer->start();
    });
    connect(m_civilTimer, &QTimer::timeout, this, &MainWindow::reloadCivilFiles);
    auto later = [this] {
        if (!m_civilRefreshQueued) {
            m_civilRefreshQueued = true;
            QTimer::singleShot(0, this, &MainWindow::refreshCivil);
        }
    };
    connect(m_doc, &Document::changed, this, later);
    connect(m_doc, &Document::tablesChanged, this, later);
    refreshCivil();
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
    if (!m_projectButton)
        return;
    const QString folder = m_doc->projectFolder();
    const auto& civil = m_doc->civilData();
    // Botão da pasta do projeto.
    const bool set = !folder.isEmpty();
    m_projectButton->setText(set ? tr("📁  Project: %1").arg(QFileInfo(folder).fileName().isEmpty() ? folder : QFileInfo(folder).fileName())
                                 : tr("📁  No project folder"));
    m_projectButton->setToolTip(set ? tr("Project folder: %1\nCivil data (LandXML) is kept in %2")
                                          .arg(QDir::toNativeSeparators(folder), QDir::toNativeSeparators(civilDir(folder)))
                                    : tr("Choose the project folder: alignments, profiles and surfaces are kept there as LandXML"));
    m_projectButton->setStyleSheet(
        set ? QStringLiteral("QToolButton { color: #d1fae5; background: #14532d; border: 1px solid #22c55e; border-radius: 4px; "
                             "padding: 2px 10px; font-weight: 600; } QToolButton:hover { background: #166534; }"
                             "QToolButton::menu-indicator { image: none; }")
            : QStringLiteral("QToolButton { color: #1f1300; background: #f59e0b; border: 1px solid #fbbf24; border-radius: 4px; "
                             "padding: 2px 10px; font-weight: 600; } QToolButton:hover { background: #fbbf24; }"
                             "QToolButton::menu-indicator { image: none; }"));

    // LandXML mudou? (compara pelo compartilhamento dos dados: sem ler megabytes a cada mudança do desenho)
    auto same = [](const std::map<QString, QByteArray>& a, const std::map<QString, QByteArray>& b) {
        if (a.size() != b.size())
            return false;
        for (auto i = a.begin(), j = b.begin(); i != a.end(); ++i, ++j)
            if (i->first != j->first || (i->second.constData() != j->second.constData() && i->second != j->second))
                return false;
        return true;
    };
    const bool dataChanged = !same(civil, m_civilShown) || folder != m_civilShownFolder;
    if (dataChanged) {
        m_civilShown = civil;
        m_civilShownFolder = folder;
        ++m_civilVersion;
        syncCivilFolder();
    }
    // A árvore só é feita com o painel aberto (abrir o painel a atualiza).
    if (!m_prospectorDock->isVisible())
        return;
    // Objetos de civil do desenho (a árvore só é refeita quando eles mudam).
    std::vector<std::pair<quint64, const CivilEntity*>> objs;
    QString signature = folder + QLatin1Char('\n') + currentDocName();
    for (const auto& [id, e] : m_doc->entities())
        if (e->type() == EntityType::Civil) {
            objs.push_back({id, static_cast<const CivilEntity*>(e.get())});
            signature += e->xinfo + QLatin1Char('\n');
        }
    signature += QStringLiteral("#%1").arg(m_civilVersion);
    if (signature == m_civilSignature)
        return;
    m_civilSignature = signature;

    // Árvore como no Civil 3D: o desenho e, abaixo, os atalhos de dados da pasta do projeto.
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
            QTreeWidgetItem* a = objectItem(centerline, c, "civ_alignment",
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
            QTreeWidgetItem*& si = siteItems[site];
            if (!si) {
                si = node(sites, site, "civ_parcel");
                finishCollection(node(si, tr("Alignments"), "civ_alignment"));
                finishCollection(node(si, tr("Feature Lines"), "civ_featureline"));
                finishCollection(node(si, tr("Grading Groups"), "civ_grading"));
                node(si, tr("Parcels"), "civ_parcel");
            }
            QTreeWidgetItem* parcels = si->child(3);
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
        case CivilEntity::Kind::Other: break;
        }
    }
    for (auto& [n, ni] : netItems) {
        finishCollection(ni->child(0));
        finishCollection(ni->child(1));
    }
    for (auto& [n, si] : siteItems)
        finishCollection(si->child(3));
    for (QTreeWidgetItem* c : {points, groups, clouds, surfaces, centerline, offsetAl, curbAl, railAl, miscAl, sites, catchments, networks,
                               pressure, culvertsNode, corridors, assemblies, subassemblies, intersections, surveyNode, viewFrames})
        finishCollection(c);
    finishCollection(alignments);
    finishCollection(pipeNets);
    alignments->setText(1, QString::number(centerline->childCount() + offsetAl->childCount() + curbAl->childCount() + miscAl->childCount()));
    pipeNets->setText(1, QString::number(networks->childCount()));

    // Atalhos de dados: os LandXML da pasta do projeto (cada alinhamento, superfície, rede fica num arquivo).
    const QString dsTitle = folder.isEmpty() ? tr("Data Shortcuts [no project folder]") : tr("Data Shortcuts [%1]").arg(QDir::toNativeSeparators(folder));
    auto* shortcuts = new QTreeWidgetItem(m_prospector, {dsTitle});
    shortcuts->setIcon(0, Icons::get(QStringLiteral("civ_shortcut")));
    shortcuts->setFont(0, bold);
    auto* dsSurfaces = node(shortcuts, tr("Surfaces"), "civ_surface");
    auto* dsAlignments = node(shortcuts, tr("Alignments"), "civ_alignment");
    auto* dsPipes = node(shortcuts, tr("Pipe Networks"), "civ_pipes");
    auto* dsPressure = node(shortcuts, tr("Pressure Networks"), "civ_pipes");
    auto* dsFrames = node(shortcuts, tr("View Frame Groups"), "civ_profileview");
    if (!folder.isEmpty()) {
        const QDir dir(civilDir(folder));
        for (const QFileInfo& fi : dir.entryInfoList({QStringLiteral("*.xml")}, QDir::Files, QDir::Name)) {
            const QString f = fi.fileName();
            QTreeWidgetItem* parent = f.startsWith(QLatin1String("Surface")) ? dsSurfaces
                                      : f.startsWith(QLatin1String("Alignment")) ? dsAlignments
                                      : f.startsWith(QLatin1String("Pipe Network")) ? dsPipes
                                                                                    : nullptr;
            if (!parent)
                continue;
            QTreeWidgetItem* it = node(parent, fi.completeBaseName().section(QStringLiteral(" - "), 1), nullptr,
                                       civil.count(f) ? tr("In this drawing") : tr("Not in this drawing"));
            it->setData(0, kFileRole, civil.count(f) ? f : QString());
            if (civil.count(f))
                it->setData(0, kKeyRole, landxml::tag(f));
        }
    }
    for (QTreeWidgetItem* c : {dsSurfaces, dsAlignments, dsPipes, dsPressure, dsFrames})
        finishCollection(c);

    // Volta o que estava aberto (na primeira vez: o desenho e os grupos com objetos).
    std::function<void(QTreeWidgetItem*, const QString&)> restore = [&](QTreeWidgetItem* it, const QString& path) {
        const QString p = path + QLatin1Char('/') + it->text(0);
        if (first ? (it == drawing || it == alignments || it == centerline || it == pipeNets || it == networks || it == sites
                     || it == surfaces || it == shortcuts)
                  : expanded.contains(p))
            it->setExpanded(true);
        for (int i = 0; i < it->childCount(); ++i)
            restore(it->child(i), p);
    };
    restore(drawing, QString());
    restore(shortcuts, QString());
    if (first) {
        drawing->setExpanded(true);
        shortcuts->setExpanded(true);
    }
    m_explorerInfo->clear();
}

void MainWindow::syncCivilFolder()
{
    // Cada item de civil fica na pasta do projeto como LandXML (gravado quando muda).
    if (!m_civilWatcher->files().isEmpty())
        m_civilWatcher->removePaths(m_civilWatcher->files());
    const QString folder = m_doc->projectFolder();
    const auto& civil = m_doc->civilData();
    if (folder.isEmpty() || civil.empty())
        return;
    const QString dir = civilDir(folder);
    if (!QDir().mkpath(dir)) {
        m_commandLine->print(tr("Could not create the folder %1.").arg(QDir::toNativeSeparators(dir)));
        return;
    }
    QStringList watch;
    for (const auto& [file, xml] : civil) {
        const QString path = QDir(dir).filePath(file);
        QFile f(path);
        QByteArray disk;
        if (f.open(QIODevice::ReadOnly))
            disk = f.readAll();
        f.close();
        if (disk != xml) {
            QFile out(path);
            if (out.open(QIODevice::WriteOnly)) {
                out.write(xml);
                out.close();
            } else {
                m_commandLine->print(tr("Could not write %1.").arg(QDir::toNativeSeparators(path)));
                continue;
            }
        }
        m_civilOnDisk[path] = xml;
        watch << path;
    }
    if (!watch.isEmpty())
        m_civilWatcher->addPaths(watch);
}

void MainWindow::reloadCivilFiles()
{
    // Um LandXML da pasta do projeto mudou fora do InfoModel: recarrega aquele item.
    const QSet<QString> changed = std::exchange(m_civilChanged, {});
    auto civil = m_doc->civilData();
    bool any = false;
    std::vector<std::pair<quint64, EntityPtr>> gone;
    std::vector<EntityPtr> add;
    QStringList names;
    for (const QString& path : changed) {
        const QString file = QFileInfo(path).fileName();
        const auto it = civil.find(file);
        if (it == civil.end())
            continue;
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly)) {
            m_commandLine->print(tr("Project folder: %1 was removed or renamed (the drawing keeps its copy).").arg(file));
            continue;
        }
        const QByteArray data = f.readAll();
        if (data == it->second || data.isEmpty())
            continue;
        if (landxml::kindOf(data).isEmpty()) {
            m_commandLine->print(tr("Project folder: %1 changed but is not valid LandXML; not reloaded.").arg(file));
            continue;
        }
        it->second = data;
        m_civilOnDisk[path] = data;
        for (const auto& [id, e] : m_doc->entities())
            if (landxml::fileOfTag(e->xinfo) == file)
                gone.push_back({id, nullptr});
        for (EntityPtr& e : landxml::entities(file, data))
            add.push_back(std::move(e));
        names << file;
        any = true;
    }
    // Alguns programas trocam o arquivo inteiro: volta a observar.
    for (const QString& path : changed)
        if (QFileInfo::exists(path) && !m_civilWatcher->files().contains(path))
            m_civilWatcher->addPath(path);
    if (!any)
        return;
    const QString what = tr("Reload %1").arg(names.join(QStringLiteral(", ")));
    m_doc->beginUndoGroup();
    m_doc->modifyEntities(gone, add, what);
    m_doc->setCivilData(std::move(civil), what);
    m_doc->endUndoGroup();
    m_commandLine->print(tr("Project folder: %1 changed and was reloaded.").arg(names.join(QStringLiteral(", "))));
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
        if (m_doc->civilData().empty())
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
        if (!writeDxfFile(path, *m_doc, &error, DxfVersion::R2018)) {
            m_commandLine->print(tr("Could not export %1: %2").arg(QDir::toNativeSeparators(path), error));
        } else {
            m_commandLine->print(tr("Exported %1 (AutoCAD 2018 DXF).").arg(QDir::toNativeSeparators(path)));
            if (!m_doc->civilData().empty() && writeBytes(xml, landXml()))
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
        "CREATEPOINTS", "IMPORTPOINTS", "CREATEPOINTGROUP", "CREATESURFACE", "CREATESURFACEFROMPOINTS", "CREATEFEATURELINES",
        "GRADINGTOOLS", "CREATEALIGNMENTLAYOUT", "CREATEALIGNMENTENTITIES", "CREATEOFFSETALIGNMENT", "CREATEPROFILEFROMSURFACE",
        "CREATEPROFILELAYOUT", "CREATEPROFILEVIEW", "CREATECORRIDOR", "CREATEINTERSECTION", "CREATEASSEMBLY", "CREATENETWORK",
        "CREATEPARCELBYLAYOUT", "CREATEPARCELFROMOBJECTS", "CREATESAMPLELINES", "CREATESECTIONVIEW", "CREATEMULTIPLESECTIONVIEW",
        "SURVEYTOOLS", "CREATEDATASHORTCUTS", "ADDLABELS", "ADDTABLES", "EDITPOINTS", "EDITPOINTGROUP", "EDITSURFACE",
        "EDITFEATURELINE", "EDITGRADING", "EDITALIGNMENT", "EDITPROFILE", "EDITPROFILEVIEW", "EDITPARCEL", "EDITNETWORK",
        "EDITCORRIDOR", "EDITASSEMBLY", "EDITINTERSECTION", "EDITSAMPLELINES", "EDITSECTIONVIEW", "ANALYZESURFACE",
        "INQUIRYTOOL", "DESIGNCHECKS", "VOLUMESDASHBOARD", "COMPUTEMATERIALS", "WATERDROP", "CREATECATCHMENT",
        "QUANTITYTAKEOFF", "SUPERELEVATION",
        // Drenagem (DNIT IPR-736)
        "CREATEBOXCULVERT", "CREATEBOXCULVERT2", "CREATEBOXCULVERT3", "CULVERTHEADWALL", "CULVERTBEDDING", "CREATECOLLECTORBOX"};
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
    palettes->addSmall(ic("civ_folder"), tr("Project Folder"), tr("Project folder: where alignments, profiles and surfaces are kept as LandXML (PROJECTFOLDER)"),
                       run("PROJECTFOLDER"));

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
    RibbonPanel* data = m_ribbon->addPanel(insert, tr("Data Shortcuts"));
    data->addLarge(ic("civ_folder"), tr("Set Working Folder"), tr("Project folder (PROJECTFOLDER): each alignment, profile and surface is kept there as LandXML"),
                   run("PROJECTFOLDER"));
    data->addSmall(ic("civ_shortcut"), tr("Create Data Shortcuts"), tr("Share objects with other drawings (CREATEDATASHORTCUTS)"), run("CREATEDATASHORTCUTS"));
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
    inquiry->addSmall(ic("measure"), tr("Distance"), tr("Measure distance (DIST)"), run("DIST"));
    inquiry->addSmall(ic("measure"), tr("Area"), tr("Measure area (AREA)"), run("AREA"));
    inquiry->addSmall(ic("measure"), tr("List"), tr("Object information (LIST)"), run("LIST"));

    // ---------------------------------------------------------------- Drainage (drenagem, DNIT IPR-736)
    // Bueiros (OAC) como objetos paramétricos da biblioteca DNIT, verificação de recobrimento e nota de serviço.
    const QString drainage = QStringLiteral("CivDrainage");
    RibbonPanel* oac = m_ribbon->addPanel(drainage, tr("Culverts"));
    dropdown(oac, tr("Pipe Culvert"), "civ_culvert", tr("Concrete pipe culvert on an alignment station: BSTC, BDTC, BTTC, DN 60 to 150 (CREATEPIPECULVERT)"),
             {{tr("Single Pipe Culvert (BSTC)"), "CREATEPIPECULVERT"}, {tr("Double Pipe Culvert (BDTC)"), "CREATEPIPECULVERT2"},
              {tr("Triple Pipe Culvert (BTTC)"), "CREATEPIPECULVERT3"}});
    dropdown(oac, tr("Box Culvert"), "civ_boxculvert", tr("Concrete box culvert, precast or cast in place: BSCC, BDCC, BTCC, 150x150 to 300x300 (CREATEBOXCULVERT)"),
             {{tr("Single Box Culvert (BSCC)"), "CREATEBOXCULVERT"}, {tr("Double Box Culvert (BDCC)"), "CREATEBOXCULVERT2"},
              {tr("Triple Box Culvert (BTCC)"), "CREATEBOXCULVERT3"}});
    dropdown(oac, tr("Headwalls"), "civ_headwall", tr("Culvert inlet and outlet: BNAR, BNAA, skewed BEAA 15, 30 and 45 degrees (CULVERTHEADWALL)"),
             {{tr("Straight Wings (BNAR)"), "CULVERTHEADWALL"}, {tr("Flared Wings (BNAA)"), "CULVERTHEADWALL"},
              {tr("Skewed Flared Wings (BEAA)"), "CULVERTHEADWALL"}}, false);
    oac->addSmall(ic("civ_bedding"), tr("Bedding"), tr("Concrete or granular bedding of the culvert (CULVERTBEDDING)"), run("CULVERTBEDDING"));
    oac->addSmall(ic("civ_collectorbox"), tr("Collector Box (CCT)"), tr("Stream collector box with concrete or steel grate (CREATECOLLECTORBOX)"),
                  run("CREATECOLLECTORBOX"));
    RibbonPanel* drLib = m_ribbon->addPanel(drainage, tr("Library"));
    drLib->addLarge(ic("civ_drainlib"), tr("DNIT Library"), tr("Drainage devices of DNIT IPR-736 with their dimensions and quantities (DRAINAGELIBRARY)"),
                    run("DRAINAGELIBRARY"));
    RibbonPanel* drCheck = m_ribbon->addPanel(drainage, tr("Analysis"));
    drCheck->addLarge(ic("civ_cover"), tr("Check Cover"), tr("Fill over each culvert: minimum cover, pipe class and box type; says how much the grade must rise (CULVERTCHECK)"),
                      run("CULVERTCHECK"));
    drCheck->addSmall(ic("civ_culvertlist"), tr("Culvert Schedule"), tr("List of culverts by station along the sample lines, like a service note (CULVERTSCHEDULE)"),
                      run("CULVERTSCHEDULE"));
    drCheck->addSmall(ic("civ_culvertcalc"), tr("Calculation Report"), tr("Calculation report of each culvert: meets or does not meet (CULVERTREPORT)"),
                      run("CULVERTREPORT"));
    RibbonPanel* drModify = m_ribbon->addPanel(drainage, tr("Modify"));
    drModify->addLarge(ic("civ_editculvert"), tr("Edit Culvert"), tr("Edit a culvert: station, skew, inverts, section, headwalls (EDITCULVERT)"), run("EDITCULVERT"));

    // ---------------------------------------------------------------- Output (exportar), também nos outros espaços
    const QString output = m_tabs2D.isEmpty() ? QStringLiteral("Output") : m_tabs2D.last();
    RibbonPanel* exportPanel = m_ribbon->addPanel(output, tr("Export"));
    exportPanel->addLarge(ic("civ_civil3d"), tr("Export to Civil 3D"), tr("DXF + LandXML side by side (EXPORTCIVIL3D)"), run("EXPORTCIVIL3D"));
    exportPanel->addSmall(ic("civ_landxmlout"), tr("LandXML"), tr("Export civil data as LandXML (LANDXMLOUT)"), run("LANDXMLOUT"));
    exportPanel->addSmall(ic("s3_box"), tr("IFC"), tr("Export IFC 4 for BIM (IFCEXPORT)"), run("IFCEXPORT"));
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
