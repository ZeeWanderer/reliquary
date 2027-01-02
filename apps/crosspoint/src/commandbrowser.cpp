#include "commandbrowser.h"
#include "desk.h"
#include <QCryptographicHash>
#include <QEventLoop>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>
#include <algorithm>
#include <stop_token>

import crosspoint.commandimport;
import crosspoint.profiles;
import crosspoint.gamestate;
import reliquary.jobs;

namespace jobs = reliquary::jobs;
namespace ci = crosspoint::commandimport;

namespace
{
// Runs in the I/O lane. Both requests have a fixed origin, no redirects,
// no persistent cookies, no application identifiers and no account token.
QByteArray fetch(QNetworkAccessManager &manager, const QString &resource, int limit, std::stop_token stop)
{
    if (stop.stop_requested()) return {};
    QNetworkRequest request{QUrl("https://gamesapps-assets.ghub.logitechg.com/" + resource)};
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    auto *reply = manager.get(request);
    reply->setReadBufferSize(limit + 1);
    QEventLoop loop;
    QByteArray data;
    const auto append = [&] {
        data += reply->read(limit + 1 - data.size());
        if (data.size() > limit) reply->abort();
    };
    QObject::connect(reply, &QNetworkReply::readyRead, &loop, append);
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    QTimer::singleShot(20000, reply, &QNetworkReply::abort);
    std::stop_callback cancel(stop, [reply] {
        QMetaObject::invokeMethod(reply, &QNetworkReply::abort, Qt::QueuedConnection);
    });
    if (!reply->isFinished()) loop.exec();
    if (reply->error() != QNetworkReply::NoError ||
        reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() != 200) return {};
    if (reply->bytesAvailable()) append();
    return data.size() <= limit ? data : QByteArray{};
}

ci::Results online(const QString &application, std::stop_token stop)
{
    QNetworkAccessManager manager;
    const auto path = ci::resource(fetch(manager, "v1/channels/public/update_apps.json", 4096, stop));
    const auto bytes = path.isEmpty() ? QByteArray{} : fetch(manager, path, ci::maxBytes, stop);
    if (bytes.isEmpty()) return {{}, "Could not load Logitech’s catalog. Retry or open a local file."};
    return ci::parse(bytes, application, stop);
}
}

struct CommandBrowser::Data {
    ci::Results source;
    QVariantList names;
    int matches = 0;
};

QObject *Desk::commandBrowser()
{
    if (!browser) browser = new CommandBrowser(this);
    return browser;
}

CommandBrowser::CommandBrowser(Desk *editor) : QObject(editor), desk(editor) {}

void CommandBrowser::status(const QString &text, bool working)
{
    message = text;
    busy = working;
    emit changed();
}

void CommandBrowser::cancel()
{
    jobs::cancel(this, "crosspoint.commands");
    application.clear();
    profileName.clear();
    clearResults();
    status({});
}

void CommandBrowser::clearResults()
{
    data.reset();
    titles.clear();
    rows.clear();
    choice = -1;
    unbound = 0;
    emit selectionChanged();
    emit resultsChanged();
}

void CommandBrowser::start(int profile)
{
    cancel();
    profileName = desk->names.value(profile);
    application = desk->match(profile);
    original = crosspoint::commandRevision(desk->state, application);
    emit resultsChanged();
    if (!current(profile))
        status("Select a game with its own application ID. Built-in commands stay with their game.");
}

bool CommandBrowser::current(int profile) const
{
    return !desk->invalid && !desk->loading() && !desk->saveFailed() &&
           profile > desk->desktop() && !profileName.isEmpty() && desk->names.value(profile) == profileName &&
           !application.isEmpty() && !crosspoint::game::catalog().find(application) &&
           desk->match(profile) == application &&
           crosspoint::commandRevision(desk->state, application) == original;
}

void CommandBrowser::openFile(const QUrl &file)
{
    if (busy) return;
    if (!file.isLocalFile() || !file.host().isEmpty() || file.toLocalFile().isEmpty())
        return status("Choose a local applications.json file.");
    load(file.toLocalFile());
}

void CommandBrowser::download()
{
    load({});
}

