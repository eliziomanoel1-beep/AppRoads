#include "LayerDialog.h"
#include "LayerSheet.h"
#include <QStandardPaths>
#include <QUrl>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QFileDialog>
#include <QSettings>

#include "ColorDialog.h"
#include "LayerStatesDialog.h"
#include <QInputDialog>
#include "Document.h"
#include "Icons.h"
#include "LayerStandard.h"

#include <QComboBox>
#include <QSpinBox>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QTableWidget>
#include <QSignalBlocker>
#include <QFormLayout>
#include <QCheckBox>
#include <QLineEdit>
#include <QTreeWidget>
#include <QSplitter>
#include <QVBoxLayout>
#include <QItemSelection>
#include <QItemSelectionModel>
#include <QMouseEvent>
#include <QTimer>
#include <QMenu>
#include <QShortcut>

#include <algorithm>

#include <map>

LayerDialog::LayerDialog(Document* doc, QWidget* parent)
    : QDialog(parent)
    , m_doc(doc)
{
    setWindowTitle(tr("Layer Properties Manager"));
    resize(1000, 480);

    auto* layout = new QVBoxLayout(this);

    auto* tools = new QHBoxLayout;
    auto* newButton = new QPushButton(Icons::get(QStringLiteral("layernew")), tr("New Layer"), this);
    auto* deleteButton = new QPushButton(Icons::get(QStringLiteral("erase")), tr("Delete Layer"), this);
    auto* currentButton = new QPushButton(Icons::get(QStringLiteral("layercurrent")), tr("Set Current"), this);
    tools->addWidget(newButton);
    tools->addWidget(deleteButton);
    tools->addWidget(currentButton);
    auto* mergeButton = new QPushButton(Icons::get(QStringLiteral("join")), tr("Merge Into..."), this);
    mergeButton->setToolTip(tr("Move the objects of the selected layer to another layer and delete it (LAYMRG)"));
    tools->addWidget(mergeButton);
    auto* statesButton = new QPushButton(Icons::get(QStringLiteral("layers")), tr("Layer States..."), this);
    statesButton->setToolTip(tr("Save and restore layer settings (LAYERSTATE)"));
    tools->addWidget(statesButton);
    auto* standardButton = new QPushButton(Icons::get(QStringLiteral("layers")), tr("Standard Layers"), this);
    standardButton->setToolTip(tr("Adds the InfoModel 3D standard layers (IM-...) that are missing in this drawing. "
                                  "The layers already here do not change."));
    tools->addWidget(standardButton);
    connect(standardButton, &QPushButton::clicked, this, &LayerDialog::addStandard);
    connect(mergeButton, &QPushButton::clicked, this, &LayerDialog::mergeLayer);
    connect(statesButton, &QPushButton::clicked, this, [this] {
        if (!apply())
            return;
        LayerStatesDialog(m_doc, this).exec();
        load();
    });
    tools->addStretch();
    auto* exportButton = new QPushButton(Icons::get(QStringLiteral("excel")), tr("Download Excel sheet"), this);
    exportButton->setToolTip(tr("Saves an Excel sheet with these layers and drop-down lists (ACI color, linetype, "
                                "lineweight, plot, on, freeze, lock). Fill it in and import it back."));
    auto* importButton = new QPushButton(Icons::get(QStringLiteral("excel")), tr("Import Excel sheet"), this);
    importButton->setToolTip(tr("Reads the layers of an Excel sheet (.xlsx) or .csv: new names are created, "
                                "existing ones are updated. Press OK to keep the changes."));
    tools->addWidget(exportButton);
    tools->addWidget(importButton);
    connect(exportButton, &QPushButton::clicked, this, &LayerDialog::exportSheet);
    connect(importButton, &QPushButton::clicked, this, &LayerDialog::importSheet);
    layout->addLayout(tools);

    m_table = new QTableWidget(this);
    m_table->setColumnCount(ColumnCount);
    m_table->setHorizontalHeaderLabels({tr("Status"), tr("Name"), tr("On"), tr("Freeze"), tr("Lock"), tr("Plot"),
                                        tr("Color"), tr("Linetype"), tr("Lineweight"), tr("Transparency"), tr("Description")});
    m_table->verticalHeader()->setVisible(false);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_table->viewport()->installEventFilter(this);
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->setColumnWidth(Status, 55);
    m_table->setColumnWidth(Name, 200);
    for (int c : {On, Freeze, Lock, Plot})
        m_table->setColumnWidth(c, 55);
    m_table->setColumnWidth(ColorCol, 110);
    m_table->setColumnWidth(Linetype, 120);
    m_table->setColumnWidth(Lineweight, 110);
    m_table->setColumnWidth(Transparency, 90);
    // Filtros à esquerda, layers à direita.
    m_filterTree = new QTreeWidget(this);
    m_filterTree->setHeaderLabel(tr("Filters"));
    m_filterTree->setMinimumWidth(190);
    auto* filterPanel = new QWidget(this);
    auto* filterLayout = new QVBoxLayout(filterPanel);
    filterLayout->setContentsMargins(0, 0, 0, 0);
    filterLayout->addWidget(m_filterTree, 1);
    auto* filterButtons = new QHBoxLayout;
    auto* newFilter = new QPushButton(tr("New Filter..."), filterPanel);
    newFilter->setToolTip(tr("New property filter: name with * and ?, on/off, frozen, locked, plot, color, linetype"));
    auto* removeFilter = new QPushButton(tr("Delete"), filterPanel);
    filterButtons->addWidget(newFilter);
    filterButtons->addWidget(removeFilter);
    filterLayout->addLayout(filterButtons);
    m_invert = new QCheckBox(tr("Invert filter"), filterPanel);
    filterLayout->addWidget(m_invert);
    auto* splitter = new QSplitter(this);
    splitter->addWidget(filterPanel);
    splitter->addWidget(m_table);
    splitter->setStretchFactor(1, 1);
    splitter->setSizes({200, 900});
    layout->addWidget(splitter, 1);

    auto* bottom = new QHBoxLayout;
    m_search = new QLineEdit(this);
    m_search->setPlaceholderText(tr("Search for layer"));
    m_search->setClearButtonEnabled(true);
    m_search->setMaximumWidth(260);
    bottom->addWidget(m_search);
    m_info = new QLabel(this);
    bottom->addWidget(m_info, 1);
    layout->addLayout(bottom);
    connect(m_search, &QLineEdit::textChanged, this, &LayerDialog::applyFilter);
    connect(m_invert, &QCheckBox::toggled, this, &LayerDialog::applyFilter);
    connect(m_filterTree, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem* item) {
        if (!item)
            return;
        m_activeFilter = item->data(0, Qt::UserRole).toString();
        applyFilter();
    });
    connect(m_filterTree, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem* item) {
        const QString key = item->data(0, Qt::UserRole).toString();
        if (key.startsWith(QLatin1String("F:")))
            editFilter(key.mid(2).toInt());
    });
    connect(newFilter, &QPushButton::clicked, this, [this] { editFilter(-1); });
    connect(removeFilter, &QPushButton::clicked, this, &LayerDialog::deleteFilter);
    m_filters = m_doc->layerFilters();

    auto* box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel | QDialogButtonBox::Apply, this);
    layout->addWidget(box);

    connect(newButton, &QPushButton::clicked, this, &LayerDialog::newLayer);
    connect(deleteButton, &QPushButton::clicked, this, &LayerDialog::deleteLayer);
    connect(currentButton, &QPushButton::clicked, this, &LayerDialog::setCurrent);
    connect(m_table, &QTableWidget::cellChanged, this, &LayerDialog::onItemChanged);
    connect(m_table, &QTableWidget::cellClicked, this, &LayerDialog::onCellClicked);
    // Menu do botão direito, como no AutoCAD: seleção de várias layers e ações.
    m_table->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_table, &QWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        QMenu menu(this);
        menu.addAction(tr("Set current"), this, &LayerDialog::setCurrent)->setEnabled(selectedRows().size() == 1);
        menu.addAction(tr("New Layer"), this, &LayerDialog::newLayer);
        menu.addAction(tr("Delete Layer"), this, &LayerDialog::deleteLayer)->setEnabled(!selectedRows().empty());
        menu.addSeparator();
        menu.addAction(tr("Select All"), this, [this] {
            std::vector<int> rows;
            for (int r = 0; r < m_table->rowCount(); ++r)
                if (!m_table->isRowHidden(r))
                    rows.push_back(r);
            selectRows(rows);
        });
        menu.addAction(tr("Select All but Current"), this, [this] {
            std::vector<int> rows;
            for (int r = 0; r < m_table->rowCount(); ++r)
                if (!m_table->isRowHidden(r) && m_rows[size_t(r)].layer.name.compare(m_current, Qt::CaseInsensitive) != 0)
                    rows.push_back(r);
            selectRows(rows);
        });
        menu.addAction(tr("Invert Selection"), this, [this] {
            const std::vector<int> sel = selectedRows();
            std::vector<int> rows;
            for (int r = 0; r < m_table->rowCount(); ++r)
                if (!m_table->isRowHidden(r) && std::find(sel.begin(), sel.end(), r) == sel.end())
                    rows.push_back(r);
            selectRows(rows);
        });
        menu.addAction(tr("Clear All"), this, [this] { m_table->clearSelection(); });
        menu.exec(m_table->viewport()->mapToGlobal(pos));
    });
    auto* del = new QShortcut(QKeySequence::Delete, m_table);
    del->setContext(Qt::WidgetShortcut);
    connect(del, &QShortcut::activated, this, &LayerDialog::deleteLayer);
    connect(m_table, &QTableWidget::cellDoubleClicked, this, [this](int row, int column) {
        if (column == Status) {
            m_table->selectRow(row);
            setCurrent();
        }
    });
    connect(box, &QDialogButtonBox::accepted, this, [this] {
        if (apply())
            accept();
    });
    connect(box, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(box->button(QDialogButtonBox::Apply), &QPushButton::clicked, this, [this] {
        if (apply())
            load();
    });

    load();
}

