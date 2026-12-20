#pragma once

#include "Document.h"

#include <QColor>
#include <QImage>
#include <QString>
#include <QStringList>

#include <array>
#include <vector>

class QPainter;
class QPagedPaintDevice;

// Impressão (PLOT / PUBLISH): tabelas de penas (CTB) e desenho de uma folha em
// PDF, impressora ou imagem de prévia. Unidades da folha: milímetros.

// Uma pena da tabela CTB (uma por cor ACI 1..255).
struct PenStyle
{
    bool objectColor = true; // usar a cor do objeto
    QColor color = Qt::black;
    bool grayscale = false;
    int screen = 100;        // intensidade (%)
    double lineweight = -1;  // mm; -1 = usar a espessura do objeto
};

struct PenTable
{
    QString name;      // ex.: monochrome.ctb
    QString path;      // arquivo (vazio = tabela interna)
    QString description;
    std::array<PenStyle, 256> pens; // índice = cor ACI (0 não usado)
};

// Tabelas disponíveis: monochrome, acad, Grayscale (internas, se não houver
// arquivo) e todos os .ctb achados nas pastas do AutoCAD/Civil 3D e do AppRoads.
const std::vector<PenTable>& penTables(bool reload = false);
const PenTable* findPenTable(const QString& name);
QString appPlotStylesFolder(); // pasta de tabelas do AppRoads (para importar/criar)
bool readCtbFile(const QString& path, PenTable& out, QString* error = nullptr);
bool writeCtbFile(const QString& path, const PenTable& table, QString* error = nullptr);
QString lineweightLabel(double mm);
const std::vector<double>& ctbLineweights(); // as espessuras de pena do AutoCAD (mm)

// Uma folha pronta para desenhar.
struct PlotJob
{
    int space = 0;
    PlotSettings settings;
    double pageWidth = 420.0, pageHeight = 297.0; // mm, orientados
    Affine toPage;            // unidade do desenho -> mm na folha (y para cima)
    Box area;                 // área plotada (unidades do desenho)
    double unitsToMm = 1.0;   // escala usada (mm por unidade)
    QString title;            // nome da folha (Model ou layout)
};

// Monta a folha. displayBox = o que está na tela (área "Display").
bool preparePlot(const Document& doc, int space, const PlotSettings& s, const Box& displayBox, PlotJob& job,
                 QString* error = nullptr);
// Desenha a folha num pintor cujo sistema é: 1 unidade = 1 mm, origem no canto
// de cima à esquerda (o normal de QPainter). Fundo não é pintado.
void renderPlot(QPainter& painter, const Document& doc, const PlotJob& job);
// PDF com uma ou várias folhas (cada uma com seu papel).
bool plotToPdf(const QString& path, const Document& doc, const std::vector<PlotJob>& jobs, QString* error = nullptr);
// Impressora do Windows.
bool plotToPrinter(const QString& printerName, const Document& doc, const std::vector<PlotJob>& jobs,
                   QString* error = nullptr);
QStringList printerNames();
QStringList ctbFolders(); // pastas onde as CTB são procuradas
// Prévia (fundo branco), com a maior medida em pixels.
QImage plotPreview(const Document& doc, const PlotJob& job, int maxPixels);
