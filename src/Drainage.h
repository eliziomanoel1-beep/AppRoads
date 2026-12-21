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
#include <limits>
#include <vector>

namespace drainage {

// Nome da coleção no LandXML do item (o Civil 3D não conhece: fica fora do "Exportar para o Civil 3D").
inline const QString kCollection = QStringLiteral("InfoModelDrainage");
inline const QString kLayer = QStringLiteral("C-DRAI-CULV");
inline const QString kLayerText = QStringLiteral("C-DRAI-CULV-TEXT");
inline const QString kLayerHead = QStringLiteral("C-DRAI-CULV-HEAD");

// Catálogo DNIT (lido uma vez do recurso :/drainage/dnit_ipr736_oac.json).
const QJsonObject& catalog();

// Bueiro tubular de concreto (BSTC, BDTC, BTTC).
struct Culvert
{
    QString name;
    int lines = 1;                         // 1 simples, 2 duplo, 3 triplo
    int dn = 100;                          // diâmetro nominal (cm): 60, 80, 100, 120, 150
    QString bedding = QStringLiteral("concrete");  // concrete | granular
    QString install = QStringLiteral("embankment"); // embankment (aterro) | trench (vala)
    int soil = 19;                         // peso específico do solo (kN/m³): 19 ou 21
    QString inletHead = QStringLiteral("BNAR");  // boca de montante: BNAR, BNAA, BEAA ou vazio
    QString outletHead = QStringLiteral("BNAR"); // boca de jusante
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

    QString family() const;                // BSTC / BDTC / BTTC
    QString code() const { return family() + QLatin1Char(' ') + QString::number(dn); }
    double length() const { return lengthLeft + lengthRight; }
    // Direção do bueiro (da ponta esquerda para a direita, rad) e as pontas em planta.
    double direction() const;
    WorldPoint leftEnd() const;
    WorldPoint rightEnd() const;
    bool leftIsInlet() const { return invertLeft >= invertRight; } // montante = a ponta mais alta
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

// Verificação estrutural do bueiro (altura de aterro, classe, recobrimento mínimo).
struct Check
{
    bool hasGrade = false;
    double fill = 0.0;         // altura de aterro sobre o tubo (greide - geratriz superior externa), m
    double minCover = 1.0;     // recobrimento mínimo (desenhos 6.3): 1,00 m
    double raise = 0.0;        // quanto o greide precisa subir para atender (m)
    QString pipeClass;         // PA1..PA4, ESP (especial) ou vazio
    bool ok = false;
    QStringList notes;         // avisos (berço, dentes, boca, tabela)
    QString status() const;    // "Atende" / "Não atende" / "Sem greide"
};
Check check(const Culvert& c);

// Bocas (cabeçalhos): o item do catálogo para o bueiro (vazio se não há).
struct Head
{
    QString code;              // "BNAR 03"
    QString family;            // BNAR, BNAA, BEAA_15...
    QJsonObject dims;          // a, b, c, ... em cm e "consumos"
};
Head headFor(const Culvert& c, const QString& kind);

// Item no desenho (LandXML com a coleção InfoModelDrainage).
QByteArray toXml(const Culvert& c);
bool fromXml(const QByteArray& xml, Culvert& c);
bool isDrainage(const QByteArray& xml);
QString fileName(const Culvert& c);

// O objeto no desenho (planta + sólidos + propriedades).
std::vector<EntityPtr> entities(const QString& file, const QByteArray& xml);
landxml::Node summary(const QString& file, const QByteArray& xml);
// Recalcula cotas do greide e da superfície (quando há) pelo alinhamento: eixo, direção e greide.
bool locate(Culvert& c, const landxml::Path& path, QString* error = nullptr);
// Memorial de cálculo (HTML) de um bueiro.
QString reportHtml(const Culvert& c);

// Layers do bueiro (cor, ligado), para criar quando faltar.
const std::vector<landxml::LayerSpec>& layers();

} // namespace drainage
