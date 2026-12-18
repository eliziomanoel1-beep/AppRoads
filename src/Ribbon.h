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

private:
    void placeSmall(QWidget* widget, int columnSpan = 1);

    QGridLayout* m_grid = nullptr;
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

private:
    QWidget* page(const QString& tab);
    std::map<QString, QWidget*> m_pages;
};
