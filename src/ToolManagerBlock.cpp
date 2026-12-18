// Ferramentas do Editor de blocos (BEDIT): parâmetros, ações, visibilidade e
// ponto base dos blocos dinâmicos, como no AutoCAD.
#include "ToolManager.h"

#include "Document.h"

#include <QLocale>

#include <cmath>

namespace {

bool number(const QString& text, double& value)
{
    bool ok = false;
    value = QLocale::c().toDouble(QString(text.trimmed()).replace(QLatin1Char(','), QLatin1Char('.')), &ok);
    return ok;
}

bool isWord(const QString& upper, std::initializer_list<const char*> words)
{
    for (const char* w : words)
        if (upper == QString::fromUtf8(w))
            return true;
    return false;
}

QString fmt(double v) { return QLocale().toString(v, 'f', 4); }

bool twoPoints(BlockParameter::Kind k)
{
    return k != BlockParameter::Kind::Point && k != BlockParameter::Kind::Visibility;
}

// Ações que cada parâmetro aceita (como no AutoCAD).
bool actionFits(BlockAction::Kind a, BlockParameter::Kind p)
{
    using A = BlockAction::Kind;
    using P = BlockParameter::Kind;
    switch (a) {
    case A::Move:
    case A::Stretch: return p == P::Point || p == P::Linear || p == P::Polar || p == P::XY;
    case A::Scale:
    case A::Array: return p == P::Linear || p == P::Polar || p == P::XY;
    case A::Rotate: return p == P::Rotation;
    case A::Flip: return p == P::Flip;
    }
    return false;
}

} // namespace

QString ToolManager::uniqueEditorName(const QString& prefix) const
{
    for (int n = 1;; ++n) {
        const QString name = prefix + QString::number(n);
        bool used = false;
        for (const auto& [id, e] : m_doc->entities()) {
            if (e->space != kBlockEditorSpace)
                continue;
            if (e->type() == EntityType::BlockParameter
                && static_cast<const BlockParameterEntity&>(*e).param.name.compare(name, Qt::CaseInsensitive) == 0)
                used = true;
            if (e->type() == EntityType::BlockAction
                && static_cast<const BlockActionEntity&>(*e).action.name.compare(name, Qt::CaseInsensitive) == 0)
                used = true;
        }
        if (!used)
            return name;
    }
}

bool ToolManager::blockBegin()
{
    switch (m_tool) {
    case Tool::BParameter:
    case Tool::BAction:
    case Tool::BVisHide:
    case Tool::BVisShow:
    case Tool::BBase:
        break;
    default:
        return false;
    }
    if (!m_doc->inBlockEditor()) {
        emit message(tr("This command works inside the Block Editor. Open a block with BEDIT first."));
        m_tool = Tool::None;
        m_selecting = false;
        return true;
    }
    if (m_tool == Tool::BParameter && m_paramKindSet && m_paramKind == BlockParameter::Kind::Visibility
        && m_doc->visibilityParameterId()) {
        emit message(tr("The block already has a visibility parameter. Use the visibility states."));
        m_tool = Tool::None;
        return true;
    }
    if (m_tool == Tool::BAction) {
        m_actionParam = 0;
        m_step = m_actionKindSet ? 1 : 0;
    }
    if ((m_tool == Tool::BVisHide || m_tool == Tool::BVisShow) && !m_doc->visibilityParameterId()) {
        emit message(tr("Add a visibility parameter first (Parameters > Visibility)."));
        m_tool = Tool::None;
        m_selecting = false;
        return true;
    }
    return true;
}

bool ToolManager::blockPrompt(QString& text) const
{
    switch (m_tool) {
    case Tool::BParameter:
        if (!m_paramKindSet) {
            text = tr("Enter parameter type [Point/Linear/Polar/XY/Rotation/Flip/Visibility] <Linear>:");
            return true;
        }
        switch (m_paramKind) {
        case BlockParameter::Kind::Point:
        case BlockParameter::Kind::Visibility:
            text = tr("Specify parameter location:");
            break;
        case BlockParameter::Kind::Rotation:
            text = m_step == 0 ? tr("Specify base point:") : tr("Specify radius of parameter (point at the default angle):");
            break;
        case BlockParameter::Kind::Flip:
            text = m_step == 0 ? tr("Specify base point of reflection line:") : tr("Specify endpoint of reflection line:");
            break;
        case BlockParameter::Kind::XY:
            text = m_step == 0 ? tr("Specify base point:") : tr("Specify opposite corner:");
            break;
        default:
            text = m_step == 0 ? tr("Specify start point:") : tr("Specify endpoint:");
            break;
        }
        return true;
    case Tool::BAction:
        switch (m_step) {
        case 0: text = tr("Enter action type [Move/Stretch/Scale/Rotate/Flip/Array] <Move>:"); break;
        case 1: text = tr("Select parameter for the %1 action:").arg(blockActionKindName(m_actionKind)); break;
        case 2: text = tr("Specify first corner of stretch frame:"); break;
        case 3: text = tr("Specify opposite corner:"); break;
        case 4: text = tr("Enter the distance between columns <%1>:").arg(fmt(m_actionColumnSpacing)); break;
        default: text = tr("Enter the distance between rows <%1>:").arg(fmt(m_actionRowSpacing)); break;
        }
        return true;
    case Tool::BBase:
        text = tr("Specify the base point of the block:");
        return true;
    case Tool::BVisHide:
    case Tool::BVisShow:
        text = tr("Select objects:");
        return true;
    default:
        return false;
    }
}