void LayerDialog::load()
{
    m_rows.clear();
    for (const Layer& l : m_doc->layers())
        m_rows.push_back({l, l.name});
    m_current = m_doc->currentLayer();
    rebuild();
}

void LayerDialog::rebuild()
{
    m_updating = true;
    const std::vector<int> selected = selectedRows();
    m_table->setRowCount(int(m_rows.size()));
    for (int r = 0; r < int(m_rows.size()); ++r) {
        const Layer& l = m_rows[size_t(r)].layer;

        auto* status = new QTableWidgetItem(l.name.compare(m_current, Qt::CaseInsensitive) == 0 ? QStringLiteral("✔") : QString());
        status->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
        status->setTextAlignment(Qt::AlignCenter);
        status->setToolTip(tr("Double click to make this layer current"));
        m_table->setItem(r, Status, status);

        auto* name = new QTableWidgetItem(l.name);
        if (l.name == QLatin1String("0"))
            name->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable); // o layer 0 não muda de nome
        m_table->setItem(r, Name, name);

        auto check = [&](int column, bool on) {
            auto* item = new QTableWidgetItem;
            item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
            item->setCheckState(on ? Qt::Checked : Qt::Unchecked);
            m_table->setItem(r, column, item);
        };
        check(On, l.on);
        check(Freeze, l.frozen);
        check(Lock, l.locked);
        check(Plot, l.plot);

        auto* color = new QTableWidgetItem(colorSwatch(l.color.toQColor()), l.color.displayName());
        color->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
        color->setToolTip(tr("Click to choose the color"));
        m_table->setItem(r, ColorCol, color);

        auto* linetype = new QComboBox(m_table);
        for (const LinetypeDef& lt : linetypes())
            linetype->addItem(lt.name);
        linetype->setCurrentText(l.linetype);
        connect(linetype, &QComboBox::currentTextChanged, this, [this, r](const QString& text) {
            const auto rows = targetRows(r);
            for (int t : rows)
                m_rows[size_t(t)].layer.linetype = text;
            if (rows.size() > 1)
                QTimer::singleShot(0, this, [this] { rebuild(); });
        });
        m_table->setCellWidget(r, Linetype, linetype);

        auto* lineweight = new QComboBox(m_table);
        lineweight->addItem(lineweightName(kLineweightDefault), kLineweightDefault);
        for (int lw : standardLineweights())
            lineweight->addItem(lineweightName(lw), lw);
        lineweight->setCurrentIndex(std::max(0, lineweight->findData(l.lineweight)));
        connect(lineweight, &QComboBox::currentIndexChanged, this, [this, r, lineweight](int) {
            const auto rows = targetRows(r);
            for (int t : rows)
                m_rows[size_t(t)].layer.lineweight = lineweight->currentData().toInt();
            if (rows.size() > 1)
                QTimer::singleShot(0, this, [this] { rebuild(); });
        });
        m_table->setCellWidget(r, Lineweight, lineweight);

        // Transparência do layer (0 a 90%), como no AutoCAD.
        auto* transparency = new QSpinBox(m_table);
        transparency->setRange(0, 90);
        transparency->setValue(l.transparency);
        transparency->setFrame(false);
        connect(transparency, &QSpinBox::valueChanged, this, [this, r](int v) {
            const auto rows = targetRows(r);
            for (int t : rows)
                m_rows[size_t(t)].layer.transparency = v;
            // As outras caixas acompanham sem recriar a que está sendo usada.
            for (int t : rows)
                if (t != r)
                    if (auto* box = qobject_cast<QSpinBox*>(m_table->cellWidget(t, Transparency))) {
                        const QSignalBlocker block(box);
                        box->setValue(v);
                    }
        });
        m_table->setCellWidget(r, Transparency, transparency);

        m_table->setItem(r, Description, new QTableWidgetItem(l.description));
    }
    selectRows(selected);
    m_updating = false;
    rebuildFilters();
}

