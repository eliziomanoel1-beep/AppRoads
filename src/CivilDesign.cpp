// Cálculos das ferramentas de criação do InfoModel 3D (pontos, TIN, alinhamentos, perfis)
// e o LandXML de cada item. Sem janelas: testado no tools_test.
#include "CivilDesign.h"

#include <QDomDocument>
#include <QRegularExpression>

#include <algorithm>
#include <cmath>
#include <numeric>
#include <set>
#include <unordered_map>

namespace civildesign {

namespace {

QString n4(double v) { return QString::number(v, 'f', 4); }
QString n6(double v) { return QString::number(v, 'f', 6); }
QString ne(const WorldPoint& p) { return n4(p.y) + QLatin1Char(' ') + n4(p.x); } // LandXML: Norte Este

std::vector<double> numbers(const QString& text)
{
    std::vector<double> out;
    for (const QString& s : text.split(QRegularExpression(QStringLiteral("[\\s,]+")), Qt::SkipEmptyParts)) {
        bool ok = false;
        const double v = s.toDouble(&ok);
        if (ok)
            out.push_back(v);
    }
    return out;
}

bool readNE(const QDomElement& e, WorldPoint& p, double* z = nullptr)
{
    const std::vector<double> v = numbers(e.text());
    if (v.size() < 2)
        return false;
    p = {v[1], v[0]};
    if (z)
        *z = v.size() > 2 ? v[2] : 0.0;
    return true;
}

QDomElement collection(const QDomDocument& doc)
{
    static const QStringList header = {QStringLiteral("Units"), QStringLiteral("CoordinateSystem"), QStringLiteral("Project"),
                                       QStringLiteral("Application"), QStringLiteral("FeatureDictionary")};
    for (QDomElement c = doc.documentElement().firstChildElement(); !c.isNull(); c = c.nextSiblingElement())
        if (!header.contains(c.tagName()))
            return c;
    return {};
}

QDomElement child(QDomDocument& doc, QDomElement parent, const QString& tag, const QString& text = QString())
{
    QDomElement e = doc.createElement(tag);
    if (!text.isNull())
        e.appendChild(doc.createTextNode(text));
    parent.appendChild(e);
    return e;
}

double cross(const WorldPoint& a, const WorldPoint& b) { return a.x * b.y - a.y * b.x; }
double dot(const WorldPoint& a, const WorldPoint& b) { return a.x * b.x + a.y * b.y; }
WorldPoint unit(const WorldPoint& v)
{
    const double l = std::hypot(v.x, v.y);
    return l > 0 ? WorldPoint{v.x / l, v.y / l} : WorldPoint{1, 0};
}

} // namespace

QByteArray emptyItem(const QString& collectionTag, const QString& collectionName)
{
    QDomDocument doc;
    doc.appendChild(doc.createProcessingInstruction(QStringLiteral("xml"), QStringLiteral("version=\"1.0\" encoding=\"UTF-8\"")));
    QDomElement root = doc.createElement(QStringLiteral("LandXML"));
    root.setAttribute(QStringLiteral("xmlns"), QStringLiteral("http://www.landxml.org/schema/LandXML-1.2"));
    root.setAttribute(QStringLiteral("version"), QStringLiteral("1.2"));
    doc.appendChild(root);
    QDomElement units = child(doc, root, QStringLiteral("Units"));
    QDomElement m = child(doc, units, QStringLiteral("Metric"));
    m.setAttribute(QStringLiteral("linearUnit"), QStringLiteral("meter"));
    m.setAttribute(QStringLiteral("areaUnit"), QStringLiteral("squareMeter"));
    m.setAttribute(QStringLiteral("volumeUnit"), QStringLiteral("cubicMeter"));
    m.setAttribute(QStringLiteral("angularUnit"), QStringLiteral("decimal degrees"));
    m.setAttribute(QStringLiteral("directionUnit"), QStringLiteral("decimal degrees"));
    QDomElement app = child(doc, root, QStringLiteral("Application"));
    app.setAttribute(QStringLiteral("name"), QStringLiteral("InfoModel 3D"));
    QDomElement col = child(doc, root, collectionTag);
    if (!collectionName.isEmpty())
        col.setAttribute(QStringLiteral("name"), collectionName);
    return doc.toByteArray(1);
}

QString fileName(const QString& prefix, const QString& name)
{
    QString s = prefix + QStringLiteral(" - ") + name;
    s.replace(QRegularExpression(QStringLiteral("[<>:\"/\\\\|?*\\x00-\\x1f]")), QStringLiteral("_"));
    return s.trimmed() + QStringLiteral(".xml");
}

QString uniqueName(const QString& base, const QStringList& taken)
{
    auto used = [&](const QString& n) { return std::any_of(taken.begin(), taken.end(), [&](const QString& t) { return t.compare(n, Qt::CaseInsensitive) == 0; }); };
    for (int k = 1;; ++k) {
        const QString n = QStringLiteral("%1 %2").arg(base).arg(k);
        if (!used(n))
            return n;
    }
}

QString stationText(double s)
{
    const bool neg = s < -1e-9;
    s = std::abs(s);
    long long est = (long long)std::floor(s / kStationLength + 1e-9);
    double m = s - est * kStationLength;
    if (m >= kStationLength - 0.005) { // 19.999 arredonda para a próxima estaca
        ++est;
        m = 0;
    }
    return (neg ? QStringLiteral("-") : QString()) + QStringLiteral("%1+%2").arg(est).arg(std::max(0.0, m), 0, 'f', 2);
}

bool parseStation(const QString& text, double& s)
{
    const QString t = text.trimmed();
    bool ok1 = false, ok2 = false;
    if (const int plus = int(t.indexOf(QLatin1Char('+'))); plus > 0) {
        const double est = t.left(plus).trimmed().toDouble(&ok1);
        const double m = t.mid(plus + 1).trimmed().toDouble(&ok2);
        s = est * kStationLength + (est < 0 ? -m : m);
        return ok1 && ok2;
    }
    s = t.toDouble(&ok1);
    return ok1;
}

// ---------------------------------------------------------------- Pontos COGO

const std::vector<PointFormat>& pointFormats()
{
    static const std::vector<PointFormat> list = {
        {QStringLiteral("PNEZD"), QStringLiteral("PNEZD")}, {QStringLiteral("PENZD"), QStringLiteral("PENZD")},
        {QStringLiteral("PNEZ"), QStringLiteral("PNEZ")},   {QStringLiteral("PENZ"), QStringLiteral("PENZ")},
        {QStringLiteral("NEZ"), QStringLiteral("NEZ")},     {QStringLiteral("ENZ"), QStringLiteral("ENZ")},
        {QStringLiteral("NEZD"), QStringLiteral("NEZD")},   {QStringLiteral("ENZD"), QStringLiteral("ENZD")}};
    return list;
}

namespace {
QStringList splitLine(const QString& line)
{
    QString l = line.trimmed();
    if (l.contains(QLatin1Char(';')) || l.contains(QLatin1Char('\t'))) {
        // Ponto e vírgula ou tabulação: a vírgula pode ser o decimal.
        const QStringList parts = l.split(QRegularExpression(QStringLiteral("[;\\t]")));
        QStringList out;
        for (QString p : parts) {
            p = p.trimmed();
            static const QRegularExpression decimalComma(QStringLiteral("^-?\\d+,\\d+$"));
            if (decimalComma.match(p).hasMatch())
                p.replace(QLatin1Char(','), QLatin1Char('.'));
            out << p;
        }
        return out;
    }
    if (l.contains(QLatin1Char(',')))
        return l.split(QLatin1Char(','));
    return l.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
}

bool toNumber(const QString& s, double& v)
{
    bool ok = false;
    v = s.trimmed().toDouble(&ok);
    return ok && std::isfinite(v);
}
} // namespace

std::vector<CogoPoint> parsePoints(const QString& text, const QString& fields, int* skipped)
{
    std::vector<CogoPoint> out;
    int bad = 0;
    for (const QString& raw : text.split(QRegularExpression(QStringLiteral("[\\r\\n]+")), Qt::SkipEmptyParts)) {
        const QString line = raw.trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1Char('#')) || line.startsWith(QLatin1String("//")))
            continue;
        QStringList parts = splitLine(line);
        // A descrição é o resto da linha (pode ter espaços).
        const int dpos = int(fields.indexOf(QLatin1Char('D')));
        if (dpos >= 0 && parts.size() > fields.size()) {
            const QString rest = parts.mid(dpos).join(QLatin1Char(' '));
            parts = parts.mid(0, dpos);
            parts << rest;
        }
        const int needed = int(fields.size()) - (dpos >= 0 ? 1 : 0);
        if (parts.size() < needed) {
            ++bad;
            continue;
        }
        CogoPoint p;
        bool ok = true;
        for (int i = 0; i < fields.size() && ok; ++i) {
            const QString v = i < parts.size() ? parts[i].trimmed() : QString();
            switch (fields[i].toLatin1()) {
            case 'P': p.number = v; ok = !v.isEmpty(); break;
            case 'N': ok = toNumber(v, p.n); break;
            case 'E': ok = toNumber(v, p.e); break;
            case 'Z': ok = toNumber(v, p.z); break;
            case 'D': p.desc = v; break;
            default: break;
            }
        }
        if (!ok) {
            ++bad;
            continue;
        }
        out.push_back(p);
    }
    if (skipped)
        *skipped = bad;
    return out;
}

