#include "drafts.h"
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUuid>
#include <stop_token>
import reliquary.jobs;

namespace {
struct DraftFileError {};
QByteArray digest(const QByteArray &data)
{
    return QCryptographicHash::hash(data,QCryptographicHash::Sha256);
}

QByteArray contents(const QString &file)
{
    const QFileInfo info(file);
    if (info.isSymLink()) throw DraftFileError{};
    if (!info.exists()) return {};
    QFile input(file);
    if (!info.isFile() || !input.open(QIODevice::ReadOnly)) throw DraftFileError{};
    const auto bytes = input.readAll();
    if (input.error()!=QFile::NoError || bytes.isEmpty()) throw DraftFileError{};
    return bytes;
}
}

Drafts::Drafts()
{
    timer.setSingleShot(true);
    connect(&timer,&QTimer::timeout,this,&Drafts::flush);
}

QString Drafts::createKey() const
{
    return "new-"+QUuid::createUuid().toString(QUuid::WithoutBraces);
}

Drafts::Snapshot Drafts::read(const QString &catalogue)
{
    Snapshot state;
    if (catalogue.isEmpty()) return state;
    const auto root = QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation);
    const auto name = digest(QDir(catalogue).canonicalPath().toUtf8()).toHex();
    state.file = root+"/tracker/drafts/"+name+".json";
    try {
        const auto bytes = contents(state.file);
        state.revision = digest(bytes);
        if (!bytes.isEmpty()) {
            const auto data = QJsonDocument::fromJson(bytes).object();
            if (data["version"]!=1 || !data["drafts"].isArray()) throw DraftFileError{};
            for (const auto value : data["drafts"].toArray()) {
                const auto entry = value.toObject();
                const auto key = entry["key"].toString();
                const auto source = entry["card"].toObject();
                if (key.isEmpty() || state.entries.contains(key) || !entry["fields"].isObject() ||
                    (entry["creating"].toBool() ? !key.startsWith("new-") :
                     source["id"]!=key || source["revision"].toString().isEmpty())) throw DraftFileError{};
                state.order.append(key);
                state.entries.insert(key,entry.toVariantMap());
            }
        }
    } catch (DraftFileError) {
        state.entries.clear();
        state.order.clear();
        state.revision.clear(); // Never replace an unreadable file.
    }
    return state;
}

void Drafts::attach(const QString &catalogue)
{
    install(read(catalogue),false);
}

void Drafts::install(Snapshot state, bool asynchronous)
{
    if (!state.file.isEmpty() && state.file==file) return;
    async = asynchronous;
    versions.clear();
    file = std::move(state.file);
    entries = std::move(state.entries);
    order = std::move(state.order);
    revision = std::move(state.revision);
    pending = false;
    timer.stop();
    if (!file.isEmpty() && revision.isEmpty())
        emit warning("Cannot read local drafts. The original draft file will be preserved.");
    emit keysChanged();
}

void Drafts::schedule()
{
    ++generation;
    if (file.isEmpty()) return;
    pending = true;
    timer.start(400);
}

void Drafts::put(const QString &key, const QVariantMap &entry)
{
    if (key.isEmpty() || entries.value(key)==entry) return;
    const bool added = !contains(key);
    const bool typeChanged = !added && get(key)["fields"].toMap()["kind"]!=entry["fields"].toMap()["kind"];
    const bool editedFields = added || get(key)["fields"]!=entry["fields"] || get(key)["hidden"]!=entry["hidden"];
    entries.insert(key,entry);
    schedule();
    if (editedFields) {
        versions.insert(key,generation);
        emit edited();
    }
    if (added) order.prepend(key);
    if (added || typeChanged) emit keysChanged();
}

void Drafts::remove(const QString &key)
{
    if (!entries.remove(key)) return;
    order.removeOne(key);
    versions.remove(key);
    schedule();
    emit keysChanged();
}

static QByteArray writeDrafts(const Drafts::Snapshot &state)
{
    const auto &[file,order,entries,revision] = state;
    try {
        if (!QDir().mkpath(QFileInfo(file).absolutePath())) throw DraftFileError{};
        QLockFile lock(file+".lock");
        if (!lock.tryLock(0) || digest(contents(file))!=revision) throw DraftFileError{};
        QByteArray bytes;
        if (order.isEmpty()) {
            if (QFileInfo::exists(file) && !QFile::remove(file)) throw DraftFileError{};
        } else {
            QJsonArray list;
            for (const auto &key : order) list.append(QJsonObject::fromVariantMap(entries.value(key)));
            bytes = QJsonDocument(QJsonObject{{"version",1},{"drafts",list}}).toJson(QJsonDocument::Compact);
            QSaveFile out(file);
            if (!out.open(QIODevice::WriteOnly) ||
                !out.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner) ||
                out.write(bytes)!=bytes.size() || !out.commit()) throw DraftFileError{};
        }
        return digest(bytes);
    } catch (DraftFileError) { return {}; }
}

bool Drafts::completed(quint64 submitted, QByteArray hash)
{
    writing = false;
    if (!hash.isEmpty()) {
        revision = std::move(hash);
        // Edits made during the write supersede only the *next* snapshot.
        // The last committed digest guards that write against external edits.
        if (submitted!=generation) return flush();
        pending = false;
    } else if (order.isEmpty()) {
        pending = false;
        emit warning("Could not clear the draft file. Older drafts may reappear.");
    } else {
        emit warning("Cannot store local drafts. Check the state directory or save your edits before closing.");
        emit settled(false);
        return false;
    }
    emit settled(true);
    return true;
}

bool Drafts::flush()
{
    timer.stop();
    if (!pending) return true;
    if (writing) return false;
    const Snapshot snapshot{file,order,entries,revision};
    if (!async) return completed(generation,writeDrafts(snapshot));
    writing = true;
    using namespace reliquary::jobs;
    if (!submit(this,"tracker.drafts",Lane::Write,Priority::Control,
                [this,snapshot,submitted=generation](std::stop_token) {
                    return [this,submitted,hash=writeDrafts(snapshot)] { completed(submitted,hash); };
                },{.resource=file,.onFailure=[this,submitted=generation]{completed(submitted,{});}})) {
        writing = false;
        emit warning("Draft storage is busy. Retry saving before closing.");
        emit settled(false);
    }
    return false; // A close or catalogue switch resumes only on acknowledgement.
}
