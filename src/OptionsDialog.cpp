#include "OptionsDialog.h"

#include "Dxf.h"
#include "Plot.h"

#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QRadioButton>
#include <QSettings>
#include <QSlider>
#include <QSpinBox>
#include <QTabWidget>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace {

QCheckBox* check(const QString& text, bool& value, QWidget* parent)
{
    auto* c = new QCheckBox(text, parent);
    c->setChecked(value);
    QObject::connect(c, &QCheckBox::toggled, parent, [&value](bool on) { value = on; });
    return c;
}

QSpinBox* spin(int lo, int hi, int& value, QWidget* parent, const QString& suffix = QString())
{
    auto* s = new QSpinBox(parent);
    s->setRange(lo, hi);
    s->setValue(value);
    s->setSuffix(suffix);
    QObject::connect(s, &QSpinBox::valueChanged, parent, [&value](int v) { value = v; });
    return s;
}

// Régua + número ligados (como os tamanhos do AutoCAD).
QWidget* sliderSpin(int lo, int hi, int& value, QWidget* parent)
{
    auto* w = new QWidget(parent);
    auto* h = new QHBoxLayout(w);
    h->setContentsMargins(0, 0, 0, 0);
    auto* s = new QSlider(Qt::Horizontal, w);
    s->setRange(lo, hi);
    s->setValue(value);
    auto* n = new QSpinBox(w);
    n->setRange(lo, hi);
    n->setValue(value);
    QObject::connect(s, &QSlider::valueChanged, n, &QSpinBox::setValue);
    QObject::connect(n, &QSpinBox::valueChanged, s, &QSlider::setValue);
    QObject::connect(n, &QSpinBox::valueChanged, parent, [&value](int v) { value = v; });
    h->addWidget(n);
    h->addWidget(s, 1);
    return w;
}

QWidget* page(QWidget* parent, QVBoxLayout*& left, QVBoxLayout*& right)
{
    auto* w = new QWidget(parent);
    auto* h = new QHBoxLayout(w);
    left = new QVBoxLayout;
    right = new QVBoxLayout;
    h->addLayout(left, 1);
    h->addLayout(right, 1);
    return w;
}

QGroupBox* group(const QString& title, QVBoxLayout* into)
{
    auto* g = new QGroupBox(title);
    g->setLayout(new QVBoxLayout);
    into->addWidget(g);
    return g;
}

void add(QGroupBox* g, QWidget* w) { static_cast<QVBoxLayout*>(g->layout())->addWidget(w); }

QWidget* labeled(const QString& text, QWidget* field)
{
    auto* w = new QWidget;
    auto* h = new QHBoxLayout(w);
    h->setContentsMargins(0, 0, 0, 0);
    h->addWidget(new QLabel(text));
    h->addWidget(field, 1);
    return w;
}

const char* kProfilesGroup = "profiles";

} // namespace

