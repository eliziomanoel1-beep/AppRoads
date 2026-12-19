#include "FindText.h"

#include "Dimension.h"
#include "Document.h"
#include "MLeader.h"
#include "Table.h"

#include <QObject>
#include <QRegularExpression>

#include <map>

namespace findtext {
namespace {

// Os textos de um objeto que o FIND olha (cada um com um número "sub").
std::vector<std::pair<int, QString>> textsOf(const Entity& e, const Options& o)
{
    std::vector<std::pair<int, QString>> out;
    switch (e.type()) {
    case EntityType::Text:
        if (o.texts)
            out.emplace_back(0, static_cast<const TextEntity&>(e).text);
        break;
    case EntityType::BlockReference:
        if (o.attributes) {
            const auto& br = static_cast<const BlockReference&>(e);
            for (size_t i = 0; i < br.attributes.size(); ++i)
                out.emplace_back(int(i), br.attributes[i].value);
        }
        break;
    case EntityType::Dimension:
        if (o.dimensions) {
            const auto& d = static_cast<const DimensionEntity&>(e);
            if (!d.text.isEmpty())
                out.emplace_back(0, d.text);
        }
        break;
    case EntityType::MLeader:
        if (o.dimensions)
            out.emplace_back(0, static_cast<const MLeaderEntity&>(e).text);
        break;
    case EntityType::Table:
        if (o.tables) {
            const auto& t = static_cast<const TableEntity&>(e);
            for (size_t i = 0; i < t.cells.size(); ++i)
                if (!t.cells[i].text.isEmpty())
                    out.emplace_back(int(i), t.cells[i].text);
        }
        break;
    default: break;
    }
    return out;
}

void setTextOf(Entity& e, int sub, const QString& text)
{
    switch (e.type()) {
    case EntityType::Text: static_cast<TextEntity&>(e).text = text; break;
    case EntityType::BlockReference: static_cast<BlockReference&>(e).attributes[size_t(sub)].value = text; break;
    case EntityType::Dimension: static_cast<DimensionEntity&>(e).text = text; break;
    case EntityType::MLeader: static_cast<MLeaderEntity&>(e).text = text; break;
    case EntityType::Table: static_cast<TableEntity&>(e).cells[size_t(sub)].text = text; break;
    default: break;
    }
}

// Sem "Match diacritics": á = a, ç = c... (troca letra por letra, o tamanho não muda).
QString fold(const QString& s, bool diacritics)
{
    if (diacritics)
        return s;
    QString out = s;
    for (QChar& c : out) {
        const QString d = c.decomposition();
        if (!d.isEmpty() && c.decompositionTag() == QChar::Canonical)
            c = d.front();
    }
    return out;
}

QRegularExpression patternFor(const QString& what, const Options& o)
{
    QString core;
    const QString w = fold(what, o.matchDiacritics);
    if (o.wildcards) {
        // Curingas do AutoCAD: * (qualquer coisa), ? (um caractere), # (um número), @ (uma letra).
        for (const QChar c : w) {
            if (c == QLatin1Char('*'))
                core += QStringLiteral(".*?");
            else if (c == QLatin1Char('?'))
                core += QLatin1Char('.');
            else if (c == QLatin1Char('#'))
                core += QStringLiteral("\\d");
            else if (c == QLatin1Char('@'))
                core += QStringLiteral("\\p{L}");
            else
                core += QRegularExpression::escape(QString(c));
        }
    } else {
        core = QRegularExpression::escape(w);
    }
    if (o.wholeWords)
        core = QStringLiteral("(?<![\\p{L}\\p{N}_])") + core + QStringLiteral("(?![\\p{L}\\p{N}_])");
    QRegularExpression re(core);
    re.setPatternOptions(o.matchCase ? QRegularExpression::UseUnicodePropertiesOption
                                     : QRegularExpression::CaseInsensitiveOption | QRegularExpression::UseUnicodePropertiesOption);
    return re;
}

bool inScope(const Document& doc, quint64 id, const Entity& e, const Options& o,
             const std::set<quint64>& selection)
{
    if (o.where == 2)
        return selection.count(id) > 0;
    if (o.where == 0 && e.space != doc.currentSpace())
        return false;
    if (o.ignoreHidden && !doc.isVisible(e))
        return false;
    return e.space >= 0 || e.space == doc.currentSpace();
}

} // namespace

std::vector<Match> findAll(const Document& doc, const QString& what, const Options& o,
                                                                 const std::set<quint64>& selection)
{
    std::vector<Match> out;
    if (what.isEmpty())
        return out;
    const QRegularExpression re = patternFor(what, o);
    if (!re.isValid())
        return out;
    for (const auto& [id, e] : doc.entities()) {
        if (!inScope(doc, id, *e, o, selection))
            continue;
        for (const auto& [sub, text] : textsOf(*e, o)) {
            const QString hay = fold(text, o.matchDiacritics);
            auto it = re.globalMatch(hay);
            while (it.hasNext()) {
                const auto m = it.next();
                if (m.capturedLength() == 0)
                    continue;
                out.push_back({id, sub, int(m.capturedStart()), int(m.capturedLength()), text});
            }
        }
    }
    return out;
}

int replaceAll(Document& doc, const QString& what, const QString& with, const Options& o,
                                  const std::set<quint64>& selection, int* objects)
{
    const std::vector<Match> all = findAll(doc, what, o, selection);
    // Troca de trás para frente em cada texto, para as posições continuarem certas.
    std::map<quint64, std::shared_ptr<Entity>> changed;
    std::map<std::pair<quint64, int>, QString> texts;
    for (const Match& m : all)
        texts.emplace(std::make_pair(m.id, m.sub), m.context);
    for (auto it = all.rbegin(); it != all.rend(); ++it) {
        QString& t = texts[{it->id, it->sub}];
        t.replace(it->start, it->length, with);
    }
    for (const auto& [key, text] : texts) {
        auto& e = changed[key.first];
        if (!e)
            e = doc.entity(key.first)->clone();
        setTextOf(*e, key.second, text);
    }
    if (!changed.empty()) {
        std::vector<std::pair<quint64, EntityPtr>> list(changed.begin(), changed.end());
        doc.replaceEntities(list, QObject::tr("Find and Replace"));
    }
    if (objects)
        *objects = int(changed.size());
    return int(all.size());
}

void setText(Entity& e, int sub, const QString& text) { setTextOf(e, sub, text); }

} // namespace findtext