bool ToolManager::blockInput(const QString& text, const QString& upper)
{
    double value = 0.0;
    const bool isNumber = number(text, value);
    if (m_tool == Tool::BParameter && !m_paramKindSet) {
        using K = BlockParameter::Kind;
        K kind;
        if (isWord(upper, {"P", "PO", "POINT", "PONTO"}))
            kind = K::Point;
        else if (isWord(upper, {"L", "LINEAR"}))
            kind = K::Linear;
        else if (isWord(upper, {"POL", "POLAR"}))
            kind = K::Polar;
        else if (isWord(upper, {"X", "XY"}))
            kind = K::XY;
        else if (isWord(upper, {"R", "ROTATION", "ROTACAO", "ROTAÇÃO", "GIRAR"}))
            kind = K::Rotation;
        else if (isWord(upper, {"F", "FLIP", "ESPELHAR"}))
            kind = K::Flip;
        else if (isWord(upper, {"V", "VISIBILITY", "VISIBILIDADE"}))
            kind = K::Visibility;
        else {
            emit message(tr("Unknown parameter type."));
            prompt();
            return true;
        }
        m_paramKind = kind;
        m_paramKindSet = true;
        if (kind == K::Visibility && m_doc->visibilityParameterId()) {
            emit message(tr("The block already has a visibility parameter. Use the visibility states."));
            finish();
            return true;
        }
        m_step = 0;
        prompt();
        return true;
    }
    if (m_tool == Tool::BAction) {
        if (m_step == 0) {
            using K = BlockAction::Kind;
            K kind;
            if (isWord(upper, {"M", "MOVE", "MOVER"}))
                kind = K::Move;
            else if (isWord(upper, {"S", "STRETCH", "ESTICAR"}))
                kind = K::Stretch;
            else if (isWord(upper, {"SC", "SCALE", "ESCALA"}))
                kind = K::Scale;
            else if (isWord(upper, {"R", "ROTATE", "GIRAR"}))
                kind = K::Rotate;
            else if (isWord(upper, {"F", "FLIP", "ESPELHAR"}))
                kind = K::Flip;
            else if (isWord(upper, {"A", "AR", "ARRAY", "MATRIZ"}))
                kind = K::Array;
            else {
                emit message(tr("Unknown action type."));
                prompt();
                return true;
            }
            m_actionKind = kind;
            m_actionKindSet = true;
            m_step = 1;
            prompt();
            return true;
        }
        if (m_step == 4 || m_step == 5) {
            if (!isNumber || value <= 0.0) {
                emit message(tr("The distance must be greater than zero."));
                prompt();
                return true;
            }
            if (m_step == 4)
                m_actionColumnSpacing = value;
            else
                m_actionRowSpacing = value;
            blockEnter();
            return true;
        }
    }
    return false;
}

bool ToolManager::blockEnter()
{
    if (m_tool == Tool::BParameter && !m_paramKindSet) {
        m_paramKind = BlockParameter::Kind::Linear;
        m_paramKindSet = true;
        m_step = 0;
        prompt();
        return true;
    }
    if (m_tool != Tool::BAction)
        return false;
    if (m_step == 0) {
        m_actionKind = BlockAction::Kind::Move;
        m_actionKindSet = true;
        m_step = 1;
        prompt();
        return true;
    }
    if (m_step == 4) {
        const auto* pe = static_cast<const BlockParameterEntity*>(m_doc->entity(m_actionParam).get());
        if (pe && pe->param.kind == BlockParameter::Kind::XY) {
            m_step = 5;
            prompt();
            return true;
        }
        createAction();
        return true;
    }
    if (m_step == 5) {
        createAction();
        return true;
    }
    return m_step >= 1 && m_step <= 3; // Enter sem escolher: espera
}

