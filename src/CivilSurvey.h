#pragma once

// Topografia de campo (SURVEYTOOLS): poligonal (fechada ou enquadrada) e irradiações, como na
// caderneta de campo. Fica no desenho como "Survey - <nome>.xml" (<InfoModelSurvey>) e gera os
// pontos COGO num grupo "Points - <nome>" (estações e pontos irradiados).
//
// Ângulos horizontais: horários, a partir da ré (estação anterior; na primeira, a ré é a
// direção dada pelo azimute de partida). Distâncias: horizontais, ou inclinadas quando há ângulo
// zenital (aí entram também as alturas do instrumento e do alvo).

#include "Entity.h"

#include <QByteArray>
#include <QString>
#include <QStringList>

#include <map>
#include <vector>

namespace survey {

// Graus: "123°45'30\"", "123 45 30", "123d45m30s" ou decimal ("123.7583").
bool parseAngle(const QString& text, double& degrees);
QString dms(double degrees, int secDecimals = 1);

struct Observation
{
    QString name;     // estação (poligonal) ou número do ponto (irradiação)
    QString station;  // irradiação: estação ocupada
    QString backsight; // irradiação: estação de ré (vazio = a anterior da poligonal, ou a próxima na primeira)
    QString angle;    // ângulo horizontal (texto como digitado)
    double distance = 0;
    QString zenith;   // vazio = distância horizontal e sem cota
    double hi = 0, ht = 0;
    QString desc;
};

struct Survey
{
    QString name;
    bool closedLoop = true;
    double startE = 0, startN = 0, startZ = 0;
    QString startAzimuth;       // azimute da primeira vante (estação 1 -> estação 2)
    bool hasEnd = false;        // poligonal enquadrada: ponto final conhecido
    double endE = 0, endN = 0, endZ = 0;
    bool adjust = true;         // distribui os erros (ângulos por igual, coordenadas por Bowditch)
    std::vector<Observation> stations, shots;
};

struct Point
{
    QString name, desc;
    double e = 0, n = 0, z = 0;
    bool hasZ = false;
    bool station = false;
};

struct Result
{
    bool ok = false;
    QString error;
    std::vector<Point> points; // estações (na ordem) e depois irradiações
    std::vector<double> azimuths; // azimute de cada lado da poligonal (graus, ajustado)
    double angularError = 0;      // graus (com sinal: medido - esperado)
    double errE = 0, errN = 0, errZ = 0;
    double linearError = 0, perimeter = 0;
    bool controlled = false;      // havia como medir o erro (fechada ou com ponto final)
    QStringList report;           // relatório de fechamento
};

Result compute(const Survey& s);

QString surveyFile(const QString& name);
QByteArray surveyXml(const Survey& s);
bool surveyOf(const QByteArray& xml, Survey& s);
bool isSurvey(const QByteArray& xml);

std::vector<EntityPtr> entities(const QString& file, const QByteArray& xml, const std::map<QString, QByteArray>* civil);

} // namespace survey
