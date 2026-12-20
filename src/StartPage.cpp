#include "StartPage.h"
#include "Theme.h"

#include "AppOptions.h"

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

enum Column { ColName, ColOpened, ColPinned, ColMore };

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
    p.setBrush(QColor(0x2b, 0xc4, 0x6a));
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
    const QColor c = on ? QColor(0x2b, 0xc4, 0x6a) : QColor(0x64, 0x74, 0x8b);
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
    pm.fill(QColor(0x0d, 0x13, 0x20));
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
    p.setPen(QPen(QColor(0x26, 0x32, 0x4a), 2));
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
    while (list.size() > std::min(kMaxRecent, std::max(appOptions().recentCount, 9))) {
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

namespace {
// Ícone grande dos cartões de ação (desenhado aqui, sem marca de ninguém).
QIcon actionIcon(int kind)
{
    QPixmap pm(64, 64);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(QColor(230, 238, 247), 3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(Qt::NoBrush);
    if (kind == 0) { // novo: folha com +
        p.drawPolygon(QPolygonF({QPointF(16, 8), QPointF(38, 8), QPointF(48, 18), QPointF(48, 56), QPointF(16, 56)}));
        p.drawLine(QPointF(32, 26), QPointF(32, 44));
        p.drawLine(QPointF(23, 35), QPointF(41, 35));
    } else if (kind == 1) { // abrir: pasta
        p.drawPolygon(QPolygonF({QPointF(8, 16), QPointF(24, 16), QPointF(29, 22), QPointF(56, 22), QPointF(56, 50), QPointF(8, 50)}));
        p.drawLine(QPointF(8, 28), QPointF(56, 28));
    } else { // modelo: folha com régua/estrada
        p.drawRect(QRectF(12, 10, 40, 44));
        p.drawLine(QPointF(18, 46), QPointF(30, 22));
        p.drawLine(QPointF(30, 22), QPointF(46, 30));
        p.setPen(QPen(QColor(96, 165, 250), 3, Qt::DashLine));
        p.drawLine(QPointF(24, 48), QPointF(34, 28));
    }
    return QIcon(pm);
}
} // namespace

StartPage::StartPage(QWidget* parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("StartPage"));
    setAttribute(Qt::WA_StyledBackground, true);
    Theme::setStyleSheet(this, QStringLiteral(
        "#StartPage { background: #0d1320; }"
        "#StartHero { background: qlineargradient(x1:0, y1:0, x2:1, y2:1, stop:0 #0f2a1f, stop:0.55 #131b2b, stop:1 #0a0f1a); border-bottom: 1px solid #26324a; }"
        "#StartTitle { color: #ffffff; font-size: 26pt; font-weight: 700; }"
        "#StartSubtitle { color: #9aa8bd; font-size: 10pt; letter-spacing: 3px; }"
        "#StartSection { color: #e6edf7; font-family: 'Space Grotesk'; font-size: 14pt; font-weight: 600; }"
        "#StartEmpty { color: #9aa8bd; font-size: 11pt; }"
        "QToolButton#StartCard { color: #e6edf7; background: #1a2438; border: 1px solid #26324a;"
        "  border-radius: 12px; font-size: 11pt; font-weight: 600; padding: 14px 10px 10px 10px; }"
        "QToolButton#StartCard:hover { background: #00843d; border-color: #2bc46a; }"
        "QToolButton#StartLink { color: #3b82f6; background: transparent; border: none; font-size: 10pt; }"
        "QToolButton#StartLink:hover { color: #ffffff; }"
        "QToolButton#StartMode { background: transparent; border: 1px solid transparent; border-radius: 4px; padding: 2px; }"
        "QToolButton#StartMode:checked { background: #1a2438; border-color: #2bc46a; }"
        "QTreeWidget#StartTable { background: transparent; border: none; color: #e6edf7; font-size: 10.5pt; outline: none; }"
        "QTreeWidget#StartTable::item { height: 54px; padding-left: 8px; }"
        "QTreeWidget#StartTable::item:hover { background: #1a2438; }"
        "QListWidget#StartGrid, QListWidget#StartPinned { background: transparent; border: none; color: #dfe6ee;"
        "  font-size: 10pt; outline: none; }"
        "QListWidget#StartGrid::item, QListWidget#StartPinned::item { border-radius: 8px; padding: 6px; }"
        "QListWidget#StartGrid::item:hover, QListWidget#StartPinned::item:hover { background: #1a2438; }"));

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // ---- faixa de cima: nome do programa e os cartões de ação
    auto* hero = new QWidget(this);
    hero->setObjectName(QStringLiteral("StartHero"));
    hero->setAttribute(Qt::WA_StyledBackground, true);
    auto* hl = new QHBoxLayout(hero);
    hl->setContentsMargins(48, 34, 48, 30);
    hl->setSpacing(18);
    auto* names = new QVBoxLayout;
    names->setSpacing(4);
    m_title = new QLabel(hero);
    m_title->setObjectName(QStringLiteral("StartTitle"));
    {
        // Logotipo da identidade visual (versão para fundo escuro).
        QPixmap logo(QStringLiteral(":/brand/logotipo-escuro-1200.png"));
        if (!logo.isNull()) {
            const qreal dpr = devicePixelRatioF() > 1.0 ? devicePixelRatioF() : 2.0;
            logo = logo.scaledToHeight(int(46 * dpr), Qt::SmoothTransformation);
            logo.setDevicePixelRatio(dpr);
            m_title->setPixmap(logo);
        } else {
            m_title->setText(QStringLiteral("InfoModel 3D"));
        }
    }
    m_subtitle = new QLabel(hero);
    m_subtitle->setObjectName(QStringLiteral("StartSubtitle"));
    m_helpLink = new QToolButton(hero);
    m_helpLink->setObjectName(QStringLiteral("StartLink"));
    m_helpLink->setCursor(Qt::PointingHandCursor);
    connect(m_helpLink, &QToolButton::clicked, this, &StartPage::helpRequested);
    names->addStretch();
    names->addWidget(m_title);
    names->addWidget(m_subtitle);
    names->addSpacing(10);
    names->addWidget(m_helpLink, 0, Qt::AlignLeft);
    names->addStretch();
    hl->addLayout(names, 1);
    auto card = [hero](int kind) {
        auto* b = new QToolButton(hero);
        b->setObjectName(QStringLiteral("StartCard"));
        b->setIcon(actionIcon(kind));
        b->setIconSize(QSize(44, 44));
        b->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
        b->setFixedSize(176, 116);
        b->setCursor(Qt::PointingHandCursor);
        return b;
    };
    m_newButton = card(0);
    m_openButton = card(1);
    m_templateButton = card(2);
    connect(m_newButton, &QToolButton::clicked, this, &StartPage::newRequested);
    connect(m_openButton, &QToolButton::clicked, this, &StartPage::openRequested);
    connect(m_templateButton, &QToolButton::clicked, this, &StartPage::newFromTemplateRequested);
    hl->addWidget(m_newButton);
    hl->addWidget(m_openButton);
    hl->addWidget(m_templateButton);
    root->addWidget(hero);

    // ---- corpo: fixados (cartões) e recentes (lista ou miniaturas)
    auto* body = new QVBoxLayout;
    body->setContentsMargins(48, 24, 48, 18);
    body->setSpacing(10);

    m_pinnedTitle = new QLabel(this);
    m_pinnedTitle->setObjectName(QStringLiteral("StartSection"));
    body->addWidget(m_pinnedTitle);
    m_pinned = new QListWidget(this);
    m_pinned->setObjectName(QStringLiteral("StartPinned"));
    m_pinned->setViewMode(QListView::IconMode);
    m_pinned->setFlow(QListView::LeftToRight);
    m_pinned->setWrapping(false);
    m_pinned->setIconSize(QSize(150, 96));
    m_pinned->setGridSize(QSize(176, 150));
    m_pinned->setFixedHeight(158);
    m_pinned->setMovement(QListView::Static);
    m_pinned->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    m_pinned->setCursor(Qt::PointingHandCursor);
    m_pinned->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_pinned, &QListWidget::itemClicked, this,
            [this](QListWidgetItem* it) { emit openRecentRequested(it->data(Qt::UserRole).toString()); });
    connect(m_pinned, &QListWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        if (QListWidgetItem* it = m_pinned->itemAt(pos))
            showItemMenu(it->data(Qt::UserRole).toString(), m_pinned->viewport()->mapToGlobal(pos));
    });
    body->addWidget(m_pinned);

    auto* head = new QHBoxLayout;
    m_recentTitle = new QLabel(this);
    m_recentTitle->setObjectName(QStringLiteral("StartSection"));
    head->addWidget(m_recentTitle);
    head->addStretch();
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
    head->addWidget(m_listButton);
    head->addWidget(m_gridButton);
    body->addLayout(head);

    m_empty = new QLabel(this);
    m_empty->setObjectName(QStringLiteral("StartEmpty"));
    m_empty->setWordWrap(true);
    body->addWidget(m_empty);

    m_views = new QStackedWidget(this);
    m_table = new QTreeWidget(m_views);
    m_table->setObjectName(QStringLiteral("StartTable"));
    m_table->setColumnCount(4);
    m_table->setHeaderHidden(true);
    m_table->setRootIsDecorated(false);
    m_table->setIndentation(0);
    m_table->setIconSize(QSize(64, 42));
    m_table->setMouseTracking(true);
    m_table->setSelectionMode(QAbstractItemView::NoSelection);
    m_table->setFocusPolicy(Qt::NoFocus);
    m_table->setCursor(Qt::PointingHandCursor);
    QHeaderView* h = m_table->header();
    h->setStretchLastSection(false);
    h->setSectionResizeMode(ColName, QHeaderView::Stretch);
    h->setSectionResizeMode(ColOpened, QHeaderView::Fixed);
    h->setSectionResizeMode(ColPinned, QHeaderView::Fixed);
    h->setSectionResizeMode(ColMore, QHeaderView::Fixed);
    h->resizeSection(ColOpened, 300);
    h->resizeSection(ColPinned, 48);
    h->resizeSection(ColMore, 48);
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
    body->addWidget(m_views, 1);
    root->addLayout(body, 1);
    {
        // Frase do autor, discreta no canto de baixo.
        auto* faith = new QLabel(QStringLiteral("Deus é fiel"), this);
        Theme::setStyleSheet(faith, QStringLiteral("color: #6b7a90; font-size: 10px; font-style: italic; padding: 2px 10px 4px 0;"));
        root->addWidget(faith, 0, Qt::AlignRight);
    }

    m_gridMode = QSettings().value(QStringLiteral("startGrid"), false).toBool();
    retranslate();
    setGridMode(m_gridMode);
}

