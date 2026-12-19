#include "DimStyleDialog.h"

#include "Document.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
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
    for (int i = 1; i <= 7; ++i)
        box->addItem(Color::fromIndex(i).displayName(), i);
    int want = current.isByBlock() ? -1 : current.isByLayer() ? 0 : -100;
    if (want == -100) {
        want = current.toQColor() == aciColor(current.index) ? current.index : -1;
        if (box->findData(want) < 0)
            box->addItem(current.displayName(), want);
    }
    box->setCurrentIndex(std::max(0, box->findData(want)));
}

Color colorOf(const QComboBox* box)
{
    const int v = box->currentData().toInt();
    return v == -1 ? Color::byBlock() : v == 0 ? Color::byLayer() : Color::fromIndex(v);
}

QDoubleSpinBox* spin(double value, double max = 1000.0, int decimals = 4)
{
    auto* s = new QDoubleSpinBox;
    s->setRange(0.0, max);
    s->setDecimals(decimals);
    s->setValue(value);
    return s;
}

QColor paintColor(const Color& c)
{
    if (c.isByBlock() || c.isByLayer())
        return Qt::black;
    const QColor q = c.toQColor();
    return q.lightness() > 230 ? Qt::black : q;
}

} // namespace

QPixmap dimStylePreview(const DimStyle& style, const QString& fontFamily, const QSize& size)
{
    // Desenho de exemplo (como o do CAD): um perfil com cotas linear, alinhada, raio e angular.
    const double u = style.textHeight * std::max(style.overallScale, 1e-9) * 4.0;
    std::vector<std::shared_ptr<DimensionEntity>> dims;
    auto make = [&](DimensionEntity::Kind k) {
        auto d = std::make_shared<DimensionEntity>(k);
        d->style = style;
        d->fontFamily = fontFamily;
        dims.push_back(d);
        return d;
    };
    auto lin = make(DimensionEntity::Kind::Linear);
    lin->p1 = {0, 0};
    lin->p2 = {4 * u, 0};
    lin->linePoint = {2 * u, -1.2 * u};
    auto ver = make(DimensionEntity::Kind::Linear);
    ver->p1 = {4 * u, 0};
    ver->p2 = {4 * u, 2.5 * u};
    ver->rotation = kPi / 2;
    ver->linePoint = {5.2 * u, 1.2 * u};
    auto ali = make(DimensionEntity::Kind::Aligned);
    ali->p1 = {0, 0};
    ali->p2 = {2.5 * u, 2.5 * u};
    ali->linePoint = {0.6 * u, 2.1 * u};
    auto ang = make(DimensionEntity::Kind::Angular3Point);
    ang->p3 = {0, 0};
    ang->p1 = {4 * u, 0};
    ang->p2 = {2.5 * u, 2.5 * u};
    ang->linePoint = {1.6 * u, 0.6 * u};
    auto rad = make(DimensionEntity::Kind::Radius);
    rad->p1 = {2.6 * u, 1.0 * u};
    rad->p2 = {3.0 * u, 1.0 * u};
    rad->textPos = {3.5 * u, 1.6 * u};
    rad->textMoved = true;
    std::vector<Segment> geometry = {{{0, 0}, {4 * u, 0}}, {{4 * u, 0}, {4 * u, 2.5 * u}}, {{0, 0}, {2.5 * u, 2.5 * u}},
                                     {{2.5 * u, 2.5 * u}, {4 * u, 2.5 * u}}};
    for (int i = 0; i < 32; ++i) {
        const double a0 = 2 * kPi * i / 32, a1 = 2 * kPi * (i + 1) / 32;
        geometry.push_back({rad->p1 + WorldPoint{std::cos(a0), std::sin(a0)} * (0.4 * u),
                            rad->p1 + WorldPoint{std::cos(a1), std::sin(a1)} * (0.4 * u)});
    }

    Box box;
    for (const auto& d : dims) {
        const Box b = d->bounds(1.0 / u);
        box.add(b);
    }
    for (const Segment& s : geometry) {
        box.add(s.a);
        box.add(s.b);
    }
    QPixmap pix(size);
    pix.fill(Qt::white);
    if (!box.valid())
        return pix;
    const double margin = 10.0;
    const double k = std::min((size.width() - 2 * margin) / std::max(box.maxX - box.minX, 1e-9),
                              (size.height() - 2 * margin) / std::max(box.maxY - box.minY, 1e-9));
    const double ox = (size.width() - (box.maxX - box.minX) * k) / 2.0, oy = (size.height() - (box.maxY - box.minY) * k) / 2.0;
    const QTransform world(k, 0, 0, -k, ox - box.minX * k, size.height() - oy + box.minY * k);
    QPainter p(&pix);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(QColor(120, 120, 120), 1.2));
    for (const Segment& s : geometry)
        p.drawLine(world.map(QPointF(s.a.x, s.a.y)), world.map(QPointF(s.b.x, s.b.y)));
    for (const auto& d : dims)
        paintAnnotationParts(p, world, k, *d->parts());
    return pix;
}

