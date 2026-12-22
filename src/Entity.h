#pragma once

#include "BlockParams.h"
#include "Geometry.h"
#include "Properties.h"

#include <QCoreApplication>
#include <QFont>
#include <QImage>
#include <QString>

#include <memory>
#include <vector>

class Entity;
using EntityPtr = std::shared_ptr<const Entity>;

enum class EntityType {
    Point, Line, Polyline, Circle, Arc, Text, AttributeDefinition, BlockReference, Hatch, Viewport,
    BlockParameter, BlockAction, // só no Editor de blocos (BEDIT)
    Ellipse, XLine, Spline, Image, Dimension, MLeader, Table,
    Modeler, // sólido 3D, região, corpo, superfície (Modeler.h)
    Civil    // objeto de civil: superfície, alinhamento, ponto, lote, tubo, estrutura (CivilEntity.h)
};

// Espaço dos objetos que estão abertos no Editor de blocos.
constexpr int kBlockEditorSpace = -100;

// Modos de OSNAP, na ordem do menu do AutoCAD.
enum class SnapType {
    Endpoint, Midpoint, Center, GeometricCenter, Node, Quadrant, Intersection, Extension,
    Insertion, Perpendicular, Tangent, Nearest, ApparentIntersection, Parallel
};
constexpr int kSnapTypeCount = 14;

struct SnapPoint
{
    SnapType type;
    WorldPoint point;
    double z = 0.0; // altura do objeto nesse ponto (vista 3D: a marca fica na cota certa)
};

// Um texto pronto para desenhar: origem na linha de base e os vetores (em
// metros) que correspondem a 1 pixel da fonte de referência ao longo da linha
// de base (xAxis) e para cima (yAxis). Assim qualquer escala, rotação ou
// espelho de bloco é aplicado exatamente.
struct TextPlacement
{
    WorldPoint origin;
    WorldPoint xAxis;
    WorldPoint yAxis;
    QString text;
    QString family; // fonte (vazio = Arial)
    bool bold = false;
    bool italic = false;

    void transform(const Affine& t)
    {
        origin = t.apply(origin);
        xAxis = t.applyVector(xAxis);
        yAxis = t.applyVector(yAxis);
    }
};

// Objeto de desenho. Objetos guardados no documento nunca são alterados:
// para modificar, faz-se uma cópia (clone), altera-se a cópia e ela substitui
// a original. Isso deixa o desfazer/refazer simples e seguro.
class Entity
{
public:
    virtual ~Entity() = default;

    virtual EntityType type() const = 0;
    virtual QString typeName() const = 0;
    virtual std::shared_ptr<Entity> clone() const = 0;

    // Segmentos de reta para desenhar (arcos e círculos são aproximados de
    // acordo com o zoom: pixelsPerMeter).
    virtual void segments(std::vector<Segment>& out, double pixelsPerMeter) const = 0;
    // Segmentos usados para seleção (por padrão, os mesmos do desenho).
    virtual void hitSegments(std::vector<Segment>& out, double pixelsPerMeter) const
    {
        segments(out, pixelsPerMeter);
    }
    virtual void snapPoints(std::vector<SnapPoint>& out) const = 0;

    virtual double distanceTo(const WorldPoint& p, double pixelsPerMeter) const;
    // Caixa do objeto (objetos grandes, como os de civil, guardam a sua).
    virtual Box bounds(double pixelsPerMeter) const;
    bool insideBox(const Box& box, double pixelsPerMeter) const;
    bool crossesBox(const Box& box, double pixelsPerMeter) const;

    virtual void move(double dx, double dy) = 0;
    virtual void rotate(const WorldPoint& center, double angle) = 0;
    // Espelha em relação à reta que passa por a e b.
    virtual void mirror(const WorldPoint& a, const WorldPoint& b) = 0;
    virtual void scale(const WorldPoint& center, double factor) = 0;

    // Textos do objeto (desenhados com QPainter pela área de desenho).
    virtual void texts(std::vector<TextPlacement>&) const {}
    // Objeto feito de partes (cota): desenhado como um bloco, com estas partes já no lugar.
    virtual const std::vector<EntityPtr>* parts() const { return nullptr; }

    // Alças (grips) do objeto selecionado: clicar numa e levar até outro ponto
    // edita o objeto (vértice, ponta, raio, canto...), como no AutoCAD.
    virtual void grips(std::vector<WorldPoint>&) const {}
    // Forma de cada alça (mesma ordem de grips), para objetos que dizem o que cada uma faz:
    // 0 = quadrado, 1 = seta (esticar na direção dir), 2 = mover ao longo de dir (seta dupla),
    // 3 = girar. Vazio = todas quadradas.
    struct GripShape
    {
        int shape = 0;
        WorldPoint dir{1, 0};
    };
    virtual void gripShapes(std::vector<GripShape>&) const {}
    // Leva a alça index até o ponto. false se não deu (o objeto fica como estava).
    virtual bool moveGrip(int, const WorldPoint&) { return false; }

