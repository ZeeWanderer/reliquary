module;
#include <QByteArrayView>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <QString>
#include <QTemporaryFile>
#include <unistd.h>
#include <QVariant>
#include <array>

module multitap.setup;


namespace multitap::setup
{
QString launchPath()
{
    return QCoreApplication::applicationDirPath() + "/" MULTITAP_LAUNCHER;
}

QString problem(const QString &status)
{
    if (status == "Ready") return {};
    if (status == "Command") return "Expected one Proton command. Check the game’s Steam launch options.";
    if (status == "Package") return "Proton’s Steam bridge is missing or ambiguous. Verify the Proton installation.";
    if (status == "Proton") return "This Proton build has an unrecognized Steam Input layout.";
    if (status == "Bubblewrap") return "Install Bubblewrap and restart the game.";
    if (status == "Namespace") return "Bubblewrap couldn’t set up the launch. Check user namespaces and mount access.";
    if (status == "Adapter") return "Rebuild Multitap and restart the game.";
    return "Unknown launch result. Check the game’s launch option.";
}

namespace
{
QString quoted(QString path)
{
    // Steam expands the command placeholder and passes the result to a shell.
    if (!QFileInfo(path).isAbsolute() || path.contains("%command%") || path.contains('\n')) return {};
    for (const auto ch : {u'\\', u'"', u'$', u'`'})
        path.replace(ch, QString("\\") + ch);
    return "\"" + path + "\" %command%";
}

QString files(const QString &launcher)
{
    if (option(launcher).isEmpty()) return "missing";
    const QFileInfo resolved(QFileInfo(launcher).canonicalFilePath());
    const auto library = resolved.fileName() == "launchd" ? "/lsteamclientd.so" : "/lsteamclient.so";
    QFile script(launcher), adapter(resolved.absolutePath() + library);
    if (!QFileInfo(adapter).isFile() || !script.open(QIODevice::ReadOnly) || !adapter.open(QIODevice::ReadOnly))
        return "missing";
    // Check the same pair as the generated launcher without executing it.
    const auto header = script.read(4096);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!header.contains("\nAPP_LIMIT = 0xffffff\n") ||
        !hash.addData(&adapter) || !header.contains("\nADAPTER_DIGEST = \"" + hash.result().toHex() + "\"\n"))
        return "mismatch";
    return "ready";
}

// Steam writes quoted KeyValues. Walk the exact hierarchy, skipping unrelated
// values without decoding them. A partial write must never look like a missing
// option. The scalar-only manifest reader cannot distinguish neighboring games.
class LaunchOptions
{
    const QByteArray app;
    const std::array<QByteArrayView, 7> path{"UserLocalConfigStore", "Software", "Valve", "Steam",
                                              "apps", app, "LaunchOptions"};
    QByteArrayView input, saved;
    bool apps = false;

    void skip()
    {
        while (!input.isEmpty()) {
            const auto ch = input.front();
            if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n') input.slice(1);
            else if (input.startsWith("//")) {
                const auto end = input.indexOf('\n');
                input.slice(end < 0 ? input.size() : end + 1);
            } else break;
        }
    }

    QByteArrayView token()
    {
        if (!input.startsWith('"')) return {};
        for (qsizetype i = 1; i < input.size(); ++i) {
            if (input[i] == '\\') ++i;
            else if (input[i] == '"') {
                const auto value = input.sliced(1, i - 1);
                input.slice(i + 1);
                skip();
                return value;
            }
        }
        return {};
    }

    bool block(unsigned depth, bool match)
    {
        if (depth > 64) return false;
        while (!input.isEmpty()) {
            if (input.front() == '}') {
                input.slice(1);
                skip();
                return depth != 0;
            }
            const auto key = token();
            if (key.isNull()) return false;
            const bool here = match && !key.compare(path[depth], Qt::CaseInsensitive);
            if (input.startsWith('{')) {
                if (here && depth + 1 == path.size()) return false;
                if (here && depth == 4) apps = true;
                input.slice(1);
                skip();
                if (!block(depth + 1, here)) return false;
            } else {
                const auto value = token();
                if (value.isNull()) return false;
                if (!here) continue;
                if (depth + 1 != path.size() || !saved.isNull()) return false;
                saved = value;
            }
        }
        return depth == 0;
    }

  public:
    explicit LaunchOptions(unsigned id) : app(QByteArray::number(id)) {}

