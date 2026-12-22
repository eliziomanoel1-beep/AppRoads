#include "ToolManager.h"

#include "Boundary.h"
#include "CivilEntity.h"
#include "Dimension.h"
#include "MLeader.h"

#include "Document.h"

#include <QLocale>
#include <QUndoStack>
#include <QRegularExpression>

#include <map>

namespace {

// Número com ponto decimal (ex.: 2.5).
bool parseNumber(const QString& text, double& value)
{
    bool ok = false;
    value = QLocale::c().toDouble(text.trimmed(), &ok);
    return ok;
}

QString formatNumber(double v, int decimals)
{
    return QLocale().toString(v, 'f', decimals);
}

double toDegrees(double rad) { return rad * 180.0 / kPi; }
double toRadians(double deg) { return deg * kPi / 180.0; }

// Ponto digitado, como no AutoCAD:
//   E,N        absoluto
//   @dE,dN     relativo ao último ponto
//   @dist<ang  polar: distância e ângulo em graus (anti-horário a partir do Leste)
bool parsePoint(const QString& raw, const std::optional<WorldPoint>& last, WorldPoint& p)
{
    QString text = raw.trimmed();
    const bool relative = text.startsWith(QLatin1Char('@'));
    if (relative) {
        if (!last)
            return false;
        text = text.mid(1).trimmed();
        if (text.contains(QLatin1Char('<'))) {
            double dist = 0.0, angle = 0.0;
            const QStringList parts = text.split(QLatin1Char('<'));
            if (parts.size() != 2 || !parseNumber(parts[0], dist) || !parseNumber(parts[1], angle))
                return false;
            p = {last->x + dist * std::cos(toRadians(angle)), last->y + dist * std::sin(toRadians(angle))};
            return true;
        }
    }
    const QStringList parts =
        text.split(QRegularExpression(QStringLiteral("[,;\\s]+")), Qt::SkipEmptyParts);
    if (parts.size() != 2)
        return false;
    WorldPoint v;
    if (!parseNumber(parts[0], v.x) || !parseNumber(parts[1], v.y))
        return false;
    p = relative ? WorldPoint{last->x + v.x, last->y + v.y} : v;
    return true;
}

} // namespace

ToolManager::ToolManager(Document* doc, QObject* parent)
    : QObject(parent)
    , m_doc(doc)
{
    connect(m_doc, &Document::selectionChanged, this, [this] {
        if (m_tool == Tool::MatchProp && m_selecting && !m_applyingMatch && !m_doc->selection().empty())
            applyMatchProps();
    });
}

// ---------------------------------------------------------------- nomes

