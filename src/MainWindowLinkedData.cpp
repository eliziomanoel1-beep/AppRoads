// Linked Data: objetos de civil compartilhados entre desenhos pela pasta comum do projeto.
// Menus do Project Explorer, comandos, publicação ao salvar e sincronização automática.
// O formato dos arquivos e as regras estão em LinkedData.cpp.
#include "MainWindow.h"

#include "CivilStyles.h"
#include "CommandLine.h"
#include "Document.h"
#include "Geodesy.h"
#include "Icons.h"
#include "Im3d.h"
#include "LandXml.h"
#include "LinkedData.h"
#include "TextEditor.h"
#include "ToolManager.h"

#include <QApplication>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDockWidget>
#include <QFileDialog>
#include <QFileInfo>
#include <QLabel>
#include <QLocale>
#include <QMenu>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QSettings>
#include <QThreadPool>
#include <QTimer>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>
#include <QUndoStack>
#include <QUrl>
#include <QUuid>
#include <QVBoxLayout>

#include <algorithm>
#include <set>

using linkeddata::Index;
using linkeddata::Shortcut;

struct LinkedDataState
{
    QStringList folders; // onde procurar o projeto (do último pedido)
    QString project;     // o que foi achado
    std::vector<Shortcut> list;
    bool loaded = false;
    bool busy = false;
    int age = 0;                          // voltas do relógio desde a última leitura
    std::map<QString, QDateTime> failed;  // arquivos que não deram para ler: não insiste
    QStringList create, takeOver;         // Create Linked Data: valem no próximo salvar
    QPointer<QTimer> timer;
};