    QString check(QByteArrayView data, const QString &launcher)
    {
        input = data;
        if (input.startsWith("\xef\xbb\xbf")) input.slice(3);
        skip();
        if (!block(0, true) || !apps) return "unknown";
        QByteArray value;
        for (qsizetype i = 0; i < saved.size(); ++i) {
            if (saved[i] == '\\' && i + 1 < saved.size() && (saved[i + 1] == '\\' || saved[i + 1] == '"')) ++i;
            value += saved[i];
        }
        const auto command = QString::fromUtf8(value).trimmed();
        if (command.isEmpty()) return "missing";
        // ScopeBuddy already owns these launches. Do not reinterpret shell
        // expressions, arguments, other commands or alternate profiles.
        for (const auto name : {"scb", "scopebuddy", "/usr/bin/scb", "/usr/bin/scopebuddy"}) {
            const auto simple = QString::fromLatin1(name) + " -- %command%";
            if (command != simple && command != "SCB_NOSCOPE=1 " + simple) continue;
            if (QStandardPaths::findExecutable(name).isEmpty()) return "other";
            return command == simple ? "scope" : "noscope";
        }
        // Only recognize our direct launch option. Other wrappers can supply
        // it indirectly, so never judge a custom command as a broken setup.
        return command == quoted(launcher) ? "matching" : "other";
    }
};

QString savedOption(unsigned id, const QString &root, const QString &owner, const QString &launcher)
{
    // SteamID64's low 32 bits identify the account's userdata directory.
    const auto account = quint32(owner.toULongLong());
    if (!account || root.isEmpty()) return "unknown";
    QFile file(root + "/userdata/" + QString::number(account) + "/config/localconfig.vdf");
    constexpr qint64 maxSize = 16 * 1024 * 1024;
    if (!QFileInfo(file).isFile() || !file.open(QIODevice::ReadOnly)) return "unknown";
    const auto size = file.size();
    if (size <= 0 || size > maxSize) return "unknown";
    const auto data = file.read(size + 1);
    if (file.error() != QFile::NoError || data.size() != size) return "unknown";
    return LaunchOptions{id}.check(data, launcher);
}

QString scopeRoot()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/scopebuddy";
}

QString scopePath(unsigned id)
{
    return scopeRoot() + "/AppID/" + QString::number(id) + ".conf";
}

QByteArray scopeProfile(unsigned id, QString path)
{
    // ScopeBuddy sources this file as Bash, then evaluates its command.
    // Quote the path independently at each step and never reparse game args.
    if (quoted(path).isEmpty()) return {};
    path.replace("'", "'\\''");
    return QString("# Multitap controller sharing\n"
                   "if [[ ${SteamAppId:-} == %1 && -x '%2' && -x /usr/bin/python3 ]]; then\n"
                   "    printf -v command '%q %s' '%2' \"$command\"\n"
                   "fi\n").arg(QString::number(id), path).toUtf8();
}

QString scopeState(unsigned id, const QString &saved, const QString &launcher)
{
    const bool selected = saved == "scope" || saved == "noscope";
    const QFileInfo info(scopePath(id));
    if (info.isSymbolicLink()) return selected ? "occupied" : "";
    if (info.exists()) {
        const auto expected = scopeProfile(id, launcher);
        QFile current(info.absoluteFilePath());
        if (!expected.isEmpty() && info.isFile() && info.size() == expected.size() &&
            current.open(QIODevice::ReadOnly) && current.read(expected.size()+1) == expected) return "linked";
        return selected ? "occupied" : "";
    }
    if (!selected) return {};
    const bool noScope = saved == "noscope" || QStandardPaths::findExecutable("gamescope").isEmpty();
    if (!QFileInfo(scopeRoot() + (noScope ? "/noscope.conf" : "/scb.conf")).isFile()) return "profile";
    return "available";
}
}

bool configureScope(const QString &root, const QString &owner, const QString &launcher, unsigned id, bool enable)
{
    if (!id || id > 0xffffff) return false;
    const auto saved = savedOption(id, root, owner, launcher);
    const auto state = scopeState(id, saved, launcher);
    const auto path = scopePath(id);
    if (!enable) return state == "linked" && QFile::remove(path);
    if (state != "available" || files(launcher) != "ready" ||
        !QFileInfo("/usr/bin/python3").isExecutable() || QStandardPaths::findExecutable("bwrap").isEmpty()) return false;
    const auto profile = scopeProfile(id, launcher);
    if (profile.isEmpty() || !QDir().mkpath(QFileInfo(path).absolutePath())) return false;
    // Publish a complete file without replacing a profile added during setup.
    QTemporaryFile draft(path + ".XXXXXX");
    if (!draft.open() || draft.write(profile) != profile.size() || !draft.flush()) return false;
    return ::link(QFile::encodeName(draft.fileName()).constData(), QFile::encodeName(path).constData()) == 0;
}

QString option(const QString &launcher)
{
    const QFileInfo file(launcher);
    return file.isFile() && file.isExecutable() ? quoted(launcher) : QString{};
}

QVariantMap inspect(const QString &root, const QString &owner, const QString &launcher, const QString &game)
{
    bool ok = false;
    const auto id = game.toUInt(&ok);
    if ((!game.isEmpty() && (!ok || game != QString::number(id))) || id > 0xffffff)
        return {{"game", "other"}};
    const auto saved = id ? savedOption(id, root, owner, launcher) : QString{};
    return {{"game", id ? "current" : "idle"},
            {"files", files(launcher)},
            {"option", saved}, {"scope", id ? scopeState(id, saved, launcher) : QString{}},
            {"bubblewrap", !QStandardPaths::findExecutable("bwrap").isEmpty()},
            {"python", QFileInfo("/usr/bin/python3").isExecutable()}};
}
}
