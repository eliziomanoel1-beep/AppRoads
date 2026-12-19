#include "TableStyleDialog.h"

#include "DimStyleDialog.h"
#include "Document.h"
#include "StyleManagerDialog.h"
#include "ToolManager.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QPainter>
#include <QPushButton>
#include <QSpinBox>
#include <QTabWidget>
#include <QVBoxLayout>

#include <cmath>

namespace {

void fillColors(QComboBox* box, const Color& current)
{
    box->addItem(QCoreApplication::translate("DimStyleDialog", "ByBlock"), -1);
    box->addItem(QCoreApplication::translate("DimStyleDialog", "ByLayer"), 0);
    for (int i = 1; i <= 9; ++i)
        box->addItem(Color::fromIndex(i).displayName(), i);
    const int want = current.isByBlock() ? -1 : current.isByLayer() ? 0 : current.index;
    if (box->findData(want) < 0)
        box->addItem(current.displayName(), want);
    box->setCurrentIndex(std::max(0, box->findData(want)));
}

void selectColor(QComboBox* box, const Color& c)
{
    const int want = c.isByBlock() ? -1 : c.isByLayer() ? 0 : c.index;
    if (box->findData(want) < 0)
        box->addItem(c.displayName(), want);
    box->setCurrentIndex(std::max(0, box->findData(want)));
}

Color colorOf(const QComboBox* box)
{
    const int v = box->currentData().toInt();
    return v == -1 ? Color::byBlock() : v == 0 ? Color::byLayer() : Color::fromIndex(v);
}

QDoubleSpinBox* spin(double value, double max = 100000.0)
{
    auto* s = new QDoubleSpinBox;
    s->setRange(0.0, max);
    s->setDecimals(4);
    s->setValue(value);
    return s;
}

QPixmap paintTable(const TableEntity& t, const QSize& size)
{
    QPixmap pix(size);
    pix.fill(Qt::white);
    const double w = t.width(), h = t.height();
    if (w <= 0 || h <= 0)
        return pix;
    const double margin = 12.0;
    const double k = std::min((size.width() - 2 * margin) / w, (size.height() - 2 * margin) / h);
    const double ox = (size.width() - w * k) / 2.0, oy = (size.height() - h * k) / 2.0;
    // position = canto de cima (ou de baixo com as linhas para cima).
    const double top = t.style.flowUp ? h : 0.0;
    const QTransform world(k, 0, 0, -k, ox - t.position.x * k, oy + (t.position.y + top) * k);
    QPainter p(&pix);
    p.setRenderHint(QPainter::Antialiasing);
    paintAnnotationParts(p, world, k, *t.parts());
    return pix;
}

TableEntity sampleTable(const TableStyle& style, const Document* doc, int cols, int dataRows, double colWidth, int rowLines)
{
    const TextStyle* ts = doc ? doc->textStyle(style.data.textStyle) : nullptr;
    auto t = ToolManager::buildTable(style, dataRows, cols, colWidth, rowLines, ts ? ts->font : QStringLiteral("Arial"));
    return *t;
}

void fillSample(TableEntity& t)
{
    const TableStyle& style = t.style;
    int r0 = 0;
    if (!style.suppressTitle)
        t.cell(r0++, 0).text = QCoreApplication::translate("TableStyleDialog", "Title");
    if (!style.suppressHeader) {
        for (int c = 0; c < t.cols(); ++c)
            t.cell(r0, c).text = QCoreApplication::translate("TableStyleDialog", "Header");
        ++r0;
    }
    for (int r = r0; r < t.rows(); ++r)
        for (int c = 0; c < t.cols(); ++c)
            t.cell(r, c).text = QCoreApplication::translate("TableStyleDialog", "Data");
}

} // namespace

QPixmap tableStylePreview(const TableStyle& style, const Document* doc, const QSize& size)
{
    TableEntity t = sampleTable(style, doc, 3, 5, std::max(style.header.textHeight, 1e-6) * 9.0 + 2 * style.hMargin, 1);
    fillSample(t);
    return paintTable(t, size);
}

