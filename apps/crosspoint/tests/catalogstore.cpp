#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QTemporaryDir>
#include <QTest>
#include <QVariantMap>
#include <QUrl>
#include <sys/stat.h>

import crosspoint.catalogstore;

using namespace crosspoint::catalog;

namespace
{
const QString game = "Steam:570";
const QString editor = "Desktop:org.example.editor";
const QVariantMap steam{{"source", "Steam"}, {"id", "570"}, {"name", "Dota 2"}};
const QVariantMap desktop{{"source", "Desktop"}, {"id", "org.example.Editor"}, {"name", "Editor"}};
const QJsonObject first{{"name", "Dota 2"}, {"added", 123}};
const QJsonObject initial{{game, first}};
const QJsonObject changed{{game, QJsonObject{{"name", "Dota 2"}, {"added", 123}, {"favorite", true}}}};

bool overwrite(const QString &path, const QByteArray &bytes)
{
    QFile out(path);
    return out.open(QIODevice::WriteOnly) && out.write(bytes) == bytes.size() && out.flush();
}
}

class CatalogStoreTest final : public QObject
{
    Q_OBJECT
    QTemporaryDir fixture{QDir::current().filePath("catalog-store-XXXXXX")};
    QString root, path;

private slots:
    void init()
    {
        QVERIFY(fixture.isValid());
        root = fixture.filePath(QString::fromLatin1(QTest::currentTestFunction()));
        path = root + "/library.json";
    }

    void programs()
    {
        QVERIFY(QDir().mkpath(root + "/other"));
        const auto path = root + "/Game #1";
        const auto other = root + "/other/Game #1";
        const auto link = root + "/alias";
        auto data = initial;
        const auto choose = [&](const QString &file, const QString &replace = {}) {
            return addProgram(data, QUrl::fromLocalFile(file), 321, replace);
        };
        QVERIFY(overwrite(path, "fixture"));
        QVERIFY(!choose(path).error.isEmpty());
        QVERIFY(!choose(root).error.isEmpty());
        QVERIFY(!choose("relative").error.isEmpty());
        QVERIFY(!addProgram(data, QUrl("file://remote/test"), 1).error.isEmpty());
        QVERIFY(!addProgram(data, QUrl("https://example.org/"), 1).error.isEmpty());
        QVERIFY(!addProgram(data, QUrl::fromLocalFile(path), -1).error.isEmpty());
        QVERIFY(QFile::setPermissions(path, QFile::ReadOwner | QFile::ExeOwner));
        for (const auto &extension : {".desktop", ".EXE"}) {
            QVERIFY(QFile::link(path, path + extension));
            QVERIFY(!choose(path + extension).error.isEmpty());
        }
        QCOMPARE(data, initial);
        QVERIFY(QFile::link(path, link));
        const auto first = choose(link);
        QVERIFY2(first.error.isEmpty(), qPrintable(first.error));
        QVERIFY(!first.existing && first.key.startsWith("Manual:"));
        const auto saved = data.value(first.key).toObject();
        QCOMPARE(saved.value("name").toString(), "Game #1");
        QCOMPARE(saved.value("path").toString(), QFileInfo(path).canonicalFilePath());
        QVERIFY(!saved.contains("match"));
        QCOMPARE(saved.value("added").toInteger(), 321);
        QVERIFY(!edit(data, game, "match", "abcd").isEmpty());
        QVERIFY(!edit(data, first.key, "match", path).isEmpty());
        QVERIFY(!edit(data, first.key, "match", "steam_app_").isEmpty());
        for (const auto *id : {"crosspoint", "Org.Reliquary.Crosspoint.desktop", "crosspoint-editor"}) {
            QVERIFY(edit(data, first.key, "match", id).contains("Crosspoint"));
            QCOMPARE(data.value(first.key).toObject(), saved);
        }
        QVERIFY(edit(data, first.key, "match", "org.example.Game.desktop").isEmpty());
        QCOMPARE(data.value(first.key).toObject().value("match").toString(), "org.example.game");
        QVERIFY(edit(data, first.key, "match", "").isEmpty());
        QCOMPARE(data.value(first.key).toObject(), saved);
        QVERIFY(edit(data, first.key, "match", "cs2").isEmpty());
        QVERIFY(edit(data, first.key, "rename", "My game").isEmpty());
        QVERIFY(edit(data, first.key, "favorite", "on").isEmpty());
        QVERIFY(edit(data, first.key, "hidden", "on").isEmpty());
        QVERIFY(edit(data, first.key, "excluded", "on").isEmpty());
        const auto before = data;
        QVERIFY(choose(path).existing);
        QCOMPARE(choose(link).key, first.key);
        QCOMPARE(data, before);
        QVERIFY(save(root, {}, data).isEmpty());
        QCOMPARE(load(root).data, before);
        QVERIFY(QFile::copy(path, other));
        const auto second = choose(other);
        QVERIFY(second.error.isEmpty() && !second.existing);
        QVERIFY(first.key != second.key);
        QVERIFY(QFile::remove(path));
        QVERIFY(!choose(other, first.key).error.isEmpty());
        QVERIFY(edit(data, second.key, "remove").isEmpty());
        const auto moved = choose(other, first.key);
        QVERIFY(moved.error.isEmpty());
        QVERIFY(!data.contains(first.key));
        auto relocated = before.value(first.key).toObject();
        relocated.insert("path", QFileInfo(other).canonicalFilePath());
        QCOMPARE(data.value(moved.key).toObject(), relocated);
        QCOMPARE(relocated.value("match").toString(), "730");
        QVERIFY(save(root, before, data).isEmpty());
        QVERIFY(!save(root, before, before).isEmpty());
        QCOMPARE(load(root).data, data);
        for (const auto &field : {"name", "path", "arguments", "match"}) {
            auto invalid = relocated;
            invalid.insert(field, field == QString("path") ? path : QString{});
            auto copy = data;
            copy.insert(moved.key, invalid);
            QVERIFY(!save(root, data, copy).isEmpty());
        }
        auto foreign = data;
        foreign.insert(game, relocated);
        QVERIFY(!save(root, data, foreign).isEmpty());
        QVERIFY(edit(data, moved.key, "excluded", "off").isEmpty());
        QVERIFY(edit(data, moved.key, "remove").isEmpty());
        QVERIFY(!reconcile(data, {QVariantMap{{"source", "Manual"}, {"path", other}, {"name", "Game"}}}, 123));
        QCOMPARE(data, initial);
    }

