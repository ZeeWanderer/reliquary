#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QStringList>
#include <QTemporaryDir>
#include <QTest>
#include <QVariantMap>
#include <linux/input-event-codes.h>
#include <functional>
#include <optional>
import crosspoint.profiles;
import crosspoint.assignments;

using namespace crosspoint;

namespace
{
const QString defaults = "00000000-0000-4000-8000-00000000000a";
const QString desktop = "00000000-0000-4000-8000-00000000000b";
const QString racing = "00000000-0000-4000-8000-00000000000c";
const QString flight = "00000000-0000-4000-8000-00000000000d";
const QString first = "10000000-0000-4000-8000-00000000000a";
const QString second = "10000000-0000-4000-8000-00000000000b";

QJsonObject settings()
{
    return {{"games", QJsonObject{{"Racing", "101"}, {"Practice", ""}, {"Flight", "202"}}},
            {"variantOf", QJsonObject{{"Practice", "Racing"}}},
            {"macroLibraries", QJsonObject{{"Defaults", defaults}, {"Desktop", desktop},
                                          {"Racing", racing}, {"Flight", flight}}}};
}

QJsonObject reference(const QString &library, const QString &id = first)
{
    return {{"type", "macroLink"}, {"library", library}, {"id", id}};
}

QJsonObject definition(const QString &name, const QString &action = "Ctrl+key:A")
{
    return {{"type", "macro"}, {"name", name}, {"mode", "once"}, {"delay", 0},
            {"press", QJsonArray{QJsonObject{{"action", action}, {"hold", 40}, {"pause", 0}}}},
            {"hold", QJsonArray{}}, {"release", QJsonArray{}}};
}

bool overwrite(const QString &path, const QByteArray &bytes)
{
    QFile out(path);
    return out.open(QIODevice::WriteOnly) && out.write(bytes) == bytes.size() && out.flush();
}
}

class MacroLibraryTest final : public QObject
{
    Q_OBJECT
    QTemporaryDir fixture{QDir::current().filePath("macro-library-XXXXXX")};
    QString root;
    QString path(const QString &library) const { return root + "/macros/" + library + ".json"; }

private slots:
    void init()
    {
        QVERIFY(fixture.isValid());
        root = fixture.filePath(QString::fromLatin1(QTest::currentTestFunction()));
        QVERIFY(QDir().mkdir(root));
    }

    void canonicalReferences()
    {
        QVERIFY(macroId(racing));
        QVERIFY(macroReference(reference(racing)));
        const QStringList bad{"", "00000000-0000-0000-0000-000000000000", racing.toUpper(),
                              "{" + racing + "}", "../" + racing, racing + ".json"};
        for (const auto &id : bad) {
            QVERIFY(!macroId(id));
            QVERIFY(!macroReference(reference(id)));
            QVERIFY(!macroReference(reference(racing, id)));
            QVERIFY(!readMacroLibrary(root, id));
            QVERIFY(!saveMacroLibrary(root, id, {}, {}));
        }
        auto link = reference(racing);
        link["name"] = "Untrusted";
        QVERIFY(!macroReference(link));
        link.remove("name");
        link["type"] = "macro";
        QVERIFY(!macroReference(link));
        QVERIFY(!QFileInfo::exists(root + "/macros"));
    }

    void applicationScope()
    {
        auto index = settings();
        QCOMPARE(macroLibrary(index, "Defaults"), defaults);
        QCOMPARE(macroLibrary(index, "Desktop"), desktop);
        QCOMPARE(macroLibrary(index, "Practice"), racing);
        QVERIFY(macroLibrary(index, "Unknown").isEmpty());
        auto groups = index.value("macroLibraries").toObject();
        groups["Unknown"] = second;
        groups["Flight"] = racing;
        index["macroLibraries"] = groups;
        QVERIFY(macroLibrary(index, "Unknown").isEmpty());
        QVERIFY(macroLibrary(index, "Practice").isEmpty());
        QVERIFY(macroLibrary(index, "Flight").isEmpty());
        index = settings();
        auto games = index.value("games").toObject();
        games.insert("Circuits", games.take("Racing"));
        index["games"] = games;
        renameVariant(index, "Racing", "Circuits");
        QVERIFY(validVariants(index));
        QVERIFY(macroLibrary(index, "Racing").isEmpty());
        QCOMPARE(macroLibrary(index, "Practice"), racing);
        QVERIFY(changeVariant(index, "Practice", "default"));
        QVERIFY(validVariants(index));
        QCOMPARE(gameOwner(index, "Circuits"), "Practice");
        QCOMPARE(macroLibrary(index, "Circuits"), racing);
        QCOMPARE(macroLibrary(index, "Practice"), racing);
        QCOMPARE(macroLibrary(index, "Flight"), flight);
        QVERIFY(!index.value("macroLibraries").toObject().contains("Circuits"));
    }

