module;
#include <QDir>
#include <QFile>
#include <QJsonObject>
#include <QtEndian>
#include <cerrno>
#include <fcntl.h>
#include <linux/openat2.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

module crosspoint.ledcheck;
import reliquary.steamgames;

namespace crosspoint::led
{
namespace
{
// All access below a prefix stays under one pinned directory, even when
// the prefix changes during the check. A custom mapping is inconclusive.
struct Directory {
    int fd;
    ~Directory() { if (fd >= 0) ::close(fd); }
};

int beneath(int dir, const QByteArray &path, bool folder = false)
{
    open_how how{};
    how.flags = O_RDONLY | O_CLOEXEC | O_NONBLOCK | O_NOCTTY | (folder ? O_DIRECTORY : 0);
    how.resolve = RESOLVE_BENEATH | RESOLVE_NO_SYMLINKS;
    return ::syscall(SYS_openat2, dir, path.constData(), &how, sizeof(how));
}

bool regular(QFile &file, int fd, qint64 limit)
{
    if (fd < 0) return false;
    struct stat info{};
    if (!::fstat(fd, &info) && S_ISREG(info.st_mode) && info.st_size > 0 && info.st_size <= limit &&
        file.open(fd, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle))
        return true;
    ::close(fd);
    return false;
}

bool internalDrive(int prefix)
{
    const Directory devices{beneath(prefix, "dosdevices", true)};
    char target[32];
    return devices.fd >= 0 && ::readlinkat(devices.fd, "c:", target, sizeof(target)) == 10 &&
           QByteArrayView(target, 10) == "../drive_c";
}

QString machine(QFile &file, bool x64)
{
    const auto dos = file.read(64);
    if (dos.size() != 64 || !dos.startsWith("MZ")) return "invalid";
    const auto offset = qFromLittleEndian<quint32>(dos.constData() + 60);
    if (offset < 64 || offset > 1024 * 1024 || !file.seek(offset)) return "invalid";
    const auto header = file.read(26);
    if (header.size() != 26 || !header.startsWith(QByteArrayView("PE\0\0", 4))) return "invalid";
    const auto word = [&](int pos) { return qFromLittleEndian<quint16>(header.constData() + pos); };
    if (!(word(22) & 0x2000) || word(20) < 2 || offset + 24 + word(20) > file.size()) return "invalid";
    if (word(4) != (x64 ? 0x8664 : 0x014c)) return "wrongMachine";
    return word(24) == (x64 ? 0x20b : 0x10b) ? "found" : "invalid";
}

struct Registration {
    bool seen = false;
    bool malformed = false;
    QByteArray value;

    void set(QByteArrayView row)
    {
        if (!value.isEmpty() || !row.startsWith("@=\"") || !row.endsWith('"') ||
            row.size() < 5 || row.size() > 4096)
            malformed = true;
        else
            value = row.sliced(3, row.size() - 4).toByteArray();
    }

