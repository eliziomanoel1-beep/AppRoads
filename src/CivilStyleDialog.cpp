#include "CivilStyleDialog.h"

#include "ColorDialog.h"
#include "Icons.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QRegularExpression>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTextBlock>
#include <QTextCursor>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTimer>
#include <QScrollArea>
#include <QTabWidget>
#include <QTableWidget>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>

using namespace civilstyle;

namespace {
enum Col { ColName, ColVisible, ColLayer, ColColor, ColLinetype, ColLtScale, ColLineweight, ColCount };

QString lwText(int lw) { return lineweightName(lw); }

void fillLinetypes(QComboBox* c, const QString& current)
{
    c->addItem(QStringLiteral("ByLayer"));
    c->addItem(QStringLiteral("ByBlock"));
    c->addItem(QStringLiteral("Continuous"));
    for (const LinetypeDef& l : linetypes())
        if (c->findText(l.name, Qt::MatchFixedString) < 0)
            c->addItem(l.name);
    int i = c->findText(current, Qt::MatchFixedString);
    if (i < 0) {
        c->addItem(current);
        i = c->count() - 1;
    }
    c->setCurrentIndex(i);
}

void fillLineweights(QComboBox* c, int current)
{
    for (int lw : {kLineweightByLayer, kLineweightByBlock, kLineweightDefault})
        c->addItem(lwText(lw), lw);
    for (int lw : standardLineweights())
        c->addItem(lwText(lw), lw);
    c->setCurrentIndex(std::max(0, c->findData(current)));
}

void setColorButton(QPushButton* b, const Color& c)
{
    b->setText(c.displayName());
    b->setIcon(c.isByLayer() || c.isByBlock() ? QIcon() : colorSwatch(c.toQColor()));
    b->setProperty("kind", int(c.kind));
    b->setProperty("index", c.index);
    b->setProperty("rgb", uint(c.rgb));
}

Color colorOfButton(const QPushButton* b)
{
    Color c;
    c.kind = Color::Kind(b->property("kind").toInt());
    c.index = b->property("index").toInt();
    c.rgb = QRgb(b->property("rgb").toUInt());
    return c;
}
} // namespace

// ---------------------------------------------------------------- um estilo

