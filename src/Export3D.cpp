#include "Export3D.h"

#include "CivilEntity.h"
#include "Document.h"
#include "Modeler.h"
#include "Solid3D.h"

#include <QCoreApplication>
#include <QDataStream>
#include <QDateTime>
#include <QFile>
#include <QSaveFile>
#include <QUuid>

#include <cmath>
#include <vector>

namespace export3d {

namespace {

QString tr(const char* s) { return QCoreApplication::translate("export3d", s); }

struct Mesh
{
    const ModelerEntity* entity;
    bool terrain;
    int civil = 0; // 0 sólido, 1 tubo, 2 estrutura (poço)
    QString name;
};

std::vector<Mesh> meshes(const Document& doc)
{
    std::vector<Mesh> out;
    for (const auto& [id, e] : doc.entities()) {
        if (e->type() == EntityType::Civil && e->space == 0) {
            // Objetos de civil: a malha da superfície, os cilindros dos tubos e das estruturas.
            const auto& c = static_cast<const CivilEntity&>(*e);
            for (const EntityPtr& part : c.model3d())
                if (part->type() == EntityType::Modeler) {
                    const auto& m = static_cast<const ModelerEntity&>(*part);
                    if (!m.tris.empty() && !m.fverts.empty())
                        out.push_back({&m, c.kind == CivilEntity::Kind::Surface,
                                       c.kind == CivilEntity::Kind::Pipe ? 1 : c.kind == CivilEntity::Kind::Structure ? 2 : 0, c.name});
                }
            continue;
        }
        if (e->type() != EntityType::Modeler || e->space != 0)
            continue;
        const auto& m = static_cast<const ModelerEntity&>(*e);
        if (m.tris.empty() || m.fverts.empty())
            continue;
        out.push_back({&m, !m.isOwnSolid()});
    }
    return out;
}

bool save(const QString& path, const QByteArray& data, QString* error)
{
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(data) != data.size() || !f.commit()) {
        if (error)
            *error = f.errorString();
        return false;
    }
    return true;
}

// GUID do IFC: 128 bits em 22 caracteres (base 64 própria do IFC).
QString ifcGuid()
{
    static const char* chars = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz_$";
    const QByteArray b = QUuid::createUuid().toRfc4122();
    QString out;
    auto put = [&](unsigned long long v, int n) {
        QString part;
        for (int i = 0; i < n; ++i) {
            part.prepend(QLatin1Char(chars[v % 64]));
            v /= 64;
        }
        out += part;
    };
    put((unsigned char)b[0], 2);
    for (int i = 1; i < 16; i += 3)
        put((unsigned long long)(unsigned char)b[i] << 16 | (unsigned long long)(unsigned char)b[i + 1] << 8 | (unsigned char)b[i + 2], 4);
    return out;
}

QString ifcText(QString s)
{
    s.replace(QLatin1Char('\\'), QStringLiteral("\\\\")).replace(QLatin1Char('\''), QStringLiteral("''"));
    QString out;
    for (const QChar c : s)
        out += c.unicode() < 128 ? QString(c) : QStringLiteral("\\X2\\%1\\X0\\").arg(int(c.unicode()), 4, 16, QLatin1Char('0')).toUpper();
    return out;
}

QString real(double v)
{
    QString s = QString::number(v, 'f', 6);
    while (s.endsWith(QLatin1Char('0')))
        s.chop(1);
    return s;
}

} // namespace

int writeStl(const QString& path, const Document& doc, QString* error)
{
    QByteArray data;
    QDataStream out(&data, QIODevice::WriteOnly);
    out.setByteOrder(QDataStream::LittleEndian);
    out.setFloatingPointPrecision(QDataStream::SinglePrecision);
    QByteArray header("InfoModel 3D STL (meters)");
    header.resize(80, ' ');
    out.writeRawData(header.constData(), 80);
    quint32 count = 0;
    out << count;
    for (const Mesh& m : meshes(doc))
        for (const auto& t : m.entity->tris) {
            const auto& a = m.entity->fverts[size_t(t[0])];
            const auto& b = m.entity->fverts[size_t(t[1])];
            const auto& c = m.entity->fverts[size_t(t[2])];
            const double ux = b.x - a.x, uy = b.y - a.y, uz = b.z - a.z, vx = c.x - a.x, vy = c.y - a.y, vz = c.z - a.z;
            double nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx;
            const double len = std::sqrt(nx * nx + ny * ny + nz * nz);
            if (len > 0) {
                nx /= len;
                ny /= len;
                nz /= len;
            }
            out << float(nx) << float(ny) << float(nz);
            for (const auto* p : {&a, &b, &c})
                out << float(p->x) << float(p->y) << float(p->z);
            out << quint16(0);
            ++count;
        }
    if (count == 0) {
        if (error)
            *error = tr("there are no 3D solids or surfaces in the Model");
        return 0;
    }
    QDataStream fix(&data, QIODevice::ReadWrite);
    fix.setByteOrder(QDataStream::LittleEndian);
    fix.device()->seek(80);
    fix << count;
    return save(path, data, error) ? int(count) : 0;
}

