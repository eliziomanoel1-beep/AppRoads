#include "Modeler.h"

#include <QCoreApplication>
#include <QStringList>

#include <array>

#include <algorithm>
#include <cmath>
#include <limits>
#include <set>

namespace {

// O AutoCAD grava o SAT no DXF com cada caractere c trocado por 159 - c (o espaço fica).
QString satCode(const QString& s)
{
    QString out = s;
    for (QChar& c : out)
        if (c != QLatin1Char(' ') && c.unicode() < 159 && c.unicode() > 0)
            c = QChar(ushort(159 - c.unicode()));
    return out;
}

QString num(double v)
{
    if (std::abs(v) < 1e-15)
        v = 0.0;
    return QString::number(v, 'g', 17);
}

using M3 = std::array<std::array<double, 3>, 3>;

M3 mul(const M3& x, const M3& y)
{
    M3 r{};
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
            for (int k = 0; k < 3; ++k)
                r[i][j] += x[i][k] * y[k][j];
    return r;
}

} // namespace

QString ModelerEntity::typeName() const
{
    const QString t = dxfType.toUpper();
    if (t == QLatin1String("3DSOLID"))
        return QCoreApplication::translate("Entity", "3D Solid");
    if (t == QLatin1String("REGION"))
        return QCoreApplication::translate("Entity", "Region");
    if (t == QLatin1String("BODY"))
        return QCoreApplication::translate("Entity", "Body");
    return QCoreApplication::translate("Entity", "Surface");
}

void ModelerEntity::segments(std::vector<Segment>& out, double) const
{
    for (const auto& [i, j] : edges)
        if (i >= 0 && j >= 0 && size_t(i) < verts.size() && size_t(j) < verts.size())
            out.push_back({{verts[size_t(i)].x, verts[size_t(i)].y}, {verts[size_t(j)].x, verts[size_t(j)].y}});
}

void ModelerEntity::edges3d(std::vector<std::pair<V3, V3>>& out) const
{
    for (const auto& [i, j] : edges)
        if (i >= 0 && j >= 0 && size_t(i) < verts.size() && size_t(j) < verts.size())
            out.push_back({verts[size_t(i)], verts[size_t(j)]});
}

void ModelerEntity::snapPoints(std::vector<SnapPoint>& out) const
{
    for (const V3& v : verts)
        out.push_back({SnapType::Endpoint, WorldPoint{v.x, v.y}});
}

void ModelerEntity::grips(std::vector<WorldPoint>& out) const
{
    if (verts.empty())
        return;
    // Uma alça no centro (mover), como o grip do sólido no AutoCAD.
    Box b;
    for (const V3& v : verts)
        b.add(WorldPoint{v.x, v.y});
    out.push_back({(b.minX + b.maxX) / 2.0, (b.minY + b.maxY) / 2.0});
}

bool ModelerEntity::moveGrip(int index, const WorldPoint& to)
{
    std::vector<WorldPoint> g;
    grips(g);
    if (index != 0 || g.empty())
        return false;
    move(to.x - g[0].x, to.y - g[0].y);
    return true;
}

double ModelerEntity::zAt(const WorldPoint& p) const
{
    double best = std::numeric_limits<double>::infinity(), z = elevation;
    for (const V3& v : verts) {
        const double d = std::hypot(v.x - p.x, v.y - p.y);
        if (d < best - 1e-12) {
            best = d;
            z = v.z;
        }
    }
    return z;
}

void ModelerEntity::apply(const Affine& t)
{
    const double k = std::sqrt(std::abs(t.determinant()));
    for (std::vector<V3>* list : {&verts, &fverts})
        for (V3& v : *list) {
            const WorldPoint q = t.apply({v.x, v.y});
            v.x = q.x;
            v.y = q.y;
            v.z *= k; // escala uniforme também em Z (como o SCALE do AutoCAD num sólido)
        }
    if (t.determinant() < 0.0) // espelho: os triângulos viram do avesso
        for (auto& tri : tris)
            std::swap(tri[1], tri[2]);
    dz *= k;
    moved = t * moved;
}

void ModelerEntity::move(double dx, double dy) { apply(Affine::translation(dx, dy)); }

void ModelerEntity::rotate(const WorldPoint& c, double angle)
{
    apply(Affine::translation(c.x, c.y) * Affine::rotation(angle) * Affine::translation(-c.x, -c.y));
}

void ModelerEntity::mirror(const WorldPoint& a, const WorldPoint& b)
{
    const double ang = std::atan2(b.y - a.y, b.x - a.x);
    Affine r;
    r.a = std::cos(2 * ang);
    r.b = std::sin(2 * ang);
    r.c = std::sin(2 * ang);
    r.d = -std::cos(2 * ang);
    apply(Affine::translation(a.x, a.y) * r * Affine::translation(-a.x, -a.y));
}