void CommandBrowser::load(const QString &path)
{
    if (busy || application.isEmpty()) return;
    clearResults();
    status(path.isEmpty() ? "Loading the public catalog from Logitech…" : "Reading game commands…", true);
    if (!jobs::submit(this, "crosspoint.commands", jobs::Lane::Io, jobs::Priority::Foreground,
         [this, path, app=application](std::stop_token stop) {
            auto result = std::make_shared<Data>();
            result->source = path.isEmpty() ? online(app, stop) : ci::file(path, app, stop);
            for (const auto &game : std::as_const(result->source.games)) {
                if (stop.stop_requested()) break;
                result->matches += game.match;
                result->names << QVariantMap{{"name", game.title}, {"match", game.match},
                    {"steam", game.steam.join(", ")}, {"source", game.source},
                    {"row", int(result->names.size())}};
            }
            return [this, result] {
                if (!result->source.error.isEmpty()) return status(result->source.error);
                data = result;
                titles = data->names;
                emit resultsChanged();
                if (data->matches == 1) select(0);
                status(data->matches > 1 ? "Several titles match this Steam ID. Choose the correct one." :
                       data->matches ? "Review the matching title before applying." :
                                       "No exact Steam match. Choose a title to use its shortcuts.");
            };
        }, {.bytes=80 * 1024 * 1024}))
        status("The catalog reader is busy. Try again.");
}

void CommandBrowser::select(int index)
{
    if (!data || index < 0 || index >= data->source.games.size()) return;
    const auto &game = data->source.games.at(index);
    choice = index;
    unbound = int(game.warnings.size());
    const auto labels = game.book.value("labels").toObject();
    const auto groups = game.book.value("categories").toObject();
    const auto values = game.book.value("values").toObject();
    QMap<QString, QString> missing;
    for (const auto &warning : game.warnings) {
        const auto item = warning.toMap();
        missing.insert(item.value("field").toString(), item.value("keys").toString());
    }
    rows.clear();
    for (auto it = groups.begin(); it != groups.end(); ++it) {
        const auto key = it.key();
        const auto color = "cmdColor:" + it.value().toString();
        rows << QVariantMap{{"name", labels.value(key).toString()}, {"category", labels.value(color).toString()},
                            {"color", values.value(color).toString()}, {"unbound", missing.contains(key)},
                            {"keys", missing.value(key, values.value(key).toString())}};
    }
    std::sort(rows.begin(), rows.end(), [](const QVariant &a, const QVariant &b) {
        const auto x = a.toMap(), y = b.toMap();
        for (const auto field : {"unbound", "category", "name", "keys"}) {
            if (x.value(field) == y.value(field)) continue;
            if (QLatin1String(field) == "unbound") return x.value(field).toBool();
            return x.value(field).toString() < y.value(field).toString();
        }
        return false;
    });
    emit selectionChanged();
    if (!busy)
        status(game.match ? "Review the matching title before applying." :
                            "This choice uses shortcuts from a different application ID.");
}

void CommandBrowser::apply(int profile, bool detach)
{
    if (busy) return;
    if (!current(profile)) return status("The profile changed. Close this window and reopen Commands.");
    if (detach && !original.isEmpty()) return publish(profile, {}, {});
    if (detach || !data || choice < 0) return;
    const auto book = data->source.games.at(choice).book;
    status("Saving the selected commands…", true);
    if (!jobs::submit(this, "crosspoint.commands", jobs::Lane::Write, jobs::Priority::Control,
          [this, profile, book, dir=desk->directory, demo=desk->sample](std::stop_token stop) {
              const auto revision = stop.stop_requested() ? QString{} :
                  demo ? QString::fromLatin1(QCryptographicHash::hash(
                      QJsonDocument(book).toJson(QJsonDocument::Compact), QCryptographicHash::Sha256).toHex()) :
                  crosspoint::saveCommands(dir, book);
              return [this, profile, book, revision] {
                  if (revision.isEmpty()) return status("Cannot save commands. Check available space and permissions.");
                  publish(profile, revision, book);
              };
          }, {.resource="crosspoint.files", .onFailure=[this] {
              status("Save interrupted. Check the command library.");
          }}))
        status("Saving is busy. Try again.");
}

void CommandBrowser::publish(int profile, const QString &revision, const QJsonObject &book)
{
    if (!current(profile)) return status("The profile changed. Reopen Commands and select the title again.");
    auto next = desk->state;
    auto links = next.value("commandSets").toObject();
    if (revision.isEmpty()) links.remove(application);
    else links.insert(application, revision);
    if (links.isEmpty()) next.remove("commandSets");
    else next.insert("commandSets", links);
    if (!desk->save(next)) return status("Cannot save the game profile. Reopen and retry.");
    const bool repaired = !revision.isEmpty() && revision == original &&
        desk->commandBooks.contains(revision) && desk->commandBooks.value(revision).isEmpty();
    if (!revision.isEmpty()) desk->commandBooks.insert(revision, book);
    if (!original.isEmpty() && !links.toVariantMap().values().contains(original))
        desk->commandBooks.remove(original);
    // Publish the catalog link once through the index. Reimporting a missing
    // file at the same revision repairs the data without changing that link.
    if (revision != original)
        emit desk->preferencesChanged();
    else if (repaired && desk->match(desk->names.indexOf(desk->active())) == application)
        desk->reportSaved(desk->active());
    status({});
    emit applied();
}
