#include "LinkedData.h"

#include "CivilStyles.h"
#include "LandXml.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QDomDocument>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QThread>
#include <QUuid>
#include <QXmlStreamReader>

#include <algorithm>

namespace linkeddata {

namespace {
const QByteArray kOpen = "<?InfoModelLinkedData ";
constexpr qint64 kHead = 16 * 1024; // a instrução fica no começo do arquivo

QString L(const char* s) { return QString::fromLatin1(s); }
bool same(const QString& a, const QString& b) { return a.compare(b, Qt::CaseInsensitive) == 0; }
QString newId() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }

QByteArray header(const Shortcut& s)
{
    const QJsonObject o{{L("version"), 1},
                        {L("id"), s.id},
                        {L("kind"), s.kind},
                        {L("name"), s.name},
                        {L("item"), s.item},
                        {L("drawingId"), s.drawingId},
                        {L("source"), s.source},
                        {L("sourceRel"), s.sourceRel},
                        {L("user"), s.user},
                        {L("coordSystem"), s.coordSystem},
                        {L("date"), s.date.toUTC().toString(Qt::ISODate)},
                        {L("rev"), s.rev},
                        {L("hash"), s.hash},
                        {L("missing"), s.missing}};
    // ">" só aparece dentro de textos do JSON: escrito como \u003e não fecha a instrução antes da hora.
    return kOpen + QJsonDocument(o).toJson(QJsonDocument::Compact).replace('>', "\\u003e") + "?>";
}

// Posição da instrução em data (começo e tamanho); falso se não houver.
bool locate(const QByteArray& data, qsizetype& at, qsizetype& length)
{
    at = data.left(kHead).indexOf(kOpen);
    if (at < 0)
        return false;
    const qsizetype end = data.indexOf("?>", at);
    length = end < 0 ? 0 : end + 2 - at;
    return end >= 0;
}

bool parseHeader(const QByteArray& data, Shortcut& out, qsizetype* at = nullptr, qsizetype* length = nullptr)
{
    qsizetype a = 0, n = 0;
    if (!locate(data, a, n))
        return false;
    const QJsonObject o = QJsonDocument::fromJson(data.mid(a + kOpen.size(), n - kOpen.size() - 2)).object();
    out.id = o.value(L("id")).toString();
    out.kind = o.value(L("kind")).toString();
    out.name = o.value(L("name")).toString();
    out.item = o.value(L("item")).toString();
    out.drawingId = o.value(L("drawingId")).toString();
    out.source = o.value(L("source")).toString();
    out.sourceRel = o.value(L("sourceRel")).toString();
    out.user = o.value(L("user")).toString();
    out.coordSystem = o.value(L("coordSystem")).toString();
    out.date = QDateTime::fromString(o.value(L("date")).toString(), Qt::ISODate);
    out.rev = o.value(L("rev")).toInt();
    out.hash = o.value(L("hash")).toString();
    out.missing = o.value(L("missing")).toBool();
    if (at)
        *at = a;
    if (length)
        *length = n;
    // O item vira nome de arquivo: nada de caminhos vindos de fora.
    return !out.id.isEmpty() && !out.item.isEmpty() && !out.item.contains(QLatin1Char('/')) && !out.item.contains(QLatin1Char('\\'));
}

bool write(const QString& path, const Shortcut& s, const QByteArray& xml, QString* error)
{
    // Depois da declaração <?xml ...?>, que tem de ser a primeira coisa do arquivo.
    qsizetype at = 0;
    if (xml.startsWith("<?xml")) {
        at = xml.indexOf("?>");
        at = at < 0 ? 0 : at + 2;
    }
    const QByteArray data = xml.left(at) + (at ? "\n" : "") + header(s) + xml.mid(at);
    // Na rede, outra pessoa pode estar lendo o arquivo neste instante: tenta de novo.
    QString last;
    for (int k = 0; k < 4; ++k) {
        if (k)
            QThread::msleep(150);
        QSaveFile f(path);
        if (f.open(QIODevice::WriteOnly) && f.write(data) == data.size() && f.commit())
            return true;
        last = f.errorString();
    }
    if (error)
        *error = last;
    return false;
}

QString dataFolder(const QString& project) { return QDir(project).filePath(kFolder); }

// Texto canônico: o mesmo objeto dá o mesmo texto, com os atributos em ordem e sem estilo.
struct Canon
{
    QXmlStreamReader& r;
    const QStringList* keep;

