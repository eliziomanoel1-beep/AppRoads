// Medições como no AutoCAD: MEASUREGEOM (Distance/Radius/Angle/ARea/Volume/Quick),
// DIST, ID e AREA, com os mesmos pedidos e respostas na linha de comando.
#include "Units.h"
#include "ToolManager.h"

#include "Document.h"

#include <QLocale>

#include <algorithm>
#include <cmath>

namespace {

bool isOpt(const QString& upper, std::initializer_list<const char*> words)
{
    for (const char* w : words)
        if (upper == QString::fromUtf8(w))
            return true;
    return false;
}

bool num(const QString& text, double& v)
{
    bool ok = false;
    v = QLocale::c().toDouble(QString(text.trimmed()).replace(QLatin1Char(','), QLatin1Char('.')), &ok);
    return ok;
}

// Comprimentos no formato do UNITS (tipo e precisão); áreas e volumes em decimal.
QString f4(double v) { return units::formatLength(v); }
QString fa(double v) { return QLocale().toString(v, 'f', std::max(units::current().luprec, 0)); }

double deg(double rad) { return rad * 180.0 / kPi; }

// Ângulo como o AutoCAD mostra (graus, sem casas quando é inteiro).
QString angleText(double degrees)
{
    return units::formatAngle(degrees * kPi / 180.0);
}

// Área (com sinal tirado) e perímetro de um contorno fechado de pontos.
void polygonAreaPerimeter(const std::vector<WorldPoint>& pts, double& area, double& perimeter)
{
    area = 0.0;
    perimeter = 0.0;
    const size_t n = pts.size();
    for (size_t i = 0; i < n; ++i) {
        const WorldPoint& a = pts[i];
        const WorldPoint& b = pts[(i + 1) % n];
        area += a.x * b.y - b.x * a.y;
        if (n > 1 && (i + 1 < n || n > 2))
            perimeter += std::hypot(b.x - a.x, b.y - a.y);
    }
    area = std::abs(area) / 2.0;
}

} // namespace

bool ToolManager::msTool() const { return m_tool == Tool::MeasureGeom; }

void ToolManager::msBegin(const QString& upperName)
{
    m_msCmd = upperName;
    m_msMode = MsMode::Ask;
    m_msAdd = 0;
    m_msTotal = 0.0;
    m_msObject = false;
    m_msMultiple = false;
    m_msLine1 = 0;
    m_msStep = 0;
    m_points.clear();
    if (upperName == QLatin1String("DIST") || upperName == QLatin1String("DI") || upperName.startsWith(QLatin1String("DISTAN")))
        m_msMode = MsMode::Distance;
    else if (upperName == QLatin1String("ID"))
        m_msMode = MsMode::Id;
    else if (upperName == QLatin1String("AREA") || upperName == QLatin1String("AA") || upperName == QStringLiteral("ÁREA"))
        m_msMode = MsMode::Area;
    else if (upperName == QLatin1String("MEASUREGEOM") || upperName == QLatin1String("MEA") || upperName == QLatin1String("MEDIR"))
        m_msMode = MsMode::Ask;
}

bool ToolManager::msSingle() const
{
    return m_msCmd != QLatin1String("MEASUREGEOM") && m_msCmd != QLatin1String("MEA") && m_msCmd != QLatin1String("MEDIR");
}

bool ToolManager::msPickStep() const
{
    if (!msTool())
        return false;
    switch (m_msMode) {
    case MsMode::Radius: return true;
    case MsMode::Angle: return m_msStep == 0 || m_msStep == 1;
    case MsMode::Area:
    case MsMode::Volume: return m_msObject;
    default: return false;
    }
}

bool ToolManager::msValueStep() const
{
    if (!msTool())
        return false;
    return m_msMode == MsMode::Ask || (m_msMode == MsMode::Volume && m_msStep == 50);
}

