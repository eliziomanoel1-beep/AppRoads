#pragma once

#include "Entity.h"

#include <QByteArray>
#include <QString>
#include <QStringList>

#include <map>
#include <vector>

// LandXML (como o Civil 3D importa): alinhamentos com perfis, superfícies (TIN), pontos,
// lotes (parcels) e redes de tubulação. Por enquanto o InfoModel só mostra e lista o que foi
// importado; cada item fica num LandXML próprio (na pasta do projeto e dentro do .im3d).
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

} // namespace landxml