    void discoveries()
    {
        QCOMPARE(key(steam), game);
        QCOMPARE(key(desktop), editor);
        auto alsoSteamId = desktop;
        alsoSteamId["id"] = "570";
        QCOMPARE(key(alsoSteamId), QString("Desktop:570"));
        QJsonObject data;
        QVERIFY(reconcile(data, {steam, desktop, alsoSteamId}, 123));
        QCOMPARE(data.size(), 3);
        QCOMPARE(data.value(game).toObject(), first);
        QVERIFY(!reconcile(data, {}, 124));
        QVERIFY(!reconcile(data, {desktop}, 125));
        QCOMPARE(data.size(), 3);
        QVERIFY(edit(data, game, "rename", "  My title  ").isEmpty());
        for (const auto *flag : {"favorite", "hidden", "excluded"})
            QVERIFY(edit(data, game, flag, "on").isEmpty());
        auto updated = steam;
        updated["name"] = "New title";
        QVERIFY(reconcile(data, {updated, steam}, 126));
        QVERIFY(!reconcile(data, {updated, steam}, 127));
        const auto entry = data.value(game).toObject();
        QCOMPARE(entry.value("name").toString(), QString("New title"));
        QCOMPARE(entry.value("added").toInteger(), 123);
        QCOMPARE(entry.value("alias").toString(), QString("My title"));
        QVERIFY(!edit(data, game, "remove").isEmpty());
        QCOMPARE(data.value(game).toObject(), entry);
        QVERIFY(edit(data, game, "hidden", "off").isEmpty());
        QVERIFY(data.value(game).toObject().value("excluded").toBool());
        QVERIFY(edit(data, game, "hidden", "on").isEmpty());
        QVERIFY(edit(data, game, "excluded", "off").isEmpty());
        for (const auto *flag : {"favorite", "hidden"})
            QVERIFY(data.value(game).toObject().value(flag).toBool());
        QCOMPARE(data.value(game).toObject().value("alias").toString(), QString("My title"));
        QVERIFY(edit(data, game, "rename").isEmpty());
        QVERIFY(!data.value(game).toObject().contains("alias"));
        QVERIFY(edit(data, game, "rename", "Another title").isEmpty());
        QVERIFY(edit(data, game, "remove").isEmpty());
        QVERIFY(!data.contains(game));
        QVERIFY(data.contains(editor));
        QVERIFY(reconcile(data, {steam}, 150));
        QCOMPARE(data.value(game).toObject(), (QJsonObject{{"name", "Dota 2"}, {"added", 150}}));
    }