CivilStyleDialog::CivilStyleDialog(const Style& style, const QStringList& layers, const QStringList& takenNames,
                                   const std::map<QString, QStringList>& labelStyles, QWidget* parent)
    : QDialog(parent), m_style(style), m_taken(takenNames)
{
    const KindDef* kd = kindDef(style.kind);
    setWindowTitle(tr("%1 Style - %2").arg(kd ? civilstyle::tr(kd->label) : style.kind, style.name));
    auto* lay = new QVBoxLayout(this);
    auto* tabs = new QTabWidget(this);
    lay->addWidget(tabs);

    // ---- Information
    auto* info = new QWidget(tabs);
    auto* form = new QFormLayout(info);
    m_name = new QLineEdit(style.name, info);
    m_name->setReadOnly(style.name == kStandard);
    if (style.name == kStandard)
        m_name->setToolTip(tr("The Standard style cannot be renamed."));
    form->addRow(tr("Name:"), m_name);
    m_desc = new QLineEdit(style.desc, info);
    form->addRow(tr("Description:"), m_desc);
    form->addRow(tr("Object type:"), new QLabel(kd ? civilstyle::tr(kd->label) : style.kind, info));
    tabs->addTab(info, tr("Information"));

    // ---- Estilo de label: o texto, com campos.
    if (kd && kd->isLabel) {
        auto* content = new QWidget(tabs);
        auto* cl = new QVBoxLayout(content);
        cl->addWidget(new QLabel(tr("Label text. Fields between braces are replaced by the object's values; "
                                    "a line whose fields are all empty is left out. Click inside a field to change its format."),
                                 content));
        m_content = new QPlainTextEdit(style.content, content);
        m_content->setMinimumHeight(110);
        cl->addWidget(m_content);
        // Biblioteca de campos do tipo de label e o formato de cada campo (unidade, casas, sinal).
        auto* fbox = new QGroupBox(tr("Field library"), content);
        auto* fg = new QGridLayout(fbox);
        auto* fields = new QComboBox(fbox);
        for (const QString& f : kd->fields)
            fields->addItem(QStringLiteral("%1   {%2}").arg(fieldLabel(f), f), f);
        auto* format = new QComboBox(fbox);
        format->setEditable(false);
        auto* decimals = new QSpinBox(fbox);
        decimals->setRange(-1, 8);
        decimals->setSpecialValueText(tr("style default"));
        decimals->setValue(-1);
        auto* sign = new QCheckBox(tr("Always show the sign (+/-)"), fbox);
        auto* yesText = new QLineEdit(fbox);
        auto* noText = new QLineEdit(fbox);
        yesText->setPlaceholderText(tr("Yes"));
        noText->setPlaceholderText(tr("No"));
        auto* boolRow = new QWidget(fbox);
        auto* br = new QHBoxLayout(boolRow);
        br->setContentsMargins(0, 0, 0, 0);
        br->addWidget(new QLabel(tr("Text if yes:"), boolRow));
        br->addWidget(yesText, 1);
        br->addWidget(new QLabel(tr("if no:"), boolRow));
        br->addWidget(noText, 1);
        auto* insert = new QPushButton(tr("Insert"), fbox);
        auto* example = new QLabel(fbox);
        fg->addWidget(new QLabel(tr("Field:"), fbox), 0, 0);
        fg->addWidget(fields, 0, 1, 1, 3);
        fg->addWidget(new QLabel(tr("Format:"), fbox), 1, 0);
        fg->addWidget(format, 1, 1);
        fg->addWidget(new QLabel(tr("Decimals:"), fbox), 1, 2);
        fg->addWidget(decimals, 1, 3);
        fg->addWidget(sign, 2, 1, 1, 3);
        fg->addWidget(boolRow, 3, 0, 1, 4);
        fg->addWidget(example, 4, 0, 1, 3);
        fg->addWidget(insert, 4, 3);
        fg->setColumnStretch(1, 1);
        cl->addWidget(fbox);
        auto* tokenRange = new QObject(this); // guarda o trecho {campo} sob o cursor (propriedades from/to)
        auto token = [fields, format, decimals, sign, yesText, noText] {
            const QString f = fields->currentData().toString();
            const FieldType t = fieldType(f);
            QString fmt;
            if (t == FieldType::Bool) {
                if (!yesText->text().isEmpty() || !noText->text().isEmpty())
                    fmt = yesText->text() + QLatin1Char('/') + noText->text();
            } else {
                fmt = format->currentData().toString();
                if (sign->isChecked())
                    fmt.prepend(QLatin1Char('+'));
                if (decimals->value() >= 0 && fieldHasDecimals(t))
                    fmt += QStringLiteral(".%1").arg(decimals->value());
            }
            return QLatin1Char('{') + f + (fmt.isEmpty() ? QString() : QLatin1Char(':') + fmt) + QLatin1Char('}');
        };
        auto refreshExample = [this, token, example, kd, base = style] {
            const QString tk = token();
            // Durante a montagem da janela os outros campos ainda não existem: usa o estilo de entrada.
            Style s = m_ready ? this->style() : base;
            s.content = tk;
            FieldValues v;
            for (const QString& f : kd->fields)
                v[f] = sampleValue(f);
            example->setText(QStringLiteral("%1  →  %2").arg(tk, labelText(s, v)));
        };
        auto fieldChanged = [fields, format, decimals, sign, boolRow, refreshExample] {
            const FieldType t = fieldType(fields->currentData().toString());
            const QSignalBlocker b(format);
            format->clear();
            for (const auto& [code, label] : fieldFormats(t))
                format->addItem(label, code);
            format->setEnabled(format->count() > 1);
            format->setVisible(t != FieldType::Bool);
            decimals->setEnabled(fieldHasDecimals(t));
            sign->setVisible(fieldHasDecimals(t));
            boolRow->setVisible(t == FieldType::Bool);
            refreshExample();
        };
        QTimer::singleShot(0, this, [this, refreshExample] {
            m_ready = true;
            refreshExample();
        });
        connect(fields, &QComboBox::currentIndexChanged, this, fieldChanged);
        connect(format, &QComboBox::currentIndexChanged, this, refreshExample);
        connect(decimals, &QSpinBox::valueChanged, this, refreshExample);
        connect(sign, &QCheckBox::toggled, this, refreshExample);
        connect(yesText, &QLineEdit::textChanged, this, refreshExample);
        connect(noText, &QLineEdit::textChanged, this, refreshExample);
        fieldChanged();
        // Cursor dentro de um {campo}: carrega o campo e o formato para mudar (botão "Update field").
        connect(m_content, &QPlainTextEdit::cursorPositionChanged, this,
                [this, tokenRange, fields, format, decimals, sign, yesText, noText, insert, fieldChanged] {
                    const QTextCursor cur = m_content->textCursor();
                    const QString block = cur.block().text();
                    const int pos = cur.positionInBlock();
                    static const QRegularExpression rx(QStringLiteral("\\{([A-Za-z][A-Za-z0-9_]*)(?::([^}]*))?\\}"));
                    tokenRange->setProperty("from", -1);
                    for (auto it = rx.globalMatch(block); it.hasNext();) {
                        const auto m = it.next();
                        if (pos <= m.capturedStart() || pos >= m.capturedEnd())
                            continue;
                        const int i = fields->findData(m.captured(1));
                        if (i < 0)
                            break;
                        tokenRange->setProperty("from", cur.block().position() + int(m.capturedStart()));
                        tokenRange->setProperty("to", cur.block().position() + int(m.capturedEnd()));
                        {
                            const QSignalBlocker b(fields);
                            fields->setCurrentIndex(i);
                        }
                        fieldChanged();
                        QString fmt = m.captured(2);
                        const FieldType t = fieldType(m.captured(1));
                        if (t == FieldType::Bool) {
                            const qsizetype slash = fmt.indexOf(QLatin1Char('/'));
                            yesText->setText(slash < 0 ? QString() : fmt.left(slash));
                            noText->setText(slash < 0 ? QString() : fmt.mid(slash + 1));
                        } else {
                            sign->setChecked(fmt.startsWith(QLatin1Char('+')));
                            if (fmt.startsWith(QLatin1Char('+')))
                                fmt.remove(0, 1);
                            static const QRegularExpression dec(QStringLiteral("\\.(\\d)$"));
                            const auto d = dec.match(fmt);
                            decimals->setValue(d.hasMatch() ? d.captured(1).toInt() : -1);
                            if (d.hasMatch())
                                fmt.chop(2);
                            format->setCurrentIndex(std::max(0, format->findData(fmt)));
                        }
                        break;
                    }
                    insert->setText(tokenRange->property("from").toInt() >= 0 ? tr("Update field") : tr("Insert"));
                });
        connect(insert, &QPushButton::clicked, this, [this, token, tokenRange] {
            QTextCursor cur = m_content->textCursor();
            const int from = tokenRange->property("from").isValid() ? tokenRange->property("from").toInt() : -1;
            if (from >= 0) {
                cur.setPosition(from);
                cur.setPosition(tokenRange->property("to").toInt(), QTextCursor::KeepAnchor);
            }
            cur.insertText(token());
            m_content->setTextCursor(cur);
            m_content->setFocus();
        });
        auto* preview = new QLabel(content);
        preview->setWordWrap(true);
        cl->addWidget(preview);
        auto update = [this, preview, kd] {
            // Prévia com valores de exemplo.
            FieldValues sample;
            for (const QString& f : kd->fields)
                sample[f] = sampleValue(f);
            Style s = this->style();
            preview->setText(tr("Example:") + QStringLiteral("<br><b style=\"white-space:pre\">")
                             + labelText(s, sample).toHtmlEscaped().replace(QLatin1String("\n"), QLatin1String("<br>")) + QStringLiteral("</b>"));
        };
        connect(m_content, &QPlainTextEdit::textChanged, this, update);
        cl->addStretch();
        tabs->addTab(content, tr("Text"));
        tabs->setCurrentWidget(content); // estilo de label: abre no texto
        QTimer::singleShot(0, this, update);
    }

    // ---- Estilo de objeto: os estilos de label de cada lugar.
    if (kd && !kd->labelSlots.empty()) {
        auto* lab = new QWidget(tabs);
        auto* lf = new QFormLayout(lab);
        lf->addRow(new QLabel(tr("Label style of each label of the object (<none> = no label):"), lab));
        for (const LabelSlot& sl : kd->labelSlots) {
            auto* combo = new QComboBox(lab);
            combo->addItem(tr("<none>"), kNoLabel);
            const auto names = labelStyles.find(sl.labelKind);
            for (const QString& n : names == labelStyles.end() ? QStringList{kStandard} : names->second)
                combo->addItem(n, n);
            const auto cur = style.labels.find(sl.key);
            const QString value = cur == style.labels.end() ? kStandard : cur->second;
            int i = combo->findData(value.isEmpty() ? kNoLabel : value);
            if (i < 0) {
                combo->addItem(value, value);
                i = combo->count() - 1;
            }
            combo->setCurrentIndex(i);
            lf->addRow(civilstyle::tr(sl.label) + QLatin1Char(':'), combo);
            m_slots[sl.key] = combo;
        }
        tabs->addTab(lab, tr("Labels"));
    }

    // ---- Display: um componente por linha.
    auto* display = new QWidget(tabs);
    auto* dl = new QVBoxLayout(display);
    auto* viewRow = new QHBoxLayout;
    viewRow->addWidget(new QLabel(tr("View direction:"), display));
    auto* viewCombo = new QComboBox(display);
    for (const QString& v : viewsOf(style.kind))
        viewCombo->addItem(viewLabel(v), v);
    viewRow->addWidget(viewCombo);
    viewRow->addStretch();
    dl->addLayout(viewRow);
    dl->addWidget(new QLabel(tr("Component display:"), display));
    m_table = new QTableWidget(int(style.components.size()), ColCount, display);
    m_table->setHorizontalHeaderLabels({tr("Component"), tr("Visible"), tr("Layer"), tr("Color"), tr("Linetype"), tr("LT Scale"), tr("Lineweight")});
    m_table->verticalHeader()->hide();
    m_table->setSelectionMode(QAbstractItemView::NoSelection);
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setStretchLastSection(true);
    for (int r = 0; r < int(style.components.size()); ++r) {
        const Component& c = style.components[size_t(r)];
        QString label = c.key, view = QStringLiteral("plan");
        if (kd)
            for (const ComponentDef& d : kd->components)
                if (d.key == c.key) {
                    label = civilstyle::tr(d.label);
                    view = d.view;
                }
        auto* nameItem = new QTableWidgetItem(label);
        nameItem->setFlags(Qt::ItemIsEnabled);
        nameItem->setData(Qt::UserRole, c.key);
        nameItem->setData(Qt::UserRole + 1, view);
        m_table->setItem(r, ColName, nameItem);
        auto* holder = new QWidget(m_table);
        auto* hl = new QHBoxLayout(holder);
        hl->setContentsMargins(0, 0, 0, 0);
        auto* vis = new QCheckBox(holder);
        vis->setChecked(c.visible);
        hl->addWidget(vis, 0, Qt::AlignCenter);
        m_table->setCellWidget(r, ColVisible, holder);
        auto* layer = new QComboBox(m_table);
        layer->addItems(layers);
        if (layer->findText(c.props.layer, Qt::MatchFixedString) < 0)
            layer->addItem(c.props.layer);
        layer->setCurrentIndex(layer->findText(c.props.layer, Qt::MatchFixedString));
        m_table->setCellWidget(r, ColLayer, layer);
        auto* color = new QPushButton(m_table);
        color->setFlat(true);
        setColorButton(color, c.props.color);
        connect(color, &QPushButton::clicked, this, [this, color] {
            Color col = colorOfButton(color);
            if (ColorDialog::choose(col, true, this))
                setColorButton(color, col);
        });
        m_table->setCellWidget(r, ColColor, color);
        auto* lt = new QComboBox(m_table);
        fillLinetypes(lt, c.props.linetype);
        m_table->setCellWidget(r, ColLinetype, lt);
        auto* lts = new QDoubleSpinBox(m_table);
        lts->setRange(0.001, 100000);
        lts->setDecimals(3);
        lts->setValue(c.props.linetypeScale);
        m_table->setCellWidget(r, ColLtScale, lts);
        auto* lw = new QComboBox(m_table);
        fillLineweights(lw, c.props.lineweight);
        m_table->setCellWidget(r, ColLineweight, lw);
    }
    m_table->setMinimumSize(760, 300);
    dl->addWidget(m_table);
    auto showView = [this, viewCombo] {
        const QString v = viewCombo->currentData().toString();
        for (int r = 0; r < m_table->rowCount(); ++r)
            m_table->setRowHidden(r, m_table->item(r, ColName)->data(Qt::UserRole + 1).toString() != v);
    };
    connect(viewCombo, &QComboBox::currentIndexChanged, this, showView);
    showView();
    tabs->addTab(display, tr("Display"));

    // ---- Settings: parâmetros do tipo.
    if (kd && !kd->params.empty()) {
        auto* settings = new QWidget(tabs);
        auto* sf = new QFormLayout(settings);
        for (const ParamDef& p : kd->params) {
            const double v = style.param(p.key);
            if (!p.choices.isEmpty()) {
                auto* combo = new QComboBox(settings);
                for (const QString& ch : p.choices)
                    combo->addItem(civilstyle::tr(ch.toUtf8().constData()));
                combo->setCurrentIndex(std::clamp(int(std::llround(v)), 0, int(p.choices.size()) - 1));
                sf->addRow(civilstyle::tr(p.label) + QLatin1Char(':'), combo);
                m_paramGetters[p.key] = [combo] { return double(combo->currentIndex()); };
            } else {
                auto* spin = new QDoubleSpinBox(settings);
                spin->setRange(p.min, p.max);
                spin->setDecimals(p.decimals);
                spin->setValue(v);
                sf->addRow(civilstyle::tr(p.label) + QLatin1Char(':'), spin);
                m_paramGetters[p.key] = [spin] { return spin->value(); };
            }
        }
        tabs->addTab(settings, tr("Settings"));
    }

    // ---- Summary
    m_summary = new QTreeWidget(tabs);
    m_summary->setHeaderLabels({tr("Property"), tr("Value")});
    m_summary->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    tabs->addTab(m_summary, tr("Summary"));
    connect(tabs, &QTabWidget::currentChanged, this, [this, tabs](int i) {
        if (tabs->widget(i) == m_summary)
            fillSummary();
    });

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    lay->addWidget(buttons);
}