bool ToolManager::msPrompt(QString& text) const
{
    if (!msTool())
        return false;
    const QString addTag = m_msAdd == 1 ? tr("(ADD mode) ") : m_msAdd == 2 ? tr("(SUBTRACT mode) ") : QString();
    switch (m_msMode) {
    case MsMode::Ask:
        text = m_msStep == 0 ? tr("Enter an option [Distance/Radius/Angle/ARea/Volume/Quick] <Distance>:")
                             : tr("Enter an option [Distance/Radius/Angle/ARea/Volume/Quick/eXit] <eXit>:");
        return true;
    case MsMode::Distance:
        if (m_points.empty())
            text = tr("Specify first point:");
        else if (!m_msMultiple)
            text = tr("Specify second point or [Multiple points]:");
        else
            text = m_points.size() < 2 ? tr("Specify next point or [Length/Undo]:")
                                       : tr("Specify next point or [Length/Undo/Total] <Total>:");
        return true;
    case MsMode::Radius:
        text = tr("Select arc or circle:");
        return true;
    case MsMode::Angle:
        if (m_msStep == 0)
            text = tr("Select arc, circle, line, or <specify vertex>:");
        else if (m_msStep == 1)
            text = tr("Select second line:");
        else if (m_msStep == 2)
            text = tr("Specify second angle endpoint:");
        else if (m_msStep == 10)
            text = tr("Specify angle vertex:");
        else if (m_msStep == 11)
            text = tr("Specify first angle endpoint:");
        else
            text = tr("Specify second angle endpoint:");
        return true;
    case MsMode::Area:
    case MsMode::Volume: {
        const bool vol = m_msMode == MsMode::Volume;
        if (m_msStep == 50) {
            text = tr("Specify height:");
        } else if (m_msObject) {
            text = addTag + tr("Select objects:");
        } else if (m_points.empty()) {
            if (m_msAdd == 1)
                text = vol ? tr("Specify first corner point or [Object/Subtract volume/eXit]:")
                           : tr("Specify first corner point or [Object/Subtract area/eXit]:");
            else if (m_msAdd == 2)
                text = vol ? tr("Specify first corner point or [Object/Add volume/eXit]:")
                           : tr("Specify first corner point or [Object/Add area/eXit]:");
            else if (vol)
                text = tr("Specify first corner point or [Object/Add volume/Subtract volume/eXit] <Object>:");
            else if (msSingle())
                text = tr("Specify first corner point or [Object/Add area/Subtract area] <Object>:");
            else
                text = tr("Specify first corner point or [Object/Add area/Subtract area/eXit] <Object>:");
        } else {
            text = addTag + (m_points.size() < 3 ? tr("Specify next point or [Length/Undo]:")
                                                 : tr("Specify next point or [Length/Undo/Total] <Total>:"));
        }
        return true;
    }
    case MsMode::Id:
        text = tr("Specify point:");
        return true;
    case MsMode::Quick:
        text = tr("Move cursor or [Distance/Radius/Angle/ARea/Volume/eXit] <eXit>:");
        return true;
    }
    return false;
}

void ToolManager::msDone()
{
    // DIST, ID e AREA terminam; MEASUREGEOM volta a perguntar a opção (padrão eXit).
    m_points.clear();
    m_msObject = false;
    m_msMultiple = false;
    m_msLine1 = 0;
    if (msSingle() && m_msAdd == 0) {
        finish();
        return;
    }
    if (m_msAdd != 0) {
        m_msStep = 0;
        prompt();
        return;
    }
    m_msMode = MsMode::Ask;
    m_msStep = 1;
    prompt();
}

void ToolManager::msReportDistance(const WorldPoint& a, const WorldPoint& b)
{
    const double dx = b.x - a.x, dy = b.y - a.y;
    double ang = deg(std::atan2(dy, dx));
    if (ang < 0)
        ang += 360.0;
    double az = deg(std::atan2(dx, dy));
    if (az < 0)
        az += 360.0;
    emit message(tr("Distance = %1,  Angle in XY Plane = %2,  Angle from XY Plane = 0")
                     .arg(f4(std::hypot(dx, dy)), units::formatDirection(std::atan2(dy, dx))));
    emit message(tr("Delta X = %1,  Delta Y = %2,  Delta Z = %3").arg(f4(dx), f4(dy), f4(0.0)));
    emit message(tr("Azimuth (from North) = %1").arg(angleText(az)));
}

