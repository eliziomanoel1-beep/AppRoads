#pragma once

#include "Entity.h"

#include <QCoreApplication>

#include <QStringList>

#include <optional>

// Estilo de uma célula da tabela (dados, cabeçalho ou título).
struct TableCellStyle
{
    QString textStyle = QStringLiteral("Standard");
    double textHeight = 4.5;
    int alignment = 2;                    // 1..9: superior esq., sup. centro, sup. dir., meio esq. ... inferior dir.
    Color textColor = Color::byBlock();
    bool fill = false;
    Color fillColor = Color::fromIndex(9);
    Color borderColor = Color::byBlock();
    int borderLineweight = kLineweightByBlock;
    bool borders = true;
    bool operator==(const TableCellStyle&) const = default;
};

// Estilo de tabela (TABLESTYLE). Os valores padrão são os do Standard métrico do CAD.
struct TableStyle
{
    QString name = QStringLiteral("Standard");
    bool flowUp = false;          // linhas crescem para cima (título embaixo)
    double hMargin = 1.5;         // margem horizontal da célula
    double vMargin = 1.5;         // margem vertical
    bool suppressTitle = false;
    bool suppressHeader = false;
    TableCellStyle data;
    TableCellStyle header{QStringLiteral("Standard"), 4.5, 5};
    TableCellStyle title{QStringLiteral("Standard"), 6.0, 5};
    bool operator==(const TableStyle&) const = default;
    static QStringList alignmentLabels(); // 1..9 (índice 0 = 1)
    // Valores que a tabela mudou à mão ficam; os outros seguem o estilo novo.
    static TableStyle merged(const TableStyle& own, const TableStyle& before, const TableStyle& after);
};

struct TableCell
{
    QString text;            // linhas separadas por \n
    int alignment = 0;       // 0 = do estilo
    double textHeight = 0.0; // 0 = do estilo
    int spanCols = 1;        // célula mesclada: quantas colunas e linhas ela cobre
    int spanRows = 1;
    bool covered = false;    // coberta por uma célula mesclada
    bool operator==(const TableCell&) const = default;
};

// Tabela: linhas e colunas com texto nas células, bordas e preenchimento do
// estilo. position é o canto de cima à esquerda (o ponto de inserção do CAD).
class TableEntity : public Entity
{
public:
    TableEntity() = default;
    TableEntity(int rows, int cols, double colWidth, double rowHeight);
    EntityType type() const override { return EntityType::Table; }
    QString typeName() const override;
    std::shared_ptr<Entity> clone() const override { return std::make_shared<TableEntity>(*this); }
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

    int rows() const { return int(rowHeights.size()); }
    int cols() const { return int(colWidths.size()); }
    TableCell& cell(int r, int c) { return cells[size_t(r * cols() + c)]; }
    const TableCell& cell(int r, int c) const { return cells[size_t(r * cols() + c)]; }
    // Tipo da linha: 0 = dados, 1 = cabeçalho, 2 = título.
    int rowKind(int r) const;
    const TableCellStyle& cellStyle(int r) const;
    // Altura da linha como fica (cresce para caber o texto).
    double rowHeight(int r) const;
    double width() const;
    double height() const;
    // Célula sob o ponto (a célula mesclada principal). false se fora.
    bool cellAt(const WorldPoint& p, int& row, int& col) const;
    // Canto de cima à esquerda da célula (com a mescla) e o tamanho.
    WorldPoint cellCorner(int r, int c) const;
    double cellWidth(int r, int c) const;
    double cellHeight(int r, int c) const;
    // Ponto da primeira linha de base do texto da célula (para a caixa de texto) e o alinhamento.
    WorldPoint cellTextOrigin(int r, int c, double textWidth) const;
    int cellAlignment(int r, int c) const;
    double cellTextHeight(int r, int c) const;
    // Linhas e colunas: inserir (antes de index) e apagar.
    void insertRow(int index, double height = 0.0);
    void insertColumn(int index, double width = 0.0);
    void removeRow(int index);
    void removeColumn(int index);
    // Mesclar / desfazer a mescla.
    void merge(int r0, int c0, int r1, int c1);
    void unmerge(int r, int c);
    // Todas as células com o texto separado por tabulação (copiar para planilha).
    QString toTabText() const;

    WorldPoint position;
    double angle = 0.0;
    std::vector<double> rowHeights;
    std::vector<double> colWidths;
    std::vector<TableCell> cells;
    TableStyle style;
    QString fontFamily = QStringLiteral("Arial");

public:
    void regen() const override
    {
        m_parts.reset();
        m_key.reset();
    }

private:
    struct Key
    {
        WorldPoint position;
        double angle;
        std::vector<double> rowHeights, colWidths;
        std::vector<TableCell> cells;
        TableStyle style;
        QString fontFamily;
        bool operator==(const Key&) const = default;
    };
    void build() const;
    WorldPoint local(double x, double y) const; // x para a direita, y para baixo a partir de position
    mutable std::shared_ptr<const std::vector<EntityPtr>> m_parts;
    mutable std::optional<Key> m_key;
};
