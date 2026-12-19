// Multileader, como no CAD: MLEADER (seta, patamar ou conteúdo primeiro, com as
// opções), MLEADEREDIT (acrescentar/remover linhas de chamada) e MLEADERALIGN.
#include "ToolManager.h"

#include "Document.h"
#include "MLeader.h"

#include <QLocale>

#include <algorithm>
#include <cmath>

namespace {

bool number(const QString& text, double& value)
{
    bool ok = false;
    value = QLocale::c().toDouble(QString(text.trimmed()).replace(QLatin1Char(','), QLatin1Char('.')), &ok);
    return ok;
}

bool isOption(const QString& upper, std::initializer_list<const char*> words)
{
    for (const char* w : words)
        if (upper == QString::fromUtf8(w))
            return true;
    return false;
}

WorldPoint dirOf(double a) { return {std::cos(a), std::sin(a)}; }
double dotOf(const WorldPoint& a, const WorldPoint& b) { return a.x * b.x + a.y * b.y; }

// Passos.
constexpr int kOptions = 200;     // Opções
constexpr int kLeaderType = 201;  // Tipo de chamada
constexpr int kLanding = 202;     // Usar patamar
constexpr int kDogleg = 203;      // Comprimento do patamar
constexpr int kContent = 204;     // Tipo de conteúdo
constexpr int kBlockName = 205;   // Nome do bloco
constexpr int kMaxPoints = 206;   // Máximo de pontos
constexpr int kFirstAngle = 207;  // Restrição do 1º ângulo
constexpr int kSecondAngle = 208; // Restrição do 2º ângulo
constexpr int kAlignOptions = 210;
constexpr int kAlignSpacing = 211;
constexpr int kAlignDist1 = 212;
constexpr int kAlignDist2 = 213;
constexpr int kCollectWrap = 220;   // MLEADERCOLLECT: largura das linhas
constexpr int kCollectNumber = 221; // MLEADERCOLLECT: blocos por linha
constexpr int kText = 300;        // Esperando o texto

} // namespace

void ToolManager::mlBegin(const QString&)
{
    m_mlLeader.clear();
    m_mlLanding.reset();
    m_mlCorner.reset();
    m_mlTextValue.clear();
    m_mlHasText = false;
    m_mlPreText = false;
    m_mlTarget = 0;
    m_mlReturn = 0;
    if (m_tool == Tool::MLeader) {
        const MLeaderStyle* s = m_doc->mleaderStyle(m_doc->currentMLeaderStyle());
        m_mlStyle = s ? *s : MLeaderStyle();
        return;
    }
    if (m_tool == Tool::MLeaderEdit) {
        // PICKFIRST: um multileader já escolhido.
        if (m_doc->selection().size() == 1) {
            const quint64 id = *m_doc->selection().begin();
            if (const EntityPtr e = m_doc->entity(id); e && e->type() == EntityType::MLeader) {
                m_mlTarget = id;
                m_step = m_mlRemove ? 2 : 1;
            }
        }
    }
}

bool ToolManager::mlPickStep() const
{
    return (m_tool == Tool::MLeaderEdit && m_step == 0) || (m_tool == Tool::MLeaderAlign && m_step == 0);
}

bool ToolManager::mlValueStep() const
{
    if (m_tool == Tool::MLeader)
        return m_step == kOptions || m_step == kLeaderType || m_step == kLanding || m_step == kDogleg || m_step == kContent
               || m_step == kMaxPoints || m_step == kFirstAngle || m_step == kSecondAngle;
    if (m_tool == Tool::MLeaderAlign)
        return m_step == kAlignOptions || m_step == kAlignSpacing;
    if (m_tool == Tool::MLeaderCollect)
        return m_step == kCollectWrap || m_step == kCollectNumber;
    return false;
}

bool ToolManager::mlExpectsText() const
{
    return m_tool == Tool::MLeader && (m_step == kText || m_step == kBlockName);
}

