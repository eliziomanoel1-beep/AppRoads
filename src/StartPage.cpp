#include "StartPage.h"

#include <QCryptographicHash>
#include <QDesktopServices>
#include <QDir>
#include <QEvent>
#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QListWidget>
#include <QLocale>
#include <QMenu>
#include <QPainter>
#include <QSettings>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QToolButton>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>

namespace {

constexpr int kMaxRecent = 30;
constexpr int kThumbW = 220;
constexpr int kThumbH = 140;

enum Column { ColName, ColType, ColOpened, ColPinned, ColMore };

QIcon modeIcon(bool grid)
{
    QPixmap pm(32, 32);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(200, 210, 225));
    if (grid) {
        for (int r = 0; r < 2; ++r)
            for (int c = 0; c < 2; ++c)
                p.drawRoundedRect(QRectF(5 + c * 12, 5 + r * 12, 10, 10), 2, 2);
    } else {
        for (int r = 0; r < 3; ++r) {
            p.drawRoundedRect(QRectF(5, 6 + r * 8, 4, 4), 1, 1);
            p.drawRoundedRect(QRectF(11, 6 + r * 8, 16, 4), 1, 1);
        }
    }
    return QIcon(pm);
}

// Ícone de arquivo DXF (folha com a etiqueta).
QIcon fileIcon()
{
    QPixmap pm(32, 32);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(QColor(210, 220, 232), 1.6));
    p.setBrush(QColor(52, 62, 76));
    p.drawPolygon(QPolygonF({QPointF(7, 3), QPointF(20, 3), QPointF(26, 9), QPointF(26, 29), QPointF(7, 29)}));
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(47, 111, 214));
    p.drawRoundedRect(QRectF(3, 17, 20, 10), 2, 2);
    p.setPen(Qt::white);
    QFont f = p.font();
    f.setPixelSize(8);
    f.setBold(true);
    p.setFont(f);
    p.drawText(QRectF(3, 17, 20, 10), Qt::AlignCenter, QStringLiteral("DXF"));
    return QIcon(pm);
}

QIcon pinIcon(bool on)
{
    QPixmap pm(32, 32);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    const QColor c = on ? QColor(96, 165, 250) : QColor(110, 122, 138);
    p.setPen(QPen(c, 2.2, Qt::SolidLine, Qt::RoundCap));
    p.setBrush(on ? QBrush(c) : QBrush(Qt::NoBrush));
    p.drawEllipse(QPointF(16, 11), 6, 6);
    p.drawLine(QPointF(16, 17), QPointF(16, 28));
    return QIcon(pm);
}

QIcon moreIcon()
{
    QPixmap pm(32, 32);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(170, 182, 198));
    for (int i = 0; i < 3; ++i)
        p.drawEllipse(QPointF(8 + i * 8, 16), 2.2, 2.2);
    return QIcon(pm);
}

QPixmap framedThumb(const QString& path, bool pinned)
{
    QPixmap pm(kThumbW, kThumbH);
    pm.fill(QColor(33, 40, 48));
    QPainter p(&pm);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.setRenderHint(QPainter::Antialiasing);
    const QPixmap src(StartPage::thumbnailPath(path));
    if (!src.isNull()) {
        const QPixmap scaled = src.scaled(kThumbW, kThumbH, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        p.drawPixmap((kThumbW - scaled.width()) / 2, (kThumbH - scaled.height()) / 2, scaled);
    } else {
        p.setPen(QColor(150, 165, 185));
        QFont f = p.font();
        f.setPointSize(18);
        f.setBold(true);
        p.setFont(f);
        p.drawText(QRect(0, 0, kThumbW, kThumbH), Qt::AlignCenter, QStringLiteral("DXF"));
    }
    p.setPen(QPen(QColor(70, 90, 115), 2));
    p.setBrush(Qt::NoBrush);
    p.drawRect(QRectF(1, 1, kThumbW - 2, kThumbH - 2));
    if (pinned)
        p.drawPixmap(kThumbW - 30, 4, pinIcon(true).pixmap(26, 26));
    return pm;
}

QStringList pinnedList() { return QSettings().value(QStringLiteral("pinnedFiles")).toStringList(); }

bool samePath(const QString& a, const QString& b) { return a.compare(b, Qt::CaseInsensitive) == 0; }

void saveRecent(QList<StartPage::Recent> list)
{
    std::sort(list.begin(), list.end(), [](const auto& a, const auto& b) { return a.opened > b.opened; });
    QStringList raw;
    for (const auto& r : list)
        raw << r.path + QLatin1Char('|') + r.opened.toString(Qt::ISODate);
    QSettings().setValue(QStringLiteral("recentFiles"), raw);
}

} // namespace

