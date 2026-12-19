#include "Table.h"

#include <cmath>
#include <set>

namespace {

WorldPoint dirAt(double a) { return {std::cos(a), std::sin(a)}; }
WorldPoint perpOf(const WorldPoint& v) { return {-v.y, v.x}; }
double dotOf(const WorldPoint& a, const WorldPoint& b) { return a.x * b.x + a.y * b.y; }

double textWidthOf(const QString& s, double h, const QString& family)
{
    if (s.isEmpty())
        return 0.0;
    TextEntity t({0, 0}, h, 0.0, s);
    t.fontFamily = family;
    return t.width();
}

// Quebra o texto em linhas que cabem na largura (como o texto da célula do CAD).
QStringList wrapLines(const QString& text, double h, double maxW, const QString& family)
{
    QStringList out;
    for (const QString& para : text.split(QLatin1Char('\n'))) {
        const QStringList words = para.split(QLatin1Char(' '));
        QString line;
        for (const QString& w : words) {
            const QString tryLine = line.isEmpty() ? w : line + QLatin1Char(' ') + w;
            if (!line.isEmpty() && maxW > 0 && textWidthOf(tryLine, h, family) > maxW) {
                out << line;
                line = w;
            } else {
                line = tryLine;
            }
        }
        out << line;
    }
    return out;
}

double blockHeight(int lines, double h) { return h * 4.0 / 3.0 + double(std::max(1, lines) - 1) * h * 5.0 / 3.0; }

} // namespace

QStringList TableStyle::alignmentLabels()
{
    static const char* const names[] = {
        QT_TRANSLATE_NOOP("TableStyle", "Top Left"),    QT_TRANSLATE_NOOP("TableStyle", "Top Center"),
        QT_TRANSLATE_NOOP("TableStyle", "Top Right"),   QT_TRANSLATE_NOOP("TableStyle", "Middle Left"),
        QT_TRANSLATE_NOOP("TableStyle", "Middle Center"), QT_TRANSLATE_NOOP("TableStyle", "Middle Right"),
        QT_TRANSLATE_NOOP("TableStyle", "Bottom Left"), QT_TRANSLATE_NOOP("TableStyle", "Bottom Center"),
        QT_TRANSLATE_NOOP("TableStyle", "Bottom Right")};
    QStringList out;
    for (const char* n : names)
        out << QCoreApplication::translate("TableStyle", n);
    return out;
}

TableStyle TableStyle::merged(const TableStyle& own, const TableStyle& before, const TableStyle& after)
{
    TableStyle out = own;
    if (own.flowUp == before.flowUp) out.flowUp = after.flowUp;
    if (own.hMargin == before.hMargin) out.hMargin = after.hMargin;
    if (own.vMargin == before.vMargin) out.vMargin = after.vMargin;
    if (own.suppressTitle == before.suppressTitle) out.suppressTitle = after.suppressTitle;
    if (own.suppressHeader == before.suppressHeader) out.suppressHeader = after.suppressHeader;
    if (own.data == before.data) out.data = after.data;
    if (own.header == before.header) out.header = after.header;
    if (own.title == before.title) out.title = after.title;
    out.name = after.name;
    return out;
}

TableEntity::TableEntity(int rows, int cols, double colWidth, double rowHeight)
{
    rowHeights.assign(size_t(std::max(1, rows)), rowHeight);
    colWidths.assign(size_t(std::max(1, cols)), colWidth);
    cells.assign(rowHeights.size() * colWidths.size(), TableCell());
}

QString TableEntity::typeName() const
{
    return QCoreApplication::translate("Entity", "Table");
}

int TableEntity::rowKind(int r) const
{
    int first = 0;
    if (!style.suppressTitle) {
        if (r == 0)
            return 2;
        first = 1;
    }
    if (!style.suppressHeader && r == first)
        return 1;
    return 0;
}

const TableCellStyle& TableEntity::cellStyle(int r) const
{
    switch (rowKind(r)) {
    case 2: return style.title;
    case 1: return style.header;
    default: return style.data;
    }
}

int TableEntity::cellAlignment(int r, int c) const
{
    const int a = cell(r, c).alignment;
    return a >= 1 && a <= 9 ? a : std::clamp(cellStyle(r).alignment, 1, 9);
}

