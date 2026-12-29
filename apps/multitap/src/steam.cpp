module;
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSocketNotifier>
#include <QTime>
#include <QTimer>
#include <QUrl>
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <unistd.h>

module multitap.steam;
import :events_p;
import :client_p;
import :roster_p;
import :pads_p;
import multitap.local;
import multitap.gamepad;
import multitap.compatibility;

namespace multitap
{
namespace
{
constexpr int StreamStarted = 1100011, StreamStopped = 1100012, InviteFinished = 1100028,
              SettingsChanged = 1100029, PlayerJoined = 1100033;
constexpr int TickMs = 200, GroupWaitTicks = 12;

QString key(Id value)
{
    return QString::number(qulonglong(value));
}
bool isDesktop(Id game)
{
    return game && ((game >> 24) & 255) != 0;
}
Number appId(Id game)
{
    return isDesktop(game) ? 0 : Number(game & 0xffffff);
}

QString titleFor(const QString &root, Id game)
{
    if (!game) return "Start a game";
    if (isDesktop(game)) return "Non-Steam game";
    return local::title(root, QString::number(appId(game)));
}

void send(const QJsonObject &frame)
{
    const auto bytes = QJsonDocument(frame).toJson(QJsonDocument::Compact);
    std::fwrite(bytes.constData(), 1, bytes.size(), stdout);
    std::fputc('\n', stdout);
    std::fflush(stdout);
}

// Never forward native diagnostics, account names, identifiers or link data.
void trace(const char *event, int detail = -1)
{
    static const bool enabled = qEnvironmentVariableIntValue("MULTITAP_DIAGNOSTICS") == 1;
    if (enabled)
        send({{"diagnostic", event}, {"detail", detail}, {"time", QTime::currentTime().toString("HH:mm:ss.zzz")}});
}

template <typename T> T decode(const Callback &event)
{
    T result{};
    std::memcpy(&result, event.data, sizeof(T));
    return result;
}

class Host
{
    Client steam;
    Support support;
    bool demo, sharedHere = false, online = false;
    Id game = 0;
    Number group = 0;
    qint64 creationDeadline = 0;
    bool autoGroup, latePanel = false;
    QString title, notice;
    QElapsedTimer elapsed;
    QList<Connection> samples;
    QList<Seat> seats;
    QList<Number> stopped;
    struct Arrival { Player player; qint64 expires; };
    QList<Arrival> arrivals;
    QList<InputSettings> observedSettings;
    SteamOrder order;
    QJsonObject orderView;
    Number orderGroup = 0;
    int undoFrom = -1, undoTo = -1;
    QHash<Id, QString> names;
    QJsonArray directory, apiIssues;
    QJsonArray incoming;
    QHash<Id,QString> fresh;
    int scanned = 0, directorySize = 0, sent = 0;
    QTimer contacts, pages;
    int clock = 0, waiting = 0, serial = 0, lastCount = -1;
    bool changed = true, directoryChanged = true, reportedSeats = false;

    Controllers pads;
    bool canArm = false;
    qint64 armedUntil = 0;
    bool allowTemporary = false;
    QTimer demoTest;
    QString commandError;
    void error(QString why)
    {
        commandError = why;
        notice = why;
        changed = true;
    }
    QString token() { return QString::number(++serial); }

    // All client calls retain their original thread affinity. Limit the
    // work between event-loop turns so session commands can interleave.
    void refresh()
    {
        if (contacts.isActive()) return;
        const int count = demo ? 768 : steam.count();
        if (count < 0 || count > 20000) return;
        scanned = 0;
        directorySize = count;
        fresh.clear();
        incoming = {};
        readContacts();
    }

    void readContacts()
    {
        if (!online) return;
        static const QStringList samples{"Pip",   "Juniper", "Theo",   "Moth Arcade", "Kestrel", "Sunfish",
                                         "Kite",  "Robin",   "Álvaro", "Mira",        "Dax",     "Sora",
                                         "Penny", "Wren",    "Lou",    "Fern",        "Morgan",  "Jo",
                                         "Cass",  "Scout",   "Niko"};
        const int end = demo ? directorySize : std::min(scanned+64,directorySize);
        for (; scanned < end; ++scanned) {
            const int i = scanned;
            const Id id = demo ? Id(i + 1) : steam.at(i);
            if (!id || fresh.contains(id)) continue;
            QString name, alias;
            int state;
            if (demo) {
                name = i < samples.size() ? samples[i] : QString("Player %1").arg(i + 1, 3, 10, QChar('0'));
                alias = i == 2 ? "Teddy" : i == 767 ? "Last player" : "";
                state = i < 5 ? std::array{1, 2, 1, 1, 3}[i] : i % 4;
            } else {
                name = steam.name(id);
                alias = steam.alias(id);
                state = steam.state(id);
                state = state <= 0 ? 0 : steam.game(id) ? 2 : state >= 2 && state <= 4 ? 3 : 1;
            }
            fresh.insert(id, name);
            incoming.append(QJsonObject{{"id", key(id)}, {"name", name}, {"alias", alias}, {"presence", state}});
        }
        if (scanned<directorySize) return contacts.start(1);
        if (incoming != directory) {
            names = std::move(fresh);
            for (auto &seat : seats) {
                if (!seat.external || !names.contains(seat.player.user)) continue;
                seat.name = names.value(seat.player.user);
                changed = true;
            }
            directory = std::move(incoming);
            directoryChanged = true;
        }
        if (directoryChanged) {
            directoryChanged = false;
            sent = 0;
            pages.start(1);
        }
    }

