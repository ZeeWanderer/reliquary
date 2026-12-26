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

namespace {
struct DraftFileError {};
QByteArray digest(const QByteArray &data)
{
    return QCryptographicHash::hash(data,QCryptographicHash::Sha256);
}

QByteArray contents(const QString &file)
{
    if (!QFileInfo::exists(file)) return {};
    QFile input(file);
    if (QFileInfo(file).isSymLink() || !input.open(QIODevice::ReadOnly)) throw DraftFileError{};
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

void Drafts::attach(const QString &catalogue)
{
    const auto root = QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation);
    const auto name = digest(QDir(catalogue).canonicalPath().toUtf8()).toHex();
    const auto path = catalogue.isEmpty() ? QString{} : root+"/tracker/drafts/"+name+".json";
    if (!path.isEmpty() && path==file) return;
    file = path;
    entries.clear();
    order.clear();
    pending = false;
    timer.stop();
    if (file.isEmpty()) { emit keysChanged(); return; }
    try {
        const auto bytes = contents(file);
        revision = digest(bytes);
        if (!bytes.isEmpty()) {
            const auto data = QJsonDocument::fromJson(bytes).object();
            if (data["version"]!=1 || !data["drafts"].isArray()) throw DraftFileError{};
            for (const auto value : data["drafts"].toArray()) {
                const auto entry = value.toObject();
                const auto key = entry["key"].toString();
                const auto source = entry["card"].toObject();
                if (key.isEmpty() || contains(key) || !entry["fields"].isObject() ||
                    (entry["creating"].toBool() ? !key.startsWith("new-") :
                     source["id"]!=key || source["revision"].toString().isEmpty())) throw DraftFileError{};
                order.append(key);
                entries.insert(key,entry.toVariantMap());
            }
        }
    } catch (DraftFileError) {
        entries.clear();
        order.clear();
        revision.clear(); // Never replace an unreadable file.
        emit warning("Cannot read local drafts. The original draft file will be preserved.");
    }
    emit keysChanged();
}

void Drafts::schedule()
{
    if (file.isEmpty()) return;
    pending = true;
    timer.start(400);
}

void Drafts::put(const QString &key, const QVariantMap &entry)
{
    if (key.isEmpty() || entries.value(key)==entry) return;
    const bool added = !contains(key);
    const bool typeChanged = !added && get(key)["fields"].toMap()["kind"]!=entry["fields"].toMap()["kind"];
    entries.insert(key,entry);
    schedule();
    if (added) order.prepend(key);
    if (added || typeChanged) emit keysChanged();
}

void Drafts::remove(const QString &key)
{
    if (!entries.remove(key)) return;
    order.removeOne(key);
    schedule();
    emit keysChanged();
}

bool Drafts::flush()
{
    timer.stop();
    if (!pending) return true;
    try {
        if (!QDir().mkpath(QFileInfo(file).absolutePath())) throw DraftFileError{};
        QLockFile lock(file+".lock");
        if (!lock.tryLock(0) || digest(contents(file))!=revision) throw DraftFileError{};
        QByteArray bytes;
        if (order.isEmpty()) {
            if (QFileInfo::exists(file) && !QFile::remove(file)) throw DraftFileError{};
        } else {
            QJsonArray list;
            for (const auto &key : std::as_const(order)) list.append(QJsonObject::fromVariantMap(get(key)));
            bytes = QJsonDocument(QJsonObject{{"version",1},{"drafts",list}}).toJson(QJsonDocument::Compact);
            QSaveFile out(file);
            if (!out.open(QIODevice::WriteOnly) ||
                !out.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner) ||
                out.write(bytes)!=bytes.size() || !out.commit()) throw DraftFileError{};
        }
        revision = digest(bytes);
        pending = false;
        return true;
    } catch (DraftFileError) {
        if (order.isEmpty()) {
            // All local changes have been explicitly saved or discarded.
            // Failure to clean up an old copy must not trap an empty editor.
            emit warning("Could not clear the draft file. Older drafts may reappear.");
            return true;
        }
        emit warning("Cannot store local drafts. Check the state directory or save your edits before closing.");
        return false;
    }
}
