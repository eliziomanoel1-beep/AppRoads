#include "LayerSheet.h"

#include <QBuffer>
#include <QColor>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QStringConverter>
#include <QTextStream>
#include <QXmlStreamReader>
#include <private/qzipreader_p.h>
#include <private/qzipwriter_p.h>

#include <algorithm>
#include <cmath>
#include <map>

namespace {

QString esc(const QString& s)
{
    return s.toHtmlEscaped();
}

QString colName(int c) // 0 -> A
{
    QString s;
    ++c;
    while (c > 0) {
        const int r = (c - 1) % 26;
        s.prepend(QChar('A' + r));
        c = (c - 1) / 26;
    }
    return s;
}

int colIndex(const QString& ref) // "B12" -> 1
{
    int c = 0;
    for (QChar ch : ref) {
        if (!ch.isLetter())
            break;
        c = c * 26 + (ch.toUpper().unicode() - 'A' + 1);
    }
    return c - 1;
}

QString inlineCell(int col, int row, const QString& text, int style = 0)
{
    return QStringLiteral("<c r=\"%1%2\" t=\"inlineStr\"%3><is><t xml:space=\"preserve\">%4</t></is></c>")
        .arg(colName(col))
        .arg(row)
        .arg(style ? QStringLiteral(" s=\"%1\"").arg(style) : QString())
        .arg(esc(text));
}

QString numberCell(int col, int row, double v, int style = 0)
{
    return QStringLiteral("<c r=\"%1%2\"%3><v>%4</v></c>")
        .arg(colName(col))
        .arg(row)
        .arg(style ? QStringLiteral(" s=\"%1\"").arg(style) : QString())
        .arg(v, 0, 'g', 15);
}

QString aciName(int i)
{
    switch (i) {
    case 1: return LayerSheet::tr("Red");
    case 2: return LayerSheet::tr("Yellow");
    case 3: return LayerSheet::tr("Green");
    case 4: return LayerSheet::tr("Cyan");
    case 5: return LayerSheet::tr("Blue");
    case 6: return LayerSheet::tr("Magenta");
    case 7: return LayerSheet::tr("White/Black");
    default: return QString();
    }
}

QString yes()
{
    return LayerSheet::tr("Yes");
}
QString no()
{
    return LayerSheet::tr("No");
}

QString lwText(int lw)
{
    if (lw < 0)
        return LayerSheet::tr("Default");
    return QString::number(lw / 100.0, 'f', 2);
}

QString colorText(const Color& c)
{
    if (c.kind == Color::Kind::True) {
        const QColor q = QColor::fromRgb(c.rgb);
        return QStringLiteral("%1,%2,%3").arg(q.red()).arg(q.green()).arg(q.blue());
    }
    return QString::number(c.kind == Color::Kind::Index ? c.index : 7);
}

// Cabeçalhos aceitos na leitura (inglês e português).
enum Field { FName, FColor, FLinetype, FLineweight, FPlot, FOn, FFreeze, FLock, FDescription, FieldCount };

int fieldOfHeader(QString h)
{
    h = h.trimmed().toLower();
    h.replace(QRegularExpression(QStringLiteral("\\(.*\\)")), QString());
    h = h.trimmed();
    static const std::vector<std::pair<Field, QStringList>> names = {
        {FName, {QStringLiteral("name"), QStringLiteral("nome"), QStringLiteral("layer")}},
        {FColor, {QStringLiteral("color"), QStringLiteral("cor"), QStringLiteral("aci")}},
        {FLinetype, {QStringLiteral("linetype"), QStringLiteral("tipo de linha"), QStringLiteral("tipo linha")}},
        {FLineweight, {QStringLiteral("lineweight"), QStringLiteral("espessura"), QStringLiteral("peso")}},
        {FPlot, {QStringLiteral("plot"), QStringLiteral("plotar"), QStringLiteral("imprimir")}},
        {FOn, {QStringLiteral("on"), QStringLiteral("ligado"), QStringLiteral("ligada")}},
        {FFreeze, {QStringLiteral("freeze"), QStringLiteral("frozen"), QStringLiteral("congelado"), QStringLiteral("congelar")}},
        {FLock, {QStringLiteral("lock"), QStringLiteral("locked"), QStringLiteral("travado"), QStringLiteral("bloqueado")}},
        {FDescription, {QStringLiteral("description"), QStringLiteral("descrição"), QStringLiteral("descricao")}},
    };
    for (const auto& [f, list] : names)
        if (list.contains(h))
            return f;
    return -1;
}

using Table = std::vector<std::vector<QString>>;

std::optional<Table> readXlsx(const QString& path, QString* error)
{
    QZipReader zip(path);
    if (!zip.isReadable() || zip.status() != QZipReader::NoError) {
        *error = LayerSheet::tr("Could not open the spreadsheet (is it open in Excel?).");
        return std::nullopt;
    }
    // Planilha "Layers" (ou a primeira).
    QString target;
    {
        std::map<QString, QString> rels;
        QXmlStreamReader r(zip.fileData(QStringLiteral("xl/_rels/workbook.xml.rels")));
        while (!r.atEnd()) {
            r.readNext();
            if (r.isStartElement() && r.name() == QLatin1String("Relationship"))
                rels[r.attributes().value(QLatin1String("Id")).toString()] =
                    r.attributes().value(QLatin1String("Target")).toString();
        }
        QXmlStreamReader w(zip.fileData(QStringLiteral("xl/workbook.xml")));
        QString first;
        while (!w.atEnd()) {
            w.readNext();
            if (w.isStartElement() && w.name() == QLatin1String("sheet")) {
                QString rid;
                for (const auto& a : w.attributes())
                    if (a.name() == QLatin1String("id"))
                        rid = a.value().toString();
                const QString t = rels[rid];
                if (first.isEmpty())
                    first = t;
                if (w.attributes().value(QLatin1String("name")).compare(QLatin1String("Layers"), Qt::CaseInsensitive) == 0)
                    target = t;
            }
        }
        if (target.isEmpty())
            target = first;
    }
    if (target.isEmpty()) {
        *error = LayerSheet::tr("The file is not an Excel spreadsheet (.xlsx).");
        return std::nullopt;
    }
    if (target.startsWith(QLatin1Char('/')))
        target = target.mid(1);
    else if (!target.startsWith(QLatin1String("xl/")))
        target = QStringLiteral("xl/") + target;

    std::vector<QString> shared;
    {
        QXmlStreamReader s(zip.fileData(QStringLiteral("xl/sharedStrings.xml")));
        QString current;
        bool inSi = false;
        while (!s.atEnd()) {
            s.readNext();
            if (s.isStartElement() && s.name() == QLatin1String("si")) {
                inSi = true;
                current.clear();
            } else if (s.isStartElement() && s.name() == QLatin1String("t") && inSi) {
                current += s.readElementText();
            } else if (s.isStartElement() && (s.name() == QLatin1String("rPh"))) {
                s.skipCurrentElement();
            } else if (s.isEndElement() && s.name() == QLatin1String("si")) {
                shared.push_back(current);
                inSi = false;
            }
        }
    }

    Table table;
    QXmlStreamReader x(zip.fileData(target));
    int row = -1, col = 0;
    QString type, value;
    bool inCell = false;
    int autoRow = 0;
    while (!x.atEnd()) {
        x.readNext();
        if (x.isStartElement()) {
            if (x.name() == QLatin1String("row")) {
                const QString r = x.attributes().value(QLatin1String("r")).toString();
                row = r.isEmpty() ? autoRow : r.toInt() - 1;
                autoRow = row + 1;
                col = 0;
            } else if (x.name() == QLatin1String("c")) {
                const QString r = x.attributes().value(QLatin1String("r")).toString();
                if (!r.isEmpty())
                    col = colIndex(r);
                type = x.attributes().value(QLatin1String("t")).toString();
                value.clear();
                inCell = true;
            } else if (inCell && x.name() == QLatin1String("v")) {
                value = x.readElementText();
            } else if (inCell && x.name() == QLatin1String("t")) {
                value += x.readElementText();
            }
        } else if (x.isEndElement() && x.name() == QLatin1String("c")) {
            inCell = false;
            if (type == QLatin1String("s")) {
                const int i = value.toInt();
                value = i >= 0 && i < int(shared.size()) ? shared[size_t(i)] : QString();
            } else if (type == QLatin1String("b")) {
                value = value == QLatin1String("1") ? yes() : no();
            }
            if (row >= 0 && col >= 0 && col < 64) {
                if (int(table.size()) <= row)
                    table.resize(size_t(row) + 1);
                auto& r = table[size_t(row)];
                if (int(r.size()) <= col)
                    r.resize(size_t(col) + 1);
                r[size_t(col)] = value;
            }
            ++col;
        }
    }
    return table;
}

std::optional<Table> readCsv(const QString& path, QString* error)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        *error = LayerSheet::tr("Could not open the file.");
        return std::nullopt;
    }
    QByteArray data = f.readAll();
    auto enc = QStringConverter::encodingForData(data);
    QString text = QStringDecoder(enc.value_or(QStringConverter::Utf8)).decode(data);
    if (text.contains(QChar::ReplacementCharacter))
        text = QString::fromLatin1(data);
    const QStringList lines = text.split(QRegularExpression(QStringLiteral("\r\n|\n|\r")));
    const QChar sep = lines.value(0).count(QLatin1Char(';')) >= lines.value(0).count(QLatin1Char(','))
                          ? QLatin1Char(';')
                          : QLatin1Char(',');
    Table table;
    for (const QString& line : lines) {
        std::vector<QString> row;
        QString cell;
        bool quoted = false;
        for (int i = 0; i < line.size(); ++i) {
            const QChar c = line[i];
            if (c == QLatin1Char('"')) {
                if (quoted && i + 1 < line.size() && line[i + 1] == QLatin1Char('"')) {
                    cell += c;
                    ++i;
                } else {
                    quoted = !quoted;
                }
            } else if (c == sep && !quoted) {
                row.push_back(cell);
                cell.clear();
            } else {
                cell += c;
            }
        }
        row.push_back(cell);
        table.push_back(row);
    }
    return table;
}

} // namespace

