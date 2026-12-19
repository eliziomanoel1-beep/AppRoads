// BLOCK com a janela Block Definition e REFEDIT (editar o bloco no próprio desenho), como no AutoCAD.
#include "MainWindow.h"

#include "BlockDialogs.h"
#include "CommandLine.h"
#include "Document.h"
#include "DrawingView.h"
#include "Icons.h"
#include "Ribbon.h"
#include "ToolManager.h"

#include <QTimer>

#include <set>

// BLOCK: abre a janela; Pick point / Select objects voltam para ela depois de pegar no desenho.
void MainWindow::blockDefinition(bool fresh)
{
    if (fresh) {
        if (m_tools->isActive())
            m_tools->cancel();
        BlockDefinitionState s;
        // Com objetos já selecionados (PICKFIRST), eles entram na janela, como no AutoCAD.
        s.objects.assign(m_doc->selection().begin(), m_doc->selection().end());
        s.name = m_blockState.name.isEmpty() ? QString() : QString();
        m_blockState = s;
    }
    BlockDefinitionDialog dialog(m_doc, m_blockState, this);
    const int result = dialog.exec();
    if (result == BlockDefinitionDialog::PickPoint) {
        m_tools->startPickPoints({tr("Specify insertion base point:")}, [this](const std::vector<WorldPoint>& pts) {
            if (!pts.empty())
                m_blockState.base = pts.front();
            QTimer::singleShot(0, this, [this] { blockDefinition(false); });
        });
        return;
    }
    if (result == BlockDefinitionDialog::SelectObjects || result == BlockDefinitionDialog::QuickSelect) {
        if (result == BlockDefinitionDialog::QuickSelect) {
            quickSelect();
            m_blockState.objects.assign(m_doc->selection().begin(), m_doc->selection().end());
            QTimer::singleShot(0, this, [this] { blockDefinition(false); });
            return;
        }
        m_doc->select(std::vector<quint64>(m_blockState.objects.begin(), m_blockState.objects.end()));
        m_tools->startSelectObjects([this] {
            m_blockState.objects.assign(m_doc->selection().begin(), m_doc->selection().end());
            QTimer::singleShot(0, this, [this] { blockDefinition(false); });
        });
        return;
    }
    if (result != QDialog::Accepted)
        return;
    // "Specify On-screen": pergunta depois de fechar a janela.
    if (m_blockState.baseOnScreen) {
        m_blockState.baseOnScreen = false;
        m_tools->startPickPoints({tr("Specify insertion base point:")}, [this](const std::vector<WorldPoint>& pts) {
            if (!pts.empty())
                m_blockState.base = pts.front();
            m_blockState.baseOnScreen = true;
            QTimer::singleShot(0, this, [this] { finishBlockDefinition(); });
        });
        return;
    }
    finishBlockDefinition();
}

void MainWindow::finishBlockDefinition()
{
    if (m_blockState.objectsOnScreen && m_blockState.objects.empty()) {
        m_doc->clearSelection();
        m_tools->startSelectObjects([this] {
            m_blockState.objects.assign(m_doc->selection().begin(), m_doc->selection().end());
            m_blockState.objectsOnScreen = false;
            QTimer::singleShot(0, this, [this] { finishBlockDefinition(); });
        });
        return;
    }
    const BlockDefinitionState s = m_blockState;
    BlockDefinition def;
    if (const BlockDefPtr old = m_doc->block(s.name))
        def = *old; // redefinir mantém parâmetros dinâmicos etc.
    def.name = s.name;
    def.base = s.base;
    def.description = s.description;
    def.allowExploding = s.allowExploding;
    def.scaleUniformly = s.scaleUniformly;
    def.annotative = s.annotative;
    def.units = s.units;
    def.entities.clear();
    std::vector<quint64> ids;
    for (quint64 id : s.objects) {
        const EntityPtr e = m_doc->entity(id);
        if (!e)
            continue;
        if (e->type() == EntityType::BlockReference) {
            const auto& ref = static_cast<const BlockReference&>(*e);
            if (ref.block && (ref.block->name.compare(s.name, Qt::CaseInsensitive) == 0 || ref.block->uses(s.name))) {
                m_commandLine->print(tr("A block cannot contain itself."));
                return;
            }
        }
        def.entities.push_back(e);
        ids.push_back(id);
    }
    const bool redefined = m_doc->block(s.name) != nullptr;
    const QString what = redefined ? tr("Redefine block") : tr("Block");
    if (s.objectMode == 0)
        m_doc->defineBlock(def, {}, false, what); // manter os objetos como estão
    else
        m_doc->defineBlock(def, ids, s.objectMode == 1, what);
    m_commandLine->print(redefined ? tr("Block \"%1\" redefined (%n object(s)).", nullptr, int(def.entities.size())).arg(s.name)
                                   : tr("Block \"%1\" created (%n object(s)).", nullptr, int(def.entities.size())).arg(s.name));
    if (s.openEditor)
        blockEditor(s.name);
}

// ---------------------------------------------------------------- REFEDIT

