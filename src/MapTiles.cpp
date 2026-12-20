#include "MapTiles.h"

#include <QDir>
#include <QFileInfo>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSaveFile>
#include <QStandardPaths>

#include <algorithm>
#include <cmath>

namespace {
constexpr double kPiM = 3.14159265358979323846;
constexpr int kMaxRunning = 2;     // política do OSM: no máximo 2 conexões
constexpr qint64 kMaxAgeDays = 7;  // política do OSM: guardar pelo menos 7 dias
} // namespace

namespace maptiles {

MapSource openStreetMap()
{
    MapSource s;
    s.id = QStringLiteral("osm");
    s.name = QStringLiteral("OpenStreetMap");
    s.urlTemplate = QStringLiteral("https://tile.openstreetmap.org/{z}/{x}/{y}.png");
    s.attribution = QStringLiteral("© OpenStreetMap contributors");
    s.maxZoom = 19;
    return s;
}

void tileToLatLon(int z, double tx, double ty, double& lat, double& lon)
{
    const double n = std::pow(2.0, z);
    lon = tx / n * 360.0 - 180.0;
    lat = std::atan(std::sinh(kPiM * (1.0 - 2.0 * ty / n))) * 180.0 / kPiM;
}

void latLonToTile(int z, double lat, double lon, double& tx, double& ty)
{
    const double n = std::pow(2.0, z);
    lat = std::clamp(lat, -85.05112878, 85.05112878);
    const double r = lat * kPiM / 180.0;
    tx = (lon + 180.0) / 360.0 * n;
    ty = (1.0 - std::log(std::tan(r) + 1.0 / std::cos(r)) / kPiM) / 2.0 * n;
}

} // namespace maptiles

TileStore::TileStore(QObject* parent)
    : QObject(parent)
    , m_source(maptiles::openStreetMap())
{
}

void TileStore::setSource(const MapSource& source)
{
    if (source.id == m_source.id)
        return;
    m_source = source;
    m_memory.clear();
    m_queue.clear();
    m_failed.clear();
}

QString TileStore::cachePath(const TileKey& k) const
{
    return QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + QStringLiteral("/tiles/%1/%2/%3/%4.png")
        .arg(m_source.id).arg(k.z).arg(k.x).arg(k.y);
}

const QImage* TileStore::tile(const TileKey& key, bool request)
{
    if (const QImage* img = m_memory.object(key))
        return img;
    const QString path = cachePath(key);
    const QFileInfo info(path);
    if (info.exists()) {
        auto* img = new QImage(path);
        if (!img->isNull()) {
            m_memory.insert(key, img);
            // Velho: usa assim mesmo e pede de novo em segundo plano.
            if (request && info.lastModified().daysTo(QDateTime::currentDateTime()) > kMaxAgeDays && !m_pending.contains(key)) {
                m_pending.insert(key);
                m_queue.push_back(key);
                startNext();
            }
            return m_memory.object(key);
        }
        delete img;
    }
    if (request && !m_pending.contains(key) && !m_failed.contains(key)) {
        m_pending.insert(key);
        m_queue.push_back(key);
        startNext();
    }
    return nullptr;
}

void TileStore::dropQueued()
{
    for (const TileKey& k : m_queue)
        m_pending.remove(k);
    m_queue.clear();
}

void TileStore::startNext()
{
    if (!m_net)
        m_net = new QNetworkAccessManager(this);
    while (m_running < kMaxRunning && !m_queue.empty()) {
        // O mais recente primeiro: é o que está na tela agora.
        const TileKey key = m_queue.back();
        m_queue.pop_back();
        QString url = m_source.urlTemplate;
        url.replace(QLatin1String("{z}"), QString::number(key.z))
            .replace(QLatin1String("{x}"), QString::number(key.x))
            .replace(QLatin1String("{y}"), QString::number(key.y));
        QNetworkRequest req{QUrl(url)};
        req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("InfoModel3D/1.0 (desktop CAD; road design)"));
        req.setTransferTimeout(20000);
        ++m_running;
        QNetworkReply* reply = m_net->get(req);
        connect(reply, &QNetworkReply::finished, this, [this, reply, key] { finished(reply, key); });
    }
}

void TileStore::finished(QNetworkReply* reply, const TileKey& key)
{
    --m_running;
    m_pending.remove(key);
    const QByteArray data = reply->readAll();
    const bool ok = reply->error() == QNetworkReply::NoError;
    reply->deleteLater();
    QImage img;
    if (ok && img.loadFromData(data)) {
        const QString path = cachePath(key);
        QDir().mkpath(QFileInfo(path).absolutePath());
        QSaveFile f(path);
        if (f.open(QIODevice::WriteOnly)) {
            f.write(data);
            f.commit();
        }
        m_memory.insert(key, new QImage(std::move(img)));
        emit tileReady();
    } else if (!m_memory.contains(key)) {
        m_failed.insert(key); // sem internet ou tile inexistente: não fica pedindo sem parar
    }
    startNext();
}
