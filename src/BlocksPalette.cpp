#include "BlocksPalette.h"

#include "BlockDialogs.h"
#include "Document.h"
#include "Dxf.h"
#include "Icons.h"

#include <QCheckBox>
#include <QDateTime>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QSettings>
#include <QTabBar>
#include <QTabWidget>
#include <QToolButton>
#include <QVBoxLayout>

namespace {
constexpr int RoleFile = Qt::UserRole + 1;
constexpr int RoleBlock = Qt::UserRole + 2;
const QSize kThumb(64, 64);

bool visibleBlock(const BlockDefinition& def)
{
    // Como na paleta do AutoCAD: sem blocos anônimos (*U, *D...), xrefs e blocos de xref.
    return !def.name.startsWith(QLatin1Char('*')) && !def.name.contains(QLatin1Char('|')) && !def.isXref();
}

QString fileKey(const QString& file)
{
    const QFileInfo info(file);
    return info.absoluteFilePath() + QLatin1Char('|') + info.lastModified().toString(Qt::ISODateWithMs);
}

double number(const QLineEdit* e, double fallback)
{
    bool ok = false;
    const double v = e->text().trimmed().replace(QLatin1Char(','), QLatin1Char('.')).toDouble(&ok);
    return ok ? v : fallback;
}
} // namespace