Style CivilStyleDialog::style() const
{
    Style s = m_style;
    s.name = m_name->text().trimmed();
    s.desc = m_desc->text().trimmed();
    for (int r = 0; r < m_table->rowCount(); ++r) {
        Component* c = s.component(m_table->item(r, ColName)->data(Qt::UserRole).toString());
        if (!c)
            continue;
        c->visible = m_table->cellWidget(r, ColVisible)->findChild<QCheckBox*>()->isChecked();
        c->props.layer = static_cast<QComboBox*>(m_table->cellWidget(r, ColLayer))->currentText();
        c->props.color = colorOfButton(static_cast<QPushButton*>(m_table->cellWidget(r, ColColor)));
        c->props.linetype = static_cast<QComboBox*>(m_table->cellWidget(r, ColLinetype))->currentText();
        c->props.linetypeScale = static_cast<QDoubleSpinBox*>(m_table->cellWidget(r, ColLtScale))->value();
        c->props.lineweight = static_cast<QComboBox*>(m_table->cellWidget(r, ColLineweight))->currentData().toInt();
    }
    for (const auto& [k, get] : m_paramGetters)
        s.params[k] = get();
    if (m_content)
        s.content = m_content->toPlainText();
    for (const auto& [k, combo] : m_slots)
        s.labels[k] = combo->currentData().toString();
    return s;
}

