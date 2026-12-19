#pragma once

#include "Document.h"
#include "Dxf.h"

#include <QByteArray>

// Copiar e colar objetos (COPYCLIP, COPYBASE, PASTECLIP, PASTEORIG, PASTEBLOCK).
// Os objetos vão para a área de transferência do Windows como DXF, com o ponto
// base; assim dá para colar em outro desenho (ou em outra janela do AppRoads)
// com as mesmas coordenadas.
namespace clipboard {

inline const char* kMime = "application/x-approads-dxf";
inline const char* kBaseMime = "application/x-approads-base";

struct Data
{
    QByteArray dxf;
    WorldPoint base;
    // Colado do AutoCAD com sólidos 3D: o SAT (DXF 2010) e as malhas, feitos pelo conversor.
    QByteArray satDxf;
    QByteArray meshDxf;
};

// Objetos escolhidos (com os layers e blocos que usam) como DXF.
Data copy(const Document& doc, const std::vector<quint64>& ids, std::optional<WorldPoint> base = std::nullopt);

// Cola no desenho, deslocando de (to - base). Layers e blocos que faltam entram
// junto. asBlock: tudo vira um bloco novo inserido no ponto. Devolve os ids novos.
std::vector<quint64> paste(Document& doc, const Data& data, const WorldPoint& to, bool asBlock, QString* error = nullptr);

} // namespace clipboard