bool ToolManager::mlPrompt(QString& text) const
{
    if (m_tool == Tool::MLeader) {
        const auto fmt = [](double v) { return QLocale().toString(v, 'f', 4); };
        switch (m_step) {
        case 0:
            text = m_mlMode == 1 ? tr("Specify leader landing location or [leader arrowHead first/Content first/Options] <Options>:")
                   : m_mlMode == 2
                       ? tr("Specify first corner of text or [leader arrowHead first/leader Landing first/Options] <Options>:")
                       : tr("Specify leader arrowhead location or [pre enter Text/leader Landing first/Content first/Options] <Options>:");
            return true;
        case 1:
            if (m_mlMode == 1)
                text = tr("Specify leader arrowhead location:");
            else if (m_mlMode == 2)
                text = tr("Specify opposite corner:");
            else if (m_mlStyle.maxPoints == 0 || int(m_mlLeader.size()) + 1 < m_mlStyle.maxPoints)
                text = tr("Specify next point:");
            else
                text = tr("Specify leader landing location:");
            return true;
        case 2: text = tr("Specify leader arrowhead location:"); return true;
        case kOptions:
            text = tr("Enter an option [Leader type/leader lAnding/Content type/Maxpoints/First angle/Second angle/eXit options] <eXit options>:");
            return true;
        case kLeaderType: text = tr("Select a leader type [Straight/sPline/None] <Straight>:"); return true;
        case kLanding: text = tr("Use landing [Yes/No] <Yes>:"); return true;
        case kDogleg: text = tr("Specify fixed landing distance <%1>:").arg(fmt(m_mlStyle.doglegLength)); return true;
        case kContent: text = tr("Select a content type [Block/Mtext/None] <Mtext>:"); return true;
        case kBlockName: text = tr("Enter block name <%1>:").arg(m_mlStyle.blockName); return true;
        case kMaxPoints:
            text = tr("Enter the maximum points for leader line or <None> <%1>:")
                       .arg(m_mlStyle.maxPoints == 0 ? tr("None") : QString::number(m_mlStyle.maxPoints));
            return true;
        case kFirstAngle:
            text = tr("Enter first angle constraint <%1>:").arg(QLocale().toString(m_mlStyle.firstAngle * 180.0 / kPi));
            return true;
        case kSecondAngle:
            text = tr("Enter second angle constraint <%1>:").arg(QLocale().toString(m_mlStyle.secondAngle * 180.0 / kPi));
            return true;
        case kText: text = tr("Enter text (\\P = new line):"); return true;
        default: return false;
        }
    }
    if (m_tool == Tool::MLeaderEdit) {
        text = m_step == 0   ? tr("Select multileader:")
               : m_step == 1 ? tr("Specify leader arrowhead location or [Remove leaders]:")
                             : tr("Specify leaders to remove or [Add leader]:");
        return true;
    }
    if (m_tool == Tool::MLeaderCollect) {
        switch (m_step) {
        case 0:
            text = tr("Specify collected multileader location or [Vertical/Horizontal/Wrap] <%1>:")
                       .arg(m_mlCollectMode == 1 ? tr("Vertical") : m_mlCollectMode == 2 ? tr("Wrap") : tr("Horizontal"));
            return true;
        case kCollectWrap: text = tr("Specify wrap width or [Number]:"); return true;
        case kCollectNumber:
            text = tr("Enter number of blocks per row <%1>:").arg(std::max(1, m_mlCollectNumber));
            return true;
        default: return false;
        }
    }
    if (m_tool == Tool::MLeaderAlign) {
        switch (m_step) {
        case 0: text = tr("Select multileader to align to or [Options]:"); return true;
        case 1: text = tr("Specify direction:"); return true;
        case kAlignOptions:
            text = tr("Enter an option [Distribute/specify Spacing/Use current spacing] <Use current spacing>:");
            return true;
        case kAlignSpacing: text = tr("Specify spacing:"); return true;
        case kAlignDist1: text = tr("Specify first point:"); return true;
        case kAlignDist2: text = tr("Specify second point:"); return true;
        default: return false;
        }
    }
    return false;
}

WorldPoint ToolManager::mlConstrain(const WorldPoint& from, const WorldPoint& p, size_t segment) const
{
    const double step = segment == 0 ? m_mlStyle.firstAngle : segment == 1 ? m_mlStyle.secondAngle : 0.0;
    if (step <= 1e-9)
        return p;
    const WorldPoint v = p - from;
    const double a = std::round(std::atan2(v.y, v.x) / step) * step;
    const WorldPoint u = dirOf(a);
    return from + u * std::max(0.0, dotOf(v, u));
}