    // Layer, cor, tipo de linha, escala do tipo de linha e espessura.
    EntityProps props;
    // Espaço: 0 = Model; outro número = id do layout (folha) onde o objeto está.
    int space = 0;
    // Informação extra gravada no DXF (XDATA): chave de ligação do caminho de uma matriz,
    // parâmetros da matriz associativa (ARRAYPATH) etc.
    QString xinfo;
    // Altura (Z): elevação da polilinha, Z do centro do círculo/arco, do ponto,
    // do texto e do bloco; na linha, o Z do início.
    double elevation = 0.0;
    // Z num ponto do objeto (a linha tem Z diferente nas duas pontas).
    virtual double zAt(const WorldPoint&) const { return elevation; }
    // REGEN: joga fora o que foi calculado e guardado (cotas, blocos, tabelas...), para refazer do zero.
    virtual void regen() const {}
};

class PointEntity : public Entity
{
public:
    explicit PointEntity(const WorldPoint& p) : position(p) {}
    EntityType type() const override { return EntityType::Point; }
    QString typeName() const override { return QCoreApplication::translate("Entity", "Point"); }
    std::shared_ptr<Entity> clone() const override { return std::make_shared<PointEntity>(*this); }
    void segments(std::vector<Segment>& out, double pixelsPerMeter) const override;
    void snapPoints(std::vector<SnapPoint>& out) const override;
    double distanceTo(const WorldPoint& p, double pixelsPerMeter) const override;
    void grips(std::vector<WorldPoint>& out) const override;
    bool moveGrip(int index, const WorldPoint& to) override;
    void move(double dx, double dy) override;
    void rotate(const WorldPoint& center, double angle) override;
    void mirror(const WorldPoint& a, const WorldPoint& b) override;
    void scale(const WorldPoint& center, double factor) override;

    WorldPoint position;
};

class LineEntity : public Entity
{
public:
    LineEntity(const WorldPoint& a, const WorldPoint& b) : start(a), end(b) {}
    EntityType type() const override { return EntityType::Line; }
    QString typeName() const override { return QCoreApplication::translate("Entity", "Line"); }
    std::shared_ptr<Entity> clone() const override { return std::make_shared<LineEntity>(*this); }
    void segments(std::vector<Segment>& out, double pixelsPerMeter) const override;
    void snapPoints(std::vector<SnapPoint>& out) const override;
    void grips(std::vector<WorldPoint>& out) const override;
    bool moveGrip(int index, const WorldPoint& to) override;
    void move(double dx, double dy) override;
    void rotate(const WorldPoint& center, double angle) override;
    void mirror(const WorldPoint& a, const WorldPoint& b) override;
    void scale(const WorldPoint& center, double factor) override;

    double zAt(const WorldPoint& p) const override;

    WorldPoint start;
    WorldPoint end;
    double endZ = 0.0; // Z do fim (o do início é elevation)
};

// B-spline (SPLINE): pontos de controle (CV) e nós; se tiver pontos de ajuste
// (fit), a curva passa por eles e os pontos de controle são recalculados.
class SplineEntity : public Entity
{
public:
    SplineEntity() = default;
    EntityType type() const override { return EntityType::Spline; }
    QString typeName() const override { return QCoreApplication::translate("Entity", "Spline"); }
    std::shared_ptr<Entity> clone() const override { return std::make_shared<SplineEntity>(*this); }
    void segments(std::vector<Segment>& out, double pixelsPerMeter) const override;
    void snapPoints(std::vector<SnapPoint>& out) const override;
    void grips(std::vector<WorldPoint>& out) const override;
    bool moveGrip(int index, const WorldPoint& to) override;
    void move(double dx, double dy) override;
    void rotate(const WorldPoint& center, double angle) override;
    void mirror(const WorldPoint& a, const WorldPoint& b) override;
    void scale(const WorldPoint& center, double factor) override;

    // Curva que passa pelos pontos (interpolação cúbica, parâmetro pelo comprimento das cordas).
    static std::shared_ptr<SplineEntity> throughPoints(const std::vector<WorldPoint>& fit, bool closed = false);
    // Curva pelos vértices de controle (grau 3, presa nas pontas).
    static std::shared_ptr<SplineEntity> fromControlPoints(const std::vector<WorldPoint>& cv, int degree = 3);
    void refit(); // recalcula os pontos de controle a partir dos pontos de ajuste
    std::vector<WorldPoint> evaluate(int samplesPerSpan) const;
    double length() const;

    int degree = 3;
    std::vector<double> knots;
    std::vector<WorldPoint> control;
    std::vector<double> weights; // vazio = todos 1
    std::vector<WorldPoint> fit;  // pontos de ajuste (opcional)
    bool closed = false;
};