std::optional<Color> LayerSheet::parseColor(const QString& input)
{
    QString t = input.trimmed().toLower();
    if (t.isEmpty())
        return std::nullopt;
    // "1 - Red", "180", "255,128,0"
    static const QRegularExpression rgb(QStringLiteral("^(\\d{1,3})\\s*[,;/ ]\\s*(\\d{1,3})\\s*[,;/ ]\\s*(\\d{1,3})$"));
    if (const auto m = rgb.match(t); m.hasMatch()) {
        const int r = m.captured(1).toInt(), g = m.captured(2).toInt(), b = m.captured(3).toInt();
        if (r <= 255 && g <= 255 && b <= 255)
            return Color::fromRgb(QColor(r, g, b));
        return std::nullopt;
    }
    static const QRegularExpression lead(QStringLiteral("^(\\d+)(\\.0+)?(\\s|$|-)"));
    if (const auto m = lead.match(t); m.hasMatch()) {
        const int i = m.captured(1).toInt();
        if (i >= 1 && i <= 255)
            return Color::fromIndex(i);
        return std::nullopt;
    }
    static const std::vector<std::pair<QStringList, int>> names = {
        {{QStringLiteral("red"), QStringLiteral("vermelho")}, 1},
        {{QStringLiteral("yellow"), QStringLiteral("amarelo")}, 2},
        {{QStringLiteral("green"), QStringLiteral("verde")}, 3},
        {{QStringLiteral("cyan"), QStringLiteral("ciano")}, 4},
        {{QStringLiteral("blue"), QStringLiteral("azul")}, 5},
        {{QStringLiteral("magenta")}, 6},
        {{QStringLiteral("white"), QStringLiteral("branco"), QStringLiteral("black"), QStringLiteral("preto"),
          QStringLiteral("white/black"), QStringLiteral("branco/preto")},
         7},
    };
    for (const auto& [list, i] : names)
        if (list.contains(t))
            return Color::fromIndex(i);
    return std::nullopt;
}

