#include "Properties.h"

#include <QCoreApplication>
#include <QLocale>
#include <QRegularExpression>

#include <algorithm>
#include <cmath>

namespace {

struct NamedColor
{
    int index;
    const char* english;
    const char* portuguese;
};

const NamedColor kNamedColors[] = {
    {1, QT_TRANSLATE_NOOP("Color", "Red"), "Vermelho"},     {2, QT_TRANSLATE_NOOP("Color", "Yellow"), "Amarelo"},
    {3, QT_TRANSLATE_NOOP("Color", "Green"), "Verde"},      {4, QT_TRANSLATE_NOOP("Color", "Cyan"), "Ciano"},
    {5, QT_TRANSLATE_NOOP("Color", "Blue"), "Azul"},        {6, QT_TRANSLATE_NOOP("Color", "Magenta"), "Magenta"},
    {7, QT_TRANSLATE_NOOP("Color", "White"), "Branco"},
};

} // namespace

QColor aciColor(int index)
{
    // Cores fixas do padrão do AutoCAD
    switch (index) {
    case 1: return QColor(255, 0, 0);
    case 2: return QColor(255, 255, 0);
    case 3: return QColor(0, 255, 0);
    case 4: return QColor(0, 255, 255);
    case 5: return QColor(0, 0, 255);
    case 6: return QColor(255, 0, 255);
    case 7: return QColor(255, 255, 255);
    case 8: return QColor(128, 128, 128);
    case 9: return QColor(192, 192, 192);
    default: break;
    }
    if (index >= 250 && index <= 255) {
        static const int grays[] = {51, 91, 132, 173, 214, 255};
        const int g = grays[index - 250];
        return QColor(g, g, g);
    }
    if (index < 10 || index > 249)
        return QColor(255, 255, 255);

    // 10..249: 24 matizes (de 15 em 15 graus), 10 variações de brilho/saturação.
    const int hue = ((index / 10) - 1) * 15;
    const int variant = index % 10;
    static const double values[] = {1.0, 1.0, 0.8, 0.8, 0.6, 0.6, 0.5, 0.5, 0.3, 0.3};
    const double v = values[variant];
    const double s = (variant % 2 == 0) ? 1.0 : 0.5;
    return QColor::fromHsvF(hue / 360.0, s, v);
}

QColor Color::toQColor() const
{
    switch (kind) {
    case Kind::Index: return aciColor(index);
    case Kind::True: return QColor::fromRgb(rgb);
    default: return QColor(255, 255, 255);
    }
}

QString Color::displayName() const
{
    switch (kind) {
    case Kind::ByLayer: return QStringLiteral("ByLayer");
    case Kind::ByBlock: return QStringLiteral("ByBlock");
    case Kind::Index:
        for (const NamedColor& n : kNamedColors)
            if (n.index == index)
                return QCoreApplication::translate("Color", n.english);
        return QCoreApplication::translate("Color", "Color %1").arg(index);
    case Kind::True: {
        const QColor q = QColor::fromRgb(rgb);
        return QStringLiteral("RGB %1,%2,%3").arg(q.red()).arg(q.green()).arg(q.blue());
    }
    }
    return {};
}

bool Color::parse(const QString& raw, Color& out)
{
    const QString text = raw.trimmed();
    const QString upper = text.toUpper();
    if (upper == QLatin1String("BYLAYER") || upper == QLatin1String("POR LAYER") || upper == QLatin1String("PORLAYER")) {
        out = byLayer();
        return true;
    }
    if (upper == QLatin1String("BYBLOCK") || upper == QLatin1String("POR BLOCO") || upper == QLatin1String("PORBLOCO")) {
        out = byBlock();
        return true;
    }
    for (const NamedColor& n : kNamedColors) {
        if (upper == QString::fromLatin1(n.english).toUpper() || upper == QString::fromUtf8(n.portuguese).toUpper()
            || upper == QCoreApplication::translate("Color", n.english).toUpper()) {
            out = fromIndex(n.index);
            return true;
        }
    }
    QString numbers = upper;
    numbers.remove(QStringLiteral("RGB")).remove(QStringLiteral("COLOR")).remove(QStringLiteral("COR"));
    const QStringList parts = numbers.split(QRegularExpression(QStringLiteral("[,;\\s]+")), Qt::SkipEmptyParts);
    if (parts.size() == 1) {
        bool ok = false;
        const int i = parts[0].toInt(&ok);
        if (ok && i >= 1 && i <= 255) {
            out = fromIndex(i);
            return true;
        }
    } else if (parts.size() == 3) {
        int rgbValues[3];
        for (int k = 0; k < 3; ++k) {
            bool ok = false;
            rgbValues[k] = parts[k].toInt(&ok);
            if (!ok || rgbValues[k] < 0 || rgbValues[k] > 255)
                return false;
        }
        out = fromRgb(QColor(rgbValues[0], rgbValues[1], rgbValues[2]));
        return true;
    }
    return false;
}

