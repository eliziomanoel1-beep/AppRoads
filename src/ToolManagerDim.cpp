// Cotas, como no CAD: DIMLINEAR, DIMALIGNED, DIMANGULAR, DIMRADIUS, DIMDIAMETER,
// DIMORDINATE, DIMCONTINUE, DIMBASELINE e DIM (escolhe pelo objeto clicado).
#include "ToolManager.h"

#include "Dimension.h"
#include "Document.h"

#include <QLocale>

#include <cmath>

namespace {

bool number(const QString& text, double& value)
{
    bool ok = false;
    value = QLocale::c().toDouble(QString(text.trimmed()).replace(QLatin1Char(','), QLatin1Char('.')), &ok);
    return ok;
}

bool isOption(const QString& upper, std::initializer_list<const char*> words)
{
    for (const char* w : words)
        if (upper == QString::fromUtf8(w))
            return true;
    return false;
}

WorldPoint unitOf(const WorldPoint& v)
{
    const double l = std::hypot(v.x, v.y);
    return l > 1e-15 ? WorldPoint{v.x / l, v.y / l} : WorldPoint{1.0, 0.0};
}
WorldPoint dirOf(double a) { return {std::cos(a), std::sin(a)}; }
double angleOf(const WorldPoint& v) { return std::atan2(v.y, v.x); }
double dot(const WorldPoint& a, const WorldPoint& b) { return a.x * b.x + a.y * b.y; }

// Passos comuns (sub-perguntas das opções).
constexpr int kTextStep = 100;      // Texto: digitar o texto
constexpr int kTextAngleStep = 101; // Ângulo do texto
constexpr int kRotationStep = 102;  // Girada: ângulo da linha de cota
constexpr int kQuadrantStep = 103;  // Quadrante (angular)
constexpr int kSelectStep = 110;    // linear: escolher o objeto
constexpr int kVertexStep = 120;    // angular: vértice
constexpr int kBaseStep = 130;      // contínua/base: escolher a cota
constexpr int kPartialStep = 140;   // DIMARC Parcial: 1º e 2º ponto

} // namespace

ToolManager::DimCmd ToolManager::dimCmdFromName(const QString& upper)
{
    static const std::map<QString, DimCmd> names = {
        {QStringLiteral("DIMLINEAR"), DimCmd::Linear}, {QStringLiteral("DLI"), DimCmd::Linear}, {QStringLiteral("COTALINEAR"), DimCmd::Linear},
        {QStringLiteral("DIMALIGNED"), DimCmd::Aligned}, {QStringLiteral("DAL"), DimCmd::Aligned}, {QStringLiteral("COTAALINHADA"), DimCmd::Aligned},
        {QStringLiteral("DIMANGULAR"), DimCmd::Angular}, {QStringLiteral("DAN"), DimCmd::Angular}, {QStringLiteral("COTAANGULAR"), DimCmd::Angular},
        {QStringLiteral("DIMRADIUS"), DimCmd::Radius}, {QStringLiteral("DRA"), DimCmd::Radius}, {QStringLiteral("COTARAIO"), DimCmd::Radius},
        {QStringLiteral("DIMDIAMETER"), DimCmd::Diameter}, {QStringLiteral("DDI"), DimCmd::Diameter}, {QStringLiteral("COTADIAMETRO"), DimCmd::Diameter},
        {QStringLiteral("DIMORDINATE"), DimCmd::Ordinate}, {QStringLiteral("DOR"), DimCmd::Ordinate}, {QStringLiteral("COTAORDENADA"), DimCmd::Ordinate},
        {QStringLiteral("DIMCONTINUE"), DimCmd::Continue}, {QStringLiteral("DCO"), DimCmd::Continue}, {QStringLiteral("COTACONTINUA"), DimCmd::Continue},
        {QStringLiteral("DIMBASELINE"), DimCmd::Baseline}, {QStringLiteral("DBA"), DimCmd::Baseline}, {QStringLiteral("COTABASE"), DimCmd::Baseline},
        {QStringLiteral("DIMARC"), DimCmd::Arc}, {QStringLiteral("DAR"), DimCmd::Arc}, {QStringLiteral("COTAARCO"), DimCmd::Arc},
        {QStringLiteral("DIMJOGGED"), DimCmd::Jogged}, {QStringLiteral("DJO"), DimCmd::Jogged}, {QStringLiteral("JOG"), DimCmd::Jogged},
        {QStringLiteral("COTAQUEBRADA"), DimCmd::Jogged},
        {QStringLiteral("DIM"), DimCmd::Smart}, {QStringLiteral("COTA"), DimCmd::Smart},
    };
    const auto it = names.find(upper);
    return it == names.end() ? DimCmd::Smart : it->second;
}