ToolManager::Tool ToolManager::toolFromName(const QString& name)
{
    // Nome em português, atalho do AutoCAD e nome em inglês.
    static const std::map<QString, Tool> names = {
        {QStringLiteral("PONTO"), Tool::Point}, {QStringLiteral("PO"), Tool::Point}, {QStringLiteral("POINT"), Tool::Point},
        {QStringLiteral("LINHA"), Tool::Line}, {QStringLiteral("L"), Tool::Line}, {QStringLiteral("LINE"), Tool::Line},
        {QStringLiteral("POLILINHA"), Tool::Polyline}, {QStringLiteral("PL"), Tool::Polyline}, {QStringLiteral("PLINE"), Tool::Polyline},
        {QStringLiteral("CIRCULO"), Tool::Circle}, {QStringLiteral("CÍRCULO"), Tool::Circle}, {QStringLiteral("C"), Tool::Circle}, {QStringLiteral("CIRCLE"), Tool::Circle},
        {QStringLiteral("ARCO"), Tool::Arc}, {QStringLiteral("A"), Tool::Arc}, {QStringLiteral("ARC"), Tool::Arc},
        {QStringLiteral("TEXTO"), Tool::Text}, {QStringLiteral("T"), Tool::Text}, {QStringLiteral("TEXT"), Tool::Text}, {QStringLiteral("MTEXT"), Tool::Text}, {QStringLiteral("MT"), Tool::Text}, {QStringLiteral("DTEXT"), Tool::Text}, {QStringLiteral("-TEXT"), Tool::Text},
        {QStringLiteral("RETANGULO"), Tool::Rectangle}, {QStringLiteral("RETÂNGULO"), Tool::Rectangle}, {QStringLiteral("REC"), Tool::Rectangle}, {QStringLiteral("RECTANG"), Tool::Rectangle}, {QStringLiteral("RECTANGLE"), Tool::Rectangle},
        {QStringLiteral("POLIGONO"), Tool::Polygon}, {QStringLiteral("POLÍGONO"), Tool::Polygon}, {QStringLiteral("POL"), Tool::Polygon}, {QStringLiteral("POLYGON"), Tool::Polygon},
        {QStringLiteral("MOVER"), Tool::Move}, {QStringLiteral("M"), Tool::Move}, {QStringLiteral("MOVE"), Tool::Move},
        {QStringLiteral("COPIAR"), Tool::Copy}, {QStringLiteral("CO"), Tool::Copy}, {QStringLiteral("CP"), Tool::Copy}, {QStringLiteral("COPY"), Tool::Copy},
        {QStringLiteral("GIRAR"), Tool::Rotate}, {QStringLiteral("RO"), Tool::Rotate}, {QStringLiteral("ROTATE"), Tool::Rotate},
        {QStringLiteral("APAGAR"), Tool::Erase}, {QStringLiteral("E"), Tool::Erase}, {QStringLiteral("ERASE"), Tool::Erase},
        {QStringLiteral("ESPELHAR"), Tool::Mirror}, {QStringLiteral("MI"), Tool::Mirror}, {QStringLiteral("MIRROR"), Tool::Mirror},
        {QStringLiteral("ESCALA"), Tool::Scale}, {QStringLiteral("SC"), Tool::Scale}, {QStringLiteral("SCALE"), Tool::Scale},
        {QStringLiteral("DIST"), Tool::MeasureGeom}, {QStringLiteral("DI"), Tool::MeasureGeom}, {QStringLiteral("DISTANCIA"), Tool::MeasureGeom}, {QStringLiteral("DISTÂNCIA"), Tool::MeasureGeom},
        {QStringLiteral("ARRAYPATH"), Tool::ArrayPath}, {QStringLiteral("MATRIZCAMINHO"), Tool::ArrayPath},
        {QStringLiteral("BOX"), Tool::Solid}, {QStringLiteral("CAIXA"), Tool::Solid}, {QStringLiteral("WEDGE"), Tool::Solid}, {QStringLiteral("WE"), Tool::Solid},
        {QStringLiteral("CUNHA"), Tool::Solid}, {QStringLiteral("CYLINDER"), Tool::Solid}, {QStringLiteral("CYL"), Tool::Solid}, {QStringLiteral("CILINDRO"), Tool::Solid},
        {QStringLiteral("CONE"), Tool::Solid}, {QStringLiteral("SPHERE"), Tool::Solid}, {QStringLiteral("ESFERA"), Tool::Solid},
        {QStringLiteral("TORUS"), Tool::Solid}, {QStringLiteral("TOR"), Tool::Solid}, {QStringLiteral("TOROIDE"), Tool::Solid},
        {QStringLiteral("PYRAMID"), Tool::Solid}, {QStringLiteral("PYR"), Tool::Solid}, {QStringLiteral("PIRAMIDE"), Tool::Solid}, {QStringLiteral("PIRÂMIDE"), Tool::Solid},
        {QStringLiteral("POLYSOLID"), Tool::Solid}, {QStringLiteral("PSOLID"), Tool::Solid}, {QStringLiteral("POLISSOLIDO"), Tool::Solid},
        {QStringLiteral("EXTRUDE"), Tool::Solid}, {QStringLiteral("EXT"), Tool::Solid}, {QStringLiteral("EXTRUDAR"), Tool::Solid},
        {QStringLiteral("PRESSPULL"), Tool::Solid}, {QStringLiteral("REVOLVE"), Tool::Solid}, {QStringLiteral("REV"), Tool::Solid}, {QStringLiteral("REVOLUCAO"), Tool::Solid},
        {QStringLiteral("SWEEP"), Tool::Solid}, {QStringLiteral("VARREDURA"), Tool::Solid}, {QStringLiteral("LOFT"), Tool::Solid},
        {QStringLiteral("UNION"), Tool::Solid}, {QStringLiteral("UNI"), Tool::Solid}, {QStringLiteral("UNIAO"), Tool::Solid}, {QStringLiteral("UNIÃO"), Tool::Solid},
        {QStringLiteral("SUBTRACT"), Tool::Solid}, {QStringLiteral("SU"), Tool::Solid}, {QStringLiteral("SUBTRAIR"), Tool::Solid},
        {QStringLiteral("INTERSECT"), Tool::Solid}, {QStringLiteral("IN"), Tool::Solid}, {QStringLiteral("INTERSECAO"), Tool::Solid},
        {QStringLiteral("SLICE"), Tool::Solid}, {QStringLiteral("SL"), Tool::Solid}, {QStringLiteral("FATIAR"), Tool::Solid},
        {QStringLiteral("FILLETEDGE"), Tool::Solid}, {QStringLiteral("CHAMFEREDGE"), Tool::Solid}, {QStringLiteral("SHELL"), Tool::Solid},
        {QStringLiteral("INTERFERE"), Tool::Solid}, {QStringLiteral("INF"), Tool::Solid}, {QStringLiteral("XEDGES"), Tool::Solid},
        {QStringLiteral("SEPARATE"), Tool::Solid}, {QStringLiteral("MASSPROP"), Tool::Solid},
        {QStringLiteral("3DPOLY"), Tool::Poly3D}, {QStringLiteral("3P"), Tool::Poly3D}, {QStringLiteral("POLILINHA3D"), Tool::Poly3D},
        {QStringLiteral("ALIGN"), Tool::Align}, {QStringLiteral("AL"), Tool::Align}, {QStringLiteral("ALINHAR"), Tool::Align},
        {QStringLiteral("XCLIP"), Tool::XClip}, {QStringLiteral("XC"), Tool::XClip}, {QStringLiteral("CLIP"), Tool::XClip}, {QStringLiteral("RECORTARREF"), Tool::XClip},
        {QStringLiteral("MEASUREGEOM"), Tool::MeasureGeom}, {QStringLiteral("MEA"), Tool::MeasureGeom}, {QStringLiteral("MEDIR"), Tool::MeasureGeom},
        {QStringLiteral("ID"), Tool::MeasureGeom}, {QStringLiteral("AREA"), Tool::MeasureGeom}, {QStringLiteral("AA"), Tool::MeasureGeom}, {QStringLiteral("ÁREA"), Tool::MeasureGeom},
        {QStringLiteral("PAN"), Tool::Pan}, {QStringLiteral("P"), Tool::Pan},
        {QStringLiteral("BLOCK"), Tool::Block}, {QStringLiteral("B"), Tool::Block}, {QStringLiteral("-BLOCK"), Tool::Block}, {QStringLiteral("BMAKE"), Tool::Block}, {QStringLiteral("BLOCO"), Tool::Block},
        {QStringLiteral("INSERT"), Tool::Insert}, {QStringLiteral("I"), Tool::Insert}, {QStringLiteral("-INSERT"), Tool::Insert}, {QStringLiteral("DDINSERT"), Tool::Insert}, {QStringLiteral("INSERIR"), Tool::Insert},
        {QStringLiteral("ATTDEF"), Tool::AttDef}, {QStringLiteral("ATT"), Tool::AttDef}, {QStringLiteral("-ATTDEF"), Tool::AttDef}, {QStringLiteral("ATRIBUTO"), Tool::AttDef},
        {QStringLiteral("EXPLODE"), Tool::Explode}, {QStringLiteral("X"), Tool::Explode}, {QStringLiteral("EXPLODIR"), Tool::Explode},
        {QStringLiteral("GRADIENT"), Tool::Hatch}, {QStringLiteral("GD"), Tool::Hatch}, {QStringLiteral("GRADIENTE"), Tool::Hatch},
        {QStringLiteral("HATCH"), Tool::Hatch}, {QStringLiteral("H"), Tool::Hatch}, {QStringLiteral("-HATCH"), Tool::Hatch}, {QStringLiteral("BH"), Tool::Hatch}, {QStringLiteral("BHATCH"), Tool::Hatch}, {QStringLiteral("HACHURA"), Tool::Hatch},
        {QStringLiteral("TRIM"), Tool::Trim}, {QStringLiteral("TR"), Tool::Trim}, {QStringLiteral("APARAR"), Tool::Trim},
        {QStringLiteral("EXTEND"), Tool::Extend}, {QStringLiteral("EX"), Tool::Extend}, {QStringLiteral("ESTENDER"), Tool::Extend},
        {QStringLiteral("OFFSET"), Tool::Offset}, {QStringLiteral("O"), Tool::Offset}, {QStringLiteral("DESLOCAR"), Tool::Offset}, {QStringLiteral("PARALELA"), Tool::Offset},
        {QStringLiteral("FILLET"), Tool::Fillet}, {QStringLiteral("F"), Tool::Fillet}, {QStringLiteral("CONCORDAR"), Tool::Fillet}, {QStringLiteral("CONCORDANCIA"), Tool::Fillet},
        {QStringLiteral("CHAMFER"), Tool::Chamfer}, {QStringLiteral("CHA"), Tool::Chamfer}, {QStringLiteral("CHANFRO"), Tool::Chamfer}, {QStringLiteral("CHANFRAR"), Tool::Chamfer},
        {QStringLiteral("ARRAY"), Tool::Array}, {QStringLiteral("AR"), Tool::Array}, {QStringLiteral("-ARRAY"), Tool::Array}, {QStringLiteral("ARRAYCLASSIC"), Tool::Array}, {QStringLiteral("ARRAYRECT"), Tool::Array}, {QStringLiteral("ARRAYPOLAR"), Tool::Array}, {QStringLiteral("MATRIZ"), Tool::Array},
        {QStringLiteral("MVIEW"), Tool::Viewport}, {QStringLiteral("MV"), Tool::Viewport}, {QStringLiteral("VIEWPORT"), Tool::Viewport},
        {QStringLiteral("STRETCH"), Tool::Stretch}, {QStringLiteral("S"), Tool::Stretch}, {QStringLiteral("ESTICAR"), Tool::Stretch},
        {QStringLiteral("BPARAMETER"), Tool::BParameter}, {QStringLiteral("BPARAM"), Tool::BParameter}, {QStringLiteral("PARAMETRO"), Tool::BParameter},
        {QStringLiteral("BPARAMPOINT"), Tool::BParameter}, {QStringLiteral("BPARAMLINEAR"), Tool::BParameter}, {QStringLiteral("BPARAMPOLAR"), Tool::BParameter},
        {QStringLiteral("BPARAMXY"), Tool::BParameter}, {QStringLiteral("BPARAMROTATION"), Tool::BParameter}, {QStringLiteral("BPARAMFLIP"), Tool::BParameter},
        {QStringLiteral("BPARAMVISIBILITY"), Tool::BParameter},
        {QStringLiteral("BACTION"), Tool::BAction}, {QStringLiteral("BACTIONTOOL"), Tool::BAction}, {QStringLiteral("ACAO"), Tool::BAction},
        {QStringLiteral("BACTIONMOVE"), Tool::BAction}, {QStringLiteral("BACTIONSTRETCH"), Tool::BAction}, {QStringLiteral("BACTIONSCALE"), Tool::BAction},
        {QStringLiteral("BACTIONROTATE"), Tool::BAction}, {QStringLiteral("BACTIONFLIP"), Tool::BAction}, {QStringLiteral("BACTIONARRAY"), Tool::BAction},
        {QStringLiteral("BVHIDE"), Tool::BVisHide}, {QStringLiteral("BVSHOW"), Tool::BVisShow},
        {QStringLiteral("BASE"), Tool::BBase}, {QStringLiteral("BPOINTBASE"), Tool::BBase},
        {QStringLiteral("BREAK"), Tool::Break}, {QStringLiteral("BR"), Tool::Break}, {QStringLiteral("QUEBRAR"), Tool::Break},
        {QStringLiteral("BREAKATPOINT"), Tool::BreakAtPoint}, {QStringLiteral("QUEBRARNOPONTO"), Tool::BreakAtPoint},
        {QStringLiteral("JOIN"), Tool::Join}, {QStringLiteral("J"), Tool::Join}, {QStringLiteral("UNIR"), Tool::Join},
        {QStringLiteral("LENGTHEN"), Tool::Lengthen}, {QStringLiteral("LEN"), Tool::Lengthen}, {QStringLiteral("ALONGAR"), Tool::Lengthen},
        {QStringLiteral("REVERSE"), Tool::Reverse}, {QStringLiteral("INVERTER"), Tool::Reverse},
        {QStringLiteral("PEDIT"), Tool::Pedit}, {QStringLiteral("PE"), Tool::Pedit}, {QStringLiteral("EDITARPOLILINHA"), Tool::Pedit},
        {QStringLiteral("BUFFER"), Tool::Buffer}, {QStringLiteral("BUF"), Tool::Buffer}, {QStringLiteral("AREADEINFLUENCIA"), Tool::Buffer},
        {QStringLiteral("OVERKILL"), Tool::Overkill}, {QStringLiteral("APAGARDUPLICADOS"), Tool::Overkill},
        {QStringLiteral("DRAWORDER"), Tool::DrawOrder}, {QStringLiteral("DR"), Tool::DrawOrder}, {QStringLiteral("ORDEM"), Tool::DrawOrder},
        {QStringLiteral("SETBYLAYER"), Tool::SetByLayer}, {QStringLiteral("PORLAYER"), Tool::SetByLayer},
        {QStringLiteral("TEXTTOFRONT"), Tool::TextToFront}, {QStringLiteral("TEXTOFRENTE"), Tool::TextToFront},
        {QStringLiteral("REGION"), Tool::Region}, {QStringLiteral("REG"), Tool::Region}, {QStringLiteral("REGIAO"), Tool::Region},
        {QStringLiteral("HELIX"), Tool::Helix},
        {QStringLiteral("ATTSYNC"), Tool::AttSync}, {QStringLiteral("SINCATRIB"), Tool::AttSync},
        {QStringLiteral("ATTEDIT"), Tool::AttEdit}, {QStringLiteral("-ATTEDIT"), Tool::AttEdit}, {QStringLiteral("ATE"), Tool::AttEdit},
        {QStringLiteral("EDITARATRIB"), Tool::AttEdit}, {QStringLiteral("EATTEDIT"), Tool::AttEdit},
        {QStringLiteral("LAYMRG"), Tool::LayMrg}, {QStringLiteral("JUNTARLAYER"), Tool::LayMrg}, {QStringLiteral("HELICE"), Tool::Helix},
        {QStringLiteral("WIPEOUT"), Tool::Wipeout}, {QStringLiteral("MASCARA"), Tool::Wipeout},
        {QStringLiteral("SPLINE"), Tool::Spline}, {QStringLiteral("SPL"), Tool::Spline},
        {QStringLiteral("SPLINECV"), Tool::Spline},
        {QStringLiteral("DONUT"), Tool::Donut}, {QStringLiteral("DO"), Tool::Donut}, {QStringLiteral("ROSCA"), Tool::Donut},
        {QStringLiteral("DIVIDE"), Tool::Divide}, {QStringLiteral("DIV"), Tool::Divide}, {QStringLiteral("DIVIDIR"), Tool::Divide},
        {QStringLiteral("MEASURE"), Tool::Measure}, {QStringLiteral("ME"), Tool::Measure}, {QStringLiteral("MEDIR"), Tool::Measure},
        {QStringLiteral("REVCLOUD"), Tool::Revcloud}, {QStringLiteral("NUVEM"), Tool::Revcloud},
        {QStringLiteral("BOUNDARY"), Tool::Boundary}, {QStringLiteral("BO"), Tool::Boundary}, {QStringLiteral("CONTORNO"), Tool::Boundary},
        {QStringLiteral("XLINE"), Tool::XLine}, {QStringLiteral("XL"), Tool::XLine},
        {QStringLiteral("RAY"), Tool::Ray}, {QStringLiteral("SEMIRRETA"), Tool::Ray},
        {QStringLiteral("ELLIPSE"), Tool::Ellipse}, {QStringLiteral("EL"), Tool::Ellipse}, {QStringLiteral("ELIPSE"), Tool::Ellipse},
        {QStringLiteral("LIST"), Tool::List}, {QStringLiteral("LI"), Tool::List}, {QStringLiteral("LS"), Tool::List}, {QStringLiteral("LISTAR"), Tool::List},
        {QStringLiteral("MATCHPROP"), Tool::MatchProp},
        {QStringLiteral("DIMLINEAR"), Tool::Dim}, {QStringLiteral("DLI"), Tool::Dim}, {QStringLiteral("COTALINEAR"), Tool::Dim},
        {QStringLiteral("DIMALIGNED"), Tool::Dim}, {QStringLiteral("DAL"), Tool::Dim}, {QStringLiteral("COTAALINHADA"), Tool::Dim},
        {QStringLiteral("DIMANGULAR"), Tool::Dim}, {QStringLiteral("DAN"), Tool::Dim}, {QStringLiteral("COTAANGULAR"), Tool::Dim},
        {QStringLiteral("DIMARC"), Tool::Dim}, {QStringLiteral("DAR"), Tool::Dim}, {QStringLiteral("COTAARCO"), Tool::Dim},
        {QStringLiteral("DIMJOGGED"), Tool::Dim}, {QStringLiteral("DJO"), Tool::Dim}, {QStringLiteral("JOG"), Tool::Dim}, {QStringLiteral("COTAQUEBRADA"), Tool::Dim},
        {QStringLiteral("DIMRADIUS"), Tool::Dim}, {QStringLiteral("DRA"), Tool::Dim}, {QStringLiteral("COTARAIO"), Tool::Dim},
        {QStringLiteral("DIMDIAMETER"), Tool::Dim}, {QStringLiteral("DDI"), Tool::Dim}, {QStringLiteral("COTADIAMETRO"), Tool::Dim},
        {QStringLiteral("DIMORDINATE"), Tool::Dim}, {QStringLiteral("DOR"), Tool::Dim}, {QStringLiteral("COTAORDENADA"), Tool::Dim},
        {QStringLiteral("DIMCONTINUE"), Tool::Dim}, {QStringLiteral("DCO"), Tool::Dim}, {QStringLiteral("COTACONTINUA"), Tool::Dim},
        {QStringLiteral("DIMBASELINE"), Tool::Dim}, {QStringLiteral("DBA"), Tool::Dim}, {QStringLiteral("COTABASE"), Tool::Dim},
        {QStringLiteral("DIM"), Tool::Dim}, {QStringLiteral("COTA"), Tool::Dim},
        {QStringLiteral("MLEADER"), Tool::MLeader}, {QStringLiteral("MLD"), Tool::MLeader}, {QStringLiteral("CHAMADA"), Tool::MLeader},
        {QStringLiteral("MLEADEREDIT"), Tool::MLeaderEdit}, {QStringLiteral("MLE"), Tool::MLeaderEdit},
        {QStringLiteral("AIMLEADEREDITADD"), Tool::MLeaderEdit}, {QStringLiteral("AIMLEADEREDITREMOVE"), Tool::MLeaderEdit},
        {QStringLiteral("-TABLE"), Tool::Table}, {QStringLiteral("-TB"), Tool::Table}, {QStringLiteral("-TABELA"), Tool::Table},
        {QStringLiteral("TABLEDIT"), Tool::TableCell}, {QStringLiteral("TABLEROWABOVE"), Tool::TableCell},
        {QStringLiteral("TABLEROWBELOW"), Tool::TableCell}, {QStringLiteral("TABLECOLLEFT"), Tool::TableCell},
        {QStringLiteral("TABLECOLRIGHT"), Tool::TableCell}, {QStringLiteral("TABLEROWDELETE"), Tool::TableCell},
        {QStringLiteral("TABLECOLDELETE"), Tool::TableCell}, {QStringLiteral("TABLEMERGE"), Tool::TableCell},
        {QStringLiteral("TABLEUNMERGE"), Tool::TableCell},
        {QStringLiteral("GEOMCONSTRAINT"), Tool::Constraint}, {QStringLiteral("GCON"), Tool::Constraint},
        {QStringLiteral("RESTRICAO"), Tool::Constraint}, {QStringLiteral("DIMCONSTRAINT"), Tool::Constraint},
        {QStringLiteral("DCON"), Tool::Constraint},
        {QStringLiteral("GCHORIZONTAL"), Tool::Constraint}, {QStringLiteral("GCVERTICAL"), Tool::Constraint},
        {QStringLiteral("GCPARALLEL"), Tool::Constraint}, {QStringLiteral("GCPERPENDICULAR"), Tool::Constraint},
        {QStringLiteral("GCCOLLINEAR"), Tool::Constraint}, {QStringLiteral("GCTANGENT"), Tool::Constraint},
        {QStringLiteral("GCEQUAL"), Tool::Constraint}, {QStringLiteral("GCCONCENTRIC"), Tool::Constraint},
        {QStringLiteral("GCCOINCIDENT"), Tool::Constraint}, {QStringLiteral("GCSYMMETRIC"), Tool::Constraint},
        {QStringLiteral("GCFIX"), Tool::Constraint},
        {QStringLiteral("DCLINEAR"), Tool::Constraint}, {QStringLiteral("DCHORIZONTAL"), Tool::Constraint},
        {QStringLiteral("DCVERTICAL"), Tool::Constraint}, {QStringLiteral("DCALIGNED"), Tool::Constraint},
        {QStringLiteral("DCANGULAR"), Tool::Constraint}, {QStringLiteral("DCRADIUS"), Tool::Constraint},
        {QStringLiteral("DCDIAMETER"), Tool::Constraint},
        {QStringLiteral("DELCONSTRAINT"), Tool::DelConstraint}, {QStringLiteral("APAGARRESTRICAO"), Tool::DelConstraint},
        {QStringLiteral("AUTOCONSTRAIN"), Tool::AutoConstrain}, {QStringLiteral("AUTORESTRICAO"), Tool::AutoConstrain},
        {QStringLiteral("CONSTRAINTBAR"), Tool::ConstraintBar}, {QStringLiteral("CBAR"), Tool::ConstraintBar},
        {QStringLiteral("MLEADERALIGN"), Tool::MLeaderAlign}, {QStringLiteral("MLA"), Tool::MLeaderAlign}, {QStringLiteral("MLEADERCOLLECT"), Tool::MLeaderCollect}, {QStringLiteral("MLC"), Tool::MLeaderCollect}, {QStringLiteral("MA"), Tool::MatchProp}, {QStringLiteral("PAINTER"), Tool::MatchProp},
    };
    const auto it = names.find(name.toUpper());
    return it == names.end() ? Tool::None : it->second;
}