    QString inspect(int prefix, bool x64) const
    {
        if (!seen) return "unregistered";
        if (malformed || value.isEmpty() || value.contains('\0') || value.contains('"')) return "invalid";
        if (!value.startsWith(R"(C:\\)") && !value.startsWith(R"(c:\\)")) return "external";
        auto path = value.sliced(4);
        path.replace(R"(\\)", "/");
        if (path.contains('\\') || path.contains(':') || path.startsWith('/') ||
            path.contains("//") || path.split('/').contains("..") || !internalDrive(prefix))
            return "unchecked";
        const int fd = beneath(prefix, "drive_c/" + path);
        if (fd < 0) return errno == ENOENT ? "notFound" : "unchecked";
        QFile file;
        if (!regular(file, fd, 512LL * 1024 * 1024)) return "unchecked";
        return machine(file, x64);
    }
};

QJsonObject registry(int dir)
{
    constexpr auto limit = 32 * 1024 * 1024;
    QFile file;
    const int fd = beneath(dir, "system.reg");
    if (fd < 0 && errno == ENOENT) return {{"state", "noRegistry"}};
    if (!regular(file, fd, limit)) return {{"state", "unreadable"}};
    const auto size = file.size();
    if (size <= 0 || size > limit) return {{"state", "unreadable"}};
    if (file.readLine(64).trimmed() != "WINE REGISTRY Version 2") return {{"state", "unreadable"}};

    // Wine stores the 32-bit registry view in Wow6432Node on win64.
    // Inspect only the machine-wide default ServerBinary values.
    constexpr QByteArrayView native = R"([Software\\Classes\\CLSID\\{A6519E67-7632-4375-AFDF-CAA889744403}\\ServerBinary])";
    constexpr QByteArrayView wow = R"([Software\\Classes\\Wow6432Node\\CLSID\\{A6519E67-7632-4375-AFDF-CAA889744403}\\ServerBinary])";
    Registration primary, secondary;
    Registration *current = nullptr;
    int bits = 0;
    // Do not retain a registry-sized allocation in a long-running MCP
    // session. Skip unrelated long values as a whole, never as new keys.
    char buffer[8192];
    bool continuation = false;
    for (auto remaining = size - file.pos(); remaining > 0;) {
        const auto length = file.readLine(buffer, sizeof(buffer));
        if (length <= 0 || length > remaining) return {{"state", "unreadable"}};
        remaining -= length;
        const bool skip = continuation;
        continuation = buffer[length - 1] != '\n';
        if (skip) continue;
        const auto line = QByteArrayView(buffer, length).trimmed();
        if (continuation) {
            if (current && line.startsWith('@')) current->malformed = true;
            if (line.startsWith('[')) current = nullptr;
            continue;
        }
        if (line.startsWith("#arch=")) {
            if (bits || (line != "#arch=win64" && line != "#arch=win32")) return {{"state", "unreadable"}};
            bits = line == "#arch=win64" ? 64 : 32;
        } else if (line.startsWith('[')) {
            current = nullptr;
            const auto last = line.indexOf(']');
            if (last < 0) continue;
            const auto key = line.first(last + 1);
            if (key.size() == native.size() && !key.compare(native, Qt::CaseInsensitive)) current = &primary;
            if (key.size() == wow.size() && !key.compare(wow, Qt::CaseInsensitive)) current = &secondary;
            if (current) {
                current->malformed = current->seen;
                current->seen = true;
            }
        } else if (current && line.startsWith('@')) {
            current->set(line);
        }
    }
    if (!bits || continuation || size != file.size()) return {{"state", "unreadable"}};
    return {{"state", "checked"}, {"x86", (bits == 64 ? secondary : primary).inspect(dir, false)},
            {"x64", bits == 64 ? primary.inspect(dir, true) : QString("unsupported")}};
}
}

QJsonObject inspectPrefix(const QString &prefix)
{
    if (!QDir::isAbsolutePath(prefix) || prefix.contains(QChar::Null)) return {{"state", "noPrefix"}};
    const Directory dir{::open(QFile::encodeName(prefix), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC)};
    if (dir.fd < 0) return {{"state", errno == ENOENT ? "noPrefix" : "unreadable"}};
    return registry(dir.fd);
}

QJsonObject inspectSteam(const QString &root, const QString &appId)
{
    if (!appId.toUInt() || QString::number(appId.toUInt()) != appId) return {{"state", "choosePrefix"}};
    using namespace reliquary::steamgames;
    const auto game = gameDirectory(root.isEmpty() ? steamRoot() : root, appId);
    if (game.isEmpty()) return {{"state", "notInstalled"}};
    const Directory library{::open(QFile::encodeName(game.section('/', 0, -3)), O_RDONLY | O_DIRECTORY | O_CLOEXEC)};
    if (library.fd < 0) return {{"state", "unreadable"}};
    const Directory prefix{beneath(library.fd, "compatdata/" + appId.toLatin1() + "/pfx", true)};
    if (prefix.fd < 0) return {{"state", errno == ENOENT ? "noPrefix" : "unreadable"}};
    return registry(prefix.fd);
}
}
