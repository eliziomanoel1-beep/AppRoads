// Abas de contexto Layout e Layout Tools (aparecem só numa folha de layout), como no
// AutoCAD/Civil 3D: nova folha, configurar página, viewports (retangular, poligonal,
// de objeto), recortar (VPCLIP), travar, e os elementos da folha: norte (NORTHARROW),
// barra de escala (SCALEBAR) e legenda das layers (LEGEND).
#include "MainWindow.h"

#include "CommandLine.h"
#include "Document.h"
#include "Entity.h"
#include "Icons.h"
#include "Ribbon.h"
#include "ToolManager.h"

#include <QLocale>
#include <QMenu>
#include <QToolButton>

#include <algorithm>
#include <cmath>
#include <set>

namespace {

constexpr double kPiL = 3.14159265358979323846;

EntityPtr poly(std::vector<WorldPoint> pts, bool closed = true)
{
    return std::make_shared<PolylineEntity>(std::move(pts), closed);
}

EntityPtr solid(std::vector<WorldPoint> loop)
{
    return std::make_shared<HatchEntity>(std::vector<std::vector<WorldPoint>>{std::move(loop)}, QStringLiteral("SOLID"), 1.0, 0.0);
}

EntityPtr text(const WorldPoint& at, double h, const QString& s)
{
    auto t = std::make_shared<TextEntity>(at, h, 0.0, s);
    return t;
}

// Texto centrado em x (a largura vem da própria fonte).
EntityPtr centeredText(const WorldPoint& at, double h, const QString& s)
{
    auto t = std::make_shared<TextEntity>(at, h, 0.0, s);
    t->position.x -= t->width() / 2.0;
    return t;
}

QString niceNumber(double v)
{
    QString s = QLocale().toString(v, 'f', 3);
    while (s.contains(QLatin1Char('.')) && (s.endsWith(QLatin1Char('0')) || s.endsWith(QLatin1Char('.'))))
        s.chop(1);
    return s;
}

} // namespace

