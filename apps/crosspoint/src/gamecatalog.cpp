#include "gamecatalog.h"
#include "catalogimage.h"
#include <QCollator>
#include <QDateTime>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QLocale>
#include <QStandardPaths>
#include <algorithm>
#include <stop_token>
#include <utility>

import crosspoint.catalogscan;
import crosspoint.profiles;
import crosspoint.gamestate;
import crosspoint.catalogstore;
import reliquary.jobs;
import reliquary.steamgames;

namespace jobs = reliquary::jobs;
namespace catalog = crosspoint::catalog;

namespace
{
QVariantList samples()
{
    return {
        QVariantMap{{"name", "Example game"}, {"source", "Steam"}, {"id", "123"},
                    {"sizeBytes", 2684354560LL}, {"lastPlayed", 1700000000}},
        QVariantMap{{"name", "Editor"}, {"source", "Desktop"}, {"id", "org.example.Editor"}},
        QVariantMap{{"name", "Counter-Strike 2"}, {"source", "Steam"}, {"id", "730"},
                    {"lastPlayed", 1720000000}, {"genres", QStringList{"Action"}}},
        QVariantMap{{"name", "Dota 2"}, {"source", "Steam"}, {"id", "570"},
                    {"sizeBytes", 34359738368LL}, {"genres", QStringList{"Strategy"}}}
    };
}

QString root(const QString &path)
{
    return path.isEmpty() ? reliquary::steamgames::steamRoot() : path;
}

QStringList desktopRoots()
{
    return QStandardPaths::standardLocations(QStandardPaths::ApplicationsLocation);
}

QString date(qint64 seconds)
{
    return seconds > 0 ? QLocale().toString(QDateTime::fromSecsSinceEpoch(seconds).date(), QLocale::ShortFormat) : QString{};
}

QString sizeText(qint64 bytes)
{
    if (bytes <= 0)
        return {};
    const int scale = bytes >= (1 << 30) ? 30 : 20;
    const auto tenths = qRound64(double(bytes) * 10 / (1 << scale));
    if (tenths == 0)
        return "< 0.1 MB";
    return QLocale().toString(tenths / 10., 'f', tenths % 10 ? 1 : 0) + (scale == 30 ? " GB" : " MB");
}

void inspectProgram(QVariantList &scan, const QJsonObject &info)
{
    const auto path = info.value("path").toString();
    if (catalog::programAvailable(path))
        scan.append(QVariantMap{{"source", "Manual"}, {"path", path}});
}

QList<QVariantMap> describe(const QJsonObject &entries, const QVariantList &scan)
{
    QHash<QString, QVariantMap> available;
    for (const auto &value : scan) {
        const auto row = value.toMap();
        available.insert(catalog::key(row), row);
    }
    QList<QVariantMap> rows;
    for (auto it = entries.begin(); it != entries.end(); ++it) {
        const auto key = it.key();
        const auto info = it.value().toObject();
        auto row = available.value(key);
        const bool installed = !row.isEmpty();
        if (key.startsWith("Manual:")) {
            row["source"] = "Manual";
            row["path"] = info.value("path").toString();
            row["id"] = info.value("match").toString();
            row["name"] = info.value("name").toString();
        } else if (!installed) {
            row["source"] = key.section(':', 0, 0);
            row["id"] = key.section(':', 1);
            row["name"] = info.value("name").toString();
        }
        // Older scans could save our own desktop entry. Don't present it
        // as a missing game. A manual program can still be given a new ID.
        if (crosspoint::editorWindowIds().contains(row.value("id").toString())) {
            if (row.value("source") != "Manual")
                continue;
            row["id"] = QString{};
        }
        row["installed"] = installed;
        row["key"] = key;
        row["title"] = info.value("alias").toString(row["name"].toString());
        row["favorite"] = info.value("favorite").toBool();
        row["section"] = info.value("excluded").toBool() ? "excluded" :
                         info.value("hidden").toBool() ? "hidden" : installed ? "installed" : "missing";
        row["added"] = info.value("added").toInteger();
        row["addedDate"] = date(row["added"].toLongLong());
        row["playedDate"] = date(row.value("lastPlayed").toLongLong());
        row["sizeText"] = sizeText(row.value("sizeBytes").toLongLong());
        auto tags = row.value("genres").toStringList();
        if (crosspoint::game::catalog().find(row.value("id").toString()))
            tags << "Game lighting" << "Commands";
        tags.removeDuplicates();
        row["tags"] = tags;
        row["search"] = QStringList{row["title"].toString(), row["name"].toString(),
                                     row["id"].toString(), row["source"].toString(), row.value("path").toString()}.join('\n').toCaseFolded();
        rows.append(row);
    }
    // Collation can touch locale data. Pay for it on a worker once per
    // scan or edit, never on each search keystroke.
    QCollator byTitle;
    byTitle.setCaseSensitivity(Qt::CaseInsensitive);
    std::sort(rows.begin(), rows.end(), [&](const auto &a, const auto &b) {
        const auto compare = byTitle.compare(a.value("title").toString(), b.value("title").toString());
        return compare == 0 ? a.value("key").toString() < b.value("key").toString() : compare < 0;
    });
    return rows;
}
}