    void copyWithinGame()
    {
        QStringList reads;
        const auto read = [&](const QString &id) {
            reads.append(id);
            return QJsonObject{{first, definition("Pit stop")}};
        };
        const auto index = settings();
        QJsonObject edits{{"mouse/g6", definition("Detached")}};
        const auto detached = planMacroCopy(index, "Practice", "Flight", edits, read);
        QVERIFY(detached && detached->library.isEmpty() && reads.isEmpty());

        edits.insert("kbd/assign:F1", reference(racing));
        const auto original = edits;
        const auto shared = planMacroCopy(index, "Practice", "Racing", edits, read);
        QVERIFY(shared && shared->library.isEmpty() && !shared->fresh);
        QCOMPARE(edits, original);
        QCOMPARE(reads, QStringList{racing});
    }

    void copyToNewGame()
    {
        const auto index = settings();
        const QJsonObject entries{{first, definition("Pit stop")}, {second, definition("Unused")}};
        QJsonObject edits{{"mouse/g6", reference(racing)}, {"kbd/layer:F1", reference(racing)},
                          {"kbd/assign:F2", definition("Detached")}};
        QStringList reads;
        const auto plan = planMacroCopy(index, "Practice", "Karting", edits, [&](const QString &id) {
            reads.append(id);
            return entries;
        });
        QVERIFY(plan && plan->fresh && macroId(plan->library) && plan->library != racing);
        QVERIFY(plan->before.isEmpty());
        QCOMPARE(plan->after.size(), 1);
        const auto id = plan->after.keys().first();
        QVERIFY(macroId(id) && id != first);
        QCOMPARE(plan->after.value(id), entries.value(first));
        QCOMPARE(edits.value("mouse/g6").toObject(), reference(plan->library, id));
        QCOMPARE(edits.value("kbd/layer:F1"), edits.value("mouse/g6"));
        QCOMPARE(edits.value("kbd/assign:F2").toObject(), definition("Detached"));
        QCOMPARE(reads, QStringList{racing});
        QCOMPARE(index, settings());
    }

    void copyNameCollisions()
    {
        const auto index = settings();
        const auto name = QString(61, 'X') + QStringLiteral("\U0001F3AE!");
        const QJsonObject entries{{first, definition("Pit stop")}, {second, definition(name)}};
        const QJsonObject existing{{first, definition("PIT STOP")}, {second, definition(name)},
                                   {defaults, definition("Pit stop 2")}};
        QJsonObject edits{{"mouse/g6", reference(racing)}, {"mouse/g7", reference(racing, second)}};
        QStringList reads;
        const auto plan = planMacroCopy(index, "Racing", "Flight", edits, [&](const QString &id) {
            reads.append(id);
            return id == racing ? entries : existing;
        });
        QVERIFY(plan && !plan->fresh && plan->library == flight);
        QCOMPARE(reads, (QStringList{racing, flight}));
        QCOMPARE(plan->before, existing);
        QCOMPARE(plan->after.size(), 5);
        QVERIFY(validMacroLibrary(plan->after));
        for (const auto &id : existing.keys())
            QCOMPARE(plan->after.value(id), existing.value(id));
        const auto copied = [&](const QString &field) {
            const auto link = edits.value(field).toObject();
            return plan->after.value(link["id"].toString()).toObject();
        };
        QCOMPARE(edits.value("mouse/g6").toObject().value("library").toString(), flight);
        QCOMPARE(copied("mouse/g6"), definition("Pit stop 3"));
        QCOMPARE(copied("mouse/g7"), definition(name.left(61) + " 2"));
    }

