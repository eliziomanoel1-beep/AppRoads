#pragma once

#include <QObject>
#include <QOpenGLTexture>
#include <QRectF>
#include <QSize>
#include <QString>
#include <QThreadPool>

#include <map>
#include <memory>
#include <set>

// Detalhe das imagens grandes. O desenho guarda cada imagem reduzida (até 8192 pixels);
// quando o zoom pede mais, o pedaço que está na tela é lido do arquivo em segundo plano
// e desenhado no lugar da parte reduzida.
class ImageDetail : public QObject
{
    Q_OBJECT
public:
    explicit ImageDetail(QObject* parent = nullptr);
    ~ImageDetail() override;

    struct Patch
    {
        QOpenGLTexture* texture = nullptr;
        QRectF part; // 0 a 1, a partir do canto de cima à esquerda da imagem
    };
    // slot: uma imagem num lugar da tela. visible: parte que aparece (0 a 1).
    // pixelsPerDot: pixels do arquivo em cada ponto da tela. Precisa do contexto OpenGL.
    Patch patch(const QString& slot, const QString& path, const QSize& file, const QSize& reduced, const QRectF& visible, double pixelsPerDot);
    void endFrame(); // libera os pedaços das imagens que não foram desenhadas
    void clear();    // com o contexto OpenGL

signals:
    void ready();

private:
    struct Slot
    {
        QImage image; // lido, ainda não enviado para a placa de vídeo
        QRectF part;
        int level = 0; // 1 = todos os pixels, 2 = metade...
        std::unique_ptr<QOpenGLTexture> texture;
        bool loading = false, failed = false;
    };
    void load(const QString& slot, const QString& path, const QRectF& part, int level, double side);

    std::map<QString, Slot> m_slots;
    std::set<QString> m_used;
    int m_generation = 0;
    QThreadPool m_pool;
};
