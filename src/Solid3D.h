#pragma once

// Sólidos 3D de verdade (BOX, EXTRUDE, UNION...) com o Open CASCADE (OCCT).
// Só o Solid3D.cpp vê o OCCT. O resultado é um ModelerEntity com a forma exata (BRep do
// OCCT, texto) e as arestas/triângulos para mostrar na tela e gravar no DXF como MESH.
#include "Modeler.h"

#include <QByteArray>
#include <QString>

#include <memory>
#include <vector>

namespace solid3d {

using V3 = ModelerEntity::V3;

bool available();

// Primitivas (eixos do mundo, base no plano Z = base.z), como as do AutoCAD.
std::shared_ptr<ModelerEntity> box(const V3& corner, double dx, double dy, double dz);
std::shared_ptr<ModelerEntity> wedge(const V3& corner, double dx, double dy, double dz);
std::shared_ptr<ModelerEntity> cylinder(const V3& base, double radius, double height);
std::shared_ptr<ModelerEntity> cone(const V3& base, double radius, double topRadius, double height);
std::shared_ptr<ModelerEntity> sphere(const V3& center, double radius);
std::shared_ptr<ModelerEntity> torus(const V3& center, double radius, double tubeRadius);
std::shared_ptr<ModelerEntity> pyramid(const V3& base, int sides, double radius, double startAngle, double topRadius, double height);

// Perfil fechado (polilinha com arcos/bulges, círculo...) num plano Z.
struct Profile
{
    std::vector<WorldPoint> points;
    std::vector<double> bulges; // por trecho
    double z = 0.0;
    bool circle = false; // points[0] = centro, radius
    double radius = 0.0;
};
// Perfil a partir de um objeto do desenho (polilinha fechada, círculo, elipse, spline fechada).
bool profileOf(const Entity& e, Profile& out);
// EXTRUDE: altura em Z (negativa = para baixo) e ângulo de inclinação (graus, 0 = reto).
std::shared_ptr<ModelerEntity> extrude(const Profile& p, double height, double taperDeg = 0.0);
// EXTRUDE com caminho (Path): varredura do perfil ao longo da curva.
std::shared_ptr<ModelerEntity> sweep(const Profile& p, const Entity& path);
// REVOLVE: gira o perfil em torno do eixo a-b (3D), ângulo em graus.
std::shared_ptr<ModelerEntity> revolve(const Profile& p, const V3& a, const V3& b, double angleDeg);
// LOFT: sólido passando pelos perfis (na ordem).
std::shared_ptr<ModelerEntity> loft(const std::vector<Profile>& sections);
// PRESSPULL / POLYSOLID usam extrude.

// Peças orientadas no espaço (bueiros e outros objetos paramétricos de civil):
// PRISMA: polígono plano (pontos 3D, fechado) varrido pelo vetor; os cilindros de "cuts"
// (eixo a-b, raio) são furados no resultado (passagem dos tubos).
struct CutCylinder
{
    V3 a, b;
    double radius = 0.0;
};
std::shared_ptr<ModelerEntity> prism(const std::vector<V3>& polygon, const V3& vector, const std::vector<CutCylinder>& cuts = {});
// PRISMA VAZADO: como o prisma, com os polígonos "holes" (no mesmo plano) furados de ponta a ponta
// (células dos bueiros celulares).
std::shared_ptr<ModelerEntity> prismWithHoles(const std::vector<V3>& polygon, const std::vector<std::vector<V3>>& holes, const V3& vector);
// TUBO: cilindro oco entre a e b (raio interno e externo); rInner = 0 dá um cilindro cheio.
std::shared_ptr<ModelerEntity> tube(const V3& a, const V3& b, double rInner, double rOuter);

// Booleanas: 0 = UNION, 1 = SUBTRACT (b de a), 2 = INTERSECT.
std::shared_ptr<ModelerEntity> boolean(int op, const std::vector<const ModelerEntity*>& a, const std::vector<const ModelerEntity*>& b,
                                       QString* error = nullptr);
// SLICE: corta pelo plano (ponto + normal). keep: 0 = os dois lados, 1 = lado da normal, 2 = o outro.
std::vector<std::shared_ptr<ModelerEntity>> slice(const ModelerEntity& s, const V3& point, const V3& normal, int keep);
// FILLETEDGE/CHAMFEREDGE em todas as arestas (radius) ou nas arestas perto dos pontos.
std::shared_ptr<ModelerEntity> filletEdges(const ModelerEntity& s, double radius, const std::vector<V3>& nearPoints, bool chamfer);
// SHELL: parede com espessura (para dentro); remove as faces perto dos pontos.
std::shared_ptr<ModelerEntity> shell(const ModelerEntity& s, double thickness, const std::vector<V3>& removeNear);
// INTERFERE: o sólido comum entre a e b (nulo se não se tocam).
std::shared_ptr<ModelerEntity> interference(const ModelerEntity& a, const ModelerEntity& b);
// XEDGES: as arestas como linhas/polilinhas 3D.
std::vector<std::shared_ptr<Entity>> edgesAsCurves(const ModelerEntity& s);
// Volume e área (MASSPROP).
bool massProps(const ModelerEntity& s, double& volume, double& area, V3& centroid);

// Remonta a tela (arestas, isolinhas e triângulos) a partir do BRep (depois de ler o DXF).
bool rebuild(ModelerEntity& s);
// BRep com a transformação feita depois (MOVE/ROTATE/SCALE...) já aplicada.
QByteArray currentBrep(const ModelerEntity& s);

} // namespace solid3d