bool ToolManager::dimPickStep() const
{
    if (m_tool != Tool::Dim)
        return false;
    switch (m_dimCmd) {
    case DimCmd::Linear:
    case DimCmd::Aligned: return m_step == kSelectStep;
    case DimCmd::Angular: return m_step == 0 || (m_step == 1 && m_dimAngularLines);
    case DimCmd::Radius:
    case DimCmd::Diameter:
    case DimCmd::Arc:
    case DimCmd::Jogged: return m_step == 0;
    case DimCmd::Continue:
    case DimCmd::Baseline: return m_step == kBaseStep;
    default: return false;
    }
}

bool ToolManager::dimLocationStep() const
{
    switch (m_dimCmd) {
    case DimCmd::Ordinate:
    case DimCmd::Radius:
    case DimCmd::Diameter:
    case DimCmd::Arc: return m_step == 1;
    default: return m_step == 2;
    }
}

bool ToolManager::dimValueStep() const
{
    return m_tool == Tool::Dim && (m_step == kTextAngleStep || m_step == kRotationStep);
}

void ToolManager::dimBegin()
{
    m_dimText.clear();
    m_dimHasTextAngle = false;
    m_dimFixed = 0;
    m_dimOrdMode = 0;
    m_dimQuadrant.reset();
    m_dimAngularLines = false;
    m_dimCreated.clear();
    m_dimProto = std::make_shared<DimensionEntity>(DimensionEntity::Kind::Linear);
    m_doc->applyCurrentDimStyle(*m_dimProto);
    if (m_dimCmd == DimCmd::Continue || m_dimCmd == DimCmd::Baseline) {
        const EntityPtr base = m_doc->entity(m_dimLastId);
        const bool ok = base && base->type() == EntityType::Dimension
                        && static_cast<const DimensionEntity&>(*base).kind != DimensionEntity::Kind::Radius
                        && static_cast<const DimensionEntity&>(*base).kind != DimensionEntity::Kind::Diameter;
        m_step = ok ? 1 : kBaseStep;
        if (ok)
            m_dimBaseId = m_dimLastId;
    }
}

QString ToolManager::dimMeasuredText(const DimensionEntity& d) const
{
    DimensionEntity copy = d;
    copy.text.clear();
    return copy.displayText();
}

bool ToolManager::dimPrompt(QString& text) const
{
    if (m_tool != Tool::Dim)
        return false;
    if (m_step == kTextStep) {
        const auto d = dimAt(m_cursor);
        text = tr("Enter dimension text <%1>:").arg(d ? dimMeasuredText(*d) : QString());
        return true;
    }
    if (m_step == kTextAngleStep) {
        text = tr("Specify angle of dimension text:");
        return true;
    }
    if (m_step == kRotationStep) {
        text = tr("Specify angle of dimension line <0>:");
        return true;
    }
    if (m_step == kQuadrantStep) {
        text = tr("Specify quadrant:");
        return true;
    }
    const bool ordinateBase = [&] {
        const EntityPtr b = m_doc->entity(m_dimBaseId);
        return b && b->type() == EntityType::Dimension
               && static_cast<const DimensionEntity&>(*b).kind == DimensionEntity::Kind::Ordinate;
    }();
    switch (m_dimCmd) {
    case DimCmd::Linear:
    case DimCmd::Aligned:
        text = m_step == 0          ? tr("Specify first extension line origin or <select object>:")
               : m_step == kSelectStep ? tr("Select object to dimension:")
               : m_step == 1        ? tr("Specify second extension line origin:")
               : m_dimCmd == DimCmd::Linear ? tr("Specify dimension line location or [Mtext/Text/Angle/Horizontal/Vertical/Rotated]:")
                                    : tr("Specify dimension line location or [Mtext/Text/Angle]:");
        return true;
    case DimCmd::Angular:
        text = m_step == 0             ? tr("Select arc, circle, line, or <specify vertex>:")
               : m_step == kVertexStep ? tr("Specify angle vertex:")
               : m_step == kVertexStep + 1 ? tr("Specify first angle endpoint:")
               : m_step == 1           ? (m_dimAngularLines ? tr("Select second line:") : tr("Specify second angle endpoint:"))
                                       : tr("Specify dimension arc line location or [Mtext/Text/Angle/Quadrant]:");
        return true;
    case DimCmd::Radius:
    case DimCmd::Diameter:
        text = m_step == 0 ? (m_dimCmd == DimCmd::Radius ? tr("Select arc or circle:") : tr("Select arc or circle:"))
                           : tr("Specify dimension line location or [Mtext/Text/Angle]:");
        return true;
    case DimCmd::Arc:
        text = m_step == 0 ? tr("Select arc or polyline arc segment:")
               : m_step == kPartialStep ? tr("Specify first point for arc length dimension:")
               : m_step == kPartialStep + 1 ? tr("Specify second point for arc length dimension:")
                                            : tr("Specify arc length dimension location, or [Mtext/Text/Angle/Partial]:");
        return true;
    case DimCmd::Jogged:
        text = m_step == 0   ? tr("Select arc or circle:")
               : m_step == 1 ? tr("Specify center location override:")
               : m_step == 2 ? tr("Specify dimension line location or [Mtext/Text/Angle]:")
                             : tr("Specify jog location:");
        return true;
    case DimCmd::Ordinate:
        text = m_step == 0 ? tr("Specify feature location:")
                           : tr("Specify leader endpoint or [Xdatum/Ydatum/Mtext/Text/Angle]:");
        return true;
    case DimCmd::Continue:
    case DimCmd::Baseline:
        if (m_step == kBaseStep)
            text = m_dimCmd == DimCmd::Continue ? tr("Select continued dimension:") : tr("Select base dimension:");
        else
            text = ordinateBase ? tr("Specify feature location or [Select/Undo] <Select>:")
                                : tr("Specify second extension line origin or [Select/Undo] <Select>:");
        return true;
    case DimCmd::Smart:
        text = m_step == 0 ? tr("Select objects or specify first extension line origin or [Angular/Baseline/Continue/Ordinate/Undo]:")
               : m_step == 1 ? tr("Specify second extension line origin:")
               : m_dimProto->kind == DimensionEntity::Kind::Diameter
                   ? tr("Specify diameter dimension location or [Radius/Mtext/Text/Angle]:")
               : m_dimProto->kind == DimensionEntity::Kind::Radius
                   ? tr("Specify radius dimension location or [Diameter/Mtext/Text/Angle]:")
                   : tr("Specify dimension line location or [Mtext/Text/Angle]:");
        return true;
    }
    return false;
}

