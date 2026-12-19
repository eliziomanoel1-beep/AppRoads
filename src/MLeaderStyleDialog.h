#pragma once

#include "MLeader.h"

#include <QDialog>

class Document;
class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QSpinBox;

QPixmap mleaderStylePreview(const MLeaderStyle& style, const Document* doc, const QSize& size);

// Novo / Modificar estilo de multileader: abas Formato da chamada, Estrutura da
// chamada e Conteúdo, com a imagem de exemplo.
class MLeaderStyleEditDialog : public QDialog
{
    Q_OBJECT

public:
    MLeaderStyleEditDialog(const MLeaderStyle& style, const Document* doc, QWidget* parent = nullptr);
    MLeaderStyle style() const;

private:
    void updatePreview();
    const Document* m_doc;
    MLeaderStyle m_style;
    QComboBox* m_type = nullptr;
    QComboBox* m_color = nullptr;
    QComboBox* m_arrow = nullptr;
    QDoubleSpinBox* m_arrowSize = nullptr;
    QCheckBox* m_limitPoints = nullptr;
    QSpinBox* m_maxPoints = nullptr;
    QDoubleSpinBox* m_first = nullptr;
    QDoubleSpinBox* m_second = nullptr;
    QCheckBox* m_landing = nullptr;
    QDoubleSpinBox* m_dogleg = nullptr;
    QDoubleSpinBox* m_scale = nullptr;
    QComboBox* m_content = nullptr;
    QComboBox* m_textStyle = nullptr;
    QComboBox* m_textColor = nullptr;
    QDoubleSpinBox* m_textHeight = nullptr;
    QCheckBox* m_frame = nullptr;
    QCheckBox* m_leftJustify = nullptr;
    QComboBox* m_attachLeft = nullptr;
    QComboBox* m_attachRight = nullptr;
    QDoubleSpinBox* m_gap = nullptr;
    QComboBox* m_block = nullptr;
    QDoubleSpinBox* m_blockScale = nullptr;
    QLabel* m_preview = nullptr;
};

// MLEADERSTYLE: abre o gerenciador; Fechar grava num passo de desfazer.
void runMLeaderStyleManager(Document* doc, QWidget* parent);
