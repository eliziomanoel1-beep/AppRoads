// Drenagem: tabela de estudo dos bueiros (uma linha por estaca de exutório). Veja Drainage.h.
#include "Drainage.h"

#include <QCoreApplication>
#include <QDomDocument>
#include <QRegularExpression>

#include <algorithm>
#include <cmath>

namespace drainage {

namespace {
double attr(const QDomElement& e, const char* k, double def = std::numeric_limits<double>::quiet_NaN())
{
    bool ok = false;
    const double v = e.attribute(QLatin1String(k)).toDouble(&ok);
    return ok ? v : def;
}
void setD(QDomElement& e, const char* k, double v)
{
    if (std::isfinite(v))
        e.setAttribute(QLatin1String(k), QString::number(v, 'g', 15));
}
} // namespace

double studyFlow(const StudyRow& r, int tr)
{
    for (size_t i = 0; i < kStudyReturnPeriods.size(); ++i)
        if (kStudyReturnPeriods[i] == tr)
            return r.flows[i];
    return std::numeric_limits<double>::quiet_NaN();
}

QByteArray studyToXml(const Study& s)
{
    QDomDocument doc;
    doc.appendChild(doc.createProcessingInstruction(QStringLiteral("xml"), QStringLiteral("version=\"1.0\" encoding=\"UTF-8\"")));
    QDomElement root = doc.createElement(QStringLiteral("InfoModelDrainageStudy"));
    root.setAttribute(QStringLiteral("roadClassWeight"), s.roadClassWeight);
    setD(root, "manningN", s.manningN);
    root.setAttribute(QStringLiteral("surfaceFile"), s.surfaceFile);
    root.setAttribute(QStringLiteral("roadSurfaceFile"), s.roadSurfaceFile);
    setD(root, "depth", s.depth);
    setD(root, "halfWidth", s.halfWidth);
    setD(root, "fillSlope", s.fillSlope);
    root.setAttribute(QStringLiteral("build"), s.build);
    root.setAttribute(QStringLiteral("heads"), s.heads);
    root.setAttribute(QStringLiteral("pipes"), s.pipes ? 1 : 0);
    root.setAttribute(QStringLiteral("boxes"), s.boxes ? 1 : 0);
    doc.appendChild(root);
    for (const StudyRow& r : s.rows) {
        QDomElement e = doc.createElement(QStringLiteral("Row"));
        e.setAttribute(QStringLiteral("alignmentFile"), r.alignmentFile);
        setD(e, "station", r.station);
        e.setAttribute(QStringLiteral("upstream"), r.upstream);
        setD(e, "skew", r.skew);
        setD(e, "lengthLeft", r.lengthLeft);
        setD(e, "lengthRight", r.lengthRight);
        e.setAttribute(QStringLiteral("occupation"), r.occupation);
        if (r.roadClassWeight >= 0)
            e.setAttribute(QStringLiteral("roadClassWeight"), r.roadClassWeight);
        if (!r.surfaceFile.isEmpty())
            e.setAttribute(QStringLiteral("surfaceFile"), r.surfaceFile);
        if (!r.roadSurfaceFile.isEmpty())
            e.setAttribute(QStringLiteral("roadSurfaceFile"), r.roadSurfaceFile);
        for (size_t i = 0; i < kStudyReturnPeriods.size(); ++i)
            setD(e, QStringLiteral("q%1").arg(kStudyReturnPeriods[i]).toLatin1().constData(), r.flows[i]);
        setD(e, "inletInvert", r.inletInvert);
        setD(e, "outletInvert", r.outletInvert);
        e.setAttribute(QStringLiteral("device"), r.device);
        e.setAttribute(QStringLiteral("culvertFile"), r.culvertFile);
        e.setAttribute(QStringLiteral("note"), r.note);
        root.appendChild(e);
    }
    return doc.toByteArray(1);
}

bool studyFromXml(const QByteArray& xml, Study& s)
{
    QDomDocument doc;
    if (!doc.setContent(xml) || doc.documentElement().tagName() != QLatin1String("InfoModelDrainageStudy"))
        return false;
    const QDomElement root = doc.documentElement();
    s = Study();
    s.roadClassWeight = root.attribute(QStringLiteral("roadClassWeight"), QStringLiteral("0")).toInt();
    s.manningN = attr(root, "manningN", 0.015);
    s.surfaceFile = root.attribute(QStringLiteral("surfaceFile"));
    s.roadSurfaceFile = root.attribute(QStringLiteral("roadSurfaceFile"));
    s.depth = attr(root, "depth", 0.0);
    s.halfWidth = attr(root, "halfWidth", 6.0);
    s.fillSlope = attr(root, "fillSlope", 1.5);
    s.build = root.attribute(QStringLiteral("build"), s.build);
    s.heads = root.attribute(QStringLiteral("heads"), s.heads);
    s.pipes = root.attribute(QStringLiteral("pipes"), QStringLiteral("1")) != QLatin1String("0");
    s.boxes = root.attribute(QStringLiteral("boxes"), QStringLiteral("1")) != QLatin1String("0");
    for (QDomElement e = root.firstChildElement(QStringLiteral("Row")); !e.isNull(); e = e.nextSiblingElement(QStringLiteral("Row"))) {
        StudyRow r;
        r.alignmentFile = e.attribute(QStringLiteral("alignmentFile"));
        r.station = attr(e, "station", 0.0);
        r.upstream = e.attribute(QStringLiteral("upstream"), r.upstream);
        r.skew = attr(e, "skew", 0.0);
        r.lengthLeft = attr(e, "lengthLeft");
        r.lengthRight = attr(e, "lengthRight");
        r.occupation = std::clamp(e.attribute(QStringLiteral("occupation"), QStringLiteral("0")).toInt(), 0, 2);
        r.roadClassWeight = std::clamp(e.attribute(QStringLiteral("roadClassWeight"), QStringLiteral("-1")).toInt(), -1, 3);
        r.surfaceFile = e.attribute(QStringLiteral("surfaceFile"));
        r.roadSurfaceFile = e.attribute(QStringLiteral("roadSurfaceFile"));
        for (size_t i = 0; i < kStudyReturnPeriods.size(); ++i)
            r.flows[i] = attr(e, QStringLiteral("q%1").arg(kStudyReturnPeriods[i]).toLatin1().constData());
        r.inletInvert = attr(e, "inletInvert");
        r.outletInvert = attr(e, "outletInvert");
        r.device = e.attribute(QStringLiteral("device"));
        r.culvertFile = e.attribute(QStringLiteral("culvertFile"));
        r.note = e.attribute(QStringLiteral("note"));
        s.rows.push_back(r);
    }
    return true;
}

bool applyDevice(const QString& code, Culvert& c)
{
    static const QRegularExpression re(QStringLiteral("^\\s*B([SDT])([TC])C\\s*(\\d+)(?:\\s*[xX×]\\s*(\\d+))?\\s*$"));
    const auto m = re.match(code.toUpper());
    if (!m.hasMatch())
        return false;
    c.lines = m.captured(1) == QLatin1String("S") ? 1 : m.captured(1) == QLatin1String("D") ? 2 : 3;
    if (m.captured(2) == QLatin1String("C")) {
        if (m.captured(4).isEmpty())
            return false;
        c.shape = QStringLiteral("box");
        c.width = m.captured(3).toInt();
        c.height = m.captured(4).toInt();
        for (QString* h : {&c.inletHead, &c.outletHead})
            if (!h->isEmpty())
                *h = QStringLiteral("BNAA");
    } else {
        c.shape = QStringLiteral("pipe");
        c.dn = m.captured(3).toInt();
        for (QString* h : {&c.inletHead, &c.outletHead})
            if (*h == QLatin1String("BNAA") && std::abs(c.skew) > 1e-6)
                *h = QStringLiteral("BEAA");
    }
    return true;
}

bool siteOf(const Study& s, const StudyRow& r, const std::map<QString, QByteArray>& civil, Culvert& c, QString* error)
{
    c = Culvert();
    c.alignmentFile = r.alignmentFile;
    c.station = r.station;
    c.upstream = r.upstream;
    c.skew = r.skew;
    c.occupation = r.occupation;
    c.roadClassWeight = r.roadClassWeight >= 0 ? r.roadClassWeight : s.roadClassWeight;
    c.manningN = s.manningN;
    c.build = s.build;
    c.surfaceFile = r.surfaceFile.isEmpty() ? s.surfaceFile : r.surfaceFile;
    c.roadSurfaceFile = r.roadSurfaceFile.isEmpty() ? s.roadSurfaceFile : r.roadSurfaceFile;
    const QString head = std::abs(r.skew) > 1e-6 && s.heads != QLatin1String("") ? QStringLiteral("BEAA") : s.heads;
    c.inletHead = c.outletHead = head;
    // Eixo e superfícies lidos uma vez para todas as linhas (cache).
    const auto it = civil.find(r.alignmentFile);
    const landxml::Path* pathp = it != civil.end() ? pathOf(it->first, it->second) : nullptr;
    if (!pathp) {
        if (error)
            *error = QCoreApplication::translate("drainage", "The alignment could not be read.");
        return false;
    }
    if (!locate(c, *pathp, error))
        return false;
    if (!c.roadSurfaceFile.isEmpty()) {
        const auto rs = civil.find(c.roadSurfaceFile);
        if (rs != civil.end())
            roadLevel(c, tinOf(rs->first, rs->second));
    }
    const auto st = civil.find(c.surfaceFile);
    const landxml::Tin* tinp = st != civil.end() ? tinOf(st->first, st->second) : nullptr;
    const bool hasTin = tinp != nullptr;
    static const landxml::Tin kNoTin;
    const landxml::Tin& tin = hasTin ? *tinp : kNoTin;
    // Comprimento: o informado, ou até o pé do aterro (meia plataforma + talude x altura).
    auto footLength = [&](double sideSign) {
        double L = s.halfWidth + 2.0;
        for (int i = 0; i < 6 && hasTin && std::isfinite(c.gradeZ); ++i) {
            const double a = c.direction();
            const double x = c.axis.x + std::cos(a) * L * sideSign, y = c.axis.y + std::sin(a) * L * sideSign;
            double z = 0;
            if (!tin.elevation(x, y, z))
                break;
            L = s.halfWidth + s.fillSlope * std::max(0.0, c.gradeZ - z);
            L /= std::max(0.3, std::cos(c.skew * 3.14159265358979 / 180)); // esconso: mais comprido
        }
        return L;
    };
    c.lengthLeft = std::isfinite(r.lengthLeft) ? r.lengthLeft : footLength(-1);
    c.lengthRight = std::isfinite(r.lengthRight) ? r.lengthRight : footLength(1);
    // Cotas: as informadas (montante/jusante) ou do terreno nas pontas menos a profundidade.
    double zl = std::numeric_limits<double>::quiet_NaN(), zr = zl;
    if (hasTin) {
        // Na ponta; se a superfície não chega lá, o ponto coberto mais perto dela, indo para o eixo.
        auto groundAt = [&](const WorldPoint& end, double& out) {
            const double len = std::hypot(end.x - c.axis.x, end.y - c.axis.y);
            for (double t = 0; t <= len + 1e-9; t += 0.5) {
                const double f = len > 0 ? (len - t) / len : 0.0;
                double z = 0;
                if (tin.elevation(c.axis.x + (end.x - c.axis.x) * f, c.axis.y + (end.y - c.axis.y) * f, z)) {
                    out = z - s.depth;
                    return true;
                }
            }
            return false;
        };
        groundAt(c.leftEnd(), zl);
        groundAt(c.rightEnd(), zr);
    }
    const bool leftIn = c.leftIsInlet();
    double in = std::isfinite(r.inletInvert) ? r.inletInvert : (leftIn ? zl : zr);
    double out = std::isfinite(r.outletInvert) ? r.outletInvert : (leftIn ? zr : zl);
    if (!std::isfinite(in) || !std::isfinite(out)) {
        if (error)
            *error = !hasTin ? QCoreApplication::translate("drainage", "No ground surface chosen in the study data: choose one (the inverts are read from it) or type the inverts.")
                             : QCoreApplication::translate("drainage", "The ground surface does not reach this station: type the inverts or use a surface that covers the culvert.");
        return false;
    }
    c.invertLeft = leftIn ? in : out;
    c.invertRight = leftIn ? out : in;
    // Vazões do par de TR que a IN 08/2026 pede nesta estaca (o aterro já é conhecido).
    const ReturnPeriod rp = returnPeriod(c);
    const double qd = studyFlow(r, rp.design), qk = studyFlow(r, rp.check);
    c.flowDesign = std::isfinite(qd) ? qd : 0.0;
    c.flowCheck = std::isfinite(qk) ? qk : 0.0;
    return true;
}

} // namespace drainage