// A cota como fica com o cursor em p (passo de posição).
std::shared_ptr<DimensionEntity> ToolManager::dimAt(const WorldPoint& p) const
{
    if (!m_dimProto)
        return nullptr;
    auto d = std::static_pointer_cast<DimensionEntity>(m_dimProto->clone());
    d->text = m_dimText;
    d->hasTextAngle = m_dimHasTextAngle;
    d->textAngle = m_dimTextAngle;
    using K = DimensionEntity::Kind;
    switch (d->kind) {
    case K::Linear: {
        d->linePoint = p;
        if (m_dimFixed == 1)
            d->rotation = 0.0;
        else if (m_dimFixed == 2)
            d->rotation = kPi / 2;
        else if (m_dimFixed == 3)
            d->rotation = m_dimRotation;
        else {
            // Automático, como no CAD: o lado onde está o cursor escolhe horizontal ou vertical.
            const double minX = std::min(d->p1.x, d->p2.x), maxX = std::max(d->p1.x, d->p2.x);
            const double minY = std::min(d->p1.y, d->p2.y), maxY = std::max(d->p1.y, d->p2.y);
            const double ox = std::max({minX - p.x, p.x - maxX, 0.0});
            const double oy = std::max({minY - p.y, p.y - maxY, 0.0});
            d->rotation = oy >= ox ? 0.0 : kPi / 2;
        }
        break;
    }
    case K::Aligned: d->linePoint = p; break;
    case K::Angular:
    case K::Angular3Point:
        d->linePoint = p;
        if (m_dimQuadrant) {
            // Quadrante escolhido: o setor é o do ponto do quadrante; o raio vem do cursor.
            auto probe = std::static_pointer_cast<DimensionEntity>(d->clone());
            probe->linePoint = *m_dimQuadrant;
            WorldPoint v;
            double s = 0, sw = 0;
            if (probe->angularGeometry(v, s, sw))
                d->linePoint = v + dirOf(s + sw / 2) * std::max(distance(v, p), 1e-9);
        }
        break;
    case K::Radius:
    case K::Diameter: {
        const double r = distance(d->p1, d->p2);
        d->textPos = p;
        d->textMoved = true;
        if (distance(p, d->p1) > 1e-12)
            d->p2 = d->p1 + unitOf(p - d->p1) * r;
        break;
    }
    case K::Ordinate: {
        d->p2 = p;
        const WorldPoint v = p - d->p1;
        d->xOrdinate = m_dimOrdMode == 1 || (m_dimOrdMode == 0 && std::abs(v.y) >= std::abs(v.x));
        break;
    }
    case K::ArcLength: d->linePoint = p; break;
    case K::Jogged: {
        const double r = distance(d->p1, d->p2);
        auto jogFrom = [&](const WorldPoint& q) { // a quebra fica no meio, entre as duas linhas
            const WorldPoint u = unitOf(d->p2 - d->p1);
            const WorldPoint n{-u.y, u.x};
            const double off = dot(d->p3 - d->p1, n);
            d->p4 = d->p1 + n * (off / 2.0) + u * dot(q - d->p1, u);
        };
        if (m_step == 3) {
            jogFrom(p);
            break;
        }
        d->textPos = p;
        d->textMoved = true;
        if (distance(p, d->p1) > 1e-12)
            d->p2 = d->p1 + unitOf(p - d->p1) * r;
        jogFrom(midpoint(d->p3, d->p2));
        break;
    }
    }
    return d;
}