// Linha de construção infinita (XLINE) ou semi-infinita (RAY): ponto base e direção.
class XLineEntity : public Entity
{
public:
    XLineEntity(const WorldPoint& b, const WorldPoint& d, bool isRay) : base(b), dir(d), ray(isRay) { normalize(); }
    EntityType type() const override { return EntityType::XLine; }
    QString typeName() const override
    {
        return ray ? QCoreApplication::translate("Entity", "Ray") : QCoreApplication::translate("Entity", "Construction Line");
    }
    std::shared_ptr<Entity> clone() const override { return std::make_shared<XLineEntity>(*this); }
    void segments(std::vector<Segment>& out, double pixelsPerMeter) const override;
    void snapPoints(std::vector<SnapPoint>& out) const override;
    void grips(std::vector<WorldPoint>& out) const override;
    bool moveGrip(int index, const WorldPoint& to) override;
    void move(double dx, double dy) override { base = base + WorldPoint{dx, dy}; }
    void rotate(const WorldPoint& center, double angle) override;
    void mirror(const WorldPoint& a, const WorldPoint& b) override;
    void scale(const WorldPoint& center, double factor) override;
    void normalize();

    // Comprimento desenhado para cada lado (as linhas "infinitas" na tela).
    static constexpr double kReach = 200000.0;
    WorldPoint base;
    WorldPoint dir{1, 0};
    bool ray = false;
};

class PolylineEntity : public Entity
{
public:
    PolylineEntity(std::vector<WorldPoint> pts, bool isClosed) : points(std::move(pts)), closed(isClosed) {}
    EntityType type() const override { return EntityType::Polyline; }
    QString typeName() const override
    {
        return is3D() ? QCoreApplication::translate("Entity", "3D Polyline") : QCoreApplication::translate("Entity", "Polyline");
    }
    std::shared_ptr<Entity> clone() const override { return std::make_shared<PolylineEntity>(*this); }
    double zAt(const WorldPoint& p) const override;
    void segments(std::vector<Segment>& out, double pixelsPerMeter) const override;
    void snapPoints(std::vector<SnapPoint>& out) const override;
    void grips(std::vector<WorldPoint>& out) const override;
    bool moveGrip(int index, const WorldPoint& to) override;
    void move(double dx, double dy) override;
    void rotate(const WorldPoint& center, double angle) override;
    void mirror(const WorldPoint& a, const WorldPoint& b) override;
    void scale(const WorldPoint& center, double factor) override;

    double length() const;
    double area() const; // só faz sentido se fechada

    // Trechos em arco (bulge do DXF, código 42): tan(ângulo do arco / 4),
    // positivo = anti-horário. Um valor por trecho; vazio = todos retos.
    double bulge(size_t segment) const { return segment < bulges.size() ? bulges[segment] : 0.0; }
    void setBulge(size_t segment, double b);
    bool hasArcs() const;
    size_t segmentCount() const { return points.size() < 2 ? 0 : (closed && points.size() > 2 ? points.size() : points.size() - 1); }
    WorldPoint segmentStart(size_t s) const { return points[s]; }
    WorldPoint segmentEnd(size_t s) const { return points[(s + 1) % points.size()]; }
    // Centro, raio, ângulo inicial e varredura (com sinal) de um trecho em arco.
    bool segmentArc(size_t s, WorldPoint& c, double& r, double& start, double& sweep) const;
    WorldPoint segmentMid(size_t s) const;
    // Faz o trecho virar um arco que passa pelo ponto (reta se alinhado).
    void setSegmentThrough(size_t s, const WorldPoint& p);
    void insertVertex(size_t afterVertex, const WorldPoint& p);
    bool removeVertex(size_t vertex);
    // Cópia só com trechos retos (arcos viram pequenos trechos, erro de ~5 mm),
    // para os comandos que ainda só trabalham com retas.
    PolylineEntity flattened() const;

    std::vector<WorldPoint> points;
    std::vector<double> bulges;
    bool closed = false;
    // Largura global (Global width / PLINE Width), em unidades do desenho; 0 = linha fina.
    double width = 0.0;
    // 3D Polyline (3DPOLY): Z de cada vértice (vazio = polilinha 2D na elevação). Só trechos retos.
    std::vector<double> zs;
    bool is3D() const { return !zs.empty(); }
    double vertexZ(size_t i) const { return i < zs.size() ? zs[i] : elevation; }
};

class CircleEntity : public Entity
{
public:
    CircleEntity(const WorldPoint& c, double r) : center(c), radius(r) {}
    EntityType type() const override { return EntityType::Circle; }
    QString typeName() const override { return QCoreApplication::translate("Entity", "Circle"); }
    std::shared_ptr<Entity> clone() const override { return std::make_shared<CircleEntity>(*this); }
    void segments(std::vector<Segment>& out, double pixelsPerMeter) const override;
    void snapPoints(std::vector<SnapPoint>& out) const override;
    double distanceTo(const WorldPoint& p, double pixelsPerMeter) const override;
    void grips(std::vector<WorldPoint>& out) const override;
    bool moveGrip(int index, const WorldPoint& to) override;
    void move(double dx, double dy) override;
    void rotate(const WorldPoint& center, double angle) override;
    void mirror(const WorldPoint& a, const WorldPoint& b) override;
    void scale(const WorldPoint& center, double factor) override;

