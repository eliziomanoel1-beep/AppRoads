#include "ImageDetail.h"

#include "Gis.h"

#include <algorithm>
#include <cmath>

ImageDetail::ImageDetail(QObject* parent) : QObject(parent)
{
    m_pool.setMaxThreadCount(1);
}

ImageDetail::~ImageDetail()
{
    m_pool.clear();
    m_pool.waitForDone();
}

ImageDetail::Patch ImageDetail::patch(const QString& slot, const QString& path, const QSize& file, const QSize& reduced, const QRectF& visible,
                                      double pixelsPerDot)
{
    const QRectF seen = visible.intersected(QRectF(0, 0, 1, 1));
    const double have = reduced.width() > 0 ? double(file.width()) / reduced.width() : 1.0;
    if (have < 1.01 || seen.isEmpty() || !(pixelsPerDot > 0))
        return {};
    int level = 1;
    while (level * 2 <= pixelsPerDot)
        level *= 2;
    if (level >= have) // a imagem reduzida já basta neste zoom
        return {};
    m_used.insert(slot);
    Slot& s = m_slots[slot];
    if (!s.image.isNull()) {
        s.texture = std::make_unique<QOpenGLTexture>(s.image.convertToFormat(QImage::Format_RGBA8888));
        s.texture->setMinificationFilter(QOpenGLTexture::LinearMipMapLinear);
        s.texture->setMagnificationFilter(QOpenGLTexture::Linear);
        s.texture->setWrapMode(QOpenGLTexture::ClampToEdge);
        s.image = QImage();
    }
    const QRectF slack = s.part.adjusted(-1e-9, -1e-9, 1e-9, 1e-9);
    if (!s.loading && !s.failed && (!s.texture || s.level > level || s.level * 4 <= level || !slack.contains(seen))) {
        // Uma folga em volta, para andar um pouco sem ler de novo.
        const double mx = seen.width() * 0.25, my = seen.height() * 0.25;
        const QRectF part = seen.adjusted(-mx, -my, mx, my).intersected(QRectF(0, 0, 1, 1));
        // Tela muito grande: o pedaço não passa do que a placa de vídeo aceita.
        while (std::max(part.width() * file.width(), part.height() * file.height()) / level > 8192)
            level *= 2;
        if (level < have && (!s.texture || s.level != level || !slack.contains(part)))
            load(slot, path, part, level, double(std::max(file.width(), file.height())) / level);
    }
    return {s.texture.get(), s.part};
}

void ImageDetail::load(const QString& slot, const QString& path, const QRectF& part, int level, double side)
{
    m_slots[slot].loading = true;
    m_pool.start([this, slot, path, part, level, side, generation = m_generation] {
        QRectF got = part;
        const QImage image = gis::readImagePart(path, got, side);
        QMetaObject::invokeMethod(
            this,
            [this, slot, image, got, level, generation] {
                const auto it = m_slots.find(slot);
                if (it == m_slots.end() || generation != m_generation)
                    return;
                it->second.loading = false;
                it->second.failed = image.isNull();
                if (!image.isNull()) {
                    it->second.image = image;
                    it->second.part = got;
                    it->second.level = level;
                }
                emit ready();
            },
            Qt::QueuedConnection);
    });
}

void ImageDetail::endFrame()
{
    // O que ainda está sendo lido fica: a resposta procura o lugar dela aqui.
    for (auto it = m_slots.begin(); it != m_slots.end();)
        it = m_used.count(it->first) || it->second.loading ? std::next(it) : m_slots.erase(it);
    m_used.clear();
}

void ImageDetail::clear()
{
    m_pool.clear();
    ++m_generation;
    m_slots.clear();
    m_used.clear();
}
