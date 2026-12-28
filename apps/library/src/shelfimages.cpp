module;
#include <QQmlEngine>
#include <QQuickAsyncImageProvider>

module library.shelfimages;

void installShelfImages(QQmlEngine &engine, Covers *covers)
{
    engine.addImageProvider("covers", covers);
}