std::optional<int> LayerSheet::parseLineweight(const QString& input)
{
    QString t = input.trimmed().toLower();
    if (t.isEmpty() || t == QLatin1String("default") || t == QStringLiteral("padrão") || t == QLatin1String("padrao"))
        return kLineweightDefault;
    t.remove(QStringLiteral("mm"));
    t = t.trimmed();
    t.replace(QLatin1Char(','), QLatin1Char('.'));
    bool ok = false;
    double v = t.toDouble(&ok);
    if (!ok || v < 0)
        return std::nullopt;
    if (v > 2.2) // escreveu em centésimos (25 = 0,25 mm)
        v /= 100.0;
    const int hundredths = int(std::lround(v * 100.0));
    const auto& list = standardLineweights();
    // A espessura padrão mais próxima.
    int best = list.front();
    for (int lw : list)
        if (std::abs(lw - hundredths) < std::abs(best - hundredths))
            best = lw;
    return best;
}

std::optional<bool> LayerSheet::parseYesNo(const QString& input)
{
    const QString t = input.trimmed().toLower();
    static const QStringList yesList = {QStringLiteral("yes"), QStringLiteral("y"),   QStringLiteral("sim"),
                                        QStringLiteral("s"),   QStringLiteral("1"),   QStringLiteral("x"),
                                        QStringLiteral("true"), QStringLiteral("verdadeiro")};
    static const QStringList noList = {QStringLiteral("no"),    QStringLiteral("n"),     QStringLiteral("não"),
                                       QStringLiteral("nao"),   QStringLiteral("0"),     QStringLiteral("false"),
                                       QStringLiteral("falso")};
    if (yesList.contains(t))
        return true;
    if (noList.contains(t))
        return false;
    return std::nullopt;
}

