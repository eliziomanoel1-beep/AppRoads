#pragma once

// Rótulos avulsos (ADDLABELS) e tabelas (ADDTABLES) dos objetos de civil. Ficam no LandXML do
// desenho como itens próprios e são refeitos quando o objeto a que se referem muda:
//   "Labels.xml"           todos os rótulos avulsos (cota e declividade na superfície, estaca e
//                          afastamento, dados do trecho do alinhamento)
//   "Table - <nome>.xml"   uma tabela (pontos, lotes, trechos do alinhamento, faixas da análise
//                          de superfície)

#include "Entity.h"

#include <QByteArray>
#include <QString>
#include <QStringList>

#include <map>
#include <set>
#include <vector>

namespace annotations {

inline const QString kLabelsFile = QStringLiteral("Labels.xml");

// Tipos de rótulo avulso. ref = arquivo do objeto (superfície ou alinhamento).
//   SurfaceSpot       cota da superfície no ponto
//   SurfaceSlope      declividade da superfície no ponto (com seta para onde desce)
//   StationOffset     estaca e afastamento do ponto em relação ao alinhamento
//   AlignmentSegment  dados do trecho (tangente ou curva) do alinhamento mais perto do ponto
struct Label
{
    QString type, ref, style; // style vazio = Standard
    WorldPoint at;
};
QStringList labelTypes();
QString labelTypeName(const QString& type);  // traduzido
QString labelKindOf(const QString& type);    // tipo de estilo de rótulo ("Label.SurfaceSpot"...)
QString objectKindOf(const QString& type);   // tipo de objeto que o rótulo pede ("Surface", "Alignment")

QByteArray labelsXml(const std::vector<Label>& labels);
std::vector<Label> labelsOf(const QByteArray& xml);
bool isLabels(const QByteArray& xml);

// Tipos de tabela. ref = arquivo do objeto (grupo de pontos, site de lotes, alinhamento, superfície).
//   Points, Parcels, AlignmentSegments, SurfaceElevations, SurfaceSlopes
struct Table
{
    QString name, type, ref, style;
    WorldPoint at; // canto de cima à esquerda
};
QStringList tableTypes();
QString tableTypeName(const QString& type);
QString tableObjectKind(const QString& type); // como landxml::kindOf: Points, Parcels, Alignment, Surface
QString tableFile(const QString& name); // "Table - nome.xml"
QByteArray tableXml(const Table& t);
bool tableOf(const QByteArray& xml, Table& t);
bool isTable(const QByteArray& xml);

// Conteúdo da tabela: cabeçalho e linhas (texto pronto), e a cor ACI de cada linha (faixas da
// análise; -1 = sem cor).
struct TableData
{
    QString title;
    QStringList header;
    std::vector<QStringList> rows;
    std::vector<int> colors;
};
TableData tableData(const Table& t, const std::map<QString, QByteArray>& civil);

// Azimute (graus a partir do norte, sentido horário) como 45°30'15".
QString azimuthText(double dx, double dy);

// O que aparece no desenho (objetos de civil inteligentes).
std::vector<EntityPtr> entities(const QString& file, const QByteArray& xml, const std::map<QString, QByteArray>* civil);
// O item (rótulos ou tabela) usa algum dos arquivos que mudaram?
bool dependsOn(const QByteArray& xml, const std::set<QString>& files);

} // namespace annotations