std::shared_ptr<MLeaderEntity> ToolManager::mlBuild(const WorldPoint& cursor) const
{
    auto ml = std::make_shared<MLeaderEntity>();
    m_doc->applyMLeaderStyle(*ml, m_mlStyle);
    // Máximo de pontos e ângulos só valem para desenhar (o CAD não os guarda no multileader).
    if (const MLeaderStyle* table = m_doc->mleaderStyle(m_mlStyle.name)) {
        ml->style.maxPoints = table->maxPoints;
        ml->style.firstAngle = table->firstAngle;
        ml->style.secondAngle = table->secondAngle;
    }
    ml->text = m_mlHasText ? m_mlTextValue : QString();
    const double S = ml->effectiveScale();
    const double dog = (m_mlStyle.landing && m_mlStyle.leaderType != 0) ? m_mlStyle.doglegLength * S : 0.0;
    if (m_mlMode == 2 && m_mlCorner) {
        // Conteúdo primeiro: o texto fica onde se indicou; a seta escolhe o lado.
        std::vector<WorldPoint> leader = m_mlLeader;
        if (leader.empty())
            leader.push_back(cursor);
        ml->leaders = {leader};
        const double w = ml->textWidth();
        const WorldPoint corner = *m_mlCorner;
        ml->direction = leader.front().x <= corner.x + w / 2.0 ? 1 : -1;
        ml->contentPoint = {0, 0};
        const WorldPoint tl = ml->textTopLeft(); // com o ponto em 0,0
        ml->contentPoint = corner - tl;
        return ml;
    }
    std::vector<WorldPoint> leader = m_mlLeader;
    WorldPoint landing = m_mlLanding ? *m_mlLanding : cursor;
    if (m_mlMode == 1) {
        // Patamar primeiro: a seta vem depois.
        if (m_mlLeader.empty())
            leader = {cursor};
    } else if (!m_mlLanding && !leader.empty()) {
        landing = mlConstrain(leader.back(), cursor, leader.size() - 1);
    }
    if (leader.empty())
        return nullptr;
    ml->leaders = {leader};
    ml->direction = landing.x >= leader.back().x ? 1 : -1;
    if (m_mlMode == 1 && m_mlLeader.empty())
        ml->direction = landing.x >= cursor.x ? 1 : -1;
    ml->contentPoint = landing + WorldPoint{ml->direction * dog, 0.0};
    return ml;
}

void ToolManager::mlAskContent()
{
    if (m_mlHasText && m_mlStyle.contentType == 2) { // texto digitado antes (pre enter Text)
        mlCommit(m_mlTextValue);
        return;
    }
    if (m_mlStyle.contentType != 2) {
        mlCommit(QString());
        return;
    }
    m_step = kText;
    if (m_mlEditorOpen && !m_textByCommandLine) {
        WorldPoint topLeft;
        if (m_mlMode == 2 && m_mlCorner) {
            topLeft = *m_mlCorner;
        } else if (auto ml = mlBuild(m_mlLanding ? *m_mlLanding : m_cursor)) {
            ml->text = QStringLiteral("X");
            topLeft = ml->textTopLeft();
            if (ml->direction < 0)
                topLeft = topLeft + WorldPoint{ml->textWidth(), 0.0} - WorldPoint{std::max(ml->textWidth(), 20.0 * ml->style.textHeight), 0.0};
        }
        const TextStyle* ts = m_doc->textStyle(m_mlStyle.textStyle);
        m_mlEditorOpen(topLeft, m_mlStyle.textHeight * (m_mlStyle.scale > 0 ? m_mlStyle.scale : 1.0),
                       ts ? ts->font : QStringLiteral("Arial"), 0.0);
        emit previewChanged();
        return;
    }
    prompt();
    emit previewChanged();
}

void ToolManager::mlCommit(const QString& text)
{
    m_mlTextValue = text;
    m_mlHasText = true;
    if (m_mlPreText) {
        m_mlPreText = false;
        m_step = 0;
        prompt();
        emit previewChanged();
        return;
    }
    if (m_mlMode == 2 && m_mlLeader.empty()) {
        m_step = 2; // falta a seta
        prompt();
        emit previewChanged();
        return;
    }
    auto ml = mlBuild(m_mlLanding ? *m_mlLanding : m_cursor);
    m_step = 0;
    if (ml)
        m_doc->addNewEntities({ml}, tr("Multileader"));
    finish();
}

