#pragma once

#include "Entity.h"

#include <QByteArray>
#include <QString>

#include <memory>

#include <vector>

// Objeto de civil (como no Civil 3D): uma superfície, um alinhamento, um ponto COGO, um lote, um
// tubo ou uma estrutura é UM objeto só. Clicar seleciona tudo; as propriedades são as do objeto
// (comprimento, estacas, cotas, área, diâmetro, declividade...). A definição fica no LandXML do
// desenho (Document::civilData); daqui só o que se vê:
//   parts   o que aparece na planta (linhas, textos, curvas de nível, malha), cada um no seu layer
//   model   o modelo 3D (cilindros dos tubos e estruturas, eixo 3D pelo greide) para o Object Viewer
//           e para exportar (IFC, STL). Vazio = usa as partes.
class CivilEntity : public Entity
{
public:
    enum class Kind { Surface, Alignment, Point, Parcel, Pipe, Structure, Culvert, SurfaceDrain, Other };

    struct Info
    {
        QString category, label, value;
    };

    EntityType type() const override { return EntityType::Civil; }
    QString typeName() const override { return kindName(kind); }
    std::shared_ptr<Entity> clone() const override { return std::make_shared<CivilEntity>(*this); }
    void segments(std::vector<Segment>& out, double pixelsPerMeter) const override;
    void hitSegments(std::vector<Segment>& out, double pixelsPerMeter) const override;
    Box bounds(double pixelsPerMeter) const override;
    void snapPoints(std::vector<SnapPoint>& out) const override;
    void texts(std::vector<TextPlacement>& out) const override;
    const std::vector<EntityPtr>* parts() const override { return &items; }
    void move(double dx, double dy) override;
    void rotate(const WorldPoint& center, double angle) override;
    void mirror(const WorldPoint& a, const WorldPoint& b) override;
    void scale(const WorldPoint& center, double factor) override;
    // Objetos paramétricos (bueiros): alças que editam a definição e refazem o objeto.
    void grips(std::vector<WorldPoint>& out) const override;
    void gripShapes(std::vector<GripShape>& out) const override;
    bool moveGrip(int index, const WorldPoint& p) override;

    // Partes soltas (EXPLODE), cada uma no seu layer.
    std::vector<EntityPtr> exploded() const;
    // O que vai para a vista 3D: o modelo, ou as partes se não houver modelo.
    // Com estilo (ownModel), o modelo é o da direção Model do estilo, mesmo vazio.
    const std::vector<EntityPtr>& model3d() const { return model.empty() && !ownModel ? items : model; }

    static QString kindName(Kind k);

    Kind kind = Kind::Other;
    QString name;
    QString file; // LandXML de onde veio (Document::civilData)
    QByteArray source; // definição do objeto paramétrico (bueiro), para as alças se refazerem
    std::vector<EntityPtr> items;
    std::vector<EntityPtr> model;
    std::vector<Info> info;
    // Partes que dão os pontos de OSNAP (índices em items), quando useSnapItems: o estilo pode
    // esconder partes, então a posição delas na lista muda.
    std::vector<size_t> snapItems;
    bool useSnapItems = false;
    bool ownModel = false;

private:
    template <class F> void transform(F f);
    // Guardados (o mouse pergunta a cada movimento): segmentos de clique e caixa.
    // Refeitos quando o zoom muda muito (arcos) ou o objeto muda.
    struct Cache
    {
        double ppm = 0;
        std::vector<Segment> hits;
        Box box;
    };
    const Cache& cache(double pixelsPerMeter) const;
    mutable std::shared_ptr<Cache> m_cache;
};