OptionsDialog::OptionsDialog(const QString& drawingName, int tab, QWidget* parent) : QDialog(parent)
{
    setWindowTitle(tr("Options"));
    m_o = appOptions();
    const QSettings s;
    m_xrefFade = s.value(QStringLiteral("xrefFade"), 50).toInt();
    m_lockFade = s.value(QStringLiteral("layLockFade"), 50).toInt();
    m_library = s.value(QStringLiteral("blocksPalette/library")).toString();
    m_dcFolder = s.value(QStringLiteral("designCenterFolder")).toString();
    m_plotStylePath = s.value(QStringLiteral("options/plotStylePath")).toString();
    const auto versions = dxfVersions();
    for (size_t i = 0; i < versions.size(); ++i)
        if (versions[i] == dxfDefaultVersion())
            m_saveVersion = int(i);

    auto* v = new QVBoxLayout(this);
    auto* top = new QHBoxLayout;
    m_profileLabel = new QLabel(this);
    top->addWidget(m_profileLabel);
    top->addStretch();
    top->addWidget(new QLabel(tr("Current drawing:") + QStringLiteral("  ") + drawingName, this));
    v->addLayout(top);
    m_tabs = new QTabWidget(this);
    m_tabs->addTab(filesTab(), tr("Files"));
    m_tabs->addTab(displayTab(), tr("Display"));
    m_tabs->addTab(openSaveTab(), tr("Open and Save"));
    m_tabs->addTab(plotTab(), tr("Plot and Publish"));
    m_tabs->addTab(systemTab(), tr("System"));
    m_tabs->addTab(userTab(), tr("User Preferences"));
    m_tabs->addTab(draftingTab(), tr("Drafting"));
    m_tabs->addTab(modelingTab(), tr("3D Modeling"));
    m_tabs->addTab(selectionTab(), tr("Selection"));
    m_tabs->addTab(profilesTab(), tr("Profiles"));
    m_tabs->setCurrentIndex(std::clamp(tab, 0, m_tabs->count() - 1));
    v->addWidget(m_tabs, 1);
    refreshProfiles();

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel | QDialogButtonBox::Apply, this);
    connect(buttons, &QDialogButtonBox::accepted, this, [this] {
        apply();
        accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(buttons->button(QDialogButtonBox::Apply), &QPushButton::clicked, this, &OptionsDialog::apply);
    v->addWidget(buttons);
    resize(940, 600);
}

int OptionsDialog::currentTab() const { return m_tabs->currentIndex(); }

void OptionsDialog::apply()
{
    appOptions() = m_o;
    m_o.save();
    QSettings s;
    s.setValue(QStringLiteral("xrefFade"), m_xrefFade);
    s.setValue(QStringLiteral("layLockFade"), m_lockFade);
    s.setValue(QStringLiteral("blocksPalette/library"), m_library);
    s.setValue(QStringLiteral("designCenterFolder"), m_dcFolder);
    s.setValue(QStringLiteral("options/plotStylePath"), m_plotStylePath);
    const auto versions = dxfVersions();
    setDxfDefaultVersion(versions[size_t(std::clamp(m_saveVersion, 0, int(versions.size()) - 1))]);
    emit applied();
}

// ---------------------------------------------------------------- Files

QWidget* OptionsDialog::filesTab()
{
    auto* w = new QWidget(this);
    auto* h = new QHBoxLayout(w);
    auto* left = new QVBoxLayout;
    left->addWidget(new QLabel(tr("Search paths, file names, and file locations:"), w));
    m_paths = new QTreeWidget(w);
    m_paths->setHeaderHidden(true);
    left->addWidget(m_paths, 1);
    h->addLayout(left, 1);

    struct Entry {
        QString title;
        QString* value;
        bool file;
        QString fallback;
    };
    auto entries = std::make_shared<std::vector<Entry>>(std::vector<Entry>{
        {tr("Block Library Folder (Blocks palette)"), &m_library, false, tr("None")},
        {tr("DesignCenter Folder"), &m_dcFolder, false, QString()},
        {tr("Automatic Save File Location"), &m_o.autosavePath, false, AppOptions::defaultAutosavePath()},
        {tr("Plot Style Table Search Path"), &m_plotStylePath, false, tr("(your own folder: none chosen)")},
        {tr("Plot to File Location"), &m_o.plotFilePath, false, tr("(the drawing's folder)")},
        {tr("Default Template File Name for QNEW"), &m_o.qnewTemplate, true, tr("None")},
    });
    auto fill = [this, entries] {
        m_paths->clear();
        for (size_t i = 0; i < entries->size(); ++i) {
            const Entry& e = (*entries)[i];
            auto* item = new QTreeWidgetItem(m_paths, {e.title});
            item->setData(0, Qt::UserRole, int(i));
            item->setIcon(0, style()->standardIcon(QStyle::SP_DirIcon));
            auto* child = new QTreeWidgetItem(item, {e.value->isEmpty() ? e.fallback : QDir::toNativeSeparators(*e.value)});
            child->setData(0, Qt::UserRole, int(i));
            if (e.title == tr("Plot Style Table Search Path"))
                for (const QString& f : ctbFolders())
                    if (QDir::toNativeSeparators(f) != QDir::toNativeSeparators(*e.value))
                        new QTreeWidgetItem(item, {QDir::toNativeSeparators(f)});
            item->setExpanded(true);
        }
    };
    fill();
    auto* side = new QVBoxLayout;
    auto* browse = new QPushButton(tr("Browse..."), w);
    auto* remove = new QPushButton(tr("Remove"), w);
    side->addWidget(browse);
    side->addWidget(remove);
    side->addStretch();
    h->addLayout(side);
    auto selected = [this]() -> int {
        const QTreeWidgetItem* it = m_paths->currentItem();
        return it && it->data(0, Qt::UserRole).isValid() ? it->data(0, Qt::UserRole).toInt() : -1;
    };
    connect(browse, &QPushButton::clicked, this, [this, entries, selected, fill] {
        const int i = selected();
        if (i < 0)
            return;
        Entry& e = (*entries)[size_t(i)];
        const QString start = e.value->isEmpty() ? QDir::homePath() : *e.value;
        const QString path = e.file ? QFileDialog::getOpenFileName(this, e.title, start, tr("DXF drawing (*.dxf)"))
                                    : QFileDialog::getExistingDirectory(this, e.title, start);
        if (path.isEmpty())
            return;
        *e.value = path;
        fill();
    });
    connect(remove, &QPushButton::clicked, this, [entries, selected, fill] {
        const int i = selected();
        if (i < 0)
            return;
        (*entries)[size_t(i)].value->clear();
        fill();
    });
    return w;
}

// ---------------------------------------------------------------- Display

QWidget* OptionsDialog::displayTab()
{
    QVBoxLayout *l, *r;
    QWidget* w = page(this, l, r);
    QGroupBox* win = group(tr("Window Elements"), l);
    add(win, check(tr("Display File Tabs"), m_o.fileTabs, w));
    add(win, check(tr("Show ToolTips"), m_o.showTooltips, w));
    QGroupBox* lay = group(tr("Layout elements"), l);
    add(lay, check(tr("Display Layout and Model tabs"), m_o.layoutTabs, w));
    l->addStretch();
    QGroupBox* cross = group(tr("Crosshair size"), r);
    add(cross, sliderSpin(1, 100, m_o.crosshairSize, w));
    QGroupBox* fade = group(tr("Fade control"), r);
    add(fade, labeled(tr("Xref display (negative = off):"), sliderSpin(-90, 90, m_xrefFade, w)));
    add(fade, labeled(tr("Locked layer fading (negative = off):"), sliderSpin(-90, 90, m_lockFade, w)));
    r->addStretch();
    return w;
}

// ---------------------------------------------------------------- Open and Save

QWidget* OptionsDialog::openSaveTab()
{
    QVBoxLayout *l, *r;
    QWidget* w = page(this, l, r);
    QGroupBox* save = group(tr("File Save"), l);
    add(save, new QLabel(tr("Save as:"), w));
    auto* version = new QComboBox(w);
    for (DxfVersion v : dxfVersions())
        version->addItem(dxfVersionLabel(v) + QStringLiteral(" (*.dxf)"));
    version->setCurrentIndex(m_saveVersion);
    connect(version, &QComboBox::currentIndexChanged, this, [this](int i) { m_saveVersion = i; });
    add(save, version);
    QGroupBox* safety = group(tr("File Safety Precautions"), l);
    add(safety, check(tr("Automatic save"), m_o.autosave, w));
    add(safety, labeled(tr("Minutes between saves:"), spin(1, 600, m_o.autosaveMinutes, w)));
    add(safety, check(tr("Create backup copy with each save (.bak)"), m_o.backup, w));
    l->addStretch();
    QGroupBox* open = group(tr("File Open"), r);
    add(open, labeled(tr("Number of recently-used files:"), spin(1, 50, m_o.recentCount, w)));
    add(open, check(tr("Display full path in title"), m_o.fullPathTitle, w));
    r->addStretch();
    return w;
}

// ---------------------------------------------------------------- Plot and Publish

QWidget* OptionsDialog::plotTab()
{
    QVBoxLayout *l, *r;
    QWidget* w = page(this, l, r);
    QGroupBox* def = group(tr("Default plot settings for new drawings"), l);
    add(def, new QLabel(tr("Use as default output device:"), w));
    auto* device = new QComboBox(w);
    device->addItem(tr("PDF file (InfoModel 3D PDF)"), QString());
    for (const QString& p : printerNames())
        device->addItem(p, p);
    const int at = device->findData(m_o.defaultDevice);
    device->setCurrentIndex(at < 0 ? 0 : at);
    connect(device, &QComboBox::currentIndexChanged, this, [this, device](int i) { m_o.defaultDevice = device->itemData(i).toString(); });
    add(def, device);
    QGroupBox* file = group(tr("Plot to file"), l);
    add(file, new QLabel(tr("Default location for plot to file operations:"), w));
    auto* row = new QWidget(w);
    auto* h = new QHBoxLayout(row);
    h->setContentsMargins(0, 0, 0, 0);
    auto* path = new QLabel(m_o.plotFilePath.isEmpty() ? tr("(the drawing's folder)") : QDir::toNativeSeparators(m_o.plotFilePath), row);
    auto* browse = new QPushButton(QStringLiteral("..."), row);
    browse->setFixedWidth(32);
    h->addWidget(path, 1);
    h->addWidget(browse);
    connect(browse, &QPushButton::clicked, this, [this, path] {
        const QString d = QFileDialog::getExistingDirectory(this, tr("Plot to File Location"), m_o.plotFilePath);
        if (d.isEmpty())
            return;
        m_o.plotFilePath = d;
        path->setText(QDir::toNativeSeparators(d));
    });
    add(file, row);
    l->addStretch();
    r->addStretch();
    return w;
}

// ---------------------------------------------------------------- System

QWidget* OptionsDialog::systemTab()
{
    QVBoxLayout *l, *r;
    QWidget* w = page(this, l, r);
    QGroupBox* general = group(tr("General Options"), l);
    add(general, check(tr("Beep on error in user input"), m_o.beepOnError, w));
    add(general, check(tr("Show the Start tab when the program opens"), m_o.showStart, w));
    l->addStretch();
    r->addStretch();
    return w;
}

// ---------------------------------------------------------------- User Preferences

QWidget* OptionsDialog::userTab()
{
    QVBoxLayout *l, *r;
    QWidget* w = page(this, l, r);
    QGroupBox* win = group(tr("Windows Standard Behavior"), l);
    add(win, check(tr("Double click editing"), m_o.dblClickEdit, w));
    add(win, check(tr("Shortcut menus in drawing area"), m_o.shortcutMenus, w));
    QGroupBox* right = group(tr("Right-click: default mode (no objects selected)"), l);
    auto* menu = new QRadioButton(tr("Shortcut Menu"), w);
    auto* repeat = new QRadioButton(tr("Repeat Last Command"), w);
    (m_o.rightRepeat ? repeat : menu)->setChecked(true);
    connect(repeat, &QRadioButton::toggled, this, [this](bool on) { m_o.rightRepeat = on; });
    add(right, menu);
    add(right, repeat);
    l->addStretch();
    r->addStretch();
    return w;
}

// ---------------------------------------------------------------- Drafting

QWidget* OptionsDialog::draftingTab()
{
    QVBoxLayout *l, *r;
    QWidget* w = page(this, l, r);
    QGroupBox* snap = group(tr("AutoSnap Settings"), l);
    add(snap, check(tr("Marker"), m_o.snapMarker, w));
    add(snap, check(tr("Magnet"), m_o.snapMagnet, w));
    add(snap, check(tr("Display AutoSnap tooltip"), m_o.snapTooltip, w));
    add(snap, check(tr("Display AutoSnap aperture box"), m_o.apertureBox, w));
    QGroupBox* osnap = group(tr("Object Snap Options"), l);
    add(osnap, check(tr("Ignore hatch objects"), m_o.ignoreHatch, w));
    l->addStretch();
    QGroupBox* marker = group(tr("AutoSnap Marker Size"), r);
    add(marker, sliderSpin(3, 20, m_o.markerSize, w));
    QGroupBox* aperture = group(tr("Aperture Size"), r);
    add(aperture, sliderSpin(3, 50, m_o.apertureSize, w));
    r->addStretch();
    return w;
}

// ---------------------------------------------------------------- 3D Modeling

QWidget* OptionsDialog::modelingTab()
{
    QVBoxLayout *l, *r;
    QWidget* w = page(this, l, r);
    QGroupBox* tools = group(tr("Display Tools in Viewport"), l);
    add(tools, check(tr("Display the ViewCube"), m_o.viewCube, w));
    add(tools, check(tr("Display the UCS Icon"), m_o.ucsIcon, w));
    l->addStretch();
    QGroupBox* nav = group(tr("3D Navigation"), r);
    add(nav, check(tr("Reverse mouse wheel zoom"), m_o.reverseWheel, w));
    r->addStretch();
    return w;
}

// ---------------------------------------------------------------- Selection

QWidget* OptionsDialog::selectionTab()
{
    QVBoxLayout *l, *r;
    QWidget* w = page(this, l, r);
    QGroupBox* pick = group(tr("Pickbox size"), l);
    add(pick, sliderSpin(2, 20, m_o.pickbox, w));
    QGroupBox* modes = group(tr("Selection modes"), l);
    add(modes, check(tr("Use Shift to add to selection"), m_o.shiftToAdd, w));
    add(modes, check(tr("Implied windowing"), m_o.impliedWindow, w));
    l->addStretch();
    QGroupBox* gsize = group(tr("Grip size"), r);
    add(gsize, sliderSpin(2, 15, m_o.gripSize, w));
    QGroupBox* grips = group(tr("Grips"), r);
    add(grips, check(tr("Show grips"), m_o.showGrips, w));
    add(grips, labeled(tr("Object selection limit for display of grips:"), spin(1, 32767, m_o.gripLimit, w)));
    r->addStretch();
    return w;
}

// ---------------------------------------------------------------- Profiles

namespace {

void copyKeys(QSettings& s, const QString& fromPrefix, const QString& toPrefix)
{
    for (const QString& k : AppOptions::keys()) {
        const QVariant v = s.value(fromPrefix + k);
        if (v.isValid())
            s.setValue(toPrefix + k, v);
        else
            s.remove(toPrefix + k);
    }
}

QString profileKey(const QString& name) { return QLatin1String(kProfilesGroup) + QLatin1Char('/') + name + QLatin1Char('/'); }

QStringList profileNames()
{
    QSettings s;
    s.beginGroup(QLatin1String(kProfilesGroup));
    QStringList names = s.childGroups();
    s.endGroup();
    const QString cur = currentProfile();
    if (!names.contains(cur))
        names.prepend(cur);
    return names;
}

} // namespace

QWidget* OptionsDialog::profilesTab()
{
    auto* w = new QWidget(this);
    auto* h = new QHBoxLayout(w);
    auto* left = new QVBoxLayout;
    left->addWidget(new QLabel(tr("Available profiles:"), w));
    m_profiles = new QListWidget(w);
    left->addWidget(m_profiles, 1);
    h->addLayout(left, 1);
    auto* side = new QVBoxLayout;
    auto button = [&](const QString& text) {
        auto* b = new QPushButton(text, w);
        side->addWidget(b);
        return b;
    };
    QPushButton* setCurrent = button(tr("Set Current"));
    QPushButton* addTo = button(tr("Add to List..."));
    QPushButton* rename = button(tr("Rename..."));
    QPushButton* del = button(tr("Delete"));
    QPushButton* exportB = button(tr("Export..."));
    QPushButton* importB = button(tr("Import..."));
    QPushButton* reset = button(tr("Reset"));
    side->addStretch();
    h->addLayout(side);

    auto chosen = [this]() { return m_profiles->currentItem() ? m_profiles->currentItem()->data(Qt::UserRole).toString() : QString(); };
    auto askName = [this](const QString& title, const QString& start) {
        bool ok = false;
        QString n = QInputDialog::getText(this, title, tr("Profile name:"), QLineEdit::Normal, start, &ok).trimmed();
        n.remove(QLatin1Char('/')).remove(QLatin1Char('\\'));
        if (!ok || n.isEmpty())
            return QString();
        if (profileNames().contains(n)) {
            QMessageBox::warning(this, tr("Profiles"), tr("A profile named %1 already exists.").arg(n));
            return QString();
        }
        return n;
    };
    // Guarda o perfil atual (com o que está na janela) antes de mexer nos outros.
    auto storeCurrent = [this] {
        apply();
        QSettings s;
        copyKeys(s, QString(), profileKey(currentProfile()));
    };
    connect(setCurrent, &QPushButton::clicked, this, [this, chosen, storeCurrent] {
        const QString n = chosen();
        if (n.isEmpty() || n == currentProfile())
            return;
        storeCurrent();
        QSettings s;
        copyKeys(s, profileKey(n), QString());
        s.setValue(QStringLiteral("options/profile"), n);
        s.sync();
        appOptions().load();
        emit applied();
        done(kReopen);
    });
    connect(addTo, &QPushButton::clicked, this, [this, askName, storeCurrent] {
        const QString n = askName(tr("Add Profile"), tr("Profile %1").arg(m_profiles->count() + 1));
        if (n.isEmpty())
            return;
        storeCurrent();
        QSettings s;
        copyKeys(s, QString(), profileKey(n));
        refreshProfiles();
    });
    connect(rename, &QPushButton::clicked, this, [this, chosen, askName] {
        const QString old = chosen();
        if (old.isEmpty())
            return;
        const QString n = askName(tr("Change Profile"), old);
        if (n.isEmpty())
            return;
        QSettings s;
        copyKeys(s, profileKey(old), profileKey(n));
        s.remove(QLatin1String(kProfilesGroup) + QLatin1Char('/') + old);
        if (old == currentProfile())
            s.setValue(QStringLiteral("options/profile"), n);
        refreshProfiles();
    });
    connect(del, &QPushButton::clicked, this, [this, chosen] {
        const QString n = chosen();
        if (n.isEmpty())
            return;
        if (n == currentProfile()) {
            QMessageBox::information(this, tr("Profiles"), tr("The current profile cannot be deleted."));
            return;
        }
        QSettings().remove(QLatin1String(kProfilesGroup) + QLatin1Char('/') + n);
        refreshProfiles();
    });
    connect(exportB, &QPushButton::clicked, this, [this, chosen, storeCurrent] {
        const QString n = chosen();
        if (n.isEmpty())
            return;
        const QString path = QFileDialog::getSaveFileName(this, tr("Export Profile"), QDir::home().filePath(n + QStringLiteral(".ini")),
                                                          tr("InfoModel 3D profile (*.ini)"));
        if (path.isEmpty())
            return;
        if (n == currentProfile())
            storeCurrent();
        QSettings s;
        QSettings out(path, QSettings::IniFormat);
        out.clear();
        out.setValue(QStringLiteral("profile/name"), n);
        for (const QString& k : AppOptions::keys()) {
            const QVariant v = s.value(profileKey(n) + k);
            if (v.isValid())
                out.setValue(k, v);
        }
        out.sync();
    });
    connect(importB, &QPushButton::clicked, this, [this, askName] {
        const QString path = QFileDialog::getOpenFileName(this, tr("Import Profile"), QDir::homePath(), tr("InfoModel 3D profile (*.ini)"));
        if (path.isEmpty())
            return;
        const QSettings in(path, QSettings::IniFormat);
        const QString start = in.value(QStringLiteral("profile/name"), QFileInfo(path).completeBaseName()).toString();
        const QString n = askName(tr("Import Profile"), start);
        if (n.isEmpty())
            return;
        QSettings s;
        for (const QString& k : AppOptions::keys()) {
            const QVariant v = in.value(k);
            if (v.isValid())
                s.setValue(profileKey(n) + k, v);
        }
        refreshProfiles();
    });
    connect(reset, &QPushButton::clicked, this, [this] {
        if (QMessageBox::question(this, tr("Profiles"), tr("Reset the current profile to the default values?")) != QMessageBox::Yes)
            return;
        QSettings s;
        for (const QString& k : AppOptions::keys())
            if (k.startsWith(QLatin1String("options/")) && k != QLatin1String("options/saveVersion"))
                s.remove(k);
        s.remove(QStringLiteral("options/saveVersion"));
        s.setValue(QStringLiteral("xrefFade"), 50);
        s.setValue(QStringLiteral("layLockFade"), 50);
        s.sync();
        appOptions().load();
        emit applied();
        done(kReopen);
    });
    return w;
}

void OptionsDialog::refreshProfiles()
{
    const QString cur = currentProfile();
    m_profileLabel->setText(tr("Current profile:") + QStringLiteral("  ") + cur);
    if (!m_profiles)
        return;
    m_profiles->clear();
    for (const QString& n : profileNames()) {
        auto* item = new QListWidgetItem(n == cur ? n + QStringLiteral("  ") + tr("(current)") : n, m_profiles);
        item->setData(Qt::UserRole, n);
        if (n == cur) {
            QFont f = item->font();
            f.setBold(true);
            item->setFont(f);
        }
    }
}
