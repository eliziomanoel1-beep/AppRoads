#include "CivilStyles.h"

#include <QCoreApplication>
#include <QDomDocument>
#include <QDomElement>
#include <QRegularExpression>

#include <algorithm>
#include <cmath>

namespace civilstyle {

QString tr(const char* text) { return QCoreApplication::translate("civilstyle", text); }

bool isStylesFile(const QString& file) { return file.compare(kFile, Qt::CaseInsensitive) == 0; }

namespace {
QString L(const char* s) { return QString::fromLatin1(s); }
ComponentDef comp(const char* key, const char* label, const char* layer, bool visible = true, const char* view = "plan")
{
    return {L(key), label, L(layer), visible, L(view)};
}
ParamDef num(const char* key, const char* label, double value, double lo, double hi, int decimals)
{
    return {L(key), label, value, lo, hi, decimals, {}};
}

// Estilo de label: um componente (o texto) e os parâmetros de sempre.
KindDef labelKind(const char* kind, const char* label, const char* layer, double height, int precision, QStringList fields, const char* content)
{
    KindDef k;
    k.kind = L(kind);
    k.label = label;
    k.icon = "text";
    k.components = {comp("text", QT_TRANSLATE_NOOP("civilstyle", "Text"), layer)};
    k.params = {num("textHeight", QT_TRANSLATE_NOOP("civilstyle", "Text height (m, 0 = automatic)"), height, 0, 1000, 2),
                num("offsetX", QT_TRANSLATE_NOOP("civilstyle", "Offset along the text (m)"), 0, -10000, 10000, 2),
                num("offsetY", QT_TRANSLATE_NOOP("civilstyle", "Offset across the text (m)"), 0, -10000, 10000, 2),
                num("rotation", QT_TRANSLATE_NOOP("civilstyle", "Extra rotation (degrees)"), 0, -360, 360, 2),
                num("precision", QT_TRANSLATE_NOOP("civilstyle", "Decimal places of the numbers"), precision, 0, 8, 0)};
    k.isLabel = true;
    k.fields = std::move(fields);
    k.content = content;
    return k;
}
} // namespace

const std::vector<KindDef>& kinds()
{
    static const std::vector<KindDef> list = [] {
        std::vector<KindDef> v;
        KindDef al;
        al.kind = L("Alignment");
        al.label = QT_TRANSLATE_NOOP("civilstyle", "Alignment");
        al.icon = "civ_alignment";
        al.components = {comp("line", QT_TRANSLATE_NOOP("civilstyle", "Line (tangent)"), "C-ROAD"),
                         comp("curve", QT_TRANSLATE_NOOP("civilstyle", "Curve"), "C-ROAD"),
                         comp("spiral", QT_TRANSLATE_NOOP("civilstyle", "Spiral"), "C-ROAD"),
                         comp("majorTick", QT_TRANSLATE_NOOP("civilstyle", "Major station tick"), "C-ROAD"),
                         comp("minorTick", QT_TRANSLATE_NOOP("civilstyle", "Minor station tick"), "C-ROAD"),
                         comp("model.axis", QT_TRANSLATE_NOOP("civilstyle", "3D axis (along the design profile)"), "C-ROAD", true, "model")};
        al.params = {num("majorEvery", QT_TRANSLATE_NOOP("civilstyle", "Major station every (stations)"), 5, 1, 100, 0),
                     num("majorTickSize", QT_TRANSLATE_NOOP("civilstyle", "Major tick half-length (m)"), 3.0, 0, 1000, 2),
                     num("minorTickSize", QT_TRANSLATE_NOOP("civilstyle", "Minor tick half-length (m)"), 1.5, 0, 1000, 2)};
        al.labelSlots = {{L("majorStation"), QT_TRANSLATE_NOOP("civilstyle", "Major station label"), L("Label.AlignmentMajorStation")},
                    {L("minorStation"), QT_TRANSLATE_NOOP("civilstyle", "Minor station label"), L("Label.AlignmentMinorStation")},
                    {L("name"), QT_TRANSLATE_NOOP("civilstyle", "Alignment name label"), L("Label.AlignmentName")}};
        v.push_back(al);

        KindDef sf;
        sf.kind = L("Surface");
        sf.label = QT_TRANSLATE_NOOP("civilstyle", "Surface");
        sf.icon = "civ_surface";
        sf.components = {comp("border", QT_TRANSLATE_NOOP("civilstyle", "Border"), "C-TOPO"),
                         comp("triangles", QT_TRANSLATE_NOOP("civilstyle", "Triangles"), "C-TOPO-TRI", false),
                         comp("majorContour", QT_TRANSLATE_NOOP("civilstyle", "Major contour"), "C-TOPO-MAJR"),
                         comp("minorContour", QT_TRANSLATE_NOOP("civilstyle", "Minor contour"), "C-TOPO-MINR"),
                         comp("model.triangles", QT_TRANSLATE_NOOP("civilstyle", "Triangles (faces)"), "C-TOPO-TRI", true, "model"),
                         comp("model.border", QT_TRANSLATE_NOOP("civilstyle", "Border"), "C-TOPO", true, "model"),
                         comp("model.majorContour", QT_TRANSLATE_NOOP("civilstyle", "Major contour"), "C-TOPO-MAJR", false, "model"),
                         comp("model.minorContour", QT_TRANSLATE_NOOP("civilstyle", "Minor contour"), "C-TOPO-MINR", false, "model"),
                         comp("profile.line", QT_TRANSLATE_NOOP("civilstyle", "Surface profile line"), "C-ROAD-PROF-EG", true, "profile"),
                         comp("section.line", QT_TRANSLATE_NOOP("civilstyle", "Ground line"), "C-DRAI-SECT-EG", true, "section")};
        v.push_back(sf);

        KindDef pt;
        pt.kind = L("Point");
        pt.label = QT_TRANSLATE_NOOP("civilstyle", "Point");
        pt.icon = "civ_points";
        pt.components = {comp("marker", QT_TRANSLATE_NOOP("civilstyle", "Marker"), "V-NODE"),
                         comp("model.marker", QT_TRANSLATE_NOOP("civilstyle", "Marker"), "V-NODE", true, "model")};
        pt.params = {{L("markerType"),
                      QT_TRANSLATE_NOOP("civilstyle", "Marker type"),
                      0,
                      0,
                      3,
                      0,
                      {L(QT_TRANSLATE_NOOP("civilstyle", "X")), L(QT_TRANSLATE_NOOP("civilstyle", "Plus (+)")),
                       L(QT_TRANSLATE_NOOP("civilstyle", "Circle")), L(QT_TRANSLATE_NOOP("civilstyle", "Circle and X"))}},
                     num("markerSize", QT_TRANSLATE_NOOP("civilstyle", "Marker size (m)"), 0.7, 0.01, 100, 2)};
        pt.labelSlots = {{L("label"), QT_TRANSLATE_NOOP("civilstyle", "Point label"), L("Label.Point")}};
        v.push_back(pt);

        KindDef pv;
        pv.kind = L("ProfileView");
        pv.label = QT_TRANSLATE_NOOP("civilstyle", "Profile View");
        pv.icon = "civ_profileview";
        pv.components = {comp("frame", QT_TRANSLATE_NOOP("civilstyle", "Frame"), "C-ROAD-PROF-GRID"),
                         comp("grid", QT_TRANSLATE_NOOP("civilstyle", "Grid"), "C-ROAD-PROF-GRID"),
                         comp("fg", QT_TRANSLATE_NOOP("civilstyle", "Design profile"), "C-ROAD-PROF-FG"),
                         comp("tangents", QT_TRANSLATE_NOOP("civilstyle", "Vertical curve tangents"), "C-ROAD-PROF-GRID"),
                         comp("pviMarker", QT_TRANSLATE_NOOP("civilstyle", "PVI marker"), "C-ROAD-PROF-FG")};
        pv.params = {num("textHeight", QT_TRANSLATE_NOOP("civilstyle", "Automatic text height base (m, 0 = by view size)"), 0, 0, 100, 2),
                     num("maxVerticalLines", QT_TRANSLATE_NOOP("civilstyle", "Maximum vertical grid lines"), 25, 2, 200, 0),
                     num("maxHorizontalLines", QT_TRANSLATE_NOOP("civilstyle", "Maximum horizontal grid lines"), 12, 2, 200, 0)};
        pv.labelSlots = {{L("station"), QT_TRANSLATE_NOOP("civilstyle", "Station label (axis)"), L("Label.ProfileStation")},
                    {L("elevation"), QT_TRANSLATE_NOOP("civilstyle", "Elevation label (axis)"), L("Label.ProfileElevation")},
                    {L("title"), QT_TRANSLATE_NOOP("civilstyle", "Title"), L("Label.ProfileTitle")},
                    {L("surfaceName"), QT_TRANSLATE_NOOP("civilstyle", "Surface profile name"), L("Label.ProfileSurfaceName")},
                    {L("pvi"), QT_TRANSLATE_NOOP("civilstyle", "PVI label"), L("Label.ProfilePvi")},
                    {L("grade"), QT_TRANSLATE_NOOP("civilstyle", "Grade label"), L("Label.ProfileGrade")}};
        v.push_back(pv);

        KindDef pc;
        pc.kind = L("Parcel");
        pc.label = QT_TRANSLATE_NOOP("civilstyle", "Parcel");
        pc.icon = "civ_parcel";
        pc.components = {comp("boundary", QT_TRANSLATE_NOOP("civilstyle", "Boundary"), "C-PROP")};
        pc.labelSlots = {{L("area"), QT_TRANSLATE_NOOP("civilstyle", "Area label"), L("Label.Parcel")}};
        v.push_back(pc);

        KindDef pn;
        pn.kind = L("PipeNetwork");
        pn.label = QT_TRANSLATE_NOOP("civilstyle", "Pipe Network");
        pn.icon = "civ_pipes";
        pn.components = {comp("pipeWalls", QT_TRANSLATE_NOOP("civilstyle", "Pipe walls"), "C-UTIL-PIPE"),
                         comp("pipeAxis", QT_TRANSLATE_NOOP("civilstyle", "Pipe centerline"), "C-UTIL-PIPE"),
                         comp("structure", QT_TRANSLATE_NOOP("civilstyle", "Structure outline"), "C-UTIL-STRC"),
                         comp("model.pipe", QT_TRANSLATE_NOOP("civilstyle", "Pipe (solid)"), "C-UTIL-PIPE", true, "model"),
                         comp("model.structure", QT_TRANSLATE_NOOP("civilstyle", "Structure (solid)"), "C-UTIL-STRC", true, "model")};
        pn.labelSlots = {{L("structure"), QT_TRANSLATE_NOOP("civilstyle", "Structure label"), L("Label.Structure")}};
        v.push_back(pn);

        KindDef cv;
        cv.kind = L("Culvert");
        cv.label = QT_TRANSLATE_NOOP("civilstyle", "Culvert");
        cv.icon = "culvertpipe";
        cv.components = {comp("body", QT_TRANSLATE_NOOP("civilstyle", "Pipes or cells and axis"), "C-DRAI-CULV"),
                         comp("headwalls", QT_TRANSLATE_NOOP("civilstyle", "Headwalls and bedding"), "C-DRAI-CULV-HEAD"),
                         comp("model.body", QT_TRANSLATE_NOOP("civilstyle", "Pipes or cells (solid)"), "C-DRAI-CULV", true, "model"),
                         comp("model.headwalls", QT_TRANSLATE_NOOP("civilstyle", "Headwalls and bedding (solid)"), "C-DRAI-CULV-HEAD", true, "model")};
        cv.labelSlots = {{L("label"), QT_TRANSLATE_NOOP("civilstyle", "Culvert label"), L("Label.Culvert")}};
        v.push_back(cv);

        // ---- Estilos de label.
        const QStringList sta = {L("Station"), L("StationNumber"), L("StationMeters"), L("Alignment")};
        v.push_back(labelKind("Label.AlignmentMajorStation", QT_TRANSLATE_NOOP("civilstyle", "Alignment: major station"), "C-ROAD-TEXT", 1.8, 2,
                              sta, "{Station}"));
        v.push_back(labelKind("Label.AlignmentMinorStation", QT_TRANSLATE_NOOP("civilstyle", "Alignment: minor station"), "C-ROAD-TEXT", 1.2, 2,
                              sta, "{StationNumber}"));
        v.push_back(labelKind("Label.AlignmentName", QT_TRANSLATE_NOOP("civilstyle", "Alignment: name"), "C-ROAD-TEXT", 2.5, 3,
                              {L("Name"), L("Description"), L("Length"), L("StartStation"), L("EndStation")}, "{Name}"));
        v.push_back(labelKind("Label.Point", QT_TRANSLATE_NOOP("civilstyle", "Point"), "V-NODE-TEXT", 0.8, 3,
                              {L("Number"), L("Elevation"), L("Description"), L("Easting"), L("Northing"), L("Group")},
                              "{Number}\n{Elevation} {Description}"));
        v.push_back(labelKind("Label.ProfileStation", QT_TRANSLATE_NOOP("civilstyle", "Profile view: station (axis)"), "C-ROAD-PROF-TEXT", 0, 2,
                              {L("Station"), L("StationNumber"), L("StationMeters")}, "{Station}"));
        v.push_back(labelKind("Label.ProfileElevation", QT_TRANSLATE_NOOP("civilstyle", "Profile view: elevation (axis)"), "C-ROAD-PROF-TEXT", 0, 1,
                              {L("Elevation")}, "{Elevation}"));
        v.push_back(labelKind("Label.ProfileTitle", QT_TRANSLATE_NOOP("civilstyle", "Profile view: title"), "C-ROAD-PROF-TEXT", 0, 2,
                              {L("Alignment"), L("Name")}, "{Alignment} - {Name}"));
        v.push_back(labelKind("Label.ProfileSurfaceName", QT_TRANSLATE_NOOP("civilstyle", "Profile view: surface profile name"), "C-ROAD-PROF-EG", 0,
                              2, {L("Name"), L("Surface")}, "{Name}"));
        v.push_back(labelKind("Label.ProfilePvi", QT_TRANSLATE_NOOP("civilstyle", "Profile view: PVI"), "C-ROAD-PROF-FG", 0, 3,
                              {L("Number"), L("Station"), L("Elevation"), L("CurveLength"), L("Profile")},
                              QT_TRANSLATE_NOOP("civilstyle", "PVI {Number}\n{Station}  {Elevation}\nL = {CurveLength}")));
        v.push_back(labelKind("Label.ProfileGrade", QT_TRANSLATE_NOOP("civilstyle", "Profile view: grade"), "C-ROAD-PROF-FG", 0, 3,
                              {L("Grade"), L("Length")}, "i = {Grade}%"));
        v.push_back(labelKind("Label.Parcel", QT_TRANSLATE_NOOP("civilstyle", "Parcel: area"), "C-PROP-TEXT", 1.5, 2,
                              {L("Name"), L("Area"), L("AreaHa"), L("Perimeter"), L("Site")},
                              QT_TRANSLATE_NOOP("civilstyle", "{Name}\nArea: {Area} m²")));
        v.push_back(labelKind("Label.Structure", QT_TRANSLATE_NOOP("civilstyle", "Pipe network: structure"), "C-UTIL-STRC", 1.0, 3,
                              {L("Name"), L("Rim"), L("Sump"), L("Depth"), L("Diameter"), L("Network")}, "{Name}"));
        v.push_back(labelKind("Label.Culvert", QT_TRANSLATE_NOOP("civilstyle", "Culvert"), "C-DRAI-CULV-TEXT", 0, 2,
                              {L("Device"), L("Station"), L("StationMeters"), L("Alignment"), L("Name"), L("Length"), L("Slope"),
                               L("SlopeMM"), L("InletInvert"), L("OutletInvert"), L("Skew"), L("Lines"), L("Headwalls"),
                               L("Bedding"), L("BeddingVolume"), L("Cover"), L("PipeClass"), L("Status")},
                              "{Device} - Est. {Station} - L={Length} m - i={Slope}%"));
        return v;
    }();
    return list;
}

bool isLabelKind(const QString& kind) { return kind.startsWith(QLatin1String("Label.")); }

QString fieldLabel(const QString& field)
{
    static const std::map<QString, const char*> names = {
        {L("Station"), QT_TRANSLATE_NOOP("civilstyle", "Station (200+10.00)")},
        {L("StationNumber"), QT_TRANSLATE_NOOP("civilstyle", "Station number (200)")},
        {L("StationMeters"), QT_TRANSLATE_NOOP("civilstyle", "Station in meters")},
        {L("Alignment"), QT_TRANSLATE_NOOP("civilstyle", "Alignment name")},
        {L("Name"), QT_TRANSLATE_NOOP("civilstyle", "Name")},
        {L("Description"), QT_TRANSLATE_NOOP("civilstyle", "Description")},
        {L("Length"), QT_TRANSLATE_NOOP("civilstyle", "Length")},
        {L("StartStation"), QT_TRANSLATE_NOOP("civilstyle", "Start station")},
        {L("EndStation"), QT_TRANSLATE_NOOP("civilstyle", "End station")},
        {L("Number"), QT_TRANSLATE_NOOP("civilstyle", "Number")},
        {L("Elevation"), QT_TRANSLATE_NOOP("civilstyle", "Elevation")},
        {L("Easting"), QT_TRANSLATE_NOOP("civilstyle", "Easting")},
        {L("Northing"), QT_TRANSLATE_NOOP("civilstyle", "Northing")},
        {L("Group"), QT_TRANSLATE_NOOP("civilstyle", "Point group")},
        {L("Surface"), QT_TRANSLATE_NOOP("civilstyle", "Surface")},
        {L("CurveLength"), QT_TRANSLATE_NOOP("civilstyle", "Vertical curve length")},
        {L("Profile"), QT_TRANSLATE_NOOP("civilstyle", "Profile name")},
        {L("Grade"), QT_TRANSLATE_NOOP("civilstyle", "Grade (%)")},
        {L("Area"), QT_TRANSLATE_NOOP("civilstyle", "Area (m²)")},
        {L("AreaHa"), QT_TRANSLATE_NOOP("civilstyle", "Area (ha)")},
        {L("Perimeter"), QT_TRANSLATE_NOOP("civilstyle", "Perimeter")},
        {L("Site"), QT_TRANSLATE_NOOP("civilstyle", "Site")},
        {L("Rim"), QT_TRANSLATE_NOOP("civilstyle", "Rim elevation")},
        {L("Sump"), QT_TRANSLATE_NOOP("civilstyle", "Sump elevation")},
        {L("Depth"), QT_TRANSLATE_NOOP("civilstyle", "Depth")},
        {L("Diameter"), QT_TRANSLATE_NOOP("civilstyle", "Diameter")},
        {L("Network"), QT_TRANSLATE_NOOP("civilstyle", "Network")},
        {L("Device"), QT_TRANSLATE_NOOP("civilstyle", "Device (BSTC 100...)")},
        {L("Slope"), QT_TRANSLATE_NOOP("civilstyle", "Slope (%)")},
        {L("InletInvert"), QT_TRANSLATE_NOOP("civilstyle", "Inlet invert")},
        {L("OutletInvert"), QT_TRANSLATE_NOOP("civilstyle", "Outlet invert")},
        {L("Skew"), QT_TRANSLATE_NOOP("civilstyle", "Skew (degrees)")},
        {L("Lines"), QT_TRANSLATE_NOOP("civilstyle", "Number of lines")},
        {L("Headwalls"), QT_TRANSLATE_NOOP("civilstyle", "Headwalls")},
        {L("SlopeMM"), QT_TRANSLATE_NOOP("civilstyle", "Slope (m/m)")},
        {L("Bedding"), QT_TRANSLATE_NOOP("civilstyle", "Bedding (type; empty if none)")},
        {L("BeddingVolume"), QT_TRANSLATE_NOOP("civilstyle", "Bedding volume (m³)")},
        {L("Cover"), QT_TRANSLATE_NOOP("civilstyle", "Fill over the culvert (m)")},
        {L("PipeClass"), QT_TRANSLATE_NOOP("civilstyle", "Pipe class / fill type")},
        {L("Status"), QT_TRANSLATE_NOOP("civilstyle", "Check (meets / does not meet)")}};
    const auto it = names.find(field);
    return it == names.end() ? field : tr(it->second);
}

QStringList viewsOf(const QString& kind)
{
    QStringList out;
    if (const KindDef* k = kindDef(kind))
        for (const QString v : {QStringLiteral("plan"), QStringLiteral("model"), QStringLiteral("profile"), QStringLiteral("section")})
            for (const ComponentDef& c : k->components)
                if (c.view == v) {
                    out << v;
                    break;
                }
    return out;
}

QString viewLabel(const QString& view)
{
    if (view == QLatin1String("model"))
        return tr("Model (3D)");
    if (view == QLatin1String("profile"))
        return tr("Profile");
    if (view == QLatin1String("section"))
        return tr("Section");
    return tr("Plan");
}

const KindDef* kindDef(const QString& kind)
{
    for (const KindDef& k : kinds())
        if (k.kind == kind)
            return &k;
    return nullptr;
}

const QStringList& alignmentTypes()
{
    static const QStringList list = {QStringLiteral("Centerline"), QStringLiteral("Offset"), QStringLiteral("Curb Return"),
                                     QStringLiteral("Rail"), QStringLiteral("Miscellaneous")};
    return list;
}

QString alignmentTypeLabel(const QString& type)
{
    if (type == QLatin1String("Offset"))
        return tr("Offset");
    if (type == QLatin1String("Curb Return"))
        return tr("Curb Return");
    if (type == QLatin1String("Rail"))
        return tr("Rail");
    if (type == QLatin1String("Miscellaneous"))
        return tr("Miscellaneous");
    return tr("Centerline");
}

const Component* Style::component(const QString& key) const
{
    for (const Component& c : components)
        if (c.key == key)
            return &c;
    return nullptr;
}

Component* Style::component(const QString& key)
{
    for (Component& c : components)
        if (c.key == key)
            return &c;
    return nullptr;
}

bool Style::visible(const QString& key) const
{
    const Component* c = component(key);
    return !c || c->visible;
}

double Style::param(const QString& key) const
{
    const auto it = params.find(key);
    if (it != params.end())
        return it->second;
    if (const KindDef* k = kindDef(kind))
        for (const ParamDef& p : k->params)
            if (p.key == key)
                return p.value;
    return 0.0;
}

Style standard(const QString& kind)
{
    Style s;
    s.kind = kind;
    s.name = kStandard;
    if (const KindDef* k = kindDef(kind)) {
        s.desc = tr("Default style of the program");
        for (const ComponentDef& d : k->components) {
            Component c;
            c.key = d.key;
            c.visible = d.visible;
            c.props.layer = d.layer;
            s.components.push_back(c);
        }
        for (const ParamDef& p : k->params)
            s.params[p.key] = p.value;
        if (k->content)
            s.content = tr(k->content);
        for (const LabelSlot& sl : k->labelSlots)
            s.labels[sl.key] = kStandard;
    }
    return s;
}

namespace {
QString colorText(const Color& c)
{
    switch (c.kind) {
    case Color::Kind::ByLayer: return QStringLiteral("ByLayer");
    case Color::Kind::ByBlock: return QStringLiteral("ByBlock");
    case Color::Kind::Index: return QString::number(c.index);
    case Color::Kind::True: return QStringLiteral("%1,%2,%3").arg(qRed(c.rgb)).arg(qGreen(c.rgb)).arg(qBlue(c.rgb));
    }
    return QStringLiteral("ByLayer");
}

// Completa o estilo lido com o que falta (componentes novos de versões futuras, etc.).
void complete(Style& s)
{
    const Style def = standard(s.kind);
    std::vector<Component> ordered;
    for (const Component& d : def.components) {
        const Component* have = s.component(d.key);
        ordered.push_back(have ? *have : d);
        if (ordered.back().props.layer.isEmpty())
            ordered.back().props.layer = d.props.layer;
    }
    s.components = ordered;
    for (const auto& [k, v] : def.params)
        s.params.emplace(k, v);
    for (const auto& [k, v] : def.labels)
        s.labels.emplace(k, v);
    // Só os lugares de label que o tipo tem.
    for (auto it = s.labels.begin(); it != s.labels.end();)
        it = def.labels.count(it->first) ? std::next(it) : s.labels.erase(it);
}
} // namespace

std::vector<Style> load(const QByteArray& xml)
{
    std::vector<Style> out;
    QDomDocument doc;
    if (!xml.isEmpty() && doc.setContent(xml))
        for (QDomElement e = doc.documentElement().firstChildElement(QStringLiteral("Style")); !e.isNull();
             e = e.nextSiblingElement(QStringLiteral("Style"))) {
            Style s;
            s.kind = e.attribute(QStringLiteral("kind"));
            s.name = e.attribute(QStringLiteral("name")).trimmed();
            s.desc = e.attribute(QStringLiteral("desc"));
            if (!kindDef(s.kind) || s.name.isEmpty())
                continue;
            for (QDomElement c = e.firstChildElement(QStringLiteral("Component")); !c.isNull(); c = c.nextSiblingElement(QStringLiteral("Component"))) {
                Component comp;
                comp.key = c.attribute(QStringLiteral("key"));
                comp.visible = c.attribute(QStringLiteral("visible"), QStringLiteral("1")) != QLatin1String("0");
                comp.props.layer = c.attribute(QStringLiteral("layer"));
                Color col;
                if (Color::parse(c.attribute(QStringLiteral("color"), QStringLiteral("ByLayer")), col))
                    comp.props.color = col;
                comp.props.linetype = c.attribute(QStringLiteral("linetype"), QStringLiteral("ByLayer"));
                comp.props.linetypeScale = c.attribute(QStringLiteral("ltscale"), QStringLiteral("1")).toDouble();
                if (comp.props.linetypeScale <= 0)
                    comp.props.linetypeScale = 1.0;
                comp.props.lineweight = c.attribute(QStringLiteral("lineweight"), QString::number(kLineweightByLayer)).toInt();
                s.components.push_back(comp);
            }
            for (QDomElement p = e.firstChildElement(QStringLiteral("Param")); !p.isNull(); p = p.nextSiblingElement(QStringLiteral("Param")))
                s.params[p.attribute(QStringLiteral("name"))] = p.attribute(QStringLiteral("value")).toDouble();
            for (QDomElement p = e.firstChildElement(QStringLiteral("Label")); !p.isNull(); p = p.nextSiblingElement(QStringLiteral("Label")))
                s.labels[p.attribute(QStringLiteral("slot"))] = p.attribute(QStringLiteral("style"));
            if (const QDomElement c = e.firstChildElement(QStringLiteral("Content")); !c.isNull())
                s.content = c.text();
            else if (const KindDef* kd = kindDef(s.kind); kd && kd->content)
                s.content = tr(kd->content);
            complete(s);
            out.push_back(s);
        }
    // Um Standard de cada tipo, sempre (o gravado, se houver), na frente.
    std::vector<Style> all;
    for (const KindDef& k : kinds()) {
        auto it = std::find_if(out.begin(), out.end(), [&](const Style& s) { return s.kind == k.kind && s.name == kStandard; });
        all.push_back(it == out.end() ? standard(k.kind) : *it);
        std::vector<Style> rest;
        for (const Style& s : out)
            if (s.kind == k.kind && s.name != kStandard)
                rest.push_back(s);
        std::sort(rest.begin(), rest.end(), [](const Style& a, const Style& b) { return QString::localeAwareCompare(a.name, b.name) < 0; });
        all.insert(all.end(), rest.begin(), rest.end());
    }
    return all;
}

std::vector<Style> load(const std::map<QString, QByteArray>* civil)
{
    if (civil)
        for (const auto& [file, xml] : *civil)
            if (isStylesFile(file))
                return load(xml);
    return load(QByteArray());
}

QByteArray save(const std::vector<Style>& styles)
{
    QDomDocument doc;
    doc.appendChild(doc.createProcessingInstruction(QStringLiteral("xml"), QStringLiteral("version=\"1.0\" encoding=\"UTF-8\"")));
    QDomElement root = doc.createElement(QStringLiteral("InfoModelStyles"));
    root.setAttribute(QStringLiteral("version"), 1);
    doc.appendChild(root);
    for (const Style& s : styles) {
        QDomElement e = doc.createElement(QStringLiteral("Style"));
        e.setAttribute(QStringLiteral("kind"), s.kind);
        e.setAttribute(QStringLiteral("name"), s.name);
        if (!s.desc.isEmpty())
            e.setAttribute(QStringLiteral("desc"), s.desc);
        for (const Component& c : s.components) {
            QDomElement ce = doc.createElement(QStringLiteral("Component"));
            ce.setAttribute(QStringLiteral("key"), c.key);
            ce.setAttribute(QStringLiteral("visible"), c.visible ? 1 : 0);
            ce.setAttribute(QStringLiteral("layer"), c.props.layer);
            ce.setAttribute(QStringLiteral("color"), colorText(c.props.color));
            ce.setAttribute(QStringLiteral("linetype"), c.props.linetype);
            ce.setAttribute(QStringLiteral("ltscale"), QString::number(c.props.linetypeScale));
            ce.setAttribute(QStringLiteral("lineweight"), c.props.lineweight);
            e.appendChild(ce);
        }
        for (const auto& [k, v] : s.params) {
            QDomElement pe = doc.createElement(QStringLiteral("Param"));
            pe.setAttribute(QStringLiteral("name"), k);
            pe.setAttribute(QStringLiteral("value"), QString::number(v));
            e.appendChild(pe);
        }
        for (const auto& [slot, style] : s.labels) {
            QDomElement le = doc.createElement(QStringLiteral("Label"));
            le.setAttribute(QStringLiteral("slot"), slot);
            le.setAttribute(QStringLiteral("style"), style);
            e.appendChild(le);
        }
        if (isLabelKind(s.kind)) {
            QDomElement ce = doc.createElement(QStringLiteral("Content"));
            ce.appendChild(doc.createTextNode(s.content));
            e.appendChild(ce);
        }
        root.appendChild(e);
    }
    return doc.toByteArray(1);
}

std::vector<Style> ofKind(const std::vector<Style>& all, const QString& kind)
{
    std::vector<Style> out;
    for (const Style& s : all)
        if (s.kind == kind)
            out.push_back(s);
    return out;
}

std::map<QString, QStringList> labelNames(const std::vector<Style>& all)
{
    std::map<QString, QStringList> out;
    for (const Style& s : all)
        if (isLabelKind(s.kind))
            out[s.kind] << s.name;
    return out;
}

QStringList names(const std::map<QString, QByteArray>* civil, const QString& kind)
{
    QStringList out;
    for (const Style& s : load(civil))
        if (s.kind == kind)
            out << s.name;
    return out;
}

Style find(const std::map<QString, QByteArray>* civil, const QString& kind, const QString& name)
{
    const std::vector<Style> all = load(civil);
    for (const Style& s : all)
        if (s.kind == kind && s.name.compare(name, Qt::CaseInsensitive) == 0)
            return s;
    for (const Style& s : all)
        if (s.kind == kind && s.name == kStandard)
            return s;
    return standard(kind);
}

std::shared_ptr<Entity> apply(std::shared_ptr<Entity> part, const Style& style, const QString& key)
{
    if (!part)
        return part;
    const Component* c = style.component(key);
    if (!c)
        return part;
    if (!c->visible)
        return nullptr;
    const int transparency = part->props.transparency;
    part->props = c->props;
    part->props.transparency = transparency;
    if (part->props.layer.isEmpty()) {
        const Style def = standard(style.kind);
        if (const Component* d = def.component(key))
            part->props.layer = d->props.layer;
    }
    return part;
}

// ---------------------------------------------------------------- labels

Style labelStyle(const std::map<QString, QByteArray>* civil, const Style& objectStyle, const QString& slot)
{
    const KindDef* k = kindDef(objectStyle.kind);
    if (!k)
        return {};
    for (const LabelSlot& sl : k->labelSlots)
        if (sl.key == slot) {
            const auto it = objectStyle.labels.find(slot);
            const QString name = it == objectStyle.labels.end() ? kStandard : it->second;
            if (name.isEmpty() || name == kNoLabel)
                return {};
            return find(civil, sl.labelKind, name);
        }
    return {};
}

QString labelText(const Style& label, const FieldValues& values)
{
    if (label.name.isEmpty())
        return QString();
    const int precision = int(std::llround(label.param(QStringLiteral("precision"))));
    static const QRegularExpression field(QStringLiteral("\\{([A-Za-z]+)\\}"));
    QStringList out;
    const QString content = QString(label.content).replace(QLatin1String("\\n"), QLatin1String("\n"));
    for (const QString& line : content.split(QLatin1Char('\n'))) {
        QString text;
        int fields = 0, empty = 0;
        qsizetype last = 0;
        for (auto it = field.globalMatch(line); it.hasNext();) {
            const auto m = it.next();
            text += line.mid(last, m.capturedStart() - last);
            last = m.capturedEnd();
            ++fields;
            const auto v = values.find(m.captured(1));
            QString value;
            if (v != values.end()) {
                if (v->second.typeId() == QMetaType::Double)
                    value = QString::number(v->second.toDouble(), 'f', precision);
                else
                    value = v->second.toString();
            } else {
                value = m.captured(0); // campo desconhecido: fica como foi digitado
            }
            empty += value.isEmpty();
            text += value;
        }
        text += line.mid(last);
        // Linha só com campos vazios (ex.: L = {CurveLength} sem curva): sai.
        if (fields > 0 && empty == fields)
            continue;
        out << text;
    }
    while (!out.isEmpty() && out.back().trimmed().isEmpty())
        out.removeLast();
    return out.join(QLatin1Char('\n'));
}

double labelHeight(const Style& label, double autoHeight)
{
    const double h = label.param(QStringLiteral("textHeight"));
    return h > 0 ? h : autoHeight;
}

std::shared_ptr<Entity> labelEntity(const Style& label, const WorldPoint& anchor, double angle, const QString& text, double autoHeight)
{
    if (label.name.isEmpty() || text.trimmed().isEmpty() || !label.visible(QStringLiteral("text")))
        return nullptr;
    const double h = labelHeight(label, autoHeight);
    if (h <= 0)
        return nullptr;
    const double ox = label.param(QStringLiteral("offsetX")), oy = label.param(QStringLiteral("offsetY"));
    const double a = angle + label.param(QStringLiteral("rotation")) * 3.14159265358979323846 / 180.0;
    const WorldPoint at{anchor.x + ox * std::cos(angle) - oy * std::sin(angle), anchor.y + ox * std::sin(angle) + oy * std::cos(angle)};
    return apply(std::make_shared<TextEntity>(at, h, a, text), label, QStringLiteral("text"));
}

// ---------------------------------------------------------------- estilo gravado no objeto

ObjectStyle featureValues(const QDomElement& f); // Property style/type de um Feature InfoModelStyle

namespace {
const QString kFeature = QStringLiteral("InfoModelStyle");

// O elemento que leva o estilo: o alinhamento/superfície, ou a coleção (pontos, lotes, redes),
// ou a raiz da vista de perfil.
QDomElement target(QDomDocument& doc)
{
    QDomElement root = doc.documentElement();
    if (root.tagName() != QLatin1String("LandXML"))
        return root;
    static const QStringList header = {QStringLiteral("Units"), QStringLiteral("CoordinateSystem"), QStringLiteral("Project"),
                                       QStringLiteral("Application"), QStringLiteral("Feature")};
    for (QDomElement c = root.firstChildElement(); !c.isNull(); c = c.nextSiblingElement()) {
        if (header.contains(c.tagName()))
            continue;
        if (c.tagName() == QLatin1String("Alignments"))
            return c.firstChildElement(QStringLiteral("Alignment"));
        if (c.tagName() == QLatin1String("Surfaces"))
            return c.firstChildElement(QStringLiteral("Surface"));
        return c;
    }
    return {};
}

QDomElement featureOf(const QDomElement& e)
{
    for (QDomElement f = e.firstChildElement(QStringLiteral("Feature")); !f.isNull(); f = f.nextSiblingElement(QStringLiteral("Feature")))
        if (f.attribute(QStringLiteral("code")) == kFeature)
            return f;
    return {};
}
} // namespace

ObjectStyle objectStyle(const QByteArray& xml)
{
    // Só o trecho do Feature (superfícies têm megabytes: sem ler o arquivo todo).
    const qsizetype at = xml.indexOf("\"InfoModelStyle\"");
    if (at < 0)
        return {};
    const qsizetype from = xml.lastIndexOf("<Feature", at);
    const qsizetype to = xml.indexOf("</Feature>", at);
    QDomDocument doc;
    if (from < 0 || to < 0 || !doc.setContent(xml.mid(from, to + 10 - from)))
        return {};
    return featureValues(doc.documentElement());
}

ObjectStyle objectStyleOf(const QDomElement& item) { return featureValues(featureOf(item)); }

ObjectStyle featureValues(const QDomElement& f)
{
    ObjectStyle s;
    for (QDomElement p = f.firstChildElement(QStringLiteral("Property")); !p.isNull(); p = p.nextSiblingElement(QStringLiteral("Property"))) {
        if (p.attribute(QStringLiteral("label")) == QLatin1String("style"))
            s.style = p.attribute(QStringLiteral("value"));
        else if (p.attribute(QStringLiteral("label")) == QLatin1String("type"))
            s.type = p.attribute(QStringLiteral("value"));
    }
    return s;
}

QByteArray withObjectStyle(const QByteArray& xml, const ObjectStyle& s)
{
    QDomDocument doc;
    if (!doc.setContent(xml))
        return xml;
    QDomElement t = target(doc);
    if (t.isNull())
        return xml;
    QDomElement f = featureOf(t);
    if (!f.isNull())
        t.removeChild(f);
    if (s.style.isEmpty() && s.type.isEmpty())
        return doc.toByteArray(1);
    f = doc.createElement(QStringLiteral("Feature"));
    f.setAttribute(QStringLiteral("code"), kFeature);
    auto prop = [&](const QString& label, const QString& value) {
        if (value.isEmpty())
            return;
        QDomElement p = doc.createElement(QStringLiteral("Property"));
        p.setAttribute(QStringLiteral("label"), label);
        p.setAttribute(QStringLiteral("value"), value);
        f.appendChild(p);
    };
    prop(QStringLiteral("style"), s.style);
    prop(QStringLiteral("type"), s.type);
    // LandXML: Feature vem depois da geometria (fim do elemento).
    t.appendChild(f);
    return doc.toByteArray(1);
}

QByteArray carry(const QByteArray& from, const QByteArray& to)
{
    const ObjectStyle s = objectStyle(from);
    if (s.style.isEmpty() && s.type.isEmpty())
        return to;
    return withObjectStyle(to, s);
}

QString kindOfItem(const QByteArray& xml)
{
    // Pela tag da coleção, que vem logo depois do cabeçalho (sem ler o arquivo todo: superfícies são grandes).
    const QByteArray head = xml.left(8192);
    if (head.contains("<InfoModelProfileViews"))
        return QStringLiteral("ProfileView");
    if (head.contains("<InfoModelStyles"))
        return QString();
    static const std::pair<const char*, const char*> tags[] = {{"<Alignments", "Alignment"}, {"<Surfaces", "Surface"},
                                                               {"<CgPoints", "Point"},       {"<Parcels", "Parcel"},
                                                               {"<PipeNetworks", "PipeNetwork"}, {"<InfoModelDrainage ", "Culvert"}};
    qsizetype best = -1;
    QString kind;
    for (const auto& [tag, k] : tags) {
        const qsizetype at = head.indexOf(tag);
        if (at >= 0 && (best < 0 || at < best)) {
            best = at;
            kind = QString::fromLatin1(k);
        }
    }
    return kind;
}

int usage(const std::map<QString, QByteArray>& civil, const QString& kind, const QString& name)
{
    int n = 0;
    if (isLabelKind(kind)) {
        // Estilo de label: quantos estilos de objeto o usam.
        for (const Style& st : load(&civil))
            if (const KindDef* k = kindDef(st.kind))
                for (const LabelSlot& sl : k->labelSlots)
                    if (sl.labelKind == kind && st.labels.count(sl.key) && st.labels.at(sl.key).compare(name, Qt::CaseInsensitive) == 0)
                        ++n;
        return n;
    }
    for (const auto& [file, xml] : civil) {
        if (isStylesFile(file) || kindOfItem(xml) != kind)
            continue;
        QString s = objectStyle(xml).style;
        if (s.isEmpty())
            s = kStandard;
        if (s.compare(name, Qt::CaseInsensitive) == 0)
            ++n;
    }
    return n;
}

} // namespace civilstyle
