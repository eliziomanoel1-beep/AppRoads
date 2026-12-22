#include "Gis.h"

#include <QRegularExpression>

#include <cmath>

// Sistemas de coordenadas dos arquivos de GIS: códigos EPSG, .prj (WKT) e nomes.
namespace gis {

namespace {

constexpr double kMercatorRadius = 6378137.0;

geo::CoordSystem geographic(geo::Datum d)
{
    geo::CoordSystem cs;
    cs.datum = d;
    cs.projection = geo::Projection::Geographic;
    return cs;
}

geo::CoordSystem utm(geo::Datum d, int zone, bool south)
{
    geo::CoordSystem cs;
    cs.datum = d;
    cs.projection = geo::Projection::Utm;
    cs.zone = zone;
    cs.south = south;
    return cs;
}

// "SIRGAS 2000", "D_SIRGAS_2000", "South_American_Datum_1969"... sem espaços nem sinais, em maiúsculas.
std::optional<geo::Datum> datumFrom(const QString& text)
{
    QString t = text.normalized(QString::NormalizationForm_D).toUpper();
    t.remove(QRegularExpression(QStringLiteral("[^A-Z0-9]")));
    if (t.contains(QLatin1String("SIRGAS")) || t.contains(QLatin1String("SISTEMADEREFERENCIAGEOCENTRICO")))
        return geo::Datum::Sirgas2000;
    if (t.contains(QLatin1String("SAD69")) || t.contains(QLatin1String("SAD1969")) || t.contains(QLatin1String("SOUTHAMERICAN1969"))
        || t.contains(QLatin1String("SOUTHAMERICANDATUM1969")))
        return geo::Datum::Sad69;
    if (t.contains(QLatin1String("CORREGOALEGRE")))
        return geo::Datum::CorregoAlegre;
    if (t.contains(QLatin1String("WGS84")) || t.contains(QLatin1String("WGS1984")) || t.contains(QLatin1String("WORLDGEODETICSYSTEM1984")))
        return geo::Datum::Wgs84;
    return std::nullopt;
}

struct UtmRange
{
    int first, last; // códigos EPSG
    geo::Datum datum;
    int zone; // fuso do primeiro
    bool south;
};
const std::vector<UtmRange>& utmRanges()
{
    using geo::Datum;
    static const std::vector<UtmRange> r = {
        {31965, 31976, Datum::Sirgas2000, 11, false}, {6210, 6211, Datum::Sirgas2000, 23, false},
        {31977, 31985, Datum::Sirgas2000, 17, true},  {5396, 5396, Datum::Sirgas2000, 26, true},
        {32601, 32660, Datum::Wgs84, 1, false},       {32701, 32760, Datum::Wgs84, 1, true},
        {29168, 29172, Datum::Sad69, 18, false},      {29187, 29195, Datum::Sad69, 17, true},
        {22521, 22525, Datum::CorregoAlegre, 21, true}};
    return r;
}

} // namespace

QString Crs::name() const
{
    switch (kind) {
    case Kind::System: return cs.name();
    case Kind::WebMercator: return QStringLiteral("WGS 84 / Web Mercator");
    case Kind::Unknown: break;
    }
    return label;
}

Crs Crs::wgs84() { return of(geographic(geo::Datum::Wgs84)); }

Crs crsFromEpsg(int code)
{
    switch (code) {
    case 4674: case 4989: case 4988: return Crs::of(geographic(geo::Datum::Sirgas2000));
    case 4326: case 4979: return Crs::wgs84();
    case 4618: return Crs::of(geographic(geo::Datum::Sad69));
    case 4225: return Crs::of(geographic(geo::Datum::CorregoAlegre));
    case 3857: case 900913: case 3785: case 102100: case 102113: {
        Crs c;
        c.kind = Crs::Kind::WebMercator;
        return c;
    }
    default: break;
    }
    for (const UtmRange& r : utmRanges())
        if (code >= r.first && code <= r.last)
            return Crs::of(utm(r.datum, r.zone + code - r.first, r.south));
    Crs c;
    if (code > 0)
        c.label = QStringLiteral("EPSG:%1").arg(code);
    return c;
}

int epsgOf(const geo::CoordSystem& cs)
{
    if (cs.projection == geo::Projection::Geographic) {
        switch (cs.datum) {
        case geo::Datum::Sirgas2000: return 4674;
        case geo::Datum::Wgs84: return 4326;
        case geo::Datum::Sad69: return 4618;
        case geo::Datum::CorregoAlegre: return 4225;
        }
    }
    if (cs.projection == geo::Projection::Utm)
        for (const UtmRange& r : utmRanges())
            if (r.datum == cs.datum && r.south == cs.south && cs.zone >= r.zone && cs.zone <= r.zone + r.last - r.first)
                return r.first + cs.zone - r.zone;
    return 0;
}

Crs crsFromName(const QString& name)
{
    Crs c;
    c.label = name.trimmed();
    if (name.contains(QLatin1String("Pseudo-Mercator"), Qt::CaseInsensitive) || name.contains(QLatin1String("Web_Mercator"), Qt::CaseInsensitive)
        || name.contains(QLatin1String("Web Mercator"), Qt::CaseInsensitive)) {
        c.kind = Crs::Kind::WebMercator;
        return c;
    }
    const auto datum = datumFrom(name);
    static const QRegularExpression zone(QStringLiteral("(?:UTM|zone|fuso)[ _]*(?:zone[ _]*)?(\\d{1,2})[ _]*([NS])?"),
                                         QRegularExpression::CaseInsensitiveOption);
    const QRegularExpressionMatch m = zone.match(name);
    if (!datum || !m.hasMatch() || m.captured(2).isEmpty())
        return c;
    const int z = m.captured(1).toInt();
    if (z < 1 || z > 60)
        return c;
    return Crs::of(utm(*datum, z, m.captured(2).toUpper() == QLatin1String("S")));
}

Crs crsFromWkt(const QString& wkt)
{
    Crs c;
    static const QRegularExpression firstName(QStringLiteral("^\\s*\\w+\\s*\\[\\s*\"([^\"]*)\""));
    if (const QRegularExpressionMatch m = firstName.match(wkt); m.hasMatch())
        c.label = m.captured(1);
    if (wkt.trimmed().isEmpty())
        return c;
    if (wkt.contains(QLatin1String("Mercator_Auxiliary_Sphere"), Qt::CaseInsensitive)
        || wkt.contains(QLatin1String("Popular Visualisation"), Qt::CaseInsensitive)
        || wkt.contains(QLatin1String("Pseudo-Mercator"), Qt::CaseInsensitive)) {
        c.kind = Crs::Kind::WebMercator;
        return c;
    }
    const auto datum = datumFrom(wkt);
    if (!datum)
        return c;
    const bool projected = wkt.contains(QLatin1String("PROJCS"), Qt::CaseInsensitive) || wkt.contains(QLatin1String("PROJCRS"), Qt::CaseInsensitive)
                           || wkt.contains(QLatin1String("PROJECTEDCRS"), Qt::CaseInsensitive);
    if (!projected)
        return Crs::of(geographic(*datum));
    // Parâmetros da projeção: "Central_Meridian", "Longitude of natural origin"...
    static const QRegularExpression param(QStringLiteral("PARAMETER\\s*\\[\\s*\"([^\"]*)\"\\s*,\\s*([-+0-9.eE]+)"),
                                          QRegularExpression::CaseInsensitiveOption);
    double cm = NAN, k = NAN, fe = NAN, fn = NAN, lat0 = 0;
    for (auto it = param.globalMatch(wkt); it.hasNext();) {
        const QRegularExpressionMatch m = it.next();
        const QString n = m.captured(1).toLower().replace(QLatin1Char('_'), QLatin1Char(' '));
        const double v = m.captured(2).toDouble();
        if (n == QLatin1String("central meridian") || n == QLatin1String("longitude of natural origin"))
            cm = v;
        else if (n.startsWith(QLatin1String("scale factor")))
            k = v;
        else if (n == QLatin1String("false easting"))
            fe = v;
        else if (n == QLatin1String("false northing"))
            fn = v;
        else if (n == QLatin1String("latitude of origin") || n == QLatin1String("latitude of natural origin"))
            lat0 = v;
    }
    const bool tm = wkt.contains(QRegularExpression(QStringLiteral("Transverse[ _]Mercator"), QRegularExpression::CaseInsensitiveOption));
    // Unidade diferente de metro (pés): não é nenhum dos sistemas do programa.
    static const QRegularExpression foot(QStringLiteral("\"[^\"]*(foot|feet)[^\"]*\""), QRegularExpression::CaseInsensitiveOption);
    if (!tm || !std::isfinite(cm) || !std::isfinite(fe) || !std::isfinite(fn) || std::abs(lat0) > 1e-9 || foot.match(wkt).hasMatch())
        return c;
    if (std::abs(k - 0.9996) < 1e-9 && std::abs(fe - 500000) < 1e-3 && (std::abs(fn) < 1e-3 || std::abs(fn - 1e7) < 1e-3)) {
        const double z = (cm + 183.0) / 6.0;
        if (std::abs(z - std::round(z)) < 1e-6 && z > 0.5 && z < 60.5)
            return Crs::of(utm(*datum, int(std::round(z)), fn > 1.0));
        return c;
    }
    geo::CoordSystem ltm;
    ltm.datum = *datum;
    ltm.projection = geo::Projection::Ltm;
    ltm.centralMeridian = cm;
    ltm.south = fn > 1.0;
    if (std::abs(k - ltm.scaleFactor()) < 1e-9 && std::abs(fe - ltm.falseEasting()) < 1e-3 && std::abs(fn - ltm.falseNorthing()) < 1e-3)
        return Crs::of(ltm);
    return c;
}

QString wktOf(const geo::CoordSystem& cs)
{
    QString geogcs, projected;
    switch (cs.datum) {
    case geo::Datum::Sirgas2000:
        geogcs = QStringLiteral("GEOGCS[\"GCS_SIRGAS_2000\",DATUM[\"D_SIRGAS_2000\",SPHEROID[\"GRS_1980\",6378137.0,298.257222101]]");
        projected = QStringLiteral("SIRGAS_2000");
        break;
    case geo::Datum::Wgs84:
        geogcs = QStringLiteral("GEOGCS[\"GCS_WGS_1984\",DATUM[\"D_WGS_1984\",SPHEROID[\"WGS_1984\",6378137.0,298.257223563]]");
        projected = QStringLiteral("WGS_1984");
        break;
    case geo::Datum::Sad69:
        geogcs = QStringLiteral("GEOGCS[\"GCS_South_American_1969\",DATUM[\"D_South_American_1969\",SPHEROID[\"GRS_1967_Truncated\",6378160.0,298.25]]");
        projected = QStringLiteral("SAD_1969");
        break;
    case geo::Datum::CorregoAlegre:
        geogcs = QStringLiteral("GEOGCS[\"GCS_Corrego_Alegre\",DATUM[\"D_Corrego_Alegre\",SPHEROID[\"International_1924\",6378388.0,297.0]]");
        projected = QStringLiteral("Corrego_Alegre");
        break;
    }
    geogcs += QStringLiteral(",PRIMEM[\"Greenwich\",0.0],UNIT[\"Degree\",0.0174532925199433]]");
    if (cs.projection == geo::Projection::Geographic)
        return geogcs;
    const QString hemisphere = cs.south ? QStringLiteral("S") : QStringLiteral("N");
    projected += cs.projection == geo::Projection::Utm
                     ? QStringLiteral("_UTM_Zone_%1%2").arg(cs.zone).arg(hemisphere)
                     : QStringLiteral("_LTM_MC_%1%2").arg(QString::number(cs.centralMeridian, 'f', 1), hemisphere);
    return QStringLiteral("PROJCS[\"%1\",%2,PROJECTION[\"Transverse_Mercator\"],PARAMETER[\"False_Easting\",%3],"
                          "PARAMETER[\"False_Northing\",%4],PARAMETER[\"Central_Meridian\",%5],PARAMETER[\"Scale_Factor\",%6],"
                          "PARAMETER[\"Latitude_Of_Origin\",0.0],UNIT[\"Meter\",1.0]]")
        .arg(projected, geogcs, QString::number(cs.falseEasting(), 'f', 1), QString::number(cs.falseNorthing(), 'f', 1),
             QString::number(cs.centralMeridianDeg(), 'f', 6), QString::number(cs.scaleFactor(), 'f', 6));
}

WorldPoint toDrawing(const Crs& from, const geo::CoordSystem& to, const WorldPoint& p)
{
    switch (from.kind) {
    case Crs::Kind::System: return geo::transform(from.cs, to, p);
    case Crs::Kind::WebMercator: {
        const double lon = p.x / kMercatorRadius * 180.0 / kPi;
        const double lat = std::atan(std::sinh(p.y / kMercatorRadius)) * 180.0 / kPi;
        return geo::transform(geographic(geo::Datum::Wgs84), to, {lon, lat});
    }
    case Crs::Kind::Unknown: break;
    }
    return p;
}

geo::CoordSystem drawingSystemFor(const Crs& file, const WorldPoint& sample)
{
    if (file.kind == Crs::Kind::System && file.cs.projection != geo::Projection::Geographic)
        return file.cs;
    // Em graus (ou Web Mercator): UTM do fuso do lugar; WGS 84 vira SIRGAS 2000, o datum oficial no Brasil.
    geo::Datum datum = file.kind == Crs::Kind::System ? file.cs.datum : geo::Datum::Wgs84;
    const WorldPoint ll = toDrawing(file, geographic(datum), sample);
    const bool brazil = ll.x > -74.5 && ll.x < -28.0 && ll.y > -34.5 && ll.y < 5.5;
    if (datum == geo::Datum::Wgs84 && brazil)
        datum = geo::Datum::Sirgas2000;
    return utm(datum, geo::utmZoneFor(ll.x), ll.y < 0);
}

} // namespace gis
