#include "Calc.h"

#include <QCoreApplication>
#include <QSettings>
#include <QStringList>

#include <cmath>
#include <stdexcept>
#include <vector>

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kDeg = kPi / 180.0;

struct CalcError : std::runtime_error
{
    using std::runtime_error::runtime_error;
};

[[noreturn]] void fail(const QString& message)
{
    throw CalcError(message.toStdString());
}

class Parser
{
    Q_DECLARE_TR_FUNCTIONS(Calc)

public:
    Parser(const QString& text, std::map<QString, CalcValue>& vars)
        : m_s(text)
        , m_vars(vars)
    {
    }

    CalcValue run()
    {
        // Atribuição: NOME = expressão
        skip();
        const int save = m_i;
        const QString name = ident();
        skip();
        if (!name.isEmpty() && peek() == QLatin1Char('=')) {
            ++m_i;
            const CalcValue v = sum();
            end();
            m_vars[name.toUpper()] = v;
            return v;
        }
        m_i = save;
        const CalcValue v = sum();
        end();
        return v;
    }

private:
    void end()
    {
        skip();
        if (m_i < m_s.size())
            fail(tr("Unexpected \"%1\".").arg(m_s.mid(m_i, 8)));
    }

    void skip()
    {
        while (m_i < m_s.size() && m_s[m_i].isSpace())
            ++m_i;
    }

    QChar peek()
    {
        skip();
        return m_i < m_s.size() ? m_s[m_i] : QChar();
    }

    bool eat(QChar c)
    {
        if (peek() == c) {
            ++m_i;
            return true;
        }
        return false;
    }

    QString ident()
    {
        skip();
        const int start = m_i;
        while (m_i < m_s.size() && (m_s[m_i].isLetter() || m_s[m_i] == QLatin1Char('_')
                                    || (m_i > start && m_s[m_i].isDigit())))
            ++m_i;
        return m_s.mid(start, m_i - start);
    }

    static double num(const CalcValue& v, const char* where)
    {
        if (v.point)
            fail(tr("%1 needs a number, not a point.").arg(QString::fromLatin1(where)));
        return v.x;
    }

    static CalcValue needPoint(const CalcValue& v, const char* where)
    {
        if (!v.point)
            fail(tr("%1 needs a point [E,N].").arg(QString::fromLatin1(where)));
        return v;
    }

    CalcValue sum()
    {
        CalcValue a = term();
        for (;;) {
            if (eat(QLatin1Char('+'))) {
                const CalcValue b = term();
                if (a.point != b.point)
                    fail(tr("Cannot add a number and a point."));
                a.x += b.x, a.y += b.y, a.z += b.z;
            } else if (eat(QLatin1Char('-'))) {
                const CalcValue b = term();
                if (a.point != b.point)
                    fail(tr("Cannot subtract a number and a point."));
                a.x -= b.x, a.y -= b.y, a.z -= b.z;
            } else {
                return a;
            }
        }
    }

    CalcValue term()
    {
        CalcValue a = power();
        for (;;) {
            if (eat(QLatin1Char('*'))) {
                const CalcValue b = power();
                if (a.point && b.point) // produto escalar
                    a = CalcValue::number(a.x * b.x + a.y * b.y + a.z * b.z);
                else if (a.point)
                    a.x *= b.x, a.y *= b.x, a.z *= b.x;
                else if (b.point)
                    a = CalcValue::pt(b.x * a.x, b.y * a.x, b.z * a.x);
                else
                    a.x *= b.x;
            } else if (eat(QLatin1Char('/'))) {
                const double d = num(power(), "/");
                if (d == 0.0)
                    fail(tr("Division by zero."));
                a.x /= d, a.y /= d, a.z /= d;
            } else {
                return a;
            }
        }
    }

    CalcValue power()
    {
        CalcValue a = unary();
        if (eat(QLatin1Char('^'))) {
            const double e = num(power(), "^");
            const double r = std::pow(num(a, "^"), e);
            if (!std::isfinite(r))
                fail(tr("Result is not a number."));
            return CalcValue::number(r);
        }
        return a;
    }

