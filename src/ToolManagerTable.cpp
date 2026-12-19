// Tabelas, como no CAD: -TABLE (e TABLE depois da caixa de diálogo), TABLEDIT
// e as operações de célula (inserir/apagar linha e coluna, mesclar).
#include "ToolManager.h"

#include "Document.h"
#include "Table.h"

#include <QLocale>

#include <algorithm>
#include <cmath>

namespace {

bool number(const QString& text, double& value)
{
    bool ok = false;
    value = QLocale::c().toDouble(QString(text.trimmed()).replace(QLatin1Char(','), QLatin1Char('.')), &ok);
    return ok;
}

bool isOption(const QString& upper, std::initializer_list<const char*> words)
{
    for (const char* w : words)
        if (upper == QString::fromUtf8(w))
            return true;
    return false;
}

// Passos do -TABLE.
constexpr int kCols = 0;
constexpr int kRows = 1;
constexpr int kPoint = 2;
constexpr int kStyle = 3;
constexpr int kWidth = 4;
constexpr int kHeight = 5;

} // namespace

std::shared_ptr<TableEntity> ToolManager::buildTable(const TableStyle& style, int dataRows, int cols, double colWidth, int rowLines,
                                                     const QString& font)
{
    const int extra = (style.suppressTitle ? 0 : 1) + (style.suppressHeader ? 0 : 1);
    auto t = std::make_shared<TableEntity>(std::max(1, dataRows) + extra, std::max(1, cols), colWidth, 1.0);
    t->style = style;
    t->fontFamily = font;
    const int lines = std::max(1, rowLines);
    for (int r = 0; r < t->rows(); ++r) {
        const double h = t->cellStyle(r).textHeight;
        t->rowHeights[size_t(r)] = h * 4.0 / 3.0 + double(lines - 1) * h * 5.0 / 3.0 + 2 * style.vMargin;
    }
    if (!style.suppressTitle && t->cols() > 1)
        t->merge(0, 0, 0, t->cols() - 1); // o título ocupa a largura toda
    return t;
}

void ToolManager::startTableInsert(const QString& style, int cols, int dataRows, double colWidth, int rowLines)
{
    m_tbStyle = style;
    m_tbCols = std::max(1, cols);
    m_tbRows = std::max(1, dataRows);
    m_tbColWidth = colWidth;
    m_tbRowLines = std::max(1, rowLines);
    begin(Tool::Table);
    m_step = kPoint;
    prompt();
    emit previewChanged();
}

void ToolManager::tbBegin(const QString& upperName)
{
    m_tbTarget = 0;
    m_tbRow = m_tbCol = -1;
    m_tbOp = 0;
    if (m_tool == Tool::Table) {
        if (!m_doc->tableStyle(m_tbStyle))
            m_tbStyle = m_doc->currentTableStyle();
        const TableStyle* s = m_doc->tableStyle(m_tbStyle);
        message(tr("Current table style: %1  Cell width: %2  Cell height: %3 line(s)")
                    .arg(s ? s->name : m_tbStyle, QLocale().toString(m_tbColWidth, 'f', 4))
                    .arg(m_tbRowLines));
        return;
    }
    static const std::pair<const char*, int> ops[] = {
        {"TABLEDIT", 0},       {"TABLEROWABOVE", 1}, {"TABLEROWBELOW", 2},  {"TABLECOLLEFT", 3}, {"TABLECOLRIGHT", 4},
        {"TABLEROWDELETE", 5}, {"TABLECOLDELETE", 6}, {"TABLEMERGE", 7},    {"TABLEUNMERGE", 8}};
    for (const auto& [name, op] : ops)
        if (upperName == QLatin1String(name))
            m_tbOp = op;
}

bool ToolManager::tbValueStep() const
{
    return m_tool == Tool::Table && (m_step == kCols || m_step == kRows || m_step == kWidth || m_step == kHeight);
}

bool ToolManager::tbPickStep() const
{
    return m_tool == Tool::TableCell;
}

