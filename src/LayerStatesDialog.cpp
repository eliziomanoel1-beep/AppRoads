#include "LayerStatesDialog.h"

#include "Document.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>

namespace {

const int kBits[] = {LayerState::On, LayerState::Frozen, LayerState::Locked, LayerState::Plot,
                     LayerState::ColorBit, LayerState::LinetypeBit, LayerState::LineweightBit};

bool same(const QString& a, const QString& b) { return a.compare(b, Qt::CaseInsensitive) == 0; }

// Arquivo de estados (exportar / importar): JSON simples.
QJsonObject toJson(const LayerState& s)
{
    QJsonObject o;
    o[QStringLiteral("name")] = s.name;
    o[QStringLiteral("description")] = s.description;
    o[QStringLiteral("current")] = s.current;
    o[QStringLiteral("restore")] = s.restore;
    o[QStringLiteral("turnOffMissing")] = s.turnOffMissing;
    QJsonArray layers;
    for (const Layer& l : s.layers) {
        QJsonObject x;
        x[QStringLiteral("name")] = l.name;
        x[QStringLiteral("on")] = l.on;
        x[QStringLiteral("frozen")] = l.frozen;
        x[QStringLiteral("locked")] = l.locked;
        x[QStringLiteral("plot")] = l.plot;
        const QColor q = l.color.toQColor();
        x[QStringLiteral("color")] = l.color.kind == Color::Kind::Index
                                         ? QString::number(l.color.index)
                                         : QStringLiteral("%1,%2,%3").arg(q.red()).arg(q.green()).arg(q.blue());
        x[QStringLiteral("linetype")] = l.linetype;
        x[QStringLiteral("lineweight")] = l.lineweight;
        layers.append(x);
    }
    o[QStringLiteral("layers")] = layers;
    return o;
}

LayerState fromJson(const QJsonObject& o)
{
    LayerState s;
    s.name = o.value(QStringLiteral("name")).toString();
    s.description = o.value(QStringLiteral("description")).toString();
    s.current = o.value(QStringLiteral("current")).toString();
    s.restore = o.value(QStringLiteral("restore")).toInt(LayerState::All);
    s.turnOffMissing = o.value(QStringLiteral("turnOffMissing")).toBool();
    for (const QJsonValue& v : o.value(QStringLiteral("layers")).toArray()) {
        const QJsonObject x = v.toObject();
        Layer l;
        l.name = x.value(QStringLiteral("name")).toString();
        if (!isValidName(l.name))
            continue;
        l.on = x.value(QStringLiteral("on")).toBool(true);
        l.frozen = x.value(QStringLiteral("frozen")).toBool();
        l.locked = x.value(QStringLiteral("locked")).toBool();
        l.plot = x.value(QStringLiteral("plot")).toBool(true);
        Color::parse(x.value(QStringLiteral("color")).toString(QStringLiteral("7")), l.color);
        l.linetype = x.value(QStringLiteral("linetype")).toString(QStringLiteral("Continuous"));
        l.lineweight = x.value(QStringLiteral("lineweight")).toInt(kLineweightDefault);
        s.layers.push_back(l);
    }
    return s;
}

} // namespace

