#pragma once

#include "Entity.h"

#include <QString>

#include <memory>
#include <optional>
#include <vector>

// Geometria dos comandos de edição do AutoCAD: TRIM, EXTEND, OFFSET, FILLET,
// CHAMFER e STRETCH. Funções puras (não mexem no documento).
namespace modify {

// Pedaço simples de um objeto: segmento de reta ou arco (círculo = arco de 2π).
struct Prim
{
    bool isArc = false;
    WorldPoint a, b;          // segmento
    WorldPoint c;             // arco: centro
    double r = 0.0;
    double start = 0.0;       // anti-horário
    double sweep = 0.0;
};

// Pedaços de um objeto, para servir de aresta de corte / limite.
void primitives(const Entity& e, std::vector<Prim>& out, double pixelsPerMeter);

using EntityList = std::vector<std::shared_ptr<Entity>>;

struct TrimResult
{
    bool ok = false;      // falso = nada foi feito (veja error)
    EntityList pieces;    // o que sobra (vazio = o objeto todo é apagado)
    QString error;
};
// Corta a parte do objeto onde se clicou, entre as arestas mais próximas.
// Sem nenhuma aresta cruzando, o objeto todo é apagado (como o TRIM do AutoCAD).
TrimResult trim(const Entity& target, const WorldPoint& pick, const std::vector<Prim>& edges);

// Estende a ponta mais próxima do clique até a primeira aresta que encontrar.
std::shared_ptr<Entity> extend(const Entity& target, const WorldPoint& pick, const std::vector<Prim>& edges);

// Cópia paralela a uma distância, do lado do ponto dado. Nulo se não der.
std::shared_ptr<Entity> offset(const Entity& e, double distance, const WorldPoint& side);
// Distância do ponto ao objeto (para OFFSET "Através"). Negativo se não suportado.
double offsetDistance(const Entity& e, const WorldPoint& through);

struct CornerResult
{
    bool ok = false;
    QString error;
    std::shared_ptr<Entity> first;   // primeiro objeto ajustado
    std::shared_ptr<Entity> second;  // segundo (nulo se for o mesmo objeto)
    std::shared_ptr<Entity> joint;   // arco (FILLET) ou linha (CHAMFER); nulo se raio/distância 0
};
// Dois objetos lineares (linha ou segmento de polilinha). Se forem dois
// segmentos vizinhos da mesma polilinha, a polilinha é ajustada.
CornerResult fillet(const Entity& e1, const WorldPoint& pick1, const Entity& e2, const WorldPoint& pick2,
                    double radius, bool sameEntity);
CornerResult chamfer(const Entity& e1, const WorldPoint& pick1, const Entity& e2, const WorldPoint& pick2,
                     double d1, double d2, bool sameEntity);

// STRETCH: move os vértices dentro da janela. Nulo se o objeto não é afetado.
std::shared_ptr<Entity> stretch(const Entity& e, const Box& window, double dx, double dy);

} // namespace modify