    static void put(QByteArray& out, QStringView s)
    {
        out += s.toUtf8();
        out += '\x1f';
    }
    void element(QByteArray& out, int depth)
    {
        const QString tag = r.name().toString();
        const QXmlStreamAttributes attrs = r.attributes();
        const bool profile = tag == QLatin1String("ProfSurf") || tag == QLatin1String("ProfAlign");
        if ((tag == QLatin1String("Feature") && attrs.value(QLatin1String("code")) == QLatin1String("InfoModelStyle"))
            || (depth == 1 && (tag == QLatin1String("Application") || tag == QLatin1String("Project")))
            || (profile && keep && !keep->contains(attrs.value(QLatin1String("name")).toString(), Qt::CaseInsensitive))) {
            r.skipCurrentElement();
            return;
        }
        QByteArray body;
        QString text;
        while (!r.atEnd()) {
            r.readNext();
            if (r.isStartElement())
                element(body, depth + 1);
            else if (r.isCharacters())
                text += r.text();
            else if (r.isEndElement())
                break;
        }
        text = text.simplified();
        // <Profile> é só a caixa dos perfis: vazia (ou com nome próprio) não muda o objeto.
        if (tag == QLatin1String("Profile")) {
            out += body;
            return;
        }
        put(out, tag);
        if (depth > 0) { // os do <LandXML> são data e versão
            std::vector<std::pair<QString, QString>> list;
            for (const QXmlStreamAttribute& a : attrs)
                list.push_back({a.qualifiedName().toString(), a.value().toString()});
            std::sort(list.begin(), list.end());
            for (const auto& [n, v] : list) {
                put(out, n);
                put(out, v);
            }
        }
        out += '\x1e';
        put(out, text);
        out += body;
        out += '\x1d';
    }
};

QDomElement alignmentOf(const QDomDocument& doc)
{
    return doc.documentElement().firstChildElement(L("Alignments")).firstChildElement(L("Alignment"));
}

template <class F> void eachProfile(const QDomElement& alignment, F f)
{
    for (QDomElement p = alignment.firstChildElement(L("Profile")); !p.isNull(); p = p.nextSiblingElement(L("Profile")))
        for (QDomElement e = p.firstChildElement(); !e.isNull(); e = e.nextSiblingElement())
            if (e.tagName() == QLatin1String("ProfSurf") || e.tagName() == QLatin1String("ProfAlign"))
                f(e);
}
} // namespace

QString tr(const char* text) { return QCoreApplication::translate("linkeddata", text); }

// ---------------------------------------------------------------- Tipos

const std::vector<TypeDef>& types()
{
    // Os sem kind já têm a pasta (como no Civil 3D); passam a valer quando o programa criar o objeto.
    static const std::vector<TypeDef> list = {
        {"Surface", "Surfaces", QT_TRANSLATE_NOOP("linkeddata", "Surfaces"), "civ_surface"},
        {"Alignment", "Alignments", QT_TRANSLATE_NOOP("linkeddata", "Alignments"), "civ_alignment"},
        {"PipeNetwork", "Pipe Networks", QT_TRANSLATE_NOOP("linkeddata", "Pipe Networks"), "civ_pipes"},
        {"", "Pressure Networks", QT_TRANSLATE_NOOP("linkeddata", "Pressure Networks"), "civ_pipes"},
        {"", "Corridors", QT_TRANSLATE_NOOP("linkeddata", "Corridors"), "civ_corridor"},
        {"", "Sample Line Groups", QT_TRANSLATE_NOOP("linkeddata", "Sample Line Groups"), "civ_samplelines"},
        {"", "View Frame Groups", QT_TRANSLATE_NOOP("linkeddata", "View Frame Groups"), "civ_profileview"}};
    return list;
}