int writeIfc(const QString& path, const Document& doc, const QString& fileName, QString* error)
{
    const std::vector<Mesh> list = meshes(doc);
    if (list.empty()) {
        if (error)
            *error = tr("there are no 3D solids or surfaces in the Model");
        return 0;
    }
    // Origem do terreno perto dos objetos (coordenadas UTM grandes perdem precisão nos visualizadores).
    double ox = 0, oy = 0;
    {
        double minX = 1e300, minY = 1e300;
        for (const Mesh& m : list)
            for (const auto& v : m.entity->fverts) {
                minX = std::min(minX, v.x);
                minY = std::min(minY, v.y);
            }
        ox = std::floor(minX / 100.0) * 100.0;
        oy = std::floor(minY / 100.0) * 100.0;
    }
    QStringList d;
    int n = 0;
    auto add = [&](const QString& s) {
        d << QStringLiteral("#%1=%2;").arg(++n).arg(s);
        return n;
    };
    auto ref = [](int i) { return QStringLiteral("#%1").arg(i); };
    const int person = add(QStringLiteral("IFCPERSON($,$,'',$,$,$,$,$)"));
    const int org = add(QStringLiteral("IFCORGANIZATION($,'InfoModel 3D',$,$,$)"));
    const int po = add(QStringLiteral("IFCPERSONANDORGANIZATION(%1,%2,$)").arg(ref(person), ref(org)));
    const int app = add(QStringLiteral("IFCAPPLICATION(%1,'%2','InfoModel 3D','InfoModel3D')").arg(ref(org), QCoreApplication::applicationVersion()));
    const int owner = add(QStringLiteral("IFCOWNERHISTORY(%1,%2,$,.ADDED.,$,$,$,%3)").arg(ref(po), ref(app)).arg(QDateTime::currentSecsSinceEpoch()));
    const int origin = add(QStringLiteral("IFCCARTESIANPOINT((0.,0.,0.))"));
    const int zdir = add(QStringLiteral("IFCDIRECTION((0.,0.,1.))"));
    const int xdir = add(QStringLiteral("IFCDIRECTION((1.,0.,0.))"));
    const int axis = add(QStringLiteral("IFCAXIS2PLACEMENT3D(%1,%2,%3)").arg(ref(origin), ref(zdir), ref(xdir)));
    const int context = add(QStringLiteral("IFCGEOMETRICREPRESENTATIONCONTEXT($,'Model',3,1.E-05,%1,$)").arg(ref(axis)));
    const int body = add(QStringLiteral("IFCGEOMETRICREPRESENTATIONSUBCONTEXT('Body','Model',*,*,*,*,%1,$,.MODEL_VIEW.,$)").arg(ref(context)));
    const int unitLen = add(QStringLiteral("IFCSIUNIT(*,.LENGTHUNIT.,$,.METRE.)"));
    const int unitArea = add(QStringLiteral("IFCSIUNIT(*,.AREAUNIT.,$,.SQUARE_METRE.)"));
    const int unitVol = add(QStringLiteral("IFCSIUNIT(*,.VOLUMEUNIT.,$,.CUBIC_METRE.)"));
    const int unitAng = add(QStringLiteral("IFCSIUNIT(*,.PLANEANGLEUNIT.,$,.RADIAN.)"));
    const int units = add(QStringLiteral("IFCUNITASSIGNMENT((%1,%2,%3,%4))").arg(ref(unitLen), ref(unitArea), ref(unitVol), ref(unitAng)));
    const int project = add(QStringLiteral("IFCPROJECT('%1',%2,'%3',$,$,$,$,(%4),%5)")
                                .arg(ifcGuid(), ref(owner), ifcText(fileName), ref(context), ref(units)));
    const int siteOrigin = add(QStringLiteral("IFCCARTESIANPOINT((%1,%2,0.))").arg(real(ox), real(oy)));
    const int siteAxis = add(QStringLiteral("IFCAXIS2PLACEMENT3D(%1,$,$)").arg(ref(siteOrigin)));
    const int sitePlace = add(QStringLiteral("IFCLOCALPLACEMENT($,%1)").arg(ref(siteAxis)));
    const int site = add(QStringLiteral("IFCSITE('%1',%2,'%3',$,$,%4,$,$,.ELEMENT.,$,$,$,$,$)")
                             .arg(ifcGuid(), ref(owner), ifcText(tr("Site")), ref(sitePlace)));
    add(QStringLiteral("IFCRELAGGREGATES('%1',%2,$,$,%3,(%4))").arg(ifcGuid(), ref(owner), ref(project), ref(site)));
    QStringList products;
    int solids = 0, terrains = 0;
    for (const Mesh& m : list) {
        QStringList pts, tris;
        for (const auto& v : m.entity->fverts)
            pts << QStringLiteral("(%1,%2,%3)").arg(real(v.x - ox), real(v.y - oy), real(v.z));
        for (const auto& t : m.entity->tris)
            tris << QStringLiteral("(%1,%2,%3)").arg(t[0] + 1).arg(t[1] + 1).arg(t[2] + 1);
        const int list3d = add(QStringLiteral("IFCCARTESIANPOINTLIST3D((%1))").arg(pts.join(QLatin1Char(','))));
        const int faces = add(QStringLiteral("IFCTRIANGULATEDFACESET(%1,$,%2,(%3),$)")
                                  .arg(ref(list3d), m.terrain ? QStringLiteral(".F.") : QStringLiteral(".T."), tris.join(QLatin1Char(','))));
        const int rep = add(QStringLiteral("IFCSHAPEREPRESENTATION(%1,'Body','Tessellation',(%2))").arg(ref(body), ref(faces)));
        const int shape = add(QStringLiteral("IFCPRODUCTDEFINITIONSHAPE($,$,(%1))").arg(ref(rep)));
        const int place = add(QStringLiteral("IFCLOCALPLACEMENT(%1,%2)").arg(ref(sitePlace), ref(axis)));
        const QString layer = ifcText(m.entity->props.layer);
        const QString nm = ifcText(m.name);
        const int product = m.terrain
                                ? add(QStringLiteral("IFCGEOGRAPHICELEMENT('%1',%2,'%3',$,$,%4,%5,$,.TERRAIN.)")
                                          .arg(ifcGuid(), ref(owner), m.name.isEmpty() ? tr("Terrain") + QStringLiteral(" %1").arg(++terrains) : nm,
                                               ref(place), ref(shape)))
                            : m.civil == 1
                                ? add(QStringLiteral("IFCPIPESEGMENT('%1',%2,'%3',$,$,%4,%5,$,.RIGIDSEGMENT.)").arg(ifcGuid(), ref(owner), nm, ref(place), ref(shape)))
                            : m.civil == 2
                                ? add(QStringLiteral("IFCDISTRIBUTIONCHAMBERELEMENT('%1',%2,'%3',$,$,%4,%5,$,.MANHOLE.)")
                                          .arg(ifcGuid(), ref(owner), nm, ref(place), ref(shape)))
                                : add(QStringLiteral("IFCBUILDINGELEMENTPROXY('%1',%2,'%3','%4',$,%5,%6,$,.NOTDEFINED.)")
                                          .arg(ifcGuid(), ref(owner), tr("Solid") + QStringLiteral(" %1").arg(++solids), layer, ref(place), ref(shape)));
        products << ref(product);
    }
    add(QStringLiteral("IFCRELCONTAINEDINSPATIALSTRUCTURE('%1',%2,$,$,(%3),%4)")
            .arg(ifcGuid(), ref(owner), products.join(QLatin1Char(',')), ref(site)));
    QString text;
    text += QStringLiteral("ISO-10303-21;\nHEADER;\nFILE_DESCRIPTION(('ViewDefinition [ReferenceView]'),'2;1');\n");
    text += QStringLiteral("FILE_NAME('%1','%2',(''),('InfoModel 3D'),'InfoModel 3D','InfoModel 3D','');\n")
                .arg(ifcText(fileName), QDateTime::currentDateTime().toString(Qt::ISODate));
    text += QStringLiteral("FILE_SCHEMA(('IFC4'));\nENDSEC;\nDATA;\n");
    text += d.join(QLatin1Char('\n'));
    text += QStringLiteral("\nENDSEC;\nEND-ISO-10303-21;\n");
    return save(path, text.toLatin1(), error) ? int(list.size()) : 0;
}

} // namespace export3d