QList<StartPage::Recent> StartPage::recentFiles()
{
    QList<Recent> out;
    const QStringList pins = pinnedList();
    const QStringList raw = QSettings().value(QStringLiteral("recentFiles")).toStringList();
    for (const QString& line : raw) {
        const int bar = line.lastIndexOf(QLatin1Char('|'));
        if (bar <= 0)
            continue;
        Recent r{line.left(bar), QDateTime::fromString(line.mid(bar + 1), Qt::ISODate), false};
        r.pinned = std::any_of(pins.begin(), pins.end(), [&](const QString& p) { return samePath(p, r.path); });
        out.push_back(r);
    }
    std::sort(out.begin(), out.end(), [](const Recent& a, const Recent& b) {
        if (a.pinned != b.pinned)
            return a.pinned;
        return a.opened > b.opened;
    });
    return out;
}

void StartPage::addRecent(const QString& path)
{
    const QString abs = QFileInfo(path).absoluteFilePath();
    QList<Recent> list = recentFiles();
    list.erase(std::remove_if(list.begin(), list.end(), [&](const Recent& r) { return samePath(r.path, abs); }),
               list.end());
    list.prepend({abs, QDateTime::currentDateTime(), false});
    // Os fixados nunca saem da lista; dos outros, sai o mais antigo.
    while (list.size() > kMaxRecent) {
        auto it = std::find_if(list.rbegin(), list.rend(), [](const Recent& r) { return !r.pinned; });
        if (it == list.rend())
            break;
        list.erase(std::next(it).base());
    }
    saveRecent(list);
}

void StartPage::removeRecent(const QString& path)
{
    QList<Recent> list = recentFiles();
    list.erase(std::remove_if(list.begin(), list.end(), [&](const Recent& r) { return samePath(r.path, path); }),
               list.end());
    saveRecent(list);
    setPinned(path, false);
}

void StartPage::setPinned(const QString& path, bool pinned)
{
    QStringList pins = pinnedList();
    pins.erase(std::remove_if(pins.begin(), pins.end(), [&](const QString& p) { return samePath(p, path); }), pins.end());
    if (pinned)
        pins << path;
    QSettings().setValue(QStringLiteral("pinnedFiles"), pins);
}

QString StartPage::thumbnailPath(const QString& drawingPath)
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + QStringLiteral("/thumbs");
    QDir().mkpath(dir);
    const QByteArray key = QCryptographicHash::hash(QFileInfo(drawingPath).absoluteFilePath().toLower().toUtf8(),
                                                    QCryptographicHash::Md5)
                               .toHex();
    return dir + QLatin1Char('/') + QString::fromLatin1(key) + QStringLiteral(".png");
}

