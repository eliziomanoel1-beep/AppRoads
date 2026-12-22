#pragma once

#include "Entity.h"
#include "Geometry.h"

#include <QByteArray>
#include <QString>
#include <QStringList>

#include <map>
#include <vector>

namespace landxml {
struct Path;
}

// Sample lines e seções transversais (como no Civil 3D): um grupo de sample lines de um
// alinhamento, com as superfícies amostradas, e as vistas de seção de cada linha. O grupo fica num
// item próprio do civil ("Sample Lines - nome.xml"); as linhas na planta e as vistas são refeitas
// do alinhamento e das superfícies sempre que eles mudam. A drenagem (seções dos bueiros) usa as
// mesmas funções de amostragem e de vista (sample() e viewEntity()).
namespace sections {

struct SampleLine
{
    QString name;
    double station = 0;
    double left = 20, right = 20; // largura para cada lado (m)
    bool hasView = false;         // vista colocada à parte (CREATESECTIONVIEW)
    WorldPoint view;              // canto de baixo à esquerda dessa vista
};

struct Group
{
    QString name, alignmentFile;
    QStringList surfaceFiles; // superfícies amostradas
    std::vector<SampleLine> lines;
    // Vistas de seção (CREATEMULTIPLESECTIONVIEW / EDITSECTIONVIEW).
    bool placed = false;
    WorldPoint origin;   // canto de cima à esquerda da grade de vistas
    int columns = 5;     // vistas por linha da grade
    double vexag = 1;    // exagero vertical
    double gap = 10;     // espaço entre as vistas (m)
    double margin = 2;   // folga de cota acima e abaixo do terreno (m)
    QString viewStyle;   // estilo da vista de seção ("" = Standard)
};

QString groupFile(const QString& name); // "Sample Lines - nome.xml"
bool isGroup(const QByteArray& xml);
QByteArray toXml(const Group& g);
bool fromXml(const QByteArray& xml, Group& g);

// Linhas de from a to a cada increment (múltiplos do incremento, como as estacas), com as pontas
// do intervalo se ends; nome = estaca ("200+10.00").
std::vector<SampleLine> stationLines(double from, double to, double increment, double left, double right, bool ends);
void sortLines(std::vector<SampleLine>& lines);
// Pontas da linha (esquerda, direita), perpendicular ao alinhamento na estaca.
bool lineEnds(const landxml::Path& path, const SampleLine& line, WorldPoint& a, WorldPoint& b);

// Seção de uma superfície ao longo de a->b: (afastamento a partir de offset0, cota).
struct Section
{
    QString surface;
    std::vector<std::pair<double, double>> pts;
};
std::vector<Section> sample(const WorldPoint& a, const WorldPoint& b, double offset0, const std::vector<std::pair<QString, QByteArray>>& surfaces);

// Uma vista de seção: grade, cotas, afastamentos, terreno(s), greide.
struct ViewData
{
    QString title;       // estaca ou nome
    double left = 20, right = 20;
    double z0 = 0, z1 = 10; // cotas da grade
    double vexag = 1;
    std::vector<Section> sections;
    bool hasGrade = false;
    double grade = 0; // cota do greide no eixo
};
// Faixa de cotas arredondada para a grade.
void viewRange(ViewData& v, double margin);
double viewHeight(const ViewData& v);
// Entidades da vista com o canto de baixo à esquerda em corner (estilo "SectionView" do desenho).
std::vector<EntityPtr> viewEntities(const ViewData& v, const WorldPoint& corner, const std::map<QString, QByteArray>* civil, const QString& style);

// Tudo do grupo: as linhas na planta e as vistas (se colocadas).
std::vector<EntityPtr> entities(const QString& file, const QByteArray& xml, const std::map<QString, QByteArray>* civil);
// Vistas do grupo, prontas (para o Station Tracker / Inquiry): canto e dados de cada uma.
std::vector<std::pair<WorldPoint, ViewData>> views(const Group& g, const std::map<QString, QByteArray>& civil);

} // namespace sections
