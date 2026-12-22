#include "Plot.h"

#include <QImage>
#include <QSettings>

#include "Entity.h"
#include "Gis.h"

#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QPainter>
#include <QPainterPath>
#include <QPdfWriter>
#include <QPrinter>
#include <QPrinterInfo>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QtEndian>

#include <algorithm>
#include <cmath>

namespace {


// ------------------------------------------------------------ tabelas de penas

PenTable builtinTable(const QString& name)
{
    PenTable t;
    t.name = name;
    for (int i = 1; i < 256; ++i) {
        PenStyle& p = t.pens[size_t(i)];
        if (name.compare(QLatin1String("monochrome.ctb"), Qt::CaseInsensitive) == 0) {
            p.objectColor = false;
            p.color = Qt::black;
        } else if (name.compare(QLatin1String("Grayscale.ctb"), Qt::CaseInsensitive) == 0) {
            p.grayscale = true;
        }
    }
    return t;
}

} // namespace

QStringList ctbFolders()
{
    QStringList folders;
    // Pasta escolhida em OPTIONS > Files > Plot Style Table Search Path (do usuário).
    const QString own = QSettings().value(QStringLiteral("options/plotStylePath")).toString();
    if (!own.isEmpty() && QFileInfo::exists(own))
        folders << own;
    folders << appPlotStylesFolder();
    // AutoCAD / Civil 3D do usuário: %APPDATA%\Autodesk\<produto>\<idioma>\Plotters\Plot Styles
    const QString roaming = qEnvironmentVariable("APPDATA");
    if (!roaming.isEmpty()) {
        QDir autodesk(roaming + QStringLiteral("/Autodesk"));
        for (const QString& product : autodesk.entryList(QDir::Dirs | QDir::NoDotAndDotDot))
            for (const QString& lang : QDir(autodesk.filePath(product)).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
                const QString f = autodesk.filePath(product) + QLatin1Char('/') + lang + QStringLiteral("/Plotters/Plot Styles");
                if (QFileInfo::exists(f))
                    folders << f;
            }
    }
    const QString programs = qEnvironmentVariable("ProgramFiles");
    if (!programs.isEmpty()) {
        QDir autodesk(programs + QStringLiteral("/Autodesk"));
        for (const QString& product : autodesk.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            const QString f = autodesk.filePath(product) + QStringLiteral("/UserDataCache/Plotters/Plot Styles");
            if (QFileInfo::exists(f))
                folders << f;
        }
    }
    return folders;
}
namespace {

QColor applyPen(const PenStyle& pen, const QColor& object)
{
    QColor c = pen.objectColor ? object : pen.color;
    if (pen.grayscale) {
        const int g = qGray(c.rgb());
        c = QColor(g, g, g);
    }
    if (pen.screen < 100) {
        const double k = std::clamp(pen.screen, 0, 100) / 100.0;
        c = QColor(int(255 - (255 - c.red()) * k), int(255 - (255 - c.green()) * k), int(255 - (255 - c.blue()) * k));
    }
    return c;
}

int nearestAci(const QColor& c)
{
    int best = 7;
    double bestD = 1e18;
    for (int i = 1; i < 256; ++i) {
        const QColor a = aciColor(i);
        const double d = std::pow(a.red() - c.red(), 2) + std::pow(a.green() - c.green(), 2) + std::pow(a.blue() - c.blue(), 2);
        if (d < bestD) {
            bestD = d;
            best = i;
        }
    }
    return best;
}

// ------------------------------------------------------------ desenho da folha

class Renderer
{
public:
    Renderer(QPainter& p, const Document& doc, const PlotJob& job) : m_p(p), m_doc(doc), m_job(job)
    {
        m_pens = job.settings.usePenTable ? findPenTable(job.settings.penTable) : nullptr;
    }

    struct Ctx
    {
        Affine transform; // unidade do desenho -> mm da folha (y para cima)
        bool inBlock = false;
        QString insertLayer;
        int byBlockAci = 7;
        QColor byBlockColor = Qt::black;
        QString byBlockLinetype = QStringLiteral("Continuous");
        int byBlockLineweight = 25;
        int depth = 0;
    };