    void sendPage()
    {
        if (!online) return;
        const int offset = sent;
        QJsonArray page;
        while (sent<directory.size() && sent-offset<64) page.append(directory.at(sent++));
        send({{"friends",page},{"owner",key(steam.self)},{"offset",offset},{"total",directory.size()}});
        if (sent<directory.size()) pages.start(1);
    }

    bool supported() const { return support.sessions && (!isDesktop(game) || support.desktop); }
    bool canOpenPanel() const { return online && !demo && support.sessions && support.overlay && appId(game); }
    bool canReadOrder() const { return online && !demo && !isDesktop(game) && steam.canReadOrder(); }

    void controllerOrder(const QJsonObject &request, bool move)
    {
        if (!canReadOrder() || request.value("game").toString() != key(game) || pads.selected) {
            orderView = {};
            return error("Check the active game and choose Separate to view controller order.");
        }
        const auto current = support.sessions && appId(game) ? steam.group(appId(game)) : 0;
        auto now = steam.order();
        if (orderGroup != current || !now.valid || now != order) undoFrom = undoTo = -1;
        QString message;
        if (move) {
            bool confirmed = false;
            const int from = request.value("from").toInt(-1);
            const int to = request.value("to").toInt(-1);
            const auto stamp = orderView.value("token").toString();
            const auto rows = orderView.value("rows").toArray();
            if (!current || !steam.canSwap()) message = "Steam cannot move controllers in this session.";
            else if (stamp.isEmpty() || stamp != request.value("token").toString() ||
                     current != orderGroup || !now.valid || order != now)
                message = "Controllers changed. Select a controller again.";
            else if (unsigned(from) >= now.devices.size() || unsigned(to) >= now.devices.size() ||
                     to >= rows.size() || rows.at(to).toObject().value("unassigned").toBool() ||
                     from == to || now.devices[from].controller < 0)
                message = "Select a controller and a different slot.";
            else {
                // Steam compares the same change counter in the swap. Never
                // replay a move against a replacement pad after a reconnect.
                const bool accepted = steam.swap(now.revision, from, to);
                if (accepted) {
                    pads.setTesting(false);
                    pads.takeBack();
                }
                now = steam.order();
                if (!accepted) message = "Steam declined the move. Check the current slots.";
                else if (!now.valid || now.devices[to] != order.devices[from] || now.devices[from] != order.devices[to])
                    message = "Steam hasn’t confirmed the new order. Check the slots before retrying.";
                else {
                    confirmed = true;
                    const bool undo = from == undoFrom && to == undoTo;
                    undoFrom = undo ? -1 : to;
                    undoTo = undo ? -1 : from;
                    message = undo ? "Steam restored the previous order." : "Steam confirmed the new order.";
                }
                if (!confirmed) undoFrom = undoTo = -1;
            }
            if (!confirmed) commandError = message;
        }
        if (!move && current == orderGroup && now == order && !orderView.isEmpty()) return;
        orderGroup = current;
        order = now;
        QJsonArray rows;
        int visible = 0;
        if (order.valid) {
            // Moving the highest pad into an empty lower slot must leave
            // the original slot available as a destination for Undo.
            int count = undoTo + 1;
            auto unassigned = order.types;
            for (int i = 0; i < int(order.devices.size()); ++i) {
                if (order.devices[i].controller < 0) continue;
                unassigned[order.devices[i].controller] = 0;
                ++visible;
                count = std::max({count, 4, i + 1});
            }
            for (int i = 0; i < count; ++i) {
                const auto &slot = order.devices[i];
                rows.append(QJsonObject{{"number", slot.controller + 1},
                                        {"type", slot.controller < 0 ? 0 : order.types[slot.controller]}});
            }
            for (int i = 0; i < int(unassigned.size()); ++i)
                if (unassigned[i])
                    rows.append(QJsonObject{{"number", i + 1}, {"type", unassigned[i]}, {"unassigned", true}});
        } else message = "Steam’s controller list is changing. Waiting for a stable order.";
        orderView = {{"token", token()}, {"rows", rows}, {"visible", visible}, {"connected", order.connected},
                     {"groupReady", bool(current)}, {"movable", order.valid && current && steam.canSwap()},
                     {"message", message}};
        if (undoFrom >= 0 && steam.canSwap()) {
            orderView.insert("undoFrom", undoFrom);
            orderView.insert("undoTo", undoTo);
        }
        changed = true;
    }