void CivilStyleDialog::accept()
{
    const QString n = m_name->text().trimmed();
    if (n.isEmpty()) {
        QMessageBox::warning(this, windowTitle(), tr("Type a name for the style."));
        return;
    }
    for (const QString& t : m_taken)
        if (t.compare(n, Qt::CaseInsensitive) == 0) {
            QMessageBox::warning(this, windowTitle(), tr("There is already a style named \"%1\".").arg(n));
            return;
        }
    QDialog::accept();
}

void CivilStyleDialog::fillSummary()
{
    m_summary->clear();
    const Style s = style();
    const KindDef* kd = kindDef(s.kind);
    auto* gen = new QTreeWidgetItem(m_summary, {tr("General")});
    new QTreeWidgetItem(gen, {tr("Name"), s.name});
    new QTreeWidgetItem(gen, {tr("Description"), s.desc});
    gen->setExpanded(true);
    for (const Component& c : s.components) {
        QString label = c.key;
        if (kd)
            for (const ComponentDef& d : kd->components)
                if (d.key == c.key)
                    label = viewLabel(d.view) + QStringLiteral(": ") + civilstyle::tr(d.label);
        auto* it = new QTreeWidgetItem(m_summary, {label, c.visible ? tr("Visible") : tr("Hidden")});
        new QTreeWidgetItem(it, {tr("Layer"), c.props.layer});
        new QTreeWidgetItem(it, {tr("Color"), c.props.color.displayName()});
        new QTreeWidgetItem(it, {tr("Linetype"), c.props.linetype});
        new QTreeWidgetItem(it, {tr("LT Scale"), QString::number(c.props.linetypeScale)});
        new QTreeWidgetItem(it, {tr("Lineweight"), lwText(c.props.lineweight)});
    }
    if (kd && !kd->params.empty()) {
        auto* set = new QTreeWidgetItem(m_summary, {tr("Settings")});
        for (const ParamDef& p : kd->params) {
            const double v = s.param(p.key);
            const QString value = !p.choices.isEmpty() ? civilstyle::tr(p.choices.value(int(std::llround(v))).toUtf8().constData())
                                                       : QString::number(v, 'f', p.decimals);
            new QTreeWidgetItem(set, {civilstyle::tr(p.label), value});
        }
        set->setExpanded(true);
    }
}