QString guessPointFormat(const QString& text)
{
    // Primeiras linhas com números: conta as colunas e vê se a primeira parece um número de ponto.
    QStringList lines;
    for (const QString& l : text.split(QRegularExpression(QStringLiteral("[\\r\\n]+")), Qt::SkipEmptyParts))
        if (!l.trimmed().isEmpty() && lines.size() < 20)
            lines << l;
    QString best = QStringLiteral("PNEZD");
    int bestCount = -1;
    for (const PointFormat& f : pointFormats()) {
        const std::vector<CogoPoint> pts = parsePoints(lines.join(QLatin1Char('\n')), f.fields);
        int score = int(pts.size()) * 10;
        // Coordenadas UTM: Norte ~ 1e6 a 1e7, Este ~ 1e5 a 9e5. Penaliza a troca.
        for (const CogoPoint& p : pts) {
            if (p.n > p.e)
                score += 2;
            if (f.fields.contains(QLatin1Char('D')) && !p.desc.isEmpty())
                score += 1;
            if (!f.fields.contains(QLatin1Char('D')) && !f.fields.contains(QLatin1Char('P')))
                score -= 0;
        }
        // Linhas com mais colunas do que o formato lê: prefere o formato que usa todas.
        if (!pts.empty()) {
            const QStringList parts = splitLine(lines.first());
            if (parts.size() == f.fields.size())
                score += 5;
        }
        if (score > bestCount) {
            bestCount = score;
            best = f.fields;
        }
    }
    return best;
}

QByteArray pointsXml(const QString& group, const std::vector<CogoPoint>& points)
{
    QDomDocument doc;
    doc.setContent(emptyItem(QStringLiteral("CgPoints"), group));
    QDomElement col = collection(doc);
    for (const CogoPoint& p : points) {
        QDomElement e = child(doc, col, QStringLiteral("CgPoint"), n4(p.n) + QLatin1Char(' ') + n4(p.e) + QLatin1Char(' ') + n4(p.z));
        e.setAttribute(QStringLiteral("name"), p.number);
        if (!p.desc.isEmpty())
            e.setAttribute(QStringLiteral("desc"), p.desc);
    }
    return doc.toByteArray(1);
}

std::vector<CogoPoint> pointsOf(const QByteArray& xml, QString* group)
{
    std::vector<CogoPoint> out;
    QDomDocument doc;
    if (!doc.setContent(xml))
        return out;
    const QDomElement col = collection(doc);
    if (col.tagName() != QLatin1String("CgPoints"))
        return out;
    if (group)
        *group = col.attribute(QStringLiteral("name"));
    std::function<void(const QDomElement&)> walk = [&](const QDomElement& e) {
        for (QDomElement c = e.firstChildElement(); !c.isNull(); c = c.nextSiblingElement()) {
            if (c.tagName() == QLatin1String("CgPoint")) {
                WorldPoint p;
                double z = 0;
                if (readNE(c, p, &z))
                    out.push_back({c.attribute(QStringLiteral("name")), p.x, p.y, z, c.attribute(QStringLiteral("desc"), c.attribute(QStringLiteral("code")))});
            } else {
                walk(c);
            }
        }
    };
    walk(col);
    return out;
}

std::vector<std::pair<QString, CogoPoint>> allPoints(const std::map<QString, QByteArray>& civil)
{
    std::vector<std::pair<QString, CogoPoint>> out;
    for (const auto& [file, xml] : civil) {
        QString group;
        for (const CogoPoint& p : pointsOf(xml, &group))
            out.push_back({group, p});
    }
    return out;
}

int nextPointNumber(const std::map<QString, QByteArray>& civil)
{
    int top = 0;
    for (const auto& [group, p] : allPoints(civil)) {
        bool ok = false;
        const int n = p.number.toInt(&ok);
        if (ok)
            top = std::max(top, n);
    }
    return top + 1;
}

// ---------------------------------------------------------------- Delaunay (inserção com troca de arestas)

namespace {

struct Tri
{
    int v[3];
    int n[3]; // vizinho oposto a v[i] (do outro lado da aresta v[i+1]-v[i+2]); -1 = nenhum
};

struct Triangulator
{
    std::vector<WorldPoint> p; // coordenadas já centradas (precisão em UTM)
    std::vector<Tri> t;
    int last = 0;

    double orient(int a, int b, int c) const { return cross(p[size_t(b)] - p[size_t(a)], p[size_t(c)] - p[size_t(a)]); }
    double orientP(int a, int b, const WorldPoint& q) const { return cross(p[size_t(b)] - p[size_t(a)], q - p[size_t(a)]); }