StartPage::StartPage(QWidget* parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("StartPage"));
    setAttribute(Qt::WA_StyledBackground, true);
    setStyleSheet(QStringLiteral(
        "#StartPage { background: #252d38; }"
        "#StartSide { background: #1a2028; }"
        "#StartTitle { color: #eef3f8; font-size: 20pt; font-weight: 700; }"
        "#StartSubtitle { color: #8fa0b3; font-size: 10pt; }"
        "#StartSection { color: #e6edf5; font-size: 16pt; }"
        "#StartEmpty { color: #8a98a8; font-size: 11pt; }"
        "QToolButton#StartBtn, QToolButton#StartArrow { color: #e6edf5; background: transparent;"
        "  border: 1px solid #5b6b7e; font-size: 10.5pt; padding: 7px 14px; }"
        "QToolButton#StartBtn { text-align: left; }"
        "QToolButton#StartArrow { border-left: none; padding: 7px 4px; }"
        "QToolButton#StartBtn:hover, QToolButton#StartArrow:hover { background: #2f6fd6; border-color: #60a5fa; }"
        "QToolButton#StartArrow::menu-indicator { image: none; width: 0px; }"
        "QToolButton#StartNav { color: #dfe6ee; background: transparent; border: none; text-align: left;"
        "  padding: 10px 30px; font-size: 10.5pt; }"
        "QToolButton#StartNav:checked { background: #2c3644; font-weight: 600; border-left: 3px solid #2f6fd6; }"
        "QToolButton#StartLink { color: #60a5fa; background: transparent; border: none; text-align: left;"
        "  padding: 4px 30px; font-size: 10.5pt; }"
        "QToolButton#StartLink:hover { color: #93c5fd; }"
        "QToolButton#StartMode { background: transparent; border: 1px solid transparent; border-radius: 4px; padding: 2px; }"
        "QToolButton#StartMode:checked { background: #2a3a50; border-color: #4a78b8; }"
        "QTreeWidget#StartTable { background: transparent; border: none; color: #dfe6ee; font-size: 10.5pt; outline: none; }"
        "QTreeWidget#StartTable::item { height: 46px; border-bottom: 1px solid #343f4d; padding-left: 6px; }"
        "QTreeWidget#StartTable::item:hover { background: #2c3644; }"
        "QTreeWidget#StartTable::item:selected { background: #2a3a50; }"
        "QTreeWidget#StartTable QHeaderView::section { background: #2f3a48; color: #e6edf5; font-weight: 600;"
        "  font-size: 10.5pt; border: none; padding: 12px 12px; }"
        "QListWidget#StartGrid { background: transparent; border: none; color: #dfe6ee; font-size: 10pt; outline: none; }"
        "QListWidget#StartGrid::item { border-radius: 6px; padding: 6px; }"
        "QListWidget#StartGrid::item:hover { background: #2c3644; }"
        "QListWidget#StartGrid::item:selected { background: #2a3a50; }"));

    auto* root = new QHBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // ---- barra lateral: nome, Abrir e Novo (com setas), seções e links
    auto* side = new QWidget(this);
    side->setObjectName(QStringLiteral("StartSide"));
    side->setAttribute(Qt::WA_StyledBackground, true);
    side->setFixedWidth(300);
    auto* sl = new QVBoxLayout(side);
    sl->setContentsMargins(0, 56, 0, 24);
    sl->setSpacing(0);
    auto padded = [](QWidget* w) {
        auto* row = new QHBoxLayout;
        row->setContentsMargins(30, 0, 30, 0);
        row->setSpacing(0);
        row->addWidget(w);
        return row;
    };
    m_title = new QLabel(QStringLiteral("InfoModel 3D"), side);
    m_title->setObjectName(QStringLiteral("StartTitle"));
    sl->addLayout(padded(m_title));
    m_subtitle = new QLabel(side);
    m_subtitle->setObjectName(QStringLiteral("StartSubtitle"));
    sl->addLayout(padded(m_subtitle));
    sl->addSpacing(48);

    auto splitButton = [&](QToolButton*& main, QToolButton*& arrow) {
        auto* row = new QHBoxLayout;
        row->setContentsMargins(30, 0, 30, 0);
        row->setSpacing(0);
        main = new QToolButton(side);
        main->setObjectName(QStringLiteral("StartBtn"));
        main->setToolButtonStyle(Qt::ToolButtonTextOnly);
        main->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        main->setCursor(Qt::PointingHandCursor);
        arrow = new QToolButton(side);
        arrow->setObjectName(QStringLiteral("StartArrow"));
        arrow->setText(QStringLiteral("▾"));
        arrow->setPopupMode(QToolButton::InstantPopup);
        arrow->setFixedWidth(34);
        arrow->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Preferred);
        arrow->setCursor(Qt::PointingHandCursor);
        row->addWidget(main, 1);
        row->addWidget(arrow);
        sl->addLayout(row);
    };
    splitButton(m_openButton, m_openArrow);
    sl->addSpacing(12);
    splitButton(m_newButton, m_newArrow);
    connect(m_openButton, &QToolButton::clicked, this, &StartPage::openRequested);
    connect(m_newButton, &QToolButton::clicked, this, &StartPage::newRequested);
    auto* openMenu = new QMenu(m_openArrow);
    m_openArrow->setMenu(openMenu);
    connect(openMenu, &QMenu::aboutToShow, this, [this, openMenu] {
        openMenu->clear();
        openMenu->addAction(tr("Open..."), this, &StartPage::openRequested);
        const QList<Recent> list = recentFiles();
        if (!list.isEmpty()) {
            openMenu->addSeparator();
            for (int i = 0; i < std::min(int(list.size()), 8); ++i) {
                const QString path = list[i].path;
                openMenu->addAction(QFileInfo(path).fileName(), this, [this, path] { emit openRecentRequested(path); });
            }
        }
    });
    auto* newMenu = new QMenu(m_newArrow);
    m_newArrow->setMenu(newMenu);
    connect(newMenu, &QMenu::aboutToShow, this, [this, newMenu] {
        newMenu->clear();
        newMenu->addAction(tr("New drawing"), this, &StartPage::newRequested);
        newMenu->addAction(tr("New from a template (DXF)..."), this, &StartPage::newFromTemplateRequested);
    });

    sl->addSpacing(36);
    m_recentNav = new QToolButton(side);
    m_recentNav->setObjectName(QStringLiteral("StartNav"));
    m_recentNav->setCheckable(true);
    m_recentNav->setChecked(true);
    m_recentNav->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    connect(m_recentNav, &QToolButton::clicked, this, [this] { m_recentNav->setChecked(true); });
    sl->addWidget(m_recentNav);
    sl->addStretch();
    auto* line = new QFrame(side);
    line->setFrameShape(QFrame::HLine);
    line->setStyleSheet(QStringLiteral("color: #3a4553;"));
    sl->addLayout(padded(line));
    sl->addSpacing(14);
    m_helpLink = new QToolButton(side);
    m_helpLink->setObjectName(QStringLiteral("StartLink"));
    m_helpLink->setCursor(Qt::PointingHandCursor);
    connect(m_helpLink, &QToolButton::clicked, this, &StartPage::helpRequested);
    sl->addWidget(m_helpLink);
    root->addWidget(side);

    // ---- centro: recentes
    auto* center = new QVBoxLayout;
    center->setContentsMargins(32, 56, 32, 24);
    center->setSpacing(14);
    m_recentTitle = new QLabel(this);
    m_recentTitle->setObjectName(QStringLiteral("StartSection"));
    center->addWidget(m_recentTitle);
    center->addSpacing(18);
    auto* modes = new QHBoxLayout;
    auto mode = [this](bool grid) {
        auto* b = new QToolButton(this);
        b->setObjectName(QStringLiteral("StartMode"));
        b->setIcon(modeIcon(grid));
        b->setIconSize(QSize(20, 20));
        b->setCheckable(true);
        b->setAutoRaise(true);
        connect(b, &QToolButton::clicked, this, [this, grid] { setGridMode(grid); });
        return b;
    };
    m_listButton = mode(false);
    m_gridButton = mode(true);
    modes->addWidget(m_listButton);
    modes->addWidget(m_gridButton);
    modes->addStretch();
    center->addLayout(modes);

    m_empty = new QLabel(this);
    m_empty->setObjectName(QStringLiteral("StartEmpty"));
    m_empty->setWordWrap(true);
    center->addWidget(m_empty);

    m_views = new QStackedWidget(this);
    m_table = new QTreeWidget(m_views);
    m_table->setObjectName(QStringLiteral("StartTable"));
    m_table->setColumnCount(5);
    m_table->setRootIsDecorated(false);
    m_table->setIndentation(0);
    m_table->setUniformRowHeights(true);
    m_table->setIconSize(QSize(24, 24));
    m_table->setMouseTracking(true);
    m_table->setSelectionMode(QAbstractItemView::NoSelection);
    m_table->setFocusPolicy(Qt::NoFocus);
    m_table->setCursor(Qt::PointingHandCursor);
    QHeaderView* h = m_table->header();
    h->setStretchLastSection(false);
    h->setSectionResizeMode(ColName, QHeaderView::Stretch);
    h->setSectionResizeMode(ColType, QHeaderView::Fixed);
    h->setSectionResizeMode(ColOpened, QHeaderView::Interactive);
    h->setSectionResizeMode(ColPinned, QHeaderView::Fixed);
    h->setSectionResizeMode(ColMore, QHeaderView::Fixed);
    h->resizeSection(ColType, 110);
    h->resizeSection(ColOpened, 340);
    h->resizeSection(ColPinned, 90);
    h->resizeSection(ColMore, 56);
    h->setSectionsClickable(false);
    h->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    m_table->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_table, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem* it, int column) {
        const QString path = it->data(ColName, Qt::UserRole).toString();
        if (column == ColPinned) {
            setPinned(path, !it->data(ColPinned, Qt::UserRole).toBool());
            refresh();
        } else if (column == ColMore) {
            const QRect r = m_table->visualItemRect(it);
            showItemMenu(path, m_table->viewport()->mapToGlobal(
                                   QPoint(m_table->header()->sectionPosition(ColMore), r.bottom())));
        } else {
            emit openRecentRequested(path);
        }
    });
    connect(m_table, &QTreeWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        if (QTreeWidgetItem* it = m_table->itemAt(pos))
            showItemMenu(it->data(ColName, Qt::UserRole).toString(), m_table->viewport()->mapToGlobal(pos));
    });
    m_views->addWidget(m_table);

    m_grid = new QListWidget(m_views);
    m_grid->setObjectName(QStringLiteral("StartGrid"));
    m_grid->setViewMode(QListView::IconMode);
    m_grid->setFlow(QListView::LeftToRight);
    m_grid->setWrapping(true);
    m_grid->setResizeMode(QListView::Adjust);
    m_grid->setIconSize(QSize(kThumbW, kThumbH));
    m_grid->setGridSize(QSize(kThumbW + 24, kThumbH + 74));
    m_grid->setSpacing(6);
    m_grid->setWordWrap(true);
    m_grid->setMovement(QListView::Static);
    m_grid->setMouseTracking(true);
    m_grid->setCursor(Qt::PointingHandCursor);
    m_grid->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_grid, &QListWidget::itemClicked, this,
            [this](QListWidgetItem* it) { emit openRecentRequested(it->data(Qt::UserRole).toString()); });
    connect(m_grid, &QListWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        if (QListWidgetItem* it = m_grid->itemAt(pos))
            showItemMenu(it->data(Qt::UserRole).toString(), m_grid->viewport()->mapToGlobal(pos));
    });
    m_views->addWidget(m_grid);
    center->addWidget(m_views, 1);
    root->addLayout(center, 1);

    m_gridMode = QSettings().value(QStringLiteral("startGrid"), false).toBool();
    retranslate();
    setGridMode(m_gridMode);
}