// ---------------------------------------------------------------- gerenciador

CivilStylesDialog::CivilStylesDialog(std::vector<Style> styles, const QStringList& layers, Usage usage, const QString& selectKind,
                                     QWidget* parent)
    : QDialog(parent), m_styles(std::move(styles)), m_layers(layers), m_usage(std::move(usage))
{
    setWindowTitle(tr("Civil Object Styles"));
    auto* lay = new QHBoxLayout(this);
    auto* left = new QVBoxLayout;
    m_tree = new QTreeWidget(this);
    m_tree->setHeaderLabels({tr("Style"), tr("Used by")});
    m_tree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_tree->setMinimumSize(380, 380);
    m_tree->setIconSize(QSize(18, 18));
    left->addWidget(m_tree, 1);
    m_info = new QLabel(this);
    m_info->setWordWrap(true);
    m_info->setMinimumHeight(48);
    left->addWidget(m_info);
    lay->addLayout(left, 1);
    auto* right = new QVBoxLayout;
    auto* bNew = new QPushButton(tr("New..."), this);
    auto* bCopy = new QPushButton(tr("Copy..."), this);
    auto* bEdit = new QPushButton(tr("Edit..."), this);
    auto* bDel = new QPushButton(tr("Delete"), this);
    for (QPushButton* b : {bNew, bCopy, bEdit, bDel})
        right->addWidget(b);
    right->addStretch();
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, Qt::Vertical, this);
    right->addWidget(buttons);
    lay->addLayout(right);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(bNew, &QPushButton::clicked, this, [this] { create(false); });
    connect(bCopy, &QPushButton::clicked, this, [this] { create(true); });
    connect(bEdit, &QPushButton::clicked, this, [this] {
        if (current() >= 0)
            editAt(current());
    });
    connect(bDel, &QPushButton::clicked, this, &CivilStylesDialog::removeCurrent);
    connect(m_tree, &QTreeWidget::itemDoubleClicked, this, [this] {
        if (current() >= 0)
            editAt(current());
    });
    connect(m_tree, &QTreeWidget::currentItemChanged, this, &CivilStylesDialog::showCurrent);
    rebuild(selectKind, QString());
}

