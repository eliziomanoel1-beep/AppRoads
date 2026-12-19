#include "Dimension.h"

#include <QLocale>

#include <cmath>

namespace {

WorldPoint unit(const WorldPoint& v)
{
    const double l = std::hypot(v.x, v.y);
    return l > 1e-15 ? WorldPoint{v.x / l, v.y / l} : WorldPoint{1.0, 0.0};
}
WorldPoint perp(const WorldPoint& v) { return {-v.y, v.x}; }
double dot(const WorldPoint& a, const WorldPoint& b) { return a.x * b.x + a.y * b.y; }
WorldPoint dirOf(double a) { return {std::cos(a), std::sin(a)}; }

// Ângulo de texto legível (não fica de cabeça para baixo).
double readable(double a)
{
    a = normalizeAngle(a);
    if (a > kPi / 2 + 1e-9 && a <= 3 * kPi / 2 + 1e-9)
        a -= kPi;
    return a;
}

double ccw(double from, double to)
{
    return normalizeAngle(to - from);
}

bool inSweep(double a, double start, double sweep)
{
    return ccw(start, a) <= sweep + 1e-12;
}

std::optional<WorldPoint> lineIntersection(const WorldPoint& a, const WorldPoint& b, const WorldPoint& c, const WorldPoint& d)
{
    const WorldPoint r = b - a, s = d - c;
    const double den = r.x * s.y - r.y * s.x;
    if (std::abs(den) < 1e-12 * std::max(1.0, std::hypot(r.x, r.y) * std::hypot(s.x, s.y)))
        return std::nullopt;
    const double t = ((c.x - a.x) * s.y - (c.y - a.y) * s.x) / den;
    return a + r * t;
}

// Monta as partes da cota.
struct Builder
{
    const DimensionEntity& d;
    std::vector<EntityPtr> out;
    double S, asz, exo, exe, gap, h;

    explicit Builder(const DimensionEntity& dim) : d(dim)
    {
        S = dim.style.overallScale > 0 ? dim.style.overallScale : 1.0;
        asz = dim.style.arrowSize * S;
        exo = dim.style.extOffset * S;
        exe = dim.style.extBeyond * S;
        gap = dim.style.textGap * S;
        h = dim.style.textHeight * S;
    }

    template <class T> void add(std::shared_ptr<T> e, const Color& c, int lw = kLineweightByBlock)
    {
        e->props.layer = QStringLiteral("0");
        e->props.color = c;
        e->props.linetype = QStringLiteral("ByBlock");
        e->props.lineweight = lw;
        out.push_back(e);
    }
    void line(const WorldPoint& a, const WorldPoint& b, const Color& c, int lw = kLineweightByBlock)
    {
        if (distance(a, b) > 1e-12)
            add(std::make_shared<LineEntity>(a, b), c, lw);
    }
    void dimLine(const WorldPoint& a, const WorldPoint& b) { line(a, b, d.style.dimLineColor, d.style.dimLineWeight); }
    void extLine(const WorldPoint& a, const WorldPoint& b) { line(a, b, d.style.extLineColor, d.style.extLineWeight); }
    void solid(const std::vector<WorldPoint>& loop)
    {
        add(std::make_shared<HatchEntity>(std::vector<std::vector<WorldPoint>>{loop}, QStringLiteral("SOLID"), 1.0, 0.0),
            d.style.dimLineColor);
    }
    // Seta com a ponta em tip; u aponta da ponta para o corpo da seta.
    void arrow(const WorldPoint& tip, const WorldPoint& u, int which = 1)
    {
        const QString& kind = which == 2 && d.style.separateArrows ? d.style.arrow2 : d.style.arrow;
        annotationArrow(out, kind, tip, u, asz, d.style.dimLineColor);
    }
    bool ticks() const
    {
        const QString a = d.style.arrow.toUpper();
        return a == QLatin1String("_OBLIQUE") || a == QLatin1String("_ARCHTICK");
    }
    // Tolerância empilhada (desvio ou limites): largura extra ao lado do texto.
    bool stacked() const { return (d.style.tolDisplay == 2 || d.style.tolDisplay == 3) && !d.isAngular(); }
    QStringList stackLines() const
    {
        const DimStyle& st = d.style;
        if (st.tolDisplay == 2)
            return {QStringLiteral("+") + st.formatTolerance(st.tolUpper), (st.tolLower == 0.0 ? QStringLiteral("") : QStringLiteral("-"))
                                                                                + st.formatTolerance(st.tolLower)};
        return {};
    }
    double fullWidth(const QString& s) const
    {
        double w = textWidth(s);
        if (stacked() && d.style.tolDisplay == 2) {
            const double th = h * std::max(d.style.tolScale, 0.1);
            double sw = 0.0;
            for (const QString& l : stackLines()) {
                TextEntity t({0, 0}, th, 0.0, l);
                t.fontFamily = d.fontFamily;
                sw = std::max(sw, t.width());
            }
            w += gap * 0.5 + sw;
        }
        return w;
    }
    double textWidth(const QString& s) const
    {
        TextEntity t({0, 0}, h, 0.0, s);
        t.fontFamily = d.fontFamily;
        return t.width();
    }
    // Texto com o centro em c, no ângulo a.
    void text(const WorldPoint& c, double a, const QString& s)
    {
        if (s.isEmpty())
            return;
        const DimStyle& st = d.style;
        if (st.textDirection == 1)
            a += kPi; // direita para a esquerda
        const double total = fullWidth(s);
        const double w = textWidth(s);
        const int nLines = int(s.count(QLatin1Char('\n'))) + 1;
        const double blockH = h + (nLines - 1) * h * 5.0 / 3.0;
        const WorldPoint dx = dirOf(a), up = perp(dx);
        const WorldPoint left = c - dx * (total / 2.0);
        // Fundo do texto (Fill color).
        if (st.fillMode == 2) {
            const double m = gap * 0.5;
            const WorldPoint b0 = left - dx * m - up * (h / 2.0 + m), b1 = left + dx * (total + m) - up * (h / 2.0 + m);
            const WorldPoint up2 = up * (blockH + 2 * m);
            add(std::make_shared<HatchEntity>(std::vector<std::vector<WorldPoint>>{{b0, b1, b1 + up2, b0 + up2}},
                                              QStringLiteral("SOLID"), 1.0, 0.0),
                st.fillColor);
        }
        auto t = std::make_shared<TextEntity>(left - up * (h / 2.0) + up * (blockH - h), h, a, s);
        t->fontFamily = d.fontFamily;
        t->style = st.textStyle;
        add(t, st.textColor);
        // Tolerância básica: caixa em volta do texto.
        if (st.tolDisplay == 4) {
            const double m = gap;
            const WorldPoint b0 = left - dx * m - up * (h / 2.0 + m), b1 = left + dx * (w + m) - up * (h / 2.0 + m);
            const WorldPoint up2 = up * (blockH + 2 * m);
            line(b0, b1, st.dimLineColor);
            line(b1, b1 + up2, st.dimLineColor);
            line(b1 + up2, b0 + up2, st.dimLineColor);
            line(b0 + up2, b0, st.dimLineColor);
        }
        if (!stacked())
            return;
        // Desvio: +sup em cima, -inf embaixo, menores, à direita. Limites: o de baixo sob o de cima.
        const double th = h * std::max(st.tolScale, 0.1);
        if (st.tolDisplay == 2) {
            const QStringList ls = stackLines();
            const WorldPoint x0 = left + dx * (w + gap * 0.5);
            const double vshift = st.tolVertical == 2 ? h / 2.0 - th : st.tolVertical == 0 ? -h / 2.0 : -th / 2.0;
            for (int i = 0; i < 2; ++i) {
                const double baseY = (i == 0 ? th * 0.15 : -th * 1.15) + vshift + (st.tolVertical == 1 ? th / 2.0 : 0.0);
                auto tt = std::make_shared<TextEntity>(x0 + up * baseY, th, a, ls.value(i));
                tt->fontFamily = d.fontFamily;
                tt->style = st.textStyle;
                add(tt, st.textColor);
            }
        } else if (st.tolDisplay == 3) {
            // O texto principal já é o limite de cima; o de baixo vai embaixo dele.
            const QString lower = st.prefix + st.formatTolerance(d.measurement() - st.tolLower) + st.suffix;
            auto tt = std::make_shared<TextEntity>(left - up * (h / 2.0 + h * 1.4), h, a, lower);
            tt->fontFamily = d.fontFamily;
            tt->style = st.textStyle;
            add(tt, st.textColor);
        }
    }
};

} // namespace

