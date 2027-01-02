#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>
#include <optional>
import crosspoint.profiles;
import crosspoint.scripts;

using namespace crosspoint;
using namespace crosspoint::scripts;

class ScriptTest final : public QObject
{
    Q_OBJECT
private slots:
    void scriptLinks()
    {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        const auto root = temp.path();
        QJsonObject index{{"games", QJsonObject{{"Game", "123"}}}, {"version", 2}};
        QVERIFY(saveIndex(root, index));
        Book book;
        const auto write = [&](const Book &next) {
            if (!publish(root, index, book, next)) return false;
            book = next;
            apply(index, book);
            return readIndex(root) == index && read(root, index) == book;
        };
        QString id;
        auto next = book;
        QVERIFY(edit(next, "Game", "save", id, "Pulse", "return 1", false).isEmpty());
        QVERIFY(!id.isEmpty() && next.links.isEmpty());
        QVERIFY(write(next));
        const auto stale = next;
        const auto older = index;
        QVERIFY(edit(next, "Game", "link", id, {}, {}, false).isEmpty());
        QVERIFY(edit(next, "Desktop", "link", id, {}, {}, false).isEmpty());
        QVERIFY(write(next));
        QVERIFY(!publish(root, older, stale, stale));
        QVERIFY(!edit(next, "Game", "save", id, "Edit", "return 2", false).isEmpty());
        QCOMPARE(next, book);
        QVERIFY(edit(next, "Game", "save", id, "Edit", "return 2", true).isEmpty());
        QVERIFY(write(next));
        QCOMPARE(book.links.size(), 2);
        auto games = index.value("games").toObject();
        games.insert("Other", games.take("Game"));
        index["games"] = games;
        renameVariant(index, "Game", "Other");
        QVERIFY(saveIndex(root,index));
        book = *read(root,index);
        QCOMPARE(book.links.value("Other").toString(), id);
        QVERIFY(!book.links.contains("Game"));
        next = book;
        QString copy;
        QVERIFY(!edit(next, "Desktop", "save", copy, "EDIT", "x", false).isEmpty());
        QVERIFY(edit(next, "Desktop", "save", copy, "Copy", "return 2", false).isEmpty());
        QVERIFY(copy != id);
        QVERIFY(!edit(next, "Other", "link", copy, {}, {}, false).isEmpty());
        QVERIFY(edit(next, "Other", "link", copy, {}, {}, true).isEmpty());
        QVERIFY(write(next));
        QVERIFY(!edit(next, "Desktop", "delete", id, {}, {}, false).isEmpty());
        QVERIFY(edit(next, "Desktop", "delete", id, {}, {}, true).isEmpty());
        QVERIFY(write(next));
        QVERIFY(!book.entries.contains(id) && !book.links.contains("Desktop"));
        QCOMPARE(book.links.value("Other").toString(), copy);
        renameVariant(index, "Other");
        QVERIFY(!index.contains("scriptLinks"));
        QVERIFY(read(root,index)->entries.contains(copy));
    }