void ToolManager::msReportArea(double area, double perimeter)
{
    emit message(tr("Area = %1, Perimeter = %2").arg(fa(area), f4(perimeter)));
    if (m_msAdd != 0) {
        m_msTotal += m_msAdd == 1 ? area : -area;
        emit message(tr("Total area = %1").arg(fa(m_msTotal)));
    }
    m_lastArea = area;
}

bool ToolManager::msObjectArea(const Entity& e, double& area, double& perimeter) const
{
    switch (e.type()) {
    case EntityType::Circle: {
        const auto& c = static_cast<const CircleEntity&>(e);
        area = kPi * c.radius * c.radius;
        perimeter = 2.0 * kPi * c.radius;
        return true;
    }
    case EntityType::Ellipse: {
        const auto& el = static_cast<const EllipseEntity&>(e);
        area = el.area();
        perimeter = el.length();
        return true;
    }
    case EntityType::Polyline: {
        const auto& pl = static_cast<const PolylineEntity&>(e);
        perimeter = pl.length();
        area = pl.area(); // aberta: o AutoCAD fecha com uma reta para a área
        if (!pl.closed && pl.points.size() >= 2) {
            std::vector<Segment> segs;
            pl.segments(segs, 1000.0);
            std::vector<WorldPoint> pts;
            for (const Segment& s : segs) {
                if (pts.empty())
                    pts.push_back(s.a);
                pts.push_back(s.b);
            }
            double p2;
            polygonAreaPerimeter(pts, area, p2);
        }
        return true;
    }
    case EntityType::Hatch: {
        area = static_cast<const HatchEntity&>(e).area();
        std::vector<Segment> segs;
        e.segments(segs, 1000.0);
        perimeter = 0.0;
        return true;
    }
    default: break;
    }
    std::vector<Segment> segs;
    e.segments(segs, 1000.0);
    if (segs.empty())
        return false;
    std::vector<WorldPoint> pts;
    double len = 0.0;
    for (const Segment& s : segs) {
        if (pts.empty())
            pts.push_back(s.a);
        pts.push_back(s.b);
        len += std::hypot(s.b.x - s.a.x, s.b.y - s.a.y);
    }
    double p2;
    polygonAreaPerimeter(pts, area, p2);
    perimeter = len;
    return true;
}

void ToolManager::msFinishPolygon()
{
    double area = 0.0, perim = 0.0;
    polygonAreaPerimeter(m_points, area, perim);
    if (m_msMode == MsMode::Volume) {
        m_msBaseArea = area;
        m_msStep = 50;
        m_points.clear();
        prompt();
        return;
    }
    msReportArea(area, perim);
    msDone();
}