void paintAnnotationParts(QPainter& p, const QTransform& world, double k, const std::vector<EntityPtr>& parts)
{
    {
        for (const EntityPtr& part : parts) {
            if (part->type() == EntityType::BlockReference) {
                paintAnnotationParts(p, world, k, static_cast<const BlockReference&>(*part).explode());
                continue;
            }
            const QColor color = paintColor(part->props.color);
            if (part->type() == EntityType::Hatch) {
                const auto& h = static_cast<const HatchEntity&>(*part);
                QPainterPath path;
                for (const auto& loop : h.loops) {
                    if (loop.empty())
                        continue;
                    path.moveTo(world.map(QPointF(loop[0].x, loop[0].y)));
                    for (size_t i = 1; i < loop.size(); ++i)
                        path.lineTo(world.map(QPointF(loop[i].x, loop[i].y)));
                    path.closeSubpath();
                }
                p.fillPath(path, color);
                continue;
            }
            if (part->type() == EntityType::Text) {
                std::vector<TextPlacement> texts;
                part->texts(texts);
                for (const TextPlacement& t : texts) {
                    p.save();
                    p.setTransform(QTransform(t.xAxis.x, t.xAxis.y, -t.yAxis.x, -t.yAxis.y, t.origin.x, t.origin.y) * world);
                    p.setFont(TextEntity::font(t.family, t.bold, t.italic));
                    p.setPen(color);
                    p.drawText(QPointF(0, 0), t.text);
                    p.restore();
                }
                continue;
            }
            std::vector<Segment> segs;
            part->segments(segs, k);
            p.setPen(QPen(color, part->props.lineweight >= 50 ? 2.0 : 1.0));
            for (const Segment& s : segs)
                p.drawLine(world.map(QPointF(s.a.x, s.a.y)), world.map(QPointF(s.b.x, s.b.y)));
        }
    }
}

// ---------------------------------------------------------------- editar

