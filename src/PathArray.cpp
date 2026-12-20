#include "PathArray.h"

#include "Document.h"

#include <QLocale>

#include <algorithm>
#include <cmath>

void PathSamples::at(double s, WorldPoint& p, double& angle) const
{
    if (pts.size() < 2) {
        p = pts.empty() ? WorldPoint{} : pts.front();
        angle = 0.0;
        return;
    }
    s = std::clamp(s, 0.0, length());
    size_t i = size_t(std::upper_bound(acc.begin(), acc.end(), s) - acc.begin());
    i = std::clamp<size_t>(i, 1, pts.size() - 1);
    // Trecho de comprimento zero: usa o próximo para a direção.
    while (i + 1 < pts.size() && acc[i] - acc[i - 1] <= 1e-12)
        ++i;
    const WorldPoint a = pts[i - 1], b = pts[i];
    const double seg = acc[i] - acc[i - 1];
    const double t = seg > 0.0 ? std::clamp((s - acc[i - 1]) / seg, 0.0, 1.0) : 0.0;
    p = a + (b - a) * t;
    angle = std::atan2(b.y - a.y, b.x - a.x);
}

double PathSamples::project(const WorldPoint& q) const
{
    double best = 1e300, bestS = 0.0;
    for (size_t i = 1; i < pts.size(); ++i) {
        const WorldPoint a = pts[i - 1], b = pts[i];
        const WorldPoint d = b - a;
        const double len2 = d.x * d.x + d.y * d.y;
        double t = len2 > 0.0 ? ((q.x - a.x) * d.x + (q.y - a.y) * d.y) / len2 : 0.0;
        t = std::clamp(t, 0.0, 1.0);
        const WorldPoint p = a + d * t;
        const double dist = distance(p, q);
        if (dist < best) {
            best = dist;
            bestS = acc[i - 1] + (acc[i] - acc[i - 1]) * t;
        }
    }
    return bestS;
}

PathSamples samplePath(const Entity& e)
{
    // Resolução pelo tamanho do caminho: uns 4000 pontos de tela ao longo dele.
    const Box b = e.bounds(1.0);
    const double extent = std::isfinite(b.minX) ? std::max({b.maxX - b.minX, b.maxY - b.minY, 1e-6}) : 1.0;
    std::vector<Segment> segs;
    e.segments(segs, 4000.0 / extent);
    PathSamples path;
    for (const Segment& sg : segs) {
        if (path.pts.empty()) {
            path.pts.push_back(sg.a);
            path.acc.push_back(0.0);
        } else if (distance(path.pts.back(), sg.a) > 1e-9) {
            path.acc.push_back(path.acc.back() + distance(path.pts.back(), sg.a));
            path.pts.push_back(sg.a);
        }
        path.acc.push_back(path.acc.back() + distance(sg.a, sg.b));
        path.pts.push_back(sg.b);
    }
    return path;
}

std::optional<PathArrayParams> PathArrayParams::parse(const QString& xinfo)
{
    if (!xinfo.startsWith(QLatin1String("AP;")))
        return std::nullopt;
    PathArrayParams p;
    for (const QString& part : xinfo.mid(3).split(QLatin1Char(';'), Qt::SkipEmptyParts)) {
        const QString k = part.section(QLatin1Char('='), 0, 0).trimmed().toLower();
        const QString v = part.section(QLatin1Char('='), 1).trimmed();
        const double num = QLocale::c().toDouble(v);
        if (k == QLatin1String("key"))
            p.key = v;
        else if (k == QLatin1String("src"))
            p.source = v;
        else if (k == QLatin1String("m"))
            p.divide = v.compare(QLatin1String("D"), Qt::CaseInsensitive) == 0;
        else if (k == QLatin1String("n"))
            p.count = std::clamp(int(std::lround(num)), 1, 10000);
        else if (k == QLatin1String("s"))
            p.spacing = num;
        else if (k == QLatin1String("al"))
            p.align = v != QLatin1String("0");
        else if (k == QLatin1String("bx"))
            p.base.x = num;
        else if (k == QLatin1String("by"))
            p.base.y = num;
        else if (k == QLatin1String("a0"))
            p.startAngle = num;
    }
    if (p.key.isEmpty() || p.source.isEmpty())
        return std::nullopt;
    if (!(p.spacing > 0.0))
        p.spacing = 1.0;
    return p;
}

QString PathArrayParams::toString() const
{
    auto n = [](double v) { return QString::number(v, 'g', 17); };
    QString out = QStringLiteral("AP;key=%1;src=%2;m=%3;n=%4;s=%5;al=%6;bx=%7;by=%8")
                      .arg(key, source, divide ? QStringLiteral("D") : QStringLiteral("M"))
                      .arg(count)
                      .arg(n(spacing))
                      .arg(align ? 1 : 0)
                      .arg(n(base.x), n(base.y));
    if (std::isfinite(startAngle))
        out += QStringLiteral(";a0=") + n(startAngle);
    return out;
}

