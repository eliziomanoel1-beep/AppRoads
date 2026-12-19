// RENAME (janela Rename do AutoCAD) e -RENAME (linha de comando).
#include "MainWindow.h"
#include "CommandLine.h"
#include "Document.h"
#include "ToolManager.h"

#include <QDialog>
#include <QDialogButtonBox>
#include <QGridLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpression>

using NamedKind = Document::NamedKind;

namespace {
struct KindInfo
{
    NamedKind kind;
    const char* plural;   // lista "Named Objects"
    const char* singular; // "Enter old %1 name:"
};
const KindInfo kKinds[] = {
    {NamedKind::Block, QT_TRANSLATE_NOOP("MainWindow", "Blocks"), QT_TRANSLATE_NOOP("MainWindow", "block")},
    {NamedKind::DimStyle, QT_TRANSLATE_NOOP("MainWindow", "Dimension styles"), QT_TRANSLATE_NOOP("MainWindow", "dimension style")},
    {NamedKind::Layer, QT_TRANSLATE_NOOP("MainWindow", "Layers"), QT_TRANSLATE_NOOP("MainWindow", "layer")},
    {NamedKind::MLeaderStyle, QT_TRANSLATE_NOOP("MainWindow", "Multileader styles"), QT_TRANSLATE_NOOP("MainWindow", "multileader style")},
    {NamedKind::TableStyle, QT_TRANSLATE_NOOP("MainWindow", "Table styles"), QT_TRANSLATE_NOOP("MainWindow", "table style")},
    {NamedKind::TextStyle, QT_TRANSLATE_NOOP("MainWindow", "Text styles"), QT_TRANSLATE_NOOP("MainWindow", "text style")},
};

QString kindWord(NamedKind k)
{
    for (const KindInfo& i : kKinds)
        if (i.kind == k)
            return QCoreApplication::translate("MainWindow", i.singular);
    return {};
}

// Nome antigo com * e ? (como no AutoCAD): os pedaços que casam com os curingas
// entram, na ordem, nos curingas do nome novo.
bool wildcardRename(const QString& oldPattern, const QString& newPattern, const QString& name, QString& out)
{
    QString rx = QStringLiteral("^");
    for (const QChar c : oldPattern) {
        if (c == QLatin1Char('*'))
            rx += QStringLiteral("(.*)");
        else if (c == QLatin1Char('?'))
            rx += QStringLiteral("(.)");
        else
            rx += QRegularExpression::escape(QString(c));
    }
    rx += QLatin1Char('$');
    const QRegularExpressionMatch m = QRegularExpression(rx, QRegularExpression::CaseInsensitiveOption).match(name);
    if (!m.hasMatch())
        return false;
    out.clear();
    int capture = 1;
    for (const QChar c : newPattern) {
        if ((c == QLatin1Char('*') || c == QLatin1Char('?')) && capture <= m.lastCapturedIndex())
            out += m.captured(capture++);
        else
            out += c;
    }
    return true;
}

bool hasWildcard(const QString& s)
{
    return s.contains(QLatin1Char('*')) || s.contains(QLatin1Char('?'));
}
} // namespace

// Faz a troca (um nome ou vários com curingas). Mensagens vão para a linha de comando.
int MainWindow::renameObjects(NamedKind kind, const QString& oldName, const QString& newName)
{
    QStringList names;
    if (hasWildcard(oldName)) {
        for (const QString& n : m_doc->namedObjects(kind)) {
            QString to;
            if (wildcardRename(oldName, newName, n, to))
                names << n;
        }
    } else {
        names << oldName;
    }
    if (names.isEmpty()) {
        m_commandLine->print(tr("No %1 matches \"%2\".").arg(kindWord(kind), oldName));
        return 0;
    }
    int done = 0;
    m_doc->beginUndoGroup();
    for (const QString& n : names) {
        QString to = newName;
        if (hasWildcard(oldName))
            wildcardRename(oldName, newName, n, to);
        QString error;
        if (m_doc->renameNamed(kind, n, to, tr("Rename"), &error)) {
            ++done;
        } else {
            m_commandLine->print(error);
        }
    }
    m_doc->endUndoGroup();
    if (done)
        m_commandLine->print(tr("%n object(s) renamed.", nullptr, done));
    return done;
}