void annotationArrow(std::vector<EntityPtr>& out, const QString& arrowName, const WorldPoint& tip, const WorldPoint& u,
                     double asz, const Color& c)
{
    auto add = [&](std::shared_ptr<Entity> e, int lw = kLineweightByBlock) {
        e->props.layer = QStringLiteral("0");
        e->props.color = c;
        e->props.linetype = QStringLiteral("ByBlock");
        e->props.lineweight = lw;
        out.push_back(e);
    };
    auto line = [&](const WorldPoint& a, const WorldPoint& b, int lw = kLineweightByBlock) {
        if (distance(a, b) > 1e-12)
            add(std::make_shared<LineEntity>(a, b), lw);
    };
    auto solid = [&](const std::vector<WorldPoint>& loop) {
        add(std::make_shared<HatchEntity>(std::vector<std::vector<WorldPoint>>{loop}, QStringLiteral("SOLID"), 1.0, 0.0));
    };
    const QString kind = arrowName.toUpper();
    const WorldPoint n = perp(u);
    if (kind == QLatin1String("_NONE") || asz <= 0.0)
        return;
    if (kind == QLatin1String("_OBLIQUE") || kind == QLatin1String("_ARCHTICK")) {
        const WorldPoint t = unit(u + n) * (asz / 2.0);
        line(tip - t, tip + t, kind == QLatin1String("_ARCHTICK") ? 50 : kLineweightByBlock);
        return;
    }
    if (kind == QLatin1String("_DOT") || kind == QLatin1String("_DOTSMALL")) {
        const double r = kind == QLatin1String("_DOT") ? asz / 4.0 : asz / 16.0;
        std::vector<WorldPoint> loop;
        for (int i = 0; i < 24; ++i)
            loop.push_back(tip + dirOf(2 * kPi * i / 24) * r);
        solid(loop);
        return;
    }
    const double half = kind == QLatin1String("_OPEN30") ? asz * std::tan(kPi / 12) : asz / 6.0;
    const WorldPoint b1 = tip + u * asz + n * half, b2 = tip + u * asz - n * half;
    if (kind == QLatin1String("_OPEN") || kind == QLatin1String("_OPEN30")) {
        line(tip, b1);
        line(tip, b2);
    } else if (kind == QLatin1String("_CLOSEDBLANK") || kind == QLatin1String("_CLOSED")) {
        line(tip, b1);
        line(b1, b2);
        line(b2, tip);
    } else {
        solid({tip, b1, b2});
    }
}

// ---------------------------------------------------------------- estilo

DimStyle DimStyle::merged(const DimStyle& dim, const DimStyle& before, const DimStyle& after)
{
    DimStyle out = dim;
#define DIM_MERGE(field) \
    if (dim.field == before.field) \
        out.field = after.field;
    DIM_MERGE(name)
    DIM_MERGE(textStyle)
    DIM_MERGE(dimLineColor)
    DIM_MERGE(extLineColor)
    DIM_MERGE(extBeyond)
    DIM_MERGE(extOffset)
    DIM_MERGE(baselineSpacing)
    DIM_MERGE(suppressExt1)
    DIM_MERGE(suppressExt2)
    DIM_MERGE(arrow)
    DIM_MERGE(arrowSize)
    DIM_MERGE(centerMark)
    DIM_MERGE(textHeight)
    DIM_MERGE(textColor)
    DIM_MERGE(textVertical)
    DIM_MERGE(textGap)
    DIM_MERGE(textHorizontal)
    DIM_MERGE(overallScale)
    DIM_MERGE(decimals)
    DIM_MERGE(decimalSeparator)
    DIM_MERGE(roundOff)
    DIM_MERGE(linearFactor)
    DIM_MERGE(suppressLeadingZeros)
    DIM_MERGE(suppressTrailingZeros)
    DIM_MERGE(prefix)
    DIM_MERGE(suffix)
    DIM_MERGE(angularFormat)
    DIM_MERGE(angularDecimals)
    DIM_MERGE(arrow2)
    DIM_MERGE(separateArrows)
    DIM_MERGE(dimLineWeight)
    DIM_MERGE(extLineWeight)
    DIM_MERGE(suppressDim1)
    DIM_MERGE(suppressDim2)
    DIM_MERGE(dimLineExt)
    DIM_MERGE(extFixed)
    DIM_MERGE(extFixedLength)
    DIM_MERGE(fillMode)
    DIM_MERGE(fillColor)
    DIM_MERGE(textJust)
    DIM_MERGE(textDirection)
    DIM_MERGE(arcSymbol)
    DIM_MERGE(dimLineForced)
    DIM_MERGE(dimLineInside)
    DIM_MERGE(fit)
    DIM_MERGE(textInside)
    DIM_MERGE(textMovement)
    DIM_MERGE(unitFormat)
    DIM_MERGE(fractionFormat)
    DIM_MERGE(zeroFeetInches)
    DIM_MERGE(angSuppressLeading)
    DIM_MERGE(angSuppressTrailing)
    DIM_MERGE(altEnabled)
    DIM_MERGE(altFormat)
    DIM_MERGE(altDecimals)
    DIM_MERGE(altRound)
    DIM_MERGE(altScale)
    DIM_MERGE(altSuppressLeading)
    DIM_MERGE(altSuppressTrailing)
    DIM_MERGE(altPrefix)
    DIM_MERGE(altSuffix)
    DIM_MERGE(altBelow)
    DIM_MERGE(tolDisplay)
    DIM_MERGE(tolUpper)
    DIM_MERGE(tolLower)
    DIM_MERGE(tolScale)
    DIM_MERGE(tolVertical)
    DIM_MERGE(tolDecimals)
    DIM_MERGE(tolSuppressLeading)
    DIM_MERGE(tolSuppressTrailing)
    DIM_MERGE(tolAlign)
    DIM_MERGE(altTolDecimals)
    DIM_MERGE(altTolSuppressLeading)
    DIM_MERGE(altTolSuppressTrailing)
#undef DIM_MERGE
    out.name = after.name;
    return out;
}