void ToolManager::dimCommit(const std::shared_ptr<DimensionEntity>& d)
{
    const auto ids = m_doc->addNewEntities({d}, tr("Dimension"));
    if (!ids.empty()) {
        m_dimLastId = ids.front();
        m_dimBaseId = ids.front();
        m_dimCreated.push_back(ids.front());
    }
    emit message(tr("Dimension text = %1").arg(dimMeasuredText(*d)));
    m_dimText.clear();
    m_dimHasTextAngle = false;
}

// Cota de continuação/base a partir da cota base e do ponto novo.
std::shared_ptr<DimensionEntity> ToolManager::dimChained(const WorldPoint& p) const
{
    const EntityPtr be = m_doc->entity(m_dimBaseId);
    if (!be || be->type() != EntityType::Dimension)
        return nullptr;
    const auto& b = static_cast<const DimensionEntity&>(*be);
    auto d = std::make_shared<DimensionEntity>(b.kind);
    d->props = b.props;
    d->style = b.style;
    d->fontFamily = b.fontFamily;
    const double S = b.style.overallScale > 0 ? b.style.overallScale : 1.0;
    const double spacing = b.style.baselineSpacing * S;
    const bool baseline = m_dimCmd == DimCmd::Baseline;
    using K = DimensionEntity::Kind;
    switch (b.kind) {
    case K::Linear:
    case K::Aligned: {
        const WorldPoint dir = b.kind == K::Aligned ? unitOf(b.p2 - b.p1) : dirOf(b.rotation);
        d->kind = K::Linear;
        d->rotation = angleOf(dir);
        d->p1 = baseline ? b.p1 : b.p2;
        d->p2 = p;
        d->linePoint = b.linePoint;
        if (baseline) {
            const WorldPoint n{-dir.y, dir.x};
            const double side = (b.linePoint - b.p1).x * n.x + (b.linePoint - b.p1).y * n.y < 0 ? -1.0 : 1.0;
            d->linePoint = b.linePoint + n * (side * spacing);
        }
        break;
    }
    case K::Angular:
    case K::Angular3Point: {
        WorldPoint v;
        double s = 0, sw = 0;
        if (!b.angularGeometry(v, s, sw))
            return nullptr;
        const double r = distance(v, b.linePoint);
        d->kind = K::Angular3Point;
        d->p3 = v;
        const double from = baseline ? s : s + sw;
        d->p1 = v + dirOf(from) * r;
        d->p2 = p;
        const double to = angleOf(p - v);
        const double sweep = normalizeAngle(to - from);
        d->linePoint = v + dirOf(from + sweep / 2) * (baseline ? r + spacing : r);
        break;
    }
    case K::Ordinate:
        d->xOrdinate = b.xOrdinate;
        d->p1 = p;
        d->p2 = b.xOrdinate ? WorldPoint{p.x, b.p2.y} : WorldPoint{b.p2.x, p.y};
        break;
    default:
        return nullptr;
    }
    return d;
}

