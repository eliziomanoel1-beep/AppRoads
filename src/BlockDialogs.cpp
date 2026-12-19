#include "BlockDialogs.h"

#include "Document.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QRadioButton>
#include <QStandardPaths>
#include <QTableWidget>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <cmath>

namespace {

QString modes(const AttributeDefinition& a)
{
    QString m;
    if (a.invisible)
        m += QLatin1Char('I');
    if (a.constant)
        m += QLatin1Char('C');
    return m;
}

} // namespace

// ============================================================== BATTMAN

BlockAttributeManager::BlockAttributeManager(Document* doc, const QString& block, QWidget* parent)
    : QDialog(parent)
    , m_doc(doc)
{
    setWindowTitle(tr("Block Attribute Manager"));
    resize(760, 420);
    auto* layout = new QVBoxLayout(this);

    auto* top = new QHBoxLayout;
    top->addWidget(new QLabel(tr("Block:"), this));
    m_blockCombo = new QComboBox(this);
    m_blockCombo->setMinimumWidth(220);
    for (const auto& [key, def] : m_doc->blocks())
        if (!def->attributeDefinitions().empty() && !def->name.startsWith(QLatin1Char('*')))
            m_blockCombo->addItem(def->name);
    if (!block.isEmpty())
        m_blockCombo->setCurrentText(block);
    top->addWidget(m_blockCombo);
    top->addStretch();
    layout->addLayout(top);

    auto* middle = new QHBoxLayout;
    m_list = new QTreeWidget(this);
    m_list->setRootIsDecorated(false);
    m_list->setHeaderLabels({tr("Tag"), tr("Prompt"), tr("Default"), tr("Modes"), tr("Height")});
    m_list->setColumnWidth(0, 140);
    m_list->setColumnWidth(1, 200);
    m_list->setColumnWidth(2, 150);
    m_list->setColumnWidth(3, 60);
    middle->addWidget(m_list, 1);
    auto* buttons = new QVBoxLayout;
    auto button = [&](const QString& text, auto slot) {
        auto* b = new QPushButton(text, this);
        connect(b, &QPushButton::clicked, this, slot);
        buttons->addWidget(b);
    };
    button(tr("Sync"), [this] {
        if (!apply())
            return;
        const int n = m_doc->syncAttributes(m_blockCombo->currentText(), tr("Synchronize Attributes"));
        QMessageBox::information(this, windowTitle(), tr("%n block reference(s) updated.", nullptr, n));
    });
    button(tr("Move Up"), [this] { move(-1); });
    button(tr("Move Down"), [this] { move(1); });
    button(tr("Edit..."), [this] { editAttribute(); });
    button(tr("Remove"), [this] { removeAttribute(); });
    buttons->addStretch();
    middle->addLayout(buttons);
    layout->addLayout(middle, 1);

    m_found = new QLabel(this);
    layout->addWidget(m_found);
    auto* note = new QLabel(tr("The changes are applied to the existing references of the block."), this);
    note->setStyleSheet(QStringLiteral("color: #9AA8BD"));
    layout->addWidget(note);

    auto* box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel | QDialogButtonBox::Apply, this);
    connect(box, &QDialogButtonBox::accepted, this, [this] {
        if (apply())
            accept();
    });
    connect(box, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(box->button(QDialogButtonBox::Apply), &QPushButton::clicked, this, [this] { apply(); });
    layout->addWidget(box);

    connect(m_blockCombo, &QComboBox::currentTextChanged, this, [this] { loadBlock(); });
    connect(m_list, &QTreeWidget::itemDoubleClicked, this, [this] { editAttribute(); });
    loadBlock();
}

void BlockAttributeManager::loadBlock()
{
    m_attrs.clear();
    m_renames.clear();
    m_dirty = false;
    if (const BlockDefPtr def = m_doc->block(m_blockCombo->currentText()))
        for (const AttributeDefinition* a : def->attributeDefinitions())
            m_attrs.push_back(*a);
    const auto [all, model] = m_doc->countReferences(m_blockCombo->currentText());
    m_found->setText(tr("Found in drawing: %1     Found in model space: %2").arg(all).arg(model));
    rebuild();
}

void BlockAttributeManager::rebuild()
{
    const int keep = selectedRow();
    m_list->clear();
    for (const AttributeDefinition& a : m_attrs)
        new QTreeWidgetItem(m_list, {a.tag, a.prompt, a.defaultValue, modes(a), QLocale().toString(a.height, 'f', 3)});
    if (keep >= 0 && keep < m_list->topLevelItemCount())
        m_list->setCurrentItem(m_list->topLevelItem(keep));
    else if (m_list->topLevelItemCount() > 0)
        m_list->setCurrentItem(m_list->topLevelItem(0));
}