void CivilStylesDialog::rebuild(const QString& kind, const QString& name)
{
    m_tree->clear();
    QTreeWidgetItem* select = nullptr;
    QTreeWidgetItem* labelsRoot = nullptr;
    for (const KindDef& k : kinds()) {
        if (k.isLabel && !labelsRoot) {
            labelsRoot = new QTreeWidgetItem(m_tree, {tr("Label Styles")});
            labelsRoot->setIcon(0, Icons::get(QStringLiteral("text")));
            QFont f = labelsRoot->font(0);
            f.setBold(true);
            labelsRoot->setFont(0, f);
            labelsRoot->setExpanded(isLabelKind(kind));
        }
        auto* group = k.isLabel ? new QTreeWidgetItem(labelsRoot, {civilstyle::tr(k.label)}) : new QTreeWidgetItem(m_tree, {civilstyle::tr(k.label)});
        group->setIcon(0, Icons::get(QString::fromLatin1(k.icon)));
        group->setData(0, Qt::UserRole + 1, k.kind);
        QFont f = group->font(0);
        f.setBold(true);
        group->setFont(0, f);
        for (int i = 0; i < int(m_styles.size()); ++i) {
            const Style& s = m_styles[size_t(i)];
            if (s.kind != k.kind)
                continue;
            const int n = m_usage ? m_usage(s.kind, original(s.kind, s.name)) : 0;
            auto* it = new QTreeWidgetItem(group, {s.name, n ? (k.isLabel ? tr("%n style(s)", nullptr, n) : tr("%n object(s)", nullptr, n)) : QString()});
            it->setData(0, Qt::UserRole, i);
            it->setData(0, Qt::UserRole + 1, k.kind);
            it->setToolTip(0, s.desc);
            if (s.kind == kind && (name.isEmpty() ? s.name == kStandard : s.name == name))
                select = it;
        }
        group->setExpanded(kind.isEmpty() || kind == k.kind);
        if (!select && kind == k.kind)
            select = group;
    }
    if (select)
        m_tree->setCurrentItem(select);
    showCurrent();
}