double TableEntity::cellTextHeight(int r, int c) const
{
    const double h = cell(r, c).textHeight;
    return h > 0 ? h : cellStyle(r).textHeight;
}

double TableEntity::cellWidth(int r, int c) const
{
    double w = 0.0;
    const TableCell& x = cell(r, c);
    for (int k = c; k < std::min(cols(), c + std::max(1, x.spanCols)); ++k)
        w += colWidths[size_t(k)];
    return w;
}

double TableEntity::rowHeight(int r) const
{
    double h = rowHeights[size_t(r)];
    for (int c = 0; c < cols(); ++c) {
        const TableCell& x = cell(r, c);
        if (x.covered || x.spanRows > 1 || x.text.isEmpty())
            continue;
        const double th = cellTextHeight(r, c);
        const int n = int(wrapLines(x.text, th, cellWidth(r, c) - 2 * style.hMargin, fontFamily).size());
        h = std::max(h, blockHeight(n, th) + 2 * style.vMargin);
    }
    return h;
}

double TableEntity::cellHeight(int r, int c) const
{
    double h = 0.0;
    const TableCell& x = cell(r, c);
    for (int k = r; k < std::min(rows(), r + std::max(1, x.spanRows)); ++k)
        h += rowHeight(k);
    return h;
}

double TableEntity::width() const
{
    double w = 0.0;
    for (double x : colWidths)
        w += x;
    return w;
}

double TableEntity::height() const
{
    double h = 0.0;
    for (int r = 0; r < rows(); ++r)
        h += rowHeight(r);
    return h;
}

WorldPoint TableEntity::local(double x, double y) const
{
    const WorldPoint ux = dirAt(angle), uy = perpOf(ux);
    return position + ux * x - uy * y;
}

// Distância de position até o topo da linha r, para baixo (negativa com as linhas crescendo para cima).
static double rowTopOf(const TableEntity& t, int r)
{
    double y = 0.0;
    if (!t.style.flowUp) {
        for (int k = 0; k < r; ++k)
            y += t.rowHeight(k);
        return y;
    }
    for (int k = 0; k <= r; ++k)
        y -= t.rowHeight(k);
    return y;
}

static double colLeftOf(const TableEntity& t, int c)
{
    double x = 0.0;
    for (int k = 0; k < c; ++k)
        x += t.colWidths[size_t(k)];
    return x;
}

WorldPoint TableEntity::cellCorner(int r, int c) const
{
    // Com as linhas para cima a célula mesclada começa na última linha dela.
    const int rr = style.flowUp ? std::min(rows() - 1, r + std::max(1, cell(r, c).spanRows) - 1) : r;
    return local(colLeftOf(*this, c), rowTopOf(*this, rr));
}

WorldPoint TableEntity::cellTextOrigin(int r, int c, double textWidth) const
{
    const double h = cellTextHeight(r, c);
    const int a = cellAlignment(r, c);
    const double W = cellWidth(r, c), H = cellHeight(r, c);
    const int n = int(wrapLines(cell(r, c).text, h, W - 2 * style.hMargin, fontFamily).size());
    const double T = blockHeight(n, h) - h / 3.0;
    double x = style.hMargin;
    if (a % 3 == 2)
        x = (W - textWidth) / 2.0;
    else if (a % 3 == 0)
        x = W - style.hMargin - textWidth;
    double y = style.vMargin + h;
    if (a >= 4 && a <= 6)
        y = (H - T) / 2.0 + h;
    else if (a >= 7)
        y = H - style.vMargin - T + h;
    const WorldPoint ux = dirAt(angle), uy = perpOf(ux);
    return cellCorner(r, c) + ux * x - uy * y;
}