void LayerDialog::rebuildFilters()
{
    const QString active = m_activeFilter;
    const QSignalBlocker block(m_filterTree);
    m_filterTree->clear();
    QTreeWidgetItem* select = nullptr;
    auto add = [&](QTreeWidgetItem* parent, const QString& text, const QString& key, const QString& tip = QString()) {
        auto* item = parent ? new QTreeWidgetItem(parent, {text}) : new QTreeWidgetItem(m_filterTree, {text});
        item->setData(0, Qt::UserRole, key);
        item->setToolTip(0, tip);
        if (key == active)
            select = item;
        return item;
    };
    QTreeWidgetItem* all = add(nullptr, tr("All"), QStringLiteral("*ALL"));
    add(all, tr("All Used Layers"), QStringLiteral("*USED"), tr("Layers with objects (also inside blocks)"));
    QStringList xrefs;
    for (const auto& [key, def] : m_doc->blocks())
        if (def->isXref())
            xrefs << def->name;
    if (!xrefs.isEmpty()) {
        QTreeWidgetItem* x = add(all, tr("Xref"), QStringLiteral("*XREF"), tr("Layers that come from external references"));
        for (const QString& n : xrefs)
            add(x, n, QStringLiteral("X:") + n);
    }
    for (int i = 0; i < int(m_filters.size()); ++i)
        add(all, m_filters[size_t(i)].name, QStringLiteral("F:%1").arg(i), tr("Double click to edit"));
    m_filterTree->expandAll();
    m_filterTree->setCurrentItem(select ? select : all);
    m_activeFilter = m_filterTree->currentItem()->data(0, Qt::UserRole).toString();
    applyFilter();
}