QString CivilStylesDialog::original(const QString& kind, const QString& name) const
{
    for (const auto& [key, now] : m_renamed)
        if (key.first == kind && now == name)
            return key.second;
    return name;
}

int CivilStylesDialog::current() const
{
    const QTreeWidgetItem* it = m_tree->currentItem();
    return it && it->data(0, Qt::UserRole).isValid() ? it->data(0, Qt::UserRole).toInt() : -1;
}

QString CivilStylesDialog::currentKind() const
{
    const QTreeWidgetItem* it = m_tree->currentItem();
    return it ? it->data(0, Qt::UserRole + 1).toString() : QString();
}

void CivilStylesDialog::showCurrent()
{
    const int i = current();
    if (i < 0) {
        m_info->setText(tr("Choose a style. New creates a style for the chosen object type; Copy starts from the chosen style."));
        return;
    }
    const Style& s = m_styles[size_t(i)];
    m_info->setText(QStringLiteral("<b>%1</b><br>%2").arg(s.name.toHtmlEscaped(), s.desc.toHtmlEscaped()));
}

bool CivilStylesDialog::editAt(int index)
{
    Style s = m_styles[size_t(index)];
    QStringList taken;
    for (int i = 0; i < int(m_styles.size()); ++i)
        if (i != index && m_styles[size_t(i)].kind == s.kind)
            taken << m_styles[size_t(i)].name;
    CivilStyleDialog dlg(s, m_layers, taken, labelNames(m_styles), this);
    if (dlg.exec() != QDialog::Accepted)
        return false;
    const Style edited = dlg.style();
    if (edited.name != s.name) {
        // Renomeado: os objetos que usavam o nome antigo passam para o novo.
        m_renamed[{s.kind, original(s.kind, s.name)}] = edited.name;
        // Estilo de label renomeado: os estilos de objeto que o usam passam para o nome novo.
        if (isLabelKind(s.kind))
            for (Style& o : m_styles)
                if (const KindDef* k = kindDef(o.kind))
                    for (const LabelSlot& sl : k->labelSlots)
                        if (sl.labelKind == s.kind && o.labels.count(sl.key) && o.labels[sl.key] == s.name)
                            o.labels[sl.key] = edited.name;
    }
    m_styles[size_t(index)] = edited;
    rebuild(edited.kind, edited.name);
    return true;
}

