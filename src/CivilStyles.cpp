#include "CivilStyles.h"

#include <QCoreApplication>
#include <QDomDocument>
#include <QDomElement>

#include <algorithm>

namespace civilstyle {

QString tr(const char* text) { return QCoreApplication::translate("civilstyle", text); }

bool isStylesFile(const QString& file) { return file.compare(kFile, Qt::CaseInsensitive) == 0; }

const std::vector<KindDef>& kinds()
{
    static const std::vector<KindDef> list = {
        {QStringLiteral("Alignment"),
         QT_TRANSLATE_NOOP("civilstyle", "Alignment"),
         "civ_alignment",
         {{QStringLiteral("line"), QT_TRANSLATE_NOOP("civilstyle", "Line (tangent)"), QStringLiteral("C-ROAD")},
          {QStringLiteral("curve"), QT_TRANSLATE_NOOP("civilstyle", "Curve"), QStringLiteral("C-ROAD")},
          {QStringLiteral("spiral"), QT_TRANSLATE_NOOP("civilstyle", "Spiral"), QStringLiteral("C-ROAD")},
          {QStringLiteral("majorTick"), QT_TRANSLATE_NOOP("civilstyle", "Major station tick"), QStringLiteral("C-ROAD")},
          {QStringLiteral("minorTick"), QT_TRANSLATE_NOOP("civilstyle", "Minor station tick"), QStringLiteral("C-ROAD")},
          {QStringLiteral("majorLabel"), QT_TRANSLATE_NOOP("civilstyle", "Major station label"), QStringLiteral("C-ROAD-TEXT")},
          {QStringLiteral("minorLabel"), QT_TRANSLATE_NOOP("civilstyle", "Minor station label"), QStringLiteral("C-ROAD-TEXT")},
          {QStringLiteral("nameLabel"), QT_TRANSLATE_NOOP("civilstyle", "Alignment name"), QStringLiteral("C-ROAD-TEXT")},
          {QStringLiteral("model.axis"), QT_TRANSLATE_NOOP("civilstyle", "3D axis (along the design profile)"), QStringLiteral("C-ROAD"), true,
           QStringLiteral("model")}},
         {{QStringLiteral("majorEvery"), QT_TRANSLATE_NOOP("civilstyle", "Major station every (stations)"), 5, 1, 100, 0, {}},
          {QStringLiteral("majorTickSize"), QT_TRANSLATE_NOOP("civilstyle", "Major tick half-length (m)"), 3.0, 0, 1000, 2, {}},
          {QStringLiteral("minorTickSize"), QT_TRANSLATE_NOOP("civilstyle", "Minor tick half-length (m)"), 1.5, 0, 1000, 2, {}},
          {QStringLiteral("majorTextHeight"), QT_TRANSLATE_NOOP("civilstyle", "Major label text height (m)"), 1.8, 0.01, 1000, 2, {}},
          {QStringLiteral("minorTextHeight"), QT_TRANSLATE_NOOP("civilstyle", "Minor label text height (m)"), 1.2, 0.01, 1000, 2, {}},
          {QStringLiteral("nameTextHeight"), QT_TRANSLATE_NOOP("civilstyle", "Name text height (m)"), 2.5, 0.01, 1000, 2, {}}}},
        {QStringLiteral("Surface"),
         QT_TRANSLATE_NOOP("civilstyle", "Surface"),
         "civ_surface",
         {{QStringLiteral("border"), QT_TRANSLATE_NOOP("civilstyle", "Border"), QStringLiteral("C-TOPO")},
          {QStringLiteral("triangles"), QT_TRANSLATE_NOOP("civilstyle", "Triangles"), QStringLiteral("C-TOPO-TRI"), false},
          {QStringLiteral("majorContour"), QT_TRANSLATE_NOOP("civilstyle", "Major contour"), QStringLiteral("C-TOPO-MAJR")},
          {QStringLiteral("minorContour"), QT_TRANSLATE_NOOP("civilstyle", "Minor contour"), QStringLiteral("C-TOPO-MINR")},
          {QStringLiteral("model.triangles"), QT_TRANSLATE_NOOP("civilstyle", "Triangles (faces)"), QStringLiteral("C-TOPO-TRI"), true, QStringLiteral("model")},
          {QStringLiteral("model.border"), QT_TRANSLATE_NOOP("civilstyle", "Border"), QStringLiteral("C-TOPO"), true, QStringLiteral("model")},
          {QStringLiteral("model.majorContour"), QT_TRANSLATE_NOOP("civilstyle", "Major contour"), QStringLiteral("C-TOPO-MAJR"), false,
           QStringLiteral("model")},
          {QStringLiteral("model.minorContour"), QT_TRANSLATE_NOOP("civilstyle", "Minor contour"), QStringLiteral("C-TOPO-MINR"), false,
           QStringLiteral("model")},
          {QStringLiteral("profile.line"), QT_TRANSLATE_NOOP("civilstyle", "Surface profile line"), QStringLiteral("C-ROAD-PROF-EG"), true,
           QStringLiteral("profile")},
          {QStringLiteral("section.line"), QT_TRANSLATE_NOOP("civilstyle", "Ground line"), QStringLiteral("C-DRAI-SECT-EG"), true,
           QStringLiteral("section")}},
         {}},
        {QStringLiteral("Point"),
         QT_TRANSLATE_NOOP("civilstyle", "Point"),
         "civ_points",
         {{QStringLiteral("marker"), QT_TRANSLATE_NOOP("civilstyle", "Marker"), QStringLiteral("V-NODE")},
          {QStringLiteral("label"), QT_TRANSLATE_NOOP("civilstyle", "Label"), QStringLiteral("V-NODE-TEXT")},
          {QStringLiteral("model.marker"), QT_TRANSLATE_NOOP("civilstyle", "Marker"), QStringLiteral("V-NODE"), true, QStringLiteral("model")}},
         {{QStringLiteral("markerType"),
           QT_TRANSLATE_NOOP("civilstyle", "Marker type"),
           0,
           0,
           3,
           0,
           {QStringLiteral(QT_TRANSLATE_NOOP("civilstyle", "X")), QStringLiteral(QT_TRANSLATE_NOOP("civilstyle", "Plus (+)")),
            QStringLiteral(QT_TRANSLATE_NOOP("civilstyle", "Circle")), QStringLiteral(QT_TRANSLATE_NOOP("civilstyle", "Circle and X"))}},
          {QStringLiteral("markerSize"), QT_TRANSLATE_NOOP("civilstyle", "Marker size (m)"), 0.7, 0.01, 100, 2, {}},
          {QStringLiteral("textHeight"), QT_TRANSLATE_NOOP("civilstyle", "Label text height (m)"), 0.8, 0.01, 100, 2, {}},
          {QStringLiteral("showNumber"), QT_TRANSLATE_NOOP("civilstyle", "Label shows"), 0, 0, 3, 0,
           {QStringLiteral(QT_TRANSLATE_NOOP("civilstyle", "Number, elevation and description")),
            QStringLiteral(QT_TRANSLATE_NOOP("civilstyle", "Number and elevation")),
            QStringLiteral(QT_TRANSLATE_NOOP("civilstyle", "Number only")), QStringLiteral(QT_TRANSLATE_NOOP("civilstyle", "Elevation only"))}}}},
        {QStringLiteral("ProfileView"),
         QT_TRANSLATE_NOOP("civilstyle", "Profile View"),
         "civ_profileview",
         {{QStringLiteral("frame"), QT_TRANSLATE_NOOP("civilstyle", "Frame"), QStringLiteral("C-ROAD-PROF-GRID")},
          {QStringLiteral("grid"), QT_TRANSLATE_NOOP("civilstyle", "Grid"), QStringLiteral("C-ROAD-PROF-GRID")},
          {QStringLiteral("axisText"), QT_TRANSLATE_NOOP("civilstyle", "Station and elevation text"), QStringLiteral("C-ROAD-PROF-TEXT")},
          {QStringLiteral("title"), QT_TRANSLATE_NOOP("civilstyle", "Title"), QStringLiteral("C-ROAD-PROF-TEXT")},
          {QStringLiteral("egLabel"), QT_TRANSLATE_NOOP("civilstyle", "Surface profile name"), QStringLiteral("C-ROAD-PROF-EG")},
          {QStringLiteral("fg"), QT_TRANSLATE_NOOP("civilstyle", "Design profile"), QStringLiteral("C-ROAD-PROF-FG")},
          {QStringLiteral("tangents"), QT_TRANSLATE_NOOP("civilstyle", "Vertical curve tangents"), QStringLiteral("C-ROAD-PROF-GRID")},
          {QStringLiteral("pviMarker"), QT_TRANSLATE_NOOP("civilstyle", "PVI marker"), QStringLiteral("C-ROAD-PROF-FG")},
          {QStringLiteral("pviLabel"), QT_TRANSLATE_NOOP("civilstyle", "PVI label"), QStringLiteral("C-ROAD-PROF-FG")},
          {QStringLiteral("gradeLabel"), QT_TRANSLATE_NOOP("civilstyle", "Grade label"), QStringLiteral("C-ROAD-PROF-FG")}},
         {{QStringLiteral("textHeight"), QT_TRANSLATE_NOOP("civilstyle", "Text height (m, 0 = automatic)"), 0, 0, 100, 2, {}},
          {QStringLiteral("maxVerticalLines"), QT_TRANSLATE_NOOP("civilstyle", "Maximum vertical grid lines"), 25, 2, 200, 0, {}},
          {QStringLiteral("maxHorizontalLines"), QT_TRANSLATE_NOOP("civilstyle", "Maximum horizontal grid lines"), 12, 2, 200, 0, {}}}},
        {QStringLiteral("Parcel"),
         QT_TRANSLATE_NOOP("civilstyle", "Parcel"),
         "civ_parcel",
         {{QStringLiteral("boundary"), QT_TRANSLATE_NOOP("civilstyle", "Boundary"), QStringLiteral("C-PROP")},
          {QStringLiteral("label"), QT_TRANSLATE_NOOP("civilstyle", "Area label"), QStringLiteral("C-PROP-TEXT")}},
         {{QStringLiteral("textHeight"), QT_TRANSLATE_NOOP("civilstyle", "Label text height (m)"), 1.5, 0.01, 100, 2, {}}}},
        {QStringLiteral("PipeNetwork"),
         QT_TRANSLATE_NOOP("civilstyle", "Pipe Network"),
         "civ_pipes",
         {{QStringLiteral("pipeWalls"), QT_TRANSLATE_NOOP("civilstyle", "Pipe walls"), QStringLiteral("C-UTIL-PIPE")},
          {QStringLiteral("pipeAxis"), QT_TRANSLATE_NOOP("civilstyle", "Pipe centerline"), QStringLiteral("C-UTIL-PIPE")},
          {QStringLiteral("structure"), QT_TRANSLATE_NOOP("civilstyle", "Structure outline"), QStringLiteral("C-UTIL-STRC")},
          {QStringLiteral("structureLabel"), QT_TRANSLATE_NOOP("civilstyle", "Structure name"), QStringLiteral("C-UTIL-STRC")},
          {QStringLiteral("model.pipe"), QT_TRANSLATE_NOOP("civilstyle", "Pipe (solid)"), QStringLiteral("C-UTIL-PIPE"), true, QStringLiteral("model")},
          {QStringLiteral("model.structure"), QT_TRANSLATE_NOOP("civilstyle", "Structure (solid)"), QStringLiteral("C-UTIL-STRC"), true,
           QStringLiteral("model")}},
         {{QStringLiteral("textHeight"), QT_TRANSLATE_NOOP("civilstyle", "Label text height (m)"), 1.0, 0.01, 100, 2, {}}}},
    };
    return list;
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
                                                               {"<PipeNetworks", "PipeNetwork"}};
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