bool ToolManager::isCommandName(const QString& name)
{
    static const QStringList others = {
        QStringLiteral("ZOOM"), QStringLiteral("Z"), QStringLiteral("IR"), QStringLiteral("AJUDA"),
        QStringLiteral("GRADE"), QStringLiteral("GRID"), QStringLiteral("SNAP"), QStringLiteral("ORTO"),
        QStringLiteral("ORTHO"), QStringLiteral("OSNAP"), QStringLiteral("DESFAZER"), QStringLiteral("U"),
        QStringLiteral("UNDO"), QStringLiteral("REFAZER"), QStringLiteral("REDO"), QStringLiteral("SAIR"),
        QStringLiteral("SCRIPT"), QStringLiteral("LA"), QStringLiteral("LAYER"), QStringLiteral("CAMADA"),
        QStringLiteral("PR"), QStringLiteral("PROPERTIES"), QStringLiteral("PROPRIEDADES"), QStringLiteral("CH"),
        QStringLiteral("LTSCALE"), QStringLiteral("LTS"), QStringLiteral("COMPASS"), QStringLiteral("BUSSOLA"), QStringLiteral("ROSA"), QStringLiteral("VIEWTWIST"), QStringLiteral("GIRARVISTA"), QStringLiteral("PURGE"), QStringLiteral("PU"),
        QStringLiteral("GOTO"), QStringLiteral("HELP"), QStringLiteral("EXIT"), QStringLiteral("QUIT"),
        QStringLiteral("PARAMETERS"), QStringLiteral("PAR"), QStringLiteral("PARAMETROS"), QStringLiteral("DCDISPLAY"),
        QStringLiteral("-LAYER"), QStringLiteral("SELECTALL"), QStringLiteral("HATCHTOBACK"), QStringLiteral("HACHURASTRAS"), QStringLiteral("HATCHEDIT"), QStringLiteral("ED"), QStringLiteral("DDEDIT"), QStringLiteral("TEXTEDIT"), QStringLiteral("IMAGEATTACH"), QStringLiteral("MAPIMPORT"), QStringLiteral("MAPEXPORT"), QStringLiteral("MAPIINSERT"), QStringLiteral("IAT"), QStringLiteral("IMAGE"), QStringLiteral("IM"), QStringLiteral("INSERIRIMAGEM"), QStringLiteral("ATTACH"), QStringLiteral("XATTACH"), QStringLiteral("MLEADERSTYLE"), QStringLiteral("TABLE"), QStringLiteral("TB"), QStringLiteral("TABELA"), QStringLiteral("TABLESTYLE"), QStringLiteral("TS"), QStringLiteral("ESTILOTABELA"), QStringLiteral("TABLEEXPORT"), QStringLiteral("MLS"), QStringLiteral("ESTILOCHAMADA"), QStringLiteral("DIMSTYLE"), QStringLiteral("D"), QStringLiteral("DDIM"), QStringLiteral("DST"), QStringLiteral("ESTILOCOTA"), QStringLiteral("UNITS"), QStringLiteral("UN"), QStringLiteral("DDUNITS"), QStringLiteral("UNIDADES"), QStringLiteral("GEOGRAPHICLOCATION"), QStringLiteral("GEO"), QStringLiteral("GEOLOCALIZACAO"), QStringLiteral("GEOMAP"), QStringLiteral("MAPA"), QStringLiteral("COORDSYS"), QStringLiteral("SISCOORD"), QStringLiteral("SISTEMACOORD"), QStringLiteral("CONVCOORD"), QStringLiteral("CONVERTCOORD"), QStringLiteral("CONVERTERCOORD"), QStringLiteral("ADCENTER"), QStringLiteral("ADC"), QStringLiteral("DC"), QStringLiteral("DCENTER"), QStringLiteral("CENTRODEPROJETO"), QStringLiteral("ADCCLOSE"), QStringLiteral("BLOCKSPALETTE"), QStringLiteral("NORTHARROWLINK"), QStringLiteral("NORTHLINK"), QStringLiteral("LIGARNORTE"), QStringLiteral("NORTHARROWUNLINK"), QStringLiteral("NORTHUNLINK"), QStringLiteral("DESLIGARNORTE"), QStringLiteral("AUDIT"), QStringLiteral("AUDITAR"), QStringLiteral("VERIFICAR"), QStringLiteral("RENAME"), QStringLiteral("REN"), QStringLiteral("RENOMEAR"), QStringLiteral("-RENAME"), QStringLiteral("-REN"), QStringLiteral("PALETABLOCOS"), QStringLiteral("BLOCKSPALETTECLOSE"), QStringLiteral("XA"), QStringLiteral("ANEXARXREF"), QStringLiteral("XREF"), QStringLiteral("XR"), QStringLiteral("ER"), QStringLiteral("EXTERNALREFERENCES"), QStringLiteral("REFEXTERNA"), QStringLiteral("-XREF"), QStringLiteral("-XR"), QStringLiteral("STYLE"), QStringLiteral("ST"), QStringLiteral("ESTILOTEXTO"), QStringLiteral("BATTMAN"), QStringLiteral("GERATRIB"), QStringLiteral("WBLOCK"), QStringLiteral("W"), QStringLiteral("GRAVARBLOCO"), QStringLiteral("OS"), QStringLiteral("DDOSNAP"), QStringLiteral("-OSNAP"),
        QStringLiteral("NEW"), QStringLiteral("QNEW"), QStringLiteral("NOVO"), QStringLiteral("OPEN"), QStringLiteral("ABRIR"),
        QStringLiteral("SAVE"), QStringLiteral("QSAVE"), QStringLiteral("SALVAR"), QStringLiteral("SAVEAS"), QStringLiteral("SALVARCOMO"), QStringLiteral("AI_SELALL"),
        QStringLiteral("PLOT"), QStringLiteral("PRINT"), QStringLiteral("IMPRIMIR"), QStringLiteral("PLOTAR"), QStringLiteral("PUBLISH"), QStringLiteral("PUBLICAR"), QStringLiteral("EXPORTPDF"), QStringLiteral("-PLOT"), QStringLiteral("-PUBLISH"), QStringLiteral("LWT"), QStringLiteral("LWDISPLAY"), QStringLiteral("SELECTIONCYCLING"), QStringLiteral("START"), QStringLiteral("INICIO"), QStringLiteral("CLOSE"), QStringLiteral("FECHAR"), QStringLiteral("CICLO"), QStringLiteral("VPLOCK"), QStringLiteral("TRAVARVP"), QStringLiteral("CAL"), QStringLiteral("COPYCLIP"), QStringLiteral("3DORBIT"), QStringLiteral("3DO"), QStringLiteral("PLAN"), QStringLiteral("-VIEW"), QStringLiteral("VPORTS"), QStringLiteral("VIEWPORTS"), QStringLiteral("LAYERSTATE"), QStringLiteral("LAS"), QStringLiteral("ESTADOLAYER"), QStringLiteral("LAYLOCKFADECTL"), QStringLiteral("LAYISO"), QStringLiteral("LAYUNISO"), QStringLiteral("LAYOFF"), QStringLiteral("LAYFRZ"), QStringLiteral("LAYLCK"), QStringLiteral("LAYULK"), QStringLiteral("LAYON"), QStringLiteral("LAYTHW"), QStringLiteral("REGEN"), QStringLiteral("RE"), QStringLiteral("REGENALL"), QStringLiteral("REA"), QStringLiteral("REGERAR"), QStringLiteral("REGERARTUDO"), QStringLiteral("LAYMCH"), QStringLiteral("LAYCUR"), QStringLiteral("COPYTOLAYER"), QStringLiteral("LAYDEL"), QStringLiteral("LAYWALK"), QStringLiteral("LAYERP"), QStringLiteral("XDWGFADECTL"), QStringLiteral("XCLIPFRAME"), QStringLiteral("REFEDIT"), QStringLiteral("EDITARREF"), QStringLiteral("REFCLOSE"), QStringLiteral("REFSET"), QStringLiteral("FRAME"), QStringLiteral("IMAGEFRAME"), QStringLiteral("MOLDURA"), QStringLiteral("ADJUST"), QStringLiteral("IMAGEADJUST"), QStringLiteral("IAD"), QStringLiteral("AJUSTAR"), QStringLiteral("CETRANSPARENCY"), QStringLiteral("CUTCLIP"), QStringLiteral("COPYBASE"), QStringLiteral("PASTECLIP"), QStringLiteral("PASTEORIG"), QStringLiteral("PASTEBLOCK"), QStringLiteral("PASTESPEC"), QStringLiteral("PA"), QStringLiteral("NORTHARROW"), QStringLiteral("NORTE"), QStringLiteral("SCALEBAR"), QStringLiteral("BARRAESCALA"), QStringLiteral("LEGEND"), QStringLiteral("LEGENDA"), QStringLiteral("VPCLIP"), QStringLiteral("RECORTARVP"), QStringLiteral("COLOR"), QStringLiteral("COL"), QStringLiteral("COLOUR"), QStringLiteral("-COLOR"), QStringLiteral("COR"), QStringLiteral("COLARESPECIAL"), QStringLiteral("SELECTSIMILAR"), QStringLiteral("QSELECT"), QStringLiteral("COUNT"), QStringLiteral("ISOLATEOBJECTS"), QStringLiteral("HIDEOBJECTS"), QStringLiteral("UNISOLATEOBJECTS"), QStringLiteral("UNHIDEOBJECTS"), QStringLiteral("BEDIT"), QStringLiteral("BE"), QStringLiteral("EDITARBLOCO"), QStringLiteral("BSAVE"), QStringLiteral("BSALVAR"), QStringLiteral("BSAVEAS"), QStringLiteral("BCLOSE"), QStringLiteral("BFECHAR"), QStringLiteral("BVSTATE"), QStringLiteral("QUICKCALC"), QStringLiteral("QC"), QStringLiteral("CALCULADORA"),
        QStringLiteral("MODEL"), QStringLiteral("MODELO"), QStringLiteral("MSPACE"), QStringLiteral("MS"), QStringLiteral("PSPACE"),
        QStringLiteral("PS"), QStringLiteral("PAGESETUP"), QStringLiteral("CONFIGPAGINA"), QStringLiteral("VPSCALE"), QStringLiteral("ZOOMFACTOR"), QStringLiteral("FATORZOOM"),
        QStringLiteral("ESCALAVP"), QStringLiteral("LAYOUT"), QStringLiteral("LO"), QStringLiteral("-LAYOUT"),
    };
    return toolFromName(name) != Tool::None || others.contains(name.toUpper());
}

bool ToolManager::needsSelection(Tool tool)
{
    return tool == Tool::Move || tool == Tool::Copy || tool == Tool::Rotate || tool == Tool::Erase
           || tool == Tool::Mirror || tool == Tool::Scale || tool == Tool::Explode || tool == Tool::Array
           || tool == Tool::BAction || tool == Tool::BVisHide || tool == Tool::BVisShow || tool == Tool::List
           || tool == Tool::Join || tool == Tool::Reverse || tool == Tool::Overkill || tool == Tool::Buffer || tool == Tool::DrawOrder
           || tool == Tool::SetByLayer || tool == Tool::Region || tool == Tool::MLeaderAlign || tool == Tool::MLeaderCollect || tool == Tool::SelectThen
           || tool == Tool::DelConstraint || tool == Tool::AutoConstrain || tool == Tool::ConstraintBar || tool == Tool::XClip || tool == Tool::Align || tool == Tool::ArrayPath;
}

bool ToolManager::expectsText() const
{
    switch (m_tool) {
    case Tool::Text: return m_step == 3;
    case Tool::Block: return m_step <= 1;
    case Tool::Insert: return m_step != 1 && m_step != 4;
    case Tool::AttDef: return m_step <= 2;
    case Tool::Hatch: return m_step >= 1;
    case Tool::Dim: return m_step == 100;
    case Tool::MLeader: return mlExpectsText();
    case Tool::Table: return tbExpectsText();
    case Tool::Constraint: return gcExpectsText();
    default: return false;
    }
}

bool ToolManager::spaceIsText() const
{
    if (m_selecting)
        return false;
    switch (m_tool) {
    case Tool::Text: return m_step == 3;
    case Tool::AttDef: return m_step == 1 || m_step == 2;
    case Tool::Insert: return m_step >= 5;
    case Tool::Dim: return m_step == 100;
    case Tool::MLeader: return m_step == 300;
    default: return false;
    }
}

void ToolManager::startPickWindow(std::function<void(const WorldPoint&, const WorldPoint&)> done)
{
    begin(Tool::PickWindow);
    m_windowDone = std::move(done);
}

void ToolManager::startSelectObjects(std::function<void()> done)
{
    begin(Tool::SelectThen);
    m_selectDone = std::move(done);
}

void ToolManager::startPickObject(const QString& promptText, std::function<void(quint64)> onPick,
                                  std::function<bool(const QString&)> onText, std::function<void()> onEnter)
{
    if (isActive())
        cancel();
    m_pickOnePrompt = promptText;
    m_pickOneDone = std::move(onPick);
    m_pickOneText = std::move(onText);
    m_pickOneEnter = std::move(onEnter);
    begin(Tool::PickOne);
}

void ToolManager::startPickPoints(const QStringList& prompts, std::function<void(const std::vector<WorldPoint>&)> done)
{
    m_pickPrompts = prompts;
    m_pointsDone = std::move(done);
    begin(Tool::PickPoints);
}

