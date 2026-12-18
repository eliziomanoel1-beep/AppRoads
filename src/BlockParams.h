#pragma once

#include "Geometry.h"

#include <QString>
#include <QStringList>

#include <map>
#include <vector>

// Blocos dinâmicos (como os do AutoCAD): parâmetros dizem o que se pode
// mudar numa inserção (uma distância, um ângulo, uma posição, espelhar,
// estado de visibilidade) e ações dizem o que acontece com os objetos do
// bloco quando o valor muda (mover, esticar, escalar, girar, espelhar,
// repetir em matriz). Tudo nas coordenadas do bloco.

struct BlockParameter
{
    enum class Kind { Point, Linear, Polar, XY, Rotation, Flip, Visibility };

    Kind kind = Kind::Linear;
    QString name;    // "Distance1", "Angle1"... (único no bloco)
    QString label;   // texto mostrado (vazio = nome)
    WorldPoint base; // Point: a posição. Linear/Polar/XY: ponto inicial. Rotation: centro. Flip: início da reta.
    WorldPoint end;  // Linear/Polar: ponto final. XY: canto. Rotation: ponto no raio (ângulo padrão). Flip: fim da reta.

    // Valores permitidos (distâncias em unidades do desenho, ângulos em graus).
    double minValue = 0.0;
    double maxValue = 0.0;   // max <= min: sem limite
    double increment = 0.0;  // 0 = qualquer valor
    std::vector<double> list; // não vazio = só estes valores

    // Visibilidade: nomes dos estados e, para cada estado, os objetos escondidos
    // (índices em BlockDefinition::entities).
    QStringList states;
    std::vector<std::vector<int>> hidden;

    QString displayName() const { return label.isEmpty() ? name : label; }
    bool hasKeyPoint() const { return kind != Kind::Visibility; }
    // Valor padrão (o desenhado no bloco). Linear/Polar: distância; Rotation: graus.
    double defaultDistance() const;
    double defaultAngle() const; // graus, a partir do Este, anti-horário
    // Ajusta um valor aos permitidos (lista, incremento, mínimo e máximo).
    double constrain(double value) const;
};

struct BlockAction
{
    enum class Kind { Move, Stretch, Scale, Rotate, Flip, Array };

    Kind kind = Kind::Move;
    QString name;            // "Stretch1"...
    QString parameter;       // nome do parâmetro
    std::vector<int> entities; // objetos afetados (índices em BlockDefinition::entities)
    WorldPoint frameA, frameB; // Stretch: janela de esticar
    WorldPoint position;     // onde o ícone fica no editor
    double columnSpacing = 1.0; // Array
    double rowSpacing = 1.0;    // Array com XY
};

// Valor de um parâmetro numa inserção.
struct DynValue
{
    double a = 0.0;   // Linear/Polar: distância; XY: dx; Point: E; Rotation: graus; Flip: 0/1
    double b = 0.0;   // Polar: ângulo (graus); XY: dy; Point: N
    QString state;    // Visibility

    bool operator==(const DynValue& o) const { return a == o.a && b == o.b && state == o.state; }
};

using DynValues = std::map<QString, DynValue>; // por nome do parâmetro (maiúsculas)

QString blockParameterKindName(BlockParameter::Kind kind);
QString blockActionKindName(BlockAction::Kind kind);
// Valor padrão de um parâmetro (o desenhado).
DynValue defaultDynValue(const BlockParameter& p);
// Onde fica a alça (grip) do parâmetro com esse valor, nas coordenadas do bloco.
WorldPoint dynGripPoint(const BlockParameter& p, const DynValue& v);
// Valor do parâmetro quando a alça é levada até o ponto (coordenadas do bloco).
DynValue dynValueFromPoint(const BlockParameter& p, const WorldPoint& point, const DynValue& current);
