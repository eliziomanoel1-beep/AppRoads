#pragma once

// Drenagem (DNIT IPR-736): bueiros como objetos paramétricos de civil.
// O bueiro é UM objeto (CivilEntity, Kind::Culvert) guardado no desenho como um item próprio
// (Document::civilData, "Culvert - nome.xml", coleção InfoModelDrainage dentro de um LandXML).
// Dele saem a planta (contornos, eixo, rótulo), os sólidos 3D (tubos, berço, bocas, pelo
// Open CASCADE) e a verificação (recobrimento, classe do tubo pela altura de aterro).
// As dimensões vêm do catálogo resources/drainage/dnit_ipr736_oac.json (Emendas 3 e 4).
#include "CivilEntity.h"
#include "LandXml.h"

#include <QByteArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>

#include <cmath>
#include <array>
#include <functional>
#include <map>
#include <limits>
#include <vector>

namespace surfdrain { struct Device; }

namespace drainage {

// Nome da coleção no LandXML do item (o Civil 3D não conhece: fica fora do "Exportar para o Civil 3D").
inline const QString kCollection = QStringLiteral("InfoModelDrainage");
inline const QString kLayer = QStringLiteral("IM-DRAI-CULV");
inline const QString kLayerText = QStringLiteral("IM-DRAI-CULV-TEXT");
inline const QString kLayerHead = QStringLiteral("IM-DRAI-CULV-HEAD");
inline const QString kLayerSample = QStringLiteral("IM-DRAI-SAMP");         // sample lines dos bueiros
inline const QString kLayerSection = QStringLiteral("IM-DRAI-SECT");          // vistas das seções
inline const QString kLayerSectionGrid = QStringLiteral("IM-DRAI-SECT-GRID");
inline const QString kLayerSectionGround = QStringLiteral("IM-DRAI-SECT-EG"); // terreno (tracejado)
inline const QString kLayerSectionExc = QStringLiteral("IM-DRAI-SECT-EXC"); // escavação do canal
inline const QString kLayerSectionRoad = QStringLiteral("IM-DRAI-SECT-ROAD"); // plataforma e saia do aterro

// Catálogo DNIT (lido uma vez do recurso :/drainage/dnit_ipr736_oac.json).
const QJsonObject& catalog();

// Bueiro de concreto: tubular (BSTC, BDTC, BTTC) ou celular (BSCC, BDCC, BTCC).
struct Culvert
{
    QString name;
    QString shape = QStringLiteral("pipe"); // pipe (tubular) | box (celular)
    int lines = 1;                         // 1 simples, 2 duplo, 3 triplo (linhas de tubo ou células)
    int dn = 100;                          // tubular: diâmetro nominal (cm): 60, 80, 100, 120, 150
    int width = 200, height = 200;         // celular: vão x altura internos de cada célula (cm)
    QString build = QStringLiteral("precast"); // celular: precast (aduelas) | cast (moldado in loco)
    QString bedding = QStringLiteral("concrete");  // concrete | granular
    QString install = QStringLiteral("embankment"); // embankment (aterro) | trench (vala)
    int soil = 19;                         // peso específico do solo (kN/m³): 19 ou 21
    QString inletHead = QStringLiteral("BNAR");  // boca de montante: BNAR, BNAA, BEAA ou vazio
    QString outletHead = QStringLiteral("BNAR"); // boca de jusante
    bool dissipator = false;               // dissipador de energia (DEB) encaixado na boca de jusante (BNAA/BEAA)
    QString alignmentFile, alignment;      // alinhamento (item do desenho) e nome
    double station = 0.0;                  // estaca do cruzamento (m)
    double skew = 0.0;                     // esconsidade (graus; 0 = perpendicular ao eixo)
    double lengthLeft = 10.0, lengthRight = 10.0; // do eixo até as pontas (m, na horizontal)
    double invertLeft = 0.0, invertRight = 0.0;   // cota da geratriz inferior interna nas pontas
    // Guardados ao criar/editar (o objeto se desenha sem precisar do alinhamento):
    WorldPoint axis;                       // ponto do eixo na estaca
    double axisDirection = 0.0;            // direção do alinhamento na estaca (rad)
    double gradeZ = std::numeric_limits<double>::quiet_NaN(); // greide na estaca (NaN = sem greide)
    QString surfaceFile;                   // superfície usada para as cotas (opcional)
    QString roadSurfaceFile;               // superfície da pista (datum/topo) no lugar do greide, para o aterro sobre o bueiro
    // Hidrologia e hidráulica (IPR-715, IPR-724 e IN DNIT 08/2026):
    double flowDesign = 0.0;               // vazão do TR de projeto (m³/s; 0 = não informada)
    double flowCheck = 0.0;                // vazão do TR de verificação (m³/s; 0 = não informada)
    int roadClassWeight = 0;               // IN 08/2026, tabela 1: III e IV = 0, II = 1, 0/IA/IB = 3
    int occupation = 0;                    // ocupação a jusante: 0 inexistente, 1 esparsa (rural), 2 urbana
    double manningN = 0.015;               // concreto (IPR-724)
    QString style;                         // estilo do objeto (vazio = Standard)