void MainWindow::renameDialog()
{
    if (m_tools->isActive())
        m_tools->cancel();
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Rename"));
    auto* grid = new QGridLayout(&dialog);
    grid->addWidget(new QLabel(tr("Named Objects"), &dialog), 0, 0);
    grid->addWidget(new QLabel(tr("Items"), &dialog), 0, 1);
    auto* kinds = new QListWidget(&dialog);
    auto* items = new QListWidget(&dialog);
    items->setSelectionMode(QAbstractItemView::ExtendedSelection);
    items->setSortingEnabled(true);
    for (const KindInfo& k : kKinds)
        kinds->addItem(QCoreApplication::translate("MainWindow", k.plural));
    kinds->setMinimumWidth(170);
    items->setMinimumWidth(220);
    grid->addWidget(kinds, 1, 0);
    grid->addWidget(items, 1, 1);
    auto* oldLabel = new QLabel(tr("Old Name:"), &dialog);
    auto* oldEdit = new QLineEdit(&dialog);
    auto* renameButton = new QPushButton(tr("Rename To:"), &dialog);
    auto* newEdit = new QLineEdit(&dialog);
    auto* form = new QGridLayout;
    form->addWidget(oldLabel, 0, 0);
    form->addWidget(oldEdit, 0, 1);
    form->addWidget(renameButton, 1, 0);
    form->addWidget(newEdit, 1, 1);
    grid->addLayout(form, 2, 0, 1, 2);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    grid->addWidget(buttons, 3, 0, 1, 2);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);

    // As trocas ficam pendentes e só valem no OK (Cancel desiste de todas), como no AutoCAD.
    struct Op
    {
        NamedKind kind;
        QString from, to;
    };
    std::vector<Op> ops;
    std::map<int, QStringList> working; // nomes como ficam depois das trocas pendentes
    for (const KindInfo& k : kKinds)
        working[int(k.kind)] = m_doc->namedObjects(k.kind);

    auto currentKind = [&] { return kKinds[std::max(0, kinds->currentRow())].kind; };
    auto fillItems = [&] {
        items->clear();
        items->addItems(working[int(currentKind())]);
        oldEdit->clear();
        newEdit->clear();
    };
    connect(kinds, &QListWidget::currentRowChanged, &dialog, [&] { fillItems(); });
    connect(items, &QListWidget::itemSelectionChanged, &dialog, [&] {
        const auto sel = items->selectedItems();
        oldEdit->setText(sel.size() == 1 ? sel.front()->text() : QString());
        if (sel.size() == 1)
            newEdit->setText(sel.front()->text());
    });
    auto applyRename = [&] {
        const NamedKind kind = currentKind();
        QStringList& list = working[int(kind)];
        const QString from = oldEdit->text().trimmed();
        const QString to = newEdit->text().trimmed();
        if (from.isEmpty() || to.isEmpty())
            return;
        QStringList matched;
        for (const QString& n : list) {
            QString out;
            if (hasWildcard(from) ? wildcardRename(from, to, n, out) : n.compare(from, Qt::CaseInsensitive) == 0)
                matched << n;
        }
        auto warn = [&](const QString& text) { QMessageBox::warning(&dialog, tr("Rename"), text); };
        if (matched.isEmpty())
            return warn(tr("No %1 matches \"%2\".").arg(kindWord(kind), from));
        if (matched.size() > 1 && !hasWildcard(to))
            return warn(tr("Use a wildcard (*) in the new name to rename several items."));
        for (const QString& n : matched) {
            QString newName = to;
            if (hasWildcard(from))
                wildcardRename(from, to, n, newName);
            if (!isValidName(newName))
                return warn(tr("Invalid name: \"%1\".").arg(newName));
            if (kind == NamedKind::Layer && (n == QLatin1String("0") || n.compare(QLatin1String("Defpoints"), Qt::CaseInsensitive) == 0))
                return warn(tr("Layer \"%1\" cannot be renamed.").arg(n));
            if (kind == NamedKind::TextStyle && n.compare(QLatin1String("Standard"), Qt::CaseInsensitive) == 0)
                return warn(tr("The Standard text style cannot be renamed."));
            for (const QString& other : list)
                if (other.compare(newName, Qt::CaseInsensitive) == 0 && other.compare(n, Qt::CaseInsensitive) != 0)
                    return warn(tr("\"%1\" already exists.").arg(newName));
        }
        for (const QString& n : matched) {
            QString newName = to;
            if (hasWildcard(from))
                wildcardRename(from, to, n, newName);
            ops.push_back({kind, n, newName});
            list[list.indexOf(n)] = newName;
        }
        fillItems();
    };
    connect(renameButton, &QPushButton::clicked, &dialog, applyRename);
    connect(newEdit, &QLineEdit::returnPressed, &dialog, applyRename);
    kinds->setCurrentRow(2); // Layers, o mais usado
    if (const QString pre = qEnvironmentVariable("APPROADS_RENAME_TEST"); !pre.isEmpty()) {
        // Teste de tela: "tipo|antigo|novo" já digitado.
        const QStringList f = pre.split(QLatin1Char('|'));
        if (f.size() == 3) {
            kinds->setCurrentRow(f[0].toInt());
            oldEdit->setText(f[1]);
            newEdit->setText(f[2]);
            applyRename();
            oldEdit->setText(f[1]);
            newEdit->setText(f[2]);
        }
    }
    if (dialog.exec() != QDialog::Accepted || ops.empty()) {
        m_commandLine->focusInput();
        return;
    }
    m_doc->beginUndoGroup();
    int done = 0;
    for (const Op& op : ops) {
        QString error;
        if (m_doc->renameNamed(op.kind, op.from, op.to, tr("Rename"), &error))
            ++done;
        else
            m_commandLine->print(error);
    }
    m_doc->endUndoGroup();
    m_commandLine->print(tr("%n object(s) renamed.", nullptr, done));
    m_commandLine->focusInput();
}

