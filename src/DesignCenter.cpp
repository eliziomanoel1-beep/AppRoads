#include "DesignCenter.h"

#include "Document.h"
#include "Dxf.h"
#include "Icons.h"
#include "StartPage.h"
#include "Xref.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QFileSystemModel>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMenu>
#include <QListWidget>
#include <QPushButton>
#include <QSettings>
#include <QSplitter>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QTabBar>
#include <QTreeView>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace {
enum Kind { KindBlock = 1, KindLayer, KindStyle, KindXref, KindLayout, KindDimStyle, KindMLeaderStyle, KindTableStyle, KindLinetype };
constexpr int KindCategory = 100; // linha da categoria (Blocos, Layers...): UserRole+1 = Kind dos itens
}

DesignCenter::DesignCenter(Callbacks callbacks, QWidget* parent) : QWidget(parent), m_cb(std::move(callbacks))
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(4, 4, 4, 4);
    m_tabs = new QTabBar(this);
    m_tabs->addTab(tr("Folders"));
    m_tabs->addTab(tr("Open Drawings"));
    m_tabs->addTab(tr("History"));
    m_tabs->setExpanding(false);
    layout->addWidget(m_tabs);

    auto* splitter = new QSplitter(Qt::Vertical, this);
    m_sources = new QStackedWidget(splitter);

    m_fsModel = new QFileSystemModel(this);
    m_fsModel->setRootPath(QString());
    m_fsModel->setNameFilters({QStringLiteral("*.dxf")});
    m_fsModel->setNameFilterDisables(false);
    m_fsModel->setFilter(QDir::AllDirs | QDir::Files | QDir::NoDotAndDotDot | QDir::Drives);
    m_folders = new QTreeView;
    m_folders->setModel(m_fsModel);
    for (int c = 1; c < m_fsModel->columnCount(); ++c)
        m_folders->hideColumn(c);
    m_folders->setHeaderHidden(true);
    QString start = QSettings().value(QStringLiteral("designCenterFolder")).toString();
    if (start.isEmpty() || !QFileInfo::exists(start))
        start = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    m_folders->setCurrentIndex(m_fsModel->index(start));
    m_folders->scrollTo(m_fsModel->index(start));
    m_folders->expand(m_fsModel->index(start));
    m_sources->addWidget(m_folders);
    m_open = new QListWidget;
    m_sources->addWidget(m_open);
    m_history = new QListWidget;
    m_sources->addWidget(m_history);

    auto* contentPanel = new QWidget(splitter);
    auto* contentLayout = new QVBoxLayout(contentPanel);
    contentLayout->setContentsMargins(0, 0, 0, 0);
    m_title = new QLabel(tr("Choose a drawing above"), contentPanel);
    m_title->setWordWrap(true);
    contentLayout->addWidget(m_title);
    m_content = new QTreeWidget(contentPanel);
    m_content->setHeaderHidden(true);
    m_content->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_content->setObjectName(QLatin1String(kContentName));
    m_content->setContextMenuPolicy(Qt::CustomContextMenu);
    // Arrastar para o desenho: o desenho aceita a lista do DesignCenter e chama dropAt().
    m_content->setDragEnabled(true);
    m_content->setDragDropMode(QAbstractItemView::DragOnly);
    contentLayout->addWidget(m_content, 1);
    auto* buttons = new QHBoxLayout;
    m_add = new QPushButton(tr("Add to Drawing"), contentPanel);
    m_add->setToolTip(tr("Bring the selected items (layouts, blocks, layers, styles) to the current drawing. "
                         "You can also right-click them or drag them to the drawing."));
    m_insert = new QPushButton(Icons::get(QStringLiteral("insert")), tr("Insert"), contentPanel);
    m_insert->setToolTip(tr("Bring the block and insert it (INSERT)"));
    buttons->addWidget(m_add);
    buttons->addWidget(m_insert);
    contentLayout->addLayout(buttons);
    auto* buttons2 = new QHBoxLayout;
    m_openButton = new QPushButton(tr("Open"), contentPanel);
    m_xrefButton = new QPushButton(Icons::get(QStringLiteral("xattach")), tr("Attach as Xref"), contentPanel);
    buttons2->addWidget(m_openButton);
    buttons2->addWidget(m_xrefButton);
    contentLayout->addLayout(buttons2);
    splitter->addWidget(m_sources);
    splitter->addWidget(contentPanel);
    splitter->setSizes({260, 320});
    layout->addWidget(splitter, 1);

    connect(m_tabs, &QTabBar::currentChanged, this, [this](int i) {
        m_sources->setCurrentIndex(i);
        refresh();
    });
    connect(m_folders->selectionModel(), &QItemSelectionModel::currentChanged, this, [this](const QModelIndex& index) {
        const QString path = m_fsModel->filePath(index);
        if (m_fsModel->isDir(index)) {
            QSettings().setValue(QStringLiteral("designCenterFolder"), path);
            return;
        }
        showFile(path);
    });
    auto listClicked = [this](QListWidgetItem* item) {
        if (!item)
            return;
        const QString path = item->data(Qt::UserRole).toString();
        const auto doc = reinterpret_cast<const Document*>(item->data(Qt::UserRole + 1).value<quintptr>());
        if (doc) {
            std::vector<EntityPtr> entities;
            entities.reserve(doc->entities().size());
            for (const auto& [id, e] : doc->entities())
                entities.push_back(e);
            showContent(*makeContent(item->text(), path, doc->tables(), std::move(entities)));
        } else {
            showFile(path);
        }
    };
    connect(m_open, &QListWidget::currentItemChanged, this, listClicked);
    connect(m_history, &QListWidget::currentItemChanged, this, listClicked);
    connect(m_content, &QTreeWidget::itemSelectionChanged, this, &DesignCenter::updateButtons);
    connect(m_content, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem* item) {
        const int kind = item ? item->data(0, Qt::UserRole).toInt() : 0;
        if (kind == KindBlock)
            addSelected(true);
        else if (kind != 0 && kind != KindCategory)
            addSelected(false);
    });
    connect(m_content, &QWidget::customContextMenuRequested, this, &DesignCenter::contextMenu);
    connect(m_add, &QPushButton::clicked, this, [this] { addSelected(false); });
    connect(m_insert, &QPushButton::clicked, this, [this] { addSelected(true); });
    connect(m_openButton, &QPushButton::clicked, this, [this] {
        if (!m_current.path.isEmpty() && m_cb.open)
            m_cb.open(m_current.path);
    });
    connect(m_xrefButton, &QPushButton::clicked, this, [this] {
        if (!m_current.path.isEmpty() && m_cb.attachXref)
            m_cb.attachXref(m_current.path);
    });
    updateButtons();
}

