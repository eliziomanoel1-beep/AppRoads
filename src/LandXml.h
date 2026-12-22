#pragma once

#include "Entity.h"
#include "Modeler.h"

#include <QByteArray>
#include <QString>
#include <QStringList>

#include <array>
#include <map>
#include <vector>

// LandXML (como o Civil 3D importa): alinhamentos com perfis, superfícies (TIN), pontos,
// lotes (parcels) e redes de tubulação. Por enquanto o InfoModel só mostra e lista o que foi
// importado; cada item fica num LandXML próprio (dentro do .im3d).
namespace landxml {

struct Item
{
    QString file; // "Alignment - Eixo 1.xml"
    QString kind; // Alignment, Surface, Points, Parcels, PipeNetwork, Other
    QString name;
    QByteArray xml;
};

// Separa um LandXML em um LandXML por item (com as unidades e o sistema de coordenadas).
bool split(const QByteArray& data, std::vector<Item>& out, QString* error);
// Junta os itens num LandXML só (para o Civil 3D: Insert > LandXML).
QByteArray merge(const std::vector<QByteArray>& items);
// Tipo e nome do item guardado num LandXML feito por split.
QString kindOf(const QByteArray& xml, QString* name = nullptr);

struct LayerSpec
{
    QString name;
    int color;
    bool on;
};
const std::vector<LayerSpec>& layers();

// Objetos para mostrar o item no desenho (marcados com xinfo "CV;<arquivo>").
std::vector<EntityPtr> entities(const QString& file, const QByteArray& xml);
// Com o LandXML do desenho (civil): a vista de perfil acha o alinhamento dela.
std::vector<EntityPtr> entities(const QString& file, const QByteArray& xml, const std::map<QString, QByteArray>* civil);
// Vista de perfil (InfoModel): grade, terreno e greide do alinhamento (CivilViews.cpp).
EntityPtr profileViewEntity(const QString& file, const QByteArray& xml, const std::map<QString, QByteArray>* civil);
QString tag(const QString& file);
// Depois de ler um desenho: as partes soltas de cada objeto de civil (gravadas no DXF com a marca
// "CV;arquivo|nome") voltam a ser um objeto só; com o LandXML do desenho (civil), refeito dele.
void regroup(std::vector<EntityPtr>& entities, const std::map<QString, QByteArray>& civil);
QString fileOfTag(const QString& xinfo); // vazio se não for de civil

// Árvore para o Prospector (lista do que foi importado).
struct Node
{
    QString text;
    QString detail;
    std::vector<Node> children;
};
Node summary(const QString& file, const QByteArray& xml);


// Eixo de um alinhamento para localizar objetos pela estaca (bueiros...): planta e greide.
struct Path
{
    QString name, profile;     // alinhamento e perfil de projeto (greide)
    double staStart = 0.0, length = 0.0;
    std::vector<WorldPoint> pts; // eixo em planta (arcos já em segmentos)
    std::vector<double> cum;     // distância acumulada em cada ponto
    double scale = 1.0;          // comprimento da polilinha / comprimento do LandXML
    std::vector<std::array<double, 3>> pvis; // estaca, cota, comprimento da curva vertical
    bool hasGrade() const { return !pvis.empty(); }
    double staEnd() const { return staStart + length; }
    // Ponto e direção (radianos, sentido das estacas) na estaca. Falso fora do eixo.
    bool at(double station, WorldPoint& p, double& direction) const;
    // Cota do greide na estaca (curvas verticais parabólicas).
    double grade(double station) const;
    // Estaca e afastamento (+ à direita) do ponto mais próximo do eixo.
    bool stationOf(const WorldPoint& p, double& station, double& offset) const;
};
bool path(const QByteArray& alignmentXml, Path& out);

// Superfície TIN para cotas do terreno.
struct Tin
{
    QString name;
    std::vector<ModelerEntity::V3> v;
    std::vector<std::array<int, 3>> t;
    bool elevation(double x, double y, double& z) const;

private:
    // Índice em grade (feito na primeira consulta): só os triângulos da célula são testados.
    mutable std::vector<int> m_start, m_list; // célula c: m_list[m_start[c] .. m_start[c + 1])
    mutable double m_x0 = 0, m_y0 = 0, m_cell = 1;
    mutable int m_nx = 0, m_ny = 0;
    void buildIndex() const;
};
bool tin(const QByteArray& surfaceXml, Tin& out);

// Lotes (parcels) de um item "Parcels" (um site): contorno fechado com bulges (um por vértice).
struct ParcelDef
{
    QString name, desc;
    std::vector<WorldPoint> pts;
    std::vector<double> bulges;
    double area() const;
    double perimeter() const;
};
std::vector<ParcelDef> parcelsOf(const QByteArray& xml, QString* site = nullptr);
QByteArray parcelsXml(const QString& site, const std::vector<ParcelDef>& parcels);

// Estaca no formato brasileiro (estacas de 20 m): "12 + 5,00".
QString estaca(double station);

} // namespace landxml
