module;
#include <QBuffer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QPainter>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QSvgRenderer>
#include <QXmlStreamReader>
#include <algorithm>
#include <fcntl.h>
#include <stop_token>
#include <sys/stat.h>
#include <unistd.h>

module crosspoint.catalogart;

namespace crosspoint::art
{
namespace
{
constexpr qint64 maxBytes = 4 * 1024 * 1024;
constexpr qint64 maxPixels = 8 * 1024 * 1024;

QImage vectorIcon(const QByteArray &bytes, const QSize &box)
{
    // A desktop icon may be supplied by an installed package. Accept only a
    // self-contained drawing, without external images, entities or animation.
    if (bytes.size() > 512 * 1024)
        return {};
    QXmlStreamReader xml(bytes);
    int count = 0;
    while (!xml.atEnd()) {
        const auto token = xml.readNext();
        if (token == QXmlStreamReader::DTD || token == QXmlStreamReader::ProcessingInstruction)
            return {};
        if (!xml.isStartElement()) continue;
        if (++count > 8000 || xml.name() == u"image" || xml.name() == u"script")
            return {};
        for (const auto &attr : xml.attributes())
            if (attr.name() == u"href" && !attr.value().startsWith('#'))
                return {};
    }
    if (xml.hasError()) return {};
    QSvgRenderer svg;
    svg.setOptions(QtSvg::DisableAnimations | QtSvg::Tiny12FeaturesOnly);
    if (!svg.load(bytes) || svg.defaultSize().isEmpty()) return {};
    const auto size = svg.defaultSize().scaled(box, Qt::KeepAspectRatio);
    if (size.isEmpty()) return {};
    QImage image(size, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    svg.render(&painter);
    return image;
}

QImage decode(const QString &path, const QSize &box, bool allowIcon)
{
    // Open first, then check the actual descriptor. Theme aliases may link
    // to other icons, but a pipe must never occupy a worker waiting for data.
    const int fd = ::open(QFile::encodeName(path).constData(),
                          O_RDONLY | O_NONBLOCK | O_NOCTTY | O_CLOEXEC | (allowIcon ? 0 : O_NOFOLLOW));
    if (fd < 0) return {};
    struct stat stat{};
    QFile file;
    if (::fstat(fd, &stat) || !S_ISREG(stat.st_mode) || stat.st_size <= 0 || stat.st_size > maxBytes ||
        !file.open(fd, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle)) {
        ::close(fd);
        return {};
    }
    auto bytes = file.read(stat.st_size + 1);
    if (bytes.size() != stat.st_size || file.error() != QFile::NoError) return {};
    if (allowIcon && path.endsWith(".svg", Qt::CaseInsensitive))
        return vectorIcon(bytes, box);
    QByteArray format;
    if (bytes.startsWith("\xff\xd8\xff")) format = "jpeg";
    else if (bytes.startsWith("\x89PNG\r\n\x1a\n")) format = "png";
    else if (bytes.startsWith("RIFF") && bytes.mid(8, 4) == "WEBP") format = "webp";
    else return {};
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer, format);
    reader.setAutoDetectImageFormat(false);
    const auto size = reader.size();
    if (size.isEmpty() || qint64(size.width()) * size.height() > maxPixels ||
        size.width() > 8192 || size.height() > 8192)
        return {};
    reader.setScaledSize(size.scaled(box, Qt::KeepAspectRatio));
    auto image = reader.read();
    if (image.width() > box.width() || image.height() > box.height())
        image = image.scaled(box, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    return image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

bool nameOnly(const QString &name)
{
    return !name.isEmpty() && name.size() <= 255 && name != "." && name != ".." &&
           !name.contains('/') && !name.contains('\\') && !name.contains(QChar::Null);
}

QImage steamImage(const QString &steam, const QString &id, QSize box, bool banner, std::stop_token stop)
{
    if (!steam.startsWith('/') || !id.toUInt() || id != QString::number(id.toUInt()))
        return {};
    const auto cache = steam + "/appcache/librarycache/";
    const auto base = cache + id;
    QStringList folders;
    QDir dir(base);
    QString icon;
    static const QRegularExpression hash(R"(\A[a-fA-F0-9]{40}(?:\.jpg)?\z)");
    if (!QFileInfo(base).isSymLink()) {
        // Recent clients may use a separate content directory for each asset.
        // Limit enumeration to this game, with newest revisions first.
        const auto entries = dir.entryInfoList(QDir::Files | QDir::Dirs | QDir::NoSymLinks |
                                               QDir::NoDotAndDotDot, QDir::Time);
        for (const auto &file : entries) {
            if (stop.stop_requested()) return {};
            if (!hash.match(file.fileName()).hasMatch()) continue;
            if (file.isDir() && folders.size() < 24)
                folders << file.filePath() + '/';
            else if (file.isFile() && file.suffix() == "jpg" && icon.isEmpty())
                icon = file.filePath();
        }
        folders << base + '/';
    }
    folders << cache + id + '_';
    const QStringList names = banner ? QStringList{"library_hero.jpg", "library_header.jpg", "header.jpg"}
                                     : QStringList{"library_capsule.jpg", "library_600x900.jpg"};
    for (const auto &name : names)
        for (const auto &folder : folders) {
            if (stop.stop_requested()) return {};
            if (auto image = decode(folder + name, box, false); !image.isNull()) return image;
        }
    if (!banner && !icon.isEmpty() && !stop.stop_requested()) return decode(icon, box, false);
    return {};
}
}

QStringList iconFolders(const QString &theme)
{
    const auto data = QStandardPaths::standardLocations(QStandardPaths::GenericDataLocation);
    QStringList roots{QDir::homePath() + "/.icons"};
    for (const auto &path : data) roots << path + "/icons";
    QStringList themes;
    if (nameOnly(theme) && theme != "hicolor") themes << theme;
    themes << "hicolor";
    QStringList folders;
    const auto add = [&](const QString &path) {
        if (QFileInfo(path).isDir()) folders << path + '/';
    };
    for (const auto &name : themes)
        for (const auto &root : roots) {
            const auto prefix = root + '/' + name + '/';
            if (!QFileInfo(prefix).isDir()) continue;
            add(prefix + "scalable/apps");
            for (const auto size : {"96", "128", "64", "256", "48", "512", "32", "24", "16"}) {
                add(prefix + size + 'x' + size + "/apps");
                add(prefix + "apps/" + size);
            }
        }
    for (const auto &path : data) add(path + "/pixmaps");
    return folders;
}

QImage read(const QString &steam, const QString &appId, const QString &icon,
            const QStringList &folders, int width, bool backdrop, std::stop_token stop)
{
    if (stop.stop_requested()) return {};
    width = std::clamp(width, 16, backdrop ? 1024 : 256);
    const QSize box(width, backdrop ? width / 2 : width * 3 / 2);
    if (!appId.isEmpty()) {
        auto image = steamImage(steam, appId, box, backdrop, stop);
        if (!image.isNull()) return image;
    }
    if (backdrop || icon.isEmpty() || stop.stop_requested() || icon.contains(QChar::Null))
        return {};
    if (icon.startsWith('/'))
        return decode(icon, box, true);
    if (!nameOnly(icon)) return {};
    for (const auto &folder : folders) {
        if (stop.stop_requested()) return {};
        for (const auto *suffix : {".png", ".svg", ".webp", ".jpg", ""})
            if (auto image = decode(folder + icon + suffix, box, true); !image.isNull())
                return image;
    }
    return {};
}
}