BlocksPalette::BlocksPalette(Callbacks callbacks, QWidget* parent) : QWidget(parent), m_cb(std::move(callbacks))
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(4, 4, 4, 4);

    auto* top = new QHBoxLayout;
    m_filter = new QLineEdit(this);
    m_filter->setPlaceholderText(tr("Filter..."));
    m_filter->setClearButtonEnabled(true);
    connect(m_filter, &QLineEdit::textChanged, this, &BlocksPalette::applyFilter);
    top->addWidget(m_filter, 1);
    auto* browse = new QToolButton(this);
    browse->setText(QStringLiteral("..."));
    browse->setToolTip(tr("Browse for a drawing or a folder of drawings to use as a block library"));
    connect(browse, &QToolButton::clicked, this, &BlocksPalette::chooseLibrary);
    top->addWidget(browse);
    layout->addLayout(top);

    m_tabs = new QTabWidget(this);
    m_tabs->tabBar()->setElideMode(Qt::ElideNone);
    m_tabs->tabBar()->setExpanding(true);
    m_tabs->setUsesScrollButtons(false);
    auto makeList = [this](const QString& title) {
        auto* list = new QListWidget(this);
        list->setViewMode(QListView::IconMode);
        list->setIconSize(kThumb);
        list->setGridSize(QSize(kThumb.width() + 24, kThumb.height() + 30));
        list->setResizeMode(QListView::Adjust);
        list->setMovement(QListView::Static);
        list->setWordWrap(true);
        list->setUniformItemSizes(true);
        list->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(list, &QListWidget::itemClicked, this, &BlocksPalette::activate);
        connect(list, &QListWidget::customContextMenuRequested, this,
                [this, list](const QPoint& pos) { contextMenu(list, pos); });
        m_tabs->addTab(list, title);
        return list;
    };
    m_current = makeList(tr("Current Drawing"));
    m_recent = makeList(tr("Recent"));
    m_favorites = makeList(tr("Favorites"));
    auto* libPage = new QWidget(this);
    auto* libLayout = new QVBoxLayout(libPage);
    libLayout->setContentsMargins(0, 0, 0, 0);
    m_libraryPath = new QLabel(libPage);
    m_libraryPath->setWordWrap(true);
    libLayout->addWidget(m_libraryPath);
    m_library = new QListWidget(libPage);
    m_library->setViewMode(QListView::IconMode);
    m_library->setIconSize(kThumb);
    m_library->setGridSize(QSize(kThumb.width() + 24, kThumb.height() + 30));
    m_library->setResizeMode(QListView::Adjust);
    m_library->setMovement(QListView::Static);
    m_library->setWordWrap(true);
    m_library->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_library, &QListWidget::itemClicked, this, &BlocksPalette::activate);
    connect(m_library, &QListWidget::customContextMenuRequested, this,
            [this](const QPoint& pos) { contextMenu(m_library, pos); });
    libLayout->addWidget(m_library, 1);
    m_tabs->addTab(libPage, tr("Libraries"));
    connect(m_tabs, &QTabWidget::currentChanged, this, [this] { refresh(); });
    layout->addWidget(m_tabs, 1);

    // Opções (como no rodapé da paleta do AutoCAD).
    auto* box = new QGroupBox(tr("Options"), this);
    auto* grid = new QGridLayout(box);
    grid->setContentsMargins(6, 6, 6, 6);
    auto field = [box](const QString& text) {
        auto* e = new QLineEdit(text, box);
        e->setMaximumWidth(70);
        return e;
    };
    m_pointOnScreen = new QCheckBox(tr("Insertion Point"), box);
    m_pointOnScreen->setChecked(true);
    m_px = field(QStringLiteral("0"));
    m_py = field(QStringLiteral("0"));
    grid->addWidget(m_pointOnScreen, 0, 0);
    grid->addWidget(new QLabel(QStringLiteral("X:"), box), 0, 1);
    grid->addWidget(m_px, 0, 2);
    grid->addWidget(new QLabel(QStringLiteral("Y:"), box), 0, 3);
    grid->addWidget(m_py, 0, 4);
    m_scaleOnScreen = new QCheckBox(tr("Scale"), box);
    m_sx = field(QStringLiteral("1"));
    m_sy = field(QStringLiteral("1"));
    grid->addWidget(m_scaleOnScreen, 1, 0);
    grid->addWidget(new QLabel(QStringLiteral("X:"), box), 1, 1);
    grid->addWidget(m_sx, 1, 2);
    grid->addWidget(new QLabel(QStringLiteral("Y:"), box), 1, 3);
    grid->addWidget(m_sy, 1, 4);
    m_rotationOnScreen = new QCheckBox(tr("Rotation"), box);
    m_angle = field(QStringLiteral("0"));
    grid->addWidget(m_rotationOnScreen, 2, 0);
    grid->addWidget(new QLabel(tr("Angle"), box), 2, 1);
    grid->addWidget(m_angle, 2, 2);
    m_repeat = new QCheckBox(tr("Repeat Placement"), box);
    m_explode = new QCheckBox(tr("Explode"), box);
    grid->addWidget(m_repeat, 3, 0, 1, 5);
    grid->addWidget(m_explode, 4, 0, 1, 5);
    auto sync = [this] {
        // Marcado = pergunta na tela; desmarcado = usa os valores digitados.
        m_px->setEnabled(!m_pointOnScreen->isChecked());
        m_py->setEnabled(!m_pointOnScreen->isChecked());
        m_sx->setEnabled(!m_scaleOnScreen->isChecked());
        m_sy->setEnabled(!m_scaleOnScreen->isChecked());
        m_angle->setEnabled(!m_rotationOnScreen->isChecked());
    };
    for (QCheckBox* c : {m_pointOnScreen, m_scaleOnScreen, m_rotationOnScreen})
        connect(c, &QCheckBox::toggled, this, sync);
    sync();
    layout->addWidget(box);

    QSettings s;
    m_repeat->setChecked(s.value(QStringLiteral("blocksPalette/repeat"), false).toBool());
    m_explode->setChecked(s.value(QStringLiteral("blocksPalette/explode"), false).toBool());
    connect(m_repeat, &QCheckBox::toggled, this, [](bool on) { QSettings().setValue(QStringLiteral("blocksPalette/repeat"), on); });
    connect(m_explode, &QCheckBox::toggled, this, [](bool on) { QSettings().setValue(QStringLiteral("blocksPalette/explode"), on); });
}

