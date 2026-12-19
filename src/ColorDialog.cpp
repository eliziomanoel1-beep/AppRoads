#include "ColorDialog.h"

#include <QColorDialog>
#include <QDialogButtonBox>
#include <QEvent>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPainter>
#include <QPixmap>
#include <QPushButton>
#include <QTabWidget>
#include <QToolButton>
#include <QVBoxLayout>

QIcon colorSwatch(const QColor& color, int size)
{
    QPixmap pixmap(size, size);
    pixmap.fill(Qt::transparent);
    QPainter p(&pixmap);
    p.setPen(QColor(20, 20, 20));
    p.setBrush(color);
    p.drawRect(0, 0, size - 1, size - 1);
    return QIcon(pixmap);
}

namespace {

QToolButton* swatchButton(int index, QWidget* parent, int size)
{
    auto* b = new QToolButton(parent);
    b->setFixedSize(size, size);
    b->setProperty("aci", index);
    b->setToolTip(Color::fromIndex(index).displayName());
    b->setStyleSheet(QStringLiteral("QToolButton { background: %1; border: 1px solid #222; border-radius: 0; }"
                                    "QToolButton:hover { border: 2px solid white; }")
                         .arg(aciColor(index).name()));
    return b;
}

QString rgbText(const QColor& c) { return QStringLiteral("%1,%2,%3").arg(c.red()).arg(c.green()).arg(c.blue()); }

} // namespace

