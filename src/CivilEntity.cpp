#include "CivilEntity.h"

#include <QCoreApplication>

QString CivilEntity::kindName(Kind k)
{
    switch (k) {
    case Kind::Surface: return QCoreApplication::translate("Entity", "TIN Surface");
    case Kind::Alignment: return QCoreApplication::translate("Entity", "Alignment");
    case Kind::Point: return QCoreApplication::translate("Entity", "COGO Point");
    case Kind::Parcel: return QCoreApplication::translate("Entity", "Parcel");
    case Kind::Pipe: return QCoreApplication::translate("Entity", "Pipe");
    case Kind::Structure: return QCoreApplication::translate("Entity", "Structure");
    case Kind::Other: break;
    }
    return QCoreApplication::translate("Entity", "Civil Object");
}

void CivilEntity::segments(std::vector<Segment>& out, double pixelsPerMeter) const
{
    for (const EntityPtr& e : items)
        e->segments(out, pixelsPerMeter);
}

void CivilEntity::hitSegments(std::vector<Segment>& out, double pixelsPerMeter) const
{
    // A malha (triângulos) não conta para o clique: seleciona-se a superfície pelo contorno e pelas curvas.
    for (const EntityPtr& e : items)
        if (e->type() != EntityType::Modeler)
            e->hitSegments(out, pixelsPerMeter);
}

void CivilEntity::snapPoints(std::vector<SnapPoint>& out) const
{
    for (const EntityPtr& e : items)
        if (e->type() != EntityType::Text && e->type() != EntityType::Modeler)
            e->snapPoints(out);
}

void CivilEntity::texts(std::vector<TextPlacement>& out) const
{
    for (const EntityPtr& e : items)
        e->texts(out);
}

template <class F> void CivilEntity::transform(F f)
{
    // As partes são compartilhadas com as cópias (desfazer): muda uma cópia de cada.
    for (std::vector<EntityPtr>* list : {&items, &model})
        for (EntityPtr& e : *list) {
            std::shared_ptr<Entity> c = e->clone();
            f(*c);
            e = c;
        }
}

void CivilEntity::move(double dx, double dy)
{
    transform([&](Entity& e) { e.move(dx, dy); });
}

void CivilEntity::rotate(const WorldPoint& center, double angle)
{
    transform([&](Entity& e) { e.rotate(center, angle); });
}

void CivilEntity::mirror(const WorldPoint& a, const WorldPoint& b)
{
    transform([&](Entity& e) { e.mirror(a, b); });
}

void CivilEntity::scale(const WorldPoint& center, double factor)
{
    transform([&](Entity& e) { e.scale(center, factor); });
}

std::vector<EntityPtr> CivilEntity::exploded() const
{
    std::vector<EntityPtr> out;
    for (const EntityPtr& e : items) {
        std::shared_ptr<Entity> c = e->clone();
        c->space = space;
        if (c->props.layer == QLatin1String("0"))
            c->props.layer = props.layer;
        out.push_back(c);
    }
    return out;
}
