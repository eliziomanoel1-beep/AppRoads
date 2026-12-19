#pragma once

#include <QColor>
#include <QString>
#include <QStringList>

#include <vector>

// Propriedades dos objetos, como no AutoCAD: layer, cor, tipo de linha,
// escala do tipo de linha e espessura. Cor e tipo de linha podem ser
// "ByLayer" (seguem o layer) ou "ByBlock" (seguem o bloco onde estão).

// Cor no padrão do AutoCAD (ACI = índices 1 a 255) ou cor verdadeira (RGB).
struct Color
{
    enum class Kind { ByLayer, ByBlock, Index, True };

    Kind kind = Kind::ByLayer;
    int index = 7;           // Index: 1..255 (7 = branco/preto)
    QRgb rgb = 0xffffffffu;  // True

    static Color byLayer() { return {}; }
    static Color byBlock() { Color c; c.kind = Kind::ByBlock; return c; }
    static Color fromIndex(int i) { Color c; c.kind = Kind::Index; c.index = i; return c; }
    static Color fromRgb(const QColor& q) { Color c; c.kind = Kind::True; c.rgb = q.rgb(); return c; }

    bool isByLayer() const { return kind == Kind::ByLayer; }
    bool isByBlock() const { return kind == Kind::ByBlock; }

    // Cor real na tela (ByLayer/ByBlock sem contexto viram branco).
    QColor toQColor() const;
    // Nome para mostrar: "ByLayer", "Red", "Color 30", "RGB 10,20,30"...
    QString displayName() const;
    // Lê o que o usuário digitou: BYLAYER, BYBLOCK, 1..255, RED, "R,G,B"...
    static bool parse(const QString& text, Color& out);

    bool operator==(const Color& o) const
    {
        if (kind != o.kind)
            return false;
        if (kind == Kind::Index)
            return index == o.index;
        if (kind == Kind::True)
            return rgb == o.rgb;
        return true;
    }
    bool operator!=(const Color& o) const { return !(*this == o); }
};

// Cor RGB de um índice ACI (1..255).
QColor aciColor(int index);

// Tipos de linha (como o arquivo acad.lin). O padrão é uma lista de
// comprimentos em unidades do desenho: positivo = traço, negativo = espaço,
// zero = ponto.
struct LinetypeDef
{
    QString name;
    QString description;
    std::vector<double> pattern; // vazio = contínua
};

const std::vector<LinetypeDef>& linetypes();
const LinetypeDef* findLinetype(const QString& name);

constexpr const char* kByLayer = "ByLayer";
constexpr const char* kByBlock = "ByBlock";
constexpr const char* kContinuous = "Continuous";

// Espessura de linha em centésimos de milímetro; valores especiais:
constexpr int kLineweightByLayer = -1;
constexpr int kLineweightByBlock = -2;
constexpr int kLineweightDefault = -3;
const std::vector<int>& standardLineweights();
QString lineweightName(int lw);

// Transparência (como no AutoCAD: 0 a 90%); valores especiais:
constexpr int kTransparencyByLayer = -1;
constexpr int kTransparencyByBlock = -2;
QString transparencyName(int t);
// Lê BYLAYER, BYBLOCK ou 0..90; false se não entendeu.
bool parseTransparency(const QString& text, int& out);
// Código 440 do DXF (0x02000000 | opacidade 0..255) e de volta.
int transparencyToDxf(int t);
int transparencyFromDxf(int v);

// Propriedades comuns de todo objeto.
struct EntityProps
{
    QString layer = QStringLiteral("0");
    Color color;                                // ByLayer
    QString linetype = QStringLiteral("ByLayer");
    double linetypeScale = 1.0;
    int lineweight = kLineweightByLayer;
    int transparency = kTransparencyByLayer; // 0..90 (%), ou ByLayer/ByBlock

    bool operator==(const EntityProps& o) const
    {
        return layer == o.layer && color == o.color && linetype == o.linetype
               && linetypeScale == o.linetypeScale && lineweight == o.lineweight && transparency == o.transparency;
    }
};

struct Layer
{
    QString name;
    Color color = Color::fromIndex(7);
    QString linetype = QStringLiteral("Continuous");
    int lineweight = kLineweightDefault;
    bool on = true;
    bool frozen = false;
    bool locked = false;
    bool plot = true;
    QString description;
    int transparency = 0; // 0..90 (%)

    bool visible() const { return on && !frozen; }
    bool operator==(const Layer& o) const
    {
        return name == o.name && color == o.color && linetype == o.linetype && lineweight == o.lineweight
               && on == o.on && frozen == o.frozen && locked == o.locked && plot == o.plot
               && description == o.description && transparency == o.transparency;
    }
};

// Estilo de texto (STYLE): fonte, altura fixa (0 = pergunta), largura e inclinação.
struct TextStyle
{
    QString name = QStringLiteral("Standard");
    QString font = QStringLiteral("Arial");
    bool bold = false;
    bool italic = false;
    double height = 0.0;
    double widthFactor = 1.0;
    double oblique = 0.0; // radianos
    bool operator==(const TextStyle& o) const
    {
        return name == o.name && font == o.font && bold == o.bold && italic == o.italic && height == o.height
               && widthFactor == o.widthFactor && oblique == o.oblique;
    }
};

// Estado de layer (LAYERSTATE): a configuração dos layers guardada com um nome,
// para voltar a ela depois. restore diz quais propriedades voltam.
// Filtro de propriedades do gerenciador de layers: nome (com * e ?, vários
// separados por vírgula), estados (-1 = qualquer), cor e tipo de linha.
struct LayerFilter
{
    QString name;
    QString namePattern = QStringLiteral("*");
    int on = -1, frozen = -1, locked = -1, plot = -1;
    QString color;    // vazio = qualquer; número ACI ou R,G,B
    QString linetype; // vazio = qualquer (aceita * e ?)

    bool matches(const Layer& layer) const;
    bool operator==(const LayerFilter& o) const
    {
        return name == o.name && namePattern == o.namePattern && on == o.on && frozen == o.frozen && locked == o.locked
               && plot == o.plot && color == o.color && linetype == o.linetype;
    }
};

struct LayerState
{
    enum Restore {
        On = 1, Frozen = 2, Locked = 4, Plot = 8, ColorBit = 16, LinetypeBit = 32, LineweightBit = 64,
        All = 127
    };
    QString name;
    QString description;
    QString current;
    std::vector<Layer> layers;
    int restore = All;
    bool turnOffMissing = false; // desliga os layers que não estão no estado

    bool operator==(const LayerState& o) const
    {
        return name == o.name && description == o.description && current == o.current && layers == o.layers
               && restore == o.restore && turnOffMissing == o.turnOffMissing;
    }
};

// Nome válido para layer ou bloco (sem < > / \ " : ; ? * | , = `).
bool isValidName(const QString& name);
