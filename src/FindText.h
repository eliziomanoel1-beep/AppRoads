#pragma once

#include "Entity.h"

#include <QString>

#include <set>
#include <vector>

class Document;

// Procurar e trocar textos (comando FIND): sem janela, para a janela e os testes.
namespace findtext {

// Uma ocorrência: objeto, qual texto dele (sub) e onde começa.
struct Match
{
    quint64 id = 0;
    int sub = 0;
    int start = 0;
    int length = 0;
    QString context;
};
struct Options
{
    bool matchCase = false;
    bool wholeWords = false;
    bool wildcards = false;
    bool matchDiacritics = false;
    bool ignoreHidden = true;
    bool attributes = true;
    bool dimensions = true;
    bool texts = true;
    bool tables = true;
    int where = 1; // 0 espaço atual, 1 desenho todo, 2 objetos selecionados
};
std::vector<Match> findAll(const Document& doc, const QString& what, const Options& o,
                                  const std::set<quint64>& selection);
// Troca todas as ocorrências; devolve quantas trocou (uma etapa de desfazer).
int replaceAll(Document& doc, const QString& what, const QString& with, const Options& o,
                      const std::set<quint64>& selection, int* objects = nullptr);
// Troca o texto número sub do objeto (como o findAll numera).
void setText(Entity& e, int sub, const QString& text);

} // namespace findtext