bool TableEntity::cellAt(const WorldPoint& p, int& row, int& col) const
{
    const WorldPoint ux = dirAt(angle), uy = perpOf(ux);
    const WorldPoint v = p - position;
    const double x = dotOf(v, ux), y = -dotOf(v, uy);
    if (x < 0 || x > width())
        return false;
    int c = -1;
    for (int k = 0; k < cols(); ++k)
        if (x <= colLeftOf(*this, k + 1)) {
            c = k;
            break;
        }
    int r = -1;
    for (int k = 0; k < rows(); ++k) {
        const double top = rowTopOf(*this, k), bottom = top + rowHeight(k);
        if (y >= top && y <= bottom) {
            r = k;
            break;
        }
    }
    if (r < 0 || c < 0)
        return false;
    // Célula coberta: a principal é a que a cobre.
    for (int rr = r; rr >= 0; --rr)
        for (int cc = c; cc >= 0; --cc) {
            const TableCell& x0 = cell(rr, cc);
            if (!x0.covered && rr + x0.spanRows > r && cc + x0.spanCols > c) {
                row = rr;
                col = cc;
                return true;
            }
        }
    row = r;
    col = c;
    return true;
}

const std::vector<EntityPtr>* TableEntity::parts() const
{
    const Key k{position, angle, rowHeights, colWidths, cells, style, fontFamily};
    if (!m_parts || !m_key || !(*m_key == k)) {
        build();
        m_key = k;
    }
    return m_parts.get();
}

void TableEntity::build() const
{
    auto out = std::make_shared<std::vector<EntityPtr>>();
    auto finish = [](std::shared_ptr<Entity> e, const Color& c, int lw) {
        e->props.layer = QStringLiteral("0");
        e->props.color = c;
        e->props.linetype = QStringLiteral("ByBlock");
        e->props.lineweight = lw;
        return e;
    };
    const WorldPoint ux = dirAt(angle), uy = perpOf(ux);
    // Preenchimento das células (embaixo de tudo).
    for (int r = 0; r < rows(); ++r)
        for (int c = 0; c < cols(); ++c) {
            const TableCell& x = cell(r, c);
            const TableCellStyle& cs = cellStyle(r);
            if (x.covered || !cs.fill)
                continue;
            const WorldPoint a = cellCorner(r, c), b = a + ux * cellWidth(r, c);
            const WorldPoint d = a - uy * cellHeight(r, c), e = b - uy * cellHeight(r, c);
            auto hatch = std::make_shared<HatchEntity>(std::vector<std::vector<WorldPoint>>{{a, b, e, d}}, QStringLiteral("SOLID"), 1.0, 0.0);
            out->push_back(finish(hatch, cs.fillColor, kLineweightByBlock));
        }
    // Bordas: cada célula principal desenha em cima e à esquerda; a última linha e coluna fecham.
    for (int r = 0; r < rows(); ++r)
        for (int c = 0; c < cols(); ++c) {
            const TableCell& x = cell(r, c);
            const TableCellStyle& cs = cellStyle(r);
            if (x.covered || !cs.borders)
                continue;
            const WorldPoint tl = cellCorner(r, c);
            const double W = cellWidth(r, c), H = cellHeight(r, c);
            const WorldPoint tr = tl + ux * W, bl = tl - uy * H, br = tr - uy * H;
            // Com as linhas para cima, a "de cima" no papel é a da linha seguinte.
            const bool lastRow = r + std::max(1, x.spanRows) >= rows();
            const bool lastCol = c + std::max(1, x.spanCols) >= cols();
            if (!style.flowUp || lastRow)
                out->push_back(finish(std::make_shared<LineEntity>(tl, tr), cs.borderColor, cs.borderLineweight));
            if (style.flowUp || lastRow)
                out->push_back(finish(std::make_shared<LineEntity>(bl, br), cs.borderColor, cs.borderLineweight));
            out->push_back(finish(std::make_shared<LineEntity>(tl, bl), cs.borderColor, cs.borderLineweight));
            if (lastCol)
                out->push_back(finish(std::make_shared<LineEntity>(tr, br), cs.borderColor, cs.borderLineweight));
        }
    // Textos.
    for (int r = 0; r < rows(); ++r)
        for (int c = 0; c < cols(); ++c) {
            const TableCell& x = cell(r, c);
            if (x.covered || x.text.isEmpty())
                continue;
            const TableCellStyle& cs = cellStyle(r);
            const double h = cellTextHeight(r, c);
            const double W = cellWidth(r, c);
            const QStringList lines = wrapLines(x.text, h, W - 2 * style.hMargin, fontFamily);
            double maxW = 0.0;
            for (const QString& s : lines)
                maxW = std::max(maxW, textWidthOf(s, h, fontFamily));
            const WorldPoint origin = cellTextOrigin(r, c, maxW);
            const int a = cellAlignment(r, c);
            for (qsizetype i = 0; i < lines.size(); ++i) {
                if (lines[i].isEmpty())
                    continue;
                auto t = std::make_shared<TextEntity>(WorldPoint{}, h, angle, lines[i]);
                t->fontFamily = fontFamily;
                t->style = cs.textStyle;
                const double lw = t->width();
                double dx = 0.0;
                if (a % 3 == 2)
                    dx = (maxW - lw) / 2.0;
                else if (a % 3 == 0)
                    dx = maxW - lw;
                t->position = origin + ux * dx - uy * (double(i) * h * 5.0 / 3.0);
                out->push_back(finish(t, cs.textColor, kLineweightByBlock));
            }
        }
    m_parts = out;
}

