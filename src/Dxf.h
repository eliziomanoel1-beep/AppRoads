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

QByteArray writeDxfData(const Document& doc);
bool writeDxfFile(const QString& path, const Document& doc, QString* error);
// WBLOCK: grava só estes objetos (já no lugar certo, base em 0,0) num DXF novo,
// com os layers, tipos de linha e blocos que eles usam.
bool writeEntitiesDxfFile(const QString& path, const Document& source, const std::vector<EntityPtr>& entities,
                          QString* error);
