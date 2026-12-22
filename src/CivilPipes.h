#pragma once

// Rede de tubulação (pipe network) criada e editada no programa.
//   "Pipe Network - <nome>.xml"  LandXML PipeNetworks (estruturas, tubos, cotas de fundo) com as
//                                regras de projeto em Feature code="InfoModelNetwork"
// Tubos vão do início (montante) para o fim (jusante). As regras calculam as cotas: recobrimento
// mínimo, declividade mínima e degrau na estrutura (o tubo que sai fica abaixo do que chega e com a
// geratriz superior não acima da dele). A tampa acompanha a superfície quando a rede tem uma.

#include "Entity.h"

#include <QByteArray>
#include <QString>
#include <QStringList>

#include <map>
#include <vector>

namespace landxml {
struct Tin;
}

namespace pipes {

struct Structure
{
    QString name;
    WorldPoint c;
    double rim = 0;  // cota da tampa
    double sump = 0; // cota do fundo
    double dia = 1.2;
};

struct Pipe
{
    QString name, start, end; // estruturas de montante e de jusante
    double dia = 0.4;          // diâmetro interno (m)
    double inv0 = 0, inv1 = 0; // cotas da geratriz inferior no início e no fim
    QString material = QStringLiteral("Concrete");
};

struct Rules
{
    double minCover = 1.0;  // recobrimento mínimo sobre a geratriz superior (m)
    double minSlope = 0.5;  // %
    double maxSlope = 10.0; // %
    double drop = 0.03;     // degrau mínimo na estrutura (m)
    double sumpDepth = 0.0; // fundo abaixo do tubo mais baixo (m)
    double maxDepth = 6.0;  // profundidade máxima da estrutura (só verificação)
};

struct Network
{
    QString name, surface; // surface: arquivo da superfície das tampas ("" = cotas digitadas)
    double pipeDia = 0.4, structDia = 1.2;
    QString material = QStringLiteral("Concrete");
    Rules rules;
    bool autoDesign = true; // cotas pelas regras (falso: cotas do usuário)
    std::vector<Structure> structs;
    std::vector<Pipe> pipes;
    const Structure* structure(const QString& n) const;
    Structure* structure(const QString& n);
    QString nextStructureName() const;
    QString nextPipeName() const;
};

QString networkFile(const QString& name);
QByteArray networkXml(const Network& n);
bool networkOf(const QByteArray& xml, Network& n); // também lê redes importadas
bool isNetwork(const QByteArray& xml);
QStringList materials();

// Tampas pela superfície (se tiver) e, com autoDesign, cotas pelas regras. Devolve quantas tampas
// vieram da superfície.
int design(Network& n, const landxml::Tin* ground);
// Verificações: recobrimento, declividade, profundidade, tubo subindo. Uma linha por problema.
QStringList check(const Network& n);

} // namespace pipes