    void run()
    {
        const int space = m_job.space;
        // Folha: y para cima em mm -> QPainter (y para baixo).
        const QTransform flip(1, 0, 0, -1, 0, m_job.pageHeight);
        m_base = flip * m_p.worldTransform();
        m_p.setWorldTransform(m_base);
        m_p.setClipRect(QRectF(0, 0, m_job.pageWidth, m_job.pageHeight));
        Ctx top;
        top.transform = m_job.toPage;
        for (const auto& [id, e] : m_doc.inDrawOrder()) {
            if (e->space != space)
                continue;
            if (e->type() == EntityType::Viewport) {
                drawViewport(static_cast<const ViewportEntity&>(*e), top);
                continue;
            }
            draw(*e, top);
        }
    }

private:
    void drawViewport(const ViewportEntity& vp, const Ctx& paper)
    {
        const Layer* layer = m_doc.layer(vp.props.layer);
        if (layer && (!layer->visible()))
            return;
        const Box b = vp.paperBox();
        const WorldPoint p0 = paper.transform.apply({b.minX, b.minY});
        const WorldPoint p1 = paper.transform.apply({b.maxX, b.maxY});
        m_p.save();
        if (vp.clip.size() >= 3) { // viewport poligonal
            QPolygonF poly;
            for (const WorldPoint& q : vp.clip) {
                const WorldPoint t = paper.transform.apply(q);
                poly << QPointF(t.x, t.y);
            }
            QPainterPath path;
            path.addPolygon(poly);
            path.closeSubpath();
            m_p.setClipPath(path, Qt::IntersectClip);
        } else {
            m_p.setClipRect(QRectF(QPointF(p0.x, p0.y), QPointF(p1.x, p1.y)).normalized(), Qt::IntersectClip);
        }
        Ctx model;
        model.transform = paper.transform * vp.modelToPaper();
        for (const auto& [id, e] : m_doc.inDrawOrder())
            if (e->space == 0)
                draw(*e, model);
        m_p.restore();
        // A borda da viewport só sai se o layer dela imprime (como no AutoCAD).
        draw(vp, paper);
    }

    void resolve(const Entity& e, const Ctx& ctx, const Layer* layer, QColor& color, int& aci, QString& linetype,
                 int& lineweight) const
    {
        switch (e.props.color.kind) {
        case Color::Kind::ByLayer:
            aci = layer && layer->color.kind == Color::Kind::Index ? layer->color.index : 7;
            color = layer ? layer->color.toQColor() : QColor(Qt::white);
            if (layer && layer->color.kind == Color::Kind::True)
                aci = nearestAci(color);
            break;
        case Color::Kind::ByBlock:
            aci = ctx.inBlock ? ctx.byBlockAci : 7;
            color = ctx.inBlock ? ctx.byBlockColor : QColor(Qt::white);
            break;
        case Color::Kind::Index:
            aci = e.props.color.index;
            color = e.props.color.toQColor();
            break;
        default:
            color = e.props.color.toQColor();
            aci = nearestAci(color);
            break;
        }
        linetype = e.props.linetype;
        if (linetype.compare(QLatin1String(kByLayer), Qt::CaseInsensitive) == 0)
            linetype = layer ? layer->linetype : QStringLiteral("Continuous");
        else if (linetype.compare(QLatin1String(kByBlock), Qt::CaseInsensitive) == 0)
            linetype = ctx.inBlock ? ctx.byBlockLinetype : QStringLiteral("Continuous");
        lineweight = e.props.lineweight;
        if (lineweight == kLineweightByLayer)
            lineweight = layer ? layer->lineweight : kLineweightDefault;
        else if (lineweight == kLineweightByBlock)
            lineweight = ctx.inBlock ? ctx.byBlockLineweight : kLineweightDefault;
        if (lineweight < 0)
            lineweight = 25; // padrão 0,25 mm
    }