DimStyleEditDialog::DimStyleEditDialog(const DimStyle& style, const QStringList& textStyles, const Document* doc,
                                       QWidget* parent)
    : QDialog(parent), m_doc(doc), m_style(style)
{
    setWindowTitle(tr("Modify Dimension Style: %1").arg(style.name));
    auto* layout = new QHBoxLayout(this);
    auto* tabs = new QTabWidget;
    layout->addWidget(tabs, 1);

    // Linhas
    auto* lines = new QWidget;
    auto* lf = new QFormLayout(lines);
    m_dimColor = new QComboBox;
    fillColors(m_dimColor, style.dimLineColor);
    m_baseline = spin(style.baselineSpacing);
    m_extColor = new QComboBox;
    fillColors(m_extColor, style.extLineColor);
    m_extBeyond = spin(style.extBeyond);
    m_extOffset = spin(style.extOffset);
    m_supExt1 = new QCheckBox(tr("Ext line 1"));
    m_supExt1->setChecked(style.suppressExt1);
    m_supExt2 = new QCheckBox(tr("Ext line 2"));
    m_supExt2->setChecked(style.suppressExt2);
    auto* sup = new QHBoxLayout;
    sup->addWidget(m_supExt1);
    sup->addWidget(m_supExt2);
    lf->addRow(new QLabel(tr("<b>Dimension lines</b>")));
    lf->addRow(tr("Color:"), m_dimColor);
    lf->addRow(tr("Baseline spacing:"), m_baseline);
    lf->addRow(new QLabel(tr("<b>Extension lines</b>")));
    lf->addRow(tr("Color:"), m_extColor);
    lf->addRow(tr("Suppress:"), sup);
    lf->addRow(tr("Extend beyond dim lines:"), m_extBeyond);
    lf->addRow(tr("Offset from origin:"), m_extOffset);
    tabs->addTab(lines, tr("Lines"));

    // Símbolos e setas
    auto* sym = new QWidget;
    auto* sf = new QFormLayout(sym);
    m_arrow = new QComboBox;
    m_arrow->addItems(DimStyle::arrowLabels());
    m_arrow->setCurrentIndex(std::max<int>(0, int(DimStyle::arrowNames().indexOf(style.arrow.toUpper()))));
    m_arrowSize = spin(style.arrowSize);
    m_center = spin(style.centerMark);
    sf->addRow(tr("Arrowheads:"), m_arrow);
    sf->addRow(tr("Arrow size:"), m_arrowSize);
    sf->addRow(tr("Center mark size (0 = none):"), m_center);
    tabs->addTab(sym, tr("Symbols and Arrows"));

    // Texto
    auto* txt = new QWidget;
    auto* tf = new QFormLayout(txt);
    m_textStyle = new QComboBox;
    m_textStyle->addItems(textStyles);
    m_textStyle->setCurrentIndex(std::max<int>(0, int(textStyles.indexOf(style.textStyle))));
    m_textColor = new QComboBox;
    fillColors(m_textColor, style.textColor);
    m_textHeight = spin(style.textHeight);
    m_vertical = new QComboBox;
    m_vertical->addItems({tr("Centered"), tr("Above")});
    m_vertical->setCurrentIndex(style.textVertical ? 1 : 0);
    m_gap = spin(style.textGap);
    m_alignment = new QComboBox;
    m_alignment->addItems({tr("Aligned with dimension line"), tr("Horizontal")});
    m_alignment->setCurrentIndex(style.textHorizontal ? 1 : 0);
    tf->addRow(tr("Text style:"), m_textStyle);
    tf->addRow(tr("Text color:"), m_textColor);
    tf->addRow(tr("Text height:"), m_textHeight);
    tf->addRow(tr("Vertical placement:"), m_vertical);
    tf->addRow(tr("Offset from dim line:"), m_gap);
    tf->addRow(tr("Text alignment:"), m_alignment);
    tabs->addTab(txt, tr("Text"));

    // Ajuste
    auto* fit = new QWidget;
    auto* ff = new QFormLayout(fit);
    m_scale = spin(style.overallScale, 100000.0);
    ff->addRow(tr("Use overall scale of:"), m_scale);
    auto* fitHint = new QLabel(tr("Multiplies text height, arrow size, gaps and offsets. For a drawing in meters "
                                  "plotted at 1:1000, use 1 (sizes in mm on paper are then meters in the drawing)."));
    fitHint->setWordWrap(true);
    ff->addRow(fitHint);
    tabs->addTab(fit, tr("Fit"));

    // Unidades primárias
    auto* units = new QWidget;
    auto* uf = new QFormLayout(units);
    m_decimals = new QSpinBox;
    m_decimals->setRange(0, 8);
    m_decimals->setValue(style.decimals);
    m_separator = new QComboBox;
    m_separator->addItem(tr("',' (Comma)"), QStringLiteral(","));
    m_separator->addItem(tr("'.' (Period)"), QStringLiteral("."));
    m_separator->setCurrentIndex(style.decimalSeparator == QLatin1Char('.') ? 1 : 0);
    m_round = spin(style.roundOff);
    m_prefix = new QLineEdit(style.prefix);
    m_suffix = new QLineEdit(style.suffix);
    m_factor = spin(style.linearFactor, 100000.0, 6);
    m_leading = new QCheckBox(tr("Leading"));
    m_leading->setChecked(style.suppressLeadingZeros);
    m_trailing = new QCheckBox(tr("Trailing"));
    m_trailing->setChecked(style.suppressTrailingZeros);
    auto* zeros = new QHBoxLayout;
    zeros->addWidget(m_leading);
    zeros->addWidget(m_trailing);
    m_angFormat = new QComboBox;
    m_angFormat->addItems({tr("Decimal Degrees"), tr("Degrees Minutes Seconds")});
    m_angFormat->setCurrentIndex(style.angularFormat == 1 ? 1 : 0);
    m_angDecimals = new QSpinBox;
    m_angDecimals->setRange(0, 8);
    m_angDecimals->setValue(style.angularDecimals);
    uf->addRow(new QLabel(tr("<b>Linear dimensions</b>")));
    uf->addRow(tr("Precision (decimals):"), m_decimals);
    uf->addRow(tr("Decimal separator:"), m_separator);
    uf->addRow(tr("Round off:"), m_round);
    uf->addRow(tr("Prefix:"), m_prefix);
    uf->addRow(tr("Suffix:"), m_suffix);
    uf->addRow(tr("Scale factor:"), m_factor);
    uf->addRow(tr("Zero suppression:"), zeros);
    uf->addRow(new QLabel(tr("<b>Angular dimensions</b>")));
    uf->addRow(tr("Units format:"), m_angFormat);
    uf->addRow(tr("Precision:"), m_angDecimals);
    tabs->addTab(units, tr("Primary Units"));

    auto* right = new QVBoxLayout;
    m_preview = new QLabel;
    m_preview->setFixedSize(300, 240);
    m_preview->setFrameShape(QFrame::StyledPanel);
    right->addWidget(m_preview);
    right->addStretch();
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    right->addWidget(buttons);
    layout->addLayout(right);

    for (QComboBox* c : {m_dimColor, m_extColor, m_arrow, m_textStyle, m_textColor, m_vertical, m_alignment, m_separator, m_angFormat})
        connect(c, &QComboBox::currentIndexChanged, this, &DimStyleEditDialog::updatePreview);
    for (QDoubleSpinBox* s : {m_extBeyond, m_extOffset, m_baseline, m_arrowSize, m_center, m_textHeight, m_gap, m_scale, m_round, m_factor})
        connect(s, &QDoubleSpinBox::valueChanged, this, &DimStyleEditDialog::updatePreview);
    for (QSpinBox* s : {m_decimals, m_angDecimals})
        connect(s, &QSpinBox::valueChanged, this, &DimStyleEditDialog::updatePreview);
    for (QCheckBox* c : {m_supExt1, m_supExt2, m_leading, m_trailing})
        connect(c, &QCheckBox::toggled, this, &DimStyleEditDialog::updatePreview);
    for (QLineEdit* e : {m_prefix, m_suffix})
        connect(e, &QLineEdit::textChanged, this, &DimStyleEditDialog::updatePreview);
    updatePreview();
}