void DesignCenter::refresh()
{
    m_open->clear();
    if (m_cb.openDrawings)
        for (const OpenDrawing& d : m_cb.openDrawings()) {
            auto* item = new QListWidgetItem(Icons::get(QStringLiteral("open")), d.name, m_open);
            item->setData(Qt::UserRole, d.path);
            item->setData(Qt::UserRole + 1, QVariant::fromValue(quintptr(d.doc)));
            item->setToolTip(QDir::toNativeSeparators(d.path));
        }
    m_history->clear();
    for (const StartPage::Recent& r : StartPage::recentFiles()) {
        if (!QFileInfo::exists(r.path))
            continue;
        auto* item = new QListWidgetItem(QFileInfo(r.path).fileName(), m_history);
        item->setData(Qt::UserRole, r.path);
        item->setToolTip(QDir::toNativeSeparators(r.path));
    }
}

std::shared_ptr<DesignCenter::Content> DesignCenter::makeContent(const QString& title, const QString& path,
                                                                const DocTables& tables, std::vector<EntityPtr> entities)
{
    auto c = std::make_shared<Content>();
    c->title = title;
    c->path = path;
    c->tables = std::make_shared<DocTables>(tables);
    c->entities = std::move(entities);
    for (const auto& [k, def] : tables.blocks)
        if (def->isXref())
            c->xrefs.push_back(def);
        else if (!def->name.startsWith(QLatin1Char('*')) && !def->name.contains(QLatin1Char('|')))
            c->blocks.push_back(def);
    // Tipos de linha usados no desenho (layers e objetos).
    auto addLinetype = [&](const QString& n) {
        if (n.isEmpty() || n.compare(QLatin1String(kByLayer), Qt::CaseInsensitive) == 0
            || n.compare(QLatin1String(kByBlock), Qt::CaseInsensitive) == 0)
            return;
        for (const QString& have : c->linetypes)
            if (have.compare(n, Qt::CaseInsensitive) == 0)
                return;
        c->linetypes << n;
    };
    addLinetype(QLatin1String(kContinuous));
    for (const Layer& l : tables.layers)
        addLinetype(l.linetype);
    for (const EntityPtr& e : c->entities)
        addLinetype(e->props.linetype);
    for (const BlockDefPtr& b : c->blocks)
        for (const EntityPtr& e : b->entities)
            addLinetype(e->props.linetype);
    c->linetypes.sort(Qt::CaseInsensitive);
    return c;
}