TableStyleEditDialog::TableStyleEditDialog(const TableStyle& style, const Document* doc, QWidget* parent)
    : QDialog(parent), m_doc(doc), m_style(style)
{
    setWindowTitle(tr("Modify Table Style: %1").arg(style.name));
    auto* layout = new QHBoxLayout(this);
    auto* left = new QVBoxLayout;
    layout->addLayout(left, 1);

    auto* general = new QGroupBox(tr("General"));
    auto* gf = new QFormLayout(general);
    m_direction = new QComboBox;
    m_direction->addItems({tr("Down"), tr("Up")});
    m_direction->setCurrentIndex(style.flowUp ? 1 : 0);
    gf->addRow(tr("Table direction:"), m_direction);
    m_hMargin = spin(style.hMargin);
    m_vMargin = spin(style.vMargin);
    gf->addRow(tr("Horizontal margin:"), m_hMargin);
    gf->addRow(tr("Vertical margin:"), m_vMargin);
    left->addWidget(general);

    auto* cellBox = new QGroupBox(tr("Cell styles"));
    auto* cl = new QVBoxLayout(cellBox);
    m_cell = new QComboBox;
    m_cell->addItems({tr("Data"), tr("Header"), tr("Title")});
    cl->addWidget(m_cell);
    auto* tabs = new QTabWidget;
    cl->addWidget(tabs);

    auto* gTab = new QWidget;
    auto* gt = new QFormLayout(gTab);
    m_fill = new QCheckBox(tr("Fill"));
    m_fillColor = new QComboBox;
    fillColors(m_fillColor, Color::fromIndex(9));
    gt->addRow(m_fill, m_fillColor);
    m_alignment = new QComboBox;
    m_alignment->addItems(TableStyle::alignmentLabels());
    gt->addRow(tr("Alignment:"), m_alignment);
    tabs->addTab(gTab, tr("General"));

    auto* tTab = new QWidget;
    auto* tt = new QFormLayout(tTab);
    m_textStyle = new QComboBox;
    if (doc)
        for (const TextStyle& t : doc->textStyles())
            m_textStyle->addItem(t.name);
    tt->addRow(tr("Text style:"), m_textStyle);
    m_textHeight = spin(4.5);
    tt->addRow(tr("Text height:"), m_textHeight);
    m_textColor = new QComboBox;
    fillColors(m_textColor, Color::byBlock());
    tt->addRow(tr("Text color:"), m_textColor);
    tabs->addTab(tTab, tr("Text"));

    auto* bTab = new QWidget;
    auto* bt = new QFormLayout(bTab);
    m_borders = new QCheckBox(tr("Show borders"));
    bt->addRow(m_borders);
    m_borderLineweight = new QComboBox;
    m_borderLineweight->addItem(QCoreApplication::translate("DimStyleDialog", "ByBlock"), kLineweightByBlock);
    m_borderLineweight->addItem(QCoreApplication::translate("DimStyleDialog", "ByLayer"), kLineweightByLayer);
    for (int lw : standardLineweights())
        m_borderLineweight->addItem(QStringLiteral("%1 mm").arg(QLocale().toString(lw / 100.0, 'f', 2)), lw);
    bt->addRow(tr("Lineweight:"), m_borderLineweight);
    m_borderColor = new QComboBox;
    fillColors(m_borderColor, Color::byBlock());
    bt->addRow(tr("Color:"), m_borderColor);
    tabs->addTab(bTab, tr("Borders"));
    left->addWidget(cellBox);

    auto* right = new QVBoxLayout;
    m_preview = new QLabel;
    m_preview->setFixedSize(320, 240);
    m_preview->setFrameShape(QFrame::StyledPanel);
    right->addWidget(m_preview);
    right->addStretch();
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    right->addWidget(buttons);
    layout->addLayout(right);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    loadCell();
    connect(m_cell, &QComboBox::currentIndexChanged, this, [this](int i) {
        storeCell();
        m_cellIndex = i;
        loadCell();
    });
    auto changed = [this] {
        if (m_loading)
            return;
        storeCell();
        updatePreview();
    };
    for (QComboBox* c : {m_direction, m_fillColor, m_alignment, m_textStyle, m_textColor, m_borderLineweight, m_borderColor})
        connect(c, &QComboBox::currentIndexChanged, this, changed);
    for (QDoubleSpinBox* s : {m_hMargin, m_vMargin, m_textHeight})
        connect(s, &QDoubleSpinBox::valueChanged, this, changed);
    for (QCheckBox* c : {m_fill, m_borders})
        connect(c, &QCheckBox::toggled, this, changed);
    updatePreview();
}

