// Workspaces (Drafting & Annotation / 3D Modeling) e as abas de modelagem 3D, como no AutoCAD:
// Home (3D), Solid, Surface, Mesh e Visualize.
#include "MainWindow.h"

#include "CommandLine.h"
#include "DrawingView.h"
#include "Icons.h"
#include "Ribbon.h"

#include <QComboBox>
#include <QCursor>
#include <QLayout>
#include <QMenu>
#include <QSettings>
#include <QToolButton>

namespace {

QIcon ic(const char* name) { return Icons::get(QString::fromLatin1(name)); }

} // namespace

// Comandos 3D que já têm botão mas ainda estão sendo construídos.
bool MainWindow::is3DPending(const QString& name) const
{
    static const QStringList pending = {
        // sólidos
        "THICKEN", "IMPRINT",
        "OFFSETEDGE", "TAPERFACES", "SOLIDEDIT", "SOLIDHIST",
        "SECTIONPLANE", "LIVESECTION", "SECTIONPLANEJOG", "SECTIONPLANETOBLOCK", "CONVTOSOLID", "CONVTOSURFACE",
        "CONVTOMESH", "CULLINGOBJ", "SUBOBJSELECTIONMODE", "DEFAULTGIZMO",
        // superfícies
        "SURFNETWORK", "SURFBLEND", "SURFPATCH", "SURFOFFSET", "PLANESURF", "SURFFILLET", "SURFTRIM", "SURFUNTRIM",
        "SURFEXTEND", "SURFSCULPT", "CVSHOW", "CVHIDE", "CVREBUILD", "CVADD", "CVREMOVE", "CONVTONURBS", "3DEDITBAR",
        "SURFEXTRACTCURVE", "PROJECTGEOMETRY", "ANALYSISZEBRA", "ANALYSISCURVATURE", "ANALYSISDRAFT", "ANALYSISOPTIONS",
        "SURFACEASSOCIATIVITY", "SURFACEMODELINGMODE", "SURFACEAUTOTRIM",
        // malhas
        "MESH", "MESHSMOOTH", "MESHSMOOTHMORE", "MESHSMOOTHLESS", "MESHREFINE", "MESHCREASE", "MESHUNCREASE",
        "MESHEXTRUDE", "MESHSPLIT", "MESHMERGE", "MESHCAP", "MESHCOLLAPSE", "MESHSPIN", "RULESURF", "TABSURF",
        "REVSURF", "EDGESURF",
        // modificar em 3D
        "3DMOVE", "3DROTATE", "3DSCALE", "3DALIGN", "3DMIRROR", "MIRROR3D", "3DARRAY", "ROTATE3D", "UCS", "UCSICON",
        // visualizar
        "RENDER", "RPREF", "RENDERPRESETS", "LIGHT", "POINTLIGHT", "SPOTLIGHT",
        "DISTANTLIGHT", "LIGHTLIST", "SUNPROPERTIES", "SUNSTATUS", "MATBROWSEROPEN", "MATEDITOROPEN", "MATERIALATTACH",
        "MATERIALMAP", "CAMERA", "WALK", "FLY", "ANIPATH", "VIEW", "NAVSWHEEL", "SHADOWS", "VSMATERIALMODE", "GROUP"};
    return pending.contains(name);
}

// Estilo visual da janela ativa do Model, como o VSCURRENT do AutoCAD.
bool MainWindow::visualStyleCommand(const QString& name, const QString& args)
{
    using Style = DrawingView::VisualStyle;
    const bool current = name == QLatin1String("VSCURRENT") || name == QLatin1String("VS") || name == QLatin1String("SHADEMODE")
                         || name == QLatin1String("ESTILOVISUAL");
    const bool manager = name == QLatin1String("VISUALSTYLES") || name == QLatin1String("-VISUALSTYLES");
    if (!current && !manager && name != QLatin1String("HIDE") && name != QLatin1String("XRAY"))
        return false;
    if (m_doc->currentSpace() != 0) {
        m_commandLine->print(tr("Visual styles work in the Model. Open the Model tab first."));
        return true;
    }
    if (manager) {
        showViewportControlMenu(2, QCursor::pos());
        return true;
    }
    auto apply = [this](Style s) {
        m_view->setVisualStyle(s);
        m_commandLine->print(tr("Visual style: %1").arg(DrawingView::visualStyleName(s)));
    };
    if (name == QLatin1String("HIDE")) {
        apply(Style::Hidden);
        return true;
    }
    if (name == QLatin1String("XRAY")) { // liga e desliga
        apply(m_view->visualStyle() == Style::XRay ? Style::Conceptual : Style::XRay);
        return true;
    }
    static const std::pair<const char*, Style> options[] = {
        {"2", Style::Wireframe2D},     {"2D", Style::Wireframe2D},  {"2DWIREFRAME", Style::Wireframe2D},
        {"W", Style::Wireframe},       {"WIREFRAME", Style::Wireframe}, {"3DWIREFRAME", Style::Wireframe},
        {"H", Style::Hidden},          {"HIDDEN", Style::Hidden},   {"R", Style::Realistic},
        {"REALISTIC", Style::Realistic}, {"C", Style::Conceptual},  {"CONCEPTUAL", Style::Conceptual},
        {"CONCEITUAL", Style::Conceptual}, {"S", Style::Shaded},    {"SHADED", Style::Shaded},
        {"E", Style::ShadedEdges},     {"EDGES", Style::ShadedEdges}, {"G", Style::Gray},
        {"GRAY", Style::Gray},         {"SK", Style::Sketchy},      {"SKETCHY", Style::Sketchy},
        {"X", Style::XRay},            {"X-RAY", Style::XRay},      {"XRAY", Style::XRay}};
    QString a = args.trimmed().toUpper();
    if (a.startsWith(QLatin1Char('_')))
        a = a.mid(1);
    for (const auto& [text, style] : options)
        if (a == QLatin1String(text)) {
            apply(style);
            return true;
        }
    if (!a.isEmpty())
        m_commandLine->print(tr("Invalid option."));
    m_commandLine->print(tr("Enter an option [2dwireframe/Wireframe/Hidden/Realistic/Conceptual/Shaded/shaded with Edges/shades of Gray/SKetchy/X-ray] <%1>:")
                             .arg(DrawingView::visualStyleName(m_view->visualStyle())));
    m_pendingCommand = QStringLiteral("VSCURRENT");
    return true;
}

