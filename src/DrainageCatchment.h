#pragma once

// Bacias de contribuição (catchments) da drenagem: objetos inteligentes com o contorno da bacia e o
// talvegue, importados de shapefile (ou de qualquer vetor do GIS). Mostram a área, o comprimento do
// talvegue, o desnível, a declividade, os índices de forma e o tempo de concentração (Kirpich, IPR-715).

#include "Entity.h"

#include <QByteArray>
#include <QString>

#include <map>
#include <vector>

namespace landxml {
struct Tin;
}

namespace drainage {

inline const QString kLayerCatchment = QStringLiteral("IM-DRAI-CTCH");
inline const QString kLayerTalweg = QStringLiteral("IM-DRAI-CTCH-TALW");
inline const QString kLayerCatchmentText = QStringLiteral("IM-DRAI-CTCH-TEXT");

struct Catchment
{
    QString name;
    std::vector<WorldPoint> boundary;       // contorno (sem repetir o primeiro ponto)
    std::vector<WorldPoint> talweg;         // talvegue, da cabeceira ao exutório
    std::vector<double> talwegZ;            // cotas do talvegue (do arquivo; vazio = da superfície)
    std::map<QString, QString> attributes;  // campos do shapefile
};

struct CatchmentSet
{
    QString name;          // "Bacias"
    QString surfaceFile;   // superfície para as cotas do talvegue (opcional)
    std::vector<Catchment> basins;
};

// Números da bacia.
struct CatchmentData
{
    double area = 0, perimeter = 0;      // m², m
    double talwegLength = 0;             // m
    double zHigh = 0, zLow = 0;          // cotas da cabeceira e do exutório (NaN se não há)
    bool hasDrop = false;
    double drop() const { return zHigh - zLow; }
    double slope() const { return talwegLength > 0 ? drop() / talwegLength : 0; } // m/m
    double compactness() const;          // Kc = 0,28 P / raiz(A)
    double formFactor() const;           // Kf = A / L²
    double tcKirpich() const;            // min: 57 (L³/H)^0,385, L em km, H em m
};
CatchmentData catchmentData(const Catchment& b, const landxml::Tin* tin);

bool isCatchments(const QByteArray& xml);
QString catchmentsFile(const CatchmentSet& s);
QByteArray catchmentsToXml(const CatchmentSet& s);
bool catchmentsFromXml(const QByteArray& xml, CatchmentSet& s);
std::vector<EntityPtr> catchmentEntities(const QString& file, const QByteArray& xml, const std::map<QString, QByteArray>* civil);

// Junta cada talvegue à bacia que o contém (a maior parte dos pontos dentro); o mais longo fica.
// O talvegue é virado para terminar no ponto mais baixo (exutório) quando há cotas.
void assignTalwegs(std::vector<Catchment>& basins, const std::vector<std::vector<WorldPoint>>& talwegs,
                   const std::vector<std::vector<double>>& talwegZ);

} // namespace drainage
