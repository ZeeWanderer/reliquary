module;
#include <QByteArray>
#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>
module crosspoint.publication;
import crosspoint.gamestate;
import crosspoint.profiles;

namespace crosspoint::publication
{
namespace
{
QString revision(const QJsonObject &index)
{
    return QString::fromLatin1(QCryptographicHash::hash(
        QJsonDocument(index).toJson(QJsonDocument::Compact), QCryptographicHash::Sha256).toHex());
}

// The editor caches inline overrides even after the index has been split.
// Only the serialized index is the identity of a preferences commit.
QJsonObject saved(QJsonObject index)
{
    index.remove("profiles");
    index.insert("version", 2);
    if (!index.contains("games")) index.insert("games", QJsonObject{});
    return index;
}

// A registration and an individual script approval are atomic. Maps of
// profiles and devices are addressed by their original keys, as even a
// profile name containing a slash is legal.
int depth(const QString &key)
{
    if (key == "profileOutputs" || key == "scriptAccess") return 2;
    for (const auto &source : game::catalog().all())
        if (key == source.key) return 0;
    return 1;
}

QJsonObject changed(const QJsonObject &from, const QJsonObject &to, int remaining = -1)
{
    QJsonObject changes;
    auto keys = from;
    for (auto it = to.begin(); it != to.end(); ++it) keys.insert(it.key(), true);
    for (auto it = keys.begin(); it != keys.end(); ++it) {
        const auto key = it.key();
        const auto old = from.value(key), next = to.value(key);
        if (old == next) continue;
        const int levels = remaining < 0 ? depth(key) : remaining;
        if (levels && (old.isObject() || next.isObject()))
            changes.insert(key, changed(old.toObject(), next.toObject(), levels - 1));
        else
            changes.insert(key, true);
    }
    return changes;
}

QJsonObject merge(QJsonObject result, const QJsonObject &source, const QJsonObject &edits)
{
    for (auto it = edits.begin(); it != edits.end(); ++it) {
        const auto key = it.key();
        const auto value = source.value(key);
        if (it.value().isObject()) {
            auto fields = merge(result.value(key).toObject(), value.toObject(), it.value().toObject());
            if (fields.isEmpty() && !value.isObject()) result.remove(key);
            else result.insert(key, fields);
        } else if (it.value().toBool()) {
            result.insert(key, value);
        }
    }
    return result;
}

// A move carries the source's accepted grants. It never grants an ignored
// permission simply because it appeared under a previously unused name.
QJsonObject moved(QJsonObject fields, const QJsonArray &moves, const QJsonObject &retired = {})
{
    if (moves.isEmpty()) return fields;
    for (const auto *key : {"profileOutputs", "scriptAccess"}) {
        auto owners = fields.value(key).toObject();
        auto removed = retired.value(key).toObject();
        for (const auto &entry : moves) {
            const auto pair = entry.toArray();
            if (pair.size() != 2) continue;
            const auto from = pair.at(0).toString(), to = pair.at(1).toString();
            if (owners.contains(from)) owners.insert(to, owners.take(from));
            else if (removed.contains(from)) owners.insert(to, removed.take(from));
        }
        if (!owners.isEmpty()) fields.insert(key, owners);
    }
    return fields;
}
}

QJsonObject routingFields(const QJsonObject &index)
{
    QJsonObject result;
    for (const auto *key : {"games", "profiles", "variantOf", "alternateIds", "paused", "macroLibraries", "backupIds",
                            "scriptLinks", "scriptAccess", "scriptRevision", "commandSets",
                            "selectedProfiles", "disabledProfiles", "pin", "locks"})
        result.insert(key, index.value(key));
    // A pair of fallback transfers can drop an empty pause list.
    if (result.value("paused") == QJsonArray{}) result.remove("paused");
    return result;
}

QJsonObject access(const QJsonObject &index)
{
    QJsonObject result{{"gameLighting", game::lightingAccess(index)}, {"follow", index.value("follow").toBool()}};
    for (const auto *key : {"keyboards", "assignments", "gameMode", "visualizers", "ledGames", "scriptAccess"})
        result.insert(key, index.value(key).toObject());
    result.insert("profileOutputs", outputPlans(index));
    for (const auto &source : game::catalog().all())
        result.insert(source.key, index.value(source.key));
    return result;
}

QByteArray receipt(const QJsonObject &before, const QJsonObject &after, const QJsonArray &moves)
{
    const auto from = saved(before), to = saved(after);
    if (from == to) return {};
    const auto projection = [](const QJsonObject &index) {
        auto fields = routingFields(index);
        const auto grants = access(index);
        for (auto it = grants.begin(); it != grants.end(); ++it) fields.insert(it.key(), it.value());
        return fields;
    };
    const auto previous = moved(projection(from), moves), current = projection(to);
    const QJsonObject notice{{"from", revision(from)}, {"to", revision(to)},
                             {"moves", moves}, {"edits", changed(previous, current)}};
    return QJsonDocument(notice).toJson(QJsonDocument::Compact);
}

QJsonObject append(const QJsonObject &pending, const QByteArray &receipt)
{
    auto next = QJsonDocument::fromJson(receipt).object();
    if (next.value("from").toString().size() != 64 || next.value("to").toString().size() != 64 ||
        !next.value("edits").isObject()) return {};
    if (pending.value("to") == next.value("from")) {
        // A newer commit can already be on disk before the first read.
        // Combine only contiguous commits from this editor.
        const auto edits = next.value("edits").toObject();
        const auto moves = next.value("moves").toArray();
        next.insert("edits", merge(moved(pending.value("edits").toObject(), moves), edits, edits));
        auto combined = pending.value("moves").toArray();
        for (const auto &move : moves) combined.append(move);
        next.insert("moves", combined);
        next.insert("from", pending.value("from"));
    }
    return next;
}

bool matches(const QJsonObject &pending, const QJsonObject &index)
{
    return pending.value("to") == revision(index);
}

QJsonObject restrictAccess(const QJsonObject &prior, const QJsonObject &index, QJsonObject *retired)
{
    const auto requested = access(index);
    // A file event can arrive before the editor's rename notice. Stop using
    // the old name now. Only an explicit move from this editor can recover
    // those grants. Recreating the old name discards the held source.
    if (retired) {
        const auto games = index.value("games").toObject();
        for (const auto *key : {"profileOutputs", "scriptAccess"}) {
            auto removed = retired->value(key).toObject();
            for (const auto &name : removed.keys())
                if (games.contains(name)) removed.remove(name);
            const auto owners = prior.value(key).toObject();
            for (auto it = owners.begin(); it != owners.end(); ++it)
                if (it.key() != "Desktop" && it.key() != "Defaults" && !games.contains(it.key()) &&
                    !it.value().toObject().isEmpty()) removed.insert(it.key(), it.value());
            retired->insert(key, removed);
        }
    }
    auto allowed = prior;
    const auto intersect = [&](auto self, QJsonObject &current, const QJsonObject &next, int remaining) -> void {
        for (const auto &key : current.keys()) {
            const auto before = current.value(key), after = next.value(key);
            if (before == after) continue;
            const auto levels = remaining < 0 ? depth(key) : remaining;
            if (levels && before.isObject()) {
                auto fields = before.toObject();
                self(self, fields, after.toObject(), levels - 1);
                if (remaining >= 0 && fields.isEmpty()) current.remove(key);
                else current.insert(key, fields);
            } else if ((before == "typing" && after == "lighting") ||
                       (before == "lighting" && after == "typing")) {
                current.insert(key, "lighting");
            } else if (before.isBool() && after.isBool()) {
                current.insert(key, false);
            } else {
                current.remove(key);
            }
        }
    };
    intersect(intersect, allowed, requested, -1);
    return allowed;
}

QJsonObject reviewed(const QJsonObject &routing, const QJsonObject &prior,
                     const QJsonObject &index, const QJsonObject &pending, const QJsonObject &retired)
{
    auto result = index;
    const auto edits = pending.value("edits").toObject();
    const auto requestedRoutes = routingFields(index);
    const auto routes = merge(routing, requestedRoutes, edits);
    for (const auto &key : requestedRoutes.keys()) result.remove(key);
    for (auto it = routes.begin(); it != routes.end(); ++it)
        if (routing.contains(it.key()) || requestedRoutes.contains(it.key())) result.insert(it.key(), it.value());
    // The first committed split index has already staged the old inline layers.
    if (!index.contains("profiles")) result.remove("profiles");
    const auto requested = access(index);
    const auto previous = moved(prior, pending.value("moves").toArray(), retired);
    const auto grants = merge(restrictAccess(previous, index), requested, edits);
    for (const auto &key : requested.keys()) {
        if (grants.value(key) == QJsonObject{} && !index.contains(key)) result.remove(key);
        else result.insert(key, grants.value(key));
    }
    return result;
}
}
