#pragma once

#include <QString>
#include <QStringList>

#include <vector>

// Lista dos comandos para a linha de comando inteligente (sugestões enquanto digita):
// nome, atalhos, descrição curta e ícone.
struct CommandInfo
{
    QString name;
    QStringList aliases;
    QString description;
    QString icon;
};

const std::vector<CommandInfo>& commandCatalog();