void LayerDialog::applyFilter()
{
    const QString key = m_activeFilter;
    const QString search = m_search ? m_search->text().trimmed() : QString();
    LayerFilter searchFilter;
    searchFilter.namePattern = search.contains(QLatin1Char('*')) || search.contains(QLatin1Char('?'))
                                   ? search
                                   : QStringLiteral("*%1*").arg(search);
    int shown = 0;
    for (int r = 0; r < int(m_rows.size()); ++r) {
        const Layer& l = m_rows[size_t(r)].layer;
        bool match = true;
        if (key == QLatin1String("*USED"))
            match = m_rows[size_t(r)].originalName.isEmpty() ? false : m_doc->isLayerUsed(m_rows[size_t(r)].originalName);
        else if (key == QLatin1String("*XREF"))
            match = l.name.contains(QLatin1Char('|'));
        else if (key.startsWith(QLatin1String("X:")))
            match = l.name.startsWith(key.mid(2) + QLatin1Char('|'), Qt::CaseInsensitive);
        else if (key.startsWith(QLatin1String("F:"))) {
            const int i = key.mid(2).toInt();
            match = i >= 0 && i < int(m_filters.size()) && m_filters[size_t(i)].matches(l);
        }
        if (m_invert && m_invert->isChecked() && key != QLatin1String("*ALL"))
            match = !match;
        if (!search.isEmpty() && !searchFilter.matches(l))
            match = false;
        m_table->setRowHidden(r, !match);
        shown += match ? 1 : 0;
    }
    const QString filterName = m_filterTree && m_filterTree->currentItem() ? m_filterTree->currentItem()->text(0) : tr("All");
    m_info->setText(tr("Current layer: %1     %2 of %n layer(s) shown (filter: %3)", nullptr, int(m_rows.size()))
                        .arg(m_current).arg(shown).arg(filterName));
}

