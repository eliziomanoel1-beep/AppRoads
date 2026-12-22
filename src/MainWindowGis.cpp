#include "MainWindow.h"

#include "CommandLine.h"
#include "CoordSysDialogs.h"
#include "Document.h"
#include "DrawingView.h"
#include "Gis.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QProgressDialog>
#include <QSettings>
#include <QTableWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <memory>

// MAPIMPORT, MAPEXPORT e MAPIINSERT (como no AutoCAD Map): janelas e comandos. A leitura e a
// gravação dos formatos ficam em Gis*.cpp. Com hífen (-MAPIMPORT arquivo) roda sem janela.

namespace {

QString unquoted(QString s)
{
    s = s.trimmed();
    if (s.size() >= 2 && s.startsWith(QLatin1Char('"')) && s.endsWith(QLatin1Char('"')))
        s = s.mid(1, s.size() - 2);
    return s;
}

QDialogButtonBox* okCancelButtons(QDialog* dlg)
{
    auto* b = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, dlg);
    QObject::connect(b, &QDialogButtonBox::accepted, dlg, &QDialog::accept);
    QObject::connect(b, &QDialogButtonBox::rejected, dlg, &QDialog::reject);
    return b;
}

// Janela "aguarde" com Cancelar, para as conversões pelo QGIS.
class Waiting
{
public:
    Waiting(QWidget* parent, const QString& text) : m_dialog(text, QObject::tr("Cancel"), 0, 0, parent)
    {
        m_dialog.setWindowModality(Qt::WindowModal);
        m_dialog.setMinimumDuration(400);
    }
    gis::Tick tick()
    {
        return [this] {
            m_dialog.setValue(0);
            QApplication::processEvents();
            return !m_dialog.wasCanceled();
        };
    }

private:
    QProgressDialog m_dialog;
};

class WaitCursor
{
public:
    WaitCursor() { QApplication::setOverrideCursor(Qt::WaitCursor); }
    ~WaitCursor() { QApplication::restoreOverrideCursor(); }
};

std::optional<geo::CoordSystem> systemOf(const Document& doc)
{
    geo::CoordSystem cs;
    return geo::CoordSystem::fromKey(doc.coordSystem(), cs) ? std::optional(cs) : std::nullopt;
}

} // namespace

bool MainWindow::gisCommand(const QString& name, const QString& args)
{
    auto is = [&](std::initializer_list<const char*> names) {
        return std::any_of(names.begin(), names.end(), [&](const char* n) { return name == QLatin1String(n); });
    };
    if (is({"MAPIMPORT", "IMPORTARGIS", "SHPIN"}))
        mapImport(unquoted(args), true);
    else if (is({"-MAPIMPORT"}))
        mapImport(unquoted(args), false);
    else if (is({"MAPEXPORT", "EXPORTARGIS", "SHPOUT"}))
        mapExport(unquoted(args), true);
    else if (is({"-MAPEXPORT"}))
        mapExport(unquoted(args), false);
    else if (is({"MAPIINSERT", "INSERIRIMAGEMGEO"}))
        mapImageInsert(unquoted(args), true);
    else if (is({"-MAPIINSERT"}))
        mapImageInsert(unquoted(args), false);
    else
        return false;
    return true;
}

// GIS é sempre no Model. Falso se não dá para inserir agora (Editor de blocos).
bool MainWindow::gisModelReady(const QString& command)
{
    if (m_doc->inBlockEditor()) {
        m_commandLine->print(tr("%1 does not work inside the Block Editor.").arg(command));
        return false;
    }
    showDrawing();
    if (m_doc->currentSpace() != 0)
        m_doc->setCurrentSpace(0);
    return true;
}

// ---------------------------------------------------------------- MAPIMPORT

