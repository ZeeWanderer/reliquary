#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>
#include <QVariant>
#include <sys/stat.h>

import crosspoint.catalogscan;
import reliquary.steamgames;

using crosspoint::catalog::scan;

namespace
{
bool writeFile(const QString &path, const QByteArray &bytes)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}

bool install(const QString &root, const QByteArray &id, const QByteArray &name, const QByteArray &fields)
{
    const auto folder = root + "/steamapps";
    return QDir().mkpath(folder + "/common/Test") &&
           writeFile(folder + "/appmanifest_" + QString::fromLatin1(id) + ".acf",
                     "\"AppState\" { \"appid\" \"" + id + "\" \"name\" \"" + name +
                     "\" \"StateFlags\" \"4\" \"installdir\" \"Test\" " + fields + " }");
}

bool launcher(const QString &root, const QString &file, const QByteArray &fields)
{
    return QDir().mkpath(root) && writeFile(root + "/" + file + ".desktop", "[Desktop Entry]\nType=Application\n" + fields);
}
}

class CatalogScanTest : public QObject
{
    Q_OBJECT
private slots:
    void manifests()
    {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        const auto root = temp.path();
        const auto other = root + "/Second Library";
        QVERIFY(install(root, "8", "Another", R"("LastPlayed" "0" "SizeOnDisk" "0")"));
        QVERIFY(install(other, "570", "Zeta",
                        R"("LastPlayed" "1720000400" "SizeOnDisk" "34687123456" "LastOwner" "123456")"));
        QVERIFY(writeFile(root + "/steamapps/libraryfolders.vdf",
                          "\"libraryfolders\" { \"1\" { \"path\" \"" + other.toUtf8() + "\" } }"));
        QVERIFY(install(root, "9", "Steam Linux Runtime 3", {}));
        QVERIFY(install(root, "10", "Proton Experimental", {}));
        QVERIFY(writeFile(root + "/steamapps/appmanifest_11.acf",
                          R"("appid" "11" "name" "Stale" "StateFlags" "4" "installdir" "Missing")"));
        const QVariantList expected{
            QVariantMap{{"id", "570"}, {"name", "Zeta"}, {"source", "Steam"},
                        {"lastPlayed", qint64(1720000400)}, {"sizeBytes", qint64(34687123456)}},
            QVariantMap{{"id", "8"}, {"name", "Another"}, {"source", "Steam"}, {"sizeBytes", qint64(0)}}};
        const auto rows = scan(root, {});
        QCOMPARE(rows, expected);
        const auto game = rows.first().toMap();
        QCOMPARE(game.value("lastPlayed").typeId(), int(QMetaType::LongLong));
        QCOMPARE(game.value("sizeBytes").typeId(), int(QMetaType::LongLong));

        // Multitap only consumes IDs and titles, in recency order.
        const QVariantList legacy{QVariantMap{{"id", "570"}, {"name", "Zeta"}},
                                  QVariantMap{{"id", "8"}, {"name", "Another"}}};
        QCOMPARE(reliquary::steamgames::games(root), legacy);
    }

    void missingOrInvalidMetadata()
    {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        QVERIFY(install(temp.path(), "1", "Missing", {}));
        QVERIFY(install(temp.path(), "2", "Negative", R"("LastPlayed" "-1" "SizeOnDisk" "-200")"));
        QVERIFY(install(temp.path(), "3", "Unreadable", R"("LastPlayed" "unknown" "SizeOnDisk" "2.0GB")"));
        QVERIFY(install(temp.path(), "4", "Overflow",
                        R"("LastPlayed" "1700000000000" "SizeOnDisk" "9223372036854775808")"));
        const auto rows = scan(temp.path(), {});
        QCOMPARE(rows.size(), 4);
        for (const auto &row : rows) {
            QVERIFY(!row.toMap().contains("lastPlayed"));
            QVERIFY(!row.toMap().contains("sizeBytes"));
        }
    }

    void redirectedOrIncompleteManifest()
    {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        const auto dir = temp.path() + "/steamapps";
        QVERIFY(install(temp.path(), "9", "Redirected", {}));
        const auto file = dir + "/appmanifest_9.acf";
        QVERIFY(QFile::rename(file, temp.path() + "/other"));
        QVERIFY(QFile::link(temp.path() + "/other", file));
        QVERIFY(install(temp.path(), "10", "Partial", QByteArray(1024 * 1024, ' ')));
        QCOMPARE(::mkfifo(QFile::encodeName(dir + "/libraryfolders.vdf"), 0600), 0);
        QVERIFY(scan(temp.path(), {}).isEmpty());
    }