    WorldPoint center;
    double radius = 0.0;
};

// Elipse (ou arco de elipse): centro, semieixo maior (vetor), razão menor/maior
// e parâmetros inicial e final (0 a 2π = elipse inteira), como o ELLIPSE do DXF.
class EllipseEntity : public Entity
{
public:
    EllipseEntity(const WorldPoint& c, const WorldPoint& major, double r)
        : center(c), majorAxis(major), ratio(r) {}
    EntityType type() const override { return EntityType::Ellipse; }
    QString typeName() const override { return QCoreApplication::translate("Entity", "Ellipse"); }
    std::shared_ptr<Entity> clone() const override { return std::make_shared<EllipseEntity>(*this); }
    void segments(std::vector<Segment>& out, double pixelsPerMeter) const override;
    void snapPoints(std::vector<SnapPoint>& out) const override;
    void grips(std::vector<WorldPoint>& out) const override;
    bool moveGrip(int index, const WorldPoint& to) override;
    void move(double dx, double dy) override;
    void rotate(const WorldPoint& center, double angle) override;
    void mirror(const WorldPoint& a, const WorldPoint& b) override;
    void scale(const WorldPoint& center, double factor) override;

    bool isFull() const { return std::abs(endParam - startParam - 2.0 * kPi) < 1e-9; }
    WorldPoint pointAt(double param) const;
    double majorRadius() const { return std::hypot(majorAxis.x, majorAxis.y); }
    double minorRadius() const { return majorRadius() * ratio; }
    double rotation() const { return std::atan2(majorAxis.y, majorAxis.x); }
    double area() const; // elipse inteira
    double length() const;

    WorldPoint center;
    WorldPoint majorAxis{1, 0};
    double ratio = 1.0;
    double startParam = 0.0;
    double endParam = 2.0 * kPi;
};

// Arco anti-horário que começa em startAngle e percorre sweep radianos.
class ArcEntity : public Entity
{
public:
    ArcEntity(const WorldPoint& c, double r, double start, double sw)
        : center(c), radius(r), startAngle(start), sweep(sw) {}
    // Arco que começa em p1, passa por p2 e termina em p3.
    static std::shared_ptr<ArcEntity> fromThreePoints(const WorldPoint& p1, const WorldPoint& p2,
                                                      const WorldPoint& p3);

    EntityType type() const override { return EntityType::Arc; }
    QString typeName() const override { return QCoreApplication::translate("Entity", "Arc"); }
    std::shared_ptr<Entity> clone() const override { return std::make_shared<ArcEntity>(*this); }
    void segments(std::vector<Segment>& out, double pixelsPerMeter) const override;
    void snapPoints(std::vector<SnapPoint>& out) const override;
    void grips(std::vector<WorldPoint>& out) const override;
    bool moveGrip(int index, const WorldPoint& to) override;
    void move(double dx, double dy) override;
    void rotate(const WorldPoint& center, double angle) override;
    void mirror(const WorldPoint& a, const WorldPoint& b) override;
    void scale(const WorldPoint& center, double factor) override;

    WorldPoint pointAt(double angle) const;

    WorldPoint center;
    double radius = 0.0;
    double startAngle = 0.0;
    double sweep = 0.0;
};

// Texto (uma ou mais linhas, separadas por \n). position = canto inferior
// esquerdo da primeira linha (linha de base). height = altura das letras
// maiúsculas, em metros. Fonte: qualquer fonte instalada no Windows.
class TextEntity : public Entity
{
public:
    TextEntity(const WorldPoint& pos, double h, double ang, const QString& t)
        : position(pos), height(h), angle(ang), text(t) {}
    EntityType type() const override { return EntityType::Text; }
    QString typeName() const override { return QCoreApplication::translate("Entity", "Text"); }
    std::shared_ptr<Entity> clone() const override { return std::make_shared<TextEntity>(*this); }
    // O texto em si é desenhado pela área de desenho com QPainter.
    void segments(std::vector<Segment>&, double) const override {}
    void hitSegments(std::vector<Segment>& out, double pixelsPerMeter) const override;
    void snapPoints(std::vector<SnapPoint>& out) const override;
    double distanceTo(const WorldPoint& p, double pixelsPerMeter) const override;
    void grips(std::vector<WorldPoint>& out) const override;
    bool moveGrip(int index, const WorldPoint& to) override;
    void move(double dx, double dy) override;
    void rotate(const WorldPoint& center, double angle) override;
    void mirror(const WorldPoint& a, const WorldPoint& b) override;
    void scale(const WorldPoint& center, double factor) override;
    void texts(std::vector<TextPlacement>& out) const override;

