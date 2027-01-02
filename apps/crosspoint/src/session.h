#pragma once
#include <QString>
#include <QStandardPaths>

namespace crosspoint
{
inline const QString service = QStringLiteral("org.reliquary.Crosspoint");
inline const QString path = QStringLiteral("/Crosspoint");
inline const QString editorInterface = QStringLiteral("org.reliquary.Crosspoint.Editor");
inline const QString editorPath = QStringLiteral("/Editor");
inline const QString recoveryService = QStringLiteral("org.reliquary.Crosspoint.Recovery");
inline const QString recoveryPath = QStringLiteral("/Recovery");
inline QString editorLockPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation) + "/crosspoint-editor.lock";
}
constexpr int quitSession = 42;
// A normal close may reach the parent before it finishes verifying the index.
constexpr int keepAfterClose = 43;
constexpr int exitAfterClose = 44;
} // namespace crosspoint
