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
    bool latePanel = false;
    QString title, notice;
    QElapsedTimer elapsed;
    QList<Connection> samples;
    QList<Seat> seats;
    QHash<Id, QString> names;
    QJsonArray directory, apiIssues;
    int clock = 0, waiting = 0, serial = 0, lastCount = -1;
    bool changed = true, directoryChanged = true, reportedSeats = false;

    Controllers pads;
    QString commandError;
    void error(QString why)
    {
        commandError = why;
        notice = why;
        changed = true;
    }
    QString token() { return QString::number(++serial); }

    void refresh()
    {
        QJsonArray list;
        QHash<Id, QString> fresh;
        const int count = demo ? 768 : steam.count();
        if (count < 0 || count > 20000) return;
        static const QStringList samples{"Pip",   "Juniper", "Theo",   "Moth Arcade", "Kestrel", "Sunfish",
                                         "Kite",  "Robin",   "Álvaro", "Mira",        "Dax",     "Sora",
                                         "Penny", "Wren",    "Lou",    "Fern",        "Morgan",  "Jo",
                                         "Cass",  "Scout",   "Niko"};
        for (int i = 0; i < count; ++i) {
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
            list.append(QJsonObject{{"id", key(id)}, {"name", name}, {"alias", alias}, {"presence", state}});
        }
        if (list != directory) {
            names = std::move(fresh);
            directory = list;
            directoryChanged = true;
        }
    }

    bool supported() const { return support.sessions && (!isDesktop(game) || support.desktop); }
    bool canOpenPanel() const { return online && !demo && support.sessions && support.overlay && appId(game); }

    void report()
    {
        if (pads.update(demo, appId(game), seats)) changed = true;
        if (directoryChanged && online) {
            send({{"friends", directory}, {"owner", key(steam.self)}});
            directoryChanged = false;
        }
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
                                      {"url", s.url},
                                      {"submitted", s.submitted}});
        }
        auto issues = apiIssues;
        if (pads.state.contains("issue"))
            issues.append(QJsonObject{{"feature", "Shared controller"}, {"api", "Proton · Steam Input"},
                                      {"reason", pads.state.value("issue")}});
        send({{"game", key(game)},
              {"title", title},
              {"ready", online && game != 0 && supported()},
              {"sessions", support.sessions},
              {"steamPanel", canOpenPanel()},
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
            }
            steam.cancel(s.player);
            if (support.publish) steam.publish(group);
        }
        changed = true;
    }

    void finish()
    {
        for (const auto &s : seats) closeSeat(s);
        seats.clear();
        idle();
    }

    void idle()
    {
        changed = true;
        if (!seats.isEmpty()) return;
        pads.stopSharing();
        if (online && sharedHere) steam.desktop(false);
        sharedHere = false;
        group = 0;
        waiting = 0;
        lastCount = -1;
    }

    void requestGroup(Number app)
    {
        // An invitation can arrive before Steam publishes the launch request.
        // Wait for the same group, including across cancellation and retry.
        if (elapsed.elapsed() < creationDeadline) return;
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
        if (demo || !app || !support.sessions || !support.create) return;
        // The overlay remembers its first lookup, even when hidden. Prepare
        // the app's empty group before doing title or directory I/O. Leave
        // group and seats alone until an invitation actually needs them.
        if (steam.group(app)) {
            trace("panel-group-reused");
            return;
        }
        latePanel = attaching;
        requestGroup(app);
    }

    void openPanel(const QString &expectedGame)
    {
        if (expectedGame != key(game) || !canOpenPanel())
            return error("The Steam panel is unavailable for this game.");
        const auto app = appId(game);
        if (!steam.group(app)) {
            if (!support.create) return error("Open Remote Play Together in Steam first.");
            if (elapsed.elapsed() < creationDeadline)
                return error("Steam is preparing the panel. Try again in a moment.");
            return error("No Steam group for this game. Restart the game with Multitap open.");
        }
        creationDeadline = 0;
        trace("panel-requested");
        steam.show(app);
        if (latePanel) {
            latePanel = false;
            changed = true;
            notice = QStringLiteral("If Steam shows “Leave Stream” instead of host controls, restart the game with Multitap open.");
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
        if (seats.isEmpty()) return;
        if (event.kind == InviteFinished && event.bytes == sizeof(InviteResult)) {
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
            }
        } else if (event.kind == PlayerJoined && event.bytes == sizeof(Joined)) {
            const auto joined = decode<Joined>(event);
            trace("join-notified");
            for (auto &seat : seats) {
                if (seat.stream || !seat.accepts(joined.player)) continue;
                seat.joined = joined.player;
                trace("join-matched");
            }
        } else if ((event.kind == StreamStarted || event.kind == StreamStopped) &&
                   event.bytes >= int(sizeof(Stream))) {
            const auto stream = decode<Stream>(event);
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

    // The same snapshot gates presentation and commands. Never adopt a
    // session owned by a different group or an unreserved slot.
    void reconcile(const QList<Connection> &live)
    {
        if (lastCount != live.size()) {
            lastCount = live.size();
            trace("mapped-sessions", lastCount);
        }
        QList<Id> arrivals;
        for (auto it = seats.begin(); it != seats.end();) {
            auto &seat = *it;
            const auto found = std::ranges::find_if(live, [&](const auto &c) { return seat.matches(c); });
            if (found == live.end()) {
                if (seat.stream) {
                    trace("session-gone");
                    it = seats.erase(it);
                    idle();
                    continue;
                }
            } else if (!seat.stream) {
                const bool fromLink = seat.link();
                seat.connect(found->stream, token());
                if (fromLink) {
                    seat.name = names.value(seat.player.user, "Guest " + QString::number(seat.player.guest));
                    if (seat.player.user && seat.player.user != GuestLink) arrivals.append(seat.player.user);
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
        for (int i = seats.size() - 1; i >= 0 && !arrivals.isEmpty(); --i) {
            const auto &s = seats.at(i);
            if (!s.stream && arrivals.contains(s.player.user)) {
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
        if (!seats.isEmpty()) trace(id ? "game-changed" : "game-stopped");
        finish();
        pads.clear();
        game = id;
        prepareGroup(title.isEmpty());
        title = demo ? (isDesktop(game) ? "Moon Rally" : "Sky Circuit") : titleFor(steam.root, game);
    }

  public:
    explicit Host(bool sample) : demo(sample) {}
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
        if (group && steam.group(appId(game)) != group) {
            seats.clear();
            idle();
            trace("group-changed");
            error("The Steam session changed. Check sharing in Steam.");
        }
        steam.drain([&](const Callback &c) { callback(c); });
        if (group && !seats.isEmpty()) reconcile(steam.sessions(group));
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
        const auto target = request.value("target").toString();
        if (!sync(true)) return;
        if (action == "share") {
            if (request.value("game").toString() != key(game) || !game)
                error("Game changed. Check status.");
            else if (request.value("enabled").toBool() && !pads.state.value("detected").toBool())
                error("No controller adapter detected. Focus the game and check its launch options.");
            else {
                if (request.value("enabled").toBool()) pads.enabled = true;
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
            finish();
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

int run(bool demo, int guests, bool check, bool desktop)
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
                    "group updates %d, gamepad %d, keyboard %d, mouse %d.\n",
                    s.sessions, s.desktop, s.create, s.overlay, s.publish,
                    bool(s.devices & 1), bool(s.devices & 2), bool(s.devices & 4));
        return 0;
    }
    Host host(demo);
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