bool LayerDialog::editFilterDialog(LayerFilter& f, const std::vector<Layer>& layers, QWidget* parent)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(tr("Layer Filter Properties"));
    auto* form = new QFormLayout(&dialog);
    auto* name = new QLineEdit(f.name);
    auto* pattern = new QLineEdit(f.namePattern);
    pattern->setToolTip(tr("Use * for any text and ? for one character; several names separated by commas; ~ excludes (e.g. EIXO*,BORDO*,~*AUX)"));
    auto tri = [](int value) {
        auto* c = new QComboBox;
        c->addItems({tr("Any"), tr("Yes"), tr("No")});
        c->setCurrentIndex(value < 0 ? 0 : value == 1 ? 1 : 2);
        return c;
    };
    QComboBox* on = tri(f.on);
    QComboBox* frozen = tri(f.frozen);
    QComboBox* locked = tri(f.locked);
    QComboBox* plot = tri(f.plot);
    auto* color = new QLineEdit(f.color);
    color->setPlaceholderText(tr("Any (or ACI number, e.g. 1)"));
    auto* linetype = new QLineEdit(f.linetype);
    linetype->setPlaceholderText(tr("Any (accepts * and ?)"));
    auto* preview = new QLabel;
    form->addRow(tr("Filter name:"), name);
    form->addRow(tr("Layer name:"), pattern);
    form->addRow(tr("On:"), on);
    form->addRow(tr("Frozen:"), frozen);
    form->addRow(tr("Locked:"), locked);
    form->addRow(tr("Plot:"), plot);
    form->addRow(tr("Color:"), color);
    form->addRow(tr("Linetype:"), linetype);
    form->addRow(preview);
    auto value = [](QComboBox* c) { return c->currentIndex() == 0 ? -1 : c->currentIndex() == 1 ? 1 : 0; };
    auto read = [&] {
        LayerFilter r;
        r.name = name->text().trimmed();
        r.namePattern = pattern->text().trimmed().isEmpty() ? QStringLiteral("*") : pattern->text().trimmed();
        r.on = value(on);
        r.frozen = value(frozen);
        r.locked = value(locked);
        r.plot = value(plot);
        r.color = color->text().trimmed();
        r.linetype = linetype->text().trimmed();
        return r;
    };
    auto update = [&] {
        const LayerFilter r = read();
        QStringList names;
        for (const Layer& l : layers)
            if (r.matches(l))
                names << l.name;
        preview->setText(tr("%n layer(s): %1", nullptr, int(names.size())).arg(names.mid(0, 8).join(QStringLiteral(", "))
                                                                               + (names.size() > 8 ? QStringLiteral("...") : QString())));
    };
    for (QLineEdit* e : {pattern, color, linetype})
        connect(e, &QLineEdit::textChanged, &dialog, update);
    for (QComboBox* c : {on, frozen, locked, plot})
        connect(c, &QComboBox::currentIndexChanged, &dialog, update);
    update();
    auto* box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(box, &QDialogButtonBox::accepted, &dialog, [&] {
        if (name->text().trimmed().isEmpty()) {
            QMessageBox::warning(&dialog, dialog.windowTitle(), tr("Enter a name for the filter."));
            return;
        }
        dialog.accept();
    });
    connect(box, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    form->addRow(box);
    if (dialog.exec() != QDialog::Accepted)
        return false;
    f = read();
    return true;
}

void LayerDialog::editFilter(int index)
{
    std::vector<Layer> layers;
    for (const Row& r : m_rows)
        layers.push_back(r.layer);
    LayerFilter f;
    if (index >= 0 && index < int(m_filters.size()))
        f = m_filters[size_t(index)];
    else
        f.name = tr("Filter %1").arg(m_filters.size() + 1);
    if (!editFilterDialog(f, layers, this))
        return;
    if (index >= 0 && index < int(m_filters.size())) {
        m_filters[size_t(index)] = f;
    } else {
        m_filters.push_back(f);
        index = int(m_filters.size()) - 1;
    }
    m_activeFilter = QStringLiteral("F:%1").arg(index);
    rebuildFilters();
}

void LayerDialog::deleteFilter()
{
    const QString key = m_activeFilter;
    if (!key.startsWith(QLatin1String("F:"))) {
        QMessageBox::information(this, windowTitle(), tr("Only the filters you created can be deleted."));
        return;
    }
    const int i = key.mid(2).toInt();
    if (i < 0 || i >= int(m_filters.size()))
        return;
    m_filters.erase(m_filters.begin() + i);
    m_activeFilter = QStringLiteral("*ALL");
    rebuildFilters();
}

