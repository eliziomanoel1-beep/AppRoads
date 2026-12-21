#pragma once

// Planilha simples (Excel .xlsx, também lê .csv) para tabelas de entrada: uma folha de dados com
// cabeçalho, listas suspensas por coluna e uma folha de instruções. Usada pela tabela de estudo
// dos bueiros (drenagem).
#include <QString>
#include <QStringList>
#include <QVariant>

#include <optional>
#include <vector>

namespace sheet {

using Table = std::vector<std::vector<QString>>;

struct Column
{
    QString header;
    double width = 14;          // largura em caracteres
    QStringList choices;        // lista suspensa (vazio = livre)
    QString help;               // texto da folha de instruções
};

// Grava a planilha: rows com QString ou número (double/int).
bool writeXlsx(const QString& path, const QString& sheetName, const std::vector<Column>& columns,
               const std::vector<std::vector<QVariant>>& rows, const QString& helpSheetName, QString* error);
// Lê a primeira folha (ou a chamada sheetName) de um .xlsx, ou um .csv (vírgula ou ponto e vírgula).
std::optional<Table> read(const QString& path, const QString& sheetName, QString* error);
// Número de uma célula: aceita vírgula decimal ("1,25") e espaços.
std::optional<double> number(const QString& text);

} // namespace sheet
