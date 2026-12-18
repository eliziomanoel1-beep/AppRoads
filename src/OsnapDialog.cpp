#include "OsnapDialog.h"

#include "DrawingView.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

OsnapDialog::OsnapDialog(bool enabled, quint32 modes, QWidget* parent)
    : QDialog(parent)
{
    setWindowTitle(tr("Object Snap Settings"));

    auto* layout = new QVBoxLayout(this);
    m_enabled = new QCheckBox(tr("Object Snap On (F3)"), this);
    m_enabled->setChecked(enabled);
    layout->addWidget(m_enabled);

    auto* group = new QGroupBox(tr("Object Snap modes"), this);
    auto* grid = new QGridLayout(group);
    grid->setHorizontalSpacing(24);
    // Duas colunas, como no AutoCAD.
    const int half = (kSnapTypeCount + 1) / 2;
    for (int i = 0; i < kSnapTypeCount; ++i) {
        const auto type = SnapType(i);
        auto* box = new QCheckBox(DrawingView::snapName(type), group);
        box->setIcon(DrawingView::snapIcon(type));
        box->setIconSize(QSize(20, 20));
        box->setChecked(modes & (1u << i));
        grid->addWidget(box, i % half, i / half);
        m_boxes[size_t(i)] = box;
    }
    auto* buttons = new QVBoxLayout;
    auto* all = new QPushButton(tr("Select All"), group);
    auto* none = new QPushButton(tr("Clear All"), group);
    connect(all, &QPushButton::clicked, this, [this] {
        for (QCheckBox* b : m_boxes)
            b->setChecked(true);
    });
    connect(none, &QPushButton::clicked, this, [this] {
        for (QCheckBox* b : m_boxes)
            b->setChecked(false);
    });
    buttons->addWidget(all);
    buttons->addWidget(none);
    buttons->addStretch();
    grid->addLayout(buttons, 0, 2, half, 1);
    layout->addWidget(group);

    auto* hint = new QLabel(tr("Tip: type END, MID, CEN, INT, PER, TAN, NEA... while picking a point, or use "
                               "Shift + right-click, to snap only that point."),
                            this);
    hint->setWordWrap(true);
    layout->addWidget(hint);

    auto* box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(box, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(box);
}

bool OsnapDialog::osnapEnabled() const
{
    return m_enabled->isChecked();
}

quint32 OsnapDialog::modes() const
{
    quint32 m = 0;
    for (int i = 0; i < kSnapTypeCount; ++i)
        if (m_boxes[size_t(i)]->isChecked())
            m |= 1u << i;
    return m;
}