void MainWindow::mapImport(QString path, bool dialog)
{
    QSettings settings;
    if (path.isEmpty()) {
        path = QFileDialog::getOpenFileName(this, tr("Import Location"), settings.value(QStringLiteral("gis/importFolder")).toString(), gis::vectorFilter());
        m_commandLine->focusInput();
        if (path.isEmpty())
            return;
    }
    const QString file = QFileInfo(path).fileName();
    std::vector<gis::FeatureSet> sets;
    QString error;
    bool ok = false;
    {
        Waiting wait(this, tr("Reading %1...").arg(file));
        WaitCursor cursor;
        ok = gis::readVector(path, sets, &error, wait.tick());
    }
    if (ok && std::all_of(sets.begin(), sets.end(), [](const gis::FeatureSet& s) { return s.features.empty(); })) {
        ok = false;
        error = tr("the file has no points, lines or polygons");
    }
    if (!ok) {
        m_commandLine->print(tr("MAPIMPORT: could not import %1: %2.").arg(file, error));
        if (dialog)
            QMessageBox::warning(this, QStringLiteral("InfoModel 3D"), tr("Could not import %1:\n%2.").arg(file, error));
        return;
    }
    settings.setValue(QStringLiteral("gis/importFolder"), QFileInfo(path).absolutePath());
    if (!gisModelReady(QStringLiteral("MAPIMPORT")))
        return;

    const std::optional<geo::CoordSystem> drawing = systemOf(*m_doc);
    gis::Crs fileCrs;
    bool sameCrs = true;
    WorldPoint sample{0, 0};
    for (const gis::FeatureSet& s : sets) {
        if (s.features.empty())
            continue;
        if (!fileCrs.known() && s.crs.known()) {
            fileCrs = s.crs;
            const Box b = s.bounds();
            sample = {(b.minX + b.maxX) / 2, (b.minY + b.maxY) / 2};
        } else if (s.crs.known() && s.crs.name() != fileCrs.name()) {
            sameCrs = false;
        }
        if (fileCrs.label.isEmpty())
            fileCrs.label = s.crs.label;
    }
    std::vector<gis::ImportOptions> options(sets.size());
    for (size_t i = 0; i < sets.size(); ++i) {
        options[i].layer = sets[i].name;
        const bool flat = !sets[i].hasZ;
        options[i].elevationField = flat ? gis::guessElevationField(sets[i]) : -1;
    }
    bool assign = false; // usar em todas as camadas o sistema escolhido na janela
    geo::CoordSystem assigned = drawing.value_or(geo::CoordSystem());
    std::optional<geo::CoordSystem> target = drawing;
    if (!target && fileCrs.known())
        target = gis::drawingSystemFor(fileCrs, sample);
    bool onlyView = false;

    if (dialog) {
        QDialog dlg(this);
        dlg.setWindowTitle(tr("Import - %1").arg(file));
        auto* lay = new QVBoxLayout(&dlg);
        auto* table = new QTableWidget(int(sets.size()), 6, &dlg);
        table->setHorizontalHeaderLabels({tr("Input Layer"), tr("Objects"), tr("Drawing Layer"), tr("Elevation"), tr("Label with"), tr("Object Data")});
        table->verticalHeader()->hide();
        table->setSelectionMode(QAbstractItemView::NoSelection);
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        std::vector<QComboBox*> layerBoxes, elevationBoxes, labelBoxes;
        for (int r = 0; r < table->rowCount(); ++r) {
            const gis::FeatureSet& s = sets[size_t(r)];
            auto* item = new QTableWidgetItem(s.name);
            item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable);
            item->setCheckState(s.features.empty() ? Qt::Unchecked : Qt::Checked);
            table->setItem(r, 0, item);
            QStringList counts;
            if (const int n = s.count(gis::Geometry::Point))
                counts << tr("%n point(s)", nullptr, n);
            if (const int n = s.count(gis::Geometry::Line))
                counts << tr("%n line(s)", nullptr, n);
            if (const int n = s.count(gis::Geometry::Polygon))
                counts << tr("%n polygon(s)", nullptr, n);
            table->setItem(r, 1, new QTableWidgetItem(counts.join(QStringLiteral(", "))));
            // Layer: um nome (novo ou do desenho) ou os valores de um campo. O dado do item é o campo.
            auto* layer = new QComboBox;
            layer->setEditable(true);
            layer->setInsertPolicy(QComboBox::NoInsert);
            layer->addItem(s.name);
            for (size_t f = 0; f < s.fields.size(); ++f)
                layer->addItem(tr("Values of the field: %1").arg(s.fields[f].name), int(f));
            for (const Layer& l : m_doc->layers())
                if (l.name.compare(s.name, Qt::CaseInsensitive) != 0)
                    layer->addItem(l.name);
            table->setCellWidget(r, 2, layer);
            layerBoxes.push_back(layer);
            auto* elevation = new QComboBox;
            elevation->addItem(s.hasZ ? tr("From the file (Z)") : tr("None"), -1);
            auto* label = new QComboBox;
            label->addItem(tr("None"), -1);
            for (size_t f = 0; f < s.fields.size(); ++f) {
                elevation->addItem(s.fields[f].name, int(f));
                label->addItem(s.fields[f].name, int(f));
            }
            elevation->setCurrentIndex(std::max(0, elevation->findData(options[size_t(r)].elevationField)));
            table->setCellWidget(r, 3, elevation);
            table->setCellWidget(r, 4, label);
            elevationBoxes.push_back(elevation);
            labelBoxes.push_back(label);
            auto* data = new QTableWidgetItem(tr("%n field(s)", nullptr, int(s.fields.size())));
            data->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable);
            data->setCheckState(s.fields.empty() ? Qt::Unchecked : Qt::Checked);
            QStringList names;
            for (const gis::Field& f : s.fields)
                names << f.name;
            data->setToolTip(names.join(QStringLiteral(", ")));
            table->setItem(r, 5, data);
        }
        table->resizeColumnsToContents();
        table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
        table->setMinimumSize(860, std::min(320, 70 + 32 * int(sets.size())));
        lay->addWidget(table, 1);

        auto* coordinates = new QGroupBox(tr("Coordinate system"), &dlg);
        auto* cl = new QVBoxLayout(coordinates);
        auto* found = new QLabel(coordinates);
        found->setWordWrap(true);
        cl->addWidget(found);
        auto* override = new QCheckBox(tr("Set the coordinate system of the file"), coordinates);
        cl->addWidget(override);
        auto* editor = new CoordSystemEditor(true, coordinates);
        editor->setSystem(fileCrs.kind == gis::Crs::Kind::System ? fileCrs.cs : assigned);
        editor->setVisible(false);
        cl->addWidget(editor);
        auto* result = new QLabel(coordinates);
        result->setWordWrap(true);
        cl->addWidget(result);
        lay->addWidget(coordinates);
        if (!fileCrs.known())
            found->setText(fileCrs.label.isEmpty() ? tr("The file does not say its coordinate system (no .prj).")
                                                   : tr("Coordinate system of the file not recognized: %1.").arg(fileCrs.label));
        else
            found->setText(sameCrs ? tr("File: %1").arg(fileCrs.name()) : tr("File: each layer has its own coordinate system (%1...)").arg(fileCrs.name()));
        const Box firstBounds = [&] {
            for (const gis::FeatureSet& s : sets)
                if (!s.features.empty())
                    return s.bounds();
            return Box();
        }();
        auto update = [&] {
            editor->setVisible(override->isChecked());
            const gis::Crs from = override->isChecked() ? gis::Crs::of(editor->system()) : fileCrs;
            target = drawing;
            if (!target && from.known())
                target = gis::drawingSystemFor(from, override->isChecked() ? WorldPoint{(firstBounds.minX + firstBounds.maxX) / 2, (firstBounds.minY + firstBounds.maxY) / 2} : sample);
            if (!from.known())
                result->setText(tr("The coordinates come in as they are in the file, with no conversion."));
            else if (drawing)
                result->setText(from.kind == gis::Crs::Kind::System && from.cs == *drawing ? tr("Drawing: %1 (the same)").arg(drawing->name())
                                                                                        : tr("Drawing: %1. The coordinates will be converted.").arg(drawing->name()));
            else
                result->setText(tr("The drawing has no coordinate system yet: it will be set to %1.").arg(target->name()));
        };
        QObject::connect(override, &QCheckBox::toggled, &dlg, update);
        QObject::connect(editor, &CoordSystemEditor::changed, &dlg, update);
        update();

        auto* form = new QFormLayout;
        auto* height = new QDoubleSpinBox(&dlg);
        height->setLocale(QLocale::c());
        height->setRange(0.01, 10000);
        height->setDecimals(2);
        height->setValue(settings.value(QStringLiteral("gis/labelHeight"), 2.0).toDouble());
        form->addRow(tr("Label height:"), height);
        lay->addLayout(form);
        auto* fill = new QCheckBox(tr("Fill the polygons (solid hatch)"), &dlg);
        auto* view = new QCheckBox(tr("Import only what is inside the current view"), &dlg);
        view->setEnabled(drawing.has_value() || !m_doc->entities().empty());
        lay->addWidget(fill);
        lay->addWidget(view);
        lay->addWidget(okCancelButtons(&dlg));
        if (dlg.exec() != QDialog::Accepted) {
            m_commandLine->focusInput();
            return;
        }
        settings.setValue(QStringLiteral("gis/labelHeight"), height->value());
        assign = override->isChecked();
        assigned = editor->system();
        onlyView = view->isEnabled() && view->isChecked();
        for (size_t i = 0; i < sets.size(); ++i) {
            gis::ImportOptions& o = options[i];
            const int r = int(i);
            o.import = table->item(r, 0)->checkState() == Qt::Checked;
            const int pick = layerBoxes[i]->currentIndex();
            // Texto digitado por cima de um item: vale o texto.
            if (pick >= 0 && layerBoxes[i]->itemText(pick) == layerBoxes[i]->currentText() && layerBoxes[i]->itemData(pick).isValid())
                o.layerField = layerBoxes[i]->itemData(pick).toInt();
            else
                o.layer = layerBoxes[i]->currentText().trimmed();
            o.elevationField = elevationBoxes[i]->currentData().toInt();
            o.labelField = labelBoxes[i]->currentData().toInt();
            o.objectData = table->item(r, 5)->checkState() == Qt::Checked;
            o.fillPolygons = fill->isChecked();
            o.labelHeight = height->value();
        }
    }

    std::vector<EntityPtr> entities;
    QStringList layerNames;
    int features = 0, outside = 0, failed = 0, skipped = 0;
    bool unknown = false;
    {
        WaitCursor cursor;
        for (size_t i = 0; i < sets.size(); ++i) {
            if (!options[i].import)
                continue;
            if (assign)
                sets[i].crs = gis::Crs::of(assigned);
            if (sets[i].crs.known())
                options[i].target = target;
            else
                unknown |= !sets[i].features.empty();
            if (onlyView)
                options[i].window = m_view->visibleBox();
            gis::ImportResult r = gis::toEntities(sets[i], options[i]);
            entities.insert(entities.end(), std::make_move_iterator(r.entities.begin()), std::make_move_iterator(r.entities.end()));
            layerNames += r.layers;
            features += r.features;
            outside += r.outside;
            failed += r.failed;
            skipped += sets[i].skipped;
        }
        if (!entities.empty()) {
            // Layers novos, cada um com uma cor.
            static const int colors[] = {3, 4, 30, 6, 2, 140, 1, 5, 80, 200};
            std::vector<Layer> layers = m_doc->layers();
            const size_t before = layers.size();
            for (const QString& n : layerNames)
                if (std::none_of(layers.begin(), layers.end(), [&](const Layer& l) { return l.name.compare(n, Qt::CaseInsensitive) == 0; })) {
                    Layer l;
                    l.name = n;
                    l.color = Color::fromIndex(colors[(layers.size() - before) % std::size(colors)]);
                    layers.push_back(l);
                }
            const QString what = tr("Import GIS");
            m_doc->beginUndoGroup();
            if (!drawing && target)
                m_doc->setCoordSystem(target->key(), what);
            if (layers.size() != before)
                m_doc->setLayers(layers, m_doc->currentLayer(), {}, what);
            m_doc->addEntities(entities, what);
            m_doc->endUndoGroup();
        }
    }
    if (entities.empty()) {
        m_commandLine->print(tr("MAPIMPORT: nothing imported from %1.").arg(file) + (outside ? tr(" %n object(s) outside the current view.", nullptr, outside) : QString()));
        m_commandLine->focusInput();
        return;
    }
    if (!onlyView) {
        Box box;
        for (const EntityPtr& e : entities)
            box.add(e->bounds(1.0));
        if (box.maxX > box.minX || box.maxY > box.minY)
            m_view->zoomToBox(box);
        else
            m_view->zoomExtents();
    }
    QString text = tr("Imported from %1: %n feature(s).", nullptr, features).arg(file);
    if (target && !unknown)
        text += QLatin1Char(' ') + (drawing ? tr("Coordinates in %1.") : tr("Drawing coordinate system set to %1.")).arg(target->name());
    if (unknown)
        text += tr(" Coordinate system of the file unknown: coordinates not converted.");
    if (outside)
        text += tr(" %n object(s) outside the current view.", nullptr, outside);
    if (skipped + failed)
        text += tr(" %n object(s) could not be read.", nullptr, skipped + failed);
    m_commandLine->print(text);
    m_commandLine->focusInput();
}

