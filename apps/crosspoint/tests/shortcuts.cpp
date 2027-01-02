#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QLockFile>
#include <QStringList>
#include <QTemporaryDir>
#include <QTest>
#include <linux/input-event-codes.h>
#include <memory>
#include <optional>
#include <stop_token>
#include <utility>
import crosspoint.assignments;
import crosspoint.dispatch;
import crosspoint.shortcuts;

namespace actions = crosspoint::actions;
namespace shortcuts = crosspoint::shortcuts;

namespace
{
const QString first = "10000000-0000-4000-8000-00000000000a";
const QString second = "10000000-0000-4000-8000-00000000000b";

QJsonObject entry(const QString &kind, const QString &target, const QJsonArray &arguments = {})
{
    return {{"kind", kind}, {"name", "Studio"}, {"target", target}, {"arguments", arguments}};
}

bool writeFile(const QString &path, const QByteArray &bytes)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.flush();
}

QByteArray contents(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
}

QJsonObject launchStep(const QString &id)
{
    return {{"action", "launch:" + id}, {"hold", 0}, {"pause", 0}};
}

actions::Edge press(const QJsonArray &steps)
{
    return {1, {}, actions::macro({{"type", "macro"}, {"name", "Studio session"}, {"mode", "once"},
                                   {"delay", 0}, {"press", steps}, {"hold", QJsonArray{}},
                                   {"release", QJsonArray{}}})};
}

const QJsonObject prefix{{"action", "key:A"}, {"hold", 25}, {"pause", 50}};
const QJsonObject suffix{{"action", "key:B"}, {"hold", 25}, {"pause", 0}};

struct KeyRecorder final : actions::Dispatcher::Sink {
    explicit KeyRecorder(QList<int> &keys) : keys(keys) {}
    QList<int> &keys;
    QString open(const QList<int> &, const QList<int> &) override { return {}; }
    bool send(int code, bool down) override
    {
        keys.append(down ? code : -code);
        return true;
    }
    bool moveRelative(int, int) override { return false; }
    bool scroll(actions::Wheel) override { return false; }
    void close() override {}
};

struct Playback {
    QList<int> keys;
    QList<QStringList> checks;
    QStringList launches;
    QString error;
    actions::Dispatcher output{std::make_unique<KeyRecorder>(keys)};

    explicit Playback(const QString &root)
    {
        output.setExternalOutput([this, root](const QString &unit, const QStringList &ids,
                                               quint64 check, qint64 now) {
            checks.append(ids);
            QJsonObject checked;
            error = unit == "board" ? shortcuts::preflight(root, ids, &checked) : QStringLiteral("Unexpected device");
            actions::Dispatcher::Launch ready;
            if (error.isEmpty()) {
                ready = [this, root, checked](const QString &id, quint64 ticket, qint64 started) {
                    launches.append(id);
                    error = shortcuts::launch(root, {id}, checked);
                    output.finishLaunch(ticket, error.isEmpty(), started);
                    return true;
                };
            }
            QVERIFY(output.finishCheck(check, std::move(ready), now));
        });
    }
};
}

class ShortcutsTest final : public QObject
{
    Q_OBJECT
    QTemporaryDir fixture{QDir::current().filePath("shortcuts-XXXXXX")};
    QString root, path;
    const QFile::Permissions executable = QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner;

    bool createRecorder(const QString &program)
    {
        return writeFile(program, "#!/bin/sh\nprintf '%s\\0' \"$@\" > \"$0.result\"\n") &&
               QFile::setPermissions(program, executable);
    }

private slots:
    void init()
    {
        QVERIFY(fixture.isValid());
        root = fixture.filePath(QString::fromLatin1(QTest::currentTestFunction()));
        QVERIFY(QDir().mkdir(root));
        path = root + "/shortcuts.json";
    }