const std::vector<LinetypeDef>& linetypes()
{
    // Padrões do acad.lin (em unidades do desenho; ajuste com LTSCALE).
    static const std::vector<LinetypeDef> list = {
        {QStringLiteral("Continuous"), QStringLiteral("Solid line"), {}},
        {QStringLiteral("Dashed"), QStringLiteral("__ __ __ __"), {0.5, -0.25}},
        {QStringLiteral("Hidden"), QStringLiteral("_ _ _ _ _ _"), {0.25, -0.125}},
        {QStringLiteral("Center"), QStringLiteral("____ _ ____ _"), {1.25, -0.25, 0.25, -0.25}},
        {QStringLiteral("DashDot"), QStringLiteral("__ . __ . __"), {0.5, -0.25, 0.0, -0.25}},
        {QStringLiteral("Phantom"), QStringLiteral("_____ _ _ _____"), {1.25, -0.25, 0.25, -0.25, 0.25, -0.25}},
        {QStringLiteral("Dot"), QStringLiteral(". . . . . ."), {0.0, -0.25}},
        {QStringLiteral("Divide"), QStringLiteral("__ . . __ . ."), {0.5, -0.25, 0.0, -0.25, 0.0, -0.25}},
        {QStringLiteral("Border"), QStringLiteral("__ __ . __ __ ."), {0.5, -0.25, 0.5, -0.25, 0.0, -0.25}},
    };
    return list;
}

const LinetypeDef* findLinetype(const QString& name)
{
    for (const LinetypeDef& lt : linetypes())
        if (lt.name.compare(name, Qt::CaseInsensitive) == 0)
            return &lt;
    return nullptr;
}

const std::vector<int>& standardLineweights()
{
    static const std::vector<int> list = {0,  5,  9,  13, 15, 18, 20, 25, 30, 35, 40, 50, 53, 60,
                                          70, 80, 90, 100, 106, 120, 140, 158, 200, 211};
    return list;
}

QString lineweightName(int lw)
{
    switch (lw) {
    case kLineweightByLayer: return QStringLiteral("ByLayer");
    case kLineweightByBlock: return QStringLiteral("ByBlock");
    case kLineweightDefault: return QCoreApplication::translate("Color", "Default");
    default: return QStringLiteral("%1 mm").arg(QLocale().toString(lw / 100.0, 'f', 2));
    }
}

bool isValidName(const QString& name)
{
    if (name.trimmed().isEmpty() || name.size() > 255)
        return false;
    static const QString forbidden = QStringLiteral("<>/\\\":;?*|,=`");
    for (QChar ch : name)
        if (forbidden.contains(ch))
            return false;
    return true;
}

// ---------------------------------------------------------------- filtros de layer

namespace {
bool wildcardMatch(const QString& patterns, const QString& text)
{
    const QString list = patterns.trimmed();
    if (list.isEmpty())
        return true;
    bool hasPositive = false, included = false;
    for (const QString& part : list.split(QLatin1Char(','), Qt::SkipEmptyParts)) {
        QString p = part.trimmed();
        const bool negate = p.startsWith(QLatin1Char('~')); // ~ = "menos estes", como no AutoCAD
        if (negate)
            p = p.mid(1);
        const QRegularExpression re(QRegularExpression::wildcardToRegularExpression(p),
                                    QRegularExpression::CaseInsensitiveOption);
        const bool hit = re.match(text).hasMatch();
        if (negate && hit)
            return false;
        if (!negate) {
            hasPositive = true;
            included |= hit;
        }
    }
    return !hasPositive || included;
}
} // namespace

bool LayerFilter::matches(const Layer& l) const
{
    auto state = [](int want, bool value) { return want < 0 || (want == 1) == value; };
    if (!state(on, l.on) || !state(frozen, l.frozen) || !state(locked, l.locked) || !state(plot, l.plot))
        return false;
    if (!color.trimmed().isEmpty()) {
        Color c;
        if (Color::parse(color.trimmed(), c) && !(c == l.color))
            return false;
    }
    if (!linetype.trimmed().isEmpty() && !wildcardMatch(linetype, l.linetype))
        return false;
    return wildcardMatch(namePattern, l.name);
}

QString transparencyName(int t)
{
    if (t == kTransparencyByLayer)
        return QStringLiteral("ByLayer");
    if (t == kTransparencyByBlock)
        return QStringLiteral("ByBlock");
    return QString::number(std::clamp(t, 0, 90));
}

bool parseTransparency(const QString& text, int& out)
{
    const QString u = text.trimmed().toUpper();
    if (u == QLatin1String("BYLAYER") || u == QLatin1String("PORLAYER") || u == QLatin1String("BL")) {
        out = kTransparencyByLayer;
        return true;
    }
    if (u == QLatin1String("BYBLOCK") || u == QLatin1String("PORBLOCO") || u == QLatin1String("BB")) {
        out = kTransparencyByBlock;
        return true;
    }
    bool ok = false;
    QString n = u;
    n.remove(QLatin1Char('%'));
    const int v = n.toInt(&ok);
    if (!ok || v < 0 || v > 90)
        return false;
    out = v;
    return true;
}

int transparencyToDxf(int t)
{
    if (t == kTransparencyByBlock)
        return 0x01000000;
    const int pct = std::clamp(t, 0, 90);
    const int alpha = int(std::lround(255.0 * (100 - pct) / 100.0));
    return 0x02000000 | alpha;
}

int transparencyFromDxf(int v)
{
    if (v & 0x01000000)
        return kTransparencyByBlock;
    if (!(v & 0x02000000))
        return kTransparencyByLayer;
    const int alpha = v & 0xff;
    return std::clamp(int(std::lround(100.0 - alpha * 100.0 / 255.0)), 0, 90);
}
