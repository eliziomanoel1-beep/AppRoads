#pragma once

#include <QString>

#include <cmath>

// Unidades do desenho (UNITS), como no AutoCAD: tipo e precisão de comprimento
// (LUNITS/LUPREC), de ângulo (AUNITS/AUPREC), sentido (ANGDIR), direção do zero
// (ANGBASE) e unidade de inserção (INSUNITS). Ficam no cabeçalho do DXF.
struct DrawingUnits
{
    int lunits = 2;       // 1 Científico, 2 Decimal, 3 Engenharia, 4 Arquitetônico, 5 Fracionário
    int luprec = 4;       // casas (ou 1/2^n no fracionário)
    int aunits = 0;       // 0 Graus decimais, 1 Graus/min/seg, 2 Grados, 3 Radianos, 4 Topográfico (rumo)
    int auprec = 0;
    bool clockwise = false; // ANGDIR
    double angbase = 0.0;   // ANGBASE, radianos (0 = Leste)
    int insunits = 6;       // 6 = metros

    bool operator==(const DrawingUnits& o) const
    {
        return lunits == o.lunits && luprec == o.luprec && aunits == o.aunits && auprec == o.auprec
               && clockwise == o.clockwise && std::abs(angbase - o.angbase) < 1e-12 && insunits == o.insunits;
    }
};

namespace units {

// Unidades do desenho aberto (usadas pelas mensagens de medição e pela barra de status).
const DrawingUnits& current();
void setCurrent(const DrawingUnits& u);

QString formatLength(double value, const DrawingUnits& u);
QString formatLength(double value);
// Ângulo em radianos, como valor (sem direção do zero).
QString formatAngle(double radians, const DrawingUnits& u);
QString formatAngle(double radians);
// Direção (ângulo no plano XY): conta a partir de ANGBASE, no sentido de ANGDIR.
QString formatDirection(double radians, const DrawingUnits& u);
QString formatDirection(double radians);

QString lengthTypeName(int lunits);
QString angleTypeName(int aunits);
QString insUnitsName(int insunits);
int insUnitsCount();

} // namespace units
