#include "Ribbon.h"

#include <QAction>
#include <QApplication>
#include <QEvent>
#include <QSettings>
#include <QStackedWidget>
#include <QTabBar>
#include <QTimer>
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
    auto* outer = new QHBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(0);
    m_content = new QWidget(this);
    outer->addWidget(m_content);
    auto* layout = new QVBoxLayout(m_content);
    layout->setContentsMargins(4, 3, 4, 1);
    layout->setSpacing(1);

    // Botão do grupo recolhido (tela estreita).
    m_collapsedButton = new QToolButton(this);
    m_collapsedButton->setObjectName(QStringLiteral("RibbonLarge"));
    m_collapsedButton->setText(title + QStringLiteral(" \u25BE"));
    m_collapsedButton->setToolTip(title);
    m_collapsedButton->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
    m_collapsedButton->setIconSize(QSize(30, 30));
    m_collapsedButton->setAutoRaise(true);
    m_collapsedButton->setFocusPolicy(Qt::NoFocus);
    m_collapsedButton->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
    m_collapsedButton->hide();
    outer->addWidget(m_collapsedButton);
    m_popup = new QFrame(this, Qt::Popup);
    m_popup->setObjectName(QStringLiteral("RibbonPopup"));
    auto* popupLayout = new QHBoxLayout(m_popup);
    popupLayout->setContentsMargins(2, 2, 2, 2);
    connect(m_collapsedButton, &QToolButton::clicked, this, [this] {
        m_popup->adjustSize();
        m_popup->move(m_collapsedButton->mapToGlobal(QPoint(0, m_collapsedButton->height())));
        m_popup->show();
    });

    m_grid = new QGridLayout;
    m_grid->setContentsMargins(0, 0, 0, 0);
    m_grid->setHorizontalSpacing(2);
    m_grid->setVerticalSpacing(1);
    layout->addLayout(m_grid, 1);

    m_title = new QLabel(title, m_content);
    m_title->setObjectName(QStringLiteral("RibbonPanelTitle"));
    m_title->setAlignment(Qt::AlignCenter);
    layout->addWidget(m_title);
}

void RibbonPanel::addSlideOut(QWidget* widget)
{
    if (!m_slideOut) {
        m_slideOut = new QFrame(this, Qt::Popup);
        m_slideOut->setObjectName(QStringLiteral("RibbonPopup"));
        auto* l = new QVBoxLayout(m_slideOut);
        l->setContentsMargins(8, 6, 8, 6);
        l->setSpacing(4);
        // O título vira um botão com a seta: abre a parte de baixo do grupo.
        m_titleButton = new QToolButton(m_content);
        m_titleButton->setObjectName(QStringLiteral("RibbonPanelTitle"));
        m_titleButton->setText(m_title->text() + QStringLiteral(" \u25BE"));
        m_titleButton->setToolTip(tr("More %1 tools").arg(m_title->text()));
        m_titleButton->setAutoRaise(true);
        m_titleButton->setFocusPolicy(Qt::NoFocus);
        m_titleButton->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        m_content->layout()->replaceWidget(m_title, m_titleButton);
        m_title->hide();
        connect(m_titleButton, &QToolButton::clicked, this, [this] {
            m_slideOut->adjustSize();
            const QPoint below = m_titleButton->mapToGlobal(QPoint(0, m_titleButton->height()));
            m_slideOut->move(mapToGlobal(QPoint(0, 0)).x(), below.y());
            m_slideOut->setMinimumWidth(std::min(width(), 420));
            m_slideOut->show();
        });
    }
    widget->setParent(m_slideOut);
    widget->setFocusPolicy(Qt::NoFocus);
    m_slideOut->layout()->addWidget(widget);
}