    void entrySchema()
    {
        const auto valid = entry("app", root + "/missing", {"", QString(128, 'x')});
        QVERIFY(shortcuts::validate(valid, false).isEmpty());
        QVERIFY(!shortcuts::validate(valid, true).isEmpty());
        for (const auto &key : valid.keys()) {
            auto item = valid;
            item.remove(key);
            QVERIFY(!shortcuts::validate(item, false).isEmpty());
            item[key] = 1;
            QVERIFY(!shortcuts::validate(item, false).isEmpty());
        }
        auto item = valid;
        item["command"] = "ignored";
        QVERIFY(!shortcuts::validate(item, false).isEmpty());
        item = valid;
        for (const auto &name : QStringList{"", " ", " Studio", "Studio ", "A\nB", QString(31, 'x')}) {
            item["name"] = name;
            QVERIFY(!shortcuts::validate(item, false).isEmpty());
        }
        item["name"] = QString(30, 'x');
        QVERIFY(shortcuts::validate(item, false).isEmpty());
        for (const auto &arg : QJsonArray{QString(129, 'x'), QString(1, QChar::Null), true, 2, QJsonObject{}})
            QVERIFY(!shortcuts::validate(entry("app", root, {arg}), false).isEmpty());
        QVERIFY(!shortcuts::validate(entry("command", root), false).isEmpty());
        for (const auto &kind : QStringList{"file", "folder", "web"}) {
            const auto item = entry(kind, kind == "web" ? "https://example.org" : root, {""});
            QVERIFY(!shortcuts::validate(item, false).isEmpty());
        }
    }

    void targetTypes()
    {
        const auto document = root + "/my document";
        const auto program = root + "/my app";
        QVERIFY(writeFile(document, "notes"));
        QVERIFY(writeFile(program, "#!/bin/sh\nexit 0\n"));
        QVERIFY(QFile::setPermissions(program, executable));
        QVERIFY(shortcuts::validate(entry("file", document), true).isEmpty());
        QVERIFY(shortcuts::validate(entry("folder", root), true).isEmpty());
        QVERIFY(shortcuts::validate(entry("app", program), true).isEmpty());
        QVERIFY(!shortcuts::validate(entry("file", program), true).isEmpty());
        QVERIFY(!shortcuts::validate(entry("file", root), true).isEmpty());
        QVERIFY(!shortcuts::validate(entry("app", document), true).isEmpty());
        QVERIFY(!shortcuts::validate(entry("app", root), true).isEmpty());
        QVERIFY(!shortcuts::validate(entry("folder", document), true).isEmpty());
        QVERIFY(writeFile(document + ".desktop", "[Desktop Entry]\n"));
        QVERIFY(QFile::link(document + ".desktop", root + "/alias"));
        QVERIFY(!shortcuts::validate(entry("file", root + "/alias"), true).isEmpty());
        for (const auto &kind : QStringList{"app", "file", "folder"}) {
            for (const auto &target : QStringList{"", "relative", ":/packaged", "file:///tmp", "~/app",
                                                   "-option", document + QChar::Null + "ignored"})
                QVERIFY(!shortcuts::validate(entry(kind, target), false).isEmpty());
            const auto missing = entry(kind, root + "/offline");
            QVERIFY(shortcuts::validate(missing, false).isEmpty());
            QVERIFY(!shortcuts::validate(missing, true).isEmpty());
        }
    }

    void webTargets()
    {
        for (const auto &url : QStringList{"https://example.org/a%20b?mail=a@b#c", "http://[::1]:8080/",
                                           "HTTPS://example.org/"})
            QVERIFY2(shortcuts::validate(entry("web", url), true).isEmpty(), qPrintable(url));
        for (const auto &url : QStringList{"example.org", "https:/example.org", "https://", "https://a b",
                                           "file:///etc", "javascript:alert(1)", "ftp://example.org/",
                                           "http://host/%zz", "https://user@example.org",
                                           "http://user:pass@example.org/", "https://@example.org",
                                           "https://example.org/\nnext", "https://example.org:70000/"})
            QVERIFY2(!shortcuts::validate(entry("web", url), false).isEmpty(), qPrintable(url));
    }

