#include "XrefDialogs.h"

#include "Document.h"
#include "Dxf.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QPainter>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QRadioButton>
#include <QSettings>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <cmath>
#include <map>
#include <set>

// ---------------------------------------------------------------- XATTACH

// O desenho está em coordenadas reais (UTM...)? Olha $EXTMIN/$EXTMAX no cabeçalho do DXF.
static bool inRealCoordinates(const QString& file)
{
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly))
        return false;
    const QByteArray head = f.read(200000);
    const QList<QByteArray> lines = head.split('\n');
    for (int i = 0; i + 4 < lines.size(); ++i) {
        const QByteArray key = lines[i].trimmed();
        if (key == "ENDSEC")
            break;
        if (key != "$EXTMIN" && key != "$EXTMAX")
            continue;
        bool okx = false, oky = false;
        const double x = lines[i + 2].trimmed().toDouble(&okx);
        const double y = lines[i + 4].trimmed().toDouble(&oky);
        if (okx && oky && std::abs(x) < 1e20 && std::abs(y) < 1e20 && (std::abs(x) > 100000.0 || std::abs(y) > 100000.0))
            return true;
    }
    return false;
}

XattachDialog::XattachDialog(Document* doc, const QString& file, const QString& hostDir, QWidget* parent)
    : QDialog(parent), m_doc(doc), m_hostDir(hostDir)
{
    // Mesma arrumação da janela Attach External Reference do AutoCAD.
    setWindowTitle(tr("Attach External Reference"));
    QSettings settings;
    auto* layout = new QVBoxLayout(this);
    auto* nameRow = new QHBoxLayout;
    nameRow->addWidget(new QLabel(tr("Name:")));
    m_name = new QComboBox;
    m_name->setEditable(true);
    for (const auto& [key, def] : doc->blocks())
        if (def->isXref())
            m_name->addItem(def->name);
    m_name->setEditText(QFileInfo(file).completeBaseName());
    m_name->setMinimumWidth(260);
    nameRow->addWidget(m_name, 1);
    auto* browseButton = new QPushButton(tr("Browse..."));
    nameRow->addWidget(browseButton);
    layout->addLayout(nameRow);
    m_file = new QLineEdit(QDir::toNativeSeparators(file)); // caminho (fica em Show Details)

    auto spin = [](double min, double max, double value, int dec) {
        auto* s = new QDoubleSpinBox;
        s->setRange(min, max);
        s->setDecimals(dec);
        s->setValue(value);
        return s;
    };
    auto* grid = new QGridLayout;
    // Coluna 1: Preview, Reference Type, Locate using Geographic Data
    auto* previewBox = new QGroupBox(tr("Preview"));
    auto* pl = new QVBoxLayout(previewBox);
    m_preview = new QLabel;
    m_preview->setFixedSize(200, 150);
    m_preview->setAlignment(Qt::AlignCenter);
    m_preview->setStyleSheet(QStringLiteral("background:#808080;"));
    pl->addWidget(m_preview);
    grid->addWidget(previewBox, 0, 0, 2, 1);
    auto* typeBox = new QGroupBox(tr("Reference Type"));
    auto* typeLayout = new QHBoxLayout(typeBox);
    m_attach = new QRadioButton(tr("Attachment"));
    m_overlay = new QRadioButton(tr("Overlay"));
    m_attach->setToolTip(tr("Also shows when this drawing is referenced by another one"));
    m_overlay->setToolTip(tr("Does not show when this drawing is referenced by another one"));
    m_attach->setChecked(true);
    typeLayout->addWidget(m_attach);
    typeLayout->addWidget(m_overlay);
    grid->addWidget(typeBox, 2, 0);
    m_geo = new QCheckBox(tr("Locate using Geographic Data"));
    m_geo->setToolTip(tr("Both drawings have a coordinate system: place the reference by its coordinates (insertion 0,0, scale 1, rotation 0)"));
    grid->addWidget(m_geo, 3, 0);

    // Coluna 2: Scale e Insertion point
    auto* scBox = new QGroupBox(tr("Scale"));
    auto* scl = new QFormLayout(scBox);
    m_scaleOnScreen = new QCheckBox(tr("Specify On-screen"));
    m_scaleOnScreen->setChecked(settings.value(QStringLiteral("xattachScaleOnScreen"), false).toBool());
    scl->addRow(m_scaleOnScreen);
    m_scale = spin(1e-6, 1e6, 1.0, 4);
    m_scaleY = spin(1e-6, 1e6, 1.0, 4);
    m_scaleZ = spin(1e-6, 1e6, 1.0, 4);
    scl->addRow(tr("X:"), m_scale);
    scl->addRow(tr("Y:"), m_scaleY);
    scl->addRow(tr("Z:"), m_scaleZ);
    m_uniform = new QCheckBox(tr("Uniform Scale"));
    m_uniform->setChecked(true);
    scl->addRow(m_uniform);
    grid->addWidget(scBox, 0, 1);
    auto* insBox = new QGroupBox(tr("Insertion point"));
    auto* insLayout = new QFormLayout(insBox);
    // Como no AutoCAD, lembra a última escolha.
    m_onScreen = new QCheckBox(tr("Specify On-screen"));
    m_onScreen->setChecked(settings.value(QStringLiteral("xattachOnScreen"), true).toBool());
    insLayout->addRow(m_onScreen);
    m_x = spin(-1e9, 1e9, 0, 3);
    m_y = spin(-1e9, 1e9, 0, 3);
    m_z = spin(-1e9, 1e9, 0, 3);
    insLayout->addRow(tr("X:"), m_x);
    insLayout->addRow(tr("Y:"), m_y);
    insLayout->addRow(tr("Z:"), m_z);
    grid->addWidget(insBox, 1, 1, 3, 1);

    // Coluna 3: Path type, Rotation, Block Unit
    auto* pathBox = new QGroupBox(tr("Path type"));
    auto* pathLayout = new QVBoxLayout(pathBox);
    m_pathType = new QComboBox;
    m_pathType->addItems({tr("Full path"), tr("Relative path"), tr("No path")});
    m_pathType->setCurrentIndex(hostDir.isEmpty() ? 0 : 1);
    if (hostDir.isEmpty())
        m_pathType->setToolTip(tr("Save the drawing first to use a relative path"));
    pathLayout->addWidget(m_pathType);
    grid->addWidget(pathBox, 0, 2);
    auto* rotBox = new QGroupBox(tr("Rotation"));
    auto* rl = new QFormLayout(rotBox);
    m_rotOnScreen = new QCheckBox(tr("Specify On-screen"));
    m_rotOnScreen->setChecked(settings.value(QStringLiteral("xattachRotOnScreen"), false).toBool());
    rl->addRow(m_rotOnScreen);
    m_rotation = spin(-360, 360, 0.0, 4);
    rl->addRow(tr("Angle:"), m_rotation);
    grid->addWidget(rotBox, 1, 2);
    auto* unitBox = new QGroupBox(tr("Block Unit"));
    auto* ul = new QFormLayout(unitBox);
    m_unit = new QLabel(tr("Meters"));
    m_factor = new QLabel(QStringLiteral("1.000"));
    ul->addRow(tr("Unit:"), m_unit);
    ul->addRow(tr("Factor:"), m_factor);
    grid->addWidget(unitBox, 2, 2, 2, 1);
    layout->addLayout(grid);

    // Show Details: onde o arquivo foi achado e o caminho que fica gravado.
    m_details = new QWidget;
    auto* dl = new QFormLayout(m_details);
    dl->setContentsMargins(0, 0, 0, 0);
    dl->addRow(tr("Path:"), m_file);
    m_found = new QLabel;
    m_found->setWordWrap(true);
    m_found->setTextInteractionFlags(Qt::TextSelectableByMouse);
    dl->addRow(tr("Found in:"), m_found);
    m_saved = new QLabel;
    m_saved->setWordWrap(true);
    dl->addRow(tr("Saved path:"), m_saved);
    m_coordHint = new QLabel;
    m_coordHint->setWordWrap(true);
    m_coordHint->setVisible(false);
    layout->addWidget(m_coordHint);
    m_details->setVisible(false);
    layout->addWidget(m_details);

    auto update = [this] {
        m_x->setEnabled(!m_onScreen->isChecked());
        m_y->setEnabled(!m_onScreen->isChecked());
        m_z->setEnabled(!m_onScreen->isChecked());
        const bool sc = !m_scaleOnScreen->isChecked();
        m_scale->setEnabled(sc);
        m_scaleY->setEnabled(sc && !m_uniform->isChecked());
        m_scaleZ->setEnabled(sc && !m_uniform->isChecked());
        m_uniform->setEnabled(sc);
        m_rotation->setEnabled(!m_rotOnScreen->isChecked());
        if (m_uniform->isChecked()) {
            m_scaleY->setValue(m_scale->value());
            m_scaleZ->setValue(m_scale->value());
        }
        const QString f = QDir::fromNativeSeparators(m_file->text().trimmed());
        const bool exists = QFileInfo::exists(f);
        m_found->setText(exists ? QDir::toNativeSeparators(QFileInfo(f).absoluteFilePath()) : tr("(file not found)"));
        m_saved->setText(exists ? QDir::toNativeSeparators(xref::storedPath(f, m_hostDir, xref::PathType(m_pathType->currentIndex())))
                                : QString());
    };
    // Arquivo em coordenadas reais (UTM): inserir em 0,0 mantém cada ponto no lugar certo.
    // Clicando na tela, o desenho todo é deslocado pelo ponto clicado e vai parar longe da vista.
    auto checkCoordinates = [this] {
        const bool real = inRealCoordinates(QDir::fromNativeSeparators(m_file->text().trimmed()));
        m_coordHint->setVisible(real);
        m_coordHint->setText(tr("This drawing is in real coordinates (UTM). Insertion point 0,0, scale 1 and rotation 0 "
                                "keep it in the right place."));
        m_geo->setChecked(real);
    };
    auto geo = [this](bool on) {
        // Locate using Geographic Data: posição pelas coordenadas, nada na tela.
        for (QCheckBox* c : {m_onScreen, m_scaleOnScreen, m_rotOnScreen}) {
            if (on)
                c->setChecked(false);
            c->setEnabled(!on);
        }
        if (on) {
            m_x->setValue(0.0);
            m_y->setValue(0.0);
            m_z->setValue(0.0);
            m_scale->setValue(1.0);
            m_rotation->setValue(0.0);
        }
    };
    for (QCheckBox* c : {m_onScreen, m_scaleOnScreen, m_rotOnScreen, m_uniform})
        connect(c, &QCheckBox::toggled, this, update);
    connect(m_scale, &QDoubleSpinBox::valueChanged, this, update);
    connect(m_pathType, &QComboBox::currentIndexChanged, this, update);
    connect(m_geo, &QCheckBox::toggled, this, geo);
    connect(m_file, &QLineEdit::textChanged, this, update);
    connect(m_file, &QLineEdit::textChanged, this, checkCoordinates);
    connect(m_file, &QLineEdit::textChanged, this, &XattachDialog::loadPreview);
    connect(browseButton, &QPushButton::clicked, this, &XattachDialog::browse);
    update();
    checkCoordinates();
    loadPreview();

    auto* bottom = new QHBoxLayout;
    m_detailsButton = new QPushButton(tr("Show Details"));
    connect(m_detailsButton, &QPushButton::clicked, this, [this] {
        const bool show = !m_details->isVisible();
        m_details->setVisible(show);
        m_detailsButton->setText(show ? tr("Hide Details") : tr("Show Details"));
        adjustSize();
    });
    bottom->addWidget(m_detailsButton);
    bottom->addStretch();
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(buttons, &QDialogButtonBox::accepted, this, [this] {
        const QString f = QDir::fromNativeSeparators(m_file->text().trimmed());
        if (!QFileInfo::exists(f)) {
            QMessageBox::warning(this, windowTitle(), tr("File not found."));
            return;
        }
        const QString name = m_name->currentText().trimmed();
        if (!isValidName(name)) {
            QMessageBox::warning(this, windowTitle(), tr("Invalid name."));
            return;
        }
        if (const BlockDefPtr existing = m_doc->block(name); existing && !existing->isXref()) {
            QMessageBox::warning(this, windowTitle(), tr("A block named %1 already exists in the drawing.").arg(name));
            return;
        }
        accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    bottom->addWidget(buttons);
    layout->addLayout(bottom);
}

void XattachDialog::loadPreview()
{
    // Miniatura do desenho (como o Preview do AutoCAD): linhas do Model, nas cores dos layers.
    const QString f = QDir::fromNativeSeparators(m_file->text().trimmed());
    QPixmap pix(m_preview->size());
    pix.fill(QColor(128, 128, 128));
    DxfDrawing d;
    if (!QFileInfo::exists(f) || !readDxfFile(f, d, nullptr)) {
        m_preview->setPixmap(pix);
        return;
    }
    Box box;
    for (const EntityPtr& e : d.entities)
        if (e->space == 0)
            box.add(e->bounds(1.0));
    if (!box.valid() || box.maxX - box.minX <= 0.0 || box.maxY - box.minY <= 0.0) {
        m_preview->setPixmap(pix);
        return;
    }
    QPainter p(&pix);
    p.fillRect(pix.rect(), QColor(33, 40, 48));
    const double w = box.maxX - box.minX, h = box.maxY - box.minY;
    const double k = std::min((pix.width() - 8) / w, (pix.height() - 8) / h);
    const double ox = (pix.width() - w * k) / 2.0, oy = (pix.height() - h * k) / 2.0;
    std::map<QString, QColor> colors;
    for (const Layer& l : d.tables.layers)
        colors[l.name.toUpper()] = l.on && !l.frozen ? l.color.toQColor() : QColor();
    std::vector<Segment> segs;
    for (const EntityPtr& e : d.entities) {
        if (e->space != 0)
            continue;
        QColor c = colors[e->props.layer.toUpper()];
        if (!c.isValid())
            continue;
        if (!e->props.color.isByLayer() && !e->props.color.isByBlock())
            c = e->props.color.toQColor();
        p.setPen(QPen(c, 0));
        segs.clear();
        e->segments(segs, k);
        for (const Segment& s : segs)
            p.drawLine(QPointF(ox + (s.a.x - box.minX) * k, pix.height() - oy - (s.a.y - box.minY) * k),
                       QPointF(ox + (s.b.x - box.minX) * k, pix.height() - oy - (s.b.y - box.minY) * k));
    }
    p.end();
    m_preview->setPixmap(pix);
}

void XattachDialog::browse()
{
    const QString f = QFileDialog::getOpenFileName(this, tr("Select Reference File"), QFileInfo(m_file->text()).absolutePath(),
                                                   tr("Drawings (*.dxf)"));
    if (f.isEmpty())
        return;
    m_file->setText(QDir::toNativeSeparators(f));
    m_name->setEditText(QFileInfo(f).completeBaseName());
}

XattachDialog::Settings XattachDialog::settings() const
{
    Settings s;
    s.file = QDir::fromNativeSeparators(m_file->text().trimmed());
    s.name = m_name->currentText().trimmed();
    s.overlay = m_overlay->isChecked();
    s.pathType = xref::PathType(m_pathType->currentIndex());
    if (m_hostDir.isEmpty() && s.pathType == xref::PathType::Relative)
        s.pathType = xref::PathType::Full;
    s.onScreen = m_onScreen->isChecked();
    s.scaleOnScreen = m_scaleOnScreen->isChecked();
    s.rotationOnScreen = m_rotOnScreen->isChecked();
    QSettings settings;
    if (!m_geo->isChecked()) { // a escolha "geográfica" é do arquivo, não fica lembrada
        settings.setValue(QStringLiteral("xattachOnScreen"), s.onScreen);
        settings.setValue(QStringLiteral("xattachScaleOnScreen"), s.scaleOnScreen);
        settings.setValue(QStringLiteral("xattachRotOnScreen"), s.rotationOnScreen);
    }
    s.point = {m_x->value(), m_y->value()};
    s.scale = m_scale->value();
    s.scaleY = m_uniform->isChecked() ? s.scale : m_scaleY->value();
    s.rotationDeg = m_rotation->value();
    return s;
}

// ---------------------------------------------------------------- gerenciador

XrefManager::XrefManager(Document* doc, const QString& hostDir, Actions actions, QWidget* parent)
    : QDialog(parent), m_doc(doc), m_hostDir(hostDir), m_actions(std::move(actions))
{
    setWindowTitle(tr("External References"));
    resize(820, 440);
    auto* layout = new QVBoxLayout(this);
    auto* bar = new QHBoxLayout;
    auto button = [&](const QString& text, const QString& tip) {
        auto* b = new QPushButton(text);
        b->setToolTip(tip);
        bar->addWidget(b);
        return b;
    };
    QPushButton* attachDxf = button(tr("Attach DXF..."), tr("Attach a drawing as an external reference (XATTACH)"));
    QPushButton* attachImg = button(tr("Attach Image..."), tr("Attach an image (IMAGEATTACH)"));
    bar->addSpacing(16);
    QPushButton* reload = button(tr("Reload"), tr("Read the file again"));
    QPushButton* detach = button(tr("Detach"), tr("Remove the reference and its insertions"));
    QPushButton* bindButton = button(tr("Bind..."), tr("Make the reference part of this drawing (a normal block)"));
    QPushButton* path = button(tr("Change Path..."), tr("Point the reference to another file"));
    QPushButton* open = button(tr("Open"), tr("Open the referenced drawing"));
    bar->addStretch();
    layout->addLayout(bar);

    m_list = new QTreeWidget;
    m_list->setRootIsDecorated(false);
    m_list->setHeaderLabels({tr("Reference Name"), tr("Status"), tr("Size"), tr("Type"), tr("Date"), tr("Saved Path")});
    m_list->header()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_list->header()->setStretchLastSection(true);
    layout->addWidget(m_list, 1);
    m_details = new QLabel;
    m_details->setWordWrap(true);
    m_details->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(m_details);
    auto* close = new QDialogButtonBox(QDialogButtonBox::Close);
    connect(close, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(close);

    auto updateButtons = [=, this] {
        const Row* r = current();
        reload->setEnabled(r);
        detach->setEnabled(r);
        path->setEnabled(r);
        bindButton->setEnabled(r && !r->image);
        open->setEnabled(r && !r->image);
        QString text;
        if (r) {
            QString found;
            if (r->image) {
                found = QFileInfo::exists(r->name) ? r->name : QString();
            } else if (const BlockDefPtr def = m_doc->block(r->name)) {
                found = xref::resolvePath(def->xrefPath, m_hostDir);
            }
            text = tr("Found at: %1").arg(found.isEmpty() ? tr("(not found)") : QDir::toNativeSeparators(found));
        }
        m_details->setText(text);
    };
    connect(m_list, &QTreeWidget::currentItemChanged, this, updateButtons);
    connect(attachDxf, &QPushButton::clicked, this, [this] {
        if (m_actions.attachDrawing) {
            accept();
            m_actions.attachDrawing();
        }
    });
    connect(attachImg, &QPushButton::clicked, this, [this] {
        if (m_actions.attachImage) {
            accept();
            m_actions.attachImage();
        }
    });
    connect(reload, &QPushButton::clicked, this, &XrefManager::reloadSelected);
    connect(detach, &QPushButton::clicked, this, &XrefManager::detach);
    connect(bindButton, &QPushButton::clicked, this, &XrefManager::bind);
    connect(path, &QPushButton::clicked, this, &XrefManager::changePath);
    connect(open, &QPushButton::clicked, this, [this] {
        const Row* r = current();
        if (!r || r->image || !m_actions.open)
            return;
        if (const BlockDefPtr def = m_doc->block(r->name)) {
            const QString f = xref::resolvePath(def->xrefPath, m_hostDir);
            if (!f.isEmpty()) {
                accept();
                m_actions.open(f);
            }
        }
    });
    refresh();
    updateButtons();
}

const XrefManager::Row* XrefManager::current() const
{
    const QTreeWidgetItem* item = m_list->currentItem();
    if (!item)
        return nullptr;
    const int i = item->data(0, Qt::UserRole).toInt();
    return i >= 0 && i < int(m_rows.size()) ? &m_rows[size_t(i)] : nullptr;
}

void XrefManager::refresh()
{
    const QString selected = current() ? current()->name : QString();
    m_list->clear();
    m_rows.clear();
    auto sizeText = [](const QString& file) {
        if (file.isEmpty())
            return QString();
        const qint64 bytes = QFileInfo(file).size();
        return bytes >= 1024 * 1024 ? QStringLiteral("%1 MB").arg(QLocale().toString(bytes / 1048576.0, 'f', 1))
                                    : QStringLiteral("%1 KB").arg((bytes + 1023) / 1024);
    };
    auto dateText = [](const QString& file) {
        return file.isEmpty() ? QString() : QFileInfo(file).lastModified().toString(QStringLiteral("dd/MM/yyyy HH:mm"));
    };
    auto addRow = [&](const Row& row, const QStringList& cols) {
        auto* item = new QTreeWidgetItem(cols);
        item->setData(0, Qt::UserRole, int(m_rows.size()));
        m_rows.push_back(row);
        m_list->addTopLevelItem(item);
        if (row.name == selected)
            m_list->setCurrentItem(item);
    };
    for (const auto& [key, def] : m_doc->blocks()) {
        if (!def->isXref())
            continue;
        const QString found = xref::resolvePath(def->xrefPath, m_hostDir);
        const QString status = def->xrefLoaded ? tr("Loaded") : found.isEmpty() ? tr("Not Found") : tr("Unloaded");
        addRow({false, def->name}, {def->name, status, sizeText(found), def->xrefOverlay ? tr("Overlay") : tr("Attach"),
                                    dateText(found), def->xrefPath});
    }
    std::map<QString, int> images;
    for (const auto& [id, e] : m_doc->entities())
        if (e->type() == EntityType::Image)
            ++images[static_cast<const ImageEntity&>(*e).path];
    for (const auto& [file, count] : images) {
        const bool found = QFileInfo::exists(file);
        addRow({true, file}, {QFileInfo(file).completeBaseName(), found ? tr("Loaded") : tr("Not Found"),
                              found ? sizeText(file) : QString(), tr("Image (%n)", nullptr, count),
                              found ? dateText(file) : QString(), QDir::toNativeSeparators(file)});
    }
    if (!m_list->currentItem() && m_list->topLevelItemCount() > 0)
        m_list->setCurrentItem(m_list->topLevelItem(0));
}

void XrefManager::reloadSelected()
{
    const Row* r = current();
    if (!r)
        return;
    if (r->image) {
        ImageEntity::loadImage(r->name); // lê de novo se o arquivo mudou (o cache olha a data)
    } else if (m_actions.reload) {
        m_actions.reload(r->name);
    }
    refresh();
}

void XrefManager::detach()
{
    const Row* r = current();
    if (!r)
        return;
    if (r->image) {
        std::vector<quint64> ids;
        for (const auto& [id, e] : m_doc->entities())
            if (e->type() == EntityType::Image && static_cast<const ImageEntity&>(*e).path == r->name)
                ids.push_back(id);
        m_doc->removeEntities(ids, tr("Detach Image"));
    } else {
        m_doc->detachXref(r->name, tr("Detach Reference"));
    }
    refresh();
}

void XrefManager::bind()
{
    const Row* r = current();
    if (!r || r->image)
        return;
    QStringList options{tr("Bind (layers become NAME$0$layer)"), tr("Insert (layers keep their own names)")};
    bool ok = false;
    const QString choice = QInputDialog::getItem(this, tr("Bind External Reference"), tr("Bind type:"), options, 0, false, &ok);
    if (!ok)
        return;
    if (!m_doc->bindXref(r->name, choice == options[1], tr("Bind Reference")))
        QMessageBox::warning(this, windowTitle(), tr("The reference is not loaded."));
    refresh();
}

void XrefManager::changePath()
{
    const Row* r = current();
    if (!r)
        return;
    if (r->image) {
        const QString f = QFileDialog::getOpenFileName(this, tr("Select Image File"), QFileInfo(r->name).absolutePath(),
                                                       tr("Images (*.png *.jpg *.jpeg *.bmp *.tif *.tiff *.gif);;All files (*.*)"));
        if (f.isEmpty())
            return;
        const QString old = r->name;
        std::vector<std::pair<quint64, EntityPtr>> list;
        for (const auto& [id, e] : m_doc->entities())
            if (e->type() == EntityType::Image && static_cast<const ImageEntity&>(*e).path == old) {
                auto c = std::static_pointer_cast<ImageEntity>(std::shared_ptr<Entity>(e->clone()));
                c->path = f;
                list.push_back({id, c});
            }
        m_doc->replaceEntities(list, tr("Change Image Path"));
    } else {
        const BlockDefPtr def = m_doc->block(r->name);
        if (!def)
            return;
        const QString f = QFileDialog::getOpenFileName(this, tr("Select Reference File"), m_hostDir, tr("Drawings (*.dxf)"));
        if (f.isEmpty())
            return;
        BlockDefinition copy = *def;
        copy.xrefPath = xref::storedPath(f, m_hostDir, m_hostDir.isEmpty() ? xref::PathType::Full : xref::PathType::Relative);
        std::vector<Layer> layers = m_doc->layers();
        QString error;
        if (!xref::load(copy, m_hostDir, layers, &error))
            QMessageBox::warning(this, windowTitle(), error);
        m_doc->setXref(copy, layers, tr("Change Reference Path"));
    }
    refresh();
}
