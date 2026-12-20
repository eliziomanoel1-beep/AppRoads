#include "CommandLine.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QMimeData>
#include <QUrl>
#include <QFileInfo>

namespace {
const char* clipboardMime() { return "application/x-approads-dxf"; }
}

#include <QFontDatabase>
#include <QMouseEvent>
#include <QSettings>
#include <QStyleOption>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QScrollBar>
#include <QVBoxLayout>
#include <QListWidget>
#include <QGraphicsOpacityEffect>
#include <QInputDialog>
#include <QCheckBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QSpinBox>
#include <QMenu>
#include <QToolButton>
#include <QRegularExpression>

#include "CommandCatalog.h"
#include "Icons.h"

CommandLine::CommandLine(QWidget* parent)
    : QWidget(parent)
{
    // Aparência de linha de comando flutuante (estilo em main.cpp).
    setObjectName(QStringLiteral("CommandLine"));
    setAttribute(Qt::WA_StyledBackground);
    // Fonte moderna (a do programa), um pouco maior que a da interface.
    QFont mono = font();
    mono.setPointSizeF(10.0);

    m_history = new QPlainTextEdit(this);
    m_history->setReadOnly(true);
    m_history->setFocusPolicy(Qt::NoFocus);
    m_history->setMaximumBlockCount(500);
    m_history->setFont(mono);
    m_history->setMinimumHeight(QFontMetrics(mono).lineSpacing() + 8);
    m_history->setObjectName(QStringLiteral("CommandHistory"));
    m_history->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);

    m_prompt = new QLabel(tr("Command:"), this);
    QFont bold = mono;
    bold.setWeight(QFont::DemiBold);
    m_prompt->setFont(bold);
    m_prompt->setObjectName(QStringLiteral("CommandPrompt"));
    m_prompt->setTextFormat(Qt::RichText);
    m_prompt->setTextInteractionFlags(Qt::LinksAccessibleByMouse);
    // Clicar numa opção [Fechar/Desfazer] é o mesmo que digitá-la.
    connect(m_prompt, &QLabel::linkActivated, this, [this](const QString& keyword) {
        m_input->clear();
        emit commandEntered(keyword);
        m_input->setFocus();
    });

    m_input = new QLineEdit(this);
    m_input->setFont(mono);
    m_input->setPlaceholderText(tr("Type a command (HELP for the list)"));
    m_input->installEventFilter(this);
    m_input->setObjectName(QStringLiteral("CommandInput"));
    m_input->setMinimumHeight(26);
    connect(m_input, &QLineEdit::textEdited, this, [this] { updateSuggestions(); });

    // Chave (Customize), como no AutoCAD: ajustes da linha de comando e Options.
    auto* customize = new QToolButton(this);
    customize->setIcon(Icons::get(QStringLiteral("wrench")));
    customize->setToolTip(tr("Customize"));
    customize->setAutoRaise(true);
    customize->setFocusPolicy(Qt::NoFocus);
    customize->setIconSize(QSize(16, 16));
    connect(customize, &QToolButton::clicked, this, [this, customize] {
        showCustomizeMenu(customize->mapToGlobal(QPoint(0, 0)));
    });
    // Clique direito no histórico ou na entrada: copiar/colar e os mesmos ajustes.
    m_history->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_history, &QWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        showCustomizeMenu(m_history->mapToGlobal(pos), m_history->createStandardContextMenu());
    });
    m_input->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_input, &QWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        showCustomizeMenu(m_input->mapToGlobal(pos), m_input->createStandardContextMenu());
    });
    m_autoComplete = QSettings().value(QStringLiteral("commandLine/autoComplete"), true).toBool();
    m_midString = QSettings().value(QStringLiteral("commandLine/midString"), true).toBool();
    m_maxSuggest = QSettings().value(QStringLiteral("commandLine/maxSuggest"), 10).toInt();
    setTransparency(QSettings().value(QStringLiteral("commandLine/transparency"), 0).toInt());

    auto* inputRow = new QHBoxLayout;
    inputRow->setContentsMargins(0, 0, 0, 0);
    inputRow->addWidget(customize);
    inputRow->addWidget(m_prompt);
    inputRow->addWidget(m_input, 1);

    // Alça para arrastar (à esquerda, como no AutoCAD).
    m_grip = new QWidget(this);
    m_grip->setObjectName(QStringLiteral("CommandGrip"));
    m_grip->setFixedWidth(10);
    m_grip->setCursor(Qt::SizeAllCursor);
    m_grip->setToolTip(tr("Drag to move the command line. Drag the edges to resize. Double-click to reset."));
    m_grip->setAttribute(Qt::WA_StyledBackground);
    m_grip->installEventFilter(this);

    auto* column = new QVBoxLayout;
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(2);
    column->addWidget(m_history, 1);
    column->addLayout(inputRow);

    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(4, 6, 8, 6);
    layout->setSpacing(6);
    layout->addWidget(m_grip);
    layout->addLayout(column, 1);
    setMouseTracking(true);

    connect(m_input, &QLineEdit::returnPressed, this, [this] {
        if (handleEnter())
            return;
        hideSuggestions();
        const QString text = m_input->text();
        m_input->clear();
        emit commandEntered(text.trimmed());
    });
}

