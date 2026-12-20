#include "TextStyleDialog.h"
#include "Theme.h"

#include "Document.h"
#include "Geometry.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFontComboBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>

#include <cmath>

namespace {
bool same(const QString& a, const QString& b) { return a.compare(b, Qt::CaseInsensitive) == 0; }
}

TextStyleDialog::TextStyleDialog(Document* doc, QWidget* parent)
    : QDialog(parent)
    , m_doc(doc)
{
    setWindowTitle(tr("Text Style"));
    resize(680, 400);
    auto* layout = new QVBoxLayout(this);
    m_currentLabel = new QLabel(this);
    layout->addWidget(m_currentLabel);

    auto* body = new QHBoxLayout;
    auto* left = new QVBoxLayout;
    left->addWidget(new QLabel(tr("Styles:"), this));
    m_list = new QListWidget(this);
    m_list->setMinimumWidth(170);
    left->addWidget(m_list, 1);
    body->addLayout(left);

    auto* middle = new QVBoxLayout;
    auto* fontBox = new QGroupBox(tr("Font"), this);
    auto* ff = new QFormLayout(fontBox);
    m_font = new QFontComboBox(fontBox);
    m_font->setFontFilters(QFontComboBox::ScalableFonts);
    m_fontStyle = new QComboBox(fontBox);
    m_fontStyle->addItems({tr("Regular"), tr("Bold"), tr("Italic"), tr("Bold Italic")});
    ff->addRow(tr("Font Name:"), m_font);
    ff->addRow(tr("Font Style:"), m_fontStyle);
    middle->addWidget(fontBox);

    auto* sizeBox = new QGroupBox(tr("Size"), this);
    auto* sf = new QFormLayout(sizeBox);
    m_height = new QDoubleSpinBox(sizeBox);
    m_height->setDecimals(4);
    m_height->setRange(0.0, 1e6);
    m_height->setToolTip(tr("0 = the TEXT command asks for the height"));
    sf->addRow(tr("Height:"), m_height);
    middle->addWidget(sizeBox);

    auto* effects = new QGroupBox(tr("Effects"), this);
    auto* ef = new QFormLayout(effects);
    m_width = new QDoubleSpinBox(effects);
    m_width->setDecimals(4);
    m_width->setRange(0.01, 100.0);
    m_width->setSingleStep(0.05);
    m_oblique = new QDoubleSpinBox(effects);
    m_oblique->setDecimals(2);
    m_oblique->setRange(-85.0, 85.0);
    ef->addRow(tr("Width Factor:"), m_width);
    ef->addRow(tr("Oblique Angle:"), m_oblique);
    middle->addWidget(effects);
    m_preview = new QLabel(QStringLiteral("AaBb123"), this);
    m_preview->setMinimumHeight(60);
    m_preview->setAlignment(Qt::AlignCenter);
    Theme::setStyleSheet(m_preview, QStringLiteral("background: #0D1320; border: 1px solid #26324A; color: #E6EDF7;"));
    middle->addWidget(m_preview);
    middle->addStretch();
    body->addLayout(middle, 1);

    auto* buttons = new QVBoxLayout;
    auto add = [&](const QString& text, auto slot) {
        auto* b = new QPushButton(text, this);
        connect(b, &QPushButton::clicked, this, slot);
        buttons->addWidget(b);
    };
    add(tr("Set Current"), [this] {
        if (row() >= 0) {
            m_current = m_styles[size_t(row())].name;
            rebuildList();
        }
    });
    add(tr("New..."), [this] { newStyle(); });
    add(tr("Rename..."), [this] { renameStyle(); });
    add(tr("Delete"), [this] { deleteStyle(); });
    buttons->addStretch();
    body->addLayout(buttons);
    layout->addLayout(body, 1);

    auto* box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel | QDialogButtonBox::Apply, this);
    connect(box, &QDialogButtonBox::accepted, this, [this] {
        if (apply())
            accept();
    });
    connect(box, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(box->button(QDialogButtonBox::Apply), &QPushButton::clicked, this, [this] {
        if (apply())
            load();
    });
    layout->addWidget(box);

    connect(m_list, &QListWidget::currentRowChanged, this, &TextStyleDialog::showStyle);
    connect(m_font, &QFontComboBox::currentFontChanged, this, &TextStyleDialog::editChanged);
    connect(m_fontStyle, &QComboBox::currentIndexChanged, this, &TextStyleDialog::editChanged);
    for (QDoubleSpinBox* s : {m_height, m_width, m_oblique})
        connect(s, &QDoubleSpinBox::valueChanged, this, &TextStyleDialog::editChanged);
    load();
}

void TextStyleDialog::load()
{
    m_styles = m_doc->textStyles();
    m_original.clear();
    for (const TextStyle& s : m_styles)
        m_original.push_back(s.name);
    m_current = m_doc->currentTextStyle();
    rebuildList();
}

void TextStyleDialog::rebuildList()
{
    const int keep = std::max(0, row());
    m_updating = true;
    m_list->clear();
    for (const TextStyle& s : m_styles)
        m_list->addItem(same(s.name, m_current) ? s.name + QStringLiteral("   ✔") : s.name);
    m_updating = false;
    m_list->setCurrentRow(std::min(keep, m_list->count() - 1));
    m_currentLabel->setText(tr("Current text style: %1").arg(m_current));
    showStyle();
}