    void report()
    {
        if (online && !game && canArm) {
            if (armedUntil && elapsed.elapsed() >= armedUntil) {
                armedUntil = 0;
                notice = "Controller sharing expired before launch.";
                changed = true;
            }
            pads.state = {{"canArm", true}, {"armed", armedUntil != 0}, {"enabled", false},
                          {"canArmLive", Controllers::canCreatePad()}, {"allowTemporary", armedUntil && allowTemporary},
                          {"title", "Next Steam game"}};
        }
        if (pads.update(demo, appId(game), seats)) changed = true;
        if (demo && !pads.test.isValid()) demoTest.stop();
        if (!changed) return;
        if (reportedSeats && seats.isEmpty()) trace("roster-cleared");
        reportedSeats = !seats.isEmpty();
        QJsonArray guests;
        QString link;
        bool reserved = false;
        for (const auto &s : seats) {
            if (s.link()) {
                reserved = true;
                link = s.url;
                continue;
            }
            guests.append(QJsonObject{{"id", key(s.player.user)},
                                      {"name", s.name},
                                      {"token", s.token},
                                      {"mask", s.inputs.observed & ~s.inputs.unknown},
                                      {"requested", s.inputs.requested},
                                      {"awaiting", s.inputs.awaiting},
                                      {"unknown", s.inputs.unknown},
                                      {"pending", !s.stream},
                                      {"external", s.external},
                                      {"url", s.url},
                                      {"submitted", s.submitted}});
        }
        auto issues = apiIssues;
        if (pads.state.contains("issue")) {
            const auto build = pads.state.value("build").toString("Proton");
            const auto api = pads.liveIssue.isEmpty() ? build + " · Steam Input" : QStringLiteral("Live pad · Steam Input");
            issues.append(QJsonObject{{"feature", "Shared controller"}, {"api", api}, {"reason", pads.state.value("issue")}});
        }
        send({{"game", key(game)},
              {"owner", key(steam.self)},
              {"title", title},
              {"ready", online && game != 0 && supported()},
              {"sessions", support.sessions},
              {"steamPanel", canOpenPanel()},
              {"canOrder", canReadOrder()},
              {"steamOrder", orderView},
              {"apiIssues", issues},
              {"desktopSharing", support.desktop},
              {"devices", support.devices},
              {"desktop", isDesktop(game)},
              {"players", guests},
              {"gamepad", pads.state},
              {"link", link},
              {"reserved", reserved},
              {"message", notice},
              {"retryable", steam.retryable},
              {"connected", online}});
        changed = false;
        notice.clear();
    }

    void closeSeat(const Seat &s)
    {
        if (demo) {
            samples.removeIf([&](const auto &c) { return c.stream.session == s.stream; });
        } else if (online && s.player.guest && steam.group(appId(game)) == s.player.group) {
            if (s.stream) {
                const auto live = steam.sessions(group);
                if (std::ranges::none_of(live, [&](auto &c) { return s.matches(c); })) return;
                steam.stop(s.stream);
                stopped.append(s.stream);
            }
            if (!s.external) steam.cancel(s.player);
            if (support.publish) steam.publish(group);
        }
        changed = true;
    }

    void finish(bool leaving = true)
    {
        for (const auto &s : seats)
            if (!s.external) closeSeat(s);
        seats.removeIf([leaving](const Seat &s) { return leaving || !s.external; });
        if (!leaving && !seats.isEmpty()) pads.stopSharing();
        idle();
    }

    void idle(bool confirmed = true)
    {
        changed = true;
        if (!seats.isEmpty()) return;
        armedUntil = 0;
        if (confirmed) pads.stopSharing();
        else pads.takeBack();
        if (online && sharedHere) steam.desktop(false);
        sharedHere = false;
        group = 0;
        waiting = 0;
        lastCount = -1;
    }

    void requestGroup(Number app, bool late = true)
    {
        // An invitation can arrive before Steam publishes the launch request.
        // Wait for the same group, including across cancellation and retry.
        if (elapsed.elapsed() < creationDeadline) return;
        latePanel = app && late;
        trace(app ? "game-group-requested" : "desktop-group-requested");
        if (!steam.create(app))
            trace("group-request-declined");
        else if (app)
            creationDeadline = elapsed.elapsed() + TickMs * GroupWaitTicks;
    }

    void prepareGroup(bool attaching)
    {
        creationDeadline = 0;
        latePanel = false;
        const auto app = appId(game);
        if (!autoGroup || demo || !app || !support.sessions || !support.create) return;
        // The overlay remembers its first lookup, even when hidden. Prepare
        // the app's empty group before doing title or directory I/O. Leave
        // group and seats alone until an invitation actually needs them.
        if (steam.group(app)) {
            trace("panel-group-reused");
            return;
        }
        requestGroup(app, attaching);
    }

    void openPanel(const QString &expectedGame)
    {
        if (expectedGame != key(game) || !canOpenPanel())
            return error("The Steam panel is unavailable for this game.");
        const auto app = appId(game);
        if (!steam.group(app)) {
            if (!support.create) return error("Open Remote Play Together in Steam first.");
            requestGroup(app);
            if (elapsed.elapsed() >= creationDeadline)
                return error("Steam could not create a Remote Play group.");
            if (!steam.group(app)) return error("Steam is preparing the panel. Try again in a moment.");
        }
        creationDeadline = 0;
        trace("panel-requested");
        steam.show(app);
        if (latePanel) {
            latePanel = false;
            changed = true;
            notice = autoGroup ? QStringLiteral("If Steam shows “Leave Stream”, restart the game with Multitap open.")
                               : QStringLiteral("If Steam shows “Leave Stream”, turn on Auto-create group in Settings and restart the game.");
        }
    }

