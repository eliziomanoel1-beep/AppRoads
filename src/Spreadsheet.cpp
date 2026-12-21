#include "Spreadsheet.h"

#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QStringConverter>
#include <QXmlStreamReader>
#include <private/qzipreader_p.h>
#include <private/qzipwriter_p.h>

#include <map>

namespace sheet {

namespace {

QString esc(const QString& s) { return s.toHtmlEscaped(); }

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

QString cell(int col, int row, const QVariant& v, int style = 0)
{
    const QString st = style ? QStringLiteral(" s=\"%1\"").arg(style) : QString();
    const QString ref = colName(col) + QString::number(row);
    if (v.typeId() == QMetaType::Double || v.typeId() == QMetaType::Int || v.typeId() == QMetaType::LongLong)
        return QStringLiteral("<c r=\"%1\"%2><v>%3</v></c>").arg(ref, st, QString::number(v.toDouble(), 'g', 15));
    const QString t = v.toString();
    if (t.isEmpty() && !style)
        return QString();
    return QStringLiteral("<c r=\"%1\" t=\"inlineStr\"%2><is><t xml:space=\"preserve\">%3</t></is></c>").arg(ref, st, esc(t));
}


std::optional<Table> readXlsx(const QString& path, const QString& sheetName, QString* error)
{
    QZipReader zip(path);
    if (!zip.isReadable() || zip.status() != QZipReader::NoError) {
        *error = QCoreApplication::translate("Spreadsheet", "Could not open the spreadsheet (is it open in Excel?).");
        return std::nullopt;
    }
    QString target;
    {
        std::map<QString, QString> rels;
        QXmlStreamReader r(zip.fileData(QStringLiteral("xl/_rels/workbook.xml.rels")));
        while (!r.atEnd()) {
            r.readNext();
            if (r.isStartElement() && r.name() == QLatin1String("Relationship"))
                rels[r.attributes().value(QLatin1String("Id")).toString()] = r.attributes().value(QLatin1String("Target")).toString();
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
                if (!sheetName.isEmpty() && w.attributes().value(QLatin1String("name")).compare(sheetName, Qt::CaseInsensitive) == 0)
                    target = t;
            }
        }
        if (target.isEmpty())
            target = first;
    }
    if (target.isEmpty()) {
        *error = QCoreApplication::translate("Spreadsheet", "The file is not an Excel spreadsheet (.xlsx).");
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
            } else if (s.isStartElement() && s.name() == QLatin1String("rPh")) {
                s.skipCurrentElement();
            } else if (s.isEndElement() && s.name() == QLatin1String("si")) {
                shared.push_back(current);
                inSi = false;
            }
        }
    }
    Table table;
    QXmlStreamReader x(zip.fileData(target));
    int row = -1, col = 0, autoRow = 0;
    QString type, value;
    bool inCell = false;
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
            }
            if (row >= 0 && col >= 0 && col < 128) {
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
        *error = QCoreApplication::translate("Spreadsheet", "Could not open the file.");
        return std::nullopt;
    }
    const QByteArray data = f.readAll();
    const auto enc = QStringConverter::encodingForData(data);
    QString text = QStringDecoder(enc.value_or(QStringConverter::Utf8)).decode(data);
    if (text.contains(QChar::ReplacementCharacter))
        text = QString::fromLatin1(data);
    const QStringList lines = text.split(QRegularExpression(QStringLiteral("\r\n|\n|\r")));
    const QChar sep = lines.value(0).count(QLatin1Char(';')) >= lines.value(0).count(QLatin1Char(',')) ? QLatin1Char(';') : QLatin1Char(',');
    Table table;
    for (const QString& line : lines) {
        std::vector<QString> row;
        QString c;
        bool quoted = false;
        for (int i = 0; i < line.size(); ++i) {
            const QChar ch = line[i];
            if (ch == QLatin1Char('"')) {
                if (quoted && i + 1 < line.size() && line[i + 1] == QLatin1Char('"')) {
                    c += ch;
                    ++i;
                } else {
                    quoted = !quoted;
                }
            } else if (ch == sep && !quoted) {
                row.push_back(c);
                c.clear();
            } else {
                c += ch;
            }
        }
        row.push_back(c);
        table.push_back(row);
    }
    return table;
}

} // namespace

std::optional<double> number(const QString& text)
{
    QString t = text.trimmed();
    t.remove(QLatin1Char(' '));
    if (t.isEmpty())
        return std::nullopt;
    if (t.contains(QLatin1Char(',')) && !t.contains(QLatin1Char('.')))
        t.replace(QLatin1Char(','), QLatin1Char('.'));
    bool ok = false;
    const double v = t.toDouble(&ok);
    return ok ? std::optional<double>(v) : std::nullopt;
}

std::optional<Table> read(const QString& path, const QString& sheetName, QString* error)
{
    if (QFileInfo(path).suffix().compare(QLatin1String("csv"), Qt::CaseInsensitive) == 0)
        return readCsv(path, error);
    return readXlsx(path, sheetName, error);
}