int BlockAttributeManager::selectedRow() const
{
    QTreeWidgetItem* item = m_list->currentItem();
    return item ? m_list->indexOfTopLevelItem(item) : -1;
}

void BlockAttributeManager::editAttribute()
{
    const int row = selectedRow();
    if (row < 0)
        return;
    AttributeDefinition& a = m_attrs[size_t(row)];
    QDialog d(this);
    d.setWindowTitle(tr("Edit Attribute - %1").arg(a.tag));
    auto* form = new QFormLayout(&d);
    auto* tag = new QLineEdit(a.tag, &d);
    auto* prompt = new QLineEdit(a.prompt, &d);
    auto* def = new QLineEdit(a.defaultValue, &d);
    auto* invisible = new QCheckBox(tr("Invisible"), &d);
    invisible->setChecked(a.invisible);
    auto* constant = new QCheckBox(tr("Constant"), &d);
    constant->setChecked(a.constant);
    auto* height = new QDoubleSpinBox(&d);
    height->setDecimals(3);
    height->setRange(0.001, 1e6);
    height->setValue(a.height);
    auto* rotation = new QDoubleSpinBox(&d);
    rotation->setDecimals(2);
    rotation->setRange(-360, 360);
    rotation->setValue(a.angle * 180.0 / kPi);
    form->addRow(tr("Tag:"), tag);
    form->addRow(tr("Prompt:"), prompt);
    form->addRow(tr("Default:"), def);
    form->addRow(tr("Mode:"), invisible);
    form->addRow(QString(), constant);
    form->addRow(tr("Height:"), height);
    form->addRow(tr("Rotation:"), rotation);
    auto* box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &d);
    form->addRow(box);
    connect(box, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    while (d.exec() == QDialog::Accepted) {
        const QString newTag = tag->text().trimmed().toUpper().replace(QLatin1Char(' '), QLatin1Char('_'));
        if (newTag.isEmpty()) {
            QMessageBox::warning(&d, d.windowTitle(), tr("The tag cannot be empty."));
            continue;
        }
        bool taken = false;
        for (size_t i = 0; i < m_attrs.size(); ++i)
            taken |= int(i) != row && m_attrs[i].tag.compare(newTag, Qt::CaseInsensitive) == 0;
        if (taken) {
            QMessageBox::warning(&d, d.windowTitle(), tr("There is already an attribute with this tag."));
            continue;
        }
        if (newTag != a.tag) {
            // Guarda de onde veio o tag (para manter os valores das inserções).
            QString original = a.tag;
            for (auto it = m_renames.begin(); it != m_renames.end(); ++it)
                if (it->second == a.tag) {
                    original = it->first;
                    m_renames.erase(it);
                    break;
                }
            m_renames[original] = newTag;
        }
        a.tag = newTag;
        a.prompt = prompt->text();
        a.defaultValue = def->text();
        a.invisible = invisible->isChecked();
        a.constant = constant->isChecked();
        a.height = height->value();
        a.angle = rotation->value() * kPi / 180.0;
        m_dirty = true;
        rebuild();
        return;
    }
}

void BlockAttributeManager::move(int delta)
{
    const int row = selectedRow();
    const int to = row + delta;
    if (row < 0 || to < 0 || to >= int(m_attrs.size()))
        return;
    std::swap(m_attrs[size_t(row)], m_attrs[size_t(to)]);
    m_dirty = true;
    rebuild();
    m_list->setCurrentItem(m_list->topLevelItem(to));
}

void BlockAttributeManager::removeAttribute()
{
    const int row = selectedRow();
    if (row < 0)
        return;
    if (m_attrs.size() == 1 && QMessageBox::question(this, windowTitle(),
                                                     tr("This is the last attribute of the block. Remove it anyway?"))
                                   != QMessageBox::Yes)
        return;
    m_attrs.erase(m_attrs.begin() + row);
    m_dirty = true;
    rebuild();
}

bool BlockAttributeManager::apply()
{
    const BlockDefPtr old = m_doc->block(m_blockCombo->currentText());
    if (!old)
        return true;
    if (!m_dirty)
        return true;
    BlockDefinition def = *old;
    def.entities.clear();
    for (const EntityPtr& e : old->entities)
        if (e->type() != EntityType::AttributeDefinition)
            def.entities.push_back(e);
    // Atributos no fim, na ordem da lista (é a ordem em que são pedidos).
    for (const AttributeDefinition& a : m_attrs) {
        // Mantém layer, cor etc. do original quando existe.
        auto copy = std::make_shared<AttributeDefinition>(a);
        def.entities.push_back(copy);
    }
    m_doc->setBlockAttributes(def, m_renames, true, tr("Block Attribute Manager"));
    loadBlock();
    return true;
}

// ============================================================== EATTEDIT