void DesignCenter::showFile(const QString& path)
{
    const QFileInfo info(path);
    if (!info.exists() || info.suffix().compare(QLatin1String("dxf"), Qt::CaseInsensitive) != 0)
        return;
    const QString key = info.absoluteFilePath() + QLatin1Char('|') + info.lastModified().toString(Qt::ISODateWithMs);
    auto it = m_cache.find(key);
    if (it == m_cache.end()) {
        DxfDrawing d;
        QString error;
        if (!readDxfFile(path, d, &error)) {
            m_title->setText(tr("Could not read %1: %2").arg(info.fileName(), error));
            m_content->clear();
            return;
        }
        it = m_cache.emplace(key, makeContent(info.fileName(), info.absoluteFilePath(), d.tables, std::move(d.entities))).first;
    }
    showContent(*it->second);
}

void DesignCenter::showContent(const Content& c)
{
    m_current = c;
    m_title->setText(QStringLiteral("<b>%1</b>").arg(c.title.toHtmlEscaped()));
    m_content->clear();
    if (!c.tables)
        return updateButtons();
    const DocTables& t = *c.tables;
    // Categorias na ordem do AutoCAD (alfabética, em inglês).
    auto category = [&](const QString& text, const QString& iconName, int count, int kind) {
        auto* item = new QTreeWidgetItem(m_content, {QStringLiteral("%1 (%2)").arg(text).arg(count)});
        item->setIcon(0, Icons::get(iconName));
        item->setFlags(Qt::ItemIsEnabled);
        item->setData(0, Qt::UserRole, KindCategory);
        item->setData(0, Qt::UserRole + 1, kind);
        item->setToolTip(0, tr("Right-click to add all"));
        return item;
    };
    auto add = [&](QTreeWidgetItem* parent, const QString& name, int kind, int index) {
        auto* item = new QTreeWidgetItem(parent, {name});
        item->setData(0, Qt::UserRole, kind);
        item->setData(0, Qt::UserRole + 1, index);
        item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsDragEnabled);
        return item;
    };
    QTreeWidgetItem* blocks = category(tr("Blocks"), QStringLiteral("insert"), int(c.blocks.size()), KindBlock);
    for (int i = 0; i < int(c.blocks.size()); ++i)
        add(blocks, c.blocks[size_t(i)]->name, KindBlock, i)->setToolTip(0, tr("Double-click or drag to the drawing to insert"));
    QTreeWidgetItem* dims = category(tr("Dimension Styles"), QStringLiteral("dimstyle"), int(t.dimStyles.size()), KindDimStyle);
    for (int i = 0; i < int(t.dimStyles.size()); ++i)
        add(dims, t.dimStyles[size_t(i)].name, KindDimStyle, i);
    QTreeWidgetItem* layers = category(tr("Layers"), QStringLiteral("layers"), int(t.layers.size()), KindLayer);
    for (int i = 0; i < int(t.layers.size()); ++i) {
        const Layer& l = t.layers[size_t(i)];
        QPixmap swatch(12, 12);
        swatch.fill(l.color.toQColor());
        add(layers, l.name, KindLayer, i)->setIcon(0, QIcon(swatch));
    }
    QTreeWidgetItem* layouts = category(tr("Layouts"), QStringLiteral("pagesetup"), int(t.layouts.size()), KindLayout);
    for (int i = 0; i < int(t.layouts.size()); ++i) {
        const LayoutDef& l = t.layouts[size_t(i)];
        int objects = 0;
        for (const EntityPtr& e : c.entities)
            objects += e->space == l.id;
        add(layouts, l.name, KindLayout, i)
            ->setToolTip(0, tr("Paper %1 (%2 x %3 mm), %n object(s). Double-click, right-click or drag to the drawing to add it.",
                               nullptr, objects)
                                .arg(l.paper)
                                .arg(l.paperWidth, 0, 'f', 0)
                                .arg(l.paperHeight, 0, 'f', 0));
    }
    QTreeWidgetItem* lts = category(tr("Linetypes"), QStringLiteral("bylayer"), int(c.linetypes.size()), KindLinetype);
    for (int i = 0; i < int(c.linetypes.size()); ++i)
        add(lts, c.linetypes[i], KindLinetype, i);
    QTreeWidgetItem* mls = category(tr("Multileader Styles"), QStringLiteral("mleaderstyle"), int(t.mleaderStyles.size()), KindMLeaderStyle);
    for (int i = 0; i < int(t.mleaderStyles.size()); ++i)
        add(mls, t.mleaderStyles[size_t(i)].name, KindMLeaderStyle, i);
    QTreeWidgetItem* tss = category(tr("Table Styles"), QStringLiteral("tablestyle"), int(t.tableStyles.size()), KindTableStyle);
    for (int i = 0; i < int(t.tableStyles.size()); ++i)
        add(tss, t.tableStyles[size_t(i)].name, KindTableStyle, i);
    QTreeWidgetItem* styles = category(tr("Text Styles"), QStringLiteral("text"), int(t.textStyles.size()), KindStyle);
    for (int i = 0; i < int(t.textStyles.size()); ++i)
        add(styles, t.textStyles[size_t(i)].name, KindStyle, i);
    QTreeWidgetItem* xrefs = category(tr("Xrefs"), QStringLiteral("xref"), int(c.xrefs.size()), KindXref);
    for (int i = 0; i < int(c.xrefs.size()); ++i)
        add(xrefs, c.xrefs[size_t(i)]->name, KindXref, i)
            ->setToolTip(0, QDir::toNativeSeparators(c.xrefs[size_t(i)]->xrefPath));
    m_content->expandItem(layouts); // o caso mais comum: trazer uma folha pronta
    updateButtons();
}