void ToolManager::mleaderText(const QString& text)
{
    if (m_tool != Tool::MLeader || m_step != kText)
        return;
    mlCommit(text);
}

bool ToolManager::mlTextInput(const QString& text)
{
    if (m_tool == Tool::MLeader && m_step == kText) {
        if (m_mlEditorClose)
            m_mlEditorClose();
        QString t = text;
        t.replace(QLatin1String("\\P"), QLatin1String("\n"));
        mlCommit(t);
        return true;
    }
    if (m_tool == Tool::MLeader && m_step == kBlockName) {
        const QString name = text.trimmed();
        if (!name.isEmpty()) {
            if (!m_doc->block(name)) {
                emit message(tr("Block %1 not found.").arg(name));
                prompt();
                return true;
            }
            m_mlStyle.blockName = m_doc->block(name)->name;
        }
        if (!m_mlStyle.blockName.isEmpty())
            m_mlStyle.contentType = 1;
        m_step = kOptions;
        prompt();
        return true;
    }
    return false;
}

bool ToolManager::mlPoint(const WorldPoint& p)
{
    if (m_tool == Tool::MLeader) {
        switch (m_step) {
        case 0:
            if (m_mlMode == 1)
                m_mlLanding = p;
            else if (m_mlMode == 2)
                m_mlCorner = p;
            else
                m_mlLeader = {p};
            m_step = 1;
            prompt();
            return true;
        case 1:
            if (m_mlMode == 1) {
                m_mlLeader = {p};
                mlAskContent();
                return true;
            }
            if (m_mlMode == 2) {
                // O canto oposto só define a largura no CAD; aqui o texto não quebra linha.
                mlAskContent();
                return true;
            }
            {
                const WorldPoint q = mlConstrain(m_mlLeader.back(), p, m_mlLeader.size() - 1);
                if (m_mlStyle.maxPoints == 0 || int(m_mlLeader.size()) + 1 < m_mlStyle.maxPoints) {
                    m_mlLeader.push_back(q);
                    prompt();
                    return true;
                }
                m_mlLanding = q;
                mlAskContent();
            }
            return true;
        case 2:
            m_mlLeader = {p};
            mlCommit(m_mlTextValue);
            return true;
        case kText: return true; // a caixa de texto está aberta
        default: return false;
        }
    }
    if (m_tool == Tool::MLeaderEdit) {
        if (m_step == 0) {
            const quint64 id = pickAt(p);
            const EntityPtr e = m_doc->entity(id);
            if (!e || e->type() != EntityType::MLeader) {
                emit message(tr("Object selected is not a multileader."));
                prompt();
                return true;
            }
            m_mlTarget = id;
            m_step = m_mlRemove ? 2 : 1;
            prompt();
            return true;
        }
        const EntityPtr e = m_doc->entity(m_mlTarget);
        if (!e || e->type() != EntityType::MLeader) {
            finish();
            return true;
        }
        auto copy = std::static_pointer_cast<MLeaderEntity>(e->clone());
        if (m_step == 1) {
            copy->leaders.push_back({p});
            m_doc->replaceEntities({{m_mlTarget, copy}}, tr("Add Leader"));
        } else {
            const int k = copy->leaderNear(p);
            if (k < 0 || copy->leaders.size() <= 1) {
                emit message(tr("A multileader needs at least one leader line."));
            } else {
                copy->leaders.erase(copy->leaders.begin() + k);
                m_doc->replaceEntities({{m_mlTarget, copy}}, tr("Remove Leader"));
            }
        }
        prompt();
        emit previewChanged();
        return true;
    }
    if (m_tool == Tool::MLeaderCollect) {
        if (m_step != 0)
            return false;
        const auto r = mlCollectBuild(p);
        if (!r) {
            emit message(tr("Select at least two multileaders with block content."));
            finish();
            return true;
        }
        m_doc->beginUndoGroup();
        BlockDefinition def = r->def;
        m_doc->defineBlock(def, {}, false, tr("Collect Multileaders"));
        auto leader = r->leader;
        leader->block = m_doc->block(def.name);
        leader->style.blockName = def.name;
        leader->regen();
        m_doc->replaceEntities({{r->baseId, leader}}, tr("Collect Multileaders"));
        if (!r->others.empty())
            m_doc->removeEntities(r->others, tr("Collect Multileaders"));
        m_doc->endUndoGroup();
        m_doc->clearSelection();
        finish();
        return true;
    }
    if (m_tool == Tool::MLeaderAlign) {
        auto targets = [&] {
            std::vector<std::pair<quint64, std::shared_ptr<MLeaderEntity>>> list;
            for (quint64 id : m_doc->selection())
                if (id != m_mlTarget)
                    if (const EntityPtr e = m_doc->entity(id); e && e->type() == EntityType::MLeader)
                        list.push_back({id, std::static_pointer_cast<MLeaderEntity>(e->clone())});
            return list;
        };
        auto apply = [&](std::vector<std::pair<quint64, std::shared_ptr<MLeaderEntity>>>& list) {
            std::vector<std::pair<quint64, EntityPtr>> changes;
            for (auto& [id, ml] : list)
                changes.push_back({id, ml});
            if (!changes.empty())
                m_doc->replaceEntities(changes, tr("Align Multileaders"));
            finish();
        };
        if (m_step == 0) {
            const quint64 id = pickAt(p);
            const EntityPtr e = m_doc->entity(id);
            if (!e || e->type() != EntityType::MLeader) {
                emit message(tr("Object selected is not a multileader."));
                prompt();
                return true;
            }
            m_mlTarget = id;
            m_step = m_mlReturn == 2 ? kAlignDist1 : 1;
            prompt();
            return true;
        }
        const EntityPtr refE = m_doc->entity(m_mlTarget);
        if (!refE || refE->type() != EntityType::MLeader) {
            finish();
            return true;
        }
        const WorldPoint ref = static_cast<const MLeaderEntity&>(*refE).contentPoint;
        if (m_step == 1) {
            if (distance(ref, p) < 1e-12)
                return true;
            const WorldPoint u = (p - ref) * (1.0 / distance(ref, p));
            auto list = targets();
            std::sort(list.begin(), list.end(), [&](const auto& a, const auto& b) {
                return dotOf(a.second->contentPoint - ref, u) < dotOf(b.second->contentPoint - ref, u);
            });
            int k = 1;
            for (auto& [id, ml] : list) {
                const double along = m_mlReturn == 1 ? m_points.empty() ? 0.0 : m_points.front().x * k++
                                                      : dotOf(ml->contentPoint - ref, u);
                ml->moveContent(ref + u * along);
            }
            apply(list);
            return true;
        }
        if (m_step == kAlignDist1) {
            m_points = {p};
            m_step = kAlignDist2;
            prompt();
            return true;
        }
        if (m_step == kAlignDist2 && !m_points.empty()) {
            const WorldPoint a = m_points.front();
            auto list = targets();
            const WorldPoint u = distance(a, p) > 1e-12 ? (p - a) * (1.0 / distance(a, p)) : WorldPoint{1, 0};
            std::sort(list.begin(), list.end(), [&](const auto& x, const auto& y) {
                return dotOf(x.second->contentPoint - a, u) < dotOf(y.second->contentPoint - a, u);
            });
            const size_t n = list.size();
            for (size_t i = 0; i < n; ++i)
                list[i].second->moveContent(n == 1 ? a : a + (p - a) * (double(i) / double(n - 1)));
            apply(list);
            return true;
        }
    }
    return false;
}

