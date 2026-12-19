#pragma once

// Desenho paramétrico, como no AutoCAD: restrições geométricas (coincidente,
// paralelo, perpendicular, horizontal, vertical, tangente, igual, concêntrico,
// colinear, simétrico, fixo) e de cota (horizontal, vertical, alinhada, angular,
// raio, diâmetro) entre linhas, polilinhas, círculos e arcos. Um resolvedor
// numérico ajusta os objetos para que todas as restrições valham.

#include "Entity.h"

#include <QCoreApplication>
#include <QString>

#include <functional>
#include <map>
#include <optional>
#include <set>
#include <vector>

namespace gc {

// Um ponto de um objeto: início, fim, centro, meio ou vértice k de uma polilinha.
enum class PointKind { Start, End, Center, Mid, Vertex };
struct PointRef
{
    quint64 id = 0;
    PointKind kind = PointKind::Start;
    int index = 0; // vértice da polilinha
    bool operator==(const PointRef&) const = default;
};

// Uma curva: linha, círculo, arco ou o segmento k de uma polilinha (-1 = objeto inteiro).
struct CurveRef
{
    quint64 id = 0;
    int segment = -1;
    bool operator==(const CurveRef&) const = default;
};

enum class Kind {
    // Geométricas
    Coincident,     // 2 pontos
    PointOnCurve,   // ponto + curva (coincidente com um objeto)
    Collinear,      // 2 linhas
    Concentric,     // 2 círculos/arcos
    Fix,            // ponto ou curva
    Parallel,       // 2 linhas
    Perpendicular,  // 2 linhas
    Horizontal,     // linha ou 2 pontos
    Vertical,       // linha ou 2 pontos
    Tangent,        // linha/círculo/arco + círculo/arco
    Symmetric,      // 2 pontos ou 2 curvas + linha de simetria
    Equal,          // 2 linhas (comprimento) ou 2 círculos/arcos (raio)
    // De cota
    DimHorizontal,  // 2 pontos
    DimVertical,    // 2 pontos
    DimAligned,     // 2 pontos
    DimAngular,     // 2 linhas ou um arco
    DimRadius,      // círculo/arco
    DimDiameter     // círculo/arco
};

bool isDimensional(Kind k);
QString kindName(Kind k);   // nome do comando (GCPARALLEL, DCRADIUS...)
QString kindLabel(Kind k);  // nome para mostrar (traduzido)

struct Constraint
{
    Kind kind = Kind::Coincident;
    std::vector<PointRef> points;
    std::vector<CurveRef> curves;  // Symmetric: a linha de simetria é a última
    std::vector<double> data;      // Fix: valores guardados
    int sign = 1;                  // lado/sentido escolhido na criação
    // Cotas
    QString name;                  // d1, rad1, dia1, ang1
    QString expression;            // "10" ou "d1*2"
    double value = 0.0;            // em metros; ângulos em graus
    double offset = 0.0;           // posição da linha de cota (metros) ou ângulo do raio
    bool operator==(const Constraint&) const = default;
};

// Parâmetro do usuário (gerenciador PARAMETERS).
struct UserParam
{
    QString name;
    QString expression;
    double value = 0.0;
    bool operator==(const UserParam&) const = default;
};

// Os objetos que podem ter restrições.
bool supported(const Entity& e);
// A geometria do objeto como lista de números (a mesma ordem que o resolvedor usa).
std::vector<double> variables(const Entity& e);
// Os objetos que a restrição usa.
std::set<quint64> entityIds(const Constraint& c);
// A restrição ainda faz sentido com estes objetos (existem, são do tipo certo...)?
bool valid(const Constraint& c, const std::function<EntityPtr(quint64)>& get);

// Posição de um ponto e de uma curva no objeto.
std::optional<WorldPoint> pointOf(const Entity& e, const PointRef& r);
bool lineOf(const Entity& e, int segment, WorldPoint& a, WorldPoint& b);
bool circleOf(const Entity& e, WorldPoint& center, double& radius);

// Valor medido agora (para criar uma cota com o valor atual).
double measure(const Constraint& c, const std::function<EntityPtr(quint64)>& get);
// Ajusta sign (lado da tangente, sentido da cota...) pela geometria atual.
void orient(Constraint& c, const std::function<EntityPtr(quint64)>& get);

// ---- parâmetros: avalia as expressões (cotas e parâmetros do usuário). Devolve
// falso com error preenchido se alguma expressão não dá um número.
bool evaluate(std::vector<Constraint>& list, std::vector<UserParam>& params, QString* error = nullptr);
QString nextName(const std::vector<Constraint>& list, const std::vector<UserParam>& params, Kind kind);
bool validName(const QString& name);

// ---- resolvedor
struct SolveResult
{
    bool ok = true;                           // todas as restrições satisfeitas
    std::map<quint64, EntityPtr> changed;     // objetos que precisaram mudar
};
// weight(id, var): quanto custa mexer na variável (1 = normal; grande = quase fixa;
// 1e9 ou mais = presa).
SolveResult solve(const std::vector<Constraint>& list, const std::function<EntityPtr(quint64)>& get,
                  const std::function<double(quint64, int)>& weight);
// Só as restrições ligadas (direta ou indiretamente) a estes objetos.
std::vector<Constraint> component(const std::vector<Constraint>& list, const std::set<quint64>& ids);

// ---- AUTOCONSTRAIN: restrições sugeridas para os objetos (sem repetir as que já existem).
std::vector<Constraint> autoConstrain(const std::vector<quint64>& ids, const std::function<EntityPtr(quint64)>& get,
                                      const std::vector<Constraint>& existing, double tolerance,
                                      double angleTolerance);

// ---- desenho na tela (não imprime): barras de restrição e cotas.
struct Badge
{
    quint64 entity = 0;
    int constraint = -1; // índice na lista
    Kind kind = Kind::Coincident;
    WorldPoint anchor;   // perto de onde o ícone fica
};
std::vector<Badge> badges(const std::vector<Constraint>& list, const std::function<EntityPtr(quint64)>& get);

struct DimGraphic
{
    int constraint = -1;
    std::vector<std::pair<WorldPoint, WorldPoint>> lines; // linhas de chamada e de cota
    std::vector<std::pair<WorldPoint, double>> arrows;    // ponta e direção (rad)
    WorldPoint textPos;
    double textAngle = 0.0;
    QString text;                                         // "d1=10.0000"
};
std::vector<DimGraphic> dimGraphics(const std::vector<Constraint>& list, const std::function<EntityPtr(quint64)>& get,
                                    double pixelsPerMeter, int decimals);
// A cota passa a ficar onde o usuário clicou (offset).
void placeDimension(Constraint& c, const std::function<EntityPtr(quint64)>& get, const WorldPoint& at);

// ---- DXF: JSON com ids trocados pelos handles do arquivo.
QString toJson(const std::vector<Constraint>& list, const std::vector<UserParam>& params,
               const std::function<QString(quint64)>& handleOf);
void fromJson(const QString& json, const std::function<quint64(const QString&)>& idOf,
              std::vector<Constraint>& list, std::vector<UserParam>& params);

} // namespace gc