BlocksPalette::Options BlocksPalette::options() const
{
    Options o;
    o.pointOnScreen = m_pointOnScreen->isChecked();
    o.point = {number(m_px, 0.0), number(m_py, 0.0)};
    o.scaleOnScreen = m_scaleOnScreen->isChecked();
    o.scaleX = number(m_sx, 1.0);
    o.scaleY = number(m_sy, o.scaleX);
    if (o.scaleX == 0.0)
        o.scaleX = 1.0;
    if (o.scaleY == 0.0)
        o.scaleY = o.scaleX;
    o.rotationOnScreen = m_rotationOnScreen->isChecked();
    o.rotationDeg = number(m_angle, 0.0);
    o.repeat = m_repeat->isChecked();
    o.explode = m_explode->isChecked();
    return o;
}

void BlocksPalette::showTab(int index)
{
    if (index >= 0 && index < m_tabs->count())
        m_tabs->setCurrentIndex(index);
    refresh();
}

void BlocksPalette::refresh()
{
    switch (m_tabs->currentIndex()) {
    case 0: fillCurrent(); break;
    case 1: fillRecent(); break;
    case 2: fillFavorites(); break;
    default: fillLibrary(); break;
    }
}

void BlocksPalette::fill(QListWidget* list, const std::vector<std::pair<Source, BlockDefPtr>>& items)
{
    list->clear();
    for (const auto& [src, def] : items) {
        const QString name = src.block.isEmpty() ? QFileInfo(src.file).completeBaseName() : src.block;
        auto* item = new QListWidgetItem(name, list);
        if (def)
            item->setIcon(QIcon(entitiesPreview(def->entities, kThumb)));
        QString tip = tr("Block Name: %1").arg(name);
        if (def && !def->description.isEmpty())
            tip += QLatin1Char('\n') + def->description;
        if (!src.file.isEmpty())
            tip += QLatin1Char('\n') + QDir::toNativeSeparators(src.file);
        if (def)
            tip += QLatin1Char('\n') + tr("Dynamic: %1").arg(def->isDynamic() ? tr("Yes") : tr("No"));
        item->setToolTip(tip);
        item->setData(RoleFile, src.file);
        item->setData(RoleBlock, src.block);
    }
    applyFilter();
}

void BlocksPalette::fillCurrent()
{
    std::vector<std::pair<Source, BlockDefPtr>> items;
    if (Document* doc = m_cb.target ? m_cb.target() : nullptr)
        for (const auto& [key, def] : doc->blocks())
            if (def && visibleBlock(*def))
                items.push_back({Source{QString(), def->name}, def});
    fill(m_current, items);
}

void BlocksPalette::fillRecent()
{
    std::vector<std::pair<Source, BlockDefPtr>> items;
    for (const QString& entry : QSettings().value(QStringLiteral("blocksPalette/recent")).toStringList()) {
        const Source s{entry.section(QLatin1Char('|'), 0, 0), entry.section(QLatin1Char('|'), 1)};
        if (BlockDefPtr def = resolve(s))
            items.push_back({s, def});
    }
    fill(m_recent, items);
}

void BlocksPalette::fillFavorites()
{
    std::vector<std::pair<Source, BlockDefPtr>> items;
    for (const QString& entry : QSettings().value(QStringLiteral("blocksPalette/favorites")).toStringList()) {
        const Source s{entry.section(QLatin1Char('|'), 0, 0), entry.section(QLatin1Char('|'), 1)};
        if (s.file.isEmpty())
            continue; // favoritos guardam sempre o arquivo de origem
        if (BlockDefPtr def = resolve(s))
            items.push_back({s, def});
    }
    fill(m_favorites, items);
}

