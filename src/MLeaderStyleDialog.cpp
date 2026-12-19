#include "MLeaderStyleDialog.h"

#include "DimStyleDialog.h"
#include "Document.h"
#include "StyleManagerDialog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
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
    int want = current.isByBlock() ? -1 : current.isByLayer() ? 0 : current.index;
    if (box->findData(want) < 0)
        box->addItem(current.displayName(), want);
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

} // namespace

QPixmap mleaderStylePreview(const MLeaderStyle& style, const Document* doc, const QSize& size)
{
    MLeaderEntity ml;
    if (doc)
        doc->applyMLeaderStyle(ml, style);
    else
        ml.style = style;
    ml.text = QCoreApplication::translate("MLeaderStyleDialog", "Default Text");
    const double u = std::max(style.textHeight, 1e-6) * std::max(style.scale, 1e-9) * 3.0;
    ml.leaders = {{{0, 0}, {2.0 * u, 2.0 * u}}};
    if (style.maxPoints == 2)
        ml.leaders = {{{0, 0}}};
    const double dog = style.landing ? style.doglegLength * std::max(style.scale, 1e-9) : 0.0;
    ml.direction = 1;
    ml.contentPoint = (style.maxPoints == 2 ? WorldPoint{2.0 * u, 2.0 * u} : WorldPoint{3.0 * u, 2.0 * u}) + WorldPoint{dog, 0};
    QPixmap pix(size);
    pix.fill(Qt::white);
    Box box;
    std::vector<Segment> segs;
    ml.segments(segs, 1.0 / u);
    for (const Segment& s : segs) {
        box.add(s.a);
        box.add(s.b);
    }
    std::vector<TextPlacement> texts;
    ml.texts(texts);
    box.add(ml.textTopLeft());
    box.add(ml.textTopLeft() + WorldPoint{ml.textWidth(), -ml.textBlockHeight()});
    box.add(WorldPoint{0, 0});
    if (!box.valid())
        return pix;
    const double margin = 16.0;
    const double k = std::min((size.width() - 2 * margin) / std::max(box.maxX - box.minX, 1e-9),
                              (size.height() - 2 * margin) / std::max(box.maxY - box.minY, 1e-9));
    const double ox = (size.width() - (box.maxX - box.minX) * k) / 2.0, oy = (size.height() - (box.maxY - box.minY) * k) / 2.0;
    const QTransform world(k, 0, 0, -k, ox - box.minX * k, size.height() - oy + box.minY * k);
    QPainter p(&pix);
    p.setRenderHint(QPainter::Antialiasing);
    paintAnnotationParts(p, world, k, *ml.parts());
    return pix;
}