// ---------------------------------------------------------------- MAPEXPORT

void MainWindow::mapExport(QString path, bool dialog)
{
    QSettings settings;
    static const QStringList known = {QStringLiteral("shp"), QStringLiteral("gpkg"), QStringLiteral("kml"), QStringLiteral("kmz"), QStringLiteral("geojson"), QStringLiteral("json")};
    if (path.isEmpty()) {
        const QString folder = m_filePath.isEmpty() ? settings.value(QStringLiteral("gis/exportFolder")).toString() : QFileInfo(m_filePath).absolutePath();
        QString selected = settings.value(QStringLiteral("gis/exportFilter")).toString();
        path = QFileDialog::getSaveFileName(this, tr("Export Location"), QDir(folder).filePath(QFileInfo(currentDocName()).completeBaseName()),
                                            gis::vectorExportFilter(), &selected);
        m_commandLine->focusInput();
        if (path.isEmpty())
            return;
        settings.setValue(QStringLiteral("gis/exportFilter"), selected);
        settings.setValue(QStringLiteral("gis/exportFolder"), QFileInfo(path).absolutePath());
        if (!known.contains(QFileInfo(path).suffix().toLower())) // "(*.shp)" -> ".shp"
            path += selected.section(QLatin1String("(*"), 1).section(QLatin1Char(')'), 0, 0).section(QLatin1Char(' '), 0, 0);
    }
    path = QFileInfo(path).absoluteFilePath();
    const QString ext = QFileInfo(path).suffix().toLower();
    if (!known.contains(ext)) {
        m_commandLine->print(tr("MAPEXPORT: use a .shp, .gpkg, .kml, .kmz or .geojson file."));
        return;
    }
    // KML/KMZ e GeoJSON são sempre em latitude e longitude WGS 84.
    const bool degrees = ext != QLatin1String("shp") && ext != QLatin1String("gpkg");
    std::optional<geo::CoordSystem> drawing = systemOf(*m_doc);
    if (!drawing && degrees && dialog) {
        m_commandLine->print(tr("%1 files use latitude and longitude. Choose the datum and the UTM zone of the drawing.").arg(ext.toUpper()));
        coordSystemDialog();
        drawing = systemOf(*m_doc);
    }
    if (!drawing && degrees) {
        m_commandLine->print(tr("MAPEXPORT: set the coordinate system of the drawing first (COORDSYS)."));
        return;
    }
    gis::ExportOptions o;
    o.source = drawing;
    o.target = degrees ? std::optional(gis::Crs::wgs84().cs) : drawing;
    o.selectionOnly = !m_doc->selection().empty();
    if (dialog) {
        QDialog dlg(this);
        dlg.setWindowTitle(tr("Export - %1").arg(QFileInfo(path).fileName()));
        auto* lay = new QVBoxLayout(&dlg);
        auto* form = new QFormLayout;
        auto* objects = new QComboBox(&dlg);
        objects->addItem(tr("All visible objects of the Model"));
        if (o.selectionOnly) {
            objects->addItem(tr("Selected objects (%1)").arg(m_doc->selection().size()));
            objects->setCurrentIndex(1);
        }
        form->addRow(tr("Objects:"), objects);
        auto* type = new QComboBox(&dlg);
        type->addItems({tr("All (points, lines and polygons)"), tr("Points (points, blocks, texts)"), tr("Lines"), tr("Polygons (closed polylines, circles, hatches)")});
        form->addRow(tr("Object type:"), type);
        auto* layers = new QComboBox(&dlg);
        layers->setEditable(true);
        layers->addItem(QStringLiteral("*"));
        for (const Layer& l : m_doc->layers())
            layers->addItem(l.name);
        layers->setToolTip(tr("Names with * and ?, separated by commas. * = all layers."));
        form->addRow(tr("Layers:"), layers);
        lay->addLayout(form);
        auto* data = new QCheckBox(tr("Object data and block attributes"), &dlg);
        data->setChecked(true);
        auto* properties = new QCheckBox(tr("Properties (layer, elevation, text, block name)"), &dlg);
        properties->setChecked(true);
        lay->addWidget(data);
        lay->addWidget(properties);
        if (ext == QLatin1String("shp")) {
            auto* note = new QLabel(tr("A Shapefile holds one type of object. With more than one type, one file is written for each: _point, _line and _polygon."), &dlg);
            note->setWordWrap(true);
            lay->addWidget(note);
        }
        CoordSystemEditor* editor = nullptr;
        QCheckBox* convert = nullptr;
        if (degrees) {
            lay->addWidget(new QLabel(tr("Coordinates: latitude and longitude, WGS 84 (the standard of the format)."), &dlg));
        } else if (drawing) {
            convert = new QCheckBox(tr("Convert to another coordinate system (drawing: %1)").arg(drawing->name()), &dlg);
            editor = new CoordSystemEditor(true, &dlg);
            editor->setSystem(*drawing);
            editor->setVisible(false);
            QObject::connect(convert, &QCheckBox::toggled, editor, &QWidget::setVisible);
            lay->addWidget(convert);
            lay->addWidget(editor);
        } else {
            auto* note = new QLabel(tr("The drawing has no coordinate system (COORDSYS): the file will not say its own."), &dlg);
            note->setWordWrap(true);
            lay->addWidget(note);
        }
        lay->addWidget(okCancelButtons(&dlg));
        if (dlg.exec() != QDialog::Accepted) {
            m_commandLine->focusInput();
            return;
        }
        o.selectionOnly = objects->currentIndex() == 1;
        const int t = type->currentIndex();
        o.points = t == 0 || t == 1;
        o.lines = t == 0 || t == 2;
        o.polygons = t == 0 || t == 3;
        o.layers = layers->currentText();
        o.objectData = data->isChecked();
        o.properties = properties->isChecked();
        if (convert && convert->isChecked())
            o.target = editor->system();
    }
    gis::FeatureSet set;
    QStringList files;
    QString error;
    bool ok = false;
    {
        WaitCursor cursor;
        set = gis::fromDrawing(*m_doc, o);
        set.name = QFileInfo(path).completeBaseName();
        if (set.features.empty())
            error = tr("no object matches these options");
        else
            ok = gis::writeVector(path, set, &files, &error);
    }
    if (!ok) {
        m_commandLine->print(tr("MAPEXPORT: could not export %1: %2.").arg(QFileInfo(path).fileName(), error));
        if (dialog)
            QMessageBox::warning(this, QStringLiteral("InfoModel 3D"), tr("Could not export %1:\n%2.").arg(QFileInfo(path).fileName(), error));
        return;
    }
    QStringList shown;
    for (const QString& f : files)
        shown << QDir::toNativeSeparators(f);
    m_commandLine->print(tr("Exported %1 point(s), %2 line(s) and %3 polygon(s) to %4.")
                             .arg(set.count(gis::Geometry::Point)).arg(set.count(gis::Geometry::Line)).arg(set.count(gis::Geometry::Polygon))
                             .arg(shown.join(QStringLiteral(", "))));
    m_commandLine->focusInput();
}