QString DimStyle::formatNumberOnly(double value, int format, int decs, double round, bool supLead, bool supTrail) const
{
    if (round > 0.0)
        value = std::round(value / round) * round;
    const bool negative = value < 0;
    const double v = std::abs(value);
    decs = std::clamp(decs, 0, 8);
    auto trim = [&](QString s) {
        if (supTrail && s.contains(QLatin1Char('.'))) {
            while (s.endsWith(QLatin1Char('0')))
                s.chop(1);
            if (s.endsWith(QLatin1Char('.')))
                s.chop(1);
        }
        if (supLead && s.startsWith(QLatin1String("0.")))
            s.remove(0, 1);
        return s;
    };
    // Fração com denominador 2^decs (como o AutoCAD: precisão 0 = inteiro, 1 = 1/2, 2 = 1/4...).
    auto fraction = [&](double x, const QString& unitMark) {
        const int den = 1 << decs;
        long long whole = (long long)std::floor(x);
        int num = int(std::lround((x - double(whole)) * den));
        if (num == den) {
            ++whole;
            num = 0;
        }
        int d = den;
        while (num && num % 2 == 0 && d % 2 == 0) {
            num /= 2;
            d /= 2;
        }
        QString out;
        if (whole || !num)
            out = QString::number(whole);
        if (num)
            out += (out.isEmpty() ? QString() : (fractionFormat == 2 ? QStringLiteral(" ") : QStringLiteral(" ")))
                   + QStringLiteral("%1/%2").arg(num).arg(d);
        return out + unitMark;
    };
    QString s;
    switch (format) {
    case 1: { // científica
        s = QString::number(v, 'E', decs);
        s.replace(QLatin1String("E+0"), QLatin1String("E+")).replace(QLatin1String("E-0"), QLatin1String("E-"));
        break;
    }
    case 3:   // engenharia: pés e polegadas decimais
    case 4: { // arquitetura: pés e polegadas com fração
        const long long feet = (long long)std::floor(v / 12.0 + 1e-12);
        const double inches = v - double(feet) * 12.0;
        const QString in = format == 3 ? trim(QString::number(inches, 'f', decs)) + QLatin1Char('"') : fraction(inches, QStringLiteral("\""));
        const bool showFeet = feet != 0 || zeroFeetInches == 1 || zeroFeetInches == 2;
        const bool showInches = std::abs(inches) > 1e-12 || zeroFeetInches == 1 || zeroFeetInches == 3 || feet == 0;
        if (showFeet)
            s = QString::number(feet) + QLatin1Char('\'');
        if (showFeet && showInches)
            s += QLatin1Char('-');
        if (showInches)
            s += in;
        break;
    }
    case 5: // fração
        s = fraction(v, QString());
        break;
    default:
        s = trim(QString::number(v, 'f', decs));
        break;
    }
    if (format != 1 && format != 5)
        s.replace(QLatin1Char('.'), decimalSeparator);
    else if (format == 1)
        s.replace(QLatin1Char('.'), decimalSeparator);
    bool zero = true;
    for (const QChar c : s)
        if (c.isDigit() && c != QLatin1Char('0'))
            zero = false;
    if (negative && !zero)
        s.prepend(QLatin1Char('-'));
    return s;
}

QString DimStyle::formatLinear(double value) const
{
    return prefix + formatNumberOnly(value, unitFormat, decimals, roundOff, suppressLeadingZeros, suppressTrailingZeros) + suffix;
}

QString DimStyle::formatAlternate(double value) const
{
    return altPrefix + formatNumberOnly(value * altScale, altFormat, altDecimals, altRound, altSuppressLeading, altSuppressTrailing)
           + altSuffix;
}

QString DimStyle::formatTolerance(double value, bool alternate) const
{
    if (alternate)
        return formatNumberOnly(value * altScale, altFormat, altTolDecimals, 0.0, altTolSuppressLeading, altTolSuppressTrailing);
    return formatNumberOnly(value, unitFormat, tolDecimals, 0.0, tolSuppressLeading, tolSuppressTrailing);
}

QString DimStyle::formatAngle(double radians) const
{
    double deg = std::abs(radians) * 180.0 / kPi;
    if (angularFormat == 1) {
        // Graus, minutos e segundos (como 45°30'15").
        const double total = std::round(deg * 3600.0 * std::pow(10.0, std::max(0, angularDecimals - 4)))
                             / std::pow(10.0, std::max(0, angularDecimals - 4));
        int d = int(total / 3600.0);
        int m = int((total - d * 3600.0) / 60.0);
        double sec = total - d * 3600.0 - m * 60.0;
        QString out = QStringLiteral("%1°").arg(d);
        if (angularDecimals >= 2 || m || sec > 0)
            out += QStringLiteral("%1'").arg(m);
        if (angularDecimals >= 4 || sec > 0) {
            QString ss = QString::number(sec, 'f', std::max(0, angularDecimals - 4));
            ss.replace(QLatin1Char('.'), decimalSeparator);
            out += ss + QLatin1Char('"');
        }
        return out;
    }
    if (angularFormat == 2 || angularFormat == 3) { // grados ou radianos
        const double v = angularFormat == 2 ? deg * 400.0 / 360.0 : std::abs(radians);
        QString s = QString::number(v, 'f', std::clamp(angularDecimals, 0, 8));
        s.replace(QLatin1Char('.'), decimalSeparator);
        return s + (angularFormat == 2 ? QStringLiteral("g") : QStringLiteral("r"));
    }
    if (angularFormat == 4) { // rumo (topografia): N 45°30' L, com o ângulo a partir do Norte ou Sul
        double a = std::fmod(deg, 360.0);
        const double az = std::fmod(450.0 - a, 360.0); // ângulo medido -> azimute
        const bool north = az <= 90.0 || az >= 270.0;
        const bool east = az <= 180.0;
        double b = north ? (az <= 90.0 ? az : 360.0 - az) : std::abs(180.0 - az);
        const double total = std::round(b * 3600.0);
        const int d = int(total / 3600.0), m = int((total - d * 3600.0) / 60.0);
        const int sec = int(total - d * 3600.0 - m * 60.0);
        return QStringLiteral("%1 %2°%3'%4\" %5").arg(north ? QStringLiteral("N") : QStringLiteral("S")).arg(d).arg(m).arg(sec)
            .arg(east ? QStringLiteral("E") : QStringLiteral("W"));
    }
    QString s = QString::number(deg, 'f', std::clamp(angularDecimals, 0, 8));
    if (angSuppressLeading && s.startsWith(QLatin1String("0.")))
        s.remove(0, 1);
    if (s.contains(QLatin1Char('.'))) {
        while (s.endsWith(QLatin1Char('0')))
            s.chop(1);
        if (s.endsWith(QLatin1Char('.')))
            s.chop(1);
    }
    s.replace(QLatin1Char('.'), decimalSeparator);
    return s + QStringLiteral("°");
}

