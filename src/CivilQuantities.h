#pragma once

// Volumes entre superfícies (VOLUMESDASHBOARD), materiais do corredor por estaca com a ordenada de
// Brückner (COMPUTEMATERIALS), quantitativos do desenho (QUANTITYTAKEOFF) e verificações de
// projeto (DESIGNCHECKS: raio mínimo, rampa máxima, K mínimo das curvas verticais, redes de tubulação,
// seções do corredor sem encontro com o terreno).

#include <QByteArray>
#include <QString>

#include <map>
#include <vector>

namespace landxml {
struct Tin;
}
namespace corridor {
struct Result;
}

namespace quantities {

// ---------------------------------------------------------------- Volumes entre superfícies
struct Volume
{
    double cut = 0, fill = 0; // m³ (já com os fatores)
    double area = 0;          // área comum às duas superfícies (m²)
    double step = 0;          // espaçamento da malha usada
};
// Comparação - base: abaixo da base é corte, acima é aterro. step 0 = automático (até ~250 mil pontos).
Volume surfaceVolume(const landxml::Tin& base, const landxml::Tin& comparison, double cutFactor = 1, double fillFactor = 1, double step = 0);

// ---------------------------------------------------------------- Materiais do corredor
struct MaterialRow
{
    double sta = 0;
    double cutArea = 0, fillArea = 0, pavArea = 0;  // m²
    double cutVol = 0, fillVol = 0, pavVol = 0;     // m³ desde a seção anterior
    double cumCut = 0, cumFill = 0, cumPav = 0;     // acumulados
    double mass = 0;                                // ordenada de Brückner: corte - aterro × fator
};
// fillFactor: fator de homogeneização (volume de corte necessário por m³ de aterro compactado).
std::vector<MaterialRow> materials(const corridor::Result& r, double fillFactor = 1.0);

// ---------------------------------------------------------------- Quantitativos
struct Quantity
{
    QString category, item;
    double quantity = 0;
    QString unit;
};
std::vector<Quantity> takeoff(const std::map<QString, QByteArray>& civil);

// ---------------------------------------------------------------- Verificações de projeto
struct Criteria
{
    double speed = 80;    // km/h (vale para alinhamentos sem superelevação definida)
    double emax = 8;      // %
    double maxGrade = 6;  // %
    double minGrade = 0;  // % (0 = não verifica)
    bool corridors = true; // recalcula os corredores (pode demorar)
};
struct Issue
{
    QString object, where, message;
};
// Distância de visibilidade de parada (DNIT): 0.7 V + V² / (255 f).
double stoppingSight(double speed);
double minKCrest(double speed); // S² / 412
double minKSag(double speed);   // S² / (120 + 3.5 S)
std::vector<Issue> designChecks(const std::map<QString, QByteArray>& civil, const Criteria& c);

} // namespace quantities
