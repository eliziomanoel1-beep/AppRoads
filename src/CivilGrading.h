#pragma once

// Feature lines (linhas 3D de projeto, como as do Civil 3D) e gradings (taludes que partem de uma
// feature line até a superfície do terreno, até uma distância ou até uma cota).
//   "Feature Lines - <site>.xml"  LandXML <PlanFeatures> com <PlanFeature> (IrregularLine 3D):
//                                 o Civil 3D lê como feature lines.
//   "Grading - <nome>.xml"        definição do grading (<InfoModelGrading>): feature line, lado,
//                                 critério, taludes de corte e aterro, superfície; refeito quando
//                                 a feature line ou a superfície mudam.

#include "Entity.h"

#include <QByteArray>
#include <QString>

#include <map>
#include <set>
#include <vector>

namespace landxml {
struct Tin;
}

namespace grading {

struct FeatureLine
{
    QString name, desc, style;
    std::vector<WorldPoint> pts;
    std::vector<double> zs; // uma cota por vértice
    bool closed() const;    // primeiro e último vértices no mesmo lugar
    double length2d() const;
    double length3d() const;
    // Declividade (%) de cada trecho (i -> i + 1).
    std::vector<double> grades() const;
};

QString featureFile(const QString& site);
QByteArray featureLinesXml(const QString& site, const std::vector<FeatureLine>& lines);
std::vector<FeatureLine> featureLinesOf(const QByteArray& xml, QString* site = nullptr);
bool isFeatureLines(const QByteArray& xml);
const FeatureLine* findLine(const std::vector<FeatureLine>& lines, const QString& name);

// Edição das cotas (como o editor de cotas do Civil 3D).
// Cotas da superfície em cada vértice (os de fora ficam como estão). Devolve quantos mudaram.
int elevationsFromSurface(FeatureLine& f, const landxml::Tin& tin);
// Acrescenta vértices nos trechos mais compridos que step (cotas interpoladas).
void densify(FeatureLine& f, double step);
// Cotas entre os vértices i e j em rampa (pela distância).
void gradeBetween(FeatureLine& f, size_t i, size_t j);
// Insere o vértice no trecho mais perto do ponto (cota interpolada); devolve o índice.
size_t insertVertex(FeatureLine& f, const WorldPoint& p);
void reverse(FeatureLine& f);

// ---- Grading.
enum class Criteria { Surface = 0, Distance = 1, Elevation = 2 };
enum class Side { Left = 0, Right = 1, Both = 2 };

struct Grading
{
    QString name, style;
    QString featureFile, featureName; // a base (footprint)
    Side side = Side::Right;
    Criteria criteria = Criteria::Surface;
    QString surfaceFile;              // terreno (critério Surface e volumes)
    double cutSlope = 1.0;            // H:V do corte (1 = 1:1)
    double fillSlope = 1.5;           // H:V do aterro
    double distance = 5.0;            // critério Distance
    double grade = -2.0;              // % no critério Distance (negativo desce)
    double elevation = 0.0;           // cota alvo no critério Elevation
    double maxDistance = 100.0;       // procura da linha de offset (daylight) até aqui
    double step = 2.0;                // espaçamento das linhas de projeção
    bool infill = true;               // base fechada: superfície também dentro da base
    QString resultSurface;            // arquivo da superfície do grading ("" = não cria)
};

QString gradingFile(const QString& name);
QByteArray gradingXml(const Grading& g);
bool gradingOf(const QByteArray& xml, Grading& g);
bool isGrading(const QByteArray& xml);

struct Result
{
    std::vector<WorldPoint> base, target;
    std::vector<double> baseZ, targetZ;
    std::vector<int> kind; // +1 corte, -1 aterro, 0 sem encontro (parou em maxDistance)
    std::vector<int> side; // de que lado é cada linha (0 esquerda, 1 direita)
    std::vector<std::array<int, 3>> tris; // superfície: índices em pts
    std::vector<WorldPoint> pts;
    std::vector<double> zs;
    double cut = 0, fill = 0; // volumes (m³) contra o terreno
    int missed = 0;           // linhas sem encontro com o terreno
};
Result compute(const Grading& g, const FeatureLine& base, const landxml::Tin* ground);
// Volumes entre a superfície do resultado e o terreno.
void volumes(Result& r, const landxml::Tin& ground);
// Superfície (LandXML) do resultado.
QByteArray resultSurfaceXml(const Grading& g, const Result& r);

std::vector<EntityPtr> entities(const QString& file, const QByteArray& xml, const std::map<QString, QByteArray>* civil);
bool dependsOn(const QByteArray& xml, const std::set<QString>& files);

} // namespace grading
