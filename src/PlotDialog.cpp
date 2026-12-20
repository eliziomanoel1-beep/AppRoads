#include "PlotDialog.h"
#include "Theme.h"

#include "AppOptions.h"

#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QSpinBox>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>

#include <cmath>

namespace {

const char* const kScales[] = {"1:1",    "1:2",    "1:5",    "1:10",    "1:20",    "1:25",   "1:50",
                               "1:100",  "1:200",  "1:250",  "1:500",   "1:750",   "1:1000", "1:1250",
                               "1:1500", "1:2000", "1:2500", "1:3000",  "1:4000",  "1:5000", "1:7500",
                               "1:10000", "1:20000", "1:25000", "1:50000", "1:100000"};

double parseScale(QString t)
{
    t = t.trimmed();
    t.replace(QLatin1Char(','), QLatin1Char('.'));
    if (t.contains(QLatin1Char(':'))) {
        const double a = t.section(QLatin1Char(':'), 0, 0).toDouble();
        const double b = t.section(QLatin1Char(':'), 1).toDouble();
        return a > 0.0 && b > 0.0 ? b / a : -1.0;
    }
    bool ok = false;
    const double v = t.toDouble(&ok);
    return ok && v > 0.0 ? v : -1.0;
}

QString scaleText(double den)
{
    return QStringLiteral("1:%1").arg(QLocale::c().toString(den, 'g', 10));
}

} // namespace

// ================================================================ PLOT / PAGESETUP

