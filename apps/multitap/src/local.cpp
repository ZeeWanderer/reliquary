module;
#include <QDir>
#include <QFile>
#include <algorithm>
#include <unistd.h>

module multitap.local;

namespace multitap::local
{
namespace
{
int steamProcess(int pid)
{
    QFile stat("/proc/" + QString::number(pid) + "/stat");
    if (!stat.open(QIODevice::ReadOnly)) return stat.exists() ? -1 : 0;
    const auto data = stat.read(80);
    if (!data.startsWith(QByteArray::number(pid) + " (steam) ") || data.contains(") Z ")) return 0;
    return QFileInfo(stat).ownerId() == getuid() ? pid : 0;
}
}

int registeredPid()
{
    QFile file(QDir::homePath() + "/.steam/steam.pid");
    if (!file.open(QIODevice::ReadOnly)) return 0;
    const int pid = file.readLine(32).trimmed().toInt();
    return pid > 0 ? std::max(0, steamProcess(pid)) : 0;
}

int clientPid()
{
    if (const auto pid = registeredPid()) return pid;

    // Steam may already own the display before publishing steam.pid. Check
    // the user process table off the UI thread before offering either launch.
    const QDir proc("/proc");
    const auto entries = proc.entryInfoList({"[0-9]*"}, QDir::Dirs, QDir::NoSort);
    bool unknown = entries.isEmpty();
    for (const auto &entry : entries) {
        if (entry.ownerId() != getuid()) continue;
        const auto pid = steamProcess(entry.fileName().toInt());
        if (pid > 0) return Starting;
        if (pid < 0) unknown = true;
    }
    return unknown ? Unknown : 0;
}
}
