// AUDIT: verifica o desenho e corrige os erros encontrados, como no AutoCAD.
#include "MainWindow.h"
#include "CommandLine.h"
#include "Document.h"
#include "Entity.h"
#include "Properties.h"

#include <cmath>

namespace {

bool finiteBox(const Box& b)
{
    // Caixa vazia (objeto sem geometria) não é erro; número inválido é.
    if (b.minX > b.maxX && b.minY > b.maxY)
        return true;
    return std::isfinite(b.minX) && std::isfinite(b.minY) && std::isfinite(b.maxX) && std::isfinite(b.maxY)
           && std::abs(b.minX) < 1e15 && std::abs(b.maxX) < 1e15 && std::abs(b.minY) < 1e15 && std::abs(b.maxY) < 1e15;
}

} // namespace

void MainWindow::startAuditCommand()
{
    m_auditStep = 1;
    m_commandLine->print(tr("Fix any errors detected? [Yes/No] <N>:"));
}

bool MainWindow::auditInput(const QString& text)
{
    if (m_auditStep == 0)
        return false;
    const QString u = text.trimmed().toUpper();
    m_commandLine->print(QStringLiteral("> ") + text.trimmed());
    bool fix = false;
    if (u.isEmpty() || u == QLatin1String("N") || u == QLatin1String("NO") || u == QLatin1String("NAO")
        || u == QString::fromUtf8("NÃO"))
        fix = false;
    else if (u == QLatin1String("Y") || u == QLatin1String("YES") || u == QLatin1String("S") || u == QLatin1String("SIM"))
        fix = true;
    else {
        m_commandLine->print(tr("Invalid option."));
        m_commandLine->print(tr("Fix any errors detected? [Yes/No] <N>:"));
        return true;
    }
    m_auditStep = 0;
    runAudit(fix);
    return true;
}

void MainWindow::runAudit(bool fix)
{
    Document& doc = *m_doc;
    int found = 0, fixed = 0;
    auto report = [&](const QString& what, const QString& action) {
        ++found;
        m_commandLine->print(fix ? tr("%1  ... %2").arg(what, action) : what);
    };
    m_commandLine->print(tr("Auditing Header"));
    m_commandLine->print(tr("Auditing Tables"));
    // Layer atual que não existe.
    bool resetCurrentLayer = false;
    if (!doc.layer(doc.currentLayer())) {
        report(tr("Current layer \"%1\" does not exist.").arg(doc.currentLayer()), tr("set to 0"));
        resetCurrentLayer = true;
    }
    // Layers com tipo de linha desconhecido.
    std::vector<Layer> layers = doc.layers();
    bool layersChanged = false;
    for (Layer& l : layers)
        if (!l.linetype.isEmpty() && !findLinetype(l.linetype)) {
            report(tr("Layer \"%1\": linetype \"%2\" not found.").arg(l.name, l.linetype), tr("set to Continuous"));
            l.linetype = QStringLiteral("Continuous");
            layersChanged = true;
        }

    m_commandLine->print(tr("Auditing Entities"));
    std::vector<std::pair<quint64, EntityPtr>> changes;
    for (const auto& [id, e] : doc.entities()) {
        const QString type = e->typeName();
        // Geometria com números inválidos: apaga.
        if (!finiteBox(e->bounds(1.0))) {
            report(tr("%1 (handle %2): invalid coordinates.").arg(type).arg(id, 0, 16), tr("erased"));
            changes.push_back({id, nullptr});
            continue;
        }
        // Inserção de um bloco que não existe mais: apaga.
        if (e->type() == EntityType::BlockReference && !static_cast<const BlockReference&>(*e).block) {
            report(tr("%1 (handle %2): block definition missing.").arg(type).arg(id, 0, 16), tr("erased"));
            changes.push_back({id, nullptr});
            continue;
        }
        std::shared_ptr<Entity> copy;
        auto writable = [&]() -> Entity& {
            if (!copy)
                copy = e->clone();
            return *copy;
        };
        if (!doc.layer(e->props.layer)) {
            report(tr("%1 (handle %2): layer \"%3\" not found.").arg(type).arg(id, 0, 16).arg(e->props.layer), tr("set to 0"));
            writable().props.layer = QStringLiteral("0");
        }
        const QString lt = e->props.linetype;
        if (!lt.isEmpty() && lt.compare(QLatin1String(kByLayer), Qt::CaseInsensitive) != 0
            && lt.compare(QLatin1String(kByBlock), Qt::CaseInsensitive) != 0 && !findLinetype(lt)) {
            report(tr("%1 (handle %2): linetype \"%3\" not found.").arg(type).arg(id, 0, 16).arg(lt), tr("set to ByLayer"));
            writable().props.linetype = QString::fromLatin1(kByLayer);
        }
        if (e->type() == EntityType::Text) {
            const auto* t = dynamic_cast<const TextEntity*>(e.get());
            if (t && !t->style.isEmpty() && !doc.textStyle(t->style)) {
                report(tr("%1 (handle %2): text style \"%3\" not found.").arg(type).arg(id, 0, 16).arg(t->style), tr("set to Standard"));
                if (auto* w = dynamic_cast<TextEntity*>(&writable()))
                    w->style = QStringLiteral("Standard");
            }
        }
        if (copy)
            changes.push_back({id, copy});
    }

    if (fix && found > 0) {
        if (resetCurrentLayer)
            doc.setCurrentLayer(QStringLiteral("0"));
        if (layersChanged)
            doc.setLayers(layers, doc.currentLayer(), {}, tr("Audit"));
        if (!changes.empty())
            doc.modifyEntities(changes, {}, tr("Audit"));
        doc.regen();
        fixed = found;
    }
    m_commandLine->print(tr("Total errors found %1 fixed %2").arg(found).arg(fixed));
    if (found == 0)
        m_commandLine->print(tr("No errors found."));
    else if (!fix)
        m_commandLine->print(tr("Run AUDIT again and answer Yes to fix them."));
    if (m_view)
        m_view->update();
}
