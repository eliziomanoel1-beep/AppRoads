#pragma once

#include "Entity.h"

#include <QByteArray>
#include <QString>

#include <array>
#include <map>
#include <utility>
#include <vector>

// Sólido 3D, região, corpo ou superfície do AutoCAD (3DSOLID, REGION, BODY, SURFACE...).
// A forma exata fica nos dados ACIS (SAT) que o AutoCAD gravou; o InfoModel guarda esses
// dados sem mexer e mostra uma malha (faces) feita pelo próprio AutoCAD na hora de abrir
// ou colar. Mover, girar, espelhar e escalar funcionam: a transformação é gravada no SAT.
class ModelerEntity : public Entity
{
public:
    struct V3
    {
        double x = 0.0, y = 0.0, z = 0.0;
    };

    EntityType type() const override { return EntityType::Modeler; }
    QString typeName() const override;
    std::shared_ptr<Entity> clone() const override { return std::make_shared<ModelerEntity>(*this); }
    void segments(std::vector<Segment>& out, double pixelsPerMeter) const override;
    void snapPoints(std::vector<SnapPoint>& out) const override;
    void grips(std::vector<WorldPoint>& out) const override;
    bool moveGrip(int index, const WorldPoint& to) override;
    void move(double dx, double dy) override;
    void rotate(const WorldPoint& center, double angle) override;
    void mirror(const WorldPoint& a, const WorldPoint& b) override;
    void scale(const WorldPoint& center, double factor) override;
    double zAt(const WorldPoint& p) const override;

    // Arestas em 3D (para desenhar nas vistas giradas).
    void edges3d(std::vector<std::pair<V3, V3>>& out) const;
    bool hasMesh() const { return !verts.empty(); }

    QString dxfType = QStringLiteral("3DSOLID");
    // Dados ACIS como vieram do DXF (códigos 1 e 3, texto codificado do AutoCAD).
    std::vector<std::pair<int, QString>> sat;
    std::vector<V3> verts;
    std::vector<std::pair<int, int>> edges; // índices em verts
    Affine moved;                            // transformação feita depois de ler (vai para o SAT ao gravar)
    double dz = 0.0;
    QString sourceHandle;                    // handle no arquivo lido (para juntar com a malha)
    // Sólido feito no InfoModel (Open CASCADE): forma exata em BRep (texto do OCCT), sem SAT.
    // "moved" vale também para ele. Triângulos para gravar como MESH e para os estilos sombreados.
    QByteArray brep;
    std::vector<V3> fverts;
    std::vector<std::array<int, 3>> tris;
    bool isOwnSolid() const { return !brep.isEmpty(); }

    // SAT com a transformação aplicada, pronto para gravar (códigos 1/3).
    std::vector<std::pair<int, QString>> satForSave() const;

private:
    void apply(const Affine& t);
};

namespace modeler {
// Lê de um DXF (texto) os sólidos: handle -> linhas SAT (DXF 2010 ou mais velho).
std::map<QString, std::vector<std::pair<int, QString>>> readSat(const QByteArray& dxf);
// Lê de um DXF as malhas MESH com XDATA APPROADS_SRC (handle do sólido de origem).
struct Mesh
{
    std::vector<ModelerEntity::V3> verts;
    std::vector<std::pair<int, int>> edges;
    std::vector<std::array<int, 3>> tris; // faces em triângulos, para os estilos sombreados
};
std::map<QString, Mesh> readMeshes(const QByteArray& dxf);
// Junta SAT e malha nos sólidos pelo handle de origem.
void attach(const std::vector<EntityPtr>& entities, const std::map<QString, std::vector<std::pair<int, QString>>>& sat,
            const std::map<QString, Mesh>& meshes);
// Comandos do AutoCAD (script do accoreconsole) que gravam, além do DXF normal, o SAT
// (DXF 2010) e a malha de cada sólido. Os caminhos vão entre aspas.
QString converterScript(const QString& satDxf, const QString& meshDxf);
bool isModelerType(const QString& dxfName);
} // namespace modeler
