module;
#include <QCryptographicHash>
#include <QDeadlineTimer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QSaveFile>
#include <QSettings>
#include <QUuid>
#include <stdexcept>
#include <stop_token>
module tracker.store;

namespace tracker {
QString Store::defaultRoot()
{
    return QSettings().value("catalogue", QDir::homePath()+"/.tracker").toString();
}

namespace {
QByteArray readFile(const QString &path)
{
    QFile f(path);
    if (QFileInfo(path).isSymLink() || !f.open(QIODevice::ReadOnly)) fail("Cannot read " + path);
    const auto bytes = f.readAll();
    if (f.error() != QFile::NoError) fail(f.errorString());
    return bytes;
}
void checkCancelled(std::stop_token stop)
{
    if (stop.stop_requested()) fail("Save cancelled.");
}
void writeFile(const QString &path, const QByteArray &bytes, std::stop_token stop = {})
{
    QSaveFile f(path);
    if (QFileInfo(path).isSymLink() || !f.open(QIODevice::WriteOnly)
        || f.write(bytes) != bytes.size()) fail(path + " — " + f.errorString());
    // Throwing before commit discards the temporary file. Once published,
    // always return the receipt even if the caller stopped waiting.
    checkCancelled(stop);
    if (!f.commit()) fail(path + " — " + f.errorString());
}
void guard(const QString &root, QLockFile &lock, int timeoutMs = 2000, std::stop_token stop = {})
{
    const QDeadlineTimer deadline(timeoutMs);
    for (;;) {
        checkCancelled(stop);
        const auto remaining = deadline.remainingTime();
        const auto wait = stop.stop_possible() && (remaining < 0 || remaining > 100) ? 100 : remaining;
        if (lock.tryLock(int(wait))) break;
        if (lock.error()!=QLockFile::LockFailedError || deadline.hasExpired())
            fail("Catalogue is busy or read-only. Try again after the other write finishes.");
    }
    checkCancelled(stop);
    if (QFileInfo(root + "/cards").isSymLink()) fail("Use a real directory for cards.");
}
QByteArray revision(const QByteArray &bytes) { return QCryptographicHash::hash(bytes,QCryptographicHash::Sha256); }
QString checkedId(const QString &id)
{
    if (QUuid(id).isNull() || QUuid(id).toString(QUuid::WithoutBraces) != id) fail("Invalid card ID.");
    return id;
}
}

static void checkCatalogue(const QString &root)
{
    if (QJsonDocument::fromJson(readFile(root + "/tracker.json")).object()["version"].toInt() != 1)
        fail("Unrecognized catalogue version in " + root);
    const QFileInfo cards(root + "/cards");
    if (cards.isSymLink() || !cards.isDir() || !cards.isReadable() || !cards.isExecutable())
        fail("Cannot read the catalogue cards directory.");
}

Store::Store(QString directory, Mode mode) : root(QDir(directory).absolutePath())
{
    if (mode == Mode::Existing) {
        if (directory.isEmpty()) fail("Missing catalogue directory.");
        checkCatalogue(root);
        return;
    }
    if (directory.isEmpty() || !QDir().mkpath(root)) fail("Cannot open catalogue at " + root);
    QLockFile lock(root + "/.write.lock");
    guard(root,lock);
    const QString marker = root + "/tracker.json";
    if (!QFileInfo::exists(marker)) {
        const auto contents = QDir(root).entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden);
        for (const auto &entry : contents)
            if (entry != ".write.lock" && entry != ".git" && entry != ".gitignore" && entry != ".gitattributes")
                fail("Choose an empty folder or an existing Tracker catalogue.");
        initialized = true;
        writeFile(marker, "{\n    \"version\": 1\n}\n");
    }
    if (QJsonDocument::fromJson(readFile(marker)).object()["version"].toInt() != 1)
        fail("Unrecognized catalogue version in " + root);
    if (!QDir(root).mkpath("cards")) fail("Cannot create catalogue folders.");
    if (!QFileInfo::exists(root + "/.gitattributes"))
        writeFile(root + "/.gitattributes", "*.json text eol=lf\n");
    if (!QFileInfo::exists(root + "/.gitignore")) writeFile(root + "/.gitignore", "/.write.lock\n");
}

