#pragma once

#include <QString>
#include <QStringList>

class Document;
struct DxfDrawing;

// Arquivo nativo do InfoModel 3D (.im3d): um ZIP com
//   desenho.dxf      o 2D completo (layers, cotas, blocos, configurações) e os sólidos (MESH + forma exata)
//   solidos/N.brep   a forma exata de cada sólido 3D (Open CASCADE)
//   civil/*.xml      alinhamentos, perfis, superfícies... em LandXML
//   projeto.json     formato, versão, pasta do projeto
namespace im3d {

bool isIm3dPath(const QString& path);
bool writeFile(const QString& path, const Document& doc, const QString& projectFolder, QString* error);
bool readFile(const QString& path, DxfDrawing& out, QString* projectFolder, QString* error);
// O que o DXF não guarda neste desenho (vazio = DXF guarda tudo).
QStringList dxfLosses(const Document& doc);

} // namespace im3d