    void rejectBrokenCopies()
    {
        const auto index = settings();
        const QJsonObject entries{{first, definition("Pit stop")}};
        QJsonObject edits{{"mouse/g6", reference(racing)}, {"mouse/g7", reference(racing, second)}};
        const auto original = edits;
        const auto read = [&](const QString &) { return entries; };
        QVERIFY(!planMacroCopy(index, "Practice", "Flight", edits, read));
        QVERIFY(!planMacroCopy(index, "Practice", "Racing", edits, read));
        QCOMPARE(edits, original);
        edits.remove("mouse/g7");
        const auto linked = edits;
        QVERIFY(!planMacroCopy(index, "Flight", "Racing", edits, read));
        QVERIFY(!planMacroCopy(index, "Racing", "Practice", edits, read));
        for (const auto &broken : {racing, flight}) {
            QVERIFY(!planMacroCopy(index, "Racing", "Flight", edits, [&](const QString &id) {
                return id == broken ? std::nullopt : std::optional{entries};
            }));
            QVERIFY(!planMacroCopy(index, "Racing", "Flight", edits, [&](const QString &id) {
                return id == broken ? QJsonObject{{first, reference(flight)}} : entries;
            }));
        }
        auto invalid = index;
        auto groups = invalid.value("macroLibraries").toObject();
        groups["Flight"] = "broken";
        invalid["macroLibraries"] = groups;
        QVERIFY(!planMacroCopy(invalid, "Racing", "Flight", edits, read));
        QCOMPARE(edits, linked);
    }

    void validatedDefinitions()
    {
        auto colored = definition("Pit stop");
        colored["color"] = "#ab01cd";
        const QJsonObject entries{{first, colored}, {second, definition("Refuel")}};
        QVERIFY(validMacroLibrary(entries));
        QVERIFY(saveMacroLibrary(root, racing, {}, entries));
        QVERIFY(readMacroLibrary(root, racing) == entries);
        QVERIFY(!validMacroLibrary({{first, colored}, {second, definition("PIT STOP")}}));
        QVERIFY(!validMacroLibrary({{"../id", colored}}));
        QVERIFY(!validMacroLibrary({{first, reference(racing)}}));
        QVERIFY(!validMacroLibrary({{first, definition("Broken", "key:UNKNOWN")}}));
        colored["color"] = "#xyz";
        QVERIFY(!saveMacroLibrary(root, racing, entries, {{first, colored}}));
        QVERIFY(readMacroLibrary(root, racing) == entries);
    }

    void atomicStorage()
    {
        const QJsonObject initial{{first, definition("Start")}};
        const QJsonObject changed{{first, definition("Restart", "key:R")}};
        QVERIFY(readMacroLibrary(root, racing) == QJsonObject{});
        QVERIFY(!QFileInfo::exists(root + "/macros"));
        QVERIFY(saveMacroLibrary(root, racing, {}, initial));
        const auto file = path(racing);
        const auto publicBits = QFile::ReadGroup | QFile::WriteGroup | QFile::ReadOther | QFile::WriteOther;
        QVERIFY(!(QFile::permissions(file) & publicBits));
        QLockFile lock(file + ".lock");
        QVERIFY(lock.tryLock());
        QVERIFY(!saveMacroLibrary(root, racing, initial, changed));
        discardMacroLibrary(root, racing);
        QVERIFY(readMacroLibrary(root, racing) == initial);
        lock.unlock();
        QVERIFY(saveMacroLibrary(root, racing, initial, changed));
        QVERIFY(!saveMacroLibrary(root, racing, initial, {}));
        QVERIFY(readMacroLibrary(root, racing) == changed);
        for (const QByteArray &bytes : QList<QByteArray>{
                 "{", "[]", R"({"version":2,"entries":{}})", R"({"version":1,"entries":[]})",
                 R"({"version":1,"entries":{"bad":{}}})", R"({"version":1,"entries":{},"extra":0})"}) {
            QVERIFY(overwrite(file, bytes));
            QVERIFY(!readMacroLibrary(root, racing));
            QVERIFY(!saveMacroLibrary(root, racing, {}, changed));
            QFile check(file);
            QVERIFY(check.open(QIODevice::ReadOnly));
            QCOMPARE(check.readAll(), bytes);
        }
        QVERIFY(QFile::remove(file));
        QVERIFY(saveMacroLibrary(root, racing, {}, changed));
        QVERIFY(saveMacroLibrary(root, flight, {}, initial));
        discardMacroLibrary(root, "../macros/" + racing);
        QVERIFY(QFileInfo::exists(file));
        discardMacroLibrary(root, racing);
        QVERIFY(!QFileInfo::exists(file));
        QVERIFY(readMacroLibrary(root, flight) == initial);
    }

