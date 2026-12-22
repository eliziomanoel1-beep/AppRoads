// Análise de superfície. Veja SurfaceAnalysis.h.
#include "SurfaceAnalysis.h"

#include "LandXml.h"

#include <QDomDocument>
#include <QStringList>

#include <algorithm>
#include <cmath>

namespace surfanalysis {

namespace {
const QString kFeature = QStringLiteral("InfoModelAnalysis");

std::vector<Range> parse(const QString& s)
{
    std::vector<Range> out;
    for (const QString& r : s.split(QLatin1Char(';'), Qt::SkipEmptyParts)) {
        const QStringList f = r.split(QLatin1Char('|'));
        if (f.size() >= 3)
            out.push_back({f[0].toDouble(), f[1].toDouble(), f[2].toInt()});
    }
    return out;
}
QString write(const std::vector<Range>& rs)
{
    QStringList out;
    for (const Range& r : rs)
        out << QStringLiteral("%1|%2|%3").arg(QString::number(r.from, 'g', 12), QString::number(r.to, 'g', 12)).arg(r.color);
    return out.join(QLatin1Char(';'));
}
QDomElement surfaceOf(QDomDocument& doc)
{
    QDomElement root = doc.documentElement();
    return root.firstChildElement(QStringLiteral("Surfaces")).firstChildElement(QStringLiteral("Surface"));
}
} // namespace

Analysis read(const QDomElement& surface)
{
    Analysis a;
    for (QDomElement f = surface.firstChildElement(QStringLiteral("Feature")); !f.isNull(); f = f.nextSiblingElement(QStringLiteral("Feature"))) {
        if (f.attribute(QStringLiteral("code")) != kFeature)
            continue;
        for (QDomElement p = f.firstChildElement(QStringLiteral("Property")); !p.isNull(); p = p.nextSiblingElement(QStringLiteral("Property"))) {
            if (p.attribute(QStringLiteral("label")) == QLatin1String("elevations"))
                a.elevations = parse(p.attribute(QStringLiteral("value")));
            else if (p.attribute(QStringLiteral("label")) == QLatin1String("slopes"))
                a.slopes = parse(p.attribute(QStringLiteral("value")));
        }
    }
    return a;
}

Analysis read(const QByteArray& xml)
{
    QDomDocument doc;
    if (!doc.setContent(xml))
        return {};
    return read(surfaceOf(doc));
}

QByteArray withAnalysis(const QByteArray& xml, const Analysis& a)
{
    QDomDocument doc;
    if (!doc.setContent(xml))
        return xml;
    QDomElement sf = surfaceOf(doc);
    if (sf.isNull())
        return xml;
    for (QDomElement f = sf.firstChildElement(QStringLiteral("Feature")); !f.isNull();) {
        const QDomElement next = f.nextSiblingElement(QStringLiteral("Feature"));
        if (f.attribute(QStringLiteral("code")) == kFeature)
            sf.removeChild(f);
        f = next;
    }
    QDomElement f = doc.createElement(QStringLiteral("Feature"));
    f.setAttribute(QStringLiteral("code"), kFeature);
    auto prop = [&](const char* label, const std::vector<Range>& r) {
        QDomElement p = doc.createElement(QStringLiteral("Property"));
        p.setAttribute(QStringLiteral("label"), QLatin1String(label));
        p.setAttribute(QStringLiteral("value"), write(r));
        f.appendChild(p);
    };
    prop("elevations", a.elevations);
    prop("slopes", a.slopes);
    sf.appendChild(f);
    return doc.toByteArray(1);
}

std::vector<int> scheme(int n, bool slopes)
{
    // ACI: verdes, amarelos, laranjas, vermelhos (declividade); azuis, verdes, amarelos, marrons (cota).
    static const int slope[] = {94, 82, 72, 62, 52, 50, 42, 40, 32, 30, 20, 10, 12, 14};
    static const int elev[] = {150, 140, 130, 120, 110, 100, 90, 80, 70, 60, 50, 42, 40, 32, 34, 36};
    const int* list = slopes ? slope : elev;
    const int size = slopes ? int(std::size(slope)) : int(std::size(elev));
    std::vector<int> out;
    for (int i = 0; i < n; ++i)
        out.push_back(list[n <= 1 ? 0 : int(std::lround(double(i) * (size - 1) / (n - 1)))]);
    return out;
}

std::vector<Range> equalRanges(double lo, double hi, int n, bool slopes)
{
    std::vector<Range> out;
    n = std::max(1, n);
    if (hi <= lo)
        hi = lo + 1;
    const std::vector<int> colors = scheme(n, slopes);
    for (int i = 0; i < n; ++i)
        out.push_back({lo + (hi - lo) * i / n, lo + (hi - lo) * (i + 1) / n, colors[size_t(i)]});
    return out;
}

std::vector<Range> defaultSlopeRanges()
{
    const double b[] = {0, 2, 5, 10, 15, 25, 50, 100, 1000};
    const std::vector<int> colors = scheme(8, true);
    std::vector<Range> out;
    for (int i = 0; i < 8; ++i)
        out.push_back({b[i], b[i + 1], colors[size_t(i)]});
    return out;
}

double slopePercent(const V3& a, const V3& b, const V3& c, WorldPoint* downhill)
{
    // Plano z = px + qy + r pelos três vértices.
    const double ux = b.x - a.x, uy = b.y - a.y, uz = b.z - a.z, vx = c.x - a.x, vy = c.y - a.y, vz = c.z - a.z;
    const double det = ux * vy - uy * vx;
    if (std::abs(det) < 1e-12) {
        if (downhill)
            *downhill = {0, 0};
        return 0;
    }
    const double p = (uz * vy - uy * vz) / det, q = (ux * vz - uz * vx) / det;
    const double g = std::hypot(p, q);
    if (downhill)
        *downhill = g > 1e-12 ? WorldPoint{-p / g, -q / g} : WorldPoint{0, 0};
    return g * 100;
}

std::vector<int> classify(const std::vector<V3>& v, const std::vector<std::array<int, 3>>& t, const std::vector<Range>& ranges, bool bySlope)
{
    std::vector<int> out(t.size(), -1);
    for (size_t i = 0; i < t.size(); ++i) {
        const V3 &a = v[size_t(t[i][0])], &b = v[size_t(t[i][1])], &c = v[size_t(t[i][2])];
        const double value = bySlope ? slopePercent(a, b, c) : (a.z + b.z + c.z) / 3;
        for (size_t r = 0; r < ranges.size(); ++r) {
            const bool last = r + 1 == ranges.size();
            if (value >= ranges[r].from - 1e-9 && (value < ranges[r].to || (last && value <= ranges[r].to + 1e-9))) {
                out[i] = int(r);
                break;
            }
        }
    }
    return out;
}

void waterDrop(const landxml::Tin& tin, const WorldPoint& start, std::vector<WorldPoint>& pts, std::vector<double>& zs)
{
    pts.clear();
    zs.clear();
    double z = 0;
    if (!tin.elevation(start.x, start.y, z))
        return;
    // Passo pelo tamanho típico dos triângulos.
    double ext = 0;
    if (!tin.v.empty()) {
        double x0 = 1e300, x1 = -1e300, y0 = 1e300, y1 = -1e300;
        for (const auto& p : tin.v) {
            x0 = std::min(x0, p.x);
            x1 = std::max(x1, p.x);
            y0 = std::min(y0, p.y);
            y1 = std::max(y1, p.y);
        }
        ext = std::max(x1 - x0, y1 - y0);
    }
    const double cell = std::max(0.05, std::sqrt(std::max(1.0, ext * ext / std::max<size_t>(1, tin.t.size()))) / 4);
    const double h = cell * 0.2;
    WorldPoint p = start;
    pts.push_back(p);
    zs.push_back(z);
    WorldPoint lastDir{0, 0};
    for (int i = 0; i < 200000; ++i) {
        double zx0 = 0, zx1 = 0, zy0 = 0, zy1 = 0;
        const bool okx = tin.elevation(p.x - h, p.y, zx0) && tin.elevation(p.x + h, p.y, zx1);
        const bool oky = tin.elevation(p.x, p.y - h, zy0) && tin.elevation(p.x, p.y + h, zy1);
        if (!okx || !oky)
            break; // na borda
        WorldPoint g{(zx1 - zx0) / (2 * h), (zy1 - zy0) / (2 * h)};
        const double gl = std::hypot(g.x, g.y);
        if (gl < 1e-7)
            break; // plano: parou
        WorldPoint d{-g.x / gl, -g.y / gl};
        // Talvegue: as direções se alternam; segue a média (anda pelo fundo do vale).
        if (lastDir.x * d.x + lastDir.y * d.y < -0.2) {
            d = {d.x + lastDir.x, d.y + lastDir.y};
            const double dl = std::hypot(d.x, d.y);
            if (dl < 1e-9)
                break;
            d = {d.x / dl, d.y / dl};
        }
        const WorldPoint q{p.x + d.x * cell, p.y + d.y * cell};
        double zq = 0;
        if (!tin.elevation(q.x, q.y, zq))
            break;
        if (zq > z - 1e-6) {
            // Não desce mais: ponto baixo (poça).
            break;
        }
        p = q;
        z = zq;
        lastDir = d;
        // Simplifica: troca o último ponto se a direção é a mesma.
        if (pts.size() >= 2) {
            const WorldPoint a = pts[pts.size() - 2], b = pts.back();
            const double cross = (b.x - a.x) * (p.y - b.y) - (b.y - a.y) * (p.x - b.x);
            if (std::abs(cross) < 1e-6 * cell * cell) {
                pts.back() = p;
                zs.back() = z;
                continue;
            }
        }
        pts.push_back(p);
        zs.push_back(z);
    }
}

} // namespace surfanalysis
