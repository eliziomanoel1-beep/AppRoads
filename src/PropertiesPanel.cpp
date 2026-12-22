#include "CivilEntity.h"
#include "MLeader.h"
#include "Table.h"
#include "Dimension.h"
#include "PropertiesPanel.h"
#include "Gis.h"

#include <QDir>

#include <QFontDatabase>

#include "ColorDialog.h"
#include "Document.h"
#include "PathArray.h"

#include <QComboBox>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QHBoxLayout>
#include <QSpinBox>
#include <QEvent>
#include <QRegularExpression>
#include <QToolButton>
#include <QTimer>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <set>

namespace {

const QString kVaries = QStringLiteral("*VARIES*");

double toDegrees(double rad) { return rad * 180.0 / kPi; }
double toRadians(double deg) { return deg * kPi / 180.0; }

// Aceita ponto ou vírgula decimal (conforme o idioma).
bool parseValue(const QString& text, double& value)
{
    bool ok = false;
    value = QLocale::c().toDouble(text.trimmed(), &ok);
    if (!ok)
        value = QLocale().toDouble(text.trimmed(), &ok);
    return ok;
}

QString fmt(double v, int decimals)
{
    return QLocale().toString(v, 'f', decimals);
}

const int kNamedColors[] = {1, 2, 3, 4, 5, 6, 7};

} // namespace

PropertiesPanel::PropertiesPanel(Document* doc, QWidget* parent)
    : QWidget(parent)
    , m_doc(doc)
{
    m_header = new QLabel(this);
    m_header->setObjectName(QStringLiteral("PropertiesHeader"));
    m_tree = new QTreeWidget(this);
    m_tree->setColumnCount(2);
    m_tree->setHeaderHidden(true);
    m_tree->setRootIsDecorated(true);
    m_tree->setIndentation(12);
    m_tree->setSelectionMode(QAbstractItemView::NoSelection);
    m_tree->setFocusPolicy(Qt::NoFocus);
    m_tree->header()->setSectionResizeMode(0, QHeaderView::Interactive);
    m_tree->header()->setStretchLastSection(true);
    m_tree->setColumnWidth(0, 120);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(4, 4, 4, 4);
    layout->addWidget(m_header);
    layout->addWidget(m_tree, 1);

    connect(m_doc, &Document::changed, this, &PropertiesPanel::scheduleRefresh);
    connect(m_doc, &Document::tablesChanged, this, &PropertiesPanel::scheduleRefresh);
    connect(m_doc, &Document::currentPropsChanged, this, &PropertiesPanel::scheduleRefresh);
    connect(m_doc, &Document::selectionChanged, this, [this] {
        m_vertex = 0;
        m_vertexActive = false;
        scheduleRefresh();
    });
    scheduleRefresh();
}

void PropertiesPanel::attachPointMarkers(QTreeWidgetItem* category)
{
    auto pairLabel = [](QString l) {
        // "Start X (E)" -> "Start Y (N)"; "Center X" -> "Center Y"
        const int at = int(l.lastIndexOf(QRegularExpression(QStringLiteral("\\bX\\b"))));
        if (at < 0)
            return QString();
        l[at] = QLatin1Char('Y');
        l.replace(QLatin1String("(E)"), QLatin1String("(N)"));
        return l;
    };
    for (int i = 0; i + 1 < category->childCount(); ++i) {
        QTreeWidgetItem* xi = category->child(i);
        QTreeWidgetItem* yi = category->child(i + 1);
        const QString want = pairLabel(xi->text(0));
        if (want.isEmpty() || yi->text(0) != want)
            continue;
        auto* xe = qobject_cast<QLineEdit*>(m_tree->itemWidget(xi, 1));
        auto* ye = qobject_cast<QLineEdit*>(m_tree->itemWidget(yi, 1));
        if (!xe || !ye)
            continue;
        double x = 0, y = 0;
        if (!parseValue(xe->text(), x) || !parseValue(ye->text(), y))
            continue;
        for (QLineEdit* e : {xe, ye}) {
            e->setProperty("markerPoint", QPointF(x, y));
            e->installEventFilter(this);
        }
        ++i;
    }
}

bool PropertiesPanel::eventFilter(QObject* watched, QEvent* event)
{
    if (const QVariant mp = watched->property("markerPoint"); mp.isValid()) {
        if (event->type() == QEvent::FocusIn || event->type() == QEvent::MouseButtonPress) {
            const QPointF q = mp.toPointF();
            m_markerShown = true;
            emit vertexMarker(true, WorldPoint{q.x(), q.y()});
        } else if (event->type() == QEvent::FocusOut && !m_vertexActive) {
            m_markerShown = false;
            emit vertexMarker(false, {});
        }
    }
    if (event->type() == QEvent::MouseButtonPress && watched->property("vertexField").toBool() && !m_vertexActive) {
        m_vertexActive = true;
        m_markerShown = true;
        emit vertexMarker(true, m_vertexPoint);
    }
    return QWidget::eventFilter(watched, event);
}

void PropertiesPanel::showEvent(QShowEvent* event)
{
    QWidget::showEvent(event);
    scheduleRefresh();
}

void PropertiesPanel::scheduleRefresh()
{
    // Adiado: o painel pode estar no meio de um sinal do próprio editor.
    if (m_pending)
        return;
    m_pending = true;
    QTimer::singleShot(0, this, [this] {
        m_pending = false;
        if (isVisible())
            refresh();
    });
}

// ---------------------------------------------------------------- linhas

QTreeWidgetItem* PropertiesPanel::addCategory(const QString& title)
{
    auto* item = new QTreeWidgetItem(m_tree, {title});
    item->setFirstColumnSpanned(true);
    QFont f = item->font(0);
    f.setBold(true);
    item->setFont(0, f);
    item->setExpanded(true);
    return item;
}

void PropertiesPanel::addReadOnly(QTreeWidgetItem* category, const QString& label, const QString& value)
{
    // Só leitura, mas dá para selecionar e copiar (Ctrl+C ou botão direito > Copiar).
    auto* item = new QTreeWidgetItem(category, {label});
    auto* edit = new QLineEdit(value, m_tree);
    edit->setFrame(false);
    edit->setReadOnly(true);
    edit->setCursorPosition(0);
    edit->setToolTip(value);
    edit->setStyleSheet(QStringLiteral("QLineEdit { background: transparent; color: %1; }")
                            .arg(palette().color(QPalette::PlaceholderText).name()));
    m_tree->setItemWidget(item, 1, edit);
}

void PropertiesPanel::addEdit(QTreeWidgetItem* category, const QString& label, const QString& value,
                              const std::function<bool(const QString&)>& onEdited)
{
    auto* item = new QTreeWidgetItem(category, {label});
    auto* edit = new QLineEdit(value, m_tree);
    edit->setFrame(false);
    connect(edit, &QLineEdit::editingFinished, this, [this, edit, value, onEdited] {
        if (!edit->isModified())
            return;
        edit->setModified(false);
        if (!onEdited(edit->text()))
            edit->setText(value);
        scheduleRefresh();
    });
    m_tree->setItemWidget(item, 1, edit);
}

void PropertiesPanel::addNumber(QTreeWidgetItem* category, const QString& label, double value, int decimals,
                                const std::function<bool(double)>& onEdited)
{
    addEdit(category, label, fmt(value, decimals), [onEdited](const QString& text) {
        double v = 0.0;
        return parseValue(text, v) && onEdited(v);
    });
}

void PropertiesPanel::addSpin(QTreeWidgetItem* category, const QString& label, int value, int min, int max,
                              const std::function<void(int)>& onChanged)
{
    auto* item = new QTreeWidgetItem(category, {label});
    auto* box = new QWidget(m_tree);
    auto* row = new QHBoxLayout(box);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(2);
    auto* spin = new QSpinBox(box);
    spin->setRange(min, max);
    spin->setValue(value);
    spin->setWrapping(true); // depois do último volta ao primeiro, como no AutoCAD
    spin->setButtonSymbols(QAbstractSpinBox::NoButtons);
    spin->setKeyboardTracking(false);
    spin->setSuffix(QStringLiteral(" / %1").arg(max));
    row->addWidget(spin, 1);
    // Setas bem visíveis: ▲ próximo vértice, ▼ anterior.
    auto arrow = [&](Qt::ArrowType type, const QString& tip, int step) {
        auto* b = new QToolButton(box);
        b->setArrowType(type);
        b->setToolTip(tip);
        b->setAutoRepeat(true);
        b->setFixedSize(22, 20);
        connect(b, &QToolButton::clicked, spin, [spin, step] { spin->stepBy(step); });
        row->addWidget(b);
    };
    arrow(Qt::UpArrow, tr("Next vertex"), 1);
    arrow(Qt::DownArrow, tr("Previous vertex"), -1);
    connect(spin, &QSpinBox::valueChanged, this, [this, onChanged](int v) {
        m_vertexActive = true;
        onChanged(v);
        scheduleRefresh();
    });
    // Clicar no campo também mostra qual é o vértice.
    spin->installEventFilter(this);
    spin->setProperty("vertexField", true);
    for (QObject* child : spin->children())
        if (auto* w = qobject_cast<QWidget*>(child)) {
            w->installEventFilter(this);
            w->setProperty("vertexField", true);
        }
    m_tree->setItemWidget(item, 1, box);
}

void PropertiesPanel::addCombo(QTreeWidgetItem* category, const QString& label, const QStringList& items,
                               int current, const std::function<void(int)>& onPicked,
                               const std::vector<QIcon>& icons)
{
    auto* item = new QTreeWidgetItem(category, {label});
    auto* combo = new QComboBox(m_tree);
    for (int i = 0; i < items.size(); ++i) {
        if (i < int(icons.size()))
            combo->addItem(icons[size_t(i)], items[i]);
        else
            combo->addItem(items[i]);
    }
    combo->setCurrentIndex(current);
    connect(combo, &QComboBox::activated, this, [this, onPicked](int index) {
        onPicked(index);
        scheduleRefresh();
    });
    m_tree->setItemWidget(item, 1, combo);
}

// ---------------------------------------------------------------- alterações

void PropertiesPanel::modifySelection(const QString& description, const std::function<void(Entity&)>& fn)
{
    std::vector<std::pair<quint64, EntityPtr>> list;
    for (quint64 id : m_doc->selection()) {
        if (const EntityPtr e = m_doc->entity(id)) {
            std::shared_ptr<Entity> copy = e->clone();
            fn(*copy);
            list.emplace_back(id, copy);
        }
    }
    m_doc->replaceEntities(list, description);
}