    void invite(Id id)
    {
        if (!supported()) {
            error("This Steam client can’t manage invitations for this game.");
            return;
        }
        if (!online || !game || (id != GuestLink && !names.contains(id))) {
            error("This friend or game is no longer available.");
            return;
        }
        for (const auto &s : seats)
            if (id == GuestLink ? s.link() : s.player.user == id) return;
        if (!demo && seats.isEmpty()) {
            const Number app = appId(game);
            group = steam.group(app);
            if (isDesktop(game) && !steam.desktop()) {
                steam.desktop(true);
                sharedHere = true;
            }
            if (!group && !support.create && (!app || !support.overlay)) {
                idle();
                error("Open Remote Play Together in Steam first.");
                return;
            }
            if (!group && support.create) {
                requestGroup(app);
            } else if (group) {
                creationDeadline = 0;
                trace("group-reused");
            }
        }
        seats.append({Player{id}, names.value(id, "Guest"), token()});
        changed = true;
        if (demo) {
            group = 1;
            auto &seat = seats.last();
            seat.player.guest = serial;
            seat.player.group = group;
            // Reproduce Steam's early reservation before the URL arrives.
            const Stream reserved{Number(serial), seat.player};
            simulate(StreamStarted, reserved);
            InviteResult reply{seat.player, 1, game, {}};
            std::snprintf(reply.url, sizeof reply.url, "play.invalid/room/%d", serial);
            simulate(InviteFinished, reply);
        }
    }

    // Wait for a real group and slot. Never substitute a guessed guest number.
    void flush()
    {
        // sync() already checked the group. Only poll for a slot or an
        // invitation deadline while a request is actually outstanding.
        if (std::ranges::none_of(seats, [](const Seat &s) { return !s.stream && s.url.isEmpty(); })) return;
        const Number app = appId(game);
        const auto actual = steam.group(app);
        if (group && actual != group) {
            seats.clear();
            idle();
            trace("group-changed");
            error("The Steam session changed. Check sharing in Steam.");
            return;
        }
        if (!actual) {
            // Give Steam time to publish the game-specific group. Opening
            // the overlay too early can cache an empty group for its PID.
            if (++waiting == (support.create ? GroupWaitTicks : 1) && app && support.overlay) {
                trace("overlay-requested");
                steam.show(app);
            }
            if (waiting > 50) {
                finish();
                error("Steam could not create a Remote Play group.");
            }
            return;
        }
        if (!group) trace("group-ready");
        creationDeadline = 0;
        group = actual;
        for (auto it = seats.begin(); it != seats.end();) {
            if (it->player.guest && it->url.isEmpty() && !it->stream &&
                elapsed.elapsed() - it->submittedAt >= 30000) {
                closeSeat(*it);
                it = seats.erase(it);
                error("Steam did not confirm the invitation in time.");
                continue;
            }
            if (it->player.guest) {
                ++it;
                continue;
            }
            const Number slot = steam.available();
            const bool busy =
                std::any_of(seats.begin(), seats.end(), [&](auto &s) { return s.player.guest == slot; });
            it->player.group = group;
            it->player.guest = slot;
            it->submittedAt = elapsed.elapsed();
            if (!slot || busy || !steam.invite(it->player, app)) {
                it = seats.erase(it);
                error(!slot || busy ? "Steam has no free guest slot." : "Steam declined the invitation.");
            } else {
                trace("invite-created");
                ++it;
            }
        }
        if (seats.isEmpty()) idle();
    }

    void result(const InviteResult &reply)
    {
        for (int i = 0; i < seats.size(); ++i) {
            auto &s = seats[i];
            if (s.stream || !s.player.guest || !samePlayer(s.player, reply.player)) continue;
            if (!s.url.isEmpty()) return;
            if (reply.game && appId(reply.game) != appId(game)) {
                trace("result-game-mismatch");
                return;
            }
            const auto length = strnlen(reply.url, sizeof reply.url);
            auto url = QByteArray(reply.url, length);
            if (!url.contains("://")) url.prepend("https://");
            const auto parsed = QUrl::fromEncoded(url, QUrl::StrictMode);
            const auto host = parsed.host().toLower();
            const bool allowed =
                demo ? host == "play.invalid"
                     : (host == "s.team" || host == "steamcommunity.com" || host == "store.steampowered.com");
            if (reply.result != 1 || length == sizeof reply.url || !parsed.isValid() ||
                parsed.scheme() != "https" || !parsed.userInfo().isEmpty() || parsed.port() != -1 ||
                !allowed) {
                trace("invalid-invite", reply.result);
                closeSeat(s);
                seats.removeAt(i);
                idle();
                error("Steam did not return a usable invitation.");
                return;
            }
            s.url = QString::fromLatin1(parsed.toEncoded());
            trace("link-ready");
            if (!s.link()) {
                s.submitted = demo || steam.deliver(s.player.user, s.url);
                trace(s.submitted ? "chat-submitted" : "chat-rejected");
                if (!s.submitted)
                    error("Steam chat declined the invite. Open the pending socket to copy the link.");
            }
            if (!demo && support.publish) steam.publish(group);
            changed = true;
            return;
        }
        trace("unmatched-invite");
    }