void MainWindow::createLayoutRibbon()
{
    auto icon = [](const char* name) { return Icons::get(QString::fromLatin1(name)); };
    auto run = [this](const char* command) {
        const QString c = QString::fromLatin1(command);
        return [this, c] { runFromMenu(c); };
    };
    // Viewport: o botão faz a retangular; a seta tem Poligonal e De objeto (como no AutoCAD).
    auto addViewportPanel = [this, icon, run](const QString& tab) {
        RibbonPanel* vp = m_ribbon->addPanel(tab, tr("Layout Viewports"));
        QToolButton* rect = vp->addSmall(icon("vp_4"), tr("Rectangular"), tr("Create a rectangular viewport (MVIEW)"), run("MVIEW"));
        auto* menu = new QMenu(rect);
        menu->addAction(icon("vp_4"), tr("Rectangular"), this, [this] { runFromMenu(QStringLiteral("MVIEW")); });
        menu->addAction(icon("vp_4"), tr("Polygonal"), this, [this] {
            runFromMenu(QStringLiteral("MVIEW"));
            if (m_tools->isActive())
                m_tools->input(QStringLiteral("P"));
        });
        menu->addAction(icon("vp_4"), tr("Object"), this, [this] {
            runFromMenu(QStringLiteral("MVIEW"));
            if (m_tools->isActive())
                m_tools->input(QStringLiteral("O"));
        });
        rect->setMenu(menu);
        rect->setPopupMode(QToolButton::MenuButtonPopup);
        vp->addSmall(icon("xclip"), tr("Clip"), tr("Clip a viewport with a closed object or a polygon (VPCLIP)"), run("VPCLIP"));
        QToolButton* lock = vp->addSmall(icon("lock"), tr("Lock"), tr("Lock the viewport so the view cannot change (VPLOCK)"), run("VPLOCK ON"));
        auto* lockMenu = new QMenu(lock);
        lockMenu->addAction(icon("lock"), tr("Lock"), this, [this] { runFromMenu(QStringLiteral("VPLOCK ON")); });
        lockMenu->addAction(icon("unlock"), tr("Unlock"), this, [this] { runFromMenu(QStringLiteral("VPLOCK OFF")); });
        lock->setMenu(lockMenu);
        lock->setPopupMode(QToolButton::MenuButtonPopup);
    };

    // --- Aba Layout
    m_layoutTab = tr("Layout");
    RibbonPanel* layoutPanel = m_ribbon->addPanel(m_layoutTab, tr("Layout"));
    QToolButton* newLayout = layoutPanel->addLarge(icon("new"), tr("New"), tr("New layout (LAYOUT New)"), run("LAYOUT N"));
    auto* newMenu = new QMenu(newLayout);
    newMenu->addAction(icon("new"), tr("New Layout"), this, [this] { runFromMenu(QStringLiteral("LAYOUT N")); });
    newMenu->addAction(icon("open"), tr("From Other Drawing..."), this, [this] { runFromMenu(QStringLiteral("ADCENTER")); });
    newLayout->setMenu(newMenu);
    newLayout->setPopupMode(QToolButton::MenuButtonPopup);
    layoutPanel->addLarge(icon("pagesetup"), tr("Page Setup"), tr("Page setup of this sheet (PAGESETUP)"), run("PAGESETUP"));
    addViewportPanel(m_layoutTab);
    RibbonPanel* sheet = m_ribbon->addPanel(m_layoutTab, tr("Plot"));
    sheet->addLarge(icon("plot"), tr("Plot"), tr("Plot this sheet (PLOT)"), run("PLOT"));
    sheet->addSmall(icon("pdf"), tr("Export PDF"), tr("Export this sheet to PDF (EXPORTPDF)"), run("EXPORTPDF"));

    // --- Aba Layout Tools: viewports e os elementos da folha.
    m_layoutToolsTab = tr("Layout Tools");
    addViewportPanel(m_layoutToolsTab);
    RibbonPanel* elements = m_ribbon->addPanel(m_layoutToolsTab, tr("Layout Elements"));
    QToolButton* legend = elements->addLarge(icon("layers"), tr("Legend"),
                                             tr("Legend of the layers shown in a viewport (LEGEND)"), run("LEGEND"));
    Q_UNUSED(legend);
    QToolButton* north = elements->addLarge(icon("northarrow"), tr("North Arrow"), tr("Insert a north arrow on the sheet (NORTHARROW)"),
                                            run("NORTHARROW"));
    auto* northMenu = new QMenu(north);
    const std::pair<int, QString> northStyles[] = {{1, tr("Arrow")}, {2, tr("Compass Rose")}, {3, tr("Simple")}};
    for (const auto& [style, label] : northStyles)
        northMenu->addAction(icon("northarrow"), label, this,
                             [this, style] { runFromMenu(QStringLiteral("NORTHARROW %1").arg(style)); });
    northMenu->addSeparator();
    northMenu->addAction(icon("northarrow"), tr("Link North Arrow to Viewport..."), this, [this] { runFromMenu(QStringLiteral("NORTHARROWLINK")); });
    northMenu->addAction(tr("Unlink North Arrow from Viewport"), this, [this] { runFromMenu(QStringLiteral("NORTHARROWUNLINK")); });
    north->setMenu(northMenu);
    north->setPopupMode(QToolButton::MenuButtonPopup);
    QToolButton* bar = elements->addLarge(icon("scalebar"), tr("Scale Bar"),
                                          tr("Insert a scale bar for the scale of a viewport (SCALEBAR)"), run("SCALEBAR"));
    auto* barMenu = new QMenu(bar);
    const std::pair<int, QString> barStyles[] = {{1, tr("Alternating")}, {2, tr("Line and Ticks")}};
    for (const auto& [style, label] : barStyles)
        barMenu->addAction(icon("scalebar"), label, this, [this, style] { runFromMenu(QStringLiteral("SCALEBAR %1").arg(style)); });
    bar->setMenu(barMenu);
    bar->setPopupMode(QToolButton::MenuButtonPopup);

    m_ribbon->setTabShown(m_layoutTab, false);
    m_ribbon->setTabShown(m_layoutToolsTab, false);
}