void ModelerEntity::scale(const WorldPoint& c, double f)
{
    apply(Affine::translation(c.x, c.y) * Affine::scaling(f, f) * Affine::translation(-c.x, -c.y));
}

std::vector<std::pair<int, QString>> ModelerEntity::satForSave() const
{
    if (moved.isIdentity() && dz == 0.0)
        return sat;
    // Junta as linhas (código 3 continua a de cima) e decodifica.
    QStringList lines;
    for (const auto& [code, text] : sat) {
        if (code == 3 && !lines.isEmpty())
            lines.last() += satCode(text);
        else
            lines << satCode(text);
    }
    if (lines.size() < 4)
        return sat;
    const int header = 3;
    // Transformação nova: p'' = B p' + d, com B = k Q (Q ortonormal; com espelho, det Q < 0).
    const double k = std::sqrt(std::abs(moved.determinant()));
    if (k <= 0.0)
        return sat;
    const M3 Q{{{moved.a / k, moved.c / k, 0.0}, {moved.b / k, moved.d / k, 0.0}, {0.0, 0.0, 1.0}}};
    const bool reflect = moved.determinant() < 0.0;
    auto compose = [&](M3 A, std::array<double, 3> t, double s) {
        // ACIS: p' = s * (A p) + t, com A = R^T (R gravado por linhas no registro transform).
        const M3 A2 = mul(Q, A);
        const std::array<double, 3> t2 = {k * (Q[0][0] * t[0] + Q[0][1] * t[1] + Q[0][2] * t[2]) + moved.tx,
                                          k * (Q[1][0] * t[0] + Q[1][1] * t[1] + Q[1][2] * t[2]) + moved.ty,
                                          k * t[2] + dz};
        QStringList r{QStringLiteral("transform"), QStringLiteral("$-1"), QStringLiteral("-1")};
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j)
                r << num(A2[j][i]); // R = A^T, por linhas
        r << num(t2[0]) << num(t2[1]) << num(t2[2]) << num(s * k);
        bool identity = true;
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j)
                identity = identity && std::abs(A2[i][j] - (i == j ? 1.0 : 0.0)) < 1e-12;
        bool reflected = reflect;
        r << (identity ? QStringLiteral("no_rotate") : QStringLiteral("rotate"))
          << (reflected ? QStringLiteral("reflect") : QStringLiteral("no_reflect")) << QStringLiteral("no_shear") << QStringLiteral("#");
        return r.join(QLatin1Char(' '));
    };
    const M3 I{{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}};
    int added = 0;
    const int records = int(lines.size()) - header;
    for (int i = header; i < lines.size(); ++i) {
        QStringList tok = lines[i].split(QLatin1Char(' '), Qt::SkipEmptyParts);
        if (tok.isEmpty() || tok[0] != QLatin1String("body"))
            continue;
        // Último ponteiro antes do "#": a transformação do corpo.
        int ptr = -1;
        for (int j = int(tok.size()) - 1; j > 0; --j)
            if (tok[j].startsWith(QLatin1Char('$'))) {
                ptr = j;
                break;
            }
        if (ptr < 0)
            continue;
        const int target = tok[ptr].mid(1).toInt();
        if (target >= 0 && header + target < lines.size()) {
            QStringList tt = lines[header + target].split(QLatin1Char(' '), Qt::SkipEmptyParts);
            if (tt.size() >= 16 && tt[0] == QLatin1String("transform")) {
                M3 R{};
                for (int a = 0; a < 3; ++a)
                    for (int b = 0; b < 3; ++b)
                        R[a][b] = tt[3 + a * 3 + b].toDouble();
                M3 A{};
                for (int a = 0; a < 3; ++a)
                    for (int b = 0; b < 3; ++b)
                        A[a][b] = R[b][a];
                lines[header + target] = compose(A, {tt[12].toDouble(), tt[13].toDouble(), tt[14].toDouble()}, tt[15].toDouble());
                continue;
            }
        }
        // Sem transformação: cria uma no fim e aponta o corpo para ela.
        lines << compose(I, {0.0, 0.0, 0.0}, 1.0);
        tok[ptr] = QStringLiteral("$%1").arg(records + added);
        ++added;
        lines[i] = tok.join(QLatin1Char(' '));
    }
    if (added > 0) {
        QStringList h = lines[0].split(QLatin1Char(' '), Qt::SkipEmptyParts);
        if (h.size() >= 2) {
            h[1] = QString::number(h[1].toInt() + added);
            lines[0] = h.join(QLatin1Char(' '));
        }
    }
    std::vector<std::pair<int, QString>> out;
    for (const QString& l : lines) {
        const QString enc = satCode(l);
        for (int p = 0; p < enc.size(); p += 255)
            out.push_back({p == 0 ? 1 : 3, enc.mid(p, 255)});
        if (enc.isEmpty())
            out.push_back({1, QString()});
    }
    return out;
}