    void draw(const Entity& e, const Ctx& ctx)
    {
        QString layerName = e.props.layer;
        if (ctx.inBlock && layerName == QLatin1String("0"))
            layerName = ctx.insertLayer;
        const Layer* layer = m_doc.layer(layerName);
        if (layer && (!layer->visible() || !layer->plot))
            return;
        QColor objectColor;
        int aci = 7, lw = 25;
        QString linetype;
        resolve(e, ctx, layer, objectColor, aci, linetype, lw);

        if (e.type() == EntityType::BlockReference) {
            const auto& ref = static_cast<const BlockReference&>(e);
            if (!ref.block || ctx.depth > 32)
                return;
            Ctx inner;
            inner.transform = ctx.transform * ref.transform();
            inner.inBlock = true;
            inner.insertLayer = layerName;
            inner.byBlockAci = aci;
            inner.byBlockColor = objectColor;
            inner.byBlockLinetype = linetype;
            inner.byBlockLineweight = lw;
            inner.depth = ctx.depth + 1;
            const bool clipped = ref.clipped();
            if (clipped) {
                // XCLIP: recorta o conteúdo do bloco pelo contorno (par-ímpar: invertido também).
                QPainterPath path;
                path.setFillRule(Qt::OddEvenFill);
                const auto poly = ref.clipPolygon();
                for (size_t i = 0; i < poly.size(); ++i) {
                    const WorldPoint q = inner.transform.apply(poly[i]);
                    i == 0 ? path.moveTo(q.x, q.y) : path.lineTo(q.x, q.y);
                }
                path.closeSubpath();
                m_p.save();
                m_p.setClipPath(path, Qt::IntersectClip);
            }
            for (const EntityPtr& child : ref.content()) {
                if (child->type() == EntityType::AttributeDefinition) {
                    const auto& def = static_cast<const AttributeDefinition&>(*child);
                    if (!def.invisible)
                        draw(def.asText(ref.attributeValue(def)), inner);
                } else {
                    draw(*child, inner);
                }
            }
            if (clipped) {
                m_p.restore();
                // XCLIPFRAME 1: o contorno sai na impressão.
                if (m_doc.xclipFrame() == 1) {
                    QPolygonF frame;
                    for (const WorldPoint& c : ref.clip) {
                        const WorldPoint q = inner.transform.apply(c);
                        frame << QPointF(q.x, q.y);
                    }
                    QColor color = objectColor;
                    if (color.lightness() > 240 && color.saturation() < 30)
                        color = Qt::black;
                    QPen pen(color);
                    pen.setCosmetic(true);
                    m_p.setPen(pen);
                    m_p.setBrush(Qt::NoBrush);
                    m_p.drawPolygon(frame);
                }
            }
            return;
        }
        if (const auto* parts = e.parts()) {
            Ctx inner = ctx;
            inner.inBlock = true;
            inner.insertLayer = layerName;
            inner.byBlockAci = aci;
            inner.byBlockColor = objectColor;
            inner.byBlockLinetype = linetype;
            inner.byBlockLineweight = lw;
            inner.depth = ctx.depth + 1;
            for (const EntityPtr& child : *parts)
                draw(*child, inner);
            return;
        }

        // Cor e espessura na impressão (tabela de penas).
        QColor color = objectColor;
        double widthMm = lw / 100.0;
        if (m_pens) {
            const PenStyle& pen = m_pens->pens[size_t(std::clamp(aci, 1, 255))];
            color = applyPen(pen, objectColor);
            if (pen.lineweight >= 0.0)
                widthMm = pen.lineweight;
        }
        // Branco (cor 7) sai preto no papel.
        if (color.lightness() > 240 && color.saturation() < 30)
            color = Qt::black;
        if (!m_job.settings.lineweights)
            widthMm = 0.0;

        const double scale = std::max(ctx.transform.maxScale(), 1e-12);
        const double ppm = 12.0 * scale; // 12 pontos por mm na folha: arcos lisos

        if (e.type() == EntityType::Image) {
            const auto& img = static_cast<const ImageEntity&>(e);
            if (const QImage* image = img.image()) {
                const WorldPoint s00 = ctx.transform.apply(img.origin + img.v);
                const WorldPoint s10 = ctx.transform.apply(img.origin + img.u + img.v);
                const WorldPoint s01 = ctx.transform.apply(img.origin);
                // t leva a imagem (0 a 1, a partir do canto de cima à esquerda) para a folha em mm.
                const QTransform t(s10.x - s00.x, s10.y - s00.y, s01.x - s00.x, s01.y - s00.y, s00.x, s00.y);
                // Imagem maior que a da memória: lê do arquivo a parte que sai na folha, a até 300 pontos por polegada.
                QRectF part(0, 0, 1, 1);
                QImage detail;
                const QSize file = img.pixelSize();
                if (t.isInvertible() && file.width() > image->width()) {
                    const QTransform device = t * m_p.transform();
                    const QRectF seen = t.inverted().mapRect(m_p.clipBoundingRect()).intersected(part);
                    const double dotsPerMm = std::min(m_p.device()->logicalDpiX() / 25.4, 300 / 25.4);
                    const double perMm = std::hypot(m_p.transform().m11(), m_p.transform().m12()); // pontos do dispositivo por mm
                    const double lengthMm = std::max(std::hypot(device.m11(), device.m12()), std::hypot(device.m21(), device.m22())) / std::max(perMm, 1e-9);
                    double side = std::min(double(std::max(file.width(), file.height())), lengthMm * std::min(dotsPerMm, perMm));
                    if (!seen.isEmpty()) {
                        side = std::min(side, 10000 / std::max(seen.width(), seen.height()));
                        if (side > std::max(image->width(), image->height())) {
                            QRectF got = seen;
                            detail = gis::readImagePart(img.path, got, side);
                            if (!detail.isNull()) {
                                image = &detail;
                                part = got;
                            }
                        }
                    }
                }
                m_p.save();
                m_p.setRenderHint(QPainter::SmoothPixmapTransform);
                m_p.setOpacity(1.0 - std::clamp(img.fade, 0, 100) / 100.0);
                m_p.setTransform(t, true);
                m_p.drawImage(part, *image, QRectF(image->rect()));
                m_p.restore();
            }
            if (!img.showFrame)
                return;
        }
        if (e.type() == EntityType::Hatch && static_cast<const HatchEntity&>(e).isSolid()) {
            const auto& hatch = static_cast<const HatchEntity&>(e);
            QPainterPath path;
            path.setFillRule(Qt::OddEvenFill);
            for (const auto& loop : hatch.loops) {
                if (loop.size() < 3)
                    continue;
                const WorldPoint f = ctx.transform.apply(loop.front());
                path.moveTo(f.x, f.y);
                for (size_t i = 1; i < loop.size(); ++i) {
                    const WorldPoint q = ctx.transform.apply(loop[i]);
                    path.lineTo(q.x, q.y);
                }
                path.closeSubpath();
            }
            if (hatch.isGradient()) {
                // Gradiente: imagem pequena com as cores, recortada pelo contorno.
                const QRectF r = path.boundingRect();
                const int w = std::clamp(int(r.width() * 4), 2, 600), h = std::clamp(int(r.height() * 4), 2, 600);
                QImage img(w, h, QImage::Format_RGB32);
                const HatchEntity::GradientFrame frame = hatch.gradientFrame();
                const QColor c1 = hatch.gradColor1.toQColor(), c2 = hatch.gradColor2.toQColor();
                const Affine inv = ctx.transform.inverted();
                for (int y = 0; y < h; ++y)
                    for (int x = 0; x < w; ++x) {
                        const WorldPoint sheet{r.left() + (x + 0.5) * r.width() / w, r.top() + (y + 0.5) * r.height() / h};
                        const double t = hatch.gradientValue(frame, inv.apply(sheet));
                        img.setPixel(x, y, qRgb(int(c1.red() + (c2.red() - c1.red()) * t), int(c1.green() + (c2.green() - c1.green()) * t),
                                                int(c1.blue() + (c2.blue() - c1.blue()) * t)));
                    }
                m_p.save();
                m_p.setClipPath(path, Qt::IntersectClip);
                m_p.drawImage(r, img);
                m_p.restore();
                return;
            }
            m_p.fillPath(path, hatch.wipeout ? QColor(Qt::white) : color); // wipeout: cobre com o papel
            return;
        }

        std::vector<Segment> segs;
        e.segments(segs, ppm);
        for (Segment& s : segs)
            s = {ctx.transform.apply(s.a), ctx.transform.apply(s.b)};
        if (!segs.empty()) {
            QPen pen(color, widthMm);
            pen.setCapStyle(Qt::RoundCap);
            pen.setJoinStyle(Qt::RoundJoin);
            if (e.type() == EntityType::Polyline && static_cast<const PolylineEntity&>(e).width > 0.0) {
                // Largura global: faixa da largura do objeto (na escala da folha), pontas retas.
                pen.setWidthF(static_cast<const PolylineEntity&>(e).width * scale);
                pen.setCapStyle(Qt::FlatCap);
                pen.setJoinStyle(Qt::MiterJoin);
                widthMm = pen.widthF();
            }
            if (widthMm <= 0.0)
                pen.setWidthF(0.05); // a linha mais fina
            m_p.setPen(pen);
            const LinetypeDef* lt = e.type() == EntityType::Hatch ? nullptr : findLinetype(linetype);
            drawSegments(segs, lt, m_doc.linetypeScale() * e.props.linetypeScale * scale);
        }

        std::vector<TextPlacement> placements;
        e.texts(placements);
        for (TextPlacement& t : placements) {
            t.transform(ctx.transform);
            drawText(t, color);
        }
    }