bool ToolManager::mlInput(const QString& text, const QString& upper)
{
    double v = 0;
    const bool num = number(text, v);
    if (m_tool == Tool::MLeader) {
        auto back = [&](int step) {
            m_step = step;
            prompt();
            return true;
        };
        switch (m_step) {
        case 0:
            if (isOption(upper, {"O", "OPTIONS", "OPCOES", "OPÇÕES"}))
                return back(kOptions);
            if (m_mlMode == 0 && !m_mlHasText && isOption(upper, {"T", "TEXT", "TEXTO"})) {
                m_mlPreText = true;
                m_step = kText;
                if (m_mlEditorOpen && !m_textByCommandLine) {
                    const TextStyle* ts = m_doc->textStyle(m_mlStyle.textStyle);
                    m_mlEditorOpen(m_cursor, m_mlStyle.textHeight * (m_mlStyle.scale > 0 ? m_mlStyle.scale : 1.0),
                                   ts ? ts->font : QStringLiteral("Arial"), 0.0);
                } else {
                    prompt();
                }
                return true;
            }
            if (m_mlMode != 0 && isOption(upper, {"H", "ARROWHEAD", "SETA"})) {
                m_mlMode = 0;
                return back(0);
            }
            if (m_mlMode != 1 && isOption(upper, {"L", "LANDING", "PATAMAR"})) {
                m_mlMode = 1;
                return back(0);
            }
            if (m_mlMode != 2 && isOption(upper, {"C", "CONTENT", "CONTEUDO", "CONTEÚDO"})) {
                m_mlMode = 2;
                return back(0);
            }
            return false;
        case kOptions:
            if (isOption(upper, {"L", "LEADER", "TIPO"}))
                return back(kLeaderType);
            if (isOption(upper, {"A", "LANDING", "PATAMAR"}))
                return back(kLanding);
            if (isOption(upper, {"C", "CONTENT", "CONTEUDO", "CONTEÚDO"}))
                return back(kContent);
            if (isOption(upper, {"M", "MAXPOINTS", "MAXIMO", "MÁXIMO"}))
                return back(kMaxPoints);
            if (isOption(upper, {"F", "FIRST", "PRIMEIRO"}))
                return back(kFirstAngle);
            if (isOption(upper, {"S", "SECOND", "SEGUNDO"}))
                return back(kSecondAngle);
            if (isOption(upper, {"X", "EXIT", "SAIR"}))
                return back(0);
            return false;
        case kLeaderType:
            if (isOption(upper, {"S", "STRAIGHT", "R", "RETA"}))
                m_mlStyle.leaderType = 1;
            else if (isOption(upper, {"P", "SPLINE"}))
                m_mlStyle.leaderType = 2;
            else if (isOption(upper, {"N", "NONE", "NENHUMA"}))
                m_mlStyle.leaderType = 0;
            else
                return false;
            return back(kOptions);
        case kLanding:
            if (isOption(upper, {"Y", "YES", "S", "SIM"})) {
                m_mlStyle.landing = true;
                return back(kDogleg);
            }
            if (isOption(upper, {"N", "NO", "NAO", "NÃO"})) {
                m_mlStyle.landing = false;
                return back(kOptions);
            }
            return false;
        case kDogleg:
            if (!num || v < 0)
                return false;
            m_mlStyle.doglegLength = v;
            return back(kOptions);
        case kContent:
            if (isOption(upper, {"B", "BLOCK", "BLOCO"}))
                return back(kBlockName);
            if (isOption(upper, {"M", "MTEXT", "T", "TEXT", "TEXTO"}))
                m_mlStyle.contentType = 2;
            else if (isOption(upper, {"N", "NONE", "NENHUM"}))
                m_mlStyle.contentType = 0;
            else
                return false;
            return back(kOptions);
        case kMaxPoints:
            if (isOption(upper, {"N", "NONE", "NENHUM"})) {
                m_mlStyle.maxPoints = 0;
                return back(kOptions);
            }
            if (!num || v < 2) {
                emit message(tr("Value must be 2 or more."));
                return back(kMaxPoints);
            }
            m_mlStyle.maxPoints = int(std::lround(v));
            return back(kOptions);
        case kFirstAngle:
        case kSecondAngle:
            if (!num)
                return false;
            (m_step == kFirstAngle ? m_mlStyle.firstAngle : m_mlStyle.secondAngle) = std::abs(v) * kPi / 180.0;
            return back(kOptions);
        default: return false;
        }
    }
    if (m_tool == Tool::MLeaderEdit) {
        if (m_step == 1 && isOption(upper, {"R", "REMOVE", "REMOVER"})) {
            m_step = 2;
            prompt();
            return true;
        }
        if (m_step == 2 && isOption(upper, {"A", "ADD", "ACRESCENTAR"})) {
            m_step = 1;
            prompt();
            return true;
        }
        return false;
    }
    if (m_tool == Tool::MLeaderCollect) {
        if (m_step == 0) {
            if (isOption(upper, {"V", "VERTICAL"}))
                m_mlCollectMode = 1;
            else if (isOption(upper, {"H", "HORIZONTAL"}))
                m_mlCollectMode = 0;
            else if (isOption(upper, {"W", "WRAP", "QUEBRAR"})) {
                m_step = kCollectWrap;
                prompt();
                return true;
            } else
                return false;
            prompt();
            emit previewChanged();
            return true;
        }
        if (m_step == kCollectWrap) {
            if (isOption(upper, {"N", "NUMBER", "NUMERO", "NÚMERO"})) {
                m_step = kCollectNumber;
                prompt();
                return true;
            }
            if (!num || v <= 0)
                return false;
            m_mlCollectMode = 2;
            m_mlCollectWidth = v;
            m_mlCollectNumber = 0;
            m_step = 0;
            prompt();
            emit previewChanged();
            return true;
        }
        if (m_step == kCollectNumber) {
            if (!num || v < 1)
                return false;
            m_mlCollectMode = 2;
            m_mlCollectNumber = int(v);
            m_mlCollectWidth = 0.0;
            m_step = 0;
            prompt();
            emit previewChanged();
            return true;
        }
        return false;
    }
    if (m_tool == Tool::MLeaderAlign) {
        if (m_step == 0 && isOption(upper, {"O", "OPTIONS", "OPCOES", "OPÇÕES"})) {
            m_step = kAlignOptions;
            prompt();
            return true;
        }
        if (m_step == kAlignOptions) {
            if (isOption(upper, {"D", "DISTRIBUTE", "DISTRIBUIR"}))
                m_mlReturn = 2;
            else if (isOption(upper, {"S", "SPACING", "ESPACAMENTO", "ESPAÇAMENTO"})) {
                m_mlReturn = 1;
                m_step = kAlignSpacing;
                prompt();
                return true;
            } else if (isOption(upper, {"U", "USE", "ATUAL"}))
                m_mlReturn = 0;
            else
                return false;
            m_step = 0;
            prompt();
            return true;
        }
        if (m_step == kAlignSpacing) {
            if (!num || v <= 0)
                return false;
            m_points = {WorldPoint{v, 0.0}};
            m_step = 0;
            prompt();
            return true;
        }
    }
    return false;
}

