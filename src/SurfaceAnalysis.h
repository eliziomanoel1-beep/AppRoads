#pragma once

#include "Geometry.h"

#include <QByteArray>
#include <QString>

#include <array>
#include <vector>

class QDomElement;
namespace landxml {
struct Tin;
}

// Análise de superfície (como a aba Analysis do Civil 3D): faixas de cota e de declividade com
// uma cor cada, setas de declividade e o caminho da água (gota d'água). As faixas ficam no
// LandXML da superfície (<Feature code="InfoModelAnalysis">); o estilo da superfície diz se
// aparecem (componentes "elevations", "slopes", "slopeArrows").
namespace surfanalysis {

struct Range
{
    double from = 0, to = 0;
    int color = 7; // ACI
};

struct Analysis
{
    std::vector<Range> elevations; // m
    std::vector<Range> slopes;     // %
};

Analysis read(const QDomElement& surface);
Analysis read(const QByteArray& surfaceXml);
QByteArray withAnalysis(const QByteArray& surfaceXml, const Analysis& a);

// Cores (ACI) de n faixas: verde -> amarelo -> vermelho (cotas: azul -> verde -> marrom).
std::vector<int> scheme(int n, bool slopes);
// Faixas de declividade usuais: 0-2, 2-5, 5-10, 10-15, 15-25, 25-50, 50-100, >100 %.
std::vector<Range> defaultSlopeRanges();
// n faixas iguais de lo a hi.
std::vector<Range> equalRanges(double lo, double hi, int n, bool slopes);

struct V3
{
    double x, y, z;
};
// Declividade do triângulo (%), e a direção de descida (unitária, planta).
double slopePercent(const V3& a, const V3& b, const V3& c, WorldPoint* downhill = nullptr);
// Faixa de cada triângulo (-1 = fora de todas).
std::vector<int> classify(const std::vector<V3>& v, const std::vector<std::array<int, 3>>& t, const std::vector<Range>& ranges, bool bySlope);

// Caminho da água a partir de p (descendo pela maior declividade) até um ponto baixo ou a borda.
// pts e zs têm o mesmo tamanho; vazio se p está fora da superfície.
void waterDrop(const landxml::Tin& tin, const WorldPoint& p, std::vector<WorldPoint>& pts, std::vector<double>& zs);

} // namespace surfanalysis
