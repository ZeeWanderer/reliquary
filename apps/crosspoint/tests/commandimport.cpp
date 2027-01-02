#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>
#include <stop_token>
#include <sys/stat.h>

import crosspoint.commandimport;
import crosspoint.profiles;

namespace ci = crosspoint::commandimport;
using namespace crosspoint;

class ImportTest final : public QObject
{
    Q_OBJECT
    const QByteArray sample = R"({"applications":[
        {"name":"Beacon","applicationId":"one","detection":[{"steam":{"appId":"42"}}],
         "categoryColors":[{"tag":"Open / Close","hex":"#7eAbee"}],
         "commands":[
           {"name":"Look / Activate","category":"Open / Close","keystroke":["Q"]},
           {"name":"Cycle","category":"Kit","keystroke":["RCTRL","NUMSTAR"]},
           {"name":"Cycle","category":"Kit","keystroke":["H"]},
           {"name":"Cycle","category":"Kit","keystroke":["H"]},
           {"name":"Repeat","category":"Kit","keystroke":["Y","Y"]},
           {"name":"Other","category":"Kit","keystroke":[]}]},
        {"name":"Alt","applicationId":"two","detection":[{"steam":{"appId":"42"}}],
         "commands":[{"name":"Look / Activate","category":"Open / Close","keystroke":["Z"]}]}
    ]})";
private slots:
    void selection()
    {
        auto out = ci::parse(sample, "42");
        QCOMPARE(out.games.size(), 2);
        QVERIFY(out.games[0].match && out.games[1].match);
        QCOMPARE(out.games[1].title, "Beacon");
        QCOMPARE(out.games[1].warnings.size(), 2);
        const auto book = out.games[1].book;
        const auto commands = commandDefaults("42", book);
        const auto groups = commandCategories("42", book);
        QCOMPARE(groups.size(), 5);
        const auto keypad = commands.key("RCTRL+NUMASTERISK");
        QVERIFY(importedCommand(keypad));
        QVERIFY(validProfileValue(keypad, "RCTRL+NUMASTERISK"));
        const auto action = commands.key("Q");
        const auto group = groups.value(action).toString();
        QVERIFY(importedCommand(action));
        QVERIFY(importedColor("cmdColor:" + group));
        QCOMPARE(book["labels"].toObject()[action].toString(), "Look / Activate");
        for (const auto &field : commands.keys()) QVERIFY(!field.contains('/'));
        QVERIFY(!commandDefaults("42", out.games[0].book).contains(action));
        const auto edited = ci::parse(QByteArray(sample).replace("\"Q\"", "\"W\""), "42");
        QCOMPARE(commandDefaults("42", edited.games[1].book).value(action).toString(), "W");
        QCOMPARE(commandDefaults("730", book), commandDefaults("730"));
        const QVariantMap edits{{"commandLighting", true}, {action, "W"}};
        const auto active = keyPalette({}, edits, commands, groups);
        QCOMPARE(active["colors"].toMap()["k:W"].toString(), "#7eabee");
        QVERIFY(!active["categories"].toMap().contains("k:Q"));
        QVERIFY(active["categories"].toMap().contains("k:RCTRL"));
        QVERIFY(!active["categories"].toMap().contains("k:NUMASTERISK"));
        QCOMPARE(keyPalette({{"k:W", "#fd5426"}}, edits, commands, groups)["colors"].toMap()["k:W"].toString(), "#fd5426");
        QVERIFY(keyPalette({}, edits, commandDefaults("42"))["categories"].toMap().isEmpty());
        const QJsonObject saved{{"board/" + action, "W"}, {"board/cmdColor:" + group, "#ffb542"}};
        const auto backup = backupDocument("bc412d6d-ce53-47a9-ab67-9f30bd8787dd", "Game", {}, saved);
        QCOMPARE(parseBackup(backup)["edits"].toObject(), saved);
    }
    void catalogTokens()
    {
        for (const auto separator : {"\\u2028", "\\u2029"}) {
            const auto bad = QByteArray(sample).replace("Beacon", QByteArray("Beacon") + separator + "Game");
            const auto out = ci::parse(bad, "42");
            QCOMPARE(out.games.size(), 1);
            QCOMPARE(out.games.first().title, "Alt");
        }
        const auto one = ci::parse(QByteArray(sample).replace("\"Q\"", "\"LCTRL+Q\""), "42");
        const auto two = ci::parse(QByteArray(sample).replace("\"Q\"", "\"LCTRL\",\"Q\""), "42");
        QCOMPARE(one.games.size(), 2);
        QCOMPARE(two.games.size(), 2);
        const auto proper = commandDefaults("42", two.games[1].book);
        const auto key = proper.key("LCTRL+Q");
        QVERIFY(importedCommand(key));
        const auto unbound = commandDefaults("42", one.games[1].book);
        QVERIFY(unbound.contains(key));
        QCOMPARE(unbound.value(key).toString(), QString{});
        QCOMPARE(one.games[1].warnings.size(), two.games[1].warnings.size() + 1);
    }
    void storage()
    {
        QTemporaryDir temp(QDir::current().filePath("command-book-XXXXXX"));
        QVERIFY(temp.isValid());
        const auto set = ci::parse(sample, "42").games.first().book;
        const auto revision = saveCommands(temp.path(), set);
        QCOMPARE(revision.size(), 64);
        QCOMPARE(readCommands(temp.path(), revision), set);
        QVERIFY(readCommands(temp.path(), "../profiles").isEmpty());
        QFile path(temp.filePath("commands/" + revision + ".json"));
        QVERIFY(path.open(QIODevice::Append));
        path.write(" ");
        path.close();
        QVERIFY(readCommands(temp.path(), revision).isEmpty());
        auto bad = set;
        bad["values"] = QJsonObject{{"commandLighting", true}};
        QVERIFY(saveCommands(temp.path(), bad).isEmpty());
        const auto fifo = temp.filePath("pipe");
        QVERIFY(::mkfifo(QFile::encodeName(fifo).constData(), 0600) == 0);
        QVERIFY(!ci::file(fifo, "42").error.isEmpty());
        QVERIFY(!ci::parse("{}", "42").error.isEmpty());
        QVERIFY(!ci::parse(QByteArray(ci::maxBytes + 1, ' '), "42").error.isEmpty());
        std::stop_source stop;
        stop.request_stop();
        QVERIFY(ci::parse(sample, "42", stop.get_token()).games.isEmpty());
        QVERIFY(ci::resource(R"({"applicationPath":"assets/../applications.json"})").isEmpty());
        QCOMPARE(ci::resource(R"({"applicationPath":"assets/2026.1.abc/applications.json"})"), "assets/2026.1.abc/applications.json");
    }
};

QTEST_GUILESS_MAIN(ImportTest)
#include "commandimport.moc"
