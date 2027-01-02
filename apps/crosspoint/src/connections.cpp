module;
#include <QByteArray>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QMap>
#include <QSaveFile>
#include <QSet>
#include <QStringList>
#include <QVariantList>
#include <algorithm>
#include <array>
#include <optional>
#include <utility>

module crosspoint.connections;

namespace crosspoint
{
QString deviceId(const QString &product, const QString &serial, const QString &fallback)
{
    const auto key = product + (serial.isEmpty() ? "/port/" + fallback : "/unit/" + serial);
    return QString::fromLatin1(QCryptographicHash::hash(key.toUtf8(), QCryptographicHash::Sha256).toHex().left(24));
}

QString usbObservation(const QString &directory, const QString &instance, const QString &owner)
{
    return deviceId(directory + "/usb/" + instance, owner);
}

int identityRetry(const QVariantList &devices, QMap<QString, int> &attempts)
{
    static constexpr std::array delays{350, 1000, 2500};
    QMap<QString, int> pending;
    int next = 0;
    for (const auto &item : devices) {
        const auto row = item.toMap();
        const auto instance = row.value("instance").toString();
        if (!row.value("retryIdentity").toBool() || instance.isEmpty())
            continue;
        const auto count = attempts.value(instance);
        pending.insert(instance, count);
        if (count < int(delays.size())) {
            if (!next || delays[count] < next)
                next = delays[count];
            ++pending[instance];
        }
    }
    attempts = std::move(pending);
    return next;
}

namespace
{
bool validId(const QString &value)
{
    return value.size() == 24 && std::ranges::all_of(value, [](QChar c) {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
    });
}

// The profile owner is fixed on the first verified connection. Keep existing
// profile keys and grants intact. Only hashes are stored, never HID reports,
// raw serials, device paths or a history of connections.
struct Registry {
    QJsonObject entries;
    // A profile belongs to one unit permanently. A receiver association can
    // move to a different unit without moving the profile or its permissions.
    QMap<QString, QString> profiles, routes;

    bool load(const QString &path)
    {
        QFile file(path);
        if (!file.exists())
            return true;
        if (!file.open(QIODevice::ReadOnly) || file.size() > 256 * 1024)
            return false;
        const auto doc = QJsonDocument::fromJson(file.readAll());
        if (!doc.isObject())
            return false;
        entries = doc.object();
        for (auto it = entries.begin(); it != entries.end(); ++it) {
            const auto record = it.value().toObject();
            const auto owner = record.value("id").toString();
            if (!validId(it.key()) || !validId(owner) || profiles.contains(owner))
                return false;
            profiles.insert(owner, it.key());
            for (auto field = record.begin(); field != record.end(); ++field) {
                if (field.key() == "id")
                    continue;
                const auto value = field.value().toString();
                if ((field.key() != "USB" && field.key() != "LIGHTSPEED" && field.key() != "radio") ||
                    !validId(value) || routes.contains(value))
                    return false;
                routes.insert(value, it.key());
            }
        }
        return true;
    }

    bool save(const QString &path) const
    {
        QSaveFile file(path);
        const auto bytes = QJsonDocument(entries).toJson(QJsonDocument::Compact);
        return bytes.size() <= 256 * 1024 && file.open(QIODevice::WriteOnly) &&
               file.setPermissions(QFile::ReadOwner | QFile::WriteOwner) &&
               file.write(bytes) == bytes.size() && file.commit();
    }

    QString owner(const QString &unit, const QVariantMap &row) const
    {
        if (entries.contains(unit))
            return entries.value(unit).toObject().value("id").toString();
        // A replacement cannot borrow the previous device's name, profile
        // or access while waiting for its own record to be committed.
        const auto route = row.value("uid").toString();
        return row.value("identified").toBool() && !routes.contains(route) && !profiles.contains(route)
            ? route : unit;
    }

    QString observedOwner(const QString &directory, const QString &instance, const QStringList &tags) const
    {
        if (tags.isEmpty())
            return {};
        QString match;
        for (auto it = profiles.cbegin(); it != profiles.cend(); ++it) {
            if (!tags.contains(usbObservation(directory, instance, it.key())))
                continue;
            if (!match.isEmpty())
                return {};
            match = it.key();
        }
        return match;
    }

