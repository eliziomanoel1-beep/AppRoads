// Blocos dinâmicos: valores dos parâmetros, alças e a aplicação das ações.

#include "Entity.h"
#include "Modify.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <functional>

#include <algorithm>
#include <cmath>
#include <set>

namespace {

constexpr double kDeg = kPi / 180.0;

double angleDeg(const WorldPoint& v)
{
    double a = std::atan2(v.y, v.x) / kDeg;
    if (a < 0)
        a += 360.0;
    return a;
}

WorldPoint unit(const WorldPoint& v)
{
    const double len = std::hypot(v.x, v.y);
    return len > 0 ? WorldPoint{v.x / len, v.y / len} : WorldPoint{1.0, 0.0};
}

} // namespace

// ---------------------------------------------------------------- parâmetros

double BlockParameter::defaultDistance() const
{
    return std::hypot(end.x - base.x, end.y - base.y);
}

double BlockParameter::defaultAngle() const
{
    return angleDeg(end - base);
}

double BlockParameter::constrain(double v) const
{
    if (!list.empty()) {
        double best = list.front();
        for (double x : list)
            if (std::abs(x - v) < std::abs(best - v))
                best = x;
        return best;
    }
    if (increment > 0.0)
        v = minValue + std::round((v - minValue) / increment) * increment;
    if (maxValue > minValue)
        v = std::clamp(v, minValue, maxValue);
    else if (minValue > 0.0)
        v = std::max(v, minValue);
    return v;
}

QString blockParameterKindName(BlockParameter::Kind kind)
{
    switch (kind) {
    case BlockParameter::Kind::Point: return QCoreApplication::translate("Entity", "Point");
    case BlockParameter::Kind::Linear: return QCoreApplication::translate("Entity", "Linear");
    case BlockParameter::Kind::Polar: return QCoreApplication::translate("Entity", "Polar");
    case BlockParameter::Kind::XY: return QCoreApplication::translate("Entity", "XY");
    case BlockParameter::Kind::Rotation: return QCoreApplication::translate("Entity", "Rotation");
    case BlockParameter::Kind::Flip: return QCoreApplication::translate("Entity", "Flip");
    case BlockParameter::Kind::Visibility: return QCoreApplication::translate("Entity", "Visibility");
    }
    return QString();
}

QString blockActionKindName(BlockAction::Kind kind)
{
    switch (kind) {
    case BlockAction::Kind::Move: return QCoreApplication::translate("Entity", "Move");
    case BlockAction::Kind::Stretch: return QCoreApplication::translate("Entity", "Stretch");
    case BlockAction::Kind::Scale: return QCoreApplication::translate("Entity", "Scale");
    case BlockAction::Kind::Rotate: return QCoreApplication::translate("Entity", "Rotate");
    case BlockAction::Kind::Flip: return QCoreApplication::translate("Entity", "Flip");
    case BlockAction::Kind::Array: return QCoreApplication::translate("Entity", "Array");
    }
    return QString();
}

DynValue defaultDynValue(const BlockParameter& p)
{
    DynValue v;
    switch (p.kind) {
    case BlockParameter::Kind::Point:
        v.a = p.base.x;
        v.b = p.base.y;
        break;
    case BlockParameter::Kind::Linear:
        v.a = p.defaultDistance();
        break;
    case BlockParameter::Kind::Polar:
        v.a = p.defaultDistance();
        v.b = p.defaultAngle();
        break;
    case BlockParameter::Kind::XY:
        v.a = p.end.x - p.base.x;
        v.b = p.end.y - p.base.y;
        break;
    case BlockParameter::Kind::Rotation:
        v.a = p.defaultAngle();
        break;
    case BlockParameter::Kind::Flip:
        v.a = 0.0;
        break;
    case BlockParameter::Kind::Visibility:
        v.state = p.states.value(0);
        break;
    }
    return v;
}