ColorDialog::ColorDialog(const Color& initial, bool allowByLayerBlock, QWidget* parent)
    : QDialog(parent), m_initial(initial), m_allowByLayerBlock(allowByLayerBlock)
{
    setWindowTitle(tr("Select Color"));
    auto* layout = new QVBoxLayout(this);
    m_tabs = new QTabWidget(this);
    layout->addWidget(m_tabs);

    // --- Index Color: as 255 cores do padrão (ACI), como no AutoCAD.
    auto* indexPage = new QWidget(m_tabs);
    auto* il = new QVBoxLayout(indexPage);
    il->addWidget(new QLabel(tr("Color index (ACI 1-255):"), indexPage));
    // 10..249 em 24 colunas (matizes) x 10 linhas (variações), como na paleta do AutoCAD.
    auto* grid = new QGridLayout;
    grid->setSpacing(1);
    auto hook = [this](QToolButton* b, int index) {
        connect(b, &QToolButton::clicked, this, [this, index] { setColor(Color::fromIndex(index)); });
        b->installEventFilter(this);
    };
    for (int hue = 0; hue < 24; ++hue) {
        for (int variant = 0; variant < 10; ++variant) {
            const int index = 10 + hue * 10 + variant;
            QToolButton* b = swatchButton(index, indexPage, 16);
            hook(b, index);
            grid->addWidget(b, variant, hue);
        }
    }
    il->addLayout(grid);
    auto* hover = new QHBoxLayout;
    m_hoverIndex = new QLabel(indexPage);
    m_hoverRgb = new QLabel(indexPage);
    m_hoverIndex->setMinimumWidth(130);
    hover->addWidget(m_hoverIndex);
    hover->addWidget(m_hoverRgb);
    hover->addStretch();
    il->addLayout(hover);
    auto* basics = new QHBoxLayout;
    basics->setSpacing(2);
    for (int index = 1; index <= 9; ++index) {
        QToolButton* b = swatchButton(index, indexPage, 22);
        hook(b, index);
        basics->addWidget(b);
    }
    basics->addSpacing(16);
    for (int index = 250; index <= 255; ++index) {
        QToolButton* b = swatchButton(index, indexPage, 22);
        hook(b, index);
        basics->addWidget(b);
    }
    basics->addStretch();
    if (allowByLayerBlock) {
        auto* byLayer = new QPushButton(QStringLiteral("ByLayer"), indexPage);
        auto* byBlock = new QPushButton(QStringLiteral("ByBlock"), indexPage);
        connect(byLayer, &QPushButton::clicked, this, [this] { setColor(Color::byLayer()); });
        connect(byBlock, &QPushButton::clicked, this, [this] { setColor(Color::byBlock()); });
        basics->addWidget(byLayer);
        basics->addWidget(byBlock);
    }
    il->addLayout(basics);
    il->addStretch();
    m_tabs->addTab(indexPage, tr("Index Color"));

    // --- True Color: qualquer cor (RGB ou HSL).
    m_trueColor = new QColorDialog(m_tabs);
    m_trueColor->setWindowFlags(Qt::Widget);
    m_trueColor->setOptions(QColorDialog::NoButtons | QColorDialog::DontUseNativeDialog);
    connect(m_trueColor, &QColorDialog::currentColorChanged, this, [this](const QColor& c) {
        if (!m_updating && c.isValid())
            setColor(Color::fromRgb(c));
    });
    m_tabs->addTab(m_trueColor, tr("True Color"));

    // --- Color Books: lista de cores com nome (padrão SVG/HTML).
    auto* bookPage = new QWidget(m_tabs);
    auto* bl = new QVBoxLayout(bookPage);
    auto* filter = new QLineEdit(bookPage);
    filter->setPlaceholderText(tr("Search color name"));
    filter->setClearButtonEnabled(true);
    bl->addWidget(new QLabel(tr("Color book: Named colors (HTML/SVG)"), bookPage));
    bl->addWidget(filter);
    auto* book = new QListWidget(bookPage);
    book->setViewMode(QListView::ListMode);
    for (const QString& name : QColor::colorNames()) {
        const QColor c = QColor::fromString(name);
        auto* item = new QListWidgetItem(colorSwatch(c, 18), QStringLiteral("%1   (%2)").arg(name, rgbText(c)), book);
        item->setData(Qt::UserRole, c);
    }
    bl->addWidget(book);
    connect(filter, &QLineEdit::textChanged, book, [book](const QString& t) {
        for (int i = 0; i < book->count(); ++i)
            book->item(i)->setHidden(!t.isEmpty() && !book->item(i)->text().contains(t, Qt::CaseInsensitive));
    });
    connect(book, &QListWidget::currentItemChanged, this, [this](QListWidgetItem* item) {
        if (item && !m_updating)
            setColor(Color::fromRgb(item->data(Qt::UserRole).value<QColor>()));
    });
    connect(book, &QListWidget::itemDoubleClicked, this, [this] { accept(); });
    m_tabs->addTab(bookPage, tr("Color Books"));

    // --- Campo "Color:" (digite o número, o nome, ByLayer/ByBlock ou R,G,B) e as cores antiga e nova.
    auto* bottom = new QHBoxLayout;
    bottom->addWidget(new QLabel(tr("Color:"), this));
    m_edit = new QLineEdit(this);
    m_edit->setToolTip(tr("Type a color number (1-255), a name (red, yellow...), ByLayer, ByBlock or R,G,B"));
    m_edit->setMinimumWidth(160);
    connect(m_edit, &QLineEdit::textEdited, this, [this](const QString& t) {
        Color c;
        if (Color::parse(t.trimmed(), c) && (m_allowByLayerBlock || (!c.isByLayer() && !c.isByBlock())))
            setColor(c, false);
    });
    connect(m_edit, &QLineEdit::returnPressed, this, [this] { accept(); });
    bottom->addWidget(m_edit, 1);
    bottom->addSpacing(12);
    m_old = new QLabel(this);
    m_new = new QLabel(this);
    for (QLabel* l : {m_old, m_new})
        l->setFixedSize(46, 26);
    m_old->setToolTip(tr("Old color"));
    m_new->setToolTip(tr("New color"));
    bottom->addWidget(m_old);
    bottom->addWidget(m_new);
    layout->addLayout(bottom);
    m_name = new QLabel(this);
    layout->addWidget(m_name);

    auto* box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(box, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(box);

    m_old->setStyleSheet(swatchStyle(initial));
    setColor(initial);
    if (initial.kind == Color::Kind::True)
        m_tabs->setCurrentIndex(1);
}

QString ColorDialog::swatchStyle(const Color& c) const
{
    const bool real = c.kind == Color::Kind::Index || c.kind == Color::Kind::True;
    return real ? QStringLiteral("background: %1; border: 1px solid #222;").arg(c.toQColor().name())
                : QStringLiteral("border: 1px dashed #888;");
}

void ColorDialog::setColor(const Color& c, bool updateEdit)
{
    m_color = c;
    m_updating = true;
    if (updateEdit) {
        QString t;
        if (c.isByLayer())
            t = QStringLiteral("ByLayer");
        else if (c.isByBlock())
            t = QStringLiteral("ByBlock");
        else if (c.kind == Color::Kind::Index)
            t = QString::number(c.index);
        else
            t = rgbText(c.toQColor());
        m_edit->setText(t);
    }
    if (c.kind == Color::Kind::Index || c.kind == Color::Kind::True)
        m_trueColor->setCurrentColor(c.toQColor());
    m_updating = false;
    m_name->setText(c.displayName());
    m_new->setStyleSheet(swatchStyle(c));
}

bool ColorDialog::eventFilter(QObject* watched, QEvent* event)
{
    if (event->type() == QEvent::Enter) {
        const int index = watched->property("aci").toInt();
        if (index > 0) {
            m_hoverIndex->setText(tr("Index color: %1").arg(index));
            m_hoverRgb->setText(tr("Red, Green, Blue: %1").arg(rgbText(aciColor(index))));
        }
    }
    return QDialog::eventFilter(watched, event);
}

void ColorDialog::accept()
{
    Color c;
    const QString t = m_edit->text().trimmed();
    if (!t.isEmpty() && (!Color::parse(t, c) || (!m_allowByLayerBlock && (c.isByLayer() || c.isByBlock())))) {
        QMessageBox::warning(this, windowTitle(),
                             tr("\"%1\" is not a valid color. Type a number from 1 to 255, a color name, or R,G,B.").arg(t));
        m_edit->setFocus();
        return;
    }
    if (!t.isEmpty())
        m_color = c;
    QDialog::accept();
}

bool ColorDialog::choose(Color& color, bool allowByLayerBlock, QWidget* parent)
{
    ColorDialog dialog(color, allowByLayerBlock, parent);
    if (dialog.exec() != QDialog::Accepted)
        return false;
    color = dialog.color();
    return true;
}