std::vector<DimStyle> DimStyle::defaults()
{
    DimStyle standard;
    standard.name = QStringLiteral("Standard");
    standard.textVertical = 0;
    standard.textHorizontal = true;
    standard.decimals = 4;
    standard.decimalSeparator = QLatin1Char('.');
    standard.suppressTrailingZeros = false;
    DimStyle iso;
    return {standard, iso};
}

QStringList DimStyle::arrowNames()
{
    return {QString(), QStringLiteral("_CLOSEDBLANK"), QStringLiteral("_OPEN"), QStringLiteral("_OPEN30"),
            QStringLiteral("_OBLIQUE"), QStringLiteral("_ARCHTICK"), QStringLiteral("_DOT"), QStringLiteral("_DOTSMALL"),
            QStringLiteral("_NONE")};
}

QStringList DimStyle::arrowLabels()
{
    return {QCoreApplication::translate("Dimension", "Closed filled"), QCoreApplication::translate("Dimension", "Closed blank"),
            QCoreApplication::translate("Dimension", "Open"), QCoreApplication::translate("Dimension", "Open 30"),
            QCoreApplication::translate("Dimension", "Oblique"), QCoreApplication::translate("Dimension", "Architectural tick"),
            QCoreApplication::translate("Dimension", "Dot"), QCoreApplication::translate("Dimension", "Dot small"),
            QCoreApplication::translate("Dimension", "None")};
}

// ---------------------------------------------------------------- cota

QString DimensionEntity::typeName() const
{
    switch (kind) {
    case Kind::Linear: return QCoreApplication::translate("Entity", "Rotated Dimension");
    case Kind::Aligned: return QCoreApplication::translate("Entity", "Aligned Dimension");
    case Kind::Angular:
    case Kind::Angular3Point: return QCoreApplication::translate("Entity", "Angular Dimension");
    case Kind::Radius: return QCoreApplication::translate("Entity", "Radial Dimension");
    case Kind::Diameter: return QCoreApplication::translate("Entity", "Diametric Dimension");
    case Kind::Ordinate: return QCoreApplication::translate("Entity", "Ordinate Dimension");
    case Kind::ArcLength: return QCoreApplication::translate("Entity", "Arc Dimension");
    case Kind::Jogged: return QCoreApplication::translate("Entity", "Radial Dimension Large");
    }
    return QCoreApplication::translate("Entity", "Dimension");
}

void DimensionEntity::dimLineEnds(WorldPoint& a, WorldPoint& b) const
{
    const WorldPoint dir = kind == Kind::Aligned ? unit(p2 - p1) : dirOf(rotation);
    const WorldPoint n = perp(dir);
    a = p1 + n * dot(linePoint - p1, n);
    b = p2 + n * dot(linePoint - p2, n);
}

bool DimensionEntity::angularGeometry(WorldPoint& vertex, double& start, double& sweep) const
{
    if (kind == Kind::Angular3Point) {
        vertex = p3;
        const double a1 = std::atan2(p1.y - p3.y, p1.x - p3.x);
        const double a2 = std::atan2(p2.y - p3.y, p2.x - p3.x);
        const double aa = std::atan2(linePoint.y - p3.y, linePoint.x - p3.x);
        if (inSweep(aa, a1, ccw(a1, a2))) {
            start = a1;
            sweep = ccw(a1, a2);
        } else {
            start = a2;
            sweep = ccw(a2, a1);
        }
        return sweep > 1e-12;
    }
    const auto v = lineIntersection(p1, p2, p3, p4);
    if (!v)
        return false;
    vertex = *v;
    const double l1 = std::atan2(p2.y - p1.y, p2.x - p1.x);
    const double l2 = std::atan2(p4.y - p3.y, p4.x - p3.x);
    const double aa = std::atan2(linePoint.y - v->y, linePoint.x - v->x);
    for (double s1 : {0.0, kPi})
        for (double s2 : {0.0, kPi}) {
            const double a1 = normalizeAngle(l1 + s1), a2 = normalizeAngle(l2 + s2);
            // O setor pode começar em qualquer uma das duas linhas.
            for (const auto& [from, to] : {std::pair{a1, a2}, std::pair{a2, a1}}) {
                const double sw = ccw(from, to);
                if (sw > 1e-12 && sw < kPi + 1e-12 && inSweep(aa, from, sw)) {
                    start = from;
                    sweep = sw;
                    return true;
                }
            }
        }
    return false;
}

double DimensionEntity::measurement() const
{
    switch (kind) {
    case Kind::Linear:
    case Kind::Aligned: {
        const WorldPoint dir = kind == Kind::Aligned ? unit(p2 - p1) : dirOf(rotation);
        return std::abs(dot(p2 - p1, dir)) * style.linearFactor;
    }
    case Kind::Angular:
    case Kind::Angular3Point: {
        WorldPoint v;
        double s = 0, sw = 0;
        return angularGeometry(v, s, sw) ? sw : 0.0;
    }
    case Kind::Radius: return distance(p1, p2) * style.linearFactor;
    case Kind::Diameter: return 2.0 * distance(p1, p2) * style.linearFactor;
    case Kind::Ordinate: return (xOrdinate ? p1.x : p1.y) * style.linearFactor;
    case Kind::ArcLength: {
        const double a1 = std::atan2(p1.y - p3.y, p1.x - p3.x), a2 = std::atan2(p2.y - p3.y, p2.x - p3.x);
        double sw = ccw(a1, a2);
        if (sw < 1e-12)
            sw = 2 * kPi;
        return distance(p3, p1) * sw * style.linearFactor;
    }
    case Kind::Jogged: return distance(p1, p2) * style.linearFactor;
    }
    return 0.0;
}