int LayerDialog::selectedRow() const
{
    if (const QModelIndex cur = m_table->currentIndex(); cur.isValid() && m_table->selectionModel()->isRowSelected(cur.row(), {}))
        return cur.row();
    const auto rows = selectedRows();
    return rows.empty() ? -1 : rows.front();
}

std::vector<int> LayerDialog::selectedRows() const
{
    std::vector<int> rows;
    for (const QModelIndex& i : m_table->selectionModel()->selectedRows())
        if (!m_table->isRowHidden(i.row()))
            rows.push_back(i.row());
    std::sort(rows.begin(), rows.end());
    return rows;
}

std::vector<int> LayerDialog::targetRows(int row) const
{
    // Clique numa caixa: vale a seleção de antes do clique (o clique a reduz para uma linha).
    std::vector<int> sel = m_pressSelection.empty() ? selectedRows() : m_pressSelection;
    if (!m_pressModifiers && sel.size() > 1 && std::find(sel.begin(), sel.end(), row) != sel.end())
        return sel;
    return {row};
}

void LayerDialog::selectRows(const std::vector<int>& rows)
{
    QItemSelection selection;
    for (int r : rows)
        if (r >= 0 && r < m_table->rowCount())
            selection.select(m_table->model()->index(r, 0), m_table->model()->index(r, ColumnCount - 1));
    m_table->selectionModel()->select(selection, QItemSelectionModel::ClearAndSelect);
}

bool LayerDialog::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == m_table->viewport()) {
        if (event->type() == QEvent::MouseButtonPress) {
            const auto* me = static_cast<QMouseEvent*>(event);
            m_pressSelection = selectedRows();
            m_pressModifiers = (me->modifiers() & (Qt::ShiftModifier | Qt::ControlModifier)) != 0;
        } else if (event->type() == QEvent::MouseButtonRelease) {
            // A seleção guardada só vale para o clique (caixas e cor tratam tudo dentro dele).
            QTimer::singleShot(0, this, [this] { m_pressSelection.clear(); });
        }
    }
    return QDialog::eventFilter(watched, event);
}

void LayerDialog::onItemChanged(int row, int column)
{
    if (m_updating || row < 0 || row >= int(m_rows.size()))
        return;
    Layer& l = m_rows[size_t(row)].layer;
    QTableWidgetItem* item = m_table->item(row, column);
    if (!item)
        return;
    switch (column) {
    case Name: {
        const QString name = item->text().trimmed();
        bool duplicate = false;
        for (size_t i = 0; i < m_rows.size(); ++i)
            duplicate |= int(i) != row && m_rows[i].layer.name.compare(name, Qt::CaseInsensitive) == 0;
        if (!isValidName(name) || duplicate) {
            QMessageBox::warning(this, windowTitle(),
                                 duplicate ? tr("There is already a layer named \"%1\".").arg(name)
                                           : tr("Invalid layer name."));
            m_updating = true;
            item->setText(l.name);
            m_updating = false;
            return;
        }
        if (l.name.compare(m_current, Qt::CaseInsensitive) == 0)
            m_current = name;
        l.name = name;
        break;
    }
    case On:
    case Lock:
    case Plot:
    case Freeze: {
        const bool on = item->checkState() == Qt::Checked;
        const std::vector<int> rows = targetRows(row);
        if (rows.size() > 1) {
            m_updating = true;
            for (int t : rows) {
                Layer& o = m_rows[size_t(t)].layer;
                if (column == Freeze && on && o.name.compare(m_current, Qt::CaseInsensitive) == 0) {
                    if (QTableWidgetItem* it = m_table->item(t, column))
                        it->setCheckState(Qt::Unchecked); // o layer atual não congela
                    continue;
                }
                (column == On ? o.on : column == Lock ? o.locked : column == Plot ? o.plot : o.frozen) = on;
                if (QTableWidgetItem* it = m_table->item(t, column))
                    it->setCheckState(on ? Qt::Checked : Qt::Unchecked);
            }
            m_updating = false;
            // O clique reduziu a seleção para uma linha: volta a seleção de todas.
            QTimer::singleShot(0, this, [this, rows] { selectRows(rows); });
            m_pressSelection.clear();
            return;
        }
        if (column != Freeze) {
            (column == On ? l.on : column == Lock ? l.locked : l.plot) = on;
            break;
        }
        if (on && l.name.compare(m_current, Qt::CaseInsensitive) == 0) {
            QMessageBox::information(this, windowTitle(), tr("The current layer cannot be frozen."));
            m_updating = true;
            item->setCheckState(Qt::Unchecked);
            m_updating = false;
            return;
        }
        l.frozen = on;
        break;
    }
    case Description: l.description = item->text(); break;
    default: break;
    }
}