WorldPoint dynGripPoint(const BlockParameter& p, const DynValue& v)
{
    switch (p.kind) {
    case BlockParameter::Kind::Point: return {v.a, v.b};
    case BlockParameter::Kind::Linear: return p.base + unit(p.end - p.base) * v.a;
    case BlockParameter::Kind::Polar: return p.base + WorldPoint{std::cos(v.b * kDeg), std::sin(v.b * kDeg)} * v.a;
    case BlockParameter::Kind::XY: return p.base + WorldPoint{v.a, v.b};
    case BlockParameter::Kind::Rotation: {
        const double r = p.defaultDistance();
        return p.base + WorldPoint{std::cos(v.a * kDeg), std::sin(v.a * kDeg)} * r;
    }
    case BlockParameter::Kind::Flip: return (p.base + p.end) * 0.5;
    case BlockParameter::Kind::Visibility: return p.base;
    }
    return p.base;
}

DynValue dynValueFromPoint(const BlockParameter& p, const WorldPoint& q, const DynValue& current)
{
    DynValue v = current;
    switch (p.kind) {
    case BlockParameter::Kind::Point:
        v.a = q.x;
        v.b = q.y;
        break;
    case BlockParameter::Kind::Linear: {
        const WorldPoint d = unit(p.end - p.base);
        v.a = p.constrain(std::max(0.0, (q.x - p.base.x) * d.x + (q.y - p.base.y) * d.y));
        break;
    }
    case BlockParameter::Kind::Polar:
        v.a = p.constrain(std::hypot(q.x - p.base.x, q.y - p.base.y));
        v.b = angleDeg(q - p.base);
        break;
    case BlockParameter::Kind::XY:
        v.a = q.x - p.base.x;
        v.b = q.y - p.base.y;
        break;
    case BlockParameter::Kind::Rotation:
        v.a = p.constrain(angleDeg(q - p.base));
        break;
    case BlockParameter::Kind::Flip:
    case BlockParameter::Kind::Visibility:
        break;
    }
    return v;
}

const BlockParameter* BlockDefinition::parameter(const QString& name) const
{
    for (const BlockParameter& p : parameters)
        if (p.name.compare(name, Qt::CaseInsensitive) == 0)
            return &p;
    return nullptr;
}

// ---------------------------------------------------------------- inserção

DynValue BlockReference::value(const BlockParameter& p) const
{
    const auto it = dyn.find(p.name.toUpper());
    return it != dyn.end() ? it->second : defaultDynValue(p);
}

void BlockReference::setValue(const BlockParameter& p, const DynValue& v)
{
    if (v == defaultDynValue(p))
        dyn.erase(p.name.toUpper());
    else
        dyn[p.name.toUpper()] = v;
}

bool BlockReference::isCustomized() const
{
    if (!block || !block->isDynamic())
        return false;
    for (const BlockParameter& p : block->parameters)
        if (!(value(p) == defaultDynValue(p)))
            return true;
    return false;
}

const std::vector<EntityPtr>& BlockReference::content() const
{
    static const std::vector<EntityPtr> empty;
    if (!block)
        return empty;
    if (!block->isDynamic())
        return block->entities;
    if (!m_content || m_contentDef != block.get() || m_contentValues != dyn) {
        m_content = std::make_shared<const std::vector<EntityPtr>>(evaluateDynamicBlock(*block, dyn));
        m_contentDef = block.get();
        m_contentValues = dyn;
    }
    return *m_content;
}

