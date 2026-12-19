#include "FindReplaceDialog.h"

#include "Dimension.h"
#include "Document.h"
#include "MLeader.h"
#include "Table.h"

#include <QCheckBox>
#include <QComboBox>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QRegularExpression>
#include <QSettings>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

FindReplaceDialog::FindReplaceDialog(Document* doc, QWidget* parent) : QDialog(parent), m_doc(doc)
{
    setWindowTitle(tr("Find and Replace"));
    setAttribute(Qt::WA_DeleteOnClose, false);
    auto* root = new QVBoxLayout(this);
    auto* grid = new QGridLayout;
    QSettings st;

    grid->addWidget(new QLabel(tr("Find what:")), 0, 0);
    grid->addWidget(new QLabel(tr("Find where:")), 0, 1);
    m_find = new QComboBox;
    m_find->setEditable(true);
    m_find->addItems(st.value(QStringLiteral("find/history")).toStringList());
    m_find->setCurrentText(QString());
    m_find->setMinimumWidth(260);
    grid->addWidget(m_find, 1, 0);
    auto* whereRow = new QHBoxLayout;
    m_where = new QComboBox;
    m_where->addItems({tr("Current space/layout"), tr("Entire drawing"), tr("Selected objects")});
    m_where->setCurrentIndex(1);
    whereRow->addWidget(m_where, 1);
    auto* pick = new QToolButton;
    pick->setText(QStringLiteral("⬚"));
    pick->setToolTip(tr("Select objects"));
    connect(pick, &QToolButton::clicked, this, [this] {
        if (m_pickObjects)
            m_pickObjects();
    });
    whereRow->addWidget(pick);
    grid->addLayout(whereRow, 1, 1);
    grid->addWidget(new QLabel(tr("Replace with:")), 2, 0);
    m_replace = new QComboBox;
    m_replace->setEditable(true);
    m_replace->addItems(st.value(QStringLiteral("find/replaceHistory")).toStringList());
    m_replace->setCurrentText(QString());
    grid->addWidget(m_replace, 3, 0);
    m_list = new QCheckBox(tr("List results"));
    m_list->setChecked(true);
    grid->addWidget(m_list, 3, 1);
    root->addLayout(grid);

    // Mais opções (>>), como no AutoCAD.
    m_more = new QGroupBox;
    auto* moreGrid = new QGridLayout(m_more);
    auto* searchBox = new QGroupBox(tr("Search Options"));
    auto* sv = new QVBoxLayout(searchBox);
    m_matchCase = new QCheckBox(tr("Match case"));
    m_whole = new QCheckBox(tr("Find whole words only"));
    m_wild = new QCheckBox(tr("Use wildcards"));
    m_hidden = new QCheckBox(tr("Ignore hidden items"));
    m_hidden->setChecked(true);
    m_diacritics = new QCheckBox(tr("Match diacritics"));
    for (QCheckBox* c : {m_matchCase, m_whole, m_wild, m_hidden, m_diacritics})
        sv->addWidget(c);
    auto* typesBox = new QGroupBox(tr("Text Types"));
    auto* tv = new QVBoxLayout(typesBox);
    m_attr = new QCheckBox(tr("Block attribute value"));
    m_dims = new QCheckBox(tr("Dimension or leader text"));
    m_texts = new QCheckBox(tr("Single-line or multiline text"));
    m_tables = new QCheckBox(tr("Table text"));
    for (QCheckBox* c : {m_attr, m_dims, m_texts, m_tables}) {
        c->setChecked(true);
        tv->addWidget(c);
    }
    moreGrid->addWidget(searchBox, 0, 0);
    moreGrid->addWidget(typesBox, 0, 1);
    m_more->setVisible(false);

    m_results = new QTreeWidget;
    m_results->setHeaderLabels({tr("Location"), tr("Object Type"), tr("Text")});
    m_results->setRootIsDecorated(false);
    m_results->header()->setStretchLastSection(true);
    m_results->setMinimumHeight(140);
    root->addWidget(m_results);
    connect(m_list, &QCheckBox::toggled, m_results, &QWidget::setVisible);
    connect(m_results, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem* item) {
        const int i = m_results->indexOfTopLevelItem(item);
        if (i >= 0 && i < int(m_matches.size())) {
            m_current = i;
            if (m_zoomTo)
                m_zoomTo(m_matches[size_t(i)].id);
        }
    });
    root->addWidget(m_more);

    m_status = new QLabel;
    root->addWidget(m_status);

    auto* buttons = new QHBoxLayout;
    m_moreButton = new QPushButton(QStringLiteral(">>"));
    m_moreButton->setFixedWidth(36);
    m_moreButton->setToolTip(tr("More options"));
    connect(m_moreButton, &QPushButton::clicked, this, [this] {
        m_more->setVisible(!m_more->isVisible());
        m_moreButton->setText(m_more->isVisible() ? QStringLiteral("<<") : QStringLiteral(">>"));
        adjustSize();
    });
    buttons->addWidget(m_moreButton);
    buttons->addStretch();
    auto* replace = new QPushButton(tr("Replace"));
    auto* replaceAllButton = new QPushButton(tr("Replace All"));
    auto* find = new QPushButton(tr("Find"));
    auto* done = new QPushButton(tr("Done"));
    find->setDefault(true);
    for (QPushButton* b : {replace, replaceAllButton, find, done})
        buttons->addWidget(b);
    root->addLayout(buttons);
    connect(find, &QPushButton::clicked, this, &FindReplaceDialog::findNext);
    connect(replace, &QPushButton::clicked, this, &FindReplaceDialog::replaceCurrent);
    connect(replaceAllButton, &QPushButton::clicked, this, &FindReplaceDialog::replaceEverything);
    connect(done, &QPushButton::clicked, this, &QDialog::close);
    connect(m_find, &QComboBox::editTextChanged, this, [this, find](const QString&) {
        m_lastQuery.clear();
        find->setText(tr("Find"));
    });
    connect(this, &FindReplaceDialog::finished, this, [] {});
    m_results->setVisible(true);
}