int TextStyleDialog::row() const { return m_list ? m_list->currentRow() : -1; }

void TextStyleDialog::showStyle()
{
    if (m_updating || row() < 0)
        return;
    const TextStyle& s = m_styles[size_t(row())];
    m_updating = true;
    m_font->setCurrentFont(QFont(s.font));
    m_fontStyle->setCurrentIndex((s.bold ? 1 : 0) + (s.italic ? 2 : 0));
    m_height->setValue(s.height);
    m_width->setValue(s.widthFactor);
    m_oblique->setValue(s.oblique * 180.0 / kPi);
    m_updating = false;
    updatePreview();
}

void TextStyleDialog::editChanged()
{
    if (m_updating || row() < 0)
        return;
    TextStyle& s = m_styles[size_t(row())];
    s.font = m_font->currentFont().family();
    s.bold = m_fontStyle->currentIndex() & 1;
    s.italic = m_fontStyle->currentIndex() & 2;
    s.height = m_height->value();
    s.widthFactor = m_width->value();
    s.oblique = m_oblique->value() * kPi / 180.0;
    updatePreview();
}

void TextStyleDialog::updatePreview()
{
    if (row() < 0)
        return;
    const TextStyle& s = m_styles[size_t(row())];
    QFont f(s.font);
    f.setPixelSize(30);
    f.setBold(s.bold);
    f.setItalic(s.italic || std::abs(s.oblique) > 1e-9);
    f.setStretch(std::clamp(int(std::lround(s.widthFactor * 100)), 1, 4000));
    m_preview->setFont(f);
}

void TextStyleDialog::newStyle()
{
    int n = 1;
    auto taken = [&](const QString& name) {
        return std::any_of(m_styles.begin(), m_styles.end(), [&](const TextStyle& s) { return same(s.name, name); });
    };
    while (taken(tr("style%1").arg(n)))
        ++n;
    bool ok = false;
    const QString name = QInputDialog::getText(this, tr("New Text Style"), tr("Style Name:"), QLineEdit::Normal,
                                               tr("style%1").arg(n), &ok).trimmed();
    if (!ok || name.isEmpty())
        return;
    if (!isValidName(name) || taken(name)) {
        QMessageBox::warning(this, windowTitle(), tr("Invalid or repeated name."));
        return;
    }
    TextStyle s = row() >= 0 ? m_styles[size_t(row())] : TextStyle();
    s.name = name;
    m_styles.push_back(s);
    m_original.push_back(QString());
    m_current = name; // como no CAD: o novo estilo fica atual
    m_list->setCurrentRow(-1);
    rebuildList();
    m_list->setCurrentRow(int(m_styles.size()) - 1);
}

void TextStyleDialog::renameStyle()
{
    const int r = row();
    if (r < 0)
        return;
    if (same(m_styles[size_t(r)].name, QStringLiteral("Standard"))) {
        QMessageBox::information(this, windowTitle(), tr("The Standard style cannot be renamed."));
        return;
    }
    bool ok = false;
    const QString name = QInputDialog::getText(this, tr("Rename"), tr("New name:"), QLineEdit::Normal,
                                               m_styles[size_t(r)].name, &ok).trimmed();
    if (!ok || name.isEmpty() || name == m_styles[size_t(r)].name)
        return;
    for (size_t i = 0; i < m_styles.size(); ++i)
        if (int(i) != r && same(m_styles[i].name, name)) {
            QMessageBox::warning(this, windowTitle(), tr("Invalid or repeated name."));
            return;
        }
    if (!isValidName(name)) {
        QMessageBox::warning(this, windowTitle(), tr("Invalid or repeated name."));
        return;
    }
    if (same(m_current, m_styles[size_t(r)].name))
        m_current = name;
    m_styles[size_t(r)].name = name;
    rebuildList();
}

void TextStyleDialog::deleteStyle()
{
    const int r = row();
    if (r < 0)
        return;
    const TextStyle& s = m_styles[size_t(r)];
    if (same(s.name, QStringLiteral("Standard")) || same(s.name, m_current)) {
        QMessageBox::information(this, windowTitle(), tr("The Standard style and the current style cannot be deleted."));
        return;
    }
    if (!m_original[size_t(r)].isEmpty() && m_doc->isTextStyleUsed(m_original[size_t(r)])) {
        QMessageBox::information(this, windowTitle(), tr("This style is used by texts in the drawing and cannot be deleted."));
        return;
    }
    m_styles.erase(m_styles.begin() + r);
    m_original.erase(m_original.begin() + r);
    rebuildList();
}

bool TextStyleDialog::apply()
{
    std::map<QString, QString> renames;
    for (size_t i = 0; i < m_styles.size(); ++i)
        if (!m_original[i].isEmpty() && m_original[i] != m_styles[i].name)
            renames[m_original[i]] = m_styles[i].name;
    if (m_styles == m_doc->textStyles() && renames.empty()) {
        m_doc->setCurrentTextStyle(m_current);
        return true;
    }
    if (!m_doc->setTextStyles(m_styles, m_current, renames, tr("Text Style"))) {
        QMessageBox::warning(this, windowTitle(), tr("Could not apply the styles."));
        return false;
    }
    return true;
}
