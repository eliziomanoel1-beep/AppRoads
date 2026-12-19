#pragma once

#include "Entity.h"
#include "Properties.h"

#include <QString>
#include <vector>

struct DxfDrawing;

// Referências externas (XREF): um bloco cujo conteúdo vem de outro arquivo DXF.
// Os layers do arquivo entram como "NOME|layer" e os blocos dele como "NOME|bloco".
namespace xref {

// Caminho guardado -> arquivo real (absoluto, relativo ao desenho ou na mesma pasta).
QString resolvePath(const QString& stored, const QString& hostDir);

// Lê o arquivo e preenche def.entities; acrescenta os layers dependentes em layers.
bool load(BlockDefinition& def, const QString& hostDir, std::vector<Layer>& layers, QString* error);

// Depois de ler um DXF: carrega todas as referências externas dele.
void resolveAll(DxfDrawing& drawing, const QString& dxfPath);

// Caminho a guardar: completo, relativo ao desenho, ou só o nome do arquivo.
enum class PathType { Full, Relative, None };
QString storedPath(const QString& file, const QString& hostDir, PathType type);

} // namespace xref
