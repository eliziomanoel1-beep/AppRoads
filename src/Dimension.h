#pragma once

#include "Entity.h"

#include <QStringList>

#include <optional>

// Estilo de cota (DIMSTYLE). Os nomes entre parênteses são as variáveis do CAD.
struct DimStyle
{
    QString name = QStringLiteral("ISO-25");
    QString textStyle = QStringLiteral("Standard");
    // Linhas
    Color dimLineColor = Color::byBlock(); // DIMCLRD
    Color extLineColor = Color::byBlock(); // DIMCLRE
    double extBeyond = 1.25;               // DIMEXE: quanto passa da linha de cota
    double extOffset = 0.625;              // DIMEXO: afastamento da origem
    double baselineSpacing = 3.75;         // DIMDLI: espaço entre cotas da linha de base
    bool suppressExt1 = false;             // DIMSE1
    bool suppressExt2 = false;             // DIMSE2
    // Símbolos e setas
    QString arrow;                         // DIMBLK: vazio = fechada cheia, _CLOSEDBLANK, _OPEN, _OPEN30, _OBLIQUE, _ARCHTICK, _DOT, _DOTSMALL, _NONE
    double arrowSize = 2.5;                // DIMASZ
    double centerMark = 2.5;               // DIMCEN (0 = sem marca de centro)
    // Texto
    double textHeight = 2.5;               // DIMTXT
    Color textColor = Color::byBlock();    // DIMCLRT
    int textVertical = 1;                  // DIMTAD: 0 = centralizado, 1 = acima da linha
    double textGap = 0.625;                // DIMGAP
    bool textHorizontal = false;           // DIMTIH/DIMTOH: sempre horizontal (senão alinhado com a linha)
    // Ajuste
    double overallScale = 1.0;             // DIMSCALE
    // Unidades
    int decimals = 2;                      // DIMDEC
    QChar decimalSeparator = QLatin1Char(','); // DIMDSEP
    double roundOff = 0.0;                 // DIMRND
    double linearFactor = 1.0;             // DIMLFAC
    bool suppressLeadingZeros = false;     // DIMZIN 4
    bool suppressTrailingZeros = true;     // DIMZIN 8
    QString prefix;                        // DIMPOST (antes de <>)
    QString suffix;                        // DIMPOST (depois de <>)
    int angularFormat = 0;                 // DIMAUNIT: 0 = graus decimais, 1 = graus/minutos/segundos
    int angularDecimals = 0;               // DIMADEC

    bool operator==(const DimStyle&) const = default;

    // Mudou o estilo da tabela (de "before" para "after"): cada valor da cota que era
    // o do estilo passa a ser o novo; o que só a cota tinha diferente fica.
    static DimStyle merged(const DimStyle& dim, const DimStyle& before, const DimStyle& after);
    QString formatLinear(double value) const;
    QString formatAngle(double radians) const;
    // Estilos do desenho novo (como o modelo métrico do CAD): Standard e ISO-25.
    static std::vector<DimStyle> defaults();
    static QStringList arrowNames();   // nomes de bloco (DIMBLK) na ordem da lista
    static QStringList arrowLabels();  // nomes para mostrar
};

// Seta de cota/chamada (nomes do DIMBLK) com a ponta em tip; u aponta da ponta
// para o corpo. As partes ficam no layer 0, cor c, tipo de linha PorBloco.
void annotationArrow(std::vector<EntityPtr>& out, const QString& kind, const WorldPoint& tip, const WorldPoint& u,
                     double size, const Color& c);

// Cota: linear (horizontal, vertical ou girada), alinhada, angular, raio,
// diâmetro e ordenada. A forma (linhas, setas e texto) sai dos pontos de
// definição e do estilo; parts() é o que se desenha (como um bloco).
class DimensionEntity : public Entity
{
public:
    enum class Kind { Linear, Aligned, Angular, Angular3Point, Radius, Diameter, Ordinate };

    explicit DimensionEntity(Kind k) : kind(k) {}
    EntityType type() const override { return EntityType::Dimension; }
    QString typeName() const override;
    std::shared_ptr<Entity> clone() const override { return std::make_shared<DimensionEntity>(*this); }
    void segments(std::vector<Segment>& out, double pixelsPerMeter) const override;
    void hitSegments(std::vector<Segment>& out, double pixelsPerMeter) const override;
    void snapPoints(std::vector<SnapPoint>& out) const override;
    void texts(std::vector<TextPlacement>& out) const override;
    void grips(std::vector<WorldPoint>& out) const override;
    bool moveGrip(int index, const WorldPoint& to) override;
    void move(double dx, double dy) override;
    void rotate(const WorldPoint& center, double angle) override;
    void mirror(const WorldPoint& a, const WorldPoint& b) override;
    void scale(const WorldPoint& center, double factor) override;
    const std::vector<EntityPtr>* parts() const override;

    // Valor medido: metros (já com DIMLFAC) ou radianos (angular).
    double measurement() const;
    // Texto mostrado (com o texto digitado no lugar de <>).
    QString displayText() const;
    // Centro do texto como está desenhado.
    WorldPoint textCenter() const;
    // Põe o centro do texto em c (ao ler o DXF: raio e diâmetro guardam o centro do texto).
    void setTextCenter(const WorldPoint& c);
    // Para EXPLODE: as partes com o layer e as cores da cota.
    std::vector<EntityPtr> exploded() const;
    bool isAngular() const { return kind == Kind::Angular || kind == Kind::Angular3Point; }
    // Angular: vértice, ângulo inicial e varredura (anti-horária). false se as linhas forem paralelas.
    bool angularGeometry(WorldPoint& vertex, double& start, double& sweep) const;
    // Linear/alinhada: os pontos da linha de cota (no pé das linhas de chamada).
    void dimLineEnds(WorldPoint& a, WorldPoint& b) const;

    Kind kind;
    // Pontos de definição:
    //   linear/alinhada: p1, p2 = origens das linhas de chamada; linePoint = posição da linha de cota
    //   angular (linhas): p1-p2 = primeira linha, p3-p4 = segunda; linePoint = ponto do arco
    //   angular (3 pontos): p3 = vértice, p1 e p2 = pontas; linePoint = ponto do arco
    //   raio/diâmetro: p1 = centro, p2 = ponto na curva
    //   ordenada: p1 = ponto medido, p2 = fim da chamada
    WorldPoint p1, p2, p3, p4, linePoint;
    WorldPoint textPos;      // centro do texto (quando movido)
    bool textMoved = false;  // raio/diâmetro: textPos sempre vale (onde se clicou)
    double rotation = 0.0;   // linear: ângulo da linha de cota (0 = horizontal, 90° = vertical)
    bool xOrdinate = false;  // ordenada: mede X (E) em vez de Y (N)
    QString text;            // vazio = medida; "<>" dentro é trocado pela medida
    bool hasTextAngle = false; // opção Ângulo: texto girado
    double textAngle = 0.0;
    DimStyle style;
    QString fontFamily = QStringLiteral("Arial");

private:
    struct Key
    {
        Kind kind;
        WorldPoint p1, p2, p3, p4, linePoint, textPos;
        bool textMoved, xOrdinate;
        double rotation;
        QString text;
        bool hasTextAngle;
        double textAngle;
        DimStyle style;
        QString fontFamily;
        bool operator==(const Key&) const = default;
    };
    Key key() const;
    void build() const;
    mutable std::shared_ptr<const std::vector<EntityPtr>> m_parts;
    mutable std::optional<Key> m_key;
    mutable WorldPoint m_textCenter;
};
