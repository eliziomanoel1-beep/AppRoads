// Gravação em DXF R12 (AC1009), o formato antigo que quase todo programa abre.
// Como no "Salvar como R12" do AutoCAD: o que o R12 não tem (MTEXT, cotas, hachuras,
// splines, elipses, tabelas, multileaders...) vai como linhas, polilinhas e textos simples.
// Só o Model; layouts e viewports não existem no R12 desta forma.
#include "Dxf.h"

#include "Entity.h"

#include <QSet>

#include <cmath>

namespace {

QString n(double v)
{
    if (std::abs(v) < 1e-14)
        v = 0.0;
    return QString::number(v, 'g', 16);
}

// Texto em ANSI (Latin-1); o que não cabe vai como \U+XXXX.
QString r12Text(const QString& s)
{
    QString out;
    for (const QChar c : s) {
        const char16_t u = c.unicode();
        if (u == u'\n' || u == u'\r')
            out += QLatin1Char(' ');
        else if (u < 256)
            out += c;
        else
            out += QStringLiteral("\\U+%1").arg(uint(u), 4, 16, QLatin1Char('0')).toUpper().replace(QStringLiteral("\\U+"), QStringLiteral("\\U+"));
    }
    return out;
}

// Nome de tabela válido no R12: até 31 letras, números, $ - _ (o resto vira _).
QString r12Name(const QString& s)
{
    QString out;
    for (const QChar c : s.toUpper())
        out += (c.isLetterOrNumber() && c.unicode() < 128) || c == QLatin1Char('$') || c == QLatin1Char('-') || c == QLatin1Char('_')
                   ? c
                   : QLatin1Char('_');
    return out.left(31).isEmpty() ? QStringLiteral("_") : out.left(31);
}

int nearestAci(QRgb rgb)
{
    int best = 7;
    double bestD = 1e30;
    for (int i = 1; i <= 255; ++i) {
        const QColor c = aciColor(i);
        const double d = std::pow(c.red() - qRed(rgb), 2) + std::pow(c.green() - qGreen(rgb), 2) + std::pow(c.blue() - qBlue(rgb), 2);
        if (d < bestD) {
            bestD = d;
            best = i;
        }
    }
    return best;
}

class R12Writer
{
public:
    explicit R12Writer(const Document& doc) : m_doc(doc) {}

    QByteArray run()
    {
        header();
        tables();
        blocks();
        p(0, QStringLiteral("SECTION"));
        p(2, QStringLiteral("ENTITIES"));
        for (const auto& [id, e] : m_doc.inDrawOrder())
            if (e->space == 0)
                entity(*e, QString());
        p(0, QStringLiteral("ENDSEC"));
        p(0, QStringLiteral("EOF"));
        return m_out.toLatin1();
    }

private:
    void p(int code, const QString& v)
    {
        m_out += QString::number(code).rightJustified(3, QLatin1Char(' '));
        m_out += QLatin1Char('\n');
        m_out += v;
        m_out += QLatin1Char('\n');
    }
    void p(int code, double v) { p(code, n(v)); }
    void pi(int code, int v) { p(code, QString::number(v)); }
    void pt(int code, const WorldPoint& w, double z = 0.0)
    {
        p(code, w.x);
        p(code + 10, w.y);
        p(code + 20, z);
    }

    QString layerName(const QString& l) const { return r12Name(l.isEmpty() ? QStringLiteral("0") : l); }

    void common(const QString& type, const Entity& e, const QString& layerOverride = QString())
    {
        p(0, type);
        p(8, layerName(layerOverride.isEmpty() ? e.props.layer : layerOverride));
        const QString& lt = e.props.linetype;
        if (!lt.isEmpty() && lt.compare(QLatin1String(kByLayer), Qt::CaseInsensitive) != 0)
            p(6, lt.compare(QLatin1String(kByBlock), Qt::CaseInsensitive) == 0 ? QStringLiteral("BYBLOCK") : r12Name(lt));
        switch (e.props.color.kind) {
        case Color::Kind::ByLayer: break;
        case Color::Kind::ByBlock: pi(62, 0); break;
        case Color::Kind::Index: pi(62, e.props.color.index); break;
        case Color::Kind::True: pi(62, nearestAci(e.props.color.rgb)); break;
        }
    }

