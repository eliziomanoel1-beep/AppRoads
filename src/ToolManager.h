#pragma once

#include "Entity.h"

#include <QObject>

#include <optional>
#include <vector>

class Document;

// Comandos interativos de desenho e edição (LINHA, CIRCULO, MOVER...).
// Recebe pontos clicados ou digitados e cria/modifica objetos no documento.
class ToolManager : public QObject
{
    Q_OBJECT

public:
    explicit ToolManager(Document* doc, QObject* parent = nullptr);

    // Tenta iniciar um comando pelo nome. Retorna falso se não for um comando de ferramenta.
    bool start(const QString& name);

    bool isActive() const { return m_tool != Tool::None; }
    bool isSelecting() const { return m_selecting; }
    bool wantsPoint() const { return isActive() && !m_selecting; }
    // Último ponto do comando (para ORTO e perpendicular).
    std::optional<WorldPoint> referencePoint() const;

    void pointPicked(const WorldPoint& p);
    // Texto digitado enquanto o comando está ativo. Retorna falso se for o nome de
    // outro comando (quem chamou deve cancelar este e rodar o outro).
    bool input(const QString& raw);
    static bool isCommandName(const QString& name);
    void enter();                   // Enter vazio ou botão direito
    void cancel();                  // Esc

    void setCursor(const WorldPoint& p);
    std::vector<EntityPtr> preview() const;

signals:
    void message(const QString& text);
    void previewChanged();

private:
    enum class Tool { None, Point, Line, Polyline, Circle, Arc, Text, Move, Copy, Rotate, Erase };

    void begin(Tool tool);
    void finish();
    void prompt();
    void eraseSelection();
    void commitPolyline(bool closed);
    void applyRotation(double angle);
    std::vector<EntityPtr> transformedSelection(double dx, double dy, double angle) const;

    Document* m_doc;
    Tool m_tool = Tool::None;
    bool m_selecting = false;
    int m_step = 0;
    std::vector<WorldPoint> m_points;
    WorldPoint m_cursor;
    double m_textHeight = 2.5;
    double m_textAngle = 0.0;
};
