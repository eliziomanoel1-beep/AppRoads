#pragma once

#include "Geometry.h"

#include <vector>

// Acha a área fechada em volta de um ponto (como o "clicar dentro" do HATCH
// do AutoCAD), a partir das linhas do desenho: linhas soltas, polilinhas,
// círculos e arcos que se cruzam também formam contornos.
//
// Devolve os contornos: o primeiro é o de fora e os outros são as ilhas
// (objetos fechados inteiros dentro da área). Vazio se o ponto não estiver
// dentro de uma área fechada.
std::vector<std::vector<WorldPoint>> findBoundary(const std::vector<Segment>& segments, const WorldPoint& point);

// Área de um contorno (positiva se anti-horário).
double signedArea(const std::vector<WorldPoint>& loop);
bool pointInLoop(const std::vector<WorldPoint>& loop, const WorldPoint& p);

class Entity;
class HatchEntity;
#include <functional>
#include <memory>
#include <QtGlobal>

// Contorno de um objeto fechado (polilinha fechada ou círculo) para hachura.
// Vazio se o objeto não for fechado.
std::vector<WorldPoint> closedLoopOf(const Entity& e);

// Hachura associativa: refaz os contornos a partir dos objetos do contorno
// (lookup devolve o objeto atual de cada id, ou nulo se foi apagado).
// Devolve false se não deu (contorno apagado ou aberto): a hachura deixa de ser associativa.
bool rebuildHatchBoundary(HatchEntity& hatch, const std::function<std::shared_ptr<const Entity>(quint64)>& lookup,
                          const std::vector<std::shared_ptr<const Entity>>& before);
