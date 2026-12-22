#pragma once

#include "Entity.h"
#include "Geodesy.h"

#include <QImage>
#include <QRectF>
#include <QSize>
#include <QString>
#include <QStringList>

#include <functional>
#include <optional>
#include <utility>
#include <vector>

class Document;

// Formatos de GIS (MAPIMPORT, MAPEXPORT, MAPIINSERT), lidos e gravados pelo próprio programa:
//   vetor   Shapefile, GeoPackage, KML/KMZ, GeoJSON e GPX (GPX só leitura)
//   imagem  GeoTIFF e imagens com world file (.tfw, .jgw, .pgw...)
// Outros formatos (ECW, JPEG 2000, MrSID, MapInfo, File Geodatabase...) são convertidos pelo GDAL
// do QGIS, se ele estiver instalado no computador.
namespace gis {

// ---------------------------------------------------------------- sistema de coordenadas (GisCrs.cpp)

struct Crs
{
    enum class Kind { Unknown, System, WebMercator }; // WebMercator: EPSG 3857 (Google, Bing, OSM)
    Kind kind = Kind::Unknown;
    geo::CoordSystem cs;
    QString label; // nome lido do arquivo, quando não reconhecido

    bool known() const { return kind != Kind::Unknown; }
    QString name() const;
    static Crs of(const geo::CoordSystem& s) { return {Kind::System, s, QString()}; }
    static Crs wgs84();
};
Crs crsFromEpsg(int code);
Crs crsFromWkt(const QString& wkt); // .prj (ESRI), WKT 1 e WKT 2
Crs crsFromName(const QString& name); // "SIRGAS 2000 / UTM zone 23S"
int epsgOf(const geo::CoordSystem& cs); // 0 = não tem código (LTM...)
QString wktOf(const geo::CoordSystem& cs);
// Do sistema do arquivo para o do desenho, e o contrário.
WorldPoint toDrawing(const Crs& from, const geo::CoordSystem& to, const WorldPoint& p);
// Sistema para um desenho que ainda não tem: o do arquivo, ou o fuso UTM do ponto se for em graus.
geo::CoordSystem drawingSystemFor(const Crs& file, const WorldPoint& sample);

// ---------------------------------------------------------------- vetor (GisVector.cpp)

struct Vertex
{
    double x = 0, y = 0, z = 0;
};
enum class Geometry { None, Point, Line, Polygon };
struct Part
{
    std::vector<Vertex> points; // polígono: sem repetir o primeiro ponto no fim
    bool hole = false;
};
// Polígonos: cada furo logo depois do contorno de fora que o contém.
void orderRings(std::vector<Part>& parts);
struct Field
{
    enum class Type { Text, Integer, Real };
    QString name;
    Type type = Type::Text;
};
struct Feature
{
    Geometry geometry = Geometry::None;
    std::vector<Part> parts;
    std::vector<QString> values; // um por campo, número com ponto decimal
};
struct FeatureSet
{
    QString name;
    Crs crs;
    bool hasZ = false;
    std::vector<Field> fields;
    std::vector<Feature> features;
    int skipped = 0; // geometrias que não dá para ler

    int fieldIndex(const QString& field) const;
    int count(Geometry g) const;
    Box bounds() const;
};

QString vectorFilter();       // filtro da janela de abrir
QString vectorExportFilter(); // filtro da janela de salvar
// tick: chamado durante conversões demoradas; devolver falso cancela.
using Tick = std::function<bool()>;
bool readVector(const QString& path, std::vector<FeatureSet>& out, QString* error, const Tick& tick = {});
// Shapefile só guarda um tipo de geometria: com mais de um, vira um arquivo por tipo.
// files: arquivos gravados.
bool writeVector(const QString& path, const FeatureSet& set, QStringList* files, QString* error);

// GeoPackage (GisGeoPackage.cpp)
bool readGeoPackage(const QString& path, std::vector<FeatureSet>& out, QString* error);
bool writeGeoPackage(const QString& path, const FeatureSet& set, QString* error);

// ---------------------------------------------------------------- atributos nos objetos (GisDrawing.cpp)

// Tabela de dados de um objeto (como o Object Data do AutoCAD Map), guardada no xinfo.
struct ObjectData
{
    QString table;
    std::vector<std::pair<Field, QString>> values;
};
std::optional<ObjectData> objectData(const Entity& e);
void setObjectData(Entity& e, const ObjectData& data);

struct ImportOptions
{
    bool import = true;
    std::optional<geo::CoordSystem> target; // vazio = coordenadas como estão no arquivo
    QString layer;                          // layer do desenho...
    int layerField = -1;                    // ...ou o valor deste campo
    int elevationField = -1;                // cota: -1 = a da geometria
    int labelField = -1;                    // escreve este campo (pontos: ao lado; outros: no meio)
    double labelHeight = 2.0;
    bool fillPolygons = false;
    bool objectData = true;
    std::optional<Box> window; // só o que toca esta janela (coordenadas do desenho)
};
struct ImportResult
{
    std::vector<EntityPtr> entities;
    QStringList layers; // na ordem em que aparecem
    int features = 0, outside = 0, failed = 0;
};
ImportResult toEntities(const FeatureSet& set, const ImportOptions& options);
// Campo com jeito de cota (COTA, ELEV, ALTITUDE...), ou -1.
int guessElevationField(const FeatureSet& set);

struct ExportOptions
{
    bool selectionOnly = false;
    bool points = true, lines = true, polygons = true;
    QString layers = QStringLiteral("*"); // nomes com * e ?, separados por vírgula
    bool objectData = true;
    bool properties = true; // LAYER, ELEVATION, TEXT...
    std::optional<geo::CoordSystem> source; // do desenho
    std::optional<geo::CoordSystem> target; // do arquivo
};
FeatureSet fromDrawing(const Document& doc, const ExportOptions& options);

// ---------------------------------------------------------------- imagem (GisRaster.cpp)

struct RasterInfo
{
    QSize size;
    bool georeferenced = false;
    QString source; // "GeoTIFF", "World file"
    // Canto de cima à esquerda (borda do pixel) e os vetores de 1 pixel para a direita e para baixo.
    WorldPoint topLeft, right, down;
    Crs crs;
};
QString rasterFilter();
bool readRasterInfo(const QString& path, RasterInfo& out, QString* error);
// A imagem posta no sistema do desenho; error = maior desvio (m) por não deformar a imagem.
struct Placement
{
    WorldPoint origin, u, v;
    double error = 0;
};
Placement place(const RasterInfo& info, const std::optional<geo::CoordSystem>& drawing);
// TIFF lido pelo próprio programa, reduzido para caber em maxSide pixels. original: tamanho no arquivo.
QImage readTiff(const QString& path, int maxSide, QSize* original, QString* error);
// Só um pedaço da imagem (part, de 0 a 1 a partir do canto de cima à esquerda), com o detalhe que ela
// teria se o lado maior fosse side. part volta com o pedaço lido de fato. Pode rodar em outra thread.
QImage readImagePart(const QString& path, QRectF& part, double side);

// ---------------------------------------------------------------- GDAL do QGIS (GisRaster.cpp)

QString gdalTool(const QString& name); // "ogr2ogr", "gdal_translate"; vazio = não achou
bool runGdal(const QString& tool, const QStringList& args, const Tick& tick, QString* error);
bool needsConversion(const QString& imagePath); // ECW, JP2, SID, IMG...
// Converte para GeoTIFF na pasta de dados do programa (reaproveita a cópia pronta). Vazio = erro.
QString convertRaster(const QString& path, const Tick& tick, QString* error);

} // namespace gis