QList<Record> Store::selected(const QStringList &ids, QStringList &issues) const
{
    checkCatalogue(root);
    QList<Record> result;
    for (const auto &id:ids) {
        const auto path=root+"/cards/"+checkedId(id)+".json";
        if (!QFileInfo::exists(path)) continue;
        try {
            const auto bytes=readFile(path);
            const auto card=QJsonDocument::fromJson(bytes).object();
            if (card["id"]!=id) fail("Mismatched filename.");
            validate(card);
            result.append({card,revision(bytes)});
        } catch (const std::exception &e) {
            issues << id+".json — "+e.what();
        }
    }
    return result;
}

QList<Record> Store::load(QStringList &issues, const QList<Record> &previous, std::stop_token stop) const
{
    checkCatalogue(root);
    // A watcher event can be our own atomic save. Reuse validated records
    // only on an exact match, even for edits of identical size and timestamp.
    QHash<QString,const Record *> known;
    known.reserve(previous.size());
    for (const auto &row : previous) known.insert(row.card["id"].toString(),&row);
    QList<Record> records;
    const auto entries = QDir(root + "/cards").entryInfoList({"*.json"}, QDir::Files);
    records.reserve(entries.size());
    for (const auto &entry : entries) {
        if (stop.stop_requested()) return {};
        try {
            const auto bytes = readFile(entry.absoluteFilePath());
            const auto hash = revision(bytes);
            const auto *old = known.value(entry.completeBaseName());
            if (old && old->revision == hash) {
                records.append(*old);
                continue;
            }
            const auto card = QJsonDocument::fromJson(bytes).object();
            if (checkedId(card["id"].toString()) != entry.completeBaseName()) fail("Mismatched filename.");
            validate(card);
            records.append(Record{card,hash});
        } catch (const std::exception &e) {
            issues << entry.fileName() + " — " + e.what();
        }
    }
    return records;
}

Folders Store::folders() const
{
    const auto path = root + "/folders.json";
    if (!QFileInfo::exists(path) && !QFileInfo(path).isSymLink()) return {};
    const auto bytes = readFile(path);
    const auto document = QJsonDocument::fromJson(bytes).object();
    if (document["version"].toInt()!=1 || !document["folders"].isArray())
        fail("Unrecognized folders.json. Check the file before editing folders.");
    Folders result{document["folders"].toArray(),revision(bytes)};
    result.validate();
    return result;
}

void Store::saveFolders(Folders &next) const
{
    next.validate();
    QLockFile lock(root + "/.write.lock");
    guard(root,lock,0);
    checkCatalogue(root);
    if (folders().revision!=next.revision)
        fail("Folders changed on disk. Cancel and reload before editing.");
    const auto bytes = QJsonDocument(QJsonObject{{"version",1},{"folders",next.items}}).toJson();
    writeFile(root + "/folders.json",bytes);
    next.revision = revision(bytes);
}

Record Store::save(Card card, const QByteArray &expected, int lockTimeoutMs, const QList<Record> *candidates,
                   std::stop_token stop) const
{
    if (card["id"].toString().isEmpty()) card["id"] = QUuid::createUuid().toString(QUuid::WithoutBraces);
    validate(card);
    const QString file = root + "/cards/" + checkedId(card["id"].toString()) + ".json";
    QLockFile lock(root + "/.write.lock");
    guard(root,lock,lockTimeoutMs,stop);
    checkCatalogue(root);
    // A concurrent create can introduce a duplicate under an unrelated UUID.
    // The selected row's revision alone cannot protect that decision.
    if (candidates) {
        QStringList issues;
        const auto rows=load(issues,*candidates,stop);
        checkCancelled(stop);
        if (!issues.isEmpty() || rows.size()!=candidates->size())
            fail("Cannot verify duplicate candidates. Check the catalogue and preview again.");
        for (qsizetype i=0;i<rows.size();++i)
            if (rows[i].revision!=candidates->at(i).revision)
                fail("Catalogue changed. Review duplicate candidates again.");
    }
    const auto current = QFileInfo::exists(file) ? revision(readFile(file)) : QByteArray{};
    if (current != expected) fail("Card changed on disk. Reload before editing.");
    const auto bytes = QJsonDocument(card).toJson();
    writeFile(file,bytes,stop);
    return {card, revision(bytes)};
}
}