    void drawSegments(const std::vector<Segment>& segs, const LinetypeDef* linetype, double scale)
    {
        // Junta segmentos encadeados numa polilinha (cantos bem feitos com linhas grossas).
        auto flush = [&](QPolygonF& poly) {
            if (poly.size() >= 2)
                m_p.drawPolyline(poly);
            poly.clear();
        };
        bool continuous = !linetype || linetype->pattern.empty() || scale <= 0.0;
        if (continuous) {
            QPolygonF poly;
            for (const Segment& s : segs) {
                if (poly.isEmpty() || std::hypot(poly.back().x() - s.a.x, poly.back().y() - s.a.y) > 1e-9) {
                    flush(poly);
                    poly << QPointF(s.a.x, s.a.y);
                }
                poly << QPointF(s.b.x, s.b.y);
            }
            flush(poly);
            return;
        }
        const std::vector<double>& pattern = linetype->pattern;
        size_t index = 0;
        double remaining = std::abs(pattern[0]) * scale;
        const double dot = 0.05;
        for (const Segment& s : segs) {
            const double len = distance(s.a, s.b);
            if (len <= 0.0)
                continue;
            const WorldPoint dir = (s.b - s.a) * (1.0 / len);
            auto at = [&](double t) { const WorldPoint q = s.a + dir * t; return QPointF(q.x, q.y); };
            double t = 0.0;
            for (int guard = 0; guard < 200000; ++guard) {
                const double element = pattern[index];
                if (element == 0.0) {
                    m_p.drawLine(at(t), at(std::min(len, t + dot)));
                    index = (index + 1) % pattern.size();
                    remaining = std::abs(pattern[index]) * scale;
                    if (t >= len)
                        break;
                    continue;
                }
                const double step = std::min(remaining, len - t);
                if (element > 0.0 && step > 0.0)
                    m_p.drawLine(at(t), at(t + step));
                t += step;
                remaining -= step;
                if (remaining <= 1e-12) {
                    index = (index + 1) % pattern.size();
                    remaining = std::abs(pattern[index]) * scale;
                }
                if (t >= len - 1e-12)
                    break;
            }
        }
    }