void MainWindow::refreshVisualStyleCombo()
{
    if (m_visualStyleCombo && m_view)
        m_visualStyleCombo->setCurrentIndex(int(m_view->visualStyle())); // "activated" só dispara com o usuário
}

void MainWindow::setWorkspace(int workspace)
{
    m_workspace = workspace == 1 || workspace == 2 ? workspace : 0;
    QSettings().setValue(QStringLiteral("ui/workspace"), m_workspace);
    QStringList managed = m_tabs2D;
    for (const QStringList* list : {&m_tabs3D, &m_tabsCivil})
        for (const QString& t : *list)
            if (!managed.contains(t))
                managed << t;
    m_ribbon->setWorkspaceTabs(m_workspace == 2 ? m_tabsCivil : m_workspace == 1 ? m_tabs3D : m_tabs2D, managed);
    if (m_workspaceButton)
        m_workspaceButton->setText(m_workspace == 2   ? tr("InfoModel 3D")
                                   : m_workspace == 1 ? tr("3D Modeling")
                                                      : QString(tr("Drafting & Annotation")).replace(QLatin1Char('&'), QStringLiteral("&&")));
    for (int k = 0; k < m_workspaceActions.size(); ++k)
        m_workspaceActions[k]->setChecked(k == m_workspace);
}

void MainWindow::createWorkspaceButton(QWidget* bar, QLayout* row)
{
    m_workspaceButton = new QToolButton(bar);
    m_workspaceButton->setObjectName(QStringLiteral("WorkspaceButton"));
    m_workspaceButton->setIcon(Icons::get(QStringLiteral("gear")));
    m_workspaceButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_workspaceButton->setAutoRaise(true);
    m_workspaceButton->setFocusPolicy(Qt::NoFocus);
    m_workspaceButton->setPopupMode(QToolButton::InstantPopup);
    m_workspaceButton->setToolTip(tr("Workspace: the set of ribbon tabs (WSCURRENT)"));
    auto* menu = new QMenu(m_workspaceButton);
    const QString names[] = {QString(tr("Drafting & Annotation")).replace(QLatin1Char('&'), QStringLiteral("&&")), tr("3D Modeling"),
                             tr("InfoModel 3D")};
    for (int k = 0; k < 3; ++k) {
        QAction* a = menu->addAction(names[k], this, [this, k] { setWorkspace(k); });
        a->setCheckable(true);
        m_workspaceActions << a;
    }
    m_workspaceButton->setMenu(menu);
    row->addWidget(m_workspaceButton);
}

