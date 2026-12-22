#pragma once

#include "Entity.h"
#include "Properties.h"

#include <QByteArray>
#include <QString>

#include <functional>
#include <map>
#include <vector>

// Padrão de layers do InfoModel 3D. O nome é IM-DISCIPLINA-ELEMENTO-DETALHE (IM-ROAD-PROF-FG):
// prefixo curto do programa, a disciplina em 4 letras e o que está no layer.
// O desenho novo começa com todos eles; dali em diante são layers comuns, que o usuário apaga,
// renomeia e muda como quiser. Os objetos de civil usam estes nomes:
//   apagado    só volta se um objeto novo precisar dele (e só ele, não o padrão inteiro)
//   renomeado  os objetos seguem o nome novo (o item "InfoModel Layers.xml" do desenho guarda a troca)
namespace layerstd {

inline const QString kPrefix = QStringLiteral("IM-");
inline const QString kFile = QStringLiteral("InfoModel Layers.xml");
inline const QString kRoot = QStringLiteral("InfoModelLayers");

// Os layers do padrão, com cor, espessura e descrição (no idioma do programa).
const std::vector<Layer>& layers();
const Layer* find(const QString& name); // nullptr se não é do padrão

// Acrescenta os layers do padrão que faltam. Devolve quantos entraram.
int addAll(std::vector<Layer>& layers);
// Acrescenta só os layers que estes objetos usam (as partes também) e que faltam.
int addMissing(std::vector<Layer>& layers, const std::vector<EntityPtr>& entities, const std::map<QString, QByteArray>* civil = nullptr);

// Cada layer usado pelo objeto: o dele e os das partes e do modelo 3D dos objetos de civil.
void forEachLayer(const Entity& e, const std::function<void(const QString&)>& f);
// O objeto com os layers trocados (as partes também); nullptr se nada muda.
std::shared_ptr<Entity> renamed(const Entity& e, const std::map<QString, QString>& names);

// ---- Layers renomeados: nome do padrão -> nome no desenho.
std::map<QString, QString> names(const std::map<QString, QByteArray>* civil);
QString mapped(const QString& name, const std::map<QString, QString>& names);
void applyNames(std::vector<EntityPtr>& entities, const std::map<QString, QByteArray>* civil);
// O usuário renomeou (ou juntou) layers: os objetos de civil passam a usar os nomes novos.
void noteRenames(std::map<QString, QByteArray>& civil, const std::map<QString, QString>& renames);
// Desenho de antes do padrão (C-ROAD, C-TOPO...): continua com os layers que já tem.
void keepOldNames(const std::vector<Layer>& layers, std::map<QString, QByteArray>& civil);
// Há dados de civil além desta tabela de nomes?
bool hasCivil(const std::map<QString, QByteArray>& civil);

} // namespace layerstd
