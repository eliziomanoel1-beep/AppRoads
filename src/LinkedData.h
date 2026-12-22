#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QString>
#include <QStringList>

#include <map>
#include <vector>

// Linked Data: objetos de civil compartilhados entre desenhos (como os Data Shortcuts do Civil 3D).
//
// Na pasta comum do projeto fica a pasta _LinkedData, com uma subpasta por tipo de objeto
// (Surfaces, Alignments, Pipe Networks...). Cada objeto publicado é um arquivo LandXML com o próprio
// objeto e, numa instrução <?InfoModelLinkedData {...}?> no começo, de onde ele veio (desenho,
// pessoa, data, revisão). O desenho de origem regrava o arquivo quando é salvo; os desenhos que
// têm uma referência leem de novo quando a revisão muda.
//
// O que o desenho sabe (projeto associado, o que publica, o que referencia) fica num item próprio
// do civil (kFile). Aqui só a parte sem janelas; a tela é MainWindowLinkedData.cpp.
namespace linkeddata {

using Civil = std::map<QString, QByteArray>;

inline const QString kFile = QStringLiteral("InfoModel Links.xml"); // item do civil no desenho
inline const QString kFolder = QStringLiteral("_LinkedData");       // pasta dentro do projeto

QString tr(const char* text);

// ---------------------------------------------------------------- Tipos de objeto
struct TypeDef
{
    const char* kind;   // como em landxml::kindOf ("" = o programa ainda não cria esse objeto)
    const char* folder; // subpasta em _LinkedData
    const char* label;
    const char* icon;
};
const std::vector<TypeDef>& types();
const TypeDef* typeOfKind(const QString& kind); // nullptr: não dá para compartilhar

// ---------------------------------------------------------------- O que fica no desenho
struct Publication
{
    QString id, file; // file = item do civil
};
struct Reference
{
    QString id, file;
    int rev = 0;
    QString hash;
    QStringList profiles; // perfis que vieram da origem (os outros são deste desenho)
};
struct Index
{
    QString drawingId;
    QString project, projectRel; // pasta do projeto: completa e relativa ao desenho
    std::vector<Publication> publications;
    std::vector<Reference> references;

    const Reference* reference(const QString& file) const;
    const Reference* referenceById(const QString& id) const;
    const Publication* publication(const QString& file) const;
    const Publication* publicationById(const QString& id) const;
    void removeReference(const QString& id);
};
Index load(const Civil& civil);
QByteArray save(const Index& index);

// ---------------------------------------------------------------- Pasta do projeto
struct Shortcut
{
    QString path; // arquivo em _LinkedData
    QString id, kind, name, item;
    QString drawingId, source, sourceRel; // desenho de origem: completo e relativo ao projeto
    QString user, coordSystem;
    QDateTime date;
    int rev = 0;
    QString hash;
    bool missing = false; // o objeto foi apagado no desenho de origem
    // Para não ler de novo o que não mudou.
    qint64 size = -1;
    QDateTime modified;
};
// Pasta do projeto a partir da escolhida (quem escolhe a própria _LinkedData quer a de cima).
QString projectRoot(const QString& folder);
bool isProject(const QString& folder);
// Cria _LinkedData e as subpastas que faltarem.
bool createProject(const QString& folder, QString* error);
// Primeira pasta da lista que é um projeto ("" = nenhuma).
QString findProject(const QStringList& candidates);
// Lista os objetos publicados. previous: a lista anterior (só lê os arquivos que mudaram).
std::vector<Shortcut> scan(const QString& project, const std::vector<Shortcut>& previous = {});
const Shortcut* find(const std::vector<Shortcut>& list, const QString& id);
// Lê o arquivo; xml (opcional) recebe o LandXML do objeto, sem a instrução.
bool read(const QString& path, Shortcut& out, QByteArray* xml, QString* error = nullptr);
QString sourcePath(const Shortcut& s, const QString& project); // o desenho de origem neste computador
// O objeto foi publicado pelo arquivo drawingPath?
bool isSource(const Shortcut& s, const QString& project, const QString& drawingPath);

// ---------------------------------------------------------------- Publicar (ao salvar o desenho)
struct PublishContext
{
    QString project, drawingPath, user, coordSystem;
    QStringList create;   // ids que podem ser criados agora (Create Linked Data)
    QStringList takeOver; // ids que passam a vir deste desenho (antes vinham de outro)
};
struct PublishReport
{
    QStringList updated, created, missing; // nomes
    QStringList foreign;                   // nomes que continuam vindo de outro desenho
    QStringList errors;
};
PublishReport publish(const Civil& civil, const Index& index, const PublishContext& ctx);
// Outro objeto (de outro desenho) já usa o arquivo deste item? Devolve qual.
const Shortcut* conflict(const std::vector<Shortcut>& list, const QString& kind, const QString& item, const QString& id);

// ---------------------------------------------------------------- Referências
// Resumo do objeto, sem o estilo; keepProfiles: só estes perfis contam (nullptr = todos).
QString fingerprint(const QByteArray& xml, const QStringList* keepProfiles = nullptr);
QStringList profileNames(const QByteArray& xml);
// O LandXML novo da origem no lugar do antigo: ficam o estilo, os labels e os perfis deste desenho.
// renamed: perfis deste desenho que mudaram de nome porque a origem agora tem um igual.
QByteArray merged(const QByteArray& current, const QByteArray& source, const Reference& ref, QStringList* renamed = nullptr);

// Antes de trocar itens do civil: as referências só aceitam estilo, labels e perfis novos (ou sair
// do desenho), e os itens publicados que mudam de nome continuam publicados. Devolve os nomes dos
// objetos protegidos (vazio = pode aplicar changes, que pode ter ganhado o kFile).
QStringList guard(const Civil& civil, Civil& changes);

} // namespace linkeddata