    // > 0: d está dentro do círculo de (a,b,c) (a,b,c anti-horário).
    double inCircle(int a, int b, int c, int d) const
    {
        const WorldPoint& pd = p[size_t(d)];
        const double ax = p[size_t(a)].x - pd.x, ay = p[size_t(a)].y - pd.y;
        const double bx = p[size_t(b)].x - pd.x, by = p[size_t(b)].y - pd.y;
        const double cx = p[size_t(c)].x - pd.x, cy = p[size_t(c)].y - pd.y;
        return (ax * ax + ay * ay) * (bx * cy - cx * by) - (bx * bx + by * by) * (ax * cy - cx * ay) + (cx * cx + cy * cy) * (ax * by - bx * ay);
    }

    void relink(int tri, int from, int to)
    {
        if (tri < 0)
            return;
        for (int k = 0; k < 3; ++k)
            if (t[size_t(tri)].n[k] == from)
                t[size_t(tri)].n[k] = to;
    }

    // Triângulo que contém q; edge = índice do vértice oposto à aresta onde q está (-1 = dentro).
    int locate(const WorldPoint& q, int& edge, double eps) const
    {
        int cur = last;
        for (size_t steps = 0; steps < t.size() + 16; ++steps) {
            const Tri& tr = t[size_t(cur)];
            int next = -1;
            edge = -1;
            for (int k = 0; k < 3; ++k) {
                const double o = orientP(tr.v[(k + 1) % 3], tr.v[(k + 2) % 3], q);
                if (o < -eps) {
                    next = tr.n[k];
                    break;
                }
                if (std::abs(o) <= eps)
                    edge = k;
            }
            if (next < 0) {
                if (edge >= 0) {
                    // Confere que está mesmo sobre a aresta (entre as pontas), senão trata como dentro.
                    const WorldPoint& a = p[size_t(tr.v[(edge + 1) % 3])];
                    const WorldPoint& b = p[size_t(tr.v[(edge + 2) % 3])];
                    if (dot(q - a, b - a) <= 0 || dot(q - b, a - b) <= 0)
                        edge = -1;
                }
                return cur;
            }
            cur = next;
        }
        // Não deveria acontecer (Delaunay): procura em todos.
        for (size_t i = 0; i < t.size(); ++i) {
            const Tri& tr = t[i];
            if (tr.v[0] < 0)
                continue;
            bool in = true;
            for (int k = 0; k < 3 && in; ++k)
                in = orientP(tr.v[(k + 1) % 3], tr.v[(k + 2) % 3], q) >= -eps;
            if (in) {
                edge = -1;
                return int(i);
            }
        }
        edge = -1;
        return last;
    }

    void legalize(std::vector<std::pair<int, int>>& stack)
    {
        while (!stack.empty()) {
            const auto [ti, pi] = stack.back(); // triângulo, posição do ponto novo nele
            stack.pop_back();
            Tri& a = t[size_t(ti)];
            const int ui = a.n[pi];
            if (ui < 0)
                continue;
            Tri& b = t[size_t(ui)];
            int j = 0;
            while (j < 3 && b.n[j] != ti)
                ++j;
            if (j == 3)
                continue;
            const int P = a.v[pi], Q = a.v[(pi + 1) % 3], R = a.v[(pi + 2) % 3], D = b.v[j];
            if (inCircle(P, Q, R, D) <= 0)
                continue;
            const int tq = a.n[(pi + 1) % 3], tr = a.n[(pi + 2) % 3];
            const int ur = b.n[(j + 1) % 3], uq = b.n[(j + 2) % 3];
            a = Tri{{P, Q, D}, {ur, ui, tr}};
            b = Tri{{P, D, R}, {uq, tq, ti}};
            relink(ur, ui, ti);
            relink(tq, ti, ui);
            stack.push_back({ti, 0});
            stack.push_back({ui, 0});
        }
    }

    bool insert(int pi, double eps)
    {
        const WorldPoint& q = p[size_t(pi)];
        int edge = -1;
        const int ti = locate(q, edge, eps);
        last = ti;
        const Tri old = t[size_t(ti)];
        for (int k = 0; k < 3; ++k)
            if (distance(p[size_t(old.v[k])], q) <= eps)
                return false; // ponto repetido
        std::vector<std::pair<int, int>> stack;
        if (edge < 0) {
            const int a = old.v[0], b = old.v[1], c = old.v[2];
            const int na = old.n[0], nb = old.n[1], nc = old.n[2];
            const int t1 = int(t.size()), t2 = t1 + 1;
            t[size_t(ti)] = Tri{{a, b, pi}, {t1, t2, nc}};
            t.push_back(Tri{{b, c, pi}, {t2, ti, na}});
            t.push_back(Tri{{c, a, pi}, {ti, t1, nb}});
            relink(na, ti, t1);
            relink(nb, ti, t2);
            stack = {{ti, 2}, {t1, 2}, {t2, 2}};
        } else {
            // Sobre a aresta oposta a old.v[edge]: divide os dois triângulos.
            const int a = old.v[edge], b = old.v[(edge + 1) % 3], c = old.v[(edge + 2) % 3];
            const int nTb = old.n[(edge + 1) % 3], nTc = old.n[(edge + 2) % 3];
            const int ui = old.n[edge];
            const int t2 = int(t.size());
            t[size_t(ti)] = Tri{{a, b, pi}, {-1, t2, nTc}};
            t.push_back(Tri{{a, pi, c}, {-1, nTb, ti}});
            relink(nTb, ti, t2);
            stack = {{ti, 2}, {t2, 1}};
            if (ui >= 0) {
                const Tri u = t[size_t(ui)];
                int j = 0;
                while (j < 3 && u.n[j] != ti)
                    ++j;
                const int d = u.v[j]; // u = (d, c, b)
                const int nUb = u.n[(j + 2) % 3], nUc = u.n[(j + 1) % 3];
                const int u2 = int(t.size());
                t[size_t(ui)] = Tri{{d, c, pi}, {t2, u2, nUb}};
                t.push_back(Tri{{d, pi, b}, {ti, nUc, ui}});
                relink(nUc, ui, u2);
                t[size_t(ti)].n[0] = u2;
                t[size_t(t2)].n[0] = ui;
                stack.push_back({ui, 2});
                stack.push_back({u2, 1});
            }
        }
        legalize(stack);
        return true;
    }
};

} // namespace