namespace modeler {

namespace {

struct Pair
{
    int code;
    QString value;
};

std::vector<Pair> pairsOf(const QByteArray& dxf)
{
    std::vector<Pair> out;
    const QString text = QString::fromUtf8(dxf);
    const QStringList lines = text.split(QLatin1Char('\n'));
    out.reserve(size_t(lines.size() / 2));
    for (qsizetype i = 0; i + 1 < lines.size(); i += 2) {
        QString v = lines[i + 1];
        if (v.endsWith(QLatin1Char('\r')))
            v.chop(1);
        out.push_back({lines[i].trimmed().toInt(), v});
    }
    return out;
}

} // namespace

bool isModelerType(const QString& n)
{
    static const QStringList types = {QStringLiteral("3DSOLID"), QStringLiteral("REGION"), QStringLiteral("BODY"),
                                      QStringLiteral("SURFACE"), QStringLiteral("EXTRUDEDSURFACE"), QStringLiteral("LOFTEDSURFACE"),
                                      QStringLiteral("REVOLVEDSURFACE"), QStringLiteral("SWEPTSURFACE"), QStringLiteral("PLANESURFACE"),
                                      QStringLiteral("NURBSURFACE")};
    return types.contains(n.trimmed().toUpper());
}

std::map<QString, std::vector<std::pair<int, QString>>> readSat(const QByteArray& dxf)
{
    std::map<QString, std::vector<std::pair<int, QString>>> out;
    const std::vector<Pair> p = pairsOf(dxf);
    for (size_t i = 0; i < p.size(); ++i) {
        if (p[i].code != 0 || !isModelerType(p[i].value))
            continue;
        QString handle;
        std::vector<std::pair<int, QString>> sat;
        bool inModeler = false;
        size_t j = i + 1;
        for (; j < p.size() && p[j].code != 0; ++j) {
            if (p[j].code == 5)
                handle = p[j].value.trimmed().toUpper();
            else if (p[j].code == 100)
                inModeler = p[j].value.trimmed() == QLatin1String("AcDbModelerGeometry");
            else if (inModeler && (p[j].code == 1 || p[j].code == 3))
                sat.push_back({p[j].code, p[j].value});
        }
        if (!handle.isEmpty() && !sat.empty())
            out[handle] = std::move(sat);
        i = j - 1;
    }
    return out;
}

std::map<QString, Mesh> readMeshes(const QByteArray& dxf)
{
    std::map<QString, Mesh> out;
    const std::vector<Pair> p = pairsOf(dxf);
    for (size_t i = 0; i < p.size(); ++i) {
        if (p[i].code != 0 || p[i].value.trimmed() != QLatin1String("MESH"))
            continue;
        size_t j = i + 1;
        size_t end = j;
        while (end < p.size() && p[end].code != 0)
            ++end;
        Mesh m;
        QString source;
        int nVerts = -1;
        bool inSub = false, inXdata = false;
        std::vector<int> faceList;
        int faceCount = -1;
        for (; j < end; ++j) {
            const Pair& g = p[j];
            if (g.code == 100) {
                inSub = g.value.trimmed() == QLatin1String("AcDbSubDMesh");
                continue;
            }
            if (g.code == 1001) {
                inXdata = g.value.trimmed().compare(QLatin1String("APPROADS_SRC"), Qt::CaseInsensitive) == 0;
                continue;
            }
            if (inXdata && g.code == 1000) {
                source = g.value.trimmed().toUpper();
                continue;
            }
            if (!inSub)
                continue;
            if (g.code == 92 && nVerts < 0) {
                nVerts = g.value.trimmed().toInt();
            } else if (g.code == 10 && nVerts > 0 && int(m.verts.size()) < nVerts) {
                ModelerEntity::V3 v;
                v.x = g.value.trimmed().toDouble();
                if (j + 2 < end && p[j + 1].code == 20 && p[j + 2].code == 30) {
                    v.y = p[j + 1].value.trimmed().toDouble();
                    v.z = p[j + 2].value.trimmed().toDouble();
                    j += 2;
                }
                m.verts.push_back(v);
            } else if (g.code == 93 && faceCount < 0) {
                faceCount = g.value.trimmed().toInt();
            } else if (g.code == 90 && faceCount > 0 && int(faceList.size()) < faceCount) {
                faceList.push_back(g.value.trimmed().toInt());
            }
        }
        // Lista das faces: quantidade de vértices, depois os índices. Só ficam as arestas de verdade
        // (borda ou dobra): as que separam faces no mesmo plano somem, como no wireframe do AutoCAD.
        std::map<std::pair<int, int>, std::vector<std::array<double, 3>>> edgeNormals;
        std::vector<std::pair<int, int>> order;
        auto vert = [&](int i) { return (i >= 0 && size_t(i) < m.verts.size()) ? m.verts[size_t(i)] : ModelerEntity::V3{}; };
        for (size_t k = 0; k < faceList.size();) {
            const int n = faceList[k++];
            if (n <= 0 || k + size_t(n) > faceList.size())
                break;
            for (int a = 1; a + 1 < n; ++a)
                m.tris.push_back({faceList[k], faceList[k + size_t(a)], faceList[k + size_t(a) + 1]});
            // Normal da face (Newell).
            std::array<double, 3> nn{0.0, 0.0, 0.0};
            for (int a = 0; a < n; ++a) {
                const ModelerEntity::V3 p0 = vert(faceList[k + size_t(a)]), p1 = vert(faceList[k + size_t((a + 1) % n)]);
                nn[0] += (p0.y - p1.y) * (p0.z + p1.z);
                nn[1] += (p0.z - p1.z) * (p0.x + p1.x);
                nn[2] += (p0.x - p1.x) * (p0.y + p1.y);
            }
            const double len = std::sqrt(nn[0] * nn[0] + nn[1] * nn[1] + nn[2] * nn[2]);
            if (len > 0.0)
                for (double& c : nn)
                    c /= len;
            for (int a = 0; a < n; ++a) {
                int u = faceList[k + size_t(a)], v = faceList[k + size_t((a + 1) % n)];
                if (u > v)
                    std::swap(u, v);
                auto& list = edgeNormals[{u, v}];
                if (list.empty())
                    order.push_back({u, v});
                list.push_back(nn);
            }
            k += size_t(n);
        }
        for (const auto& key : order) {
            const auto& ns = edgeNormals[key];
            bool keep = ns.size() != 2;
            if (!keep) {
                const double dot = ns[0][0] * ns[1][0] + ns[0][1] * ns[1][1] + ns[0][2] * ns[1][2];
                keep = dot < 0.94; // mais de ~20° de dobra
            }
            if (keep)
                m.edges.push_back(key);
        }
        if (!source.isEmpty() && !m.verts.empty())
            out[source] = std::move(m);
        i = end - 1;
    }
    return out;
}

void attach(const std::vector<EntityPtr>& entities, const std::map<QString, std::vector<std::pair<int, QString>>>& sat,
            const std::map<QString, Mesh>& meshes)
{
    for (const EntityPtr& e : entities) {
        if (!e || e->type() != EntityType::Modeler)
            continue;
        auto* m = const_cast<ModelerEntity*>(static_cast<const ModelerEntity*>(e.get())); // recém-lido, ainda fora do documento
        const QString h = m->sourceHandle.toUpper();
        if (m->sat.empty())
            if (auto s = sat.find(h); s != sat.end())
                m->sat = s->second;
        if (auto mesh = meshes.find(h); mesh != meshes.end()) {
            m->verts = mesh->second.verts;
            m->edges = mesh->second.edges;
            if (!m->sat.empty()) { // sem SAT, gravar continua como antes
                m->fverts = mesh->second.verts;
                m->tris = mesh->second.tris;
            }
        }
    }
}

QString converterScript(const QString& satDxf, const QString& meshDxf)
{
    auto lisp = [](QString path) { return path.replace(QLatin1Char('\\'), QLatin1Char('/')); };
    // Para cada sólido: copia, transforma a cópia em malha (MESHSMOOTH) e marca a malha com o handle do sólido.
    return QStringLiteral(
               "(setq apr_ss (ssget \"X\" '((0 . \"3DSOLID,REGION,BODY,*SURFACE\"))))\n"
               "(if apr_ss (command \"_.DXFOUT\" \"%1\" \"_V\" \"2010\" \"16\"))\n"
               "(if apr_ss (progn (regapp \"APPROADS_SRC\") (setq apr_i 0)"
               " (repeat (sslength apr_ss) (setq apr_e (ssname apr_ss apr_i)) (setq apr_h (cdr (assoc 5 (entget apr_e))))"
               " (command \"_.MESHSMOOTH\" apr_e \"\") (setq apr_m (entlast))"
               " (if (= (cdr (assoc 0 (entget apr_m))) \"MESH\") (entmod (append (entget apr_m) (list (list -3 (list \"APPROADS_SRC\" (cons 1000 apr_h)))))))"
               " (setq apr_i (1+ apr_i)))"
               " (command \"_.DXFOUT\" \"%2\" \"16\")))\n")
        .arg(lisp(satDxf), lisp(meshDxf));
}

} // namespace modeler
