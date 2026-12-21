// InfoModel 3D (civil): pasta do projeto, importação de LandXML e o Prospector.
// Por enquanto só o que foi importado: mostrar e listar (sem ferramentas de criação).
#include "MainWindow.h"

#include "CommandLine.h"
#include "Document.h"
#include "DrawingView.h"
#include "Dxf.h"
#include "Export3D.h"
#include "Icons.h"
#include "Ribbon.h"
#include "LandXml.h"

#include <QApplication>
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
    menu->addAction(tr("Prospector (imported civil data)"), this, [this] { runFromMenu(QStringLiteral("PROSPECTOR")); });
    m_projectButton->setMenu(menu);
    row->addWidget(m_projectButton);
    row->addSpacing(6);
}

void MainWindow::createCivil()
{
    m_prospector = new QTreeWidget(this);
    m_prospector->setColumnCount(2);
    m_prospector->setHeaderLabels({tr("Name"), tr("Information")});
    m_prospector->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_prospector->setContextMenuPolicy(Qt::CustomContextMenu);
    m_prospectorDock = new QDockWidget(tr("Prospector"), this);
    m_prospectorDock->setObjectName(QStringLiteral("ProspectorDock"));
    m_prospectorDock->setWidget(m_prospector);
    m_prospectorDock->setMinimumWidth(260);
    m_prospectorDock->setAllowedAreas(Qt::AllDockWidgetAreas);
    addDockWidget(Qt::LeftDockWidgetArea, m_prospectorDock);
    m_prospectorDock->hide();
    connect(m_prospector, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem* item) {
        const QString file = item ? item->data(0, Qt::UserRole).toString() : QString();
        if (!file.isEmpty())
            civilZoom(file, true);
    });
    connect(m_prospector, &QWidget::customContextMenuRequested, this, [this](const QPoint& at) {
        QTreeWidgetItem* item = m_prospector->itemAt(at);
        const QString file = item ? item->data(0, Qt::UserRole).toString() : QString();
        if (file.isEmpty())
            return;
        QMenu menu(this);
        menu.addAction(tr("Zoom to"), this, [this, file] { civilZoom(file, false); });
        menu.addAction(tr("Select"), this, [this, file] { civilZoom(file, true); });
        if (!m_doc->projectFolder().isEmpty())
            menu.addAction(tr("Show LandXML file in the project folder"), this, [this, file] {
                QDesktopServices::openUrl(QUrl::fromLocalFile(civilDir(m_doc->projectFolder())));
            });
        menu.addSeparator();
        menu.addAction(tr("Remove from drawing"), this, [this, file] {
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

void MainWindow::civilZoom(const QString& file, bool select)
{
    Box box;
    std::vector<quint64> ids;
    const double ppm = m_view->pixelsPerMeter();
    for (const auto& [id, e] : m_doc->entities())
        if (landxml::fileOfTag(e->xinfo) == file) {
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
    if (civil == m_civilShown && folder == m_civilShownFolder)
        return;
    m_civilShown = civil;
    m_civilShownFolder = folder;

    // Prospector: como no Civil 3D, por tipo.
    m_prospector->clear();
    struct Group
    {
        const char* kind;
        QString title;
        QTreeWidgetItem* item = nullptr;
    };
    Group groups[] = {{"Points", tr("Points")},       {"Surface", tr("Surfaces")},
                      {"Alignment", tr("Alignments")}, {"Parcels", tr("Parcels")},
                      {"PipeNetwork", tr("Pipe Networks")}, {"Other", tr("Other LandXML data")}};
    for (Group& g : groups) {
        g.item = new QTreeWidgetItem(m_prospector, {g.title});
        g.item->setExpanded(true);
    }
    std::function<void(QTreeWidgetItem*, const landxml::Node&, const QString&, int)> addNode =
        [&](QTreeWidgetItem* parent, const landxml::Node& n, const QString& file, int depth) {
            auto* item = new QTreeWidgetItem(parent, {n.text, n.detail});
            item->setToolTip(1, n.detail);
            if (depth == 0)
                item->setData(0, Qt::UserRole, file);
            for (const landxml::Node& c : n.children)
                addNode(item, c, file, depth + 1);
        };
    for (const auto& [file, xml] : civil) {
        const QString kind = landxml::kindOf(xml);
        QTreeWidgetItem* parent = groups[5].item;
        for (Group& g : groups)
            if (kind == QLatin1String(g.kind))
                parent = g.item;
        addNode(parent, landxml::summary(file, xml), file, 0);
    }
    for (Group& g : groups) {
        g.item->setText(1, QString::number(g.item->childCount()));
        g.item->setHidden(g.item->childCount() == 0);
    }
    if (civil.empty())
        new QTreeWidgetItem(m_prospector, {tr("Nothing imported yet (File > Import > LandXML)")});

    syncCivilFolder();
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
        "QUANTITYTAKEOFF", "SUPERELEVATION"};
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
    palettes->addLarge(ic("civ_toolspace"), tr("Toolspace"), tr("Prospector: what is in the drawing (SHOWTS)"), run("PROSPECTOR"));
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
    m_tabsCivil = {home, insert, annotate, modTab, analyze};
    for (int k = 4; k < m_tabs2D.size(); ++k)
        m_tabsCivil << m_tabs2D[k]; // View, Manage, Output
}