// -RENAME: tipo, nome antigo e nome novo, um de cada vez (nomes podem ter espaço).
bool MainWindow::renameInput(const QString& text)
{
    if (m_renameStep == 0)
        return false;
    const QString t = text.trimmed();
    m_commandLine->print(QStringLiteral("> ") + t);
    if (m_renameStep == 1) {
        const QString u = t.toUpper();
        std::optional<NamedKind> k;
        if (u == QLatin1String("B") || u == QLatin1String("BLOCK"))
            k = NamedKind::Block;
        else if (u == QLatin1String("D") || u == QLatin1String("DIMSTYLE"))
            k = NamedKind::DimStyle;
        else if (u == QLatin1String("LA") || u == QLatin1String("LAYER"))
            k = NamedKind::Layer;
        else if (u == QLatin1String("R") || u == QLatin1String("MULTILEADERSTYLE"))
            k = NamedKind::MLeaderStyle;
        else if (u == QLatin1String("T") || u == QLatin1String("TABLESTYLE"))
            k = NamedKind::TableStyle;
        else if (u == QLatin1String("S") || u == QLatin1String("TEXTSTYLE") || u == QLatin1String("STYLE"))
            k = NamedKind::TextStyle;
        if (t.isEmpty()) {
            m_renameStep = 0;
            return true;
        }
        if (!k) {
            m_commandLine->print(tr("Invalid option."));
            m_commandLine->print(tr("Enter object type to rename [Block/Dimstyle/LAyer/multileadeRstyle/textStyle/Tablestyle]:"));
            return true;
        }
        m_renameKind = *k;
        m_renameStep = 2;
        m_commandLine->print(tr("Enter old %1 name:").arg(kindWord(m_renameKind)));
        return true;
    }
    if (m_renameStep == 2) {
        if (t.isEmpty()) {
            m_renameStep = 0;
            return true;
        }
        bool found = hasWildcard(t);
        for (const QString& n : m_doc->namedObjects(m_renameKind))
            found |= n.compare(t, Qt::CaseInsensitive) == 0;
        if (!found) {
            m_commandLine->print(tr("Old %1 name not found.").arg(kindWord(m_renameKind)));
            m_commandLine->print(tr("Enter old %1 name:").arg(kindWord(m_renameKind)));
            return true;
        }
        m_renameOld = t;
        m_renameStep = 3;
        m_commandLine->print(tr("Enter new %1 name:").arg(kindWord(m_renameKind)));
        return true;
    }
    m_renameStep = 0;
    if (!t.isEmpty())
        renameObjects(m_renameKind, m_renameOld, t);
    return true;
}

void MainWindow::startRenameCommand()
{
    m_renameStep = 1;
    m_commandLine->print(tr("Enter object type to rename [Block/Dimstyle/LAyer/multileadeRstyle/textStyle/Tablestyle]:"));
}