void PropertiesPanel::setProps(const QString& description, const std::function<void(EntityProps&)>& fn)
{
    if (m_doc->selection().empty()) {
        // Sem seleção: muda as propriedades dos próximos objetos.
        EntityProps props = m_doc->currentProps();
        props.layer = m_doc->currentLayer();
        fn(props);
        if (props.layer != m_doc->currentLayer())
            m_doc->setCurrentLayer(props.layer);
        m_doc->setCurrentProps(props);
        return;
    }
    modifySelection(description, [&fn](Entity& e) { fn(e.props); });
}

// ---------------------------------------------------------------- montagem

void PropertiesPanel::refresh()
{
    m_tree->clear();

    std::vector<EntityPtr> selected;
    for (quint64 id : m_doc->selection())
        if (const EntityPtr e = m_doc->entity(id))
            selected.push_back(e);

    if (selected.empty()) {
        m_header->setText(tr("No selection"));
    } else {
        std::set<QString> types;
        for (const EntityPtr& e : selected)
            types.insert(e->typeName());
        m_header->setText(types.size() == 1 ? QStringLiteral("%1 (%2)").arg(*types.begin()).arg(selected.size())
                                            : tr("All (%1)").arg(selected.size()));
    }

    const bool hadMarker = m_markerShown;
    m_markerShown = false;
    addGeneral(selected);
    if (selected.size() == 1) {
        addGeometry(*selected.front());
        addObjectData(*selected.front());
        for (int i = 0; i < m_tree->topLevelItemCount(); ++i)
            attachPointMarkers(m_tree->topLevelItem(i));
    }
    if (selected.empty())
        addNoSelection();
    if (hadMarker && !m_markerShown)
        emit vertexMarker(false, {});
}

// Atributos que vieram do GIS (MAPIMPORT), editáveis.
void PropertiesPanel::addObjectData(const Entity& e)
{
    const std::optional<gis::ObjectData> data = gis::objectData(e);
    if (!data)
        return;
    QTreeWidgetItem* category = nullptr;
    for (size_t i = 0; i < data->values.size(); ++i) {
        const auto& [field, value] = data->values[i];
        if (field.name.startsWith(QLatin1Char('@'))) // marca interna (partes de uma feição)
            continue;
        if (!category)
            category = addCategory(tr("Object Data") + QStringLiteral(" (") + data->table + QLatin1Char(')'));
        addEdit(category, field.name, value, [this, i](const QString& text) {
            modifySelection(tr("Edit object data"), [&](Entity& x) {
                if (std::optional<gis::ObjectData> d = gis::objectData(x); d && i < d->values.size()) {
                    d->values[i].second = text;
                    gis::setObjectData(x, *d);
                }
            });
            return true;
        });
    }
}

void PropertiesPanel::addNoSelection()
{
    const int d = 3;
    auto fmt = [](double v, int dec) { return QLocale().toString(v, 'f', dec); };
    const int space = m_doc->currentSpace();
    const LayoutDef* layout = space != 0 ? m_doc->layoutDef(space) : nullptr;
    const PlotSettings plot = m_doc->plotSettings(space);
    QTreeWidgetItem* ps = addCategory(tr("Plot style"));
    addReadOnly(ps, tr("Plot style table"), plot.usePenTable ? plot.penTable : tr("None"));
    addReadOnly(ps, tr("Plot device"), plot.device);
    if (m_viewInfo) {
        const ViewInfo v = m_viewInfo();
        QTreeWidgetItem* view = addCategory(tr("View"));
        addReadOnly(view, tr("Center X (E)"), fmt(v.center.x, d));
        addReadOnly(view, tr("Center Y (N)"), fmt(v.center.y, d));
        addReadOnly(view, tr("Center Z"), fmt(0.0, d));
        addReadOnly(view, tr("Height"), fmt(v.height, d));
        addReadOnly(view, tr("Width"), fmt(v.width, d));
    }
    if (layout) {
        QTreeWidgetItem* lc = addCategory(tr("Layout"));
        const int id = layout->id;
        addEdit(lc, tr("Name"), layout->name, [this, id](const QString& text) { return m_doc->renameLayout(id, text); });
        addReadOnly(lc, tr("Paper"), QStringLiteral("%1 (%2 x %3 mm)")
                                         .arg(layout->paper)
                                         .arg(layout->paperWidth, 0, 'f', 0)
                                         .arg(layout->paperHeight, 0, 'f', 0));
        addReadOnly(lc, tr("Plot scale"), plot.fit ? tr("Fit") : QStringLiteral("1:%1").arg(fmt(plot.scaleDenominator, 0)));
        if (m_pageSetup)
            addCombo(lc, tr("Page setup"), {tr("Current"), tr("Page Setup Manager...")}, 0, [this](int index) {
                if (index == 1)
                    QTimer::singleShot(0, this, [this] { m_pageSetup(); });
            });
    }
}

void PropertiesPanel::addGeneral(const std::vector<EntityPtr>& selected)
{
    QTreeWidgetItem* general = addCategory(tr("General"));

    // Valores mostrados: da seleção (ou *VARIES*) ou os atuais.
    EntityProps shown = m_doc->currentProps();
    shown.layer = m_doc->currentLayer();
    bool variesColor = false, variesLayer = false, variesLinetype = false, variesScale = false, variesWeight = false, variesTransp = false;
    if (!selected.empty()) {
        shown = selected.front()->props;
        for (const EntityPtr& e : selected) {
            variesColor |= e->props.color != shown.color;
            variesLayer |= e->props.layer != shown.layer;
            variesLinetype |= e->props.linetype.compare(shown.linetype, Qt::CaseInsensitive) != 0;
            variesScale |= e->props.linetypeScale != shown.linetypeScale;
            variesWeight |= e->props.lineweight != shown.lineweight;
            variesTransp |= e->props.transparency != shown.transparency;
        }
    }

    // Cor
    {
        std::vector<Color> colors = {Color::byLayer(), Color::byBlock()};
        for (int i : kNamedColors)
            colors.push_back(Color::fromIndex(i));
        bool listed = false;
        for (const Color& c : colors)
            listed |= c == shown.color;
        if (!listed)
            colors.push_back(shown.color);
        QStringList names;
        std::vector<QIcon> icons;
        int current = 0;
        if (variesColor) {
            names << kVaries;
            icons.push_back(QIcon());
        }
        for (const Color& c : colors) {
            if (!variesColor && c == shown.color)
                current = int(names.size());
            names << c.displayName();
            const bool real = c.kind == Color::Kind::Index || c.kind == Color::Kind::True;
            icons.push_back(real ? colorSwatch(c.toQColor()) : QIcon());
        }
        names << tr("Select Color...");
        const int offset = variesColor ? 1 : 0;
        addCombo(general, tr("Color"), names, current,
                 [this, colors, offset, shown](int index) {
                     Color chosen;
                     if (index < offset)
                         return;
                     if (index - offset < int(colors.size())) {
                         chosen = colors[size_t(index - offset)];
                     } else {
                         chosen = shown.color;
                         if (!ColorDialog::choose(chosen, true, this))
                             return;
                     }
                     setProps(tr("Color"), [chosen](EntityProps& p) { p.color = chosen; });
                 },
                 icons);
    }

    // Layer
    {
        QStringList names;
        std::vector<QIcon> icons;
        int current = 0;
        if (variesLayer) {
            names << kVaries;
            icons.push_back(QIcon());
        }
        for (const Layer& l : m_doc->layers()) {
            if (!variesLayer && l.name.compare(shown.layer, Qt::CaseInsensitive) == 0)
                current = int(names.size());
            names << l.name;
            icons.push_back(colorSwatch(l.color.toQColor()));
        }
        const int offset = variesLayer ? 1 : 0;
        addCombo(general, tr("Layer"), names, current,
                 [this, names, offset](int index) {
                     if (index < offset)
                         return;
                     const QString layer = names[index];
                     setProps(tr("Layer"), [layer](EntityProps& p) { p.layer = layer; });
                 },
                 icons);
    }

    // Tipo de linha
    {
        QStringList names = {QStringLiteral("ByLayer"), QStringLiteral("ByBlock")};
        for (const LinetypeDef& lt : linetypes())
            names << lt.name;
        int current = 0;
        if (variesLinetype) {
            names.prepend(kVaries);
        } else {
            for (int i = 0; i < names.size(); ++i)
                if (names[i].compare(shown.linetype, Qt::CaseInsensitive) == 0)
                    current = i;
        }
        addCombo(general, tr("Linetype"), names, current, [this, names, variesLinetype](int index) {
            if (variesLinetype && index == 0)
                return;
            const QString lt = names[index];
            setProps(tr("Linetype"), [lt](EntityProps& p) { p.linetype = lt; });
        });
    }

    // Escala do tipo de linha
    if (variesScale) {
        addEdit(general, tr("Linetype scale"), kVaries, [this](const QString& text) {
            double v = 0.0;
            if (!parseValue(text, v) || v <= 0.0)
                return false;
            setProps(tr("Linetype scale"), [v](EntityProps& p) { p.linetypeScale = v; });
            return true;
        });
    } else {
        addNumber(general, tr("Linetype scale"), shown.linetypeScale, 4, [this](double v) {
            if (v <= 0.0)
                return false;
            setProps(tr("Linetype scale"), [v](EntityProps& p) { p.linetypeScale = v; });
            return true;
        });
    }

    // Espessura
    {
        std::vector<int> values = {kLineweightByLayer, kLineweightByBlock, kLineweightDefault};
        values.insert(values.end(), standardLineweights().begin(), standardLineweights().end());
        QStringList names;
        int current = 0;
        if (variesWeight)
            names << kVaries;
        for (int v : values) {
            if (!variesWeight && v == shown.lineweight)
                current = int(names.size());
            names << lineweightName(v);
        }
        const int offset = variesWeight ? 1 : 0;
        addCombo(general, tr("Lineweight"), names, current, [this, values, offset](int index) {
            if (index < offset)
                return;
            const int lw = values[size_t(index - offset)];
            setProps(tr("Lineweight"), [lw](EntityProps& p) { p.lineweight = lw; });
        });
    }

    // Transparência: ByLayer, ByBlock ou 0 a 90 (digitando o número também).
    addEdit(general, tr("Transparency"), variesTransp ? kVaries : transparencyName(shown.transparency), [this](const QString& text) {
        int t = 0;
        if (!parseTransparency(text, t))
            return false;
        setProps(tr("Transparency"), [t](EntityProps& p) { p.transparency = t; });
        return true;
    });
}