void MainWindow::create3DRibbon()
{
    auto run = [this](const char* command) {
        const QString c = QString::fromLatin1(command);
        return [this, c] { runFromMenu(c); };
    };
    // Botão grande com lista: a escolha fica no botão (ícone, nome e comando), como no AutoCAD.
    auto dropdown = [this](RibbonPanel* panel, const std::vector<std::tuple<const char*, QString, const char*>>& items,
                           const QString& tip, bool large = true) {
        const auto& [icon0, text0, cmd0] = items.front();
        QToolButton* b = large ? panel->addLarge(ic(icon0), text0, tip, [] {}) : panel->addSmall(ic(icon0), text0, tip, [] {});
        auto* menu = new QMenu(b);
        auto current = std::make_shared<QString>(QString::fromLatin1(cmd0));
        QObject::disconnect(b, &QToolButton::clicked, nullptr, nullptr);
        connect(b, &QToolButton::clicked, this, [this, current] { runFromMenu(*current); });
        for (const auto& [iconName, text, cmd] : items) {
            const QString c = QString::fromLatin1(cmd);
            const QIcon icon = ic(iconName);
            menu->addAction(icon, text, this, [this, b, current, c, icon, text] {
                *current = c;
                b->setIcon(icon);
                b->setText(text);
                runFromMenu(c);
            });
        }
        b->setMenu(menu);
        b->setPopupMode(QToolButton::MenuButtonPopup);
        return b;
    };
    const std::vector<std::tuple<const char*, QString, const char*>> primitives = {
        {"s3_box", tr("Box"), "BOX"},          {"s3_cylinder", tr("Cylinder"), "CYLINDER"}, {"s3_cone", tr("Cone"), "CONE"},
        {"s3_sphere", tr("Sphere"), "SPHERE"}, {"s3_pyramid", tr("Pyramid"), "PYRAMID"},    {"s3_wedge", tr("Wedge"), "WEDGE"},
        {"s3_torus", tr("Torus"), "TORUS"}};
    const std::vector<std::tuple<const char*, QString, const char*>> fromProfiles = {
        {"s3_extrude", tr("Extrude"), "EXTRUDE"}, {"s3_loft", tr("Loft"), "LOFT"}, {"s3_sweep", tr("Sweep"), "SWEEP"},
        {"s3_revolve", tr("Revolve"), "REVOLVE"}, {"s3_presspull", tr("Presspull"), "PRESSPULL"}};

    // ---------------------------------------------------------------- Home (3D)
    const QString home = QStringLiteral("Home3D");
    RibbonPanel* modeling = m_ribbon->addPanel(home, tr("Modeling"));
    dropdown(modeling, primitives, tr("Solid primitives: box, cylinder, cone, sphere, pyramid, wedge, torus"));
    dropdown(modeling, fromProfiles, tr("Solids from 2D profiles: extrude, loft, sweep, revolve, presspull"));
    modeling->addSmall(ic("s3_polysolid"), QString(), tr("Polysolid") + QStringLiteral("\n") + tr("Wall-like solid along a path (POLYSOLID)"), run("POLYSOLID"));
    modeling->addSmall(ic("s3_presspull"), QString(), tr("Presspull") + QStringLiteral("\n") + tr("Pull or push a closed area (PRESSPULL)"), run("PRESSPULL"));
    RibbonPanel* mesh = m_ribbon->addPanel(home, tr("Mesh"));
    mesh->addLarge(ic("s3_smooth"), tr("Smooth Object"), tr("Convert to a smooth mesh (MESHSMOOTH)"), run("MESHSMOOTH"));
    mesh->addSmall(ic("s3_smoothmore"), QString(), tr("Smooth More (MESHSMOOTHMORE)"), run("MESHSMOOTHMORE"));
    mesh->addSmall(ic("s3_smoothless"), QString(), tr("Smooth Less (MESHSMOOTHLESS)"), run("MESHSMOOTHLESS"));
    RibbonPanel* solidEdit = m_ribbon->addPanel(home, tr("Solid Editing"));
    solidEdit->addSmall(ic("s3_union"), QString(), tr("Union (UNION)"), run("UNION"));
    solidEdit->addSmall(ic("s3_subtract"), QString(), tr("Subtract (SUBTRACT)"), run("SUBTRACT"));
    solidEdit->addSmall(ic("s3_intersect"), QString(), tr("Intersect (INTERSECT)"), run("INTERSECT"));
    solidEdit->addSmall(ic("s3_extrudefaces"), QString(), tr("Extrude Faces (SOLIDEDIT)"), run("SOLIDEDIT"));
    solidEdit->addSmall(ic("s3_slice"), QString(), tr("Slice (SLICE)"), run("SLICE"));
    solidEdit->addSmall(ic("s3_thicken"), QString(), tr("Thicken (THICKEN)"), run("THICKEN"));
    solidEdit->addSmall(ic("s3_filletedge"), QString(), tr("Fillet Edge (FILLETEDGE)"), run("FILLETEDGE"));
    solidEdit->addSmall(ic("s3_shell"), QString(), tr("Shell (SHELL)"), run("SHELL"));
    solidEdit->addSmall(ic("s3_separate"), QString(), tr("Separate (SOLIDEDIT Body Separate)"), run("SEPARATE"));
    RibbonPanel* draw = m_ribbon->addPanel(home, tr("Draw"));
    draw->addSmall(ic("line"), QString(), tr("Line (L)"), run("LINE"));
    draw->addSmall(ic("pline"), QString(), tr("Polyline (PL)"), run("PLINE"));
    draw->addSmall(ic("rect"), QString(), tr("Rectangle (REC)"), run("RECTANG"));
    draw->addSmall(ic("arc"), QString(), tr("Arc (A)"), run("ARC"));
    draw->addSmall(ic("circle"), QString(), tr("Circle (C)"), run("CIRCLE"));
    draw->addSmall(ic("polygon"), QString(), tr("Polygon (POL)"), run("POLYGON"));
    draw->addSmall(ic("helix"), QString(), tr("Helix (HELIX)"), run("HELIX"));
    draw->addSmall(ic("poly3d"), QString(), tr("3D Polyline (3DPOLY)"), run("3DPOLY"));
    draw->addSmall(ic("spline"), QString(), tr("Spline (SPL)"), run("SPLINE"));
    RibbonPanel* modify = m_ribbon->addPanel(home, tr("Modify"));
    modify->addSmall(ic("s3_3dmove"), QString(), tr("3D Move (3DMOVE)"), run("3DMOVE"));
    modify->addSmall(ic("s3_3drotate"), QString(), tr("3D Rotate (3DROTATE)"), run("3DROTATE"));
    modify->addSmall(ic("s3_3dscale"), QString(), tr("3D Scale (3DSCALE)"), run("3DSCALE"));
    modify->addSmall(ic("s3_3dalign"), QString(), tr("3D Align (3DALIGN)"), run("3DALIGN"));
    modify->addSmall(ic("s3_3dmirror"), QString(), tr("3D Mirror (MIRROR3D)"), run("MIRROR3D"));
    modify->addSmall(ic("s3_3darray"), QString(), tr("3D Array (3DARRAY)"), run("3DARRAY"));
    modify->addSmall(ic("move"), QString(), tr("Move (M)"), run("MOVE"));
    modify->addSmall(ic("copy"), QString(), tr("Copy (CO)"), run("COPY"));
    modify->addSmall(ic("rotate"), QString(), tr("Rotate (RO)"), run("ROTATE"));
    modify->addSmall(ic("trim"), QString(), tr("Trim (TR)"), run("TRIM"));
    modify->addSmall(ic("fillet"), QString(), tr("Fillet (F)"), run("FILLET"));
    modify->addSmall(ic("offset"), QString(), tr("Offset (O)"), run("OFFSET"));
    modify->addSmall(ic("erase"), QString(), tr("Erase (E)"), run("ERASE"));
    modify->addSmall(ic("mirror"), QString(), tr("Mirror (MI)"), run("MIRROR"));
    modify->addSmall(ic("stretch"), QString(), tr("Stretch (S)"), run("STRETCH"));
    RibbonPanel* section = m_ribbon->addPanel(home, tr("Section"));
    section->addLarge(ic("s3_sectionplane"), tr("Section Plane"), tr("Cutting plane through 3D objects (SECTIONPLANE)"), run("SECTIONPLANE"));
    RibbonPanel* coords = m_ribbon->addPanel(home, tr("Coordinates"));
    coords->addSmall(ic("s3_ucs"), QString(), tr("UCS (UCS)"), run("UCS"));
    coords->addSmall(ic("s3_ucsworld"), QString(), tr("World UCS (UCS W)"), run("UCS W"));
    coords->addSmall(ic("s3_ucs3p"), QString(), tr("3-Point UCS (UCS 3)"), run("UCS 3"));
    coords->addSmall(ic("s3_ucsface"), QString(), tr("Face UCS (UCS FA)"), run("UCS FA"));
    coords->addSmall(ic("s3_ucsobject"), QString(), tr("Object UCS (UCS OB)"), run("UCS OB"));
    coords->addSmall(ic("s3_ucsview"), QString(), tr("View UCS (UCS V)"), run("UCS V"));
    coords->addSmall(ic("s3_ucsx"), QString(), tr("Rotate UCS about X (UCS X)"), run("UCS X"));
    coords->addSmall(ic("s3_ucsy"), QString(), tr("Rotate UCS about Y (UCS Y)"), run("UCS Y"));
    coords->addSmall(ic("s3_ucsz"), QString(), tr("Rotate UCS about Z (UCS Z)"), run("UCS Z"));
    RibbonPanel* view = m_ribbon->addPanel(home, tr("View"));
    m_visualStyleCombo = new QComboBox(this);
    m_visualStyleCombo->setToolTip(tr("Visual style (VSCURRENT)"));
    for (int i = 0; i < DrawingView::kVisualStyleCount; ++i)
        m_visualStyleCombo->addItem(DrawingView::visualStyleName(DrawingView::VisualStyle(i)));
    m_visualStyleCombo->setMinimumWidth(150);
    connect(m_visualStyleCombo, &QComboBox::activated, this, [this](int i) {
        static const char* codes[] = {"2", "W", "H", "R", "C", "S", "E", "G", "SK", "X"};
        runFromMenu(QStringLiteral("VSCURRENT ") + QString::fromLatin1(codes[i]));
        refreshVisualStyleCombo(); // num layout o estilo não muda: a lista volta
    });
    view->addWidget(m_visualStyleCombo);
    auto* viewCombo = new QComboBox(this);
    viewCombo->setToolTip(tr("Ready views (VIEW)"));
    const std::pair<const char*, QString> viewList[] = {
        {"TOP", tr("Top")},     {"BOTTOM", tr("Bottom")}, {"LEFT", tr("Left")},          {"RIGHT", tr("Right")},
        {"FRONT", tr("Front")}, {"BACK", tr("Back")},     {"SWISO", tr("SW Isometric")}, {"SEISO", tr("SE Isometric")},
        {"NEISO", tr("NE Isometric")}, {"NWISO", tr("NW Isometric")}};
    for (const auto& [code, label] : viewList)
        viewCombo->addItem(Icons::get(QStringLiteral("v3d_") + QString::fromLatin1(code).toLower()), label, QString::fromLatin1(code));
    connect(viewCombo, &QComboBox::activated, this, [this, viewCombo](int i) {
        runFromMenu(QStringLiteral("-VIEW ") + viewCombo->itemData(i).toString());
    });
    view->addWidget(viewCombo);
    view->addSmall(ic("orbit"), tr("Orbit"), tr("Orbit in 3D (3DORBIT). Also Shift + middle button"), run("3DORBIT"));
    RibbonPanel* selection = m_ribbon->addPanel(home, tr("Selection"));
    selection->addLarge(ic("s3_culling"), tr("Culling"), tr("Select only what is facing you (CULLINGOBJ)"), run("CULLINGOBJ"));
    selection->addLarge(ic("s3_nofilter"), tr("No Filter"), tr("Subobject filter: vertex, edge, face (SUBOBJSELECTIONMODE)"), run("SUBOBJSELECTIONMODE"));
    selection->addLarge(ic("s3_3dmove"), tr("Move Gizmo"), tr("Gizmo shown on selected 3D objects (DEFAULTGIZMO)"), run("DEFAULTGIZMO"));
    RibbonPanel* layers = m_ribbon->addPanel(home, tr("Layers"));
    layers->addLarge(ic("layers"), tr("Layers"), tr("Layer Properties Manager (LA)"), [this] { openLayerManager(); });
    RibbonPanel* groups = m_ribbon->addPanel(home, tr("Groups"));
    groups->addLarge(ic("group"), tr("Group"), tr("Groups (GROUP)"), run("GROUP"));
    m_ribbon->setTabLabel(home, tr("Home"));

    // ---------------------------------------------------------------- Solid
    const QString solid = tr("Solid");
    RibbonPanel* primitive = m_ribbon->addPanel(solid, tr("Primitive"));
    primitive->addSmall(ic("s3_box"), tr("Box"), tr("Box (BOX)"), run("BOX"));
    primitive->addSmall(ic("s3_cylinder"), tr("Cylinder"), tr("Cylinder (CYLINDER)"), run("CYLINDER"));
    primitive->addSmall(ic("s3_sphere"), tr("Sphere"), tr("Sphere (SPHERE)"), run("SPHERE"));
    dropdown(primitive, {{"s3_polysolid", tr("Polysolid"), "POLYSOLID"}, {"s3_cone", tr("Cone"), "CONE"},
                         {"s3_pyramid", tr("Pyramid"), "PYRAMID"}, {"s3_wedge", tr("Wedge"), "WEDGE"}, {"s3_torus", tr("Torus"), "TORUS"}},
             tr("More primitives"));
    primitive->addLarge(ic("s3_history"), tr("Solid History"), tr("Keep the history of composite solids (SOLIDHIST)"), run("SOLIDHIST"));
    RibbonPanel* solidPanel = m_ribbon->addPanel(solid, tr("Solid"));
    solidPanel->addSmall(ic("s3_extrude"), tr("Extrude"), tr("Extrude (EXT)"), run("EXTRUDE"));
    solidPanel->addSmall(ic("s3_presspull"), tr("Presspull"), tr("Presspull (PRESSPULL)"), run("PRESSPULL"));
    solidPanel->addSmall(ic("s3_revolve"), tr("Revolve"), tr("Revolve (REV)"), run("REVOLVE"));
    dropdown(solidPanel, {{"s3_sweep", tr("Sweep"), "SWEEP"}, {"s3_loft", tr("Loft"), "LOFT"}}, tr("Sweep or loft"));
    RibbonPanel* boolean = m_ribbon->addPanel(solid, tr("Boolean"));
    boolean->addLarge(ic("s3_union"), tr("Union"), tr("Join solids or regions (UNI)"), run("UNION"));
    boolean->addLarge(ic("s3_subtract"), tr("Subtract"), tr("Remove one solid from another (SU)"), run("SUBTRACT"));
    boolean->addLarge(ic("s3_intersect"), tr("Intersect"), tr("Keep only the common part (IN)"), run("INTERSECT"));
    RibbonPanel* sEdit = m_ribbon->addPanel(solid, tr("Solid Editing"));
    sEdit->addSmall(ic("s3_slice"), tr("Slice"), tr("Cut a solid with a plane (SL)"), run("SLICE"));
    sEdit->addSmall(ic("s3_thicken"), tr("Thicken"), tr("Surface to solid with a thickness (THICKEN)"), run("THICKEN"));
    sEdit->addSmall(ic("s3_imprint"), tr("Imprint"), tr("Imprint edges on a face (IMPRINT)"), run("IMPRINT"));
    sEdit->addSmall(ic("s3_interfere"), tr("Interfere"), tr("Check where solids overlap (INTERFERE)"), run("INTERFERE"));
    sEdit->addSmall(ic("s3_extractedges"), tr("Extract Edges"), tr("Lines from the edges of solids (XEDGES)"), run("XEDGES"));
    sEdit->addSmall(ic("s3_offsetedge"), tr("Offset Edge"), tr("Offset the edges of a face (OFFSETEDGE)"), run("OFFSETEDGE"));
    dropdown(sEdit, {{"s3_filletedge", tr("Fillet Edge"), "FILLETEDGE"}, {"s3_chamferedge", tr("Chamfer Edge"), "CHAMFEREDGE"}},
             tr("Round or bevel the edges of a solid"));
    dropdown(sEdit, {{"s3_taperfaces", tr("Taper Faces"), "TAPERFACES"}, {"s3_extrudefaces", tr("Extrude Faces"), "SOLIDEDIT"}},
             tr("Edit faces of a solid"));
    dropdown(sEdit, {{"s3_shell", tr("Shell"), "SHELL"}, {"s3_separate", tr("Separate"), "SEPARATE"}}, tr("Hollow a solid with a wall thickness (SHELL)"));
    RibbonPanel* sSection = m_ribbon->addPanel(solid, tr("Section"));
    sSection->addLarge(ic("s3_sectionplane"), tr("Section Plane"), tr("Cutting plane through 3D objects (SECTIONPLANE)"), run("SECTIONPLANE"));
    sSection->addSmall(ic("s3_livesection"), tr("Live Section"), tr("Show the cut live (LIVESECTION)"), run("LIVESECTION"));
    sSection->addSmall(ic("s3_jog"), tr("Add Jog"), tr("Add a jog to the section plane (SECTIONPLANEJOG)"), run("SECTIONPLANEJOG"));
    sSection->addSmall(ic("s3_gensection"), tr("Generate Section"), tr("2D/3D section block (SECTIONPLANETOBLOCK)"), run("SECTIONPLANETOBLOCK"));
    RibbonPanel* sSel = m_ribbon->addPanel(solid, tr("Selection"));
    sSel->addLarge(ic("s3_culling"), tr("Culling"), tr("Select only what is facing you (CULLINGOBJ)"), run("CULLINGOBJ"));
    sSel->addLarge(ic("s3_nofilter"), tr("No Filter"), tr("Subobject filter: vertex, edge, face (SUBOBJSELECTIONMODE)"), run("SUBOBJSELECTIONMODE"));
    sSel->addLarge(ic("s3_3dmove"), tr("Move Gizmo"), tr("Gizmo shown on selected 3D objects (DEFAULTGIZMO)"), run("DEFAULTGIZMO"));

    // ---------------------------------------------------------------- Surface
    const QString surface = tr("Surface");
    RibbonPanel* create = m_ribbon->addPanel(surface, tr("Create"));
    create->addSmall(ic("s3_network"), tr("Network"), tr("Surface from a network of curves (SURFNETWORK)"), run("SURFNETWORK"));
    create->addSmall(ic("s3_loft"), tr("Loft"), tr("Loft (LOFT)"), run("LOFT"));
    create->addSmall(ic("s3_sweep"), tr("Sweep"), tr("Sweep (SWEEP)"), run("SWEEP"));
    create->addSmall(ic("s3_planar"), tr("Planar"), tr("Planar surface (PLANESURF)"), run("PLANESURF"));
    create->addSmall(ic("s3_extrude"), tr("Extrude"), tr("Extrude (EXT)"), run("EXTRUDE"));
    create->addSmall(ic("s3_revolve"), tr("Revolve"), tr("Revolve (REV)"), run("REVOLVE"));
    create->addLarge(ic("s3_blend"), tr("Blend"), tr("Blend surface between two edges (SURFBLEND)"), run("SURFBLEND"));
    create->addLarge(ic("s3_patch"), tr("Patch"), tr("Close an opening with a surface (SURFPATCH)"), run("SURFPATCH"));
    create->addLarge(ic("s3_offsetsurf"), tr("Offset"), tr("Parallel surface (SURFOFFSET)"), run("SURFOFFSET"));
    create->addLarge(ic("s3_associativity"), tr("Surface Associativity"), tr("Surfaces follow the curves (SURFACEASSOCIATIVITY)"), run("SURFACEASSOCIATIVITY"));
    create->addLarge(ic("s3_nurbs"), tr("NURBS Creation"), tr("Create NURBS surfaces (SURFACEMODELINGMODE)"), run("SURFACEMODELINGMODE"));
    RibbonPanel* sfEdit = m_ribbon->addPanel(surface, tr("Edit"));
    sfEdit->addLarge(ic("s3_surffillet"), tr("Fillet"), tr("Fillet between surfaces (SURFFILLET)"), run("SURFFILLET"));
    sfEdit->addLarge(ic("trim"), tr("Trim"), tr("Trim surfaces (SURFTRIM)"), run("SURFTRIM"));
    sfEdit->addSmall(ic("s3_untrim"), tr("Untrim"), tr("Untrim (SURFUNTRIM)"), run("SURFUNTRIM"));
    sfEdit->addSmall(ic("extend"), tr("Extend"), tr("Extend a surface (SURFEXTEND)"), run("SURFEXTEND"));
    sfEdit->addSmall(ic("s3_sculpt"), tr("Sculpt"), tr("Solid from closed surfaces (SURFSCULPT)"), run("SURFSCULPT"));
    RibbonPanel* cv = m_ribbon->addPanel(surface, tr("Control Vertices"));
    cv->addLarge(ic("s3_cvbar"), tr("CV Edit Bar"), tr("Edit a point of a NURBS surface (3DEDITBAR)"), run("3DEDITBAR"));
    cv->addLarge(ic("s3_nurbs"), tr("Convert to NURBS"), tr("Convert to NURBS (CONVTONURBS)"), run("CONVTONURBS"));
    cv->addLarge(ic("s3_cvshow"), tr("Show CV"), tr("Show control vertices (CVSHOW)"), run("CVSHOW"));
    cv->addLarge(ic("s3_cvhide"), tr("Hide CV"), tr("Hide control vertices (CVHIDE)"), run("CVHIDE"));
    cv->addSmall(ic("s3_cvrebuild"), tr("Rebuild"), tr("Rebuild (CVREBUILD)"), run("CVREBUILD"));
    cv->addSmall(ic("s3_cvadd"), tr("Add"), tr("Add control vertices (CVADD)"), run("CVADD"));
    cv->addSmall(ic("s3_cvremove"), tr("Remove"), tr("Remove control vertices (CVREMOVE)"), run("CVREMOVE"));
    RibbonPanel* curves = m_ribbon->addPanel(surface, tr("Curves"));
    curves->addLarge(ic("spline"), tr("Spline CV"), tr("Spline by control vertices (SPLINE)"), run("SPLINE"));
    curves->addLarge(ic("s3_isolines"), tr("Extract Isolines"), tr("Curves from a surface (SURFEXTRACTCURVE)"), run("SURFEXTRACTCURVE"));
    curves->addSmall(ic("line"), QString(), tr("Line (L)"), run("LINE"));
    curves->addSmall(ic("pline"), QString(), tr("Polyline (PL)"), run("PLINE"));
    curves->addSmall(ic("arc"), QString(), tr("Arc (A)"), run("ARC"));
    curves->addSmall(ic("circle"), QString(), tr("Circle (C)"), run("CIRCLE"));
    RibbonPanel* project = m_ribbon->addPanel(surface, tr("Project Geometry"));
    project->addLarge(ic("s3_autotrim"), tr("Auto Trim"), tr("Trim when projecting (SURFACEAUTOTRIM)"), run("SURFACEAUTOTRIM"));
    project->addSmall(ic("s3_projucs"), tr("Project to UCS"), tr("Project curves to the UCS (PROJECTGEOMETRY)"), run("PROJECTGEOMETRY U"));
    project->addSmall(ic("s3_projview"), tr("Project to View"), tr("Project curves along the view (PROJECTGEOMETRY)"), run("PROJECTGEOMETRY V"));
    project->addSmall(ic("s3_proj2p"), tr("Project to 2 Points"), tr("Project curves along two points (PROJECTGEOMETRY)"), run("PROJECTGEOMETRY P"));
    RibbonPanel* analysis = m_ribbon->addPanel(surface, tr("Analysis"));
    analysis->addLarge(ic("s3_analysis"), tr("Analysis Options"), tr("Analysis options (ANALYSISOPTIONS)"), run("ANALYSISOPTIONS"));
    analysis->addSmall(ic("s3_zebra"), tr("Zebra"), tr("Zebra stripes (ANALYSISZEBRA)"), run("ANALYSISZEBRA"));
    analysis->addSmall(ic("s3_curvature"), tr("Curvature"), tr("Curvature colors (ANALYSISCURVATURE)"), run("ANALYSISCURVATURE"));
    analysis->addSmall(ic("s3_draft"), tr("Draft"), tr("Draft angle colors (ANALYSISDRAFT)"), run("ANALYSISDRAFT"));

    // ---------------------------------------------------------------- Mesh
    const QString meshTab = tr("Mesh");
    RibbonPanel* mPrim = m_ribbon->addPanel(meshTab, tr("Primitives"));
    dropdown(mPrim, {{"s3_box", tr("Mesh Box"), "MESH B"}, {"s3_cylinder", tr("Mesh Cylinder"), "MESH CY"}, {"s3_cone", tr("Mesh Cone"), "MESH C"},
                     {"s3_sphere", tr("Mesh Sphere"), "MESH S"}, {"s3_pyramid", tr("Mesh Pyramid"), "MESH P"}, {"s3_wedge", tr("Mesh Wedge"), "MESH W"},
                     {"s3_torus", tr("Mesh Torus"), "MESH T"}},
             tr("Mesh primitives (MESH)"));
    mPrim->addSmall(ic("s3_revsurf"), tr("Revolved Surface"), tr("Mesh by revolving a profile (REVSURF)"), run("REVSURF"));
    mPrim->addSmall(ic("s3_edgesurf"), tr("Edge Surface"), tr("Mesh between four edges (EDGESURF)"), run("EDGESURF"));
    mPrim->addSmall(ic("s3_rulesurf"), tr("Ruled Surface"), tr("Mesh between two curves (RULESURF)"), run("RULESURF"));
    mPrim->addSmall(ic("s3_tabsurf"), tr("Tabulated Surface"), tr("Mesh along a direction (TABSURF)"), run("TABSURF"));
    RibbonPanel* mMesh = m_ribbon->addPanel(meshTab, tr("Mesh"));
    mMesh->addLarge(ic("s3_smooth"), tr("Smooth Object"), tr("Convert to a smooth mesh (MESHSMOOTH)"), run("MESHSMOOTH"));
    mMesh->addLarge(ic("s3_smoothmore"), tr("Smooth More"), tr("Smooth More (MESHSMOOTHMORE)"), run("MESHSMOOTHMORE"));
    mMesh->addLarge(ic("s3_smoothless"), tr("Smooth Less"), tr("Smooth Less (MESHSMOOTHLESS)"), run("MESHSMOOTHLESS"));
    mMesh->addLarge(ic("s3_refine"), tr("Refine Mesh"), tr("More faces (MESHREFINE)"), run("MESHREFINE"));
    mMesh->addSmall(ic("s3_crease"), tr("Add Crease"), tr("Sharp edge on a smooth mesh (MESHCREASE)"), run("MESHCREASE"));
    mMesh->addSmall(ic("s3_uncrease"), tr("Remove Crease"), tr("Remove crease (MESHUNCREASE)"), run("MESHUNCREASE"));
    RibbonPanel* mEdit = m_ribbon->addPanel(meshTab, tr("Mesh Edit"));
    mEdit->addLarge(ic("s3_extrudefaces"), tr("Extrude Face"), tr("Extrude mesh faces (MESHEXTRUDE)"), run("MESHEXTRUDE"));
    mEdit->addSmall(ic("s3_split"), tr("Split Face"), tr("Split a mesh face (MESHSPLIT)"), run("MESHSPLIT"));
    mEdit->addSmall(ic("s3_merge"), tr("Merge Face"), tr("Merge mesh faces (MESHMERGE)"), run("MESHMERGE"));
    mEdit->addSmall(ic("s3_cap"), tr("Close Hole"), tr("Close a hole in a mesh (MESHCAP)"), run("MESHCAP"));
    mEdit->addSmall(ic("s3_collapse"), tr("Collapse Face or Edge"), tr("Collapse (MESHCOLLAPSE)"), run("MESHCOLLAPSE"));
    mEdit->addSmall(ic("s3_spin"), tr("Spin Triangle Face"), tr("Spin (MESHSPIN)"), run("MESHSPIN"));
    RibbonPanel* convert = m_ribbon->addPanel(meshTab, tr("Convert Mesh"));
    convert->addLarge(ic("s3_tosolid"), tr("Convert to Solid"), tr("Mesh or surface to solid (CONVTOSOLID)"), run("CONVTOSOLID"));
    convert->addLarge(ic("s3_tosurface"), tr("Convert to Surface"), tr("Mesh or solid to surface (CONVTOSURFACE)"), run("CONVTOSURFACE"));
    convert->addLarge(ic("s3_tomesh"), tr("Convert to Mesh"), tr("Solid or surface to mesh (CONVTOMESH)"), run("CONVTOMESH"));
    RibbonPanel* mSection = m_ribbon->addPanel(meshTab, tr("Section"));
    mSection->addLarge(ic("s3_sectionplane"), tr("Section Plane"), tr("Cutting plane through 3D objects (SECTIONPLANE)"), run("SECTIONPLANE"));
    mSection->addSmall(ic("s3_livesection"), tr("Live Section"), tr("Show the cut live (LIVESECTION)"), run("LIVESECTION"));
    mSection->addSmall(ic("s3_jog"), tr("Add Jog"), tr("Add a jog to the section plane (SECTIONPLANEJOG)"), run("SECTIONPLANEJOG"));
    mSection->addSmall(ic("s3_gensection"), tr("Generate Section"), tr("2D/3D section block (SECTIONPLANETOBLOCK)"), run("SECTIONPLANETOBLOCK"));
    RibbonPanel* mSel = m_ribbon->addPanel(meshTab, tr("Selection"));
    mSel->addLarge(ic("s3_culling"), tr("Culling"), tr("Select only what is facing you (CULLINGOBJ)"), run("CULLINGOBJ"));
    mSel->addLarge(ic("s3_nofilter"), tr("No Filter"), tr("Subobject filter: vertex, edge, face (SUBOBJSELECTIONMODE)"), run("SUBOBJSELECTIONMODE"));
    mSel->addLarge(ic("s3_3dmove"), tr("Move Gizmo"), tr("Gizmo shown on selected 3D objects (DEFAULTGIZMO)"), run("DEFAULTGIZMO"));

    // ---------------------------------------------------------------- Visualize
    const QString visualize = tr("Visualize");
    RibbonPanel* lights = m_ribbon->addPanel(visualize, tr("Lights"));
    dropdown(lights, {{"s3_pointlight", tr("Create Light"), "POINTLIGHT"}, {"s3_spotlight", tr("Spot Light"), "SPOTLIGHT"},
                      {"s3_distantlight", tr("Distant Light"), "DISTANTLIGHT"}},
             tr("Create a light: point, spot or distant"));
    lights->addLarge(ic("s3_shadows"), tr("No Shadows"), tr("Shadows on/off (VSSHADOWS)"), run("SHADOWS"));
    lights->addSmall(ic("s3_lightlist"), QString(), tr("Lights in Model (LIGHTLIST)"), run("LIGHTLIST"));
    RibbonPanel* sun = m_ribbon->addPanel(visualize, tr("Sun & Location"));
    sun->addLarge(ic("s3_sun"), tr("Sun Status"), tr("Sun on/off (SUNSTATUS)"), run("SUNSTATUS"));
    sun->addLarge(ic("geomap"), tr("Set Location"), tr("Geographic location (GEOGRAPHICLOCATION)"), run("GEOGRAPHICLOCATION"));
    sun->addSmall(ic("s3_sunprops"), QString(), tr("Sun Properties: date, time and sky (SUNPROPERTIES)"), run("SUNPROPERTIES"));
    RibbonPanel* materials = m_ribbon->addPanel(visualize, tr("Materials"));
    materials->addSmall(ic("s3_materials"), QString(), tr("Materials Browser (MATBROWSEROPEN)"), run("MATBROWSEROPEN"));
    materials->addSmall(ic("s3_materialmode"), QString(), tr("Materials / Textures on or off (VSMATERIALMODE)"), run("VSMATERIALMODE"));
    materials->addSmall(ic("s3_materialmap"), QString(), tr("Material Mapping (MATERIALMAP)"), run("MATERIALMAP"));
    materials->addSmall(ic("s3_materialedit"), QString(), tr("Materials Editor (MATEDITOROPEN)"), run("MATEDITOROPEN"));
    materials->addSmall(ic("s3_materialattach"), QString(), tr("Attach by Layer (MATERIALATTACH)"), run("MATERIALATTACH"));
    RibbonPanel* anim = m_ribbon->addPanel(visualize, tr("Animations"));
    anim->addLarge(ic("s3_motionpath"), tr("Animation Motion Path"), tr("Camera along a path (ANIPATH)"), run("ANIPATH"));
    anim->addSmall(ic("s3_walk"), QString(), tr("Walk (WALK)"), run("WALK"));
    anim->addSmall(ic("s3_fly"), QString(), tr("Fly (FLY)"), run("FLY"));
    RibbonPanel* cam = m_ribbon->addPanel(visualize, tr("Camera"));
    cam->addSmall(ic("s3_camera"), QString(), tr("Create Camera (CAMERA)"), run("CAMERA"));
    cam->addSmall(ic("orbit"), QString(), tr("Orbit (3DORBIT)"), run("3DORBIT"));
    RibbonPanel* render = m_ribbon->addPanel(visualize, tr("Render"));
    render->addLarge(ic("s3_render"), tr("Render to Size"), tr("Render the current view (RENDER)"), run("RENDER"));
    auto* quality = new QComboBox(this);
    quality->setToolTip(tr("Render quality (RENDERPRESETS)"));
    for (const QString& q : {tr("Low"), tr("Medium"), tr("High"), tr("Coffee-Break Quality"), tr("Lunch Quality")})
        quality->addItem(q);
    quality->setCurrentIndex(1);
    connect(quality, &QComboBox::activated, this, [this] { runFromMenu(QStringLiteral("RENDERPRESETS")); });
    render->addWidget(quality);
    render->addSmall(ic("s3_renderwindow"), tr("Render Window"), tr("Render settings (RPREF)"), run("RPREF"));
    RibbonPanel* named = m_ribbon->addPanel(visualize, tr("Named Views"));
    QToolButton* viewsButton = named->addLarge(ic("v3d_swiso"), tr("Views"), tr("Ready views: top, sides and isometric"), [] {});
    auto* viewsMenu = new QMenu(viewsButton);
    for (const auto& [code, label] : viewList) {
        const QString c = QString::fromLatin1(code);
        viewsMenu->addAction(Icons::get(QStringLiteral("v3d_") + c.toLower()), label, this, [this, c] { runFromMenu(QStringLiteral("-VIEW ") + c); });
    }
    viewsButton->setMenu(viewsMenu);
    viewsButton->setPopupMode(QToolButton::InstantPopup);
    named->addSmall(ic("s3_walk"), QString(), tr("View Manager (VIEW)"), run("VIEW"));
    RibbonPanel* vCoords = m_ribbon->addPanel(visualize, tr("Coordinates"));
    vCoords->addSmall(ic("s3_ucs"), QString(), tr("UCS (UCS)"), run("UCS"));
    vCoords->addSmall(ic("s3_ucsworld"), QString(), tr("World UCS (UCS W)"), run("UCS W"));
    vCoords->addSmall(ic("s3_ucs3p"), QString(), tr("3-Point UCS (UCS 3)"), run("UCS 3"));
    vCoords->addSmall(ic("s3_ucsface"), QString(), tr("Face UCS (UCS FA)"), run("UCS FA"));
    vCoords->addSmall(ic("s3_ucsobject"), QString(), tr("Object UCS (UCS OB)"), run("UCS OB"));
    vCoords->addSmall(ic("s3_ucsview"), QString(), tr("View UCS (UCS V)"), run("UCS V"));
    RibbonPanel* vStyles = m_ribbon->addPanel(visualize, tr("Visual Styles"));
    vStyles->addLarge(ic("s3_visualstyles"), tr("Visual Styles"), tr("Visual styles manager (VISUALSTYLES)"), run("VISUALSTYLES"));
    vStyles->addSmall(ic("s3_xray"), tr("X-Ray"), tr("See through objects (VSFACEOPACITY)"), run("XRAY"));
    vStyles->addSmall(ic("s3_shadows"), tr("Shadows"), tr("Shadows on/off (VSSHADOWS)"), run("SHADOWS"));

    m_tabs3D = {home, solid, surface, meshTab, visualize};
}
