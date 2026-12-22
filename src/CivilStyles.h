#pragma once

#include "Entity.h"
#include "Properties.h"

#include <QByteArray>
#include <QString>
#include <QStringList>

class QDomElement;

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

struct KindDef
{
    QString kind; // "Alignment", "Surface", "Point", "ProfileView", "Parcel", "PipeNetwork"
    const char* label;
    const char* icon;
    std::vector<ComponentDef> components;
    std::vector<ParamDef> params;
};

const std::vector<KindDef>& kinds();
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
QStringList names(const std::map<QString, QByteArray>* civil, const QString& kind);
// O estilo com esse nome (ou o Standard).
Style find(const std::map<QString, QByteArray>* civil, const QString& kind, const QString& name);

// Põe a parte no componente (layer, cor, tipo de linha...). Devolve nullptr se o componente
// estiver escondido — quem chama não acrescenta a parte.
std::shared_ptr<Entity> apply(std::shared_ptr<Entity> part, const Style& style, const QString& key);

// ---- Estilo (e tipo, para alinhamentos) gravados no objeto.
struct ObjectStyle
{
    QString style, type;
};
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
