#pragma once

#include "Entity.h"

#include <QObject>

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
    bool wantsPoint() const { return isActive() && !m_selecting && m_tool != Tool::Pan; }
    // Último ponto do comando (para ORTO e perpendicular).
    std::optional<WorldPoint> referencePoint() const;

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
        Move, Copy, Rotate, Erase, Mirror, Scale, Distance, Pan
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
};