void StartPage::retranslate()
{
    m_subtitle->setText(tr("CIVIL ENGINEERING · BIM"));
    m_newButton->setText(tr("New drawing"));
    m_newButton->setToolTip(tr("Start a new drawing (NEW, Ctrl+N)"));
    m_openButton->setText(tr("Open..."));
    m_openButton->setToolTip(tr("Open a drawing (OPEN, Ctrl+O)"));
    m_templateButton->setText(tr("From a template"));
    m_templateButton->setToolTip(tr("New drawing from a DXF used as a template"));
    m_helpLink->setText(tr("Commands and help"));
    m_pinnedTitle->setText(tr("Pinned drawings"));
    m_recentTitle->setText(tr("Recent"));
    m_gridButton->setToolTip(tr("Show as thumbnails"));
    m_listButton->setToolTip(tr("Show as a list"));
    m_empty->setText(tr("No recent drawings yet. Open or save a drawing and it will show up here."));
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
    m_pinned->clear();
    const QList<Recent> list = recentFiles();
    const QLocale loc;
    const bool pt = loc.language() == QLocale::Portuguese;
    int pinnedCount = 0;
    for (const Recent& r : list) {
        const QFileInfo fi(r.path);
        const bool exists = fi.exists();
        const QString name = fi.completeBaseName();
        const QString folder = QDir::toNativeSeparators(fi.absolutePath());
        const QString when = loc.toString(r.opened, pt ? QStringLiteral("ddd, dd/MM/yyyy 'às' HH:mm")
                                                       : QStringLiteral("ddd, MM/dd/yyyy 'at' HH:mm"));
        const QString tip = QDir::toNativeSeparators(r.path) + (exists ? QString() : QLatin1Char('\n') + tr("(file not found)"));
        const QPixmap thumb = framedThumb(r.path, false);

        if (r.pinned) {
            ++pinnedCount;
            auto* card = new QListWidgetItem(QIcon(thumb), name + QLatin1Char('\n') + when, m_pinned);
            card->setData(Qt::UserRole, r.path);
            card->setToolTip(tip);
            card->setTextAlignment(Qt::AlignHCenter | Qt::AlignTop);
            if (!exists)
                card->setForeground(QColor(130, 140, 152));
        }

        auto* row = new QTreeWidgetItem(m_table);
        row->setIcon(ColName, QIcon(thumb));
        row->setText(ColName, name + QLatin1Char('\n') + folder + (exists ? QString() : QStringLiteral("  ") + tr("(file not found)")));
        row->setData(ColName, Qt::UserRole, r.path);
        row->setToolTip(ColName, tip);
        row->setText(ColOpened, tr("Opened %1").arg(when));
        row->setForeground(ColOpened, QColor(150, 165, 182));
        row->setIcon(ColPinned, pinIcon(r.pinned));
        row->setData(ColPinned, Qt::UserRole, r.pinned);
        row->setToolTip(ColPinned, r.pinned ? tr("Pinned: click to unpin") : tr("Click to pin to the top of the list"));
        row->setIcon(ColMore, moreIcon());
        row->setToolTip(ColMore, tr("More options"));
        if (!exists)
            row->setForeground(ColName, QColor(130, 140, 152));

        auto* tile = new QListWidgetItem(QIcon(framedThumb(r.path, r.pinned)),
                                         name + QLatin1Char('\n') + loc.toString(r.opened, QStringLiteral("dd/MM/yyyy HH:mm")),
                                         m_grid);
        tile->setData(Qt::UserRole, r.path);
        tile->setToolTip(tip);
        tile->setTextAlignment(Qt::AlignHCenter | Qt::AlignTop);
        if (!exists)
            tile->setForeground(QColor(130, 140, 152));
    }
    m_pinnedTitle->setVisible(pinnedCount > 0);
    m_pinned->setVisible(pinnedCount > 0);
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
