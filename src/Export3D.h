#pragma once

#include <QByteArray>
#include <QString>

class Document;

// File > Export: formatos 3D para outros programas.
namespace export3d {

// STL binário: sólidos 3D e malhas (superfícies) em triângulos. Devolve quantos triângulos.
int writeStl(const QString& path, const Document& doc, QString* error);
// IFC4 (BIM): sólidos como IfcBuildingElementProxy e superfícies como IfcGeographicElement (terreno).
int writeIfc(const QString& path, const Document& doc, const QString& fileName, QString* error);
// STEP (AP214) com a forma exata dos sólidos (Open CASCADE). -1 se o módulo de STEP não está disponível.
int writeStep(const QString& path, const Document& doc, QString* error);

} // namespace export3d