bool ToolManager::msPoint(const WorldPoint& p)
{
    if (!msTool())
        return false;
    switch (m_msMode) {
    case MsMode::Ask:
        return true;
    case MsMode::Id:
        emit message(tr("X = %1     Y = %2     Z = %3").arg(f4(p.x), f4(p.y), f4(0.0)));
        m_lastIdPoint = p;
        msDone();
        return true;
    case MsMode::Distance:
        if (m_points.empty()) {
            m_points = {p};
        } else if (!m_msMultiple) {
            msReportDistance(m_points.front(), p);
            msDone();
            return true;
        } else {
            m_points.push_back(p);
            double total = 0.0;
            for (size_t i = 1; i < m_points.size(); ++i)
                total += distance(m_points[i - 1], m_points[i]);
            emit message(tr("Distance = %1").arg(f4(total)));
        }
        prompt();
        return true;
    case MsMode::Radius: {
        const quint64 id = pickAt(p);
        const EntityPtr e = id ? m_doc->entity(id) : nullptr;
        double r = -1.0;
        if (e && e->type() == EntityType::Circle)
            r = static_cast<const CircleEntity&>(*e).radius;
        else if (e && e->type() == EntityType::Arc)
            r = static_cast<const ArcEntity&>(*e).radius;
        if (r < 0.0) {
            emit message(tr("Object selected is not a circle or arc."));
            prompt();
            return true;
        }
        emit message(tr("Radius = %1").arg(f4(r)));
        emit message(tr("Diameter = %1").arg(f4(2.0 * r)));
        msDone();
        return true;
    }
    case MsMode::Angle: {
        if (m_msStep == 0 || m_msStep == 1) {
            const quint64 id = pickAt(p);
            const EntityPtr e = id ? m_doc->entity(id) : nullptr;
            if (!e) {
                prompt();
                return true;
            }
            if (m_msStep == 0 && e->type() == EntityType::Arc) {
                const auto& a = static_cast<const ArcEntity&>(*e);
                emit message(tr("Angle = %1").arg(angleText(std::abs(deg(a.sweep)))));
                msDone();
                return true;
            }
            if (m_msStep == 0 && e->type() == EntityType::Circle) {
                m_msCenter = static_cast<const CircleEntity&>(*e).center;
                m_points = {p};
                m_msStep = 2;
                prompt();
                return true;
            }
            // Linha (ou trecho reto de polilinha): o trecho mais perto do clique.
            std::vector<Segment> segs;
            e->segments(segs, m_viewScale);
            const Segment* best = nullptr;
            double bd = 1e300;
            for (const Segment& s : segs)
                if (const double d = distanceToSegment(p, s.a, s.b); d < bd) {
                    bd = d;
                    best = &s;
                }
            if (!best || (e->type() != EntityType::Line && e->type() != EntityType::Polyline)) {
                emit message(tr("Object selected is not a line, arc or circle."));
                prompt();
                return true;
            }
            if (m_msStep == 0) {
                m_msSeg1 = *best;
                m_msLine1 = id;
                m_msStep = 1;
                prompt();
                return true;
            }
            const WorldPoint d1 = m_msSeg1.b - m_msSeg1.a, d2 = best->b - best->a;
            double a = std::abs(deg(std::atan2(d1.x * d2.y - d1.y * d2.x, d1.x * d2.x + d1.y * d2.y)));
            if (a > 180.0)
                a = 360.0 - a;
            if (a > 90.0 + 1e-12)
                a = 180.0 - a; // ângulo entre as retas (o menor), como no AutoCAD
            emit message(tr("Angle = %1").arg(angleText(a)));
            msDone();
            return true;
        }
        if (m_msStep == 10) {
            m_msCenter = p;
            m_msStep = 11;
            prompt();
            return true;
        }
        if (m_msStep == 11) {
            m_points = {p};
            m_msStep = 12;
            prompt();
            return true;
        }
        // 2 (círculo) ou 12 (vértice): ângulo entre as duas pontas.
        const WorldPoint a = m_points.front() - m_msCenter, b = p - m_msCenter;
        double ang = std::abs(deg(std::atan2(a.x * b.y - a.y * b.x, a.x * b.x + a.y * b.y)));
        emit message(tr("Angle = %1").arg(angleText(ang)));
        msDone();
        return true;
    }
    case MsMode::Area:
    case MsMode::Volume: {
        if (m_msObject) {
            const quint64 id = pickAt(p);
            const EntityPtr e = id ? m_doc->entity(id) : nullptr;
            double area = 0.0, perim = 0.0;
            if (!e || !msObjectArea(*e, area, perim)) {
                emit message(tr("Selected object has no area."));
                prompt();
                return true;
            }
            if (m_msMode == MsMode::Volume) {
                m_msBaseArea = area;
                m_msObject = false;
                m_msStep = 50;
                prompt();
                return true;
            }
            msReportArea(area, perim);
            if (m_msAdd != 0) { // no modo Somar/Subtrair continua escolhendo objetos
                prompt();
                return true;
            }
            msDone();
            return true;
        }
        m_points.push_back(p);
        prompt();
        return true;
    }
    case MsMode::Quick:
        return true;
    }
    return false;
}

