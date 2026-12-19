#pragma once

#include "FindText.h"

#include <QDialog>

#include <functional>
#include <vector>

class Document;
class QCheckBox;
class QComboBox;
class QGroupBox;
class QLabel;
class QPushButton;
class QTreeWidget;

// FIND, como a janela "Find and Replace" do AutoCAD: procura palavras e frases nos
// textos (TEXT/MTEXT), valores de atributos, cotas e multileaders e células de tabela,
// mostra a lista de resultados, vai até cada um e troca um a um ou todos de uma vez.
class FindReplaceDialog : public QDialog
{
    Q_OBJECT

public:
    explicit FindReplaceDialog(Document* doc, QWidget* parent = nullptr);

    // Vai até o objeto achado (troca o espaço se precisar e dá zoom nele).
    void setZoomTo(std::function<void(quint64 id)> f) { m_zoomTo = std::move(f); }
    // Botão de escolher objetos: fecha a janela, deixa selecionar e reabre.
    void setPickObjects(std::function<void()> f) { m_pickObjects = std::move(f); }
    void setFindText(const QString& text);
    // Escolhe "Selected objects" (depois de escolher na tela).
    void useSelection();

    using Match = findtext::Match;
    using Options = findtext::Options;

private:
    Options options() const;
    void runFind();
    void findNext();
    void replaceCurrent();
    void replaceEverything();
    void showResults();
    void remember(QComboBox* box);

    Document* m_doc;
    QComboBox* m_find = nullptr;
    QComboBox* m_replace = nullptr;
    QComboBox* m_where = nullptr;
    QCheckBox* m_list = nullptr;
    QCheckBox* m_matchCase = nullptr;
    QCheckBox* m_whole = nullptr;
    QCheckBox* m_wild = nullptr;
    QCheckBox* m_diacritics = nullptr;
    QCheckBox* m_hidden = nullptr;
    QCheckBox* m_attr = nullptr;
    QCheckBox* m_dims = nullptr;
    QCheckBox* m_texts = nullptr;
    QCheckBox* m_tables = nullptr;
    QGroupBox* m_more = nullptr;
    QPushButton* m_moreButton = nullptr;
    QTreeWidget* m_results = nullptr;
    QLabel* m_status = nullptr;
    std::vector<Match> m_matches;
    int m_current = -1;
    QString m_lastQuery;
    std::set<quint64> m_selection;
    std::function<void(quint64)> m_zoomTo;
    std::function<void()> m_pickObjects;
};
