#include "CommandCatalog.h"

#include <QCoreApplication>

const std::vector<CommandInfo>& commandCatalog()
{
    static std::vector<CommandInfo> list;
    static QString builtFor;
    // Refaz quando o idioma muda (as descrições são traduzidas).
    if (!list.empty() && builtFor == QCoreApplication::translate("CommandCatalog", "Draws straight line segments"))
        return list;
    builtFor = QCoreApplication::translate("CommandCatalog", "Draws straight line segments");
    auto L = [](std::initializer_list<const char*> a) {
        QStringList out;
        for (const char* s : a)
            out << QString::fromUtf8(s);
        return out;
    };
    list = {
        // Desenho
        {QStringLiteral("LINE"), L({"L", "LINHA"}), QCoreApplication::translate("CommandCatalog", "Draws straight line segments"), QStringLiteral("line")},
        {QStringLiteral("PLINE"), L({"PL", "POLILINHA"}), QCoreApplication::translate("CommandCatalog", "Draws a polyline (connected segments)"), QStringLiteral("pline")},
        {QStringLiteral("CIRCLE"), L({"C", "CIRCULO"}), QCoreApplication::translate("CommandCatalog", "Draws a circle: center, 2P, 3P, Ttr, TTT"), QStringLiteral("circle")},
        {QStringLiteral("ARC"), L({"A", "ARCO"}), QCoreApplication::translate("CommandCatalog", "Draws an arc: 3 points, start/center/end, continue"), QStringLiteral("arc")},
        {QStringLiteral("RECTANG"), L({"REC", "RECTANGLE", "RETANGULO"}), QCoreApplication::translate("CommandCatalog", "Draws a rectangle by two corners"), QStringLiteral("rect")},
        {QStringLiteral("POLYGON"), L({"POL", "POLIGONO"}), QCoreApplication::translate("CommandCatalog", "Draws a regular polygon"), QStringLiteral("polygon")},
        {QStringLiteral("ELLIPSE"), L({"EL", "ELIPSE"}), QCoreApplication::translate("CommandCatalog", "Draws an ellipse or elliptical arc: axis, center, arc"), QStringLiteral("ellipse")},
        {QStringLiteral("XLINE"), L({"XL"}), QCoreApplication::translate("CommandCatalog", "Infinite construction line: Hor, Ver, Ang, Bisect, Offset"), QStringLiteral("xline")},
        {QStringLiteral("RAY"), {}, QCoreApplication::translate("CommandCatalog", "Line from a point to infinity"), QStringLiteral("ray")},
        {QStringLiteral("SPLINE"), L({"SPL"}), QCoreApplication::translate("CommandCatalog", "Smooth curve through points or by control vertices"), QStringLiteral("spline")},
        {QStringLiteral("WIPEOUT"), L({"MASCARA"}), QCoreApplication::translate("CommandCatalog", "Area that hides the objects under it"), QStringLiteral("wipeout")},
        {QStringLiteral("DONUT"), L({"DO", "ROSCA"}), QCoreApplication::translate("CommandCatalog", "Filled ring or disc"), QStringLiteral("donut")},
        {QStringLiteral("REVCLOUD"), L({"NUVEM"}), QCoreApplication::translate("CommandCatalog", "Revision cloud: rectangular, polygonal or from an object"), QStringLiteral("revcloud")},
        {QStringLiteral("DIVIDE"), L({"DIV", "DIVIDIR"}), QCoreApplication::translate("CommandCatalog", "Places points dividing an object in equal parts"), QStringLiteral("divide")},
        {QStringLiteral("MEASURE"), L({"ME", "MEDIR"}), QCoreApplication::translate("CommandCatalog", "Places points every given length along an object"), QStringLiteral("measure")},
        {QStringLiteral("BOUNDARY"), L({"BO", "CONTORNO"}), QCoreApplication::translate("CommandCatalog", "Creates a closed polyline around a point inside an area"), QStringLiteral("boundary")},
        {QStringLiteral("POINT"), L({"PO", "PONTO"}), QCoreApplication::translate("CommandCatalog", "Places points"), QStringLiteral("point")},
        {QStringLiteral("TEXT"), L({"T", "DTEXT", "MTEXT", "MT", "TEXTO"}), QCoreApplication::translate("CommandCatalog", "Writes a text"), QStringLiteral("text")},
        {QStringLiteral("HATCH"), L({"H", "BH", "HACHURA"}), QCoreApplication::translate("CommandCatalog", "Fills a closed area with a pattern"), QStringLiteral("hatch")},
        // Modificar
        {QStringLiteral("MOVE"), L({"M", "MOVER"}), QCoreApplication::translate("CommandCatalog", "Moves objects"), QStringLiteral("move")},
        {QStringLiteral("COPY"), L({"CO", "CP", "COPIAR"}), QCoreApplication::translate("CommandCatalog", "Copies objects"), QStringLiteral("copy")},
        {QStringLiteral("ROTATE"), L({"RO", "GIRAR"}), QCoreApplication::translate("CommandCatalog", "Rotates objects around a point"), QStringLiteral("rotate")},
        {QStringLiteral("MIRROR"), L({"MI", "ESPELHAR"}), QCoreApplication::translate("CommandCatalog", "Mirrors objects about a line"), QStringLiteral("mirror")},
        {QStringLiteral("SCALE"), L({"SC", "ESCALA"}), QCoreApplication::translate("CommandCatalog", "Enlarges or reduces objects"), QStringLiteral("scale")},
        {QStringLiteral("ERASE"), L({"E", "APAGAR"}), QCoreApplication::translate("CommandCatalog", "Erases objects"), QStringLiteral("erase")},
        {QStringLiteral("EXPLODE"), L({"X", "EXPLODIR"}), QCoreApplication::translate("CommandCatalog", "Breaks polylines and blocks into pieces"), QStringLiteral("explode")},
        {QStringLiteral("TRIM"), L({"TR", "APARAR"}), QCoreApplication::translate("CommandCatalog", "Trims objects at the edges of others"), QStringLiteral("trim")},
        {QStringLiteral("EXTEND"), L({"EX", "ESTENDER"}), QCoreApplication::translate("CommandCatalog", "Extends objects to meet others"), QStringLiteral("extend")},
        {QStringLiteral("OFFSET"), L({"O", "PARALELA", "DESLOCAR"}), QCoreApplication::translate("CommandCatalog", "Creates a parallel copy at a distance"), QStringLiteral("offset")},
        {QStringLiteral("FILLET"), L({"F", "CONCORDAR"}), QCoreApplication::translate("CommandCatalog", "Rounds the corner between two objects"), QStringLiteral("fillet")},
        {QStringLiteral("CHAMFER"), L({"CHA", "CHANFRO"}), QCoreApplication::translate("CommandCatalog", "Cuts the corner between two objects"), QStringLiteral("chamfer")},
        {QStringLiteral("ARRAY"), L({"AR", "ARRAYRECT", "ARRAYPOLAR", "MATRIZ"}), QCoreApplication::translate("CommandCatalog", "Copies objects in rows and columns or around a center"), QStringLiteral("array")},
        {QStringLiteral("STRETCH"), L({"S", "ESTICAR"}), QCoreApplication::translate("CommandCatalog", "Stretches objects crossed by a window"), QStringLiteral("stretch")},
        {QStringLiteral("MATCHPROP"), L({"MA", "PAINTER"}), QCoreApplication::translate("CommandCatalog", "Copies the properties of one object to others"), QStringLiteral("matchprop")},
        {QStringLiteral("DRAWORDER"), L({"DR", "ORDEM"}), QCoreApplication::translate("CommandCatalog", "Changes the draw order: above or under other objects, front or back"), QStringLiteral("draworder")},
        {QStringLiteral("GRADIENT"), L({"GD", "GRADIENTE"}), QCoreApplication::translate("CommandCatalog", "Fills a closed area with a two-color gradient"), QStringLiteral("gradient")},
        {QStringLiteral("REGION"), L({"REG", "REGIAO"}), QCoreApplication::translate("CommandCatalog", "Turns closed objects (or lines and arcs that close) into regions"), QStringLiteral("region")},
        {QStringLiteral("HELIX"), L({"HELICE"}), QCoreApplication::translate("CommandCatalog", "Draws a helix (spiral): base and top radius, height, turns and twist"), QStringLiteral("helix")},
        {QStringLiteral("BREAK"), L({"BR", "QUEBRAR"}), QCoreApplication::translate("CommandCatalog", "Breaks an object between two points"), QStringLiteral("break")},
        {QStringLiteral("BREAKATPOINT"), L({"QUEBRARNOPONTO"}), QCoreApplication::translate("CommandCatalog", "Breaks an object in two at one point"), QStringLiteral("breakatpoint")},
        {QStringLiteral("JOIN"), L({"J", "UNIR"}), QCoreApplication::translate("CommandCatalog", "Joins lines, arcs and polylines whose ends touch"), QStringLiteral("join")},
        {QStringLiteral("LENGTHEN"), L({"LEN", "ALONGAR"}), QCoreApplication::translate("CommandCatalog", "Changes the length of lines, arcs and polylines (Delta, Percent, Total, Dynamic)"), QStringLiteral("lengthen")},
        {QStringLiteral("REVERSE"), L({"INVERTER"}), QCoreApplication::translate("CommandCatalog", "Reverses the direction of lines, polylines and splines"), QStringLiteral("reverse")},
        {QStringLiteral("PEDIT"), L({"PE", "EDITARPOLILINHA"}), QCoreApplication::translate("CommandCatalog", "Edits polylines: close, join, fit, spline, decurve, reverse"), QStringLiteral("pedit")},
        {QStringLiteral("OVERKILL"), L({"APAGARDUPLICADOS"}), QCoreApplication::translate("CommandCatalog", "Deletes duplicate objects and merges overlapping lines"), QStringLiteral("overkill")},
        {QStringLiteral("TEXTTOFRONT"), L({"TEXTOFRENTE"}), QCoreApplication::translate("CommandCatalog", "Brings all texts to the front"), QStringLiteral("text")},
        {QStringLiteral("SETBYLAYER"), L({"PORLAYER"}), QCoreApplication::translate("CommandCatalog", "Sets color, linetype and lineweight of the selected objects to ByLayer"), QStringLiteral("bylayer")},
        // Consulta
        {QStringLiteral("DIST"), L({"DI", "DISTANCIA"}), QCoreApplication::translate("CommandCatalog", "Measures the distance between two points"), QStringLiteral("dist")},
        {QStringLiteral("LIST"), L({"LI", "LS", "LISTAR"}), QCoreApplication::translate("CommandCatalog", "Shows information about the selected objects"), QStringLiteral("list")},
        {QStringLiteral("COUNT"), {}, QCoreApplication::translate("CommandCatalog", "Counts the selected objects by type"), QStringLiteral("count")},
        {QStringLiteral("QUICKCALC"), L({"QC", "CALCULADORA"}), QCoreApplication::translate("CommandCatalog", "Opens the calculator"), QStringLiteral("calc")},
        {QStringLiteral("CAL"), {}, QCoreApplication::translate("CommandCatalog", "Calculates an expression in the command line"), QStringLiteral("calc")},
        // Blocos
        {QStringLiteral("BLOCK"), L({"B", "BLOCO"}), QCoreApplication::translate("CommandCatalog", "Creates a block from the selected objects"), QStringLiteral("blockcreate")},
        {QStringLiteral("INSERT"), L({"I", "INSERIR"}), QCoreApplication::translate("CommandCatalog", "Inserts a block"), QStringLiteral("insert")},
        {QStringLiteral("ADCENTER"), L({"ADC", "DC", "DCENTER", "CENTRODEPROJETO"}), QCoreApplication::translate("CommandCatalog", "DesignCenter: bring blocks, layers and text styles from other drawings (Ctrl+2)"), QStringLiteral("designcenter")},
        {QStringLiteral("ADCCLOSE"), L({}), QCoreApplication::translate("CommandCatalog", "Closes the DesignCenter"), QStringLiteral("designcenter")},
        {QStringLiteral("XATTACH"), L({"XA", "ANEXARXREF"}), QCoreApplication::translate("CommandCatalog", "Attaches a DXF drawing as an external reference"), QStringLiteral("xattach")},
        {QStringLiteral("XREF"), L({"XR", "ER", "IMAGE", "IM", "REFEXTERNA"}), QCoreApplication::translate("CommandCatalog", "External references manager: drawings and images (reload, detach, bind, path)"), QStringLiteral("xref")},
        {QStringLiteral("-XREF"), L({"-XR"}), QCoreApplication::translate("CommandCatalog", "External references on the command line: ?, Bind, Insert, Detach, Reload, Attach"), QStringLiteral("xref")},
        {QStringLiteral("IMAGEATTACH"), L({"IAT", "INSERIRIMAGEM"}), QCoreApplication::translate("CommandCatalog", "Attaches an image (PNG, JPG, TIF...); georeferenced images go to their coordinates"), QStringLiteral("image")},
        {QStringLiteral("STYLE"), L({"ST", "ESTILOTEXTO"}), QCoreApplication::translate("CommandCatalog", "Text styles: font, height, width factor and oblique angle"), QStringLiteral("text")},
        {QStringLiteral("BATTMAN"), L({"GERATRIB"}), QCoreApplication::translate("CommandCatalog", "Block Attribute Manager: edit, order and remove the attributes of a block"), QStringLiteral("properties")},
        {QStringLiteral("ATTSYNC"), L({"SINCATRIB"}), QCoreApplication::translate("CommandCatalog", "Updates the attributes of the block references to match the block definition"), QStringLiteral("reverse")},
        {QStringLiteral("EATTEDIT"), L({"ATTEDIT", "ATE", "EDITARATRIB"}), QCoreApplication::translate("CommandCatalog", "Edits the attribute values of a block reference"), QStringLiteral("attdef")},
        {QStringLiteral("WBLOCK"), L({"W", "GRAVARBLOCO"}), QCoreApplication::translate("CommandCatalog", "Writes a block, the drawing or selected objects to a new DXF file"), QStringLiteral("blockcreate")},
        {QStringLiteral("ATTDEF"), L({"ATT", "ATRIBUTO"}), QCoreApplication::translate("CommandCatalog", "Defines a block attribute"), QStringLiteral("attdef")},
        {QStringLiteral("BEDIT"), L({"BE", "EDITARBLOCO"}), QCoreApplication::translate("CommandCatalog", "Opens the block editor"), QStringLiteral("bedit")},
        // Layers e propriedades
        {QStringLiteral("LAYER"), L({"LA", "CAMADA"}), QCoreApplication::translate("CommandCatalog", "Layer Properties Manager"), QStringLiteral("layers")},
        {QStringLiteral("LAYERSTATE"), L({"LAS", "ESTADOLAYER"}), QCoreApplication::translate("CommandCatalog", "Saves and restores layer settings (layer states)"), QStringLiteral("layers")},
        {QStringLiteral("LAYMRG"), L({"JUNTARLAYER"}), QCoreApplication::translate("CommandCatalog", "Merges layers: moves their objects to a target layer and deletes them"), QStringLiteral("join")},
        {QStringLiteral("LAYLOCKFADECTL"), {}, QCoreApplication::translate("CommandCatalog", "How faded objects on locked layers look (0 to 90%)"), QStringLiteral("laylck")},
        {QStringLiteral("LAYISO"), {}, QCoreApplication::translate("CommandCatalog", "Isolates the layers of the selected objects"), QStringLiteral("layiso")},
        {QStringLiteral("LAYUNISO"), {}, QCoreApplication::translate("CommandCatalog", "Turns on the layers turned off by LAYISO"), QStringLiteral("layuniso")},
        {QStringLiteral("LAYOFF"), {}, QCoreApplication::translate("CommandCatalog", "Turns off the layer of the selected objects"), QStringLiteral("layoff")},
        {QStringLiteral("LAYON"), {}, QCoreApplication::translate("CommandCatalog", "Turns on all layers"), QStringLiteral("layon")},
        {QStringLiteral("LAYFRZ"), {}, QCoreApplication::translate("CommandCatalog", "Freezes the layer of the selected objects"), QStringLiteral("layfrz")},
        {QStringLiteral("LAYTHW"), {}, QCoreApplication::translate("CommandCatalog", "Thaws all layers"), QStringLiteral("laythw")},
        {QStringLiteral("LAYLCK"), {}, QCoreApplication::translate("CommandCatalog", "Locks the layer of the selected objects"), QStringLiteral("laylck")},
        {QStringLiteral("LAYULK"), {}, QCoreApplication::translate("CommandCatalog", "Unlocks the layer of the selected objects"), QStringLiteral("layulk")},
        {QStringLiteral("PROPERTIES"), L({"PR", "CH", "PROPRIEDADES"}), QCoreApplication::translate("CommandCatalog", "Shows the Properties palette"), QStringLiteral("properties")},
        {QStringLiteral("LTSCALE"), L({"LTS"}), QCoreApplication::translate("CommandCatalog", "Changes the global linetype scale"), QString()},
        {QStringLiteral("PURGE"), L({"PU", "LIMPAR"}), QCoreApplication::translate("CommandCatalog", "Removes unused layers, blocks and styles"), QStringLiteral("purge")},
        // Seleção e área de transferência
        {QStringLiteral("SELECTALL"), L({"AI_SELALL"}), QCoreApplication::translate("CommandCatalog", "Selects all objects"), QStringLiteral("selectall")},
        {QStringLiteral("SELECTSIMILAR"), {}, QCoreApplication::translate("CommandCatalog", "Selects objects like the selected one"), QString()},
        {QStringLiteral("QSELECT"), {}, QCoreApplication::translate("CommandCatalog", "Quick select by type and property"), QString()},
        {QStringLiteral("COPYCLIP"), {}, QCoreApplication::translate("CommandCatalog", "Copies to the clipboard (Ctrl+C)"), QStringLiteral("copyclip")},
        {QStringLiteral("CUTCLIP"), {}, QCoreApplication::translate("CommandCatalog", "Cuts to the clipboard (Ctrl+X)"), QStringLiteral("cut")},
        {QStringLiteral("COPYBASE"), {}, QCoreApplication::translate("CommandCatalog", "Copies with a base point (Ctrl+Shift+C)"), QStringLiteral("copybase")},
        {QStringLiteral("PASTECLIP"), {}, QCoreApplication::translate("CommandCatalog", "Pastes from the clipboard (Ctrl+V)"), QStringLiteral("paste")},
        {QStringLiteral("PASTEORIG"), {}, QCoreApplication::translate("CommandCatalog", "Pastes at the original coordinates"), QStringLiteral("pasteorig")},
        {QStringLiteral("PASTEBLOCK"), {}, QCoreApplication::translate("CommandCatalog", "Pastes as a block"), QStringLiteral("pasteblock")},
        {QStringLiteral("ISOLATEOBJECTS"), {}, QCoreApplication::translate("CommandCatalog", "Shows only the selected objects"), QString()},
        {QStringLiteral("HIDEOBJECTS"), {}, QCoreApplication::translate("CommandCatalog", "Hides the selected objects"), QString()},
        {QStringLiteral("UNISOLATEOBJECTS"), L({"UNHIDEOBJECTS"}), QCoreApplication::translate("CommandCatalog", "Shows the hidden objects again"), QString()},
        // Vista
        {QStringLiteral("ZOOM"), L({"Z"}), QCoreApplication::translate("CommandCatalog", "Zoom: E = extents, + / - , I = initial"), QStringLiteral("zoomext")},
        {QStringLiteral("PAN"), L({"P"}), QCoreApplication::translate("CommandCatalog", "Moves the view"), QStringLiteral("pan")},
        {QStringLiteral("GOTO"), L({"IR"}), QCoreApplication::translate("CommandCatalog", "Goes to an E,N coordinate"), QString()},
        {QStringLiteral("COMPASS"), L({"VIEWTWIST", "BUSSOLA", "ROSA"}), QCoreApplication::translate("CommandCatalog", "Rotates the view (north arrow)"), QString()},
        {QStringLiteral("3DORBIT"), L({"3DO", "ORBIT"}), QCoreApplication::translate("CommandCatalog", "Orbits the view in 3D"), QStringLiteral("orbit")},
        {QStringLiteral("PLAN"), L({"PLANTA"}), QCoreApplication::translate("CommandCatalog", "Back to the plan view"), QStringLiteral("v3d_top")},
        {QStringLiteral("-VIEW"), L({"VIEW", "VISTA"}), QCoreApplication::translate("CommandCatalog", "Ready views: TOP, FRONT, SWISO..."), QStringLiteral("v3d_swiso")},
        {QStringLiteral("VPORTS"), L({"VIEWPORTS", "JANELAS"}), QCoreApplication::translate("CommandCatalog", "Splits the screen in windows"), QStringLiteral("vp_4")},
        // Folhas e impressão
        {QStringLiteral("LAYOUT"), L({"LO"}), QCoreApplication::translate("CommandCatalog", "Creates, renames or deletes layouts"), QString()},
        {QStringLiteral("MVIEW"), L({"MV", "VIEWPORT"}), QCoreApplication::translate("CommandCatalog", "Creates a viewport on the layout"), QString()},
        {QStringLiteral("MSPACE"), L({"MS"}), QCoreApplication::translate("CommandCatalog", "Works inside the viewport"), QString()},
        {QStringLiteral("PSPACE"), L({"PS"}), QCoreApplication::translate("CommandCatalog", "Works on the sheet"), QString()},
        {QStringLiteral("VPLOCK"), L({"TRAVARVP"}), QCoreApplication::translate("CommandCatalog", "Locks or unlocks a viewport"), QString()},
        {QStringLiteral("VPSCALE"), L({"ESCALAVP"}), QCoreApplication::translate("CommandCatalog", "Changes the viewport scale"), QString()},
        {QStringLiteral("PAGESETUP"), L({"CONFIGPAGINA"}), QCoreApplication::translate("CommandCatalog", "Page setup of the layout"), QStringLiteral("pagesetup")},
        {QStringLiteral("PLOT"), L({"PRINT", "IMPRIMIR"}), QCoreApplication::translate("CommandCatalog", "Prints or saves a PDF"), QStringLiteral("plot")},
        {QStringLiteral("PUBLISH"), L({"PUBLICAR"}), QCoreApplication::translate("CommandCatalog", "Saves several layouts in one PDF"), QStringLiteral("publish")},
        {QStringLiteral("EXPORTPDF"), {}, QCoreApplication::translate("CommandCatalog", "Exports the current layout to PDF"), QStringLiteral("pdf")},
        // Arquivo e modos
        {QStringLiteral("NEW"), L({"QNEW", "NOVO"}), QCoreApplication::translate("CommandCatalog", "New drawing"), QString()},
        {QStringLiteral("OPEN"), L({"ABRIR"}), QCoreApplication::translate("CommandCatalog", "Opens a DXF drawing"), QString()},
        {QStringLiteral("SAVE"), L({"QSAVE", "SALVAR"}), QCoreApplication::translate("CommandCatalog", "Saves the drawing"), QStringLiteral("save")},
        {QStringLiteral("SAVEAS"), L({"SALVARCOMO"}), QCoreApplication::translate("CommandCatalog", "Saves with another name"), QStringLiteral("save")},
        {QStringLiteral("UNDO"), L({"U", "DESFAZER"}), QCoreApplication::translate("CommandCatalog", "Undoes the last action (Ctrl+Z)"), QString()},
        {QStringLiteral("REDO"), L({"REFAZER"}), QCoreApplication::translate("CommandCatalog", "Redoes (Ctrl+Y)"), QString()},
        {QStringLiteral("OSNAP"), L({"OS", "DDOSNAP"}), QCoreApplication::translate("CommandCatalog", "Object snap settings"), QString()},
        {QStringLiteral("GRID"), L({"GRADE"}), QCoreApplication::translate("CommandCatalog", "Turns the grid on or off (F7)"), QString()},
        {QStringLiteral("ORTHO"), L({"ORTO"}), QCoreApplication::translate("CommandCatalog", "Ortho mode (F8)"), QString()},
        {QStringLiteral("SNAP"), {}, QCoreApplication::translate("CommandCatalog", "Grid snap (F9)"), QString()},
        {QStringLiteral("LWT"), L({"LWDISPLAY"}), QCoreApplication::translate("CommandCatalog", "Shows lineweights on screen"), QString()},
        {QStringLiteral("SELECTIONCYCLING"), L({"CICLO"}), QCoreApplication::translate("CommandCatalog", "Selection cycling: pick among overlapping objects"), QString()},
        {QStringLiteral("SCRIPT"), {}, QCoreApplication::translate("CommandCatalog", "Runs a script file"), QString()},
        {QStringLiteral("HELP"), L({"AJUDA", "?"}), QCoreApplication::translate("CommandCatalog", "Shows the list of commands"), QString()},
        {QStringLiteral("EXIT"), L({"QUIT", "SAIR"}), QCoreApplication::translate("CommandCatalog", "Closes the program"), QString()},
    };
    return list;
}