    void earlierLibrary()
    {
        QVERIFY(QDir().mkdir(root));
        QVERIFY(overwrite(path, R"({"version":1,"entries":{"Steam:570":{"name":"Dota 2","added":123,"completed":true}}})"));
        const auto original = load(root);
        QVERIFY(original.error.isEmpty());
        auto entries = original.data;
        QVERIFY(!edit(entries, game, "completed", "off").isEmpty());
        QVERIFY(edit(entries, game, "favorite", "on").isEmpty());
        QVERIFY(save(root, original.data, entries).isEmpty());
        QCOMPARE(load(root).data, entries);
        QVERIFY(entries.value(game).toObject().value("completed").toBool());
    }

    void invalidActionsAndScans()
    {
        QJsonObject data = initial;
        QVERIFY(!edit(data, editor, "favorite", "on").isEmpty());
        QVERIFY(!edit(data, game, "completed", "on").isEmpty());
        QVERIFY(!edit(data, game, "added", "on").isEmpty());
        QVERIFY(!edit(data, game, "favorite", "true").isEmpty());
        QVERIFY(!edit(data, game, "hidden").isEmpty());
        QVERIFY(!edit(data, game, "remove", "off").isEmpty());
        QVERIFY(!edit(data, game, "rename", "a\nb").isEmpty());
        QVERIFY(!edit(data, game, "rename", QString(49, 'x') + "  ").isEmpty());
        QCOMPARE(data, initial);
        QVERIFY(edit(data, game, "rename", QString(50, 'a')).isEmpty());
        QVERIFY(edit(data, game, "rename", " ").isEmpty());
        QCOMPARE(data, initial);
        for (const auto &id : QStringList{"0", "0570", "4294967296", "12.4", "a", "../1", ""}) {
            auto invalid = steam;
            invalid["id"] = id;
            QVERIFY(key(invalid).isEmpty());
        }
        auto invalid = desktop;
        invalid["id"] = "../bad";
        QVERIFY(key(invalid).isEmpty());
        QVERIFY(!reconcile(data, {invalid, QVariantMap{}, "junk"}, 456));
        invalid["id"] = true;
        QVERIFY(key(invalid).isEmpty());
        invalid = desktop;
        invalid["name"] = true;
        QVERIFY(!reconcile(data, {invalid}, 456));
        invalid["name"] = "a\nb";
        QVERIFY(!reconcile(data, {invalid}, 456));
        QVERIFY(!reconcile(data, {desktop}, -1));
        QCOMPARE(data, initial);
    }

    void atomicStorage()
    {
        const auto missing = load(root);
        QVERIFY(missing.error.isEmpty() && missing.data.isEmpty());
        QVERIFY(save(root, {}, {}).isEmpty());
        QVERIFY(!QFileInfo::exists(root));
        QVERIFY(save(root, {}, initial).isEmpty());
        QCOMPARE(load(root).data, initial);
        const auto publicBits = QFile::ReadGroup | QFile::WriteGroup | QFile::ReadOther | QFile::WriteOther;
        QVERIFY(!(QFile::permissions(path) & publicBits));
        const auto bytes = QJsonDocument(QJsonObject{{"version", 1}, {"entries", initial}}).toJson();
        QVERIFY(overwrite(path, bytes));
        QVERIFY(save(root, initial, initial).isEmpty());
        QFile previous(path);
        QVERIFY(previous.open(QIODevice::ReadOnly));
        QLockFile lock(path + ".lock");
        QVERIFY(lock.tryLock());
        QVERIFY(!save(root, initial, changed).isEmpty());
        QCOMPARE(load(root).data, initial);
        lock.unlock();
        QVERIFY(save(root, initial, changed).isEmpty());
        // An open reader keeps the complete prior document after publication.
        QCOMPARE(previous.readAll(), bytes);
        QCOMPARE(load(root).data, changed);
        QVERIFY(!save(root, initial, {}).isEmpty());
        QVERIFY(!save(root, initial, initial).isEmpty());
        QCOMPARE(load(root).data, changed);
        QVERIFY(save(root, changed, {}).isEmpty());
        const auto empty = load(root);
        QVERIFY(empty.data.isEmpty() && empty.error.isEmpty());
    }