bool ToolManager::start(const QString& name)
{
    const Tool tool = toolFromName(name);
    if (tool == Tool::None)
        return false;
    // -TEXT: texto todo pela linha de comando (scripts); os outros usam a caixa de texto.
    m_textByCommandLine = name.compare(QLatin1String("-TEXT"), Qt::CaseInsensitive) == 0;
    const QString upperName = name.toUpper();
    if (upperName == QLatin1String("ARRAYRECT"))
        m_arrayPolar = false;
    const bool gradientCmd = upperName == QLatin1String("GRADIENT") || upperName == QLatin1String("GD")
                             || upperName == QLatin1String("GRADIENTE");
    if (gradientCmd && !m_hatchPattern.startsWith(QLatin1String("GR_")))
        m_hatchPattern = QStringLiteral("GR_LINEAR");
    else if (tool == Tool::Hatch && !gradientCmd && m_hatchPattern.startsWith(QLatin1String("GR_")))
        m_hatchPattern = QStringLiteral("ANSI31");
    if (tool == Tool::BParameter) {
        static const std::map<QString, BlockParameter::Kind> kinds = {
            {QStringLiteral("BPARAMPOINT"), BlockParameter::Kind::Point}, {QStringLiteral("BPARAMLINEAR"), BlockParameter::Kind::Linear},
            {QStringLiteral("BPARAMPOLAR"), BlockParameter::Kind::Polar}, {QStringLiteral("BPARAMXY"), BlockParameter::Kind::XY},
            {QStringLiteral("BPARAMROTATION"), BlockParameter::Kind::Rotation}, {QStringLiteral("BPARAMFLIP"), BlockParameter::Kind::Flip},
            {QStringLiteral("BPARAMVISIBILITY"), BlockParameter::Kind::Visibility}};
        const auto k = kinds.find(upperName);
        m_paramKindSet = k != kinds.end();
        if (m_paramKindSet)
            m_paramKind = k->second;
    }
    if (tool == Tool::BAction) {
        static const std::map<QString, BlockAction::Kind> kinds = {
            {QStringLiteral("BACTIONMOVE"), BlockAction::Kind::Move}, {QStringLiteral("BACTIONSTRETCH"), BlockAction::Kind::Stretch},
            {QStringLiteral("BACTIONSCALE"), BlockAction::Kind::Scale}, {QStringLiteral("BACTIONROTATE"), BlockAction::Kind::Rotate},
            {QStringLiteral("BACTIONFLIP"), BlockAction::Kind::Flip}, {QStringLiteral("BACTIONARRAY"), BlockAction::Kind::Array}};
        const auto k = kinds.find(upperName);
        m_actionKindSet = k != kinds.end();
        if (m_actionKindSet)
            m_actionKind = k->second;
    }
    if (tool == Tool::Dim)
        m_dimCmd = dimCmdFromName(upperName);
    if (tool == Tool::TableCell)
        m_tbOpName = upperName;
    if (tool == Tool::Constraint)
        m_gcCmdName = upperName;
    if (tool == Tool::MeasureGeom)
        m_msCmd = upperName;
    if (tool == Tool::Solid)
        m_soCmd = upperName;
    if (tool == Tool::MLeaderEdit)
        m_mlRemove = upperName == QLatin1String("AIMLEADEREDITREMOVE") ? 1 : 0;
    begin(tool);
    if (tool == Tool::BAction && m_actionKindSet && m_tool == Tool::BAction)
        m_step = 1;
    // ARRAYRECT / ARRAYPOLAR já escolhem o tipo.
    if (tool == Tool::Array && (upperName == QLatin1String("ARRAYRECT") || upperName == QLatin1String("ARRAYPOLAR"))) {
        m_arrayPolar = upperName == QLatin1String("ARRAYPOLAR");
        m_step = m_arrayPolar ? 11 : 1;
        if (!m_selecting)
            prompt();
    }
    return true;
}

// ---------------------------------------------------------------- ciclo do comando

void ToolManager::begin(Tool tool)
{
    finish();
    m_doc->endUndoGroup();
    m_tool = tool;
    m_step = 0;
    m_points.clear();
    m_doc->beginUndoGroup();
    xformBegin();
    m_mergeFrom.clear();
    m_mergeTo.clear();
    if (tool == Tool::Helix)
        emit message(tr("Number of turns = %1     Twist=%2")
                         .arg(QLocale().toString(m_helixTurns, 'f', 4), m_helixCCW ? QStringLiteral("CCW") : QStringLiteral("CW")));

    if (needsSelection(tool) && m_doc->selection().empty()) {
        m_selecting = true;
        emit message(tr("Select objects (click or window) and press Enter:"));
        return;
    }
    if (tool == Tool::Erase) {
        eraseSelection();
        return;
    }
    if (tool == Tool::AttEdit && m_doc->selection().size() == 1) {
        const quint64 id = *m_doc->selection().begin();
        const EntityPtr e = m_doc->entity(id);
        if (e && e->type() == EntityType::BlockReference) {
            finish();
            emit attributeEditRequested(id);
            return;
        }
    }
    if (tool == Tool::List) {
        finish();
        emit listRequested();
        return;
    }
    if (tool == Tool::BVisHide || tool == Tool::BVisShow) {
        applyVisibility(tool == Tool::BVisHide);
        return;
    }
    if (tool == Tool::Explode) {
        explodeSelection();
        return;
    }
    if (editAfterSelection() || xcAfterSelection() || alAfterSelection() || apAfterSelection())
        return;
    if (tool == Tool::Insert) {
        if (m_doc->blocks().empty()) {
            emit message(tr("No blocks defined yet. Use BLOCK to create one."));
            finish();
            return;
        }
        m_insertBlock.reset();
        m_insertScaleX = m_insertScaleY = 1.0;
        m_insertRotation = 0.0;
        m_insertAskScale = m_insertAskRotation = true;
        m_insertExplode = m_insertRepeat = false;
        m_insertValues.clear();
    }
    if (tool == Tool::MatchProp) {
        // Um objeto já selecionado é a origem (como no CAD); depois escolhe os destinos.
        const EntityPtr source = m_doc->selection().size() == 1 ? m_doc->entity(*m_doc->selection().begin()) : nullptr;
        m_doc->clearSelection();
        if (source) {
            m_matchProps = source->props;
            emit message(tr("Source: %1 (layer %2, color %3, linetype %4).")
                             .arg(source->typeName(), source->props.layer, source->props.color.displayName(), source->props.linetype));
            m_selecting = true;
            prompt();
            return;
        }
    }
    if (tool == Tool::Poly3D) {
        m_points.clear();
        m_p3z.clear();
        m_p3NextZ.reset();
    }
    if (tool == Tool::Hatch) {
        m_hatchLoops.clear();
        m_hatchBoundaryIds.clear();
        m_hatchSeeds.clear();
        m_hatchBySelection = false;
    }
    modifyBegin();
    drawBegin();
    if (tool == Tool::MeasureGeom)
        msBegin(m_msCmd);
    if (tool == Tool::Dim)
        dimBegin();
    if (tool == Tool::MLeader || tool == Tool::MLeaderEdit || tool == Tool::MLeaderAlign || tool == Tool::MLeaderCollect)
        mlBegin(QString());
    if (tool == Tool::Table || tool == Tool::TableCell)
        tbBegin(tool == Tool::TableCell ? m_tbOpName : QString());
    if (tool == Tool::Constraint || tool == Tool::DelConstraint || tool == Tool::AutoConstrain || tool == Tool::ConstraintBar) {
        gcBegin(m_gcCmdName);
        if (!isActive())
            return;
        prompt();
        emit previewChanged();
        return;
    }
    if (tool == Tool::Solid && soBegin())
        return;
    if (pickfirstBegin())
        return;
    if (tool == Tool::ImageAttach)
        return; // startImageAttach pergunta depois de ler a imagem
    prompt();
}

void ToolManager::finish()
{
    m_plineWidthAsk = false;
    if (m_tool == Tool::MLeader && m_step == 300 && m_mlEditorClose) {
        m_step = 0;
        m_mlEditorClose();
    }
    m_doc->endUndoGroup();
    m_tool = Tool::None;
    m_selecting = false;
    m_step = 0;
    m_points.clear();
    emit previewChanged();
}

void ToolManager::cancel()
{
    if (!isActive())
        return;
    emit message(tr("*Cancel*"));
    if ((m_tool == Tool::Fillet || m_tool == Tool::Chamfer) && m_firstId)
        m_doc->clearSelection(); // tira o destaque do primeiro objeto
    finish();
}

void ToolManager::prompt()
{
    QString text;
    if (m_tool == Tool::PickOne) {
        emit message(m_pickOnePrompt);
        return;
    }
    if (xformPrompt(text) || editPrompt(text) || dimPrompt(text) || mlPrompt(text) || tbPrompt(text) || gcPrompt(text) || msPrompt(text) || xcPrompt(text) || alPrompt(text) || apPrompt(text) || p3Prompt(text) || soPrompt(text) || cvPrompt(text) || drawPrompt(text)) {
        emit message(text);
        return;
    }
    switch (m_tool) {
    case Tool::Point:
        text = tr("Specify point or type E,N (Enter = finish):");
        break;
    case Tool::Line:
        text = m_step == 0 ? tr("Specify first point:")
                           : tr("Specify next point or [Close] (Enter = finish):");
        break;
    case Tool::Polyline:
        if (m_plineWidthAsk)
            text = tr("Specify width <%1>:").arg(QLocale().toString(m_plineWidth, 'f', 4));
        else
            text = m_step == 0 ? tr("Specify start point or [Width]:")
                               : tr("Specify next point or [Close/Width/Undo] (Enter = finish):");
        break;
    case Tool::Circle:
        text = m_step == 0 ? tr("Specify center point for circle:") : tr("Specify radius (number or click a point):");
        break;
    case Tool::Arc:
        text = m_step == 0   ? tr("Specify start point of arc:")
               : m_step == 1 ? tr("Specify second point of arc (it passes through it):")
                             : tr("Specify end point of arc:");
        break;
    case Tool::Text:
        if (m_step == 0)
            text = tr("Specify start point of text:");
        else if (m_step == 1)
            text = tr("Specify height <%1> (number, click or Enter):").arg(formatNumber(m_textHeight, 2));
        else if (m_step == 2)
            text = tr("Specify rotation angle in degrees <%1> (number, click or Enter):")
                       .arg(formatNumber(toDegrees(m_textAngle), 2));
        else
            text = tr("Enter text:");
        break;
    case Tool::Rectangle:
        text = m_step == 0 ? tr("Specify first corner point:") : tr("Specify other corner point (or @width,height):");
        break;
    case Tool::Polygon:
        if (m_step == 0)
            text = tr("Enter number of sides <%1>:").arg(m_polygonSides);
        else if (m_step == 1)
            text = tr("Specify center of polygon:");
        else if (m_step == 2)
            text = tr("Enter an option [Inscribed in circle/Circumscribed about circle] <%1>:")
                       .arg(m_polygonInscribed ? QStringLiteral("I") : QStringLiteral("C"));
        else
            text = tr("Specify radius of circle (number or click a point):");
        break;
    case Tool::Move:
        text = m_step == 0 ? tr("Specify base point:") : tr("Specify second point:");
        break;
    case Tool::Copy:
        text = m_step == 0 ? tr("Specify base point:") : tr("Specify second point (Enter = finish):");
        break;
    case Tool::Rotate:
        text = m_step == 0 ? tr("Specify base point (center of rotation):")
                           : tr("Specify rotation angle in degrees, counterclockwise (or click a point):");
        break;
    case Tool::Mirror:
        if (m_step == 0)
            text = tr("Specify first point of mirror line:");
        else if (m_step == 1)
            text = tr("Specify second point of mirror line:");
        else
            text = tr("Erase source objects? [Yes/No] <No>:");
        break;
    case Tool::Scale:
        text = m_step == 0 ? tr("Specify base point:") : tr("Specify scale factor (e.g. 2 or 0.5):");
        break;
    case Tool::Distance:
        text = m_step == 0 ? tr("Specify first point (DIST):") : tr("Specify second point (DIST):");
        break;
    case Tool::Pan:
        text = tr("Drag with the left button to pan. Esc or Enter to exit.");
        break;
    case Tool::Block:
        if (m_step == 0)
            text = tr("Enter block name:");
        else if (m_step == 1)
            text = tr("Block \"%1\" already exists. Redefine it? [Yes/No] <N>:").arg(m_blockName);
        else
            text = tr("Specify insertion base point:");
        break;
    case Tool::Insert:
        if (m_step == 0)
            text = tr("Enter block name or [?]:");
        else if (m_step == 1)
            text = tr("Specify insertion point:");
        else if (m_step == 2)
            text = tr("Enter X scale factor <%1>:").arg(formatNumber(m_insertScaleX, 4));
        else if (m_step == 3)
            text = tr("Enter Y scale factor <use X scale factor>:");
        else if (m_step == 4)
            text = tr("Specify rotation angle in degrees <%1> (number, click or Enter):")
                       .arg(formatNumber(toDegrees(m_insertRotation), 2));
        else {
            const AttributeDefinition* a = m_insertAttributes[size_t(m_step - 5)];
            text = tr("%1 <%2>:").arg(a->prompt.isEmpty() ? a->tag : a->prompt, a->defaultValue);
        }
        break;
    case Tool::AttDef:
        if (m_step == 0)
            text = tr("Enter attribute tag name (no spaces):");
        else if (m_step == 1)
            text = tr("Enter attribute prompt <%1>:").arg(m_attTag);
        else if (m_step == 2)
            text = tr("Enter default attribute value (Enter = none):");
        else if (m_step == 3)
            text = tr("Specify start point of text:");
        else if (m_step == 4)
            text = tr("Specify height <%1> (number, click or Enter):").arg(formatNumber(m_textHeight, 2));
        else
            text = tr("Specify rotation angle in degrees <%1> (number, click or Enter):")
                       .arg(formatNumber(toDegrees(m_textAngle), 2));
        break;
    case Tool::MatchProp:
        text = m_selecting ? tr("Select destination object(s) (Enter = finish):") : tr("Select source object:");
        break;
    case Tool::Hatch:
        if (m_selecting)
            text = tr("Select closed objects (polylines, circles) and press Enter:");
        else if (m_step == 0)
            text = tr("Pick internal point or [Select objects/Pattern/sCale/Angle] <%1, scale %2, angle %3> (Enter = finish):")
                       .arg(m_hatchPattern, formatNumber(m_hatchScale, 4), formatNumber(toDegrees(m_hatchAngle), 2));
        else if (m_step == 1) {
            QStringList names;
            for (const HatchPattern& p : hatchPatterns())
                names << p.name;
            text = tr("Enter a pattern name (%1) <%2>:").arg(names.join(QStringLiteral(", ")), m_hatchPattern);
        } else if (m_step == 2)
            text = tr("Specify a scale for the pattern <%1>:").arg(formatNumber(m_hatchScale, 4));
        else
            text = tr("Specify an angle for the pattern in degrees <%1>:").arg(formatNumber(toDegrees(m_hatchAngle), 2));
        break;
    case Tool::Explode:
        return;
    default:
        if (!modifyPrompt(text))
            return;
        break;
    }
    emit message(text);
}