bool ToolManager::mlEnter()
{
    if (m_tool == Tool::MLeader) {
        switch (m_step) {
        case 0: m_step = kOptions; break;
        case 1:
            if (m_mlMode == 0 && m_mlLeader.size() >= 2) {
                // Enter: o último ponto vira o patamar.
                m_mlLanding = m_mlLeader.back();
                m_mlLeader.pop_back();
                mlAskContent();
                return true;
            }
            break;
        case kOptions: m_step = 0; break;
        case kLeaderType: m_mlStyle.leaderType = 1; m_step = kOptions; break;
        case kLanding: m_mlStyle.landing = true; m_step = kDogleg; break;
        case kContent: m_mlStyle.contentType = 2; m_step = kOptions; break;
        case kDogleg:
        case kMaxPoints:
        case kFirstAngle:
        case kSecondAngle: m_step = kOptions; break;
        case kText: return mlTextInput(QString());
        default: break;
        }
        prompt();
        return true;
    }
    if (m_tool == Tool::MLeaderCollect) {
        if (m_step == kCollectNumber && m_mlCollectNumber > 0) {
            m_mlCollectMode = 2;
            m_mlCollectWidth = 0.0;
        }
        if (m_step != 0) {
            m_step = 0;
            prompt();
            return true;
        }
        finish();
        return true;
    }
    if (m_tool == Tool::MLeaderEdit || m_tool == Tool::MLeaderAlign) {
        if (m_tool == Tool::MLeaderAlign && (m_step == kAlignOptions || m_step == kAlignSpacing)) {
            m_step = 0;
            prompt();
            return true;
        }
        finish();
        return true;
    }
    return false;
}