QToolButton* RibbonPanel::addLarge(const QIcon& icon, const QString& text, const QString& tip,
                                   const std::function<void()>& onClick)
{
    if (m_row > 0)
        newColumn();
    auto* b = new QToolButton(m_content);
    b->setObjectName(QStringLiteral("RibbonLarge"));
    b->setIcon(icon);
    // Nome comprido quebra em duas linhas (como "Layer / Properties"), deixando o grupo mais estreito.
    QString shown = text;
    if (b->fontMetrics().horizontalAdvance(text) > 72) {
        int best = -1;
        for (int i = 0; i < text.size(); ++i)
            if (text[i] == QLatin1Char(' ') && (best < 0 || std::abs(i - text.size() / 2) < std::abs(best - text.size() / 2)))
                best = i;
        if (best > 0)
            shown = text.left(best) + QLatin1Char('\n') + text.mid(best + 1);
    }
    b->setText(shown);
    b->setToolTip(tip);
    b->setIconSize(QSize(30, 30));
    b->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
    b->setAutoRaise(true);
    b->setFocusPolicy(Qt::NoFocus);
    int textWidth = 0;
    for (const QString& line : shown.split(QLatin1Char('\n')))
        textWidth = std::max(textWidth, b->fontMetrics().horizontalAdvance(line));
    b->setMinimumWidth(std::max(52, textWidth + 16));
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
    auto* b = new QToolButton(m_content);
    b->setObjectName(QStringLiteral("RibbonSmall"));
    b->setIcon(icon);
    b->setText(text);
    b->setToolTip(tip);
    b->setIconSize(text.isEmpty() ? QSize(20, 20) : QSize(16, 16)); // só ícone (ex.: layers): um pouco maior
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
    auto* b = new QToolButton(m_content);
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

void RibbonPanel::setCollapsed(bool collapsed)
{
    if (collapsed == m_collapsed)
        return;
    m_collapsed = collapsed;
    if (collapsed) {
        // O primeiro ícone grande do grupo vira o ícone do botão.
        for (QToolButton* b : m_content->findChildren<QToolButton*>())
            if (b->objectName() == QLatin1String("RibbonLarge") || !b->icon().isNull()) {
                m_collapsedButton->setIcon(b->icon());
                break;
            }
        layout()->removeWidget(m_content);
        m_popup->layout()->addWidget(m_content);
        m_content->show();
        m_collapsedButton->show();
    } else {
        m_popup->hide();
        m_popup->layout()->removeWidget(m_content);
        m_content->setParent(this);
        static_cast<QHBoxLayout*>(layout())->insertWidget(0, m_content);
        m_content->show();
        m_collapsedButton->hide();
    }
}

int RibbonPanel::expandedWidth() const
{
    return m_content->sizeHint().width() + 2;
}

int RibbonPanel::collapsedWidth() const
{
    return std::max(64, m_collapsedButton->sizeHint().width()) + 2;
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
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed); // nunca empurra a janela nem o painel lateral
    setMinimumWidth(200);
    setFixedHeight(136);
    connect(this, &QTabWidget::currentChanged, this, [this] { fitPanels(); });
    connect(this, &QTabWidget::tabBarDoubleClicked, this, [this](int) {
        setMinimized(!m_minimized);
        QSettings().setValue(QStringLiteral("ribbonMinimized"), m_minimized);
    });
    // Minimizada: clicar numa aba abre as ferramentas dela por um momento.
    connect(this, &QTabWidget::tabBarClicked, this, [this](int) {
        if (!m_minimized)
            return;
        auto* stack = findChild<QStackedWidget*>();
        if (!stack || stack->isVisible())
            return;
        stack->show();
        setFixedHeight(136);
        QTimer::singleShot(0, this, [this] { fitPanels(); });
        qApp->installEventFilter(this);
    });
    if (QSettings().value(QStringLiteral("ribbonMinimized"), false).toBool())
        QTimer::singleShot(0, this, [this] { setMinimized(true); });
}

void Ribbon::setMinimized(bool minimized)
{
    m_minimized = minimized;
    qApp->removeEventFilter(this);
    if (auto* stack = findChild<QStackedWidget*>())
        stack->setVisible(!minimized);
    setFixedHeight(minimized ? tabBar()->sizeHint().height() + 2 : 136);
    updateGeometry();
    if (!minimized)
        fitPanels();
}