PlotDialog::PlotDialog(Document* doc, int space, const Box& displayBox, Mode mode, QWidget* parent)
    : QDialog(parent), m_doc(doc), m_space(space), m_display(displayBox), m_mode(mode)
{
    const LayoutDef* layout = space ? doc->layoutDef(space) : nullptr;
    const QString name = layout ? layout->name : tr("Model");
    setWindowTitle(mode == Plot ? tr("Plot - %1").arg(name) : tr("Page Setup - %1").arg(name));

    auto* left = new QVBoxLayout;

    // Impressora / PDF e papel.
    auto* printerBox = new QGroupBox(tr("Printer / plotter and paper"), this);
    auto* pf = new QFormLayout(printerBox);
    m_device = new QComboBox(this);
    m_device->addItem(tr("PDF file (InfoModel 3D PDF)"), QStringLiteral("PDF"));
    for (const QString& p : printerNames())
        m_device->addItem(p, p);
    pf->addRow(tr("Name:"), m_device);
    m_paper = new QComboBox(this);
    for (const PaperSize& p : paperSizes())
        m_paper->addItem(QStringLiteral("%1 (%2 x %3 mm)").arg(QLatin1String(p.name)).arg(p.width).arg(p.height),
                         QLatin1String(p.name));
    pf->addRow(tr("Paper:"), m_paper);
    m_orientation = new QComboBox(this);
    m_orientation->addItem(tr("Landscape"));
    m_orientation->addItem(tr("Portrait"));
    pf->addRow(tr("Orientation:"), m_orientation);
    left->addWidget(printerBox);

    // Área.
    auto* areaBox = new QGroupBox(tr("Plot area"), this);
    auto* af = new QHBoxLayout(areaBox);
    m_area = new QComboBox(this);
    if (space)
        m_area->addItem(tr("Layout"), int(PlotSettings::Area::Layout));
    m_area->addItem(tr("Extents"), int(PlotSettings::Area::Extents));
    m_area->addItem(tr("Display"), int(PlotSettings::Area::Display));
    m_area->addItem(tr("Window"), int(PlotSettings::Area::Window));
    m_windowButton = new QPushButton(tr("Window <"), this);
    m_windowButton->setToolTip(tr("Pick the two corners of the area in the drawing"));
    connect(m_windowButton, &QPushButton::clicked, this, [this] { done(PickWindow); });
    af->addWidget(m_area, 1);
    af->addWidget(m_windowButton);
    left->addWidget(areaBox);

    // Escala e deslocamento.
    auto* scaleBox = new QGroupBox(tr("Plot scale and offset"), this);
    auto* sf = new QFormLayout(scaleBox);
    m_fit = new QCheckBox(tr("Fit to paper"), this);
    sf->addRow(m_fit);
    m_scale = new QComboBox(this);
    m_scale->setEditable(true);
    for (const char* s : kScales)
        m_scale->addItem(QString::fromLatin1(s));
    sf->addRow(space ? tr("Scale (mm on paper : mm on sheet):") : tr("Scale (1 mm on paper = N/1000 m):"), m_scale);
    m_center = new QCheckBox(tr("Center the plot"), this);
    sf->addRow(m_center);
    auto* offsets = new QHBoxLayout;
    m_offsetX = new QDoubleSpinBox(this);
    m_offsetY = new QDoubleSpinBox(this);
    for (QDoubleSpinBox* b : {m_offsetX, m_offsetY}) {
        b->setRange(-2000, 2000);
        b->setDecimals(1);
        b->setSuffix(QStringLiteral(" mm"));
    }
    offsets->addWidget(new QLabel(QStringLiteral("X:"), this));
    offsets->addWidget(m_offsetX);
    offsets->addWidget(new QLabel(QStringLiteral("Y:"), this));
    offsets->addWidget(m_offsetY);
    sf->addRow(tr("Offset:"), offsets);
    left->addWidget(scaleBox);

    // Tabela de penas e espessuras.
    auto* penBox = new QGroupBox(tr("Plot style table (pen assignments)"), this);
    auto* pv = new QVBoxLayout(penBox);
    auto* penRow = new QHBoxLayout;
    m_penTable = new QComboBox(this);
    auto* edit = new QPushButton(tr("Edit..."), this);
    auto* import = new QPushButton(tr("Import..."), this);
    edit->setToolTip(tr("Change the color and lineweight of each pen and save it as a .ctb"));
    import->setToolTip(tr("Copy a .ctb file (for example the office standard) into InfoModel 3D"));
    penRow->addWidget(m_penTable, 1);
    penRow->addWidget(edit);
    penRow->addWidget(import);
    pv->addLayout(penRow);
    m_usePens = new QCheckBox(tr("Plot with plot styles"), this);
    m_lineweights = new QCheckBox(tr("Plot object lineweights"), this);
    pv->addWidget(m_usePens);
    pv->addWidget(m_lineweights);
    left->addWidget(penBox);
    connect(edit, &QPushButton::clicked, this, &PlotDialog::editPenTable);
    connect(import, &QPushButton::clicked, this, [this] {
        const QString path = QFileDialog::getOpenFileName(this, tr("Import plot style table"), QString(),
                                                          tr("Plot style tables (*.ctb)"));
        if (path.isEmpty())
            return;
        PenTable t;
        QString error;
        if (!readCtbFile(path, t, &error)) {
            QMessageBox::warning(this, tr("Import"), error);
            return;
        }
        const QString target = appPlotStylesFolder() + QLatin1Char('/') + QFileInfo(path).fileName();
        QDir().mkpath(appPlotStylesFolder());
        QFile::remove(target);
        if (!QFile::copy(path, target)) {
            QMessageBox::warning(this, tr("Import"), tr("Could not copy the file."));
            return;
        }
        penTables(true);
        refreshPenTables(QFileInfo(path).fileName());
    });

    if (mode == Plot) {
        m_apply = new QCheckBox(tr("Save these settings in the layout (page setup)"), this);
        m_apply->setChecked(true);
        left->addWidget(m_apply);
    }
    left->addStretch();

    // Prévia.
    auto* right = new QVBoxLayout;
    m_preview = new QLabel(this);
    m_preview->setMinimumSize(460, 340);
    m_preview->setAlignment(Qt::AlignCenter);
    Theme::setStyleSheet(m_preview, QStringLiteral("background: #1a2438;"));
    m_info = new QLabel(this);
    m_info->setWordWrap(true);
    right->addWidget(new QLabel(tr("Preview:"), this));
    right->addWidget(m_preview, 1);
    right->addWidget(m_info);

    auto* columns = new QHBoxLayout;
    columns->addLayout(left);
    columns->addLayout(right, 1);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Ok)->setText(mode == Plot ? tr("Plot...") : tr("OK"));
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto* root = new QVBoxLayout(this);
    root->addLayout(columns, 1);
    root->addWidget(buttons);

    m_timer = new QTimer(this);
    m_timer->setSingleShot(true);
    m_timer->setInterval(120);
    connect(m_timer, &QTimer::timeout, this, &PlotDialog::updatePreview);

    setSettings(doc->plotSettings(space));

    for (QComboBox* c : {m_device, m_paper, m_orientation, m_area, m_penTable})
        connect(c, &QComboBox::currentIndexChanged, this, &PlotDialog::schedulePreview);
    connect(m_scale, &QComboBox::currentTextChanged, this, &PlotDialog::schedulePreview);
    for (QCheckBox* c : {m_fit, m_center, m_usePens, m_lineweights})
        connect(c, &QCheckBox::toggled, this, &PlotDialog::schedulePreview);
    for (QDoubleSpinBox* b : {m_offsetX, m_offsetY})
        connect(b, &QDoubleSpinBox::valueChanged, this, &PlotDialog::schedulePreview);
    updatePreview();
}