namespace {
struct Ld
{
    Q_DECLARE_TR_FUNCTIONS(linkeddata)
};

constexpr int kKeyRole = Qt::UserRole; // como em MainWindowCivil.cpp: duplo clique dá zoom
constexpr int kNodeRole = Qt::UserRole + 10;
constexpr int kIdRole = Qt::UserRole + 11;
enum Node { NoNode, RootNode, TypeNode, ItemNode, BrokenNode };

const QString kProjectSetting = QStringLiteral("civil/linkedProject");
const QString kAutoSetting = QStringLiteral("civil/linkedAutoSync");
constexpr int kTick = 2000; // ms
constexpr int kScanEvery = 5; // voltas: a pasta é lida a cada 10 s

QString native(const QString& path) { return QDir::toNativeSeparators(path); }

QString userName()
{
    const QString u = qEnvironmentVariable("USERNAME");
    return u.isEmpty() ? qEnvironmentVariable("USER") : u;
}

QString stamp(const Shortcut& s)
{
    return Ld::tr("rev %1, %2, %3").arg(QString::number(s.rev), s.user, s.date.toLocalTime().toString(QStringLiteral("dd/MM/yyyy HH:mm")));
}

// Escolha de objetos com caixas de marcar, por tipo.
struct Choice
{
    QString key, type, icon, name, detail;
    bool enabled = true;
};
QStringList choose(QWidget* parent, const QString& title, const QString& text, const QString& button, const std::vector<Choice>& list)
{
    QDialog dlg(parent);
    dlg.setWindowTitle(title);
    dlg.resize(560, 420);
    auto* lay = new QVBoxLayout(&dlg);
    auto* label = new QLabel(text, &dlg);
    label->setWordWrap(true);
    lay->addWidget(label);
    auto* tree = new QTreeWidget(&dlg);
    tree->setHeaderLabels({Ld::tr("Object"), Ld::tr("Information")});
    std::map<QString, QTreeWidgetItem*> groups;
    for (const Choice& c : list) {
        QTreeWidgetItem*& g = groups[c.type];
        if (!g) {
            g = new QTreeWidgetItem(tree, {c.type});
            g->setIcon(0, Icons::get(c.icon));
            g->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable | Qt::ItemIsAutoTristate);
        }
        auto* it = new QTreeWidgetItem(g, {c.name, c.detail});
        it->setData(0, kIdRole, c.key);
        it->setFlags(c.enabled ? Qt::ItemIsEnabled | Qt::ItemIsUserCheckable : Qt::ItemFlags());
        if (c.enabled)
            it->setCheckState(0, Qt::Unchecked);
    }
    tree->expandAll();
    tree->resizeColumnToContents(0);
    lay->addWidget(tree, 1);
    auto* box = new QDialogButtonBox(QDialogButtonBox::Cancel, &dlg);
    QPushButton* ok = box->addButton(button, QDialogButtonBox::AcceptRole);
    lay->addWidget(box);
    auto checked = [tree] {
        QStringList out;
        for (QTreeWidgetItemIterator it(tree); *it; ++it)
            if ((*it)->data(0, kIdRole).isValid() && (*it)->checkState(0) == Qt::Checked)
                out << (*it)->data(0, kIdRole).toString();
        return out;
    };
    ok->setEnabled(false);
    QObject::connect(tree, &QTreeWidget::itemChanged, &dlg, [ok, checked] { ok->setEnabled(!checked().isEmpty()); });
    QObject::connect(box, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(box, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    return dlg.exec() == QDialog::Accepted ? checked() : QStringList();
}

// "nome1,nome2" ou "*" digitado depois do comando.
bool wanted(const QString& args, const QString& name)
{
    if (args.trimmed() == QLatin1String("*"))
        return true;
    for (const QString& n : args.split(QLatin1Char(','), Qt::SkipEmptyParts))
        if (n.trimmed().compare(name, Qt::CaseInsensitive) == 0)
            return true;
    return false;
}

void setProject(Index& index, const QString& project, const QString& drawingPath)
{
    index.project = project;
    index.projectRel = project.isEmpty() || drawingPath.isEmpty() ? QString() : QFileInfo(drawingPath).dir().relativeFilePath(project);
}
} // namespace

// ---------------------------------------------------------------- Projeto do desenho

void MainWindow::createLinkedData()
{
    m_linked = std::make_shared<LinkedDataState>();
    m_linked->timer = new QTimer(this);
    connect(m_linked->timer, &QTimer::timeout, this, &MainWindow::linkedTick);
    m_linked->timer->start(kTick);
}

QStringList MainWindow::linkedFolders() const
{
    // Desenho associado: só a pasta dele (como foi gravada, ou pelo caminho relativo, se neste
    // computador a unidade de rede tem outra letra). Senão: a pasta do projeto em que o desenho
    // está, ou a última escolhida.
    const Index index = linkeddata::load(m_doc->civilData());
    QStringList out;
    if (!index.project.isEmpty())
        out << index.project;
    if (!m_filePath.isEmpty()) {
        QDir dir = QFileInfo(m_filePath).dir();
        if (!index.projectRel.isEmpty())
            out << QDir::cleanPath(dir.absoluteFilePath(index.projectRel));
        for (int k = 0; k < 6; ++k) {
            out << dir.absolutePath();
            if (!dir.cdUp())
                break;
        }
    }
    if (index.project.isEmpty())
        if (const QString last = QSettings().value(kProjectSetting).toString(); !last.isEmpty())
            out << last;
    return out;
}

void MainWindow::linkedScan(bool wait)
{
    // A pasta pode estar na rede (lenta ou fora do ar): a leitura de rotina é feita fora da tela.
    LinkedDataState& st = *m_linked;
    if (st.busy && !wait)
        return;
    const QStringList folders = linkedFolders();
    st.age = 0;
    if (wait) {
        const QString project = linkeddata::findProject(folders);
        linkedScanned(folders, project, project.isEmpty() ? std::vector<Shortcut>() : linkeddata::scan(project, st.list));
        return;
    }
    st.busy = true;
    QThreadPool::globalInstance()->start([guard = QPointer<MainWindow>(this), folders, previous = st.list] {
        const QString project = linkeddata::findProject(folders);
        std::vector<Shortcut> list;
        if (!project.isEmpty())
            list = linkeddata::scan(project, previous);
        QMetaObject::invokeMethod(qApp, [guard, folders, project, list = std::move(list)] {
            if (!guard)
                return;
            guard->m_linked->busy = false;
            guard->linkedScanned(folders, project, list);
        }, Qt::QueuedConnection);
    });
}

void MainWindow::linkedScanned(const QStringList& folders, const QString& project, const std::vector<Shortcut>& list)
{
    LinkedDataState& st = *m_linked;
    if (folders != linkedFolders()) { // trocou de desenho enquanto lia
        st.loaded = false;
        return;
    }
    auto same = [](const Shortcut& a, const Shortcut& b) { return a.path == b.path && a.id == b.id && a.rev == b.rev && a.missing == b.missing; };
    const bool changed = !st.loaded || st.project != project || !std::equal(st.list.begin(), st.list.end(), list.begin(), list.end(), same);
    st.folders = folders;
    st.project = project;
    st.list = list;
    st.loaded = true;
    if (changed)
        fillLinkedTree();
}

void MainWindow::linkedTick()
{
    LinkedDataState& st = *m_linked;
    ++st.age;
    if (startShown())
        return;
    const bool uses = !linkeddata::load(m_doc->civilData()).references.empty();
    if (!uses && !m_prospectorDock->isVisible())
        return;
    if (!st.loaded || st.folders != linkedFolders()) {
        st.loaded = false;
        linkedScan(false);
        return;
    }
    if (uses && QSettings().value(kAutoSetting, true).toBool())
        linkedSync({}, true);
    if (st.age >= kScanEvery)
        linkedScan(false);
}

std::set<QString> MainWindow::civilFilesShown() const
{
    std::set<QString> out;
    for (const auto& [id, e] : m_doc->entities())
        if (!e->xinfo.isEmpty())
            if (const QString f = landxml::fileOfTag(e->xinfo); !f.isEmpty() && m_doc->civilData().count(f))
                out.insert(f);
    return out;
}

void MainWindow::linkedSetFolder(QString path)
{
    path = path.trimmed();
    if (path.size() >= 2 && path.startsWith(QLatin1Char('"')) && path.endsWith(QLatin1Char('"')))
        path = path.mid(1, path.size() - 2);
    if (path.isEmpty()) {
        const QString last = QSettings().value(kProjectSetting).toString();
        path = QFileDialog::getExistingDirectory(this, Ld::tr("Project folder shared by the team"),
                                                 last.isEmpty() ? QFileInfo(m_filePath).absolutePath() : last);
        if (path.isEmpty())
            return;
    }
    path = linkeddata::projectRoot(path);
    QString error;
    if (!linkeddata::createProject(path, &error)) {
        m_commandLine->print(Ld::tr("Linked Data: could not use %1: %2.").arg(native(path), error));
        if (!QApplication::activeModalWidget() && isVisible())
            QMessageBox::warning(this, QStringLiteral("InfoModel 3D"), Ld::tr("Could not use this folder:\n%1\n\n%2").arg(native(path), error));
        return;
    }
    QSettings().setValue(kProjectSetting, path);
    m_commandLine->print(Ld::tr("Linked Data: project folder %1.").arg(native(path)));
    // O desenho que já tem projeto passa para a pasta nova (projeto que mudou de lugar).
    Index index = linkeddata::load(m_doc->civilData());
    if (!index.project.isEmpty() && index.project != path) {
        setProject(index, path, m_filePath);
        auto civil = m_doc->civilData();
        civil[linkeddata::kFile] = linkeddata::save(index);
        m_doc->setCivilData(std::move(civil), Ld::tr("Set Project Folder"));
    }
    linkedScan(true);
    fillLinkedTree();
}

void MainWindow::linkedAssociate(bool on)
{
    Index index = linkeddata::load(m_doc->civilData());
    if (on) {
        linkedScan(true);
        if (m_linked->project.isEmpty())
            linkedSetFolder(QString());
        if (m_linked->project.isEmpty())
            return;
        setProject(index, m_linked->project, m_filePath);
    } else {
        if (!index.publications.empty() || !index.references.empty()) {
            m_commandLine->print(Ld::tr("Linked Data: this drawing shares or references objects of the project, so it stays associated."));
            return;
        }
        setProject(index, QString(), QString());
    }
    auto civil = m_doc->civilData();
    if (on)
        civil[linkeddata::kFile] = linkeddata::save(index);
    else
        civil.erase(linkeddata::kFile);
    m_doc->setCivilData(std::move(civil), Ld::tr("Associate Project"));
    m_commandLine->print(on ? Ld::tr("Linked Data: this drawing is associated to %1.").arg(native(index.project))
                            : Ld::tr("Linked Data: this drawing is no longer associated to a project."));
    linkedScan(true);
    fillLinkedTree();
}

// ---------------------------------------------------------------- Create Linked Data

void MainWindow::linkedCreate(const QString& args, QStringList files)
{
    linkedScan(true);
    if (m_linked->project.isEmpty())
        linkedSetFolder(QString());
    const QString project = m_linked->project;
    if (project.isEmpty())
        return;
    Index index = linkeddata::load(m_doc->civilData());
    std::vector<Choice> choices;
    for (const auto& [file, xml] : m_doc->civilData()) {
        QString name;
        const linkeddata::TypeDef* type = file == linkeddata::kFile ? nullptr : linkeddata::typeOfKind(landxml::kindOf(xml, &name));
        if (!type || index.reference(file))
            continue; // o que veio de outro desenho é compartilhado por ele
        const linkeddata::Publication* p = index.publication(file);
        const Shortcut* s = p ? linkeddata::find(m_linked->list, p->id) : nullptr;
        const bool shared = s && linkeddata::isSource(*s, project, m_filePath);
        choices.push_back({file, linkeddata::tr(type->label), QString::fromLatin1(type->icon), name,
                           shared ? Ld::tr("Already shared (%1)").arg(stamp(*s)) : QString(), !shared});
        if (!args.isEmpty() && !shared && wanted(args, name))
            files << file;
    }
    if (choices.empty()) {
        m_commandLine->print(Ld::tr("Linked Data: this drawing has no surfaces, alignments or pipe networks of its own to share."));
        return;
    }
    if (files.isEmpty() && args.isEmpty())
        files = choose(this, Ld::tr("Create Linked Data"),
                       Ld::tr("Choose the objects to share in %1. The drawing is saved now, and each time you save it the team gets the "
                              "new version. Profiles go along with their alignment.").arg(native(project)),
                       Ld::tr("Share"), choices);
    if (files.isEmpty()) {
        if (!args.isEmpty())
            m_commandLine->print(Ld::tr("Linked Data: nothing to share."));
        return;
    }
    // Precisa ser um .im3d salvo: é ele que as outras pessoas veem como origem.
    if (!im3d::isIm3dPath(m_filePath)) {
        m_commandLine->print(Ld::tr("Linked Data: save the drawing as .im3d first."));
        if (!(m_filePath.isEmpty() ? saveDrawing() : saveDrawingAs(QFileInfo(m_filePath).absolutePath() + QLatin1Char('/')
                                                                    + QFileInfo(m_filePath).completeBaseName() + QStringLiteral(".im3d")))
            || !im3d::isIm3dPath(m_filePath))
            return;
    }
    QStringList create, takeOver;
    for (const QString& file : files) {
        const auto it = m_doc->civilData().find(file);
        if (it == m_doc->civilData().end() || index.reference(file))
            continue;
        QString name;
        const QString kind = landxml::kindOf(it->second, &name);
        QString id;
        if (const linkeddata::Publication* p = index.publication(file))
            id = p->id;
        else
            for (const Shortcut& s : m_linked->list) // publicado antes, mas o desenho foi fechado sem salvar
                if (s.drawingId == index.drawingId && s.kind == kind && s.item.compare(file, Qt::CaseInsensitive) == 0)
                    id = s.id;
        if (const Shortcut* c = linkeddata::conflict(m_linked->list, kind, file, id)) {
            m_commandLine->print(Ld::tr("Linked Data: \"%1\" was not shared: the project already has one with this name, from %2 (%3). Rename yours first.")
                                     .arg(name, QFileInfo(c->source).fileName(), c->user));
            continue;
        }
        if (id.isEmpty())
            id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        const Shortcut* s = linkeddata::find(m_linked->list, id);
        if (s && !linkeddata::isSource(*s, project, m_filePath) && QFileInfo::exists(linkeddata::sourcePath(*s, project))) {
            if (!args.isEmpty()
                || QMessageBox::question(this, QStringLiteral("InfoModel 3D"),
                                         Ld::tr("\"%1\" is shared from another drawing:\n%2\n\nShare it from this drawing from now on?")
                                             .arg(name, native(linkeddata::sourcePath(*s, project))))
                       != QMessageBox::Yes)
                continue;
            takeOver << id;
        }
        if (!index.publication(file))
            index.publications.push_back({id, file});
        create << id;
    }
    if (create.isEmpty())
        return;
    setProject(index, project, m_filePath);
    auto civil = m_doc->civilData();
    civil[linkeddata::kFile] = linkeddata::save(index);
    m_doc->setCivilData(std::move(civil), Ld::tr("Create Linked Data"));
    m_linked->create = create;
    m_linked->takeOver = takeOver;
    const bool saved = saveDrawing(); // publica (linkedPublish)
    m_linked->create.clear();
    m_linked->takeOver.clear();
    if (!saved)
        m_doc->undoStack()->undo();
    fillLinkedTree();
}

void MainWindow::linkedPublish()
{
    // Depois de salvar o desenho: os objetos compartilhados que mudaram vão para a pasta comum.
    const Index index = linkeddata::load(m_doc->civilData());
    if (index.publications.empty() || !im3d::isIm3dPath(m_filePath))
        return;
    linkeddata::PublishContext ctx;
    ctx.project = linkeddata::findProject(linkedFolders());
    if (ctx.project.isEmpty()) {
        m_commandLine->print(Ld::tr("Linked Data: project folder not found (%1). The team did not get this version; save again when the folder is available.")
                                 .arg(native(index.project)));
        return;
    }
    ctx.drawingPath = m_filePath;
    ctx.user = userName();
    ctx.coordSystem = m_doc->coordSystem();
    ctx.create = m_linked->create;
    ctx.takeOver = m_linked->takeOver;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const linkeddata::PublishReport r = linkeddata::publish(m_doc->civilData(), index, ctx);
    QApplication::restoreOverrideCursor();
    const QString sep = QStringLiteral(", ");
    if (!r.created.isEmpty())
        m_commandLine->print(Ld::tr("Linked Data: shared %1.").arg(r.created.join(sep)));
    if (!r.updated.isEmpty())
        m_commandLine->print(Ld::tr("Linked Data: new version for the team: %1.").arg(r.updated.join(sep)));
    if (!r.missing.isEmpty())
        m_commandLine->print(Ld::tr("Linked Data: no longer in this drawing: %1. Who references them keeps the last version.").arg(r.missing.join(sep)));
    if (!r.foreign.isEmpty())
        m_commandLine->print(Ld::tr("Linked Data: %1 still come from the original drawing, not from this copy. To share them from here, use Create Linked Data.")
                                 .arg(r.foreign.join(sep)));
    for (const QString& e : r.errors)
        m_commandLine->print(Ld::tr("Linked Data: not shared: %1.").arg(e));
    linkedScan(true);
}

// ---------------------------------------------------------------- Create Reference

void MainWindow::linkedReference(const QString& args, QStringList ids)
{
    linkedScan(true);
    if (m_linked->project.isEmpty())
        linkedSetFolder(QString());
    if (m_linked->project.isEmpty())
        return;
    if (m_doc->editSpace() != 0) {
        m_commandLine->print(Ld::tr("Linked Data: go to the Model tab first."));
        return;
    }
    Index index = linkeddata::load(m_doc->civilData());
    const std::set<QString> shown = civilFilesShown();
    auto active = [&](const QString& id) {
        const linkeddata::Reference* r = index.referenceById(id);
        return r && shown.count(r->file);
    };
    auto own = [&](const Shortcut& s) { return index.publicationById(s.id) && linkeddata::isSource(s, m_linked->project, m_filePath); };
    if (ids.isEmpty()) {
        std::vector<Choice> choices;
        for (const Shortcut& s : m_linked->list) {
            const linkeddata::TypeDef* type = linkeddata::typeOfKind(s.kind);
            if (!type)
                continue;
            const bool free = !active(s.id) && !own(s);
            choices.push_back({s.id, linkeddata::tr(type->label), QString::fromLatin1(type->icon), s.name,
                               own(s) ? Ld::tr("From this drawing") : active(s.id) ? Ld::tr("Already referenced") : stamp(s), free});
            if (!args.isEmpty() && free && wanted(args, s.name))
                ids << s.id;
        }
        if (choices.empty()) {
            m_commandLine->print(Ld::tr("Linked Data: nothing was shared in %1 yet.").arg(native(m_linked->project)));
            return;
        }
        if (args.isEmpty())
            ids = choose(this, Ld::tr("Create Reference"),
                         Ld::tr("Choose the objects to bring to this drawing. They are updated when the person who made them saves."),
                         Ld::tr("Create Reference"), choices);
        else if (ids.isEmpty())
            m_commandLine->print(Ld::tr("Linked Data: nothing to reference."));
    }
    linkeddata::Civil changes;
    QStringList names;
    bool asked = false;
    for (const QString& id : ids) {
        const Shortcut* s = linkeddata::find(m_linked->list, id);
        if (!s || active(id))
            continue;
        if (own(*s)) {
            m_commandLine->print(Ld::tr("Linked Data: \"%1\" comes from this drawing.").arg(s->name));
            continue;
        }
        // Já existe um objeto com esse nome aqui (que não é uma referência apagada da tela).
        const linkeddata::Reference* stale = index.referenceById(id);
        const bool taken = std::any_of(m_doc->civilData().begin(), m_doc->civilData().end(), [&](const auto& c) {
            return c.first.compare(s->item, Qt::CaseInsensitive) == 0 && !(stale && stale->file.compare(c.first, Qt::CaseInsensitive) == 0);
        });
        if (taken) {
            m_commandLine->print(Ld::tr("Linked Data: \"%1\" was not referenced: this drawing already has an object with this name.").arg(s->name));
            continue;
        }
        if (!asked && !s->coordSystem.isEmpty() && !m_doc->coordSystem().isEmpty() && s->coordSystem != m_doc->coordSystem()) {
            asked = true;
            m_commandLine->print(Ld::tr("Linked Data: \"%1\" is in %2 and this drawing is in %3.").arg(s->name, s->coordSystem, m_doc->coordSystem()));
            if (args.isEmpty()
                && QMessageBox::warning(this, QStringLiteral("InfoModel 3D"),
                                        Ld::tr("\"%1\" is in %2 and this drawing is in %3.\nThe object keeps its own coordinates and may appear in "
                                               "the wrong place. Reference it anyway?")
                                            .arg(s->name, s->coordSystem, m_doc->coordSystem()),
                                        QMessageBox::Yes | QMessageBox::No)
                       != QMessageBox::Yes)
                return;
        }
        Shortcut now;
        QByteArray xml;
        QString error;
        if (!linkeddata::read(s->path, now, &xml, &error)) {
            m_commandLine->print(Ld::tr("Linked Data: could not read \"%1\": %2.").arg(s->name, error));
            continue;
        }
        if (stale && stale->file != now.item)
            changes[stale->file] = QByteArray();
        index.removeReference(id);
        index.references.push_back({id, now.item, now.rev, now.hash, linkeddata::profileNames(xml)});
        changes[now.item] = xml;
        names << now.name;
    }
    if (names.isEmpty())
        return;
    setProject(index, m_linked->project, m_filePath);
    changes[linkeddata::kFile] = linkeddata::save(index);
    const bool first = m_doc->entities().empty();
    QApplication::setOverrideCursor(Qt::WaitCursor);
    applyCivil(changes, Ld::tr("Create Reference"), first);
    QApplication::restoreOverrideCursor();
    m_commandLine->print(Ld::tr("Linked Data: referenced %1. They are updated when the person who made them saves.").arg(names.join(QStringLiteral(", "))));
    fillLinkedTree();
}

void MainWindow::linkedSync(const QStringList& ids, bool automatic)
{
    LinkedDataState& st = *m_linked;
    if (!automatic)
        linkedScan(true);
    if (!st.loaded || st.project.isEmpty()) {
        if (!automatic)
            m_commandLine->print(Ld::tr("Linked Data: project folder not found."));
        return;
    }
    Index index = linkeddata::load(m_doc->civilData());
    std::vector<const Shortcut*> pending;
    for (const linkeddata::Reference& r : index.references) {
        const Shortcut* s = linkeddata::find(st.list, r.id);
        if (s && s->hash != r.hash && (ids.isEmpty() || ids.contains(r.id)) && !(automatic && st.failed.count(r.id) && st.failed[r.id] == s->modified))
            pending.push_back(s);
    }
    if (!pending.empty()) {
        // Apagada da tela: a sincronização não traz de volta.
        const std::set<QString> shown = civilFilesShown();
        std::erase_if(pending, [&](const Shortcut* s) { return !shown.count(index.referenceById(s->id)->file); });
    }
    if (pending.empty()) {
        if (!automatic)
            m_commandLine->print(Ld::tr("Linked Data: everything is up to date."));
        return;
    }
    // A sincronização automática espera a pessoa terminar o que está fazendo; e não entra no meio
    // de um desfazer (perderia o Ctrl+Y).
    if (m_doc->editSpace() != 0 || (automatic && (m_tools->isActive() || QApplication::activeModalWidget() || QApplication::activePopupWidget()
                                                  || QApplication::mouseButtons() != Qt::NoButton || (m_textEditor && m_textEditor->isOpen())
                                                  || m_doc->undoStack()->canRedo()))) {
        if (!automatic)
            m_commandLine->print(Ld::tr("Linked Data: go to the Model tab first."));
        return;
    }
    linkeddata::Civil changes;
    QStringList done;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    for (const Shortcut* s : pending) {
        Shortcut now;
        QByteArray xml;
        QString error;
        if (!linkeddata::read(s->path, now, &xml, &error) || now.id != s->id) {
            st.failed[s->id] = s->modified;
            if (!automatic)
                m_commandLine->print(Ld::tr("Linked Data: could not read \"%1\": %2.").arg(s->name, error));
            continue;
        }
        for (linkeddata::Reference& r : index.references) {
            if (r.id != s->id)
                continue;
            QStringList renamed;
            changes[r.file] = linkeddata::merged(m_doc->civilData().at(r.file), xml, r, &renamed);
            for (const QString& n : renamed)
                m_commandLine->print(Ld::tr("Linked Data: \"%1\" now has a profile with the same name as yours; yours is \"%2\".").arg(now.name, n));
            r.rev = now.rev;
            r.hash = now.hash;
            r.profiles = linkeddata::profileNames(xml);
        }
        done << QStringLiteral("%1 (%2)").arg(now.name, stamp(now));
    }
    if (!done.isEmpty()) {
        changes[linkeddata::kFile] = linkeddata::save(index);
        applyCivil(changes, Ld::tr("Synchronize Linked Data"), false);
    }
    QApplication::restoreOverrideCursor();
    if (!done.isEmpty())
        m_commandLine->print(Ld::tr("Linked Data updated: %1.").arg(done.join(QStringLiteral(", "))));
    fillLinkedTree();
}

void MainWindow::linkedPromote(const QString& file)
{
    Index index = linkeddata::load(m_doc->civilData());
    const linkeddata::Reference* r = index.reference(file);
    if (!r)
        return;
    index.removeReference(QString(r->id));
    auto civil = m_doc->civilData();
    civil[linkeddata::kFile] = linkeddata::save(index);
    m_doc->setCivilData(std::move(civil), Ld::tr("Promote Reference"));
    QString name;
    landxml::kindOf(m_doc->civilData().at(file), &name);
    m_commandLine->print(Ld::tr("Linked Data: \"%1\" now belongs to this drawing and no longer follows the original.").arg(name));
    fillLinkedTree();
}

bool MainWindow::linkedCommand(const QString& name, const QString& args)
{
    auto is = [&](std::initializer_list<const char*> names) {
        return std::any_of(names.begin(), names.end(), [&](const char* n) { return name == QLatin1String(n); });
    };
    if (is({"CREATELINKEDDATA", "CRIARLINKEDDATA"}))
        linkedCreate(args.trimmed(), {});
    else if (is({"CREATEREFERENCE", "CRIARREFERENCIA"}))
        linkedReference(args.trimmed(), {});
    else if (is({"SYNCLINKEDDATA", "SINCRONIZARLINKEDDATA"}))
        linkedSync({}, false);
    else if (is({"SETPROJECTFOLDER", "PASTAPROJETO"}))
        linkedSetFolder(args);
    else if (is({"ASSOCIATEPROJECT", "ASSOCIARPROJETO"}))
        linkedAssociate(true);
    else
        return false;
    return true;
}

// ---------------------------------------------------------------- Project Explorer

void MainWindow::fillLinkedTree()
{
    // Árvore ainda vazia (painel fechado): refreshCivil a monta quando o painel abrir.
    if (!m_prospector || !m_linked || m_prospector->topLevelItemCount() == 0)
        return;
    QTreeWidgetItem* root = nullptr;
    for (int i = 0; i < m_prospector->topLevelItemCount(); ++i)
        if (m_prospector->topLevelItem(i)->data(0, kNodeRole).toInt() == RootNode)
            root = m_prospector->topLevelItem(i);
    QSet<QString> open;
    const bool fresh = !root || root->childCount() == 0;
    if (!root) {
        root = new QTreeWidgetItem(m_prospector, {Ld::tr("Linked Data")});
        root->setIcon(0, Icons::get(QStringLiteral("civ_shortcut")));
        root->setData(0, kNodeRole, RootNode);
        QFont bold = root->font(0);
        bold.setBold(true);
        root->setFont(0, bold);
    }
    for (int i = 0; i < root->childCount(); ++i)
        if (root->child(i)->isExpanded())
            open.insert(root->child(i)->text(0));
    qDeleteAll(root->takeChildren());

    const LinkedDataState& st = *m_linked;
    const Index index = linkeddata::load(m_doc->civilData());
    const std::set<QString> shown = civilFilesShown();
    root->setToolTip(1, QString());
    if (!st.project.isEmpty()) {
        const QString folder = native(st.project);
        root->setText(1, index.project.isEmpty() ? folder : Ld::tr("%1 (associated)").arg(folder));
        root->setToolTip(1, folder);
    } else if (!st.loaded) {
        root->setText(1, QString());
    } else {
        root->setText(1, index.project.isEmpty() ? Ld::tr("Right-click to set the project folder")
                                                 : Ld::tr("Folder not found: %1").arg(native(index.project)));
    }
    const QColor dim(0x8a, 0x94, 0xa6);
    const QColor warn(0xe0, 0x9a, 0x2b);
    for (const linkeddata::TypeDef& t : linkeddata::types()) {
        const QString kind = QString::fromLatin1(t.kind);
        auto* type = new QTreeWidgetItem(root, {linkeddata::tr(t.label)});
        type->setIcon(0, Icons::get(QString::fromLatin1(t.icon)));
        type->setData(0, kNodeRole, TypeNode);
        for (const Shortcut& s : st.list) {
            if (kind.isEmpty() || s.kind != kind)
                continue;
            const linkeddata::Reference* r = index.referenceById(s.id);
            if (r && !shown.count(r->file))
                r = nullptr;
            const bool own = index.publicationById(s.id) && linkeddata::isSource(s, st.project, m_filePath);
            const bool late = r && r->hash != s.hash;
            const QString state = s.missing ? Ld::tr("Deleted in the original drawing")
                                  : own     ? Ld::tr("From this drawing")
                                  : late    ? Ld::tr("Referenced, update available")
                                  : r       ? Ld::tr("Referenced, up to date")
                                            : Ld::tr("Not referenced");
            auto* it = new QTreeWidgetItem(type, {s.name, QStringLiteral("%1 - %2").arg(state, stamp(s))});
            it->setIcon(0, Icons::get(QString::fromLatin1(t.icon)));
            it->setData(0, kNodeRole, ItemNode);
            it->setData(0, kIdRole, s.id);
            if (r)
                it->setData(0, kKeyRole, r->file);
            if (s.missing || late)
                it->setForeground(1, warn);
            const QString tip = Ld::tr("Original drawing: %1").arg(native(linkeddata::sourcePath(s, st.project)));
            it->setToolTip(0, tip);
            it->setToolTip(1, tip);
        }
        // Referências cujo arquivo sumiu do projeto: o objeto continua no desenho, sem atualizar.
        if (st.loaded)
            for (const linkeddata::Reference& r : index.references) {
                if (!shown.count(r.file) || linkeddata::find(st.list, r.id))
                    continue;
                QString name;
                if (civilstyle::kindOfItem(m_doc->civilData().at(r.file)) != kind)
                    continue;
                landxml::kindOf(m_doc->civilData().at(r.file), &name);
                auto* it = new QTreeWidgetItem(type, {name, Ld::tr("Not found in the project folder")});
                it->setIcon(0, Icons::get(QString::fromLatin1(t.icon)));
                it->setData(0, kNodeRole, BrokenNode);
                it->setData(0, kKeyRole, r.file);
                it->setForeground(1, warn);
            }
        if (type->childCount())
            type->setText(1, QString::number(type->childCount()));
        else
            type->setForeground(0, dim);
        type->setExpanded(fresh ? type->childCount() > 0 : open.contains(type->text(0)));
    }
    if (fresh)
        root->setExpanded(true);
    // Na árvore do desenho, os objetos que são referências aparecem marcados.
    for (QTreeWidgetItemIterator it(m_prospector); *it; ++it) {
        const QString file = (*it)->data(0, kKeyRole + 1).toString();
        if (file.isEmpty())
            continue;
        QFont f = (*it)->font(0);
        const bool linked = index.reference(file) != nullptr;
        if (f.italic() != linked) {
            f.setItalic(linked);
            (*it)->setFont(0, f);
            (*it)->setToolTip(0, linked ? Ld::tr("Linked Data reference: edited only in the original drawing") : QString());
        }
    }
}

bool MainWindow::linkedMenu(QTreeWidgetItem* item, const QPoint& at)
{
    const int node = item ? item->data(0, kNodeRole).toInt() : NoNode;
    if (node == NoNode)
        return false;
    const LinkedDataState& st = *m_linked;
    const Index index = linkeddata::load(m_doc->civilData());
    QMenu menu(this);
    if (node == RootNode || node == TypeNode) {
        menu.addAction(Icons::get(QStringLiteral("civ_folder")), Ld::tr("Set Project Folder..."), this, [this] { linkedSetFolder(QString()); });
        QAction* assoc = menu.addAction(Ld::tr("Associate Project to Current Drawing"));
        assoc->setCheckable(true);
        assoc->setChecked(!index.project.isEmpty());
        connect(assoc, &QAction::triggered, this, [this](bool on) { linkedAssociate(on); });
        menu.addSeparator();
        menu.addAction(Icons::get(QStringLiteral("civ_shortcut")), Ld::tr("Create Linked Data..."), this, [this] { linkedCreate(QString(), {}); });
        menu.addAction(Ld::tr("Create Reference..."), this, [this] { linkedReference(QString(), {}); });
        menu.addSeparator();
        menu.addAction(Ld::tr("Synchronize"), this, [this] { linkedSync({}, false); });
        QAction* automatic = menu.addAction(Ld::tr("Synchronize Automatically"));
        automatic->setCheckable(true);
        automatic->setChecked(QSettings().value(kAutoSetting, true).toBool());
        connect(automatic, &QAction::triggered, this, [](bool on) { QSettings().setValue(kAutoSetting, on); });
        QAction* folder = menu.addAction(Ld::tr("Open Project Folder"), this, [project = st.project] {
            QDesktopServices::openUrl(QUrl::fromLocalFile(project + QLatin1Char('/') + linkeddata::kFolder));
        });
        folder->setEnabled(!st.project.isEmpty());
    } else {
        const QString file = item->data(0, kKeyRole).toString(); // no desenho, se for uma referência
        const QString id = item->data(0, kIdRole).toString();
        const Shortcut* s = linkeddata::find(st.list, id);
        const bool own = s && index.publicationById(id) && linkeddata::isSource(*s, st.project, m_filePath);
        if (s && file.isEmpty() && !own)
            menu.addAction(Icons::get(QStringLiteral("civ_shortcut")), Ld::tr("Create Reference"), this, [this, id] { linkedReference(QString(), {id}); });
        if (!file.isEmpty()) {
            menu.addAction(Icons::get(QStringLiteral("zoomext")), Ld::tr("Zoom to"), this, [this, file] { civilZoom(file, false); });
            if (s)
                menu.addAction(Ld::tr("Synchronize"), this, [this, id] { linkedSync({id}, false); });
            menu.addAction(Ld::tr("Promote (stop following the original)"), this, [this, file] { linkedPromote(file); });
        }
        if (s) {
            const QString source = linkeddata::sourcePath(*s, st.project);
            if (!own)
                menu.addAction(Ld::tr("Open Original Drawing"), this, [this, source] { openDrawing(source); })->setEnabled(QFileInfo::exists(source));
            menu.addSeparator();
            menu.addAction(Ld::tr("Remove from Linked Data..."), this, [this, path = s->path, name = s->name, user = s->user] {
                if (QMessageBox::question(this, QStringLiteral("InfoModel 3D"),
                                          Ld::tr("Stop sharing \"%1\" (shared by %2) with the whole team?\n\nThe object stays in the original drawing "
                                                 "and in the drawings that reference it, but these no longer get new versions.")
                                              .arg(name, user))
                    != QMessageBox::Yes)
                    return;
                if (!QFile::remove(path))
                    m_commandLine->print(Ld::tr("Linked Data: could not remove \"%1\".").arg(name));
                linkedScan(true);
            });
        }
    }
    menu.exec(at);
    return true;
}

void MainWindow::linkedObjectMenu(QMenu& menu, const QString& file)
{
    // Botão direito num objeto do desenho (Project Explorer).
    const auto it = m_doc->civilData().find(file);
    if (it == m_doc->civilData().end() || !linkeddata::typeOfKind(civilstyle::kindOfItem(it->second)))
        return;
    const Index index = linkeddata::load(m_doc->civilData());
    if (const linkeddata::Reference* r = index.reference(file)) {
        menu.addAction(Ld::tr("Synchronize"), this, [this, id = r->id] { linkedSync({id}, false); });
        menu.addAction(Ld::tr("Promote (stop following the original)"), this, [this, file] { linkedPromote(file); });
    } else {
        menu.addAction(Icons::get(QStringLiteral("civ_shortcut")), Ld::tr("Share in Linked Data"), this, [this, file] { linkedCreate(QString(), {file}); });
    }
}
