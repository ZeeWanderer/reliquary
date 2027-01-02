#include "desk.h"
#include <QBuffer>
#include <QFileInfo>
#include <QImageReader>
#include <QJsonObject>
#include <QTimer>
#include <stop_token>
#include <utility>
import crosspoint.effects;
import crosspoint.screencast;
import reliquary.jobs;

namespace jobs = reliquary::jobs;

namespace
{
const QSize sampleSize(crosspoint::samplerWidth, crosspoint::samplerHeight);
constexpr int previewScale = 13;
const QSize display = sampleSize * previewScale;

// Only the small RGB buffer is normalized to the live lighting grid.
// Keep the original proportions while positioning regions in the editor.
QVariantMap picture(const QImage &preview, QByteArray png = {})
{
    if (preview.isNull()) return {};
    const auto image = preview.scaled(sampleSize, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                           .convertToFormat(QImage::Format_RGB888);
    if (image.sizeInBytes() != crosspoint::samplerBytes)
        return {};
    const QByteArray pixels(reinterpret_cast<const char *>(image.constBits()), image.sizeInBytes());
    if (png.isEmpty()) {
        QBuffer encoded(&png);
        encoded.open(QIODevice::WriteOnly);
        if (!preview.save(&encoded, "PNG"))
            return {};
    }
    return {{"pixels", pixels}, {"aspect", double(preview.width()) / preview.height()},
            {"image", "data:image/png;base64," + QString::fromLatin1(png.toBase64())}};
}

QVariantMap capturedPicture(const QByteArray &png)
{
    QBuffer bytes;
    bytes.setData(png);
    bytes.open(QIODevice::ReadOnly);
    QImageReader reader(&bytes, "png");
    const auto size = reader.size();
    if (size.isEmpty() || size.width() > display.width() || size.height() > display.height())
        return {};
    return picture(reader.read(), png);
}
}

// Preview data stays in the editor. The tray never sends captured pixels
// over the control channel or persists them in a profile.
QVariantMap Desk::samplerPicture(const QUrl &file, int variant)
{
    if (file.isEmpty()) {
        const auto synthetic = crosspoint::samplerPreview(qint64(variant) * 1500, previewScale);
        return picture(QImage(reinterpret_cast<const uchar *>(synthetic.constData()), display.width(),
                              display.height(), QImage::Format_RGB888));
    }
    if (!file.isLocalFile() || !file.host().isEmpty())
        return {};
    const QFileInfo info(file.toLocalFile());
    if (!info.isFile() || info.size() > 32 * 1024 * 1024)
        return {};
    QImageReader reader(info.filePath());
    reader.setDecideFormatFromContent(true);
    if (reader.format() != "png" && reader.format() != "jpeg")
        return {};
    const auto source = reader.size();
    if (source.isEmpty() || qint64(source.width()) * source.height() > 32 * 1024 * 1024)
        return {};
    if (source.width() > display.width() || source.height() > display.height())
        reader.setScaledSize(source.scaled(display, Qt::KeepAspectRatio).expandedTo(QSize(1, 1)));
    reader.setAutoTransform(true);
    return picture(reader.read());
}

bool Desk::validSampler(const QVariantMap &layout) const
{
    return crosspoint::validSampler(QJsonObject::fromVariantMap(layout));
}

QVariantMap Desk::samplerColors(const QVariantMap &layout, const QByteArray &pixels, int boost) const
{
    return crosspoint::sampleRegions(QJsonObject::fromVariantMap(layout), pixels, boost);
}

struct Desk::Reference {
    Reference(Desk &desk, int ticket)
        : capture([&desk, ticket](const QByteArray &png) {
            if (!png.isEmpty() && desk.pictureTicket == ticket)
                desk.preparePicture(ticket, {}, 0, png);
        }, [this, &desk, ticket](const QString &message) {
            // A slot can dismiss the editor and destroy this grant.
            QTimer::singleShot(0, &desk, [&desk, ticket, message, failed = !capture.active()] {
                if (desk.pictureTicket != ticket || !desk.monitorStill) return;
                if (failed) desk.monitorStill.reset();
                emit desk.pictureStatus(ticket, message, failed);
            });
        }) {}
    crosspoint::ScreenCast capture;
};

void Desk::cancelPicture(int ticket)
{
    if (ticket <= 0 || ticket != pictureTicket) return;
    ++pictureTicket;
    monitorStill.reset();
    jobs::cancel(this, "crosspoint.sampler");
}

int Desk::requestStill()
{
    if (sample || !connected || serviceStopped || !output.value("unlocked").toBool())
        return -1;
    cancelPicture(pictureTicket);
    const auto ticket = ++pictureTicket;
    monitorStill = std::make_shared<Reference>(*this, ticket);
    monitorStill->capture.start(crosspoint::ScreenCast::Purpose::Reference);
    return ticket;
}

int Desk::requestPicture(const QUrl &file, int variant)
{
    cancelPicture(pictureTicket);
    const auto ticket = ++pictureTicket;
    preparePicture(ticket, file, variant);
    return ticket;
}

void Desk::preparePicture(int ticket, const QUrl &file, int variant, const QByteArray &png)
{
    auto deliver = [this, ticket](const QVariantMap &data) {
        if (pictureTicket != ticket) return;
        monitorStill.reset();
        emit pictureReady(ticket, data);
    };
    const auto failed = [deliver] { deliver({}); };
    if (!jobs::submit(this, "crosspoint.sampler", jobs::Lane::Io, jobs::Priority::Visible,
        [deliver, file, variant, png](std::stop_token) {
            auto data = png.isEmpty() ? samplerPicture(file, variant) : capturedPicture(png);
            return [deliver, data = std::move(data)] { deliver(data); };
        }, {.resource="crosspoint.sampler", .onFailure=failed}))
        QTimer::singleShot(0, this, failed);
}
