#include "TextEditor.h"
#include "Theme.h"

#include "DrawingView.h"
#include "Entity.h"

#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFontDatabase>
#include <QFontMetricsF>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace {

// As fontes mais usadas (Word/Windows) aparecem primeiro na lista.
const char* const kCommonFonts[] = {
    "Arial", "Calibri", "Times New Roman", "Verdana", "Tahoma", "Segoe UI", "Cambria", "Georgia",
    "Century Gothic", "Courier New", "Arial Narrow", "Garamond", "Trebuchet MS", "Consolas", "Book Antiqua",
};

} // namespace

TextEditor::TextEditor(DrawingView* view)
    : QFrame(view)
    , m_view(view)
{
    setObjectName(QStringLiteral("TextEditor"));
    setFrameShape(QFrame::NoFrame);
    Theme::setStyleSheet(this, QStringLiteral(
        "#TextEditor { background: transparent; }"
        "#TextEditorBar { background: #1a2438; border: 1px solid #33415e; border-radius: 3px; }"
        "QPlainTextEdit { background: rgba(20, 26, 32, 170); color: #f0f0f0; border: 1px dashed #2bc46a; }"));

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(4);

    auto* bar = new QWidget(this);
    bar->setObjectName(QStringLiteral("TextEditorBar"));
    auto* barLayout = new QHBoxLayout(bar);
    barLayout->setContentsMargins(6, 4, 6, 4);
    barLayout->setSpacing(6);

    m_fontCombo = new QComboBox(bar);
    const QStringList installed = QFontDatabase::families();
    for (const char* name : kCommonFonts)
        if (installed.contains(QLatin1String(name)))
            m_fontCombo->addItem(QString::fromLatin1(name));
    m_fontCombo->insertSeparator(m_fontCombo->count());
    for (const QString& f : installed)
        if (m_fontCombo->findText(f) < 0 && !f.startsWith(QLatin1Char('@')))
            m_fontCombo->addItem(f);
    m_fontCombo->setMaxVisibleItems(20);
    m_fontCombo->setMinimumWidth(170);
    m_fontCombo->setToolTip(tr("Font"));

    m_height = new QDoubleSpinBox(bar);
    m_height->setDecimals(3);
    m_height->setRange(0.001, 100000.0);
    m_height->setToolTip(tr("Text height (m)"));
    m_height->setMinimumWidth(90);

    m_bold = new QToolButton(bar);
    m_bold->setText(QStringLiteral("B"));
    m_bold->setCheckable(true);
    m_bold->setToolTip(tr("Bold"));
    QFont bf = m_bold->font();
    bf.setBold(true);
    m_bold->setFont(bf);
    m_italic = new QToolButton(bar);
    m_italic->setText(QStringLiteral("I"));
    m_italic->setCheckable(true);
    m_italic->setToolTip(tr("Italic"));
    QFont itf = m_italic->font();
    itf.setItalic(true);
    m_italic->setFont(itf);

    auto* ok = new QPushButton(tr("OK"), bar);
    ok->setToolTip(tr("Finish (Ctrl+Enter or click outside)"));
    auto* cancelButton = new QPushButton(tr("Cancel"), bar);

    barLayout->addWidget(m_fontCombo);
    barLayout->addWidget(new QLabel(tr("Height:"), bar));
    barLayout->addWidget(m_height);
    barLayout->addWidget(m_bold);
    barLayout->addWidget(m_italic);
    barLayout->addWidget(ok);
    barLayout->addWidget(cancelButton);
    layout->addWidget(bar, 0, Qt::AlignLeft);

    m_edit = new QPlainTextEdit(this);
    m_edit->setLineWrapMode(QPlainTextEdit::NoWrap);
    m_edit->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_edit->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_edit->installEventFilter(this);
    layout->addWidget(m_edit, 0, Qt::AlignLeft);

    connect(m_fontCombo, &QComboBox::currentTextChanged, this, [this] { applyFont(); });
    connect(m_height, &QDoubleSpinBox::valueChanged, this, [this] { applyFont(); });
    connect(m_bold, &QToolButton::toggled, this, [this] { applyFont(); });
    connect(m_italic, &QToolButton::toggled, this, [this] { applyFont(); });
    connect(m_edit, &QPlainTextEdit::textChanged, this, [this] { reposition(); });
    connect(ok, &QPushButton::clicked, this, &TextEditor::commit);
    connect(cancelButton, &QPushButton::clicked, this, &TextEditor::cancel);
    hide();
}

