#pragma once

#include "Document.h"

#include <QByteArray>
#include <QString>
#include <QStringList>

// Arquivo DXF (formato de troca do AutoCAD), o formato nativo do AppRoads.
// Grava em DXF R2000 (AC1015), que o AutoCAD e o Civil 3D abrem direto.
// Lê DXF ASCII de qualquer versão (R12 a 2018).

struct DxfDrawing
{
    DocTables tables;
    std::vector<EntityPtr> entities;
    double ltscale = 1.0;
    QStringList warnings; // o que não foi possível ler (ex.: tipos de objeto ainda não suportados)
};

bool readDxfData(const QByteArray& data, DxfDrawing& out, QString* error);
bool readDxfFile(const QString& path, DxfDrawing& out, QString* error);

// Versões de DXF para gravar (SAVEAS e OPTIONS > Open and Save), como no AutoCAD.
enum class DxfVersion { R2018, R2013, R2010, R2007, R2004, R2000, R12 };
QString dxfVersionLabel(DxfVersion v);        // "AutoCAD 2018 DXF"
QString dxfVersionCode(DxfVersion v);         // "AC1032"
std::vector<DxfVersion> dxfVersions();
// Versão padrão de gravação (OPTIONS); 2018 se nada foi escolhido.
DxfVersion dxfDefaultVersion();
void setDxfDefaultVersion(DxfVersion v);

QByteArray writeDxfData(const Document& doc, DxfVersion version = DxfVersion::R2018);
QByteArray writeDxfR12(const Document& doc); // DxfR12.cpp
bool writeDxfFile(const QString& path, const Document& doc, QString* error);
bool writeDxfFile(const QString& path, const Document& doc, QString* error, DxfVersion version);
// Para o Civil 3D: grava também as bocas e berços dos bueiros como MESH (os tubos vão no LandXML,
// como rede de tubulação). Vale até ser desligado.
void setDxfCulvertSolids(bool on);
// WBLOCK: grava só estes objetos (já no lugar certo, base em 0,0) num DXF novo,
// com os layers, tipos de linha e blocos que eles usam.
bool writeEntitiesDxfFile(const QString& path, const Document& source, const std::vector<EntityPtr>& entities,
                          QString* error);