MLeaderStyleEditDialog::MLeaderStyleEditDialog(const MLeaderStyle& style, const Document* doc, QWidget* parent)
    : QDialog(parent), m_doc(doc), m_style(style)
{
    setWindowTitle(tr("Modify Multileader Style: %1").arg(style.name));
    auto* layout = new QHBoxLayout(this);
    auto* tabs = new QTabWidget;
    auto* leftColumn = new QVBoxLayout;
    leftColumn->addWidget(tabs);
    layout->addLayout(leftColumn, 1);

    // Formato da chamada
    auto* format = new QWidget;
    auto* ff = new QFormLayout(format);
    ff->addRow(new QLabel(tr("<b>General</b>")));
    m_type = new QComboBox;
    m_type->addItems({tr("None"), tr("Straight"), tr("Spline")});
    m_type->setCurrentIndex(std::clamp(style.leaderType, 0, 2));
    ff->addRow(tr("Type:"), m_type);
    m_color = new QComboBox;
    fillColors(m_color, style.leaderColor);
    ff->addRow(tr("Color:"), m_color);
    ff->addRow(new QLabel(tr("<b>Arrowhead</b>")));
    m_arrow = new QComboBox;
    const QStringList names = DimStyle::arrowNames(), labels = DimStyle::arrowLabels();
    for (qsizetype i = 0; i < names.size(); ++i)
        m_arrow->addItem(labels.value(i, names[i]), names[i]);
    m_arrow->setCurrentIndex(std::max(0, m_arrow->findData(style.arrow.toUpper())));
    ff->addRow(tr("Symbol:"), m_arrow);
    m_arrowSize = spin(style.arrowSize);
    ff->addRow(tr("Size:"), m_arrowSize);
    tabs->addTab(format, tr("Leader Format"));

    // Estrutura da chamada
    auto* structure = new QWidget;
    auto* sf = new QFormLayout(structure);
    sf->addRow(new QLabel(tr("<b>Constraints</b>")));
    m_limitPoints = new QCheckBox(tr("Maximum leader points"));
    m_limitPoints->setChecked(style.maxPoints != 0);
    m_maxPoints = new QSpinBox;
    m_maxPoints->setRange(2, 99);
    m_maxPoints->setValue(style.maxPoints == 0 ? 2 : style.maxPoints);
    sf->addRow(m_limitPoints, m_maxPoints);
    m_first = spin(style.firstAngle * 180.0 / kPi, 90.0, 0);
    sf->addRow(tr("First segment angle (0 = free):"), m_first);
    m_second = spin(style.secondAngle * 180.0 / kPi, 90.0, 0);
    sf->addRow(tr("Second segment angle (0 = free):"), m_second);
    sf->addRow(new QLabel(tr("<b>Landing settings</b>")));
    m_landing = new QCheckBox(tr("Automatically include landing"));
    m_landing->setChecked(style.landing);
    sf->addRow(m_landing);
    m_dogleg = spin(style.doglegLength);
    sf->addRow(tr("Set landing distance:"), m_dogleg);
    sf->addRow(new QLabel(tr("<b>Scale</b>")));
    m_scale = spin(style.scale, 100000.0);
    sf->addRow(tr("Specify scale:"), m_scale);
    tabs->addTab(structure, tr("Leader Structure"));

    // Conteúdo
    auto* content = new QWidget;
    auto* cf = new QFormLayout(content);
    m_content = new QComboBox;
    m_content->addItems({tr("None"), tr("Block"), tr("Mtext")});
    m_content->setCurrentIndex(std::clamp(style.contentType, 0, 2));
    cf->addRow(tr("Multileader type:"), m_content);
    cf->addRow(new QLabel(tr("<b>Text options</b>")));
    m_textStyle = new QComboBox;
    if (doc)
        for (const TextStyle& t : doc->textStyles())
            m_textStyle->addItem(t.name);
    if (m_textStyle->findText(style.textStyle) < 0)
        m_textStyle->addItem(style.textStyle);
    m_textStyle->setCurrentText(style.textStyle);
    cf->addRow(tr("Text style:"), m_textStyle);
    m_textColor = new QComboBox;
    fillColors(m_textColor, style.textColor);
    cf->addRow(tr("Text color:"), m_textColor);
    m_textHeight = spin(style.textHeight);
    cf->addRow(tr("Text height:"), m_textHeight);
    m_leftJustify = new QCheckBox(tr("Always left justify"));
    m_leftJustify->setChecked(style.alwaysLeftJustify);
    cf->addRow(m_leftJustify);
    m_frame = new QCheckBox(tr("Frame text"));
    m_frame->setChecked(style.textFrame);
    cf->addRow(m_frame);
    cf->addRow(new QLabel(tr("<b>Leader connection</b>")));
    m_attachLeft = new QComboBox;
    m_attachRight = new QComboBox;
    m_attachLeft->addItems(MLeaderStyle::attachmentLabels());
    m_attachRight->addItems(MLeaderStyle::attachmentLabels());
    m_attachLeft->setCurrentIndex(std::clamp(style.attachLeft, 0, 8));
    m_attachRight->setCurrentIndex(std::clamp(style.attachRight, 0, 8));
    cf->addRow(tr("Left attachment:"), m_attachLeft);
    cf->addRow(tr("Right attachment:"), m_attachRight);
    m_gap = spin(style.landingGap);
    cf->addRow(tr("Landing gap:"), m_gap);
    cf->addRow(new QLabel(tr("<b>Block options</b>")));
    m_block = new QComboBox;
    m_block->addItem(QString());
    if (doc)
        for (const auto& [key, def] : doc->blocks())
            if (!def->name.startsWith(QLatin1Char('*')) && !def->isXref())
                m_block->addItem(def->name);
    if (!style.blockName.isEmpty() && m_block->findText(style.blockName) < 0)
        m_block->addItem(style.blockName);
    m_block->setCurrentText(style.blockName);
    cf->addRow(tr("Source block:"), m_block);
    m_blockScale = spin(style.blockScale, 100000.0);
    cf->addRow(tr("Scale:"), m_blockScale);
    tabs->addTab(content, tr("Content"));

    auto* right = new QVBoxLayout;
    m_preview = new QLabel;
    m_preview->setFixedSize(300, 240);
    m_preview->setFrameShape(QFrame::StyledPanel);
    right->addWidget(m_preview);
    right->addStretch();
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    right->addWidget(buttons);
    layout->addLayout(right);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    for (QComboBox* c : {m_type, m_color, m_arrow, m_content, m_textStyle, m_textColor, m_attachLeft, m_attachRight, m_block})
        connect(c, &QComboBox::currentIndexChanged, this, &MLeaderStyleEditDialog::updatePreview);
    for (QDoubleSpinBox* s : {m_arrowSize, m_first, m_second, m_dogleg, m_scale, m_textHeight, m_gap, m_blockScale})
        connect(s, &QDoubleSpinBox::valueChanged, this, &MLeaderStyleEditDialog::updatePreview);
    connect(m_maxPoints, &QSpinBox::valueChanged, this, &MLeaderStyleEditDialog::updatePreview);
    for (QCheckBox* c : {m_limitPoints, m_landing, m_frame, m_leftJustify})
        connect(c, &QCheckBox::toggled, this, &MLeaderStyleEditDialog::updatePreview);
    updatePreview();
}