    void unsafePaths()
    {
        const QJsonObject entries{{first, definition("Retain")}};
        const auto redirected = root + "/settings";
        const auto actual = root + "/target";
        QVERIFY(QDir().mkdir(actual));
        QVERIFY(QFile::link(actual, redirected));
        QVERIFY(saveMacroLibrary(redirected, racing, {}, entries));
        QVERIFY(readMacroLibrary(actual, racing) == entries);
        QVERIFY(QFile::link(actual + "/macros", root + "/macros"));
        QVERIFY(!readMacroLibrary(root, racing));
        QVERIFY(!saveMacroLibrary(root, racing, entries, {}));
        discardMacroLibrary(root, racing);
        QVERIFY(QFile::remove(root + "/macros"));
        QVERIFY(QDir().mkdir(root + "/macros"));
        const auto target = actual + "/macros/" + racing + ".json";
        QVERIFY(QFile::link(target, path(racing)));
        QVERIFY(!readMacroLibrary(root, racing));
        QVERIFY(!saveMacroLibrary(root, racing, entries, {}));
        discardMacroLibrary(root, racing);
        QVERIFY(QFileInfo(path(racing)).isSymLink());
        QVERIFY(QFile::link(target, path(flight) + ".lock"));
        QVERIFY(!saveMacroLibrary(root, flight, {}, entries));
        QVERIFY(readMacroLibrary(actual, racing) == entries);
    }

    void lazyResolution()
    {
        const auto index = settings();
        const QJsonObject base{{"kbd/assign:F1", reference(defaults)}, {"kbd/g6", reference(racing)},
                               {"other/assign:F1", reference(flight)}};
        const QJsonObject local{{"kbd/assign:F1", "off"}, {"kbd/assign:F2", definition("Inline")}};
        QVERIFY(!activeAssignments(root, index, "Desktop", "kbd", base, {}, false));
        QVERIFY(!QFileInfo::exists(root + "/macros"));
        QVERIFY(saveMacroLibrary(root, defaults, {}, {{second, definition("Wrong ID")}}));
        QVERIFY(!activeAssignments(root, index, "Desktop", "kbd", base, {}, false));
        QVERIFY(overwrite(path(defaults), "unreadable"));
        QVERIFY(!activeAssignments(root, index, "Desktop", "kbd", base, {}, false));
        const auto visible = activeAssignments(root, index, "Desktop", "kbd", base, local, false);
        QVERIFY(visible && visible->size() == 2);
        const QJsonObject dormant{{"kbd/layer:F1", reference(defaults)}};
        QVERIFY(activeAssignments(root, index, "Desktop", "kbd", dormant, {}, false));
        QVERIFY(activeAssignments(root, index, "Desktop", "kbd", dormant, {{"kbd/assign:F1", "layer"}}, false));
        QVERIFY(!activeAssignments(root, index, "Desktop", "kbd", dormant, {{"kbd/sharedKeyShift", true}}, false));
        QCOMPARE(visible->value("assign:F1").toString(), "off");
        QVERIFY(actions::compile(*visible, false));
        auto malformed = reference(desktop);
        malformed["unexpected"] = true;
        QVERIFY(!activeAssignments(root, index, "Desktop", "kbd", {}, {{"kbd/assign:F2", malformed}}, false));
    }

    void mouseLayerResolution()
    {
        const auto index = settings();
        const QJsonObject base{{"mouse/layer:g8", reference(defaults)}};
        QJsonObject local{{"mouse/g9", "layer"}, {"mouse/g8", "native"}};
        QVERIFY(activeAssignments(root, index, "Desktop", "mouse", base, {}, true));
        QVERIFY(activeAssignments(root, index, "Desktop", "mouse", base, local, true));
        QVERIFY(!activeAssignments(root, index, "Desktop", "mouse", base, {{"mouse/sharedButtonShift", true}}, true));
        QVERIFY(!activeAssignments(root, index, "Desktop", "mouse", base, {{"mouse/sharedButtonShift", 1}}, true));
        auto inherited = base;
        inherited["mouse/sharedButtonShift"] = true;
        QVERIFY(activeAssignments(root, index, "Desktop", "mouse", inherited, {{"mouse/sharedButtonShift", false}}, true));
        local["mouse/g8"] = "layer";
        QVERIFY(activeAssignments(root, index, "Desktop", "mouse", base, local, true));
        local["mouse/g8"] = "off";
        QVERIFY(!activeAssignments(root, index, "Desktop", "mouse", base, local, true));
        QVERIFY(saveMacroLibrary(root, defaults, {}, {{first, definition("Shifted")}}));
        auto resolved = activeAssignments(root, index, "Desktop", "mouse", base, local, true);
        QVERIFY(resolved);
        const auto map = actions::compile(*resolved, true);
        QVERIFY(map && map->custom && map->shifted.value(0x200).macro);
    }