std::vector<EntityPtr> evaluateDynamicBlock(const BlockDefinition& def, const DynValues& values)
{
    auto valueOf = [&](const BlockParameter& p) {
        const auto it = values.find(p.name.toUpper());
        return it != values.end() ? it->second : defaultDynValue(p);
    };

    // Visibilidade: objetos escondidos no estado atual.
    std::set<int> hidden;
    for (const BlockParameter& p : def.parameters) {
        if (p.kind != BlockParameter::Kind::Visibility || p.states.isEmpty())
            continue;
        int state = int(p.states.indexOf(valueOf(p).state));
        if (state < 0)
            state = 0;
        if (state < int(p.hidden.size()))
            hidden.insert(p.hidden[size_t(state)].begin(), p.hidden[size_t(state)].end());
    }

    std::vector<std::shared_ptr<Entity>> work;
    work.reserve(def.entities.size());
    for (const EntityPtr& e : def.entities)
        work.push_back(e->clone());
    std::vector<std::shared_ptr<Entity>> extra; // cópias das matrizes

    for (const BlockAction& action : def.actions) {
        const BlockParameter* p = def.parameter(action.parameter);
        if (!p)
            continue;
        const DynValue v = valueOf(*p);
        const DynValue v0 = defaultDynValue(*p);
        if (v == v0)
            continue;
        // Deslocamento da alça do parâmetro.
        const WorldPoint delta = dynGripPoint(*p, v) - dynGripPoint(*p, v0);
        auto each = [&](const std::function<void(std::shared_ptr<Entity>&)>& fn) {
            for (int i : action.entities)
                if (i >= 0 && i < int(work.size()))
                    fn(work[size_t(i)]);
        };
        switch (action.kind) {
        case BlockAction::Kind::Move:
            each([&](std::shared_ptr<Entity>& e) { e->move(delta.x, delta.y); });
            break;
        case BlockAction::Kind::Stretch: {
            const Box frame = Box::fromCorners(action.frameA, action.frameB);
            each([&](std::shared_ptr<Entity>& e) {
                if (auto s = modify::stretch(*e, frame, delta.x, delta.y))
                    e = s;
            });
            break;
        }
        case BlockAction::Kind::Scale: {
            const double d0 = v0.a;
            if (std::abs(d0) < 1e-12)
                break;
            const double f = v.a / d0;
            if (f > 1e-9)
                each([&](std::shared_ptr<Entity>& e) { e->scale(p->base, f); });
            break;
        }
        case BlockAction::Kind::Rotate: {
            const double ang = (v.a - v0.a) * kDeg;
            each([&](std::shared_ptr<Entity>& e) { e->rotate(p->base, ang); });
            break;
        }
        case BlockAction::Kind::Flip:
            if (v.a != 0.0)
                each([&](std::shared_ptr<Entity>& e) { e->mirror(p->base, p->end); });
            break;
        case BlockAction::Kind::Array: {
            // Repete os objetos ao longo do parâmetro (Linear: uma direção; XY: colunas e linhas).
            WorldPoint colDir{1.0, 0.0}, rowDir{0.0, 1.0};
            int cols = 1, rows = 1;
            if (p->kind == BlockParameter::Kind::XY) {
                cols = action.columnSpacing > 0 ? int(std::floor(std::abs(v.a) / action.columnSpacing + 1e-9)) : 1;
                rows = action.rowSpacing > 0 ? int(std::floor(std::abs(v.b) / action.rowSpacing + 1e-9)) : 1;
                if (v.a < 0)
                    colDir.x = -1.0;
                if (v.b < 0)
                    rowDir.y = -1.0;
            } else {
                colDir = unit(dynGripPoint(*p, v) - p->base);
                cols = action.columnSpacing > 0 ? int(std::floor(v.a / action.columnSpacing + 1e-9)) : 1;
            }
            cols = std::clamp(cols, 1, 500);
            rows = std::clamp(rows, 1, 500);
            for (int r = 0; r < rows; ++r)
                for (int c = 0; c < cols; ++c) {
                    if (r == 0 && c == 0)
                        continue;
                    const WorldPoint off = colDir * (c * action.columnSpacing) + rowDir * (r * action.rowSpacing);
                    for (int i : action.entities)
                        if (i >= 0 && i < int(work.size()) && !hidden.count(i)) {
                            auto copy = work[size_t(i)]->clone();
                            copy->move(off.x, off.y);
                            extra.push_back(copy);
                        }
                }
            break;
        }
        }
    }

    std::vector<EntityPtr> out;
    out.reserve(work.size() + extra.size());
    for (int i = 0; i < int(work.size()); ++i)
        if (!hidden.count(i))
            out.push_back(work[size_t(i)]);
    for (auto& e : extra)
        out.push_back(e);
    return out;
}

