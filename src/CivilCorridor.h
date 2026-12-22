#pragma once

// Seção-tipo (assembly), superelevação, corredor e interseção.
//   "Assembly - <nome>.xml"         seção-tipo: componentes de cada lado (faixa, acostamento, meio-fio,
//                                   calçada, sarjeta/valeta, talude até o terreno)
//   "Superelevation - <alin.>.xml"  superelevação de um alinhamento (uma linha por curva)
//   "Corridor - <nome>.xml"         corredor: alinhamento + greide + seção-tipo (+ superfície alvo)
//   "Intersection - <nome>.xml"     interseção de dois alinhamentos: gera as curvas de concordância
//                                   dos bordos (alinhamentos "Curb Return")
// O corredor é refeito quando o alinhamento, o greide, a seção-tipo, a superelevação ou a
// superfície mudam; volumes (corte, aterro, pavimento) pela média das áreas entre seções.

#include "Entity.h"

#include <QByteArray>
#include <QString>
#include <QStringList>

#include <map>
#include <set>
#include <vector>

namespace civildesign {
struct Alignment;
}

namespace corridor {

// ---------------------------------------------------------------- Seção-tipo
// Tipos: Lane, Shoulder, Curb, Sidewalk, Ditch, Daylight. Declividades em % (negativa desce
// para fora do eixo); taludes em H:V.
struct Component
{
    QString type = QStringLiteral("Lane");
    double width = 3.6;
    double slope = -2.0;
    double depth = 0.0;     // espessura do pavimento (faixa, acostamento) ou profundidade (sarjeta)
    double height = 0.15;   // meio-fio
    double foreSlope = 2.0; // sarjeta/valeta: talude interno (H:V)
    double backSlope = 2.0; // sarjeta/valeta: talude externo (H:V)
    double cutSlope = 1.0;  // talude de corte (H:V)
    double fillSlope = 1.5; // talude de aterro (H:V)
    double maxWidth = 100;  // até onde procura o terreno
};
QStringList componentTypes();
QString componentName(const QString& type); // traduzido

struct Assembly
{
    QString name;
    bool symmetric = true;
    std::vector<Component> right, left; // left vale só se não for simétrica
    WorldPoint at;                      // onde aparece o desenho da seção-tipo
    const std::vector<Component>& side(bool leftSide) const { return symmetric || !leftSide ? right : left; }
};
Assembly defaultAssembly(); // pista simples: faixa 3.6 m -2 %, acostamento 2.5 m -5 %, talude até o terreno
QString assemblyFile(const QString& name);
QByteArray assemblyXml(const Assembly& a);
bool assemblyOf(const QByteArray& xml, Assembly& a);
bool isAssembly(const QByteArray& xml);

// ---------------------------------------------------------------- Superelevação
struct SuperCurve
{
    double pc = 0, pt = 0;  // estacas da curva
    double radius = 0;
    bool right = true;      // curva à direita (o lado direito é o interno)
    double e = 0;           // superelevação (%)
    double runoff = 0;      // comprimento de transição da superelevação (m)
    double runout = 0;      // comprimento para tirar o abaulamento (m)
};
struct Superelevation
{
    QString alignmentFile;
    double speed = 80;      // km/h
    double emax = 8;        // %
    double normal = 2;      // abaulamento normal (%)
    double width = 3.6;     // largura girada (uma faixa)
    double tangentShare = 0.6; // parte da transição na tangente
    std::vector<SuperCurve> curves;
};
// Coeficiente de atrito transversal máximo (DNIT) pela velocidade.
double fmax(double speed);
// Raio mínimo (m) e superelevação (%) para o raio (DNIT: e = emax (2 Rmin / R - Rmin² / R²)).
double minRadius(double speed, double emax);
double superFor(double radius, double speed, double emax);
// Rampa relativa máxima (%) pela velocidade.
double maxRelativeGrade(double speed);
// Superelevação calculada para as curvas do alinhamento.
Superelevation computeSuper(const civildesign::Alignment& a, double speed, double emax, double normal, double width);
// Declividades das faixas (%, negativa desce para fora) na estaca.
void slopesAt(const Superelevation& s, double sta, double& left, double& right);
QString superFile(const QString& alignmentName);
QByteArray superXml(const Superelevation& s);
bool superOf(const QByteArray& xml, Superelevation& s);
bool isSuper(const QByteArray& xml);

// ---------------------------------------------------------------- Corredor
struct Corridor
{
    QString name, style;
    QString alignmentFile, profile, assemblyFile, surfaceFile;
    double startSta = 0, endSta = 0; // 0 e 0: o alinhamento todo
    double stepTangent = 20, stepCurve = 10;
    bool useSuper = true;
    QString resultSurface; // superfície do topo ("" = não cria)
};
QString corridorFile(const QString& name);
QByteArray corridorXml(const Corridor& c);
bool corridorOf(const QByteArray& xml, Corridor& c);
bool isCorridor(const QByteArray& xml);

struct SectionPoint
{
    double offset = 0, z = 0; // afastamento (negativo à esquerda) e cota
    QString code;            // ETW (bordo da pista), ES (acostamento), TC/BC (meio-fio), SW, DITCH, DAYLIGHT
    double depth = 0;        // espessura do pavimento abaixo deste trecho (até o próximo ponto)
};
struct Section
{
    double sta = 0;
    WorldPoint p;
    double dir = 0;
    double zAxis = 0;
    std::vector<SectionPoint> pts; // da esquerda para a direita (inclui o eixo, offset 0)
    double cut = 0, fill = 0, pavement = 0; // áreas (m²)
    bool daylightMissed = false;
};
struct Result
{
    bool ok = false;
    QString error;
    std::vector<Section> sections;
    double cut = 0, fill = 0, pavement = 0, length = 0; // volumes (m³) e extensão
};
Result compute(const Corridor& c, const std::map<QString, QByteArray>& civil);
// Uma seção (para as seções transversais e testes).
Section section(const civildesign::Alignment& a, double sta, double zAxis, const Assembly& as, double slopeLeft, double slopeRight,
                const void* groundTin);
QByteArray resultSurfaceXml(const Corridor& c, const Result& r);

// ---------------------------------------------------------------- Interseção
struct Intersection
{
    QString name;
    QString primary, secondary; // arquivos dos alinhamentos
    double primaryHalf = 3.6, secondaryHalf = 3.6; // meia largura até o bordo (m)
    double radius = 12;                            // raio das curvas de concordância
    double tangent = 10;                           // tangente antes e depois da curva
    QStringList made;                              // alinhamentos gerados (arquivos)
};
QString intersectionFile(const QString& name);
QByteArray intersectionXml(const Intersection& i);
bool intersectionOf(const QByteArray& xml, Intersection& i);
bool isIntersection(const QByteArray& xml);
// Ponto de cruzamento dos dois alinhamentos e as 4 curvas de concordância (nome, LandXML).
bool intersectionPoint(const civildesign::Alignment& a, const civildesign::Alignment& b, WorldPoint& p, double& staA, double& staB);
std::vector<std::pair<QString, QByteArray>> curbReturns(const Intersection& i, const std::map<QString, QByteArray>& civil, QString* error = nullptr);

std::vector<EntityPtr> entities(const QString& file, const QByteArray& xml, const std::map<QString, QByteArray>* civil);
bool dependsOn(const QByteArray& xml, const std::set<QString>& files, const std::map<QString, QByteArray>& civil);
bool isCorridorItem(const QByteArray& xml); // qualquer um dos itens deste módulo

} // namespace corridor