GameCatalog::GameCatalog(QString directory, QString root, bool sample, QObject *parent)
    : QAbstractListModel(parent), directory(std::move(directory)), steam(std::move(root)), demo(sample), artwork(new GamePictures(this))
{}

QHash<int, QByteArray> GameCatalog::roleNames() const
{
    return {{Qt::UserRole, "game"}};
}

int GameCatalog::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : matches.size();
}

QVariant GameCatalog::data(const QModelIndex &index, int role) const
{
    if (role != Qt::UserRole || !index.isValid() || index.row() >= matches.size())
        return {};
    return items.at(matches.at(index.row()));
}

QVariantMap GameCatalog::selected() const
{
    return current >= 0 && current < matches.size() ? items.at(matches.at(current)) : QVariantMap{};
}

void GameCatalog::select(int index)
{
    if (index < 0 || index >= matches.size() || current == index)
        return;
    current = index;
    clearMessage();
    emit selectionChanged();
}

void GameCatalog::filter(const QString &text, const QString &part, const QString &origin,
                         bool favorites, const QStringList &features, const QString &sort)
{
    clearMessage();
    const auto query = text.trimmed().toCaseFolded();
    const bool keep = needle == query && section == part;
    needle = query;
    section = part;
    source = origin;
    favoritesOnly = favorites;
    tags = features;
    order = sort;
    rebuild(keep);
}

void GameCatalog::rebuild(bool keep, QList<QVariantMap> *replacement, const QString &preferred)
{
    const auto key = keep ? selected().value("key").toString() : preferred;
    const auto &next = replacement ? *replacement : items;
    QList<int> rows;
    QMap<QString, int> sources, counts;
    int total = 0, favorites = 0;
    for (int i = 0; i < next.size(); ++i) {
        const auto &row = next.at(i);
        if (row.value("section") != section)
            continue;
        ++total;
        const auto origin = row.value("source").toString();
        ++sources[origin];
        if (!source.isEmpty() && origin != source)
            continue;
        const bool favorite = row.value("favorite").toBool();
        favorites += favorite;
        bool match = tags.isEmpty();
        for (const auto &tag : row.value("tags").toStringList()) {
            ++counts[tag];
            match |= tags.contains(tag);
        }
        if (match && (!favoritesOnly || favorite) &&
            row.value("search").toString().contains(needle))
            rows.append(i);
    }
    if (order == "reverse")
        std::reverse(rows.begin(), rows.end());
    else if (order == "added" || order == "lastPlayed")
        std::stable_sort(rows.begin(), rows.end(), [&](int a, int b) {
            return next.at(a).value(order).toLongLong() > next.at(b).value(order).toLongLong();
        });
    QVariantList filters;
    const auto add = [&](const QString &type, const QString &id, const QString &label, int count, bool chosen) {
        filters.append(QVariantMap{{"kind", type}, {"id", id}, {"label", label}, {"count", count}, {"chosen", chosen}});
    };
    add("source", "", "All sources", total, source.isEmpty());
    for (const QString &name : QStringList{"Steam", "Desktop", "Manual"})
        if (name != "Manual" || source == name || sources.contains(name))
            add("source", name, name, sources.value(name), source == name);
    add("favorite", "favorite", "Favorites", favorites, favoritesOnly);
    for (const auto &tag : tags)
        if (!counts.contains(tag))
            counts.insert(tag, 0);
    for (auto it = counts.cbegin(); it != counts.cend(); ++it)
        add("tag", it.key(), it.key(), it.value(), tags.contains(it.key()));

    beginResetModel();
    if (replacement)
        items = std::move(*replacement);
    matches = std::move(rows);
    facets = std::move(filters);
    current = matches.isEmpty() ? -1 : 0;
    for (int i = 0; i < matches.size(); ++i) {
        const auto &entry = items.at(matches.at(i));
        if (key.isEmpty() ? (!needle.isEmpty() && entry.value("title").toString().toCaseFolded() == needle)
                          : entry.value("key") == key) {
            current = i;
            break;
        }
    }
    endResetModel();
    emit resultsChanged();
    emit selectionChanged();
}