// ---------------------------------------------------------------- objetos do Editor de blocos

namespace {

// Tamanho de um marcador em unidades do desenho para ficar com ~px pixels.
double px(double pixels, double pixelsPerMeter)
{
    return pixels / std::max(pixelsPerMeter, 1e-9);
}

void square(std::vector<Segment>& out, const WorldPoint& c, double h)
{
    const WorldPoint a{c.x - h, c.y - h}, b{c.x + h, c.y - h}, d{c.x + h, c.y + h}, e{c.x - h, c.y + h};
    out.push_back({a, b});
    out.push_back({b, d});
    out.push_back({d, e});
    out.push_back({e, a});
}

void arrowHead(std::vector<Segment>& out, const WorldPoint& tip, const WorldPoint& dir, double size)
{
    const WorldPoint u = unit(dir);
    const WorldPoint n{-u.y, u.x};
    out.push_back({tip, tip - u * size + n * (size * 0.45)});
    out.push_back({tip, tip - u * size - n * (size * 0.45)});
}

} // namespace

void BlockParameterEntity::segments(std::vector<Segment>& out, double ppm) const
{
    const double g = px(5, ppm);
    const BlockParameter& p = param;
    switch (p.kind) {
    case BlockParameter::Kind::Point:
        square(out, p.base, g);
        out.push_back({p.base - WorldPoint{g * 2, 0}, p.base + WorldPoint{g * 2, 0}});
        out.push_back({p.base - WorldPoint{0, g * 2}, p.base + WorldPoint{0, g * 2}});
        break;
    case BlockParameter::Kind::Linear:
    case BlockParameter::Kind::Polar: {
        out.push_back({p.base, p.end});
        const WorldPoint u = unit(p.end - p.base), n{-u.y, u.x};
        out.push_back({p.base - n * (g * 1.5), p.base + n * (g * 1.5)});
        out.push_back({p.end - n * (g * 1.5), p.end + n * (g * 1.5)});
        arrowHead(out, p.end + u * (g * 2.5), u, g * 2.5);
        arrowHead(out, p.base - u * (g * 2.5), u * -1.0, g * 2.5);
        break;
    }
    case BlockParameter::Kind::XY: {
        const WorldPoint a = p.base, c = p.end, b{c.x, a.y}, d{a.x, c.y};
        out.push_back({a, b});
        out.push_back({b, c});
        out.push_back({c, d});
        out.push_back({d, a});
        square(out, c, g);
        break;
    }
    case BlockParameter::Kind::Rotation: {
        const double r = p.defaultDistance();
        out.push_back({p.base, p.end});
        const int n = 48;
        for (int i = 0; i < n; ++i) {
            const double a0 = 2 * kPi * i / n, a1 = 2 * kPi * (i + 1) / n;
            if (i % 2 == 0)
                out.push_back({p.base + WorldPoint{std::cos(a0), std::sin(a0)} * r,
                               p.base + WorldPoint{std::cos(a1), std::sin(a1)} * r});
        }
        square(out, p.base, g);
        break;
    }
    case BlockParameter::Kind::Flip: {
        out.push_back({p.base, p.end});
        const WorldPoint m = (p.base + p.end) * 0.5;
        const WorldPoint u = unit(p.end - p.base), n{-u.y, u.x};
        arrowHead(out, m + n * (g * 4), n, g * 2.5);
        arrowHead(out, m - n * (g * 4), n * -1.0, g * 2.5);
        out.push_back({m - n * (g * 4), m + n * (g * 4)});
        break;
    }
    case BlockParameter::Kind::Visibility: {
        // Olho estilizado.
        const int n = 24;
        for (int i = 0; i < n; ++i) {
            const double a0 = kPi * i / n, a1 = kPi * (i + 1) / n;
            out.push_back({p.base + WorldPoint{std::cos(a0) * g * 3, std::sin(a0) * g * 1.6},
                           p.base + WorldPoint{std::cos(a1) * g * 3, std::sin(a1) * g * 1.6}});
            out.push_back({p.base + WorldPoint{std::cos(a0) * g * 3, -std::sin(a0) * g * 1.6},
                           p.base + WorldPoint{std::cos(a1) * g * 3, -std::sin(a1) * g * 1.6}});
        }
        square(out, p.base, g * 0.7);
        break;
    }
    }
}