bool LayerSheet::write(const QString& path, const std::vector<Layer>& layers, const QStringList& linetypeNames,
                       QString* error)
{
    const QString listsName = tr("Lists");
    const QString lists = QStringLiteral("'%1'!").arg(listsName);
    const QStringList headers = {tr("Name"),       tr("Color (ACI 1-255)"), tr("Linetype"),
                                 tr("Lineweight (mm)"), tr("Plot"),        tr("On"),
                                 tr("Freeze"),     tr("Lock"),              tr("Description")};

    // ------------------------------------------------ planilha Layers
    QString s1 = QStringLiteral(
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
        "<worksheet xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\" "
        "xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\">"
        "<sheetViews><sheetView workbookViewId=\"0\" tabSelected=\"1\"><pane ySplit=\"1\" topLeftCell=\"A2\" "
        "activePane=\"bottomLeft\" state=\"frozen\"/></sheetView></sheetViews>"
        "<cols><col min=\"1\" max=\"1\" width=\"30\" customWidth=\"1\"/><col min=\"2\" max=\"2\" width=\"18\" customWidth=\"1\"/>"
        "<col min=\"3\" max=\"3\" width=\"18\" customWidth=\"1\"/><col min=\"4\" max=\"4\" width=\"17\" customWidth=\"1\"/>"
        "<col min=\"5\" max=\"8\" width=\"10\" customWidth=\"1\"/><col min=\"9\" max=\"9\" width=\"40\" customWidth=\"1\"/></cols>"
        "<sheetData>");
    s1 += QStringLiteral("<row r=\"1\">");
    for (int c = 0; c < headers.size(); ++c)
        s1 += inlineCell(c, 1, headers[c], 1);
    s1 += QStringLiteral("</row>");
    int row = 2;
    for (const Layer& l : layers) {
        s1 += QStringLiteral("<row r=\"%1\">").arg(row);
        s1 += inlineCell(FName, row, l.name);
        const QString color = colorText(l.color);
        bool isNumber = false;
        const int aci = color.toInt(&isNumber);
        s1 += isNumber ? numberCell(FColor, row, aci, 1 + aci) : inlineCell(FColor, row, color);
        s1 += inlineCell(FLinetype, row, l.linetype);
        s1 += inlineCell(FLineweight, row, lwText(l.lineweight));
        s1 += inlineCell(FPlot, row, l.plot ? yes() : no());
        s1 += inlineCell(FOn, row, l.on ? yes() : no());
        s1 += inlineCell(FFreeze, row, l.frozen ? yes() : no());
        s1 += inlineCell(FLock, row, l.locked ? yes() : no());
        if (!l.description.isEmpty())
            s1 += inlineCell(FDescription, row, l.description);
        s1 += QStringLiteral("</row>");
        ++row;
    }
    s1 += QStringLiteral("</sheetData>");
    const int lastLt = 1 + int(linetypeNames.size());
    const int lastLw = 2 + int(standardLineweights().size());
    auto validation = [&](const QString& range, const QString& formula, const QString& title, const QString& prompt) {
        return QStringLiteral("<dataValidation type=\"list\" allowBlank=\"1\" showInputMessage=\"1\" showErrorMessage=\"1\" "
                              "promptTitle=\"%1\" prompt=\"%2\" sqref=\"%3\"><formula1>%4</formula1></dataValidation>")
            .arg(esc(title), esc(prompt), range, esc(formula));
    };
    s1 += QStringLiteral("<dataValidations count=\"8\">");
    s1 += validation(QStringLiteral("B2:B2000"), lists + QStringLiteral("$A$2:$A$256"), tr("Color"),
                     tr("ACI color number 1 to 255 (see the Lists sheet). True color: R,G,B"));
    s1 += validation(QStringLiteral("C2:C2000"), lists + QStringLiteral("$D$2:$D$%1").arg(lastLt), tr("Linetype"),
                     tr("Choose the linetype"));
    s1 += validation(QStringLiteral("D2:D2000"), lists + QStringLiteral("$E$2:$E$%1").arg(lastLw), tr("Lineweight"),
                     tr("Lineweight in mm"));
    const QString yn = lists + QStringLiteral("$F$2:$F$3");
    s1 += validation(QStringLiteral("E2:E2000"), yn, tr("Plot"), tr("Print this layer?"));
    s1 += validation(QStringLiteral("F2:F2000"), yn, tr("On"), tr("Layer turned on?"));
    s1 += validation(QStringLiteral("G2:G2000"), yn, tr("Freeze"), tr("Layer frozen?"));
    s1 += validation(QStringLiteral("H2:H2000"), yn, tr("Lock"), tr("Layer locked?"));
    s1 += QStringLiteral("<dataValidation type=\"textLength\" operator=\"lessThanOrEqual\" allowBlank=\"1\" sqref=\"A2:A2000\">"
                         "<formula1>255</formula1></dataValidation>");
    s1 += QStringLiteral("</dataValidations>"
                         "<pageMargins left=\"0.7\" right=\"0.7\" top=\"0.75\" bottom=\"0.75\" header=\"0.3\" footer=\"0.3\"/>"
                         "</worksheet>");

    // ------------------------------------------------ planilha de listas (e tabela de cores)
    QString s2 = QStringLiteral(
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
        "<worksheet xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\">"
        "<cols><col min=\"1\" max=\"1\" width=\"8\" customWidth=\"1\"/><col min=\"2\" max=\"2\" width=\"10\" customWidth=\"1\"/>"
        "<col min=\"3\" max=\"3\" width=\"16\" customWidth=\"1\"/><col min=\"4\" max=\"4\" width=\"20\" customWidth=\"1\"/>"
        "<col min=\"5\" max=\"6\" width=\"16\" customWidth=\"1\"/></cols><sheetData>");
    const int lastRow = std::max({256, lastLt, lastLw});
    for (int r = 1; r <= lastRow; ++r) {
        s2 += QStringLiteral("<row r=\"%1\">").arg(r);
        if (r == 1) {
            s2 += inlineCell(0, 1, tr("ACI"), 1) + inlineCell(1, 1, tr("Sample"), 1) + inlineCell(2, 1, tr("Color name"), 1)
                  + inlineCell(3, 1, tr("Linetypes"), 1) + inlineCell(4, 1, tr("Lineweights"), 1)
                  + inlineCell(5, 1, tr("Yes/No"), 1);
        } else {
            const int aci = r - 1;
            if (aci <= 255) {
                s2 += numberCell(0, r, aci);
                s2 += inlineCell(1, r, QString(), 1 + aci);
                const QColor q = aciColor(aci);
                const QString name = aciName(aci);
                s2 += inlineCell(2, r, name.isEmpty() ? QStringLiteral("RGB %1,%2,%3").arg(q.red()).arg(q.green()).arg(q.blue())
                                                      : name);
            }
            if (r - 2 < linetypeNames.size())
                s2 += inlineCell(3, r, linetypeNames[r - 2]);
            if (r == 2)
                s2 += inlineCell(4, r, lwText(kLineweightDefault));
            else if (r - 3 < int(standardLineweights().size()))
                s2 += inlineCell(4, r, lwText(standardLineweights()[size_t(r - 3)]));
            if (r == 2)
                s2 += inlineCell(5, r, yes());
            else if (r == 3)
                s2 += inlineCell(5, r, no());
        }
        s2 += QStringLiteral("</row>");
    }
    s2 += QStringLiteral("</sheetData><pageMargins left=\"0.7\" right=\"0.7\" top=\"0.75\" bottom=\"0.75\" header=\"0.3\" "
                         "footer=\"0.3\"/></worksheet>");

    // ------------------------------------------------ estilos: cabeçalho e uma cor de fundo por ACI
    QString fills = QStringLiteral("<fill><patternFill patternType=\"none\"/></fill><fill><patternFill patternType=\"gray125\"/></fill>"
                                   "<fill><patternFill patternType=\"solid\"><fgColor rgb=\"FF2F3B4F\"/><bgColor indexed=\"64\"/></patternFill></fill>");
    QString xfs = QStringLiteral("<xf numFmtId=\"0\" fontId=\"0\" fillId=\"0\" borderId=\"0\" xfId=\"0\"/>"
                                 "<xf numFmtId=\"0\" fontId=\"1\" fillId=\"2\" borderId=\"0\" xfId=\"0\" applyFont=\"1\" applyFill=\"1\"/>");
    for (int i = 1; i <= 255; ++i) {
        const QColor q = aciColor(i);
        fills += QStringLiteral("<fill><patternFill patternType=\"solid\"><fgColor rgb=\"FF%1\"/><bgColor indexed=\"64\"/></patternFill></fill>")
                     .arg(q.name().mid(1).toUpper());
        const bool dark = q.lightness() < 110;
        xfs += QStringLiteral("<xf numFmtId=\"0\" fontId=\"%1\" fillId=\"%2\" borderId=\"0\" xfId=\"0\" applyFont=\"1\" applyFill=\"1\"/>")
                   .arg(dark ? 2 : 0)
                   .arg(2 + i);
    }
    const QString styles =
        QStringLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
                       "<styleSheet xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\">"
                       "<fonts count=\"3\"><font><sz val=\"11\"/><name val=\"Calibri\"/><family val=\"2\"/></font>"
                       "<font><b/><sz val=\"11\"/><color rgb=\"FFFFFFFF\"/><name val=\"Calibri\"/><family val=\"2\"/></font>"
                       "<font><sz val=\"11\"/><color rgb=\"FFFFFFFF\"/><name val=\"Calibri\"/><family val=\"2\"/></font></fonts>"
                       "<fills count=\"%1\">%2</fills>"
                       "<borders count=\"1\"><border><left/><right/><top/><bottom/><diagonal/></border></borders>"
                       "<cellStyleXfs count=\"1\"><xf numFmtId=\"0\" fontId=\"0\" fillId=\"0\" borderId=\"0\"/></cellStyleXfs>"
                       "<cellXfs count=\"%3\">%4</cellXfs>"
                       "<cellStyles count=\"1\"><cellStyle name=\"Normal\" xfId=\"0\" builtinId=\"0\"/></cellStyles>"
                       "</styleSheet>")
            .arg(3 + 255)
            .arg(fills)
            .arg(2 + 255)
            .arg(xfs);

    const QString workbook = QStringLiteral(
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
        "<workbook xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\" "
        "xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\">"
        "<bookViews><workbookView activeTab=\"0\"/></bookViews>"
        "<sheets><sheet name=\"Layers\" sheetId=\"1\" r:id=\"rId1\"/><sheet name=\"%1\" sheetId=\"2\" r:id=\"rId2\"/></sheets>"
        "</workbook>").arg(esc(listsName));
    const QString workbookRels = QStringLiteral(
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
        "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
        "<Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/worksheet\" Target=\"worksheets/sheet1.xml\"/>"
        "<Relationship Id=\"rId2\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/worksheet\" Target=\"worksheets/sheet2.xml\"/>"
        "<Relationship Id=\"rId3\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/styles\" Target=\"styles.xml\"/>"
        "</Relationships>");
    const QString rootRels = QStringLiteral(
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
        "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
        "<Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument\" Target=\"xl/workbook.xml\"/>"
        "</Relationships>");
    const QString types = QStringLiteral(
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
        "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\">"
        "<Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>"
        "<Default Extension=\"xml\" ContentType=\"application/xml\"/>"
        "<Override PartName=\"/xl/workbook.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.sheet.main+xml\"/>"
        "<Override PartName=\"/xl/worksheets/sheet1.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.worksheet+xml\"/>"
        "<Override PartName=\"/xl/worksheets/sheet2.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.worksheet+xml\"/>"
        "<Override PartName=\"/xl/styles.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.styles+xml\"/>"
        "</Types>");

    QFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        *error = tr("Could not save the file (is it open in Excel?).");
        return false;
    }
    {
        QZipWriter zip(&file);
        zip.setCompressionPolicy(QZipWriter::AlwaysCompress);
        zip.addFile(QStringLiteral("[Content_Types].xml"), types.toUtf8());
        zip.addFile(QStringLiteral("_rels/.rels"), rootRels.toUtf8());
        zip.addFile(QStringLiteral("xl/workbook.xml"), workbook.toUtf8());
        zip.addFile(QStringLiteral("xl/_rels/workbook.xml.rels"), workbookRels.toUtf8());
        zip.addFile(QStringLiteral("xl/styles.xml"), styles.toUtf8());
        zip.addFile(QStringLiteral("xl/worksheets/sheet1.xml"), s1.toUtf8());
        zip.addFile(QStringLiteral("xl/worksheets/sheet2.xml"), s2.toUtf8());
        zip.close();
        if (zip.status() != QZipWriter::NoError) {
            *error = tr("Could not save the file.");
            return false;
        }
    }
    return true;
}

