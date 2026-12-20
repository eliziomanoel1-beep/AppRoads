#pragma once
// Matriz ao longo de um caminho (ARRAYPATH) associativa, como no AutoCAD: os itens
// ficam num bloco "_PathArray_N" refeito sempre que o caminho ou os parâmetros mudam.
// Os objetos de origem ficam no bloco "_PathArraySrc_N"; o caminho guarda uma chave
// (Entity::xinfo "PK=n") e a inserção da matriz guarda os parâmetros (xinfo "AP;...").
#include "Entity.h"

#include <QString>

#include <limits>
#include <optional>
#include <vector>

class Document;

// Caminho como uma sequência de pontos com o comprimento acumulado.
struct PathSamples
{
    std::vector<WorldPoint> pts;
    std::vector<double> acc;
    double length() const { return acc.empty() ? 0.0 : acc.back(); }
    bool closed() const { return pts.size() > 2 && distance(pts.front(), pts.back()) < 1e-9; }
    // Ponto e ângulo da tangente a uma distância do início.
    void at(double s, WorldPoint& p, double& angle) const;
    // Distância ao longo do caminho do ponto dele mais perto de q.
    double project(const WorldPoint& q) const;
};

// Amostra fina do caminho (a mesma na prévia e na matriz pronta).
PathSamples samplePath(const Entity& e);

struct PathArrayParams
{
    QString key;      // chave do caminho (xinfo "PK=" do caminho)
    QString source;   // bloco com os objetos de origem
    bool divide = false;
    int count = 1;
    double spacing = 1.0;
    bool align = true;
    WorldPoint base;  // ponto base dos objetos de origem
    // Direção do início do caminho quando a matriz foi criada (NaN = a atual): girar o
    // caminho gira os itens junto.
    double startAngle = std::numeric_limits<double>::quiet_NaN();

    static std::optional<PathArrayParams> parse(const QString& xinfo);
    QString toString() const;
    double step(const PathSamples& path) const; // distância entre itens
};

// Itens prontos (coordenadas do desenho) com os objetos de origem.
std::vector<EntityPtr> pathArrayItems(const PathSamples& path, const std::vector<EntityPtr>& source,
                                      const PathArrayParams& params, bool includeFirst = true);

bool isPathArray(const Entity& e);
QString pathKeyOf(const Entity& e); // "" se o objeto não é caminho de matriz
// Caminho (no mesmo espaço) com a chave; nulo se apagado.
EntityPtr findArrayPath(const Document& doc, const QString& key, int space);
// Chave nova para um caminho.
QString newPathKey(const Document& doc);
// Inserção igual com o bloco refeito (para a prévia ao puxar as setinhas). Nulo se não dá.
std::shared_ptr<BlockReference> rebuiltPathArray(const Document& doc, const BlockReference& ref,
                                                 const PathArrayParams& params);
// Bloco refeito com os itens atuais (nome igual ao do bloco da matriz).
std::optional<BlockDefinition> pathArrayBlock(const Document& doc, const BlockReference& ref,
                                              const PathArrayParams& params);
