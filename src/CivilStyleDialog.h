#pragma once

#include "CivilStyles.h"

#include <QDialog>

#include <functional>
#include <map>

class QComboBox;
class QLineEdit;
class QTableWidget;
class QTreeWidget;
class QTreeWidgetItem;
class QLabel;
class QPlainTextEdit;

// Editor de um estilo de objeto de civil: abas Information (nome, descrição), Display (cada
// componente: visível, layer, cor, tipo de linha, escala do tipo de linha, espessura),
// Settings (alturas de texto, marcas...) e Summary (tudo numa lista).
class CivilStyleDialog : public QDialog
{
    Q_OBJECT

public:
    // takenNames: nomes já usados por outros estilos do mesmo tipo (para não repetir).
    // labelStyles: os estilos de label que existem, por tipo de label (para os lugares de label).
    CivilStyleDialog(const civilstyle::Style& style, const QStringList& layers, const QStringList& takenNames,
                     const std::map<QString, QStringList>& labelStyles, QWidget* parent = nullptr);

    civilstyle::Style style() const;
    void accept() override;

private:
    void fillSummary();

    civilstyle::Style m_style;
    QStringList m_taken;
    QLineEdit* m_name = nullptr;
    QLineEdit* m_desc = nullptr;
    QTableWidget* m_table = nullptr;
    QTreeWidget* m_summary = nullptr;
    std::map<QString, std::function<double()>> m_paramGetters;
    std::map<QString, QComboBox*> m_slots;
    QPlainTextEdit* m_content = nullptr;
    bool m_ready = false; // janela montada (style() pode ler os campos)
};

// Gerenciador dos estilos do desenho: por tipo de objeto, Novo, Copiar, Editar, Apagar.
// Trabalha numa cópia; quem chama grava o resultado (styles()) e os nomes trocados (renamed()).
class CivilStylesDialog : public QDialog
{
    Q_OBJECT

public:
    using Usage = std::function<int(const QString& kind, const QString& name)>;
    CivilStylesDialog(std::vector<civilstyle::Style> styles, const QStringList& layers, Usage usage, const QString& selectKind = QString(),
                      QWidget* parent = nullptr);

    const std::vector<civilstyle::Style>& styles() const { return m_styles; }
    // (tipo, nome antigo) -> nome novo
    const std::map<std::pair<QString, QString>, QString>& renamed() const { return m_renamed; }

private:
    void rebuild(const QString& kind, const QString& name);
    int current() const;
    QString original(const QString& kind, const QString& name) const; // nome antes de renomear
    QString currentKind() const;
    void showCurrent();
    bool editAt(int index);
    void create(bool copy);
    void removeCurrent();

    std::vector<civilstyle::Style> m_styles;
    QStringList m_layers;
    Usage m_usage;
    std::map<std::pair<QString, QString>, QString> m_renamed;
    QTreeWidget* m_tree = nullptr;
    QLabel* m_info = nullptr;
};
