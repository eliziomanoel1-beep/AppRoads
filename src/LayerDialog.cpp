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

#include <QComboBox>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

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
                                        tr("Color"), tr("Linetype"), tr("Lineweight"), tr("Description")});
    m_table->verticalHeader()->setVisible(false);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->setColumnWidth(Status, 55);
    m_table->setColumnWidth(Name, 200);
    for (int c : {On, Freeze, Lock, Plot})
        m_table->setColumnWidth(c, 55);
    m_table->setColumnWidth(ColorCol, 110);
    m_table->setColumnWidth(Linetype, 120);
    m_table->setColumnWidth(Lineweight, 110);
    layout->addWidget(m_table, 1);

    m_info = new QLabel(this);
    layout->addWidget(m_info);

    auto* box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel | QDialogButtonBox::Apply, this);
    layout->addWidget(box);

    connect(newButton, &QPushButton::clicked, this, &LayerDialog::newLayer);
    connect(deleteButton, &QPushButton::clicked, this, &LayerDialog::deleteLayer);
    connect(currentButton, &QPushButton::clicked, this, &LayerDialog::setCurrent);
    connect(m_table, &QTableWidget::cellChanged, this, &LayerDialog::onItemChanged);
    connect(m_table, &QTableWidget::cellClicked, this, &LayerDialog::onCellClicked);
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
    const int selected = selectedRow();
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
            m_rows[size_t(r)].layer.linetype = text;
        });
        m_table->setCellWidget(r, Linetype, linetype);

        auto* lineweight = new QComboBox(m_table);
        lineweight->addItem(lineweightName(kLineweightDefault), kLineweightDefault);
        for (int lw : standardLineweights())
            lineweight->addItem(lineweightName(lw), lw);
        lineweight->setCurrentIndex(std::max(0, lineweight->findData(l.lineweight)));
        connect(lineweight, &QComboBox::currentIndexChanged, this, [this, r, lineweight](int) {
            m_rows[size_t(r)].layer.lineweight = lineweight->currentData().toInt();
        });
        m_table->setCellWidget(r, Lineweight, lineweight);

        m_table->setItem(r, Description, new QTableWidgetItem(l.description));
    }
    if (selected >= 0 && selected < int(m_rows.size()))
        m_table->selectRow(selected);
    m_info->setText(tr("Current layer: %1     %n layer(s)", nullptr, int(m_rows.size())).arg(m_current));
    m_updating = false;
}

int LayerDialog::selectedRow() const
{
    const auto ranges = m_table->selectedRanges();
    return ranges.isEmpty() ? -1 : ranges.first().topRow();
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
    case On: l.on = item->checkState() == Qt::Checked; break;
    case Freeze:
        if (item->checkState() == Qt::Checked && l.name.compare(m_current, Qt::CaseInsensitive) == 0) {
            QMessageBox::information(this, windowTitle(), tr("The current layer cannot be frozen."));
            m_updating = true;
            item->setCheckState(Qt::Unchecked);
            m_updating = false;
            return;
        }
        l.frozen = item->checkState() == Qt::Checked;
        break;
    case Lock: l.locked = item->checkState() == Qt::Checked; break;
    case Plot: l.plot = item->checkState() == Qt::Checked; break;
    case Description: l.description = item->text(); break;
    default: break;
    }
}

void LayerDialog::onCellClicked(int row, int column)
{
    if (column != ColorCol || row < 0 || row >= int(m_rows.size()))
        return;
    Color c = m_rows[size_t(row)].layer.color;
    if (ColorDialog::choose(c, false, this)) {
        m_rows[size_t(row)].layer.color = c;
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
    const int row = selectedRow();
    if (row < 0)
        return;
    const Row& r = m_rows[size_t(row)];
    QString reason;
    if (r.layer.name == QLatin1String("0"))
        reason = tr("Layer 0 cannot be deleted.");
    else if (r.layer.name.compare(m_current, Qt::CaseInsensitive) == 0)
        reason = tr("The current layer cannot be deleted.");
    else if (!r.originalName.isEmpty() && m_doc->isLayerUsed(r.originalName))
        reason = tr("The layer has objects (or is used inside blocks).");
    if (!reason.isEmpty()) {
        QMessageBox::information(this, windowTitle(), reason);
        return;
    }
    m_rows.erase(m_rows.begin() + row);
    rebuild();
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