void DesignCenter::updateButtons()
{
    bool any = false;
    const auto items = m_content->selectedItems();
    for (QTreeWidgetItem* item : items) {
        const int kind = item->data(0, Qt::UserRole).toInt();
        any |= kind != 0 && kind != KindCategory;
    }
    const bool oneBlock = items.size() == 1 && items.front()->data(0, Qt::UserRole).toInt() == KindBlock;
    m_add->setEnabled(any);
    m_insert->setEnabled(oneBlock);
    const bool file = !m_current.path.isEmpty() && QFileInfo::exists(m_current.path);
    m_openButton->setEnabled(file);
    m_xrefButton->setEnabled(file);
}

bool DesignCenter::selectItems(const QString& category, const QStringList& names)
{
    m_content->clearSelection();
    bool found = false;
    for (int i = 0; i < m_content->topLevelItemCount(); ++i) {
        QTreeWidgetItem* cat = m_content->topLevelItem(i);
        if (!cat->text(0).startsWith(category + QLatin1String(" (")))
            continue;
        for (int j = 0; j < cat->childCount(); ++j)
            if (names.contains(cat->child(j)->text(0), Qt::CaseInsensitive)) {
                cat->child(j)->setSelected(true);
                found = true;
            }
    }
    return found;
}

void DesignCenter::addCategory(QTreeWidgetItem* category)
{
    m_content->clearSelection();
    for (int j = 0; j < category->childCount(); ++j)
        category->child(j)->setSelected(true);
    addSelected(false);
}

void DesignCenter::contextMenu(const QPoint& pos)
{
    QTreeWidgetItem* item = m_content->itemAt(pos);
    if (!item)
        return;
    QMenu menu(this);
    const int kind = item->data(0, Qt::UserRole).toInt();
    if (kind == KindCategory) {
        if (item->childCount() == 0)
            return;
        const int itemsKind = item->data(0, Qt::UserRole + 1).toInt();
        if (itemsKind == KindXref)
            return;
        menu.addAction(tr("Add All to Drawing"), this, [this, item] { addCategory(item); });
        menu.exec(m_content->viewport()->mapToGlobal(pos));
        return;
    }
    if (!item->isSelected()) {
        m_content->clearSelection();
        item->setSelected(true);
    }
    const auto selected = m_content->selectedItems();
    int layouts = 0;
    for (QTreeWidgetItem* s : selected)
        layouts += s->data(0, Qt::UserRole).toInt() == KindLayout;
    switch (kind) {
    case KindBlock:
        menu.addAction(Icons::get(QStringLiteral("insert")), tr("Insert Block..."), this, [this] { addSelected(true); });
        menu.addAction(tr("Add to Drawing"), this, [this] { addSelected(false); });
        break;
    case KindLayout:
        menu.addAction(Icons::get(QStringLiteral("pagesetup")), tr("Add Layout(s)", nullptr, layouts), this,
                       [this] { addSelected(false); });
        break;
    case KindXref: {
        const int i = item->data(0, Qt::UserRole + 1).toInt();
        if (i >= 0 && i < int(m_current.xrefs.size()) && m_cb.attachXref) {
            const QString file =
                xref::resolvePath(m_current.xrefs[size_t(i)]->xrefPath, QFileInfo(m_current.path).absolutePath());
            QAction* a = menu.addAction(Icons::get(QStringLiteral("xattach")), tr("Attach Xref..."), this,
                                        [this, file] { m_cb.attachXref(file); });
            a->setEnabled(!file.isEmpty() && QFileInfo::exists(file));
        }
        break;
    }
    default:
        menu.addAction(tr("Add to Drawing"), this, [this] { addSelected(false); });
        break;
    }
    menu.exec(m_content->viewport()->mapToGlobal(pos));
}

