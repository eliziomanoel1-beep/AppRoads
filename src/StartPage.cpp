#include "StartPage.h"

#include "Icons.h"

#include <QCryptographicHash>
#include <algorithm>
#include <QDesktopServices>
#include <QDir>
#include <QEvent>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QLocale>
#include <QMenu>
#include <QPainter>
#include <QSettings>
#include <QStandardPaths>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

namespace {

constexpr int kMaxRecent = 30;
constexpr int kThumbW = 220;
constexpr int kThumbH = 140;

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

QPixmap placeholderThumb(const QString& name)
{
    QPixmap pm(kThumbW, kThumbH);
    pm.fill(QColor(33, 40, 48));
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(QColor(70, 90, 115), 2));
    p.drawRect(QRectF(1, 1, kThumbW - 2, kThumbH - 2));
    p.setPen(QColor(150, 165, 185));
    QFont f = p.font();
    f.setPointSize(18);
    f.setBold(true);
    p.setFont(f);
    p.drawText(QRect(0, 0, kThumbW, kThumbH), Qt::AlignCenter, QStringLiteral("DXF"));
    Q_UNUSED(name);
    return pm;
}

QPixmap framedThumb(const QString& path)
{
    QPixmap src(StartPage::thumbnailPath(path));
    if (src.isNull())
        return placeholderThumb(QFileInfo(path).fileName());
    QPixmap pm(kThumbW, kThumbH);
    pm.fill(QColor(33, 40, 48));
    QPainter p(&pm);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    const QPixmap scaled = src.scaled(kThumbW, kThumbH, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    p.drawPixmap((kThumbW - scaled.width()) / 2, (kThumbH - scaled.height()) / 2, scaled);
    p.setPen(QPen(QColor(70, 90, 115), 2));
    p.drawRect(QRectF(1, 1, kThumbW - 2, kThumbH - 2));
    return pm;
}

} // namespace

QList<StartPage::Recent> StartPage::recentFiles()
{
    QList<Recent> out;
    const QStringList raw = QSettings().value(QStringLiteral("recentFiles")).toStringList();
    for (const QString& line : raw) {
        const int bar = line.lastIndexOf(QLatin1Char('|'));
        if (bar <= 0)
            continue;
        out.push_back({line.left(bar), QDateTime::fromString(line.mid(bar + 1), Qt::ISODate)});
    }
    return out;
}

static void saveRecent(const QList<StartPage::Recent>& list)
{
    QStringList raw;
    for (const auto& r : list)
        raw << r.path + QLatin1Char('|') + r.opened.toString(Qt::ISODate);
    QSettings().setValue(QStringLiteral("recentFiles"), raw);
}

void StartPage::addRecent(const QString& path)
{
    const QString abs = QFileInfo(path).absoluteFilePath();
    QList<Recent> list = recentFiles();
    list.erase(std::remove_if(list.begin(), list.end(),
                              [&](const Recent& r) { return r.path.compare(abs, Qt::CaseInsensitive) == 0; }),
               list.end());
    list.prepend({abs, QDateTime::currentDateTime()});
    while (list.size() > kMaxRecent)
        list.removeLast();
    saveRecent(list);
}

void StartPage::removeRecent(const QString& path)
{
    QList<Recent> list = recentFiles();
    list.erase(std::remove_if(list.begin(), list.end(),
                              [&](const Recent& r) { return r.path.compare(path, Qt::CaseInsensitive) == 0; }),
               list.end());
    saveRecent(list);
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
        "#StartPage { background: #1b2129; }"
        "#StartTitle { color: #e6edf5; font-size: 26pt; font-weight: 600; }"
        "#StartSection { color: #c9d4e0; font-size: 13pt; font-weight: 600; }"
        "#StartEmpty { color: #8a98a8; font-size: 11pt; }"
        "QToolButton#StartBig { color: #e6edf5; background: #26303b; border: 1px solid #34414f; border-radius: 8px;"
        "  padding: 10px 18px; font-size: 11pt; text-align: left; }"
        "QToolButton#StartBig:hover { background: #2f6fd6; border-color: #60a5fa; }"
        "QToolButton#StartMode { background: transparent; border: 1px solid transparent; border-radius: 4px; padding: 2px; }"
        "QToolButton#StartMode:checked { background: #2a3a50; border-color: #4a78b8; }"
        "QListWidget#StartList { background: transparent; border: none; color: #dfe6ee; font-size: 10pt; outline: none; }"
        "QListWidget#StartList::item { border-radius: 6px; padding: 6px; }"
        "QListWidget#StartList::item:hover { background: #26303b; }"
        "QListWidget#StartList::item:selected { background: #2a3a50; }"));

    auto* root = new QHBoxLayout(this);
    root->setContentsMargins(48, 36, 48, 24);
    root->setSpacing(48);

    // Coluna da esquerda: título, Novo e Abrir.
    auto* left = new QVBoxLayout;
    left->setSpacing(12);
    m_title = new QLabel(QStringLiteral("InfoModel 3D"), this);
    m_title->setObjectName(QStringLiteral("StartTitle"));
    left->addWidget(m_title);
    left->addSpacing(16);
    auto big = [this](const QString& icon) {
        auto* b = new QToolButton(this);
        b->setObjectName(QStringLiteral("StartBig"));
        b->setIcon(Icons::get(icon));
        b->setIconSize(QSize(28, 28));
        b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        b->setMinimumWidth(240);
        b->setCursor(Qt::PointingHandCursor);
        return b;
    };
    m_newButton = big(QStringLiteral("new"));
    m_openButton = big(QStringLiteral("open"));
    connect(m_newButton, &QToolButton::clicked, this, &StartPage::newRequested);
    connect(m_openButton, &QToolButton::clicked, this, &StartPage::openRequested);
    left->addWidget(m_newButton);
    left->addWidget(m_openButton);
    left->addStretch();
    root->addLayout(left);

    // Direita: recentes.
    auto* right = new QVBoxLayout;
    right->setSpacing(10);
    auto* head = new QHBoxLayout;
    m_recentTitle = new QLabel(this);
    m_recentTitle->setObjectName(QStringLiteral("StartSection"));
    head->addWidget(m_recentTitle);
    head->addStretch();
    auto mode = [this](bool grid) {
        auto* b = new QToolButton(this);
        b->setObjectName(QStringLiteral("StartMode"));
        b->setIcon(modeIcon(grid));
        b->setIconSize(QSize(22, 22));
        b->setCheckable(true);
        b->setAutoRaise(true);
        connect(b, &QToolButton::clicked, this, [this, grid] { setGridMode(grid); });
        return b;
    };
    m_gridButton = mode(true);
    m_listButton = mode(false);
    head->addWidget(m_gridButton);
    head->addWidget(m_listButton);
    right->addLayout(head);

    m_empty = new QLabel(this);
    m_empty->setObjectName(QStringLiteral("StartEmpty"));
    m_empty->setWordWrap(true);
    right->addWidget(m_empty);

    m_list = new QListWidget(this);
    m_list->setObjectName(QStringLiteral("StartList"));
    m_list->setContextMenuPolicy(Qt::CustomContextMenu);
    m_list->setMouseTracking(true);
    m_list->setCursor(Qt::PointingHandCursor);
    connect(m_list, &QListWidget::itemClicked, this, [this](QListWidgetItem* it) {
        emit openRecentRequested(it->data(Qt::UserRole).toString());
    });
    connect(m_list, &QListWidget::customContextMenuRequested, this, &StartPage::showItemMenu);
    right->addWidget(m_list, 1);
    root->addLayout(right, 1);

    m_grid = QSettings().value(QStringLiteral("startGrid"), true).toBool();
    retranslate();
    setGridMode(m_grid);
}

