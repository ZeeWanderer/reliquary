module;

#include "media.h"
#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QJsonObject>
#include <QSize>
#include <stdexcept>

module library.coverimage;

CoverImage CoverImage::fromFile(const QString &path)
{
    QFile file(path);
    if (!QFileInfo(file).isFile() || !file.open(QIODevice::ReadOnly))
        throw std::runtime_error("Cannot read the selected cover.");
    return decode(file.read(maxBytes + 1),"file");
}

CoverImage CoverImage::decode(QByteArray bytes, const QString &source)
{
    if (bytes.isEmpty() || bytes.size() > maxBytes)
        throw std::runtime_error("Choose a nonempty JPEG or PNG up to 24 MiB.");
    const bool jpeg = bytes.startsWith("\xff\xd8\xff");
    if (!jpeg && !bytes.startsWith("\x89PNG\r\n\x1a\n"))
        throw std::runtime_error("Choose a JPEG or PNG cover.");
    CoverImage art;
    art.small = libraryCoverCodecV1()->preview(bytes,jpeg,art.size);
    art.original = std::move(bytes);
    art.digest = QString::fromLatin1(QCryptographicHash::hash(art.original,QCryptographicHash::Sha256).toHex());
    art.extension = jpeg ? "jpg" : "png";
    art.origin = source;
    return art;
}

QString CoverImage::path() const
{
    return "attachments/covers/" + digest.left(2) + "/" + digest + "." + extension;
}

CoverImage CoverImage::optimized(int maxEdge, int quality) const
{
    if (maxEdge < 256 || maxEdge > 8192 || quality < 30 || quality > 100)
        throw std::runtime_error("Invalid resize or quality setting.");
    auto compressed = libraryCoverCodecV1()->optimize(original,extension == "jpg",maxEdge,quality);
    return decode(std::move(compressed),origin);
}

// Preserve the EPUB resource URL, media type and every referencing page.
// A matching format passes through without recompression.
CoverImage CoverImage::forSlot(const QString &format) const
{
    if (extension == format) return *this;
    auto encoded = libraryCoverCodecV1()->convert(original,format);
    return decode(std::move(encoded),origin);
}

QJsonObject CoverImage::details() const
{
    return {{"sha256",digest},{"source",origin},{"width",size.width()},{"height",size.height()},
            {"bytes",original.size()},{"format",extension}};
}
