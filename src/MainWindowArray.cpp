// Matriz associativa ao longo de um caminho: refaz os itens quando o caminho, os
// objetos de origem ou os parâmetros mudam (como a matriz associativa do AutoCAD).
#include "MainWindow.h"

#include "Document.h"
#include "PathArray.h"

#include <set>

void MainWindow::updatePathArrays()
{
    if (m_updatingArrays)
        return;
    m_updatingArrays = true;
    std::vector<BlockDefinition> rebuilt;
    std::set<QString> done;
    for (const auto& [id, e] : m_doc->entities()) {
        if (!isPathArray(*e))
            continue;
        const auto& ref = static_cast<const BlockReference&>(*e);
        const std::optional<PathArrayParams> params = PathArrayParams::parse(ref.xinfo);
        if (!params || !ref.block || !done.insert(ref.block->name.toUpper()).second)
            continue;
        // Assinatura: caminho + origem + parâmetros. Igual e o bloco é o que fizemos: nada a refazer.
        const EntityPtr path = findArrayPath(*m_doc, params->key, ref.space);
        const BlockDefPtr src = m_doc->block(params->source);
        if (!path || !src)
            continue;
        std::vector<Segment> segs;
        path->segments(segs, 1.0);
        QByteArray sig = params->toString().toUtf8();
        sig += QByteArray::number(ref.position.x, 'g', 15) + ',' + QByteArray::number(ref.position.y, 'g', 15) + ','
               + QByteArray::number(ref.rotation, 'g', 15) + ',' + QByteArray::number(ref.scaleX, 'g', 15) + ';';
        sig += QByteArray::number(quintptr(src.get()));
        for (const Segment& s : segs)
            sig += QByteArray::number(s.a.x, 'g', 12) + ',' + QByteArray::number(s.a.y, 'g', 12) + ';'
                   + QByteArray::number(s.b.x, 'g', 12) + ',' + QByteArray::number(s.b.y, 'g', 12) + ';';
        const QString key = ref.block->name.toUpper();
        if (const auto it = m_arraySig.find(key); it != m_arraySig.end() && it->second.first == sig
                                                   && it->second.second == ref.block.get())
            continue;
        if (std::optional<BlockDefinition> def = pathArrayBlock(*m_doc, ref, *params)) {
            m_doc->setBlockQuietly(*def);
            if (const BlockDefPtr now = m_doc->block(def->name))
                m_arraySig[key] = {sig, now.get()};
        }
    }
    m_updatingArrays = false;
}