void DesignCenter::dropAt(const WorldPoint& at)
{
    addSelected(false, &at);
}

void DesignCenter::addSelected(bool insert, const WorldPoint* at)
{
    Document* doc = m_cb.target ? m_cb.target() : nullptr;
    if (!doc || !m_current.tables)
        return;
    const DocTables& t = *m_current.tables;
    Document::ImportSet set;
    QString firstBlock;
    int linetypes = 0;
    QStringList xrefFiles;
    for (QTreeWidgetItem* item : m_content->selectedItems()) {
        const size_t i = size_t(item->data(0, Qt::UserRole + 1).toInt());
        switch (item->data(0, Qt::UserRole).toInt()) {
        case KindBlock:
            if (i < m_current.blocks.size()) {
                set.blocks.push_back(m_current.blocks[i]);
                if (firstBlock.isEmpty())
                    firstBlock = m_current.blocks[i]->name;
            }
            break;
        case KindLayer:
            if (i < t.layers.size())
                set.layers.push_back(t.layers[i]);
            break;
        case KindStyle:
            if (i < t.textStyles.size())
                set.textStyles.push_back(t.textStyles[i]);
            break;
        case KindDimStyle:
            if (i < t.dimStyles.size())
                set.dimStyles.push_back(t.dimStyles[i]);
            break;
        case KindMLeaderStyle:
            if (i < t.mleaderStyles.size())
                set.mleaderStyles.push_back(t.mleaderStyles[i]);
            break;
        case KindTableStyle:
            if (i < t.tableStyles.size())
                set.tableStyles.push_back(t.tableStyles[i]);
            break;
        case KindLayout:
            if (i < t.layouts.size()) {
                Document::ImportSet::LayoutCopy lc;
                lc.def = t.layouts[i];
                for (const EntityPtr& e : m_current.entities)
                    if (e->space == lc.def.id)
                        lc.entities.push_back(e);
                set.layouts.push_back(std::move(lc));
            }
            break;
        case KindLinetype:
            ++linetypes;
            break;
        case KindXref:
            if (i < m_current.xrefs.size())
                xrefFiles << xref::resolvePath(m_current.xrefs[i]->xrefPath, QFileInfo(m_current.path).absolutePath());
            break;
        default:
            break;
        }
    }
    const bool importing = !set.blocks.empty() || !set.layers.empty() || !set.textStyles.empty() || !set.dimStyles.empty()
                           || !set.mleaderStyles.empty() || !set.tableStyles.empty() || !set.layouts.empty();
    std::vector<QString> layoutNames;
    Document::ImportCount n;
    if (importing)
        n = doc->importContent(set, t, tr("DesignCenter"), &layoutNames);
    if (m_cb.message) {
        QStringList parts;
        if (n.layouts)
            parts << tr("%n layout(s)", nullptr, n.layouts)
                         + QStringLiteral(" (%1)").arg(QStringList(layoutNames.begin(), layoutNames.end()).join(QStringLiteral(", ")));
        if (n.blocks)
            parts << tr("%n block(s)", nullptr, n.blocks);
        if (n.layers)
            parts << tr("%n layer(s)", nullptr, n.layers);
        if (n.styles)
            parts << tr("%n text style(s)", nullptr, n.styles);
        if (n.dimStyles)
            parts << tr("%n dimension style(s)", nullptr, n.dimStyles);
        if (n.mleaderStyles)
            parts << tr("%n multileader style(s)", nullptr, n.mleaderStyles);
        if (n.tableStyles)
            parts << tr("%n table style(s)", nullptr, n.tableStyles);
        if (!parts.isEmpty())
            m_cb.message(tr("Added from %1: %2").arg(m_current.title, parts.join(QStringLiteral(", "))));
        else if (importing)
            m_cb.message(tr("Nothing added: the names already exist in this drawing."));
        if (linetypes)
            m_cb.message(tr("Linetypes: all of them are already available in every drawing (LINETYPE)."));
    }
    if (!layoutNames.empty() && m_cb.showLayout)
        m_cb.showLayout(layoutNames.front());
    if (!firstBlock.isEmpty() && set.blocks.size() == 1) {
        if (at && m_cb.insertBlockAt)
            m_cb.insertBlockAt(firstBlock, *at);
        else if (insert && m_cb.insertBlock)
            m_cb.insertBlock(firstBlock);
    }
    if (!xrefFiles.isEmpty() && m_cb.attachXref && (at || !importing))
        m_cb.attachXref(xrefFiles.front());
}
