#pragma once

// Drenagem superficial (DNIT IPR-736): sarjetas, valetas, meios-fios, descidas, entradas, caixas...
// Cada dispositivo é UM objeto (CivilEntity, Kind::SurfaceDrain) guardado no desenho como um item
// próprio ("SurfaceDrain - nome.xml", coleção InfoModelSurfaceDrainage dentro de um LandXML).
//   linear  desenhado ponto a ponto, como um alinhamento; a seção do álbum corre pelo caminho
//   point   um ponto e uma direção (caixas, entradas, dissipadores...)
// As dimensões e os consumos vêm só do catálogo resources/drainage/dnit_ipr736_superficial.json.
#include "CivilEntity.h"
#include "LandXml.h"

#include <QByteArray>
#include <QString>
#include <QStringList>

#include <array>
#include <functional>
#include <map>
#include <utility>
#include <vector>

namespace surfdrain {

inline const QString kCollection = QStringLiteral("InfoModelSurfaceDrainage");
// Nomes, cores e espessuras: padrão de layers (LayerStandard.cpp).
inline const QString kLayer = QStringLiteral("IM-DRAI-DTCH");              // contorno: valetas, sarjetas, descidas
inline const QString kLayerInlet = QStringLiteral("IM-DRAI-INLT");         // contorno: entradas e caixas coletoras
inline const QString kLayerFlow = QStringLiteral("IM-DRAI-DTCH-FLOW");     // linha de fundo e setas
inline const QString kLayerText = QStringLiteral("IM-DRAI-DTCH-TEXT");
inline const QString kLayerConcrete = QStringLiteral("IM-DRAI-DTCH-CONC"); // corpo 3D de concreto
inline const QString kLayerLining = QStringLiteral("IM-DRAI-DTCH-LINI");   // corpo 3D de grama e solo
inline const QString kLayerStone = QStringLiteral("IM-DRAI-DTCH-STON");    // corpo 3D de pedra de mão
inline const QString kStyleKind = QStringLiteral("SurfaceDrain");
inline const QString kLabelKind = QStringLiteral("Label.SurfaceDrain");

// ---------------------------------------------------------------- Catálogo
// Medidas em cm. Seção (linear): x para a direita do sentido do desenho, z para cima; a origem é o
// ponto desenhado. Peça (point): x no sentido da direção, y para a esquerda, z para cima.
struct Ring
{
    std::vector<std::pair<double, double>> pts; // cm
};
struct Part
{
    QString material;            // concrete | grass | stone | soil | steel
    Ring outline;                // linear: seção (x,z); point: planta (x,y) ou perfil (x,z)
    std::vector<Ring> holes;
    bool profile = false;        // point: outline é um perfil (x,z) que vai de from a to em y
    double from = 0.0, to = 0.0; // point: z (planta) ou y (perfil), cm
    // point: face de baixo e de cima ponto a ponto (x, y, z), para lajes inclinadas, mísulas, barreiras.
    std::vector<std::array<double, 3>> base, top;
    bool stones = false;         // point: pedras de mão espalhadas na planta "outline", de from a to
    // linear: blocos de ancoragem sob a seção, a cada "spacing" e nas pontas (cm).
    struct Anchors
    {
        double width = 0, spacing = 0, thickness = 0, depth = 0, under = 0;
    } anchors;
    // linear: descida em degraus (cm). "outline" é só o corte transversal; o corpo segue o talude.
    struct Steps
    {
        double width = 0, cover = 0, wall = 0, slab = 0, rise = 0, freeboard = 0;
        double spacing = 0, block = 0, start = 0, end = 0;
    } steps;
};
struct Device
{
    QString code;                // "VPC 01"
    QString family, familyName;  // "VPC", "Valeta de proteção de corte"
    QString group;               // "Sarjetas"
    QString drawing;             // desenho do álbum
    QString note;                // o que o desenho não cota e foi preciso simplificar
    bool linear = true;
    std::vector<std::pair<QString, double>> dims;       // a, b, h... (cm)
    std::vector<std::pair<QString, double>> quantities; // "Concreto fck 20 MPa (m³)": por metro ou por unidade
    std::vector<Part> parts;
    bool normal = false;         // linear: alturas medidas na perpendicular ao talude (descidas rápidas)
    bool outletAhead = false;    // ponto: o eixo y da peça (saída do bueiro) fica no sentido do fluxo
    double invertX = 0.0, invertZ = 0.0; // fundo (cm), para a linha de fluxo e as cotas
};
std::vector<Device> parseCatalog(const QByteArray& json, QString* source = nullptr);
const std::vector<Device>& catalog();
void setCatalog(std::vector<Device> devices); // testes
const Device* device(const QString& code);
QString materialLabel(const QString& material);

// ---------------------------------------------------------------- Objeto
struct Vertex
{
    WorldPoint p;
    double z = 0.0;
    bool fixedZ = false; // cota digitada: não segue a superfície
};
struct Drain
{
    QString name, code;
    std::vector<Vertex> points;
    QString surfaceFile;         // cotas dos vértices (vazio: as dos pontos)
    double depth = 0.0;          // abaixo da superfície (m; negativo = acima)
    double sampling = 5.0;       // linear, com superfície: segue o terreno a cada tantos metros (0: só nos vértices)
    bool flip = false;           // espelha a seção (esquerda/direita)
    double direction = 0.0;      // point: rad
    // Água que chega ao longo do canal (método racional) e a que entra num ponto. Zero: não informado.
    double catchWidth = 0.0;     // largura do implúvio (m)
    double runoff = 0.0;         // coeficiente de escoamento
    double rainfall = 0.0;       // intensidade da chuva (mm/h)
    double extraFlow = 0.0;      // m³/s
};
QByteArray toXml(const Drain& d);
bool fromXml(const QByteArray& xml, Drain& d);
bool isSurfaceDrain(const QByteArray& xml);
QString fileName(const Drain& d);

// O caminho em 3D (vértices e pontos intermediários no terreno).
std::vector<ModelerEntity::V3> path3d(const Drain& d, const landxml::Tin* tin);
struct Measure
{
    double length = 0.0;         // desenvolvido em 3D (m)
    double planLength = 0.0;
    double startInvert = 0.0, endInvert = 0.0;
    double grade = 0.0;          // média, % (positiva = desce no sentido do desenho)
    double minGrade = 0.0;       // menor |declividade| de um trecho, %
    int lowPoints = 0;           // pontos baixos no meio (a água fica parada)
};
Measure measure(const Drain& d, const landxml::Tin* tin);

std::vector<EntityPtr> entities(const QString& file, const QByteArray& xml, const std::map<QString, QByteArray>* civil, bool solids = true);
landxml::Node summary(const QString& file, const QByteArray& xml);
void registerStyles(); // tipo de objeto e de label no editor de estilos (uma vez, na partida)

// Alças: linear, um por vértice e um no meio de cada trecho (cria um vértice); point, posição e giro.
using CivilProvider = std::function<const std::map<QString, QByteArray>*()>;
void setCivilProvider(CivilProvider provider);
void grips(const CivilEntity& e, std::vector<WorldPoint>& out);
bool moveGrip(CivilEntity& e, int index, const WorldPoint& p);

} // namespace surfdrain