void MainWindow::refEdit()
{
    if (m_refEdit.active) {
        m_commandLine->print(tr("** A reference is already being edited. Use REFCLOSE first. **"));
        return;
    }
    if (m_doc->inBlockEditor()) {
        m_commandLine->print(tr("REFEDIT does not work inside the Block Editor."));
        return;
    }
    quint64 refId = 0;
    if (m_doc->selection().size() == 1)
        if (const auto ref = std::dynamic_pointer_cast<const BlockReference>(m_doc->entity(*m_doc->selection().begin())); ref && ref->block)
            refId = *m_doc->selection().begin();
    if (!refId) {
        m_tools->startPickObject(tr("Select reference:"), [this](quint64 id) {
            const auto ref = std::dynamic_pointer_cast<const BlockReference>(m_doc->entity(id));
            if (!ref || !ref->block) {
                m_commandLine->print(tr("Selected object is not a block reference."));
                return;
            }
            m_doc->select({id});
            refEdit();
        });
        return;
    }
    const auto ref = std::static_pointer_cast<const BlockReference>(m_doc->entity(refId));
    if (ref->block->isXref()) {
        m_commandLine->print(tr("External references are edited in their own file (open it with XOPEN)."));
        return;
    }
    // Os objetos do bloco entram no desenho, no lugar da inserção (conjunto de trabalho);
    // a inserção some enquanto isso e o resto do desenho fica apagado.
    const Affine t = ref->transform();
    std::vector<EntityPtr> pieces;
    for (const EntityPtr& e : ref->block->entities) {
        std::shared_ptr<Entity> c = transformedClone(*e, t);
        c->space = ref->space;
        c->elevation += ref->elevation;
        pieces.push_back(c);
    }
    m_doc->clearSelection();
    m_doc->undoStack()->beginMacro(tr("Edit Reference"));
    const std::vector<quint64> ids = m_doc->addEntities(pieces, tr("Edit Reference"));
    m_doc->undoStack()->endMacro();
    m_refEdit = {};
    m_refEdit.active = true;
    m_refEdit.refId = refId;
    m_refEdit.ref = ref;
    m_refEdit.block = ref->block->name;
    m_refEdit.transform = t;
    m_refEdit.elevation = ref->elevation;
    m_refEdit.space = ref->space;
    m_refEdit.pieces.insert(ids.begin(), ids.end());
    std::set<quint64> faded;
    for (const auto& [id, e] : m_doc->entities())
        if (e->space == ref->space && !m_refEdit.pieces.count(id) && id != refId)
            faded.insert(id);
    m_doc->setTempHidden({ref});
    m_doc->setRefEditOn(true);
    m_doc->setRefEditFaded(faded);
    m_ribbon->setTabShown(m_refEditTab, true, true);
    m_commandLine->print(tr("Editing block \"%1\" in place. Draw or change the objects; objects you draw now go into the block.\n"
                            "Use REFCLOSE (or the Edit Reference tab) to save or discard reference changes.").arg(m_refEdit.block));
}

void MainWindow::refSet(bool add)
{
    if (!m_refEdit.active) {
        m_commandLine->print(tr("** Command not allowed unless a reference is checked out with REFEDIT command **"));
        return;
    }
    if (askSelection([this, add] { refSet(add); }))
        return;
    std::set<quint64> faded;
    for (const auto& [id, e] : m_doc->entities())
        if (m_doc->isRefEditFaded(id))
            faded.insert(id);
    int n = 0;
    for (quint64 id : m_doc->selection()) {
        if (add)
            n += int(faded.erase(id));
        else
            n += faded.insert(id).second ? 1 : 0;
    }
    m_doc->clearSelection();
    m_doc->setRefEditFaded(faded);
    m_commandLine->print(add ? tr("%n entity(ies) added to the working set.", nullptr, n) : tr("%n entity(ies) removed from the working set.", nullptr, n));
}

void MainWindow::refClose(bool save)
{
    if (!m_refEdit.active) {
        m_commandLine->print(tr("** Command not allowed unless a reference is checked out with REFEDIT command **"));
        return;
    }
    if (m_tools->isActive())
        m_tools->cancel();
    // Conjunto de trabalho: tudo no espaço que não está apagado (os objetos do bloco, os novos e os adicionados).
    std::vector<quint64> working;
    std::vector<EntityPtr> inside;
    const Affine back = m_refEdit.transform.inverted();
    for (const auto& [id, e] : m_doc->entities()) {
        if (e->space != m_refEdit.space || m_doc->isRefEditFaded(id) || id == m_refEdit.refId)
            continue;
        working.push_back(id);
        std::shared_ptr<Entity> c = transformedClone(*e, back);
        c->space = 0;
        c->elevation -= m_refEdit.elevation;
        inside.push_back(c);
    }
    const RefEditState state = m_refEdit;
    m_refEdit = {};
    m_doc->setTempHidden({});
    m_doc->setRefEditOn(false);
    m_doc->setRefEditFaded({});
    m_ribbon->setTabShown(m_refEditTab, false);
    m_doc->undoStack()->beginMacro(save ? tr("Save Reference Edits") : tr("Discard Reference Edits"));
    if (!working.empty())
        m_doc->removeEntities(working, tr("Edit Reference"));
    if (save) {
        if (const BlockDefPtr old = m_doc->block(state.block)) {
            BlockDefinition def = *old;
            def.entities = inside;
            m_doc->defineBlock(def, {}, false, tr("Save Reference Edits"));
        }
    }
    m_doc->undoStack()->endMacro();
    m_commandLine->print(save ? tr("Reference edits saved to \"%1\" (%n object(s)).", nullptr, int(inside.size())).arg(state.block)
                              : tr("Reference edits to \"%1\" discarded.").arg(state.block));
}