AttributeEditor::AttributeEditor(Document* doc, quint64 id, QWidget* parent)
    : QDialog(parent)
    , m_doc(doc)
    , m_id(id)
{
    const EntityPtr e = m_doc->entity(id);
    const auto& ref = static_cast<const BlockReference&>(*e);
    setWindowTitle(tr("Enhanced Attribute Editor"));
    resize(620, 340);
    auto* layout = new QVBoxLayout(this);
    layout->addWidget(new QLabel(tr("Block: %1").arg(ref.block ? ref.block->name : QString()), this));
    m_table = new QTableWidget(this);
    m_table->setColumnCount(3);
    m_table->setHorizontalHeaderLabels({tr("Tag"), tr("Prompt"), tr("Value")});
    m_table->verticalHeader()->setVisible(false);
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->setColumnWidth(0, 130);
    m_table->setColumnWidth(1, 200);
    if (ref.block)
        for (const AttributeDefinition* def : ref.block->attributeDefinitions()) {
            if (def->constant)
                continue;
            const int r = m_table->rowCount();
            m_table->insertRow(r);
            auto* tag = new QTableWidgetItem(def->tag);
            tag->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
            auto* prompt = new QTableWidgetItem(def->prompt);
            prompt->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
            m_table->setItem(r, 0, tag);
            m_table->setItem(r, 1, prompt);
            m_table->setItem(r, 2, new QTableWidgetItem(ref.attributeValue(*def)));
            m_tags.push_back(def->tag);
        }
    layout->addWidget(m_table, 1);
    auto* hint = new QLabel(tr("Double-click a value to change it."), this);
    hint->setStyleSheet(QStringLiteral("color: #9AA8BD"));
    layout->addWidget(hint);
    auto* box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel | QDialogButtonBox::Apply, this);
    connect(box, &QDialogButtonBox::accepted, this, [this] {
        if (apply())
            accept();
    });
    connect(box, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(box->button(QDialogButtonBox::Apply), &QPushButton::clicked, this, [this] { apply(); });
    layout->addWidget(box);
    if (m_table->rowCount() > 0) {
        m_table->setCurrentCell(0, 2);
        m_table->editItem(m_table->item(0, 2));
    }
}

bool AttributeEditor::apply()
{
    const EntityPtr e = m_doc->entity(m_id);
    if (!e)
        return true;
    auto copy = std::static_pointer_cast<BlockReference>(e->clone());
    bool changed = false;
    for (size_t i = 0; i < m_tags.size(); ++i) {
        const QString value = m_table->item(int(i), 2)->text();
        for (const AttributeValue& a : copy->attributes)
            if (a.tag.compare(m_tags[i], Qt::CaseInsensitive) == 0 && a.value != value)
                changed = true;
        bool found = false;
        for (const AttributeValue& a : copy->attributes)
            found |= a.tag.compare(m_tags[i], Qt::CaseInsensitive) == 0;
        changed |= !found;
        copy->setAttributeValue(m_tags[i], value);
    }
    if (changed)
        m_doc->replaceEntities({{m_id, copy}}, tr("Edit Attributes"));
    return true;
}

// ============================================================== WBLOCK

