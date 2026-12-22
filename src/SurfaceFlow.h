#pragma once

#include "SurfaceDrainage.h"

#include <map>
#include <optional>
#include <set>
#include <vector>

// A inteligência da drenagem superficial: capacidade de cada canal, vazão que chega nele e
// a rede formada pelos dispositivos que se tocam (sarjeta -> entrada -> descida -> dissipador).
// Critérios do Manual de Drenagem de Rodovias do DNIT (IPR-724):
//   canais      Manning e continuidade (eq. 3.02), n da tabela 34 e velocidade máxima da tabela 31
//   sarjetas    contribuição pelo método racional e comprimento crítico (eq. 3.01 e 3.03)
//   descidas    Q = 2,07 L^0,9 H^1,6 (item 3.6.3, método I)
namespace surfdrain {

struct Section // seção cheia ou parcial (m)
{
    double area = 0, perimeter = 0, top = 0, depth = 0;
};
struct Channel
{
    bool valid = false;
    bool chute = false;        // descida d'água: fórmula empírica no lugar de Manning
    double full = 0;           // altura até a borda mais baixa (m)
    double width = 0;          // descida: largura média (m)
    double n = 0.015;
    double maxVelocity = 4.5;  // m/s
    double freeboard = 0;      // valetas: folga (m) já descontada na capacidade
};
Channel channelOf(const Device& dev);
Section sectionAt(const Device& dev, double depth);
double capacity(const Device& dev, double slope);              // m³/s (slope em m/m)
double normalDepth(const Device& dev, double slope, double q); // m; < 0 se não cabe
double velocity(const Device& dev, double slope, double q);    // m/s; 0 numa descida

// Onde um dispositivo recebe ou entrega água.
struct Port
{
    WorldPoint p;
    double z = 0;
    bool out = false;
    bool invert = false; // z é o fundo; senão, a cota de referência da peça
    double direction = 0; // para onde a água segue (rad)
    bool left = false;    // canal: a seção fica à esquerda de quem segue a água
};
std::vector<Port> ports(const Drain& d, const landxml::Tin* tin);

struct Flow
{
    double own = 0, in = 0, out = 0;     // m³/s
    double minCapacity = 0;              // no trecho mais plano
    double maxVelocity = 0;              // no trecho mais íngreme, com a vazão que passa nele
    double depth = 0;                    // maior lâmina (m)
    double criticalLength = 0;           // m (0: sem contribuição por metro)
    bool overflow = false, erosion = false;
    std::vector<QString> upstream, downstream; // nomes
    QString suggestion;                  // menor dispositivo da família (ou do grupo) que atende
};
// Tudo sobre o dispositivo "d" dentro do desenho.
Flow flowOf(const QString& file, const Drain& d, const std::map<QString, QByteArray>* civil);

// Os dispositivos ligados (direta ou indiretamente) aos destes itens, eles inclusive.
std::set<QString> connected(const std::set<QString>& files, const std::map<QString, QByteArray>& civil);
// Um dispositivo mudou de lugar: o que estava encostado nele vai junto. Devolve os itens novos.
std::map<QString, Drain> follow(const QString& file, const Drain& before, const Drain& after, const std::map<QString, QByteArray>& civil);

// A saída (ou, para um canal, qualquer ponta) mais perto de p, até "tolerance" metros.
struct Near
{
    Port port;
    QString name;
};
std::optional<Near> nearestPort(const WorldPoint& p, double tolerance, const std::map<QString, QByteArray>& civil, bool outOnly);
// Encaixa uma peça de ponto na saída de outra: posição, cota e direção.
void attach(Drain& d, const Port& port);

} // namespace surfdrain