    void drawText(const TextPlacement& t, const QColor& color)
    {
        if (t.text.isEmpty())
            return;
        m_p.save();
        // Eixos da fonte (y da fonte para baixo) na folha (y para cima).
        const QTransform glyph(t.xAxis.x, t.xAxis.y, -t.yAxis.x, -t.yAxis.y, t.origin.x, t.origin.y);
        m_p.setWorldTransform(glyph * m_base);
        m_p.setFont(TextEntity::font(t.family, t.bold, t.italic));
        m_p.setPen(color);
        m_p.drawText(QPointF(0, 0), t.text);
        m_p.restore();
    }

    QPainter& m_p;
    const Document& m_doc;
    const PlotJob& m_job;
    const PenTable* m_pens = nullptr;
    QTransform m_base;
};

QPageSize pageSizeFor(const PlotJob& job)
{
    return QPageSize(QSizeF(job.pageWidth, job.pageHeight), QPageSize::Millimeter, job.title,
                     QPageSize::ExactMatch);
}

} // namespace

// ================================================================ tabelas

QString appPlotStylesFolder()
{
    QString base = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    if (base.isEmpty())
        base = QDir::homePath() + QStringLiteral("/InfoModel 3D");
    return base + QStringLiteral("/Plot Styles");
}

const std::vector<PenTable>& penTables(bool reload)
{
    static std::vector<PenTable> tables;
    static bool loaded = false;
    if (loaded && !reload)
        return tables;
    loaded = true;
    tables.clear();
    for (const QString& folder : ctbFolders()) {
        QDirIterator it(folder, {QStringLiteral("*.ctb")}, QDir::Files);
        while (it.hasNext()) {
            const QString path = it.next();
            const QString name = QFileInfo(path).fileName();
            if (std::any_of(tables.begin(), tables.end(),
                            [&](const PenTable& t) { return t.name.compare(name, Qt::CaseInsensitive) == 0; }))
                continue; // a pasta do InfoModel 3D vem primeiro e ganha
            PenTable t;
            if (readCtbFile(path, t))
                tables.push_back(std::move(t));
        }
    }
    for (const char* name : {"monochrome.ctb", "acad.ctb", "Grayscale.ctb"})
        if (!findPenTable(QLatin1String(name)))
            tables.push_back(builtinTable(QLatin1String(name)));
    std::sort(tables.begin(), tables.end(),
              [](const PenTable& a, const PenTable& b) { return a.name.compare(b.name, Qt::CaseInsensitive) < 0; });
    return tables;
}

const PenTable* findPenTable(const QString& name)
{
    for (const PenTable& t : penTables())
        if (t.name.compare(name, Qt::CaseInsensitive) == 0)
            return &t;
    return nullptr;
}

const std::vector<double>& ctbLineweights()
{
    static const std::vector<double> v{0.0,  0.05, 0.09, 0.1,  0.13, 0.15, 0.18, 0.2, 0.25, 0.3,  0.35, 0.4, 0.45, 0.5,
                                       0.53, 0.6,  0.65, 0.7,  0.8,  0.9,  1.0,  1.06, 1.2, 1.4, 1.58, 2.0, 2.11};
    return v;
}

QString lineweightLabel(double mm)
{
    if (mm < 0.0)
        return QCoreApplication::translate("Plot", "Use object lineweight");
    return QStringLiteral("%1 mm").arg(QString::number(mm, 'f', 2));
}

