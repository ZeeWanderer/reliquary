module;
#include <QImage>
#include <QQmlEngine>
#include <QQuickImageProvider>
#include <QtConcurrentRun>

module library.shelfimages;

namespace {
// Both maps are needed by the first frame. Decode them in parallel with
// engine setup. A synchronous QML request joins only the remaining work.
class FixedWood final : public QQuickImageProvider {
    QFuture<QImage> plank = QtConcurrent::run([] { return QImage(":/resources/wood/apple-plank.png"); });
    QFuture<QImage> detail = QtConcurrent::run([] { return QImage(":/resources/wood/maple-detail.png"); });

public:
    FixedWood() : QQuickImageProvider(Image) {}

    QImage requestImage(const QString &id, QSize *size, const QSize &) override
    {
        if (id != "apple-plank" && id != "maple-detail") return {};
        auto &pending = id == "apple-plank" ? plank : detail;
        // Release the worker's copy once the engine has the image.
        auto image = pending.isValid() ? pending.takeResult() : QImage(":/resources/wood/" + id + ".png");
        if (size) *size = image.size();
        return image;
    }
};
}

void installShelfImages(QQmlEngine &engine, Covers *covers)
{
    engine.addImageProvider("wood", new FixedWood);
    engine.addImageProvider("covers", covers);
}
