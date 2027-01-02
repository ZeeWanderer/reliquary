module;
#include <QByteArray>
#include <QJsonObject>
#include <QMap>
#include <QString>
#include <QSet>
#include <QStringList>
#include <algorithm>
#include <optional>
#include <stdexcept>
#include <utility>
#include <variant>

module crosspoint.gamestate;

namespace crosspoint::game
{
bool connected(const Report &report)
{
    return std::visit([](const auto &state) { return state.connected; }, report);
}

Integration csIntegration();
Integration dotaIntegration();

const Catalog &catalog()
{
    static const Catalog available({csIntegration(), dotaIntegration()});
    return available;
}

Catalog::Catalog(QList<Integration> entries) : sources(std::move(entries))
{
    QSet<int> ids;
    QSet<QString> keys;
    for (const auto &source : sources) {
        const auto parts = source.configPath.split('/');
        const auto &key = source.key;
        // A key doubles as a normalized launch alias and a saved link.
        // Existing links predate the reserved prefix for new sources.
        const bool legacy = (source.id == 730 && key == "cs2") || (source.id == 570 && key == "dota2");
        if (source.id <= 0 || ids.contains(source.id) || keys.contains(key) ||
            (!legacy && (!key.startsWith("gsi-") || key.size() <= 4)) ||
            key.size() > 128 || key.toLower() != key ||
            !std::all_of(key.cbegin(), key.cend(), [](QChar c) {
                return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-';
            }) || parts.contains("") || parts.contains(".") || parts.contains("..") ||
            source.configPath.contains(QChar::Null) || source.name.isEmpty() || source.shortName.isEmpty() ||
            !source.subscription || !source.defaults || !source.commands || !source.categories ||
            !source.palette || !source.keyFields || !source.editor || !source.preview || !source.decode)
            throw std::invalid_argument("Invalid or duplicate game integration");
        ids.insert(source.id);
        keys.insert(key);
    }
}

const Integration *Catalog::find(int id) const
{
    for (const auto &source : sources)
        if (source.id == id)
            return &source;
    return nullptr;
}

const Integration *Catalog::find(const QString &appId) const
{
    const auto *source = find(appId.toInt());
    return source && source->appId() == appId ? source : nullptr;
}

QString linkKey(const QString &appId)
{
    const auto *source = catalog().find(appId);
    return source ? source->key : QString();
}

QJsonObject lightingAccess(const QJsonObject &index)
{
    return catalog().lightingAccess(index);
}

QJsonObject Catalog::lightingAccess(const QJsonObject &index) const
{
    // Existing links were authorized by Connect. A missing switch preserves
    // that choice. A malformed switch must never authorize a listener.
    const auto stored = index.value("gameLighting");
    const auto values = stored.toObject();
    QJsonObject access;
    const auto add = [&](const QString &key) {
        const auto value = values.value(key);
        access.insert(key, stored.isUndefined() ||
            (stored.isObject() && (value.isUndefined() || value.toBool())));
    };
    add("enabled");
    add("sdk");
    for (const auto &source : sources)
        add(source.appId());
    return access;
}

bool valid(const QJsonObject &link)
{
    const auto token = link.value("token").toString().toLatin1();
    const int port = link.value("port").toInt();
    return port >= 1024 && port <= 65535 && token.size() == 32 && QByteArray::fromHex(token).toHex() == token;
}

GameAccess Catalog::gameAccess(const QJsonObject &index) const
{
    GameAccess result{lightingAccess(index), {}};
    for (const auto &source : sources) {
        const auto id = source.appId();
        auto &entry = result.native[id];
        const auto stored = index.value(source.key);
        if (stored.isUndefined())
            continue;
        const auto link = stored.toObject();
        entry.state = valid(link) ? NativeLink::Configured : NativeLink::Invalid;
        if (entry.state != NativeLink::Configured || !result.permissions.value("enabled").toBool() ||
            !result.permissions.value(id).toBool())
            continue;
        // Never select a decoder from an appid embedded in the saved secret.
        entry.registration = {{"port", link.value("port")}, {"token", link.value("token")}};
        if (source.id != 730)
            entry.registration.insert("appid", source.id);
    }
    return result;
}

const Integration *registeredSource(const QJsonObject &link)
{
    // Before multiple games were supported, a bare registration meant CS2.
    const auto id = link.value("appid");
    return valid(link) ? catalog().find(id.isUndefined() ? 730 : id.toInt()) : nullptr;
}

QByteArray Integration::configuration(const QJsonObject &link) const
{
    if (!valid(link))
        return {};
    return QString::fromUtf8(subscription).arg(link.value("port").toInt())
        .arg(link.value("token").toString()).toUtf8();
}

QByteArray configuration(int appId, const QJsonObject &link)
{
    const auto *source = catalog().find(appId);
    return source ? source->configuration(link) : QByteArray();
}

std::optional<Report> parse(int appId, const QJsonObject &message, const QString &token,
                            qint64 now, qint64 &latest, const Report &previous, int reloadThreshold)
{
    return catalog().parse(appId, message, token, now, latest, previous, reloadThreshold);
}

std::optional<Report> Catalog::parse(int appId, const QJsonObject &message, const QString &token,
                                     qint64 now, qint64 &latest, const Report &previous, int reloadThreshold) const
{
    const auto *source = find(appId);
    if (!source)
        return std::nullopt;
    const auto provider = message.value("provider").toObject();
    const auto stamp = provider.value("timestamp").toInteger();
    if (token.isEmpty() || message.value("auth").toObject().value("token") != token ||
        provider.value("appid").toInt() != appId || stamp < latest || stamp < now - 5 || stamp > now + 2)
        return std::nullopt;
    const auto result = source->decode(message, previous, reloadThreshold);
    if (result)
        latest = stamp;
    return result;
}
}