// Dados do objeto clicado: reta (a, b) ou curva (centro, raio, pontas).
bool ToolManager::dimObjectGeometry(quint64 id, const WorldPoint& pick, int& kind, WorldPoint& a, WorldPoint& b,
                                    WorldPoint& c, double& r) const
{
    const EntityPtr e = m_doc->entity(id);
    if (!e)
        return false;
    switch (e->type()) {
    case EntityType::Line: {
        const auto& l = static_cast<const LineEntity&>(*e);
        kind = 0;
        a = l.start;
        b = l.end;
        return true;
    }
    case EntityType::Polyline: {
        const auto& pl = static_cast<const PolylineEntity&>(*e);
        double best = std::numeric_limits<double>::infinity();
        size_t seg = 0;
        for (size_t s = 0; s < pl.segmentCount(); ++s) {
            const double dd = distanceToSegment(pick, pl.segmentStart(s), pl.segmentEnd(s));
            if (dd < best) {
                best = dd;
                seg = s;
            }
        }
        if (pl.segmentCount() == 0)
            return false;
        double a0 = 0, sw = 0;
        if (pl.segmentArc(seg, c, r, a0, sw)) {
            kind = 2;
            a = pl.segmentStart(seg);
            b = pl.segmentEnd(seg);
            return true;
        }
        kind = 0;
        a = pl.segmentStart(seg);
        b = pl.segmentEnd(seg);
        return true;
    }
    case EntityType::Arc: {
        const auto& x = static_cast<const ArcEntity&>(*e);
        kind = 2;
        c = x.center;
        r = x.radius;
        a = x.pointAt(x.startAngle);
        b = x.pointAt(x.startAngle + x.sweep);
        return true;
    }
    case EntityType::Circle: {
        const auto& x = static_cast<const CircleEntity&>(*e);
        kind = 1;
        c = x.center;
        r = x.radius;
        a = c + WorldPoint{-r, 0};
        b = c + WorldPoint{r, 0};
        return true;
    }
    default: return false;
    }
}

