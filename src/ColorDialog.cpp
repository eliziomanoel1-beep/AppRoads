#include "ColorDialog.h"

#include <QColorDialog>
#include <QDialogButtonBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QPainter>
#include <QPixmap>
#include <QPushButton>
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
    b->setToolTip(Color::fromIndex(index).displayName());
    b->setStyleSheet(QStringLiteral("QToolButton { background: %1; border: 1px solid #222; border-radius: 0; }"
                                    "QToolButton:hover { border: 2px solid white; }")
                         .arg(aciColor(index).name()));
    return b;
}

} // namespace

ColorDialog::ColorDialog(const Color& initial, bool allowByLayerBlock, QWidget* parent)
    : QDialog(parent)
{
    setWindowTitle(tr("Select Color"));
    auto* layout = new QVBoxLayout(this);

    layout->addWidget(new QLabel(tr("AutoCAD Color Index (ACI):"), this));

    // 10..249 em 24 colunas (matizes) x 10 linhas (variações), como na paleta do AutoCAD.
    auto* grid = new QGridLayout;
    grid->setSpacing(1);
    for (int hue = 0; hue < 24; ++hue) {
        for (int variant = 0; variant < 10; ++variant) {
            const int index = 10 + hue * 10 + variant;
            QToolButton* b = swatchButton(index, this, 16);
            connect(b, &QToolButton::clicked, this, [this, index] { setColor(Color::fromIndex(index)); });
            grid->addWidget(b, variant, hue);
        }
    }
    layout->addLayout(grid);

    auto* basics = new QHBoxLayout;
    basics->setSpacing(2);
    for (int index = 1; index <= 9; ++index) {
        QToolButton* b = swatchButton(index, this, 22);
        connect(b, &QToolButton::clicked, this, [this, index] { setColor(Color::fromIndex(index)); });
        basics->addWidget(b);
    }
    basics->addSpacing(16);
    for (int index = 250; index <= 255; ++index) {
        QToolButton* b = swatchButton(index, this, 22);
        connect(b, &QToolButton::clicked, this, [this, index] { setColor(Color::fromIndex(index)); });
        basics->addWidget(b);
    }
    basics->addStretch();
    layout->addLayout(basics);

    auto* buttons = new QHBoxLayout;
    if (allowByLayerBlock) {
        auto* byLayer = new QPushButton(QStringLiteral("ByLayer"), this);
        auto* byBlock = new QPushButton(QStringLiteral("ByBlock"), this);
        connect(byLayer, &QPushButton::clicked, this, [this] { setColor(Color::byLayer()); });
        connect(byBlock, &QPushButton::clicked, this, [this] { setColor(Color::byBlock()); });
        buttons->addWidget(byLayer);
        buttons->addWidget(byBlock);
    }
    auto* trueColor = new QPushButton(tr("True Color..."), this);
    connect(trueColor, &QPushButton::clicked, this, [this] {
        const QColor c = QColorDialog::getColor(m_color.toQColor(), this, tr("True Color"));
        if (c.isValid())
            setColor(Color::fromRgb(c));
    });
    buttons->addWidget(trueColor);
    buttons->addStretch();
    m_preview = new QLabel(this);
    m_preview->setFixedSize(40, 24);
    m_name = new QLabel(this);
    m_name->setMinimumWidth(110);
    buttons->addWidget(m_name);
    buttons->addWidget(m_preview);
    layout->addLayout(buttons);

    auto* box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(box, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(box);

    setColor(initial);
}

void ColorDialog::setColor(const Color& c)
{
    m_color = c;
    m_name->setText(c.displayName());
    const bool real = c.kind == Color::Kind::Index || c.kind == Color::Kind::True;
    m_preview->setStyleSheet(real ? QStringLiteral("background: %1; border: 1px solid #222;").arg(c.toQColor().name())
                                  : QStringLiteral("border: 1px dashed #888;"));
}

bool ColorDialog::choose(Color& color, bool allowByLayerBlock, QWidget* parent)
{
    ColorDialog dialog(color, allowByLayerBlock, parent);
    if (dialog.exec() != QDialog::Accepted)
        return false;
    color = dialog.color();
    return true;
}