QString DimensionEntity::displayText() const
{
    QString measured = isAngular() ? style.formatAngle(measurement()) : style.formatLinear(measurement());
    // Tolerância simétrica: na mesma linha (1.12±0.05).
    if (style.tolDisplay == 1 && !isAngular())
        measured += QChar(0x00B1) + style.formatTolerance(style.tolUpper);
    // Limites: o texto é feito pelo desenho (dois valores empilhados), aqui fica o de cima.
    if (style.tolDisplay == 3 && !isAngular())
        measured = style.prefix + style.formatTolerance(measurement() + style.tolUpper) + style.suffix;
    // Unidades alternativas entre colchetes, como no AutoCAD.
    if (style.altEnabled && !isAngular())
        measured += (style.altBelow ? QStringLiteral("\n[") : QStringLiteral(" [")) + style.formatAlternate(measurement())
                    + QStringLiteral("]");
    // Como no CAD: um prefixo no estilo entra no lugar do R / Ø.
    if (style.prefix.isEmpty()) {
        if (kind == Kind::Radius || kind == Kind::Jogged)
            measured.prepend(QLatin1Char('R'));
        else if (kind == Kind::Diameter)
            measured.prepend(QChar(0x00D8));
    }
    // Símbolo do arco antes do número (DIMARCSYM 0); acima (1) é desenhado sobre o texto.
    if (kind == Kind::ArcLength && style.arcSymbol == 0)
        measured.prepend(QChar(0x2312));
    if (text.isEmpty())
        return measured;
    if (text == QLatin1String(" "))
        return QString(); // texto suprimido (como digitar espaço no CAD)
    QString t = text;
    t.replace(QLatin1String("<>"), measured);
    return t;
}

DimensionEntity::Key DimensionEntity::key() const
{
    return {kind, p1, p2, p3, p4, linePoint, textPos, textMoved, xOrdinate, rotation, text, hasTextAngle, textAngle, style, fontFamily};
}

const std::vector<EntityPtr>* DimensionEntity::parts() const
{
    const Key k = key();
    if (!m_parts || !m_key || !(*m_key == k)) {
        build();
        m_key = k;
    }
    return m_parts.get();
}

WorldPoint DimensionEntity::textCenter() const
{
    parts();
    return m_textCenter;
}

void DimensionEntity::setTextCenter(const WorldPoint& c)
{
    textPos = c;
    textMoved = true;
    if (kind != Kind::Radius && kind != Kind::Diameter)
        return;
    // O texto fica ao lado do ponto clicado: acha o ponto que põe o centro em c.
    const double r = distance(p1, p2);
    for (int i = 0; i < 60; ++i) {
        if (distance(textPos, p1) > 1e-12)
            p2 = p1 + unit(textPos - p1) * r;
        const WorldPoint now = textCenter();
        const WorldPoint err = c - now;
        if (std::hypot(err.x, err.y) < 1e-9)
            break;
        textPos = textPos + err;
    }
    if (distance(textPos, p1) > 1e-12)
        p2 = p1 + unit(textPos - p1) * r;
}

