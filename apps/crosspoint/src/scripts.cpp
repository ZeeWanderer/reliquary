module;
#include <QCryptographicHash>
#include <QJsonArray>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QScopeGuard>
#include <QSet>
#include <QUrl>
#include <QUuid>
#include <algorithm>
#include <linux/input-event-codes.h>
#include <fcntl.h>
#include <optional>
#include <sys/stat.h>
#include <unistd.h>

module crosspoint.scripts;
import crosspoint.profiles;
import crosspoint.assignments;
import crosspoint.mousebuttons;

namespace crosspoint::scripts
{
namespace
{
constexpr qsizetype maxBook = 4 * 1024 * 1024;

QString path(const QString &root, const QString &revision)
{
    const QFileInfo folder(root + "/scripts");
    if (root.isEmpty() || !macroId(revision) || folder.isSymLink() || (folder.exists() && !folder.isDir()))
        return {};
    return folder.filePath() + "/" + revision + ".json";
}

QString fingerprint(const QJsonObject &entry)
{
    return QString::fromLatin1(QCryptographicHash::hash(
        QJsonDocument(entry).toJson(QJsonDocument::Compact), QCryptographicHash::Sha256).toHex());
}

bool validName(const QString &name)
{
    return !name.isEmpty() && name.size() <= 80 && name.trimmed() == name && name.isValidUtf16() &&
           !name.contains(QChar::Null) && !name.contains('\n') && !name.contains('\r');
}

bool valid(const Book &book)
{
    QSet<QString> names;
    for (auto it = book.entries.begin(); it != book.entries.end(); ++it) {
        const auto item = it.value().toObject();
        const auto name = item.value("name").toString();
        const auto source = item.value("source");
        if (!macroId(it.key()) || item.size() != 2 || !validName(name) || names.contains(name.toCaseFolded()) ||
            !source.isString() || !validSource(source.toString()))
            return false;
        names.insert(name.toCaseFolded());
    }
    for (auto it = book.links.begin(); it != book.links.end(); ++it)
        if (it.key().isEmpty() || it.key() == "Defaults" || !book.entries.contains(it.value().toString()))
            return false;
    return book.entries.isEmpty() ? book.revision.isEmpty() : macroId(book.revision);
}

std::optional<QByteArray> readRegular(const QString &name, qsizetype limit)
{
    QFile file;
    const int fd = ::open(QFile::encodeName(name), O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK);
    if (fd < 0) return {};
    auto close = qScopeGuard([fd] { ::close(fd); });
    struct stat info{};
    if (::fstat(fd, &info) || !S_ISREG(info.st_mode) || info.st_size > limit ||
        !file.open(fd, QIODevice::ReadOnly))
        return {};
    auto bytes = file.read(limit + 1);
    if (file.error() != QFile::NoError || bytes.size() != info.st_size) return {};
    return bytes;
}
}

QString accessRevision(const QString &profile, const QString &unit, const QJsonObject &grant)
{
    if (grant.isEmpty() || profile.isEmpty() || unit.isEmpty()) return {};
    return fingerprint({{"profile", profile}, {"unit", unit}, {"grant", grant}});
}

bool validSource(const QString &text)
{
    return text.size() <= maxSource && !text.contains(QChar::Null) && text.isValidUtf16() &&
           text.toUtf8().size() <= maxSource;
}

std::optional<Book> read(const QString &root, const QJsonObject &index)
{
    if ((index.contains("scriptLinks") && !index.value("scriptLinks").isObject()) ||
        (index.contains("scriptRevision") && !macroId(index.value("scriptRevision").toString())))
        return {};
    Book book{index.value("scriptRevision").toString(), index.value("scriptLinks").toObject(), {},
              index.value("scriptAccess").toObject()};
    if (!book.revision.isEmpty()) {
        const auto bytes = readRegular(path(root, book.revision), maxBook);
        if (!bytes) return {};
        const auto doc = QJsonDocument::fromJson(*bytes);
        if (!doc.isObject()) return {};
        book.entries = doc.object();
    }
    const auto games = index.value("games").toObject();
    for (const auto &profile : book.links.keys())
        if (profile != "Desktop" && !games.contains(profile))
            return {};
    if (!valid(book)) return {};
    return book;
}

// An input grant does not cover desktop launches, audio or text.
// Inspect every lane, including branches reached only when releasing.
int requiredOutputs(const actions::Macro &macro)
{
    int mask = 0;
    for (const auto *lane : {&macro.press, &macro.hold, &macro.release}) {
        for (const auto &step : *lane) {
            if (!step.text.isEmpty() || !step.shortcut.isEmpty())
                return 0;
            if (step.wheel != actions::Wheel::None) mask |= Wheel;
            for (const auto code : step.codes)
                mask |= code >= BTN_MOUSE && code < BTN_JOYSTICK ? Buttons : Keys;
        }
    }
    return mask;
}

Library library(const QString &root, const QJsonObject &index, const QString &profile)
{
    const auto id = macroLibrary(index, profile);
    if (id.isEmpty()) return {};
    if (const auto entries = readMacroLibrary(root, id)) return {id, *entries};
    return {};
}

static QString describeInputs(const QJsonObject &data)
{
    QStringList lanes;
    for (const auto lane : {"press", "hold", "release"}) {
        QStringList steps;
        const auto rows = data.value(lane).toArray();
        for (const auto &value : rows) {
            const auto row = value.toObject();
            const auto action = row.value("action").toString();
            auto label = actions::label(action);
            if (action == "wait") label = QString::number(row.value("hold").toInt()) + " ms";
            if (row.contains("edge")) label += " " + row.value("edge").toString();
            if (row.contains("ticks")) label += " × " + QString::number(row.value("ticks").toInt());
            steps.append(label);
        }
        if (steps.isEmpty()) continue;
        const auto prefix = data.value("mode") == "sequence" ? QString::fromLatin1(lane) + "  ·  " : QString{};
        lanes.append(prefix + steps.join(" → "));
    }
    return lanes.join('\n');
}

QVariantList choices(const Library &bank)
{
    QVariantList rows;
    for (auto it = bank.entries.begin(); it != bank.entries.end(); ++it) {
        const auto data = it.value().toObject();
        const auto macro = actions::macro(data);
        if (!macro) continue;
        const auto name = data.value("name").toString();
        const auto outputs = name.contains(QChar::Null) ? 0 : requiredOutputs(*macro);
        QStringList parts;
        if (outputs & Keys) parts << "keyboard";
        if (outputs & Buttons) parts << "buttons";
        if (outputs & Wheel) parts << "wheel";
        rows.append(QVariantMap{{"id",it.key()}, {"name",name}, {"outputs",outputs},
            {"inputs",outputs ? describeInputs(data) : QString{}},
            {"detail",outputs ? data.value("mode").toString() + " · " + parts.join(", ")
                              : QString("Only keys, buttons, scroll and waits are supported")}});
    }
    std::sort(rows.begin(), rows.end(), [](const QVariant &a, const QVariant &b) {
        return a.toMap()["name"].toString().compare(b.toMap()["name"].toString(), Qt::CaseInsensitive) < 0;
    });
    return rows;
}

static QString macroDigest(QJsonObject entry)
{
    entry.remove("color"); // The badge has no effect on playback.
    return fingerprint(entry);
}

static bool resolve(const QJsonObject &grant, const Library &bank, QMap<QString,actions::Macro> *dest)
{
    if (!grant.contains("macros")) return !grant.contains("library");
    const auto selected = grant.value("macros").toObject();
    if (selected.isEmpty() || !macroId(bank.id) || grant.value("library") != bank.id) return false;
    const int outputs = grant.value("outputs").toInt();
    for (auto it = selected.begin(); it != selected.end(); ++it) {
        const auto data = bank.entries.value(it.key()).toObject();
        if (!macroId(it.key()) || data.isEmpty() || macroDigest(data) != it.value().toString()) return false;
        const auto macro = actions::macro(data);
        const auto name = data.value("name").toString();
        if (!macro || name.contains(QChar::Null)) return false;
        const int required = requiredOutputs(*macro);
        if (!required || (required & outputs) != required) return false;
        if (dest) dest->insert(name, *macro);
    }
    return true;
}

// Pin the actual callback numbers as well as the profile fields. A script
// reviewed with printed G numbers may do something else for the same press.
static QJsonObject mouseEvents(const QStringList &controls)
{
    QJsonObject events;
    for (const auto &field : controls) {
        const auto *button = mousebuttons::binding(field);
        if (!button || !button->bit() || events.contains(field)) return {};
        events[field] = actions::scriptNumber(button->bit());
    }
    return events;
}

QString authorize(Book &book, const QString &profile, const QString &unit, const QString &id,
                  const QStringList &controls, bool mouse, int outputs,
                  const Library &bank, const QStringList &selection)
{
    if (unit.isEmpty() || profile.isEmpty() || profile == "Defaults")
        return "Choose a profile and device.";
    auto grants = book.access.value(profile).toObject();
    if (!outputs) {
        grants.remove(unit);
    } else {
        if (outputs < 1 || outputs > allOutputs || controls.isEmpty() || !book.entries.contains(id) ||
            book.links.value(profile) != id)
            return "Review the linked script, controls and outputs first.";
        QJsonObject grant{{"id", id}, {"source", fingerprint(book.entries.value(id).toObject())},
                          {"controls", QJsonArray::fromStringList(controls)}, {"mouse", mouse},
                          {"outputs", outputs}};
        if (mouse) {
            const auto events = mouseEvents(controls);
            if (events.isEmpty()) return "Review the mouse controls before allowing outputs.";
            grant["mouseEvents"] = events;
        }
        if (!selection.isEmpty()) {
            QJsonObject chosen;
            for (const auto &key : selection)
                chosen[key] = macroDigest(bank.entries.value(key).toObject());
            grant["library"] = bank.id;
            grant["macros"] = chosen;
            if (!resolve(grant, bank, nullptr))
                return "Review the selected macros and allow their required outputs.";
        }
        grants[unit] = grant;
    }
    if (grants.isEmpty()) book.access.remove(profile);
    else book.access[profile] = grants;
    return {};
}

static bool matches(const Book &book, const QString &profile, const QString &unit,
                    const QStringList &controls, bool mouse)
{
    const auto grant = book.access.value(profile).toObject().value(unit).toObject();
    const auto id = grant.value("id").toString();
    const int outputs = grant.value("outputs").toInt();
    if (mouse) {
        const auto events = mouseEvents(controls);
        if (events.isEmpty() || grant.value("mouseEvents") != events) return false;
    }
    return !controls.isEmpty() && !unit.isEmpty() && profile != "Defaults" &&
           outputs >= 1 && outputs <= allOutputs && book.links.value(profile) == id && book.entries.contains(id) &&
           grant.value("mouse") == mouse && grant.value("controls") == QJsonArray::fromStringList(controls) &&
           fingerprint(book.entries.value(id).toObject()) == grant.value("source").toString();
}

bool approved(const Book &book, const QString &profile, const QString &unit,
              const QStringList &controls, bool mouse, const Library &bank)
{
    return matches(book,profile,unit,controls,mouse) &&
           resolve(book.access.value(profile).toObject().value(unit).toObject(),bank,nullptr);
}

// Called on the existing device worker, only when a mapped control needs it.
// The active assignment map and the script must come from the same snapshot.
Program program(const QString &root, const QJsonObject &index, const QString &profile,
                const QString &unit, const QStringList &controls, bool mouse)
{
    if (controls.isEmpty() || unit.isEmpty() || profile == "Defaults") return {};
    const auto grant = index.value("scriptAccess").toObject().value(profile).toObject().value(unit).toObject();
    const auto id = grant.value("id").toString();
    const int outputs = grant.value("outputs").toInt();
    if (!macroId(id)) return {};
    const auto book = read(root, index);
    if (!book || !matches(*book, profile, unit, controls, mouse)) return {};
    const auto entry = book->entries.value(id).toObject();
    Program result{id, entry.value("name").toString(), entry.value("source").toString(), controls, mouse, outputs};
    const auto bank = grant.contains("macros") ? library(root,index,profile) : Library{};
    if (!resolve(grant,bank,&result.macros)) return {};
    result.accessRevision = accessRevision(profile, unit, grant);
    return result;
}

QString edit(Book &draft, const QString &profile, const QString &operation, QString &id,
             const QString &name, const QString &source, bool reviewed)
{
    if (profile.isEmpty() || profile == "Defaults" || (!id.isEmpty() && !draft.entries.contains(id)))
        return "The profile or script changed. Reopen Scripts.";
    const auto linked = draft.links.value(profile).toString();
    if (operation == "link") {
        if (!linked.isEmpty() && linked != id && !reviewed)
            return "Review the current link before replacing it.";
        if (linked != id) draft.access.remove(profile);
        if (id.isEmpty()) draft.links.remove(profile);
        else draft.links[profile] = id;
        return {};
    }
    auto next = draft;
    if (!id.isEmpty())
        for (const auto &owner : next.links.keys())
            if (next.links.value(owner) == id) next.access.remove(owner);
    if (operation == "delete") {
        if (id.isEmpty() || !reviewed) return "Review the script and its links before deleting.";
        for (const auto &key : next.links.keys())
            if (next.links.value(key) == id) next.links.remove(key);
        next.entries.remove(id);
    } else if (operation == "save") {
        if (!validName(name)) return "Use a name of up to 80 characters.";
        if (!validSource(source)) return "Use UTF-8 text up to 128 KiB without null characters.";
        for (auto it = draft.entries.begin(); it != draft.entries.end(); ++it)
            if (it.key() != id && it.value().toObject().value("name").toString().toCaseFolded() == name.toCaseFolded())
                return "That name is in use. Choose a different name.";
        if (!id.isEmpty() && !reviewed)
            for (auto it = draft.links.begin(); it != draft.links.end(); ++it)
                if (it.key() != profile && it.value() == id)
                    return "Review all linked profiles before saving.";
        if (id.isEmpty()) id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        next.entries[id] = QJsonObject{{"name", name}, {"source", source}};
    } else return "Unknown script action.";
    if (QJsonDocument(next.entries).toJson(QJsonDocument::Compact).size() > maxBook)
        return "The script library exceeds 4 MiB. Export and remove unused scripts.";
    next.revision = next.entries.isEmpty() ? QString{} : QUuid::createUuid().toString(QUuid::WithoutBraces);
    draft = next;
    return {};
}

void apply(QJsonObject &index, const Book &next)
{
    if (next.revision.isEmpty()) index.remove("scriptRevision");
    else index["scriptRevision"] = next.revision;
    if (next.access.isEmpty()) index.remove("scriptAccess");
    else index["scriptAccess"] = next.access;
    if (next.links.isEmpty()) index.remove("scriptLinks");
    else index["scriptLinks"] = next.links;
}

// The editor owns the writer lease. A complete new source file precedes
// the one atomic index replacement that also publishes its profile links.
bool publish(const QString &root, const QJsonObject &disk, const Book &before, const Book &next)
{
    if (read(root, disk) != before || !valid(next) ||
        (next.revision == before.revision && next.entries != before.entries))
        return false;
    auto index = disk;
    apply(index, next);
    QString staged;
    auto rollback = qScopeGuard([&] { if (!staged.isEmpty()) QFile::remove(staged); });
    if (next.revision != before.revision && !next.revision.isEmpty()) {
        const auto file = path(root, next.revision);
        if (file.isEmpty() || !QDir().mkpath(root + "/scripts")) return false;
        QFile out(file);
        if (!out.open(QIODevice::NewOnly | QIODevice::WriteOnly, QFileDevice::ReadOwner | QFileDevice::WriteOwner))
            return false;
        staged = file;
        const auto bytes = QJsonDocument(next.entries).toJson(QJsonDocument::Compact);
        if (bytes.size() > maxBook || out.write(bytes) != bytes.size() || !out.flush() || ::fsync(out.handle()) != 0)
            return false;
    }
    if (read(root, index) != next || readIndex(root) != disk || !saveIndex(root, index))
        return false;
    rollback.dismiss();
    if (!before.revision.isEmpty() && next.revision != before.revision && read(root, disk) == before)
        QFile::remove(path(root, before.revision));
    return true;
}

std::optional<QString> loadFile(const QUrl &file)
{
    if (!file.isLocalFile()) return {};
    const auto data = readRegular(file.toLocalFile(), maxSource);
    if (!data || !data->isValidUtf8() || data->contains('\0')) return {};
    return QString::fromUtf8(*data).replace("\r\n", "\n").replace('\r','\n');
}

bool exportFile(const QUrl &file, const QString &text)
{
    if (!file.isLocalFile() || !validSource(text) || !file.toLocalFile().endsWith(".lua", Qt::CaseInsensitive))
        return false;
    const QFileInfo info(file.toLocalFile());
    if (info.isSymLink() || (info.exists() && !info.isFile())) return false;
    QSaveFile out(info.filePath());
    const auto bytes = text.toUtf8();
    return out.open(QIODevice::WriteOnly) && out.write(bytes) == bytes.size() && out.commit();
}
}