TableCellStyle& TableStyleEditDialog::cellStyle(int index)
{
    return index == 2 ? m_style.title : index == 1 ? m_style.header : m_style.data;
}

void TableStyleEditDialog::loadCell()
{
    m_loading = true;
    const TableCellStyle& c = cellStyle(m_cellIndex);
    m_fill->setChecked(c.fill);
    selectColor(m_fillColor, c.fillColor);
    m_alignment->setCurrentIndex(std::clamp(c.alignment, 1, 9) - 1);
    if (m_textStyle->findText(c.textStyle) < 0)
        m_textStyle->addItem(c.textStyle);
    m_textStyle->setCurrentText(c.textStyle);
    m_textHeight->setValue(c.textHeight);
    selectColor(m_textColor, c.textColor);
    m_borders->setChecked(c.borders);
    m_borderLineweight->setCurrentIndex(std::max(0, m_borderLineweight->findData(c.borderLineweight)));
    selectColor(m_borderColor, c.borderColor);
    m_loading = false;
    updatePreview();
}

void TableStyleEditDialog::storeCell()
{
    TableCellStyle& c = cellStyle(m_cellIndex);
    c.fill = m_fill->isChecked();
    c.fillColor = colorOf(m_fillColor);
    c.alignment = m_alignment->currentIndex() + 1;
    c.textStyle = m_textStyle->currentText();
    if (m_textHeight->value() > 0)
        c.textHeight = m_textHeight->value();
    c.textColor = colorOf(m_textColor);
    c.borders = m_borders->isChecked();
    c.borderLineweight = m_borderLineweight->currentData().toInt();
    c.borderColor = colorOf(m_borderColor);
    m_style.flowUp = m_direction->currentIndex() == 1;
    m_style.hMargin = m_hMargin->value();
    m_style.vMargin = m_vMargin->value();
}

TableStyle TableStyleEditDialog::style() const
{
    auto* self = const_cast<TableStyleEditDialog*>(this);
    if (!m_loading)
        self->storeCell();
    return m_style;
}

void TableStyleEditDialog::updatePreview()
{
    m_fillColor->setEnabled(m_fill->isChecked());
    m_preview->setPixmap(tableStylePreview(m_style, m_doc, m_preview->size()));
}

void runTableStyleManager(Document* doc, QWidget* parent)
{
    auto styles = std::make_shared<std::vector<TableStyle>>(doc->tableStyles());
    auto original = std::make_shared<std::vector<QString>>();
    for (const TableStyle& s : *styles)
        original->push_back(s.name);
    StyleManagerDialog::Hooks h;
    h.currentFormat = QCoreApplication::translate("TableStyleDialog", "Current table style: <b>%1</b>");
    h.newTitle = QCoreApplication::translate("TableStyleDialog", "Create New Table Style");
    h.count = [styles] { return int(styles->size()); };
    h.name = [styles](int i) { return (*styles)[size_t(i)].name; };
    h.preview = [styles, doc](int i, const QSize& size) { return tableStylePreview((*styles)[size_t(i)], doc, size); };
    h.description = [styles](int i) {
        const TableStyle& s = (*styles)[size_t(i)];
        return QCoreApplication::translate("TableStyleDialog", "Text: data %1, header %2, title %3; margins %4")
            .arg(QLocale().toString(s.data.textHeight), QLocale().toString(s.header.textHeight), QLocale().toString(s.title.textHeight),
                 QLocale().toString(s.hMargin));
    };
    h.create = [styles, original, doc, parent](int base, const QString& name) {
        TableStyle copy = (*styles)[size_t(base)];
        copy.name = name;
        TableStyleEditDialog edit(copy, doc, parent);
        edit.setWindowTitle(QCoreApplication::translate("TableStyleDialog", "New Table Style: %1").arg(name));
        if (edit.exec() != QDialog::Accepted)
            return false;
        styles->push_back(edit.style());
        original->push_back(QString());
        return true;
    };
    h.modify = [styles, doc, parent](int i) {
        TableStyleEditDialog edit((*styles)[size_t(i)], doc, parent);
        if (edit.exec() != QDialog::Accepted)
            return false;
        (*styles)[size_t(i)] = edit.style();
        return true;
    };
    h.isUsed = [original, doc](int i) {
        const QString& o = (*original)[size_t(i)];
        return !o.isEmpty() && doc->isTableStyleUsed(o);
    };
    h.remove = [styles, original](int i) {
        styles->erase(styles->begin() + i);
        original->erase(original->begin() + i);
    };
    h.apply = [styles, doc](const QString& current) {
        if (*styles == doc->tableStyles() && current == doc->currentTableStyle())
            return true;
        return doc->setTableStyles(*styles, current, QCoreApplication::translate("TableStyleDialog", "Table Style"));
    };
    StyleManagerDialog dialog(QCoreApplication::translate("TableStyleDialog", "Table Style"), doc->currentTableStyle(), h, parent);
    dialog.exec();
}