    void header()
    {
        Box ext = m_doc.bounds(1.0);
        if (!ext.valid())
            ext = Box::fromCorners({0, 0}, {100, 100});
        p(0, QStringLiteral("SECTION"));
        p(2, QStringLiteral("HEADER"));
        p(9, QStringLiteral("$ACADVER"));
        p(1, QStringLiteral("AC1009"));
        p(9, QStringLiteral("$DWGCODEPAGE"));
        p(3, QStringLiteral("ANSI_1252"));
        p(9, QStringLiteral("$INSBASE"));
        pt(10, {0, 0});
        p(9, QStringLiteral("$EXTMIN"));
        pt(10, {ext.minX, ext.minY});
        p(9, QStringLiteral("$EXTMAX"));
        pt(10, {ext.maxX, ext.maxY});
        p(9, QStringLiteral("$LIMMIN"));
        p(10, ext.minX);
        p(20, ext.minY);
        p(9, QStringLiteral("$LIMMAX"));
        p(10, ext.maxX);
        p(20, ext.maxY);
        p(9, QStringLiteral("$LTSCALE"));
        p(40, m_doc.linetypeScale());
        p(9, QStringLiteral("$CLAYER"));
        p(8, layerName(m_doc.currentLayer()));
        p(0, QStringLiteral("ENDSEC"));
    }

    void tables()
    {
        p(0, QStringLiteral("SECTION"));
        p(2, QStringLiteral("TABLES"));
        // Tipos de linha: os conhecidos com o padrão; os outros como contínuos.
        std::vector<LinetypeDef> lts;
        lts.push_back({QStringLiteral("CONTINUOUS"), QStringLiteral("Solid line"), {}});
        QSet<QString> seen{QStringLiteral("CONTINUOUS")};
        auto note = [&](const QString& name) {
            if (name.isEmpty() || name.compare(QLatin1String(kByLayer), Qt::CaseInsensitive) == 0
                || name.compare(QLatin1String(kByBlock), Qt::CaseInsensitive) == 0 || seen.contains(r12Name(name)))
                return;
            seen.insert(r12Name(name));
            const LinetypeDef* def = findLinetype(name);
            lts.push_back({r12Name(name), def ? def->description : name, def ? def->pattern : std::vector<double>{}});
        };
        for (const Layer& l : m_doc.layers())
            note(l.linetype);
        for (const auto& [id, e] : m_doc.entities())
            note(e->props.linetype);
        for (const auto& [key, def] : m_doc.blocks())
            for (const EntityPtr& e : def->entities)
                note(e->props.linetype);
        p(0, QStringLiteral("TABLE"));
        p(2, QStringLiteral("LTYPE"));
        pi(70, int(lts.size()));
        for (const LinetypeDef& lt : lts) {
            p(0, QStringLiteral("LTYPE"));
            p(2, lt.name);
            pi(70, 0);
            p(3, r12Text(lt.description));
            pi(72, 65);
            pi(73, int(lt.pattern.size()));
            double total = 0.0;
            for (double d : lt.pattern)
                total += std::abs(d);
            p(40, total);
            for (double d : lt.pattern)
                p(49, d);
        }
        p(0, QStringLiteral("ENDTAB"));

        p(0, QStringLiteral("TABLE"));
        p(2, QStringLiteral("LAYER"));
        pi(70, int(m_doc.layers().size()));
        QSet<QString> layerNames;
        for (const Layer& l : m_doc.layers()) {
            const QString name = layerName(l.name);
            if (layerNames.contains(name))
                continue;
            layerNames.insert(name);
            p(0, QStringLiteral("LAYER"));
            p(2, name);
            pi(70, (l.frozen ? 1 : 0) | (l.locked ? 4 : 0));
            int c = l.color.kind == Color::Kind::True ? nearestAci(l.color.rgb) : l.color.kind == Color::Kind::Index ? l.color.index : 7;
            pi(62, l.on ? c : -c);
            p(6, l.linetype.isEmpty() ? QStringLiteral("CONTINUOUS") : r12Name(l.linetype));
        }
        p(0, QStringLiteral("ENDTAB"));

        p(0, QStringLiteral("TABLE"));
        p(2, QStringLiteral("STYLE"));
        pi(70, 1);
        p(0, QStringLiteral("STYLE"));
        p(2, QStringLiteral("STANDARD"));
        pi(70, 0);
        p(40, 0.0);
        p(41, 1.0);
        p(50, 0.0);
        pi(71, 0);
        p(42, 2.5);
        p(3, QStringLiteral("txt"));
        p(4, QString());
        p(0, QStringLiteral("ENDTAB"));
        p(0, QStringLiteral("ENDSEC"));
    }