    void macroTextStorage()
    {
        const QString value = QStringLiteral("  <b>literal</b>\tЯ界 🎵\n👩‍💻  ");
        auto block = definition("Message");
        block["press"] = QJsonArray{QJsonObject{{"action", "text"}, {"text", value}, {"hold", 0}, {"pause", 40}}};
        QVERIFY(saveMacroLibrary(root, racing, {}, {{first, block}}));
        const QJsonObject edits{{"kbd/assign:F1", "key:A"}, {"kbd/layer:F2", reference(racing)},
                                {"mouse/g6", reference(racing)}};
        auto keys = activeAssignments(root, settings(), "Practice", "kbd", {}, edits, false);
        auto buttons = activeAssignments(root, settings(), "Practice", "mouse", {}, edits, true);
        QVERIFY(keys && buttons);
        QVERIFY(!keys->contains("layer:F2"));
        const auto unreachable = actions::compile(*keys, false);
        QVERIFY(unreachable && unreachable->custom && !unreachable->hasText());
        keys = activeAssignments(root, settings(), "Practice", "kbd", {{"kbd/sharedKeyShift", true}}, edits, false);
        QVERIFY(keys && keys->contains("layer:F2"));
        const auto shared = actions::compile(*keys, false);
        QVERIFY(shared && shared->hasText());
        keys->insert("assign:F2", "layer");
        const auto blocked = actions::compile(*keys, false);
        QVERIFY(blocked && !blocked->hasText());
        auto custom = edits;
        custom["kbd/assign:F1"] = "layer";
        keys = activeAssignments(root, settings(), "Practice", "kbd", {}, custom, false);
        QVERIFY(keys && keys->contains("layer:F2"));
        const auto board = actions::compile(*keys, false);
        const auto mouse = actions::compile(*buttons, true);
        QVERIFY(board && board->hasText() && mouse && mouse->hasText());
        const auto message = board->shifted.value(2).macro;
        QVERIFY(message && message == mouse->normal.value(0x010).macro);
        QCOMPARE(message->press.first().text, value);

        const QJsonObject saved{{"kbd/assign:F2", block}, {"mouse/g6", block}};
        QCOMPARE(parseBackup(backupDocument(racing, "Practice", {}, saved))["edits"].toObject(), saved);
        block.remove("name");
        const QJsonObject templates{{"Message", block}};
        QVERIFY(savePresets(root, Preset::Macro, {}, templates));
        QVERIFY(readPresets(root, Preset::Macro) == templates);
    }

    void rejectUnknownMacroActions()
    {
        auto show = definition("Unknown");
        show["press"] = QJsonArray{QJsonObject{{"action", "unknown:action"},
                                             {"hold", 0}, {"pause", 50}}};
        QVERIFY(!saveMacroLibrary(root, racing, {}, {{first, show}}));
        QVERIFY(backupDocument(racing, "Practice", {}, {{"mouse/g6", show}}).isEmpty());
        auto damaged = parseBackup(backupDocument(racing, "Practice", {}, {{"mouse/g6", "off"}}));
        QVERIFY(!damaged.isEmpty());
        damaged["edits"] = QJsonObject{{"mouse/g6", show}};
        QVERIFY(parseBackup(QJsonDocument(damaged).toJson()).isEmpty());
        show.remove("name");
        QVERIFY(!savePresets(root, Preset::Macro, {}, {{"Unknown", show}}));
    }