bool ToolManager::msInput(const QString& text, const QString& upper)
{
    if (!msTool())
        return false;
    auto choose = [&](MsMode mode) {
        m_msMode = mode;
        m_msStep = mode == MsMode::Angle ? 0 : 0;
        m_points.clear();
        m_msObject = false;
        m_msMultiple = false;
        m_msAdd = 0;
        m_msTotal = 0.0;
        prompt();
        emit previewChanged();
        return true;
    };
    if (m_msMode == MsMode::Ask || m_msMode == MsMode::Quick) {
        if (isOpt(upper, {"D", "DISTANCE", "DISTANCIA", "DISTÂNCIA"}))
            return choose(MsMode::Distance);
        if (isOpt(upper, {"R", "RADIUS", "RAIO"}))
            return choose(MsMode::Radius);
        if (isOpt(upper, {"A", "ANGLE", "ANGULO", "ÂNGULO"}))
            return choose(MsMode::Angle);
        if (isOpt(upper, {"AR", "AREA", "ÁREA"}))
            return choose(MsMode::Area);
        if (isOpt(upper, {"V", "VOLUME"}))
            return choose(MsMode::Volume);
        if (isOpt(upper, {"Q", "QUICK", "RAPIDO", "RÁPIDO"}))
            return choose(MsMode::Quick);
        if (isOpt(upper, {"X", "EXIT", "SAIR"})) {
            finish();
            return true;
        }
        return false;
    }
    if (m_msMode == MsMode::Distance) {
        if (m_points.size() == 1 && !m_msMultiple && isOpt(upper, {"M", "MULTIPLE", "MULTIPLE POINTS", "MULTIPLOS", "MÚLTIPLOS"})) {
            m_msMultiple = true;
            prompt();
            return true;
        }
        if (m_msMultiple && isOpt(upper, {"U", "UNDO", "DESFAZER"}) && m_points.size() > 1) {
            m_points.pop_back();
            prompt();
            return true;
        }
        if (m_msMultiple && isOpt(upper, {"T", "TOTAL"}) && m_points.size() >= 2)
            return msEnter();
        if (m_msMultiple && isOpt(upper, {"L", "LENGTH", "COMPRIMENTO"}) && !m_points.empty()) {
            m_msLengthNext = true;
            emit message(tr("Specify length of line:"));
            return true;
        }
        double v;
        if (m_msLengthNext && num(text, v) && m_points.size() >= 1) {
            m_msLengthNext = false;
            WorldPoint dir{1, 0};
            if (m_points.size() >= 2) {
                const WorldPoint d = m_points.back() - m_points[m_points.size() - 2];
                const double l = std::hypot(d.x, d.y);
                if (l > 0)
                    dir = d * (1.0 / l);
            }
            return msPoint(m_points.back() + dir * v);
        }
        return false;
    }
    if (m_msMode == MsMode::Area || m_msMode == MsMode::Volume) {
        const bool vol = m_msMode == MsMode::Volume;
        double v;
        if (m_msStep == 50) {
            if (!num(text, v))
                return false;
            const double volume = m_msBaseArea * v;
            emit message(tr("Volume = %1").arg(fa(volume)));
            if (m_msAdd != 0) {
                m_msTotal += m_msAdd == 1 ? volume : -volume;
                emit message(tr("Total volume = %1").arg(fa(m_msTotal)));
            }
            m_msStep = 0;
            msDone();
            return true;
        }
        if (m_points.empty() && !m_msObject) {
            if (isOpt(upper, {"O", "OBJECT", "OBJETO"})) {
                m_msObject = true;
                prompt();
                return true;
            }
            if (m_msAdd != 1 && isOpt(upper, {"A", "ADD", "ADD AREA", "ADD VOLUME", "SOMAR"})) {
                m_msAdd = 1;
                prompt();
                return true;
            }
            if (m_msAdd != 2 && isOpt(upper, {"S", "SUBTRACT", "SUBTRACT AREA", "SUBTRACT VOLUME", "SUBTRAIR"})) {
                m_msAdd = 2;
                prompt();
                return true;
            }
            if (isOpt(upper, {"X", "EXIT", "SAIR"})) {
                if (m_msAdd != 0 || !msSingle()) {
                    m_msAdd = 0;
                    if (msSingle()) {
                        finish();
                    } else {
                        m_msMode = MsMode::Ask;
                        m_msStep = 1;
                        prompt();
                    }
                    return true;
                }
            }
            (void)vol;
            return false;
        }
        if (!m_points.empty()) {
            if (isOpt(upper, {"U", "UNDO", "DESFAZER"})) {
                m_points.pop_back();
                prompt();
                return true;
            }
            if (isOpt(upper, {"T", "TOTAL"}) && m_points.size() >= 3) {
                msFinishPolygon();
                return true;
            }
            if (isOpt(upper, {"L", "LENGTH", "COMPRIMENTO"})) {
                m_msLengthNext = true;
                emit message(tr("Specify length of line:"));
                return true;
            }
            if (m_msLengthNext && num(text, v)) {
                m_msLengthNext = false;
                WorldPoint dir{1, 0};
                if (m_points.size() >= 2) {
                    const WorldPoint d = m_points.back() - m_points[m_points.size() - 2];
                    const double l = std::hypot(d.x, d.y);
                    if (l > 0)
                        dir = d * (1.0 / l);
                }
                return msPoint(m_points.back() + dir * v);
            }
        }
        return false;
    }
    if (m_msMode == MsMode::Angle || m_msMode == MsMode::Radius || m_msMode == MsMode::Id)
        return false;
    return false;
}

