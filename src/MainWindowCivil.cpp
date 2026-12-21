// InfoModel 3D (civil): pasta do projeto, importação de LandXML e o Prospector.
// Por enquanto só o que foi importado: mostrar e listar (sem ferramentas de criação).
#include "MainWindow.h"

#include "CommandLine.h"
#include "Document.h"
#include "DrawingView.h"
#include "Dxf.h"
#include "Export3D.h"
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