WblockDialog::WblockDialog(Document* doc, const Settings& initial, int selectedCount, QWidget* parent)
    : QDialog(parent)
    , m_doc(doc)
{
    setWindowTitle(tr("Write Block"));
    auto* layout = new QVBoxLayout(this);

    auto* source = new QGroupBox(tr("Source"), this);
    auto* sl = new QVBoxLayout(source);
    m_srcBlock = new QRadioButton(tr("Block:"), source);
    m_blocks = new QComboBox(source);
    for (const auto& [key, def] : m_doc->blocks())
        if (!def->name.startsWith(QLatin1Char('*')))
            m_blocks->addItem(def->name);
    auto* blockRow = new QHBoxLayout;
    blockRow->addWidget(m_srcBlock);
    blockRow->addWidget(m_blocks, 1);
    sl->addLayout(blockRow);
    m_srcDrawing = new QRadioButton(tr("Entire drawing"), source);
    sl->addWidget(m_srcDrawing);
    m_srcObjects = new QRadioButton(tr("Objects"), source);
    sl->addWidget(m_srcObjects);
    layout->addWidget(source);

    auto* row = new QHBoxLayout;
    auto* base = new QGroupBox(tr("Base point"), this);
    auto* bl = new QFormLayout(base);
    auto* pick = new QPushButton(tr("Pick point"), base);
    connect(pick, &QPushButton::clicked, this, [this] {
        m_pick = true;
        accept();
    });
    m_baseX = new QDoubleSpinBox(base);
    m_baseY = new QDoubleSpinBox(base);
    for (QDoubleSpinBox* s : {m_baseX, m_baseY}) {
        s->setDecimals(3);
        s->setRange(-1e9, 1e9);
        s->setMinimumWidth(140);
    }
    m_baseX->setValue(initial.base.x);
    m_baseY->setValue(initial.base.y);
    bl->addRow(pick);
    bl->addRow(tr("E:"), m_baseX);
    bl->addRow(tr("N:"), m_baseY);
    row->addWidget(base);

    auto* objects = new QGroupBox(tr("Objects"), this);
    auto* ol = new QVBoxLayout(objects);
    m_count = new QLabel(tr("%n object(s) selected", nullptr, selectedCount), objects);
    m_retain = new QRadioButton(tr("Retain"), objects);
    m_convert = new QRadioButton(tr("Convert to block"), objects);
    m_delete = new QRadioButton(tr("Delete from drawing"), objects);
    ol->addWidget(m_count);
    ol->addWidget(m_retain);
    ol->addWidget(m_convert);
    ol->addWidget(m_delete);
    ol->addStretch();
    row->addWidget(objects);
    layout->addLayout(row);

    auto* dest = new QGroupBox(tr("Destination"), this);
    auto* dl = new QHBoxLayout(dest);
    dl->addWidget(new QLabel(tr("File name and path:"), dest));
    m_path = new QLineEdit(initial.path, dest);
    m_path->setMinimumWidth(360);
    if (m_path->text().isEmpty())
        m_path->setText(QDir(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation))
                            .filePath(tr("new block") + QStringLiteral(".dxf")));
    auto* browse = new QPushButton(QStringLiteral("..."), dest);
    browse->setFixedWidth(32);
    connect(browse, &QPushButton::clicked, this, [this] {
        const QString p = QFileDialog::getSaveFileName(this, tr("Write Block"), m_path->text(), tr("Drawing (*.dxf)"));
        if (!p.isEmpty())
            m_path->setText(p);
    });
    dl->addWidget(m_path, 1);
    dl->addWidget(browse);
    layout->addWidget(dest);

    auto* box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(box, &QDialogButtonBox::accepted, this, [this] {
        if (m_path->text().trimmed().isEmpty())
            return;
        if (m_srcObjects->isChecked() && m_count->property("n").toInt() == 0) {
            QMessageBox::warning(this, windowTitle(), tr("Select the objects in the drawing before running WBLOCK."));
            return;
        }
        if (m_srcBlock->isChecked() && m_blocks->count() == 0)
            return;
        accept();
    });
    connect(box, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(box);

    m_count->setProperty("n", selectedCount);
    switch (initial.source) {
    case Source::Block: m_srcBlock->setChecked(true); break;
    case Source::Drawing: m_srcDrawing->setChecked(true); break;
    default: m_srcObjects->setChecked(true); break;
    }
    if (!initial.block.isEmpty())
        m_blocks->setCurrentText(initial.block);
    (initial.keep == Keep::Convert ? m_convert : initial.keep == Keep::Delete ? m_delete : m_retain)->setChecked(true);
    m_srcBlock->setEnabled(m_blocks->count() > 0);
    for (QRadioButton* r : {m_srcBlock, m_srcDrawing, m_srcObjects})
        connect(r, &QRadioButton::toggled, this, &WblockDialog::updateEnabled);
    connect(m_blocks, &QComboBox::currentTextChanged, this, [this](const QString& name) {
        if (m_srcBlock->isChecked())
            m_path->setText(QFileInfo(m_path->text()).dir().filePath(name + QStringLiteral(".dxf")));
    });
    updateEnabled();
}

void WblockDialog::updateEnabled()
{
    const bool objects = m_srcObjects->isChecked();
    m_blocks->setEnabled(m_srcBlock->isChecked());
    for (QWidget* w : std::initializer_list<QWidget*>{m_baseX, m_baseY, m_retain, m_convert, m_delete, m_count})
        w->setEnabled(objects);
    if (m_srcBlock->isChecked() && m_blocks->count() > 0)
        m_path->setText(QFileInfo(m_path->text()).dir().filePath(m_blocks->currentText() + QStringLiteral(".dxf")));
}

WblockDialog::Settings WblockDialog::settings() const
{
    Settings s;
    s.source = m_srcBlock->isChecked() ? Source::Block : m_srcDrawing->isChecked() ? Source::Drawing : Source::Objects;
    s.block = m_blocks->currentText();
    s.base = {m_baseX->value(), m_baseY->value()};
    s.keep = m_convert->isChecked() ? Keep::Convert : m_delete->isChecked() ? Keep::Delete : Keep::Retain;
    s.path = m_path->text().trimmed();
    if (!s.path.endsWith(QStringLiteral(".dxf"), Qt::CaseInsensitive))
        s.path += QStringLiteral(".dxf");
    return s;
}
