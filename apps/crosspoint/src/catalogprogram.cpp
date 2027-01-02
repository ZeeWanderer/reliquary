module;
#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QJsonObject>
#include <QUrl>

module crosspoint.catalogstore;
import crosspoint.shortcuts;

namespace crosspoint::catalog
{
namespace
{
bool localPath(const QString &path)
{
    if (!path.startsWith('/') || path.size() > 4096 || !path.isValidUtf16() ||
        path.endsWith(".desktop", Qt::CaseInsensitive) || path.endsWith(".exe", Qt::CaseInsensitive))
        return false;
    for (const auto ch : path)
        if (ch.category() == QChar::Other_Control || ch == QChar::LineSeparator || ch == QChar::ParagraphSeparator)
            return false;
    return true;
}
}

QString programKey(const QString &path)
{
    if (!localPath(path) || path == "/" || QDir::cleanPath(path) != path)
        return {};
    return "Manual:" + QString::fromLatin1(QCryptographicHash::hash(path.toUtf8(), QCryptographicHash::Sha256).toHex());
}

bool programAvailable(const QString &path)
{
    return localPath(path) && shortcuts::executable(path) && QFileInfo(path).canonicalFilePath() == path;
}

ProgramSelection addProgram(QJsonObject &data, const QUrl &selection, qint64 now, const QString &replace)
{
    if (now < 0 || !selection.isLocalFile() || !selection.authority().isEmpty() ||
        selection.hasQuery() || selection.hasFragment() || !localPath(selection.toLocalFile()))
        return {{}, "Choose a local Linux executable, script or AppImage."};
    const auto path = QFileInfo(selection.toLocalFile()).canonicalFilePath();
    const auto identity = programKey(path);
    if (identity.isEmpty() || !programAvailable(path))
        return {{}, "Cannot use this program. Check the path and execute permission."};

    auto entry = data.value(replace).toObject();
    if (!replace.isEmpty()) {
        if (!replace.startsWith("Manual:") || !data.contains(replace))
            return {{}, "Select a missing program to locate it."};
        if (identity != replace && data.contains(identity))
            return {{}, "That program is already in the library. Choose a different file."};
        if (identity != replace && programAvailable(entry.value("path").toString()))
            return {{}, "The original program is available again. Rescan the library."};
    }
    if (data.contains(identity))
        return {identity, {}, true};

    if (replace.isEmpty()) {
        entry.insert("added", now);
        const auto name = QFileInfo(path).fileName().trimmed();
        entry.insert("name", name.isEmpty() ? QString("Application") : name);
    } else {
        data.remove(replace);
    }
    entry.insert("path", path);
    data.insert(identity, entry);
    return {identity, {}};
}
}