void PropertiesPanel::addGeometry(const Entity& e)
{
    const int d = 4; // casas decimais das coordenadas
    QTreeWidgetItem* geo = addCategory(tr("Geometry"));
    auto edit = [this](auto fn) {
        return [this, fn](double v) {
            modifySelection(tr("Properties"), [&](Entity& x) { fn(x, v); });
            return true;
        };
    };

    switch (e.type()) {
    case EntityType::Point: {
        const auto& p = static_cast<const PointEntity&>(e);
        addNumber(geo, tr("Position X (E)"), p.position.x, d, edit([](Entity& x, double v) { static_cast<PointEntity&>(x).position.x = v; }));
        addNumber(geo, tr("Position Y (N)"), p.position.y, d, edit([](Entity& x, double v) { static_cast<PointEntity&>(x).position.y = v; }));
        addNumber(geo, tr("Position Z"), p.elevation, d, edit([](Entity& x, double v) { x.elevation = v; }));
        break;
    }
    case EntityType::Line: {
        const auto& l = static_cast<const LineEntity&>(e);
        addNumber(geo, tr("Start X (E)"), l.start.x, d, edit([](Entity& x, double v) { static_cast<LineEntity&>(x).start.x = v; }));
        addNumber(geo, tr("Start Y (N)"), l.start.y, d, edit([](Entity& x, double v) { static_cast<LineEntity&>(x).start.y = v; }));
        addNumber(geo, tr("End X (E)"), l.end.x, d, edit([](Entity& x, double v) { static_cast<LineEntity&>(x).end.x = v; }));
        addNumber(geo, tr("End Y (N)"), l.end.y, d, edit([](Entity& x, double v) { static_cast<LineEntity&>(x).end.y = v; }));
        addNumber(geo, tr("Start Z"), l.elevation, d, edit([](Entity& x, double v) { x.elevation = v; }));
        addNumber(geo, tr("End Z"), l.endZ, d, edit([](Entity& x, double v) { static_cast<LineEntity&>(x).endZ = v; }));
        addReadOnly(geo, tr("Delta X"), fmt(l.end.x - l.start.x, d));
        addReadOnly(geo, tr("Delta Y"), fmt(l.end.y - l.start.y, d));
        addNumber(geo, tr("Length"), distance(l.start, l.end), d, [this, l](double v) {
            const double len = distance(l.start, l.end);
            if (v <= 0.0 || len <= 0.0)
                return false;
            modifySelection(tr("Properties"), [&](Entity& x) {
                auto& line = static_cast<LineEntity&>(x);
                line.end = line.start + (line.end - line.start) * (v / len);
            });
            return true;
        });
        addReadOnly(geo, tr("Angle"), fmt(toDegrees(normalizeAngle(std::atan2(l.end.y - l.start.y, l.end.x - l.start.x))), 4) + QStringLiteral("°"));
        break;
    }
    case EntityType::Polyline: {
        const auto& pl = static_cast<const PolylineEntity&>(e);
        const int n = int(pl.points.size());
        if (n == 0)
            break;
        m_vertex = std::clamp(m_vertex, 0, n - 1);
        QStringList vertices;
        for (int i = 1; i <= n; ++i)
            vertices << QString::number(i);
        if (!pl.is3D())
            addNumber(geo, tr("Elevation"), pl.elevation, d, edit([](Entity& x, double v) { x.elevation = v; }));
        addSpin(geo, tr("Vertex"), m_vertex + 1, 1, n, [this](int value) { m_vertex = value - 1; });
        const int v = m_vertex;
        m_vertexPoint = pl.points[size_t(v)];
        if (m_vertexActive) {
            m_markerShown = true;
            emit vertexMarker(true, pl.points[size_t(v)]);
        }
        addNumber(geo, tr("Vertex X (E)"), pl.points[size_t(v)].x, d, edit([v](Entity& x, double val) { static_cast<PolylineEntity&>(x).points[size_t(v)].x = val; }));
        addNumber(geo, tr("Vertex Y (N)"), pl.points[size_t(v)].y, d, edit([v](Entity& x, double val) { static_cast<PolylineEntity&>(x).points[size_t(v)].y = val; }));
        if (pl.is3D())
            addNumber(geo, tr("Vertex Z"), pl.vertexZ(size_t(v)), d, edit([v](Entity& x, double val) {
                auto& p = static_cast<PolylineEntity&>(x);
                p.zs.resize(p.points.size(), 0.0);
                p.zs[size_t(v)] = val;
            }));
        if (!pl.is3D())
            addNumber(geo, tr("Global width"), pl.width, d, edit([](Entity& x, double val) {
                static_cast<PolylineEntity&>(x).width = std::max(0.0, val);
            }));
        addReadOnly(geo, tr("Length"), fmt(pl.length(), d));
        if (pl.closed)
            addReadOnly(geo, tr("Area"), fmt(pl.area(), d));
        QTreeWidgetItem* misc = addCategory(tr("Misc"));
        addCombo(misc, tr("Closed"), {tr("No"), tr("Yes")}, pl.closed ? 1 : 0, [this](int index) {
            modifySelection(tr("Properties"), [index](Entity& x) {
                auto& p = static_cast<PolylineEntity&>(x);
                p.closed = index == 1 && p.points.size() > 2;
            });
        });
        break;
    }
    case EntityType::Spline: {
        const auto& sp = static_cast<const SplineEntity&>(e);
        addReadOnly(geo, tr("Method"), sp.fit.empty() ? tr("Control vertices") : tr("Fit points"));
        addReadOnly(geo, tr("Degree"), QString::number(sp.degree));
        addReadOnly(geo, tr("Control vertices"), QString::number(sp.control.size()));
        if (!sp.fit.empty())
            addReadOnly(geo, tr("Fit points"), QString::number(sp.fit.size()));
        addReadOnly(geo, tr("Length"), fmt(sp.length(), d));
        break;
    }
    case EntityType::Ellipse: {
        const auto& el = static_cast<const EllipseEntity&>(e);
        addNumber(geo, tr("Center X (E)"), el.center.x, d, edit([](Entity& x, double v) { static_cast<EllipseEntity&>(x).center.x = v; }));
        addNumber(geo, tr("Center Y (N)"), el.center.y, d, edit([](Entity& x, double v) { static_cast<EllipseEntity&>(x).center.y = v; }));
        addNumber(geo, tr("Center Z"), el.elevation, d, edit([](Entity& x, double v) { x.elevation = v; }));
        addNumber(geo, tr("Major radius"), el.majorRadius(), d, [this](double r) {
            if (r <= 0.0)
                return false;
            modifySelection(tr("Properties"), [r](Entity& x) {
                auto& q = static_cast<EllipseEntity&>(x);
                const double minor = q.minorRadius(), f = r / q.majorRadius();
                if (r < minor)
                    return;
                q.majorAxis = q.majorAxis * f;
                q.ratio = minor / r;
            });
            return true;
        });
        addNumber(geo, tr("Minor radius"), el.minorRadius(), d, [this](double r) {
            if (r <= 0.0)
                return false;
            modifySelection(tr("Properties"), [r](Entity& x) {
                auto& q = static_cast<EllipseEntity&>(x);
                if (r <= q.majorRadius())
                    q.ratio = r / q.majorRadius();
            });
            return true;
        });
        addReadOnly(geo, tr("Radius ratio"), fmt(el.ratio, 4));
        addNumber(geo, tr("Rotation"), toDegrees(normalizeAngle(el.rotation())), 4, [this](double deg) {
            modifySelection(tr("Properties"), [deg](Entity& x) {
                auto& q = static_cast<EllipseEntity&>(x);
                const double r = q.majorRadius();
                q.majorAxis = {r * std::cos(toRadians(deg)), r * std::sin(toRadians(deg))};
            });
            return true;
        });
        if (!el.isFull()) {
            auto angleOf = [&](double t) { return toDegrees(normalizeAngle(std::atan2(std::sin(t) * el.ratio, std::cos(t)))); };
            addReadOnly(geo, tr("Start angle"), fmt(angleOf(el.startParam), 4) + QStringLiteral("°"));
            addReadOnly(geo, tr("End angle"), fmt(angleOf(el.endParam), 4) + QStringLiteral("°"));
        } else {
            addReadOnly(geo, tr("Area"), fmt(el.area(), d));
        }
        addReadOnly(geo, tr("Length"), fmt(el.length(), d));
        break;
    }
    case EntityType::Circle: {
        const auto& c = static_cast<const CircleEntity&>(e);
        auto setRadius = [this](double r) {
            if (r <= 0.0)
                return false;
            modifySelection(tr("Properties"), [r](Entity& x) { static_cast<CircleEntity&>(x).radius = r; });
            return true;
        };
        addNumber(geo, tr("Center X (E)"), c.center.x, d, edit([](Entity& x, double v) { static_cast<CircleEntity&>(x).center.x = v; }));
        addNumber(geo, tr("Center Y (N)"), c.center.y, d, edit([](Entity& x, double v) { static_cast<CircleEntity&>(x).center.y = v; }));
        addNumber(geo, tr("Center Z"), c.elevation, d, edit([](Entity& x, double v) { x.elevation = v; }));
        addNumber(geo, tr("Radius"), c.radius, d, setRadius);
        addNumber(geo, tr("Diameter"), 2.0 * c.radius, d, [setRadius](double v) { return setRadius(v / 2.0); });
        addNumber(geo, tr("Circumference"), 2.0 * kPi * c.radius, d, [setRadius](double v) { return setRadius(v / (2.0 * kPi)); });
        addNumber(geo, tr("Area"), kPi * c.radius * c.radius, d, [setRadius](double v) { return v > 0.0 && setRadius(std::sqrt(v / kPi)); });
        break;
    }
    case EntityType::Arc: {
        const auto& a = static_cast<const ArcEntity&>(e);
        addNumber(geo, tr("Center X (E)"), a.center.x, d, edit([](Entity& x, double v) { static_cast<ArcEntity&>(x).center.x = v; }));
        addNumber(geo, tr("Center Y (N)"), a.center.y, d, edit([](Entity& x, double v) { static_cast<ArcEntity&>(x).center.y = v; }));
        addNumber(geo, tr("Center Z"), a.elevation, d, edit([](Entity& x, double v) { x.elevation = v; }));
        addNumber(geo, tr("Radius"), a.radius, d, [this](double r) {
            if (r <= 0.0)
                return false;
            modifySelection(tr("Properties"), [r](Entity& x) { static_cast<ArcEntity&>(x).radius = r; });
            return true;
        });
        addNumber(geo, tr("Start angle"), toDegrees(a.startAngle), 4, [this](double deg) {
            modifySelection(tr("Properties"), [deg](Entity& x) {
                auto& arc = static_cast<ArcEntity&>(x);
                const double end = arc.startAngle + arc.sweep;
                arc.startAngle = normalizeAngle(toRadians(deg));
                arc.sweep = normalizeAngle(end - arc.startAngle);
            });
            return true;
        });
        addNumber(geo, tr("End angle"), toDegrees(normalizeAngle(a.startAngle + a.sweep)), 4, [this](double deg) {
            modifySelection(tr("Properties"), [deg](Entity& x) {
                auto& arc = static_cast<ArcEntity&>(x);
                arc.sweep = normalizeAngle(toRadians(deg) - arc.startAngle);
            });
            return true;
        });
        addReadOnly(geo, tr("Total angle"), fmt(toDegrees(a.sweep), 4) + QStringLiteral("°"));
        addReadOnly(geo, tr("Arc length"), fmt(a.radius * a.sweep, d));
        break;
    }
    case EntityType::Text: {
        const auto& t = static_cast<const TextEntity&>(e);
        QTreeWidgetItem* text = addCategory(tr("Text"));
        addEdit(text, tr("Contents"), t.text, [this](const QString& s) {
            if (s.isEmpty())
                return false;
            modifySelection(tr("Properties"), [s](Entity& x) { static_cast<TextEntity&>(x).text = s; });
            return true;
        });
        addNumber(text, tr("Height"), t.height, d, [this](double h) {
            if (h <= 0.0)
                return false;
            modifySelection(tr("Properties"), [h](Entity& x) { static_cast<TextEntity&>(x).height = h; });
            return true;
        });
        addNumber(text, tr("Rotation"), toDegrees(t.angle), 4, edit([](Entity& x, double v) { static_cast<TextEntity&>(x).angle = normalizeAngle(toRadians(v)); }));
        {
            QStringList fonts;
            const QStringList installed = QFontDatabase::families();
            for (const char* name : {"Arial", "Calibri", "Times New Roman", "Verdana", "Tahoma", "Segoe UI", "Cambria",
                                     "Georgia", "Century Gothic", "Courier New", "Arial Narrow", "Garamond",
                                     "Trebuchet MS", "Consolas", "Book Antiqua"})
                if (installed.contains(QLatin1String(name)))
                    fonts << QString::fromLatin1(name);
            if (!fonts.contains(t.fontFamily))
                fonts << t.fontFamily;
            addCombo(text, tr("Font"), fonts, int(fonts.indexOf(t.fontFamily)), [this, fonts](int index) {
                const QString f = fonts.value(index);
                modifySelection(tr("Properties"), [f](Entity& x) { static_cast<TextEntity&>(x).fontFamily = f; });
            });
            addCombo(text, tr("Bold"), {tr("No"), tr("Yes")}, t.bold ? 1 : 0, [this](int i) {
                modifySelection(tr("Properties"), [i](Entity& x) { static_cast<TextEntity&>(x).bold = i == 1; });
            });
            addCombo(text, tr("Italic"), {tr("No"), tr("Yes")}, t.italic ? 1 : 0, [this](int i) {
                modifySelection(tr("Properties"), [i](Entity& x) { static_cast<TextEntity&>(x).italic = i == 1; });
            });
        }
        addNumber(geo, tr("Position X (E)"), t.position.x, d, edit([](Entity& x, double v) { static_cast<TextEntity&>(x).position.x = v; }));
        addNumber(geo, tr("Position Y (N)"), t.position.y, d, edit([](Entity& x, double v) { static_cast<TextEntity&>(x).position.y = v; }));
        break;
    }
    case EntityType::Hatch: {
        const auto& h = static_cast<const HatchEntity&>(e);
        QTreeWidgetItem* pattern = addCategory(tr("Pattern"));
        QStringList names;
        int current = 0;
        for (const HatchPattern& hp : hatchPatterns()) {
            if (hp.name.compare(h.pattern, Qt::CaseInsensitive) == 0)
                current = int(names.size());
            names << hp.name;
        }
        addCombo(pattern, tr("Pattern name"), names, current, [this, names](int index) {
            const QString name = names.value(index);
            modifySelection(tr("Properties"), [name](Entity& x) { static_cast<HatchEntity&>(x).pattern = name; });
        });
        addNumber(pattern, tr("Scale"), h.patternScale, 4, [this](double v) {
            if (v <= 0.0)
                return false;
            modifySelection(tr("Properties"), [v](Entity& x) { static_cast<HatchEntity&>(x).patternScale = v; });
            return true;
        });
        addNumber(pattern, tr("Angle"), toDegrees(h.patternAngle), 4, edit([](Entity& x, double v) { static_cast<HatchEntity&>(x).patternAngle = normalizeAngle(toRadians(v)); }));
        addReadOnly(geo, tr("Area"), fmt(h.area(), d));
        addReadOnly(geo, tr("Boundaries"), QString::number(h.loops.size()));
        break;
    }
    case EntityType::Civil: {
        // Objeto de civil: as informações do objeto, por grupo (como na paleta do Civil 3D).
        const auto& c = static_cast<const CivilEntity&>(e);
        std::map<QString, QTreeWidgetItem*> cats;
        for (const CivilEntity::Info& i : c.info) {
            QTreeWidgetItem*& cat = cats[i.category];
            if (!cat)
                cat = addCategory(i.category);
            addReadOnly(cat, i.label, i.value);
        }
        if (geo->childCount() == 0)
            geo->setHidden(true);
        break;
    }
    case EntityType::Dimension:
        addDimension(static_cast<const DimensionEntity&>(e), d);
        break;
    case EntityType::MLeader: {
        const auto& ml = static_cast<const MLeaderEntity&>(e);
        QTreeWidgetItem* misc = addCategory(tr("Misc"));
        QStringList names;
        int current = 0;
        for (const MLeaderStyle& st : m_doc->mleaderStyles()) {
            if (st.name.compare(ml.style.name, Qt::CaseInsensitive) == 0)
                current = int(names.size());
            names << st.name;
        }
        addCombo(misc, tr("Multileader style"), names, current, [this, names](int i) {
            const MLeaderStyle* st = m_doc->mleaderStyle(names.value(i));
            if (!st)
                return;
            const MLeaderStyle copy = *st;
            modifySelection(tr("Properties"), [this, copy](Entity& x) {
                if (x.type() == EntityType::MLeader)
                    m_doc->applyMLeaderStyle(static_cast<MLeaderEntity&>(x), copy);
            });
        });
        addNumber(misc, tr("Overall scale"), ml.effectiveScale(), 4, [this](double v) {
            if (v <= 0.0)
                return false;
            modifySelection(tr("Properties"), [v](Entity& x) { static_cast<MLeaderEntity&>(x).style.scale = v; });
            return true;
        });
        QTreeWidgetItem* lead = addCategory(tr("Leaders"));
        addCombo(lead, tr("Leader type"), {tr("None"), tr("Straight"), tr("Spline")}, std::clamp(ml.style.leaderType, 0, 2), [this](int i) {
            modifySelection(tr("Properties"), [i](Entity& x) { static_cast<MLeaderEntity&>(x).style.leaderType = i; });
        });
        addCombo(lead, tr("Arrowhead"), DimStyle::arrowLabels(), std::max(0, int(DimStyle::arrowNames().indexOf(ml.style.arrow.toUpper()))),
                 [this](int i) {
                     const QString name = DimStyle::arrowNames().value(i);
                     modifySelection(tr("Properties"), [name](Entity& x) { static_cast<MLeaderEntity&>(x).style.arrow = name; });
                 });
        addNumber(lead, tr("Arrowhead size"), ml.style.arrowSize, d, [this](double v) {
            if (v < 0.0)
                return false;
            modifySelection(tr("Properties"), [v](Entity& x) { static_cast<MLeaderEntity&>(x).style.arrowSize = v; });
            return true;
        });
        addCombo(lead, tr("Horizontal landing"), {tr("No"), tr("Yes")}, ml.style.landing ? 1 : 0, [this](int i) {
            modifySelection(tr("Properties"), [i](Entity& x) { static_cast<MLeaderEntity&>(x).style.landing = i == 1; });
        });
        addNumber(lead, tr("Landing distance"), ml.style.doglegLength, d, [this](double v) {
            if (v < 0.0)
                return false;
            modifySelection(tr("Properties"), [v](Entity& x) { static_cast<MLeaderEntity&>(x).style.doglegLength = v; });
            return true;
        });
        addReadOnly(lead, tr("Leader lines"), QString::number(ml.leaders.size()));
        if (ml.style.contentType == 2) {
            QTreeWidgetItem* txt = addCategory(tr("Text"));
            addEdit(txt, tr("Contents"), QString(ml.text).replace(QLatin1Char('\n'), QLatin1String("\\P")), [this](const QString& s) {
                QString t = s;
                t.replace(QLatin1String("\\P"), QLatin1String("\n"));
                modifySelection(tr("Properties"), [t](Entity& x) { static_cast<MLeaderEntity&>(x).text = t; });
                return true;
            });
            addNumber(txt, tr("Text height"), ml.style.textHeight, d, [this](double h) {
                if (h <= 0.0)
                    return false;
                modifySelection(tr("Properties"), [h](Entity& x) { static_cast<MLeaderEntity&>(x).style.textHeight = h; });
                return true;
            });
            addCombo(txt, tr("Text frame"), {tr("No"), tr("Yes")}, ml.style.textFrame ? 1 : 0, [this](int i) {
                modifySelection(tr("Properties"), [i](Entity& x) { static_cast<MLeaderEntity&>(x).style.textFrame = i == 1; });
            });
        }
        break;
    }
    case EntityType::Table: {
        const auto& t = static_cast<const TableEntity&>(e);
        QTreeWidgetItem* tab = addCategory(tr("Table"));
        QStringList names;
        int current = 0;
        for (const TableStyle& st : m_doc->tableStyles()) {
            if (st.name.compare(t.style.name, Qt::CaseInsensitive) == 0)
                current = int(names.size());
            names << st.name;
        }
        addCombo(tab, tr("Table style"), names, current, [this, names](int i) {
            const TableStyle* st = m_doc->tableStyle(names.value(i));
            if (!st)
                return;
            const TableStyle copy = *st;
            modifySelection(tr("Properties"), [this, copy](Entity& x) {
                if (x.type() == EntityType::Table)
                    m_doc->applyTableStyle(static_cast<TableEntity&>(x), copy);
            });
        });
        addReadOnly(tab, tr("Rows"), QString::number(t.rows()));
        addReadOnly(tab, tr("Columns"), QString::number(t.cols()));
        addCombo(tab, tr("Direction"), {tr("Down"), tr("Up")}, t.style.flowUp ? 1 : 0, [this](int i) {
            modifySelection(tr("Properties"), [i](Entity& x) { static_cast<TableEntity&>(x).style.flowUp = i == 1; });
        });
        addNumber(tab, tr("Table width"), t.width(), d, [this](double v) {
            if (v <= 0.0)
                return false;
            modifySelection(tr("Properties"), [v](Entity& x) {
                auto& tt = static_cast<TableEntity&>(x);
                const double w = tt.width();
                for (double& c : tt.colWidths)
                    c *= v / w;
            });
            return true;
        });
        addNumber(tab, tr("Table height"), t.height(), d, [this](double v) {
            if (v <= 0.0)
                return false;
            modifySelection(tr("Properties"), [v](Entity& x) {
                auto& tt = static_cast<TableEntity&>(x);
                const double h = tt.height();
                for (double& r : tt.rowHeights)
                    r *= v / h;
            });
            return true;
        });
        addNumber(tab, tr("Horizontal margin"), t.style.hMargin, d, [this](double v) {
            if (v < 0.0)
                return false;
            modifySelection(tr("Properties"), [v](Entity& x) { static_cast<TableEntity&>(x).style.hMargin = v; });
            return true;
        });
        addNumber(tab, tr("Vertical margin"), t.style.vMargin, d, [this](double v) {
            if (v < 0.0)
                return false;
            modifySelection(tr("Properties"), [v](Entity& x) { static_cast<TableEntity&>(x).style.vMargin = v; });
            return true;
        });
        addNumber(tab, tr("Data text height"), t.style.data.textHeight, d, [this](double v) {
            if (v <= 0.0)
                return false;
            modifySelection(tr("Properties"), [v](Entity& x) { static_cast<TableEntity&>(x).style.data.textHeight = v; });
            return true;
        });
        break;
    }
    case EntityType::Image: {
        const auto& im = static_cast<const ImageEntity&>(e);
        QTreeWidgetItem* misc = addCategory(tr("Image"));
        addReadOnly(misc, tr("File"), QDir::toNativeSeparators(im.path));
        addReadOnly(misc, tr("Status"), im.found() ? tr("Loaded") : tr("Not found"));
        const QSize px = im.pixelSize();
        addReadOnly(misc, tr("Size in pixels"), QStringLiteral("%1 x %2").arg(px.width()).arg(px.height()));
        addNumber(misc, tr("Fade"), im.fade, 0, [this](double v) {
            if (v < 0 || v > 100)
                return false;
            modifySelection(tr("Properties"), [v](Entity& x) { static_cast<ImageEntity&>(x).fade = int(std::lround(v)); });
            return true;
        });
        addCombo(misc, tr("Show frame"), {tr("No"), tr("Yes")}, im.showFrame ? 1 : 0, [this](int i) {
            modifySelection(tr("Properties"), [i](Entity& x) { static_cast<ImageEntity&>(x).showFrame = i == 1; });
        });
        addNumber(geo, tr("Position X (E)"), im.origin.x, d, edit([](Entity& x, double v) { static_cast<ImageEntity&>(x).origin.x = v; }));
        addNumber(geo, tr("Position Y (N)"), im.origin.y, d, edit([](Entity& x, double v) { static_cast<ImageEntity&>(x).origin.y = v; }));
        addReadOnly(geo, tr("Width"), fmt(std::hypot(im.u.x, im.u.y), d));
        addReadOnly(geo, tr("Height"), fmt(std::hypot(im.v.x, im.v.y), d));
        break;
    }
    case EntityType::Viewport: {
        const auto& v = static_cast<const ViewportEntity&>(e);
        QTreeWidgetItem* vp = addCategory(tr("Viewport"));
        const double scales[] = {100, 200, 250, 500, 750, 1000, 1250, 1500, 2000, 2500, 3000, 4000, 5000, 7500, 10000,
                                 20000, 25000, 50000};
        QStringList names;
        int current = -1;
        for (double sc : scales) {
            if (std::abs(sc - v.scaleDenominator()) < 1e-6 * sc)
                current = int(names.size());
            names << QStringLiteral("1:%1").arg(sc);
        }
        if (current < 0) {
            current = int(names.size());
            names << tr("Custom (1:%1)").arg(QLocale().toString(v.scaleDenominator(), 'g', 8));
        }
        addCombo(vp, tr("Standard scale"), names, current, [this, scales, n = int(std::size(scales))](int index) {
            if (index < 0 || index >= n)
                return;
            const double s = 1000.0 / scales[index];
            modifySelection(tr("Viewport Scale"), [s](Entity& x) { static_cast<ViewportEntity&>(x).viewScale = s; });
        });
        addNumber(vp, tr("Custom scale 1:"), v.scaleDenominator(), 2, [this](double den) {
            if (den <= 0.0)
                return false;
            modifySelection(tr("Viewport Scale"), [den](Entity& x) { static_cast<ViewportEntity&>(x).viewScale = 1000.0 / den; });
            return true;
        });
        addCombo(vp, tr("Display locked"), {tr("No"), tr("Yes")}, v.locked ? 1 : 0, [this](int i) {
            modifySelection(tr("Properties"), [i](Entity& x) { static_cast<ViewportEntity&>(x).locked = i == 1; });
        });
        addNumber(vp, tr("View center E"), v.viewCenter.x, 3, edit([](Entity& x, double val) { static_cast<ViewportEntity&>(x).viewCenter.x = val; }));
        addNumber(vp, tr("View center N"), v.viewCenter.y, 3, edit([](Entity& x, double val) { static_cast<ViewportEntity&>(x).viewCenter.y = val; }));
        addNumber(geo, tr("Center X (mm)"), v.center.x, 2, edit([](Entity& x, double val) { static_cast<ViewportEntity&>(x).center.x = val; }));
        addNumber(geo, tr("Center Y (mm)"), v.center.y, 2, edit([](Entity& x, double val) { static_cast<ViewportEntity&>(x).center.y = val; }));
        addNumber(geo, tr("Width (mm)"), v.width, 2, [this](double val) {
            if (val <= 0.0)
                return false;
            modifySelection(tr("Properties"), [val](Entity& x) { static_cast<ViewportEntity&>(x).width = val; });
            return true;
        });
        addNumber(geo, tr("Height (mm)"), v.height, 2, [this](double val) {
            if (val <= 0.0)
                return false;
            modifySelection(tr("Properties"), [val](Entity& x) { static_cast<ViewportEntity&>(x).height = val; });
            return true;
        });
        break;
    }
    case EntityType::AttributeDefinition: {
        const auto& a = static_cast<const AttributeDefinition&>(e);
        QTreeWidgetItem* text = addCategory(tr("Attribute"));
        addEdit(text, tr("Tag"), a.tag, [this](const QString& s) {
            const QString tag = s.trimmed().toUpper();
            if (tag.isEmpty() || tag.contains(QLatin1Char(' ')))
                return false;
            modifySelection(tr("Properties"), [tag](Entity& x) { static_cast<AttributeDefinition&>(x).tag = tag; });
            return true;
        });
        addEdit(text, tr("Prompt"), a.prompt, [this](const QString& s) {
            modifySelection(tr("Properties"), [s](Entity& x) { static_cast<AttributeDefinition&>(x).prompt = s; });
            return true;
        });
        addEdit(text, tr("Default value"), a.defaultValue, [this](const QString& s) {
            modifySelection(tr("Properties"), [s](Entity& x) { static_cast<AttributeDefinition&>(x).defaultValue = s; });
            return true;
        });
        addNumber(text, tr("Height"), a.height, d, [this](double h) {
            if (h <= 0.0)
                return false;
            modifySelection(tr("Properties"), [h](Entity& x) { static_cast<AttributeDefinition&>(x).height = h; });
            return true;
        });
        addNumber(text, tr("Rotation"), toDegrees(a.angle), 4, edit([](Entity& x, double v) { static_cast<AttributeDefinition&>(x).angle = normalizeAngle(toRadians(v)); }));
        addCombo(text, tr("Invisible"), {tr("No"), tr("Yes")}, a.invisible ? 1 : 0, [this](int i) {
            modifySelection(tr("Properties"), [i](Entity& x) { static_cast<AttributeDefinition&>(x).invisible = i == 1; });
        });
        addCombo(text, tr("Constant"), {tr("No"), tr("Yes")}, a.constant ? 1 : 0, [this](int i) {
            modifySelection(tr("Properties"), [i](Entity& x) { static_cast<AttributeDefinition&>(x).constant = i == 1; });
        });
        addNumber(geo, tr("Position X (E)"), a.position.x, d, edit([](Entity& x, double v) { static_cast<AttributeDefinition&>(x).position.x = v; }));
        addNumber(geo, tr("Position Y (N)"), a.position.y, d, edit([](Entity& x, double v) { static_cast<AttributeDefinition&>(x).position.y = v; }));
        break;
    }
    case EntityType::BlockReference: {
        const auto& r = static_cast<const BlockReference&>(e);
        QTreeWidgetItem* misc = addCategory(tr("Block"));
        addReadOnly(misc, tr("Name"), r.block ? r.block->name : QString());
        addNumber(geo, tr("Position X (E)"), r.position.x, d, edit([](Entity& x, double v) { static_cast<BlockReference&>(x).position.x = v; }));
        addNumber(geo, tr("Position Y (N)"), r.position.y, d, edit([](Entity& x, double v) { static_cast<BlockReference&>(x).position.y = v; }));
        addNumber(misc, tr("Scale X"), r.scaleX, d, [this](double v) {
            if (v == 0.0)
                return false;
            modifySelection(tr("Properties"), [v](Entity& x) { static_cast<BlockReference&>(x).scaleX = v; });
            return true;
        });
        addNumber(misc, tr("Scale Y"), r.scaleY, d, [this](double v) {
            if (v == 0.0)
                return false;
            modifySelection(tr("Properties"), [v](Entity& x) { static_cast<BlockReference&>(x).scaleY = v; });
            return true;
        });
        addNumber(misc, tr("Rotation"), toDegrees(r.rotation), 4, edit([](Entity& x, double v) { static_cast<BlockReference&>(x).rotation = normalizeAngle(toRadians(v)); }));
        if (r.block) {
            const auto defs = r.block->attributeDefinitions();
            if (!defs.empty()) {
                QTreeWidgetItem* attrs = addCategory(tr("Attributes"));
                for (const AttributeDefinition* a : defs) {
                    if (a->constant) {
                        addReadOnly(attrs, a->tag, a->defaultValue);
                        continue;
                    }
                    const QString tag = a->tag;
                    addEdit(attrs, tag, r.attributeValue(*a), [this, tag](const QString& s) {
                        modifySelection(tr("Edit attribute"), [&](Entity& x) { static_cast<BlockReference&>(x).setAttributeValue(tag, s); });
                        return true;
                    });
                }
            }
        }
        if (const std::optional<PathArrayParams> ap = PathArrayParams::parse(r.xinfo)) {
            // Matriz no caminho associativa (como a seção "Array" do AutoCAD).
            QTreeWidgetItem* arr = addCategory(tr("Array"));
            addReadOnly(arr, tr("Type"), tr("Path"));
            addReadOnly(arr, tr("Associative"), tr("Yes"));
            auto setParams = [this](const std::function<void(PathArrayParams&)>& change) {
                modifySelection(tr("Edit array"), [&](Entity& x) {
                    if (std::optional<PathArrayParams> p = PathArrayParams::parse(x.xinfo)) {
                        change(*p);
                        x.xinfo = p->toString();
                    }
                });
            };
            double step = ap->spacing, length = 0.0;
            if (const EntityPtr pathEntity = findArrayPath(*m_doc, ap->key, r.space)) {
                const PathSamples path = samplePath(*pathEntity);
                step = ap->step(path);
                length = path.length();
            }
            addCombo(arr, tr("Method"), {tr("Divide"), tr("Measure")}, ap->divide ? 0 : 1, [setParams, step](int i) {
                setParams([i, step](PathArrayParams& p) {
                    if (i == 1 && p.divide && step > 0.0)
                        p.spacing = step; // continua igual, agora medido
                    p.divide = i == 0;
                });
            });
            addNumber(arr, tr("Items"), ap->count, 0, [setParams](double v) {
                if (v < 1.0)
                    return false;
                setParams([v](PathArrayParams& p) { p.count = std::clamp(int(std::lround(v)), 1, 10000); });
                return true;
            });
            addNumber(arr, tr("Item spacing"), step, d, [setParams](double v) {
                if (v <= 0.0)
                    return false;
                setParams([v](PathArrayParams& p) {
                    p.spacing = v;
                    p.divide = false;
                });
                return true;
            });
            addCombo(arr, tr("Align items"), {tr("Yes"), tr("No")}, ap->align ? 0 : 1, [setParams](int i) {
                setParams([i](PathArrayParams& p) { p.align = i == 0; });
            });
            addReadOnly(arr, tr("Path length"), QLocale().toString(length, 'f', d));
        }
        if (r.block && r.block->isDynamic()) {
            // Bloco dinâmico: valores dos parâmetros (como a seção "Custom" do AutoCAD).
            QTreeWidgetItem* custom = addCategory(tr("Custom"));
            const BlockDefPtr def = r.block;
            for (const BlockParameter& p : def->parameters) {
                const QString pname = p.name;
                const DynValue v = r.value(p);
                auto setValue = [this, def, pname](const std::function<void(DynValue&, const BlockParameter&)>& change) {
                    modifySelection(tr("Change block parameter"), [&](Entity& x) {
                        auto& ref = static_cast<BlockReference&>(x);
                        if (!ref.block || ref.block != def)
                            return;
                        const BlockParameter* bp = ref.block->parameter(pname);
                        if (!bp)
                            return;
                        DynValue nv = ref.value(*bp);
                        change(nv, *bp);
                        ref.setValue(*bp, nv);
                    });
                };
                switch (p.kind) {
                case BlockParameter::Kind::Linear:
                case BlockParameter::Kind::Rotation:
                    addNumber(custom, p.displayName(), v.a, p.kind == BlockParameter::Kind::Rotation ? 4 : d, [setValue](double x) {
                        setValue([x](DynValue& nv, const BlockParameter& bp) { nv.a = bp.constrain(x); });
                        return true;
                    });
                    break;
                case BlockParameter::Kind::Polar:
                    addNumber(custom, p.displayName() + tr(" distance"), v.a, d, [setValue](double x) {
                        setValue([x](DynValue& nv, const BlockParameter& bp) { nv.a = bp.constrain(x); });
                        return true;
                    });
                    addNumber(custom, p.displayName() + tr(" angle"), v.b, 4, [setValue](double x) {
                        setValue([x](DynValue& nv, const BlockParameter&) { nv.b = x; });
                        return true;
                    });
                    break;
                case BlockParameter::Kind::XY:
                case BlockParameter::Kind::Point:
                    addNumber(custom, p.displayName() + QStringLiteral(" X"), v.a, d, [setValue](double x) {
                        setValue([x](DynValue& nv, const BlockParameter&) { nv.a = x; });
                        return true;
                    });
                    addNumber(custom, p.displayName() + QStringLiteral(" Y"), v.b, d, [setValue](double y) {
                        setValue([y](DynValue& nv, const BlockParameter&) { nv.b = y; });
                        return true;
                    });
                    break;
                case BlockParameter::Kind::Flip:
                    addCombo(custom, p.displayName(), {tr("Not flipped"), tr("Flipped")}, v.a != 0.0 ? 1 : 0, [setValue](int i) {
                        setValue([i](DynValue& nv, const BlockParameter&) { nv.a = i; });
                    });
                    break;
                case BlockParameter::Kind::Visibility: {
                    const QStringList states = p.states;
                    addCombo(custom, p.displayName(), states, std::max(0, int(states.indexOf(v.state))), [setValue, states](int i) {
                        setValue([&](DynValue& nv, const BlockParameter&) { nv.state = states.value(i); });
                    });
                    break;
                }
                }
            }
        }
        break;
    }
    case EntityType::BlockParameter: {
        const auto& pe = static_cast<const BlockParameterEntity&>(e);
        const BlockParameter& p = pe.param;
        QTreeWidgetItem* cat = addCategory(tr("Parameter"));
        addReadOnly(cat, tr("Type"), blockParameterKindName(p.kind));
        addEdit(cat, tr("Name"), p.name, [this, oldName = p.name](const QString& s) {
            if (s.trimmed().isEmpty())
                return false;
            const QString newName = s.trimmed();
            modifySelection(tr("Properties"), [&](Entity& x) { static_cast<BlockParameterEntity&>(x).param.name = newName; });
            // As ações que usam o parâmetro acompanham o novo nome.
            std::vector<std::pair<quint64, EntityPtr>> actions;
            for (const auto& [id, ent] : m_doc->entities())
                if (ent->type() == EntityType::BlockAction
                    && static_cast<const BlockActionEntity&>(*ent).action.parameter.compare(oldName, Qt::CaseInsensitive) == 0) {
                    auto copy = std::static_pointer_cast<BlockActionEntity>(ent->clone());
                    copy->action.parameter = newName;
                    actions.push_back({id, copy});
                }
            if (!actions.empty())
                m_doc->replaceEntities(actions, tr("Properties"));
            return true;
        });
        addEdit(cat, tr("Label"), p.label, [this](const QString& s) {
            modifySelection(tr("Properties"), [&](Entity& x) { static_cast<BlockParameterEntity&>(x).param.label = s; });
            return true;
        });
        if (p.kind == BlockParameter::Kind::Linear || p.kind == BlockParameter::Kind::Polar
            || p.kind == BlockParameter::Kind::Rotation) {
            if (p.kind == BlockParameter::Kind::Rotation)
                addReadOnly(cat, tr("Default angle"), QLocale().toString(p.defaultAngle(), 'f', 4));
            else
                addReadOnly(cat, tr("Default distance"), QLocale().toString(p.defaultDistance(), 'f', d));
            QTreeWidgetItem* values = addCategory(tr("Value Set"));
            addNumber(values, tr("Minimum"), p.minValue, d, edit([](Entity& x, double v) { static_cast<BlockParameterEntity&>(x).param.minValue = v; }));
            addNumber(values, tr("Maximum"), p.maxValue, d, edit([](Entity& x, double v) { static_cast<BlockParameterEntity&>(x).param.maxValue = v; }));
            addNumber(values, tr("Increment"), p.increment, d, [this](double v) {
                if (v < 0.0)
                    return false;
                modifySelection(tr("Properties"), [v](Entity& x) { static_cast<BlockParameterEntity&>(x).param.increment = v; });
                return true;
            });
            QStringList list;
            for (double v : p.list)
                list << QLocale::c().toString(v, 'g', 12);
            addEdit(values, tr("Value list"), list.join(QStringLiteral("; ")), [this](const QString& s) {
                std::vector<double> out;
                for (QString part : s.split(QLatin1Char(';'), Qt::SkipEmptyParts)) {
                    part = part.trimmed().replace(QLatin1Char(','), QLatin1Char('.'));
                    bool ok = false;
                    const double v = part.toDouble(&ok);
                    if (!ok)
                        return false;
                    out.push_back(v);
                }
                std::sort(out.begin(), out.end());
                modifySelection(tr("Properties"), [&](Entity& x) { static_cast<BlockParameterEntity&>(x).param.list = out; });
                return true;
            });
        }
        if (p.kind == BlockParameter::Kind::Visibility)
            addReadOnly(cat, tr("States"), p.states.join(QStringLiteral(", ")));
        break;
    }
    case EntityType::BlockAction: {
        const auto& ae = static_cast<const BlockActionEntity&>(e);
        QTreeWidgetItem* cat = addCategory(tr("Action"));
        addReadOnly(cat, tr("Type"), blockActionKindName(ae.action.kind));
        addEdit(cat, tr("Name"), ae.action.name, [this](const QString& s) {
            if (s.trimmed().isEmpty())
                return false;
            const QString n = s.trimmed();
            modifySelection(tr("Properties"), [&](Entity& x) { static_cast<BlockActionEntity&>(x).action.name = n; });
            return true;
        });
        addReadOnly(cat, tr("Parameter"), ae.action.parameter);
        addReadOnly(cat, tr("Objects"), QString::number(ae.selection.size()));
        if (ae.action.kind == BlockAction::Kind::Array) {
            addNumber(cat, tr("Column spacing"), ae.action.columnSpacing, d, [this](double v) {
                if (v <= 0.0)
                    return false;
                modifySelection(tr("Properties"), [v](Entity& x) { static_cast<BlockActionEntity&>(x).action.columnSpacing = v; });
                return true;
            });
            addNumber(cat, tr("Row spacing"), ae.action.rowSpacing, d, [this](double v) {
                if (v <= 0.0)
                    return false;
                modifySelection(tr("Properties"), [v](Entity& x) { static_cast<BlockActionEntity&>(x).action.rowSpacing = v; });
                return true;
            });
        }
        break;
    }
    }
}