void BlockParameterEntity::snapPoints(std::vector<SnapPoint>& out) const
{
    out.push_back({SnapType::Node, param.base});
    if (param.kind != BlockParameter::Kind::Point && param.kind != BlockParameter::Kind::Visibility)
        out.push_back({SnapType::Node, param.end});
}

void BlockParameterEntity::move(double dx, double dy)
{
    param.base = param.base + WorldPoint{dx, dy};
    param.end = param.end + WorldPoint{dx, dy};
}

void BlockParameterEntity::rotate(const WorldPoint& c, double angle)
{
    param.base = rotatePoint(param.base, c, angle);
    param.end = rotatePoint(param.end, c, angle);
}

void BlockParameterEntity::mirror(const WorldPoint& a, const WorldPoint& b)
{
    param.base = reflectPoint(param.base, a, b);
    param.end = reflectPoint(param.end, a, b);
}

void BlockParameterEntity::scale(const WorldPoint& c, double f)
{
    param.base = scalePoint(param.base, c, f);
    param.end = scalePoint(param.end, c, f);
    textHeight *= f;
}

void BlockParameterEntity::texts(std::vector<TextPlacement>& out) const
{
    WorldPoint at = param.base;
    QString text = param.displayName();
    switch (param.kind) {
    case BlockParameter::Kind::Linear:
    case BlockParameter::Kind::Polar:
    case BlockParameter::Kind::Flip:
        at = (param.base + param.end) * 0.5;
        break;
    case BlockParameter::Kind::XY:
        at = param.end;
        break;
    case BlockParameter::Kind::Visibility:
        if (!param.states.isEmpty())
            text += QStringLiteral(" (%1)").arg(param.states.size());
        break;
    default:
        break;
    }
    out.push_back(TextEntity::placement(at + WorldPoint{textHeight * 0.4, textHeight * 0.4}, textHeight, 0.0, text));
}

void BlockActionEntity::segments(std::vector<Segment>& out, double ppm) const
{
    // Ícone: raio dentro de um quadrado.
    const double g = px(8, ppm);
    const WorldPoint c = action.position;
    square(out, c, g);
    out.push_back({c + WorldPoint{g * 0.3, g * 0.8}, c + WorldPoint{-g * 0.35, -g * 0.05}});
    out.push_back({c + WorldPoint{-g * 0.35, -g * 0.05}, c + WorldPoint{g * 0.3, g * 0.05}});
    out.push_back({c + WorldPoint{g * 0.3, g * 0.05}, c + WorldPoint{-g * 0.3, -g * 0.8}});
}

void BlockActionEntity::move(double dx, double dy)
{
    action.position = action.position + WorldPoint{dx, dy};
}

void BlockActionEntity::rotate(const WorldPoint& c, double angle)
{
    action.position = rotatePoint(action.position, c, angle);
}

void BlockActionEntity::mirror(const WorldPoint& a, const WorldPoint& b)
{
    action.position = reflectPoint(action.position, a, b);
}

void BlockActionEntity::scale(const WorldPoint& c, double f)
{
    action.position = scalePoint(action.position, c, f);
    textHeight *= f;
}

