#pragma once

#include "Entity.h"
#include "Properties.h"

#include <QByteArray>
#include <QString>
#include <QStringList>
#include <QVariant>

class QDomElement;

#include <deque>
#include <map>
#include <memory>
#include <vector>

// Estilos dos objetos de civil (alinhamento, superfície, pontos, vista de perfil, lotes, redes).
// Um estilo diz, para cada componente do objeto (reta, curva, estacas, curvas de nível...), se ele
// aparece e com que layer, cor, tipo de linha, escala do tipo de linha e espessura; e alguns
// parâmetros (altura dos textos, tamanho das marcas...). Os estilos ficam no próprio desenho, num
// item especial do civil (kFile); cada objeto guarda o nome do seu estilo no LandXML
// (<Feature code="InfoModelStyle">). Sem estilo (ou estilo apagado) = "Standard".
namespace civilstyle {

inline const QString kFile = QStringLiteral("InfoModel Styles.xml");
inline const QString kStandard = QStringLiteral("Standard");

bool isStylesFile(const QString& file);

// ---- O que cada tipo de objeto tem (fixo no programa).
struct ComponentDef
{
    QString key;
    const char* label; // traduzido com QCoreApplication::translate("civilstyle", label)
    QString layer;     // layer padrão
    bool visible = true;
    QString view = QStringLiteral("plan"); // direção de vista: plan, model, profile, section
};

struct ParamDef
{
    QString key;
    const char* label;
    double value; // padrão
    double min, max;
    int decimals;
    QStringList choices; // não vazio: lista (o valor é o índice)
};

// Lugar de label num estilo de objeto (ex.: "estaca principal" do alinhamento), que aponta para
// um estilo de label do tipo labelKind.
struct LabelSlot
{
    QString key;
    const char* label;
    QString labelKind;
};

struct KindDef
{
    QString kind; // "Alignment", "Surface", "Point", "ProfileView", "Parcel", "PipeNetwork"; labels: "Label.*"
    const char* label;
    const char* icon;
    std::vector<ComponentDef> components;
    std::vector<ParamDef> params;
    std::vector<LabelSlot> labelSlots; // estilos de objeto: os labels que ele usa
    // Estilos de label: campos que o conteúdo pode usar e o conteúdo padrão.
    bool isLabel = false;
    QStringList fields;
    const char* content = nullptr;
};

const std::deque<KindDef>& kinds(); // objetos e labels
// Outros módulos (drenagem...) acrescentam seus tipos de objeto e de label na partida do programa,
// antes de abrir desenhos. Os textos (label dos tipos, lugares, componentes) com
// QT_TRANSLATE_NOOP("civilstyle", ...). Um tipo com o mesmo nome troca o anterior.
void registerKind(const KindDef& kind);
bool isLabelKind(const QString& kind);

// ---- Biblioteca de campos dos labels. Cada campo tem um tipo, que diz em que formatos ele pode
// aparecer. No conteúdo: {Campo} ou {Campo:formato}. O formato é a unidade (ou o modo) e, no fim,
// opcional, ".N" casas decimais; "+" na frente mostra o sinal sempre. Exemplos: {Grade:m/m.4},
// {Grade:1:x.1}, {Length:cm.0}, {Grade:+%.2}. Campos sim/não: {Bedding:Com berço/Sem berço}
// (texto do sim / texto do não; sem formato = Sim/Não).
// Os valores chegam na unidade base: metros, %, m², m³; estacas já como texto (200+10.00).
enum class FieldType { Text, Number, Integer, Length, Elevation, Station, Grade, Area, Volume, Bool };
struct FieldDef
{
    QString key;
    const char* label; // traduzido no contexto "civilstyle"
    FieldType type = FieldType::Text;
};
void registerField(const FieldDef& field); // mesmo nome troca o anterior
const FieldDef* fieldDef(const QString& field);
QString fieldLabel(const QString& field); // nome do campo para mostrar
FieldType fieldType(const QString& field);
// Formatos de um tipo: (código, nome para mostrar). O primeiro é o padrão ("").
std::vector<std::pair<QString, QString>> fieldFormats(FieldType type);
bool fieldHasDecimals(FieldType type);
// Um valor no formato (precision = casas do estilo, se o formato não disser).
QString formatField(const QVariant& value, FieldType type, const QString& format, int precision);
// Valor de exemplo de um campo (prévia dos estilos).
QVariant sampleValue(const QString& field);
// Direções de vista (como no Civil 3D): Plan (planta), Model (3D: Object Viewer e viewports 3D),
// Profile (vistas de perfil) e Section (vistas de seção). Cada tipo tem as que usa.
QStringList viewsOf(const QString& kind);
QString viewLabel(const QString& view);
const KindDef* kindDef(const QString& kind);
QString tr(const char* text);

// Tipos de alinhamento (como guardados no LandXML).
const QStringList& alignmentTypes(); // Centerline, Offset, Curb Return, Rail, Miscellaneous
QString alignmentTypeLabel(const QString& type);

// ---- Um estilo.
struct Component
{
    QString key; // os das vistas que não são a planta começam pela vista: "model.triangles"
    bool visible = true;
    EntityProps props; // props.layer vazio = layer padrão do componente
};

struct Style
{
    QString kind, name, desc;
    std::vector<Component> components;
    std::map<QString, double> params;
    QString content;                     // estilos de label: o texto, com campos {Station}, {Elevation}...
    std::map<QString, QString> labels;   // estilos de objeto: lugar de label -> estilo de label ("" = nenhum)