void CivilStylesDialog::create(bool copy)
{
    const QString kind = currentKind();
    if (kind.isEmpty())
        return;
    Style base = copy && current() >= 0 ? m_styles[size_t(current())] : standard(kind);
    QStringList taken;
    for (const Style& s : m_styles)
        if (s.kind == kind)
            taken << s.name;
    QString name = copy ? tr("%1 (copy)").arg(base.name) : tr("New Style");
    for (int n = 2; taken.contains(name, Qt::CaseInsensitive); ++n)
        name = (copy ? tr("%1 (copy)").arg(base.name) : tr("New Style")) + QStringLiteral(" %1").arg(n);
    base.name = name;
    if (!copy)
        base.desc.clear();
    CivilStyleDialog dlg(base, m_layers, taken, labelNames(m_styles), this);
    if (dlg.exec() != QDialog::Accepted)
        return;
    const Style s = dlg.style();
    m_styles.push_back(s);
    rebuild(s.kind, s.name);
}

void CivilStylesDialog::removeCurrent()
{
    const int i = current();
    if (i < 0)
        return;
    const Style s = m_styles[size_t(i)];
    if (s.name == kStandard) {
        QMessageBox::information(this, windowTitle(), tr("The Standard style cannot be deleted."));
        return;
    }
    if (const int n = m_usage ? m_usage(s.kind, original(s.kind, s.name)) : 0) {
        QMessageBox::information(this, windowTitle(),
                                 tr("\"%1\" is used by %n object(s). Change their style before deleting it.", nullptr, n).arg(s.name));
        return;
    }
    m_styles.erase(m_styles.begin() + i);
    rebuild(s.kind, QString());
}