std::optional<WorldPoint> ToolManager::referencePoint() const
{
    if (!wantsPoint() || m_points.empty())
        return std::nullopt;
    switch (m_tool) {
    case Tool::Line:
    case Tool::Polyline:
    case Tool::Poly3D:
    case Tool::Arc:
    case Tool::Distance:
    case Tool::Stretch:
        return m_points.back();
    default:
        return m_points.front();
    }
}

std::optional<WorldPoint> ToolManager::orthoReference() const
{
    if (m_tool == Tool::Rectangle)
        return std::nullopt;
    return referencePoint();
}

// ---------------------------------------------------------------- pontos

void ToolManager::pointPicked(const WorldPoint& p)
{
    if (!wantsPoint())
        return;
    if (m_tool == Tool::PickOne) {
        const quint64 id = pickAt(p);
        if (!id) {
            emit message(tr("No object found there."));
            return;
        }
        auto done = std::move(m_pickOneDone);
        finish();
        if (done)
            done(id);
        return;
    }
    if (xformPoint(p) || editPoint(p) || dimPoint(p) || mlPoint(p) || tbPoint(p) || gcPoint(p) || msPoint(p) || xcPoint(p) || alPoint(p) || apPoint(p) || p3Point(p) || soPoint(p) || cvPoint(p) || modifyPointPicked(p) || drawPointPicked(p)) {
        emit previewChanged();
        return;
    }

    switch (m_tool) {
    case Tool::Point:
        m_doc->addNewEntities({std::make_shared<PointEntity>(p)}, tr("Point"));
        break;

    case Tool::Line:
        if (m_step > 0 && distance(m_points.back(), p) > 0.0)
            m_doc->addNewEntities({std::make_shared<LineEntity>(m_points.back(), p)}, tr("Line"));
        m_points.push_back(p);
        m_step = 1;
        break;

    case Tool::Polyline:
        if (m_points.empty() || distance(m_points.back(), p) > 0.0)
            m_points.push_back(p);
        m_step = 1;
        break;

    case Tool::Circle:
        if (m_step == 0) {
            m_points = {p};
            m_step = 1;
        } else if (distance(m_points.front(), p) > 0.0) {
            m_doc->addNewEntities({std::make_shared<CircleEntity>(m_points.front(), distance(m_points.front(), p))},
                               tr("Circle"));
            finish();
            return;
        }
        break;

    case Tool::Arc:
        m_points.push_back(p);
        if (m_points.size() == 3) {
            auto arc = ArcEntity::fromThreePoints(m_points[0], m_points[1], m_points[2]);
            if (!arc) {
                emit message(tr("The three points are aligned. Choose another end point."));
                m_points.pop_back();
                break;
            }
            m_doc->addNewEntities({arc}, tr("Arc"));
            finish();
            return;
        }
        m_step = int(m_points.size());
        break;

    case Tool::Text:
        if (m_step == 0 && m_textEditor && !m_textByCommandLine) {
            const auto editor = m_textEditor;
            finish();
            editor(p);
            return;
        }
        if (m_step == 0) {
            m_points = {p};
            m_step = 1;
        } else if (m_step == 1) {
            const double h = distance(m_points.front(), p);
            if (h > 0.0)
                m_textHeight = h;
            m_step = 2;
        } else if (m_step == 2) {
            m_textAngle = normalizeAngle(std::atan2(p.y - m_points.front().y, p.x - m_points.front().x));
            m_step = 3;
        }
        break;

    case Tool::Rectangle:
        if (m_step == 0) {
            m_points = {p};
            m_step = 1;
        } else if (p.x != m_points.front().x && p.y != m_points.front().y) {
            m_doc->addNewEntities({rectangle(m_points.front(), p)}, tr("Rectangle"));
            finish();
            return;
        } else {
            emit message(tr("The corners must differ in E and N (a rectangle cannot have zero width or height)."));
        }
        break;

    case Tool::Polygon:
        if (m_step == 1) {
            m_points = {p};
            m_step = 2;
        } else if (m_step == 3) {
            const double r = distance(m_points.front(), p);
            if (r > 0.0) {
                const double angle = std::atan2(p.y - m_points.front().y, p.x - m_points.front().x);
                m_doc->addNewEntities({polygon(m_points.front(), r, angle)}, tr("Polygon"));
                finish();
                return;
            }
        }
        break;

    case Tool::Move:
    case Tool::Copy:
        if (m_step == 0) {
            m_points = {p};
            m_step = 1;
        } else {
            const std::vector<EntityPtr> moved =
                transformedSelection(p.x - m_points.front().x, p.y - m_points.front().y, 0.0);
            if (m_tool == Tool::Move) {
                replaceSelection(moved, tr("Move"));
                finish();
                return;
            }
            m_doc->addEntities(moved, tr("Copy"));
        }
        break;

    case Tool::Rotate:
        if (m_step == 0) {
            m_points = {p};
            m_step = 1;
        } else {
            applyRotation(std::atan2(p.y - m_points.front().y, p.x - m_points.front().x));
            return;
        }
        break;

    case Tool::Mirror:
        if (m_step == 0) {
            m_points = {p};
            m_step = 1;
        } else if (m_step == 1 && distance(m_points.front(), p) > 0.0) {
            m_points.push_back(p);
            m_step = 2;
        }
        break;

    case Tool::Scale:
        if (m_step == 0) {
            m_points = {p};
            m_step = 1;
        } else if (distance(m_points.front(), p) > 0.0) {
            applyScale(distance(m_points.front(), p));
            return;
        }
        break;

    case Tool::Distance:
        if (m_step == 0) {
            m_points = {p};
            m_step = 1;
        } else {
            reportDistance(m_points.front(), p);
            finish();
            return;
        }
        break;

    case Tool::Block:
        if (m_step == 2) {
            m_points = {p};
            if (m_doc->selection().empty()) {
                m_selecting = true;
                emit message(tr("Select objects (click or window) and press Enter:"));
                emit previewChanged();
                return;
            }
            createBlock();
            return;
        }
        break;

    case Tool::Insert:
        if (m_step == 1) {
            m_points = {p};
            m_step = m_insertAskScale ? 2 : 4;
            if (m_step == 4 && !m_insertAskRotation) {
                nextInsertStep();
                return;
            }
        } else if (m_step == 4) {
            if (distance(m_points.front(), p) > 0.0)
                m_insertRotation = normalizeAngle(std::atan2(p.y - m_points.front().y, p.x - m_points.front().x));
            nextInsertStep();
            return;
        }
        break;

    case Tool::AttDef:
        if (m_step == 3) {
            m_points = {p};
            m_step = 4;
        } else if (m_step == 4) {
            const double h = distance(m_points.front(), p);
            if (h > 0.0)
                m_textHeight = h;
            m_step = 5;
        } else if (m_step == 5) {
            m_textAngle = normalizeAngle(std::atan2(p.y - m_points.front().y, p.x - m_points.front().x));
            auto att = std::make_shared<AttributeDefinition>(m_attTag, m_attPrompt, m_attDefault, m_points.front(),
                                                             m_textHeight, m_textAngle);
            m_doc->addNewEntities({att}, tr("Attribute Definition"));
            finish();
            return;
        }
        break;

    case Tool::Hatch: {
        // Contorno formado pelas linhas visíveis do desenho (como no AutoCAD).
        std::vector<Segment> segs;
        const double ppm = std::max(m_viewScale, 1e-9) * 2.0;
        for (const auto& [id, e] : m_doc->entities()) {
            if (!m_doc->isVisible(*e))
                continue;
            const EntityType t = e->type();
            if (t == EntityType::Text || t == EntityType::Point || t == EntityType::AttributeDefinition
                || t == EntityType::Hatch)
                continue;
            e->hitSegments(segs, ppm);
        }
        auto loops = findBoundary(segs, p);
        if (loops.empty()) {
            emit message(tr("No closed boundary found around this point. Close the area or use Select objects."));
            break;
        }
        emit message(tr("Boundary found (%n island(s)).", nullptr, int(loops.size()) - 1));
        // Objetos do contorno: os que têm trechos em cima das bordas achadas.
        {
            Box box;
            for (const auto& loop : loops)
                for (const WorldPoint& q : loop)
                    box.add(q);
            const double tol = std::max(box.maxX - box.minX, box.maxY - box.minY) * 1e-6 + 1e-9;
            auto onLoop = [&](const WorldPoint& q) {
                for (const auto& loop : loops)
                    for (size_t i = 0; i < loop.size(); ++i) {
                        const WorldPoint& a = loop[i];
                        const WorldPoint& b = loop[(i + 1) % loop.size()];
                        const WorldPoint d = b - a;
                        const double len2 = d.x * d.x + d.y * d.y;
                        double t = len2 > 0 ? ((q.x - a.x) * d.x + (q.y - a.y) * d.y) / len2 : 0.0;
                        t = std::clamp(t, 0.0, 1.0);
                        if (distance(a + d * t, q) <= tol)
                            return true;
                    }
                return false;
            };
            for (const auto& [id, e] : m_doc->entities()) {
                if (!m_doc->isVisible(*e) || e->type() == EntityType::Hatch || e->type() == EntityType::Text
                    || e->type() == EntityType::Point || e->type() == EntityType::AttributeDefinition)
                    continue;
                if (!e->bounds(ppm).intersects(Box::fromCorners({box.minX - tol, box.minY - tol}, {box.maxX + tol, box.maxY + tol})))
                    continue;
                std::vector<Segment> es;
                e->hitSegments(es, ppm);
                for (const Segment& s : es)
                    if (onLoop((s.a + s.b) * 0.5)) {
                        if (std::find(m_hatchBoundaryIds.begin(), m_hatchBoundaryIds.end(), id) == m_hatchBoundaryIds.end())
                            m_hatchBoundaryIds.push_back(id);
                        break;
                    }
            }
            m_hatchSeeds.push_back(p);
        }
        for (auto& loop : loops)
            m_hatchLoops.push_back(std::move(loop));
        break;
    }

    case Tool::MatchProp: {
        const quint64 id = m_picker ? m_picker(p) : 0;
        const EntityPtr e = id ? m_doc->entity(id) : nullptr;
        if (!e) {
            emit message(tr("No object found there."));
            break;
        }
        m_matchProps = e->props;
        emit message(tr("Source: %1 (layer %2, color %3, linetype %4).")
                         .arg(e->typeName(), e->props.layer, e->props.color.displayName(), e->props.linetype));
        m_doc->clearSelection();
        m_selecting = true;
        break;
    }

    default:
        break;
    }

    prompt();
    emit previewChanged();
}

// ---------------------------------------------------------------- texto digitado