void BlockActionEntity::texts(std::vector<TextPlacement>& out) const
{
    out.push_back(TextEntity::placement(action.position + WorldPoint{textHeight * 1.2, -textHeight * 0.4}, textHeight,
                                        0.0, action.name));
}

// ---------------------------------------------------------------- JSON (DXF)

namespace {

QJsonArray pointJson(const WorldPoint& p) { return QJsonArray{p.x, p.y}; }
WorldPoint jsonPoint(const QJsonValue& v)
{
    const QJsonArray a = v.toArray();
    return {a.size() > 0 ? a[0].toDouble() : 0.0, a.size() > 1 ? a[1].toDouble() : 0.0};
}
QJsonArray intsJson(const std::vector<int>& v)
{
    QJsonArray a;
    for (int i : v)
        a.append(i);
    return a;
}
std::vector<int> jsonInts(const QJsonValue& v)
{
    std::vector<int> out;
    for (const QJsonValue& x : v.toArray())
        out.push_back(x.toInt());
    return out;
}

} // namespace

QString dynamicBlockToJson(const BlockDefinition& def)
{
    QJsonArray params;
    for (const BlockParameter& p : def.parameters) {
        QJsonObject o;
        o[QStringLiteral("k")] = int(p.kind);
        o[QStringLiteral("n")] = p.name;
        if (!p.label.isEmpty())
            o[QStringLiteral("l")] = p.label;
        o[QStringLiteral("b")] = pointJson(p.base);
        o[QStringLiteral("e")] = pointJson(p.end);
        if (p.minValue != 0.0)
            o[QStringLiteral("min")] = p.minValue;
        if (p.maxValue != 0.0)
            o[QStringLiteral("max")] = p.maxValue;
        if (p.increment != 0.0)
            o[QStringLiteral("inc")] = p.increment;
        if (!p.list.empty()) {
            QJsonArray list;
            for (double v : p.list)
                list.append(v);
            o[QStringLiteral("list")] = list;
        }
        if (!p.states.isEmpty()) {
            o[QStringLiteral("st")] = QJsonArray::fromStringList(p.states);
            QJsonArray hidden;
            for (const auto& h : p.hidden)
                hidden.append(intsJson(h));
            o[QStringLiteral("hid")] = hidden;
        }
        params.append(o);
    }
    QJsonArray actions;
    for (const BlockAction& a : def.actions) {
        QJsonObject o;
        o[QStringLiteral("k")] = int(a.kind);
        o[QStringLiteral("n")] = a.name;
        o[QStringLiteral("p")] = a.parameter;
        o[QStringLiteral("ent")] = intsJson(a.entities);
        if (a.kind == BlockAction::Kind::Stretch) {
            o[QStringLiteral("fa")] = pointJson(a.frameA);
            o[QStringLiteral("fb")] = pointJson(a.frameB);
        }
        o[QStringLiteral("pos")] = pointJson(a.position);
        if (a.kind == BlockAction::Kind::Array) {
            o[QStringLiteral("cs")] = a.columnSpacing;
            o[QStringLiteral("rs")] = a.rowSpacing;
        }
        actions.append(o);
    }
    QJsonObject root;
    root[QStringLiteral("v")] = 1;
    root[QStringLiteral("params")] = params;
    root[QStringLiteral("actions")] = actions;
    return QString::fromUtf8(QJsonDocument(root).toJson(QJsonDocument::Compact));
}