    void learn(const QString &unit, const QVariantMap &row)
    {
        const auto route = row.value("uid").toString();
        const bool unique = row.value("identified").toBool();
        const auto link = hardware::traits(row).routeSlot();
        const auto prior = routes.value(route);
        auto record = entries.value(unit).toObject();
        if (!record.contains("id")) {
            const auto id = owner(unit, row);
            record.insert("id", id);
            profiles.insert(id, unit);
        }
        if (unique) {
            if (!prior.isEmpty() && prior != unit) {
                auto old = entries.value(prior).toObject();
                old.remove(link);
                entries.insert(prior, old);
            }
            routes.remove(record.value(link).toString());
            record.insert(link, route);
            routes.insert(route, unit);
        }
        entries.insert(unit, record);
    }
};

QVariantList resolve(QVariantList devices, const QString &directory, const UnitReader &read,
                     const std::function<QStringList()> &observations)
{
    QMap<QString, QString> verified;
    QSet<QString> repeated, seen;
    // Query on a worker, outside the file lock. Never infer a match from
    // product, cable position, receiver slot or simultaneous arrival.
    if (read) {
        for (const auto &item : std::as_const(devices)) {
            const auto row = item.toMap();
            const auto info = hardware::traits(row);
            if (!info.services.identity || info.unitKey.isEmpty() || info.routeSlot().isEmpty() ||
                !row.value("online").toBool() || row.value("endpoint").toString().isEmpty())
                continue;
            const auto serial = read(row);
            if (serial.isEmpty())
                continue;
            const auto unit = deviceId(info.unitKey, serial);
            const auto link = unit + info.routeSlot();
            if (seen.contains(link))
                repeated.insert(unit);
            seen.insert(link);
            verified.insert(row.value("uid").toString(), unit);
        }
    }
    const auto path = directory + "/connections.json";
    Registry book;
    bool available = !directory.isEmpty() && book.load(path);
    const auto update = [&](Registry &current) {
        for (const auto &item : std::as_const(devices)) {
            const auto row = item.toMap();
            const auto unit = verified.value(row.value("uid").toString());
            if (!unit.isEmpty() && !repeated.contains(unit))
                current.learn(unit, row);
        }
    };
    if (available && !verified.isEmpty()) {
        auto proposed = book;
        update(proposed);
        if (proposed.entries != book.entries) {
            // New owners must agree across processes before control starts.
            // A verified unit with an established owner can switch immediately
            // even if the editor is still publishing its new route for the CLI.
            QLockFile lock(path + ".lock");
            Registry current;
            const bool assigning = proposed.profiles.size() != book.profiles.size();
            bool published = false;
            if (QDir().mkpath(directory) && lock.tryLock(assigning ? 500 : 0) && current.load(path)) {
                const auto original = current.entries;
                update(current);
                published = current.entries == original || current.save(path);
            }
            if (published) {
                book = std::move(current);
            } else {
                // The other writer may have committed while we waited. Only
                // accept owners present in a complete, readable snapshot.
                book = {};
                available = book.load(path);
            }
        }
    }

    QVariantList result;
    std::optional<QStringList> tags;
    QMap<QString, qsizetype> positions;
    QMap<QString, int> priority;
    for (const auto &item : std::as_const(devices)) {
        auto row = item.toMap();
        const auto info = hardware::traits(row);
        if (!info.services.identity || info.routeSlot().isEmpty()) {
            row.remove("endpoint");
            row.remove("inputDirectory");
            result.append(row);
            continue;
        }
        const auto route = row.value("uid").toString();
        const auto proof = verified.value(route);
        const auto known = book.routes.value(route);
        const auto unit = proof.isEmpty() ? known : proof;
        const bool confirmed = available && !proof.isEmpty() && book.entries.contains(proof) && !repeated.contains(proof);
        auto id = available && !unit.isEmpty() && !repeated.contains(unit) ? book.owner(unit, row) : route;
        if (observations && available && !book.profiles.isEmpty() && info.cable() &&
            !row.value("identified").toBool() && !row.value("endpoint").toString().isEmpty() &&
            !row.value("instance").toString().isEmpty()) {
            // A single bounded request covers all anonymous cables. Only a
            // locally known owner on this exact interface set can match.
            if (!tags)
                tags = observations();
            const auto match = book.observedOwner(directory, row.value("instance").toString(), *tags);
            if (!match.isEmpty()) {
                id = match;
                row.insert("identified", true);
            }
        }
        if (!confirmed) {
            // A previous association may label a sleeping device but cannot
            // authorize its replacement or a still-enumerating endpoint.
            if (read && row.value("online").toBool()) {
                if (available && !repeated.contains(unit) && !row.value("endpoint").toString().isEmpty())
                    row.insert("retryIdentity", true);
                // An unresolved route is not a second disconnected device
                // once a later survey identifies the physical unit.
                if (unit.isEmpty() && !book.profiles.contains(route))
                    row.insert("provisional", true);
            }
            row.remove("endpoint");
            row.remove("inputDirectory");
            if (read && (!available || repeated.contains(unit) || row.value("online").toBool())) {
                row.insert("identified", false);
                row.insert("unconfirmed", true);
            }
        } else {
            row.insert("route", row.value("identified").toBool() ? route : QString{});
            row.insert("identified", true);
            row.insert("verified", true);
        }
        row.insert("uid", id);
        // During handoff the sleeping radio can remain enumerated. Use one
        // complete attachment, including its own power, input and HID paths.
        const int rank = (confirmed ? 4 : 0) + (row.value("online").toBool() ? 2 : 0)
                         + (info.cable() ? 1 : 0);
        if (!positions.contains(id)) {
            positions.insert(id, result.size());
            result.append(row);
        } else if (rank > priority.value(id)) {
            result[positions.value(id)] = row;
        }
        priority[id] = std::max(priority.value(id), rank);
    }
    return result;
}
}

QVariantList resolveConnections(QVariantList devices, const QString &directory, const UnitReader &read)
{
    return resolve(std::move(devices), directory, read, {});
}

QVariantList inspectConnections(QVariantList devices, const QString &directory,
                                const std::function<QStringList()> &observations)
{
    return resolve(std::move(devices), directory, {}, observations);
}
}