void PlotDialog::refreshPenTables(const QString& select)
{
    const QSignalBlocker block(m_penTable);
    m_penTable->clear();
    for (const PenTable& t : penTables())
        m_penTable->addItem(t.name, t.name);
    int i = m_penTable->findData(select, Qt::UserRole, Qt::MatchFixedString);
    if (i < 0) {
        m_penTable->addItem(tr("%1 (not found)").arg(select), select);
        i = m_penTable->count() - 1;
    }
    m_penTable->setCurrentIndex(i);
    schedulePreview();
}

void PlotDialog::setSettings(const PlotSettings& s)
{
    m_base = s;
    const QSignalBlocker b1(m_device), b2(m_paper), b3(m_orientation), b4(m_area), b5(m_scale), b6(m_fit),
        b7(m_center), b8(m_offsetX), b9(m_offsetY), b10(m_usePens), b11(m_lineweights);
    // Página nova (sem impressora escolhida): a padrão de OPTIONS > Plot and Publish.
    int d = m_device->findData(s.device.isEmpty() ? appOptions().defaultDevice : s.device);
    m_device->setCurrentIndex(d < 0 ? 0 : d);
    const int p = m_paper->findData(s.paper);
    m_paper->setCurrentIndex(p < 0 ? m_paper->findData(QStringLiteral("A3")) : p);
    m_orientation->setCurrentIndex(s.paperWidth >= s.paperHeight ? 0 : 1);
    const int a = m_area->findData(int(s.area));
    m_area->setCurrentIndex(a < 0 ? 0 : a);
    m_scale->setEditText(scaleText(s.scaleDenominator));
    m_fit->setChecked(s.fit);
    m_center->setChecked(s.center);
    m_offsetX->setValue(s.offsetX);
    m_offsetY->setValue(s.offsetY);
    m_usePens->setChecked(s.usePenTable);
    m_lineweights->setChecked(s.lineweights);
    refreshPenTables(s.penTable);
    schedulePreview();
}

PlotSettings PlotDialog::settings() const
{
    PlotSettings s = m_base;
    s.device = m_device->currentData().toString();
    s.paper = m_paper->currentData().toString();
    for (const PaperSize& p : paperSizes())
        if (s.paper == QLatin1String(p.name)) {
            const bool landscape = m_orientation->currentIndex() == 0;
            s.paperWidth = landscape ? p.height : p.width;
            s.paperHeight = landscape ? p.width : p.height;
        }
    s.area = PlotSettings::Area(m_area->currentData().toInt());
    const double den = parseScale(m_scale->currentText());
    if (den > 0.0)
        s.scaleDenominator = den;
    s.fit = m_fit->isChecked();
    s.center = m_center->isChecked();
    s.offsetX = m_offsetX->value();
    s.offsetY = m_offsetY->value();
    s.penTable = m_penTable->currentData().toString();
    s.usePenTable = m_usePens->isChecked();
    s.lineweights = m_lineweights->isChecked();
    return s;
}

bool PlotDialog::applyToLayout() const
{
    return !m_apply || m_apply->isChecked();
}

void PlotDialog::schedulePreview()
{
    m_scale->setEnabled(!m_fit->isChecked());
    m_offsetX->setEnabled(!m_center->isChecked());
    m_offsetY->setEnabled(!m_center->isChecked());
    m_timer->start();
}