void StartPage::retranslate()
{
    m_newButton->setText(tr("New drawing"));
    m_newButton->setToolTip(tr("Start a new drawing (NEW, Ctrl+N)"));
    m_openButton->setText(tr("Open..."));
    m_openButton->setToolTip(tr("Open a drawing (OPEN, Ctrl+O)"));
    m_recentTitle->setText(tr("Recent drawings"));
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
    m_grid = grid;
    QSettings().setValue(QStringLiteral("startGrid"), grid);
    m_gridButton->setChecked(grid);
    m_listButton->setChecked(!grid);
    if (grid) {
        m_list->setViewMode(QListView::IconMode);
        m_list->setFlow(QListView::LeftToRight);
        m_list->setWrapping(true);
        m_list->setResizeMode(QListView::Adjust);
        m_list->setIconSize(QSize(kThumbW, kThumbH));
        m_list->setGridSize(QSize(kThumbW + 24, kThumbH + 74));
        m_list->setSpacing(6);
        m_list->setWordWrap(true);
        m_list->setMovement(QListView::Static);
    } else {
        m_list->setViewMode(QListView::ListMode);
        m_list->setFlow(QListView::TopToBottom);
        m_list->setWrapping(false);
        m_list->setIconSize(QSize(72, 46));
        m_list->setGridSize(QSize());
        m_list->setSpacing(2);
        m_list->setWordWrap(false);
    }
    refresh();
}

void StartPage::refresh()
{
    m_list->clear();
    const QList<Recent> list = recentFiles();
    const QLocale loc;
    for (const Recent& r : list) {
        const QFileInfo fi(r.path);
        const QString when = loc.toString(r.opened, QStringLiteral("dd/MM/yyyy HH:mm"));
        const bool exists = fi.exists();
        QString text;
        if (m_grid)
            text = fi.fileName() + QLatin1Char('\n') + when;
        else
            text = fi.fileName() + QStringLiteral("    ") + when + QStringLiteral("\n")
                   + QDir::toNativeSeparators(fi.absolutePath());
        if (!exists)
            text += QLatin1Char('\n') + tr("(file not found)");
        auto* it = new QListWidgetItem(QIcon(framedThumb(r.path)), text, m_list);
        it->setData(Qt::UserRole, r.path);
        it->setToolTip(QDir::toNativeSeparators(r.path) + QLatin1Char('\n') + tr("Last opened: %1").arg(when));
        if (m_grid)
            it->setTextAlignment(Qt::AlignHCenter | Qt::AlignTop);
        if (!exists)
            it->setForeground(QColor(140, 150, 160));
    }
    m_empty->setVisible(list.isEmpty());
}

void StartPage::showItemMenu(const QPoint& pos)
{
    QListWidgetItem* it = m_list->itemAt(pos);
    if (!it)
        return;
    const QString path = it->data(Qt::UserRole).toString();
    QMenu menu(this);
    menu.addAction(tr("Open"), this, [this, path] { emit openRecentRequested(path); });
    menu.addAction(tr("Open file location"), this, [path] {
        QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(path).absolutePath()));
    });
    menu.addSeparator();
    menu.addAction(tr("Remove from list"), this, [this, path] {
        removeRecent(path);
        refresh();
    });
    menu.exec(m_list->viewport()->mapToGlobal(pos));
}