    void scriptPermissions()
    {
        QTemporaryDir temp;
        const auto dir = temp.path();
        QVERIFY(saveIndex(dir,{}));
        const auto initial = *readIndex(dir);
        Book book;
        QString id;
        const QStringList inputs{"assign:F3"};
        QVERIFY(edit(book,"Desktop","save",id,"A","return 1",false).isEmpty());
        QVERIFY(!authorize(book,"Desktop","unit",id,inputs,false,Keys).isEmpty());
        QVERIFY(edit(book,"Desktop","link",id,{},{},false).isEmpty());
        QVERIFY(authorize(book,"Desktop","unit",id,inputs,false,Keys).isEmpty());
        QVERIFY(publish(dir,initial,{},book));
        const auto disk = *readIndex(dir);
        const auto active = program(dir,disk,"Desktop","unit",inputs,false);
        QCOMPARE(active.outputs,int(Keys));
        const auto grant = book.access.value("Desktop").toObject().value("unit").toObject();
        QVERIFY(!active.accessRevision.isEmpty());
        QCOMPARE(active.accessRevision, accessRevision("Desktop", "unit", grant));
        QVERIFY(accessRevision("Desktop", "unit", {}).isEmpty());
        QVERIFY(active.accessRevision != accessRevision("Game", "unit", grant));
        QVERIFY(active.accessRevision != accessRevision("Desktop", "other", grant));
        for (const auto field : {"id", "source", "controls", "outputs", "mouseEvents", "macros"}) {
            auto changedGrant = grant;
            changedGrant[field] = "different";
            QVERIFY(active.accessRevision != accessRevision("Desktop", "unit", changedGrant));
        }
        QVERIFY(program(dir,disk,"Desktop","other",inputs,false).id.isEmpty());
        QVERIFY(program(dir,disk,"Desktop","unit",{"assign:F2"},false).id.isEmpty());
        QVERIFY(program(dir,disk,"Desktop","unit",inputs,true).id.isEmpty());
        auto next = book;
        QVERIFY(edit(next,"Desktop","save",id,"A","return 2",true).isEmpty());
        QVERIFY(next.access.isEmpty());
        const auto stale = book.access;
        QVERIFY(publish(dir,disk,book,next));
        auto changed = *readIndex(dir);
        changed["scriptAccess"] = stale;
        QVERIFY(program(dir,changed,"Desktop","unit",inputs,false).id.isEmpty());
        QVERIFY(!authorize(next,"Desktop","unit",id,inputs,false,16).isEmpty());
        QVERIFY(authorize(next,"Desktop","unit",id,inputs,false,Motion).isEmpty());
        QVERIFY(approved(next,"Desktop","unit",inputs,false));
        QVERIFY(authorize(next,"Desktop","unit",id,inputs,false,allOutputs).isEmpty());
        QVERIFY(approved(next,"Desktop","unit",inputs,false));
        QVERIFY(authorize(next,"Desktop","unit",id,inputs,false,Keys).isEmpty());
        QVERIFY(authorize(next,"Desktop","unit",id,{},false,0).isEmpty());
        QVERIFY(next.access.isEmpty());
    }

    void scriptMouseAccess()
    {
        Book book;
        QString id;
        QVERIFY(edit(book,"Desktop","save",id,"Controls","function OnEvent() end",false).isEmpty());
        QVERIFY(edit(book,"Desktop","link",id,{},{},false).isEmpty());
        const QStringList inputs{"g5","g6","layer:tiltRight"};
        QVERIFY(authorize(book,"Desktop","mouse",id,inputs,true,Keys).isEmpty());
        QVERIFY(approved(book,"Desktop","mouse",inputs,true));
        auto grant = book.access.value("Desktop").toObject().value("mouse").toObject();
        const QJsonObject expected{{"g5",6},{"g6",5},{"layer:tiltRight",8}};
        QCOMPARE(grant.value("mouseEvents").toObject(), expected);
        grant.remove("mouseEvents");
        book.access["Desktop"] = QJsonObject{{"mouse",grant}};
        QVERIFY(!approved(book,"Desktop","mouse",inputs,true));
        grant["mouseEvents"] = QJsonObject{{"g5",5},{"g6",6},{"layer:tiltRight",11}};
        book.access["Desktop"] = QJsonObject{{"mouse",grant}};
        QVERIFY(!approved(book,"Desktop","mouse",inputs,true));
        QVERIFY(!authorize(book,"Desktop","mouse",id,{"scrollUp"},true,Keys).isEmpty());
        QVERIFY(!authorize(book,"Desktop","mouse",id,{"g5","g5"},true,Keys).isEmpty());
        QVERIFY(authorize(book,"Desktop","mouse",id,inputs,true,Keys).isEmpty());
        QVERIFY(approved(book,"Desktop","mouse",inputs,true));
    }