bool ToolManager::tbExpectsText() const
{
    return m_tool == Tool::Table && m_step == kStyle;
}

bool ToolManager::tbPrompt(QString& text) const
{
    if (m_tool == Tool::Table) {
        switch (m_step) {
        case kCols: text = tr("Enter number of columns or [Auto/from Style/data Link] <%1>:").arg(m_tbCols); return true;
        case kRows: text = tr("Enter number of rows or [Auto] <%1>:").arg(m_tbRows); return true;
        case kPoint: text = tr("Specify insertion point or [Style/Width/Height]:"); return true;
        case kStyle: text = tr("Enter a table style name or [?] <%1>:").arg(m_tbStyle); return true;
        case kWidth: text = tr("Specify column width <%1>:").arg(QLocale().toString(m_tbColWidth, 'f', 4)); return true;
        case kHeight: text = tr("Specify row height in lines <%1>:").arg(m_tbRowLines); return true;
        default: return false;
        }
    }
    if (m_tool == Tool::TableCell) {
        text = m_step == 0 ? tr("Pick a table cell:") : tr("Pick the opposite cell:");
        return true;
    }
    return false;
}

std::shared_ptr<TableEntity> ToolManager::tbBuild(const WorldPoint& at) const
{
    const TableStyle* s = m_doc->tableStyle(m_tbStyle);
    const TableStyle style = s ? *s : TableStyle();
    const TextStyle* ts = m_doc->textStyle(style.data.textStyle);
    auto t = buildTable(style, m_tbRows, m_tbCols, m_tbColWidth, m_tbRowLines, ts ? ts->font : QStringLiteral("Arial"));
    t->position = at;
    return t;
}

bool ToolManager::tbPoint(const WorldPoint& p)
{
    if (m_tool == Tool::Table) {
        if (m_step != kPoint)
            return true;
        auto t = tbBuild(p);
        const std::vector<quint64> ids = m_doc->addNewEntities({t}, tr("Table"));
        finish();
        if (!ids.empty() && m_tbCellEditor)
            m_tbCellEditor(ids.front(), 0, 0); // escreve no título (ou na 1ª célula)
        return true;
    }
    if (m_tool != Tool::TableCell)
        return false;
    // Escolher a célula.
    auto tableAt = [&](const WorldPoint& q, int& r, int& c) -> quint64 {
        const quint64 id = pickAt(q);
        const EntityPtr e = id ? m_doc->entity(id) : nullptr;
        if (!e || e->type() != EntityType::Table)
            return 0;
        return static_cast<const TableEntity&>(*e).cellAt(q, r, c) ? id : 0;
    };
    int r = -1, c = -1;
    if (m_step == 1) {
        // Mesclar: célula oposta, na mesma tabela.
        const EntityPtr e = m_doc->entity(m_tbTarget);
        if (!e || e->type() != EntityType::Table || !static_cast<const TableEntity&>(*e).cellAt(p, r, c)) {
            message(tr("Pick a cell of the same table."));
            return true;
        }
        auto copy = std::static_pointer_cast<TableEntity>(e->clone());
        const TableCell& far = copy->cell(r, c);
        copy->merge(m_tbRow, m_tbCol, r + far.spanRows - 1, c + far.spanCols - 1);
        m_doc->replaceEntities({{m_tbTarget, copy}}, tr("Merge Cells"));
        finish();
        return true;
    }
    const quint64 id = tableAt(p, r, c);
    if (!id) {
        message(tr("Object selected is not a table."));
        return true;
    }
    if (m_tbOp == 0) {
        finish();
        if (m_tbCellEditor)
            m_tbCellEditor(id, r, c);
        return true;
    }
    if (m_tbOp == 7) {
        m_tbTarget = id;
        m_tbRow = r;
        m_tbCol = c;
        m_step = 1;
        prompt();
        return true;
    }
    auto copy = std::static_pointer_cast<TableEntity>(m_doc->entity(id)->clone());
    const TableCell& cell = copy->cell(r, c);
    QString desc;
    switch (m_tbOp) {
    case 1: copy->insertRow(r); desc = tr("Insert Row"); break;
    case 2: copy->insertRow(r + cell.spanRows); desc = tr("Insert Row"); break;
    case 3: copy->insertColumn(c); desc = tr("Insert Column"); break;
    case 4: copy->insertColumn(c + cell.spanCols); desc = tr("Insert Column"); break;
    case 5:
        if (copy->rows() <= 1) {
            message(tr("A table needs at least one row."));
            return true;
        }
        copy->removeRow(r);
        desc = tr("Delete Row");
        break;
    case 6:
        if (copy->cols() <= 1) {
            message(tr("A table needs at least one column."));
            return true;
        }
        copy->removeColumn(c);
        desc = tr("Delete Column");
        break;
    case 8: copy->unmerge(r, c); desc = tr("Unmerge Cells"); break;
    default: break;
    }
    m_doc->replaceEntities({{id, copy}}, desc);
    finish();
    return true;
}