    void callback(const Callback &event)
    {
        if (event.kind == InviteFinished && event.bytes == sizeof(InviteResult)) {
            if (seats.isEmpty()) return;
            trace("invite-result");
            result(decode<InviteResult>(event));
        } else if (event.kind == SettingsChanged && event.bytes == sizeof(InputSettings)) {
            const auto inputs = decode<InputSettings>(event);
            if (inputs.controller > 1 || inputs.keyboard > 1 || inputs.mouse > 1) return;
            trace("settings-notified");
            for (auto &seat : seats) {
                if (!seat.stream || !samePlayer(seat.player, inputs.player)) continue;
                seat.inputs.settings(inputs);
                trace("settings-observed", seat.inputs.observed);
                changed = true;
                return;
            }
            // An overlay join and the initial settings can be in either
            // order in one batch. Never reuse a grant from an earlier poll.
            if (!demo) observedSettings.append(inputs);
        } else if (event.kind == PlayerJoined && event.bytes == sizeof(Joined)) {
            const auto joined = decode<Joined>(event);
            trace("join-notified");
            for (auto &seat : seats) {
                if (!seat.accepts(joined.player)) continue;
                if (seat.stream) return;
                seat.joined = joined.player;
                trace("join-matched");
                return;
            }
            if (!demo && appId(game) && joined.player.guest && joined.player.group)
                arrivals.append(Arrival{joined.player, elapsed.elapsed() + 3000});
        } else if ((event.kind == StreamStarted || event.kind == StreamStopped) &&
                   event.bytes >= int(sizeof(Stream))) {
            const auto stream = decode<Stream>(event);
            if (!demo && stream.session && event.kind == StreamStopped) {
                stopped.append(stream.session);
                arrivals.removeIf([&](auto &a) { return samePlayer(a.player, stream.player); });
            }
            if (!stream.session || !group || stream.player.group != group) return;
            if (!demo && stream.player.user == steam.self) {
                if (event.kind == StreamStopped) {
                    trace("host-stopped");
                    seats.clear();
                    idle();
                }
                return;
            }
            for (int i = 0; i < seats.size(); ++i) {
                auto &seat = seats[i];
                if (!seat.accepts(stream.player)) continue;
                if (event.kind == StreamStopped && seat.stopped(stream)) {
                    seats.removeAt(i);
                    trace("stream-stopped");
                    idle();
                } else if (event.kind == StreamStarted && !seat.stream) {
                    seat.reservation = stream.session;
                    trace("stream-reserved");
                }
                break;
            }
        } else if (event.kind == InviteFinished || event.kind == PlayerJoined ||
                   event.kind == SettingsChanged) {
            trace("callback-size-mismatch", event.kind);
        }
    }

    template <typename T> void simulate(int kind, const T &data)
    {
        callback({0, kind, reinterpret_cast<const char *>(&data), sizeof data});
    }

    void requestInput(Seat &seat, int device, bool enabled)
    {
        if (!(support.devices & (1 << device))) return;
        seat.inputs.request(device, enabled, elapsed.elapsed());
        trace(enabled ? "request-on" : "request-off", device);
        if (!demo) {
            steam.input(seat.player, device, enabled);
        } else {
            const auto mask = seat.inputs.requested;
            simulate(SettingsChanged,
                     InputSettings{seat.player, bool(mask & 2), bool(mask & 4), bool(mask & 1)});
        }
        changed = true;
    }

    // Steam's panel can invite independently. Require a round-trip mapping
    // in this game's group and a display or matching join, just as for a link.
    // Existing Steam permissions belong to the host. Never reset them here.
    void discover(Number observed, const QList<Connection> &live)
    {
        for (const auto &connection : live) {
            const auto &[session, player] = connection.stream;
            if (!session || stopped.contains(session) || !player.guest || !player.user ||
                player.user == steam.self || player.group != observed) continue;
            const bool joined = arrivals.removeIf([&](auto &a) { return samePlayer(a.player, player); }) > 0;
            if (!connection.displaying && (!joined || player.user == GuestLink)) continue;
            if (std::ranges::any_of(seats, [&](const Seat &seat) {
                return seat.player.guest == player.guest || seat.stream == session || seat.reservation == session;
            })) continue;
            group = observed;
            Seat seat{player, names.value(player.user, "Guest " + QString::number(player.guest)), token(), session};
            seat.external = true;
            for (const auto &event : observedSettings)
                if (samePlayer(player, event.player)) seat.inputs.settings(event);
            seats.append(seat);
            changed = true;
            trace("steam-guest-connected");
        }
    }