// ---------------------------------------------------------------- MAPIINSERT

void MainWindow::mapImageInsert(QString path, bool dialog)
{
    QSettings settings;
    QStringList files;
    if (path.isEmpty()) {
        files = QFileDialog::getOpenFileNames(this, tr("Insert Image"), settings.value(QStringLiteral("lastImageDir")).toString(), gis::rasterFilter());
        m_commandLine->focusInput();
    } else {
        files << QFileInfo(path).absoluteFilePath();
    }
    if (files.isEmpty())
        return;
    settings.setValue(QStringLiteral("lastImageDir"), QFileInfo(files.front()).absolutePath());
    struct Item
    {
        QString file; // o que o desenho guarda (o GeoTIFF, se foi convertida)
        gis::RasterInfo info;
    };
    std::vector<Item> items;
    QStringList problems;
    for (const QString& f : files) {
        const QString name = QFileInfo(f).fileName();
        QString use = f, error;
        if (gis::needsConversion(f)) {
            Waiting wait(this, tr("Converting %1 to GeoTIFF...").arg(name));
            use = gis::convertRaster(f, wait.tick(), &error);
            if (use.isEmpty()) {
                problems << name + QStringLiteral(": ") + error;
                continue;
            }
        }
        Item it{use, {}};
        if (!gis::readRasterInfo(use, it.info, &error))
            problems << name + QStringLiteral(": ") + error;
        else if (!it.info.georeferenced)
            problems << tr("%1: no georeference (GeoTIFF or world file). Use IMAGEATTACH to place it by hand.").arg(name);
        else
            items.push_back(std::move(it));
    }
    auto report = [&] {
        for (const QString& p : problems)
            m_commandLine->print(QStringLiteral("MAPIINSERT: ") + p);
        if (dialog && !problems.isEmpty())
            QMessageBox::warning(this, QStringLiteral("InfoModel 3D"), problems.join(QStringLiteral("\n\n")));
        m_commandLine->focusInput();
    };
    if (items.empty()) {
        report();
        return;
    }
    if (!gisModelReady(QStringLiteral("MAPIINSERT")))
        return;
    const std::optional<geo::CoordSystem> drawing = systemOf(*m_doc);
    std::optional<geo::CoordSystem> target = drawing;
    for (const Item& it : items)
        if (!target && it.info.crs.known())
            target = gis::drawingSystemFor(it.info.crs, it.info.topLeft + it.info.right * (it.info.size.width() / 2.0) + it.info.down * (it.info.size.height() / 2.0));
    QString layerName = m_doc->currentLayer();
    bool frame = false;
    if (dialog) {
        QDialog dlg(this);
        dlg.setWindowTitle(tr("Insert Georeferenced Image"));
        auto* lay = new QVBoxLayout(&dlg);
        auto* table = new QTableWidget(int(items.size()), 5, &dlg);
        table->setHorizontalHeaderLabels({tr("Image"), tr("Size in pixels"), tr("Pixel size"), tr("Georeference"), tr("Coordinate system")});
        table->verticalHeader()->hide();
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        for (int r = 0; r < table->rowCount(); ++r) {
            const Item& it = items[size_t(r)];
            const double px = std::hypot(it.info.right.x, it.info.right.y);
            const QStringList cells = {QFileInfo(it.file).fileName(), QStringLiteral("%1 x %2").arg(it.info.size.width()).arg(it.info.size.height()),
                                       QString::number(px, 'g', 6), it.info.source, it.info.crs.known() ? it.info.crs.name() : tr("not informed")};
            for (int c = 0; c < cells.size(); ++c)
                table->setItem(r, c, new QTableWidgetItem(cells[c]));
        }
        table->resizeColumnsToContents();
        table->horizontalHeader()->setStretchLastSection(true);
        table->setMinimumSize(760, std::min(300, 70 + 30 * int(items.size())));
        lay->addWidget(table, 1);
        auto* note = new QLabel(&dlg);
        note->setWordWrap(true);
        note->setText(!target ? tr("Neither the image nor the drawing has a coordinate system: the image goes to its own coordinates.")
                      : drawing ? tr("Drawing: %1. Images in another system are converted; the ones with no system go to their own coordinates.").arg(target->name())
                                : tr("The drawing has no coordinate system yet: it will be set to %1.").arg(target->name()));
        lay->addWidget(note);
        auto* form = new QFormLayout;
        auto* layer = new QComboBox(&dlg);
        layer->setEditable(true);
        for (const Layer& l : m_doc->layers())
            layer->addItem(l.name);
        layer->setCurrentText(layerName);
        form->addRow(tr("Layer:"), layer);
        lay->addLayout(form);
        auto* frameBox = new QCheckBox(tr("Show frame"), &dlg);
        lay->addWidget(frameBox);
        lay->addWidget(okCancelButtons(&dlg));
        if (dlg.exec() != QDialog::Accepted) {
            m_commandLine->focusInput();
            return;
        }
        if (isValidName(layer->currentText().trimmed()))
            layerName = layer->currentText().trimmed();
        frame = frameBox->isChecked();
    }
    std::vector<EntityPtr> entities;
    Box box;
    {
        WaitCursor cursor;
        for (const Item& it : items) {
            const QString name = QFileInfo(it.file).fileName();
            if (!ImageEntity::loadImage(it.file)) {
                QString error;
                const QString ext = QFileInfo(it.file).suffix().toLower();
                if (ext == QLatin1String("tif") || ext == QLatin1String("tiff"))
                    gis::readTiff(it.file, 64, nullptr, &error);
                problems << name + QStringLiteral(": ") + (error.isEmpty() ? tr("could not read the pixels of the image") : error);
                continue;
            }
            const gis::Placement p = gis::place(it.info, target);
            auto e = std::make_shared<ImageEntity>(it.file, p.origin, p.u, p.v);
            e->pixels = it.info.size;
            e->showFrame = frame;
            e->props.layer = layerName;
            box.add(e->bounds(1.0));
            const double pixel = std::hypot(p.u.x, p.u.y) / it.info.size.width();
            QString text = tr("%1 inserted at E %2, N %3 (%4).")
                               .arg(name, QString::number(p.origin.x, 'f', 3), QString::number(p.origin.y, 'f', 3),
                                    it.info.crs.known() ? it.info.crs.name() : tr("coordinate system not informed"));
            if (p.error > 2 * pixel) // a imagem não é deformada: só movida, girada e escalada
                text += tr(" Converted from another projection, with a deviation of up to %1 m.").arg(QString::number(p.error, 'f', 2));
            m_commandLine->print(text);
            entities.push_back(std::move(e));
        }
        if (!entities.empty()) {
            const QString what = tr("Insert Image");
            m_doc->beginUndoGroup();
            if (!drawing && target)
                m_doc->setCoordSystem(target->key(), what);
            if (!m_doc->layer(layerName)) {
                std::vector<Layer> layers = m_doc->layers();
                Layer l;
                l.name = layerName;
                layers.push_back(l);
                m_doc->setLayers(layers, m_doc->currentLayer(), {}, what);
            }
            m_doc->addEntities(entities, what);
            m_doc->endUndoGroup();
            m_view->zoomToBox(box);
        }
    }
    report();
}