void TextEditor::open(const WorldPoint& position, double angle, const Result& initial)
{
    m_position = position;
    m_angle = angle;
    const QSignalBlocker b1(m_fontCombo), b2(m_height), b3(m_bold), b4(m_italic);
    const int index = m_fontCombo->findText(initial.family.isEmpty() ? QStringLiteral("Arial") : initial.family);
    m_fontCombo->setCurrentIndex(std::max(index, 0));
    m_height->setValue(initial.height > 0.0 ? initial.height : 2.5);
    m_bold->setChecked(initial.bold);
    m_italic->setChecked(initial.italic);
    m_edit->setPlainText(initial.text);
    applyFont();
    show();
    raise();
    m_edit->setFocus();
    m_edit->moveCursor(QTextCursor::End);
}

void TextEditor::applyFont()
{
    reposition();
}

void TextEditor::reposition()
{
    if (!m_view)
        return;
    // Tamanho real na tela (com um mínimo para dar para ler ao digitar).
    const QString family = m_fontCombo->currentText();
    const double capPx = m_height->value() * m_view->pixelsPerMeter();
    const double pixelSize = std::clamp(capPx * TextEntity::kFontPixelSize / TextEntity::capHeight(family, m_bold->isChecked(),
                                                                                                   m_italic->isChecked()),
                                        12.0, 160.0);
    QFont f(family);
    f.setPixelSize(int(std::lround(pixelSize)));
    f.setBold(m_bold->isChecked());
    f.setItalic(m_italic->isChecked());
    if (m_edit->font() != f)
        m_edit->setFont(f);

    const QFontMetricsF fm(f);
    double w = 0.0;
    const QStringList lines = m_edit->toPlainText().split(QLatin1Char('\n'));
    for (const QString& line : lines)
        w = std::max(w, fm.horizontalAdvance(line));
    const int frame = 2 * int(m_edit->frameWidth()) + 12;
    m_edit->setFixedSize(int(std::max(w + fm.averageCharWidth() * 2.0, 160.0)) + frame,
                         int(fm.lineSpacing() * std::max<qsizetype>(lines.size(), 1)) + frame);
    adjustSize();

    // O canto da caixa fica na linha de base da primeira linha, no ponto clicado.
    const QPointF anchor = m_view->worldToScreen(m_position);
    const int barHeight = height() - m_edit->height();
    QPoint topLeft(int(anchor.x()) - 6 - int(m_edit->frameWidth()),
                   int(anchor.y() - fm.ascent()) - 6 - int(m_edit->frameWidth()) - barHeight);
    topLeft.setX(std::clamp(topLeft.x(), 0, std::max(0, m_view->width() - width())));
    topLeft.setY(std::clamp(topLeft.y(), 0, std::max(0, m_view->height() - height())));
    move(topLeft);
}

void TextEditor::commit()
{
    if (!isVisible())
        return;
    Result r;
    r.text = m_edit->toPlainText();
    while (r.text.endsWith(QLatin1Char('\n')))
        r.text.chop(1);
    r.family = m_fontCombo->currentText();
    r.bold = m_bold->isChecked();
    r.italic = m_italic->isChecked();
    r.height = m_height->value();
    r.navigate = m_navigate;
    m_navigate = 0;
    hide();
    emit finished(r);
}

void TextEditor::cancel()
{
    if (!isVisible())
        return;
    hide();
    emit canceled();
}

bool TextEditor::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == m_edit && event->type() == QEvent::KeyPress) {
        auto* key = static_cast<QKeyEvent*>(event);
        if (key->key() == Qt::Key_Escape) {
            cancel();
            return true;
        }
        if (m_tabNavigation && (key->key() == Qt::Key_Tab || key->key() == Qt::Key_Backtab)) {
            m_navigate = key->key() == Qt::Key_Backtab || (key->modifiers() & Qt::ShiftModifier) ? -1 : 1;
            commit();
            return true;
        }
        if ((key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter)
            && (key->modifiers() & Qt::ControlModifier)) {
            commit();
            return true;
        }
    }
    return QFrame::eventFilter(watched, event);
}