bool ToolManager::tbInput(const QString& text, const QString& upper)
{
    if (m_tool != Tool::Table)
        return false;
    double v = 0.0;
    switch (m_step) {
    case kCols:
        if (isOption(upper, {"A", "AUTO", "S", "STYLE", "ESTILO", "L", "LINK", "DATA LINK"})) {
            message(tr("This option is not available. Enter the number of columns."));
            return true;
        }
        if (!number(text, v) || v < 1 || v != std::floor(v)) {
            message(tr("Value must be a positive integer."));
            return true;
        }
        m_tbCols = int(v);
        m_step = kRows;
        break;
    case kRows:
        if (isOption(upper, {"A", "AUTO"})) {
            message(tr("This option is not available. Enter the number of rows."));
            return true;
        }
        if (!number(text, v) || v < 1 || v != std::floor(v)) {
            message(tr("Value must be a positive integer."));
            return true;
        }
        m_tbRows = int(v);
        m_step = kPoint;
        break;
    case kPoint:
        if (isOption(upper, {"S", "STYLE", "ESTILO"}))
            m_step = kStyle;
        else if (isOption(upper, {"W", "WIDTH", "L", "LARGURA"}))
            m_step = kWidth;
        else if (isOption(upper, {"H", "HEIGHT", "A", "ALTURA"}))
            m_step = kHeight;
        else
            return false; // coordenada digitada
        break;
    case kStyle: {
        if (upper == QLatin1String("?")) {
            QStringList names;
            for (const TableStyle& s : m_doc->tableStyles())
                names << s.name;
            message(names.join(QStringLiteral(", ")));
            return true;
        }
        const TableStyle* s = m_doc->tableStyle(text.trimmed());
        if (!s) {
            message(tr("Table style %1 not found.").arg(text.trimmed()));
            return true;
        }
        m_tbStyle = s->name;
        m_step = kPoint;
        break;
    }
    case kWidth:
        if (!number(text, v) || v <= 0) {
            message(tr("Value must be positive and nonzero."));
            return true;
        }
        m_tbColWidth = v;
        m_step = kPoint;
        break;
    case kHeight:
        if (!number(text, v) || v < 1 || v != std::floor(v)) {
            message(tr("Value must be a positive integer."));
            return true;
        }
        m_tbRowLines = int(v);
        m_step = kPoint;
        break;
    default: return false;
    }
    prompt();
    emit previewChanged();
    return true;
}

bool ToolManager::tbEnter()
{
    if (m_tool == Tool::Table) {
        switch (m_step) {
        case kCols: m_step = kRows; break;
        case kRows: m_step = kPoint; break;
        case kStyle:
        case kWidth:
        case kHeight: m_step = kPoint; break;
        default: return true;
        }
        prompt();
        emit previewChanged();
        return true;
    }
    if (m_tool == Tool::TableCell) {
        finish();
        return true;
    }
    return false;
}

void ToolManager::tbPreview(std::vector<EntityPtr>& out) const
{
    if (m_tool == Tool::Table && m_step == kPoint && !m_selecting)
        out.push_back(tbBuild(m_cursor));
}