void StartPage::retranslate()
{
    m_subtitle->setText(tr("Roads, streets and infrastructure"));
    m_openButton->setText(tr("Open..."));
    m_openButton->setToolTip(tr("Open a drawing (OPEN, Ctrl+O)"));
    m_openArrow->setToolTip(tr("More ways to open"));
    m_newButton->setText(tr("New drawing"));
    m_newButton->setToolTip(tr("Start a new drawing (NEW, Ctrl+N)"));
    m_newArrow->setToolTip(tr("New drawing or from a template"));
    m_recentNav->setText(tr("Recent"));
    m_helpLink->setText(tr("Commands and help"));
    m_recentTitle->setText(tr("Recent"));
    m_gridButton->setToolTip(tr("Show as thumbnails"));
    m_listButton->setToolTip(tr("Show as a list"));
    m_empty->setText(tr("No recent drawings yet. Open or save a drawing and it will show up here."));
    m_table->setHeaderLabels({tr("Name"), tr("File Type"), tr("Last Opened Time"), tr("Pinned"), QString()});
}

void StartPage::changeEvent(QEvent* event)
{
    if (event->type() == QEvent::LanguageChange) {
        retranslate();
        refresh();
    }
    QWidget::changeEvent(event);
}

void StartPage::showEvent(QShowEvent* event)
{
    refresh();
    QWidget::showEvent(event);
}