void MainWindow::refreshLayoutRibbon()
{
    if (m_layoutTab.isEmpty())
        return;
    const bool paper = m_doc->currentSpace() != 0;
    if (m_layoutRibbonShown == paper)
        return;
    m_layoutRibbonShown = paper;
    m_ribbon->setTabShown(m_layoutTab, paper);
    m_ribbon->setTabShown(m_layoutToolsTab, paper);
}

// Usa a viewport selecionada, a única da folha, ou pede para escolher.
void MainWindow::withViewport(const QString& prompt, std::function<void(quint64)> then)
{
    if (m_doc->currentSpace() == 0) {
        m_commandLine->print(tr("This command works on a layout. Click a layout tab first."));
        return;
    }
    if (m_doc->activeViewport()) {
        m_commandLine->print(tr("Double-click outside the viewport to return to the sheet first."));
        return;
    }
    for (quint64 id : m_doc->selection())
        if (const EntityPtr e = m_doc->entity(id); e && e->type() == EntityType::Viewport) {
            then(id);
            return;
        }
    std::vector<quint64> list;
    for (const auto& [id, e] : m_doc->entities())
        if (e->type() == EntityType::Viewport && e->space == m_doc->currentSpace())
            list.push_back(id);
    if (list.empty()) {
        m_commandLine->print(tr("This layout has no viewport. Create one with MVIEW."));
        return;
    }
    if (list.size() == 1) {
        then(list.front());
        return;
    }
    m_tools->startPickObject(prompt, [this, then](quint64 id) {
        const EntityPtr e = m_doc->entity(id);
        if (!e || e->type() != EntityType::Viewport) {
            m_commandLine->print(tr("That is not a viewport."));
            return;
        }
        then(id);
    });
}

// Cria um bloco com as peças e insere no ponto que o usuário indicar.
void MainWindow::placeLayoutElement(const QString& baseName, std::vector<EntityPtr> parts, const QString& description,
                                    std::function<void(BlockReference&)> setup)
{
    m_tools->startPickPoints({tr("Specify insertion point:")}, [this, baseName, parts, description, setup](const std::vector<WorldPoint>& pts) {
        if (pts.empty())
            return;
        BlockDefinition def;
        int n = 1;
        do {
            def.name = QStringLiteral("%1_%2").arg(baseName).arg(n++);
        } while (m_doc->block(def.name));
        def.entities = parts;
        def.description = description;
        m_doc->beginUndoGroup();
        m_doc->defineBlock(def, {}, false, description);
        auto ref = std::make_shared<BlockReference>(m_doc->block(def.name), pts.front());
        if (setup)
            setup(*ref);
        m_doc->addNewEntities({ref}, description);
        m_doc->endUndoGroup();
        m_commandLine->print(tr("%1 inserted (block %2).").arg(description, def.name));
    });
}

namespace {

const QString kNorthTag = QStringLiteral("VIEWPORT");

bool isNorthArrow(const Entity& e)
{
    if (e.type() != EntityType::BlockReference)
        return false;
    const auto& ref = static_cast<const BlockReference&>(e);
    return ref.block && ref.block->name.startsWith(QLatin1String("_NorthArrow"), Qt::CaseInsensitive);
}

QString linkedViewport(const BlockReference& ref)
{
    for (const auto& a : ref.attributes)
        if (a.tag.compare(kNorthTag, Qt::CaseInsensitive) == 0)
            return a.value.trimmed();
    return {};
}

// Viewports da folha numeradas pela ordem (a mesma do arquivo): 1, 2, 3...
std::vector<quint64> sheetViewports(const Document& doc, int space)
{
    std::vector<quint64> list;
    for (const auto& [id, e] : doc.entities())
        if (e->type() == EntityType::Viewport && e->space == space)
            list.push_back(id);
    return list;
}

// Ângulo (na folha) para onde o Norte do Model (+Y, coordenada N) aponta nessa viewport.
double northRotation(const ViewportEntity& vp)
{
    const WorldPoint v = vp.modelToPaper().applyVector({0.0, 1.0});
    if (std::abs(v.x) < 1e-15 && std::abs(v.y) < 1e-15)
        return 0.0;
    return normalizeAngle(std::atan2(v.y, v.x) - kPiL / 2.0);
}

} // namespace