bool ToolManager::msEnter()
{
    if (!msTool())
        return false;
    switch (m_msMode) {
    case MsMode::Ask:
        if (m_msStep == 0)
            m_msMode = MsMode::Distance; // <Distance>
        else {
            finish(); // <eXit>
            return true;
        }
        prompt();
        return true;
    case MsMode::Quick:
        finish();
        return true;
    case MsMode::Distance:
        if (m_msMultiple && m_points.size() >= 2) {
            double total = 0.0;
            for (size_t i = 1; i < m_points.size(); ++i)
                total += distance(m_points[i - 1], m_points[i]);
            emit message(tr("Distance = %1").arg(f4(total)));
            msDone();
            return true;
        }
        if (m_points.empty() && !msSingle()) {
            m_msMode = MsMode::Ask;
            m_msStep = 1;
            prompt();
            return true;
        }
        finish();
        return true;
    case MsMode::Angle:
        if (m_msStep == 0) { // <specify vertex>
            m_msStep = 10;
            prompt();
            return true;
        }
        msDone();
        return true;
    case MsMode::Area:
    case MsMode::Volume:
        if (m_msStep == 50)
            return true;
        if (m_msObject) {
            if (m_msAdd != 0) { // Enter sai da escolha de objetos no modo Somar/Subtrair
                m_msObject = false;
                prompt();
                return true;
            }
            msDone();
            return true;
        }
        if (m_points.size() >= 3) { // <Total>
            msFinishPolygon();
            return true;
        }
        if (m_points.empty()) {
            if (m_msAdd != 0) {
                emit message(tr("Total area = %1").arg(fa(m_msTotal)));
                m_msAdd = 0;
                if (msSingle())
                    finish();
                else {
                    m_msMode = MsMode::Ask;
                    m_msStep = 1;
                    prompt();
                }
                return true;
            }
            m_msObject = true; // <Object>
            prompt();
            return true;
        }
        return true;
    case MsMode::Radius:
    case MsMode::Id:
        if (msSingle())
            finish();
        else {
            m_msMode = MsMode::Ask;
            m_msStep = 1;
            prompt();
        }
        return true;
    }
    return false;
}