void LayerDialog::onCellClicked(int row, int column)
{
    if (column != ColorCol || row < 0 || row >= int(m_rows.size()))
        return;
    const std::vector<int> rows = targetRows(row);
    m_pressSelection.clear();
    if (rows.size() > 1)
        selectRows(rows);
    Color c = m_rows[size_t(row)].layer.color;
    if (ColorDialog::choose(c, false, this)) {
        for (int t : rows)
            m_rows[size_t(t)].layer.color = c;
        rebuild();
    }
}

void LayerDialog::newLayer()
{
    QString name;
    for (int i = 1;; ++i) {
        name = QStringLiteral("Layer%1").arg(i);
        bool taken = false;
        for (const Row& r : m_rows)
            taken |= r.layer.name.compare(name, Qt::CaseInsensitive) == 0;
        if (!taken)
            break;
    }
    // O novo layer copia as propriedades do selecionado (como no AutoCAD).
    Layer l;
    const int selected = selectedRow();
    if (selected >= 0)
        l = m_rows[size_t(selected)].layer;
    l.name = name;
    l.on = true;
    l.frozen = false;
    l.locked = false;
    l.description.clear();
    m_rows.push_back({l, QString()});
    rebuild();
    const int row = int(m_rows.size()) - 1;
    m_table->selectRow(row);
    m_table->editItem(m_table->item(row, Name));
}

void LayerDialog::deleteLayer()
{
    // Apaga todas as selecionadas que podem ser apagadas; as outras ficam, com o motivo.
    const std::vector<int> rows = selectedRows();
    if (rows.empty())
        return;
    QStringList kept;
    std::vector<int> remove;
    for (int row : rows) {
        const Row& r = m_rows[size_t(row)];
        QString reason;
        if (r.layer.name == QLatin1String("0"))
            reason = tr("Layer 0 cannot be deleted.");
        else if (r.layer.name.compare(m_current, Qt::CaseInsensitive) == 0)
            reason = tr("The current layer cannot be deleted.");
        else if (!r.originalName.isEmpty() && m_doc->isLayerUsed(r.originalName))
            reason = tr("The layer has objects (or is used inside blocks).");
        if (reason.isEmpty())
            remove.push_back(row);
        else
            kept << QStringLiteral("%1: %2").arg(r.layer.name, reason);
    }
    for (auto it = remove.rbegin(); it != remove.rend(); ++it)
        m_rows.erase(m_rows.begin() + *it);
    m_table->clearSelection();
    rebuild();
    if (!kept.isEmpty())
        QMessageBox::information(this, windowTitle(), kept.join(QLatin1Char('\n')));
}

// Os layers do padrão (IM-...) que faltam: desenhos antigos, DXF de fora ou apagados sem querer.
void LayerDialog::addStandard()
{
    std::vector<Layer> layers;
    for (const Row& r : m_rows)
        layers.push_back(r.layer);
    const size_t before = layers.size();
    const int added = layerstd::addAll(layers);
    for (size_t i = before; i < layers.size(); ++i)
        m_rows.push_back({layers[i], QString()});
    rebuild();
    m_info->setText(added ? tr("%n standard layer(s) added.", nullptr, added) : tr("All the standard layers are already in this drawing."));
}

void LayerDialog::mergeLayer()
{
    const int row = selectedRow();
    if (row < 0)
        return;
    const QString from = m_rows[size_t(row)].originalName;
    if (from.isEmpty() || from == QLatin1String("0")) {
        QMessageBox::information(this, windowTitle(), tr("Choose a saved layer other than 0 to merge."));
        return;
    }
    if (!apply()) // as mudanças pendentes entram antes
        return;
    QStringList others;
    for (const Layer& l : m_doc->layers())
        if (l.name.compare(from, Qt::CaseInsensitive) != 0)
            others << l.name;
    bool ok = false;
    const QString to = QInputDialog::getItem(this, tr("Merge to Layer"),
                                             tr("Move the objects of \"%1\" to the layer:").arg(from), others, 0, false, &ok);
    if (!ok || to.isEmpty())
        return;
    if (QMessageBox::question(this, windowTitle(),
                              tr("You are about to merge layer \"%1\" into layer \"%2\". The layer \"%1\" will be deleted. Continue?").arg(from, to))
        != QMessageBox::Yes)
        return;
    m_doc->mergeLayers({from}, to, tr("Merge Layers"));
    load();
}