DimStyle DimStyleEditDialog::style() const
{
    DimStyle s = m_style;
    s.dimLineColor = colorOf(m_dimColor);
    s.extLineColor = colorOf(m_extColor);
    s.extBeyond = m_extBeyond->value();
    s.extOffset = m_extOffset->value();
    s.baselineSpacing = m_baseline->value();
    s.suppressExt1 = m_supExt1->isChecked();
    s.suppressExt2 = m_supExt2->isChecked();
    s.arrow = DimStyle::arrowNames().value(m_arrow->currentIndex());
    s.arrowSize = m_arrowSize->value();
    s.centerMark = m_center->value();
    s.textStyle = m_textStyle->currentText();
    s.textColor = colorOf(m_textColor);
    s.textHeight = std::max(1e-6, m_textHeight->value());
    s.textVertical = m_vertical->currentIndex();
    s.textGap = m_gap->value();
    s.textHorizontal = m_alignment->currentIndex() == 1;
    s.overallScale = std::max(1e-9, m_scale->value());
    s.decimals = m_decimals->value();
    s.decimalSeparator = m_separator->currentData().toString().at(0);
    s.roundOff = m_round->value();
    s.prefix = m_prefix->text();
    s.suffix = m_suffix->text();
    s.linearFactor = m_factor->value() > 0 ? m_factor->value() : 1.0;
    s.suppressLeadingZeros = m_leading->isChecked();
    s.suppressTrailingZeros = m_trailing->isChecked();
    s.angularFormat = m_angFormat->currentIndex();
    s.angularDecimals = m_angDecimals->value();
    return s;
}