void DimensionEntity::build() const
{
    Builder b(*this);
    const QString str = displayText();
    const double w = str.isEmpty() ? 0.0 : b.fullWidth(str);
    const bool above = style.textVertical != 0;
    // Abaixo da linha de cota (DIMTAD 4): o texto vai para o outro lado.
    const double sideSign = style.textVertical == 4 ? -1.0 : 1.0;
    WorldPoint center;

    switch (kind) {
    case Kind::Linear:
    case Kind::Aligned: {
        const WorldPoint dir = kind == Kind::Aligned ? unit(p2 - p1) : dirOf(rotation);
        WorldPoint a, e;
        dimLineEnds(a, e);
        // Linhas de chamada.
        auto ext = [&](const WorldPoint& origin, const WorldPoint& foot, bool suppress) {
            const WorldPoint v = foot - origin;
            const double len = std::hypot(v.x, v.y);
            if (suppress || len < 1e-12)
                return;
            const WorldPoint u = v * (1.0 / len);
            // Comprimento fixo (DIMFXLON): a chamada começa a DIMFXL da linha de cota.
            const WorldPoint from = style.extFixed ? foot - u * std::min(len - b.exo, style.extFixedLength * b.S) : origin + u * b.exo;
            b.extLine(from, foot + u * b.exe);
        };
        ext(p1, a, style.suppressExt1);
        ext(p2, e, style.suppressExt2);
        const double len = distance(a, e);
        const WorldPoint along = len > 1e-12 ? unit(e - a) : dir;
        const double angle = style.textHorizontal ? 0.0 : readable(std::atan2(along.y, along.x));
        const WorldPoint up = perp(dirOf(angle)) * sideSign;
        // Quanto o texto ocupa ao longo da linha.
        const double textAlong = style.textHorizontal ? std::abs(along.x) * w + std::abs(along.y) * b.h : w;
        const bool horizontalCentered = style.textHorizontal || !above;
        bool arrowsIn = true, textIn = true;
        if (len < textAlong + 2 * b.gap + 2 * b.asz) {
            // Ajuste (DIMATFIT): o que sai primeiro quando não cabe.
            if (style.fit == 2 && len >= 2 * b.asz)
                textIn = false;
            else if (style.fit == 1 && len >= textAlong + 2 * b.gap)
                arrowsIn = false;
            else if (len >= textAlong + 2 * b.gap)
                arrowsIn = false;
            else if (len >= 2 * b.asz)
                textIn = false;
            else
                arrowsIn = textIn = false;
        }
        if (style.textInside) // DIMTIX: texto sempre entre as chamadas
            textIn = true;
        if (style.dimLineInside && !arrowsIn) // DIMSOXD: sem setas do lado de fora
            arrowsIn = true;
        WorldPoint mid = midpoint(a, e);
        // Posição horizontal do texto (DIMJUST).
        if (style.textJust == 1 || style.textJust == 2) {
            const double off = 2 * b.asz + b.gap + textAlong / 2.0;
            if (len > 2 * off)
                mid = style.textJust == 1 ? a + along * off : e - along * off;
        }
        // Linha de cota passando das chamadas (DIMDLE, com traço oblíquo).
        const double dle = b.ticks() ? style.dimLineExt * b.S : 0.0;
        if (dle > 0) {
            b.dimLine(a, a - along * dle);
            b.dimLine(e, e + along * dle);
        }
        // Suprimir metade da linha de cota (DIMSD1/DIMSD2): corta as partes do lado suprimido.
        const size_t dimFirst = b.out.size();
        if ((style.textJust == 3 || style.textJust == 4) && !textMoved) {
            // Texto sobre a linha de chamada, girado junto com ela.
            const WorldPoint foot = style.textJust == 3 ? a : e;
            const WorldPoint origin = style.textJust == 3 ? p1 : p2;
            const WorldPoint eu = distance(foot, origin) > 1e-12 ? unit(foot - origin) : perp(along);
            center = foot + eu * (b.exe + b.gap + w / 2.0);
            b.dimLine(a, e);
            const double ang = readable(std::atan2(eu.y, eu.x));
            b.text(center, hasTextAngle ? textAngle : ang, str);
            b.arrow(a, along);
            b.arrow(e, along * -1.0, 2);
            break;
        }
        if (textMoved) {
            center = textPos;
            b.dimLine(a, e);
        } else if (textIn) {
            center = horizontalCentered ? mid : mid + up * (b.gap + b.h / 2.0);
            if (horizontalCentered && !str.isEmpty()) {
                const double half = textAlong / 2.0 + b.gap;
                b.dimLine(a, mid - along * half);
                b.dimLine(mid + along * half, e);
            } else {
                b.dimLine(a, e);
            }
        } else {
            // Texto do lado de fora, depois da segunda linha de chamada.
            const double reach = (arrowsIn ? 0.0 : 2 * b.asz) + b.gap;
            center = e + along * (reach + textAlong / 2.0) + (horizontalCentered ? WorldPoint{0, 0} : up * (b.gap + b.h / 2.0));
            if (style.dimLineForced || arrowsIn)
                b.dimLine(a, e);
            b.dimLine(e, e + along * (reach + (horizontalCentered ? 0.0 : textAlong)));
        }
        if (style.suppressDim1 || style.suppressDim2) {
            // Tira os pedaços da linha de cota que ficam na metade suprimida.
            std::vector<EntityPtr> kept(b.out.begin(), b.out.begin() + long(dimFirst));
            const WorldPoint m = midpoint(a, e);
            for (size_t i = dimFirst; i < b.out.size(); ++i) {
                const EntityPtr& part = b.out[i];
                if (part->type() == EntityType::Line) {
                    auto l = std::static_pointer_cast<LineEntity>(part->clone());
                    const double t1 = dot(l->start - m, along), t2 = dot(l->end - m, along);
                    auto clipSide = [&](bool firstHalf) {
                        // firstHalf: o lado de "a" (t < 0)
                        if (firstHalf) {
                            if (t1 < 0 && t2 < 0)
                                return false;
                            if (t1 < 0)
                                l->start = m;
                            if (t2 < 0)
                                l->end = m;
                        } else {
                            if (t1 > 0 && t2 > 0)
                                return false;
                            if (t1 > 0)
                                l->start = m;
                            if (t2 > 0)
                                l->end = m;
                        }
                        return true;
                    };
                    bool keep = true;
                    if (style.suppressDim1)
                        keep = clipSide(true);
                    if (keep && style.suppressDim2)
                        keep = clipSide(false);
                    if (keep && distance(l->start, l->end) > 1e-12)
                        kept.push_back(l);
                } else {
                    kept.push_back(part);
                }
            }
            b.out = std::move(kept);
        }
        if (arrowsIn) {
            if (!style.suppressDim1)
                b.arrow(a, along);
            if (!style.suppressDim2)
                b.arrow(e, along * -1.0, 2);
        } else {
            if (!style.suppressDim1)
                b.dimLine(a, a - along * (2 * b.asz));
            if ((textIn || textMoved) && !style.suppressDim2)
                b.dimLine(e, e + along * (2 * b.asz));
            if (!style.suppressDim1)
                b.arrow(a, along * -1.0);
            if (!style.suppressDim2)
                b.arrow(e, along, 2);
        }
        b.text(center, hasTextAngle ? textAngle : angle, str);
        break;
    }
    case Kind::Angular:
    case Kind::Angular3Point: {
        WorldPoint v;
        double start = 0, sweep = 0;
        if (!angularGeometry(v, start, sweep))
            break;
        const double r = distance(v, linePoint);
        // Linhas de chamada (quando o arco fica além das linhas medidas).
        auto ext = [&](double ang, double reach, bool suppress) {
            const WorldPoint u = dirOf(ang);
            if (suppress || r <= reach)
                return;
            b.extLine(v + u * (std::max(reach, 0.0) + b.exo), v + u * (r + b.exe));
        };
        auto reachOf = [&](const WorldPoint& q1, const WorldPoint& q2, double ang) {
            const WorldPoint u = dirOf(ang);
            return std::max(dot(q1 - v, u), dot(q2 - v, u));
        };
        if (kind == Kind::Angular3Point) {
            const bool firstIsP1 = std::abs(normalizeAngle(std::atan2(p1.y - v.y, p1.x - v.x)) - normalizeAngle(start)) < 1e-9;
            ext(start, distance(v, firstIsP1 ? p1 : p2), style.suppressExt1);
            ext(start + sweep, distance(v, firstIsP1 ? p2 : p1), style.suppressExt2);
        } else {
            const double l1 = std::atan2(p2.y - p1.y, p2.x - p1.x);
            const bool firstIsLine1 = std::abs(std::sin(start - l1)) < 1e-9;
            ext(start, firstIsLine1 ? reachOf(p1, p2, start) : reachOf(p3, p4, start), style.suppressExt1);
            ext(start + sweep, firstIsLine1 ? reachOf(p3, p4, start + sweep) : reachOf(p1, p2, start + sweep),
                style.suppressExt2);
        }
        auto arc = std::make_shared<ArcEntity>(v, r, start, sweep);
        b.add(arc, style.dimLineColor, style.dimLineWeight);
        const WorldPoint t1 = v + dirOf(start) * r, t2 = v + dirOf(start + sweep) * r;
        const WorldPoint u1 = perp(dirOf(start)), u2 = perp(dirOf(start + sweep)) * -1.0;
        const bool arrowsIn = r * sweep >= 2 * b.asz + 1e-12;
        b.arrow(t1, arrowsIn ? u1 : u1 * -1.0);
        b.arrow(t2, arrowsIn ? u2 : u2 * -1.0, 2);
        const double mid = start + sweep / 2.0;
        const double angle = style.textHorizontal ? 0.0 : readable(mid - kPi / 2.0);
        center = textMoved ? textPos : v + dirOf(mid) * (r + (above ? b.gap + b.h / 2.0 : 0.0));
        b.text(center, hasTextAngle ? textAngle : angle, str);
        break;
    }
    case Kind::Radius:
    case Kind::Diameter: {
        const double r = distance(p1, p2);
        const WorldPoint target = textMoved ? textPos : p2 + unit(p2 - p1) * (2 * b.asz + b.gap);
        WorldPoint u = unit(target - p1);
        if (distance(target, p1) < 1e-12)
            u = unit(p2 - p1);
        const double dist = distance(target, p1);
        const WorldPoint q = p1 + u * r, q0 = p1 - u * r;
        const double angle = style.textHorizontal ? 0.0 : readable(std::atan2(u.y, u.x));
        const WorldPoint up = perp(dirOf(angle));
        const bool horizontalCentered = style.textHorizontal || !above;
        if (dist > r + 1e-12) {
            const WorldPoint foot = p1 + u * dist;
            const double textAlong = style.textHorizontal ? std::abs(u.x) * w + std::abs(u.y) * b.h : w;
            center = foot + u * (b.gap + textAlong / 2.0) + (horizontalCentered ? WorldPoint{0, 0} : up * (b.gap + b.h / 2.0));
            b.dimLine(kind == Kind::Diameter ? q0 : q, foot + u * (horizontalCentered ? 0.0 : textAlong + b.gap));
            b.arrow(q, u);
            if (kind == Kind::Diameter)
                b.arrow(q0, u, 2);
            // Marca de centro (o texto está fora).
            const double cen = style.centerMark * b.S;
            if (cen > 0 && kind == Kind::Radius) {
                b.line(p1 - WorldPoint{cen, 0}, p1 + WorldPoint{cen, 0}, style.dimLineColor);
                b.line(p1 - WorldPoint{0, cen}, p1 + WorldPoint{0, cen}, style.dimLineColor);
            }
        } else {
            const WorldPoint foot = p1 + u * dist;
            center = horizontalCentered ? foot : foot + up * (b.gap + b.h / 2.0);
            b.dimLine(kind == Kind::Diameter ? q0 : p1, q);
            b.arrow(q, u * -1.0);
            if (kind == Kind::Diameter)
                b.arrow(q0, u, 2);
        }
        b.text(center, hasTextAngle ? textAngle : angle, str);
        break;
    }
    case Kind::Ordinate: {
        // xOrdinate: chamada vertical (mede E); senão horizontal (mede N).
        const WorldPoint axis = xOrdinate ? WorldPoint{0, 1} : WorldPoint{1, 0};
        const WorldPoint side = xOrdinate ? WorldPoint{1, 0} : WorldPoint{0, 1};
        const double along = dot(p2 - p1, axis);
        const double sgn = along < 0 ? -1.0 : 1.0;
        const WorldPoint s = p1 + axis * (sgn * b.exo);
        const double offset = dot(p2 - p1, side);
        WorldPoint end = p1 + axis * along;
        if (std::abs(offset) > 1e-9) {
            // Dobra: sobe, faz a diagonal e chega ao fim.
            const double jog = std::min(std::abs(along) / 3.0, 2 * b.asz);
            const WorldPoint j2 = p1 + axis * (along - sgn * jog) + side * offset;
            const WorldPoint j1 = p1 + axis * (along - sgn * 2 * jog);
            b.extLine(s, j1);
            b.extLine(j1, j2);
            end = p1 + axis * along + side * offset;
            b.extLine(j2, end);
        } else {
            b.extLine(s, end);
        }
        const WorldPoint dir = axis * sgn;
        const double angle = style.textHorizontal ? 0.0 : readable(std::atan2(dir.y, dir.x));
        const double textAlong = style.textHorizontal ? std::abs(dir.x) * w + std::abs(dir.y) * b.h : w;
        center = textMoved ? textPos : end + dir * (b.gap + textAlong / 2.0);
        b.text(center, hasTextAngle ? textAngle : angle, str);
        break;
    }
    case Kind::ArcLength: {
        const WorldPoint v = p3;
        const double r = distance(v, p1);
        const double a1 = std::atan2(p1.y - v.y, p1.x - v.x);
        double sweep = ccw(a1, std::atan2(p2.y - v.y, p2.x - v.x));
        if (sweep < 1e-12)
            sweep = 2 * kPi;
        const double R = std::max(distance(v, linePoint), 1e-9);
        const double sgn = R >= r ? 1.0 : -1.0;
        // Ângulo menor que 90°: chamadas paralelas à bissetriz; senão, radiais (como no AutoCAD).
        const WorldPoint mid = dirOf(a1 + sweep / 2.0);
        auto endOnArc = [&](const WorldPoint& q, double ang, WorldPoint& e) {
            if (sweep < kPi / 2.0) {
                // q + t·mid com |…| = R
                const WorldPoint w = q - v;
                const double bq = dot(w, mid), cq = dot(w, w) - R * R;
                const double disc = bq * bq - cq;
                if (disc >= 0) {
                    const double t1 = -bq + std::sqrt(disc), t2 = -bq - std::sqrt(disc);
                    const double t = sgn > 0 ? std::max(t1, t2) : (std::abs(t1) < std::abs(t2) ? t1 : t2);
                    e = q + mid * t;
                    return;
                }
            }
            e = v + dirOf(ang) * R;
        };
        WorldPoint e1, e2;
        endOnArc(p1, a1, e1);
        endOnArc(p2, a1 + sweep, e2);
        auto ext = [&](const WorldPoint& q, const WorldPoint& e, bool suppress) {
            if (suppress || distance(q, e) <= b.exo)
                return;
            const WorldPoint u = unit(e - q);
            b.extLine(q + u * b.exo, e + u * b.exe);
        };
        ext(p1, e1, style.suppressExt1);
        ext(p2, e2, style.suppressExt2);
        const double s1 = std::atan2(e1.y - v.y, e1.x - v.x);
        double sw = ccw(s1, std::atan2(e2.y - v.y, e2.x - v.x));
        if (sw < 1e-12)
            sw = sweep;
        b.add(std::make_shared<ArcEntity>(v, R, s1, sw), style.dimLineColor, style.dimLineWeight);
        const bool arrowsIn = R * sw >= 2 * b.asz + 1e-12;
        const WorldPoint u1 = perp(dirOf(s1)), u2 = perp(dirOf(s1 + sw)) * -1.0;
        b.arrow(e1, arrowsIn ? u1 : u1 * -1.0);
        b.arrow(e2, arrowsIn ? u2 : u2 * -1.0, 2);
        const double m = s1 + sw / 2.0;
        const double angle = style.textHorizontal ? 0.0 : readable(m - kPi / 2.0);
        center = textMoved ? textPos : v + dirOf(m) * (R + (above ? b.gap + b.h / 2.0 : 0.0));
        b.text(center, hasTextAngle ? textAngle : angle, str);
        if (style.arcSymbol == 1 && !str.isEmpty()) {
            // Arquinho sobre o texto.
            const double ta = hasTextAngle ? textAngle : angle;
            const WorldPoint up = perp(dirOf(ta));
            const double half = std::min(w, 4.0 * b.h) / 2.0;
            const double rr = half / std::sin(kPi / 3.0);
            const WorldPoint apex = center + up * (b.h / 2.0 + b.gap);
            const WorldPoint cc = apex - up * rr;
            b.add(std::make_shared<ArcEntity>(cc, rr, ta + kPi / 2.0 - kPi / 3.0, 2.0 * kPi / 3.0), style.textColor);
        }
        break;
    }
    case Kind::Jogged: {
        const double r = distance(p1, p2);
        const WorldPoint u = distance(p1, p2) > 1e-12 ? unit(p2 - p1) : WorldPoint{1, 0};
        const WorldPoint n = perp(u);
        const double off = dot(p3 - p1, n); // distância entre a linha radial e a do centro deslocado
        const double along3 = dot(p3 - p1, u);
        const double along4 = dot(p4 - p1, u);
        const double s = along3 >= r ? 1.0 : -1.0;
        const double h = std::abs(off);
        // Quebra a 45° (DIMJOGANG) com o meio em p4.
        const WorldPoint A = p1 + n * off + u * (along4 + s * h / 2.0);
        const WorldPoint B = p1 + u * (along4 - s * h / 2.0);
        b.dimLine(p3, A);
        b.dimLine(A, B);
        const WorldPoint tgt = textMoved ? textPos : p2 + u * (2 * b.asz + b.gap);
        const double tAlong = dot(tgt - p1, u);
        const double angle = style.textHorizontal ? 0.0 : readable(std::atan2(u.y, u.x));
        const WorldPoint up = perp(dirOf(angle));
        const bool horizontalCentered = style.textHorizontal || !above;
        const double far = std::max({along4 - s * h / 2.0, r, tAlong});
        const double nearA = std::min({along4 - s * h / 2.0, r, tAlong});
        b.dimLine(p1 + u * nearA, p1 + u * far);
        b.arrow(p2, unit(B - p2));
        center = textMoved ? textPos : p1 + u * tAlong;
        if (!horizontalCentered && !textMoved)
            center = center + up * (b.gap + b.h / 2.0);
        b.text(center, hasTextAngle ? textAngle : angle, str);
        (void)r;
        break;
    }
    }
    m_textCenter = center;
    m_parts = std::make_shared<const std::vector<EntityPtr>>(std::move(b.out));
}