bool ToolManager::blockPointPicked(const WorldPoint& p)
{
    switch (m_tool) {
    case Tool::BParameter:
        if (!m_paramKindSet)
            return true;
        m_points.push_back(p);
        if (!twoPoints(m_paramKind) || m_points.size() >= 2) {
            createParameter();
        } else {
            m_step = 1;
            prompt();
        }
        return true;
    case Tool::BBase: {
        m_doc->setBlockEditorBase(p);
        emit message(tr("Base point: %1, %2").arg(fmt(p.x), fmt(p.y)));
        finish();
        return true;
    }
    case Tool::BAction:
        if (m_step == 1) {
            const quint64 id = pickAt(p);
            const EntityPtr e = id ? m_doc->entity(id) : nullptr;
            if (!e || e->type() != EntityType::BlockParameter) {
                emit message(tr("That is not a parameter. Click on a parameter of the block."));
                return true;
            }
            const auto& pe = static_cast<const BlockParameterEntity&>(*e);
            if (!actionFits(m_actionKind, pe.param.kind)) {
                emit message(tr("A %1 action cannot use a %2 parameter.")
                                 .arg(blockActionKindName(m_actionKind), blockParameterKindName(pe.param.kind)));
                return true;
            }
            m_actionParam = id;
            if (m_actionKind == BlockAction::Kind::Stretch) {
                m_step = 2;
            } else if (m_actionKind == BlockAction::Kind::Array) {
                // Espaçamento sugerido: o tamanho dos objetos escolhidos.
                Box box;
                for (quint64 sid : m_doc->selection())
                    if (const EntityPtr s = m_doc->entity(sid))
                        box.add(s->bounds(m_viewScale));
                m_actionColumnSpacing = box.valid() ? std::max(box.maxX - box.minX, 0.01) : 1.0;
                m_actionRowSpacing = box.valid() ? std::max(box.maxY - box.minY, 0.01) : 1.0;
                m_step = 4;
            } else {
                createAction();
                return true;
            }
            prompt();
            return true;
        }
        if (m_step == 2) {
            m_points = {p};
            m_step = 3;
            prompt();
            return true;
        }
        if (m_step == 3) {
            m_points.push_back(p);
            createAction();
            return true;
        }
        return true;
    default:
        return false;
    }
}

void ToolManager::blockPreview(std::vector<EntityPtr>& out) const
{
    if (m_tool == Tool::BParameter && m_paramKindSet && m_points.size() == 1 && twoPoints(m_paramKind)) {
        BlockParameter p;
        p.kind = m_paramKind;
        p.base = m_points.front();
        p.end = m_cursor;
        auto e = std::make_shared<BlockParameterEntity>(p);
        e->textHeight = m_doc->blockEditorTextHeight();
        out.push_back(e);
    }
    if (m_tool == Tool::BAction && m_step == 3 && !m_points.empty()) {
        const WorldPoint a = m_points.front(), b = m_cursor;
        out.push_back(std::make_shared<PolylineEntity>(std::vector<WorldPoint>{a, {b.x, a.y}, b, {a.x, b.y}}, true));
    }
}

void ToolManager::createParameter()
{
    BlockParameter p;
    p.kind = m_paramKind;
    p.base = m_points.front();
    p.end = m_points.size() > 1 ? m_points[1] : m_points.front();
    QString prefix;
    switch (p.kind) {
    case BlockParameter::Kind::Point: prefix = QStringLiteral("Position"); break;
    case BlockParameter::Kind::Linear: prefix = QStringLiteral("Distance"); break;
    case BlockParameter::Kind::Polar: prefix = QStringLiteral("Polar"); break;
    case BlockParameter::Kind::XY: prefix = QStringLiteral("XY"); break;
    case BlockParameter::Kind::Rotation: prefix = QStringLiteral("Angle"); break;
    case BlockParameter::Kind::Flip: prefix = QStringLiteral("Flip"); break;
    case BlockParameter::Kind::Visibility: prefix = QStringLiteral("Visibility"); break;
    }
    if (twoPoints(p.kind) && distance(p.base, p.end) <= 0.0) {
        emit message(tr("The two points must be different."));
        m_points.pop_back();
        prompt();
        return;
    }
    p.name = uniqueEditorName(prefix);
    auto e = std::make_shared<BlockParameterEntity>(p);
    e->textHeight = m_doc->blockEditorTextHeight();
    if (p.kind == BlockParameter::Kind::Visibility) {
        e->param.states = {QStringLiteral("VisibilityState0")};
        e->hiddenIds = {{}};
    }
    auto copy = std::static_pointer_cast<Entity>(e);
    copy->props = m_doc->currentProps();
    copy->props.layer = m_doc->currentLayer();
    copy->props.color = Color::fromIndex(4);
    m_doc->addEntities({copy}, tr("Parameter %1").arg(p.name));
    emit message(tr("Parameter %1 created. Now add an action to it (Actions panel or BACTION).").arg(p.name));
    finish();
}