    bool isBox() const { return shape == QLatin1String("box"); }
    QString family() const;                // BSTC / BDTC / BTTC / BSCC / BDCC / BTCC
    QString section() const;               // "100" ou "200x200"
    QString code() const { return family() + QLatin1Char(' ') + section(); }
    double rise() const;                   // altura interna (m): DN ou H
    double span() const;                   // largura interna de uma linha (m): DN ou B
    double outerRise() const;              // altura externa (m) com as paredes (celular: e do tipo de aterro)
    double length() const { return lengthLeft + lengthRight; }
    // Direção do bueiro (da ponta esquerda para a direita, rad) e as pontas em planta.
    double direction() const;
    WorldPoint leftEnd() const;
    WorldPoint rightEnd() const;
    QString upstream = QStringLiteral("left"); // lado de montante (entrada): left | right do eixo
    bool leftIsInlet() const { return upstream != QLatin1String("right"); }
    double inletInvert() const { return leftIsInlet() ? invertLeft : invertRight; }
    double outletInvert() const { return leftIsInlet() ? invertRight : invertLeft; }
    double slope() const;                  // m/m (positiva)
    double invertAtAxis() const;
};

// Dimensões do tubo (DE e espessura), em metros. Por enquanto as da classe PA4 (as dos desenhos).
double outerDiameter(int dn);
double wallThickness(int dn);
// DNs que existem no catálogo para 1, 2 ou 3 linhas.
std::vector<int> diameters(int lines);
// Afastamento (m) entre eixos de tubos vizinhos: DE + 30 cm.
double lineSpacing(int dn);

// Bueiro celular: seções do álbum (Emenda 4) e a linha da tabela (espessura e consumos por metro)
// para o tipo de aterro 1..7.
std::vector<QString> boxSections(int lines, const QString& build);
QJsonObject boxRow(const Culvert& c, int fillType);
int boxFillType(double fill);              // 1..7 (0 se abaixo de 0,50 m; 8 se acima de 15 m)

// Verificação estrutural do bueiro (altura de aterro, classe, recobrimento mínimo).
struct Check
{
    bool hasGrade = false;
    double fill = 0.0;         // altura de aterro sobre o bueiro (greide - topo externo), m
    double minCover = 1.0;     // recobrimento mínimo: tubos 1,00 m (desenhos 6.3); celulares 0,50 m
    double raise = 0.0;        // quanto o greide precisa subir para atender (m)
    QString pipeClass;         // tubos: PA1..PA4, ESP (especial) ou vazio
    int fillType = 0;          // celulares: tipo de aterro 1..7
    double slab = 0.0;         // celulares: espessura das lajes e paredes do tipo (m)
    bool ok = false;
    QStringList notes;         // avisos (berço, dentes, boca, tabela)
    QString status() const;    // "Atende" / "Não atende" / "Sem greide"
};
Check check(const Culvert& c);

// ---------------------------------------------------------------- Tempo de recorrência (IN DNIT 08/2026)
// Pesos da tabela 1 (classe da rodovia, altura do aterro, ocupação a jusante) e a classe da tabela 2.
struct ReturnPeriod
{
    int roadWeight = 0, fillWeight = 0, occupationWeight = 0;
    int sum() const { return roadWeight + fillWeight + occupationWeight; }
    int cls = 1;               // I, II, III
    int design = 25;           // TR de dimensionamento como canal (anos)
    int check = 50;            // TR de verificação como orifício (anos)
    double fillHeight = 0.0;   // altura do aterro usada (greide - fundo no eixo), m
};
ReturnPeriod returnPeriod(int roadClassWeight, double fillHeight, int occupation);
ReturnPeriod returnPeriod(const Culvert& c);

// ---------------------------------------------------------------- Hidráulica (IPR-724)
// Dimensionamento como canal com a vazão de projeto (regime crítico: energia específica = altura
// do bueiro; subcrítico: lâmina até 80% da altura; V <= 4,5 m/s no concreto) e verificação com a
// vazão do TR maior (canal ou orifício, c = 0,63), com borda livre mínima de 1 m no aterro.
struct Hydraulic
{
    bool hasFlow = false;      // vazão de projeto informada
    double qc = 0.0;           // vazão crítica do bueiro (todas as linhas), m³/s
    double ic = 0.0;           // declividade crítica (m/m)
    double capacity = 0.0;     // vazão admissível como canal (todas as linhas), m³/s
    bool supercritical = false; // declividade >= crítica
    double depth = 0.0;        // lâmina normal com a vazão de projeto (m; 0 = não achou)
    double velocity = 0.0;     // velocidade com a vazão de projeto (m/s)
    double vmax = 4.5;
    bool designOk = false;
    bool hasCheck = false;     // vazão de verificação informada
    bool orifice = false;      // na verificação trabalha afogado (HW > altura)
    double headwater = 0.0;    // HW: altura d'água a montante sobre o fundo da entrada (m)
    double hwLevel = 0.0;      // cota do nível d'água a montante
    double freeboard = 0.0;    // greide no eixo - nível d'água (m); exigido >= 1 m
    double checkVelocity = 0.0;
    bool checkOk = true;
    bool ok() const { return hasFlow && designOk && checkOk; }
    QStringList notes;
};
Hydraulic hydraulics(const Culvert& c);
QString hydraulicStatus(const Hydraulic& h); // "Atende" / "Não atende" / "Sem vazão"

// Bueiros do álbum que atendem as vazões de um local: cada opção com a verificação estrutural e a
// hidráulica; as que atendem primeiro, da menor seção para a maior (a primeira é a indicada).
struct Option
{
    Culvert culvert;
    Check check;
    Hydraulic hydraulic;
    double area = 0.0;         // área de vazão total (m²)
    bool ok = false;
};
std::vector<Option> sizeOptions(const Culvert& site, bool pipes = true, bool boxes = true);

// Bocas (cabeçalhos): o item do catálogo para o bueiro (vazio se não há).
struct Head
{
    QString code;              // "BNAR 03"
    QString family;            // BNAR, BNAA, BEAA_15...
    QJsonObject dims;          // a, b, c, ... em cm e "consumos"
};
Head headFor(const Culvert& c, const QString& kind);

// Item no desenho (LandXML com a coleção InfoModelDrainage).
// Dissipador de energia DEB (desenho 1.20) que encaixa no bueiro; nulo para celulares.
const surfdrain::Device* dissipatorFor(const Culvert& c);
QByteArray toXml(const Culvert& c);
bool fromXml(const QByteArray& xml, Culvert& c);
bool isDrainage(const QByteArray& xml);
QString fileName(const Culvert& c);

// O objeto no desenho (planta + sólidos + propriedades).
// solids = false: só a planta (prévia das alças, rápida).
std::vector<EntityPtr> entities(const QString& file, const QByteArray& xml, bool solids = true,
                                const std::map<QString, QByteArray>* civil = nullptr);
landxml::Node summary(const QString& file, const QByteArray& xml);
// Recalcula cotas do greide e da superfície (quando há) pelo alinhamento: eixo, direção e greide.
bool locate(Culvert& c, const landxml::Path& path, QString* error = nullptr);
// Com superfície da pista (datum ou topo do corredor): a cota dela no eixo do bueiro substitui o greide.
bool roadLevel(Culvert& c, const landxml::Tin* road);
// Eixo e superfície lidos uma vez e guardados (refeitos quando o conteúdo muda). Não guardar o ponteiro.
const landxml::Path* pathOf(const QString& file, const QByteArray& xml);
const landxml::Tin* tinOf(const QString& file, const QByteArray& xml);
// Memorial de cálculo (HTML) de um bueiro.
QString reportHtml(const Culvert& c);

// ---------------------------------------------------------------- Estudo dos bueiros (tabela)
// Uma linha por estaca de exutório: local, lado de montante, ocupação a jusante e as vazões; o
// programa acha o TR (IN 08/2026), o bueiro indicado e se atende. Guardado no desenho num item
// próprio (fora do LandXML do Civil 3D).
inline const QString kStudyFile = QStringLiteral("Drainage Study.xml");
struct StudyRow
{
    QString alignmentFile;
    double station = 0.0;
    QString upstream = QStringLiteral("left");
    double skew = 0.0;
    double lengthLeft = std::numeric_limits<double>::quiet_NaN();  // NaN: pelo aterro (pé do talude)
    double lengthRight = std::numeric_limits<double>::quiet_NaN();
    int occupation = 0;        // ocupação a jusante (IN 08/2026): 0 nenhuma, 1 esparsa (rural), 2 urbana
    int roadClassWeight = -1;  // peso da classe da rodovia nesta estaca (0, 1 ou 3); -1: a do estudo
    QString surfaceFile;       // terreno desta estaca (vários eixos/levantamentos); vazio: o do estudo
    QString roadSurfaceFile;   // pista desta estaca; vazio: a do estudo
    // Vazões por TR da IN 08/2026 (25, 50, 100 e 200 anos), m³/s; NaN: não informada. O programa
    // escolhe o par (projeto / verificação) pelos pesos da estaca.
    std::array<double, 4> flows{std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::quiet_NaN(),
                                std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::quiet_NaN()};
    double inletInvert = std::numeric_limits<double>::quiet_NaN();  // NaN: do terreno
    double outletInvert = std::numeric_limits<double>::quiet_NaN();
    QString device;            // vazio: o indicado; ou "BDTC 100", "BSCC 200x200"
    QString culvertFile;       // bueiro já implantado desta linha
    QString note;
};
struct Study
{
    int roadClassWeight = 0;   // IN 08/2026: III/IV 0, II 1, 0/IA/IB 3
    double manningN = 0.015;
    QString surfaceFile;
    QString roadSurfaceFile;   // pista (datum/topo) para o aterro; vazio: o greide do alinhamento
    double depth = 0.0;        // fundo abaixo do terreno nas pontas (m), quando lido da superfície
    double halfWidth = 6.0;    // meia plataforma (m) para achar o comprimento pelo aterro
    double fillSlope = 1.5;    // talude do aterro (H:V)
    QString build = QStringLiteral("precast");
    QString heads = QStringLiteral("BNAR"); // bocas dos tubulares (os celulares usam BNAA)
    bool pipes = true, boxes = true;
    std::vector<StudyRow> rows;
};
// Os TR da tabela (IN 08/2026) e a vazão de um TR na linha (NaN quando não informada).
constexpr std::array<int, 4> kStudyReturnPeriods{25, 50, 100, 200};
double studyFlow(const StudyRow& r, int tr);
QByteArray studyToXml(const Study& s);
bool studyFromXml(const QByteArray& xml, Study& s);
// O local da linha como um bueiro (sem dispositivo escolhido): eixo, greide, comprimentos e cotas.
bool siteOf(const Study& s, const StudyRow& r, const std::map<QString, QByteArray>& civil, Culvert& out, QString* error);
// "BDTC 100", "BSCC 200x200" (também "200X200") para o bueiro.
bool applyDevice(const QString& code, Culvert& c);

// ---------------------------------------------------------------- Sample lines e seções dos bueiros
// Um grupo por alinhamento ("<alinhamento> - Bueiros"): uma sample line por bueiro, ao longo do
// eixo do bueiro (com a esconsidade), e uma vista da seção de cada um no ponto escolhido (grade de
// 1 m, terreno tracejado, plataforma, bueiro com as bocas, rótulo tipo/L/i/CM/CJ). Só a definição
// é guardada ("Culvert Sections - nome.xml"); tudo é refeito dos bueiros quando eles mudam.
struct SectionSet
{
    QString name;              // "Eixo - Bueiros"
    QString alignmentFile, surfaceFile;
    bool placed = false;       // vistas já têm um ponto no desenho
    WorldPoint origin;         // canto superior esquerdo da primeira vista
    double scale = 200;        // 1:200 (altura dos textos no papel)
    double extra = 10;         // a sample line passa das pontas do bueiro (m)
    int rows = 6;              // vistas por coluna
    // Greide do canal de cada bueiro (nome do bueiro -> pontos (distância ao longo do bueiro, cota)),
    // desenhado pelo usuário na vista: entre o terreno e ele sai a escavação (hachura marrom-clara).
    std::map<QString, std::vector<std::pair<double, double>>> channels;
};
// Onde fica a vista de cada bueiro no desenho: ponto do desenho <-> (u ao longo do bueiro, cota).
struct SectionFrame
{
    QString culvert;           // nome do bueiro
    double uMin = 0, uMax = 0, zLo = 0, zHi = 0, bx = 0, top = 0;
    WorldPoint toWorld(double u, double z) const { return {bx + (u - uMin), top - (zHi - z)}; }
    double uOf(const WorldPoint& p) const { return p.x - bx + uMin; }
    double zOf(const WorldPoint& p) const { return zHi - (top - p.y); }
    bool contains(const WorldPoint& p) const
    {
        return p.x >= bx - 1e-6 && p.x <= bx + (uMax - uMin) + 1e-6 && p.y <= top + 1e-6 && p.y >= top - (zHi - zLo) - 1e-6;
    }
};
// Área de escavação (m²) entre o terreno (em cima) e o greide do canal (embaixo), e os contornos.
double excavationArea(const std::vector<std::pair<double, double>>& ground, const std::vector<std::pair<double, double>>& channel,
                      std::vector<std::vector<std::pair<double, double>>>* loops = nullptr);
bool isSections(const QByteArray& xml);
QString sectionsFile(const SectionSet& s);
QByteArray sectionsToXml(const SectionSet& s);
bool sectionsFromXml(const QByteArray& xml, SectionSet& s);
std::vector<Culvert> culvertsOn(const QString& alignmentFile, const std::map<QString, QByteArray>& civil);
bool sampleLine(const Culvert& c, double extra, WorldPoint& a, WorldPoint& b);
std::vector<EntityPtr> sectionEntities(const QString& file, const QByteArray& xml, const std::map<QString, QByteArray>* civil,
                                       std::vector<SectionFrame>* frames = nullptr);

// ---------------------------------------------------------------- Alças (grips) do bueiro
// 0 ponta esquerda e 1 ponta direita (comprimento, na mesma direção), 2 meio (arrasta ao longo da
// rodovia: a estaca muda), 3 giro (encaixa nas esconsidades do álbum: 0, ±15, ±30, ±45°; as bocas
// trocam para a BEAA do ângulo). O objeto se refaz do seu LandXML (CivilEntity::source); o
// alinhamento e a superfície vêm do desenho pelo "provider".
using CivilProvider = std::function<const std::map<QString, QByteArray>*()>;
void setCivilProvider(CivilProvider provider);
void grips(const CivilEntity& e, std::vector<WorldPoint>& out);
// Forma das alças: setas nas pontas (comprimento), seta dupla no meio (mover pela rodovia), girar.
void gripShapes(const CivilEntity& e, std::vector<Entity::GripShape>& out);
// Para o Civil 3D: o bueiro como rede de tubulação LandXML (<PipeNetwork>: uma tubulação por linha,
// com estruturas nulas nas pontas e as cotas de fundo), diâmetros na unidade "perMeter" (1000 = mm).
QByteArray civil3dNetwork(const QByteArray& culvertXml, double perMeter);
bool moveGrip(CivilEntity& e, int index, const WorldPoint& p);
std::vector<double> albumSkews();
// Nome automático ("BSTC 100 Est 12 + 5.00"): segue a estaca quando o bueiro muda.
QString autoName(const Culvert& c);

} // namespace drainage
