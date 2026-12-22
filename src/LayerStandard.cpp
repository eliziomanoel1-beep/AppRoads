// Padrão de layers do InfoModel 3D. Veja LayerStandard.h.
#include "LayerStandard.h"

#include "CivilEntity.h"

#include <QCoreApplication>
#include <QDomDocument>

#include <algorithm>

namespace layerstd {

namespace {

struct Spec
{
    const char* name;
    int color;      // ACI: assim a tabela de penas (CTB) também vale
    int lineweight; // centésimos de mm
    const char* description;
};

// Uma família de cor por disciplina: terreno em tons de terra, via em vermelho e amarelo,
// drenagem em azul, redes em roxo, propriedade em laranja, sinalização em verde.
// Textos na cor 7 (branca no fundo escuro, preta no papel).
const Spec kSpecs[] = {
    // Terreno e topografia
    {"IM-TOPO", 32, 25, QT_TRANSLATE_NOOP("layerstd", "Surface: border")},
    {"IM-TOPO-MAJR", 30, 25, QT_TRANSLATE_NOOP("layerstd", "Surface: major contours")},
    {"IM-TOPO-MINR", 35, 13, QT_TRANSLATE_NOOP("layerstd", "Surface: minor contours")},
    {"IM-TOPO-TRI", 8, 13, QT_TRANSLATE_NOOP("layerstd", "Surface: triangles")},
    {"IM-TOPO-TEXT", 31, 18, QT_TRANSLATE_NOOP("layerstd", "Surface: contour labels")},
    {"IM-TOPO-BRKL", 42, 18, QT_TRANSLATE_NOOP("layerstd", "Surface: breaklines")},
    {"IM-TOPO-ELEV", 32, 0, QT_TRANSLATE_NOOP("layerstd", "Surface analysis: elevation bands")},
    {"IM-TOPO-SLOP", 32, 0, QT_TRANSLATE_NOOP("layerstd", "Surface analysis: slope bands")},
    {"IM-TOPO-ARRW", 34, 13, QT_TRANSLATE_NOOP("layerstd", "Surface analysis: slope arrows")},
    {"IM-TOPO-WDRP", 150, 25, QT_TRANSLATE_NOOP("layerstd", "Surface analysis: water drop paths")},
    {"IM-NODE", 82, 18, QT_TRANSLATE_NOOP("layerstd", "Survey points")},
    {"IM-NODE-TEXT", 7, 18, QT_TRANSLATE_NOOP("layerstd", "Survey points: number, elevation and description")},
    {"IM-SURV-TRAV", 30, 25, QT_TRANSLATE_NOOP("layerstd", "Survey: traverse lines")},
    {"IM-SURV-STA", 30, 25, QT_TRANSLATE_NOOP("layerstd", "Survey: traverse stations")},
    // Via: planta
    {"IM-ROAD", 10, 35, QT_TRANSLATE_NOOP("layerstd", "Alignments")},
    {"IM-ROAD-TEXT", 7, 18, QT_TRANSLATE_NOOP("layerstd", "Alignments: stations and labels")},
    {"IM-ROAD-EDGE", 50, 30, QT_TRANSLATE_NOOP("layerstd", "Edge of pavement")},
    {"IM-ROAD-SHLD", 40, 25, QT_TRANSLATE_NOOP("layerstd", "Shoulders")},
    {"IM-ROAD-CURB", 21, 25, QT_TRANSLATE_NOOP("layerstd", "Curbs and gutters")},
    {"IM-ROAD-WALK", 9, 18, QT_TRANSLATE_NOOP("layerstd", "Sidewalks and islands")},
    {"IM-ROAD-CORR", 52, 18, QT_TRANSLATE_NOOP("layerstd", "Corridors")},
    {"IM-ROAD-ASSY", 4, 18, QT_TRANSLATE_NOOP("layerstd", "Assemblies (typical sections)")},
    {"IM-ROAD-INTS", 6, 18, QT_TRANSLATE_NOOP("layerstd", "Intersections")},
    // Via: perfil
    {"IM-ROAD-PROF-EG", 92, 25, QT_TRANSLATE_NOOP("layerstd", "Profile: existing ground")},
    {"IM-ROAD-PROF-FG", 10, 40, QT_TRANSLATE_NOOP("layerstd", "Profile: design grade")},
    {"IM-ROAD-PROF-GRID", 8, 13, QT_TRANSLATE_NOOP("layerstd", "Profile view: frame and grid")},
    {"IM-ROAD-PROF-TEXT", 7, 18, QT_TRANSLATE_NOOP("layerstd", "Profile view: texts")},
    // Via: seções
    {"IM-ROAD-SAMP", 200, 13, QT_TRANSLATE_NOOP("layerstd", "Cross sections: sample lines")},
    {"IM-ROAD-SAMP-TEXT", 7, 18, QT_TRANSLATE_NOOP("layerstd", "Cross sections: sample line labels")},
    {"IM-ROAD-SECT-FG", 10, 35, QT_TRANSLATE_NOOP("layerstd", "Cross sections: design")},
    {"IM-ROAD-SECT-EG", 92, 25, QT_TRANSLATE_NOOP("layerstd", "Cross sections: existing ground")},
    {"IM-ROAD-SECT-GRID", 8, 13, QT_TRANSLATE_NOOP("layerstd", "Cross sections: frame and grid")},
    {"IM-ROAD-SECT-TEXT", 7, 18, QT_TRANSLATE_NOOP("layerstd", "Cross sections: texts")},
    // Terraplenagem
    {"IM-GRAD-FEAT", 61, 25, QT_TRANSLATE_NOOP("layerstd", "Feature lines")},
    {"IM-GRAD-CUT", 11, 25, QT_TRANSLATE_NOOP("layerstd", "Earthwork: cut slopes")},
    {"IM-GRAD-FILL", 101, 25, QT_TRANSLATE_NOOP("layerstd", "Earthwork: fill slopes")},
    {"IM-GRAD-DAYL", 60, 30, QT_TRANSLATE_NOOP("layerstd", "Earthwork: daylight lines (offsets)")},
    // Drenagem
    {"IM-DRAI-CULV", 140, 35, QT_TRANSLATE_NOOP("layerstd", "Culverts")},
    {"IM-DRAI-CULV-HEAD", 151, 25, QT_TRANSLATE_NOOP("layerstd", "Culverts: headwalls and wings")},
    {"IM-DRAI-CULV-TEXT", 7, 18, QT_TRANSLATE_NOOP("layerstd", "Culverts: labels")},
    {"IM-DRAI-SAMP", 200, 13, QT_TRANSLATE_NOOP("layerstd", "Culverts: sample lines")},
    {"IM-DRAI-SECT", 7, 18, QT_TRANSLATE_NOOP("layerstd", "Culvert sections: frame and titles")},
    {"IM-DRAI-SECT-GRID", 8, 13, QT_TRANSLATE_NOOP("layerstd", "Culvert sections: grid")},
    {"IM-DRAI-SECT-EG", 92, 25, QT_TRANSLATE_NOOP("layerstd", "Culvert sections: existing ground")},
    {"IM-DRAI-SECT-ROAD", 10, 35, QT_TRANSLATE_NOOP("layerstd", "Culvert sections: road platform and fill")},
    {"IM-DRAI-SECT-EXC", 33, 25, QT_TRANSLATE_NOOP("layerstd", "Culvert sections: channel excavation")},
    {"IM-DRAI-DTCH", 130, 25, QT_TRANSLATE_NOOP("layerstd", "Ditches, gutters and downdrains")},
    {"IM-DRAI-DTCH-FLOW", 5, 18, QT_TRANSLATE_NOOP("layerstd", "Surface drainage: flow line and arrows")},
    {"IM-DRAI-DTCH-TEXT", 7, 18, QT_TRANSLATE_NOOP("layerstd", "Surface drainage: labels")},
    {"IM-DRAI-DTCH-CONC", 9, 18, QT_TRANSLATE_NOOP("layerstd", "Surface drainage: concrete (3D)")},
    {"IM-DRAI-DTCH-LINI", 74, 18, QT_TRANSLATE_NOOP("layerstd", "Surface drainage: grass and soil (3D)")},
    {"IM-DRAI-DTCH-STON", 252, 18, QT_TRANSLATE_NOOP("layerstd", "Surface drainage: stones (3D)")},
    {"IM-DRAI-INLT", 150, 30, QT_TRANSLATE_NOOP("layerstd", "Inlets and catch boxes")},
    {"IM-DRAI-CTCH", 171, 30, QT_TRANSLATE_NOOP("layerstd", "Catchment areas")},
    {"IM-DRAI-CTCH-TALW", 5, 30, QT_TRANSLATE_NOOP("layerstd", "Catchments: talwegs")},
    {"IM-DRAI-CTCH-TEXT", 7, 18, QT_TRANSLATE_NOOP("layerstd", "Catchments: labels")},
    // Redes
    {"IM-UTIL-PIPE", 191, 35, QT_TRANSLATE_NOOP("layerstd", "Pipe networks: pipes")},
    {"IM-UTIL-PIPE-TEXT", 7, 18, QT_TRANSLATE_NOOP("layerstd", "Pipe networks: pipe labels")},
    {"IM-UTIL-STRC", 210, 30, QT_TRANSLATE_NOOP("layerstd", "Pipe networks: manholes and structures")},
    {"IM-UTIL-WATR", 160, 25, QT_TRANSLATE_NOOP("layerstd", "Utilities: water supply")},
    {"IM-UTIL-SSWR", 43, 25, QT_TRANSLATE_NOOP("layerstd", "Utilities: sanitary sewer")},
    {"IM-UTIL-ELEC", 220, 25, QT_TRANSLATE_NOOP("layerstd", "Utilities: power and lighting")},
    {"IM-UTIL-COMM", 181, 25, QT_TRANSLATE_NOOP("layerstd", "Utilities: telecommunications")},
    // Propriedade
    {"IM-PROP", 30, 30, QT_TRANSLATE_NOOP("layerstd", "Parcels")},
    {"IM-PROP-TEXT", 7, 18, QT_TRANSLATE_NOOP("layerstd", "Parcels: labels")},
    {"IM-PROP-ROW", 230, 50, QT_TRANSLATE_NOOP("layerstd", "Right of way")},
    // Sinalização e segurança
    {"IM-SIGN-VERT", 90, 25, QT_TRANSLATE_NOOP("layerstd", "Road signs")},
    {"IM-SIGN-MARK", 51, 25, QT_TRANSLATE_NOOP("layerstd", "Pavement markings")},
    {"IM-SIGN-BARR", 110, 30, QT_TRANSLATE_NOOP("layerstd", "Guardrails and barriers")},
    // Estruturas e cadastro
    {"IM-STRU-BRDG", 240, 40, QT_TRANSLATE_NOOP("layerstd", "Bridges and overpasses")},
    {"IM-STRU-WALL", 23, 35, QT_TRANSLATE_NOOP("layerstd", "Retaining walls")},
    {"IM-EXST-BLDG", 253, 25, QT_TRANSLATE_NOOP("layerstd", "Existing: buildings")},
    {"IM-EXST-FENC", 45, 18, QT_TRANSLATE_NOOP("layerstd", "Existing: fences")},
    {"IM-EXST-TREE", 93, 18, QT_TRANSLATE_NOOP("layerstd", "Existing: vegetation")},
    {"IM-EXST-WATR", 141, 25, QT_TRANSLATE_NOOP("layerstd", "Existing: rivers, streams and lakes")},
    // Anotação
    {"IM-ANNO-TEXT", 7, 18, QT_TRANSLATE_NOOP("layerstd", "Annotation: texts and notes")},
    {"IM-ANNO-TABL", 7, 18, QT_TRANSLATE_NOOP("layerstd", "Annotation: civil object tables")},
    {"IM-ANNO-DIMS", 131, 18, QT_TRANSLATE_NOOP("layerstd", "Annotation: dimensions")},
    {"IM-ANNO-SHEET", 7, 35, QT_TRANSLATE_NOOP("layerstd", "Annotation: sheet border and title block")},
    {"IM-ANNO-VPRT", 252, 13, QT_TRANSLATE_NOOP("layerstd", "Annotation: viewports (not plotted)")},
};

bool same(const QString& a, const QString& b) { return a.compare(b, Qt::CaseInsensitive) == 0; }

bool has(const std::vector<Layer>& list, const QString& name)
{
    return std::any_of(list.begin(), list.end(), [&](const Layer& l) { return same(l.name, name); });
}

QString oldName(const QString& name)
{
    if (name.startsWith(QLatin1String("IM-NODE")))
        return QStringLiteral("V-") + name.mid(kPrefix.size());
    if (name == QLatin1String("IM-DRAI-SAMP"))
        return QStringLiteral("C-DRAI-SAMPLE");
    return QStringLiteral("C-") + name.mid(kPrefix.size());
}

QByteArray toXml(const std::map<QString, QString>& names)
{
    QDomDocument doc;
    doc.appendChild(doc.createProcessingInstruction(QStringLiteral("xml"), QStringLiteral("version=\"1.0\" encoding=\"UTF-8\"")));
    QDomElement root = doc.createElement(kRoot);
    root.setAttribute(QStringLiteral("version"), 1);
    doc.appendChild(root);
    for (const auto& [from, to] : names) {
        QDomElement e = doc.createElement(QStringLiteral("Layer"));
        e.setAttribute(QStringLiteral("standard"), from);
        e.setAttribute(QStringLiteral("name"), to);
        root.appendChild(e);
    }
    return doc.toByteArray(1);
}

void store(std::map<QString, QByteArray>& civil, const std::map<QString, QString>& names)
{
    if (names.empty())
        civil.erase(kFile);
    else
        civil[kFile] = toXml(names);
}

// As partes de uma lista com os layers trocados. As que não mudam continuam as mesmas.
bool renameParts(std::vector<EntityPtr>& parts, const std::map<QString, QString>& names)
{
    bool changed = false;
    for (EntityPtr& p : parts)
        if (p)
            if (auto c = renamed(*p, names)) {
                p = c;
                changed = true;
            }
    return changed;
}

} // namespace

const std::vector<Layer>& layers()
{
    static const std::vector<Layer> list = [] {
        std::vector<Layer> v;
        for (const Spec& s : kSpecs) {
            Layer l;
            l.name = QString::fromLatin1(s.name);
            l.color = Color::fromIndex(s.color);
            l.lineweight = s.lineweight;
            l.description = QCoreApplication::translate("layerstd", s.description);
            l.plot = l.name != QLatin1String("IM-ANNO-VPRT");
            v.push_back(l);
        }
        return v;
    }();
    return list;
}

const Layer* find(const QString& name)
{
    for (const Layer& l : layers())
        if (same(l.name, name))
            return &l;
    return nullptr;
}

int addAll(std::vector<Layer>& list)
{
    int added = 0;
    for (const Layer& l : layers())
        if (!has(list, l.name)) {
            list.push_back(l);
            ++added;
        }
    return added;
}

int addMissing(std::vector<Layer>& list, const std::vector<EntityPtr>& entities, const std::map<QString, QByteArray>* civil)
{
    std::map<QString, QString> wanted; // maiúsculas -> nome
    for (const EntityPtr& e : entities)
        if (e)
            forEachLayer(*e, [&](const QString& n) { wanted.emplace(n.toUpper(), n); });
    const std::map<QString, QString> renames = names(civil);
    int added = 0;
    for (const auto& [key, name] : wanted) {
        if (name.isEmpty() || has(list, name))
            continue;
        // Layer do padrão que foi renomeado e depois apagado: volta com as cores do padrão.
        const Layer* spec = find(name);
        for (const auto& [from, to] : renames)
            if (!spec && same(to, name))
                spec = find(from);
        Layer l;
        if (spec)
            l = *spec;
        l.name = name;
        list.push_back(l);
        ++added;
    }
    return added;
}

void forEachLayer(const Entity& e, const std::function<void(const QString&)>& f)
{
    f(e.props.layer);
    if (e.type() != EntityType::Civil)
        return;
    const auto& c = static_cast<const CivilEntity&>(e);
    // Milhares de partes seguidas no mesmo layer (curvas de nível): avisa uma vez só.
    const QString* last = &e.props.layer;
    for (const auto* list : {&c.items, &c.model})
        for (const EntityPtr& p : *list)
            if (p && p->props.layer != *last) {
                last = &p->props.layer;
                f(*last);
            }
}

std::shared_ptr<Entity> renamed(const Entity& e, const std::map<QString, QString>& names)
{
    const QString own = mapped(e.props.layer, names);
    if (e.type() != EntityType::Civil) {
        if (own == e.props.layer)
            return nullptr;
        std::shared_ptr<Entity> copy = e.clone();
        copy->props.layer = own;
        return copy;
    }
    const auto& c = static_cast<const CivilEntity&>(e);
    std::vector<EntityPtr> items = c.items, model = c.model;
    const bool a = renameParts(items, names), b = renameParts(model, names);
    if (!a && !b && own == e.props.layer)
        return nullptr;
    auto copy = std::static_pointer_cast<CivilEntity>(e.clone());
    copy->props.layer = own;
    copy->items = std::move(items);
    copy->model = std::move(model);
    return copy;
}

std::map<QString, QString> names(const std::map<QString, QByteArray>* civil)
{
    std::map<QString, QString> out;
    if (!civil)
        return out;
    const auto it = civil->find(kFile);
    QDomDocument doc;
    if (it == civil->end() || !doc.setContent(it->second))
        return out;
    for (QDomElement e = doc.documentElement().firstChildElement(QStringLiteral("Layer")); !e.isNull(); e = e.nextSiblingElement(QStringLiteral("Layer"))) {
        const QString from = e.attribute(QStringLiteral("standard")), to = e.attribute(QStringLiteral("name"));
        if (!from.isEmpty() && !to.isEmpty())
            out[from] = to;
    }
    return out;
}

QString mapped(const QString& name, const std::map<QString, QString>& names)
{
    if (names.empty())
        return name;
    if (const auto it = names.find(name); it != names.end())
        return it->second;
    for (const auto& [from, to] : names)
        if (same(from, name))
            return to;
    return name;
}

void applyNames(std::vector<EntityPtr>& entities, const std::map<QString, QByteArray>* civil)
{
    if (const auto n = names(civil); !n.empty())
        renameParts(entities, n);
}

void noteRenames(std::map<QString, QByteArray>& civil, const std::map<QString, QString>& renames)
{
    std::map<QString, QString> n = names(&civil);
    // Layers próprios escolhidos nos estilos do desenho também seguem o nome novo.
    const auto styles = civil.find(QStringLiteral("InfoModel Styles.xml"));
    std::map<QString, QString> next;
    for (const auto& [from, to] : n)
        next[from] = mapped(to, renames);
    for (const auto& [from, to] : renames) {
        if (n.count(from))
            continue; // o objeto que usava este nome já foi para outro
        const bool inStyles = styles != civil.end()
                              && styles->second.contains(QStringLiteral("layer=\"%1\"").arg(from.toHtmlEscaped()).toUtf8());
        if (const Layer* std = find(from))
            next[std->name] = to;
        else if (inStyles)
            next[from] = to;
    }
    for (auto it = next.begin(); it != next.end();)
        it = it->first == it->second ? next.erase(it) : std::next(it);
    if (next != n)
        store(civil, next);
}

void keepOldNames(const std::vector<Layer>& list, std::map<QString, QByteArray>& civil)
{
    if (!hasCivil(civil))
        return;
    std::map<QString, QString> n = names(&civil);
    const size_t before = n.size();
    for (const Layer& l : layers())
        if (!n.count(l.name) && !has(list, l.name) && has(list, oldName(l.name)))
            n[l.name] = oldName(l.name);
    if (n.size() != before)
        store(civil, n);
}

bool hasCivil(const std::map<QString, QByteArray>& civil)
{
    return std::any_of(civil.begin(), civil.end(), [](const auto& c) { return c.first != kFile; });
}

} // namespace layerstd