    static constexpr int kFontPixelSize = 100;
    static QFont font(const QString& family = QString(), bool bold = false, bool italic = false);
    static double capHeight(const QString& family = QString(), bool bold = false, bool italic = false);
    static TextPlacement placement(const WorldPoint& pos, double height, double angle, const QString& text,
                                   const QString& family = QString(), bool bold = false, bool italic = false);
    QFont entityFont() const { return font(fontFamily, bold, italic); }
    // Quantos metros vale 1 pixel da fonte de referência (kFontPixelSize).
    double metersPerFontPixel() const;
    double width() const;       // da linha mais larga
    double lineSpacing() const { return height * 5.0 / 3.0; } // como o AutoCAD
    QStringList lines() const { return text.split(QLatin1Char('\n')); }

    WorldPoint position;
    double height = 2.5;
    double angle = 0.0; // radianos, anti-horário
    QString text;
    QString fontFamily = QStringLiteral("Arial");
    bool bold = false;
    bool italic = false;
    QString style = QStringLiteral("Standard"); // estilo de texto (STYLE)
    double widthFactor = 1.0;
    double oblique = 0.0; // radianos (inclinação das letras)
};

// Definição de atributo (ATTDEF): um campo de texto que cada inserção do
// bloco preenche com um valor (ex.: ESTACA, DIAMETRO, COTA). Fora de um bloco
// aparece mostrando a etiqueta (tag).
class AttributeDefinition : public Entity
{
public:
    AttributeDefinition(const QString& t, const QString& p, const QString& def, const WorldPoint& pos, double h,
                        double ang)
        : tag(t), prompt(p), defaultValue(def), position(pos), height(h), angle(ang) {}
    EntityType type() const override { return EntityType::AttributeDefinition; }
    QString typeName() const override { return QCoreApplication::translate("Entity", "Attribute Definition"); }
    std::shared_ptr<Entity> clone() const override { return std::make_shared<AttributeDefinition>(*this); }
    void segments(std::vector<Segment>&, double) const override {}
    void hitSegments(std::vector<Segment>& out, double pixelsPerMeter) const override;
    void snapPoints(std::vector<SnapPoint>& out) const override;
    double distanceTo(const WorldPoint& p, double pixelsPerMeter) const override;
    void grips(std::vector<WorldPoint>& out) const override;
    bool moveGrip(int index, const WorldPoint& to) override;
    void move(double dx, double dy) override;
    void rotate(const WorldPoint& center, double angle) override;
    void mirror(const WorldPoint& a, const WorldPoint& b) override;
    void scale(const WorldPoint& center, double factor) override;
    void texts(std::vector<TextPlacement>& out) const override;

    // Texto equivalente mostrando um valor (usado nas inserções do bloco).
    TextEntity asText(const QString& value) const;

    QString tag;
    QString prompt;
    QString defaultValue;
    WorldPoint position;
    double height = 2.5;
    double angle = 0.0;
    bool invisible = false;
    bool constant = false; // valor fixo: não pergunta na inserção
};

// Definição de bloco: um conjunto de objetos com um ponto base. As inserções
// (BlockReference) apontam para a definição; redefinir o bloco atualiza todas.
struct BlockDefinition
{
    QString name;
    WorldPoint base;
    std::vector<EntityPtr> entities;
    QString description;
    // Comportamento (janela Block Definition do AutoCAD; BLOCK_RECORD 70/280/281 no DXF).
    bool allowExploding = true;
    bool scaleUniformly = false;
    bool annotative = false;
    int units = 0; // INSUNITS: 0 sem unidade, 4 mm, 5 cm, 6 m...
    // Bloco dinâmico: parâmetros e ações (vazio = bloco comum).
    std::vector<BlockParameter> parameters;
    std::vector<BlockAction> actions;
    // Referência externa (XREF): o conteúdo vem deste arquivo.
    QString xrefPath;
    bool xrefOverlay = false; // sobreposição: não aparece quando este desenho é referência de outro
    bool xrefLoaded = false;  // o arquivo foi encontrado e lido

    bool isXref() const { return !xrefPath.isEmpty(); }
    // IMAGEFRAME / FRAME: 0 = moldura das imagens escondida, 1 = mostra e imprime, 2 = mostra e não imprime.
    static int& imageFrame() { static int v = 1; return v; }
    bool isDynamic() const { return !parameters.empty(); }
    const BlockParameter* parameter(const QString& name) const;
    std::vector<const AttributeDefinition*> attributeDefinitions() const;
    // O bloco usa (direta ou indiretamente) o bloco com este nome?
    bool uses(const QString& blockName) const;
};
using BlockDefPtr = std::shared_ptr<const BlockDefinition>;

struct AttributeValue
{
    QString tag;
    QString value;
};

