module;
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QSaveFile>
#include <QStandardPaths>

module crosspoint.login;

namespace crosspoint
{
namespace
{
QByteArray argument(QString executable)
{
    // Exec arguments are unescaped as desktop values and as quoted arguments.
    executable.replace("%", "%%");
    executable.replace("\\", "\\\\").replace("\"", "\\\"").replace("$", "\\$").replace("`", "\\`");
    executable.replace("\\", "\\\\");
    return "\"" + executable.toUtf8() + "\"";
}
constexpr auto marker = "#!/bin/sh\n# X-Reliquary-Login=true\n";
QByteArray script(const QString &launcher)
{
    // The desktop generator checks Exec before secondary disks are mounted.
    // Keep the wait beside the entry and replace the shell once the disk is ready.
    const auto quoted = launcher.toUtf8().replace("'", "'\\''");
    return QByteArray(marker) + "launcher='" + quoted + "'\n" + R"(remaining=90
while [ ! -x "$launcher" ]; do
    if [ "$remaining" -eq 0 ]; then
        echo "Crosspoint launcher unavailable: $launcher" >&2
        exit 1
    fi
    sleep 1 || exit 1
    remaining=$((remaining - 1))
done
exec "$launcher" --login
)";
}
bool save(const QString &path, const QByteArray &data)
{
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(data) == data.size() && file.commit();
}
QByteArray contents(const QString &path)
{
    QFileInfo info(path);
    if (!info.isFile() || info.isSymLink() || info.size() > 16384)
        return {};
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
}
} // namespace
Login loginEntry()
{
    const auto path = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
    return {path + "/autostart/crosspoint.desktop",
            QCoreApplication::applicationDirPath() + "/" CROSSPOINT_LAUNCHER};
}
bool Login::enabled() const
{
    const auto data = contents(path);
    const auto helper = path + ".sh";
    return data.contains("\nX-Reliquary-Login=true\n") &&
           data.contains("\nExec=/bin/sh " + argument(helper) + "\n") &&
           !data.contains("\nHidden=true") && contents(helper) == script(launcher);
}
QString Login::set(bool enable) const
{
    const QFileInfo info(path);
    if (info.isSymLink() || (info.exists() && !contents(path).contains("\nX-Reliquary-Login=true\n")))
        return "An existing login entry is managed outside Crosspoint. Check Plasma Autostart.";
    const auto helper = path + ".sh";
    const QFileInfo companion(helper);
    const auto previous = contents(helper);
    if (!enable) {
        if (info.exists() && !QFile::remove(path))
            return "Cannot remove the login entry. Check its permissions.";
        if (previous.startsWith(marker) && !QFile::remove(helper))
            return "Cannot remove the login script. Check its permissions.";
        return {};
    }
    if (companion.isSymLink() || (companion.exists() && !previous.startsWith(marker)))
        return "An existing login script is managed outside Crosspoint. Check Plasma Autostart.";
    if (launcher.contains('\n') || launcher.contains('\r') || !QFileInfo(launcher).isExecutable())
        return "Cannot find a usable Crosspoint launcher.";
    const auto data = "[Desktop Entry]\nType=Application\nName=Crosspoint\nX-Reliquary-Login=true\n"
                      "Exec=/bin/sh " + argument(helper) + "\nStartupNotify=false\n";
    if (!QDir().mkpath(info.absolutePath()) || !save(helper, script(launcher)))
        return "Cannot save the login script. Check your autostart directory.";
    if (!save(path, data)) {
        if (previous.isEmpty()) QFile::remove(helper);
        else save(helper, previous);
        return "Cannot save the login entry. Check your autostart directory.";
    }
    return {};
}
} // namespace crosspoint