void CommandLine::inputSearchOptions()
{
    QDialog dlg(this);
    dlg.setWindowTitle(tr("Input Search Options"));
    auto* form = new QFormLayout(&dlg);
    auto* autoBox = new QCheckBox(tr("Enable AutoComplete"), &dlg);
    autoBox->setChecked(m_autoComplete);
    auto* midBox = new QCheckBox(tr("Search the typed text anywhere in the command name (mid-string)"), &dlg);
    midBox->setChecked(m_midString);
    auto* count = new QSpinBox(&dlg);
    count->setRange(1, 30);
    count->setValue(m_maxSuggest);
    form->addRow(autoBox);
    form->addRow(midBox);
    form->addRow(tr("Suggestions in the list:"), count);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    if (dlg.exec() != QDialog::Accepted)
        return;
    m_autoComplete = autoBox->isChecked();
    m_midString = midBox->isChecked();
    m_maxSuggest = count->value();
    QSettings s;
    s.setValue(QStringLiteral("commandLine/autoComplete"), m_autoComplete);
    s.setValue(QStringLiteral("commandLine/midString"), m_midString);
    s.setValue(QStringLiteral("commandLine/maxSuggest"), m_maxSuggest);
    hideSuggestions();
}

void CommandLine::setTransparency(int percent)
{
    percent = std::clamp(percent, 0, 90);
    if (percent == 0) {
        setGraphicsEffect(nullptr);
        return;
    }
    auto* effect = qobject_cast<QGraphicsOpacityEffect*>(graphicsEffect());
    if (!effect) {
        effect = new QGraphicsOpacityEffect(this);
        setGraphicsEffect(effect);
    }
    effect->setOpacity(1.0 - percent / 100.0);
}

void CommandLine::showCustomizeMenu(const QPoint& globalPos, QMenu* base)
{
    QMenu own(this);
    QMenu* menu = base ? base : &own;
    if (base)
        menu->addSeparator();
    QMenu* input = menu->addMenu(tr("Input Settings"));
    QAction* auto_ = input->addAction(tr("AutoComplete"));
    auto_->setCheckable(true);
    auto_->setChecked(m_autoComplete);
    connect(auto_, &QAction::toggled, this, [this](bool on) {
        m_autoComplete = on;
        QSettings().setValue(QStringLiteral("commandLine/autoComplete"), on);
        if (!on)
            hideSuggestions();
    });
    QAction* mid = input->addAction(tr("Mid-string Search"));
    mid->setCheckable(true);
    mid->setChecked(m_midString);
    connect(mid, &QAction::toggled, this, [this](bool on) {
        m_midString = on;
        QSettings().setValue(QStringLiteral("commandLine/midString"), on);
    });
    menu->addAction(tr("Lines of Prompt History..."), this, [this] {
        const int line = QFontMetrics(m_history->font()).lineSpacing();
        const int current = std::max(1, (m_history->height() - 8) / std::max(1, line));
        bool ok = false;
        const int lines = QInputDialog::getInt(this, tr("Lines of Prompt History"), tr("Lines shown above the command input:"),
                                               current, 1, 50, 1, &ok);
        if (!ok)
            return;
        const int h = height() - m_history->height() + lines * line + 8;
        resize(width(), h);
        savePlacement();
    });
    menu->addAction(tr("Input Search Options..."), this, [this] { inputSearchOptions(); });
    menu->addSeparator();
    menu->addAction(tr("Transparency..."), this, [this] {
        bool ok = false;
        const int v = QInputDialog::getInt(this, tr("Transparency"), tr("Command line transparency (0 to 90%):"),
                                           QSettings().value(QStringLiteral("commandLine/transparency"), 0).toInt(), 0, 90, 5, &ok);
        if (!ok)
            return;
        QSettings().setValue(QStringLiteral("commandLine/transparency"), v);
        setTransparency(v);
    });
    menu->addAction(Icons::get(QStringLiteral("options")), tr("Options..."), this, [this] { emit optionsRequested(); });
    menu->exec(globalPos);
    if (base)
        delete base;
}