    // The same snapshot gates presentation and commands.
    void reconcile(const QList<Connection> &live)
    {
        if (lastCount != live.size()) {
            lastCount = live.size();
            trace("mapped-sessions", lastCount);
        }
        QList<Id> linkUsers;
        for (auto it = seats.begin(); it != seats.end();) {
            auto &seat = *it;
            const auto found = std::ranges::find_if(live, [&](const auto &c) { return seat.matches(c); });
            if (found == live.end()) {
                if (seat.stream) {
                    trace("session-gone");
                    it = seats.erase(it);
                    // A brief empty roster is not an explicit stream stop.
                    // Drop permissions immediately and preserve the mode.
                    idle(false);
                    continue;
                }
            } else if (!seat.stream) {
                const bool fromLink = seat.link();
                seat.connect(found->stream, token());
                if (fromLink) {
                    seat.name = names.value(seat.player.user, "Guest " + QString::number(seat.player.guest));
                    if (seat.player.user && seat.player.user != GuestLink) linkUsers.append(seat.player.user);
                }
                trace(fromLink ? "link-connected" : "friend-connected");
                for (int d = 0; d < 3; ++d) requestInput(seat, d, false);
                changed = true;
                if (support.devices != 7) error("Check unavailable input controls in Steam.");
                if (!demo && support.publish) steam.publish(group);
            } else {
                seat.player = found->stream.player;
                if (seat.inputs.expire(elapsed.elapsed())) {
                    trace("settings-timeout");
                    error("Input unconfirmed. Check permissions in Steam.");
                }
            }
            ++it;
        }
        // If the same person used a separate guest link, retire their unused
        // direct invitation. Never transfer its stream ID or controls.
        for (int i = seats.size() - 1; i >= 0 && !linkUsers.isEmpty(); --i) {
            const auto &s = seats.at(i);
            if (!s.stream && linkUsers.contains(s.player.user)) {
                closeSeat(s);
                seats.removeAt(i);
                trace("unused-invite-retired");
            }
        }
    }

    void simulateJoin(Player player, Id user = 0)
    {
        if (player.user == GuestLink) player.user = user;
        const Stream active{Number(++serial), player};
        simulate(PlayerJoined, Joined{{}, player});
        samples.append({active, true});
        reconcile(samples);
    }

    void updateGame(Id id)
    {
        if (id == game && !title.isEmpty()) return;
        // Consume the request on the first launch, including a different
        // title. Never persist consent across a helper or Steam restart.
        const bool armed = armedUntil > elapsed.elapsed();
        const bool temporary = armed && allowTemporary;
        allowTemporary = false;
        if (!seats.isEmpty()) trace(id ? "game-changed" : "game-stopped");
        finish();
        pads.clear();
        order = {};
        orderView = {};
        undoFrom = undoTo = -1;
        stopped.clear();
        arrivals.clear();
        game = id;
        pads.selectGame(appId(game), Client::controllerEndpoint(appId(game)));
        prepareGroup(title.isEmpty());
        canArm = !demo && !game && support.sessions;
        if (armed) {
            if (!appId(game)) notice = "Start a Steam game to share controllers.";
            else if (!temporary) pads.awaitAdapter();
            else if (auto why = pads.startLive(pad::Worker::Virtual, true); !why.isEmpty()) notice = why;
        }
        title = demo ? (isDesktop(game) ? "Moon Rally" : "Sky Circuit") : titleFor(steam.root, game);
    }

  public:
    Host(bool sample, bool automatic) : demo(sample), autoGroup(automatic)
    {
        contacts.setSingleShot(true);
        pages.setSingleShot(true);
        QObject::connect(&contacts,&QTimer::timeout,[this] { readContacts(); });
        QObject::connect(&pages,&QTimer::timeout,[this] { sendPage(); });
    }
    ~Host()
    {
        if (online && !demo && !seats.isEmpty() && steam.signedIn()) finish();
    }

    bool start(int guests, bool desktop)
    {
        elapsed.start();
        online = demo || steam.open();
        if (!demo) {
            for (const auto &issue : steam.issues())
                apiIssues.append(QJsonObject{{"feature", issue.feature}, {"api", issue.api}, {"reason", issue.reason}});
        }
        if (!online) {
            title = "Steam offline";
            error(steam.problem);
            report();
            return false;
        }
        support = demo ? Support::full() : steam.support;
        // A departing Steam can still open a pipe. Wait for the first
        // successful live tick before advertising the directory or game.
        if (!demo) return true;
        QObject::connect(&demoTest, &QTimer::timeout, [&] { report(); });
        refresh();
        updateGame(desktop ? 0x0102000000ULL : 42);
        for (int i = 0; i < guests; ++i) {
            const Id id = 1 + (9 + i) % 768;
            group = 1;
            const Player player{id, Number(i + 1), group};
            seats.append({player, names[id], token(), Number(i + 1)});
            samples.append({{Number(i + 1), player}, true});
            const int mask = std::array{1, 6, 0}[i % 3];
            seats.last().inputs = {mask, mask, 0, 0};
        }
        report();
        return true;
    }