void DimensionEntity::segments(std::vector<Segment>& out, double pixelsPerMeter) const
{
    for (const EntityPtr& e : *parts())
        e->segments(out, pixelsPerMeter);
}

void DimensionEntity::hitSegments(std::vector<Segment>& out, double pixelsPerMeter) const
{
    for (const EntityPtr& e : *parts())
        e->hitSegments(out, pixelsPerMeter);
}

void DimensionEntity::texts(std::vector<TextPlacement>& out) const
{
    for (const EntityPtr& e : *parts())
        e->texts(out);
}

void DimensionEntity::snapPoints(std::vector<SnapPoint>& out) const
{
    for (const EntityPtr& e : *parts())
        if (e->type() == EntityType::Line || e->type() == EntityType::Arc)
            e->snapPoints(out);
    out.push_back({SnapType::Node, p1});
    if (kind != Kind::Radius && kind != Kind::Diameter)
        out.push_back({SnapType::Node, p2});
}

void DimensionEntity::grips(std::vector<WorldPoint>& out) const
{
    switch (kind) {
    case Kind::Linear:
    case Kind::Aligned: {
        WorldPoint a, e;
        dimLineEnds(a, e);
        out.insert(out.end(), {p1, p2, a, e, textCenter()});
        break;
    }
    case Kind::Angular: out.insert(out.end(), {p1, p2, p3, p4, linePoint, textCenter()}); break;
    case Kind::Angular3Point: out.insert(out.end(), {p1, p2, p3, linePoint, textCenter()}); break;
    case Kind::Radius:
    case Kind::Diameter: out.insert(out.end(), {p1, p2, textCenter()}); break;
    case Kind::Ordinate: out.insert(out.end(), {p1, p2, textCenter()}); break;
    case Kind::ArcLength: out.insert(out.end(), {p1, p2, linePoint, textCenter()}); break;
    case Kind::Jogged: out.insert(out.end(), {p2, p3, p4, textCenter()}); break;
    }
}

