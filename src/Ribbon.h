#pragma once

#include <QFrame>
#include <QTabWidget>

#include <functional>
#include <map>

class QAction;
class QGridLayout;
class QToolButton;

// Grupo de ferramentas da faixa (Draw, Modify, Layers...): botões grandes
// (ícone em cima do texto) e pequenos (em colunas de três), com o título embaixo.
class RibbonPanel : public QFrame
{
    Q_OBJECT

public:
    RibbonPanel(const QString& title, QWidget* parent = nullptr);

    QToolButton* addLarge(const QIcon& icon, const QString& text, const QString& tip,
                          const std::function<void()>& onClick);
    QToolButton* addSmall(const QIcon& icon, const QString& text, const QString& tip,
                          const std::function<void()>& onClick);
    QToolButton* addAction(QAction* action); // botão pequeno ligado a uma ação (liga/desliga)
    void addWidget(QWidget* widget, int columnSpan = 1);
    void newColumn();
    // Parte que abre pela seta do título (como no AutoCAD): ferramentas menos usadas.
    void addSlideOut(QWidget* widget);
    // Grupos de prioridade maior só recolhem depois de todos os outros (ex.: Layers).
    void setPriority(int priority) { m_priority = priority; }
    int priority() const { return m_priority; }

    // Tela estreita: o grupo vira um botão só, que abre o grupo inteiro embaixo.
    void setCollapsed(bool collapsed);
    bool isCollapsed() const { return m_collapsed; }
    int expandedWidth() const;
    int collapsedWidth() const;

private:
    void placeSmall(QWidget* widget, int columnSpan = 1);

    QWidget* m_content = nullptr;      // botões + título
    QToolButton* m_collapsedButton = nullptr;
    QFrame* m_popup = nullptr;
    bool m_collapsed = false;
    QGridLayout* m_grid = nullptr;
    QFrame* m_slideOut = nullptr;
    class QLabel* m_title = nullptr;
    QToolButton* m_titleButton = nullptr;
    int m_priority = 0;
    int m_column = 0;
    int m_row = 0;
};

// Faixa de ferramentas com abas (Home, Insert, Annotate, View, Manage), no
// estilo do AutoCAD, com ícones próprios do AppRoads.
class Ribbon : public QTabWidget
{
    Q_OBJECT

public:
    explicit Ribbon(QWidget* parent = nullptr);

    RibbonPanel* addPanel(const QString& tab, const QString& title);
    // Aba de contexto (ex.: Editor de blocos): aparece só quando precisa.
    void setTabShown(const QString& tab, bool shown, bool makeCurrent = false);
    // Workspace (Drafting & Annotation, 3D Modeling): dos grupos de abas "managed", mostra só
    // as de "ordered", nessa ordem, à esquerda; a primeira fica aberta.
    void setWorkspaceTabs(const QStringList& ordered, const QStringList& managed);
    // Texto da aba diferente da chave (ex.: duas abas "Home", uma em cada workspace).
    void setTabLabel(const QString& tab, const QString& label);
    // Pequeno de propósito: a faixa estica até a largura da janela e recolhe grupos se faltar espaço.
    QSize sizeHint() const override { return {240, height()}; }
    QSize minimumSizeHint() const override { return {200, height()}; }
    // Duplo clique numa aba: a faixa sobe e fica só com os nomes das abas; outro duplo clique volta.
    // Minimizada, um clique numa aba mostra as ferramentas por cima até usar uma ou clicar fora.
    void setMinimized(bool minimized);
    bool isMinimized() const { return m_minimized; }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void showEvent(QShowEvent* event) override;

private:
    void fitPanels(); // recolhe grupos da direita para a esquerda se não couber
    QWidget* page(const QString& tab);
    std::map<QString, QWidget*> m_pages;
    std::map<QWidget*, std::vector<RibbonPanel*>> m_panels;
    bool m_minimized = false;
};