    CalcValue unary()
    {
        if (eat(QLatin1Char('-'))) {
            CalcValue v = unary();
            v.x = -v.x, v.y = -v.y, v.z = -v.z;
            return v;
        }
        if (eat(QLatin1Char('+')))
            return unary();
        return primary();
    }

    CalcValue primary()
    {
        const QChar c = peek();
        if (c.isNull())
            fail(tr("The expression is incomplete."));
        if (c == QLatin1Char('(')) {
            ++m_i;
            const CalcValue v = sum();
            if (!eat(QLatin1Char(')')))
                fail(tr("Missing \")\"."));
            return v;
        }
        if (c == QLatin1Char('[')) {
            ++m_i;
            const double a = num(sum(), "[ ]");
            if (eat(QLatin1Char('<'))) { // polar: [distância<ângulo]
                const double ang = num(sum(), "[ ]") * kDeg;
                if (!eat(QLatin1Char(']')))
                    fail(tr("Missing \"]\"."));
                return CalcValue::pt(a * std::cos(ang), a * std::sin(ang));
            }
            double b = 0.0, z = 0.0;
            if (eat(QLatin1Char(',')))
                b = num(sum(), "[ ]");
            if (eat(QLatin1Char(',')))
                z = num(sum(), "[ ]");
            if (!eat(QLatin1Char(']')))
                fail(tr("Missing \"]\"."));
            return CalcValue::pt(a, b, z);
        }
        if (c.isDigit() || c == QLatin1Char('.'))
            return CalcValue::number(number());
        const QString name = ident();
        if (name.isEmpty())
            fail(tr("Unexpected \"%1\".").arg(QString(c)));
        const QString key = name.toUpper();
        if (peek() == QLatin1Char('(')) {
            ++m_i;
            std::vector<CalcValue> args;
            if (!eat(QLatin1Char(')'))) {
                do
                    args.push_back(sum());
                while (eat(QLatin1Char(',')) || eat(QLatin1Char(';')));
                if (!eat(QLatin1Char(')')))
                    fail(tr("Missing \")\"."));
            }
            return call(key, args);
        }
        if (key == QLatin1String("PI"))
            return CalcValue::number(kPi);
        if (key == QLatin1String("E") && !m_vars.count(key))
            return CalcValue::number(std::exp(1.0));
        const auto it = m_vars.find(key);
        if (it == m_vars.end())
            fail(tr("Unknown name \"%1\".").arg(name));
        return it->second;
    }

    double number()
    {
        const int start = m_i;
        while (m_i < m_s.size() && (m_s[m_i].isDigit() || m_s[m_i] == QLatin1Char('.')))
            ++m_i;
        if (m_i < m_s.size() && (m_s[m_i] == QLatin1Char('e') || m_s[m_i] == QLatin1Char('E'))) {
            int j = m_i + 1;
            if (j < m_s.size() && (m_s[j] == QLatin1Char('+') || m_s[j] == QLatin1Char('-')))
                ++j;
            if (j < m_s.size() && m_s[j].isDigit()) {
                m_i = j;
                while (m_i < m_s.size() && m_s[m_i].isDigit())
                    ++m_i;
            }
        }
        bool ok = false;
        const double v = m_s.mid(start, m_i - start).toDouble(&ok);
        if (!ok)
            fail(tr("Invalid number \"%1\".").arg(m_s.mid(start, m_i - start)));
        return v;
    }

