#include <QDir>
#include <QFile>
#include <QImage>
#include <QTemporaryDir>
#include <QTest>
#include <stop_token>
#include <sys/stat.h>

import crosspoint.catalogart;

namespace art = crosspoint::art;
namespace
{
bool picture(const QString &path, QColor color, QSize size = {128, 192})
{
    QImage image(size, QImage::Format_RGB32);
    image.fill(color);
    return image.save(path, "PNG");
}

bool write(const QString &path, const QByteArray &bytes)
{
    QFile output(path);
    return output.open(QIODevice::WriteOnly) && output.write(bytes) == bytes.size();
}
}

class ArtTest final : public QObject
{
    Q_OBJECT
    QTemporaryDir root{QDir::current().filePath("catalog-art-XXXXXX")};
private slots:
    void posters()
    {
        QVERIFY(root.isValid());
        const auto base = root.filePath("appcache/librarycache/");
        const auto dir = base + "123/";
        const auto nested = dir + QString(40, 'a') + '/';
        QVERIFY(QDir().mkpath(nested));
        const auto poster = [&](int width = 64) {
            return art::read(root.path(), "123", {}, {}, width, false);
        };
        QVERIFY(poster().isNull());
        QVERIFY(picture(base + "123_library_600x900.jpg", Qt::red));
        QCOMPARE(poster().size(), QSize(64, 96));
        QCOMPARE(poster().pixelColor(1, 1), QColor(Qt::red));
        QVERIFY(picture(dir + "library_600x900.jpg", Qt::blue));
        QCOMPARE(poster().pixelColor(1, 1), QColor(Qt::blue));
        QVERIFY(picture(nested + "library_capsule.jpg", Qt::green));
        QCOMPARE(poster().pixelColor(1, 1), QColor(Qt::green));
        QCOMPARE(poster(2000).size(), QSize(256, 384));
        QVERIFY(art::read(root.path(), "123", {}, {}, 512, true).isNull());
        QVERIFY(picture(nested + "library_hero.jpg", Qt::cyan, {1200, 400}));
        const auto wide = art::read(root.path(), "123", {}, {}, 512, true);
        QCOMPARE(wide.width(), 512);
        QCOMPARE(wide.pixelColor(4, 4), QColor(Qt::cyan));
        QVERIFY(write(nested + "library_capsule.jpg", "bad"));
        QCOMPARE(poster().pixelColor(1, 1), QColor(Qt::blue));
        for (const auto &id : {"0123", "../123", "123/foo", "4294967296", "abc", "0"})
            QVERIFY(art::read(root.path(), id, {}, {}, 64, false).isNull());
        std::stop_source source;
        source.request_stop();
        QVERIFY(art::read(root.path(), "123", {}, {}, 64, false, source.get_token()).isNull());
    }

    void desktopIcons()
    {
        const auto dir = root.filePath("icons/");
        QVERIFY(QDir().mkpath(dir));
        const auto svg = dir + "sample.svg";
        QVERIFY(write(svg, "<svg xmlns='http://www.w3.org/2000/svg' width='42' height='42'><rect width='42' height='42' fill='#ef4228'/></svg>"));
        const auto icon = [&](const QString &name) { return art::read({}, {}, name, {dir}, 80, false); };
        QCOMPARE(icon("sample").size(), QSize(80, 80));
        QCOMPARE(icon(svg).pixelColor(10, 10), QColor("#ef4228"));
        QVERIFY(picture(dir + "app.png", Qt::magenta, {64, 64}));
        QCOMPARE(icon(dir + "app.png").pixelColor(5, 5), QColor(Qt::magenta));
        QVERIFY(icon("../icons/app.png").isNull());
        QVERIFY(icon("https://example.org/icon.png").isNull());
        QVERIFY(art::read({}, {}, svg, {}, 128, true).isNull());
        // Steam installation without a cover uses the merged shortcut's icon.
        QCOMPARE(art::read(root.path(), "771", "sample", {dir}, 80, false).pixelColor(5, 5), QColor("#ef4228"));
        QVERIFY(write(svg, "<svg xmlns='http://www.w3.org/2000/svg' width='42' height='42'><image href='app.png'/></svg>"));
        QVERIFY(icon(svg).isNull());
    }

    void badFiles()
    {
        const auto path = root.filePath("broken");
        const auto icon = [&] { return art::read({}, {}, path, {}, 128, false); };
        QVERIFY(icon().isNull());
        QVERIFY(::mkfifo(QFile::encodeName(path).constData(), 0600) == 0);
        QVERIFY(icon().isNull());
        QVERIFY(QFile::remove(path));
        QFile large(path);
        QVERIFY(large.open(QIODevice::WriteOnly));
        QVERIFY(large.resize(4 * 1024 * 1024 + 1));
        large.close();
        QVERIFY(icon().isNull());
        QVERIFY(picture(path, Qt::red, {8193, 4}));
        QVERIFY(icon().isNull());
        QVERIFY(write(path, "invalid"));
        QVERIFY(icon().isNull());
    }
};

QTEST_GUILESS_MAIN(ArtTest)
#include "catalogart.moc"