void ToolManager::mlPreview(std::vector<EntityPtr>& out) const
{
    if (m_selecting)
        return;
    if (m_tool == Tool::MLeader) {
        if (m_step == 1 && m_mlMode == 2 && m_mlCorner) {
            out.push_back(std::make_shared<LineEntity>(*m_mlCorner, WorldPoint{m_cursor.x, m_mlCorner->y}));
            out.push_back(std::make_shared<LineEntity>(*m_mlCorner, WorldPoint{m_mlCorner->x, m_cursor.y}));
            return;
        }
        const bool building = (m_step == 1 && m_mlMode != 2) || m_step == 2 || (m_step == kText && m_mlMode != 2);
        if (!building)
            return;
        if (auto ml = mlBuild(m_cursor)) {
            if (m_step == kText && !m_mlHasText)
                ml->text.clear();
            out.push_back(ml);
        }
        return;
    }
    if (m_tool == Tool::MLeaderEdit && m_step == 1) {
        if (const EntityPtr e = m_doc->entity(m_mlTarget); e && e->type() == EntityType::MLeader) {
            auto copy = std::static_pointer_cast<MLeaderEntity>(e->clone());
            copy->leaders.push_back({m_cursor});
            out.push_back(copy);
        }
        return;
    }
    if (m_tool == Tool::MLeaderCollect && m_step == 0) {
        if (const auto r = mlCollectBuild(m_cursor)) {
            auto def = std::make_shared<BlockDefinition>(r->def);
            auto leader = std::static_pointer_cast<MLeaderEntity>(r->leader->clone());
            leader->block = def;
            leader->regen();
            out.push_back(leader);
        }
        return;
    }
    if (m_tool == Tool::MLeaderAlign) {
        if (m_step == 1)
            if (const EntityPtr e = m_doc->entity(m_mlTarget); e && e->type() == EntityType::MLeader)
                out.push_back(std::make_shared<LineEntity>(static_cast<const MLeaderEntity&>(*e).contentPoint, m_cursor));
        if (m_step == kAlignDist2 && !m_points.empty())
            out.push_back(std::make_shared<LineEntity>(m_points.front(), m_cursor));
    }
}