bool dynamicBlockFromJson(BlockDefinition& def, const QString& json)
{
    const QJsonDocument doc = QJsonDocument::fromJson(json.toUtf8());
    if (!doc.isObject())
        return false;
    const QJsonObject root = doc.object();
    const int count = int(def.entities.size());
    auto valid = [count](std::vector<int> v) {
        v.erase(std::remove_if(v.begin(), v.end(), [count](int i) { return i < 0 || i >= count; }), v.end());
        return v;
    };
    def.parameters.clear();
    def.actions.clear();
    for (const QJsonValue& pv : root[QStringLiteral("params")].toArray()) {
        const QJsonObject o = pv.toObject();
        BlockParameter p;
        p.kind = BlockParameter::Kind(std::clamp(o[QStringLiteral("k")].toInt(), 0, int(BlockParameter::Kind::Visibility)));
        p.name = o[QStringLiteral("n")].toString();
        if (p.name.isEmpty())
            continue;
        p.label = o[QStringLiteral("l")].toString();
        p.base = jsonPoint(o[QStringLiteral("b")]);
        p.end = jsonPoint(o[QStringLiteral("e")]);
        p.minValue = o[QStringLiteral("min")].toDouble();
        p.maxValue = o[QStringLiteral("max")].toDouble();
        p.increment = o[QStringLiteral("inc")].toDouble();
        for (const QJsonValue& v : o[QStringLiteral("list")].toArray())
            p.list.push_back(v.toDouble());
        for (const QJsonValue& v : o[QStringLiteral("st")].toArray())
            p.states << v.toString();
        for (const QJsonValue& v : o[QStringLiteral("hid")].toArray())
            p.hidden.push_back(valid(jsonInts(v)));
        if (p.kind == BlockParameter::Kind::Visibility) {
            if (p.states.isEmpty())
                p.states << QStringLiteral("VisibilityState0");
            p.hidden.resize(size_t(p.states.size()));
        }
        def.parameters.push_back(p);
    }
    for (const QJsonValue& av : root[QStringLiteral("actions")].toArray()) {
        const QJsonObject o = av.toObject();
        BlockAction a;
        a.kind = BlockAction::Kind(std::clamp(o[QStringLiteral("k")].toInt(), 0, int(BlockAction::Kind::Array)));
        a.name = o[QStringLiteral("n")].toString();
        a.parameter = o[QStringLiteral("p")].toString();
        a.entities = valid(jsonInts(o[QStringLiteral("ent")]));
        a.frameA = jsonPoint(o[QStringLiteral("fa")]);
        a.frameB = jsonPoint(o[QStringLiteral("fb")]);
        a.position = jsonPoint(o[QStringLiteral("pos")]);
        a.columnSpacing = o[QStringLiteral("cs")].toDouble(1.0);
        a.rowSpacing = o[QStringLiteral("rs")].toDouble(1.0);
        if (def.parameter(a.parameter))
            def.actions.push_back(a);
    }
    return true;
}

QString dynValuesToJson(const QString& blockName, const DynValues& values)
{
    QJsonObject vals;
    for (const auto& [key, v] : values) {
        QJsonObject o;
        o[QStringLiteral("a")] = v.a;
        if (v.b != 0.0)
            o[QStringLiteral("b")] = v.b;
        if (!v.state.isEmpty())
            o[QStringLiteral("s")] = v.state;
        vals[key] = o;
    }
    QJsonObject root;
    root[QStringLiteral("block")] = blockName;
    root[QStringLiteral("values")] = vals;
    return QString::fromUtf8(QJsonDocument(root).toJson(QJsonDocument::Compact));
}

bool dynValuesFromJson(const QString& json, QString& blockName, DynValues& values)
{
    const QJsonDocument doc = QJsonDocument::fromJson(json.toUtf8());
    if (!doc.isObject())
        return false;
    const QJsonObject root = doc.object();
    blockName = root[QStringLiteral("block")].toString();
    values.clear();
    const QJsonObject vals = root[QStringLiteral("values")].toObject();
    for (auto it = vals.begin(); it != vals.end(); ++it) {
        const QJsonObject o = it.value().toObject();
        DynValue v;
        v.a = o[QStringLiteral("a")].toDouble();
        v.b = o[QStringLiteral("b")].toDouble();
        v.state = o[QStringLiteral("s")].toString();
        values[it.key().toUpper()] = v;
    }
    return !blockName.isEmpty();
}