const TypeDef* typeOfKind(const QString& kind)
{
    for (const TypeDef& t : types())
        if (*t.kind && kind == QLatin1String(t.kind))
            return &t;
    return nullptr;
}

// ---------------------------------------------------------------- Índice do desenho

const Reference* Index::reference(const QString& file) const
{
    for (const Reference& r : references)
        if (same(r.file, file))
            return &r;
    return nullptr;
}
const Reference* Index::referenceById(const QString& id) const
{
    for (const Reference& r : references)
        if (r.id == id)
            return &r;
    return nullptr;
}
const Publication* Index::publication(const QString& file) const
{
    for (const Publication& p : publications)
        if (same(p.file, file))
            return &p;
    return nullptr;
}
const Publication* Index::publicationById(const QString& id) const
{
    for (const Publication& p : publications)
        if (p.id == id)
            return &p;
    return nullptr;
}
void Index::removeReference(const QString& id)
{
    references.erase(std::remove_if(references.begin(), references.end(), [&](const Reference& r) { return r.id == id; }), references.end());
}

Index load(const Civil& civil)
{
    Index out;
    const auto it = civil.find(kFile);
    QDomDocument doc;
    if (it == civil.end() || !doc.setContent(it->second)) {
        out.drawingId = newId();
        return out;
    }
    const QDomElement root = doc.documentElement();
    out.drawingId = root.attribute(L("drawingId"));
    if (out.drawingId.isEmpty())
        out.drawingId = newId();
    out.project = root.attribute(L("project"));
    out.projectRel = root.attribute(L("projectRel"));
    for (QDomElement e = root.firstChildElement(); !e.isNull(); e = e.nextSiblingElement()) {
        if (e.tagName() == QLatin1String("Publication")) {
            out.publications.push_back({e.attribute(L("id")), e.attribute(L("file"))});
        } else if (e.tagName() == QLatin1String("Reference")) {
            Reference r;
            r.id = e.attribute(L("id"));
            r.file = e.attribute(L("file"));
            r.rev = e.attribute(L("rev")).toInt();
            r.hash = e.attribute(L("hash"));
            for (QDomElement p = e.firstChildElement(L("Profile")); !p.isNull(); p = p.nextSiblingElement(L("Profile")))
                r.profiles << p.attribute(L("name"));
            out.references.push_back(r);
        }
    }
    return out;
}

QByteArray save(const Index& index)
{
    QDomDocument doc;
    doc.appendChild(doc.createProcessingInstruction(L("xml"), L("version=\"1.0\" encoding=\"UTF-8\"")));
    QDomElement root = doc.createElement(L("InfoModelLinks"));
    root.setAttribute(L("version"), 1);
    root.setAttribute(L("drawingId"), index.drawingId);
    root.setAttribute(L("project"), index.project);
    root.setAttribute(L("projectRel"), index.projectRel);
    doc.appendChild(root);
    for (const Publication& p : index.publications) {
        QDomElement e = doc.createElement(L("Publication"));
        e.setAttribute(L("id"), p.id);
        e.setAttribute(L("file"), p.file);
        root.appendChild(e);
    }
    for (const Reference& r : index.references) {
        QDomElement e = doc.createElement(L("Reference"));
        e.setAttribute(L("id"), r.id);
        e.setAttribute(L("file"), r.file);
        e.setAttribute(L("rev"), r.rev);
        e.setAttribute(L("hash"), r.hash);
        for (const QString& n : r.profiles) {
            QDomElement p = doc.createElement(L("Profile"));
            p.setAttribute(L("name"), n);
            e.appendChild(p);
        }
        root.appendChild(e);
    }
    return doc.toByteArray(1);
}

// ---------------------------------------------------------------- Pasta do projeto

