#include <QFileInfo>
#include <QSqlDatabase>
#include <QTemporaryDir>
#include <QTest>
#include <thread>

import reliquary.sqlite;

using namespace reliquary::sqlite;

class SQLiteTest final : public QObject {
    Q_OBJECT
private slots:
    void fileModesAndOwnership()
    {
        QTemporaryDir temp;
        const auto path = temp.filePath("test #1?mode=ro & 100%.db");
        const auto before = QSqlDatabase::connectionNames();
        for (auto mode : {Open::ReadOnly,Open::ReadWrite}) {
            QVERIFY_THROWS_EXCEPTION(Error,Connection(path,mode));
            QVERIFY(!QFileInfo::exists(path));
            QCOMPARE(QSqlDatabase::connectionNames(),before);
        }
        {
            Connection db(path,Open::Create);
            QVERIFY(QFileInfo::exists(path));
            db.query("CREATE TABLE sample (name TEXT, content BLOB)");
            const QString name = "A quote ' and a ? in text";
            const QByteArray bytes("a\0b",3);
            db.query("INSERT INTO sample VALUES (?,?)",{name,bytes});
            Connection reader(path,Open::ReadOnly);
            auto result = reader.query("SELECT * FROM sample WHERE name=?",{name});
            QVERIFY(result.next());
            QCOMPARE(result.value(0).toString(),name);
            QCOMPARE(result.value("content").toByteArray(),bytes);
            QVERIFY(!result.next());
            QVERIFY_THROWS_EXCEPTION(Error,reader.query("DELETE FROM sample"));
        }
        {
            auto cursor = Connection(path,Open::ReadOnly).query("SELECT * FROM sample");
            QVERIFY(cursor.next());
            QCOMPARE(QSqlDatabase::connectionNames().size(),before.size()+1);
        }
        QCOMPARE(QSqlDatabase::connectionNames(),before);
    }

    void transactions()
    {
        QTemporaryDir temp;
        const auto path = temp.filePath("sample.db");
        Connection db(path,Open::Create);
        db.query("CREATE TABLE sample (id INTEGER PRIMARY KEY)");
        {
            auto tx = db.begin(Begin::Immediate);
            db.query("INSERT INTO sample VALUES (1)");
            tx.commit();
            QVERIFY_THROWS_EXCEPTION(std::logic_error,tx.commit());
        }
        {
            auto tx = db.begin(Begin::Deferred);
            db.query("INSERT INTO sample VALUES (2)");
        }
        try {
            auto tx = db.begin(Begin::Immediate);
            db.query("INSERT INTO sample VALUES (3)");
            db.query("INSERT INTO sample VALUES (1)");
            QFAIL("Expected a uniqueness violation");
        } catch (const Error &error) {
            QCOMPARE(error.code & 0xff,19); // SQLITE_CONSTRAINT
        }
        auto result = db.query("SELECT id FROM sample");
        QVERIFY(result.next());
        QCOMPARE(result.value(0).toInt(),1);
        QVERIFY(!result.next());
    }

    void failedCommitAndContention()
    {
        QTemporaryDir temp;
        const auto path = temp.filePath("sample.db");
        Connection writer(path,Open::Create,0);
        writer.query("PRAGMA journal_mode=DELETE");
        writer.query("CREATE TABLE sample (id INTEGER)");
        Connection reader(path,Open::ReadWrite,0);
        Connection contender(path,Open::ReadWrite,0);
        {
            auto snapshot = reader.begin(Begin::Deferred);
            reader.query("SELECT * FROM sample");
            {
                auto change = writer.begin(Begin::Immediate);
                writer.query("INSERT INTO sample VALUES (7)");
                QVERIFY_THROWS_EXCEPTION(Busy,(void)contender.begin(Begin::Immediate));
                QVERIFY_THROWS_EXCEPTION(Busy,change.commit());
            }
            snapshot.commit();
        }
        // A failed COMMIT can leave the writer active. Both connections
        // must be immediately reusable without replaying its insert.
        auto change = reader.begin(Begin::Immediate);
        QVERIFY(!reader.query("SELECT * FROM sample").next());
        change.commit();
        QVERIFY(!writer.query("SELECT * FROM sample").next());
    }

    void lockedStatementIsNotBusy()
    {
        QTemporaryDir temp;
        Connection db(temp.filePath("sample.db"),Open::Create,0);
        db.query("CREATE TABLE sample (id INTEGER)");
        db.query("INSERT INTO sample VALUES (1), (2)");
        auto rows = db.query("SELECT id FROM sample");
        QVERIFY(rows.next());
        try {
            db.query("DROP TABLE sample");
            QFAIL("An active cursor should prevent dropping its table");
        } catch (const Busy &) {
            QFAIL("Retrying cannot release a statement on the same connection");
        } catch (const Error &error) {
            QCOMPARE(error.code & 0xff,6); // SQLITE_LOCKED
        }
        rows.finish();
        db.query("DROP TABLE sample");
    }

    void cursorErrors()
    {
        QTemporaryDir temp;
        Connection db(temp.filePath("sample.db"),Open::Create);
        // The first step succeeds. SQLite reports integer overflow only
        // when it reaches the second row.
        auto rows = db.query("SELECT 1 UNION ALL SELECT abs(-9223372036854775808)");
        QVERIFY(rows.next());
        QVERIFY_THROWS_EXCEPTION(Error,rows.next());
    }

    void separateWorkers()
    {
        QTemporaryDir temp;
        const auto path = temp.filePath("sample.db");
        Connection db(path,Open::Create);
        db.query("CREATE TABLE sample (id INTEGER)");
        bool rejected = false, read = false;
        std::thread worker([&] {
            try { db.query("SELECT 1"); }
            catch (const std::logic_error &) { rejected = true; }
            Connection local(path,Open::ReadOnly);
            read = local.query("SELECT count(*) FROM sample").next();
        });
        worker.join();
        QVERIFY(rejected);
        QVERIFY(read);
    }
};

QTEST_GUILESS_MAIN(SQLiteTest)
#include "sqlite.moc"