    CalcValue call(const QString& f, const std::vector<CalcValue>& a)
    {
        auto want = [&](size_t n) {
            if (a.size() != n)
                fail(tr("%1 takes %2 value(s).").arg(f.toLower()).arg(n));
        };
        auto one = [&](double (*fn)(double)) {
            want(1);
            const double r = fn(num(a[0], "function"));
            if (!std::isfinite(r))
                fail(tr("Result is not a number."));
            return CalcValue::number(r);
        };
        if (f == QLatin1String("SIN"))
            return one([](double v) { return std::sin(v * kDeg); });
        if (f == QLatin1String("COS"))
            return one([](double v) { return std::cos(v * kDeg); });
        if (f == QLatin1String("TAN"))
            return one([](double v) { return std::tan(v * kDeg); });
        if (f == QLatin1String("ASIN"))
            return one([](double v) { return std::asin(v) / kDeg; });
        if (f == QLatin1String("ACOS"))
            return one([](double v) { return std::acos(v) / kDeg; });
        if (f == QLatin1String("ATAN"))
            return one([](double v) { return std::atan(v) / kDeg; });
        if (f == QLatin1String("LN"))
            return one([](double v) { return std::log(v); });
        if (f == QLatin1String("LOG"))
            return one([](double v) { return std::log10(v); });
        if (f == QLatin1String("EXP"))
            return one([](double v) { return std::exp(v); });
        if (f == QLatin1String("EXP10"))
            return one([](double v) { return std::pow(10.0, v); });
        if (f == QLatin1String("SQR"))
            return one([](double v) { return v * v; });
        if (f == QLatin1String("SQRT"))
            return one([](double v) { return std::sqrt(v); });
        if (f == QLatin1String("ABS"))
            return one([](double v) { return std::abs(v); });
        if (f == QLatin1String("ROUND"))
            return one([](double v) { return std::round(v); });
        if (f == QLatin1String("TRUNC"))
            return one([](double v) { return std::trunc(v); });
        if (f == QLatin1String("R2D"))
            return one([](double v) { return v / kDeg; });
        if (f == QLatin1String("D2R"))
            return one([](double v) { return v * kDeg; });
        if (f == QLatin1String("X") || f == QLatin1String("XOF")) {
            want(1);
            return CalcValue::number(needPoint(a[0], "x").x);
        }
        if (f == QLatin1String("Y") || f == QLatin1String("YOF")) {
            want(1);
            return CalcValue::number(needPoint(a[0], "y").y);
        }
        if (f == QLatin1String("DIST")) {
            want(2);
            const CalcValue p = needPoint(a[0], "dist"), q = needPoint(a[1], "dist");
            return CalcValue::number(std::hypot(q.x - p.x, q.y - p.y, q.z - p.z));
        }
        if (f == QLatin1String("ANG") || f == QLatin1String("AZ")) {
            CalcValue v;
            if (a.size() == 1)
                v = needPoint(a[0], "ang");
            else {
                want(2);
                const CalcValue p = needPoint(a[0], "ang"), q = needPoint(a[1], "ang");
                v = CalcValue::pt(q.x - p.x, q.y - p.y);
            }
            double deg = std::atan2(v.y, v.x) / kDeg; // a partir do Este, anti-horário
            if (f == QLatin1String("AZ"))
                deg = 90.0 - deg; // azimute: a partir do Norte, horário
            deg = std::fmod(deg, 360.0);
            if (deg < 0)
                deg += 360.0;
            return CalcValue::number(deg);
        }
        if (f == QLatin1String("MID")) {
            want(2);
            const CalcValue p = needPoint(a[0], "mid"), q = needPoint(a[1], "mid");
            return CalcValue::pt((p.x + q.x) / 2, (p.y + q.y) / 2, (p.z + q.z) / 2);
        }
        if (f == QLatin1String("PLD") || f == QLatin1String("PLT")) {
            want(3);
            const CalcValue p = needPoint(a[0], "pld"), q = needPoint(a[1], "pld");
            const double len = std::hypot(q.x - p.x, q.y - p.y, q.z - p.z);
            double t = num(a[2], "pld");
            if (f == QLatin1String("PLD")) {
                if (len == 0.0)
                    fail(tr("The two points are the same."));
                t /= len;
            }
            return CalcValue::pt(p.x + (q.x - p.x) * t, p.y + (q.y - p.y) * t, p.z + (q.z - p.z) * t);
        }
        if (f == QLatin1String("ROT")) {
            want(3);
            const CalcValue p = needPoint(a[0], "rot"), o = needPoint(a[1], "rot");
            const double r = num(a[2], "rot") * kDeg;
            const double dx = p.x - o.x, dy = p.y - o.y;
            return CalcValue::pt(o.x + dx * std::cos(r) - dy * std::sin(r), o.y + dx * std::sin(r) + dy * std::cos(r),
                                 p.z);
        }
        if (f == QLatin1String("MIN") || f == QLatin1String("MAX")) {
            if (a.empty())
                fail(tr("%1 takes %2 value(s).").arg(f.toLower()).arg(1));
            double r = num(a[0], "min");
            for (const CalcValue& v : a)
                r = f == QLatin1String("MIN") ? std::min(r, num(v, "min")) : std::max(r, num(v, "max"));
            return CalcValue::number(r);
        }
        fail(tr("Unknown function \"%1\".").arg(f.toLower()));
    }