void StartPage::setGridMode(bool grid)
{
    m_gridMode = grid;
    QSettings().setValue(QStringLiteral("startGrid"), grid);
    m_gridButton->setChecked(grid);
    m_listButton->setChecked(!grid);
    m_views->setCurrentWidget(grid ? static_cast<QWidget*>(m_grid) : static_cast<QWidget*>(m_table));
    refresh();
}

void StartPage::refresh()
{
    m_table->clear();
    m_grid->clear();
    const QList<Recent> list = recentFiles();
    const QLocale loc;
    const bool pt = loc.language() == QLocale::Portuguese;
    const QIcon dxf = fileIcon();
    for (const Recent& r : list) {
        const QFileInfo fi(r.path);
        const bool exists = fi.exists();
        const QString name = fi.completeBaseName();
        const QString when = loc.toString(r.opened, pt ? QStringLiteral("dddd, d 'de' MMMM 'de' yyyy, HH:mm")
                                                       : QStringLiteral("dddd, MMMM d, yyyy, HH:mm"));
        const QString tip = QDir::toNativeSeparators(r.path) + (exists ? QString() : QLatin1Char('\n') + tr("(file not found)"));

        auto* row = new QTreeWidgetItem(m_table);
        row->setIcon(ColName, dxf);
        row->setText(ColName, name);
        row->setData(ColName, Qt::UserRole, r.path);
        row->setToolTip(ColName, tip);
        row->setText(ColType, QStringLiteral("DXF"));
        row->setText(ColOpened, when);
        row->setIcon(ColPinned, pinIcon(r.pinned));
        row->setData(ColPinned, Qt::UserRole, r.pinned);
        row->setToolTip(ColPinned, r.pinned ? tr("Pinned: click to unpin") : tr("Click to pin to the top of the list"));
        row->setIcon(ColMore, moreIcon());
        row->setToolTip(ColMore, tr("More options"));
        if (!exists)
            for (int c = 0; c < 3; ++c)
                row->setForeground(c, QColor(130, 140, 152));

        auto* tile = new QListWidgetItem(QIcon(framedThumb(r.path, r.pinned)),
                                         name + QLatin1Char('\n') + loc.toString(r.opened, QStringLiteral("dd/MM/yyyy HH:mm")),
                                         m_grid);
        tile->setData(Qt::UserRole, r.path);
        tile->setToolTip(tip);
        tile->setTextAlignment(Qt::AlignHCenter | Qt::AlignTop);
        if (!exists)
            tile->setForeground(QColor(130, 140, 152));
    }
    m_empty->setVisible(list.isEmpty());
    m_views->setVisible(!list.isEmpty());
}

void StartPage::showItemMenu(const QString& path, const QPoint& globalPos)
{
    const QList<Recent> list = recentFiles();
    const bool pinned =
        std::any_of(list.begin(), list.end(), [&](const Recent& r) { return r.pinned && samePath(r.path, path); });
    QMenu menu(this);
    menu.addAction(tr("Open"), this, [this, path] { emit openRecentRequested(path); });
    menu.addAction(pinned ? tr("Unpin") : tr("Pin to the top"), this, [this, path, pinned] {
        setPinned(path, !pinned);
        refresh();
    });
    menu.addAction(tr("Open file location"), this, [path] {
        QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(path).absolutePath()));
    });
    menu.addSeparator();
    menu.addAction(tr("Remove from list"), this, [this, path] {
        removeRecent(path);
        refresh();
    });
    menu.exec(globalPos);
}