void GameCatalog::finish(QString error, const QString &message)
{
    working = false;
    failed = !error.isEmpty();
    status = failed ? std::move(error) : message;
    emit statusChanged();
}

void GameCatalog::open(bool rescan)
{
    if (working || (ready && !rescan))
        return;
    if (demo) {
        installed = samples();
        catalog::reconcile(library, installed, QDateTime::currentSecsSinceEpoch());
        auto list = describe(library, installed);
        ready = writable = true;
        rebuild(rescan, &list);
        finish({});
        return;
    }
    working = true;
    failed = false;
    status = "Scanning installed games and applications…";
    emit statusChanged();
    if (!jobs::submit(this, "crosspoint.catalog.scan", jobs::Lane::Write, jobs::Priority::Visible,
                      [this, dir=directory, path=steam, rescan](std::stop_token) {
        const auto steamHome = root(path);
        auto discovered = catalog::scan(steamHome, desktopRoots());
        const auto original = catalog::load(dir);
        auto error = original.error;
        auto entries = original.data;
        if (catalog::reconcile(entries, discovered, QDateTime::currentSecsSinceEpoch()) && error.isEmpty())
            error = catalog::save(dir, original.data, entries);
        for (auto it = entries.constBegin(); it != entries.constEnd(); ++it)
            if (it.key().startsWith("Manual:"))
                inspectProgram(discovered, it.value().toObject());
        return [this, rescan, entries, discovered, steamHome, list=describe(entries, discovered), error]() mutable {
            writable = error.isEmpty();
            if (writable || !ready) {
                ready = true;
                static_cast<GamePictures *>(artwork)->reset(steamHome);
                installed = discovered;
                library = entries;
                rebuild(rescan, &list);
            }
            finish(error);
        };
    }, {.resource="crosspoint.library", .onFailure=[this] { finish("Library scan interrupted."); }}))
        finish("Cannot start a scan. Try Rescan again.");
}

void GameCatalog::change(const QString &key, const QString &action, const QString &value)
{
    if (!writable || working || key.isEmpty() || selected().value("key") != key)
        return;
    auto next = library;
    const auto error = catalog::edit(next, key, action, value);
    if (!error.isEmpty() || next == library) {
        finish(error);
        if (error.isEmpty()) emit saved();
        return;
    }
    if (demo) {
        library = next;
        auto list = describe(library, installed);
        rebuild(true, &list);
        finish({});
        emit saved();
        return;
    }
    working = true;
    failed = false;
    status = "Saving library…";
    emit savingChanged(true);
    emit statusChanged();
    if (!jobs::submit(this, "crosspoint.catalog.edit", jobs::Lane::Write, jobs::Priority::Control,
                      [this, dir=directory, before=library, next, scan=installed](std::stop_token) {
        const auto issue = catalog::save(dir, before, next);
        return [this, issue, next, list=describe(next, scan)]() mutable {
            if (issue.isEmpty()) {
                library = next;
                rebuild(true, &list);
            }
            finish(issue);
            if (issue.isEmpty()) emit saved();
            emit savingChanged(false);
        };
    }, {.resource="crosspoint.library", .onFailure=[this] {
        finish("Could not confirm the change. Check the library.");
        emit savingChanged(false);
    }})) {
        finish("The library is busy. Try again.");
        emit savingChanged(false);
    }
}