    void blocks()
    {
        p(0, QStringLiteral("SECTION"));
        p(2, QStringLiteral("BLOCKS"));
        for (const auto& [key, def] : m_doc.blocks()) {
            if (!def || def->name.startsWith(QLatin1Char('*')))
                continue;
            bool hasAtt = false;
            for (const EntityPtr& e : def->entities)
                hasAtt |= e->type() == EntityType::AttributeDefinition;
            p(0, QStringLiteral("BLOCK"));
            p(8, QStringLiteral("0"));
            p(2, r12Name(def->name));
            pi(70, hasAtt ? 2 : 0);
            pt(10, def->base);
            p(3, r12Name(def->name));
            for (const EntityPtr& e : def->entities)
                entity(*e, QString());
            p(0, QStringLiteral("ENDBLK"));
            p(8, QStringLiteral("0"));
        }
        p(0, QStringLiteral("ENDSEC"));
    }

    void textEnt(const Entity& e, const WorldPoint& at, double z, double h, double angle, const QString& s,
                 double widthFactor = 1.0, double oblique = 0.0)
    {
        if (s.trimmed().isEmpty())
            return;
        common(QStringLiteral("TEXT"), e);
        pt(10, at, z);
        p(40, h);
        p(1, r12Text(s));
        if (angle != 0.0)
            p(50, angle * 180.0 / kPi);
        if (widthFactor != 1.0)
            p(41, widthFactor);
        if (oblique != 0.0)
            p(51, oblique * 180.0 / kPi);
        p(7, QStringLiteral("STANDARD"));
    }

    // O que o R12 não tem: trechos viram polilinhas (encadeadas) e textos simples.
    void asGeometry(const Entity& e)
    {
        std::vector<Segment> segs;
        const Box b = e.bounds(1.0);
        const double extent = b.valid() ? std::max({b.maxX - b.minX, b.maxY - b.minY, 1e-6}) : 1.0;
        e.segments(segs, 2000.0 / extent);
        std::vector<WorldPoint> run;
        auto flush = [&] {
            if (run.size() >= 2) {
                common(QStringLiteral("POLYLINE"), e);
                pi(66, 1);
                pt(10, {0, 0}, 0.0);
                pi(70, 8);
                for (const WorldPoint& q : run) {
                    p(0, QStringLiteral("VERTEX"));
                    p(8, layerName(e.props.layer));
                    pt(10, q, e.zAt(q));
                    pi(70, 32);
                }
                p(0, QStringLiteral("SEQEND"));
                p(8, layerName(e.props.layer));
            }
            run.clear();
        };
        for (const Segment& s : segs) {
            if (!run.empty() && distance(run.back(), s.a) > 1e-9)
                flush();
            if (run.empty())
                run.push_back(s.a);
            run.push_back(s.b);
        }
        flush();
        std::vector<TextPlacement> texts;
        e.texts(texts);
        for (const TextPlacement& t : texts) {
            const double m = std::hypot(t.yAxis.x, t.yAxis.y);
            const double h = m * TextEntity::capHeight(t.family, t.bold, t.italic);
            const double xm = std::hypot(t.xAxis.x, t.xAxis.y);
            textEnt(e, t.origin, e.zAt(t.origin), h, std::atan2(t.xAxis.y, t.xAxis.x), t.text, m > 0.0 ? xm / m : 1.0);
        }
    }