    void storage()
    {
        const auto app = entry("app", root + "/offline", {"one two", "three"});
        const QJsonObject entries{{first, app}};
        QVERIFY(shortcuts::read(root) == QJsonObject{});
        QVERIFY(!QFileInfo::exists(path));
        const auto redirected = root + "-xdg";
        QVERIFY(QFile::link(root, redirected));
        QVERIFY(shortcuts::save(redirected, {}, entries));
        QVERIFY(shortcuts::read(root) == entries);
        const auto exposed = QFile::ReadGroup | QFile::WriteGroup | QFile::ReadOther | QFile::WriteOther;
        QVERIFY(!(QFileInfo(path).permissions() & exposed));
        auto another = entry("folder", root);
        another["name"] = "sTuDiO";
        QVERIFY(!shortcuts::save(root, entries, {{first, app}, {second, another}}));
        another["name"] = "Photos";
        const QJsonObject both{{first, app}, {second, another}};
        QVERIFY(shortcuts::save(root, entries, both));
        QVERIFY(shortcuts::read(redirected) == both);
        for (const auto &id : QStringList{"", "../target", first.toUpper(), "{" + first + "}",
                                         "00000000-0000-0000-0000-000000000000"}) {
            QVERIFY(!shortcuts::save(root, both, {{id, app}}));
            QVERIFY(!shortcuts::preflight(root, {id}).isEmpty());
            QVERIFY(!shortcuts::launch(root, {id}).isEmpty());
        }
        QVERIFY(shortcuts::read(root) == both);
        QVERIFY(shortcuts::save(root, both, {}));
        QVERIFY(shortcuts::read(root) == QJsonObject{});
    }

