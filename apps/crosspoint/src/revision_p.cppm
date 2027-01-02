module;
#include <QByteArray>
#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSet>
#include <QMap>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <stdexcept>

module crosspoint.inspection:revision_p;
import crosspoint.profiles;

namespace crosspoint::inspection
{
bool unitId(const QString &id)
{
    return id.size() == 24 && QByteArray::fromHex(id.toLatin1()).toHex() == id.toLatin1();
}

// Pausing and disabling are set operations. Undo can reinsert a name in
// another position. That must not invalidate the next undo in a sequence.
QJsonObject routingState(QJsonObject index)
{
    for (const auto key : {"paused", "disabledProfiles"}) {
        QStringList names;
        for (const auto &name : index.value(key).toArray())
            names.append(name.toString());
        if (names.isEmpty()) {
            index.remove(key);
        } else {
            names.sort();
            index.insert(key, QJsonArray::fromStringList(names));
        }
    }
    if (index.value("pin") == "") index.remove("pin");
    for (const auto key : {"locks", "selectedProfiles"})
        if (index.value(key) == QJsonObject{}) index.remove(key);
    return index;
}

// The preview and every generated inverse must name existing, addressable
// profiles. Do not silently move malformed IDs when transferring a default.
bool validRouting(const QJsonObject &index)
{
    for (const auto key : {"locks", "alternateIds", "macroLibraries", "scriptAccess"})
        if (index.contains(key) && !index.value(key).isObject())
            return false;
    const auto games = index.value("games").toObject();
    const auto aliases = index.value("alternateIds").toObject();
    QSet<QString> labels{"defaults", "desktop"}, ids;
    for (auto it = games.begin(); it != games.end(); ++it) {
        const auto name = it.key(), folded = name.toCaseFolded();
        if (name.isEmpty() || name != name.trimmed() || name.size() > 80 || name.contains(QChar::Null) ||
            labels.contains(folded) || !it.value().isString())
            return false;
        labels.insert(folded);
        if (gameOwner(index, name) != name) continue;
        for (const auto &id : applicationIds(index, name)) {
            if (!validMatch(id) || ids.contains(id)) return false;
            ids.insert(id);
        }
    }
    for (auto it = aliases.begin(); it != aliases.end(); ++it) {
        if (!it.value().isArray() || games.value(it.key()).toString().isEmpty()) return false;
        for (const auto &id : it.value().toArray())
            if (id.toString().isEmpty()) return false;
    }
    if ((index.contains("follow") && !index.value("follow").isBool()) ||
        (index.contains("paused") && !index.value("paused").isArray()))
        return false;
    QSet<QString> paused;
    for (const auto &entry : index.value("paused").toArray()) {
        const auto name = entry.toString();
        if (games.value(name).toString().isEmpty() || paused.contains(name)) return false;
        paused.insert(name);
    }
    const auto libraries = index.value("macroLibraries").toObject();
    for (auto it = libraries.begin(); it != libraries.end(); ++it)
        if (gameOwner(index, it.key()) != it.key() || macroLibrary(index, it.key()).isEmpty())
            return false;
    const auto locks = index.value("locks").toObject();
    for (auto it = locks.begin(); it != locks.end(); ++it)
        if (it.value() != "Desktop" && !games.contains(it.value().toString())) return false;
    const auto pin = index.value("pin");
    auto checked = index;
    return validVariants(index) && (pin.isUndefined() || (pin.isString() && setPin(checked, pin.toString())));
}

// Check IDs against stored devices without scanning hardware on an edit.
// Routing and assignments must agree on the family even while offline.
QMap<QString, QJsonObject> panelCounts(const QJsonObject &index, const QJsonObject &profiles, const QSet<QString> &panels)
{
    QMap<QString, int> pages;
    QMap<QString, QJsonObject> counts;
    const auto check = [&](const QString &unit, int page) {
        if (page < 0) return;
        if (pages.value(unit, page) != page)
            throw std::runtime_error("Panels for different device families cannot share an ID. Check list_devices.");
        pages.insert(unit, page);
    };
    for (const auto &key : panels)
        check(key.section('/', 0, 0), panelPage(key.section('/', 1)));
    for (const auto &unit : pages.keys())
        for (const auto key : {"keyboards", "keyboardPower", "assignments", "gameMode", "visualizers", "keyboardLinks"})
            if (index.value(key).toObject().contains(unit)) check(unit, 0);
    for (const auto &entry : outputPlans(index)) {
        const auto devices = entry.toObject();
        for (auto it = devices.begin(); it != devices.end(); ++it)
            if (pages.contains(it.key())) check(it.key(), it.value() == "dpi" ? 1 : 0);
    }
    for (const auto &key : index.value("locks").toObject().keys()) {
        const auto unit = key.section('/', 0, 0);
        if (pages.contains(unit)) check(unit, panelPage(key.section('/', 1)));
    }
    for (auto it = profiles.begin(); it != profiles.end(); ++it) {
        const auto fields = it.value().toObject();
        for (auto field = fields.begin(); field != fields.end(); ++field) {
            const auto unit = field.key().section('/', 0, 0);
            if (!pages.contains(unit)) continue;
            const auto panel = panelFor(field.key().section('/', 1));
            check(unit, panelPage(panel));
            const auto key = unit + "/" + panel;
            if (panels.contains(key)) {
                auto &values = counts[key];
                values.insert(it.key(), values.value(it.key()).toInt() + 1);
            }
        }
    }
    return counts;
}

QJsonObject profileSnapshot(const QString &directory, const QJsonObject &index)
{
    const auto games = index.value("games").toObject();
    if (games.contains("Defaults") || games.contains("Desktop"))
        throw std::runtime_error("Invalid profile names in the index.");
    QJsonObject profiles;
    for (const auto &name : QStringList{"Defaults", "Desktop"} + games.keys()) {
        const auto data = readOverrides(directory, name, index);
        if (!data)
            throw std::runtime_error("Cannot read all affected profiles. Repair the profile files and retry.");
        profiles.insert(name, *data);
    }
    return profiles;
}

QString revisionOf(const QJsonObject &snapshot)
{
    return QString::fromLatin1(QCryptographicHash::hash(
        QJsonDocument(snapshot).toJson(QJsonDocument::Compact), QCryptographicHash::Sha256).toHex());
}

void requireReplayable(const QJsonObject &inverse)
{
    // Leave space for the MCP envelope in the 1 MiB request limit.
    if (QJsonDocument(inverse).toJson(QJsonDocument::Compact).size() > 960 * 1024)
        throw std::runtime_error("The undo request would be too large. Reduce the size of this edit.");
}
} // namespace crosspoint::inspection