LayerStatesDialog::LayerStatesDialog(Document* doc, QWidget* parent)
    : QDialog(parent)
    , m_doc(doc)
{
    setWindowTitle(tr("Layer States Manager"));
    resize(720, 460);
    auto* layout = new QVBoxLayout(this);

    m_currentLabel = new QLabel(this);
    layout->addWidget(m_currentLabel);

    auto* middle = new QHBoxLayout;
    m_list = new QTreeWidget(this);
    m_list->setColumnCount(3);
    m_list->setHeaderLabels({tr("Name"), tr("Layers"), tr("Description")});
    m_list->setRootIsDecorated(false);
    m_list->header()->setStretchLastSection(true);
    m_list->setColumnWidth(0, 200);
    m_list->setColumnWidth(1, 70);
    middle->addWidget(m_list, 1);

    auto* buttons = new QVBoxLayout;
    auto add = [&](const QString& text, const QString& tip, auto slot) {
        auto* b = new QPushButton(text, this);
        b->setToolTip(tip);
        connect(b, &QPushButton::clicked, this, slot);
        buttons->addWidget(b);
        return b;
    };
    add(tr("New..."), tr("Save the current layer settings as a new layer state"), [this] {
        const QString name = newState(m_doc, this);
        reload();
        for (int i = 0; i < m_list->topLevelItemCount(); ++i)
            if (same(m_list->topLevelItem(i)->text(0), name))
                m_list->setCurrentItem(m_list->topLevelItem(i));
    });
    add(tr("Update"), tr("Save the current layer settings in the selected layer state"), [this] { updateState(); });
    add(tr("Rename..."), tr("Rename the selected layer state"), [this] { renameState(); });
    add(tr("Delete"), tr("Delete the selected layer state"), [this] { deleteState(); });
    buttons->addSpacing(12);
    add(tr("Import..."), tr("Read layer states from a file"), [this] { importStates(); });
    add(tr("Export..."), tr("Save the selected layer state in a file"), [this] { exportStates(); });
    buttons->addStretch();
    middle->addLayout(buttons);
    layout->addLayout(middle, 1);

    auto* group = new QGroupBox(tr("Layer properties to restore"), this);
    auto* grid = new QGridLayout(group);
    const QString labels[] = {tr("On / Off"), tr("Frozen / Thawed"), tr("Locked / Unlocked"), tr("Plot / No Plot"),
                              tr("Color"), tr("Linetype"), tr("Lineweight")};
    for (int i = 0; i < 7; ++i) {
        auto* c = new QCheckBox(labels[i], group);
        grid->addWidget(c, i / 4, i % 4);
        connect(c, &QCheckBox::toggled, this, &LayerStatesDialog::optionsChanged);
        m_restoreChecks.push_back(c);
    }
    m_turnOff = new QCheckBox(tr("Turn off layers not found in layer state"), group);
    grid->addWidget(m_turnOff, 2, 0, 1, 4);
    connect(m_turnOff, &QCheckBox::toggled, this, &LayerStatesDialog::optionsChanged);
    layout->addWidget(group);

    auto* box = new QDialogButtonBox(this);
    QPushButton* restoreButton = box->addButton(tr("Restore"), QDialogButtonBox::AcceptRole);
    box->addButton(QDialogButtonBox::Close);
    connect(restoreButton, &QPushButton::clicked, this, &LayerStatesDialog::restore);
    connect(box, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(box);

    connect(m_list, &QTreeWidget::currentItemChanged, this, &LayerStatesDialog::showOptions);
    connect(m_list, &QTreeWidget::itemDoubleClicked, this, &LayerStatesDialog::restore);
    reload();
    if (m_list->topLevelItemCount() > 0)
        m_list->setCurrentItem(m_list->topLevelItem(0));
}

QString LayerStatesDialog::newState(Document* doc, QWidget* parent)
{
    QDialog d(parent);
    d.setWindowTitle(tr("New Layer State to Save"));
    auto* form = new QFormLayout(&d);
    auto* name = new QLineEdit(&d);
    int n = int(doc->layerStates().size()) + 1;
    auto taken = [&](const QString& s) {
        return std::any_of(doc->layerStates().begin(), doc->layerStates().end(), [&](const LayerState& x) { return same(x.name, s); });
    };
    while (taken(tr("Layer state %1").arg(n)))
        ++n;
    name->setText(tr("Layer state %1").arg(n));
    name->selectAll();
    auto* description = new QLineEdit(&d);
    form->addRow(tr("New layer state name:"), name);
    form->addRow(tr("Description:"), description);
    auto* box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &d);
    form->addRow(box);
    connect(box, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    while (d.exec() == QDialog::Accepted) {
        const QString text = name->text().trimmed();
        if (!isValidName(text)) {
            QMessageBox::warning(parent, d.windowTitle(), tr("Invalid name."));
            continue;
        }
        std::vector<LayerState> states = doc->layerStates();
        const LayerState s = doc->captureLayerState(text, description->text().trimmed());
        const auto it = std::find_if(states.begin(), states.end(), [&](const LayerState& x) { return same(x.name, text); });
        if (it != states.end()) {
            if (QMessageBox::question(parent, d.windowTitle(), tr("The layer state \"%1\" already exists. Replace it?").arg(it->name))
                != QMessageBox::Yes)
                continue;
            *it = s;
        } else {
            states.push_back(s);
        }
        doc->setLayerStates(states, tr("New Layer State"));
        return text;
    }
    return {};
}

void LayerStatesDialog::reload()
{
    const int keep = selectedIndex();
    m_list->clear();
    const QString matching = m_doc->matchingLayerState();
    for (const LayerState& s : m_doc->layerStates()) {
        auto* item = new QTreeWidgetItem(m_list, {s.name, QString::number(s.layers.size()), s.description});
        if (same(s.name, matching)) {
            QFont f = item->font(0);
            f.setBold(true);
            item->setFont(0, f);
        }
    }
    m_currentLabel->setText(matching.isEmpty() ? tr("Current layer state: *Unsaved*")
                                               : tr("Current layer state: %1").arg(matching));
    if (keep >= 0 && keep < m_list->topLevelItemCount())
        m_list->setCurrentItem(m_list->topLevelItem(keep));
    showOptions();
}

int LayerStatesDialog::selectedIndex() const
{
    QTreeWidgetItem* item = m_list ? m_list->currentItem() : nullptr;
    return item ? m_list->indexOfTopLevelItem(item) : -1;
}

void LayerStatesDialog::showOptions()
{
    const int i = selectedIndex();
    const bool has = i >= 0 && i < int(m_doc->layerStates().size());
    m_updating = true;
    const LayerState s = has ? m_doc->layerStates()[size_t(i)] : LayerState();
    for (size_t k = 0; k < m_restoreChecks.size(); ++k) {
        m_restoreChecks[k]->setChecked(s.restore & kBits[k]);
        m_restoreChecks[k]->setEnabled(has);
    }
    m_turnOff->setChecked(s.turnOffMissing);
    m_turnOff->setEnabled(has);
    m_updating = false;
}

void LayerStatesDialog::saveStates(const std::vector<LayerState>& states, const QString& description)
{
    m_doc->setLayerStates(states, description);
    reload();
}

void LayerStatesDialog::optionsChanged()
{
    const int i = selectedIndex();
    if (m_updating || i < 0)
        return;
    std::vector<LayerState> states = m_doc->layerStates();
    LayerState& s = states[size_t(i)];
    s.restore = 0;
    for (size_t k = 0; k < m_restoreChecks.size(); ++k)
        if (m_restoreChecks[k]->isChecked())
            s.restore |= kBits[k];
    s.turnOffMissing = m_turnOff->isChecked();
    saveStates(states, tr("Edit Layer State"));
}

void LayerStatesDialog::updateState()
{
    const int i = selectedIndex();
    if (i < 0)
        return;
    std::vector<LayerState> states = m_doc->layerStates();
    LayerState& s = states[size_t(i)];
    const LayerState now = m_doc->captureLayerState(s.name, s.description);
    s.layers = now.layers;
    s.current = now.current;
    saveStates(states, tr("Update Layer State"));
}

void LayerStatesDialog::renameState()
{
    const int i = selectedIndex();
    if (i < 0)
        return;
    std::vector<LayerState> states = m_doc->layerStates();
    bool ok = false;
    const QString name = QInputDialog::getText(this, tr("Rename"), tr("New name:"), QLineEdit::Normal, states[size_t(i)].name, &ok).trimmed();
    if (!ok || name.isEmpty() || name == states[size_t(i)].name)
        return;
    for (size_t k = 0; k < states.size(); ++k)
        if (int(k) != i && same(states[k].name, name)) {
            QMessageBox::warning(this, windowTitle(), tr("There is already a layer state with this name."));
            return;
        }
    if (!isValidName(name)) {
        QMessageBox::warning(this, windowTitle(), tr("Invalid name."));
        return;
    }
    states[size_t(i)].name = name;
    saveStates(states, tr("Rename Layer State"));
}

void LayerStatesDialog::deleteState()
{
    const int i = selectedIndex();
    if (i < 0)
        return;
    std::vector<LayerState> states = m_doc->layerStates();
    if (QMessageBox::question(this, windowTitle(), tr("Delete the layer state \"%1\"?").arg(states[size_t(i)].name))
        != QMessageBox::Yes)
        return;
    states.erase(states.begin() + i);
    saveStates(states, tr("Delete Layer State"));
}

void LayerStatesDialog::exportStates()
{
    const int i = selectedIndex();
    if (i < 0)
        return;
    const LayerState& s = m_doc->layerStates()[size_t(i)];
    const QString path = QFileDialog::getSaveFileName(this, tr("Export Layer State"), s.name + QStringLiteral(".json"),
                                                      tr("Layer states (*.json)"));
    if (path.isEmpty())
        return;
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly)) {
        QMessageBox::warning(this, windowTitle(), tr("Could not save the file."));
        return;
    }
    QJsonObject root;
    root[QStringLiteral("layerStates")] = QJsonArray{toJson(s)};
    f.write(QJsonDocument(root).toJson());
}

