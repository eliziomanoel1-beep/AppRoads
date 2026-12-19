#pragma once

#include "Geometry.h"

#include <QString>
#include <QStringList>

// Sistemas de coordenadas: datum (SIRGAS 2000, WGS 84, SAD 69, Córrego Alegre),
// projeção UTM (fusos 1 a 60, N/S) ou LTM (fusos de 1°), conversão entre eles.
namespace geo {

enum class Datum { Sirgas2000, Wgs84, Sad69, CorregoAlegre };
enum class Projection { Utm, Ltm, Geographic };

struct Ellipsoid
{
    double a;
    double f;
};

struct CoordSystem
{
    Datum datum = Datum::Sirgas2000;
    Projection projection = Projection::Utm;
    int zone = 23;                 // UTM: 1 a 60
    bool south = true;             // hemisfério
    double centralMeridian = -45.5; // LTM: meridiano central em graus

    bool operator==(const CoordSystem& o) const
    {
        return datum == o.datum && projection == o.projection && zone == o.zone && south == o.south
               && centralMeridian == o.centralMeridian;
    }
    bool operator!=(const CoordSystem& o) const { return !(*this == o); }
    QString name() const;        // ex.: "SIRGAS 2000 / UTM 23S"
    QString key() const;         // texto para gravar
    static bool fromKey(const QString& key, CoordSystem& out);
    double centralMeridianDeg() const;
    double scaleFactor() const;
    double falseEasting() const;
    double falseNorthing() const;
};

QString datumName(Datum d);
QStringList datumNames();
Ellipsoid ellipsoid(Datum d);

// Projeção transversa de Mercator (séries de Krüger, precisão de milímetros no fuso).
void tmForward(const Ellipsoid& el, double lon0Deg, double k0, double fe, double fn, double latDeg, double lonDeg,
               double& east, double& north);
void tmInverse(const Ellipsoid& el, double lon0Deg, double k0, double fe, double fn, double east, double north,
               double& latDeg, double& lonDeg);

// Troca de datum (latitude/longitude em graus), por translação geocêntrica (parâmetros do IBGE).
void convertDatum(Datum from, Datum to, double& latDeg, double& lonDeg);

// Coordenadas do sistema <-> latitude/longitude (no datum do sistema).
void toGeographic(const CoordSystem& cs, const WorldPoint& p, double& latDeg, double& lonDeg);
WorldPoint fromGeographic(const CoordSystem& cs, double latDeg, double lonDeg);
// De um sistema para outro (troca de datum e de fuso/projeção).
WorldPoint transform(const CoordSystem& from, const CoordSystem& to, const WorldPoint& p);

int utmZoneFor(double lonDeg);
double ltmCentralMeridianFor(double lonDeg);
// 23°32'51,123"S
QString formatDms(double deg, bool latitude, int decimals = 3);
// Aceita 23.5, -23,5, 23 32 51.1 S, 23°32'51,1"S...
bool parseAngle(const QString& text, double& deg);

} // namespace geo