    void scriptMacroAccess()
    {
        QTemporaryDir temp;
        const auto dir = temp.path();
        const QString group = "f45e29e3-c705-426f-8493-5c662670cf31", key = "86dcdec3-a89a-46aa-b82b-559296fc1252";
        const QString other = "f3c4db5d-e0f7-49f5-a8fd-d9398e74e6fc";
        const QJsonObject index{{"macroLibraries",QJsonObject{{"Game",group}}},
            {"games",QJsonObject{{"Game","1"},{"Second",""}}},{"variantOf",QJsonObject{{"Second","Game"}}}};
        QVERIFY(saveIndex(dir,index));
        const auto step = [](QString action, int hold) {
            return QJsonArray{QJsonObject{{"action",action},{"hold",hold},{"pause",0}}};
        };
        QJsonObject def{{"name","Cue"},{"mode","sequence"},{"delay",0},{"type","macro"},
            {"press",step("key:A",30)},{"hold",step("wheel:left",0)},{"release",step("mouse:left",30)}};
        auto external = def;
        external["name"] = "Start";
        external["release"] = step("launch:" + other,0);
        Library bank{group,{{key,def},{other,external}}};
        QVERIFY(saveMacroLibrary(dir,group,{},bank.entries));
        QCOMPARE(library(dir,index,"Second"),bank);
        QCOMPARE(choices(bank).size(),2);
        QCOMPARE(choices(bank).first().toMap()["outputs"].toInt(),7);
        QCOMPARE(choices(bank).last().toMap()["outputs"].toInt(),0);
        const auto preview = choices(bank).first().toMap()["inputs"].toString();
        QVERIFY(preview.contains("Scroll left") && preview.contains("Left click"));
        QVERIFY(choices(bank).last().toMap()["inputs"].toString().isEmpty());
        Book book;
        QString id;
        const QStringList inputs{"assign:F3"};
        QVERIFY(edit(book,"Second","save",id,"Test","return 1",false).isEmpty());
        QVERIFY(edit(book,"Second","link",id,{},{},false).isEmpty());
        auto allow = [&](int mask, QString choice) {
            return authorize(book,"Second","unit",id,inputs,false,mask,bank,{choice}).isEmpty();
        };
        QVERIFY(!allow(3,key));
        QVERIFY(!allow(5,key));
        QVERIFY(!allow(6,key));
        QVERIFY(!allow(7,other));
        QVERIFY(!allow(7,"missing"));
        QVERIFY(allow(7,key));
        QVERIFY(publish(dir,*readIndex(dir),{},book));
        const auto disk = *readIndex(dir);
        const auto load = [&] { return program(dir,disk,"Second","unit",inputs,false); };
        QCOMPARE(load().macros.keys(),QStringList{"Cue"});
        QVERIFY(!approved(book,"Second","unit",inputs,false,{other,bank.entries}));
        const auto change = [&](QJsonObject definition) {
            auto next = bank.entries;
            next.insert(key,definition);
            QVERIFY(saveMacroLibrary(dir,group,bank.entries,next));
            bank.entries = next;
        };
        def["color"] = "#01abcd";
        change(def);
        QCOMPARE(load().macros.size(),1);
        def["name"] = "cue";
        change(def);
        QVERIFY(load().id.isEmpty());
        def["name"] = "Cue";
        def["press"] = step("key:B",30);
        change(def);
        QVERIFY(load().id.isEmpty());
        QVERIFY(saveMacroLibrary(dir,group,bank.entries,{}));
        QVERIFY(load().id.isEmpty());
    }

    void scriptFiles()
    {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        const auto root = temp.path();
        const auto file = QUrl::fromLocalFile(root + "/test.lua");
        QVERIFY(exportFile(file, "-- text 🎵\r\n"));
        QCOMPARE(loadFile(file), std::optional<QString>("-- text 🎵\n"));
        QVERIFY(!validSource(QString(maxSource, QChar(0x414))));
        QVERIFY(!validSource(QString(QChar::Null)));
        QVERIFY(!exportFile(QUrl::fromLocalFile(root + "/profiles.json"), "x"));
        const auto link = QUrl::fromLocalFile(root + "/link.lua");
        QVERIFY(QFile::link(file.toLocalFile(),link.toLocalFile()));
        QVERIFY(!loadFile(link));
        QVERIFY(!exportFile(link,"x"));
        Book next;
        QString id;
        QVERIFY(edit(next, "Desktop", "save", id, "One", "return 42", false).isEmpty());
        QVERIFY(!publish(root, {}, Book{}, Book{"../oops", {}, next.entries}));
        QVERIFY(QFile::link(root, root + "/scripts"));
        QVERIFY(!publish(root, {}, Book{}, next));
        QVERIFY(QFile::remove(root + "/scripts"));
        QVERIFY(publish(root, {}, Book{}, next));
        const auto disk = *readIndex(root);
        auto old = next;
        QFile broken(root + "/scripts/" + next.revision + ".json");
        QVERIFY(broken.open(QIODevice::WriteOnly));
        broken.write("{}");
        broken.close();
        QVERIFY(!read(root, disk));
        QVERIFY(edit(next, "Desktop", "save", id, "Two", "return 11", false).isEmpty());
        QVERIFY(!publish(root, disk, old, next));
        QCOMPARE(*readIndex(root), disk);
    }
};

QTEST_GUILESS_MAIN(ScriptTest)
#include "scripts.moc"