void TableEntity::segments(std::vector<Segment>& out, double pixelsPerMeter) const
{
    for (const EntityPtr& e : *parts())
        e->segments(out, pixelsPerMeter);
}

void TableEntity::hitSegments(std::vector<Segment>& out, double pixelsPerMeter) const
{
    for (const EntityPtr& e : *parts())
        if (e->type() == EntityType::Line)
            e->hitSegments(out, pixelsPerMeter);
    // Contorno, para pegar a tabela mesmo sem bordas.
    const WorldPoint ux = dirAt(angle), uy = perpOf(ux);
    const double y0 = style.flowUp ? -height() : 0.0;
    const WorldPoint a = local(0, y0), b = a + ux * width(), d = a - uy * height(), e = b - uy * height();
    out.push_back({a, b});
    out.push_back({b, e});
    out.push_back({e, d});
    out.push_back({d, a});
}

void TableEntity::texts(std::vector<TextPlacement>& out) const
{
    for (const EntityPtr& e : *parts())
        e->texts(out);
}

void TableEntity::snapPoints(std::vector<SnapPoint>& out) const
{
    out.push_back({SnapType::Insertion, position});
    std::vector<double> ys;
    for (int r = 0; r < rows(); ++r)
        ys.push_back(rowTopOf(*this, r));
    ys.push_back(style.flowUp ? 0.0 : height());
    for (double y : ys)
        for (int c = 0; c <= cols(); ++c)
            out.push_back({SnapType::Endpoint, local(colLeftOf(*this, c), y)});
}

// Alças: 0 = canto (move), 1..cols = divisa direita de cada coluna (largura),
// cols+1 = canto de baixo à esquerda (altura), cols+2 = canto de baixo à direita (largura e altura).
void TableEntity::grips(std::vector<WorldPoint>& out) const
{
    out.push_back(position);
    for (int c = 0; c < cols(); ++c)
        out.push_back(local(colLeftOf(*this, c + 1), 0.0));
    const double far = style.flowUp ? -height() : height();
    out.push_back(local(0, far));
    out.push_back(local(width(), far));
}

bool TableEntity::moveGrip(int index, const WorldPoint& to)
{
    const WorldPoint ux = dirAt(angle), uy = perpOf(ux);
    if (index == 0) {
        position = to;
        return true;
    }
    const WorldPoint v = to - position;
    const double x = dotOf(v, ux), y = std::abs(dotOf(v, uy));
    if (index >= 1 && index <= cols()) {
        const int c = index - 1;
        const double w = x - colLeftOf(*this, c);
        if (w <= 1e-9)
            return false;
        colWidths[size_t(c)] = w;
        return true;
    }
    auto scaleRows = [&](double newH) {
        const double h = height();
        if (newH <= 1e-9 || h <= 1e-12)
            return false;
        for (int r = 0; r < rows(); ++r)
            rowHeights[size_t(r)] = rowHeight(r) * newH / h;
        return true;
    };
    if (index == cols() + 1)
        return scaleRows(y);
    if (index == cols() + 2) {
        const double w = width();
        if (x <= 1e-9 || w <= 1e-12)
            return false;
        for (double& cw : colWidths)
            cw *= x / w;
        return scaleRows(y);
    }
    return false;
}