    QString m_s;
    int m_i = 0;
    std::map<QString, CalcValue>& m_vars;
};

QString fmtNumber(double v, int decimals)
{
    if (std::abs(v) < 0.5 * std::pow(10.0, -decimals))
        v = 0.0;
    QString s = QString::number(v, 'f', decimals);
    if (s.contains(QLatin1Char('.'))) {
        while (s.endsWith(QLatin1Char('0')))
            s.chop(1);
        if (s.endsWith(QLatin1Char('.')))
            s.chop(1);
    }
    if (s == QLatin1String("-0"))
        s = QStringLiteral("0");
    return s;
}

} // namespace

Calc::Calc()
{
    m_vars[QStringLiteral("PHI")] = CalcValue::number((1.0 + std::sqrt(5.0)) / 2.0);
}

Calc& Calc::shared()
{
    static Calc calc = [] {
        Calc c;
        c.load();
        return c;
    }();
    return calc;
}

std::optional<CalcValue> Calc::evaluate(const QString& expression, QString* error)
{
    QString text = expression.trimmed();
    if (text.isEmpty()) {
        if (error)
            *error = tr("The expression is incomplete.");
        return std::nullopt;
    }
    try {
        Parser parser(text, m_vars);
        const CalcValue v = parser.run();
        m_vars[QStringLiteral("ANS")] = v;
        return v;
    } catch (const CalcError& e) {
        if (error)
            *error = QString::fromStdString(e.what());
        return std::nullopt;
    }
}

QString Calc::format(const CalcValue& v, int decimals)
{
    if (!v.point)
        return fmtNumber(v.x, decimals);
    QString s = QLatin1Char('[') + fmtNumber(v.x, decimals) + QLatin1Char(',') + fmtNumber(v.y, decimals);
    if (v.z != 0.0)
        s += QLatin1Char(',') + fmtNumber(v.z, decimals);
    return s + QLatin1Char(']');
}

QString Calc::formatInput(const CalcValue& v, int decimals)
{
    if (!v.point)
        return fmtNumber(v.x, decimals);
    return fmtNumber(v.x, decimals) + QLatin1Char(',') + fmtNumber(v.y, decimals);
}

void Calc::load()
{
    QSettings settings;
    settings.beginGroup(QStringLiteral("calcVariables"));
    for (const QString& key : settings.childKeys()) {
        const QStringList f = settings.value(key).toString().split(QLatin1Char(';'));
        if (f.size() == 4)
            m_vars[key.toUpper()] = {f[0] == QLatin1String("p"), f[1].toDouble(), f[2].toDouble(), f[3].toDouble()};
    }
}

void Calc::save() const
{
    QSettings settings;
    settings.remove(QStringLiteral("calcVariables"));
    settings.beginGroup(QStringLiteral("calcVariables"));
    for (const auto& [name, v] : m_vars) {
        if (name == QLatin1String("ANS"))
            continue;
        settings.setValue(name, QStringLiteral("%1;%2;%3;%4")
                                    .arg(v.point ? QStringLiteral("p") : QStringLiteral("n"))
                                    .arg(v.x, 0, 'g', 17)
                                    .arg(v.y, 0, 'g', 17)
                                    .arg(v.z, 0, 'g', 17));
    }
}