// MLEADERCOLLECT: junta o conteúdo (bloco) dos multileaders escolhidos num só multileader.
// O primeiro (o mais antigo) fica com as linhas de chamada; os blocos vão lado a lado
// (Horizontal), um embaixo do outro (Vertical) ou em linhas (Wrap), num bloco novo.
std::optional<ToolManager::MlCollectResult> ToolManager::mlCollectBuild(const WorldPoint& at) const
{
    std::vector<std::pair<quint64, std::shared_ptr<const MLeaderEntity>>> list;
    for (quint64 id : m_doc->selection())
        if (const EntityPtr e = m_doc->entity(id); e && e->type() == EntityType::MLeader) {
            auto ml = std::static_pointer_cast<const MLeaderEntity>(e);
            if (ml->style.contentType == 1 && ml->block)
                list.push_back({id, ml});
        }
    if (list.size() < 2)
        return std::nullopt;
    std::sort(list.begin(), list.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    const auto& base = *list.front().second;
    const double baseScale = std::max(1e-12, base.style.blockScale * base.effectiveScale());

    MlCollectResult r;
    r.baseId = list.front().first;
    int n = 1;
    do {
        r.def.name = QStringLiteral("_MLCollect%1").arg(n++);
    } while (m_doc->block(r.def.name));
    r.def.description = tr("Collected multileader content");

    double x = 0.0, y = 0.0, rowTop = 0.0, rowBottom = 0.0, colLeft = 0.0;
    int inRow = 0;
    bool first = true;
    for (const auto& [id, ml] : list) {
        auto ref = std::make_shared<BlockReference>(ml->block, WorldPoint{});
        ref->scaleX = ref->scaleY = ml->style.blockScale * ml->effectiveScale() / baseScale;
        ref->props.color = Color::byBlock();
        ref->props.layer = QStringLiteral("0");
        const Box b = ref->bounds(1.0);
        if (!b.valid())
            continue;
        if (first) {
            first = false;
            x = b.maxX;
            y = b.minY;
            rowTop = b.maxY;
            rowBottom = b.minY;
            colLeft = b.minX;
            inRow = 1;
        } else if (m_mlCollectMode == 1) {
            ref->position = {colLeft - b.minX, y - b.maxY};
            y = ref->position.y + b.minY;
        } else {
            const double w = b.maxX - b.minX;
            const bool wrap = m_mlCollectMode == 2
                              && ((m_mlCollectNumber > 0 && inRow >= m_mlCollectNumber)
                                  || (m_mlCollectWidth > 0 && x + w - colLeft > m_mlCollectWidth / baseScale + 1e-9));
            if (wrap) {
                x = colLeft;
                rowTop = rowBottom;
                inRow = 0;
            }
            ref->position = {x - b.minX, rowTop - b.maxY};
            x = ref->position.x + b.maxX;
            rowBottom = std::min(rowBottom, ref->position.y + b.minY);
            ++inRow;
        }
        r.def.entities.push_back(ref);
        if (id != r.baseId)
            r.others.push_back(id);
    }
    r.leader = std::static_pointer_cast<MLeaderEntity>(base.clone());
    r.leader->moveContent(at);
    return r;
}