std::vector<std::array<int, 3>> delaunay(const std::vector<P3>& pts)
{
    std::vector<std::array<int, 3>> out;
    const size_t n = pts.size();
    if (n < 3)
        return out;
    double x0 = 1e300, y0 = 1e300, x1 = -1e300, y1 = -1e300;
    for (const P3& q : pts) {
        x0 = std::min(x0, q.x);
        y0 = std::min(y0, q.y);
        x1 = std::max(x1, q.x);
        y1 = std::max(y1, q.y);
    }
    const double cx = (x0 + x1) / 2, cy = (y0 + y1) / 2, size = std::max({x1 - x0, y1 - y0, 1e-6});
    Triangulator tr;
    tr.p.reserve(n + 3);
    for (const P3& q : pts)
        tr.p.push_back({q.x - cx, q.y - cy});
    // Triângulo envolvente bem grande.
    const double big = size * 1000.0;
    tr.p.push_back({-big, -big});
    tr.p.push_back({big, -big});
    tr.p.push_back({0, big});
    const int s0 = int(n), s1 = int(n) + 1, s2 = int(n) + 2;
    tr.t.push_back(Tri{{s0, s1, s2}, {-1, -1, -1}});
    tr.t.reserve(2 * n + 8);
    // Ordem de inserção: faixas em zigue-zague (pontos vizinhos seguidos, a busca anda pouco).
    std::vector<int> order(n);
    std::iota(order.begin(), order.end(), 0);
    const int strips = std::max(1, int(std::sqrt(double(n) / 4.0)));
    auto strip = [&](int i) { return std::min(strips - 1, int((pts[size_t(i)].y - y0) / size * strips)); };
    std::sort(order.begin(), order.end(), [&](int a, int b) {
        const int sa = strip(a), sb = strip(b);
        if (sa != sb)
            return sa < sb;
        return (sa % 2 == 0) ? pts[size_t(a)].x < pts[size_t(b)].x : pts[size_t(a)].x > pts[size_t(b)].x;
    });
    const double eps = size * 1e-12;
    for (int i : order)
        tr.insert(i, std::max(eps, 1e-9));
    for (const Tri& t : tr.t) {
        if (t.v[0] >= int(n) || t.v[1] >= int(n) || t.v[2] >= int(n))
            continue;
        if (tr.orient(t.v[0], t.v[1], t.v[2]) <= 0)
            continue;
        out.push_back({t.v[0], t.v[1], t.v[2]});
    }
    return out;
}

void dropLongTriangles(const std::vector<P3>& pts, std::vector<std::array<int, 3>>& tris, double maxEdge)
{
    if (maxEdge <= 0)
        return;
    auto len = [&](int a, int b) { return std::hypot(pts[size_t(a)].x - pts[size_t(b)].x, pts[size_t(a)].y - pts[size_t(b)].y); };
    tris.erase(std::remove_if(tris.begin(), tris.end(),
                              [&](const std::array<int, 3>& t) { return len(t[0], t[1]) > maxEdge || len(t[1], t[2]) > maxEdge || len(t[2], t[0]) > maxEdge; }),
               tris.end());
}

bool Mesh::elevation(double x, double y, double& z) const
{
    for (const auto& t : tris) {
        const P3 &a = pts[size_t(t[0])], &b = pts[size_t(t[1])], &c = pts[size_t(t[2])];
        const double d = (b.y - c.y) * (a.x - c.x) + (c.x - b.x) * (a.y - c.y);
        if (std::abs(d) < 1e-15)
            continue;
        const double l1 = ((b.y - c.y) * (x - c.x) + (c.x - b.x) * (y - c.y)) / d;
        const double l2 = ((c.y - a.y) * (x - c.x) + (a.x - c.x) * (y - c.y)) / d;
        const double l3 = 1 - l1 - l2;
        if (l1 >= -1e-9 && l2 >= -1e-9 && l3 >= -1e-9) {
            z = l1 * a.z + l2 * b.z + l3 * c.z;
            return true;
        }
    }
    return false;
}

QByteArray surfaceXml(const Mesh& m)
{
    QDomDocument doc;
    doc.setContent(emptyItem(QStringLiteral("Surfaces")));
    QDomElement col = collection(doc);
    QDomElement sf = child(doc, col, QStringLiteral("Surface"));
    sf.setAttribute(QStringLiteral("name"), m.name);
    if (!m.desc.isEmpty())
        sf.setAttribute(QStringLiteral("desc"), m.desc);
    // Opções de construção (para EDITSURFACE refazer): no Feature do próprio LandXML.
    QDomElement feat = child(doc, sf, QStringLiteral("Feature"));
    feat.setAttribute(QStringLiteral("code"), QStringLiteral("InfoModelBuild"));
    auto prop = [&](const QString& label, double v) {
        QDomElement p = child(doc, feat, QStringLiteral("Property"));
        p.setAttribute(QStringLiteral("label"), label);
        p.setAttribute(QStringLiteral("value"), QString::number(v, 'g', 10));
    };
    prop(QStringLiteral("maxEdge"), m.maxEdge);
    prop(QStringLiteral("minorInterval"), m.minorInterval);
    prop(QStringLiteral("majorInterval"), m.majorInterval);
    QDomElement def = child(doc, sf, QStringLiteral("Definition"));
    def.setAttribute(QStringLiteral("surfType"), QStringLiteral("TIN"));
    double lo = 1e300, hi = -1e300;
    for (const P3& p : m.pts) {
        lo = std::min(lo, p.z);
        hi = std::max(hi, p.z);
    }
    if (!m.pts.empty()) {
        def.setAttribute(QStringLiteral("elevMin"), n4(lo));
        def.setAttribute(QStringLiteral("elevMax"), n4(hi));
    }
    QDomElement pnts = child(doc, def, QStringLiteral("Pnts"));
    // Só os pontos usados pelos triângulos (ids a partir de 1, como o Civil 3D).
    std::vector<int> id(m.pts.size(), 0);
    int next = 0;
    for (const auto& t : m.tris)
        for (int v : t)
            if (!id[size_t(v)])
                id[size_t(v)] = ++next;
    std::vector<int> byId(size_t(next) + 1);
    for (size_t i = 0; i < id.size(); ++i)
        if (id[i])
            byId[size_t(id[i])] = int(i);
    for (int k = 1; k <= next; ++k) {
        const P3& p = m.pts[size_t(byId[size_t(k)])];
        QDomElement e = child(doc, pnts, QStringLiteral("P"), n4(p.y) + QLatin1Char(' ') + n4(p.x) + QLatin1Char(' ') + n4(p.z));
        e.setAttribute(QStringLiteral("id"), k);
    }
    QDomElement faces = child(doc, def, QStringLiteral("Faces"));
    for (const auto& t : m.tris)
        child(doc, faces, QStringLiteral("F"), QStringLiteral("%1 %2 %3").arg(id[size_t(t[0])]).arg(id[size_t(t[1])]).arg(id[size_t(t[2])]));
    return doc.toByteArray(1);
}