// Formato .ctb do AutoCAD: 48 bytes de cabeçalho de texto, 3 inteiros (adler32 do
// bloco comprimido, tamanho original, tamanho comprimido) e o texto em zlib.
bool readCtbFile(const QString& path, PenTable& out, QString* error)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (error)
            *error = f.errorString();
        return false;
    }
    const QByteArray data = f.readAll();
    if (data.size() < 62 || !data.startsWith("PIAFILEVERSION") || !data.contains("CTBVER")) {
        if (error)
            *error = QCoreApplication::translate("Plot", "This is not a color-dependent plot style table (.ctb).");
        return false;
    }
    const quint32 rawSize = qFromLittleEndian<quint32>(data.constData() + 52);
    QByteArray z;
    z.resize(4);
    qToBigEndian<quint32>(rawSize, z.data());
    z += data.mid(60);
    const QByteArray raw = qUncompress(z);
    if (raw.isEmpty()) {
        if (error)
            *error = QCoreApplication::translate("Plot", "Could not read the plot style table.");
        return false;
    }
    const QString text = QString::fromLatin1(raw);
    out = builtinTable(QString());
    out.name = QFileInfo(path).fileName();
    out.path = path;
    for (PenStyle& p : out.pens)
        p = PenStyle();
    // Espessuras personalizadas.
    std::vector<double> weights = ctbLineweights();
    const int lwt = text.indexOf(QLatin1String("custom_lineweight_table{"));
    if (lwt >= 0) {
        const int end = text.indexOf(QLatin1Char('}'), lwt);
        static const QRegularExpression rx(QStringLiteral("\\s(\\d+)=([0-9.]+)"));
        auto it = rx.globalMatch(text.mid(lwt, end - lwt));
        while (it.hasNext()) {
            const auto m = it.next();
            const int i = m.captured(1).toInt();
            if (i >= 0 && i < 64) {
                if (size_t(i) >= weights.size())
                    weights.resize(size_t(i) + 1, 0.0);
                weights[size_t(i)] = m.captured(2).toDouble();
            }
        }
    }
    const int desc = text.indexOf(QLatin1String("description=\""));
    if (desc == 0 || (desc > 0 && desc < 5))
        out.description = text.mid(desc + 13, text.indexOf(QLatin1Char('\n'), desc) - desc - 13);
    // Estilos: " N{ ... }" dentro de plot_style{.
    const int ps = text.indexOf(QLatin1String("plot_style{"));
    if (ps < 0)
        return true;
    static const QRegularExpression block(QStringLiteral("\\n (\\d+)\\{([^}]*)\\}"));
    auto it = block.globalMatch(text, ps);
    while (it.hasNext()) {
        const auto m = it.next();
        const int index = m.captured(1).toInt() + 1; // 0 = cor 1
        if (index < 1 || index > 255)
            continue;
        PenStyle& pen = out.pens[size_t(index)];
        const QString body = m.captured(2);
        auto value = [&](const char* key) -> QString {
            const QRegularExpression r(QStringLiteral("\\n\\s*%1=([^\\n]*)").arg(QLatin1String(key)));
            const auto mm = r.match(body);
            return mm.hasMatch() ? mm.captured(1).trimmed() : QString();
        };
        const qint64 color = value("color").toLongLong();
        const int policy = value("color_policy").toInt();
        pen.objectColor = color == -1;
        if (!pen.objectColor)
            pen.color = QColor::fromRgb(QRgb(quint32(color) & 0xffffff));
        pen.grayscale = policy & 2;
        const QString screen = value("screen");
        pen.screen = screen.isEmpty() ? 100 : screen.toInt();
        const int lw = value("lineweight").toInt();
        pen.lineweight = lw <= 0 || size_t(lw - 1) >= weights.size() ? -1.0 : weights[size_t(lw - 1)];
        // Valores fora do padrão (ex.: 255) = espessura do objeto.
        if (lw >= 255)
            pen.lineweight = -1.0;
    }
    return true;
}

