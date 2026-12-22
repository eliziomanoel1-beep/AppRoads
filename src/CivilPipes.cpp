#include "CivilPipes.h"

#include "CivilDesign.h"
#include "LandXml.h"

#include <QCoreApplication>
#include <QDomDocument>
#include <QRegularExpression>

#include <algorithm>
#include <cmath>
#include <limits>
#include <set>

namespace pipes {

namespace {

QString tr(const char* s) { return QCoreApplication::translate("pipes", s); }
QString n3(double v) { return QString::number(v, 'f', 3); }
QString n6(double v) { return QString::number(v, 'f', 6); }

std::vector<QDomElement> kids(const QDomElement& e, const QString& tag)
{
    std::vector<QDomElement> out;
    for (QDomElement c = e.firstChildElement(tag); !c.isNull(); c = c.nextSiblingElement(tag))
        out.push_back(c);
    return out;
}

double num(const QDomElement& e, const char* a, double def)
{
    bool ok = false;
    const double v = e.attribute(QString::fromLatin1(a)).toDouble(&ok);
    return ok ? v : def;
}

QString nextName(const QString& prefix, const QStringList& used)
{
    int n = 1;
    const QRegularExpression re(QStringLiteral("^") + QRegularExpression::escape(prefix) + QStringLiteral(" ?(\\d+)$"));
    for (const QString& u : used)
        if (const auto m = re.match(u); m.hasMatch())
            n = std::max(n, m.captured(1).toInt() + 1);
    return prefix + QStringLiteral(" ") + QString::number(n);
}

double factor(const QDomDocument& doc)
{
    const QDomElement units = doc.documentElement().firstChildElement(QStringLiteral("Units"));
    for (QDomElement u = units.firstChildElement(); !u.isNull(); u = u.nextSiblingElement()) {
        const QString d = u.attribute(QStringLiteral("diameterUnit")).toLower();
        if (d == QLatin1String("millimeter"))
            return 0.001;
        if (d == QLatin1String("centimeter"))
            return 0.01;
        if (d == QLatin1String("inch"))
            return 0.0254;
        if (d == QLatin1String("foot"))
            return 0.3048;
    }
    return 1.0;
}

} // namespace

const Structure* Network::structure(const QString& n) const
{
    for (const Structure& s : structs)
        if (s.name == n)
            return &s;
    return nullptr;
}
Structure* Network::structure(const QString& n) { return const_cast<Structure*>(static_cast<const Network*>(this)->structure(n)); }

QString Network::nextStructureName() const
{
    QStringList used;
    for (const Structure& s : structs)
        used << s.name;
    return nextName(QStringLiteral("MH"), used);
}

QString Network::nextPipeName() const
{
    QStringList used;
    for (const Pipe& p : pipes)
        used << p.name;
    return nextName(QStringLiteral("P"), used);
}

QString networkFile(const QString& name) { return civildesign::fileName(QStringLiteral("Pipe Network"), name); }

QStringList materials()
{
    return {QStringLiteral("Concrete"), QStringLiteral("Reinforced Concrete"), QStringLiteral("PVC"), QStringLiteral("HDPE"),
            QStringLiteral("Corrugated Steel"), QStringLiteral("Cast Iron")};
}

QByteArray networkXml(const Network& n)
{
    QDomDocument doc;
    doc.setContent(civildesign::emptyItem(QStringLiteral("PipeNetworks"), QString()));
    QDomElement root = doc.documentElement();
    root.firstChildElement(QStringLiteral("Units")).firstChildElement(QStringLiteral("Metric")).setAttribute(QStringLiteral("diameterUnit"),
                                                                                                              QStringLiteral("millimeter"));
    QDomElement col = root.firstChildElement(QStringLiteral("PipeNetworks"));
    QDomElement net = doc.createElement(QStringLiteral("PipeNetwork"));
    net.setAttribute(QStringLiteral("name"), n.name);
    net.setAttribute(QStringLiteral("pipeNetType"), QStringLiteral("storm"));
    col.appendChild(net);
    QDomElement structs = doc.createElement(QStringLiteral("Structs"));
    QDomElement pipesEl = doc.createElement(QStringLiteral("Pipes"));
    net.appendChild(structs);
    net.appendChild(pipesEl);
    for (const Structure& s : n.structs) {
        QDomElement e = doc.createElement(QStringLiteral("Struct"));
        e.setAttribute(QStringLiteral("name"), s.name);
        e.setAttribute(QStringLiteral("elevRim"), n3(s.rim));
        e.setAttribute(QStringLiteral("elevSump"), n3(s.sump));
        QDomElement c = doc.createElement(QStringLiteral("Center"));
        c.appendChild(doc.createTextNode(n6(s.c.y) + QLatin1Char(' ') + n6(s.c.x) + QLatin1Char(' ') + n3(s.rim)));
        e.appendChild(c);
        QDomElement cs = doc.createElement(QStringLiteral("CircStruct"));
        cs.setAttribute(QStringLiteral("diameter"), QString::number(s.dia * 1000, 'f', 0));
        e.appendChild(cs);
        for (const Pipe& p : n.pipes) {
            if (p.start != s.name && p.end != s.name)
                continue;
            QDomElement inv = doc.createElement(QStringLiteral("Invert"));
            const bool out = p.start == s.name;
            inv.setAttribute(QStringLiteral("elev"), n3(out ? p.inv0 : p.inv1));
            inv.setAttribute(QStringLiteral("flowDir"), out ? QStringLiteral("out") : QStringLiteral("in"));
            inv.setAttribute(QStringLiteral("refPipe"), p.name);
            e.appendChild(inv);
        }
        structs.appendChild(e);
    }
    for (const Pipe& p : n.pipes) {
        const Structure* a = n.structure(p.start);
        const Structure* b = n.structure(p.end);
        QDomElement e = doc.createElement(QStringLiteral("Pipe"));
        e.setAttribute(QStringLiteral("name"), p.name);
        e.setAttribute(QStringLiteral("refStart"), p.start);
        e.setAttribute(QStringLiteral("refEnd"), p.end);
        if (a && b) {
            const double L = std::hypot(b->c.x - a->c.x, b->c.y - a->c.y);
            e.setAttribute(QStringLiteral("length"), n3(L));
            if (L > 0)
                e.setAttribute(QStringLiteral("slope"), QString::number((p.inv0 - p.inv1) / L, 'f', 6));
        }
        e.setAttribute(QStringLiteral("elevStart"), n3(p.inv0));
        e.setAttribute(QStringLiteral("elevEnd"), n3(p.inv1));
        QDomElement cp = doc.createElement(QStringLiteral("CircPipe"));
        cp.setAttribute(QStringLiteral("diameter"), QString::number(p.dia * 1000, 'f', 0));
        e.setAttribute(QStringLiteral("material"), p.material);
        e.appendChild(cp);
        pipesEl.appendChild(e);
    }
    QDomElement f = doc.createElement(QStringLiteral("Feature"));
    f.setAttribute(QStringLiteral("code"), QStringLiteral("InfoModelNetwork"));
    auto prop = [&](const char* k, const QString& v) {
        QDomElement p = doc.createElement(QStringLiteral("Property"));
        p.setAttribute(QStringLiteral("label"), QString::fromLatin1(k));
        p.setAttribute(QStringLiteral("value"), v);
        f.appendChild(p);
    };
    prop("surface", n.surface);
    prop("pipeDia", n3(n.pipeDia));
    prop("structDia", n3(n.structDia));
    prop("material", n.material);
    prop("minCover", n3(n.rules.minCover));
    prop("minSlope", n3(n.rules.minSlope));
    prop("maxSlope", n3(n.rules.maxSlope));
    prop("drop", n3(n.rules.drop));
    prop("sumpDepth", n3(n.rules.sumpDepth));
    prop("maxDepth", n3(n.rules.maxDepth));
    prop("autoDesign", n.autoDesign ? QStringLiteral("1") : QStringLiteral("0"));
    net.appendChild(f);
    return doc.toByteArray(1);
}

bool isNetwork(const QByteArray& xml) { return xml.left(8192).contains("<PipeNetworks"); }

bool networkOf(const QByteArray& xml, Network& n)
{
    QDomDocument doc;
    if (!doc.setContent(xml))
        return false;
    const QDomElement net = doc.documentElement().firstChildElement(QStringLiteral("PipeNetworks")).firstChildElement(QStringLiteral("PipeNetwork"));
    if (net.isNull())
        return false;
    const double unit = factor(doc);
    n = Network();
    n.name = net.attribute(QStringLiteral("name"));
    bool hasRules = false;
    for (const QDomElement& f : kids(net, QStringLiteral("Feature"))) {
        if (f.attribute(QStringLiteral("code")) != QLatin1String("InfoModelNetwork"))
            continue;
        hasRules = true;
        std::map<QString, QString> p;
        for (const QDomElement& e : kids(f, QStringLiteral("Property")))
            p[e.attribute(QStringLiteral("label"))] = e.attribute(QStringLiteral("value"));
        auto d = [&](const char* k, double def) {
            bool ok = false;
            const double v = p[QString::fromLatin1(k)].toDouble(&ok);
            return ok ? v : def;
        };
        n.surface = p[QStringLiteral("surface")];
        n.pipeDia = d("pipeDia", n.pipeDia);
        n.structDia = d("structDia", n.structDia);
        if (!p[QStringLiteral("material")].isEmpty())
            n.material = p[QStringLiteral("material")];
        n.rules.minCover = d("minCover", n.rules.minCover);
        n.rules.minSlope = d("minSlope", n.rules.minSlope);
        n.rules.maxSlope = d("maxSlope", n.rules.maxSlope);
        n.rules.drop = d("drop", n.rules.drop);
        n.rules.sumpDepth = d("sumpDepth", n.rules.sumpDepth);
        n.rules.maxDepth = d("maxDepth", n.rules.maxDepth);
        n.autoDesign = p[QStringLiteral("autoDesign")] != QLatin1String("0");
    }
    if (!hasRules)
        n.autoDesign = false; // rede importada: mantém as cotas dela
    std::map<QString, std::map<QString, double>> inverts;
    for (const QDomElement& s : kids(net.firstChildElement(QStringLiteral("Structs")), QStringLiteral("Struct"))) {
        Structure st;
        st.name = s.attribute(QStringLiteral("name"));
        const QStringList v = s.firstChildElement(QStringLiteral("Center")).text().split(QRegularExpression(QStringLiteral("[\\s,]+")), Qt::SkipEmptyParts);
        if (v.size() < 2)
            continue;
        st.c = {v[1].toDouble(), v[0].toDouble()};
        const double cz = v.size() > 2 ? v[2].toDouble() : 0;
        st.rim = num(s, "elevRim", cz);
        st.sump = num(s, "elevSump", st.rim - 1.5);
        st.dia = s.firstChildElement(QStringLiteral("CircStruct")).attribute(QStringLiteral("diameter")).toDouble() * unit;
        if (st.dia <= 0)
            st.dia = s.firstChildElement(QStringLiteral("RectStruct")).attribute(QStringLiteral("length")).toDouble() * unit;
        if (st.dia <= 0)
            st.dia = 1.0;
        for (const QDomElement& inv : kids(s, QStringLiteral("Invert")))
            inverts[st.name][inv.attribute(QStringLiteral("refPipe"))] = inv.attribute(QStringLiteral("elev")).toDouble();
        n.structs.push_back(st);
    }
    for (const QDomElement& e : kids(net.firstChildElement(QStringLiteral("Pipes")), QStringLiteral("Pipe"))) {
        Pipe p;
        p.name = e.attribute(QStringLiteral("name"));
        p.start = e.attribute(QStringLiteral("refStart"));
        p.end = e.attribute(QStringLiteral("refEnd"));
        const QDomElement cp = e.firstChildElement(QStringLiteral("CircPipe"));
        p.dia = cp.attribute(QStringLiteral("diameter")).toDouble() * unit;
        if (p.dia <= 0)
            p.dia = e.firstChildElement(QStringLiteral("RectPipe")).attribute(QStringLiteral("height")).toDouble() * unit;
        if (p.dia <= 0)
            p.dia = 0.3;
        p.material = e.attribute(QStringLiteral("material"), cp.attribute(QStringLiteral("material"), n.material));
        const Structure* a = n.structure(p.start);
        const Structure* b = n.structure(p.end);
        if (!a || !b)
            continue;
        const double L = std::hypot(b->c.x - a->c.x, b->c.y - a->c.y);
        p.inv0 = inverts[p.start].count(p.name) ? inverts[p.start][p.name] : a->sump;
        p.inv1 = inverts[p.end].count(p.name) ? inverts[p.end][p.name]
                 : e.hasAttribute(QStringLiteral("slope")) ? p.inv0 - num(e, "slope", 0) * L
                                                            : b->sump;
        p.inv0 = num(e, "elevStart", p.inv0);
        p.inv1 = num(e, "elevEnd", p.inv1);
        n.pipes.push_back(p);
    }
    return true;
}

int design(Network& n, const landxml::Tin* ground)
{
    int fromSurface = 0;
    if (ground)
        for (Structure& s : n.structs) {
            double z = 0;
            if (ground->elevation(s.c.x, s.c.y, z)) {
                s.rim = z;
                ++fromSurface;
            }
        }
    if (n.autoDesign) {
        // Ordem de montante para jusante: um tubo só é calculado depois dos que chegam ao início dele.
        std::map<QString, int> incoming;
        for (const Pipe& p : n.pipes)
            ++incoming[p.end];
        std::vector<bool> done(n.pipes.size(), false);
        std::map<QString, std::vector<size_t>> arrived; // estrutura -> tubos que já chegaram
        for (size_t round = 0; round < n.pipes.size(); ++round) {
            // Escolhe um tubo cujo início já recebeu todos os que chegam (ou, em ciclo, qualquer um).
            size_t pick = n.pipes.size();
            for (size_t i = 0; i < n.pipes.size() && pick == n.pipes.size(); ++i)
                if (!done[i] && int(arrived[n.pipes[i].start].size()) >= incoming[n.pipes[i].start])
                    pick = i;
            for (size_t i = 0; i < n.pipes.size() && pick == n.pipes.size(); ++i)
                if (!done[i])
                    pick = i;
            Pipe& p = n.pipes[pick];
            done[pick] = true;
            const Structure* a = n.structure(p.start);
            const Structure* b = n.structure(p.end);
            if (!a || !b)
                continue;
            const double L = std::hypot(b->c.x - a->c.x, b->c.y - a->c.y);
            double inv0 = a->rim - n.rules.minCover - p.dia;
            for (size_t j : arrived[p.start]) {
                const Pipe& in = n.pipes[j];
                inv0 = std::min({inv0, in.inv1 - n.rules.drop, in.inv1 + in.dia - p.dia - n.rules.drop});
            }
            // Cotas em milímetros, arredondadas para baixo (a declividade não fica abaixo da mínima).
            auto mm = [](double v) { return std::floor(v * 1000 + 1e-6) / 1000; };
            p.inv0 = mm(inv0);
            p.inv1 = mm(std::min(p.inv0 - n.rules.minSlope / 100 * L, b->rim - n.rules.minCover - p.dia));
            arrived[p.end].push_back(pick);
        }
    }
    // Fundo: abaixo do tubo mais baixo da estrutura.
    for (Structure& s : n.structs) {
        double low = std::numeric_limits<double>::max();
        for (const Pipe& p : n.pipes) {
            if (p.start == s.name)
                low = std::min(low, p.inv0);
            if (p.end == s.name)
                low = std::min(low, p.inv1);
        }
        if (low < std::numeric_limits<double>::max() && (n.autoDesign || s.sump > low))
            s.sump = low - n.rules.sumpDepth;
    }
    return fromSurface;
}

QStringList check(const Network& n)
{
    QStringList out;
    for (const Pipe& p : n.pipes) {
        const Structure* a = n.structure(p.start);
        const Structure* b = n.structure(p.end);
        if (!a || !b) {
            out << tr("%1: structure not found.").arg(p.name);
            continue;
        }
        const double L = std::hypot(b->c.x - a->c.x, b->c.y - a->c.y);
        const double slope = L > 0 ? (p.inv0 - p.inv1) / L * 100 : 0;
        const double c0 = a->rim - p.inv0 - p.dia, c1 = b->rim - p.inv1 - p.dia;
        if (std::min(c0, c1) < n.rules.minCover - 1e-6)
            out << tr("%1: cover %2 m is below the minimum %3 m.").arg(p.name, n3(std::min(c0, c1)), n3(n.rules.minCover));
        if (slope < 0)
            out << tr("%1: the pipe flows uphill (slope %2%).").arg(p.name, n3(slope));
        else if (slope < n.rules.minSlope - 0.005) // cotas com 3 casas
            out << tr("%1: slope %2% is below the minimum %3%.").arg(p.name, n3(slope), n3(n.rules.minSlope));
        if (slope > n.rules.maxSlope + 0.005)
            out << tr("%1: slope %2% is above the maximum %3%.").arg(p.name, n3(slope), n3(n.rules.maxSlope));
    }
    for (const Structure& s : n.structs) {
        if (s.rim - s.sump > n.rules.maxDepth + 1e-6)
            out << tr("%1: depth %2 m is above the maximum %3 m.").arg(s.name, n3(s.rim - s.sump), n3(n.rules.maxDepth));
        int outs = 0;
        for (const Pipe& p : n.pipes)
            outs += p.start == s.name;
        if (outs > 1)
            out << tr("%1: %2 pipes leave this structure (a network drains to one outlet).").arg(s.name).arg(outs);
    }
    return out;
}

} // namespace pipes