// Inserção de bloco (INSERT): ponto de inserção, escalas X/Y, rotação e os
// valores dos atributos.
class BlockReference : public Entity
{
public:
    BlockReference(BlockDefPtr def, const WorldPoint& pos) : block(std::move(def)), position(pos) {}
    EntityType type() const override { return EntityType::BlockReference; }
    QString typeName() const override
    {
        return xinfo.startsWith(QLatin1String("AP;")) ? QCoreApplication::translate("Entity", "Array (Path)")
                                                       : QCoreApplication::translate("Entity", "Block Reference");
    }
    std::shared_ptr<Entity> clone() const override { return std::make_shared<BlockReference>(*this); }
    void segments(std::vector<Segment>& out, double pixelsPerMeter) const override;
    void hitSegments(std::vector<Segment>& out, double pixelsPerMeter) const override;
    void snapPoints(std::vector<SnapPoint>& out) const override;
    void grips(std::vector<WorldPoint>& out) const override;
    bool moveGrip(int index, const WorldPoint& to) override;
    void move(double dx, double dy) override;
    void rotate(const WorldPoint& center, double angle) override;
    void mirror(const WorldPoint& a, const WorldPoint& b) override;
    void scale(const WorldPoint& center, double factor) override;
    void texts(std::vector<TextPlacement>& out) const override;

    // Do sistema do bloco para o desenho.
    Affine transform() const;
    QString attributeValue(const AttributeDefinition& def) const;
    void setAttributeValue(const QString& tag, const QString& value);
    // Objetos do bloco já posicionados no desenho (para EXPLODE). Os
    // atributos viram textos com o valor preenchido.
    std::vector<EntityPtr> explode() const;

    BlockDefPtr block;
    WorldPoint position;
    double scaleX = 1.0;
    double scaleY = 1.0;
    double rotation = 0.0; // radianos, anti-horário
    std::vector<AttributeValue> attributes;
    DynValues dyn; // valores dos parâmetros do bloco dinâmico (faltando = padrão)
    // XCLIP: contorno do recorte nas coordenadas do bloco (vazio = sem recorte).
    // Invertido: esconde o que fica dentro. Desligado: guarda o contorno, mostra tudo.
    std::vector<WorldPoint> clip;
    bool clipInvert = false;
    bool clipOn = true;
    bool clipped() const { return clipOn && clip.size() >= 3; }
    // Polígono de recorte (coordenadas do bloco), já com o invertido montado.
    std::vector<WorldPoint> clipPolygon() const;

    // Valor de um parâmetro nesta inserção.
    DynValue value(const BlockParameter& p) const;
    void setValue(const BlockParameter& p, const DynValue& v);
    // Objetos do bloco como ficam nesta inserção (bloco dinâmico: depois das
    // ações e da visibilidade), nas coordenadas do bloco.
    const std::vector<EntityPtr>& content() const;
    // Valores diferentes do padrão (precisa de bloco anônimo no DXF).
    bool isCustomized() const;
    void regen() const override
    {
        m_content.reset();
        m_contentDef = nullptr;
    }

private:
    mutable std::shared_ptr<const std::vector<EntityPtr>> m_content;
    mutable const BlockDefinition* m_contentDef = nullptr;
    mutable DynValues m_contentValues;
};

// Objetos dos blocos dinâmicos depois das ações (coordenadas do bloco).
std::vector<EntityPtr> evaluateDynamicBlock(const BlockDefinition& def, const DynValues& values);

// Guardar no DXF (XDATA "APPROADS_DYN"): parâmetros e ações do bloco, valores da inserção.
QString dynamicBlockToJson(const BlockDefinition& def);
bool dynamicBlockFromJson(BlockDefinition& def, const QString& json);
QString dynValuesToJson(const QString& blockName, const DynValues& values);
bool dynValuesFromJson(const QString& json, QString& blockName, DynValues& values);

// Parâmetro de bloco dinâmico, enquanto o bloco está aberto no Editor de blocos.
class BlockParameterEntity : public Entity
{
public:
    explicit BlockParameterEntity(BlockParameter p) : param(std::move(p)) {}
    EntityType type() const override { return EntityType::BlockParameter; }
    QString typeName() const override { return QCoreApplication::translate("Entity", "Block Parameter"); }
    std::shared_ptr<Entity> clone() const override { return std::make_shared<BlockParameterEntity>(*this); }
    void segments(std::vector<Segment>& out, double pixelsPerMeter) const override;
    void snapPoints(std::vector<SnapPoint>& out) const override;
    void move(double dx, double dy) override;
    void rotate(const WorldPoint& center, double angle) override;
    void mirror(const WorldPoint& a, const WorldPoint& b) override;
    void scale(const WorldPoint& center, double factor) override;
    void texts(std::vector<TextPlacement>& out) const override;

    BlockParameter param;
    double textHeight = 1.0;
    // Visibilidade: objetos escondidos em cada estado (ids no documento, durante a edição).
    std::vector<std::vector<quint64>> hiddenIds;
};