bool Ribbon::eventFilter(QObject* watched, QEvent* event)
{
    // Ferramentas abertas por cima com a faixa minimizada: um clique fora (ou numa ferramenta) recolhe de novo.
    if (m_minimized && event->type() == QEvent::MouseButtonRelease) {
        auto* w = qobject_cast<QWidget*>(watched);
        const bool onTabBar = w && (w == tabBar() || tabBar()->isAncestorOf(w));
        const bool popup = w && w->window() != window();
        if (!onTabBar && !popup)
            QTimer::singleShot(0, this, [this] { setMinimized(true); });
    }
    return QTabWidget::eventFilter(watched, event);
}

void Ribbon::resizeEvent(QResizeEvent* event)
{
    QTabWidget::resizeEvent(event);
    fitPanels();
}

void Ribbon::showEvent(QShowEvent* event)
{
    QTabWidget::showEvent(event);
    fitPanels();
}

void Ribbon::fitPanels()
{
    QWidget* w = currentWidget();
    const auto it = m_panels.find(w);
    if (it == m_panels.end())
        return;
    const std::vector<RibbonPanel*>& panels = it->second;
    const int available = width() - 12;
    const int spacing = 2;
    // Primeiro tudo aberto; depois recolhe da direita para a esquerda até caber.
    std::vector<bool> collapsed(panels.size(), false);
    auto total = [&] {
        int sum = 0;
        for (size_t i = 0; i < panels.size(); ++i)
            sum += (collapsed[i] ? panels[i]->collapsedWidth() : panels[i]->expandedWidth()) + spacing;
        return sum;
    };
    // Menor prioridade recolhe primeiro; na mesma prioridade, da direita para a esquerda.
    std::vector<size_t> order(panels.size());
    for (size_t i = 0; i < order.size(); ++i)
        order[i] = order.size() - 1 - i;
    std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return panels[a]->priority() < panels[b]->priority(); });
    for (size_t k = 0; k < order.size() && total() > available; ++k)
        collapsed[order[k]] = true;
    for (size_t i = 0; i < panels.size(); ++i)
        panels[i]->setCollapsed(collapsed[i]);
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

void Ribbon::setTabShown(const QString& tab, bool shown, bool makeCurrent)
{
    const auto it = m_pages.find(tab);
    if (it == m_pages.end())
        return;
    const int index = indexOf(it->second);
    // Ao esconder a aba atual, volta para a primeira (Home), não para a vizinha.
    if (!shown && currentIndex() == index)
        setCurrentIndex(0);
    setTabVisible(index, shown);
    if (shown && makeCurrent)
        setCurrentIndex(index);
}

void Ribbon::setWorkspaceTabs(const QStringList& ordered, const QStringList& managed)
{
    for (const QString& tab : managed)
        if (!ordered.contains(tab))
            setTabShown(tab, false);
    int position = 0;
    for (const QString& tab : ordered) {
        const auto it = m_pages.find(tab);
        if (it == m_pages.end())
            continue;
        // Tira e põe de novo na posição (moveTab com abas escondidas deixa os textos sobrepostos).
        const int index = indexOf(it->second);
        const QString text = tabText(index), tip = tabToolTip(index);
        const QIcon icon = tabIcon(index);
        if (index != position) {
            removeTab(index);
            insertTab(position, it->second, icon, text);
            setTabToolTip(position, tip);
        }
        setTabVisible(position++, true);
    }
    if (!ordered.isEmpty())
        if (const auto it = m_pages.find(ordered.front()); it != m_pages.end())
            setCurrentWidget(it->second);
}

void Ribbon::setTabLabel(const QString& tab, const QString& label)
{
    if (const auto it = m_pages.find(tab); it != m_pages.end())
        setTabText(indexOf(it->second), label);
}

RibbonPanel* Ribbon::addPanel(const QString& tab, const QString& title)
{
    QWidget* w = page(tab);
    auto* panel = new RibbonPanel(title, w);
    auto* layout = static_cast<QHBoxLayout*>(w->layout());
    layout->insertWidget(layout->count() - 1, panel);
    m_panels[w].push_back(panel);
    return panel;
}
