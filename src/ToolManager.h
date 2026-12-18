#pragma once

#include "Entity.h"

#include <QObject>

#include <functional>

#include <optional>
#include <vector>

class Document;

// Comandos interativos de desenho e edição (LINHA, CIRCULO, MOVER...).
// Recebe pontos clicados ou digitados e cria/modifica objetos no documento.
// Nomes e atalhos seguem o AutoCAD (em português e em inglês).
class ToolManager : public QObject
{
    Q_OBJECT

public:
    explicit ToolManager(Document* doc, QObject* parent = nullptr);

    // Tenta iniciar um comando pelo nome. Retorna falso se não for um comando de ferramenta.
    bool start(const QString& name);

    bool isActive() const { return m_tool != Tool::None; }
    bool isSelecting() const { return m_selecting; }
    bool isPanMode() const { return m_tool == Tool::Pan; }
    bool wantsPoint() const { return isActive() && !m_selecting && m_tool != Tool::Pan && !expectsText(); }
    // O passo atual espera um texto livre (nome, valor de atributo...)?
    bool expectsText() const;
    // Espaço faz parte do que se digita (conteúdo de texto, valores)? Senão é Enter.
    bool spaceIsText() const;
    // Escala da tela (pixels por metro), para achar contornos com a precisão vista.
    void setViewScale(double pixelsPerMeter) { m_viewScale = pixelsPerMeter; }
    // Como achar o objeto sob um ponto (dado pela área de desenho; usado pelo MA).
    void setPicker(std::function<quint64(const WorldPoint&)> picker) { m_picker = std::move(picker); }
    // Abre a caixa de texto no desenho (TEXT/MTEXT); sem isto, o texto é pela linha de comando.
    void setTextEditor(std::function<void(const WorldPoint&)> editor) { m_textEditor = std::move(editor); }
    // Último ponto do comando (para ORTO e perpendicular).
    std::optional<WorldPoint> referencePoint() const;
    // Ponto de referência do ORTO (o retângulo não usa ORTO, como no AutoCAD).
    std::optional<WorldPoint> orthoReference() const;

    void pointPicked(const WorldPoint& p);
    // Texto digitado enquanto o comando está ativo. Retorna falso se for o nome de
    // outro comando (quem chamou deve cancelar este e rodar o outro).
    bool input(const QString& raw);
    static bool isCommandName(const QString& name);
    void enter(); // Enter vazio ou botão direito
    void cancel(); // Esc

    void setCursor(const WorldPoint& p);
    std::vector<EntityPtr> preview() const;

signals:
    void message(const QString& text);
    void previewChanged();

private:
    enum class Tool {
        None, Point, Line, Polyline, Circle, Arc, Text, Rectangle, Polygon,
        Move, Copy, Rotate, Erase, Mirror, Scale, Distance, Pan,
        Block, Insert, AttDef, Explode, MatchProp, Hatch
    };
    static Tool toolFromName(const QString& name);
    static bool needsSelection(Tool tool);

    void begin(Tool tool);
    void finish();
    void prompt();
    void eraseSelection();
    void commitPolyline(bool closed);
    void applyRotation(double angle);
    void applyScale(double factor);
    void applyMirror(bool eraseOriginals);
    void reportDistance(const WorldPoint& a, const WorldPoint& b);
    std::vector<EntityPtr> transformedSelection(double dx, double dy, double angle) const;
    std::vector<EntityPtr> scaledSelection(double factor) const;
    std::vector<EntityPtr> mirroredSelection(const WorldPoint& a, const WorldPoint& b) const;
    void replaceSelection(const std::vector<EntityPtr>& replacements, const QString& description);
    std::shared_ptr<PolylineEntity> rectangle(const WorldPoint& a, const WorldPoint& b) const;
    std::shared_ptr<PolylineEntity> polygon(const WorldPoint& center, double radius, double angle) const;
    bool textInput(const QString& text); // passos de texto livre
    void createBlock();
    void explodeSelection();
    std::shared_ptr<BlockReference> insertPreview(const WorldPoint& at, double rotation) const;
    void nextInsertStep();
    void commitInsert();
    void applyMatchProps();
    void addHatchLoopsFromSelection();
    void commitHatch();

    Document* m_doc;
    Tool m_tool = Tool::None;
    bool m_selecting = false;
    int m_step = 0;
    std::vector<WorldPoint> m_points;
    WorldPoint m_cursor;
    double m_textHeight = 2.5;
    double m_textAngle = 0.0;
    int m_polygonSides = 4;
    bool m_polygonInscribed = true;

    // BLOCK
    QString m_blockName;
    // INSERT
    BlockDefPtr m_insertBlock;
    double m_insertScaleX = 1.0;
    double m_insertScaleY = 1.0;
    double m_insertRotation = 0.0;
    std::vector<const AttributeDefinition*> m_insertAttributes;
    std::vector<AttributeValue> m_insertValues;
    // ATTDEF
    QString m_attTag;
    QString m_attPrompt;
    QString m_attDefault;
    // MATCHPROP
    EntityProps m_matchProps;
    bool m_applyingMatch = false;

    // HATCH (padrão, escala e ângulo ficam para o próximo uso, como no AutoCAD)
    QString m_hatchPattern = QStringLiteral("ANSI31");
    double m_hatchScale = 1.0;
    double m_hatchAngle = 0.0;
    std::vector<std::vector<WorldPoint>> m_hatchLoops;
    double m_viewScale = 1.0;

    std::function<quint64(const WorldPoint&)> m_picker;
    std::function<void(const WorldPoint&)> m_textEditor;
    bool m_textByCommandLine = false;
};