bool ToolManager::input(const QString& raw)
{
    const QString text = raw.trimmed();
    const QString upper = text.toUpper();

    // Passos em que qualquer texto vale (conteúdo do texto, nomes, valores).
    if (expectsText())
        return textInput(text);
    if (m_tool == Tool::CivilPick && !m_selecting)
        return cvInput(text);
    if (m_tool == Tool::PickOne && !m_selecting) {
        if (m_pickOneText) {
            auto fn = m_pickOneText; // pode iniciar outro pedido
            if (fn(text))
                return true;
        }
        // Um ponto digitado (X,Y) vale como clique ali.
        WorldPoint p;
        if (isActive() && m_tool == Tool::PickOne && parsePoint(text, std::nullopt, p)) {
            pointPicked(p);
            return true;
        }
        return false;
    }

    // PLINE: largura (Width), como no AutoCAD; vale para a polilinha inteira.
    if (m_tool == Tool::Polyline && m_plineWidthAsk) {
        bool ok = false;
        double v = QLocale().toDouble(text, &ok);
        if (!ok)
            v = QLocale::c().toDouble(QString(text).replace(QLatin1Char(','), QLatin1Char('.')), &ok);
        if (!ok || v < 0.0) {
            emit message(tr("Enter a width of zero or more."));
            prompt();
            return true;
        }
        m_plineWidth = v;
        m_plineWidthAsk = false;
        prompt();
        emit previewChanged();
        return true;
    }
    if (m_tool == Tool::Polyline && !m_selecting
        && (upper == QLatin1String("W") || upper == QLatin1String("WIDTH") || upper == QLatin1String("LA")
            || upper == QLatin1String("LARGURA") || upper == QLatin1String("H") || upper == QLatin1String("HALFWIDTH"))) {
        m_plineWidthAsk = true;
        prompt();
        return true;
    }

    if (!m_selecting && (xformInput(text, upper) || editInput(text, upper) || dimInput(text, upper) || mlInput(text, upper) || tbInput(text, upper) || gcInput(text, upper) || msInput(text, upper) || xcInput(text, upper) || alInput(text, upper) || apInput(text, upper) || p3Input(text, upper) || soInput(text, upper) || modifyInput(text, upper) || drawInput(text, upper))) {
        emit previewChanged();
        return true;
    }

    if (m_tool == Tool::Hatch && !m_selecting && m_step == 0) {
        if (upper == QLatin1String("S") || upper == QLatin1String("SELECT") || upper == QLatin1String("SELECIONAR")) {
            m_selecting = true;
            prompt();
            return true;
        }
        if (upper == QLatin1String("P") || upper == QLatin1String("PATTERN") || upper == QLatin1String("PADRAO")
            || upper == QStringLiteral("PADRÃO")) {
            m_step = 1;
            prompt();
            return true;
        }
        if (upper == QLatin1String("C") || upper == QLatin1String("SC") || upper == QLatin1String("SCALE")
            || upper == QLatin1String("ESCALA")) {
            m_step = 2;
            prompt();
            return true;
        }
        if (upper == QLatin1String("A") || upper == QLatin1String("ANGLE") || upper == QLatin1String("ANGULO")
            || upper == QStringLiteral("ÂNGULO")) {
            m_step = 3;
            prompt();
            return true;
        }
    }

    if (m_selecting && m_tool == Tool::AutoConstrain
        && (upper == QLatin1String("S") || upper == QLatin1String("SETTINGS") || upper == QStringLiteral("CONFIGURAÇÕES"))) {
        m_selecting = false;
        m_step = 1;
        prompt();
        return true;
    }
    if (m_selecting) {
        // Opções de seleção do AutoCAD: ALL (tudo) e L (último objeto criado).
        if (upper == QLatin1String("ALL") || upper == QLatin1String("TODOS") || upper == QLatin1String("TUDO")) {
            std::vector<quint64> ids;
            for (const auto& [id, e] : m_doc->entities())
                if (m_doc->isSelectable(*e))
                    ids.push_back(id);
            m_doc->select(ids);
            emit message(tr("%n found", nullptr, int(ids.size())));
            return true;
        }
        if (upper == QLatin1String("L") || upper == QLatin1String("LAST") || upper == QLatin1String("ULTIMO")
            || upper == QStringLiteral("ÚLTIMO")) {
            for (auto it = m_doc->entities().rbegin(); it != m_doc->entities().rend(); ++it) {
                if (m_doc->isSelectable(*it->second)) {
                    m_doc->select({it->first});
                    emit message(tr("%n found", nullptr, 1));
                    break;
                }
            }
            return true;
        }
        if (isCommandName(upper.section(QLatin1Char(' '), 0, 0)))
            return false;
        // Coordenada digitada: escolhe o objeto nesse ponto (como clicar nele).
        if (WorldPoint at; parsePoint(text, std::nullopt, at)) {
            if (const quint64 id = pickAt(at)) {
                m_doc->select({id});
                emit message(tr("%n found", nullptr, 1));
            } else {
                emit message(tr("0 found"));
            }
            return true;
        }
        emit message(tr("Select with the mouse and press Enter to continue."));
        return true;
    }

    // Opções de letra (inglês como no AutoCAD, e as letras em português)
    if (m_tool == Tool::Polyline && (upper == QLatin1String("U") || upper == QLatin1String("D"))) {
        if (!m_points.empty())
            m_points.pop_back();
        if (m_points.empty())
            m_step = 0;
        prompt();
        emit previewChanged();
        return true;
    }
    if (m_tool == Tool::Polyline && (upper == QLatin1String("C") || upper == QLatin1String("F"))) {
        commitPolyline(true);
        return true;
    }
    if (m_tool == Tool::Line && (upper == QLatin1String("C") || upper == QLatin1String("F"))) {
        if (m_points.size() >= 3)
            m_doc->addNewEntities({std::make_shared<LineEntity>(m_points.back(), m_points.front())}, tr("Line"));
        finish();
        return true;
    }
    if (m_tool == Tool::Polygon && m_step == 2 && (upper == QLatin1String("I") || upper == QLatin1String("C"))) {
        m_polygonInscribed = upper == QLatin1String("I");
        m_step = 3;
        prompt();
        return true;
    }
    if (m_tool == Tool::Mirror && m_step == 2) {
        if (upper == QLatin1String("S") || upper == QLatin1String("Y") || upper == QLatin1String("SIM")) {
            applyMirror(true);
            return true;
        }
        if (upper == QLatin1String("N") || upper == QLatin1String("NAO") || upper == QStringLiteral("NÃO")) {
            applyMirror(false);
            return true;
        }
    }

    // Passos que aceitam um número
    double value = 0.0;
    if (parseNumber(text, value)) {
        if (m_tool == Tool::Circle && m_step == 1) {
            if (value > 0.0) {
                m_doc->addNewEntities({std::make_shared<CircleEntity>(m_points.front(), value)}, tr("Circle"));
                finish();
            } else {
                emit message(tr("The radius must be greater than zero."));
            }
            return true;
        }
        if (m_tool == Tool::Text && m_step == 1) {
            if (value > 0.0) {
                m_textHeight = value;
                m_step = 2;
            } else {
                emit message(tr("The height must be greater than zero."));
            }
            prompt();
            return true;
        }
        if (m_tool == Tool::Text && m_step == 2) {
            m_textAngle = normalizeAngle(toRadians(value));
            m_step = 3;
            prompt();
            return true;
        }
        if (m_tool == Tool::AttDef && m_step == 4) {
            if (value > 0.0) {
                m_textHeight = value;
                m_step = 5;
            } else {
                emit message(tr("The height must be greater than zero."));
            }
            prompt();
            return true;
        }
        if (m_tool == Tool::AttDef && m_step == 5) {
            m_textAngle = normalizeAngle(toRadians(value));
            auto att = std::make_shared<AttributeDefinition>(m_attTag, m_attPrompt, m_attDefault, m_points.front(),
                                                             m_textHeight, m_textAngle);
            m_doc->addNewEntities({att}, tr("Attribute Definition"));
            finish();
            return true;
        }
        if (m_tool == Tool::Insert && m_step == 4) {
            m_insertRotation = normalizeAngle(toRadians(value));
            nextInsertStep();
            return true;
        }
        if (m_tool == Tool::Rotate && m_step == 1) {
            applyRotation(toRadians(value));
            return true;
        }
        if (m_tool == Tool::Polygon && m_step == 0) {
            const int sides = int(std::lround(value));
            if (sides >= 3 && sides <= 1024) {
                m_polygonSides = sides;
                m_step = 1;
            } else {
                emit message(tr("Use 3 to 1024 sides."));
            }
            prompt();
            return true;
        }
        if (m_tool == Tool::Polygon && m_step == 3) {
            if (value > 0.0) {
                // Raio digitado: lado de baixo na horizontal, como no AutoCAD.
                const double angle = m_polygonInscribed ? -kPi / 2.0 + kPi / m_polygonSides : -kPi / 2.0;
                m_doc->addNewEntities({polygon(m_points.front(), value, angle)}, tr("Polygon"));
                finish();
            } else {
                emit message(tr("The radius must be greater than zero."));
            }
            return true;
        }
        if (m_tool == Tool::Scale && m_step == 1) {
            if (value > 0.0)
                applyScale(value);
            else
                emit message(tr("The factor must be greater than zero."));
            return true;
        }
    }

    // Coordenada digitada (absoluta, @relativa ou @polar)
    WorldPoint p;
    if (parsePoint(text, referencePoint(), p)) {
        pointPicked(p);
        return true;
    }

    // Distância direta (como no AutoCAD): só um número depois de um ponto =
    // o próximo ponto fica a essa distância, na direção do cursor.
    if (const std::optional<WorldPoint> ref = referencePoint(); ref && parseNumber(text, value)) {
        WorldPoint dir = m_cursor - *ref;
        double len = std::hypot(dir.x, dir.y);
        if (len < 1e-12) {
            dir = {1.0, 0.0};
            len = 1.0;
        }
        pointPicked(*ref + WorldPoint{dir.x / len * value, dir.y / len * value});
        return true;
    }

    // Outro comando digitado no meio deste: cancela este e deixa o novo rodar.
    if (isCommandName(upper.section(QLatin1Char(' '), 0, 0)))
        return false;

    emit message(tr("Invalid input: %1").arg(text));
    prompt();
    return true;
}

void ToolManager::enter()
{
    if (!isActive())
        return;
    if (m_tool == Tool::PickOne && !m_selecting) {
        auto fn = std::move(m_pickOneEnter);
        finish();
        if (fn)
            fn();
        return;
    }

    if (m_selecting) {
        if (m_tool == Tool::MatchProp) {
            finish();
            return;
        }
        if (m_tool == Tool::Hatch) {
            m_selecting = false;
            addHatchLoopsFromSelection();
            prompt();
            emit previewChanged();
            return;
        }
        if ((m_tool == Tool::Trim || m_tool == Tool::Extend) && m_trimChoosingEdges) {
            // Arestas escolhidas; Enter sem nada = <select all> (todos os objetos).
            m_selecting = false;
            m_trimChoosingEdges = false;
            m_trimEdges = m_doc->selection();
            m_doc->clearSelection();
            if (!m_trimEdges.empty())
                emit message(tr("%n found", nullptr, int(m_trimEdges.size())));
            prompt();
            emit previewChanged();
            return;
        }
        if (m_doc->selection().empty()) {
            emit message(tr("Nothing selected."));
            finish();
            return;
        }
        m_selecting = false;
        if (m_tool == Tool::SelectThen) {
            auto done = std::move(m_selectDone);
            m_selectDone = nullptr;
            finish();
            if (done)
                done();
            return;
        }
        if (m_tool == Tool::Erase) {
            eraseSelection();
            return;
        }
        if (m_tool == Tool::List) {
            finish();
            emit listRequested();
            return;
        }
        if (m_tool == Tool::BVisHide || m_tool == Tool::BVisShow) {
            applyVisibility(m_tool == Tool::BVisHide);
            return;
        }
        if (m_tool == Tool::Explode) {
            explodeSelection();
            return;
        }
        if (m_tool == Tool::Block) {
            createBlock();
            return;
        }
        if (editAfterSelection() || xcAfterSelection() || alAfterSelection() || apAfterSelection() || soAfterSelection())
            return;
        if (gcAfterSelection())
            return;
        prompt();
        return;
    }

    // Enter num passo de texto = texto vazio (usa o valor sugerido).
    if (expectsText()) {
        textInput(QString());
        return;
    }

    if (xformEnter() || editEnter() || dimEnter() || mlEnter() || tbEnter() || gcEnter() || msEnter() || xcEnter() || alEnter() || apEnter() || p3Enter() || soEnter() || cvEnter() || modifyEnter() || drawEnter())
        return;

    switch (m_tool) {
    case Tool::Polyline:
        if (m_plineWidthAsk) { // Enter: mantém a largura sugerida
            m_plineWidthAsk = false;
            prompt();
            return;
        }
        commitPolyline(false);
        return;
    case Tool::Hatch:
        commitHatch();
        return;
    case Tool::Text:
        if (m_step == 1 || m_step == 2) {
            ++m_step; // mantém altura/ângulo atuais
            prompt();
            return;
        }
        break;
    case Tool::Polygon:
        if (m_step == 0 || m_step == 2) {
            ++m_step; // mantém o valor sugerido
            prompt();
            return;
        }
        break;
    case Tool::Mirror:
        if (m_step == 2) {
            applyMirror(false);
            return;
        }
        break;
    case Tool::Insert:
        if (m_step == 4) {
            nextInsertStep();
            return;
        }
        break;
    case Tool::AttDef:
        if (m_step == 4 || m_step == 5) {
            if (m_step == 5) {
                auto att = std::make_shared<AttributeDefinition>(m_attTag, m_attPrompt, m_attDefault,
                                                                 m_points.front(), m_textHeight, m_textAngle);
                m_doc->addNewEntities({att}, tr("Attribute Definition"));
                finish();
                return;
            }
            ++m_step;
            prompt();
            return;
        }
        break;
    default:
        break;
    }
    finish();
}

// ---------------------------------------------------------------- ações

void ToolManager::eraseSelection()
{
    const std::vector<quint64> ids(m_doc->selection().begin(), m_doc->selection().end());
    std::vector<EntityPtr> erased;
    for (quint64 id : ids)
        erased.push_back(m_doc->entity(id));
    m_doc->beginUndoGroup();
    m_doc->removeEntities(ids, tr("Erase"));
    if (m_erased)
        m_erased(erased);
    m_doc->endUndoGroup();
    emit message(tr("%n object(s) erased.", nullptr, int(ids.size())));
    finish();
}

void ToolManager::commitPolyline(bool closed)
{
    if (m_points.size() >= 2) {
        auto pl = std::make_shared<PolylineEntity>(m_points, closed && m_points.size() > 2);
        pl->width = m_plineWidth;
        m_doc->addNewEntities({pl}, tr("Polyline"));
    }
    finish();
}

void ToolManager::replaceSelection(const std::vector<EntityPtr>& replacements, const QString& description)
{
    std::vector<std::pair<quint64, EntityPtr>> list;
    size_t i = 0;
    for (quint64 id : m_doc->selection())
        if (i < replacements.size())
            list.emplace_back(id, replacements[i++]);
    m_doc->replaceEntities(list, description);
}

void ToolManager::applyRotation(double angle)
{
    replaceSelection(transformedSelection(0.0, 0.0, angle), tr("Rotate"));
    emit message(tr("Rotated %1°.").arg(formatNumber(toDegrees(angle), 4)));
    finish();
}

void ToolManager::applyScale(double factor)
{
    replaceSelection(scaledSelection(factor), tr("Scale"));
    emit message(tr("Scale factor applied: %1.").arg(formatNumber(factor, 4)));
    finish();
}

void ToolManager::applyMirror(bool eraseOriginals)
{
    const std::vector<EntityPtr> mirrored = mirroredSelection(m_points[0], m_points[1]);
    if (eraseOriginals)
        replaceSelection(mirrored, tr("Mirror"));
    else
        m_doc->addEntities(mirrored, tr("Mirror"));
    finish();
}

void ToolManager::reportDistance(const WorldPoint& a, const WorldPoint& b)
{
    const double dE = b.x - a.x, dN = b.y - a.y;
    const double dist = std::hypot(dE, dN);
    const double angle = toDegrees(normalizeAngle(std::atan2(dN, dE)));
    // Azimute: a partir do Norte, sentido horário (usado em topografia).
    const double azimuth = toDegrees(normalizeAngle(std::atan2(dE, dN)));
    emit message(tr("Distance = %1 m   Angle = %2°   Azimuth = %3°")
                     .arg(formatNumber(dist, 3), formatNumber(angle, 4), formatNumber(azimuth, 4)));
    emit message(tr("ΔE = %1 m   ΔN = %2 m").arg(formatNumber(dE, 3), formatNumber(dN, 3)));
}