bool surfaceOf(const QByteArray& xml, Mesh& m)
{
    QDomDocument doc;
    if (!doc.setContent(xml))
        return false;
    const QDomElement col = collection(doc);
    if (col.tagName() != QLatin1String("Surfaces"))
        return false;
    const QDomElement sf = col.firstChildElement(QStringLiteral("Surface"));
    m = Mesh();
    m.name = sf.attribute(QStringLiteral("name"));
    m.desc = sf.attribute(QStringLiteral("desc"));
    for (QDomElement f = sf.firstChildElement(QStringLiteral("Feature")); !f.isNull(); f = f.nextSiblingElement(QStringLiteral("Feature")))
        if (f.attribute(QStringLiteral("code")) == QLatin1String("InfoModelBuild"))
            for (QDomElement p = f.firstChildElement(QStringLiteral("Property")); !p.isNull(); p = p.nextSiblingElement(QStringLiteral("Property"))) {
                const QString l = p.attribute(QStringLiteral("label"));
                const double v = p.attribute(QStringLiteral("value")).toDouble();
                if (l == QLatin1String("maxEdge"))
                    m.maxEdge = v;
                else if (l == QLatin1String("minorInterval"))
                    m.minorInterval = v;
                else if (l == QLatin1String("majorInterval"))
                    m.majorInterval = v;
            }
    const QDomElement def = sf.firstChildElement(QStringLiteral("Definition"));
    std::unordered_map<QString, int> index;
    for (QDomElement p = def.firstChildElement(QStringLiteral("Pnts")).firstChildElement(QStringLiteral("P")); !p.isNull();
         p = p.nextSiblingElement(QStringLiteral("P"))) {
        const std::vector<double> v = numbers(p.text());
        if (v.size() < 3)
            continue;
        index[p.attribute(QStringLiteral("id"))] = int(m.pts.size());
        m.pts.push_back({v[1], v[0], v[2]});
    }
    for (QDomElement f = def.firstChildElement(QStringLiteral("Faces")).firstChildElement(QStringLiteral("F")); !f.isNull();
         f = f.nextSiblingElement(QStringLiteral("F"))) {
        if (f.attribute(QStringLiteral("i")) == QLatin1String("1"))
            continue;
        const QStringList ids = f.text().split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
        if (ids.size() < 3)
            continue;
        std::array<int, 3> t{};
        bool ok = true;
        for (int k = 0; k < 3 && ok; ++k) {
            const auto it = index.find(ids[k]);
            ok = it != index.end();
            if (ok)
                t[size_t(k)] = it->second;
        }
        if (ok)
            m.tris.push_back(t);
    }
    return true;
}

Mesh buildSurface(const QString& name, const std::vector<P3>& pts, double maxEdge)
{
    Mesh m;
    m.name = name;
    m.pts = pts;
    m.maxEdge = maxEdge;
    m.tris = delaunay(m.pts);
    dropLongTriangles(m.pts, m.tris, maxEdge);
    return m;
}

// ---------------------------------------------------------------- Alinhamentos

double Element::sweep() const
{
    if (!curve)
        return 0;
    const double a0 = std::atan2(s.y - c.y, s.x - c.x), a1 = std::atan2(e.y - c.y, e.x - c.x);
    double d = cw ? a0 - a1 : a1 - a0;
    while (d < 0)
        d += 2 * kPi;
    while (d >= 2 * kPi)
        d -= 2 * kPi;
    return d;
}

double Element::length() const { return curve ? r * sweep() : distance(s, e); }

WorldPoint Element::pi() const
{
    if (!curve)
        return s;
    const double t = r * std::tan(sweep() / 2);
    // Direção da tangente no início: perpendicular ao raio, no sentido da curva.
    const WorldPoint rad = unit(s - c);
    const WorldPoint tan = cw ? WorldPoint{rad.y, -rad.x} : WorldPoint{-rad.y, rad.x};
    return s + tan * t;
}

double Alignment::length() const
{
    double l = 0;
    for (const Element& e : elems)
        l += e.length();
    return l;
}

bool Alignment::pointAt(double sta, WorldPoint& p, double* dir) const
{
    double along = sta - staStart;
    if (elems.empty() || along < -1e-6 || along > length() + 1e-6)
        return false;
    for (size_t i = 0; i < elems.size(); ++i) {
        const Element& e = elems[i];
        const double L = e.length();
        if (along > L + 1e-9 && i + 1 < elems.size()) {
            along -= L;
            continue;
        }
        along = std::clamp(along, 0.0, L);
        if (!e.curve) {
            const WorldPoint d = unit(e.e - e.s);
            p = e.s + d * along;
            if (dir)
                *dir = std::atan2(d.y, d.x);
        } else {
            const double a0 = std::atan2(e.s.y - e.c.y, e.s.x - e.c.x);
            const double a = a0 + (e.cw ? -1 : 1) * along / e.r;
            p = {e.c.x + e.r * std::cos(a), e.c.y + e.r * std::sin(a)};
            if (dir)
                *dir = a + (e.cw ? -kPi / 2 : kPi / 2);
        }
        return true;
    }
    return false;
}

bool Alignment::stationOffset(const WorldPoint& p, double& sta, double& off) const
{
    double best = 1e300, start = 0;
    bool found = false;
    for (const Element& e : elems) {
        const double L = e.length();
        double along = 0, o = 0;
        if (!e.curve) {
            const WorldPoint d = unit(e.e - e.s);
            along = std::clamp(dot(p - e.s, d), 0.0, L);
            const WorldPoint q = e.s + d * along;
            o = cross(d, p - q) * -1; // direita positiva
            const double dd = distance(p, q);
            if (dd < best) {
                best = dd;
                sta = staStart + start + along;
                off = dd * (o >= 0 ? 1 : -1);
                found = true;
            }
        } else {
            const double a0 = std::atan2(e.s.y - e.c.y, e.s.x - e.c.x);
            const double ap = std::atan2(p.y - e.c.y, p.x - e.c.x);
            double d = e.cw ? a0 - ap : ap - a0;
            while (d < 0)
                d += 2 * kPi;
            while (d >= 2 * kPi)
                d -= 2 * kPi;
            const double sw = e.sweep();
            if (d > sw) // fora do arco: a ponta mais perto
                d = (d - sw < 2 * kPi - d) ? sw : 0;
            along = d * e.r;
            const double a = a0 + (e.cw ? -1 : 1) * d;
            const WorldPoint q{e.c.x + e.r * std::cos(a), e.c.y + e.r * std::sin(a)};
            const double dd = distance(p, q);
            const double rp = distance(p, e.c);
            // Curva à esquerda (anti-horária): o centro fica à esquerda; fora do raio = direita.
            const double side = e.cw ? (rp < e.r ? 1 : -1) : (rp > e.r ? 1 : -1);
            if (dd < best) {
                best = dd;
                sta = staStart + start + along;
                off = dd * side;
                found = true;
            }
        }
        start += L;
    }
    return found;
}

std::vector<Element> fromPolyline(const std::vector<WorldPoint>& pts, const std::vector<double>& bulges)
{
    std::vector<Element> out;
    for (size_t i = 0; i + 1 < pts.size(); ++i) {
        const WorldPoint a = pts[i], b = pts[i + 1];
        if (distance(a, b) < 1e-9)
            continue;
        const double bulge = i < bulges.size() ? bulges[i] : 0.0;
        Element e;
        e.s = a;
        e.e = b;
        if (std::abs(bulge) > 1e-9) {
            const double d = distance(a, b);
            const double rs = d * (1 + bulge * bulge) / (4 * bulge);
            const double offset = d * (1 - bulge * bulge) / (4 * bulge);
            const WorldPoint u = unit(b - a), left{-u.y, u.x};
            e.curve = true;
            e.c = (a + b) * 0.5 + left * offset;
            e.r = std::abs(rs);
            e.cw = bulge < 0;
        }
        out.push_back(e);
    }
    return out;
}