void DimStyleEditDialog::updatePreview()
{
    const DimStyle s = style();
    const TextStyle* t = m_doc ? m_doc->textStyle(s.textStyle) : nullptr;
    m_preview->setPixmap(dimStylePreview(s, t ? t->font : QStringLiteral("Arial"), m_preview->size()));
}

// ---------------------------------------------------------------- gerenciador

DimStyleDialog::DimStyleDialog(Document* doc, QWidget* parent) : QDialog(parent), m_doc(doc)
{
    setWindowTitle(tr("Dimension Style Manager"));
    m_styles = doc->dimStyles();
    for (const DimStyle& s : m_styles)
        m_original.push_back(s.name);
    m_current = doc->currentDimStyle();

    auto* layout = new QVBoxLayout(this);
    m_currentLabel = new QLabel;
    layout->addWidget(m_currentLabel);
    auto* columns = new QHBoxLayout;
    auto* left = new QVBoxLayout;
    left->addWidget(new QLabel(tr("Styles:")));
    m_list = new QListWidget;
    m_list->setMinimumWidth(170);
    left->addWidget(m_list);
    columns->addLayout(left);
    auto* mid = new QVBoxLayout;
    m_preview = new QLabel;
    m_preview->setFixedSize(320, 250);
    m_preview->setFrameShape(QFrame::StyledPanel);
    mid->addWidget(m_preview);
    m_description = new QLabel;
    m_description->setWordWrap(true);
    mid->addWidget(m_description);
    mid->addStretch();
    columns->addLayout(mid);
    auto* buttons = new QVBoxLayout;
    auto* setCurrent = new QPushButton(tr("Set Current"));
    auto* newButton = new QPushButton(tr("New..."));
    auto* modify = new QPushButton(tr("Modify..."));
    auto* del = new QPushButton(tr("Delete"));
    for (QPushButton* b : {setCurrent, newButton, modify, del})
        buttons->addWidget(b);
    buttons->addStretch();
    columns->addLayout(buttons);
    layout->addLayout(columns);
    auto* box = new QDialogButtonBox(QDialogButtonBox::Close);
    box->button(QDialogButtonBox::Close)->setText(tr("Close"));
    layout->addWidget(box);

    connect(m_list, &QListWidget::currentRowChanged, this, &DimStyleDialog::showSelected);
    connect(m_list, &QListWidget::itemDoubleClicked, this, &DimStyleDialog::modifyStyle);
    connect(setCurrent, &QPushButton::clicked, this, [this] {
        if (row() >= 0) {
            m_current = m_styles[size_t(row())].name;
            rebuildList();
        }
    });
    connect(newButton, &QPushButton::clicked, this, &DimStyleDialog::newStyle);
    connect(modify, &QPushButton::clicked, this, &DimStyleDialog::modifyStyle);
    connect(del, &QPushButton::clicked, this, &DimStyleDialog::deleteStyle);
    connect(box, &QDialogButtonBox::rejected, this, [this] {
        if (apply())
            accept();
    });
    rebuildList();
}

int DimStyleDialog::row() const
{
    return m_list->currentRow();
}

