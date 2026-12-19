#pragma once

#include "Entity.h"

#include <QStringList>

#include <optional>

// Estilo de multileader (MLEADERSTYLE). Os valores padrão são os do estilo
// Standard do modelo métrico do CAD.
struct MLeaderStyle
{
    QString name = QStringLiteral("Standard");
    // Formato da chamada
    int leaderType = 1;                   // 0 = nenhuma, 1 = reta, 2 = spline
    Color leaderColor = Color::byBlock();
    QString arrow;                        // como DIMBLK: vazio = fechada cheia
    double arrowSize = 4.0;
    // Estrutura da chamada
    int maxPoints = 2;                    // pontos da chamada (com a ponta da seta); 0 = sem limite
    double firstAngle = 0.0;              // restrição do 1º segmento (radianos; 0 = livre)
    double secondAngle = 0.0;             // restrição do 2º segmento
    bool landing = true;                  // patamar (dogleg) automático
    double doglegLength = 8.0;
    double scale = 1.0;                   // escala geral
    // Conteúdo
    int contentType = 2;                  // 0 = nenhum, 1 = bloco, 2 = texto
    QString textStyle = QStringLiteral("Standard");
    double textHeight = 4.0;
    Color textColor = Color::byBlock();
    bool textFrame = false;
    int attachLeft = 1;                   // posição do texto em relação ao patamar (0..8, como o CAD)
    int attachRight = 1;
    double landingGap = 2.0;
    bool alwaysLeftJustify = false;
    QString blockName;                    // conteúdo bloco
    double blockScale = 1.0;
    Color blockColor = Color::byBlock();

    bool operator==(const MLeaderStyle&) const = default;
    static MLeaderStyle merged(const MLeaderStyle& own, const MLeaderStyle& before, const MLeaderStyle& after);
    static QStringList attachmentLabels(); // 0..8
};

// Multileader: uma ou mais linhas de chamada com seta que chegam a um patamar
// e um conteúdo (texto, bloco ou nada). parts() é o que se desenha.
class MLeaderEntity : public Entity
{
public:
    EntityType type() const override { return EntityType::MLeader; }
    QString typeName() const override;
    std::shared_ptr<Entity> clone() const override { return std::make_shared<MLeaderEntity>(*this); }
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

    std::vector<EntityPtr> exploded() const;
    // Lado do conteúdo pela posição: +1 = conteúdo à direita do patamar.
    void updateDirection();
    // Início do patamar (onde as linhas de chamada chegam).
    WorldPoint landingStart() const;
    // Canto superior esquerdo do texto e o tamanho (no sistema do texto).
    WorldPoint textTopLeft() const;
    double textWidth() const;
    double textBlockHeight() const;
    double effectiveScale() const { return style.scale > 0 ? style.scale : 1.0; }
    // Move o conteúdo (e o patamar) para que o ponto de ligação fique em p.
    void moveContent(const WorldPoint& p);
    // Índice da linha de chamada mais perto de p (ou -1).
    int leaderNear(const WorldPoint& p) const;

    // Cada linha de chamada: da ponta da seta ao último vértice antes do patamar.
    std::vector<std::vector<WorldPoint>> leaders;
    WorldPoint contentPoint;  // ponto de ligação do conteúdo (fim do patamar)
    int direction = 1;        // +1 conteúdo à direita, -1 à esquerda (no sistema do texto)
    double angle = 0.0;       // giro do conteúdo (radianos)
    QString text;             // linhas separadas por \n
    MLeaderStyle style;
    QString fontFamily = QStringLiteral("Arial");
    BlockDefPtr block;        // conteúdo bloco

public:
    void regen() const override
    {
        m_parts.reset();
        m_key.reset();
    }

private:
    struct Key
    {
        std::vector<std::vector<WorldPoint>> leaders;
        WorldPoint contentPoint;
        int direction;
        double angle;
        QString text;
        MLeaderStyle style;
        QString fontFamily;
        const void* block;
        bool operator==(const Key&) const = default;
    };
    Key key() const;
    void build() const;
    mutable std::shared_ptr<const std::vector<EntityPtr>> m_parts;
    mutable std::optional<Key> m_key;
};