bool writeCtbFile(const QString& path, const PenTable& table, QString* error)
{
    const std::vector<double>& weights = ctbLineweights();
    QString t;
    t += QStringLiteral("description=\"%1\n").arg(table.description);
    t += QStringLiteral("aci_table_available=TRUE\nscale_factor=1.0\napply_factor=FALSE\ncustom_lineweight_display_units=0\naci_table{\n");
    for (int i = 0; i < 255; ++i)
        t += QStringLiteral(" %1=\"Color_%2\n").arg(i).arg(i + 1);
    t += QStringLiteral("}\nplot_style{\n");
    for (int i = 0; i < 255; ++i) {
        const PenStyle& p = table.pens[size_t(i + 1)];
        qint64 color = -1;
        if (!p.objectColor)
            color = qint32(0xC2000000u | (p.color.rgb() & 0xffffff));
        int lw = 0;
        if (p.lineweight >= 0.0) {
            size_t best = 0;
            for (size_t k = 0; k < weights.size(); ++k)
                if (std::abs(weights[k] - p.lineweight) < std::abs(weights[best] - p.lineweight))
                    best = k;
            lw = int(best) + 1;
        }
        const int policy = (p.objectColor ? 1 : 5) | (p.grayscale ? 2 : 0);
        t += QStringLiteral(" %1{\n  name=\"Color_%2\n  localized_name=\"Color_%2\n  description=\"\n  color=%3\n"
                            "  color_policy=%4\n  physical_pen_number=0\n  virtual_pen_number=0\n  screen=%5\n"
                            "  linepattern_size=0.5\n  linetype=31\n  adaptive_linetype=TRUE\n  lineweight=%6\n"
                            "  fill_style=73\n  end_style=4\n  join_style=5\n }\n")
                 .arg(i)
                 .arg(i + 1)
                 .arg(color)
                 .arg(policy)
                 .arg(p.screen)
                 .arg(lw);
    }
    t += QStringLiteral("}\ncustom_lineweight_table{\n");
    for (size_t k = 0; k < weights.size(); ++k)
        t += QStringLiteral(" %1=%2\n").arg(k).arg(weights[k]);
    t += QStringLiteral("}\n");
    const QByteArray raw = t.toLatin1();
    const QByteArray z = qCompress(raw, 9).mid(4); // tira o tamanho que o Qt põe na frente
    QByteArray out("PIAFILEVERSION_2.0,CTBVER1,compress\r\npmzlibcodec");
    char header[12];
    // adler32 do bloco comprimido
    quint32 a = 1, b = 0;
    for (const char ch : z) {
        a = (a + quint8(ch)) % 65521;
        b = (b + a) % 65521;
    }
    qToLittleEndian<quint32>((b << 16) | a, header);
    qToLittleEndian<quint32>(quint32(raw.size()), header + 4);
    qToLittleEndian<quint32>(quint32(z.size()), header + 8);
    out.append(header, 12);
    out += z;
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(out) != out.size()) {
        if (error)
            *error = f.errorString();
        return false;
    }
    return true;
}

// ================================================================ folha

bool preparePlot(const Document& doc, int space, const PlotSettings& s, const Box& displayBox, PlotJob& job,
                 QString* error)
{
    job = PlotJob();
    job.space = space;
    job.settings = s;
    const LayoutDef* layout = space ? doc.layoutDef(space) : nullptr;
    if (space && !layout) {
        if (error)
            *error = QCoreApplication::translate("Plot", "Layout not found.");
        return false;
    }
    job.title = layout ? layout->name : QStringLiteral("Model");
    job.pageWidth = s.paperWidth > 1.0 ? s.paperWidth : layout ? layout->paperWidth : 420.0;
    job.pageHeight = s.paperHeight > 1.0 ? s.paperHeight : layout ? layout->paperHeight : 297.0;
    if (job.pageWidth <= 1.0 || job.pageHeight <= 1.0) {
        if (error)
            *error = QCoreApplication::translate("Plot", "Invalid paper size.");
        return false;
    }
    const double unitMm = space == 0 ? 1000.0 : 1.0; // Model em metros, folha em mm

    // Área a imprimir.
    Box area;
    PlotSettings::Area kind = s.area;
    if (kind == PlotSettings::Area::Layout && space == 0)
        kind = PlotSettings::Area::Extents;
    switch (kind) {
    case PlotSettings::Area::Layout:
        area = Box::fromCorners({0, 0}, {job.pageWidth, job.pageHeight});
        break;
    case PlotSettings::Area::Extents:
        for (const auto& [id, e] : doc.entities()) {
            if (e->space != space)
                continue;
            const Layer* l = doc.layer(e->props.layer);
            if (l && (!l->visible() || !l->plot))
                continue;
            const Box b = e->bounds(1.0);
            if (b.valid()) {
                area.add(WorldPoint{b.minX, b.minY});
                area.add(WorldPoint{b.maxX, b.maxY});
            }
        }
        break;
    case PlotSettings::Area::Display:
        area = displayBox;
        break;
    case PlotSettings::Area::Window:
        area = Box::fromCorners(s.window1, s.window2);
        break;
    }
    if (!area.valid() || area.maxX - area.minX <= 0.0 || area.maxY - area.minY <= 0.0) {
        if (error)
            *error = kind == PlotSettings::Area::Window ? QCoreApplication::translate("Plot", "Pick the window to plot first.")
                                                        : QCoreApplication::translate("Plot", "There is nothing to plot.");
        return false;
    }
    job.area = area;

    // Escala: mm na folha por unidade do desenho.
    double k = 1.0;
    const double aw = area.maxX - area.minX, ah = area.maxY - area.minY;
    if (s.fit && kind != PlotSettings::Area::Layout)
        k = std::min(job.pageWidth / aw, job.pageHeight / ah);
    else if (s.fit)
        k = std::min(job.pageWidth / aw, job.pageHeight / ah);
    else
        k = unitMm / std::max(s.scaleDenominator, 1e-9);
    job.unitsToMm = k;

    Affine t;
    t.a = t.d = k;
    if (s.center && kind != PlotSettings::Area::Layout) {
        t.tx = job.pageWidth / 2.0 - k * (area.minX + area.maxX) / 2.0;
        t.ty = job.pageHeight / 2.0 - k * (area.minY + area.maxY) / 2.0;
    } else {
        t.tx = s.offsetX - k * (kind == PlotSettings::Area::Layout ? 0.0 : area.minX);
        t.ty = s.offsetY - k * (kind == PlotSettings::Area::Layout ? 0.0 : area.minY);
    }
    job.toPage = t;
    return true;
}