bool writeXlsx(const QString& path, const QString& sheetName, const std::vector<Column>& columns,
               const std::vector<std::vector<QVariant>>& rows, const QString& helpSheetName, QString* error)
{
    QString s1 = QStringLiteral(
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
        "<worksheet xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\" "
        "xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\">"
        "<sheetViews><sheetView workbookViewId=\"0\" tabSelected=\"1\"><pane ySplit=\"1\" topLeftCell=\"A2\" "
        "activePane=\"bottomLeft\" state=\"frozen\"/></sheetView></sheetViews><cols>");
    for (int c = 0; c < int(columns.size()); ++c)
        s1 += QStringLiteral("<col min=\"%1\" max=\"%1\" width=\"%2\" customWidth=\"1\"/>").arg(c + 1).arg(columns[size_t(c)].width);
    s1 += QStringLiteral("</cols><sheetData><row r=\"1\">");
    for (int c = 0; c < int(columns.size()); ++c)
        s1 += cell(c, 1, columns[size_t(c)].header, 1);
    s1 += QStringLiteral("</row>");
    int r = 2;
    for (const auto& row : rows) {
        s1 += QStringLiteral("<row r=\"%1\">").arg(r);
        for (int c = 0; c < int(row.size()); ++c)
            s1 += cell(c, r, row[size_t(c)]);
        s1 += QStringLiteral("</row>");
        ++r;
    }
    s1 += QStringLiteral("</sheetData>");
    QString validations;
    int nv = 0;
    for (int c = 0; c < int(columns.size()); ++c) {
        const Column& col = columns[size_t(c)];
        if (col.choices.isEmpty())
            continue;
        ++nv;
        validations += QStringLiteral("<dataValidation type=\"list\" allowBlank=\"1\" showInputMessage=\"1\" showErrorMessage=\"1\" "
                                      "promptTitle=\"%1\" prompt=\"%2\" sqref=\"%3\"><formula1>%4</formula1></dataValidation>")
                           .arg(esc(col.header.left(32)), esc(col.help.left(250)), QStringLiteral("%1%2:%1%3").arg(colName(c)).arg(2).arg(2000),
                                esc(QStringLiteral("\"%1\"").arg(col.choices.join(QLatin1Char(',')))));
    }
    if (nv)
        s1 += QStringLiteral("<dataValidations count=\"%1\">%2</dataValidations>").arg(nv).arg(validations);
    s1 += QStringLiteral("<pageMargins left=\"0.7\" right=\"0.7\" top=\"0.75\" bottom=\"0.75\" header=\"0.3\" footer=\"0.3\"/></worksheet>");

    // Folha de instruções: uma linha por coluna.
    QString s2 = QStringLiteral(
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
        "<worksheet xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\">"
        "<cols><col min=\"1\" max=\"1\" width=\"34\" customWidth=\"1\"/><col min=\"2\" max=\"2\" width=\"110\" customWidth=\"1\"/></cols><sheetData>");
    s2 += QStringLiteral("<row r=\"1\">") + cell(0, 1, QCoreApplication::translate("Spreadsheet", "Column"), 1) + cell(1, 1, QCoreApplication::translate("Spreadsheet", "What to type"), 1) + QStringLiteral("</row>");
    for (int c = 0; c < int(columns.size()); ++c) {
        const Column& col = columns[size_t(c)];
        QString help = col.help;
        if (!col.choices.isEmpty())
            help += QStringLiteral(" [%1]").arg(col.choices.join(QStringLiteral(" / ")));
        s2 += QStringLiteral("<row r=\"%1\">").arg(c + 2) + cell(0, c + 2, col.header) + cell(1, c + 2, help) + QStringLiteral("</row>");
    }
    s2 += QStringLiteral("</sheetData><pageMargins left=\"0.7\" right=\"0.7\" top=\"0.75\" bottom=\"0.75\" header=\"0.3\" footer=\"0.3\"/></worksheet>");

    const QString styles = QStringLiteral(
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
        "<styleSheet xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\">"
        "<fonts count=\"2\"><font><sz val=\"11\"/><name val=\"Calibri\"/><family val=\"2\"/></font>"
        "<font><b/><sz val=\"11\"/><color rgb=\"FFFFFFFF\"/><name val=\"Calibri\"/><family val=\"2\"/></font></fonts>"
        "<fills count=\"3\"><fill><patternFill patternType=\"none\"/></fill><fill><patternFill patternType=\"gray125\"/></fill>"
        "<fill><patternFill patternType=\"solid\"><fgColor rgb=\"FF2F3B4F\"/><bgColor indexed=\"64\"/></patternFill></fill></fills>"
        "<borders count=\"1\"><border><left/><right/><top/><bottom/><diagonal/></border></borders>"
        "<cellStyleXfs count=\"1\"><xf numFmtId=\"0\" fontId=\"0\" fillId=\"0\" borderId=\"0\"/></cellStyleXfs>"
        "<cellXfs count=\"2\"><xf numFmtId=\"0\" fontId=\"0\" fillId=\"0\" borderId=\"0\" xfId=\"0\"/>"
        "<xf numFmtId=\"0\" fontId=\"1\" fillId=\"2\" borderId=\"0\" xfId=\"0\" applyFont=\"1\" applyFill=\"1\" applyAlignment=\"1\">"
        "<alignment wrapText=\"1\" vertical=\"center\"/></xf></cellXfs>"
        "<cellStyles count=\"1\"><cellStyle name=\"Normal\" xfId=\"0\" builtinId=\"0\"/></cellStyles></styleSheet>");
    const QString workbook = QStringLiteral(
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
        "<workbook xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\" "
        "xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\">"
        "<bookViews><workbookView activeTab=\"0\"/></bookViews>"
        "<sheets><sheet name=\"%1\" sheetId=\"1\" r:id=\"rId1\"/><sheet name=\"%2\" sheetId=\"2\" r:id=\"rId2\"/></sheets></workbook>")
                                 .arg(esc(sheetName.left(31)), esc(helpSheetName.left(31)));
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
        *error = QCoreApplication::translate("Spreadsheet", "Could not save the file (is it open in Excel?).");
        return false;
    }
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
        *error = QCoreApplication::translate("Spreadsheet", "Could not save the file.");
        return false;
    }
    return true;
}

} // namespace sheet
