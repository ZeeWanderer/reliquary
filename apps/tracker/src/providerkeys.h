#pragma once
#include <QDir>
#include <QFile>
#include <QSettings>

namespace tracker {
inline QString keyPath()
{
    return QFileInfo(QSettings("tracker","tracker").fileName()).dir().filePath("tmdb.key");
}

inline QString tmdbKey()
{
    QFile file(keyPath());
    if (file.symLinkTarget().isEmpty() && file.open(QIODevice::ReadOnly))
        return QString::fromUtf8(file.readAll()).trimmed();
    return {};
}
}