std::vector<EntityPtr> ToolManager::transformedSelection(double dx, double dy, double angle) const
{
    std::vector<EntityPtr> out;
    for (quint64 id : m_doc->selection()) {
        const EntityPtr e = m_doc->entity(id);
        if (!e)
            continue;
        std::shared_ptr<Entity> copy = e->clone();
        if (dx != 0.0 || dy != 0.0)
            copy->move(dx, dy);
        if (angle != 0.0 && !m_points.empty())
            copy->rotate(m_points.front(), angle);
        out.push_back(copy);
    }
    return out;
}

std::vector<EntityPtr> ToolManager::scaledSelection(double factor) const
{
    std::vector<EntityPtr> out;
    for (quint64 id : m_doc->selection()) {
        if (const EntityPtr e = m_doc->entity(id)) {
            std::shared_ptr<Entity> copy = e->clone();
            copy->scale(m_points.front(), factor);
            out.push_back(copy);
        }
    }
    return out;
}

std::vector<EntityPtr> ToolManager::mirroredSelection(const WorldPoint& a, const WorldPoint& b) const
{
    std::vector<EntityPtr> out;
    for (quint64 id : m_doc->selection()) {
        if (const EntityPtr e = m_doc->entity(id)) {
            std::shared_ptr<Entity> copy = e->clone();
            copy->mirror(a, b);
            out.push_back(copy);
        }
    }
    return out;
}

std::shared_ptr<PolylineEntity> ToolManager::rectangle(const WorldPoint& a, const WorldPoint& b) const
{
    return std::make_shared<PolylineEntity>(std::vector<WorldPoint>{a, {b.x, a.y}, b, {a.x, b.y}}, true);
}

std::shared_ptr<PolylineEntity> ToolManager::polygon(const WorldPoint& center, double radius, double angle) const
{
    // Inscrito: o ponto dado é um vértice. Circunscrito: é o meio de um lado.
    const int n = m_polygonSides;
    const double r = m_polygonInscribed ? radius : radius / std::cos(kPi / n);
    const double start = m_polygonInscribed ? angle : angle + kPi / n;
    std::vector<WorldPoint> pts;
    for (int i = 0; i < n; ++i) {
        const double a = start + 2.0 * kPi * i / n;
        pts.push_back({center.x + r * std::cos(a), center.y + r * std::sin(a)});
    }
    return std::make_shared<PolylineEntity>(pts, true);
}

// ---------------------------------------------------------------- prévia

void ToolManager::setCursor(const WorldPoint& p)
{
    m_cursor = p;
    if (m_tool == Tool::Revcloud)
        revFreehandMove(p);
    if (wantsPoint() && (!m_points.empty() || m_tool == Tool::Insert || m_tool == Tool::Offset || m_tool == Tool::Trim
                         || m_tool == Tool::Extend || m_tool == Tool::MeasureGeom))
        emit previewChanged();
}

bool ToolManager::pickfirstBegin()
{
    const std::set<quint64>& sel = m_doc->selection();
    if (sel.empty())
        return false;
    const quint64 id = *sel.begin();
    const EntityPtr e = m_doc->entity(id);
    if (!e)
        return false;
    switch (m_tool) {
    case Tool::Break:
    case Tool::BreakAtPoint:
        if (sel.size() != 1)
            return false;
        m_editId = id;
        m_doc->clearSelection();
        m_step = m_tool == Tool::Break ? 2 : 1; // falta o primeiro ponto de quebra
        prompt();
        return true;
    case Tool::Pedit:
        if (sel.size() != 1)
            return false;
        if (e->type() == EntityType::Polyline)
            m_step = 2;
        else if (e->type() == EntityType::Line || e->type() == EntityType::Arc)
            m_step = 1;
        else
            return false;
        m_editId = id;
        prompt();
        return true;
    case Tool::Divide:
    case Tool::Measure:
        if (sel.size() != 1 || e->type() == EntityType::Text || e->type() == EntityType::Point
            || e->type() == EntityType::BlockReference || e->type() == EntityType::Hatch || e->type() == EntityType::XLine)
            return false;
        m_divideId = id;
        m_doc->clearSelection();
        m_step = 1;
        prompt();
        return true;
    case Tool::LayMrg:
        // Os layers dos objetos selecionados são os que vão ser juntados.
        for (quint64 sid : sel)
            if (const EntityPtr x = m_doc->entity(sid))
                addMergeLayer(x->props.layer);
        m_doc->clearSelection();
        m_step = 2;
        prompt();
        return true;
    case Tool::AttSync:
    case Tool::AttEdit: {
        const auto* ref = e->type() == EntityType::BlockReference ? static_cast<const BlockReference*>(e.get()) : nullptr;
        if (sel.size() != 1 || !ref || !ref->block || ref->block->attributeDefinitions().empty())
            return false;
        if (m_tool == Tool::AttEdit) {
            finish();
            emit attributeEditRequested(id);
            return true;
        }
        m_syncBlock = ref->block->name;
        m_step = 3;
        prompt();
        return true;
    }
    default:
        return false;
    }
}

void ToolManager::addHatchLoopsFromSelection()
{
    int added = 0;
    for (quint64 id : m_doc->selection()) {
        const EntityPtr e = m_doc->entity(id);
        if (!e)
            continue;
        if (e->type() == EntityType::Polyline) {
            const PolylineEntity pl = static_cast<const PolylineEntity&>(*e).flattened();
            const bool closedByPoints = pl.points.size() > 3 && distance(pl.points.front(), pl.points.back()) < 1e-9;
            if ((pl.closed || closedByPoints) && pl.points.size() >= 3) {
                std::vector<WorldPoint> loop = pl.points;
                if (closedByPoints)
                    loop.pop_back();
                m_hatchLoops.push_back(std::move(loop));
                m_hatchBoundaryIds.push_back(id);
                ++added;
            }
        } else if (e->type() == EntityType::Circle) {
            const auto& c = static_cast<const CircleEntity&>(*e);
            std::vector<WorldPoint> loop;
            const int n = 128;
            for (int i = 0; i < n; ++i) {
                const double a = 2.0 * kPi * i / n;
                loop.push_back({c.center.x + c.radius * std::cos(a), c.center.y + c.radius * std::sin(a)});
            }
            m_hatchLoops.push_back(std::move(loop));
            m_hatchBoundaryIds.push_back(id);
            ++added;
        }
    }
    if (added)
        m_hatchBySelection = true;
    m_doc->clearSelection();
    if (added == 0)
        emit message(tr("No closed objects selected (use closed polylines, rectangles, polygons or circles)."));
}

void ToolManager::commitHatch()
{
    if (!m_hatchLoops.empty()) {
        std::vector<quint64> ids;
        auto hatch = std::make_shared<HatchEntity>(m_hatchLoops, m_hatchPattern, m_hatchScale, m_hatchAngle);
        hatch->gradColor1 = gradColor1;
        hatch->gradColor2 = gradColor2;
        const bool colored = hatchColor && !hatch->isGradient();
        // Associativa se o contorno veio só de um jeito (clicando dentro ou selecionando).
        const bool mixed = m_hatchBySelection && !m_hatchSeeds.empty();
        if (m_hatchAssociative && !mixed && !m_hatchBoundaryIds.empty()) {
            hatch->associative = true;
            hatch->boundaryIds = m_hatchBoundaryIds;
            hatch->seeds = m_hatchSeeds;
        }
        if (colored) {
            // Cor escolhida na aba Hatch: o resto vem das propriedades atuais.
            hatch->props = m_doc->currentProps();
            hatch->props.layer = m_doc->currentLayer();
            hatch->props.color = *hatchColor;
            hatch->space = m_doc->editSpace();
            ids = m_doc->addEntities({hatch}, tr("Hatch"));
        } else {
            ids = m_doc->addNewEntities({hatch}, tr("Hatch"));
        }
        // Como o padrão do AutoCAD (HPDRAWORDER = Send behind boundary): a hachura fica
        // logo abaixo do contorno, e as linhas dele continuam visíveis por cima.
        quint64 lowest = 0;
        for (quint64 b : m_hatchBoundaryIds)
            if (m_doc->entity(b) && (!lowest || m_doc->drawKey(b) < m_doc->drawKey(lowest)))
                lowest = b;
        if (lowest && ids.size() == 1)
            m_doc->setDrawOrder(1, ids, lowest, tr("Hatch"));
    }
    m_hatchLoops.clear();
    m_hatchBoundaryIds.clear();
    m_hatchSeeds.clear();
    finish();
}

std::vector<EntityPtr> ToolManager::snapGeometry() const
{
    std::vector<EntityPtr> out;
    if (!wantsPoint() || m_points.empty())
        return out;
    switch (m_tool) {
    case Tool::Polyline:
        if (m_points.size() >= 2)
            out.push_back(std::make_shared<PolylineEntity>(m_points, false));
        else
            out.push_back(std::make_shared<PointEntity>(m_points.front()));
        break;
    case Tool::Line:
    case Tool::Arc:
    case Tool::Circle:
    case Tool::Rectangle:
    case Tool::Polygon:
    case Tool::Move:
    case Tool::Copy:
        // O primeiro ponto clicado também serve de referência.
        out.push_back(std::make_shared<PointEntity>(m_points.front()));
        break;
    default:
        break;
    }
    return out;
}

std::vector<EntityPtr> ToolManager::preview() const
{
    std::vector<EntityPtr> out;
    if (m_tool == Tool::Hatch && !m_hatchLoops.empty()) {
        auto h = std::make_shared<HatchEntity>(m_hatchLoops, m_hatchPattern, m_hatchScale, m_hatchAngle);
        h->gradColor1 = gradColor1;
        h->gradColor2 = gradColor2;
        if (hatchColor && !h->isGradient()) {
            h->props = m_doc->currentProps();
            h->props.layer = m_doc->currentLayer();
            h->props.color = *hatchColor;
        }
        out.push_back(h);
    }
    if (m_tool == Tool::ImageAttach && m_step == 1)
        out.push_back(imagePreview(m_cursor, m_imageScale));
    if (m_tool == Tool::ImageAttach && m_step == 2 && !m_points.empty())
        out.push_back(imagePreview(m_points.front(), std::max(1e-9, distance(m_points.front(), m_cursor))));
    modifyPreview(out);
    dimPreview(out);
    mlPreview(out);
    tbPreview(out);
    gcPreview(out);
    msPreview(out);
    xcPreview(out);
    alPreview(out);
    apPreview(out);
    p3Preview(out);
    soPreview(out);
    cvPreview(out);
    if (m_tool == Tool::CivilPick)
        return out;
    if (m_tool == Tool::Dim || m_tool == Tool::MLeader || m_tool == Tool::MLeaderEdit || m_tool == Tool::MLeaderAlign || m_tool == Tool::MLeaderCollect
        || m_tool == Tool::Table || m_tool == Tool::TableCell || gcTool() || msTool() || xcTool() || alTool() || apTool() || p3Tool() || soTool())
        return out;
    if ((m_tool >= Tool::Trim && m_tool < Tool::Ellipse) || (wantsPoint() && drawPreview(out)))
        return out;
    if (m_tool == Tool::Insert && m_insertBlock) {
        if (m_step == 1)
            out.push_back(insertPreview(m_cursor, m_insertRotation));
        else if (m_step == 2 || m_step == 3 || m_step >= 5)
            out.push_back(insertPreview(m_points.front(), m_insertRotation));
    }
    if (wantsPoint() && xformPreview(out))
        return out;
    if (!wantsPoint() || m_points.empty())
        return out;

    const WorldPoint& c = m_cursor;
    const WorldPoint& base = m_points.front();
    switch (m_tool) {
    case Tool::Line:
        out.push_back(std::make_shared<LineEntity>(m_points.back(), c));
        break;
    case Tool::Polyline: {
        std::vector<WorldPoint> pts = m_points;
        pts.push_back(c);
        auto pl = std::make_shared<PolylineEntity>(pts, false);
        pl->width = m_plineWidth;
        out.push_back(pl);
        break;
    }
    case Tool::Circle:
        out.push_back(std::make_shared<LineEntity>(base, c));
        if (distance(base, c) > 0.0)
            out.push_back(std::make_shared<CircleEntity>(base, distance(base, c)));
        break;
    case Tool::Arc:
        if (m_points.size() == 1) {
            out.push_back(std::make_shared<LineEntity>(m_points[0], c));
        } else if (auto arc = ArcEntity::fromThreePoints(m_points[0], m_points[1], c)) {
            out.push_back(arc);
        } else {
            out.push_back(std::make_shared<LineEntity>(m_points[0], m_points[1]));
            out.push_back(std::make_shared<LineEntity>(m_points[1], c));
        }
        break;
    case Tool::Text:
        if (m_step == 1 || m_step == 2)
            out.push_back(std::make_shared<LineEntity>(base, c));
        break;
    case Tool::Rectangle:
        out.push_back(rectangle(base, c));
        break;
    case Tool::Polygon:
        if (m_step == 3 && distance(base, c) > 0.0) {
            out.push_back(std::make_shared<LineEntity>(base, c));
            out.push_back(polygon(base, distance(base, c), std::atan2(c.y - base.y, c.x - base.x)));
        }
        break;
    case Tool::Move:
    case Tool::Copy: {
        out.push_back(std::make_shared<LineEntity>(base, c));
        const auto moved = transformedSelection(c.x - base.x, c.y - base.y, 0.0);
        out.insert(out.end(), moved.begin(), moved.end());
        break;
    }
    case Tool::Rotate: {
        out.push_back(std::make_shared<LineEntity>(base, c));
        const auto rotated = transformedSelection(0.0, 0.0, std::atan2(c.y - base.y, c.x - base.x));
        out.insert(out.end(), rotated.begin(), rotated.end());
        break;
    }
    case Tool::Mirror:
        if (m_step == 1 && distance(base, c) > 0.0) {
            out.push_back(std::make_shared<LineEntity>(base, c));
            const auto mirrored = mirroredSelection(base, c);
            out.insert(out.end(), mirrored.begin(), mirrored.end());
        }
        break;
    case Tool::Scale:
        if (distance(base, c) > 0.0) {
            out.push_back(std::make_shared<LineEntity>(base, c));
            const auto scaled = scaledSelection(distance(base, c));
            out.insert(out.end(), scaled.begin(), scaled.end());
        }
        break;
    case Tool::Distance:
        out.push_back(std::make_shared<LineEntity>(base, c));
        break;
    case Tool::Insert:
        if (m_step == 4) {
            out.push_back(std::make_shared<LineEntity>(base, c));
            out.push_back(insertPreview(base, distance(base, c) > 0.0 ? std::atan2(c.y - base.y, c.x - base.x)
                                                                      : m_insertRotation));
        }
        break;
    default:
        break;
    }
    return out;
}

