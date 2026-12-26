// Stand-in for the private adapter. Only the host test links this partition.
// The test drives Steam-side events through a disposable working directory.
module;
#include <QFile>
#include <QList>
#include <QString>
#include <cstdio>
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

    template <class F, class T> static void notify(F receive, int id, const T &value)
    {
        receive(Callback{0, id, reinterpret_cast<const char *>(&value), sizeof value});
    }

  public:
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
        if (stage == "adapter") return 3884860;
        if (stage == "exit-game") return 0;
        if (stage == "desktop") return 0x0102000000ULL;
        return 43;
    }
    Number group(Number app) const
    {
        if (!support.sessions) qFatal("Group lookup without session support");
        if (stage == "adapter" && app == 3884860) return 17;
        if (app != 43) qFatal("Queried a group for the wrong game");
        if (!created) return 0;
        return stage == "new-group" ? 18 : 17;
    }
    Number available() const { return next; }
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
        if (app != 43 || p.group != group(app) || p.guest != next) qFatal("Unexpected invite");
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
        if (p.group != group(43)) qFatal("Cancelled in wrong group");
    }
    void stop(Number id)
    {
        if (active.isEmpty() || active.first().stream.session != id) qFatal("Stopped a stale session");
        active.clear();
    }
    QList<Connection> sessions(Number) const { return active; }
    void input(Player p, int d, bool on)
    {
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
            const InviteResult result{p, 1, 43, "s.team/play/test"};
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
        if (stage == "exit-game") {
            requested = created = false;
        } else if (stage == "published" && requested) {
            created = true;
        } else if (stage == "foreign") {
            active = {{{11, {1, 1, 17}}, false}, {{92, {1, 2, 18}}, true}};
        } else if (stage == "join") {
            active = {{{93, guest}, true}};
        } else if (stage == "direct") {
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
        } else if (stage == "gone") {
            active.clear();
        }
    }
};
}
