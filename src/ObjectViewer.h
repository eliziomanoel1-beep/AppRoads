#pragma once

#include "Entity.h"

#include <QDialog>

class Document;

// Object Viewer (como no Civil 3D): uma janela com os objetos escolhidos em 3D, sombreados, para
// girar (botão esquerdo), arrastar (botão do meio ou direito) e aproximar (roda do mouse).
// Objetos de civil mostram o modelo 3D: a superfície com as curvas de nível, os tubos e as
// estruturas com as cotas, o eixo pelo greide.
namespace objectviewer {

void show(QWidget* parent, const Document& doc, const std::vector<EntityPtr>& entities);

} // namespace objectviewer