void LayerDialog::setCurrent()
{
    const int row = selectedRow();
    if (row < 0)
        return;
    const Layer& l = m_rows[size_t(row)].layer;
    if (l.frozen) {
        QMessageBox::information(this, windowTitle(), tr("A frozen layer cannot be made current."));
        return;
    }
    m_current = l.name;
    rebuild();
}

bool LayerDialog::apply()
{
    std::vector<Layer> layers;
    std::map<QString, QString> renames;
    for (const Row& r : m_rows) {
        layers.push_back(r.layer);
        if (!r.originalName.isEmpty() && r.originalName != r.layer.name)
            renames[r.originalName] = r.layer.name;
    }
    m_doc->setLayerFilters(m_filters, tr("Layer Filters"));
    if (layers == m_doc->layers() && m_current == m_doc->currentLayer())
        return true;
    if (!m_doc->setLayers(layers, m_current, renames, tr("Layer changes"))) {
        QMessageBox::warning(this, windowTitle(), tr("Could not apply: check the layer names."));
        return false;
    }
    return true;
}

namespace {

QStringList linetypeNames()
{
    QStringList names;
    for (const LinetypeDef& lt : linetypes())
        names << lt.name;
    return names;
}

} // namespace

void LayerDialog::exportSheet()
{
    QSettings settings;
    const QString dir = settings.value(QStringLiteral("layerSheetDir"), QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)).toString();
    const QString path = QFileDialog::getSaveFileName(this, tr("Download Excel sheet"), dir + QStringLiteral("/Layers.xlsx"),
                                                      tr("Excel spreadsheet (*.xlsx)"));
    if (path.isEmpty())
        return;
    settings.setValue(QStringLiteral("layerSheetDir"), QFileInfo(path).absolutePath());
    std::vector<Layer> layers;
    for (const Row& r : m_rows)
        layers.push_back(r.layer);
    QString error;
    if (!LayerSheet::write(path, layers, linetypeNames(), &error)) {
        QMessageBox::warning(this, tr("Download Excel sheet"), error);
        return;
    }
    m_info->setText(tr("Sheet saved: %1. Fill it in Excel and use \"Import Excel sheet\".").arg(QDir::toNativeSeparators(path)));
    QDesktopServices::openUrl(QUrl::fromLocalFile(path));
}

void LayerDialog::importSheet()
{
    QSettings settings;
    const QString dir = settings.value(QStringLiteral("layerSheetDir"), QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)).toString();
    const QString path = QFileDialog::getOpenFileName(this, tr("Import Excel sheet"), dir,
                                                      tr("Spreadsheets (*.xlsx *.csv)"));
    if (path.isEmpty())
        return;
    settings.setValue(QStringLiteral("layerSheetDir"), QFileInfo(path).absolutePath());
    QStringList warnings;
    QString error;
    const auto layers = LayerSheet::read(path, linetypeNames(), &warnings, &error);
    if (!layers) {
        QMessageBox::warning(this, tr("Import Excel sheet"), error);
        return;
    }
    int added = 0, updated = 0;
    for (const Layer& l : *layers) {
        auto it = std::find_if(m_rows.begin(), m_rows.end(),
                               [&](const Row& r) { return r.layer.name.compare(l.name, Qt::CaseInsensitive) == 0; });
        if (it != m_rows.end()) {
            const QString keepName = it->layer.name;
            it->layer = l;
            it->layer.name = keepName;
            ++updated;
        } else {
            m_rows.push_back({l, QString()});
            ++added;
        }
    }
    rebuild();
    QString text = tr("%1 new layer(s), %2 updated. Press OK or Apply to keep.").arg(added).arg(updated);
    m_info->setText(text);
    if (!warnings.isEmpty()) {
        QStringList shown = warnings.mid(0, 15);
        if (warnings.size() > 15)
            shown << tr("... and %1 more.").arg(warnings.size() - 15);
        QMessageBox::information(this, tr("Import Excel sheet"), text + QStringLiteral("\n\n") + shown.join(QLatin1Char('\n')));
    }
}