void LayerStatesDialog::importStates()
{
    const QString path = QFileDialog::getOpenFileName(this, tr("Import Layer State"), QString(), tr("Layer states (*.json)"));
    if (path.isEmpty())
        return;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        QMessageBox::warning(this, windowTitle(), tr("Could not open the file."));
        return;
    }
    const QJsonArray list = QJsonDocument::fromJson(f.readAll()).object().value(QStringLiteral("layerStates")).toArray();
    std::vector<LayerState> states = m_doc->layerStates();
    int count = 0;
    for (const QJsonValue& v : list) {
        LayerState s = fromJson(v.toObject());
        if (!isValidName(s.name))
            continue;
        const auto it = std::find_if(states.begin(), states.end(), [&](const LayerState& x) { return same(x.name, s.name); });
        if (it != states.end())
            *it = s;
        else
            states.push_back(s);
        ++count;
    }
    if (count == 0) {
        QMessageBox::warning(this, windowTitle(), tr("No layer states were found in this file."));
        return;
    }
    saveStates(states, tr("Import Layer State"));
}

void LayerStatesDialog::restore()
{
    const int i = selectedIndex();
    if (i < 0)
        return;
    m_doc->restoreLayerState(m_doc->layerStates()[size_t(i)].name);
    accept();
}