MLeaderStyle MLeaderStyleEditDialog::style() const
{
    MLeaderStyle s = m_style;
    s.leaderType = m_type->currentIndex();
    s.leaderColor = colorOf(m_color);
    s.arrow = m_arrow->currentData().toString();
    s.arrowSize = m_arrowSize->value();
    s.maxPoints = m_limitPoints->isChecked() ? m_maxPoints->value() : 0;
    s.firstAngle = m_first->value() * kPi / 180.0;
    s.secondAngle = m_second->value() * kPi / 180.0;
    s.landing = m_landing->isChecked();
    s.doglegLength = m_dogleg->value();
    s.scale = m_scale->value() > 0 ? m_scale->value() : 1.0;
    s.contentType = m_content->currentIndex();
    s.textStyle = m_textStyle->currentText();
    s.textColor = colorOf(m_textColor);
    s.textHeight = m_textHeight->value() > 0 ? m_textHeight->value() : s.textHeight;
    s.alwaysLeftJustify = m_leftJustify->isChecked();
    s.textFrame = m_frame->isChecked();
    s.attachLeft = m_attachLeft->currentIndex();
    s.attachRight = m_attachRight->currentIndex();
    s.landingGap = m_gap->value();
    s.blockName = m_block->currentText();
    s.blockScale = m_blockScale->value() > 0 ? m_blockScale->value() : 1.0;
    return s;
}

void MLeaderStyleEditDialog::updatePreview()
{
    m_maxPoints->setEnabled(m_limitPoints->isChecked());
    m_dogleg->setEnabled(m_landing->isChecked());
    m_preview->setPixmap(mleaderStylePreview(style(), m_doc, m_preview->size()));
}

void runMLeaderStyleManager(Document* doc, QWidget* parent)
{
    auto styles = std::make_shared<std::vector<MLeaderStyle>>(doc->mleaderStyles());
    auto original = std::make_shared<std::vector<QString>>();
    for (const MLeaderStyle& s : *styles)
        original->push_back(s.name);
    StyleManagerDialog::Hooks h;
    h.currentFormat = QCoreApplication::translate("MLeaderStyleDialog", "Current multileader style: <b>%1</b>");
    h.newTitle = QCoreApplication::translate("MLeaderStyleDialog", "Create New Multileader Style");
    h.count = [styles] { return int(styles->size()); };
    h.name = [styles](int i) { return (*styles)[size_t(i)].name; };
    h.preview = [styles, doc](int i, const QSize& size) { return mleaderStylePreview((*styles)[size_t(i)], doc, size); };
    h.description = [styles](int i) {
        const MLeaderStyle& s = (*styles)[size_t(i)];
        return QCoreApplication::translate("MLeaderStyleDialog", "Text %1, arrow %2, landing %3, scale %4")
            .arg(QLocale().toString(s.textHeight), QLocale().toString(s.arrowSize),
                 s.landing ? QLocale().toString(s.doglegLength) : QCoreApplication::translate("MLeaderStyleDialog", "no"),
                 QLocale().toString(s.scale));
    };
    h.create = [styles, original, doc, parent](int base, const QString& name) {
        MLeaderStyle copy = (*styles)[size_t(base)];
        copy.name = name;
        MLeaderStyleEditDialog edit(copy, doc, parent);
        edit.setWindowTitle(QCoreApplication::translate("MLeaderStyleDialog", "New Multileader Style: %1").arg(name));
        if (edit.exec() != QDialog::Accepted)
            return false;
        styles->push_back(edit.style());
        original->push_back(QString());
        return true;
    };
    h.modify = [styles, doc, parent](int i) {
        MLeaderStyleEditDialog edit((*styles)[size_t(i)], doc, parent);
        if (edit.exec() != QDialog::Accepted)
            return false;
        (*styles)[size_t(i)] = edit.style();
        return true;
    };
    h.isUsed = [original, doc](int i) {
        const QString& o = (*original)[size_t(i)];
        return !o.isEmpty() && doc->isMLeaderStyleUsed(o);
    };
    h.remove = [styles, original](int i) {
        styles->erase(styles->begin() + i);
        original->erase(original->begin() + i);
    };
    h.apply = [styles, doc](const QString& current) {
        if (*styles == doc->mleaderStyles() && current == doc->currentMLeaderStyle())
            return true;
        return doc->setMLeaderStyles(*styles, current, QCoreApplication::translate("MLeaderStyleDialog", "Multileader Style"));
    };
    StyleManagerDialog dialog(QCoreApplication::translate("MLeaderStyleDialog", "Multileader Style Manager"), doc->currentMLeaderStyle(),
                              h, parent);
    dialog.exec();
}