void MainWindow::updateNorthArrows()
{
    // Cada norte ligado acompanha o giro da vista da sua viewport (sem passo de desfazer).
    if (m_updatingNorth)
        return;
    m_updatingNorth = true;
    std::vector<std::pair<quint64, EntityPtr>> changes;
    for (const auto& [id, e] : m_doc->entities()) {
        if (e->space == 0 || !isNorthArrow(*e))
            continue;
        const auto& ref = static_cast<const BlockReference&>(*e);
        const QString link = linkedViewport(ref);
        if (link.isEmpty())
            continue;
        const std::vector<quint64> vps = sheetViewports(*m_doc, e->space);
        const int n = link.toInt();
        if (n < 1 || n > int(vps.size()))
            continue;
        const auto vp = std::dynamic_pointer_cast<const ViewportEntity>(m_doc->entity(vps[size_t(n - 1)]));
        if (!vp)
            continue;
        const double rot = northRotation(*vp);
        double diff = std::abs(normalizeAngle(ref.rotation) - rot);
        diff = std::min(diff, 2.0 * kPiL - diff);
        if (diff < 1e-9)
            continue;
        auto copy = std::static_pointer_cast<BlockReference>(ref.clone());
        copy->rotation = rot;
        changes.push_back({id, copy});
    }
    for (const auto& [id, e] : changes)
        m_doc->updateQuietly(id, e);
    m_updatingNorth = false;
}

void MainWindow::linkNorthArrow(quint64 arrowId, bool link)
{
    const auto ref = std::dynamic_pointer_cast<const BlockReference>(m_doc->entity(arrowId));
    if (!ref || !isNorthArrow(*ref))
        return;
    auto apply = [this, arrowId](quint64 vpId) {
        const auto r = std::dynamic_pointer_cast<const BlockReference>(m_doc->entity(arrowId));
        if (!r || !r->block)
            return;
        m_doc->beginUndoGroup();
        // Norte antigo (sem o atributo): a definição ganha o atributo escondido da ligação.
        bool hasTag = false;
        for (const AttributeDefinition* a : r->block->attributeDefinitions())
            if (a->tag.compare(kNorthTag, Qt::CaseInsensitive) == 0)
                hasTag = true;
        if (!hasTag) {
            BlockDefinition def = *r->block;
            auto att = std::make_shared<AttributeDefinition>(kNorthTag, tr("Linked viewport"), QString(), WorldPoint{0, 0}, 2.5, 0.0);
            att->invisible = true;
            def.entities.push_back(att);
            m_doc->setBlockAttributes(def, {}, true, tr("North Arrow"));
        }
        const auto cur = std::dynamic_pointer_cast<const BlockReference>(m_doc->entity(arrowId));
        if (!cur) {
            m_doc->endUndoGroup();
            return;
        }
        auto copy = std::static_pointer_cast<BlockReference>(cur->clone());
        QString value;
        if (vpId) {
            const std::vector<quint64> vps = sheetViewports(*m_doc, cur->space);
            const auto it = std::find(vps.begin(), vps.end(), vpId);
            value = QString::number(int(it - vps.begin()) + 1);
            if (const auto vp = std::dynamic_pointer_cast<const ViewportEntity>(m_doc->entity(vpId)))
                copy->rotation = northRotation(*vp);
        }
        copy->setAttributeValue(kNorthTag, value);
        m_doc->replaceEntities({{arrowId, copy}}, tr("North Arrow"));
        m_doc->endUndoGroup();
        m_commandLine->print(vpId ? tr("North arrow linked to the viewport: it turns with the viewport view.")
                                  : tr("North arrow unlinked from the viewport."));
    };
    if (!link) {
        apply(0);
        return;
    }
    // A viewport: a única da folha, ou a que o usuário clicar.
    const std::vector<quint64> vps = sheetViewports(*m_doc, ref->space);
    if (vps.empty()) {
        m_commandLine->print(tr("This layout has no viewport. Create one with MVIEW."));
        return;
    }
    if (vps.size() == 1) {
        apply(vps.front());
        return;
    }
    m_tools->startPickObject(tr("Select the viewport the north arrow follows:"), [this, apply](quint64 id) {
        const EntityPtr e = m_doc->entity(id);
        if (!e || e->type() != EntityType::Viewport) {
            m_commandLine->print(tr("That is not a viewport."));
            return;
        }
        apply(id);
    });
}