bool DimensionEntity::moveGrip(int index, const WorldPoint& to)
{
    auto moveText = [&] {
        textPos = to;
        textMoved = true;
        return true;
    };
    switch (kind) {
    case Kind::Linear:
    case Kind::Aligned:
        if (index == 0)
            p1 = to;
        else if (index == 1)
            p2 = to;
        else if (index == 2 || index == 3)
            linePoint = to;
        else if (index == 4)
            return moveText();
        else
            return false;
        return true;
    case Kind::Angular:
    case Kind::Angular3Point: {
        WorldPoint* pts[] = {&p1, &p2, &p3, kind == Kind::Angular ? &p4 : &linePoint, &linePoint};
        const int last = kind == Kind::Angular ? 5 : 4;
        if (index == last)
            return moveText();
        if (index < 0 || index > last - 1)
            return false;
        *pts[index] = to;
        return true;
    }
    case Kind::Radius:
    case Kind::Diameter:
        if (index == 0) {
            const WorldPoint d = to - p1;
            move(d.x, d.y);
            return true;
        }
        if (index == 1) {
            p2 = to;
            return true;
        }
        if (index == 2) {
            // O ponto na curva acompanha a direção do texto.
            const double r = distance(p1, p2);
            p2 = p1 + unit(to - p1) * r;
            return moveText();
        }
        return false;
    case Kind::Ordinate:
        if (index == 0)
            p1 = to;
        else if (index == 1)
            p2 = to;
        else if (index == 2)
            return moveText();
        else
            return false;
        return true;
    case Kind::ArcLength: {
        const double r = distance(p3, p1);
        if (index == 0 || index == 1) { // as pontas andam sobre o arco
            (index == 0 ? p1 : p2) = p3 + unit(to - p3) * r;
            return true;
        }
        if (index == 2) {
            linePoint = to;
            return true;
        }
        return index == 3 && moveText();
    }
    case Kind::Jogged:
        if (index == 0) {
            p2 = p1 + unit(to - p1) * distance(p1, p2);
            return true;
        }
        if (index == 1) {
            p3 = to;
            return true;
        }
        if (index == 2) {
            p4 = to;
            return true;
        }
        if (index == 3) {
            const double r = distance(p1, p2);
            p2 = p1 + unit(to - p1) * r;
            return moveText();
        }
        return false;
    }
    return false;
}

void DimensionEntity::move(double dx, double dy)
{
    const WorldPoint d{dx, dy};
    for (WorldPoint* p : {&p1, &p2, &p3, &p4, &linePoint, &textPos})
        *p = *p + d;
}

void DimensionEntity::rotate(const WorldPoint& center, double angle)
{
    for (WorldPoint* p : {&p1, &p2, &p3, &p4, &linePoint, &textPos})
        *p = rotatePoint(*p, center, angle);
    rotation = normalizeAngle(rotation + angle);
}

void DimensionEntity::mirror(const WorldPoint& a, const WorldPoint& b)
{
    for (WorldPoint* p : {&p1, &p2, &p3, &p4, &linePoint, &textPos})
        *p = reflectPoint(*p, a, b);
    const double axis = std::atan2(b.y - a.y, b.x - a.x);
    rotation = normalizeAngle(2 * axis - rotation);
}

void DimensionEntity::scale(const WorldPoint& center, double factor)
{
    for (WorldPoint* p : {&p1, &p2, &p3, &p4, &linePoint, &textPos})
        *p = scalePoint(*p, center, factor);
}

std::vector<EntityPtr> DimensionEntity::exploded() const
{
    std::vector<EntityPtr> out;
    for (const EntityPtr& e : *parts()) {
        std::shared_ptr<Entity> c = e->clone();
        c->props.layer = props.layer;
        if (c->props.color.isByBlock())
            c->props.color = props.color;
        if (c->props.linetype.compare(QLatin1String("ByBlock"), Qt::CaseInsensitive) == 0)
            c->props.linetype = props.linetype;
        if (c->props.lineweight == kLineweightByBlock)
            c->props.lineweight = props.lineweight;
        c->space = space;
        c->elevation = elevation;
        out.push_back(c);
    }
    return out;
}