std::optional<std::vector<Layer>> LayerSheet::read(const QString& path, const QStringList& linetypeNames,
                                                   QStringList* warnings, QString* error)
{
    const bool csv = QFileInfo(path).suffix().compare(QLatin1String("csv"), Qt::CaseInsensitive) == 0;
    const auto table = csv ? readCsv(path, error) : readXlsx(path, error);
    if (!table)
        return std::nullopt;

    // Acha a linha de cabeçalho (a primeira que tem "Nome"/"Name").
    int header = -1;
    int columns[FieldCount];
    std::fill(std::begin(columns), std::end(columns), -1);
    for (int r = 0; r < std::min<int>(10, int(table->size())) && header < 0; ++r) {
        int found[FieldCount];
        std::fill(std::begin(found), std::end(found), -1);
        for (int c = 0; c < int((*table)[size_t(r)].size()); ++c) {
            const int f = fieldOfHeader((*table)[size_t(r)][size_t(c)]);
            if (f >= 0 && found[f] < 0)
                found[f] = c;
        }
        if (found[FName] >= 0) {
            header = r;
            std::copy(std::begin(found), std::end(found), std::begin(columns));
        }
    }
    if (header < 0) {
        // Sem cabeçalho: colunas na ordem do modelo.
        for (int f = 0; f < FieldCount; ++f)
            columns[f] = f;
    }

    std::vector<Layer> out;
    std::map<QString, size_t> seen;
    for (int r = header + 1; r < int(table->size()); ++r) {
        const auto& cells = (*table)[size_t(r)];
        auto cell = [&](Field f) {
            const int c = columns[f];
            return c >= 0 && c < int(cells.size()) ? cells[size_t(c)].trimmed() : QString();
        };
        const QString name = cell(FName);
        if (name.isEmpty())
            continue;
        const int line = r + 1;
        if (!isValidName(name)) {
            warnings->append(tr("Row %1: invalid layer name \"%2\" (skipped).").arg(line).arg(name));
            continue;
        }
        Layer l;
        l.name = name;
        if (const QString t = cell(FColor); !t.isEmpty()) {
            if (const auto c = parseColor(t))
                l.color = *c;
            else
                warnings->append(tr("Row %1: color \"%2\" not understood, using 7.").arg(line).arg(t));
        }
        if (const QString t = cell(FLinetype); !t.isEmpty()) {
            QString match;
            for (const QString& n : linetypeNames)
                if (n.compare(t, Qt::CaseInsensitive) == 0)
                    match = n;
            if (match.isEmpty())
                warnings->append(tr("Row %1: linetype \"%2\" not found, using Continuous.").arg(line).arg(t));
            else
                l.linetype = match;
        }
        if (const QString t = cell(FLineweight); !t.isEmpty()) {
            if (const auto lw = parseLineweight(t))
                l.lineweight = *lw;
            else
                warnings->append(tr("Row %1: lineweight \"%2\" not understood, using Default.").arg(line).arg(t));
        }
        auto flag = [&](Field f, bool& target, const QString& label) {
            const QString t = cell(f);
            if (t.isEmpty())
                return;
            if (const auto b = parseYesNo(t))
                target = *b;
            else
                warnings->append(tr("Row %1: \"%2\" in %3 is not Yes/No.").arg(line).arg(t, label));
        };
        flag(FPlot, l.plot, tr("Plot"));
        flag(FOn, l.on, tr("On"));
        flag(FFreeze, l.frozen, tr("Freeze"));
        flag(FLock, l.locked, tr("Lock"));
        l.description = cell(FDescription);
        const QString key = name.toUpper();
        if (const auto it = seen.find(key); it != seen.end()) {
            warnings->append(tr("Row %1: layer \"%2\" repeated, the last row wins.").arg(line).arg(name));
            out[it->second] = l;
        } else {
            seen[key] = out.size();
            out.push_back(l);
        }
    }
    if (out.empty()) {
        *error = tr("No layers found. Fill in the Name column (first sheet, from row 2).");
        return std::nullopt;
    }
    return out;
}
