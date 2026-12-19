#include "XrefDialogs.h"

#include "Document.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QRadioButton>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <map>
#include <set>

// ---------------------------------------------------------------- XATTACH

XattachDialog::XattachDialog(Document* doc, const QString& file, const QString& hostDir, QWidget* parent)
    : QDialog(parent), m_doc(doc), m_hostDir(hostDir)
{
    setWindowTitle(tr("Attach External Reference"));
    auto* layout = new QVBoxLayout(this);
    auto* top = new QFormLayout;
    auto* fileRow = new QHBoxLayout;
    m_file = new QLineEdit(QDir::toNativeSeparators(file));
    auto* browseButton = new QPushButton(tr("Browse..."));
    fileRow->addWidget(m_file, 1);
    fileRow->addWidget(browseButton);
    top->addRow(tr("File:"), fileRow);
    m_name = new QLineEdit(QFileInfo(file).completeBaseName());
    top->addRow(tr("Name:"), m_name);
    m_found = new QLabel;
    m_found->setWordWrap(true);
    top->addRow(tr("Found in:"), m_found);
    layout->addLayout(top);

    auto* row = new QHBoxLayout;
    auto* typeBox = new QGroupBox(tr("Reference Type"));
    auto* typeLayout = new QVBoxLayout(typeBox);
    m_attach = new QRadioButton(tr("Attachment"));
    m_overlay = new QRadioButton(tr("Overlay"));
    m_attach->setToolTip(tr("Also shows when this drawing is referenced by another one"));
    m_overlay->setToolTip(tr("Does not show when this drawing is referenced by another one"));
    m_attach->setChecked(true);
    typeLayout->addWidget(m_attach);
    typeLayout->addWidget(m_overlay);
    row->addWidget(typeBox);

    auto* pathBox = new QGroupBox(tr("Path Type"));
    auto* pathLayout = new QVBoxLayout(pathBox);
    m_pathType = new QComboBox;
    m_pathType->addItems({tr("Full path"), tr("Relative path"), tr("No path")});
    m_pathType->setCurrentIndex(hostDir.isEmpty() ? 0 : 1);
    if (hostDir.isEmpty())
        m_pathType->setToolTip(tr("Save the drawing first to use a relative path"));
    pathLayout->addWidget(m_pathType);
    pathLayout->addStretch();
    row->addWidget(pathBox);
    layout->addLayout(row);

    auto* row2 = new QHBoxLayout;
    auto* insBox = new QGroupBox(tr("Insertion Point"));
    auto* insLayout = new QFormLayout(insBox);
    m_onScreen = new QCheckBox(tr("Specify on-screen"));
    m_onScreen->setChecked(true);
    insLayout->addRow(m_onScreen);
    auto spin = [](double min, double max, double value, int dec) {
        auto* s = new QDoubleSpinBox;
        s->setRange(min, max);
        s->setDecimals(dec);
        s->setValue(value);
        return s;
    };
    m_x = spin(-1e9, 1e9, 0, 3);
    m_y = spin(-1e9, 1e9, 0, 3);
    insLayout->addRow(tr("E (X):"), m_x);
    insLayout->addRow(tr("N (Y):"), m_y);
    row2->addWidget(insBox);
    auto* scBox = new QGroupBox(tr("Scale and Rotation"));
    auto* scLayout = new QFormLayout(scBox);
    m_scale = spin(1e-6, 1e6, 1.0, 4);
    m_rotation = spin(-360, 360, 0.0, 4);
    scLayout->addRow(tr("Scale:"), m_scale);
    scLayout->addRow(tr("Rotation:"), m_rotation);
    row2->addWidget(scBox);
    layout->addLayout(row2);

    auto update = [this] {
        const bool screen = m_onScreen->isChecked();
        m_x->setEnabled(!screen);
        m_y->setEnabled(!screen);
        const QString f = QDir::fromNativeSeparators(m_file->text().trimmed());
        m_found->setText(QFileInfo::exists(f) ? QDir::toNativeSeparators(QFileInfo(f).absoluteFilePath()) : tr("(file not found)"));
    };
    connect(m_onScreen, &QCheckBox::toggled, this, update);
    connect(m_file, &QLineEdit::textChanged, this, update);
    connect(browseButton, &QPushButton::clicked, this, &XattachDialog::browse);
    update();

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(buttons, &QDialogButtonBox::accepted, this, [this] {
        const QString f = QDir::fromNativeSeparators(m_file->text().trimmed());
        if (!QFileInfo::exists(f)) {
            QMessageBox::warning(this, windowTitle(), tr("File not found."));
            return;
        }
        const QString name = m_name->text().trimmed();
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
    layout->addWidget(buttons);
}

void XattachDialog::browse()
{
    const QString f = QFileDialog::getOpenFileName(this, tr("Select Reference File"), QFileInfo(m_file->text()).absolutePath(),
                                                   tr("Drawings (*.dxf)"));
    if (f.isEmpty())
        return;
    m_file->setText(QDir::toNativeSeparators(f));
    m_name->setText(QFileInfo(f).completeBaseName());
}

XattachDialog::Settings XattachDialog::settings() const
{
    Settings s;
    s.file = QDir::fromNativeSeparators(m_file->text().trimmed());
    s.name = m_name->text().trimmed();
    s.overlay = m_overlay->isChecked();
    s.pathType = xref::PathType(m_pathType->currentIndex());
    if (m_hostDir.isEmpty() && s.pathType == xref::PathType::Relative)
        s.pathType = xref::PathType::Full;
    s.onScreen = m_onScreen->isChecked();
    s.point = {m_x->value(), m_y->value()};
    s.scale = m_scale->value();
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
        return file.isEmpty() ? QString() : QLocale().toString(QFileInfo(file).lastModified(), QLocale::ShortFormat);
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
