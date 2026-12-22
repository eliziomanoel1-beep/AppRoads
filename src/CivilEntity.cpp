#include "CivilEntity.h"

#include "Drainage.h"
#include "SurfaceDrainage.h"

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
    case Kind::Culvert: return QCoreApplication::translate("Entity", "Culvert");
    case Kind::SurfaceDrain: return QCoreApplication::translate("Entity", "Surface Drainage");
    case Kind::Other: break;
    }
    return QCoreApplication::translate("Entity", "Civil Object");
}

void CivilEntity::segments(std::vector<Segment>& out, double pixelsPerMeter) const
{
    for (const EntityPtr& e : items)
        e->segments(out, pixelsPerMeter);
}

const CivilEntity::Cache& CivilEntity::cache(double pixelsPerMeter) const
{
    // Superfície com milhares de segmentos: calcula uma vez por faixa de zoom (fator 4).
    const double ppm = pixelsPerMeter > 0 ? pixelsPerMeter : 1.0;
    if (!m_cache || ppm > m_cache->ppm * 4 || ppm < m_cache->ppm / 4) {
        auto c = std::make_shared<Cache>();
        c->ppm = ppm;
        // A malha (triângulos) não conta para o clique: seleciona-se a superfície pelo contorno e pelas curvas.
        for (const EntityPtr& e : items)
            if (e->type() != EntityType::Modeler)
                e->hitSegments(c->hits, ppm);
        for (const Segment& s : c->hits) {
            c->box.add(s.a);
            c->box.add(s.b);
        }
        m_cache = c;
    }
    return *m_cache;
}

void CivilEntity::hitSegments(std::vector<Segment>& out, double pixelsPerMeter) const
{
    const Cache& c = cache(pixelsPerMeter);
    out.insert(out.end(), c.hits.begin(), c.hits.end());
}

Box CivilEntity::bounds(double pixelsPerMeter) const { return cache(pixelsPerMeter).box; }

void CivilEntity::snapPoints(std::vector<SnapPoint>& out) const
{
    // Só os pontos que importam (como no Civil 3D): sem os vértices das curvas de nível.
    if (items.empty())
        return;
    if (useSnapItems) {
        for (size_t i : snapItems)
            if (i < items.size())
                items[i]->snapPoints(out);
        return;
    }
    const Entity& first = *items.front();
    switch (kind) {
    case Kind::Surface: break;
    case Kind::Alignment:
    case Kind::Parcel:
    case Kind::Point: first.snapPoints(out); break; // eixo, lote, ponto
    case Kind::Structure:
        if (first.type() == EntityType::Circle)
            out.push_back({SnapType::Center, static_cast<const CircleEntity&>(first).center, first.elevation});
        break;
    case Kind::SurfaceDrain: // usa snapItems
    case Kind::Culvert: first.snapPoints(out); break; // eixo do bueiro: pontas e meio
    case Kind::Pipe:
        if (items.size() >= 3)
            items[2]->snapPoints(out); // eixo do tubo: pontas e meio
        break;
    case Kind::Other:
        for (const EntityPtr& e : items)
            if (e->type() != EntityType::Text && e->type() != EntityType::Modeler)
                e->snapPoints(out);
        break;
    }
}

void CivilEntity::texts(std::vector<TextPlacement>& out) const
{
    for (const EntityPtr& e : items)
        e->texts(out);
}

template <class F> void CivilEntity::transform(F f)
{
    m_cache.reset();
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

void CivilEntity::gripShapes(std::vector<GripShape>& out) const
{
    if (kind == Kind::Culvert)
        drainage::gripShapes(*this, out);
}

void CivilEntity::grips(std::vector<WorldPoint>& out) const
{
    if (kind == Kind::Culvert && !source.isEmpty())
        drainage::grips(*this, out);
    else if (kind == Kind::SurfaceDrain && !source.isEmpty())
        surfdrain::grips(*this, out);
}

bool CivilEntity::moveGrip(int index, const WorldPoint& p)
{
    if ((kind != Kind::Culvert && kind != Kind::SurfaceDrain) || source.isEmpty())
        return false;
    // O bueiro se refaz inteiro (outra planta, outro rótulo): a área de clique guardada não vale mais.
    const int space0 = space;
    if (!(kind == Kind::SurfaceDrain ? surfdrain::moveGrip(*this, index, p) : drainage::moveGrip(*this, index, p)))
        return false;
    space = space0;
    m_cache.reset();
    return true;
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