double PathArrayParams::step(const PathSamples& path) const
{
    if (!divide)
        return spacing;
    const double L = path.length();
    return count > 1 ? L / double(path.closed() ? count : count - 1) : 0.0;
}

std::vector<EntityPtr> pathArrayItems(const PathSamples& path, const std::vector<EntityPtr>& source,
                                      const PathArrayParams& params, bool includeFirst)
{
    std::vector<EntityPtr> out;
    const double L = path.length();
    if (L <= 0.0 || params.count < 1)
        return out;
    WorldPoint p0;
    double a0 = 0.0;
    path.at(0.0, p0, a0);
    if (std::isfinite(params.startAngle))
        a0 = params.startAngle;
    const double step = params.step(path);
    for (int i = includeFirst ? 0 : 1; i < params.count; ++i) {
        const double s = step * i;
        if (s > L + 1e-9)
            break;
        WorldPoint p;
        double a = 0.0;
        path.at(s, p, a);
        for (const EntityPtr& e : source) {
            if (!e)
                continue;
            std::shared_ptr<Entity> copy = e->clone();
            copy->xinfo.clear();
            copy->move(p.x - params.base.x, p.y - params.base.y);
            if ((params.align || std::isfinite(params.startAngle)) && std::abs(a - a0) > 1e-12) {
                // Sem alinhar: todos giram só o quanto o caminho inteiro girou.
                double turn = a - a0;
                if (!params.align) {
                    double cur0 = 0.0;
                    WorldPoint q;
                    path.at(0.0, q, cur0);
                    turn = cur0 - a0;
                }
                if (std::abs(turn) > 1e-12)
                    copy->rotate(p, turn);
            }
            out.push_back(copy);
        }
    }
    return out;
}

bool isPathArray(const Entity& e)
{
    return e.type() == EntityType::BlockReference && e.xinfo.startsWith(QLatin1String("AP;"));
}

QString pathKeyOf(const Entity& e)
{
    for (const QString& part : e.xinfo.split(QLatin1Char(';'), Qt::SkipEmptyParts))
        if (part.startsWith(QLatin1String("PK=")))
            return part.mid(3).trimmed();
    return {};
}

EntityPtr findArrayPath(const Document& doc, const QString& key, int space)
{
    if (key.isEmpty())
        return nullptr;
    for (const auto& [id, e] : doc.entities())
        if (e->space == space && pathKeyOf(*e) == key)
            return e;
    return nullptr;
}

QString newPathKey(const Document& doc)
{
    qint64 top = 0;
    for (const auto& [id, e] : doc.entities())
        top = std::max(top, pathKeyOf(*e).toLongLong());
    return QString::number(top + 1);
}

std::optional<BlockDefinition> pathArrayBlock(const Document& doc, const BlockReference& ref,
                                              const PathArrayParams& params)
{
    const EntityPtr pathEntity = findArrayPath(doc, params.key, ref.space);
    const BlockDefPtr src = doc.block(params.source);
    if (!pathEntity || !src || !ref.block)
        return std::nullopt;
    const PathSamples path = samplePath(*pathEntity);
    BlockDefinition def = *ref.block;
    def.entities = pathArrayItems(path, src->entities, params);
    if (def.entities.empty())
        return std::nullopt;
    // Os itens ficam sobre o caminho mesmo se a inserção foi movida ou girada junto com
    // ele: levados para o sistema do bloco (o inverso da inserção).
    const bool uniform = std::abs(ref.scaleX - ref.scaleY) < 1e-12 && std::abs(ref.scaleX) > 1e-12;
    for (EntityPtr& e : def.entities) {
        std::shared_ptr<Entity> local = e->clone();
        local->move(-ref.position.x, -ref.position.y);
        if (std::abs(ref.rotation) > 1e-15)
            local->rotate({0.0, 0.0}, -ref.rotation);
        if (uniform && std::abs(ref.scaleX - 1.0) > 1e-12)
            local->scale({0.0, 0.0}, 1.0 / ref.scaleX);
        local->move(def.base.x, def.base.y);
        e = local;
    }
    return def;
}

std::shared_ptr<BlockReference> rebuiltPathArray(const Document& doc, const BlockReference& ref,
                                                 const PathArrayParams& params)
{
    const std::optional<BlockDefinition> def = pathArrayBlock(doc, ref, params);
    if (!def)
        return nullptr;
    auto copy = std::static_pointer_cast<BlockReference>(ref.clone());
    copy->block = std::make_shared<BlockDefinition>(*def);
    copy->xinfo = params.toString();
    return copy;
}