void TableEntity::move(double dx, double dy)
{
    position = position + WorldPoint{dx, dy};
}

void TableEntity::rotate(const WorldPoint& center, double a)
{
    const double c = std::cos(a), s = std::sin(a);
    const WorldPoint v = position - center;
    position = center + WorldPoint{v.x * c - v.y * s, v.x * s + v.y * c};
    angle = normalizeAngle(angle + a);
}

void TableEntity::mirror(const WorldPoint& a, const WorldPoint& b)
{
    // A tabela não fica espelhada (o texto continua legível): o canto da direita vira o da esquerda.
    WorldPoint u = b - a;
    const double l = std::hypot(u.x, u.y);
    if (l < 1e-15)
        return;
    u = u * (1.0 / l);
    auto mir = [&](const WorldPoint& p) {
        const WorldPoint v = p - a;
        return a + u * (2.0 * dotOf(v, u)) - v;
    };
    const WorldPoint tr = local(width(), 0.0);
    const WorldPoint m0 = mir(position), m1 = mir(tr);
    angle = std::atan2(m0.y - m1.y, m0.x - m1.x);
    position = m1;
}

void TableEntity::scale(const WorldPoint& center, double factor)
{
    position = center + (position - center) * factor;
    for (double& h : rowHeights)
        h *= factor;
    for (double& w : colWidths)
        w *= factor;
    style.hMargin *= factor;
    style.vMargin *= factor;
    style.data.textHeight *= factor;
    style.header.textHeight *= factor;
    style.title.textHeight *= factor;
    for (TableCell& c : cells)
        c.textHeight *= factor;
}

void TableEntity::insertRow(int index, double h)
{
    index = std::clamp(index, 0, rows());
    if (h <= 0)
        h = rowHeights[size_t(std::clamp(index < rows() ? index : index - 1, 0, rows() - 1))];
    const int n = cols();
    std::vector<TableCell> row(static_cast<size_t>(n));
    // Célula mesclada que atravessa a nova linha: cresce.
    for (int r = 0; r < index; ++r)
        for (int c = 0; c < n; ++c) {
            TableCell& x = cell(r, c);
            if (!x.covered && r + x.spanRows > index) {
                ++x.spanRows;
                for (int k = c; k < c + x.spanCols; ++k)
                    row[size_t(k)].covered = true;
            }
        }
    cells.insert(cells.begin() + index * n, row.begin(), row.end());
    rowHeights.insert(rowHeights.begin() + index, h);
}

void TableEntity::insertColumn(int index, double w)
{
    index = std::clamp(index, 0, cols());
    if (w <= 0)
        w = colWidths[size_t(std::clamp(index < cols() ? index : index - 1, 0, cols() - 1))];
    const int oldCols = cols();
    std::vector<TableCell> next;
    next.reserve(cells.size() + size_t(rows()));
    std::vector<bool> coveredNew(size_t(rows()), false);
    for (int r = 0; r < rows(); ++r)
        for (int c = 0; c < index; ++c) {
            TableCell& x = cell(r, c);
            if (!x.covered && c + x.spanCols > index) {
                ++x.spanCols;
                for (int k = r; k < r + x.spanRows; ++k)
                    coveredNew[size_t(k)] = true;
            }
        }
    for (int r = 0; r < rows(); ++r)
        for (int c = 0; c <= oldCols; ++c) {
            if (c == index) {
                TableCell nc;
                nc.covered = coveredNew[size_t(r)];
                // Célula que ocupa a largura toda (o título) continua ocupando.
                if (c < oldCols && oldCols > 1) {
                    TableCell& first = cells[size_t(r * oldCols + c)];
                    if (c == 0 && !first.covered && first.spanCols == oldCols) {
                        nc = first;
                        nc.spanCols = oldCols + 1;
                        first = TableCell();
                        first.covered = true;
                    }
                }
                next.push_back(nc);
            }
            if (c < oldCols)
                next.push_back(cells[size_t(r * oldCols + c)]);
        }
    cells = std::move(next);
    colWidths.insert(colWidths.begin() + index, w);
}