std::vector<Element> fromPIs(const std::vector<WorldPoint>& pis, const std::vector<double>& radiiIn, QStringList* warnings)
{
    std::vector<Element> out;
    std::vector<WorldPoint> v;
    for (const WorldPoint& p : pis)
        if (v.empty() || distance(v.back(), p) > 1e-6)
            v.push_back(p);
    if (v.size() < 2)
        return out;
    const size_t n = v.size();
    std::vector<double> R(n, 0.0), T(n, 0.0), delta(n, 0.0);
    std::vector<int> turn(n, 0);
    for (size_t i = 1; i + 1 < n; ++i) {
        const WorldPoint din = unit(v[i] - v[i - 1]), dout = unit(v[i + 1] - v[i]);
        delta[i] = std::acos(std::clamp(dot(din, dout), -1.0, 1.0));
        turn[i] = cross(din, dout) > 0 ? 1 : -1;
        R[i] = i < radiiIn.size() ? radiiIn[i] : 0.0;
        if (delta[i] < 1e-7 || delta[i] > kPi - 1e-6)
            R[i] = 0;
        T[i] = R[i] > 0 ? R[i] * std::tan(delta[i] / 2) : 0.0;
    }
    // As tangentes de duas curvas seguidas têm de caber no trecho entre os PIs.
    for (size_t i = 0; i + 1 < n; ++i) {
        const double leg = distance(v[i], v[i + 1]);
        const double need = T[i] + T[i + 1];
        if (need > leg + 1e-9) {
            const double k = leg / need;
            for (size_t j : {i, i + 1})
                if (T[j] > 0) {
                    const double r0 = R[j];
                    T[j] *= k;
                    R[j] = T[j] / std::tan(delta[j] / 2);
                    if (warnings)
                        *warnings << QStringLiteral("PI %1: R %2 -> %3").arg(j + 1).arg(r0, 0, 'f', 2).arg(R[j], 0, 'f', 2);
                }
        }
    }
    WorldPoint cur = v[0];
    for (size_t i = 1; i + 1 < n; ++i) {
        if (T[i] <= 0)
            continue;
        const WorldPoint din = unit(v[i] - v[i - 1]), dout = unit(v[i + 1] - v[i]);
        const WorldPoint pc = v[i] - din * T[i], pt = v[i] + dout * T[i];
        if (distance(cur, pc) > 1e-6)
            out.push_back({false, cur, pc, {}, 0, false});
        const WorldPoint left{-din.y, din.x};
        Element c;
        c.curve = true;
        c.s = pc;
        c.e = pt;
        c.r = R[i];
        c.cw = turn[i] < 0;
        c.c = pc + left * (R[i] * turn[i]);
        out.push_back(c);
        cur = pt;
    }
    if (distance(cur, v.back()) > 1e-6)
        out.push_back({false, cur, v.back(), {}, 0, false});
    return out;
}

bool offsetElements(const std::vector<Element>& in, double offset, std::vector<Element>& out)
{
    out.clear();
    for (const Element& e : in) {
        Element o = e;
        if (!e.curve) {
            const WorldPoint d = unit(e.e - e.s), right{d.y, -d.x};
            o.s = e.s + right * offset;
            o.e = e.e + right * offset;
        } else {
            // Anti-horária: o centro fica à esquerda, à direita o raio cresce.
            const double r = e.cw ? e.r - offset : e.r + offset;
            if (r <= 1e-6)
                return false;
            o.r = r;
            o.s = e.c + unit(e.s - e.c) * r;
            o.e = e.c + unit(e.e - e.c) * r;
        }
        out.push_back(o);
    }
    return true;
}

void writeCoordGeom(QDomDocument& doc, QDomElement cg, const std::vector<Element>& elems)
{
    for (const Element& e : elems) {
        const double dir0 = std::atan2(e.e.y - e.s.y, e.e.x - e.s.x);
        if (!e.curve) {
            QDomElement l = child(doc, cg, QStringLiteral("Line"));
            l.setAttribute(QStringLiteral("length"), n6(e.length()));
            l.setAttribute(QStringLiteral("dir"), n6(dir0 * 180 / kPi));
            child(doc, l, QStringLiteral("Start"), ne(e.s));
            child(doc, l, QStringLiteral("End"), ne(e.e));
        } else {
            QDomElement c = child(doc, cg, QStringLiteral("Curve"));
            c.setAttribute(QStringLiteral("rot"), e.cw ? QStringLiteral("cw") : QStringLiteral("ccw"));
            c.setAttribute(QStringLiteral("crvType"), QStringLiteral("arc"));
            c.setAttribute(QStringLiteral("radius"), n6(e.r));
            c.setAttribute(QStringLiteral("length"), n6(e.length()));
            c.setAttribute(QStringLiteral("delta"), n6(e.sweep() * 180 / kPi));
            child(doc, c, QStringLiteral("Start"), ne(e.s));
            child(doc, c, QStringLiteral("Center"), ne(e.c));
            child(doc, c, QStringLiteral("End"), ne(e.e));
            child(doc, c, QStringLiteral("PI"), ne(e.pi()));
        }
    }
}

QByteArray alignmentXml(const Alignment& a)
{
    QDomDocument doc;
    doc.setContent(emptyItem(QStringLiteral("Alignments")));
    QDomElement col = collection(doc);
    QDomElement al = child(doc, col, QStringLiteral("Alignment"));
    al.setAttribute(QStringLiteral("name"), a.name);
    if (!a.desc.isEmpty())
        al.setAttribute(QStringLiteral("desc"), a.desc);
    al.setAttribute(QStringLiteral("length"), n6(a.length()));
    al.setAttribute(QStringLiteral("staStart"), n6(a.staStart));
    writeCoordGeom(doc, child(doc, al, QStringLiteral("CoordGeom")), a.elems);
    return doc.toByteArray(1);
}

QByteArray alignmentXml(const Alignment& a, const QByteArray& keepProfilesFrom)
{
    QDomDocument doc, old;
    if (!doc.setContent(alignmentXml(a)) || !old.setContent(keepProfilesFrom))
        return alignmentXml(a);
    QDomElement al = collection(doc).firstChildElement(QStringLiteral("Alignment"));
    const QDomElement oldAl = collection(old).firstChildElement(QStringLiteral("Alignment"));
    for (QDomElement p = oldAl.firstChildElement(QStringLiteral("Profile")); !p.isNull(); p = p.nextSiblingElement(QStringLiteral("Profile")))
        al.appendChild(doc.importNode(p, true));
    return doc.toByteArray(1);
}

void alignmentPIs(const Alignment& a, std::vector<WorldPoint>& pis, std::vector<double>& radii)
{
    pis.clear();
    radii.clear();
    if (a.elems.empty())
        return;
    pis.push_back(a.elems.front().s);
    radii.push_back(0);
    for (size_t i = 0; i < a.elems.size(); ++i) {
        const Element& e = a.elems[i];
        if (e.curve) {
            pis.push_back(e.pi());
            radii.push_back(e.r);
        } else if (i + 1 < a.elems.size() && !a.elems[i + 1].curve) {
            pis.push_back(e.e); // duas retas seguidas: PI sem curva
            radii.push_back(0);
        }
    }
    pis.push_back(a.elems.back().e);
    radii.push_back(0);
}