void ToolManager::createAction()
{
    const auto pe = std::dynamic_pointer_cast<const BlockParameterEntity>(m_doc->entity(m_actionParam));
    if (!pe) {
        finish();
        return;
    }
    std::vector<quint64> selection;
    for (quint64 id : m_doc->selection()) {
        const EntityPtr e = m_doc->entity(id);
        if (e && e->space == kBlockEditorSpace && e->type() != EntityType::BlockParameter
            && e->type() != EntityType::BlockAction)
            selection.push_back(id);
    }
    if (selection.empty()) {
        emit message(tr("No objects selected for the action. Select the objects first."));
        finish();
        return;
    }
    QString prefix;
    switch (m_actionKind) {
    case BlockAction::Kind::Move: prefix = QStringLiteral("Move"); break;
    case BlockAction::Kind::Stretch: prefix = QStringLiteral("Stretch"); break;
    case BlockAction::Kind::Scale: prefix = QStringLiteral("Scale"); break;
    case BlockAction::Kind::Rotate: prefix = QStringLiteral("Rotate"); break;
    case BlockAction::Kind::Flip: prefix = QStringLiteral("Flip"); break;
    case BlockAction::Kind::Array: prefix = QStringLiteral("Array"); break;
    }
    BlockAction a;
    a.kind = m_actionKind;
    a.name = uniqueEditorName(prefix);
    a.parameter = pe->param.name;
    if (m_actionKind == BlockAction::Kind::Stretch && m_points.size() >= 2) {
        a.frameA = m_points[0];
        a.frameB = m_points[1];
    }
    a.columnSpacing = m_actionColumnSpacing > 0 ? m_actionColumnSpacing : 1.0;
    a.rowSpacing = m_actionRowSpacing > 0 ? m_actionRowSpacing : 1.0;
    // Ícone perto da alça do parâmetro.
    const double h = m_doc->blockEditorTextHeight();
    a.position = dynGripPoint(pe->param, defaultDynValue(pe->param)) + WorldPoint{h * 2.0, -h * 2.0};
    auto e = std::make_shared<BlockActionEntity>(a);
    e->textHeight = h;
    e->selection = selection;
    auto copy = std::static_pointer_cast<Entity>(e);
    copy->props = m_doc->currentProps();
    copy->props.layer = m_doc->currentLayer();
    copy->props.color = Color::fromIndex(6);
    m_doc->addEntities({copy}, tr("Action %1").arg(a.name));
    m_doc->clearSelection();
    emit message(tr("Action %1 created on %2 (%n object(s)). Save the block (BSAVE) and test it in the drawing.", nullptr,
                    int(selection.size()))
                     .arg(a.name, a.parameter));
    finish();
}

void ToolManager::applyVisibility(bool hide)
{
    const quint64 visId = m_doc->visibilityParameterId();
    const auto pe = visId ? std::dynamic_pointer_cast<const BlockParameterEntity>(m_doc->entity(visId)) : nullptr;
    if (!pe) {
        finish();
        return;
    }
    auto copy = std::static_pointer_cast<BlockParameterEntity>(pe->clone());
    const int state = m_doc->blockEditorState();
    if (int(copy->hiddenIds.size()) <= state)
        copy->hiddenIds.resize(size_t(state) + 1);
    auto& list = copy->hiddenIds[size_t(state)];
    int count = 0;
    for (quint64 id : m_doc->selection()) {
        const EntityPtr e = m_doc->entity(id);
        if (!e || e->type() == EntityType::BlockParameter || e->type() == EntityType::BlockAction)
            continue;
        const auto it = std::find(list.begin(), list.end(), id);
        if (hide && it == list.end()) {
            list.push_back(id);
            ++count;
        } else if (!hide && it != list.end()) {
            list.erase(it);
            ++count;
        }
    }
    m_doc->replaceEntities({{visId, copy}}, hide ? tr("Make Invisible") : tr("Make Visible"));
    m_doc->clearSelection();
    const QString stateName = copy->param.states.value(state);
    emit message(hide ? tr("%n object(s) hidden in state %1.", nullptr, count).arg(stateName)
                      : tr("%n object(s) shown in state %1.", nullptr, count).arg(stateName));
    finish();
}