void PropertiesPanel::addColorCombo(QTreeWidgetItem* category, const QString& label, const Color& current,
                                    const std::function<void(const Color&)>& onPicked)
{
    std::vector<Color> colors = {Color::byLayer(), Color::byBlock()};
    for (int i : kNamedColors)
        colors.push_back(Color::fromIndex(i));
    bool listed = false;
    for (const Color& c : colors)
        listed |= c == current;
    if (!listed)
        colors.push_back(current);
    QStringList names;
    std::vector<QIcon> icons;
    int cur = 0;
    for (const Color& c : colors) {
        if (c == current)
            cur = int(names.size());
        names << c.displayName();
        const bool real = c.kind == Color::Kind::Index || c.kind == Color::Kind::True;
        icons.push_back(real ? colorSwatch(c.toQColor()) : QIcon());
    }
    names << tr("Select Color...");
    addCombo(category, label, names, cur,
             [this, colors, current, onPicked](int index) {
                 Color chosen = current;
                 if (index < int(colors.size()))
                     chosen = colors[size_t(index)];
                 else if (!ColorDialog::choose(chosen, true, this))
                     return;
                 onPicked(chosen);
             },
             icons);
}

void PropertiesPanel::addWeightCombo(QTreeWidgetItem* category, const QString& label, int current,
                                     const std::function<void(int)>& onPicked)
{
    std::vector<int> values = {kLineweightByLayer, kLineweightByBlock, kLineweightDefault};
    values.insert(values.end(), standardLineweights().begin(), standardLineweights().end());
    QStringList names;
    int cur = 0;
    for (int v : values) {
        if (v == current)
            cur = int(names.size());
        names << lineweightName(v);
    }
    addCombo(category, label, names, cur, [values, onPicked](int index) { onPicked(values[size_t(index)]); });
}