void ToolManager::msPreview(std::vector<EntityPtr>& out) const
{
    if (!msTool())
        return;
    const double px = 1.0 / std::max(m_viewScale, 1e-12);
    auto label = [&](const WorldPoint& at, const QString& t) {
        auto txt = std::make_shared<TextEntity>(at, 11.0 * px, 0.0, t);
        txt->props.color = Color::fromIndex(2);
        out.push_back(txt);
    };
    auto line = [&](const WorldPoint& a, const WorldPoint& b, int color = 2) {
        auto l = std::make_shared<LineEntity>(a, b);
        l->props.color = Color::fromIndex(color);
        out.push_back(l);
    };
    if ((m_msMode == MsMode::Distance) && !m_points.empty()) {
        for (size_t i = 1; i < m_points.size(); ++i)
            line(m_points[i - 1], m_points[i]);
        line(m_points.back(), m_cursor);
        label((m_points.back() + m_cursor) * 0.5 + WorldPoint{4 * px, 4 * px}, f4(distance(m_points.back(), m_cursor)));
    } else if ((m_msMode == MsMode::Area || m_msMode == MsMode::Volume) && !m_points.empty() && m_msStep != 50) {
        std::vector<WorldPoint> pts = m_points;
        pts.push_back(m_cursor);
        auto pl = std::make_shared<PolylineEntity>(pts, true);
        pl->props.color = Color::fromIndex(4);
        out.push_back(pl);
        double a, p;
        polygonAreaPerimeter(pts, a, p);
        label(m_cursor + WorldPoint{10 * px, -14 * px}, tr("Area = %1").arg(fa(a)));
    } else if (m_msMode == MsMode::Angle && (m_msStep == 11 || m_msStep == 12 || m_msStep == 2)) {
        line(m_msCenter, m_cursor);
        if (!m_points.empty())
            line(m_msCenter, m_points.front());
    } else if (m_msMode == MsMode::Quick) {
        // Quick: do cursor até o objeto mais perto em cada direção (como as medidas rápidas do AutoCAD).
        std::vector<Segment> segs;
        const double reach = 400.0 * px;
        const Box near = Box::fromCorners(m_cursor - WorldPoint{reach, reach}, m_cursor + WorldPoint{reach, reach});
        for (const auto& [id, e] : m_doc->entities()) {
            if (!m_doc->isVisible(*e))
                continue;
            const Box b = e->bounds(m_viewScale);
            if (b.maxX < near.minX || b.minX > near.maxX || b.maxY < near.minY || b.minY > near.maxY)
                continue;
            e->segments(segs, m_viewScale);
        }
        const WorldPoint dirs[4] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
        WorldPoint hit[4];
        bool has[4] = {false, false, false, false};
        for (int k = 0; k < 4; ++k) {
            double best = reach;
            for (const Segment& s : segs) {
                const WorldPoint r = dirs[k], q = s.b - s.a;
                const double den = r.x * q.y - r.y * q.x;
                if (std::abs(den) < 1e-15)
                    continue;
                const WorldPoint w = s.a - m_cursor;
                const double t = (w.x * q.y - w.y * q.x) / den;
                const double u = (w.x * r.y - w.y * r.x) / den;
                if (t > 1e-9 && t < best && u >= 0.0 && u <= 1.0) {
                    best = t;
                    hit[k] = m_cursor + r * t;
                    has[k] = true;
                }
            }
        }
        for (int k = 0; k < 4; k += 2) { // horizontal e vertical
            if (has[k] && has[k + 1]) {
                line(hit[k], hit[k + 1], 1);
                label((hit[k] + hit[k + 1]) * 0.5 + WorldPoint{3 * px, 3 * px}, f4(distance(hit[k], hit[k + 1])));
            } else {
                for (int j = k; j < k + 2; ++j)
                    if (has[j]) {
                        line(m_cursor, hit[j], 1);
                        label((m_cursor + hit[j]) * 0.5 + WorldPoint{3 * px, 3 * px}, f4(distance(m_cursor, hit[j])));
                    }
            }
        }
    }
}