void PlotDialog::updatePreview()
{
    PlotSettings s = settings();
    // A prévia usa o papel escolhido aqui (o layout só muda ao confirmar).
    const Document& doc = *m_doc;
    PlotJob job;
    QString error;
    if (!preparePlot(doc, m_space, s, m_display, job, &error)) {
        m_preview->setPixmap(QPixmap());
        m_preview->setText(error);
        m_info->clear();
        return;
    }
    const int size = std::max(m_preview->width(), m_preview->height()) - 16;
    QImage img = plotPreview(doc, job, std::max(200, size));
    // Sombra simples: imagem centrada sobre fundo cinza.
    m_preview->setPixmap(QPixmap::fromImage(img).scaled(m_preview->size() - QSize(16, 16), Qt::KeepAspectRatio,
                                                        Qt::SmoothTransformation));
    const double den = (m_space ? 1.0 : 1000.0) / job.unitsToMm;
    m_info->setText(tr("Paper %1 x %2 mm. Scale used: %3.")
                        .arg(job.pageWidth)
                        .arg(job.pageHeight)
                        .arg(scaleText(std::round(den * 1000.0) / 1000.0)));
}

void PlotDialog::editPenTable()
{
    const PenTable* t = findPenTable(m_penTable->currentData().toString());
    PenTable copy = t ? *t : PenTable();
    if (!t)
        copy.name = QStringLiteral("InfoModel 3D.ctb");
    PenTableDialog dialog(copy, this);
    if (dialog.exec() == QDialog::Accepted && !dialog.savedName().isEmpty()) {
        penTables(true);
        refreshPenTables(dialog.savedName());
    }
}

// ================================================================ editor de penas