void DimStyleDialog::rebuildList()
{
    const QString keep = row() >= 0 && row() < int(m_styles.size()) ? m_styles[size_t(row())].name : m_current;
    QSignalBlocker block(m_list);
    m_list->clear();
    int select = 0;
    for (size_t i = 0; i < m_styles.size(); ++i) {
        const QString name = m_styles[i].name;
        auto* item = new QListWidgetItem(name.compare(m_current, Qt::CaseInsensitive) == 0 ? QStringLiteral("► ") + name : name);
        m_list->addItem(item);
        if (name.compare(keep, Qt::CaseInsensitive) == 0)
            select = int(i);
    }
    m_list->setCurrentRow(select);
    m_currentLabel->setText(tr("Current dimension style: <b>%1</b>").arg(m_current.toHtmlEscaped()));
    showSelected();
}

void DimStyleDialog::showSelected()
{
    if (row() < 0 || row() >= int(m_styles.size()))
        return;
    const DimStyle& s = m_styles[size_t(row())];
    const TextStyle* t = m_doc->textStyle(s.textStyle);
    m_preview->setPixmap(dimStylePreview(s, t ? t->font : QStringLiteral("Arial"), m_preview->size()));
    m_description->setText(tr("Text %1, arrows %2, overall scale %3, %4 decimals")
                               .arg(QLocale().toString(s.textHeight), QLocale().toString(s.arrowSize),
                                    QLocale().toString(s.overallScale))
                               .arg(s.decimals));
}

void DimStyleDialog::newStyle()
{
    bool ok = false;
    const QString base = row() >= 0 ? m_styles[size_t(row())].name : m_current;
    const QString name = QInputDialog::getText(this, tr("Create New Dimension Style"),
                                               tr("New style name (starts with a copy of %1):").arg(base), QLineEdit::Normal,
                                               tr("Copy of %1").arg(base), &ok).trimmed();
    if (!ok || name.isEmpty())
        return;
    for (const DimStyle& s : m_styles)
        if (s.name.compare(name, Qt::CaseInsensitive) == 0) {
            QMessageBox::warning(this, windowTitle(), tr("A dimension style named %1 already exists.").arg(name));
            return;
        }
    DimStyle copy = row() >= 0 ? m_styles[size_t(row())] : DimStyle();
    copy.name = name;
    QStringList textStyles;
    for (const TextStyle& t : m_doc->textStyles())
        textStyles << t.name;
    DimStyleEditDialog edit(copy, textStyles, m_doc, this);
    edit.setWindowTitle(tr("New Dimension Style: %1").arg(name));
    if (edit.exec() != QDialog::Accepted)
        return;
    m_styles.push_back(edit.style());
    m_original.push_back(QString());
    m_list->setCurrentRow(-1);
    m_current = m_current; // o atual não muda
    rebuildList();
    m_list->setCurrentRow(int(m_styles.size()) - 1);
}

void DimStyleDialog::modifyStyle()
{
    if (row() < 0)
        return;
    QStringList textStyles;
    for (const TextStyle& t : m_doc->textStyles())
        textStyles << t.name;
    DimStyleEditDialog edit(m_styles[size_t(row())], textStyles, m_doc, this);
    if (edit.exec() != QDialog::Accepted)
        return;
    m_styles[size_t(row())] = edit.style();
    showSelected();
}

void DimStyleDialog::deleteStyle()
{
    if (row() < 0)
        return;
    const DimStyle& s = m_styles[size_t(row())];
    const QString original = m_original[size_t(row())];
    if (s.name.compare(m_current, Qt::CaseInsensitive) == 0 || m_styles.size() <= 1) {
        QMessageBox::information(this, windowTitle(), tr("The current style cannot be deleted."));
        return;
    }
    if (!original.isEmpty() && m_doc->isDimStyleUsed(original)) {
        QMessageBox::information(this, windowTitle(), tr("The style %1 is in use and cannot be deleted.").arg(s.name));
        return;
    }
    m_styles.erase(m_styles.begin() + row());
    m_original.erase(m_original.begin() + row());
    rebuildList();
}

bool DimStyleDialog::apply()
{
    if (m_styles == m_doc->dimStyles() && m_current == m_doc->currentDimStyle())
        return true;
    if (!m_doc->setDimStyles(m_styles, m_current, {}, tr("Dimension Style"))) {
        QMessageBox::warning(this, windowTitle(), tr("Invalid style names."));
        return false;
    }
    return true;
}