void MainWindow::northArrow(int style)
{
    withViewport(tr("Select the viewport the north arrow refers to:"), [this, style](quint64 vpId) {
        const double S = 20.0; // mm na folha
        std::vector<EntityPtr> parts;
        const WorldPoint tip{0, S / 2};
        if (style == 2) { // rosa dos ventos
            const double r = S * 0.12;
            parts.push_back(std::make_shared<CircleEntity>(WorldPoint{0, 0}, S * 0.36));
            std::vector<WorldPoint> star;
            for (int i = 0; i < 4; ++i) {
                const double a = kPiL / 2 - i * kPiL / 2;
                star.push_back({S / 2 * std::cos(a), S / 2 * std::sin(a)});
                star.push_back({r * std::cos(a - kPiL / 4), r * std::sin(a - kPiL / 4)});
            }
            parts.push_back(poly(star));
            for (int i = 0; i < 4; ++i) { // metade de cada ponta cheia
                const double a = kPiL / 2 - i * kPiL / 2;
                parts.push_back(solid({{0, 0}, {S / 2 * std::cos(a), S / 2 * std::sin(a)},
                                       {r * std::cos(a - kPiL / 4), r * std::sin(a - kPiL / 4)}}));
            }
        } else if (style == 3) { // simples
            parts.push_back(poly({{0, -S / 2}, tip}, false));
            parts.push_back(poly({{-S * 0.15, S / 2 - S * 0.25}, tip, {S * 0.15, S / 2 - S * 0.25}}, false));
        } else { // seta com metade cheia
            const WorldPoint left{-S * 0.25, -S / 2}, right{S * 0.25, -S / 2}, notch{0, -S * 0.25};
            parts.push_back(poly({tip, left, notch, right}));
            parts.push_back(solid({tip, notch, right}));
        }
        parts.push_back(centeredText({0, S / 2 + S * 0.08}, S * 0.25, QStringLiteral("N")));
        // Atributo escondido com a viewport ligada: o norte gira junto com a vista dela.
        auto att = std::make_shared<AttributeDefinition>(kNorthTag, tr("Linked viewport"), QString(), WorldPoint{0, 0}, 2.5, 0.0);
        att->invisible = true;
        parts.push_back(att);
        const std::vector<quint64> vps = sheetViewports(*m_doc, m_doc->currentSpace());
        const auto it = std::find(vps.begin(), vps.end(), vpId);
        const QString number = it == vps.end() ? QString() : QString::number(int(it - vps.begin()) + 1);
        const auto vp = std::dynamic_pointer_cast<const ViewportEntity>(m_doc->entity(vpId));
        const double rot = vp ? northRotation(*vp) : 0.0;
        placeLayoutElement(QStringLiteral("_NorthArrow"), parts, tr("North Arrow"), [number, rot](BlockReference& ref) {
            ref.setAttributeValue(kNorthTag, number);
            ref.rotation = rot;
        });
    });
}

