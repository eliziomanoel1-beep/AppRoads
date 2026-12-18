#include "Ribbon.h"

#include <QAction>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>

namespace {

constexpr int kRows = 3;

} // namespace

RibbonPanel::RibbonPanel(const QString& title, QWidget* parent)
    : QFrame(parent)
{
    setObjectName(QStringLiteral("RibbonPanel"));
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(4, 3, 4, 1);
    layout->setSpacing(1);

    m_grid = new QGridLayout;
    m_grid->setContentsMargins(0, 0, 0, 0);
    m_grid->setHorizontalSpacing(2);
    m_grid->setVerticalSpacing(1);
    layout->addLayout(m_grid, 1);

    auto* label = new QLabel(title, this);
    label->setObjectName(QStringLiteral("RibbonPanelTitle"));
    label->setAlignment(Qt::AlignCenter);
    layout->addWidget(label);
}

QToolButton* RibbonPanel::addLarge(const QIcon& icon, const QString& text, const QString& tip,
                                   const std::function<void()>& onClick)
{
    if (m_row > 0)
        newColumn();
    auto* b = new QToolButton(this);
    b->setObjectName(QStringLiteral("RibbonLarge"));
    b->setIcon(icon);
    b->setText(text);
    b->setToolTip(tip);
    b->setIconSize(QSize(30, 30));
    b->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
    b->setAutoRaise(true);
    b->setFocusPolicy(Qt::NoFocus);
    b->setMinimumWidth(std::max(52, b->fontMetrics().horizontalAdvance(text) + 16));
    b->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
    connect(b, &QToolButton::clicked, this, [onClick] { onClick(); });
    m_grid->addWidget(b, 0, m_column, kRows, 1);
    ++m_column;
    return b;
}

void RibbonPanel::newColumn()
{
    if (m_row > 0)
        ++m_column;
    m_row = 0;
}

void RibbonPanel::placeSmall(QWidget* widget, int columnSpan)
{
    m_grid->addWidget(widget, m_row, m_column, 1, columnSpan);
    if (++m_row >= kRows) {
        m_row = 0;
        m_column += columnSpan;
    }
}

QToolButton* RibbonPanel::addSmall(const QIcon& icon, const QString& text, const QString& tip,
                                   const std::function<void()>& onClick)
{
    auto* b = new QToolButton(this);
    b->setObjectName(QStringLiteral("RibbonSmall"));
    b->setIcon(icon);
    b->setText(text);
    b->setToolTip(tip);
    b->setIconSize(QSize(16, 16));
    b->setToolButtonStyle(text.isEmpty() ? Qt::ToolButtonIconOnly : Qt::ToolButtonTextBesideIcon);
    b->setAutoRaise(true);
    b->setFocusPolicy(Qt::NoFocus);
    b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    connect(b, &QToolButton::clicked, this, [onClick] { onClick(); });
    placeSmall(b);
    return b;
}

QToolButton* RibbonPanel::addAction(QAction* action)
{
    auto* b = new QToolButton(this);
    b->setObjectName(QStringLiteral("RibbonSmall"));
    b->setDefaultAction(action);
    b->setIconSize(QSize(16, 16));
    b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    b->setAutoRaise(true);
    b->setFocusPolicy(Qt::NoFocus);
    b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    placeSmall(b);
    return b;
}

void RibbonPanel::addWidget(QWidget* widget, int columnSpan)
{
    widget->setFocusPolicy(Qt::NoFocus);
    placeSmall(widget, columnSpan);
}

// ---------------------------------------------------------------- faixa

Ribbon::Ribbon(QWidget* parent)
    : QTabWidget(parent)
{
    setObjectName(QStringLiteral("Ribbon"));
    setDocumentMode(true);
    setFocusPolicy(Qt::NoFocus);
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    setFixedHeight(122);
}

QWidget* Ribbon::page(const QString& tab)
{
    const auto it = m_pages.find(tab);
    if (it != m_pages.end())
        return it->second;
    auto* w = new QWidget(this);
    w->setObjectName(QStringLiteral("RibbonPage"));
    auto* layout = new QHBoxLayout(w);
    layout->setContentsMargins(2, 2, 2, 2);
    layout->setSpacing(2);
    layout->addStretch(1);
    addTab(w, tab);
    m_pages[tab] = w;
    return w;
}

RibbonPanel* Ribbon::addPanel(const QString& tab, const QString& title)
{
    QWidget* w = page(tab);
    auto* panel = new RibbonPanel(title, w);
    auto* layout = static_cast<QHBoxLayout*>(w->layout());
    layout->insertWidget(layout->count() - 1, panel);
    return panel;
}