// ---------------------------------------------------------------- textos livres

bool ToolManager::textInput(const QString& text)
{
    if (dimTextInput(text) || mlTextInput(text) || gcText(text))
        return true;
    const QString upper = text.toUpper();
    switch (m_tool) {
    case Tool::Text:
        if (!text.isEmpty()) {
            auto e = std::make_shared<TextEntity>(m_points.front(), m_textHeight, m_textAngle, text);
            m_doc->applyCurrentTextStyle(*e); // estilo atual (STYLE)
            m_doc->addNewEntities({e}, tr("Text"));
        }
        finish();
        return true;

    case Tool::Hatch:
        if (m_step == 1 && !text.isEmpty()) {
            if (const HatchPattern* p = findHatchPattern(text))
                m_hatchPattern = p->name;
            else {
                emit message(tr("Unknown pattern: %1").arg(text));
                prompt();
                return true;
            }
        } else if (m_step >= 2 && !text.isEmpty()) {
            double value = 0.0;
            if (!parseNumber(text, value) || (m_step == 2 && value <= 0.0)) {
                emit message(tr("Invalid input: %1").arg(text));
                prompt();
                return true;
            }
            if (m_step == 2)
                m_hatchScale = value;
            else
                m_hatchAngle = normalizeAngle(toRadians(value));
        }
        m_step = 0;
        prompt();
        emit previewChanged();
        return true;

    case Tool::Block:
        if (m_step == 0) {
            if (text.isEmpty()) {
                finish();
                return true;
            }
            if (!isValidName(text)) {
                emit message(tr("Invalid name. Do not use < > / \\ \" : ; ? * | , = `"));
                prompt();
                return true;
            }
            m_blockName = text;
            if (const BlockDefPtr existing = m_doc->block(text)) {
                m_blockName = existing->name;
                m_step = 1;
            } else {
                m_step = 2;
            }
        } else if (m_step == 1) {
            if (upper == QLatin1String("Y") || upper == QLatin1String("YES") || upper == QLatin1String("S")
                || upper == QLatin1String("SIM")) {
                m_step = 2;
            } else {
                m_step = 0; // não redefine: pede outro nome
            }
        }
        prompt();
        return true;

    case Tool::Insert:
        if (m_step == 0) {
            if (text.isEmpty()) {
                finish();
                return true;
            }
            if (text == QLatin1String("?")) {
                QStringList names;
                for (const auto& [key, def] : m_doc->blocks())
                    names << def->name;
                emit message(tr("Blocks: %1").arg(names.join(QStringLiteral(", "))));
                prompt();
                return true;
            }
            m_insertBlock = m_doc->block(text);
            if (!m_insertBlock) {
                emit message(tr("Block \"%1\" not found.").arg(text));
                prompt();
                return true;
            }
            m_insertAttributes.clear();
            for (const AttributeDefinition* a : m_insertBlock->attributeDefinitions())
                if (!a->constant)
                    m_insertAttributes.push_back(a);
            m_step = 1;
            prompt();
            emit previewChanged();
            return true;
        }
        if (m_step == 2 || m_step == 3) {
            double value = 0.0;
            if (text.isEmpty()) {
                value = m_step == 2 ? m_insertScaleX : m_insertScaleX;
            } else if (!parseNumber(text, value) || value == 0.0) {
                emit message(tr("Enter a nonzero number (negative = mirrored)."));
                prompt();
                return true;
            }
            if (m_step == 2) {
                m_insertScaleX = value;
                m_insertScaleY = value;
            } else {
                m_insertScaleY = value;
            }
            ++m_step;
            if (m_step == 4 && !m_insertAskRotation) {
                nextInsertStep();
                return true;
            }
            prompt();
            emit previewChanged();
            return true;
        }
        if (m_step >= 5) {
            const AttributeDefinition* a = m_insertAttributes[size_t(m_step - 5)];
            m_insertValues.push_back({a->tag, text.isEmpty() ? a->defaultValue : text});
            nextInsertStep();
            return true;
        }
        break;

    case Tool::AttDef:
        if (m_step == 0) {
            if (text.isEmpty()) {
                finish();
                return true;
            }
            if (text.contains(QLatin1Char(' ')) || !isValidName(text)) {
                emit message(tr("The tag cannot have spaces or special characters."));
                prompt();
                return true;
            }
            m_attTag = upper;
            m_step = 1;
        } else if (m_step == 1) {
            m_attPrompt = text.isEmpty() ? m_attTag : text;
            m_step = 2;
        } else if (m_step == 2) {
            m_attDefault = text;
            m_step = 3;
        }
        prompt();
        return true;

    default:
        break;
    }
    return true;
}

// ---------------------------------------------------------------- blocos

void ToolManager::createBlock()
{
    const std::vector<quint64> ids(m_doc->selection().begin(), m_doc->selection().end());
    BlockDefinition def;
    def.name = m_blockName;
    def.base = m_points.front();
    for (quint64 id : ids) {
        const EntityPtr e = m_doc->entity(id);
        if (!e)
            continue;
        if (e->type() == EntityType::BlockReference) {
            const auto& ref = static_cast<const BlockReference&>(*e);
            if (ref.block && (ref.block->name.compare(m_blockName, Qt::CaseInsensitive) == 0
                              || ref.block->uses(m_blockName))) {
                emit message(tr("A block cannot contain itself."));
                finish();
                return;
            }
        }
        def.entities.push_back(e);
    }
    if (def.entities.empty()) {
        emit message(tr("Nothing selected."));
        finish();
        return;
    }
    const bool redefined = m_doc->block(m_blockName) != nullptr;
    m_doc->defineBlock(def, ids, true, redefined ? tr("Redefine block") : tr("Block"));
    emit message(redefined ? tr("Block \"%1\" redefined (%n object(s)).", nullptr, int(def.entities.size())).arg(m_blockName)
                           : tr("Block \"%1\" created (%n object(s)).", nullptr, int(def.entities.size())).arg(m_blockName));
    finish();
}

std::shared_ptr<BlockReference> ToolManager::insertPreview(const WorldPoint& at, double rotation) const
{
    auto ref = std::make_shared<BlockReference>(m_insertBlock, at);
    ref->scaleX = m_insertScaleX;
    ref->scaleY = m_insertScaleY;
    ref->rotation = rotation;
    ref->attributes = m_insertValues;
    return ref;
}

void ToolManager::presetInsert(bool askScale, double scaleX, double scaleY, bool askRotation, double rotationRad)
{
    m_insertAskScale = askScale;
    m_insertAskRotation = askRotation;
    m_insertScaleX = scaleX;
    m_insertScaleY = scaleY;
    m_insertRotation = rotationRad;
}

void ToolManager::nextInsertStep()
{
    m_step = std::max(m_step + 1, 5);
    if (size_t(m_step - 5) >= m_insertAttributes.size()) {
        commitInsert();
        return;
    }
    prompt();
    emit previewChanged();
}

void ToolManager::commitInsert()
{
    auto ref = insertPreview(m_points.front(), m_insertRotation);
    if (m_insertExplode && (!m_insertBlock || m_insertBlock->allowExploding)) {
        const auto pieces = ref->explode();
        m_doc->addNewEntities(std::vector<EntityPtr>(pieces.begin(), pieces.end()), tr("Insert block"));
    } else {
        m_doc->addNewEntities({ref}, tr("Insert block"));
    }
    if (m_insertRepeat) {
        // Repeat Placement: o mesmo bloco de novo, até o Esc (como no AutoCAD).
        m_points.clear();
        m_insertValues.clear();
        m_step = 1;
        prompt();
        emit previewChanged();
        return;
    }
    finish();
}

void ToolManager::presetInsertPlacement(bool explode, bool repeat)
{
    m_insertExplode = explode;
    m_insertRepeat = repeat;
}

void ToolManager::explodeSelection()
{
    const std::vector<quint64> ids(m_doc->selection().begin(), m_doc->selection().end());
    std::vector<quint64> exploded;
    std::vector<EntityPtr> parts;
    int skipped = 0;
    for (quint64 id : ids) {
        const EntityPtr e = m_doc->entity(id);
        if (!e)
            continue;
        if (e->type() == EntityType::BlockReference) {
            // Bloco com "Allow exploding" desmarcado não explode (como no AutoCAD).
            if (const auto& blk = static_cast<const BlockReference&>(*e).block; blk && !blk->allowExploding) {
                ++skipped;
                continue;
            }
            const auto pieces = static_cast<const BlockReference&>(*e).explode();
            parts.insert(parts.end(), pieces.begin(), pieces.end());
            exploded.push_back(id);
        } else if (e->type() == EntityType::Dimension) {
            const auto pieces = static_cast<const DimensionEntity&>(*e).exploded();
            parts.insert(parts.end(), pieces.begin(), pieces.end());
            exploded.push_back(id);
        } else if (e->type() == EntityType::Civil) {
            // Objeto de civil: vira linhas, textos e malha soltos (perde a inteligência, como no Civil 3D).
            const auto pieces = static_cast<const CivilEntity&>(*e).exploded();
            parts.insert(parts.end(), pieces.begin(), pieces.end());
            exploded.push_back(id);
        } else if (e->type() == EntityType::MLeader || e->type() == EntityType::Table) {
            const auto pieces = e->type() == EntityType::MLeader ? static_cast<const MLeaderEntity&>(*e).exploded()
                                                                 : static_cast<const TableEntity&>(*e).exploded();
            parts.insert(parts.end(), pieces.begin(), pieces.end());
            exploded.push_back(id);
        } else if (e->type() == EntityType::Polyline) {
            // Trechos retos viram linhas; trechos em arco viram arcos (como no CAD).
            const auto& pl = static_cast<const PolylineEntity&>(*e);
            for (size_t s = 0; s < pl.segmentCount(); ++s) {
                WorldPoint c;
                double r = 0, a0 = 0, sw = 0;
                std::shared_ptr<Entity> part;
                if (pl.segmentArc(s, c, r, a0, sw))
                    part = sw > 0 ? std::make_shared<ArcEntity>(c, r, a0, sw) : std::make_shared<ArcEntity>(c, r, a0 + sw, -sw);
                else
                    part = std::make_shared<LineEntity>(pl.segmentStart(s), pl.segmentEnd(s));
                part->props = e->props;
                part->elevation = pl.is3D() ? pl.vertexZ(s) : e->elevation;
                if (auto* ln = dynamic_cast<LineEntity*>(part.get()))
                    ln->endZ = pl.is3D() ? pl.vertexZ((s + 1) % pl.points.size()) : e->elevation; // 3D: linhas 3D
                parts.push_back(part);
            }
            exploded.push_back(id);
        } else {
            ++skipped;
        }
    }
    if (!exploded.empty()) {
        QUndoStack* stack = m_doc->undoStack();
        stack->beginMacro(tr("Explode"));
        m_doc->removeEntities(exploded, tr("Explode"));
        m_doc->addEntities(parts, tr("Explode"));
        stack->endMacro();
    }
    emit message(tr("%n object(s) exploded.", nullptr, int(exploded.size())));
    if (skipped)
        emit message(tr("%n object(s) could not be exploded.", nullptr, skipped));
    finish();
}

void ToolManager::applyMatchProps()
{
    m_applyingMatch = true;
    std::vector<std::pair<quint64, EntityPtr>> list;
    for (quint64 id : m_doc->selection()) {
        const EntityPtr e = m_doc->entity(id);
        if (!e)
            continue;
        std::shared_ptr<Entity> copy = e->clone();
        copy->props = m_matchProps;
        list.emplace_back(id, copy);
    }
    m_doc->replaceEntities(list, tr("Match Properties"));
    m_doc->clearSelection();
    m_applyingMatch = false;
}

void ToolManager::setHatchOptions(const QString& pattern, double scale, double angle, bool associative)
{
    if (!pattern.isEmpty())
        m_hatchPattern = pattern.toUpper();
    if (scale > 0.0)
        m_hatchScale = scale;
    m_hatchAngle = angle;
    m_hatchAssociative = associative;
    if (m_tool == Tool::Hatch) {
        prompt();
        emit previewChanged();
    }
}

void ToolManager::hatchSelectMode()
{
    if (m_tool != Tool::Hatch)
        start(QStringLiteral("HATCH"));
    if (m_tool == Tool::Hatch) {
        m_step = 0;
        m_selecting = true;
        prompt();
    }
}

void ToolManager::hatchPickMode()
{
    if (m_tool != Tool::Hatch)
        start(QStringLiteral("HATCH"));
    if (m_tool == Tool::Hatch) {
        m_step = 0;
        m_selecting = false;
        prompt();
    }
}
