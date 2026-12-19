#include "DesignCenter.h"

#include "Document.h"
#include "Dxf.h"
#include "Icons.h"
#include "StartPage.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QFileSystemModel>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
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
enum Kind { KindBlock = 1, KindLayer, KindStyle, KindXref };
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
    contentLayout->addWidget(m_content, 1);
    auto* buttons = new QHBoxLayout;
    m_add = new QPushButton(tr("Add to Drawing"), contentPanel);
    m_add->setToolTip(tr("Bring the selected blocks, layers and text styles to the current drawing"));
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
            Content c;
            c.title = item->text();
            c.path = path;
            c.layers = doc->layers();
            for (const auto& [key, def] : doc->blocks())
                if (def->isXref())
                    c.xrefs.push_back(def->name);
                else if (!def->name.startsWith(QLatin1Char('*')))
                    c.blocks.push_back(def);
            c.styles = doc->textStyles();
            showContent(c);
        } else {
            showFile(path);
        }
    };
    connect(m_open, &QListWidget::currentItemChanged, this, listClicked);
    connect(m_history, &QListWidget::currentItemChanged, this, listClicked);
    connect(m_content, &QTreeWidget::itemSelectionChanged, this, &DesignCenter::updateButtons);
    connect(m_content, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem* item) {
        if (item && item->data(0, Qt::UserRole).toInt() == KindBlock)
            addSelected(true);
        else if (item && item->data(0, Qt::UserRole).toInt() != 0)
            addSelected(false);
    });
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
        auto c = std::make_shared<Content>();
        c->title = info.fileName();
        c->path = info.absoluteFilePath();
        c->layers = d.tables.layers;
        for (const auto& [k, def] : d.tables.blocks)
            if (def->isXref())
                c->xrefs.push_back(def->name);
            else if (!def->name.startsWith(QLatin1Char('*')) && !def->name.contains(QLatin1Char('|')))
                c->blocks.push_back(def);
        c->styles = d.tables.textStyles;
        it = m_cache.emplace(key, c).first;
    }
    showContent(*it->second);
}

void DesignCenter::showContent(const Content& c)
{
    m_current = c;
    m_title->setText(QStringLiteral("<b>%1</b>").arg(c.title.toHtmlEscaped()));
    m_content->clear();
    auto category = [&](const QString& text, const QString& iconName, int count) {
        auto* item = new QTreeWidgetItem(m_content, {QStringLiteral("%1 (%2)").arg(text).arg(count)});
        item->setIcon(0, Icons::get(iconName));
        item->setFlags(Qt::ItemIsEnabled);
        return item;
    };
    QTreeWidgetItem* blocks = category(tr("Blocks"), QStringLiteral("insert"), int(c.blocks.size()));
    for (int i = 0; i < int(c.blocks.size()); ++i) {
        auto* item = new QTreeWidgetItem(blocks, {c.blocks[size_t(i)]->name});
        item->setData(0, Qt::UserRole, KindBlock);
        item->setData(0, Qt::UserRole + 1, i);
        item->setToolTip(0, tr("Double click to insert"));
    }
    QTreeWidgetItem* layers = category(tr("Layers"), QStringLiteral("layers"), int(c.layers.size()));
    for (int i = 0; i < int(c.layers.size()); ++i) {
        const Layer& l = c.layers[size_t(i)];
        QPixmap swatch(12, 12);
        swatch.fill(l.color.toQColor());
        auto* item = new QTreeWidgetItem(layers, {l.name});
        item->setIcon(0, QIcon(swatch));
        item->setData(0, Qt::UserRole, KindLayer);
        item->setData(0, Qt::UserRole + 1, i);
    }
    QTreeWidgetItem* styles = category(tr("Text Styles"), QStringLiteral("text"), int(c.styles.size()));
    for (int i = 0; i < int(c.styles.size()); ++i) {
        auto* item = new QTreeWidgetItem(styles, {c.styles[size_t(i)].name});
        item->setData(0, Qt::UserRole, KindStyle);
        item->setData(0, Qt::UserRole + 1, i);
    }
    if (!c.xrefs.empty()) {
        QTreeWidgetItem* xrefs = category(tr("Xrefs"), QStringLiteral("xref"), int(c.xrefs.size()));
        for (const QString& x : c.xrefs) {
            auto* item = new QTreeWidgetItem(xrefs, {x});
            item->setFlags(Qt::ItemIsEnabled);
        }
    }
    m_content->expandItem(blocks);
    updateButtons();
}

void DesignCenter::updateButtons()
{
    bool any = false, oneBlock = false;
    const auto items = m_content->selectedItems();
    for (QTreeWidgetItem* item : items)
        any |= item->data(0, Qt::UserRole).toInt() != 0;
    oneBlock = items.size() == 1 && items.front()->data(0, Qt::UserRole).toInt() == KindBlock;
    m_add->setEnabled(any);
    m_insert->setEnabled(oneBlock);
    const bool file = !m_current.path.isEmpty() && QFileInfo::exists(m_current.path);
    m_openButton->setEnabled(file);
    m_xrefButton->setEnabled(file);
}

void DesignCenter::addSelected(bool insert)
{
    Document* doc = m_cb.target ? m_cb.target() : nullptr;
    if (!doc)
        return;
    std::vector<BlockDefPtr> blocks;
    std::vector<Layer> layers;
    std::vector<TextStyle> styles;
    QString firstBlock;
    for (QTreeWidgetItem* item : m_content->selectedItems()) {
        const int i = item->data(0, Qt::UserRole + 1).toInt();
        switch (item->data(0, Qt::UserRole).toInt()) {
        case KindBlock:
            if (i >= 0 && i < int(m_current.blocks.size())) {
                blocks.push_back(m_current.blocks[size_t(i)]);
                if (firstBlock.isEmpty())
                    firstBlock = m_current.blocks[size_t(i)]->name;
            }
            break;
        case KindLayer:
            if (i >= 0 && i < int(m_current.layers.size()))
                layers.push_back(m_current.layers[size_t(i)]);
            break;
        case KindStyle:
            if (i >= 0 && i < int(m_current.styles.size()))
                styles.push_back(m_current.styles[size_t(i)]);
            break;
        default:
            break;
        }
    }
    if (blocks.empty() && layers.empty() && styles.empty())
        return;
    const Document::ImportCount n = doc->importContent(blocks, layers, styles, m_current.layers, tr("DesignCenter"));
    if (m_cb.message) {
        QStringList parts;
        if (n.blocks)
            parts << tr("%n block(s)", nullptr, n.blocks);
        if (n.layers)
            parts << tr("%n layer(s)", nullptr, n.layers);
        if (n.styles)
            parts << tr("%n text style(s)", nullptr, n.styles);
        m_cb.message(parts.isEmpty() ? tr("Nothing added: the names already exist in this drawing.")
                                     : tr("Added from %1: %2").arg(m_current.title, parts.join(QStringLiteral(", "))));
    }
    if (insert && !firstBlock.isEmpty() && m_cb.insertBlock)
        m_cb.insertBlock(firstBlock);
}