    void malformed()
    {
        QVERIFY(QDir().mkdir(root));
        for (const auto &bytes : QList<QByteArray>{
                 "{", "[]", R"({"version":2,"entries":{}})", R"({"version":1,"entries":[]})",
                 R"({"version":1,"entries":{},"extra":0})", R"({"version":1,"entries":{"Steam:12":{}}})"}) {
            QVERIFY(overwrite(path, bytes));
            QVERIFY(!load(root).error.isEmpty());
            QVERIFY(!save(root, {}, initial).isEmpty());
            QFile unchanged(path);
            QVERIFY(unchanged.open(QIODevice::ReadOnly));
            QCOMPARE(unchanged.readAll(), bytes);
        }
        QVERIFY(QFile::resize(path, 16 * 1024 * 1024 + 1));
        QVERIFY(!load(root).error.isEmpty());
        QVERIFY(!save(root, {}, initial).isEmpty());
        QVERIFY(QFile::remove(path));
        for (const auto &id : QStringList{"Steam:01", "Desktop:Foo", "Desktop:../bad", "Other:123"})
            QVERIFY(!save(root, {}, {{id, first}}).isEmpty());
        for (const auto &patch : QList<QJsonObject>{
                 {{"name", ""}}, {{"name", "a\nb"}}, {{"added", -1}}, {{"added", 0.5}},
                 {{"favorite", false}}, {{"hidden", "on"}}, {{"alias", QString(51, 'a')}}, {{"other", true}}}) {
            auto entry = first;
            for (auto it = patch.begin(); it != patch.end(); ++it)
                entry.insert(it.key(), it.value());
            const QJsonObject data{{game, entry}};
            QVERIFY(!save(root, {}, data).isEmpty());
            QVERIFY(overwrite(path, QJsonDocument(QJsonObject{{"version", 1}, {"entries", data}}).toJson()));
            QVERIFY(!load(root).error.isEmpty());
            QVERIFY(QFile::remove(path));
        }
    }

    void unsafePaths()
    {
        const auto redirected = root + "-link";
        const auto other = root + "-other";
        QVERIFY(QDir().mkdir(root));
        QVERIFY(QFile::link(root, redirected));
        QVERIFY(save(redirected, {}, initial).isEmpty());
        QCOMPARE(load(root).data, initial);
        QVERIFY(QFile::rename(path, other));
        QVERIFY(QFile::link(other, path));
        QVERIFY(!load(root).error.isEmpty());
        QVERIFY(!save(root, initial, changed).isEmpty());
        QVERIFY(QFileInfo(path).isSymLink());
        QVERIFY(QFile::remove(path));
        QVERIFY(QFile::link(other, path + ".lock"));
        QVERIFY(!save(root, {}, changed).isEmpty());
        QVERIFY(QFile::remove(path + ".lock"));
        QVERIFY(QFile::rename(other, path));
        QCOMPARE(load(root).data, initial);
        QVERIFY(QFile::rename(path, other));
        QVERIFY(QFile::link(other, path));
        QVERIFY(QFile::remove(other));
        QVERIFY(!load(root).error.isEmpty());
        QVERIFY(!save(root, {}, changed).isEmpty());
        QVERIFY(QFile::remove(path));
        QCOMPARE(::mkfifo(QFile::encodeName(path).constData(), 0600), 0);
        QVERIFY(!load(root).error.isEmpty());
        QVERIFY(!save(root, {}, changed).isEmpty());
        QVERIFY(QFile::remove(path));
        QVERIFY(QDir().mkdir(path));
        QVERIFY(!load(root).error.isEmpty());
        QVERIFY(!save(root, {}, changed).isEmpty());
    }
};

QTEST_GUILESS_MAIN(CatalogStoreTest)
#include "catalogstore.moc"