void FindReplaceDialog::setFindText(const QString& text)
{
    if (!text.isEmpty())
        m_find->setCurrentText(text);
}

void FindReplaceDialog::useSelection()
{
    m_selection = m_doc->selection();
    m_where->setCurrentIndex(2);
    m_lastQuery.clear();
}

FindReplaceDialog::Options FindReplaceDialog::options() const
{
    Options o;
    o.matchCase = m_matchCase->isChecked();
    o.wholeWords = m_whole->isChecked();
    o.wildcards = m_wild->isChecked();
    o.matchDiacritics = m_diacritics->isChecked();
    o.ignoreHidden = m_hidden->isChecked();
    o.attributes = m_attr->isChecked();
    o.dimensions = m_dims->isChecked();
    o.texts = m_texts->isChecked();
    o.tables = m_tables->isChecked();
    o.where = m_where->currentIndex();
    return o;
}

void FindReplaceDialog::remember(QComboBox* box)
{
    const QString t = box->currentText();
    if (t.isEmpty())
        return;
    QStringList items;
    for (int i = 0; i < box->count(); ++i)
        items << box->itemText(i);
    items.removeAll(t);
    items.prepend(t);
    while (items.size() > 10)
        items.removeLast();
    box->blockSignals(true);
    box->clear();
    box->addItems(items);
    box->setCurrentText(t);
    box->blockSignals(false);
    QSettings().setValue(box == m_find ? QStringLiteral("find/history") : QStringLiteral("find/replaceHistory"), items);
}

void FindReplaceDialog::runFind()
{
    if (m_where->currentIndex() == 2 && m_selection.empty())
        m_selection = m_doc->selection();
    m_matches = findtext::findAll(*m_doc, m_find->currentText(), options(), m_selection);
    m_current = -1;
    m_lastQuery = m_find->currentText();
    showResults();
}

void FindReplaceDialog::showResults()
{
    m_results->clear();
    for (const Match& m : m_matches) {
        const EntityPtr e = m_doc->entity(m.id);
        if (!e)
            continue;
        QString where = tr("Model");
        if (e->space > 0)
            if (const LayoutDef* def = m_doc->layoutDef(e->space))
                where = def->name;
        QString shown = m.context;
        shown.replace(QLatin1Char('\n'), QLatin1Char(' '));
        auto* item = new QTreeWidgetItem({where, e->typeName(), shown});
        item->setToolTip(2, m.context);
        m_results->addTopLevelItem(item);
    }
    m_results->resizeColumnToContents(0);
    m_results->resizeColumnToContents(1);
    m_status->setText(m_matches.empty() ? tr("No matches were found.")
                                        : tr("%n match(es) found.", nullptr, int(m_matches.size())));
}

void FindReplaceDialog::findNext()
{
    remember(m_find);
    if (m_lastQuery != m_find->currentText() || m_matches.empty())
        runFind();
    if (m_matches.empty())
        return;
    m_current = (m_current + 1) % int(m_matches.size());
    m_results->setCurrentItem(m_results->topLevelItem(m_current));
    if (m_zoomTo)
        m_zoomTo(m_matches[size_t(m_current)].id);
    m_status->setText(tr("Match %1 of %2.").arg(m_current + 1).arg(m_matches.size()));
}

void FindReplaceDialog::replaceCurrent()
{
    remember(m_replace);
    if (m_current < 0 || m_current >= int(m_matches.size())) {
        findNext();
        return;
    }
    const Match m = m_matches[size_t(m_current)];
    const EntityPtr e = m_doc->entity(m.id);
    if (e) {
        QString text = m.context;
        text.replace(m.start, m.length, m_replace->currentText());
        auto copy = e->clone();
        findtext::setText(*copy, m.sub, text);
        m_doc->replaceEntities({{m.id, copy}}, tr("Find and Replace"));
    }
    // Procura de novo (as posições mudaram) e vai para a próxima.
    const int keep = m_current;
    runFind();
    if (m_matches.empty()) {
        m_status->setText(tr("1 match replaced. No more matches."));
        return;
    }
    m_current = (std::min)(keep, int(m_matches.size())) - 1;
    findNext();
}

void FindReplaceDialog::replaceEverything()
{
    remember(m_find);
    remember(m_replace);
    if (m_where->currentIndex() == 2 && m_selection.empty())
        m_selection = m_doc->selection();
    int objects = 0;
    const int n = findtext::replaceAll(*m_doc, m_find->currentText(), m_replace->currentText(), options(), m_selection, &objects);
    runFind();
    m_status->setText(n == 0 ? tr("No matches were found.")
                             : tr("%1 match(es) replaced in %2 object(s).").arg(n).arg(objects));
}