    bool sync(bool command)
    {
        if (!online) return false;
        if (demo) return true;
        if (!steam.signedIn()) {
            online = false;
            apiIssues = {};
            seats.clear();
            pads.clear();
            game = 0;
            title = "Steam offline";
            trace("client-lost");
            error("Steam disconnected. Check sharing in Steam, then retry.");
            report();
            QCoreApplication::quit();
            return false;
        }
        if (command || clock % 5 == 0 || !seats.isEmpty() || (support.sessions && support.create))
            updateGame(steam.game(steam.self));
        if (pads.bridge.instanceEnded()) {
            // A second game can have the same AppID, Steam group and even
            // identical controller numbers. No prior selection survives.
            pads.clear();
            order = {};
            orderView = {};
            undoFrom = undoTo = -1;
            changed = true;
        }
        if (group && steam.group(appId(game)) != group) {
            arrivals.clear();
            seats.clear();
            idle();
            trace("group-changed");
            error("The Steam session changed. Check sharing in Steam.");
        }
        observedSettings.clear();
        arrivals.removeIf([&](const Arrival &a) { return a.expires <= elapsed.elapsed(); });
        steam.drain([&](const Callback &c) { callback(c); });
        Number observed = group;
        if (!observed && support.sessions && appId(game) &&
            (command || clock % 5 == 0 || !arrivals.isEmpty() || !observedSettings.isEmpty())) {
            if (steam.hasSessions()) observed = steam.group(appId(game));
            else stopped.clear();
        }
        if (observed) {
            const auto live = steam.sessions(observed);
            stopped.removeIf([&](Number id) {
                return std::ranges::none_of(live, [id](auto &c) { return c.stream.session == id; });
            });
            if (appId(game)) discover(observed, live);
            if (group && !seats.isEmpty()) reconcile(live);
        }
        return true;
    }

    void tick()
    {
        const auto started = elapsed.elapsed();
        if (!sync(false)) return;
        if (!clock) refresh();
        flush();
        const auto checked = elapsed.elapsed();
        if (!seats.isEmpty() && checked - started >= 17) trace("session-check-ms", checked - started);
        if (++clock % 75 == 0) {
            refresh();
            const auto duration = elapsed.elapsed() - checked;
            if (!seats.isEmpty() && duration >= 17) trace("directory-refresh-ms", duration);
        }
        if (clock % 5 == 0 && !changed) send({{"heartbeat", true}});
        report();
    }

    void command(const QJsonObject &request)
    {
        commandError.clear();
        apply(request);
        // Write the snapshot before the acknowledgement, including when
        // a callback produced an update during the command.
        if (request.contains("request"))
            send({{"reply", request.value("request")}, {"error", commandError}});
    }