// Ação de bloco dinâmico (ícone no Editor de blocos).
class BlockActionEntity : public Entity
{
public:
    explicit BlockActionEntity(BlockAction a) : action(std::move(a)) {}
    EntityType type() const override { return EntityType::BlockAction; }
    QString typeName() const override { return QCoreApplication::translate("Entity", "Block Action"); }
    std::shared_ptr<Entity> clone() const override { return std::make_shared<BlockActionEntity>(*this); }
    void segments(std::vector<Segment>& out, double pixelsPerMeter) const override;
    void snapPoints(std::vector<SnapPoint>&) const override {}
    void move(double dx, double dy) override;
    void rotate(const WorldPoint& center, double angle) override;
    void mirror(const WorldPoint& a, const WorldPoint& b) override;
    void scale(const WorldPoint& center, double factor) override;
    void texts(std::vector<TextPlacement>& out) const override;

    BlockAction action;
    double textHeight = 1.0;
    std::vector<quint64> selection; // objetos afetados (ids no documento, durante a edição)
};

// Família de linhas de um padrão de hachura (formato .pat do AutoCAD):
// ângulo, origem, deslocamento entre linhas (dx ao longo, dy entre linhas) e traços.
struct HatchLineFamily
{
    double angle; // graus
    double originX, originY;
    double deltaX, deltaY;
    std::vector<double> dashes; // vazio = linha contínua
};

struct HatchPattern
{
    QString name;
    QString description;
    std::vector<HatchLineFamily> families; // vazio = SOLID (preenchimento)
};

const std::vector<HatchPattern>& hatchPatterns();
const HatchPattern* findHatchPattern(const QString& name);

// Hachura (HATCH): contornos fechados (o que fica entre contornos alternados,
// como ilhas, não é preenchido) com um padrão, escala e ângulo.
class HatchEntity : public Entity
{
public:
    HatchEntity(std::vector<std::vector<WorldPoint>> l, const QString& p, double s, double a)
        : loops(std::move(l)), pattern(p), patternScale(s), patternAngle(a) {}
    EntityType type() const override { return EntityType::Hatch; }
    QString typeName() const override
    {
        return wipeout ? QCoreApplication::translate("Entity", "Wipeout") : QCoreApplication::translate("Entity", "Hatch");
    }
    std::shared_ptr<Entity> clone() const override { return std::make_shared<HatchEntity>(*this); }
    void segments(std::vector<Segment>& out, double pixelsPerMeter) const override;
    void hitSegments(std::vector<Segment>& out, double pixelsPerMeter) const override;
    void snapPoints(std::vector<SnapPoint>&) const override {}
    double distanceTo(const WorldPoint& p, double pixelsPerMeter) const override;
    void move(double dx, double dy) override;
    void rotate(const WorldPoint& center, double angle) override;
    void mirror(const WorldPoint& a, const WorldPoint& b) override;
    void scale(const WorldPoint& center, double factor) override;

    bool isSolid() const;
    bool contains(const WorldPoint& p) const; // regra par/ímpar
    double area() const;

    std::vector<std::vector<WorldPoint>> loops;
    QString pattern = QStringLiteral("ANSI31");
    double patternScale = 1.0;
    double patternAngle = 0.0; // radianos
    WorldPoint origin;         // origem do padrão (HPORIGIN)

    // Associativa: acompanha os objetos do contorno quando eles mudam.
    bool associative = false;
    // WIPEOUT: área que esconde o que está embaixo (pinta com a cor do fundo), com moldura.
    bool wipeout = false;
    bool wipeoutFrame = true;
    // GRADIENT: padrão GR_LINEAR, GR_CYLIN, GR_INVCYL, GR_SPHER, GR_INVSPH, GR_HEMISP,
    // GR_INVHEM, GR_CURVED ou GR_INVCUR, da cor 1 para a cor 2; o ângulo é patternAngle.
    bool isGradient() const { return pattern.startsWith(QLatin1String("GR_"), Qt::CaseInsensitive); }
    Color gradColor1 = Color::fromIndex(5);
    Color gradColor2 = Color::fromIndex(2);
    bool gradCentered = true;
    // 0 = cor 1, 1 = cor 2, no ponto p.
    double gradientValue(const WorldPoint& p) const;
    // Caixa do gradiente (calculada uma vez para pintar muitos pontos).
    struct GradientFrame { WorldPoint c, d, n; double u0 = 0, u1 = 1, v0 = 0, v1 = 1, radius = 1; };
    GradientFrame gradientFrame() const;
    double gradientValue(const GradientFrame& f, const WorldPoint& p) const;
    static QStringList gradientNames();
    std::vector<quint64> boundaryIds; // objetos do contorno
    std::vector<WorldPoint> seeds;    // pontos clicados (vazio = feita com "Selecionar objetos")
};

