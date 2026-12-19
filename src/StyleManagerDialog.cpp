#include "StyleManagerDialog.h"

#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>

StyleManagerDialog::StyleManagerDialog(const QString& title, const QString& current, Hooks hooks, QWidget* parent)
    : QDialog(parent), m_hooks(std::move(hooks)), m_current(current)
{
    setWindowTitle(title);
    auto* layout = new QVBoxLayout(this);
    m_currentLabel = new QLabel;
    layout->addWidget(m_currentLabel);
    auto* columns = new QHBoxLayout;
    auto* left = new QVBoxLayout;
    left->addWidget(new QLabel(tr("Styles:")));
    m_list = new QListWidget;
    m_list->setMinimumWidth(170);
    left->addWidget(m_list);
    columns->addLayout(left);
    auto* mid = new QVBoxLayout;
    m_preview = new QLabel;
    m_preview->setFixedSize(320, 250);
    m_preview->setFrameShape(QFrame::StyledPanel);
    mid->addWidget(m_preview);
    m_description = new QLabel;
    m_description->setWordWrap(true);
    mid->addWidget(m_description);
    mid->addStretch();
    columns->addLayout(mid);
    auto* buttons = new QVBoxLayout;
    auto* setCurrent = new QPushButton(tr("Set Current"));
    auto* newButton = new QPushButton(tr("New..."));
    auto* modify = new QPushButton(tr("Modify..."));
    auto* del = new QPushButton(tr("Delete"));
    for (QPushButton* b : {setCurrent, newButton, modify, del})
        buttons->addWidget(b);
    buttons->addStretch();
    columns->addLayout(buttons);
    layout->addLayout(columns);
    auto* box = new QDialogButtonBox(QDialogButtonBox::Close);
    box->button(QDialogButtonBox::Close)->setText(tr("Close"));
    layout->addWidget(box);

    connect(m_list, &QListWidget::currentRowChanged, this, &StyleManagerDialog::showSelected);
    connect(m_list, &QListWidget::itemDoubleClicked, this, [this] {
        if (row() >= 0 && m_hooks.modify(row()))
            showSelected();
    });
    connect(setCurrent, &QPushButton::clicked, this, [this] {
        if (row() >= 0) {
            m_current = m_hooks.name(row());
            rebuild(row());
        }
    });
    connect(newButton, &QPushButton::clicked, this, [this] {
        const int base = std::max(0, row());
        const QString baseName = m_hooks.name(base);
        bool ok = false;
        const QString name = QInputDialog::getText(this, m_hooks.newTitle, tr("New style name (starts with a copy of %1):").arg(baseName),
                                                   QLineEdit::Normal, tr("Copy of %1").arg(baseName), &ok)
                                 .trimmed();
        if (!ok || name.isEmpty())
            return;
        for (int i = 0; i < m_hooks.count(); ++i)
            if (m_hooks.name(i).compare(name, Qt::CaseInsensitive) == 0) {
                QMessageBox::warning(this, windowTitle(), tr("A style named %1 already exists.").arg(name));
                return;
            }
        if (m_hooks.create(base, name))
            rebuild(m_hooks.count() - 1);
    });
    connect(modify, &QPushButton::clicked, this, [this] {
        if (row() >= 0 && m_hooks.modify(row()))
            showSelected();
    });
    connect(del, &QPushButton::clicked, this, [this] {
        if (row() < 0)
            return;
        if (m_hooks.name(row()).compare(m_current, Qt::CaseInsensitive) == 0 || m_hooks.count() <= 1) {
            QMessageBox::information(this, windowTitle(), tr("The current style cannot be deleted."));
            return;
        }
        if (m_hooks.isUsed(row())) {
            QMessageBox::information(this, windowTitle(), tr("The style %1 is in use and cannot be deleted.").arg(m_hooks.name(row())));
            return;
        }
        m_hooks.remove(row());
        rebuild(0);
    });
    connect(box, &QDialogButtonBox::rejected, this, [this] {
        if (m_hooks.apply(m_current))
            accept();
        else
            QMessageBox::warning(this, windowTitle(), tr("Invalid style names."));
    });
    int select = 0;
    for (int i = 0; i < m_hooks.count(); ++i)
        if (m_hooks.name(i).compare(m_current, Qt::CaseInsensitive) == 0)
            select = i;
    rebuild(select);
}

int StyleManagerDialog::row() const
{
    return m_list->currentRow();
}

void StyleManagerDialog::rebuild(int select)
{
    QSignalBlocker block(m_list);
    m_list->clear();
    for (int i = 0; i < m_hooks.count(); ++i) {
        const QString name = m_hooks.name(i);
        m_list->addItem(name.compare(m_current, Qt::CaseInsensitive) == 0 ? QStringLiteral("► ") + name : name);
    }
    m_list->setCurrentRow(std::clamp(select, 0, std::max(0, m_hooks.count() - 1)));
    m_currentLabel->setText(m_hooks.currentFormat.arg(m_current.toHtmlEscaped()));
    showSelected();
}

void StyleManagerDialog::showSelected()
{
    if (row() < 0 || row() >= m_hooks.count())
        return;
    m_preview->setPixmap(m_hooks.preview(row(), m_preview->size()));
    m_description->setText(m_hooks.description(row()));
}
