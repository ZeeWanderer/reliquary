#include "media.h"
#include <QBuffer>
#include <QImage>
#include <QImageReader>
#include <QPainter>
#include <stdexcept>

namespace {
QByteArray preview(QByteArray bytes, bool jpeg, QSize &size)
{
    QBuffer input(&bytes);
    input.open(QIODevice::ReadOnly);
    QImageReader reader(&input, jpeg ? "jpeg" : "png");
    reader.setAutoDetectImageFormat(false);
    reader.setAutoTransform(true);
    const QSize native = reader.size();
    if (native.isEmpty() || qint64(native.width()) * native.height() > 32000000)
        throw std::runtime_error("Choose a readable cover up to 32 megapixels.");
    QImage image = reader.read();
    if (image.isNull())
        throw std::runtime_error("The cover image is damaged or incomplete.");

    size = image.size();
    if (image.width() > 360 || image.height() > 486)
        image = image.scaled(360,486,Qt::KeepAspectRatio,Qt::SmoothTransformation);
    QByteArray thumbnail;
    QBuffer preview(&thumbnail);
    preview.open(QIODevice::WriteOnly);
    if (!image.save(&preview,"PNG"))
        throw std::runtime_error("Cannot prepare a preview of this cover.");
    return thumbnail;
}

QByteArray optimize(const QByteArray &original, bool jpeg, int maxEdge, int quality)
{
    QBuffer input;
    input.setData(original);
    input.open(QIODevice::ReadOnly);
    QImageReader reader(&input,jpeg ? "jpeg" : "png");
    reader.setAutoTransform(true);
    QImage image = reader.read();
    if (image.isNull() || image.hasAlphaChannel())
        throw std::runtime_error("Keep the original PNG to preserve transparency.");
    if (image.width() > maxEdge || image.height() > maxEdge)
        image = image.scaled(maxEdge,maxEdge,Qt::KeepAspectRatio,Qt::SmoothTransformation);
    QByteArray compressed;
    QBuffer output(&compressed);
    output.open(QIODevice::WriteOnly);
    if (!image.save(&output,"JPEG",quality))
        throw std::runtime_error("Could not encode the cover.");
    return compressed;
}

QByteArray convert(const QByteArray &original, const QString &format)
{
    QBuffer input;
    input.setData(original);
    input.open(QIODevice::ReadOnly);
    QImageReader reader(&input);
    reader.setAutoTransform(true);
    auto image = reader.read();
    if (image.isNull()) throw std::runtime_error("Could not decode the selected cover.");
    if (format == "jpg" && image.hasAlphaChannel()) {
        QImage paper(image.size(),QImage::Format_RGB32);
        paper.fill(Qt::white);
        QPainter(&paper).drawImage(0,0,image);
        image = paper;
    }
    QByteArray encoded;
    QBuffer output(&encoded);
    output.open(QIODevice::WriteOnly);
    if (!image.save(&output,format == "jpg" ? "JPEG" : "PNG",format == "jpg" ? 92 : -1))
        throw std::runtime_error("Could not encode the replacement cover.");
    return encoded;
}
}

const CoverCodec *libraryCoverCodecV1()
{
    static constexpr CoverCodec codec{preview, optimize, convert};
    return &codec;
}