QString projectRoot(const QString& folder)
{
    QString f = QDir::cleanPath(QDir::fromNativeSeparators(folder.trimmed()));
    if (same(QFileInfo(f).fileName(), kFolder))
        f = QFileInfo(f).path();
    return f;
}

bool isProject(const QString& folder) { return !folder.isEmpty() && QFileInfo(dataFolder(folder)).isDir(); }

bool createProject(const QString& folder, QString* error)
{
    if (folder.isEmpty() || !QFileInfo(folder).isDir()) {
        if (error)
            *error = tr("the folder does not exist");
        return false;
    }
    for (const TypeDef& t : types())
        if (!QDir(folder).mkpath(kFolder + QLatin1Char('/') + QLatin1String(t.folder))) {
            if (error)
                *error = tr("no permission to write in the folder");
            return false;
        }
    return true;
}

QString findProject(const QStringList& candidates)
{
    for (const QString& c : candidates)
        if (isProject(c))
            return c;
    return QString();
}

std::vector<Shortcut> scan(const QString& project, const std::vector<Shortcut>& previous)
{
    std::map<QString, const Shortcut*> known;
    for (const Shortcut& s : previous)
        known[s.path] = &s;
    std::vector<Shortcut> out;
    for (const TypeDef& t : types()) {
        const QDir dir(dataFolder(project) + QLatin1Char('/') + QLatin1String(t.folder));
        for (const QFileInfo& fi : dir.entryInfoList({L("*.xml")}, QDir::Files, QDir::Name | QDir::IgnoreCase)) {
            const auto k = known.find(fi.absoluteFilePath());
            if (k != known.end() && k->second->size == fi.size() && k->second->modified == fi.lastModified()) {
                out.push_back(*k->second);
                continue;
            }
            Shortcut s;
            QFile f(fi.absoluteFilePath());
            if (!f.open(QIODevice::ReadOnly) || !parseHeader(f.read(kHead), s)) {
                // Sendo gravado agora por outra pessoa: vale o que já se sabia, e lê na próxima vez.
                if (k != known.end())
                    out.push_back(*k->second);
                continue;
            }
            s.path = fi.absoluteFilePath();
            s.size = fi.size();
            s.modified = fi.lastModified();
            out.push_back(s);
        }
    }
    return out;
}

const Shortcut* find(const std::vector<Shortcut>& list, const QString& id)
{
    for (const Shortcut& s : list)
        if (s.id == id)
            return &s;
    return nullptr;
}

bool read(const QString& path, Shortcut& out, QByteArray* xml, QString* error)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (error)
            *error = f.errorString();
        return false;
    }
    QByteArray data = xml ? f.readAll() : f.read(kHead);
    qsizetype at = 0, n = 0;
    if (!parseHeader(data, out, &at, &n)) {
        if (error)
            *error = tr("this is not a Linked Data file");
        return false;
    }
    out.path = QFileInfo(path).absoluteFilePath();
    if (xml) {
        *xml = data.remove(at, n);
        if (landxml::kindOf(*xml) != out.kind) { // também confere se o arquivo está inteiro
            if (error)
                *error = tr("the file is damaged");
            return false;
        }
    }
    return true;
}

QString sourcePath(const Shortcut& s, const QString& project)
{
    if (!s.sourceRel.isEmpty()) {
        const QString p = QDir::cleanPath(QDir(project).absoluteFilePath(s.sourceRel));
        if (QFileInfo::exists(p))
            return p;
    }
    return s.source;
}

bool isSource(const Shortcut& s, const QString& project, const QString& drawingPath)
{
    if (drawingPath.isEmpty())
        return false;
    const QString path = QDir::cleanPath(drawingPath);
    return same(s.source, path) || (!s.sourceRel.isEmpty() && same(s.sourceRel, QDir(project).relativeFilePath(path)));
}

// ---------------------------------------------------------------- Publicar

const Shortcut* conflict(const std::vector<Shortcut>& list, const QString& kind, const QString& item, const QString& id)
{
    for (const Shortcut& s : list)
        if (s.id != id && s.kind == kind && same(s.item, item))
            return &s;
    return nullptr;
}

