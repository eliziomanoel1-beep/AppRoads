#pragma once
// Tema do programa: Escuro (o original) ou Claro, como o Color Theme do AutoCAD.
// Os estilos são escritos nas cores do tema escuro; no claro, cada cor é trocada pela par.
#include <QColor>
#include <QString>

class QWidget;

namespace Theme {
// 0 = Escuro, 1 = Claro com desenho escuro, 2 = Claro (desenho branco).
int mode();
bool light();          // interface clara (modos 1 e 2)
bool lightDrawing();   // área de desenho clara (modo 2)
void setMode(int mode); // grava e aplica no app inteiro na hora
QString css(const QString& darkCss);          // estilo nas cores do tema atual
QColor color(const QColor& dark);             // cor do tema atual
void setAppStyle(const QString& darkCss);     // estilo do app (main.cpp)
void setStyleSheet(QWidget* w, const QString& darkCss); // estilo de um widget, refeito ao trocar o tema
void apply();                                  // paleta + estilos de tudo
}