// Imagem (IMAGEATTACH): arquivo de imagem posicionado no desenho. origin é o canto
// de baixo à esquerda; u e v são os lados (largura e altura, já girados).
class ImageEntity : public Entity
{
public:
    ImageEntity(const QString& file, const WorldPoint& o, const WorldPoint& uSide, const WorldPoint& vSide)
        : path(file), origin(o), u(uSide), v(vSide) {}
    EntityType type() const override { return EntityType::Image; }
    QString typeName() const override { return QCoreApplication::translate("Entity", "Raster Image"); }
    std::shared_ptr<Entity> clone() const override { return std::make_shared<ImageEntity>(*this); }
    void segments(std::vector<Segment>& out, double pixelsPerMeter) const override;
    // Os quatro lados contam no zoom mesmo com a moldura desligada.
    Box bounds(double pixelsPerMeter) const override;
    void snapPoints(std::vector<SnapPoint>& out) const override;
    double distanceTo(const WorldPoint& p, double pixelsPerMeter) const override;
    void grips(std::vector<WorldPoint>& out) const override;
    bool moveGrip(int index, const WorldPoint& to) override;
    void move(double dx, double dy) override;
    void rotate(const WorldPoint& center, double angle) override;
    void mirror(const WorldPoint& a, const WorldPoint& b) override;
    void scale(const WorldPoint& center, double factor) override;

    // A imagem (lida do arquivo uma vez e guardada). Nula se o arquivo não abre.
    const QImage* image() const;
    static const QImage* loadImage(const QString& path);
    // Tamanho no arquivo: uma imagem enorme é guardada reduzida na memória.
    static QSize fileSize(const QString& path);
    // Tamanho em pixels (0x0 se não abre).
    QSize pixelSize() const;
    bool found() const { return image() != nullptr; }

    QString path;
    WorldPoint origin;
    WorldPoint u;
    WorldPoint v;
    bool showFrame = true;
    int fade = 0; // 0 a 100
    int brightness = 50; // ADJUST: 0 a 100
    int contrast = 50;   // ADJUST: 0 a 100
    QSize pixels;  // tamanho em pixels guardado no DXF (para quando o arquivo não é encontrado)
};

// Viewport (MVIEW): janela retangular numa folha (layout) que mostra o
// desenho do Model numa escala. Coordenadas da folha em milímetros; as do
// Model em metros. viewScale = milímetros da folha por metro do Model
// (1:1000 -> 1; 1:500 -> 2; 1:2000 -> 0,5).
class ViewportEntity : public Entity
{
public:
    ViewportEntity(const WorldPoint& c, double w, double h, const WorldPoint& view, double s)
        : center(c), width(w), height(h), viewCenter(view), viewScale(s) {}
    EntityType type() const override { return EntityType::Viewport; }
    QString typeName() const override { return QCoreApplication::translate("Entity", "Viewport"); }
    std::shared_ptr<Entity> clone() const override { return std::make_shared<ViewportEntity>(*this); }
    void segments(std::vector<Segment>& out, double pixelsPerMeter) const override;
    void snapPoints(std::vector<SnapPoint>& out) const override;
    void grips(std::vector<WorldPoint>& out) const override;
    bool moveGrip(int index, const WorldPoint& to) override;
    void move(double dx, double dy) override;
    void rotate(const WorldPoint& center, double angle) override;
    void mirror(const WorldPoint& a, const WorldPoint& b) override;
    void scale(const WorldPoint& center, double factor) override;

    // Do Model (metros) para a folha (milímetros).
    Affine modelToPaper() const;
    Affine paperToModel() const;
    Box paperBox() const;
    // Denominador da escala (1:N).
    double scaleDenominator() const { return viewScale > 0.0 ? 1000.0 / viewScale : 0.0; }

    WorldPoint center;   // na folha (mm)
    double width = 100.0;
    double height = 100.0;
    WorldPoint viewCenter; // no Model (m), na cota zero
    double viewScale = 1.0;
    // Vista 3D da viewport (como a vista do Model): giro em volta de Z e inclinação (0 = planta).
    double viewAngle = 0.0;
    double viewTilt = 0.0;
    bool is3D() const { return viewTilt != 0.0 || viewAngle != 0.0; }
    // Quanto um metro de altura (Z) anda na folha (mm) nessa vista.
    WorldPoint zToPaper() const;
    bool locked = false;
    // Viewport poligonal (MVIEW Polygonal/Object): contorno na folha (mm).
    // Vazio = retângulo (center, width, height). Com contorno, o retângulo é a caixa dele.
    std::vector<WorldPoint> clip;
    // Contorno usado para recortar (o polígono, ou os 4 cantos).
    std::vector<WorldPoint> outline() const;
    bool containsPaper(const WorldPoint& p) const;
    // Muda a caixa sem mexer no desenho do Model sobre a folha.
    void setBox(const Box& box);
};

// Cópia do objeto com a transformação aplicada. Com escala não uniforme,
// círculos e arcos viram polilinhas.
std::shared_ptr<Entity> transformedClone(const Entity& e, const Affine& t);