PublishReport publish(const Civil& civil, const Index& index, const PublishContext& ctx)
{
    PublishReport out;
    if (index.publications.empty())
        return out;
    const std::vector<Shortcut> list = scan(ctx.project);
    for (const Publication& p : index.publications) {
        const Shortcut* old = find(list, p.id);
        const bool create = ctx.create.contains(p.id);
        if (!old && !create)
            continue; // tirado do projeto por alguém: só volta com Create Linked Data
        const QString shown = old ? old->name : QFileInfo(p.file).completeBaseName();
        if (old && !isSource(*old, ctx.project, ctx.drawingPath) && !ctx.takeOver.contains(p.id)
            && QFileInfo::exists(sourcePath(*old, ctx.project))) {
            out.foreign << shown; // este desenho é uma cópia; o original continua mandando
            continue;
        }
        Shortcut s = old ? *old : Shortcut();
        const auto it = civil.find(p.file);
        QByteArray xml;
        QString error;
        if (it == civil.end()) {
            // Apagado no desenho: o arquivo fica (quem tem a referência não perde o objeto), marcado.
            if (!old || old->missing)
                continue;
            if (!read(old->path, s, &xml, &error)) {
                out.errors << shown + QStringLiteral(": ") + error;
                continue;
            }
            s.missing = true;
            if (write(old->path, s, xml, &error))
                out.missing << shown;
            else
                out.errors << shown + QStringLiteral(": ") + error;
            continue;
        }
        const QString hash = fingerprint(it->second);
        if (old && !old->missing && old->hash == hash && same(old->item, p.file) && isSource(*old, ctx.project, ctx.drawingPath))
            continue;
        s.id = p.id;
        s.kind = landxml::kindOf(it->second, &s.name);
        const TypeDef* type = typeOfKind(s.kind);
        if (!type)
            continue;
        if (const Shortcut* c = conflict(list, s.kind, p.file, p.id)) {
            out.errors << tr("%1: the project already has one with this name, from %2 (%3)").arg(s.name, QFileInfo(c->source).fileName(), c->user);
            continue;
        }
        s.item = p.file;
        s.drawingId = index.drawingId;
        s.source = QDir::cleanPath(ctx.drawingPath);
        s.sourceRel = QDir(ctx.project).relativeFilePath(s.source);
        s.user = ctx.user;
        s.coordSystem = ctx.coordSystem;
        s.date = QDateTime::currentDateTimeUtc();
        s.rev = (old ? old->rev : 0) + 1;
        s.hash = hash;
        s.missing = false;
        s.path = dataFolder(ctx.project) + QLatin1Char('/') + QLatin1String(type->folder) + QLatin1Char('/') + p.file;
        if (!write(s.path, s, it->second, &error)) {
            out.errors << s.name + QStringLiteral(": ") + error;
            continue;
        }
        // Mudou de nome: o arquivo antigo sai (no Windows, trocar só maiúsculas é o mesmo arquivo).
        if (old && !same(old->path, QFileInfo(s.path).absoluteFilePath()))
            QFile::remove(old->path);
        (old ? out.updated : out.created) << s.name;
    }
    return out;
}

// ---------------------------------------------------------------- Referências

QString fingerprint(const QByteArray& xml, const QStringList* keepProfiles)
{
    QXmlStreamReader r(xml);
    QByteArray text;
    if (r.readNextStartElement())
        Canon{r, keepProfiles}.element(text, 0);
    return QString::fromLatin1(QCryptographicHash::hash(text, QCryptographicHash::Sha1).toHex());
}

QStringList profileNames(const QByteArray& xml)
{
    QStringList out;
    if (civilstyle::kindOfItem(xml) != QLatin1String("Alignment"))
        return out;
    QDomDocument doc;
    if (doc.setContent(xml))
        eachProfile(alignmentOf(doc), [&](const QDomElement& e) { out << e.attribute(L("name")); });
    return out;
}