void CommandLine::print(const QString& text)
{
    m_history->appendPlainText(text);
    m_history->verticalScrollBar()->setValue(m_history->verticalScrollBar()->maximum());
}

void CommandLine::setPrompt(const QString& text)
{
    m_prompt->setText(text);
}

void CommandLine::insertText(const QString& text)
{
    m_input->insert(text);
}

void CommandLine::focusInput()
{
    m_input->setFocus();
}

bool CommandLine::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == parentWidget() && event->type() == QEvent::Resize) {
        applyPlacement();
        return false;
    }
    if (watched == m_grip) {
        auto* me = static_cast<QMouseEvent*>(event);
        if (event->type() == QEvent::MouseButtonPress && me->button() == Qt::LeftButton) {
            m_dragEdges = 16;
            m_pressGlobal = me->globalPosition().toPoint();
            m_pressGeometry = geometry();
            return true;
        }
        if (event->type() == QEvent::MouseMove && m_dragEdges == 16) {
            mouseMoveEvent(me);
            return true;
        }
        if (event->type() == QEvent::MouseButtonRelease && m_dragEdges) {
            mouseReleaseEvent(me);
            return true;
        }
        if (event->type() == QEvent::MouseButtonDblClick) {
            resetPlacement();
            return true;
        }
    }
    if (watched == m_input && event->type() == QEvent::MouseButtonPress)
        emit clicked();
    if (watched == m_input && event->type() == QEvent::KeyPress) {
        auto* key = static_cast<QKeyEvent*>(event);
        if (m_suggest && m_suggest->isVisible()) {
            const int n = m_suggest->count();
            if (key->key() == Qt::Key_Down || key->key() == Qt::Key_Up) {
                int row = m_suggest->currentRow();
                row = key->key() == Qt::Key_Down ? (m_suggestNavigated ? row + 1 : 0) : row - 1;
                m_suggest->setCurrentRow((row + n) % n);
                m_suggestNavigated = true;
                return true;
            }
            if (key->key() == Qt::Key_Tab) {
                acceptSuggestion(m_suggestNavigated ? m_suggest->currentRow() : 0);
                return true;
            }
            if (key->key() == Qt::Key_Escape) {
                hideSuggestions();
                return true;
            }
        }
        if (key->key() == Qt::Key_Escape) {
            m_input->clear();
            emit escapePressed();
            return true;
        }
        if (key->key() == Qt::Key_Space && key->modifiers() == Qt::NoModifier
            && (!m_spaceAsEnter || m_spaceAsEnter())) {
            if (handleEnter())
                return true;
            hideSuggestions();
            const QString text = m_input->text();
            m_input->clear();
            emit commandEntered(text.trimmed());
            return true;
        }
        if (key->key() == Qt::Key_Delete && m_input->text().isEmpty()) {
            emit deletePressed();
            return true;
        }
        // Copiar/colar objetos (sem texto marcado na linha de comando), como no AutoCAD.
        const bool noTextSelected = !m_input->hasSelectedText();
        const auto mods = key->modifiers() & (Qt::ControlModifier | Qt::ShiftModifier | Qt::AltModifier);
        if (mods == (Qt::ControlModifier | Qt::ShiftModifier) && key->key() == Qt::Key_C) {
            emit shortcutCommand(QStringLiteral("COPYBASE"));
            return true;
        }
        if (mods == (Qt::ControlModifier | Qt::ShiftModifier) && key->key() == Qt::Key_V) {
            emit shortcutCommand(QStringLiteral("PASTEBLOCK"));
            return true;
        }
        if (mods == Qt::ControlModifier && noTextSelected && key->key() == Qt::Key_C) {
            emit shortcutCommand(QStringLiteral("COPYCLIP"));
            return true;
        }
        if (mods == Qt::ControlModifier && noTextSelected && key->key() == Qt::Key_X) {
            emit shortcutCommand(QStringLiteral("CUTCLIP"));
            return true;
        }
        if (mods == Qt::ControlModifier && key->key() == Qt::Key_V) {
            const QMimeData* mime = QGuiApplication::clipboard()->mimeData();
            bool fromCad = false; // objetos copiados no AutoCAD/Civil 3D
            if (mime)
                for (const QString& f : mime->formats())
                    if (f.contains(QLatin1String("AutoCAD.r"), Qt::CaseInsensitive))
                        fromCad = true;
            // Imagem copiada (print, navegador, Paint) ou arquivo de imagem copiado no Explorer:
            // cola direto no desenho, como no AutoCAD.
            bool image = mime && mime->hasImage();
            if (mime && mime->hasUrls())
                for (const QUrl& url : mime->urls()) {
                    const QString suffix = QFileInfo(url.toLocalFile()).suffix().toLower();
                    image |= url.isLocalFile()
                             && QStringList{QStringLiteral("png"), QStringLiteral("jpg"), QStringLiteral("jpeg"), QStringLiteral("bmp"),
                                            QStringLiteral("tif"), QStringLiteral("tiff"), QStringLiteral("gif")}.contains(suffix);
                }
            if (mime && (fromCad || image || mime->hasFormat(QString::fromLatin1(clipboardMime())))) {
                emit shortcutCommand(QStringLiteral("PASTECLIP"));
                return true;
            }
        }
        if (mods == Qt::ControlModifier && key->key() == Qt::Key_A && m_input->text().isEmpty()) {
            emit shortcutCommand(QStringLiteral("SELECTALL"));
            return true;
        }
        if (key->matches(QKeySequence::Undo)) {
            emit undoPressed();
            return true;
        }
        if (key->matches(QKeySequence::Redo)) {
            emit redoPressed();
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

// ---------------------------------------------------------------- mover e redimensionar

void CommandLine::makeFloating()
{
    if (parentWidget())
        parentWidget()->installEventFilter(this);
    const QVariant v = QSettings().value(QStringLiteral("commandLine/rect"));
    m_rel = v.isValid() ? v.toRectF() : QRectF();
    applyPlacement();
    raise();
}

void CommandLine::resetPlacement()
{
    m_rel = QRectF();
    QSettings().remove(QStringLiteral("commandLine/rect"));
    applyPlacement();
}

void CommandLine::applyPlacement()
{
    QWidget* p = parentWidget();
    if (!p)
        return;
    const int pw = p->width(), ph = p->height();
    QRect r;
    if (m_rel.isEmpty()) {
        // Padrão: embaixo, centrada, com 4 linhas de histórico.
        const int w = std::clamp(pw - 220, std::min(360, pw), 1100);
        const int h = QFontMetrics(m_history->font()).lineSpacing() * 5 + 40;
        r = QRect((pw - w) / 2, ph - h - 14, w, h);
    } else {
        r = QRect(int(m_rel.x() * pw), int(m_rel.y() * ph), int(m_rel.width() * pw), int(m_rel.height() * ph));
    }
    r.setWidth(std::clamp(r.width(), 260, std::max(260, pw)));
    r.setHeight(std::clamp(r.height(), minimumSizeHint().height(), std::max(minimumSizeHint().height(), ph)));
    r.moveLeft(std::clamp(r.left(), 0, std::max(0, pw - r.width())));
    r.moveTop(std::clamp(r.top(), 0, std::max(0, ph - r.height())));
    setGeometry(r);
}

void CommandLine::savePlacement()
{
    QWidget* p = parentWidget();
    if (!p || p->width() <= 0 || p->height() <= 0)
        return;
    const QRect g = geometry();
    m_rel = QRectF(double(g.x()) / p->width(), double(g.y()) / p->height(), double(g.width()) / p->width(),
                   double(g.height()) / p->height());
    QSettings().setValue(QStringLiteral("commandLine/rect"), m_rel);
}

int CommandLine::edgesAt(const QPoint& pos) const
{
    const int m = 6;
    int e = 0;
    if (pos.x() < m)
        e |= 1;
    if (pos.x() > width() - m)
        e |= 2;
    if (pos.y() < m)
        e |= 4;
    if (pos.y() > height() - m)
        e |= 8;
    return e;
}

void CommandLine::mousePressEvent(QMouseEvent* event)
{
    emit clicked();
    if (event->button() == Qt::LeftButton) {
        m_dragEdges = edgesAt(event->position().toPoint());
        if (!m_dragEdges)
            m_dragEdges = 16; // clicou no fundo: move
        m_pressGlobal = event->globalPosition().toPoint();
        m_pressGeometry = geometry();
        event->accept();
        return;
    }
    QWidget::mousePressEvent(event);
}

void CommandLine::mouseMoveEvent(QMouseEvent* event)
{
    if (!m_dragEdges) {
        const int e = edgesAt(event->position().toPoint());
        if ((e & 3) && (e & 12))
            setCursor((e == 5 || e == 10) ? Qt::SizeFDiagCursor : Qt::SizeBDiagCursor);
        else if (e & 3)
            setCursor(Qt::SizeHorCursor);
        else if (e & 12)
            setCursor(Qt::SizeVerCursor);
        else
            unsetCursor();
        return;
    }
    if (!(event->buttons() & Qt::LeftButton)) {
        // O "soltar" se perdeu: para de mover a linha de comando.
        m_dragEdges = 0;
        savePlacement();
        return;
    }
    QWidget* p = parentWidget();
    const QPoint d = event->globalPosition().toPoint() - m_pressGlobal;
    QRect r = m_pressGeometry;
    const int minW = 260, minH = minimumSizeHint().height();
    if (m_dragEdges == 16) {
        r.translate(d);
    } else {
        if (m_dragEdges & 1)
            r.setLeft(std::min(r.left() + d.x(), r.right() - minW));
        if (m_dragEdges & 2)
            r.setRight(std::max(r.right() + d.x(), r.left() + minW));
        if (m_dragEdges & 4)
            r.setTop(std::min(r.top() + d.y(), r.bottom() - minH));
        if (m_dragEdges & 8)
            r.setBottom(std::max(r.bottom() + d.y(), r.top() + minH));
    }
    if (p) {
        r.moveLeft(std::clamp(r.left(), 0, std::max(0, p->width() - r.width())));
        r.moveTop(std::clamp(r.top(), 0, std::max(0, p->height() - r.height())));
    }
    setGeometry(r);
}

void CommandLine::mouseReleaseEvent(QMouseEvent* event)
{
    if (m_dragEdges) {
        m_dragEdges = 0;
        savePlacement();
        event->accept();
        return;
    }
    QWidget::mouseReleaseEvent(event);
}

void CommandLine::mouseDoubleClickEvent(QMouseEvent* event)
{
    QWidget::mouseDoubleClickEvent(event);
}

// ---------------------------------------------------------------- linha inteligente

void CommandLine::setActivePrompt(const QString& text)
{
    if (text.isEmpty()) {
        m_prompt->setText(tr("Command:"));
        return;
    }
    // Pedido do comando: as opções entre colchetes viram links.
    QString t = text.trimmed();
    const int open = t.lastIndexOf(QLatin1Char('[')), close = t.lastIndexOf(QLatin1Char(']'));
    if (t.size() > 90 && (open < 0 || close < open)) {
        t = t.left(87) + QStringLiteral("...");
    }
    if (open < 0 || close < open) {
        m_prompt->setText(t.toHtmlEscaped());
        return;
    }
    QStringList links;
    for (const QString& option : t.mid(open + 1, close - open - 1).split(QLatin1Char('/'), Qt::SkipEmptyParts)) {
        const QString o = option.trimmed();
        // Palavra-chave: a letra entre parênteses (L), as maiúsculas de "chord Length", ou a 1ª palavra.
        QString keyword;
        const QRegularExpressionMatch m = QRegularExpression(QStringLiteral("\\(([A-Z0-9]{1,4})\\)")).match(o);
        if (m.hasMatch()) {
            keyword = m.captured(1);
        } else {
            const QString first = o.section(QLatin1Char(' '), 0, 0);
            if (!o.isEmpty() && o.at(0).isLower()) {
                for (const QChar c : o)
                    if (c.isUpper())
                        keyword += c;
            }
            if (keyword.isEmpty())
                keyword = first;
        }
        links << QStringLiteral("<a href=\"%1\" style=\"color:#3b82f6; text-decoration:none;\">%2</a>")
                     .arg(keyword.toUpper().toHtmlEscaped(), o.toHtmlEscaped());
    }
    QString before = t.left(open).trimmed();
    if (before.size() > 60)
        before = before.left(57) + QStringLiteral("...");
    m_prompt->setText(before.toHtmlEscaped() + QStringLiteral(" [") + links.join(QStringLiteral(" / ")) + QStringLiteral("]")
                      + t.mid(close + 1).toHtmlEscaped());
}

void CommandLine::hideSuggestions()
{
    if (m_suggest)
        m_suggest->hide();
    m_suggestNavigated = false;
}

bool CommandLine::handleEnter()
{
    if (!m_suggest || !m_suggest->isVisible() || !(m_suggestNavigated || m_suggestFirstOnEnter))
        return false;
    acceptSuggestion(m_suggest->currentRow());
    return true;
}

void CommandLine::acceptSuggestion(int row)
{
    if (!m_suggest || row < 0 || row >= m_suggest->count())
        return;
    const QString name = m_suggest->item(row)->data(Qt::UserRole).toString();
    hideSuggestions();
    m_input->clear();
    emit commandEntered(name);
    m_input->setFocus();
}

void CommandLine::updateSuggestions()
{
    const QString typed = m_input->text().trimmed().toUpper();
    if (typed.isEmpty() || typed.contains(QLatin1Char(' ')) || typed.contains(QLatin1Char(','))
        || !m_autoComplete || (m_suggestWhen && !m_suggestWhen())) {
        hideSuggestions();
        return;
    }
    if (!m_suggest) {
        m_suggest = new QListWidget(window());
        m_suggest->setObjectName(QStringLiteral("CommandSuggest"));
        m_suggest->setFocusPolicy(Qt::NoFocus);
        m_suggest->setIconSize(QSize(20, 20));
        m_suggest->setUniformItemSizes(true);
        m_suggest->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        connect(m_suggest, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) { acceptSuggestion(m_suggest->row(item)); });
    }
    // Começa com o que foi digitado primeiro; depois os que contêm o texto.
    struct Hit { int rank; QString shown; const CommandInfo* info; };
    std::vector<Hit> hits;
    for (const CommandInfo& c : commandCatalog()) {
        int rank = 99;
        QString shown = c.name;
        auto consider = [&](const QString& n, int base) {
            const QString u = n.toUpper();
            int r = u == typed ? 0 : u.startsWith(typed) ? 1 : (m_midString && u.contains(typed)) ? 3 : 99;
            if (r > 0 && r < 99)
                r += base; // nome exato ou atalho exato valem o mesmo
            if (r < rank) {
                rank = r;
                shown = n;
            }
        };
        consider(c.name, 0);
        for (const QString& a : c.aliases)
            consider(a, 1);
        if (rank < 99)
            hits.push_back({rank, shown, &c});
    }
    std::stable_sort(hits.begin(), hits.end(), [](const Hit& a, const Hit& b) { return a.rank < b.rank; });
    if (hits.empty()) {
        hideSuggestions();
        return;
    }
    m_suggest->clear();
    for (size_t i = 0; i < hits.size() && i < size_t(std::max(1, m_maxSuggest)); ++i) {
        const CommandInfo& c = *hits[i].info;
        QString label = c.name;
        if (!c.aliases.isEmpty())
            label += QStringLiteral(" (") + c.aliases.mid(0, 2).join(QStringLiteral(", ")) + QStringLiteral(")");
        label += QStringLiteral("  —  ") + c.description;
        auto* item = new QListWidgetItem(c.icon.isEmpty() ? QIcon() : Icons::get(c.icon), label, m_suggest);
        item->setData(Qt::UserRole, c.name);
    }
    m_suggest->setCurrentRow(0);
    m_suggestNavigated = false;
    m_suggestFirstOnEnter = hits.front().rank == 1 || hits.front().rank == 2;
    // Logo acima da linha de comando, na mesma largura.
    const int rowH = std::max(18, m_suggest->sizeHintForRow(0));
    const int h = rowH * m_suggest->count() + 8;
    const QPoint topLeft = mapTo(window(), QPoint(0, 0));
    int w = std::max(width(), 420);
    m_suggest->setGeometry(topLeft.x(), std::max(0, topLeft.y() - h - 4), w, h);
    m_suggest->show();
    m_suggest->raise();
}

void CommandLine::simulateTyping(const QString& text)
{
    m_input->setText(text);
    updateSuggestions();
}