    void apply(const QJsonObject &request)
    {
        const auto action = request.value("action").toString();
        if (action == "auto-group") {
            // Changing the preference never creates or tears down a running group.
            autoGroup = request.value("enabled").toBool();
            return;
        }
        const auto target = request.value("target").toString();
        if (!sync(true)) return;
        if (action == "handoff") {
            if (request.value("game").toString() != key(game) ||
                !pads.handoff(request.value("slot").toInt(-1), request.value("generation").toInt(),
                              request.value("primary").toInt(), request.value("instance").toString()))
                error("Controller or permission changed. Check the current order.");
            else changed = true;
            report();
            return;
        }
        if (action == "order" || action == "swap") {
            controllerOrder(request, action == "swap");
            report();
            return;
        }
        if (action == "share" || action == "test-pads") {
            if (request.value("game").toString() != key(game))
                error("Game changed. Check status.");
            else if (action == "share" && request.value("next").toBool()) {
                if (!canArm || game) error("Start with Steam idle.");
                else if (request.value("live").toBool() && !Controllers::canCreatePad())
                    error("Temporary gamepad unavailable. Check /dev/uinput access.");
                else {
                    allowTemporary = request.value("live").toBool();
                    armedUntil = elapsed.elapsed() + 300000;
                    changed = true;
                }
            } else if (action == "share" && !game && !request.value("enabled").toBool()) {
                armedUntil = 0;
                changed = true;
            } else if (!game) error("Start a game first.");
            else if (action == "share" && (request.value("live").toBool() || request.value("attach").toBool())) {
                if (demo || !appId(game))
                    error("Choose a Steam game first.");
                else if (request.value("attach").toBool() && game != pad::trialApp)
                    error("The debugger experiment is unavailable for this game.");
                else if (const auto why = pads.startLive(request.value("attach").toBool() ? pad::Worker::First : pad::Worker::Virtual); !why.isEmpty())
                    error(why);
                else changed = true;
            } else if (action == "test-pads" && request.value("enabled").toBool() &&
                       !demo && appId(game) && pads.state.value("canCheck").toBool()) {
                if (const auto why = pads.startLive(pad::Worker::Check); !why.isEmpty()) error(why);
                else {
                    pads.setTesting(true);
                    changed = true;
                }
            } else if (request.value("enabled").toBool() && !pads.state.value("detected").toBool())
                error("No controller adapter detected. Focus the game and check its launch options.");
            else {
                if (action == "test-pads") {
                    pads.setTesting(request.value("enabled").toBool());
                    if (demo && pads.test.isValid()) demoTest.start(200);
                } else if (request.value("enabled").toBool()) pads.share();
                else pads.stopSharing();
                changed = true;
            }
            report();
            return;
        }
        if (request.contains("request")) {
            if (request.value("game").toString() != key(game)) return error("Game changed. Check status.");
            if (action == "input" || action == "remove" || action == "join" || action == "pad") {
                const auto seat = std::ranges::find(seats, target, &Seat::token);
                if (seat == seats.end() || seat->link()) return error("Expired guest reference.");
                if (action == "pad") {
                    if (!demo || !Controllers::simulate(*seat, request))
                        return error("A demo guest with gamepad permission is required.");
                    report();
                    return;
                }
                if (action == "input" && !seat->stream) return error("Guest has not joined.");
                if (action == "join" && seat->stream) return error("Guest has already joined.");
            }
            if (action == "guest" || action == "join" || action == "invite") {
                if (!demo) return error("Simulation requires a demo window.");
                if (action == "guest") {
                    if (seats.size() >= 768) return error("Demo is full.");
                    group = 1;
                    const Player player{GuestLink, Number(++serial), group};
                    seats.append({player, "Guest", token()});
                    simulateJoin(player);
                    report();
                    return;
                }
                if (action == "invite") {
                    if (std::ranges::any_of(seats, [&](const Seat &s) { return s.player.user == target.toULongLong(); }))
                        return error("This friend already has a socket.");
                }
            }
        }
        if (action == "panel") {
            openPanel(request.value("game").toString());
            report();
            return;
        }
        if (action == "end") {
            trace("end-requested");
            finish(false);
        }
        if (action == "invite" || action == "link") {
            if (request.value("game").toString() != key(game) ||
                (isDesktop(game) && !request.value("desktop").toBool()))
                error("Game changed. Check what you’re sharing and try again.");
            else
                invite(action == "link" ? GuestLink : target.toULongLong());
        }
        for (int i = 0; i < seats.size(); ++i) {
            auto &s = seats[i];
            if (s.token != target) continue;
            if (action == "remove") {
                closeSeat(s);
                seats.removeAt(i);
                idle();
            } else if (action == "join" && demo && !s.stream) {
                simulateJoin(s.player);
            } else if (action == "input" && s.stream) {
                const auto device = request.value("device").toInt(-1);
                if (device < 0 || device >= 3) break;
                if (!(support.devices & (1 << device))) {
                    error("Manage this input in Steam.");
                    break;
                }
                const bool enabled = request.value("enabled").toBool();
                requestInput(s, device, enabled);
            }
            break;
        }
        if (action == "revoke" || (action == "arrive" && demo)) {
            for (int i = 0; i < seats.size(); ++i) {
                auto &s = seats[i];
                if (!s.link()) continue;
                if (action == "arrive") {
                    simulateJoin(s.player, request.value("user").toString().toULongLong());
                } else {
                    closeSeat(s);
                    seats.removeAt(i);
                    idle();
                }
                break;
            }
        }
        report();
    }
};
}

int run(bool demo, int guests, bool check, bool desktop, bool autoGroup)
{
    if (check) {
        Client steam;
        if (demo) {
            std::puts("Disconnected demo");
            return 0;
        }
        const bool connected = steam.open();
        for (const auto &issue : steam.issues())
            std::printf("%s: %s (%s)\n", qPrintable(issue.feature), qPrintable(issue.api), qPrintable(issue.reason));
        if (!connected) {
            std::fprintf(stderr, "%s\n", qPrintable(steam.problem));
            return 1;
        }
        const auto &s = steam.support;
        std::printf("Steam friends connected. Sessions %d, desktop %d, group creation %d, overlay %d, "
                    "group updates %d, gamepad %d, keyboard %d, mouse %d, controller order %d, swap %d.\n",
                    s.sessions, s.desktop, s.create, s.overlay, s.publish,
                    bool(s.devices & 1), bool(s.devices & 2), bool(s.devices & 4), steam.canReadOrder(), steam.canSwap());
        if (const auto order = steam.order(); order.valid) {
            const auto assigned = std::ranges::count_if(order.devices, [](auto &slot) { return slot.controller >= 0; });
            const auto identified = std::ranges::count_if(order.types, [](int type) { return type != 0; });
            std::printf("Steam controllers: connected %d, identified %d, assigned %d.\n",
                        order.connected, int(identified), int(assigned));
        }
        return 0;
    }
    Host host(demo, autoGroup);
    if (!host.start(guests, desktop)) return 1;
    QTimer timer;
    timer.setInterval(TickMs);
    if (!demo) {
        QObject::connect(&timer, &QTimer::timeout, [&] { host.tick(); });
        timer.start();
    }
    QSocketNotifier input(STDIN_FILENO, QSocketNotifier::Read);
    QByteArray buffer;
    QObject::connect(&input, &QSocketNotifier::activated, [&] {
        char chunk[4096];
        auto n = ::read(STDIN_FILENO, chunk, sizeof chunk);
        if (n <= 0) {
            QCoreApplication::quit();
            return;
        }
        buffer.append(chunk, n);
        int end;
        while ((end = buffer.indexOf('\n')) >= 0) {
            host.command(QJsonDocument::fromJson(buffer.first(end)).object());
            buffer.remove(0, end + 1);
        }
        if (buffer.size() > 8192) QCoreApplication::quit();
    });
    return QCoreApplication::exec();
}
}
