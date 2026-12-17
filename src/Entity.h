#pragma once

#include "Geometry.h"

#include <QFont>
#include <QString>

#include <memory>
#include <vector>

class Entity;
using EntityPtr = std::shared_ptr<const Entity>;

enum class EntityType { Point, Line, Polyline, Circle, Arc, Text };

enum class SnapType { Endpoint, Midpoint, Center, Quadrant, Intersection, Perpendicular, Node };

struct SnapPoint
{
    SnapType type;
    WorldPoint point;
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
    Box bounds(double pixelsPerMeter) const;
    bool insideBox(const Box& box, double pixelsPerMeter) const;
    bool crossesBox(const Box& box, double pixelsPerMeter) const;

    virtual void move(double dx, double dy) = 0;
    virtual void rotate(const WorldPoint& center, double angle) = 0;
    // Espelha em relação à reta que passa por a e b.
    virtual void mirror(const WorldPoint& a, const WorldPoint& b) = 0;
    virtual void scale(const WorldPoint& center, double factor) = 0;
};

class PointEntity : public Entity
{
public:
    explicit PointEntity(const WorldPoint& p) : position(p) {}
    EntityType type() const override { return EntityType::Point; }
    QString typeName() const override { return QStringLiteral("Ponto"); }
    std::shared_ptr<Entity> clone() const override { return std::make_shared<PointEntity>(*this); }
    void segments(std::vector<Segment>& out, double pixelsPerMeter) const override;
    void snapPoints(std::vector<SnapPoint>& out) const override;
    double distanceTo(const WorldPoint& p, double pixelsPerMeter) const override;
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
    QString typeName() const override { return QStringLiteral("Linha"); }
    std::shared_ptr<Entity> clone() const override { return std::make_shared<LineEntity>(*this); }
    void segments(std::vector<Segment>& out, double pixelsPerMeter) const override;
    void snapPoints(std::vector<SnapPoint>& out) const override;
    void move(double dx, double dy) override;
    void rotate(const WorldPoint& center, double angle) override;
    void mirror(const WorldPoint& a, const WorldPoint& b) override;
    void scale(const WorldPoint& center, double factor) override;

    WorldPoint start;
    WorldPoint end;
};

class PolylineEntity : public Entity
{
public:
    PolylineEntity(std::vector<WorldPoint> pts, bool isClosed) : points(std::move(pts)), closed(isClosed) {}
    EntityType type() const override { return EntityType::Polyline; }
    QString typeName() const override { return QStringLiteral("Polilinha"); }
    std::shared_ptr<Entity> clone() const override { return std::make_shared<PolylineEntity>(*this); }
    void segments(std::vector<Segment>& out, double pixelsPerMeter) const override;
    void snapPoints(std::vector<SnapPoint>& out) const override;
    void move(double dx, double dy) override;
    void rotate(const WorldPoint& center, double angle) override;
    void mirror(const WorldPoint& a, const WorldPoint& b) override;
    void scale(const WorldPoint& center, double factor) override;

    std::vector<WorldPoint> points;
    bool closed = false;
};

class CircleEntity : public Entity
{
public:
    CircleEntity(const WorldPoint& c, double r) : center(c), radius(r) {}
    EntityType type() const override { return EntityType::Circle; }
    QString typeName() const override { return QStringLiteral("Círculo"); }
    std::shared_ptr<Entity> clone() const override { return std::make_shared<CircleEntity>(*this); }
    void segments(std::vector<Segment>& out, double pixelsPerMeter) const override;
    void snapPoints(std::vector<SnapPoint>& out) const override;
    double distanceTo(const WorldPoint& p, double pixelsPerMeter) const override;
    void move(double dx, double dy) override;
    void rotate(const WorldPoint& center, double angle) override;
    void mirror(const WorldPoint& a, const WorldPoint& b) override;
    void scale(const WorldPoint& center, double factor) override;

    WorldPoint center;
    double radius = 0.0;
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
    QString typeName() const override { return QStringLiteral("Arco"); }
    std::shared_ptr<Entity> clone() const override { return std::make_shared<ArcEntity>(*this); }
    void segments(std::vector<Segment>& out, double pixelsPerMeter) const override;
    void snapPoints(std::vector<SnapPoint>& out) const override;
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

// Texto de uma linha. position = canto inferior esquerdo (linha de base).
// height = altura das letras maiúsculas, em metros.
class TextEntity : public Entity
{
public:
    TextEntity(const WorldPoint& pos, double h, double ang, const QString& t)
        : position(pos), height(h), angle(ang), text(t) {}
    EntityType type() const override { return EntityType::Text; }
    QString typeName() const override { return QStringLiteral("Texto"); }
    std::shared_ptr<Entity> clone() const override { return std::make_shared<TextEntity>(*this); }
    // O texto em si é desenhado pela área de desenho com QPainter.
    void segments(std::vector<Segment>&, double) const override {}
    void hitSegments(std::vector<Segment>& out, double pixelsPerMeter) const override;
    void snapPoints(std::vector<SnapPoint>& out) const override;
    double distanceTo(const WorldPoint& p, double pixelsPerMeter) const override;
    void move(double dx, double dy) override;
    void rotate(const WorldPoint& center, double angle) override;
    void mirror(const WorldPoint& a, const WorldPoint& b) override;
    void scale(const WorldPoint& center, double factor) override;

    static constexpr int kFontPixelSize = 100;
    static QFont font();
    // Quantos metros vale 1 pixel da fonte de referência (kFontPixelSize).
    double metersPerFontPixel() const;
    double width() const;

    WorldPoint position;
    double height = 2.5;
    double angle = 0.0; // radianos, anti-horário
    QString text;
};
