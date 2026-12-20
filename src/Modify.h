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
    // Polilinha aberta + linha/arco: "first" é a polilinha já unida com tudo; o outro objeto sai.
    bool removeSecond = false;
    bool polyIsSecond = false; // a polilinha era o segundo objeto clicado
};
// Dois objetos lineares (linha ou segmento de polilinha). Se forem dois
// segmentos vizinhos da mesma polilinha, a polilinha é ajustada.
// ModifyCorner.cpp: linhas, arcos, círculos e polilinhas (trechos retos ou em arco).
CornerResult fillet(const Entity& e1, const WorldPoint& pick1, const Entity& e2, const WorldPoint& pick2,
                    double radius, bool sameEntity, bool trim = true);
// angle (radianos): método Distância + Ângulo (d2 é calculado).
CornerResult chamfer(const Entity& e1, const WorldPoint& pick1, const Entity& e2, const WorldPoint& pick2,
                     double d1, double d2, bool sameEntity, bool trim = true, std::optional<double> angle = std::nullopt);
// Opção Polyline: todos os cantos entre trechos retos (nulo se nenhum). tooShort = cantos que não couberam.
std::shared_ptr<PolylineEntity> cornerPolyline(const PolylineEntity& p, bool isFillet, double a, double b,
                                               std::optional<double> angle, int& done, int& tooShort);

// STRETCH: move os vértices dentro da janela. Nulo se o objeto não é afetado.
std::shared_ptr<Entity> stretch(const Entity& e, const Box& window, double dx, double dy);

// ---- ModifyEdit.cpp: BREAK, JOIN, LENGTHEN, REVERSE, PEDIT, OVERKILL

// Elipse ou spline como polilinha bem dividida (nulo para outros tipos).
std::shared_ptr<PolylineEntity> curveToPolyline(const Entity& e);

// BREAK: tira o trecho entre p1 e p2 (pontos iguais = só divide em dois).
// Círculo e polilinha fechada: tira de p1 até p2 no sentido anti-horário / dos vértices.
TrimResult breakAt(const Entity& e, const WorldPoint& p1, const WorldPoint& p2);

// JOIN: list[0] é o objeto de origem. Linhas na mesma reta viram uma linha, arcos
// do mesmo círculo viram um arco (ou círculo), o resto vira polilinha pelas pontas.
struct JoinResult
{
    bool ok = false;
    QString error;
    std::shared_ptr<Entity> joined;
    std::vector<size_t> used; // índices da lista que entraram (inclui o 0)
};
JoinResult join(const std::vector<const Entity*>& list);

// Comprimento de um objeto (negativo se não tiver).
double curveLength(const Entity& e);
// LENGTHEN: muda o comprimento pela ponta mais perto do clique (delta pode ser negativo).
std::shared_ptr<Entity> lengthen(const Entity& e, const WorldPoint& pick, double delta, QString* error = nullptr);
// Muda o ângulo incluído do arco pela ponta mais perto do clique (radianos).
std::shared_ptr<Entity> lengthenAngle(const Entity& e, const WorldPoint& pick, double deltaAngle, QString* error = nullptr);

// REVERSE: inverte o sentido (linha, polilinha, spline). Nulo se não der.
std::shared_ptr<Entity> reversed(const Entity& e);

// PEDIT: Ajustar (arcos pelos vértices), Spline (curva suave) e Desfazer curvas.
std::shared_ptr<PolylineEntity> fitPolyline(const PolylineEntity& p);
std::shared_ptr<PolylineEntity> splinePolyline(const PolylineEntity& p);
std::shared_ptr<PolylineEntity> asPolyline(const Entity& e); // linha / arco / polilinha

// OVERKILL: chave da geometria + propriedades (vazia = não compara).
QString duplicateKey(const Entity& e, double tolerance);

} // namespace modify
