#pragma once

#include "Units.h"

class QWidget;

// Janela Drawing Units (UNITS), como no AutoCAD. Devolve true se o usuário deu OK.
bool editDrawingUnits(DrawingUnits& units, QWidget* parent);