// Cota: os mesmos grupos do AutoCAD (Misc, Lines & Arrows, Text, Fit, Primary Units,
// Alternate Units, Tolerances). Cada mudança vale só para as cotas selecionadas.
void PropertiesPanel::addDimension(const DimensionEntity& dm, int d)
{
    const DimStyle& st = dm.style;
    auto setStyle = [this](std::function<void(DimStyle&)> f) {
        modifySelection(tr("Properties"), [f](Entity& x) {
            if (x.type() == EntityType::Dimension)
                f(static_cast<DimensionEntity&>(x).style);
        });
    };
    auto onOff = [this, setStyle](QTreeWidgetItem* cat, const QString& label, bool value, bool DimStyle::*field) {
        addCombo(cat, label, {tr("Off"), tr("On")}, value ? 1 : 0, [setStyle, field](int i) { setStyle([=](DimStyle& s) { s.*field = i == 1; }); });
    };
    auto yesNo = [this, setStyle](QTreeWidgetItem* cat, const QString& label, bool value, bool DimStyle::*field) {
        addCombo(cat, label, {tr("No"), tr("Yes")}, value ? 1 : 0, [setStyle, field](int i) { setStyle([=](DimStyle& s) { s.*field = i == 1; }); });
    };
    auto number = [this, setStyle](QTreeWidgetItem* cat, const QString& label, double value, int decs, double DimStyle::*field,
                                   double minValue = 0.0) {
        addNumber(cat, label, value, decs, [setStyle, field, minValue](double v) {
            if (v < minValue)
                return false;
            setStyle([=](DimStyle& s) { s.*field = v; });
            return true;
        });
    };
    auto choice = [this, setStyle](QTreeWidgetItem* cat, const QString& label, const QStringList& items, int value, int DimStyle::*field,
                                   int base = 0) {
        addCombo(cat, label, items, std::clamp(value - base, 0, int(items.size()) - 1),
                 [setStyle, field, base](int i) { setStyle([=](DimStyle& s) { s.*field = i + base; }); });
    };
    auto precision = [](int fmt) {
        QStringList out;
        for (int i = 0; i <= 8; ++i) {
            if (fmt == 4 || fmt == 5)
                out << (i == 0 ? QStringLiteral("0") : QStringLiteral("1/%1").arg(1 << i));
            else
                out << (i == 0 ? QStringLiteral("0") : QStringLiteral("0.") + QString(i, QLatin1Char('0')));
        }
        return out;
    };
    const QStringList unitNames = {tr("Scientific"), tr("Decimal"), tr("Engineering"), tr("Architectural"), tr("Fractional"),
                                   tr("Windows Desktop")};
    const bool angular = dm.isAngular();

    // Misc
    QTreeWidgetItem* misc = addCategory(tr("Misc"));
    {
        QStringList names;
        int current = 0;
        for (const DimStyle& s : m_doc->dimStyles()) {
            if (s.name.compare(st.name, Qt::CaseInsensitive) == 0)
                current = int(names.size());
            names << s.name;
        }
        addCombo(misc, tr("Dim style"), names, current, [this, names](int i) {
            const DimStyle* s = m_doc->dimStyle(names.value(i));
            if (!s)
                return;
            const DimStyle copy = *s;
            modifySelection(tr("Properties"), [this, copy](Entity& x) {
                if (x.type() == EntityType::Dimension)
                    m_doc->applyDimStyle(static_cast<DimensionEntity&>(x), copy);
            });
        });
        addReadOnly(misc, tr("Annotative"), tr("No"));
    }

    // Lines & Arrows
    QTreeWidgetItem* la = addCategory(tr("Lines & Arrows"));
    {
        const QStringList arrows = DimStyle::arrowLabels();
        const QStringList names = DimStyle::arrowNames();
        const int a1 = std::max(0, int(names.indexOf(st.arrow.toUpper())));
        const int a2 = st.separateArrows ? std::max(0, int(names.indexOf(st.arrow2.toUpper()))) : a1;
        addCombo(la, tr("Arrow 1"), arrows, a1, [setStyle, names](int i) {
            const QString n = names.value(i);
            setStyle([n](DimStyle& s) {
                if (!s.separateArrows) {
                    s.arrow2 = s.arrow;
                }
                s.arrow = n;
                s.separateArrows = s.arrow.compare(s.arrow2, Qt::CaseInsensitive) != 0;
            });
        });
        addCombo(la, tr("Arrow 2"), arrows, a2, [setStyle, names](int i) {
            const QString n = names.value(i);
            setStyle([n](DimStyle& s) {
                s.arrow2 = n;
                s.separateArrows = s.arrow.compare(n, Qt::CaseInsensitive) != 0;
            });
        });
        number(la, tr("Arrow size"), st.arrowSize, d, &DimStyle::arrowSize);
        if (dm.kind == DimensionEntity::Kind::Radius || dm.kind == DimensionEntity::Kind::Diameter) {
            addCombo(la, tr("Center mark"), {tr("None"), tr("Mark")}, st.centerMark > 0 ? 1 : 0, [setStyle](int i) {
                setStyle([i](DimStyle& s) { s.centerMark = i == 1 ? (s.centerMark > 0 ? s.centerMark : s.arrowSize) : 0.0; });
            });
            number(la, tr("Center mark size"), st.centerMark, d, &DimStyle::centerMark);
        }
        addWeightCombo(la, tr("Dim line lineweight"), st.dimLineWeight, [setStyle](int v) { setStyle([v](DimStyle& s) { s.dimLineWeight = v; }); });
        addWeightCombo(la, tr("Ext line lineweight"), st.extLineWeight, [setStyle](int v) { setStyle([v](DimStyle& s) { s.extLineWeight = v; }); });
        addCombo(la, tr("Dim line 1"), {tr("Off"), tr("On")}, st.suppressDim1 ? 0 : 1, [setStyle](int i) { setStyle([i](DimStyle& s) { s.suppressDim1 = i == 0; }); });
        addCombo(la, tr("Dim line 2"), {tr("Off"), tr("On")}, st.suppressDim2 ? 0 : 1, [setStyle](int i) { setStyle([i](DimStyle& s) { s.suppressDim2 = i == 0; }); });
        addColorCombo(la, tr("Dim line color"), st.dimLineColor, [setStyle](const Color& c) { setStyle([c](DimStyle& s) { s.dimLineColor = c; }); });
        addReadOnly(la, tr("Dim line linetype"), tr("ByBlock"));
        number(la, tr("Dim line ext"), st.dimLineExt, d, &DimStyle::dimLineExt);
        addReadOnly(la, tr("Ext line 1 linetype"), tr("ByBlock"));
        addReadOnly(la, tr("Ext line 2 linetype"), tr("ByBlock"));
        addCombo(la, tr("Ext line 1"), {tr("Off"), tr("On")}, st.suppressExt1 ? 0 : 1, [setStyle](int i) { setStyle([i](DimStyle& s) { s.suppressExt1 = i == 0; }); });
        addCombo(la, tr("Ext line 2"), {tr("Off"), tr("On")}, st.suppressExt2 ? 0 : 1, [setStyle](int i) { setStyle([i](DimStyle& s) { s.suppressExt2 = i == 0; }); });
        onOff(la, tr("Ext line fixed"), st.extFixed, &DimStyle::extFixed);
        number(la, tr("Ext line fixed length"), st.extFixedLength, d, &DimStyle::extFixedLength);
        addColorCombo(la, tr("Ext line color"), st.extLineColor, [setStyle](const Color& c) { setStyle([c](DimStyle& s) { s.extLineColor = c; }); });
        number(la, tr("Ext line ext"), st.extBeyond, d, &DimStyle::extBeyond);
        number(la, tr("Ext line offset"), st.extOffset, d, &DimStyle::extOffset);
    }

    // Text
    QTreeWidgetItem* txt = addCategory(tr("Text"));
    {
        addCombo(txt, tr("Fill color"), {tr("None"), tr("Background"), tr("ByBlock"), tr("ByLayer"), tr("Red"), tr("Yellow"),
                                         tr("Green"), tr("Cyan"), tr("Blue"), tr("Magenta"), tr("White")},
                 st.fillMode == 0 ? 0 : st.fillMode == 1 ? 1 : st.fillColor.isByBlock() ? 2 : st.fillColor.isByLayer() ? 3
                     : (st.fillColor.kind == Color::Kind::Index && st.fillColor.index >= 1 && st.fillColor.index <= 7) ? 3 + st.fillColor.index : 0,
                 [setStyle](int i) {
                     setStyle([i](DimStyle& s) {
                         s.fillMode = i == 0 ? 0 : i == 1 ? 1 : 2;
                         if (i == 2)
                             s.fillColor = Color::byBlock();
                         else if (i == 3)
                             s.fillColor = Color::byLayer();
                         else if (i >= 4)
                             s.fillColor = Color::fromIndex(i - 3);
                     });
                 });
        if (!angular)
            choice(txt, tr("Fractional type"), {tr("Horizontal"), tr("Diagonal"), tr("Not stacked")}, st.fractionFormat, &DimStyle::fractionFormat);
        addColorCombo(txt, tr("Text color"), st.textColor, [setStyle](const Color& c) { setStyle([c](DimStyle& s) { s.textColor = c; }); });
        number(txt, tr("Text height"), st.textHeight, d, &DimStyle::textHeight, 1e-9);
        number(txt, tr("Text offset"), st.textGap, d, &DimStyle::textGap);
        addCombo(txt, tr("Text outside align"), {tr("Off"), tr("On")}, st.textHorizontal ? 1 : 0,
                 [setStyle](int i) { setStyle([i](DimStyle& s) { s.textHorizontal = i == 1; }); });
        choice(txt, tr("Text pos hor"), {tr("Centered"), tr("At Ext Line 1"), tr("At Ext Line 2"), tr("Over Ext Line 1"), tr("Over Ext Line 2")},
               st.textJust, &DimStyle::textJust);
        choice(txt, tr("Text pos vert"), {tr("Centered"), tr("Above"), tr("Outside"), tr("JIS"), tr("Below")}, st.textVertical, &DimStyle::textVertical);
        {
            QStringList names;
            int current = 0;
            for (const TextStyle& ts : m_doc->textStyles()) {
                if (ts.name.compare(st.textStyle, Qt::CaseInsensitive) == 0)
                    current = int(names.size());
                names << ts.name;
            }
            addCombo(txt, tr("Text style"), names, current, [setStyle, names](int i) {
                const QString n = names.value(i);
                setStyle([n](DimStyle& s) { s.textStyle = n; });
            });
        }
        addCombo(txt, tr("Text inside align"), {tr("Off"), tr("On")}, st.textHorizontal ? 1 : 0,
                 [setStyle](int i) { setStyle([i](DimStyle& s) { s.textHorizontal = i == 1; }); });
        const WorldPoint tc = dm.textCenter();
        addNumber(txt, tr("Text position X"), tc.x, d, [this](double v) {
            modifySelection(tr("Properties"), [v](Entity& x) {
                auto& dd = static_cast<DimensionEntity&>(x);
                dd.setTextCenter({v, dd.textCenter().y});
            });
            return true;
        });
        addNumber(txt, tr("Text position Y"), tc.y, d, [this](double v) {
            modifySelection(tr("Properties"), [v](Entity& x) {
                auto& dd = static_cast<DimensionEntity&>(x);
                dd.setTextCenter({dd.textCenter().x, v});
            });
            return true;
        });
        addNumber(txt, tr("Text rotation"), dm.hasTextAngle ? dm.textAngle * 180.0 / kPi : 0.0, 4, [this](double v) {
            modifySelection(tr("Properties"), [v](Entity& x) {
                auto& dd = static_cast<DimensionEntity&>(x);
                dd.hasTextAngle = std::abs(v) > 1e-12;
                dd.textAngle = v * kPi / 180.0;
            });
            return true;
        });
        choice(txt, tr("Text view direction"), {tr("Left-to-Right"), tr("Right-to-Left")}, st.textDirection, &DimStyle::textDirection);
        addReadOnly(txt, tr("Measurement"), angular ? st.formatAngle(dm.measurement())
                                                   : QLocale().toString(dm.measurement(), 'f', std::max(d, st.decimals)));
        addEdit(txt, tr("Text override"), dm.text, [this](const QString& s) {
            modifySelection(tr("Properties"), [s](Entity& x) { static_cast<DimensionEntity&>(x).text = s; });
            return true;
        });
    }

    // Fit
    QTreeWidgetItem* fit = addCategory(tr("Fit"));
    {
        onOff(fit, tr("Dim line forced"), st.dimLineForced, &DimStyle::dimLineForced);
        onOff(fit, tr("Dim line inside"), st.dimLineInside, &DimStyle::dimLineInside);
        number(fit, tr("Dim scale overall"), st.overallScale, 4, &DimStyle::overallScale, 1e-9);
        choice(fit, tr("Fit"), {tr("Both text and arrows"), tr("Arrows first"), tr("Text first"), tr("Best fit")}, st.fit, &DimStyle::fit);
        onOff(fit, tr("Text inside"), st.textInside, &DimStyle::textInside);
        choice(fit, tr("Text movement"), {tr("Keep dim line with text"), tr("Move text, add leader"), tr("Move text, no leader")},
               st.textMovement, &DimStyle::textMovement);
    }

    // Primary Units
    QTreeWidgetItem* pu = addCategory(tr("Primary Units"));
    if (angular) {
        choice(pu, tr("Angle format"), {tr("Decimal Degrees"), tr("Degrees Minutes Seconds"), tr("Gradians"), tr("Radians"), tr("Surveyor's Units")},
               st.angularFormat, &DimStyle::angularFormat);
        choice(pu, tr("Precision"), precision(2), st.angularDecimals, &DimStyle::angularDecimals);
        yesNo(pu, tr("Suppress leading zeros"), st.angSuppressLeading, &DimStyle::angSuppressLeading);
        yesNo(pu, tr("Suppress trailing zeros"), st.angSuppressTrailing, &DimStyle::angSuppressTrailing);
    } else {
        addEdit(pu, tr("Decimal separator"), QString(st.decimalSeparator), [setStyle](const QString& t) {
            if (t.size() != 1)
                return false;
            const QChar c = t.front();
            setStyle([c](DimStyle& s) { s.decimalSeparator = c; });
            return true;
        });
        addEdit(pu, tr("Dim prefix"), st.prefix, [setStyle](const QString& t) {
            setStyle([t](DimStyle& s) { s.prefix = t; });
            return true;
        });
        addEdit(pu, tr("Dim suffix"), st.suffix, [setStyle](const QString& t) {
            setStyle([t](DimStyle& s) { s.suffix = t; });
            return true;
        });
        addReadOnly(pu, tr("Dim sub-units suffix"), QString());
        number(pu, tr("Dim roundoff"), st.roundOff, 4, &DimStyle::roundOff);
        number(pu, tr("Dim scale linear"), st.linearFactor, 4, &DimStyle::linearFactor, 1e-9);
        addReadOnly(pu, tr("Dim sub-units scale"), QLocale().toString(100.0, 'f', 3));
        choice(pu, tr("Dim units"), unitNames, st.unitFormat, &DimStyle::unitFormat, 1);
        yesNo(pu, tr("Suppress leading zeros"), st.suppressLeadingZeros, &DimStyle::suppressLeadingZeros);
        yesNo(pu, tr("Suppress trailing zeros"), st.suppressTrailingZeros, &DimStyle::suppressTrailingZeros);
        addCombo(pu, tr("Suppress zero feet"), {tr("No"), tr("Yes")}, (st.zeroFeetInches == 0 || st.zeroFeetInches == 3) ? 1 : 0, [setStyle](int i) {
            setStyle([i](DimStyle& s) {
                const bool inchShown = s.zeroFeetInches == 1 || s.zeroFeetInches == 3;
                s.zeroFeetInches = i == 1 ? (inchShown ? 3 : 0) : (inchShown ? 1 : 2);
            });
        });
        addCombo(pu, tr("Suppress zero inches"), {tr("No"), tr("Yes")}, (st.zeroFeetInches == 0 || st.zeroFeetInches == 2) ? 1 : 0, [setStyle](int i) {
            setStyle([i](DimStyle& s) {
                const bool feetShown = s.zeroFeetInches == 1 || s.zeroFeetInches == 2;
                s.zeroFeetInches = i == 1 ? (feetShown ? 2 : 0) : (feetShown ? 1 : 3);
            });
        });
        choice(pu, tr("Precision"), precision(st.unitFormat), st.decimals, &DimStyle::decimals);
    }

    // Alternate Units
    QTreeWidgetItem* au = addCategory(tr("Alternate Units"));
    {
        onOff(au, tr("Alt enabled"), st.altEnabled, &DimStyle::altEnabled);
        choice(au, tr("Alt format"), unitNames, st.altFormat, &DimStyle::altFormat, 1);
        choice(au, tr("Alt precision"), precision(st.altFormat), st.altDecimals, &DimStyle::altDecimals);
        number(au, tr("Alt round"), st.altRound, 4, &DimStyle::altRound);
        number(au, tr("Alt scale factor"), st.altScale, 4, &DimStyle::altScale, 1e-12);
        addReadOnly(au, tr("Alt sub-units scale"), QLocale().toString(100.0, 'f', 3));
        yesNo(au, tr("Alt suppress leading zeros"), st.altSuppressLeading, &DimStyle::altSuppressLeading);
        yesNo(au, tr("Alt suppress trailing zeros"), st.altSuppressTrailing, &DimStyle::altSuppressTrailing);
        addEdit(au, tr("Alt prefix"), st.altPrefix, [setStyle](const QString& t) {
            setStyle([t](DimStyle& s) { s.altPrefix = t; });
            return true;
        });
        addEdit(au, tr("Alt suffix"), st.altSuffix, [setStyle](const QString& t) {
            setStyle([t](DimStyle& s) { s.altSuffix = t; });
            return true;
        });
        addCombo(au, tr("Alt placement"), {tr("After primary value"), tr("Below primary value")}, st.altBelow ? 1 : 0,
                 [setStyle](int i) { setStyle([i](DimStyle& s) { s.altBelow = i == 1; }); });
    }

    // Tolerances
    QTreeWidgetItem* tol = addCategory(tr("Tolerances"));
    {
        choice(tol, tr("Tolerance alignment"), {tr("Operational Symbols"), tr("Decimal Separators")}, st.tolAlign, &DimStyle::tolAlign);
        choice(tol, tr("Tolerance display"), {tr("None"), tr("Symmetrical"), tr("Deviation"), tr("Limits"), tr("Basic")}, st.tolDisplay,
               &DimStyle::tolDisplay);
        number(tol, tr("Tolerance limit lower"), st.tolLower, 4, &DimStyle::tolLower, -1e300);
        number(tol, tr("Tolerance limit upper"), st.tolUpper, 4, &DimStyle::tolUpper, -1e300);
        choice(tol, tr("Tolerance pos vert"), {tr("Bottom"), tr("Middle"), tr("Top")}, st.tolVertical, &DimStyle::tolVertical);
        choice(tol, tr("Tolerance precision"), precision(st.unitFormat), st.tolDecimals, &DimStyle::tolDecimals);
        yesNo(tol, tr("Tolerance suppress leading zeros"), st.tolSuppressLeading, &DimStyle::tolSuppressLeading);
        yesNo(tol, tr("Tolerance suppress trailing zeros"), st.tolSuppressTrailing, &DimStyle::tolSuppressTrailing);
        number(tol, tr("Tolerance text height"), st.tolScale, 4, &DimStyle::tolScale, 1e-9);
        choice(tol, tr("Alt tolerance precision"), precision(st.altFormat), st.altTolDecimals, &DimStyle::altTolDecimals);
        yesNo(tol, tr("Alt tolerance suppress leading zeros"), st.altTolSuppressLeading, &DimStyle::altTolSuppressLeading);
        yesNo(tol, tr("Alt tolerance suppress trailing zeros"), st.altTolSuppressTrailing, &DimStyle::altTolSuppressTrailing);
    }
}
