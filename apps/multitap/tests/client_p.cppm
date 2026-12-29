// Stand-in for the private adapter. Only the host test links this partition.
// The test drives Steam-side events through a disposable working directory.
module;
#include <QFile>
#include <QList>
#include <QString>
#include <cstdio>
#include <unistd.h>
module multitap.steam:client_p;
import :events_p;
import multitap.compatibility;

namespace multitap
{
class Client
{
    Number next = 1;
    QList<Player> invites;
    QList<Connection> active;
    QList<InputSettings> settings;
    QByteArray stage;
    static constexpr Player guest{1, 2, 17};
    int mask = 0, deliveries = 0;
    bool created = false, requested = false;
    SteamOrder slotsNow;

    template <class F, class T> static void notify(F receive, int id, const T &value)
    {
        receive(Callback{0, id, reinterpret_cast<const char *>(&value), sizeof value});
    }

  public:
    // Never open a real game's controller socket, even with the same AppID.
    static unsigned controllerEndpoint(Number) { return 0x80000000u + getpid(); }
    bool retryable = true;
    Id self = 42;
    QString root = ".", problem;
    Support support = Support::full();
    QList<ApiIssue> failures;
    const QList<ApiIssue> &issues() const { return failures; }
    bool open()
    {
        stage = qgetenv("MULTITAP_TEST_START");
        created = stage == "existing";
        if (stage == "native") {
            created = true;
            active = {{{93, guest}, true}};
        }
        slotsNow.valid = true;
        slotsNow.connected = 3;
        slotsNow.devices[0] = {0, 123456789};
        slotsNow.devices[1] = {1, 987654321};
        slotsNow.types = {31, 34, 34};
        const auto missing = qgetenv("MULTITAP_TEST_MISSING");
        if (missing == "interface") {
            failures.append({"Steam connection", "CreateInterface", "Interface unavailable"});
            problem = "Could not load Steam's Linux interfaces.";
            retryable = false;
            return false;
        }
        if (missing == "sessions") {
            support = {};
            failures.append({"Session management", "StopStreamingSession", "Unsupported argument layout"});
        }
        if (missing == "create") {
            support.create = false;
            failures.append({"Group creation", "BCreateRemotePlayGroup", "Method not found"});
        }
        if (missing == "overlay") {
            support.overlay = false;
            failures.append({"Steam overlay", "ShowRemotePlayTogetherUI", "Method not found"});
        }
        if (missing == "mouse" || missing == "several") {
            support.devices &= ~4;
            failures.append({"Mouse access", "SetPerUserMouseInputEnabled", "Method not found"});
        }
        if (missing == "several") {
            support.desktop = support.overlay = support.publish = support.create = false;
            failures.append({"Desktop sharing", "SetStreamingDesktopToRemotePlayTogetherEnabled", "Multiple matches"});
            failures.append({"Group creation", "BCreateRemotePlayGroup", "Unsupported reply layout"});
            failures.append({"Group updates", "UpdateRemotePlayTogetherGroup", "Unrecognized call structure"});
            failures.append({"Steam overlay", "ShowRemotePlayTogetherUI", "Could not verify method name"});
        }
        if (missing == "adapter") stage = "adapter";
        if (missing == "signin") stage = "offline";
        return true;
    }
    bool signedIn() const { return stage != "offline"; }
    int count() const { return 2; }
    Id at(int n) const { return n + 1; }
    QString name(Id id) const { return id == 1 ? "Pip" : "Robin"; }
    QString alias(Id) const { return {}; }
    int state(Id) const { return 1; }
    Id game(Id) const
    {
        if (stage == "adapter" || stage.startsWith("wolf")) return 3884860;
        if (stage == "exit-game") return 0;
        if (stage == "desktop") return 0x0102000000ULL;
        return 43;
    }
    Number group(Number app) const
    {
        if (!support.sessions) qFatal("Group lookup without session support");
        if (game(self) == 3884860 && app == 3884860) return 17;
        if (app != 43) qFatal("Queried a group for the wrong game");
        if (!created) return 0;
        return stage == "new-group" ? 18 : 17;
    }
    Number available() const { return next; }
    bool hasSessions() const { return !active.isEmpty(); }
    bool canReadOrder() const { return true; }
    bool canSwap() const { return stage != "read-only"; }
    SteamOrder order() const { return slotsNow; }
    bool swap(Number revision, unsigned from, unsigned to)
    {
        if (revision != slotsNow.revision || !created || stage == "reconnect" || !canSwap())
            qFatal("Stale controller move");
        if (stage == "unconfirmed") return true;
        std::swap(slotsNow.devices.at(from), slotsNow.devices.at(to));
        ++slotsNow.revision;
        return true;
    }
    void show(Number app)
    {
        if (app != 43 || !support.overlay || game(self) != app) qFatal("Wrong overlay activation");
        if (!created && stage == "overlay") created = true;
        else if (!created) qFatal("Panel requested without a group");
    }
    bool create(Number app)
    {
        if (!support.create || created || requested || app != 43 || game(self) != app)
            qFatal("Duplicate group, missing API or wrong game");
        if (stage == "overlay") return false;
        requested = true;
        created = stage != "delayed";
        return true;
    }
    void publish(Number g)
    {
        if (g != 17) qFatal("Unexpected group");
    }
    bool desktop() const { return false; }
    void desktop(bool) { qFatal("Unexpected desktop sharing"); }
    bool invite(Player p, Number app)
    {
        if (app != game(self) || p.group != group(app) || p.guest != next) qFatal("Unexpected invite");
        ++next;
        invites.append(p);
        return true;
    }
    bool deliver(Id id, const QString &link)
    {
        if (id != Id(++deliveries) || link != "https://s.team/play/test") qFatal("Wrong or duplicate chat");
        return id == 1;
    }
    void cancel(Player p)
    {
        if (p.guest == guest.guest && stage.startsWith("native")) qFatal("Cancelled a Steam guest");
        if (p.group != group(game(self))) qFatal("Cancelled in wrong group");
    }
    void stop(Number id)
    {
        if (stage.startsWith("native")) qFatal("Disconnected a Steam guest at exit");
        if (active.isEmpty() || active.first().stream.session != id) qFatal("Stopped a stale session");
        active.clear();
    }
    QList<Connection> sessions(Number) const { return active; }
    void input(Player p, int d, bool on)
    {
        if (stage.startsWith("native") && !on) qFatal("Reset a Steam guest’s permissions");
        if (!(support.devices & (1 << d))) qFatal("Unavailable device called");
        if (p.group != guest.group || p.user != guest.user || active.isEmpty() ||
            p.guest != active.first().stream.player.guest || active.first().stream.session != 93)
            qFatal("Input sent to the reservation or a stale player");
        if (d == 2 && on && stage != "direct") return; // No acknowledgement.
        mask = on ? mask | (1 << d) : mask & ~(1 << d);
        settings.append(InputSettings{p, bool(mask & 2), bool(mask & 4), bool(mask & 1)});
    }
    template <class F> void drain(F receive)
    {
        for (const auto &p : invites) {
            notify(receive, 1100011, Stream{p.guest + 10, p});
            const InviteResult result{p, 1, game(self), "s.team/play/test"};
            notify(receive, 1100028, result);
            notify(receive, 1100028, result);
        }
        invites.clear();
        for (const auto &change : settings) notify(receive, 1100029, change);
        settings.clear();
        QFile scenario("scenario");
        if (!scenario.open(QIODevice::ReadOnly)) return;
        const auto command = scenario.readAll();
        if (stage == command) return;
        stage = command;
        if (stage == "native-early") {
            notify(receive, 1100033, Joined{{}, guest});
        } else if (stage == "native-late") {
            active = {{{93, guest}, false}};
        } else if (stage == "native-join") {
            created = true;
            active = {{{93, guest}, false}};
            notify(receive, 1100033, Joined{{}, guest});
            notify(receive, 1100029, InputSettings{guest, 0, 0, 1});
        } else if (stage == "reconnect") {
            ++slotsNow.devices[1].handle;
        } else if (stage == "sparse-order") {
            std::swap(slotsNow.devices[0], slotsNow.devices[5]);
            ++slotsNow.revision;
        } else if (stage == "native-only") {
            slotsNow.devices = {};
            slotsNow.types = {34};
            slotsNow.connected = 1;
            ++slotsNow.revision;
        } else if (stage == "mixed-layout") {
            slotsNow.devices[0] = {0, 123456789};
            ++slotsNow.revision;
        } else if (stage == "second-pad") {
            slotsNow.devices[1] = {1, 987654321};
            slotsNow.types[1] = 31;
            slotsNow.connected = 2;
            ++slotsNow.revision;
        } else if (stage == "exit-game") {
            requested = created = false;
        } else if (stage == "published" && requested) {
            created = true;
        } else if (stage == "foreign") {
            active = {{{11, {1, 1, 17}}, false}, {{92, {1, 2, 18}}, true}};
        } else if (stage == "join") {
            active = {{{93, guest}, true}};
        } else if (stage == "direct" || stage == "wolf-direct") {
            const Player friendPlayer{1, 1, 17};
            mask = 7; // Steam can start with every device enabled.
            notify(receive, 1100033, Joined{{}, friendPlayer});
            active = {{{93, friendPlayer}, false}};
        } else if (stage == "late") {
            notify(receive, 1100012, Stream{12, guest});
            notify(receive, 1100029, InputSettings{{1, 1, 17}, 1, 1, 1});
            notify(receive, 1100029, InputSettings{{2, 2, 17}, 1, 1, 1});
        } else if (stage == "revoke") {
            mask = 0;
            notify(receive, 1100029, InputSettings{guest, 0, 0, 0});
        } else if (stage == "stop") {
            notify(receive, 1100012, Stream{93, guest});
        } else if (stage == "gone" || stage == "wolf-gone") {
            active.clear();
        }
    }
};
}
