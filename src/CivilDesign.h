#pragma once

#include "Geometry.h"

#include <QByteArray>
#include <QDomDocument>
#include <QDomElement>
#include <QString>
#include <QStringList>

#include <array>
#include <map>
#include <vector>

// Ferramentas de criação do InfoModel 3D (como no Civil 3D): pontos COGO, superfícies TIN,
// alinhamentos e perfis. Tudo é guardado como LandXML (um item por arquivo,
// dentro do .im3d); aqui só a parte de cálculo e de montar/ler o LandXML, sem janelas.
namespace civildesign {

struct P3
{
    double x = 0, y = 0, z = 0; // x = Este, y = Norte
};

// LandXML vazio com as unidades (metro) e uma coleção: <LandXML><Units/>...<tag name=.../></LandXML>.
QByteArray emptyItem(const QString& collectionTag, const QString& collectionName = QString());
QString fileName(const QString& prefix, const QString& name); // "Points - Levantamento.xml"
QString uniqueName(const QString& base, const QStringList& taken); // "Superfície 1", "Superfície 2"...

// Estaqueamento no padrão brasileiro: estaca de 20 m, "estaca+metros" (1234.5 m = "61+14.50").
constexpr double kStationLength = 20.0;
QString stationText(double s);
// Lê "61+14.50" (estaca+metros) ou só os metros ("1234.5").
bool parseStation(const QString& text, double& s);

// ---------------------------------------------------------------- Pontos COGO

struct CogoPoint
{
    QString number;
    double e = 0, n = 0, z = 0;
    QString desc;
};

// Formatos de arquivo de pontos (como os do Civil 3D): P número, N norte, E este, Z cota, D descrição.
struct PointFormat
{
    QString name;
    QString fields; // ex.: "PNEZD"
};
const std::vector<PointFormat>& pointFormats();
// Lê o texto (vírgula, ponto e vírgula, tabulação ou espaço). Linhas que não batem são contadas em skipped.
std::vector<CogoPoint> parsePoints(const QString& text, const QString& fields, int* skipped = nullptr);
// Adivinha o formato pelo conteúdo (primeiras linhas).
QString guessPointFormat(const QString& text);

QByteArray pointsXml(const QString& group, const std::vector<CogoPoint>& points);
std::vector<CogoPoint> pointsOf(const QByteArray& xml, QString* group = nullptr);
// Todos os pontos do desenho (de todos os grupos), com o grupo de cada um.
std::vector<std::pair<QString, CogoPoint>> allPoints(const std::map<QString, QByteArray>& civil);
// Próximo número livre (maior número + 1).
int nextPointNumber(const std::map<QString, QByteArray>& civil);

// ---------------------------------------------------------------- Superfícies (TIN)

// Triangulação de Delaunay (2D, pelas coordenadas x,y). Pontos repetidos (mesma posição) ficam de fora.
std::vector<std::array<int, 3>> delaunay(const std::vector<P3>& pts);
// Tira os triângulos com algum lado maior que maxEdge (0 = sem limite).
void dropLongTriangles(const std::vector<P3>& pts, std::vector<std::array<int, 3>>& tris, double maxEdge);

struct Mesh
{
    QString name, desc;
    std::vector<P3> pts;
    std::vector<std::array<int, 3>> tris;
    double maxEdge = 0; // opção de construção guardada no LandXML (para refazer)
    double minorInterval = 0, majorInterval = 0; // curvas de nível (0 = automático)
    bool elevation(double x, double y, double& z) const; // cota no ponto (falso se fora)
};
QByteArray surfaceXml(const Mesh& m);
bool surfaceOf(const QByteArray& xml, Mesh& m);
// Monta a superfície pelos pontos (Delaunay + limite de lado).
Mesh buildSurface(const QString& name, const std::vector<P3>& pts, double maxEdge);

// ---------------------------------------------------------------- Alinhamentos

struct Element
{
    bool curve = false;
    WorldPoint s, e, c; // início, fim, centro (curva)
    double r = 0;       // raio (curva)
    bool cw = false;    // sentido horário (curva à direita)
    double length() const;
    double sweep() const; // ângulo da curva (rad, positivo)
    WorldPoint pi() const; // PI da curva (cruzamento das tangentes)
};

struct Alignment
{
    QString name, desc;
    double staStart = 0;
    std::vector<Element> elems;
    double length() const;
    // Ponto, direção (rad) na estaca; falso se fora do alinhamento.
    bool pointAt(double sta, WorldPoint& p, double* dir = nullptr) const;
    // Estaca e afastamento (positivo à direita) do ponto mais próximo.
    bool stationOffset(const WorldPoint& p, double& sta, double& off) const;
};

// Escreve os elementos como <Line>/<Curve> do LandXML dentro de cg.
void writeCoordGeom(QDomDocument& doc, QDomElement cg, const std::vector<Element>& elems);
// Polilinha (retas e arcos) para elementos.
std::vector<Element> fromPolyline(const std::vector<WorldPoint>& pts, const std::vector<double>& bulges);
// PIs com o raio de cada curva (radii[i] vale para o PI i; o primeiro e o último são ignorados).
// Se a curva não cabe entre as tangentes, o raio é reduzido e o aviso vai em warnings.
std::vector<Element> fromPIs(const std::vector<WorldPoint>& pis, const std::vector<double>& radii, QStringList* warnings = nullptr);
// Paralelo a uma distância (positivo à direita). Falso se alguma curva ficaria com raio zero ou negativo.
bool offsetElements(const std::vector<Element>& in, double offset, std::vector<Element>& out);

QByteArray alignmentXml(const Alignment& a);
// Nova geometria e nome, mantendo os perfis (Profile) do LandXML antigo.
QByteArray alignmentXml(const Alignment& a, const QByteArray& keepProfilesFrom);
// PIs e raios de um alinhamento (para editar pela tabela de PIs).
void alignmentPIs(const Alignment& a, std::vector<WorldPoint>& pis, std::vector<double>& radii);
bool alignmentOf(const QByteArray& xml, Alignment& a);

// ---------------------------------------------------------------- Perfis

struct Pvi
{
    double sta = 0, z = 0, len = 0; // len: comprimento da curva vertical (parábola)
};

// Perfil do terreno: cota da superfície ao longo do alinhamento (nas arestas do TIN e a cada step).
std::vector<std::pair<double, double>> sampleSurface(const Alignment& a, const Mesh& m, double step = 1.0);
// Grava/troca um perfil no LandXML do alinhamento.
QByteArray withSurfaceProfile(const QByteArray& alignXml, const QString& name, const QString& surface,
                              const std::vector<std::pair<double, double>>& pts);
QByteArray withDesignProfile(const QByteArray& alignXml, const QString& name, const std::vector<Pvi>& pvis);
struct Profiles
{
    std::map<QString, std::vector<std::pair<double, double>>> surface; // nome -> (estaca, cota)
    std::map<QString, std::vector<Pvi>> design;                        // nome -> PVIs
    std::map<QString, QString> surfaceName;                            // perfil do terreno -> superfície
};
Profiles profilesOf(const QByteArray& alignXml);
double gradeElevation(const std::vector<Pvi>& v, double sta);

// Vista de perfil (o quadro com a grade, o terreno e o greide), guardada como um item próprio.
struct ProfileView
{
    QString name;
    QString alignmentFile; // LandXML do alinhamento
    WorldPoint origin;     // canto de baixo à esquerda (estaca inicial, cota de base)
    double staStart = 0, staEnd = 0, zBase = 0, zTop = 0;
    double vexag = 10; // exagero vertical
};
QByteArray profileViewXml(const ProfileView& v);
bool profileViewOf(const QByteArray& xml, ProfileView& v);
bool isProfileView(const QByteArray& xml);
// Estaca e cota de um ponto clicado dentro da vista.
inline double viewStation(const ProfileView& v, const WorldPoint& p) { return v.staStart + (p.x - v.origin.x); }
inline double viewElevation(const ProfileView& v, const WorldPoint& p) { return v.zBase + (p.y - v.origin.y) / v.vexag; }
inline WorldPoint viewPoint(const ProfileView& v, double sta, double z) { return {v.origin.x + (sta - v.staStart), v.origin.y + (z - v.zBase) * v.vexag}; }

} // namespace civildesign
