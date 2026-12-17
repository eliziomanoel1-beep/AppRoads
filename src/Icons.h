#pragma once

#include <QIcon>
#include <QString>

// Ícones próprios do AppRoads, desenhados em código (sem arquivos de imagem).
// Nomes: point, line, pline, rect, polygon, arc, circle, text, move, copy,
// rotate, mirror, scale, erase, dist, undo, redo, zoomext, zoomin, zoomout,
// pan, home, grid, app.
namespace Icons {
QIcon get(const QString& name);
}
