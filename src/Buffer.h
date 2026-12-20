#pragma once
// BUFFER: polígono de distância em volta de pontos, linhas e polígonos (como o Buffer do QGIS).
#include "Geometry.h"

#include <vector>

class Entity;

namespace buffer {

enum class Cap { Round, Flat, Square };
enum class Join { Round, Miter, Bevel };

struct Options {
    double distance = 5.0;  // negativa: encolhe os polígonos fechados
    int segments = 5;       // segmentos por quarto de círculo
    Cap cap = Cap::Round;
    Join join = Join::Round;
    double miterLimit = 2.0;
    bool dissolve = false;  // junta os resultados num só contorno
};

// Contornos fechados do resultado (externos e furos).
std::vector<std::vector<WorldPoint>> compute(const std::vector<const Entity*>& objects, const Options& options);

// Contorno fechado com as voltas redondas como arcos de verdade: devolve os vértices e o
// bulge de cada trecho (0 = reta), para uma polilinha fechada.
void withArcs(const std::vector<WorldPoint>& ring, const std::vector<const Entity*>& objects, const Options& options,
              std::vector<WorldPoint>& points, std::vector<double>& bulges);

}