    void entity(const Entity& e, const QString&)
    {
        switch (e.type()) {
        case EntityType::Point: {
            const auto& x = static_cast<const PointEntity&>(e);
            common(QStringLiteral("POINT"), e);
            pt(10, x.position, e.elevation);
            break;
        }
        case EntityType::Line: {
            const auto& x = static_cast<const LineEntity&>(e);
            common(QStringLiteral("LINE"), e);
            pt(10, x.start, e.elevation);
            pt(11, x.end, x.endZ);
            break;
        }
        case EntityType::Circle: {
            const auto& x = static_cast<const CircleEntity&>(e);
            common(QStringLiteral("CIRCLE"), e);
            pt(10, x.center, e.elevation);
            p(40, x.radius);
            break;
        }
        case EntityType::Arc: {
            const auto& x = static_cast<const ArcEntity&>(e);
            common(QStringLiteral("ARC"), e);
            pt(10, x.center, e.elevation);
            p(40, x.radius);
            double a0 = x.startAngle, a1 = x.startAngle + x.sweep;
            if (x.sweep < 0)
                std::swap(a0, a1);
            p(50, normalizeAngle(a0) * 180.0 / kPi);
            p(51, normalizeAngle(a1) * 180.0 / kPi);
            break;
        }
        case EntityType::Polyline: {
            const auto& x = static_cast<const PolylineEntity&>(e);
            common(QStringLiteral("POLYLINE"), e);
            pi(66, 1);
            pt(10, {0, 0}, x.is3D() ? 0.0 : e.elevation);
            pi(70, (x.closed ? 1 : 0) | (x.is3D() ? 8 : 0));
            if (!x.is3D() && x.width > 0.0) {
                p(40, x.width);
                p(41, x.width);
            }
            for (size_t k = 0; k < x.points.size(); ++k) {
                p(0, QStringLiteral("VERTEX"));
                p(8, layerName(e.props.layer));
                pt(10, x.points[k], x.is3D() ? x.vertexZ(k) : e.elevation);
                if (!x.is3D() && x.bulge(k) != 0.0)
                    p(42, x.bulge(k));
                if (x.is3D())
                    pi(70, 32);
            }
            p(0, QStringLiteral("SEQEND"));
            p(8, layerName(e.props.layer));
            break;
        }
        case EntityType::Text: {
            const auto& x = static_cast<const TextEntity&>(e);
            const QStringList lines = x.lines();
            const WorldPoint down{std::sin(x.angle) * x.lineSpacing(), -std::cos(x.angle) * x.lineSpacing()};
            for (int k = 0; k < lines.size(); ++k)
                textEnt(e, x.position + down * double(k), e.elevation, x.height, x.angle, lines[k], x.widthFactor, x.oblique);
            break;
        }
        case EntityType::AttributeDefinition: {
            const auto& x = static_cast<const AttributeDefinition&>(e);
            common(QStringLiteral("ATTDEF"), e);
            pt(10, x.position, e.elevation);
            p(40, x.height);
            p(1, r12Text(x.defaultValue));
            if (x.angle != 0.0)
                p(50, x.angle * 180.0 / kPi);
            p(7, QStringLiteral("STANDARD"));
            p(3, r12Text(x.prompt.isEmpty() ? x.tag : x.prompt));
            p(2, r12Name(x.tag));
            pi(70, (x.invisible ? 1 : 0) | (x.constant ? 2 : 0));
            break;
        }
        case EntityType::BlockReference: {
            const auto& x = static_cast<const BlockReference&>(e);
            if (!x.block)
                break;
            std::vector<const AttributeDefinition*> atts;
            for (const AttributeDefinition* a : x.block->attributeDefinitions())
                if (!a->constant)
                    atts.push_back(a);
            common(QStringLiteral("INSERT"), e);
            if (!atts.empty())
                pi(66, 1);
            p(2, r12Name(x.block->name));
            pt(10, x.position, e.elevation);
            if (x.scaleX != 1.0)
                p(41, x.scaleX);
            if (x.scaleY != 1.0)
                p(42, x.scaleY);
            if (x.rotation != 0.0)
                p(50, normalizeAngle(x.rotation) * 180.0 / kPi);
            if (atts.empty())
                break;
            const Affine t = x.transform();
            for (const AttributeDefinition* a : atts) {
                const TextEntity text = a->asText(x.attributeValue(*a));
                const WorldPoint pos = t.apply(text.position);
                const WorldPoint dir = t.applyVector({std::cos(a->angle), std::sin(a->angle)});
                p(0, QStringLiteral("ATTRIB"));
                p(8, layerName(a->props.layer == QLatin1String("0") ? e.props.layer : a->props.layer));
                pt(10, pos, e.elevation);
                p(40, a->height * std::abs(x.scaleY));
                p(1, r12Text(x.attributeValue(*a)));
                p(50, std::atan2(dir.y, dir.x) * 180.0 / kPi);
                p(7, QStringLiteral("STANDARD"));
                p(2, r12Name(a->tag));
                pi(70, a->invisible ? 1 : 0);
            }
            p(0, QStringLiteral("SEQEND"));
            p(8, layerName(e.props.layer));
            break;
        }
        case EntityType::Hatch: {
            const auto& x = static_cast<const HatchEntity&>(e);
            // Preenchimento sólido de 3 ou 4 cantos: SOLID (o R12 tem); o resto, linhas.
            if (x.isSolid() && !x.wipeout && x.loops.size() == 1 && (x.loops[0].size() == 3 || x.loops[0].size() == 4)) {
                const auto& l = x.loops[0];
                common(QStringLiteral("SOLID"), e);
                pt(10, l[0], e.elevation);
                pt(11, l[1], e.elevation);
                // Ordem do SOLID: 1, 2, 4, 3 (a "gravata").
                pt(12, l.size() == 4 ? l[3] : l[2], e.elevation);
                pt(13, l[2], e.elevation);
                break;
            }
            asGeometry(e);
            break;
        }
        case EntityType::Viewport:
        case EntityType::Image:
        case EntityType::XLine:
        case EntityType::BlockParameter:
        case EntityType::BlockAction:
            break; // não existe no R12
        default:
            asGeometry(e);
            break;
        }
    }

    const Document& m_doc;
    QString m_out;
};

} // namespace

QByteArray writeDxfR12(const Document& doc)
{
    R12Writer w(doc);
    return w.run();
}