void BlocksPalette::fillLibrary()
{
    const QString path = QSettings().value(QStringLiteral("blocksPalette/library")).toString();
    std::vector<std::pair<Source, BlockDefPtr>> items;
    if (path.isEmpty()) {
        m_libraryPath->setText(tr("Click \"...\" to choose a drawing or a folder of drawings."));
    } else {
        m_libraryPath->setText(QFileInfo(path).fileName());
        m_libraryPath->setToolTip(QDir::toNativeSeparators(path));
        const QFileInfo info(path);
        if (info.isDir()) {
            // Pasta: cada desenho vira um bloco (como no AutoCAD).
            const QDir dir(path);
            for (const QFileInfo& f : dir.entryInfoList({QStringLiteral("*.dxf")}, QDir::Files, QDir::Name)) {
                const Source s{f.absoluteFilePath(), QString()};
                items.push_back({s, resolve(s)});
            }
        } else if (const FileContent* c = load(path)) {
            for (const auto& [key, def] : c->tables->blocks)
                if (def && visibleBlock(*def))
                    items.push_back({Source{info.absoluteFilePath(), def->name}, def});
        }
    }
    fill(m_library, items);
}

void BlocksPalette::applyFilter()
{
    const QString f = m_filter->text().trimmed();
    for (QListWidget* list : {m_current, m_recent, m_favorites, m_library})
        for (int i = 0; i < list->count(); ++i)
            list->item(i)->setHidden(!f.isEmpty() && !list->item(i)->text().contains(f, Qt::CaseInsensitive));
}

const BlocksPalette::FileContent* BlocksPalette::load(const QString& file)
{
    if (!QFileInfo::exists(file))
        return nullptr;
    const QString key = fileKey(file);
    auto it = m_files.find(key);
    if (it == m_files.end()) {
        DxfDrawing d;
        QString error;
        if (!readDxfFile(file, d, &error)) {
            if (m_cb.message)
                m_cb.message(tr("Could not read %1: %2").arg(QDir::toNativeSeparators(file), error));
            return nullptr;
        }
        auto c = std::make_shared<FileContent>();
        c->tables = std::make_shared<DocTables>(d.tables);
        for (EntityPtr& e : d.entities)
            if (e && e->space == 0)
                c->modelEntities.push_back(std::move(e));
        it = m_files.emplace(key, c).first;
    }
    return it->second.get();
}

BlockDefPtr BlocksPalette::resolve(const Source& s)
{
    if (s.file.isEmpty()) {
        Document* doc = m_cb.target ? m_cb.target() : nullptr;
        return doc ? doc->block(s.block) : nullptr;
    }
    const FileContent* c = load(s.file);
    if (!c)
        return nullptr;
    if (s.block.isEmpty()) {
        auto def = std::make_shared<BlockDefinition>();
        def->name = QFileInfo(s.file).completeBaseName();
        def->entities = c->modelEntities;
        return def;
    }
    const auto it = c->tables->blocks.find(s.block.toUpper());
    return it == c->tables->blocks.end() ? nullptr : it->second;
}

QString BlocksPalette::importIntoDrawing(const Source& s)
{
    Document* doc = m_cb.target ? m_cb.target() : nullptr;
    if (!doc)
        return {};
    if (s.file.isEmpty())
        return doc->block(s.block) ? s.block : QString();
    const BlockDefPtr def = resolve(s);
    if (!def)
        return {};
    if (doc->block(def->name))
        return def->name; // já existe neste desenho: usa a definição daqui
    const FileContent* c = load(s.file);
    Document::ImportSet set;
    set.blocks.push_back(def);
    doc->importContent(set, *c->tables, tr("Blocks"));
    return doc->block(def->name) ? def->name : QString();
}

void BlocksPalette::remember(const Source& s)
{
    QSettings settings;
    QStringList recent = settings.value(QStringLiteral("blocksPalette/recent")).toStringList();
    const QString entry = s.file + QLatin1Char('|') + s.block;
    recent.removeAll(entry);
    // Bloco do desenho atual sem arquivo salvo só faz sentido enquanto o desenho está aberto.
    recent.prepend(entry);
    while (recent.size() > 30)
        recent.removeLast();
    settings.setValue(QStringLiteral("blocksPalette/recent"), recent);
}