bool alignmentOf(const QByteArray& xml, Alignment& a)
{
    QDomDocument doc;
    if (!doc.setContent(xml))
        return false;
    const QDomElement col = collection(doc);
    const QDomElement al = col.firstChildElement(QStringLiteral("Alignment"));
    if (col.tagName() != QLatin1String("Alignments") || al.isNull())
        return false;
    a = Alignment();
    a.name = al.attribute(QStringLiteral("name"));
    a.desc = al.attribute(QStringLiteral("desc"));
    a.staStart = al.attribute(QStringLiteral("staStart")).toDouble();
    for (QDomElement c = al.firstChildElement(QStringLiteral("CoordGeom")).firstChildElement(); !c.isNull(); c = c.nextSiblingElement()) {
        Element e;
        if (!readNE(c.firstChildElement(QStringLiteral("Start")), e.s) || !readNE(c.firstChildElement(QStringLiteral("End")), e.e))
            continue;
        if (c.tagName() == QLatin1String("Curve") && readNE(c.firstChildElement(QStringLiteral("Center")), e.c)) {
            e.curve = true;
            e.cw = c.attribute(QStringLiteral("rot")).compare(QLatin1String("cw"), Qt::CaseInsensitive) == 0;
            e.r = c.hasAttribute(QStringLiteral("radius")) ? c.attribute(QStringLiteral("radius")).toDouble() : distance(e.s, e.c);
            if (e.r <= 0)
                e.r = distance(e.s, e.c);
        }
        // Espiral: por enquanto como reta da ponta à ponta.
        a.elems.push_back(e);
    }
    return !a.elems.empty();
}

// ---------------------------------------------------------------- Perfis

namespace {
// Índice simples dos triângulos por células (cota de muitos pontos).
struct MeshIndex
{
    const Mesh& m;
    double x0 = 0, y0 = 0, cell = 1;
    int nx = 1, ny = 1;
    std::vector<std::vector<int>> cells;
    explicit MeshIndex(const Mesh& mesh) : m(mesh)
    {
        if (m.tris.empty())
            return;
        double x1 = -1e300, y1 = -1e300;
        x0 = y0 = 1e300;
        for (const P3& p : m.pts) {
            x0 = std::min(x0, p.x);
            y0 = std::min(y0, p.y);
            x1 = std::max(x1, p.x);
            y1 = std::max(y1, p.y);
        }
        const double area = std::max((x1 - x0) * (y1 - y0), 1e-6);
        cell = std::max(std::sqrt(area / double(m.tris.size())) * 2, 1e-3);
        nx = std::max(1, int((x1 - x0) / cell) + 1);
        ny = std::max(1, int((y1 - y0) / cell) + 1);
        cells.resize(size_t(nx) * size_t(ny));
        for (size_t i = 0; i < m.tris.size(); ++i) {
            double a = 1e300, b = 1e300, c = -1e300, d = -1e300;
            for (int v : m.tris[i]) {
                a = std::min(a, m.pts[size_t(v)].x);
                b = std::min(b, m.pts[size_t(v)].y);
                c = std::max(c, m.pts[size_t(v)].x);
                d = std::max(d, m.pts[size_t(v)].y);
            }
            for (int iy = std::clamp(int((b - y0) / cell), 0, ny - 1); iy <= std::clamp(int((d - y0) / cell), 0, ny - 1); ++iy)
                for (int ix = std::clamp(int((a - x0) / cell), 0, nx - 1); ix <= std::clamp(int((c - x0) / cell), 0, nx - 1); ++ix)
                    cells[size_t(iy) * size_t(nx) + size_t(ix)].push_back(int(i));
        }
    }
    bool z(double x, double y, double& out) const
    {
        if (cells.empty())
            return false;
        const int ix = int((x - x0) / cell), iy = int((y - y0) / cell);
        if (ix < 0 || iy < 0 || ix >= nx || iy >= ny)
            return false;
        for (int i : cells[size_t(iy) * size_t(nx) + size_t(ix)]) {
            const auto& t = m.tris[size_t(i)];
            const P3 &a = m.pts[size_t(t[0])], &b = m.pts[size_t(t[1])], &c = m.pts[size_t(t[2])];
            const double d = (b.y - c.y) * (a.x - c.x) + (c.x - b.x) * (a.y - c.y);
            if (std::abs(d) < 1e-15)
                continue;
            const double l1 = ((b.y - c.y) * (x - c.x) + (c.x - b.x) * (y - c.y)) / d;
            const double l2 = ((c.y - a.y) * (x - c.x) + (a.x - c.x) * (y - c.y)) / d;
            const double l3 = 1 - l1 - l2;
            if (l1 >= -1e-9 && l2 >= -1e-9 && l3 >= -1e-9) {
                out = l1 * a.z + l2 * b.z + l3 * c.z;
                return true;
            }
        }
        return false;
    }
};
} // namespace

std::vector<std::pair<double, double>> sampleSurface(const Alignment& a, const Mesh& m, double step)
{
    std::vector<std::pair<double, double>> raw;
    const MeshIndex idx(m);
    const double L = a.length();
    if (L <= 0 || step <= 0)
        return raw;
    std::vector<double> stations;
    for (double s = 0; s < L; s += step)
        stations.push_back(s);
    double acc = 0;
    for (const Element& e : a.elems) {
        stations.push_back(acc);
        acc += e.length();
    }
    stations.push_back(L);
    std::sort(stations.begin(), stations.end());
    for (double s : stations) {
        WorldPoint p;
        double z = 0;
        if (a.pointAt(a.staStart + s, p) && idx.z(p.x, p.y, z))
            if (raw.empty() || a.staStart + s - raw.back().first > 1e-6)
                raw.push_back({a.staStart + s, z});
    }
    // Um ponto a cada step (sem simplificar): falhas na superfície aparecem como saltos de estaca.
    return raw;
}

namespace {
QDomElement profileElement(QDomDocument& doc, QDomElement al, const QString& childTag, const QString& name)
{
    // Um <Profile> por alinhamento (como o Civil 3D exporta); troca o filho com o mesmo nome.
    QDomElement prof = al.firstChildElement(QStringLiteral("Profile"));
    if (prof.isNull()) {
        prof = doc.createElement(QStringLiteral("Profile"));
        prof.setAttribute(QStringLiteral("name"), al.attribute(QStringLiteral("name")));
        al.appendChild(prof);
    }
    for (QDomElement p = al.firstChildElement(QStringLiteral("Profile")); !p.isNull(); p = p.nextSiblingElement(QStringLiteral("Profile")))
        for (QDomElement c = p.firstChildElement(childTag); !c.isNull(); c = c.nextSiblingElement(childTag))
            if (c.attribute(QStringLiteral("name")).compare(name, Qt::CaseInsensitive) == 0) {
                QDomElement fresh = doc.createElement(childTag);
                p.replaceChild(fresh, c);
                fresh.setAttribute(QStringLiteral("name"), name);
                return fresh;
            }
    QDomElement fresh = doc.createElement(childTag);
    fresh.setAttribute(QStringLiteral("name"), name);
    prof.appendChild(fresh);
    return fresh;
}
} // namespace

