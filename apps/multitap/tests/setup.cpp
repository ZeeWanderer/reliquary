#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QProcess>
#include <QTemporaryDir>
#include <QVariant>
#include <cstdio>

import multitap.setup;

using namespace multitap::setup;

#define CHECK(test) if (!(test)) { std::fprintf(stderr, "Failed at line %d\n", __LINE__); return 1; }

static bool put(const QString &path, const QByteArray &bytes, bool executable = false)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() &&
           (!executable || file.setPermissions(QFile::ReadOwner | QFile::ExeOwner));
}

int main(int argc, char **argv)
{
    QCoreApplication application(argc, argv);
    QTemporaryDir temp;
    CHECK(temp.isValid());
    const auto base = temp.path();
    const auto bin = base + "/pad 's \"launcher\" $special\\dir";
    const auto launcher = bin + "/launch";
    const auto adapter = bin + "/lsteamclient.so";
    const auto config = base + "/userdata/22/config";
    const auto file = config + "/localconfig.vdf";
    CHECK(QDir().mkpath(bin) && QDir().mkpath(config));
    qputenv("XDG_CONFIG_HOME", base.toUtf8());
    qputenv("PATH", bin.toUtf8());
    const auto account = QString::number((1ULL << 32) + 22);
    const auto status = [&] { return inspect(base, account, launcher, "3884860"); };
    CHECK(status()["game"] == "current");
    CHECK(inspect(base, account, launcher, "43")["game"] == "current");
    CHECK(!status().contains("title"));
    CHECK(inspect(base, account, launcher, "0")["game"] == "idle");
    CHECK(inspect(base, account, launcher, "17179869184")["game"] == "other");
    CHECK(!status()["bubblewrap"].toBool());
    CHECK(status()["files"] == "missing" && option(launcher).isEmpty());
    CHECK(status()["option"] == "unknown");
    CHECK(put(bin + "/bwrap", "test", true));
    CHECK(status()["bubblewrap"].toBool());

    const QByteArray bridge = "paired";
    const auto digest = QCryptographicHash::hash(bridge, QCryptographicHash::Sha256).toHex();
    const auto script = "#!/usr/bin/python3 -I\nAPP_LIMIT = 0xffffff\nADAPTER_DIGEST = \"" + digest + "\"\n";
    CHECK(put(launcher, script, true));
    CHECK(option(launcher) == "\"" + base + "/pad 's \\\"launcher\\\" \\$special\\\\dir/launch\" %command%");
    CHECK(put(launcher + "%command%", script, true) && option(launcher + "%command%").isEmpty());
    CHECK(status()["files"] == "missing");
    CHECK(put(adapter, "outdated") && status()["files"] == "mismatch");
    CHECK(put(adapter, bridge) && status()["files"] == "ready");
    CHECK(put(launcher + "d", script, true));
    CHECK(inspect(base, account, launcher + "d", "")["files"] == "missing");
    CHECK(put(bin + "/lsteamclientd.so", bridge));
    CHECK(inspect(base, account, launcher + "d", "")["files"] == "ready");
    CHECK(QFile::link(launcher + "d", base + "/shortcut"));
    CHECK(inspect(base, account, base + "/shortcut", "")["files"] == "ready");

    const QByteArray start = R"vdf("UserLocalConfigStore"
    {
        "Software" { "Valve" { "sTEam" { "Apps" {
            "42" { "LaunchOptions" "other %command%" }
            "3884860" { "nested" { "LaunchOptions" "ignored" }
                // unrelated braces { }
    )vdf";
    const QByteArray end = " } } } } } }\n";
    CHECK(put(file, start + end) && status()["option"] == "missing");
    CHECK(put(file, start + "\"launchoptions\" \"\"" + end) && status()["option"] == "missing");
    CHECK(put(file, start + "\"LaunchOptions\" \"scb -- %command%\"" + end));
    CHECK(status()["option"] == "other");
    CHECK(!QJsonDocument::fromVariant(status()).toJson().contains("scb"));
    const auto scope = base + "/scopebuddy";
    const auto profile = scope + "/AppID/3884860.conf";
    CHECK(QDir().mkpath(scope) && put(bin + "/scb", "test", true));
    CHECK(status()["option"] == "scope" && status()["scope"] == "profile");
    CHECK(!configureScope(base, account, launcher, 3884860, true));
    CHECK(put(scope + "/noscope.conf", "# fixture"));
    CHECK(status()["scope"] == "available");
    CHECK(inspect(base, account, launcher, "42")["option"] == "other");
    CHECK(!configureScope(base, account, launcher, 42, true));
    CHECK(!configureScope(base, account, launcher, 0, true));
    CHECK(!configureScope(base, "23", launcher, 3884860, true));
    CHECK(configureScope(base, account, launcher, 3884860, true));
    CHECK(status()["scope"] == "linked");
    CHECK(!configureScope(base, account, launcher, 3884860, true));
    QFile generated(profile);
    CHECK(generated.open(QIODevice::ReadOnly));
    const auto content = generated.readAll();
    generated.close();

    // The profile runs twice through shell parsing. Preserve a game path
    // with spaces, the empty argument and a literal dollar sign.
    const auto checkArgs = [&](const QString &app, bool wrapped) {
        QProcess shell;
        shell.start("/usr/bin/bash", {"--noprofile", "--norc", "-c", R"bash(
SteamAppId=$1
command='"game path" "" "\$price"'
source "$2"
eval "set -- $command"
printf '<%s>' "$@"
)bash", "fixture", app, profile});
        if (!shell.waitForFinished() || shell.exitCode()) return false;
        const auto prefix = wrapped ? "<" + launcher.toUtf8() + ">" : QByteArray();
        return shell.readAllStandardOutput() == prefix + "<game path><><$price>";
    };
    CHECK(checkArgs("3884860", true) && checkArgs("42", false));
    CHECK(put(profile, content + "# edited\n"));
    CHECK(!configureScope(base, account, launcher, 3884860, false));
    CHECK(status()["scope"] == "occupied" && !configureScope(base, account, launcher, 3884860, true));
    CHECK(QFile::remove(profile) && QFile::link(scope + "/noscope.conf", profile));
    CHECK(!configureScope(base, account, launcher, 3884860, true) && !configureScope(base, account, launcher, 3884860, false));
    CHECK(QFile::remove(profile) && put(profile, content));
    CHECK(put(file, start + "\"LaunchOptions\" \"scb -- %command% --custom\"" + end));
    CHECK(status()["option"] == "other" && status()["scope"] == "linked");
    CHECK(configureScope(base, account, launcher, 3884860, false) && !QFile::exists(profile));
    CHECK(!configureScope(base, account, launcher, 3884860, true));
    CHECK(put(file, start + "\"LaunchOptions\" \"SCB_NOSCOPE=1 scb -- %command%\"" + end));
    CHECK(status()["option"] == "noscope" && status()["scope"] == "available");

    auto saved = option(launcher).toUtf8();
    saved.replace("\\", "\\\\").replace("\"", "\\\"");
    const auto field = "\"LaunchOptions\" \"" + saved + "\"";
    const auto data = start + field + end;
    CHECK(put(file, data));
    CHECK(status()["option"] == "matching");
    CHECK(QFile::remove(adapter) && status()["option"] == "matching" && status()["files"] == "missing");
    CHECK(inspect(base, account, launcher + "d", "3884860")["option"] == "other");
    CHECK(inspect(base, "23", launcher, "3884860")["option"] == "unknown");
    CHECK(inspect(base, "", launcher, "3884860")["option"] == "unknown");
    CHECK(!QJsonDocument::fromVariant(status()).toJson().contains(base.toUtf8()));
    QFile after(file);
    CHECK(after.open(QIODevice::ReadOnly) && after.readAll() == data);
    after.close();
    CHECK(put(file, start + field) && status()["option"] == "unknown");
    CHECK(put(file, start + field + field + end) && status()["option"] == "unknown");
    CHECK(put(file, "\"Incomplete\" {}") && status()["option"] == "unknown");
}