PenTableDialog::PenTableDialog(const PenTable& table, QWidget* parent) : QDialog(parent), m_table(table)
{
    setWindowTitle(tr("Plot Style Table Editor - %1").arg(table.name));
    resize(620, 640);
    auto* root = new QVBoxLayout(this);
    root->addWidget(new QLabel(tr("Each object color (ACI 1-255) is plotted with this pen. "
                                  "\"Object\" means: keep what the drawing has."),
                               this));
    auto* quick = new QHBoxLayout;
    auto* allBlack = new QPushButton(tr("All black"), this);
    auto* allObject = new QPushButton(tr("All object color"), this);
    quick->addWidget(allBlack);
    quick->addWidget(allObject);
    quick->addStretch();
    root->addLayout(quick);

    m_grid = new QTableWidget(255, 4, this);
    m_grid->setHorizontalHeaderLabels({tr("Object color"), tr("Plot color"), tr("Lineweight"), tr("Screening %")});
    m_grid->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    m_grid->verticalHeader()->setVisible(false);
    for (int row = 0; row < 255; ++row)
        fillRow(row);
    root->addWidget(m_grid, 1);

    connect(allBlack, &QPushButton::clicked, this, [this] {
        for (int i = 1; i < 256; ++i) {
            m_table.pens[size_t(i)].objectColor = false;
            m_table.pens[size_t(i)].color = Qt::black;
            fillRow(i - 1);
        }
    });
    connect(allObject, &QPushButton::clicked, this, [this] {
        for (int i = 1; i < 256; ++i) {
            m_table.pens[size_t(i)].objectColor = true;
            fillRow(i - 1);
        }
    });

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Save)->setText(tr("Save as..."));
    connect(buttons, &QDialogButtonBox::accepted, this, [this] {
        if (save())
            accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(buttons);
}

void PenTableDialog::fillRow(int row)
{
    const int aci = row + 1;
    PenStyle& pen = m_table.pens[size_t(aci)];
    auto* swatch = new QTableWidgetItem(tr("Color %1").arg(aci));
    swatch->setBackground(aciColor(aci));
    swatch->setForeground(qGray(aciColor(aci).rgb()) > 128 ? Qt::black : Qt::white);
    swatch->setFlags(Qt::ItemIsEnabled);
    m_grid->setItem(row, 0, swatch);

    auto* color = new QComboBox(m_grid);
    color->addItem(tr("Object"));
    color->addItem(tr("Black"));
    color->addItem(tr("Gray (grayscale)"));
    color->addItem(pen.objectColor ? tr("Other...") : pen.color.name());
    color->setCurrentIndex(pen.grayscale ? 2 : pen.objectColor ? 0 : pen.color == QColor(Qt::black) ? 1 : 3);
    connect(color, &QComboBox::activated, this, [this, aci, color](int i) {
        PenStyle& p = m_table.pens[size_t(aci)];
        p.grayscale = i == 2;
        p.objectColor = i == 0 || i == 2;
        if (i == 1)
            p.color = Qt::black;
        if (i == 3) {
            const QColor c = QColorDialog::getColor(p.objectColor ? Qt::black : p.color, this);
            if (c.isValid()) {
                p.color = c;
                p.objectColor = false;
            }
            color->setItemText(3, p.color.name());
        }
    });
    m_grid->setCellWidget(row, 1, color);

    auto* lw = new QComboBox(m_grid);
    lw->addItem(lineweightLabel(-1), -1.0);
    for (double w : ctbLineweights())
        lw->addItem(lineweightLabel(w), w);
    int current = 0;
    for (int i = 1; i < lw->count(); ++i)
        if (pen.lineweight >= 0.0 && std::abs(lw->itemData(i).toDouble() - pen.lineweight) < 1e-6)
            current = i;
    lw->setCurrentIndex(current);
    connect(lw, &QComboBox::currentIndexChanged, this,
            [this, aci, lw](int) { m_table.pens[size_t(aci)].lineweight = lw->currentData().toDouble(); });
    m_grid->setCellWidget(row, 2, lw);

    auto* screen = new QSpinBox(m_grid);
    screen->setRange(0, 100);
    screen->setValue(pen.screen);
    connect(screen, &QSpinBox::valueChanged, this, [this, aci](int v) { m_table.pens[size_t(aci)].screen = v; });
    m_grid->setCellWidget(row, 3, screen);
}

bool PenTableDialog::save()
{
    bool ok = false;
    QString name = QInputDialog::getText(this, tr("Save plot style table"), tr("Name (.ctb):"), QLineEdit::Normal,
                                         QFileInfo(m_table.name).completeBaseName(), &ok)
                       .trimmed();
    if (!ok || name.isEmpty())
        return false;
    if (!name.endsWith(QLatin1String(".ctb"), Qt::CaseInsensitive))
        name += QStringLiteral(".ctb");
    const QString path = appPlotStylesFolder() + QLatin1Char('/') + name;
    QString error;
    if (!writeCtbFile(path, m_table, &error)) {
        QMessageBox::warning(this, tr("Save"), error);
        return false;
    }
    m_saved = name;
    return true;
}

// ================================================================ PUBLISH

PublishDialog::PublishDialog(Document* doc, QWidget* parent) : QDialog(parent), m_doc(doc)
{
    setWindowTitle(tr("Publish - several sheets in one PDF"));
    resize(520, 420);
    auto* root = new QVBoxLayout(this);
    root->addWidget(new QLabel(tr("Tick the sheets to put in the PDF. Each one uses its own page setup "
                                  "(paper, scale and plot style table)."),
                               this));
    m_list = new QListWidget(this);
    auto addRow = [&](int space, const QString& name, bool checked) {
        const PlotSettings s = doc->plotSettings(space);
        auto* item = new QListWidgetItem(tr("%1  -  %2 (%3 x %4 mm), %5")
                                             .arg(name, s.paper)
                                             .arg(s.paperWidth)
                                             .arg(s.paperHeight)
                                             .arg(s.usePenTable ? s.penTable : tr("no plot styles")),
                                         m_list);
        item->setData(Qt::UserRole, space);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(checked ? Qt::Checked : Qt::Unchecked);
    };
    addRow(0, tr("Model"), false);
    for (const LayoutDef& l : doc->layouts())
        addRow(l.id, l.name, true);
    root->addWidget(m_list, 1);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Ok)->setText(tr("Publish..."));
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(buttons);
}

std::vector<int> PublishDialog::selectedSpaces() const
{
    std::vector<int> out;
    for (int i = 0; i < m_list->count(); ++i)
        if (m_list->item(i)->checkState() == Qt::Checked)
            out.push_back(m_list->item(i)->data(Qt::UserRole).toInt());
    return out;
}