void BlocksPalette::activate(QListWidgetItem* item)
{
    if (!item)
        return;
    const Source s{item->data(RoleFile).toString(), item->data(RoleBlock).toString()};
    const QString name = importIntoDrawing(s);
    if (name.isEmpty()) {
        if (m_cb.message)
            m_cb.message(tr("Block \"%1\" not found.").arg(item->text()));
        return;
    }
    remember(s);
    if (m_cb.insert)
        m_cb.insert(name, options());
}

bool BlocksPalette::insertByName(const QString& name)
{
    refresh();
    auto* list = qobject_cast<QListWidget*>(m_tabs->currentWidget());
    if (!list)
        list = m_library;
    for (int i = 0; i < list->count(); ++i)
        if (list->item(i)->text().compare(name, Qt::CaseInsensitive) == 0) {
            list->setCurrentRow(i);
            activate(list->item(i));
            return true;
        }
    return false;
}

void BlocksPalette::contextMenu(QListWidget* list, const QPoint& pos)
{
    QListWidgetItem* item = list->itemAt(pos);
    QMenu menu(this);
    if (item) {
        const Source s{item->data(RoleFile).toString(), item->data(RoleBlock).toString()};
        menu.addAction(tr("Insert"), this, [this, item] { activate(item); });
        if (list == m_favorites) {
            menu.addAction(tr("Remove from Favorites"), this, [this, s] {
                QSettings settings;
                QStringList fav = settings.value(QStringLiteral("blocksPalette/favorites")).toStringList();
                fav.removeAll(s.file + QLatin1Char('|') + s.block);
                settings.setValue(QStringLiteral("blocksPalette/favorites"), fav);
                fillFavorites();
            });
        } else if (!s.file.isEmpty()) {
            menu.addAction(tr("Copy to Favorites"), this, [s] {
                QSettings settings;
                QStringList fav = settings.value(QStringLiteral("blocksPalette/favorites")).toStringList();
                const QString entry = s.file + QLatin1Char('|') + s.block;
                if (!fav.contains(entry))
                    fav.append(entry);
                settings.setValue(QStringLiteral("blocksPalette/favorites"), fav);
            });
        }
        if (list == m_recent)
            menu.addAction(tr("Remove from Recent"), this, [this, s] {
                QSettings settings;
                QStringList rec = settings.value(QStringLiteral("blocksPalette/recent")).toStringList();
                rec.removeAll(s.file + QLatin1Char('|') + s.block);
                settings.setValue(QStringLiteral("blocksPalette/recent"), rec);
                fillRecent();
            });
        menu.addSeparator();
    }
    menu.addAction(tr("Refresh"), this, [this] { m_files.clear(); refresh(); });
    menu.exec(list->viewport()->mapToGlobal(pos));
}

void BlocksPalette::chooseLibrary()
{
    QSettings settings;
    const QString last = settings.value(QStringLiteral("blocksPalette/library")).toString();
    QMenu menu(this);
    QAction* file = menu.addAction(tr("Drawing (blocks inside it)..."));
    QAction* folder = menu.addAction(tr("Folder (each drawing is a block)..."));
    QAction* chosen = menu.exec(QCursor::pos());
    QString path;
    if (chosen == file)
        path = QFileDialog::getOpenFileName(this, tr("Block library"), last.isEmpty() ? QDir::homePath() : last,
                                            tr("Drawings (*.dxf)"));
    else if (chosen == folder)
        path = QFileDialog::getExistingDirectory(this, tr("Block library"), last.isEmpty() ? QDir::homePath() : last);
    if (path.isEmpty())
        return;
    settings.setValue(QStringLiteral("blocksPalette/library"), path);
    m_tabs->setCurrentIndex(3);
    fillLibrary();
}