bool ToolManager::dimPoint(const WorldPoint& p)
{
    if (m_tool != Tool::Dim)
        return false;
    using K = DimensionEntity::Kind;
    auto location = [&] {
        dimCommit(dimAt(p));
        if (m_dimCmd == DimCmd::Smart) {
            m_step = 0;
            m_dimProto->kind = K::Linear;
            m_dimFixed = 0;
            prompt();
        } else {
            finish();
        }
    };
    if (m_step == kQuadrantStep) {
        m_dimQuadrant = p;
        m_step = m_dimReturnStep;
        prompt();
        return true;
    }
    switch (m_dimCmd) {
    case DimCmd::Linear:
    case DimCmd::Aligned:
        if (m_step == kSelectStep) {
            int kind = 0;
            WorldPoint a, b, c;
            double r = 0;
            if (!dimObjectGeometry(pickAt(p), p, kind, a, b, c, r)) {
                emit message(tr("Object selected is not a line, arc, circle or polyline."));
                return true;
            }
            m_dimProto->kind = m_dimCmd == DimCmd::Linear ? K::Linear : K::Aligned;
            m_dimProto->p1 = a;
            m_dimProto->p2 = b;
            m_step = 2;
            prompt();
            return true;
        }
        if (m_step == 0) {
            m_dimProto->kind = m_dimCmd == DimCmd::Linear ? K::Linear : K::Aligned;
            m_dimProto->p1 = p;
            m_points = {p};
            m_step = 1;
        } else if (m_step == 1) {
            m_dimProto->p2 = p;
            m_points.push_back(p);
            m_step = 2;
        } else if (m_step == 2) {
            location();
            return true;
        }
        prompt();
        return true;
    case DimCmd::Angular:
        if (m_step == 0) {
            const quint64 id = pickAt(p);
            int kind = 0;
            WorldPoint a, b, c;
            double r = 0;
            if (!dimObjectGeometry(id, p, kind, a, b, c, r)) {
                emit message(tr("Object selected is not a line, arc or circle."));
                return true;
            }
            if (kind == 0) {
                m_dimProto->kind = K::Angular;
                m_dimProto->p1 = a;
                m_dimProto->p2 = b;
                m_dimAngularLines = true;
                m_step = 1;
            } else if (kind == 2) {
                m_dimProto->kind = K::Angular3Point;
                m_dimProto->p3 = c;
                m_dimProto->p1 = a;
                m_dimProto->p2 = b;
                m_step = 2;
            } else {
                m_dimProto->kind = K::Angular3Point;
                m_dimProto->p3 = c;
                m_dimProto->p1 = c + unitOf(p - c) * r;
                m_points = {c};
                m_step = 1;
            }
            prompt();
            return true;
        }
        if (m_step == kVertexStep) {
            m_dimProto->kind = K::Angular3Point;
            m_dimProto->p3 = p;
            m_points = {p};
            m_step = kVertexStep + 1;
            prompt();
            return true;
        }
        if (m_step == kVertexStep + 1) {
            m_dimProto->p1 = p;
            m_step = 1;
            prompt();
            return true;
        }
        if (m_step == 1) {
            if (m_dimAngularLines) {
                int kind = 0;
                WorldPoint a, b, c;
                double r = 0;
                if (!dimObjectGeometry(pickAt(p), p, kind, a, b, c, r) || kind != 0) {
                    emit message(tr("Object selected is not a line."));
                    return true;
                }
                m_dimProto->p3 = a;
                m_dimProto->p4 = b;
                WorldPoint v;
                double s = 0, sw = 0;
                auto probe = std::static_pointer_cast<DimensionEntity>(m_dimProto->clone());
                probe->linePoint = midpoint(a, b);
                if (!probe->angularGeometry(v, s, sw)) {
                    emit message(tr("Lines are parallel."));
                    return true;
                }
            } else {
                m_dimProto->p2 = p;
            }
            m_step = 2;
            prompt();
            return true;
        }
        if (m_step == 2) {
            location();
            return true;
        }
        return true;
    case DimCmd::Radius:
    case DimCmd::Diameter:
        if (m_step == 0) {
            int kind = 0;
            WorldPoint a, b, c;
            double r = 0;
            if (!dimObjectGeometry(pickAt(p), p, kind, a, b, c, r) || kind == 0) {
                emit message(tr("Object selected is not an arc or circle."));
                return true;
            }
            m_dimProto->kind = m_dimCmd == DimCmd::Radius ? K::Radius : K::Diameter;
            m_dimProto->p1 = c;
            m_dimProto->p2 = c + unitOf(p - c) * r;
            emit message(tr("Dimension text = %1").arg(dimMeasuredText(*m_dimProto)));
            m_step = 1;
            prompt();
            return true;
        }
        location();
        return true;
    case DimCmd::Arc: {
        if (m_step == 0) {
            int kind = 0;
            WorldPoint a, b, c;
            double r = 0;
            if (!dimObjectGeometry(pickAt(p), p, kind, a, b, c, r) || kind != 2) {
                emit message(tr("Object selected is not an arc or polyline arc segment."));
                return true;
            }
            if (r <= 0)
                r = distance(c, a);
            // Sentido anti-horário de a para b, passando pelo ponto clicado.
            const double aa = angleOf(a - c), ab = angleOf(b - c), ap = angleOf(p - c);
            if (normalizeAngle(ap - aa) > normalizeAngle(ab - aa))
                std::swap(a, b);
            m_dimProto->kind = K::ArcLength;
            m_dimProto->p3 = c;
            m_dimProto->p1 = a;
            m_dimProto->p2 = b;
            m_dimArcFull = {a, b};
            m_step = 1;
            prompt();
            return true;
        }
        if (m_step == kPartialStep || m_step == kPartialStep + 1) {
            const WorldPoint c = m_dimProto->p3;
            const double r = distance(c, m_dimArcFull.first);
            const WorldPoint q = c + unitOf(p - c) * r;
            if (m_step == kPartialStep) {
                m_dimProto->p1 = q;
                m_points = {q};
                m_step = kPartialStep + 1;
            } else {
                // A parte medida fica dentro do arco: ordena no sentido anti-horário a partir da ponta.
                const double a0 = angleOf(m_dimArcFull.first - c);
                WorldPoint q1 = m_dimProto->p1, q2 = q;
                if (normalizeAngle(angleOf(q1 - c) - a0) > normalizeAngle(angleOf(q2 - c) - a0))
                    std::swap(q1, q2);
                m_dimProto->p1 = q1;
                m_dimProto->p2 = q2;
                m_points.clear();
                m_step = 1;
            }
            prompt();
            return true;
        }
        location();
        return true;
    }
    case DimCmd::Jogged: {
        if (m_step == 0) {
            int kind = 0;
            WorldPoint a, b, c;
            double r = 0;
            if (!dimObjectGeometry(pickAt(p), p, kind, a, b, c, r) || kind == 0) {
                emit message(tr("Object selected is not an arc or circle."));
                return true;
            }
            if (r <= 0)
                r = distance(c, a);
            m_dimProto->kind = K::Jogged;
            m_dimProto->p1 = c;
            m_dimProto->p2 = c + unitOf(p - c) * r;
            m_points = {c};
            m_step = 1;
            prompt();
            return true;
        }
        if (m_step == 1) {
            m_dimProto->p3 = p;
            m_points.clear();
            emit message(tr("Dimension text = %1").arg(dimMeasuredText(*m_dimProto)));
            m_step = 2;
            prompt();
            return true;
        }
        if (m_step == 2) {
            m_dimProto = dimAt(p);
            m_step = 3;
            prompt();
            return true;
        }
        location();
        return true;
    }
    case DimCmd::Ordinate:
        if (m_step == 0) {
            m_dimProto->kind = K::Ordinate;
            m_dimProto->p1 = p;
            m_points = {p};
            m_step = 1;
            prompt();
            return true;
        }
        location();
        return true;
    case DimCmd::Continue:
    case DimCmd::Baseline: {
        if (m_step == kBaseStep) {
            const quint64 id = pickAt(p);
            const EntityPtr e = m_doc->entity(id);
            if (!e || e->type() != EntityType::Dimension
                || static_cast<const DimensionEntity&>(*e).kind == K::Radius
                || static_cast<const DimensionEntity&>(*e).kind == K::Diameter) {
                emit message(tr("Linear, ordinate, or angular associative dimension required."));
                return true;
            }
            m_dimBaseId = id;
            m_step = 1;
            prompt();
            return true;
        }
        if (auto d = dimChained(p)) {
            d->text = m_dimText;
            const auto ids = m_doc->addEntities({d}, tr("Dimension"));
            if (!ids.empty()) {
                m_dimCreated.push_back(ids.front());
                m_dimLastId = ids.front();
                if (m_dimCmd == DimCmd::Continue || d->kind == K::Angular3Point || d->kind == K::Linear)
                    m_dimBaseId = ids.front();
            }
            emit message(tr("Dimension text = %1").arg(dimMeasuredText(*d)));
        }
        prompt();
        return true;
    }
    case DimCmd::Smart: {
        if (m_step == 0) {
            int kind = 0;
            WorldPoint a, b, c;
            double r = 0;
            const quint64 id = pickAt(p);
            if (id && dimObjectGeometry(id, p, kind, a, b, c, r)) {
                if (kind == 0) {
                    m_dimProto->kind = K::Aligned;
                    m_dimProto->p1 = a;
                    m_dimProto->p2 = b;
                } else {
                    m_dimProto->kind = kind == 1 ? K::Diameter : K::Radius;
                    m_dimProto->p1 = c;
                    m_dimProto->p2 = c + unitOf(p - c) * r;
                }
                m_step = 2;
            } else {
                m_dimProto->kind = K::Linear;
                m_dimProto->p1 = p;
                m_points = {p};
                m_step = 1;
            }
            prompt();
            return true;
        }
        if (m_step == 1) {
            m_dimProto->p2 = p;
            m_step = 2;
            prompt();
            return true;
        }
        location();
        return true;
    }
    }
    return false;
}