void TableEntity::removeRow(int index)
{
    if (rows() <= 1 || index < 0 || index >= rows())
        return;
    const int n = cols();
    for (int r = 0; r <= index; ++r)
        for (int c = 0; c < n; ++c) {
            TableCell& x = cell(r, c);
            if (x.covered || r + x.spanRows <= index)
                continue;
            if (r < index) {
                --x.spanRows;
            } else if (x.spanRows > 1 || x.spanCols > 1) {
                // A principal some: a célula de baixo herda a mescla.
                TableCell& below = cell(r + 1 < rows() ? r + 1 : r, c);
                if (x.spanRows > 1) {
                    below = x;
                    below.spanRows = x.spanRows - 1;
                    below.covered = false;
                } else {
                    for (int k = c + 1; k < c + x.spanCols; ++k)
                        cell(r, k).covered = false;
                }
            }
        }
    cells.erase(cells.begin() + index * n, cells.begin() + (index + 1) * n);
    rowHeights.erase(rowHeights.begin() + index);
}

void TableEntity::removeColumn(int index)
{
    if (cols() <= 1 || index < 0 || index >= cols())
        return;
    const int n = cols();
    for (int r = 0; r < rows(); ++r)
        for (int c = 0; c <= index; ++c) {
            TableCell& x = cell(r, c);
            if (x.covered || c + x.spanCols <= index)
                continue;
            if (c < index) {
                --x.spanCols;
            } else if (x.spanCols > 1) {
                TableCell& right = cell(r, c + 1);
                right = x;
                right.spanCols = x.spanCols - 1;
                right.covered = false;
            } else if (x.spanRows > 1) {
                for (int k = r + 1; k < r + x.spanRows; ++k)
                    cell(k, c).covered = false;
            }
        }
    std::vector<TableCell> next;
    for (int r = 0; r < rows(); ++r)
        for (int c = 0; c < n; ++c)
            if (c != index)
                next.push_back(cells[size_t(r * n + c)]);
    cells = std::move(next);
    colWidths.erase(colWidths.begin() + index);
}

void TableEntity::merge(int r0, int c0, int r1, int c1)
{
    if (r0 > r1)
        std::swap(r0, r1);
    if (c0 > c1)
        std::swap(c0, c1);
    r0 = std::clamp(r0, 0, rows() - 1);
    r1 = std::clamp(r1, 0, rows() - 1);
    c0 = std::clamp(c0, 0, cols() - 1);
    c1 = std::clamp(c1, 0, cols() - 1);
    QStringList texts;
    for (int r = r0; r <= r1; ++r)
        for (int c = c0; c <= c1; ++c) {
            TableCell& x = cell(r, c);
            if (!x.covered && !x.text.isEmpty())
                texts << x.text;
            if (!x.covered)
                unmerge(r, c);
        }
    for (int r = r0; r <= r1; ++r)
        for (int c = c0; c <= c1; ++c) {
            TableCell& x = cell(r, c);
            x.covered = !(r == r0 && c == c0);
            x.spanRows = x.spanCols = 1;
            if (x.covered)
                x.text.clear();
        }
    TableCell& m = cell(r0, c0);
    m.spanRows = r1 - r0 + 1;
    m.spanCols = c1 - c0 + 1;
    m.text = texts.join(QLatin1Char(' '));
}

void TableEntity::unmerge(int r, int c)
{
    TableCell& m = cell(r, c);
    for (int rr = r; rr < std::min(rows(), r + m.spanRows); ++rr)
        for (int cc = c; cc < std::min(cols(), c + m.spanCols); ++cc)
            cell(rr, cc).covered = false;
    m.spanRows = m.spanCols = 1;
}

QString TableEntity::toTabText() const
{
    QStringList lines;
    for (int r = 0; r < rows(); ++r) {
        QStringList row;
        for (int c = 0; c < cols(); ++c)
            row << QString(cell(r, c).text).replace(QLatin1Char('\n'), QLatin1Char(' '));
        lines << row.join(QLatin1Char('\t'));
    }
    return lines.join(QLatin1Char('\n'));
}

std::vector<EntityPtr> TableEntity::exploded() const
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