QByteArray withSurfaceProfile(const QByteArray& alignXml, const QString& name, const QString& surface, const std::vector<std::pair<double, double>>& pts)
{
    QDomDocument doc;
    if (!doc.setContent(alignXml))
        return alignXml;
    QDomElement al = collection(doc).firstChildElement(QStringLiteral("Alignment"));
    QDomElement ps = profileElement(doc, al, QStringLiteral("ProfSurf"), name);
    if (!surface.isEmpty())
        ps.setAttribute(QStringLiteral("desc"), surface);
    QStringList v;
    for (const auto& [s, z] : pts)
        v << n4(s) << n4(z);
    child(doc, ps, QStringLiteral("PntList2D"), v.join(QLatin1Char(' ')));
    return doc.toByteArray(1);
}

QByteArray withDesignProfile(const QByteArray& alignXml, const QString& name, const std::vector<Pvi>& pvisIn)
{
    QDomDocument doc;
    if (!doc.setContent(alignXml))
        return alignXml;
    QDomElement al = collection(doc).firstChildElement(QStringLiteral("Alignment"));
    QDomElement pa = profileElement(doc, al, QStringLiteral("ProfAlign"), name);
    std::vector<Pvi> pvis = pvisIn;
    std::sort(pvis.begin(), pvis.end(), [](const Pvi& a, const Pvi& b) { return a.sta < b.sta; });
    for (size_t i = 0; i < pvis.size(); ++i) {
        const bool curve = i > 0 && i + 1 < pvis.size() && pvis[i].len > 0;
        QDomElement e = child(doc, pa, curve ? QStringLiteral("ParaCurve") : QStringLiteral("PVI"), n4(pvis[i].sta) + QLatin1Char(' ') + n4(pvis[i].z));
        if (curve)
            e.setAttribute(QStringLiteral("length"), n4(pvis[i].len));
    }
    return doc.toByteArray(1);
}

Profiles profilesOf(const QByteArray& alignXml)
{
    Profiles out;
    QDomDocument doc;
    if (!doc.setContent(alignXml))
        return out;
    const QDomElement al = collection(doc).firstChildElement(QStringLiteral("Alignment"));
    for (QDomElement p = al.firstChildElement(QStringLiteral("Profile")); !p.isNull(); p = p.nextSiblingElement(QStringLiteral("Profile"))) {
        for (QDomElement s = p.firstChildElement(QStringLiteral("ProfSurf")); !s.isNull(); s = s.nextSiblingElement(QStringLiteral("ProfSurf"))) {
            const std::vector<double> v = numbers(s.firstChildElement(QStringLiteral("PntList2D")).text());
            auto& list = out.surface[s.attribute(QStringLiteral("name"))];
            out.surfaceName[s.attribute(QStringLiteral("name"))] = s.attribute(QStringLiteral("desc"));
            for (size_t i = 0; i + 1 < v.size(); i += 2)
                list.push_back({v[i], v[i + 1]});
        }
        for (QDomElement d = p.firstChildElement(QStringLiteral("ProfAlign")); !d.isNull(); d = d.nextSiblingElement(QStringLiteral("ProfAlign"))) {
            auto& list = out.design[d.attribute(QStringLiteral("name"))];
            for (QDomElement v = d.firstChildElement(); !v.isNull(); v = v.nextSiblingElement()) {
                const std::vector<double> sv = numbers(v.text());
                if (sv.size() >= 2)
                    list.push_back({sv[0], sv[1], v.attribute(QStringLiteral("length")).toDouble()});
            }
            std::sort(list.begin(), list.end(), [](const Pvi& a, const Pvi& b) { return a.sta < b.sta; });
        }
    }
    return out;
}

double gradeElevation(const std::vector<Pvi>& v, double s)
{
    if (v.empty())
        return 0.0;
    if (v.size() == 1 || s <= v.front().sta)
        return v.front().z;
    if (s >= v.back().sta)
        return v.back().z;
    auto grade = [&](size_t i) { return (v[i + 1].z - v[i].z) / std::max(v[i + 1].sta - v[i].sta, 1e-9); };
    for (size_t i = 1; i + 1 < v.size(); ++i) {
        const double L = v[i].len;
        if (L > 0 && std::abs(s - v[i].sta) <= L / 2) {
            const double g1 = grade(i - 1), g2 = grade(i), x = s - (v[i].sta - L / 2);
            return v[i].z - g1 * L / 2 + g1 * x + (g2 - g1) / (2 * L) * x * x;
        }
    }
    size_t i = 0;
    while (i + 2 < v.size() && s > v[i + 1].sta)
        ++i;
    return v[i].z + grade(i) * (s - v[i].sta);
}

QByteArray profileViewXml(const ProfileView& v)
{
    QDomDocument doc;
    doc.setContent(emptyItem(QStringLiteral("InfoModelProfileViews"), v.name));
    QDomElement col = collection(doc);
    QDomElement e = child(doc, col, QStringLiteral("ProfileView"));
    e.setAttribute(QStringLiteral("name"), v.name);
    e.setAttribute(QStringLiteral("alignment"), v.alignmentFile);
    e.setAttribute(QStringLiteral("x"), n4(v.origin.x));
    e.setAttribute(QStringLiteral("y"), n4(v.origin.y));
    e.setAttribute(QStringLiteral("staStart"), n4(v.staStart));
    e.setAttribute(QStringLiteral("staEnd"), n4(v.staEnd));
    e.setAttribute(QStringLiteral("zBase"), n4(v.zBase));
    e.setAttribute(QStringLiteral("zTop"), n4(v.zTop));
    e.setAttribute(QStringLiteral("vexag"), QString::number(v.vexag, 'g', 6));
    return doc.toByteArray(1);
}

bool profileViewOf(const QByteArray& xml, ProfileView& v)
{
    QDomDocument doc;
    if (!doc.setContent(xml))
        return false;
    const QDomElement col = collection(doc);
    const QDomElement e = col.firstChildElement(QStringLiteral("ProfileView"));
    if (col.tagName() != QLatin1String("InfoModelProfileViews") || e.isNull())
        return false;
    v.name = e.attribute(QStringLiteral("name"));
    v.alignmentFile = e.attribute(QStringLiteral("alignment"));
    v.origin = {e.attribute(QStringLiteral("x")).toDouble(), e.attribute(QStringLiteral("y")).toDouble()};
    v.staStart = e.attribute(QStringLiteral("staStart")).toDouble();
    v.staEnd = e.attribute(QStringLiteral("staEnd")).toDouble();
    v.zBase = e.attribute(QStringLiteral("zBase")).toDouble();
    v.zTop = e.attribute(QStringLiteral("zTop")).toDouble();
    v.vexag = e.attribute(QStringLiteral("vexag"), QStringLiteral("10")).toDouble();
    if (v.vexag <= 0)
        v.vexag = 10;
    return true;
}

bool isProfileView(const QByteArray& xml) { return xml.contains("<InfoModelProfileViews"); }

} // namespace civildesign