void renderPlot(QPainter& painter, const Document& doc, const PlotJob& job)
{
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::TextAntialiasing, true);
    Renderer r(painter, doc, job);
    r.run();
    painter.restore();
}

static bool paintJobs(QPagedPaintDevice& device, const Document& doc, const std::vector<PlotJob>& jobs, QString* error)
{
    QPainter painter;
    for (size_t i = 0; i < jobs.size(); ++i) {
        const PlotJob& job = jobs[i];
        device.setPageLayout(QPageLayout(pageSizeFor(job), QPageLayout::Portrait, QMarginsF(0, 0, 0, 0)));
        if (i == 0) {
            if (!painter.begin(&device)) {
                if (error)
                    *error = QCoreApplication::translate("Plot", "Could not start the plot.");
                return false;
            }
        } else if (!device.newPage()) {
            if (error)
                *error = QCoreApplication::translate("Plot", "Could not add a page.");
            return false;
        }
        // Pixels do dispositivo por mm.
        const double dpmm = device.logicalDpiX() / 25.4;
        painter.resetTransform();
        painter.save();
        painter.scale(dpmm, dpmm);
        renderPlot(painter, doc, job);
        painter.restore();
    }
    painter.end();
    return true;
}

bool plotToPdf(const QString& path, const Document& doc, const std::vector<PlotJob>& jobs, QString* error)
{
    if (jobs.empty())
        return false;
    QPdfWriter pdf(path);
    pdf.setResolution(1200);
    pdf.setCreator(QStringLiteral("InfoModel 3D"));
    pdf.setTitle(QFileInfo(path).completeBaseName());
    pdf.setPageLayout(QPageLayout(pageSizeFor(jobs.front()), QPageLayout::Portrait, QMarginsF(0, 0, 0, 0)));
    if (!paintJobs(pdf, doc, jobs, error))
        return false;
    if (!QFileInfo::exists(path)) {
        if (error)
            *error = QCoreApplication::translate("Plot", "Could not write the PDF file (is it open in another program?).");
        return false;
    }
    return true;
}

QStringList printerNames()
{
    return QPrinterInfo::availablePrinterNames();
}

bool plotToPrinter(const QString& printerName, const Document& doc, const std::vector<PlotJob>& jobs, QString* error)
{
    if (jobs.empty())
        return false;
    const QPrinterInfo info = QPrinterInfo::printerInfo(printerName);
    if (info.isNull()) {
        if (error)
            *error = QCoreApplication::translate("Plot", "Printer not found: %1").arg(printerName);
        return false;
    }
    QPrinter printer(info, QPrinter::HighResolution);
    printer.setFullPage(true);
    printer.setDocName(jobs.front().title);
    printer.setPageLayout(QPageLayout(pageSizeFor(jobs.front()), QPageLayout::Portrait, QMarginsF(0, 0, 0, 0)));
    return paintJobs(printer, doc, jobs, error);
}

QImage plotPreview(const Document& doc, const PlotJob& job, int maxPixels)
{
    const double dpmm = maxPixels / std::max(job.pageWidth, job.pageHeight);
    QImage image(std::max(1, int(job.pageWidth * dpmm)), std::max(1, int(job.pageHeight * dpmm)), QImage::Format_RGB32);
    image.fill(Qt::white);
    QPainter painter(&image);
    painter.scale(dpmm, dpmm);
    renderPlot(painter, doc, job);
    return image;
}