    void compiledLinks()
    {
        const auto index = settings();
        const auto action = definition("Select");
        const QJsonObject entries{{first, action}};
        QVERIFY(saveMacroLibrary(root, racing, {}, entries));
        const QJsonObject edits{{"kbd/assign:F1", "layer"}, {"kbd/assign:F2", reference(racing)},
                                {"kbd/layer:F3", reference(racing)}, {"mouse/g6", reference(racing)},
                                {"mouse/g8", reference(racing)}, {"mouse/g7", "down"}};
        const auto keys = activeAssignments(root, index, "Practice", "kbd", {}, edits, false);
        const auto buttons = activeAssignments(root, index, "Racing", "mouse", {}, edits, true);
        QVERIFY(keys && buttons && keys->size() == 3 && buttons->size() == 3);
        const auto board = actions::compile(*keys, false);
        const auto mouse = actions::compile(*buttons, true);
        QVERIFY(board && board->custom && board->normal.value(1).layer);
        QVERIFY(mouse && mouse->custom && !mouse->normal.contains(0x400));
        const auto macro = actions::macro(action);
        QVERIFY(macro && !macro->press.isEmpty());
        QCOMPARE(macro->press.first().codes, QList<int>({KEY_LEFTCTRL, KEY_A}));
        QVERIFY(board->normal.value(2).macro == macro);
        QVERIFY(board->shifted.value(4).macro == macro);
        QVERIFY(mouse->normal.value(0x010).macro == macro);
        QVERIFY(mouse->normal.value(0x200).macro == macro);
        QVERIFY(!activeAssignments(root, index, "Flight", "kbd", {}, edits, false));
        QVERIFY(!activeAssignments(root, index, "Flight", "mouse", {}, edits, true));
        QVERIFY(!activeAssignments(root, index, "Racing", "mouse", edits, {}, true));
        const auto replacement = definition("Select", "key:B");
        QVERIFY(saveMacroLibrary(root, racing, entries, {{first, replacement}}));
        const auto current = activeAssignments(root, index, "Practice", "kbd", {}, edits, false);
        QVERIFY(current);
        QCOMPARE(current->value("assign:F2").toMap(), replacement.toVariantMap());
        QCOMPARE(current->value("layer:F3").toMap(), replacement.toVariantMap());
    }

    void lockedSources()
    {
        auto index = settings();
        index["locks"] = QJsonObject{{"kbd/assignments", "Practice"}, {"mouse/buttons", "Desktop"}};
        const auto fallback = definition("Default");
        const auto owner = definition("Pit", "key:P");
        const auto button = definition("Desktop", "key:D");
        QVERIFY(saveMacroLibrary(root, defaults, {}, {{first, fallback}}));
        QVERIFY(saveMacroLibrary(root, racing, {}, {{first, owner}}));
        QVERIFY(saveMacroLibrary(root, desktop, {}, {{first, button}}));
        const QJsonObject base{{"kbd/assign:F2", reference(defaults)}};
        const QJsonObject hidden{{"kbd/assign:F1", reference(flight)}, {"kbd/assign:F2", "off"},
                                 {"mouse/g8", reference(flight)}, {"kbd/brightness", 80}};
        const QJsonObject source{{"kbd/assign:F1", reference(racing)}, {"kbd/brightness", 10}};
        QVERIFY(writeOverrides(root, "Flight", hidden));
        QVERIFY(writeOverrides(root, "Practice", source));
        QVERIFY(writeOverrides(root, "Desktop", {{"mouse/g8", reference(desktop)}}));
        const auto projected = resolvePanels(index, "Flight", hidden, "kbd", [&](const QString &name) {
            return name == "Practice" ? std::optional{source} : std::nullopt;
        });
        QVERIFY(writeOverrides(root, "Defaults", base));
        const auto local = readProfileLayers(root, "Flight", index, "kbd");
        QVERIFY(local && projected && local->active == *projected);
        QCOMPARE(local->base, base);
        QCOMPARE(local->active.value("kbd/brightness").toInt(), 80);
        QVERIFY(!local->active.contains("kbd/assign:F2"));
        const auto keys = activeAssignments(root, index, "Flight", "kbd", local->base, local->active, false);
        QVERIFY(keys);
        QCOMPARE(keys->value("assign:F1").toMap(), owner.toVariantMap());
        QCOMPARE(keys->value("assign:F2").toMap(), fallback.toVariantMap());
        const auto mouse = readProfileLayers(root, "Flight", index, "mouse");
        QVERIFY(mouse);
        const auto buttons = activeAssignments(root, index, "Flight", "mouse", mouse->base, mouse->active, true);
        QVERIFY(buttons);
        QCOMPARE(buttons->value("g8").toMap(), button.toVariantMap());
        index.remove("locks");
        const auto unlocked = readProfileLayers(root, "Flight", index, "kbd");
        QVERIFY(unlocked && unlocked->active == hidden);
        QVERIFY(!activeAssignments(root, index, "Flight", "kbd", base, hidden, false));
    }
};

QTEST_GUILESS_MAIN(MacroLibraryTest)
#include "macrolibrary.moc"