QByteArray merged(const QByteArray& current, const QByteArray& source, const Reference& ref, QStringList* renamed)
{
    QByteArray out = source;
    if (civilstyle::kindOfItem(source) == QLatin1String("Alignment")) {
        QDomDocument from, to;
        if (from.setContent(current) && to.setContent(source)) {
            QStringList taken = profileNames(source);
            QDomElement al = alignmentOf(to);
            bool changed = false;
            eachProfile(alignmentOf(from), [&](const QDomElement& e) {
                const QString name = e.attribute(L("name"));
                if (ref.profiles.contains(name, Qt::CaseInsensitive))
                    return;
                QDomElement box = al.firstChildElement(L("Profile"));
                if (box.isNull()) {
                    box = to.createElement(L("Profile"));
                    box.setAttribute(L("name"), al.attribute(L("name")));
                    // Antes do Feature do estilo, que fecha o elemento.
                    const QDomElement feature = al.firstChildElement(L("Feature"));
                    if (feature.isNull())
                        al.appendChild(box);
                    else
                        al.insertBefore(box, feature);
                }
                QDomElement copy = to.importNode(e, true).toElement();
                QString n = name;
                for (int k = 2; taken.contains(n, Qt::CaseInsensitive); ++k)
                    n = QStringLiteral("%1 (%2)").arg(name).arg(k);
                if (n != name && renamed)
                    *renamed << n;
                copy.setAttribute(L("name"), n);
                taken << n;
                box.appendChild(copy);
                changed = true;
            });
            if (changed)
                out = to.toByteArray(1);
        }
    }
    // Estilo e labels são deste desenho; o tipo (Centerline, Offset...) é do objeto.
    civilstyle::ObjectStyle mine = civilstyle::objectStyle(current);
    const civilstyle::ObjectStyle theirs = civilstyle::objectStyle(source);
    mine.type = theirs.type;
    if (mine.style != theirs.style || mine.labels != theirs.labels)
        out = civilstyle::withObjectStyle(out, mine);
    return out;
}

QStringList guard(const Civil& civil, Civil& changes)
{
    QStringList blocked;
    if (!civil.count(kFile) || changes.count(kFile))
        return blocked; // sem Linked Data, ou é a própria sincronização
    Index index = load(civil);
    bool changed = false;
    // Item apagado com outro novo do mesmo tipo na mesma operação = mudou de nome.
    auto renamedTo = [&](const QString& file) {
        const QString kind = landxml::kindOf(civil.at(file));
        QString to;
        for (const auto& [f, xml] : changes)
            if (!xml.isEmpty() && !civil.count(f) && landxml::kindOf(xml) == kind) {
                if (!to.isEmpty())
                    return QString(); // mais de um: não dá para saber
                to = f;
            }
        return to;
    };
    std::vector<Reference> refs;
    for (const Reference& r : index.references) {
        const auto old = civil.find(r.file);
        const auto now = changes.find(r.file);
        if (old == civil.end() || now == changes.end()) {
            refs.push_back(r);
            continue;
        }
        QString name;
        landxml::kindOf(old->second, &name);
        if (now->second.isEmpty()) {
            if (renamedTo(r.file).isEmpty())
                changed = true; // saiu do desenho: a referência sai junto
            else
                blocked << name;
        } else {
            if (fingerprint(old->second, &r.profiles) != fingerprint(now->second, &r.profiles))
                blocked << name;
            refs.push_back(r);
        }
    }
    if (!blocked.isEmpty())
        return blocked;
    index.references = refs;
    for (Publication& p : index.publications) {
        const auto now = changes.find(p.file);
        if (now == changes.end() || !now->second.isEmpty() || !civil.count(p.file))
            continue;
        if (const QString to = renamedTo(p.file); !to.isEmpty()) {
            p.file = to;
            changed = true;
        }
    }
    if (changed)
        changes[kFile] = save(index);
    return blocked;
}

} // namespace linkeddata