bool ToolManager::dimTextInput(const QString& text)
{
    if (m_tool != Tool::Dim || m_step != kTextStep)
        return false;
    // Enter vazio = a medida; o texto pode ter <> para a medida.
    m_dimText = text;
    m_step = m_dimReturnStep;
    prompt();
    emit previewChanged();
    return true;
}

bool ToolManager::dimInput(const QString& text, const QString& upper)
{
    if (m_tool != Tool::Dim)
        return false;
    double v = 0;
    const bool num = number(text, v);
    if (m_step == kTextAngleStep) {
        if (!num)
            return false;
        m_dimHasTextAngle = true;
        m_dimTextAngle = v * kPi / 180.0;
        m_step = m_dimReturnStep;
        prompt();
        return true;
    }
    if (m_step == kRotationStep) {
        if (!num)
            return false;
        m_dimFixed = 3;
        m_dimRotation = v * kPi / 180.0;
        m_step = m_dimReturnStep;
        prompt();
        return true;
    }
    using K = DimensionEntity::Kind;
    const bool locationStep = dimLocationStep();
    if (m_dimCmd == DimCmd::Arc && m_step == 1 && isOption(upper, {"P", "PARTIAL", "PARCIAL"})) {
        m_step = kPartialStep;
        prompt();
        return true;
    }
    if (locationStep) {
        if (isOption(upper, {"M", "MTEXT", "T", "TEXT", "TEXTO"})) {
            m_dimReturnStep = m_step;
            m_step = kTextStep;
            prompt();
            return true;
        }
        if (isOption(upper, {"A", "ANGLE", "ANGULO", "ÂNGULO"})) {
            m_dimReturnStep = m_step;
            m_step = kTextAngleStep;
            prompt();
            return true;
        }
        if (m_dimCmd == DimCmd::Linear) {
            if (isOption(upper, {"H", "HORIZONTAL"})) {
                m_dimFixed = 1;
                prompt();
                return true;
            }
            if (isOption(upper, {"V", "VERTICAL"})) {
                m_dimFixed = 2;
                prompt();
                return true;
            }
            if (isOption(upper, {"R", "ROTATED", "GIRADA", "G"})) {
                m_dimReturnStep = m_step;
                m_step = kRotationStep;
                prompt();
                return true;
            }
        }
        if (m_dimCmd == DimCmd::Angular && isOption(upper, {"Q", "QUADRANT", "QUADRANTE"})) {
            m_dimReturnStep = m_step;
            m_step = kQuadrantStep;
            prompt();
            return true;
        }
        if (m_dimCmd == DimCmd::Ordinate) {
            if (isOption(upper, {"X", "XDATUM"})) {
                m_dimOrdMode = 1;
                prompt();
                return true;
            }
            if (isOption(upper, {"Y", "YDATUM"})) {
                m_dimOrdMode = 2;
                prompt();
                return true;
            }
        }
        if (m_dimCmd == DimCmd::Smart && (m_dimProto->kind == K::Radius || m_dimProto->kind == K::Diameter)) {
            if (isOption(upper, {"R", "RADIUS", "RAIO"})) {
                m_dimProto->kind = K::Radius;
                prompt();
                return true;
            }
            if (isOption(upper, {"D", "DIAMETER", "DIAMETRO", "DIÂMETRO"})) {
                m_dimProto->kind = K::Diameter;
                prompt();
                return true;
            }
        }
    }
    if ((m_dimCmd == DimCmd::Continue || m_dimCmd == DimCmd::Baseline) && m_step == 1) {
        if (isOption(upper, {"S", "SELECT", "SELECIONAR"})) {
            m_step = kBaseStep;
            prompt();
            return true;
        }
        if (isOption(upper, {"U", "UNDO", "D", "DESFAZER"})) {
            dimUndoLast();
            return true;
        }
    }
    if (m_dimCmd == DimCmd::Smart && m_step == 0) {
        DimCmd to = DimCmd::Smart;
        if (isOption(upper, {"A", "ANGULAR"}))
            to = DimCmd::Angular;
        else if (isOption(upper, {"B", "BASELINE", "BASE"}))
            to = DimCmd::Baseline;
        else if (isOption(upper, {"C", "CONTINUE", "CONTINUAR"}))
            to = DimCmd::Continue;
        else if (isOption(upper, {"O", "ORDINATE", "ORDENADA"}))
            to = DimCmd::Ordinate;
        else if (isOption(upper, {"U", "UNDO", "D", "DESFAZER"})) {
            dimUndoLast();
            return true;
        }
        if (to != DimCmd::Smart) {
            m_dimCmd = to;
            m_step = 0;
            dimBegin();
            prompt();
            return true;
        }
    }
    return false;
}