void MainWindow::scaleBar(int style)
{
    withViewport(tr("Select the viewport for the scale bar:"), [this, style](quint64 id) {
        const auto vp = std::static_pointer_cast<const ViewportEntity>(m_doc->entity(id));
        const double mmPerM = vp->viewScale; // folha (mm) por metro do Model
        if (mmPerM <= 0) {
            m_commandLine->print(tr("The viewport has no scale."));
            return;
        }
        // Comprimento redondo (1, 2 ou 5 x 10^n metros) que dê uns 80 mm na folha.
        const double want = 80.0 / mmPerM;
        const double p10 = std::pow(10.0, std::floor(std::log10(want)));
        double L = p10;
        for (double f : {1.0, 2.0, 5.0, 10.0})
            if (f * p10 <= want)
                L = f * p10;
        const int n = 4;
        const double len = L * mmPerM, seg = len / n, h = 3.0, th = 2.5;
        std::vector<EntityPtr> parts;
        if (style == 2) { // linha com marcas
            parts.push_back(poly({{0, 0}, {len, 0}}, false));
            for (int i = 0; i <= n; ++i)
                parts.push_back(poly({{i * seg, 0}, {i * seg, i == 0 || i == n ? h : h * 0.6}}, false));
        } else { // faixas alternadas
            parts.push_back(poly({{0, 0}, {len, 0}, {len, h}, {0, h}}));
            for (int i = 0; i < n; i += 2)
                parts.push_back(solid({{i * seg, 0}, {(i + 1) * seg, 0}, {(i + 1) * seg, h}, {i * seg, h}}));
            for (int i = 1; i < n; ++i)
                parts.push_back(poly({{i * seg, 0}, {i * seg, h}}, false));
        }
        for (int i = 0; i <= n; ++i) {
            QString label = niceNumber(L * i / n);
            if (i == n)
                label += QStringLiteral(" m");
            parts.push_back(centeredText({i * seg, h + 1.5}, th, label));
        }
        parts.push_back(centeredText({len / 2, -th - 2.0}, th,
                                     tr("Scale 1:%1").arg(QLocale().toString(vp->scaleDenominator(), 'g', 8))));
        placeLayoutElement(QStringLiteral("_ScaleBar"), parts, tr("Scale Bar"));
    });
}

void MainWindow::layerLegend()
{
    withViewport(tr("Select the viewport for the legend:"), [this](quint64 id) {
        const auto vp = std::static_pointer_cast<const ViewportEntity>(m_doc->entity(id));
        // O que aparece dentro da viewport: a caixa dela levada para o Model.
        Box model;
        const Affine toModel = vp->paperToModel();
        for (const WorldPoint& q : vp->outline())
            model.add(toModel.apply(q));
        std::set<QString> names;
        for (const auto& [eid, e] : m_doc->entities()) {
            if (e->space != 0)
                continue;
            const Layer* l = m_doc->layer(e->props.layer);
            if (!l || !l->visible() || l->name.compare(QLatin1String("Defpoints"), Qt::CaseInsensitive) == 0)
                continue;
            if (model.intersects(e->bounds(1.0)))
                names.insert(l->name);
        }
        if (names.empty()) {
            m_commandLine->print(tr("No visible layer has objects inside this viewport."));
            return;
        }
        const double th = 2.5, row = 6.0, swatch = 12.0, gap = 4.0;
        std::vector<EntityPtr> parts;
        auto title = std::make_shared<TextEntity>(WorldPoint{0, 0}, 3.5, 0.0, tr("LEGEND"));
        double width = title->width();
        parts.push_back(title);
        double y = -row;
        for (const QString& name : names) {
            const Layer* l = m_doc->layer(name);
            auto line = std::make_shared<PolylineEntity>(std::vector<WorldPoint>{{0, y + th / 2}, {swatch, y + th / 2}}, false);
            line->props.color = l->color;
            line->props.linetype = l->linetype;
            line->props.lineweight = l->lineweight;
            parts.push_back(line);
            auto t = std::make_shared<TextEntity>(WorldPoint{swatch + gap, y}, th, 0.0,
                                                  l->description.trimmed().isEmpty() ? l->name : l->description.trimmed());
            width = std::max(width, swatch + gap + t->width());
            parts.push_back(t);
            y -= row;
        }
        const double m = 3.0;
        parts.push_back(poly({{-m, y + row - m}, {width + m, y + row - m}, {width + m, 3.5 + m}, {-m, 3.5 + m}}));
        placeLayoutElement(QStringLiteral("_Legend"), parts, tr("Legend"));
    });
}

void MainWindow::viewportClip()
{
    withViewport(tr("Select viewport to clip:"), [this](quint64 id) {
        m_doc->clearSelection();
        m_tools->startViewportClip(id);
    });
}