InsertTableDialog::InsertTableDialog(Document* doc, int cols, int rows, double colWidth, int rowLines, QWidget* parent)
    : QDialog(parent), m_doc(doc)
{
    setWindowTitle(tr("Insert Table"));
    auto* layout = new QHBoxLayout(this);
    auto* left = new QVBoxLayout;
    layout->addLayout(left, 1);

    auto* styleBox = new QGroupBox(tr("Table style"));
    auto* sl = new QHBoxLayout(styleBox);
    m_style = new QComboBox;
    for (const TableStyle& s : doc->tableStyles())
        m_style->addItem(s.name);
    m_style->setCurrentText(doc->currentTableStyle());
    sl->addWidget(m_style, 1);
    auto* manage = new QPushButton(tr("Styles..."));
    sl->addWidget(manage);
    left->addWidget(styleBox);

    auto* colBox = new QGroupBox(tr("Column && row settings"));
    auto* cf = new QFormLayout(colBox);
    m_cols = new QSpinBox;
    m_cols->setRange(1, 999);
    m_cols->setValue(cols);
    cf->addRow(tr("Columns:"), m_cols);
    m_colWidth = spin(colWidth);
    m_colWidth->setMinimum(0.001);
    cf->addRow(tr("Column width:"), m_colWidth);
    m_rows = new QSpinBox;
    m_rows->setRange(1, 9999);
    m_rows->setValue(rows);
    cf->addRow(tr("Data rows:"), m_rows);
    m_rowLines = new QSpinBox;
    m_rowLines->setRange(1, 99);
    m_rowLines->setValue(rowLines);
    m_rowLines->setSuffix(tr(" line(s)"));
    cf->addRow(tr("Row height:"), m_rowLines);
    left->addWidget(colBox);
    left->addStretch();

    auto* right = new QVBoxLayout;
    m_preview = new QLabel;
    m_preview->setFixedSize(320, 220);
    m_preview->setFrameShape(QFrame::StyledPanel);
    right->addWidget(m_preview);
    right->addStretch();
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    right->addWidget(buttons);
    layout->addLayout(right);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(manage, &QPushButton::clicked, this, [this] {
        const QString keep = m_style->currentText();
        runTableStyleManager(m_doc, this);
        m_style->clear();
        for (const TableStyle& s : m_doc->tableStyles())
            m_style->addItem(s.name);
        m_style->setCurrentText(m_style->findText(keep) >= 0 ? keep : m_doc->currentTableStyle());
        updatePreview();
    });
    connect(m_style, &QComboBox::currentIndexChanged, this, &InsertTableDialog::updatePreview);
    connect(m_cols, &QSpinBox::valueChanged, this, &InsertTableDialog::updatePreview);
    connect(m_rows, &QSpinBox::valueChanged, this, &InsertTableDialog::updatePreview);
    connect(m_rowLines, &QSpinBox::valueChanged, this, &InsertTableDialog::updatePreview);
    connect(m_colWidth, &QDoubleSpinBox::valueChanged, this, &InsertTableDialog::updatePreview);
    updatePreview();
}

QString InsertTableDialog::styleName() const { return m_style->currentText(); }
int InsertTableDialog::columns() const { return m_cols->value(); }
int InsertTableDialog::dataRows() const { return m_rows->value(); }
double InsertTableDialog::columnWidth() const { return m_colWidth->value(); }
int InsertTableDialog::rowLines() const { return m_rowLines->value(); }

void InsertTableDialog::updatePreview()
{
    const TableStyle* s = m_doc->tableStyle(m_style->currentText());
    const TableStyle style = s ? *s : TableStyle();
    TableEntity t = sampleTable(style, m_doc, std::min(columns(), 12), std::min(dataRows(), 20), columnWidth(), rowLines());
    fillSample(t);
    m_preview->setPixmap(paintTable(t, m_preview->size()));
}