    void mergeSteamShortcuts()
    {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        const auto dir = temp.path() + "/applications";
        QVERIFY(install(temp.path(), "570", "Zeta", {}));
        QVERIFY(launcher(dir, "A Title", "Name=Alias\nIcon=steam_icon_570\nExec=/usr/bin/steam steam://rungameid/570\nCategories=Game;ActionGame;"));
        QVERIFY(launcher(dir, "B", "Name=Other\nExec=flatpak run com.valvesoftware.Steam steam://run/570/\nCategories=StrategyGame;"));
        QVERIFY(launcher(dir, "C", "Name=Direct\nExec=bazzite-steam -applaunch 570\nCategories=ActionGame;"));
        QVERIFY(launcher(dir, "Dota2", "Name=Alias by ID\nCategories=Game;"));
        QVERIFY(launcher(dir, "steam_app_570", "Name=Alias by class\n"));
        QVERIFY(launcher(dir, "Missing", "Name=Deleted\nExec=steam steam://rungameid/40"));
        QVERIFY(launcher(dir, "org.example.Local", "Name=Zeta\nExec=other steam://rungameid/570"));
        const auto rows = scan(temp.path(), {dir});
        QCOMPARE(rows.size(), 2);
        const auto steam = rows.first().toMap();
        QCOMPARE(steam.value("id").toString(), "570");
        QCOMPARE(steam.value("source").toString(), "Steam");
        QCOMPARE(steam.value("name").toString(), "Zeta");
        QCOMPARE(steam.value("genres").toStringList(), QStringList({"Action", "Strategy"}));
        QVERIFY(!steam.contains("desktopFile"));
        QCOMPARE(steam.value("icon").toString(), "steam_icon_570");
        QCOMPARE(rows.last().toMap().value("id").toString(), "org.example.local");
    }

    void desktopEntries()
    {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        const auto local = temp.path() + "/local";
        const auto system = temp.path() + "/system";
        QVERIFY(launcher(local, "org.example.Games", "Name=  Zulu   Chess  \nName[fr]=Autre\nIcon=chess-app\n"
            "Exec=\"/opt/Example Game\" --private=not-exported %U\n"
            "Categories=Game;X-Unknown; BoardGame;BoardGame;Utility;LogicGame;\n"
            "[Desktop Action other]\nName=Alternative\nNoDisplay=true\nCategories=CardGame;"));
        QVERIFY(launcher(system, "org.example.Games", "Name=Fallback"));
        QVERIFY(launcher(system, "org.example.Alpha", "Name=alpha\nDBusActivatable=true"));
        QVERIFY(launcher(system, "blocked", "Name=Other\nExec=other"));
        QVERIFY(writeFile(local + "/blocked.desktop", "[Desktop Entry]\nHidden = true"));
        QVERIFY(launcher(local, "hidden", "Name=Hidden\nNoDisplay=true\nExec=other"));
        QVERIFY(launcher(local + "/subfolder", "nested", "Name=Nested\nExec=nested"));
        QVERIFY(launcher(local, "Bad ID", "Name=Unmatchable"));
        const QVariantList expected{
            QVariantMap{{"id", "org.example.alpha"}, {"name", "alpha"}, {"source", "Desktop"}},
            QVariantMap{{"id", "org.example.games"}, {"name", "Zulu Chess"}, {"source", "Desktop"},
                        {"icon", "chess-app"}, {"genres", QStringList{"Board", "Logic"}}}};
        const auto rows = scan({}, {local, system, local});
        QCOMPARE(rows, expected);
        QCOMPARE(rows.last().toMap().value("genres").typeId(), int(QMetaType::QStringList));
    }

    void editorIsNotAGame()
    {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        for (const auto *id : {"Crosspoint", "org.reliquary.Crosspoint", "crosspoint-editor", "org.example.Editor"})
            QVERIFY(launcher(temp.path(), id, "Name=Editor\nExec=editor"));
        const auto rows = scan({}, {temp.path()});
        QCOMPARE(rows.size(), 1);
        QCOMPARE(rows.first().toMap().value("id").toString(), "org.example.editor");
    }

    void matchingWithoutCommands()
    {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        const auto dir = temp.path();
        QVERIFY(launcher(dir, "no-method", "Name=Match only\n[Desktop Action other]\nExec=other"));
        QVERIFY(launcher(dir, "empty", "Name=Empty\nExec=  "));
        QVERIFY(launcher(dir, "bad", "Name=Bad\nExec=\"bad"));
        QVERIFY(launcher(dir, "repeated", "Name=Repeated\nExec=one\nExec=two"));
        QVERIFY(launcher(dir, "large", "Name=Large\nExec=large\n#" + QByteArray(65536, 'x') + "\nHidden=true"));
        QVERIFY(launcher(dir, "binary", "Name=Binary\nExec=binary\n" + QByteArray(1, '\0')));
        QVERIFY(writeFile(dir + "/link.desktop", "[Desktop Entry]\nType=Link\nName=Website\nURL=https://example.org"));
        QCOMPARE(::mkfifo(QFile::encodeName(dir + "/pipe.desktop"), 0600), 0);
        const auto rows = scan({}, {dir});
        QCOMPARE(rows.size(), 3);
        QStringList ids;
        for (const auto &row : rows)
            ids.append(row.toMap().value("id").toString());
        QCOMPARE(ids, QStringList({"bad", "empty", "no-method"}));
    }

    void exportedAppRescan()
    {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        const auto root = temp.path() + "/applications";
        QVERIFY(QDir().mkpath(root));
        const auto exported = temp.path() + "/export.desktop";
        QVERIFY(launcher(temp.path(), "export", "Name=App\nExec=app"));
        QVERIFY(QFile::link(exported, root + "/org.example.App.desktop"));
        const auto rows = scan({}, {root});
        QCOMPARE(rows.size(), 1);
        QCOMPARE(rows.first().toMap().value("id").toString(), "org.example.app");
        QVERIFY(launcher(temp.path(), "export", "Name=App\nExec=app\nHidden=true"));
        QVERIFY(scan({}, {root}).isEmpty());
    }
};

QTEST_GUILESS_MAIN(CatalogScanTest)
#include "catalogscan.moc"