    const Component* component(const QString& key) const;
    Component* component(const QString& key);
    bool visible(const QString& key) const;
    double param(const QString& key) const; // padrão se não houver
};

Style standard(const QString& kind);
// Os estilos do desenho: sempre começa pelo Standard de cada tipo (o do desenho, se foi mudado).
std::vector<Style> load(const std::map<QString, QByteArray>* civil);
std::vector<Style> load(const QByteArray& xml);
QByteArray save(const std::vector<Style>& styles);
std::vector<Style> ofKind(const std::vector<Style>& all, const QString& kind);
// Nomes dos estilos de label, por tipo de label (para escolher nos estilos de objeto).
std::map<QString, QStringList> labelNames(const std::vector<Style>& all);
QStringList names(const std::map<QString, QByteArray>* civil, const QString& kind);
// O estilo com esse nome (ou o Standard).
Style find(const std::map<QString, QByteArray>* civil, const QString& kind, const QString& name);

// Põe a parte no componente (layer, cor, tipo de linha...). Devolve nullptr se o componente
// estiver escondido — quem chama não acrescenta a parte.
std::shared_ptr<Entity> apply(std::shared_ptr<Entity> part, const Style& style, const QString& key);

// ---- Labels.
inline const QString kNoLabel = QStringLiteral("<none>");
// Estilo de label usado pelo lugar slot do estilo de objeto (name vazio = sem label).
Style labelStyle(const std::map<QString, QByteArray>* civil, const Style& objectStyle, const QString& slot);
// Valores dos campos: texto pronto ou número (formatado com a precisão do estilo de label).
using FieldValues = std::map<QString, QVariant>;
// O texto do label: troca {Campo} pelos valores; uma linha com campo vazio sai.
QString labelText(const Style& label, const FieldValues& values);
// Altura do texto: a do estilo, ou automática (autoHeight) se o estilo diz 0.
double labelHeight(const Style& label, double autoHeight);
// O texto no lugar: âncora + deslocamento do estilo (no sentido do texto), giro extra do estilo,
// layer, cor... do componente "text". nullptr se o estilo é vazio, o texto é vazio ou escondido.
std::shared_ptr<Entity> labelEntity(const Style& label, const WorldPoint& anchor, double angle, const QString& text, double autoHeight);

// ---- Estilo (e tipo, para alinhamentos) gravados no objeto.
struct ObjectStyle
{
    QString style, type;
    // Labels só deste objeto: lugar de label -> estilo de label (troca o do estilo do objeto;
    // kNoLabel = sem label). Gravados como Property label="label.<lugar>".
    std::map<QString, QString> labels;
};
// O estilo do objeto com os labels próprios do objeto por cima.
Style styleFor(const std::map<QString, QByteArray>* civil, const QString& kind, const ObjectStyle& os);
ObjectStyle objectStyle(const QByteArray& xml);
ObjectStyle objectStyleOf(const QDomElement& item); // o elemento do objeto (Alignment, Surface, CgPoints...)
QByteArray withObjectStyle(const QByteArray& xml, const ObjectStyle& s);
// Passa estilo e tipo do LandXML antigo para o novo (os editores refazem o XML do zero).
QByteArray carry(const QByteArray& from, const QByteArray& to);
// Tipo de objeto do estilo para um item do civil ("" se não tiver estilos).
QString kindOfItem(const QByteArray& xml);
// Quantos objetos usam o estilo.
int usage(const std::map<QString, QByteArray>& civil, const QString& kind, const QString& name);

} // namespace civilstyle
