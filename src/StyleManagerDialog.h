#pragma once

#include <QDialog>

#include <functional>

class QLabel;
class QListWidget;

// Gerenciador de estilos genérico (multileader, tabela...): lista com o atual
// marcado, imagem de exemplo, Tornar atual, Novo, Modificar, Apagar, Fechar.
// Os dados ficam com quem chama; o diálogo só usa as funções abaixo.
class StyleManagerDialog : public QDialog
{
    Q_OBJECT

public:
    struct Hooks
    {
        QString currentFormat;  // "Estilo atual: <b>%1</b>"
        QString newTitle;       // título da pergunta do nome
        std::function<int()> count;
        std::function<QString(int)> name;
        std::function<QPixmap(int, const QSize&)> preview;
        std::function<QString(int)> description;
        std::function<bool(int base, const QString& name)> create; // abre o editor e acrescenta no fim
        std::function<bool(int)> modify;
        std::function<bool(int)> isUsed;
        std::function<void(int)> remove;
        std::function<bool(const QString& current)> apply;
    };
    StyleManagerDialog(const QString& title, const QString& current, Hooks hooks, QWidget* parent = nullptr);

private:
    void rebuild(int select = -1);
    void showSelected();
    int row() const;

    Hooks m_hooks;
    QString m_current;
    QListWidget* m_list = nullptr;
    QLabel* m_preview = nullptr;
    QLabel* m_currentLabel = nullptr;
    QLabel* m_description = nullptr;
};