    void staleAndUnsafeStorage()
    {
        const QJsonObject entries{{first, entry("app", root + "/offline")}};
        QVERIFY(shortcuts::save(root, {}, entries));
        QVERIFY(!shortcuts::save(root, {}, {}));
        const auto oversized = entry("file", "/" + QString(1024 * 1024, 'x'));
        QVERIFY(!shortcuts::save(root, entries, {{second, oversized}}));
        QLockFile lock(path + ".lock");
        QVERIFY(lock.tryLock());
        QVERIFY(!shortcuts::save(root, entries, {}));
        lock.unlock();
        QVERIFY(shortcuts::read(root) == entries);
        const auto saved = contents(path);
        auto document = QJsonDocument::fromJson(saved).object();
        document["version"] = 2;
        QVERIFY(writeFile(path, QJsonDocument(document).toJson()));
        QVERIFY(!shortcuts::read(root));
        document["version"] = 1;
        document["entries"] = QJsonObject{{first, QJsonObject{}}};
        QVERIFY(writeFile(path, QJsonDocument(document).toJson()));
        QVERIFY(!shortcuts::read(root));
        QVERIFY(writeFile(path, "{"));
        QVERIFY(!shortcuts::read(root));
        QVERIFY(!shortcuts::save(root, {}, entries));
        QCOMPARE(contents(path), QByteArray("{"));
        QVERIFY(writeFile(path, saved + QByteArray(1024 * 1024, ' ')));
        QVERIFY(!shortcuts::read(root));
        QVERIFY(writeFile(path, saved));
        QVERIFY(QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner | QFile::WriteGroup));
        QVERIFY(!shortcuts::read(root));
        QVERIFY(QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner));
        QVERIFY(QFile::link(path, path + ".lock"));
        QVERIFY(!shortcuts::save(root, entries, {}));
        QVERIFY(QFile::remove(path + ".lock"));
        QVERIFY(QFile::rename(path, root + "/original"));
        QVERIFY(QFile::link(root + "/original", path));
        QVERIFY(!shortcuts::read(root));
        QVERIFY(!shortcuts::save(root, entries, {}));
        QCOMPARE(contents(root + "/original"), saved);
    }

    void exactArguments()
    {
        const auto stub = root + "/record arguments";
        QVERIFY(createRecorder(stub));
        const QJsonArray args{"--title", "two words", "", "  padded  ", "$HOME", "*", "a;b", "\"quoted\"", "雪"};
        QByteArray expected;
        for (const auto &arg : args)
            expected += arg.toString().toUtf8() + '\0';
        const QJsonObject entries{{first, entry("app", stub, args)}};
        QVERIFY(shortcuts::save(root, {}, entries));
        QVERIFY(!shortcuts::launch(root, {second}).isEmpty());
        QCOMPARE(shortcuts::launch(root, {first}), QString{});
        QTRY_COMPARE_WITH_TIMEOUT(contents(stub + ".result"), expected, 3000);
        QVERIFY(QFile::remove(stub));
        QVERIFY(!shortcuts::launch(root, {first}).isEmpty());
        QVERIFY(shortcuts::read(root) == entries);
    }

    void directReport()
    {
        const auto stub = root + "/record";
        QVERIFY(createRecorder(stub));
        auto broken = entry("app", root + "/missing");
        broken["name"] = "Missing";
        QVERIFY(shortcuts::save(root, {}, {{first, entry("app", stub, {"first"})}, {second, broken}}));
        std::stop_source stop;
        stop.request_stop();
        QVERIFY(!shortcuts::launch(root, {first}, {}, stop.get_token()).isEmpty());
        QVERIFY(shortcuts::launch(root, {second, first}).contains("Missing"));
        QVERIFY(!QFileInfo::exists(stub + ".result"));
        QVERIFY(shortcuts::launch(root, {first, second}).contains("Missing"));
        QTRY_COMPARE_WITH_TIMEOUT(contents(stub + ".result"), QByteArray("first\0", 6), 3000);
    }

    void preflightTargets()
    {
        const auto stub = root + "/record arguments";
        QVERIFY(createRecorder(stub));
        auto missing = entry("app", root + "/removed");
        missing["name"] = "Camera";
        QVERIFY(shortcuts::save(root, {}, {{first, entry("app", stub)}, {second, missing}}));
        QVERIFY(shortcuts::preflight(root, {first}).isEmpty());
        const auto problem = shortcuts::preflight(root, {first, second});
        QVERIFY(problem.contains("Camera") && problem.contains("executable"));
        QVERIFY(!QFileInfo::exists(stub + ".result"));
        QVERIFY(writeFile(path, "{"));
        QVERIFY(shortcuts::preflight(root, {first}).contains("shortcuts.json"));
        QVERIFY(shortcuts::preflight(root, {}).isEmpty());
    }

    void macroPreflight()
    {
        const auto stub = root + "/record arguments";
        QVERIFY(createRecorder(stub));
        QVERIFY(shortcuts::save(root, {}, {{first, entry("app", stub)}}));
        const auto edge = press({prefix, launchStep(first), launchStep(second), launchStep(first)});
        QVERIFY(edge.macro);
        Playback run(root);
        QVERIFY(run.output.start());
        QVERIFY(run.output.apply("board", edge, 0));
        QCOMPARE(run.checks.size(), 1);
        QCOMPARE(run.checks.first().size(), 2);
        QVERIFY(run.checks.first().contains(first) && run.checks.first().contains(second));
        QVERIFY(run.error.contains("missing") && run.error.contains("Choose"));
        QVERIFY(!run.output.playing("board"));
        QVERIFY(run.output.advance(5000));
        QVERIFY(run.keys.isEmpty() && run.launches.isEmpty());
        QVERIFY(!QFileInfo::exists(stub + ".result"));
    }

    void macroLaunch()
    {
        const auto original = root + "/record arguments";
        const auto replacement = root + "/new recorder";
        QVERIFY(createRecorder(original));
        QVERIFY(createRecorder(replacement));
        const QJsonArray args{"--title", "two words", "", "a;b", "$HOME", "雪"};
        QByteArray expected;
        for (const auto &arg : args)
            expected += arg.toString().toUtf8() + '\0';
        const QJsonObject entries{{first, entry("app", original, args)}};
        QVERIFY(shortcuts::save(root, {}, entries));
        const auto edge = press({prefix, launchStep(first), suffix});
        QVERIFY(edge.macro);
        Playback run(root);
        QVERIFY(run.output.start());
        QVERIFY(run.output.apply("board", edge, 0));
        QCOMPARE(run.checks, QList<QStringList>({{first}}));
        QCOMPARE(run.keys, QList<int>({KEY_A}));
        QVERIFY(run.output.advance(25));
        QVERIFY(run.output.advance(74));
        QVERIFY(run.launches.isEmpty());
        QVERIFY(run.output.advance(75));
        QCOMPARE(run.error, QString{});
        QCOMPARE(run.launches, QStringList({first}));
        QCOMPARE(run.keys, QList<int>({KEY_A, -KEY_A}));
        QTRY_COMPARE_WITH_TIMEOUT(contents(original + ".result"), expected, 3000);
        QVERIFY(run.output.advance(100));
        QVERIFY(run.output.advance(125));
        QCOMPARE(run.keys, QList<int>({KEY_A, -KEY_A, KEY_B, -KEY_B}));
        QVERIFY(!run.output.playing("board"));

        // The same compiled binding resolves the edited card on the next press.
        QVERIFY(shortcuts::save(root, entries, {{first, entry("app", replacement, {"changed"})}}));
        QVERIFY(run.output.apply("board", edge, 200));
        QVERIFY(run.output.advance(225));
        QVERIFY(run.output.advance(275));
        QCOMPARE(run.error, QString{});
        QCOMPARE(run.checks.size(), 2);
        QCOMPARE(run.launches, QStringList({first, first}));
        QTRY_COMPARE_WITH_TIMEOUT(contents(replacement + ".result"), QByteArray("changed\0", 8), 3000);
    }

    void macroLaunchCancellation()
    {
        const auto stub = root + "/record arguments";
        QVERIFY(createRecorder(stub));
        QVERIFY(shortcuts::save(root, {}, {{first, entry("app", stub)}}));
        const auto edge = press({prefix, launchStep(first), suffix});
        QVERIFY(edge.macro);
        Playback run(root);
        QVERIFY(run.output.start());
        QVERIFY(run.output.apply("board", edge, 0));
        QVERIFY(run.output.cancelMacros("board"));
        QVERIFY(run.output.advance(5000));
        QCOMPARE(run.output.deadline(), -1);
        QCOMPARE(run.keys, QList<int>({KEY_A, -KEY_A}));
        QVERIFY(run.launches.isEmpty() && run.error.isEmpty());
        QVERIFY(!QFileInfo::exists(stub + ".result"));
    }

    void macroRetargeted()
    {
        const auto stub = root + "/record arguments";
        QVERIFY(createRecorder(stub));
        const QJsonObject original{{first, entry("app", stub, {"old"})}};
        const QJsonObject updated{{first, entry("app", stub, {"new"})}};
        QVERIFY(shortcuts::save(root, {}, original));
        const auto edge = press({prefix, launchStep(first), suffix});
        QVERIFY(edge.macro);
        Playback run(root);
        QVERIFY(run.output.start());
        QVERIFY(run.output.apply("board", edge, 0));
        QVERIFY(run.output.advance(25));
        QVERIFY(shortcuts::save(root, original, updated));
        QVERIFY(run.output.advance(75));
        QVERIFY(run.error.contains("changed"));
        QVERIFY(!run.output.playing("board"));
        QCOMPARE(run.keys, QList<int>({KEY_A, -KEY_A}));
        QVERIFY(!QFileInfo::exists(stub + ".result"));
        QVERIFY(run.output.apply("board", edge, 100));
        QVERIFY(run.output.advance(125));
        QVERIFY(run.output.advance(175));
        QCOMPARE(run.error, QString{});
        QTRY_COMPARE_WITH_TIMEOUT(contents(stub + ".result"), QByteArray("new\0", 4), 3000);
    }

    void macroTargetChanged()
    {
        const auto stub = root + "/record arguments";
        QVERIFY(createRecorder(stub));
        QVERIFY(shortcuts::save(root, {}, {{first, entry("app", stub)}}));
        const auto edge = press({prefix, launchStep(first), suffix});
        QVERIFY(edge.macro);
        Playback run(root);
        QVERIFY(run.output.start());
        QVERIFY(run.output.set("board", 2, {KEY_C}));
        QVERIFY(run.output.apply("board", edge, 0));
        QVERIFY(run.output.advance(25));
        QVERIFY(run.error.isEmpty());
        QVERIFY(QFile::remove(stub));
        QVERIFY(run.output.advance(75));
        QCOMPARE(run.launches, QStringList({first}));
        QVERIFY(run.error.contains("Studio"));
        QVERIFY(!run.output.playing("board"));
        QVERIFY(run.output.advance(5000));
        QCOMPARE(run.keys, QList<int>({KEY_C, KEY_A, -KEY_A}));
        QVERIFY(run.output.set("board", 2, {}));
        QCOMPARE(run.keys, QList<int>({KEY_C, KEY_A, -KEY_A, -KEY_C}));
    }
};

QTEST_GUILESS_MAIN(ShortcutsTest)
#include "shortcuts.moc"
