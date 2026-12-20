#pragma once

#include <QCache>
#include <QDateTime>
#include <QHash>
#include <QImage>
#include <QObject>
#include <QSet>
#include <QString>

#include <deque>

class QNetworkAccessManager;
class QNetworkReply;

// Mapa de fundo (GEOMAP): tiles na projeção Web Mercator, como os do OpenStreetMap.
// Outras fontes (satélite) entram como outro MapSource.
struct MapSource
{
    QString id;          // pasta do cache
    QString name;
    QString urlTemplate; // {z} {x} {y}
    QString attribution; // texto obrigatório na tela
    int maxZoom = 19;
};

namespace maptiles {

MapSource openStreetMap();

// Web Mercator: tile (z, x, y) e frações dele <-> latitude/longitude (graus).
void tileToLatLon(int z, double tx, double ty, double& lat, double& lon);
void latLonToTile(int z, double lat, double lon, double& tx, double& ty);

} // namespace maptiles

struct TileKey
{
    int z = 0, x = 0, y = 0;
    bool operator==(const TileKey& o) const { return z == o.z && x == o.x && y == o.y; }
};
inline size_t qHash(const TileKey& k, size_t seed = 0) { return ::qHash((quint64(k.z) << 48) ^ (quint64(k.x) << 24) ^ quint64(k.y), seed); }

// Busca e guarda os tiles. Respeita a política de uso do OpenStreetMap: identifica o
// programa (User-Agent), no máximo 2 downloads ao mesmo tempo, cache em disco (o tile
// só é baixado de novo depois de 7 dias) e nada de baixar áreas inteiras antes.
class TileStore : public QObject
{
    Q_OBJECT

public:
    explicit TileStore(QObject* parent = nullptr);
    void setSource(const MapSource& source);
    const MapSource& source() const { return m_source; }
    // Imagem do tile se já estiver na memória ou no disco; senão pede (se request) e devolve nulo.
    const QImage* tile(const TileKey& key, bool request = true);
    // Esquece os pedidos que ainda não começaram (a vista mudou).
    void dropQueued();
    void retryFailed() { m_failed.clear(); }

signals:
    void tileReady();

private:
    QString cachePath(const TileKey& key) const;
    void startNext();
    void finished(QNetworkReply* reply, const TileKey& key);

    MapSource m_source;
    QNetworkAccessManager* m_net = nullptr;
    QCache<TileKey, QImage> m_memory{256};
    std::deque<TileKey> m_queue;
    QSet<TileKey> m_pending;
    QSet<TileKey> m_failed;
    int m_running = 0;
};