void ToolManager::dimUndoLast()
{
    if (m_dimCreated.empty()) {
        emit message(tr("Nothing to undo."));
    } else {
        m_doc->removeEntities({m_dimCreated.back()}, tr("Undo"));
        m_dimCreated.pop_back();
        m_dimBaseId = m_dimCreated.empty() ? m_dimBaseId : m_dimCreated.back();
    }
    prompt();
}

bool ToolManager::dimEnter()
{
    if (m_tool != Tool::Dim)
        return false;
    if (m_step == kQuadrantStep || m_step == kTextAngleStep || m_step == kRotationStep) {
        m_step = m_dimReturnStep;
        prompt();
        return true;
    }
    switch (m_dimCmd) {
    case DimCmd::Linear:
    case DimCmd::Aligned:
        if (m_step == 0) {
            m_step = kSelectStep;
            prompt();
            return true;
        }
        break;
    case DimCmd::Angular:
        if (m_step == 0) {
            m_step = kVertexStep;
            prompt();
            return true;
        }
        break;
    case DimCmd::Continue:
    case DimCmd::Baseline:
        if (m_step == 1) {
            m_step = kBaseStep;
            prompt();
            return true;
        }
        break;
    default: break;
    }
    finish();
    return true;
}

void ToolManager::dimPreview(std::vector<EntityPtr>& out) const
{
    if (m_tool != Tool::Dim || m_selecting)
        return;
    const bool chainStep = (m_dimCmd == DimCmd::Continue || m_dimCmd == DimCmd::Baseline) && m_step == 1;
    if (chainStep) {
        if (auto d = dimChained(m_cursor))
            out.push_back(d);
        return;
    }
    const bool locationStep = dimLocationStep() || (m_dimCmd == DimCmd::Jogged && m_step == 3);
    if (m_dimCmd == DimCmd::Jogged && m_step == 1) {
        out.push_back(std::make_shared<LineEntity>(m_dimProto->p2, m_cursor));
        return;
    }
    if (m_dimCmd == DimCmd::Arc && m_step == kPartialStep + 1) {
        const WorldPoint c = m_dimProto->p3;
        const double r = distance(c, m_dimArcFull.first);
        const double a1 = angleOf(m_dimProto->p1 - c);
        out.push_back(std::make_shared<ArcEntity>(c, r, a1, normalizeAngle(angleOf(m_cursor - c) - a1)));
        return;
    }
    if (locationStep || (m_step >= kTextStep && m_step <= kQuadrantStep && m_dimReturnStep >= 1)) {
        if (m_step == kQuadrantStep)
            return;
        if (auto d = dimAt(m_cursor))
            out.push_back(d);
    } else if (!m_points.empty()) {
        out.push_back(std::make_shared<LineEntity>(m_points.back(), m_cursor));
    }
}