void GameCatalog::addProgram(const QUrl &file, const QString &replace)
{
    if (demo || working || !writable || file.isEmpty())
        return;
    if (!replace.isEmpty() && (selected().value("key") != replace || selected().value("installed").toBool()))
        return finish("Select the missing title again.");
    working = true;
    failed = false;
    status = "Checking the selected program…";
    emit savingChanged(true);
    emit statusChanged();
    if (!jobs::submit(this, "crosspoint.catalog.program", jobs::Lane::Write, jobs::Priority::Control,
                      [this, dir=directory, before=library, scan=installed, file, replace](std::stop_token) mutable {
        auto next = before;
        const auto result = catalog::addProgram(next, file, QDateTime::currentSecsSinceEpoch(), replace);
        auto error = result.error;
        QList<QVariantMap> list;
        QString part;
        if (error.isEmpty()) {
            scan.removeIf([&](const QVariant &entry) {
                const auto row = entry.toMap();
                return row.value("source") == "Manual" && catalog::key(row) == result.key;
            });
            const auto info = next.value(result.key).toObject();
            inspectProgram(scan, info);
            list = describe(next, scan);
            for (const auto &row : std::as_const(list))
                if (row.value("key") == result.key) {
                    part = row.value("section").toString();
                    if (!row.value("installed").toBool())
                        error = "Cannot find that program. Choose it again.";
                    break;
                }
            if (error.isEmpty())
                error = catalog::save(dir, before, next);
        }
        return [this, error, next, scan, list=std::move(list), result, part, replace]() mutable {
            if (error.isEmpty()) {
                library = next;
                installed = scan;
                section = part;
                needle.clear();
                source.clear();
                tags.clear();
                favoritesOnly = false;
                emit revealing(part);
                rebuild(false, &list, result.key);
            }
            finish(error, !replace.isEmpty() ? "Program located." : result.existing ?
                   "Already in the library. Selected the existing entry." : "Program added.");
            if (error.isEmpty()) emit saved();
            emit savingChanged(false);
        };
    }, {.resource="crosspoint.library", .onFailure=[this] {
        finish("Could not confirm the change. Check the library.");
        emit savingChanged(false);
    }})) {
        finish("The library is busy. Try again.");
        emit savingChanged(false);
    }
}

void GameCatalog::clearMessage()
{
    if (!working && !status.isEmpty() && writable)
        finish({});
}

void GameCatalog::cancelPick()
{
    if (!picker)
        return;
    picker->deleteLater();
    picker = nullptr;
    finish({});
}

void GameCatalog::pickWindow(const QString &key)
{
    const auto row = selected();
    if (demo || working || !writable || row.value("source") != "Manual" ||
        row.value("section") != "installed" || row.value("key") != key)
        return;

    // This is one explicit selection. It does not start the foreground observer.
    auto request = QDBusMessage::createMethodCall("org.kde.KWin", "/KWin", "org.kde.KWin", "queryWindowInfo");
    request.setAutoStartService(false);
    auto *pending = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(request, 60000), this);
    picker = pending;
    working = true;
    failed = false;
    status = "Click the game window, or press Esc to cancel.";
    emit statusChanged();
    connect(pending, &QDBusPendingCallWatcher::finished, this, [this, key](auto *call) {
        call->deleteLater();
        if (picker != call)
            return;
        picker = nullptr;
        const QDBusPendingReply<QVariantMap> reply = *call;
        if (selected().value("key") != key || reply.error().name() == "org.kde.KWin.Error.UserCancel")
            return finish({});
        if (reply.isError())
            return finish("KWin could not pick a window. Try again or type the ID.");
        // Match the observer's precedence and aliases. Do not forward window
        // titles, process IDs or any other metadata to the editor or storage.
        const auto info = reply.value();
        auto id = info.value("desktopFile").toString();
        if (id.isEmpty())
            id = info.value("resourceClass").toString();
        id = crosspoint::normalize(id);
        if (!crosspoint::validMatch(id) || crosspoint::normalize(id) != id || crosspoint::editorWindowIds().contains(id))
            return finish("Choose a game window with a usable application ID.");
        finish({}, "Review the window ID and choose Save ID.");
        emit windowPicked(id);
    });
}
