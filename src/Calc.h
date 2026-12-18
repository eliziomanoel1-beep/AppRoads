#pragma once

#include <QCoreApplication>
#include <QString>

#include <map>
#include <optional>

// Calculadora do CAD (CAL e QUICKCALC), como a do AutoCAD:
//   números, + - * / ^ e parênteses; funções com ângulos em graus
//   (sin, cos, tan, asin, acos, atan, ln, log, exp, exp10, sqr, sqrt, abs,
//   round, trunc, r2d, d2r, pi); pontos entre colchetes [E,N] ou polares
//   [dist<ângulo]; funções de pontos dist, ang, az (azimute), mid, pld, plt,
//   rot, x, y; variáveis (nome = expressão) e ANS (último resultado).
struct CalcValue
{
    bool point = false;
    double x = 0.0, y = 0.0, z = 0.0; // número: só x

    static CalcValue number(double v) { return {false, v, 0.0, 0.0}; }
    static CalcValue pt(double x, double y, double z = 0.0) { return {true, x, y, z}; }
};

class Calc
{
    Q_DECLARE_TR_FUNCTIONS(Calc)

public:
    Calc();

    // Avalia; em caso de erro devolve vazio e preenche error.
    std::optional<CalcValue> evaluate(const QString& expression, QString* error = nullptr);

    // Texto para mostrar (12.5 ou [10,20]).
    static QString format(const CalcValue& v, int decimals = 8);
    // Texto para entregar a um comando (12.5 ou 10,20).
    static QString formatInput(const CalcValue& v, int decimals = 8);

    std::map<QString, CalcValue>& variables() { return m_vars; }
    void load();  // variáveis guardadas (QSettings)
    void save() const;

    static Calc& shared(); // a mesma calculadora para CAL e QUICKCALC

private:
    std::map<QString, CalcValue> m_vars; // nome em maiúsculas
};
