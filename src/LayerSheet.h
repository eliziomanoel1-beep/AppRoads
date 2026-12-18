#pragma once

#include "Properties.h"

#include <QCoreApplication>
#include <QString>
#include <QStringList>

#include <optional>
#include <vector>

// Planilha de layers (Excel .xlsx, também lê .csv): a pessoa baixa o modelo,
// preenche nome, cor ACI, tipo de linha, espessura, plotar, ligado, congelado,
// travado e descrição (com listas suspensas) e importa de volta.
class LayerSheet
{
    Q_DECLARE_TR_FUNCTIONS(LayerSheet)

public:
    static bool write(const QString& path, const std::vector<Layer>& layers, const QStringList& linetypeNames,
                      QString* error);
    // Lê os layers; avisos (linha com valor estranho) vão para warnings.
    static std::optional<std::vector<Layer>> read(const QString& path, const QStringList& linetypeNames,
                                                  QStringList* warnings, QString* error);

    // Interpretação de células (também usada nos testes).
    static std::optional<Color> parseColor(const QString& text);
    static std::optional<int> parseLineweight(const QString& text);
    static std::optional<bool> parseYesNo(const QString& text);
};
