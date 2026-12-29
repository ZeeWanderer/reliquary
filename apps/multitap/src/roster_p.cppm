module;
#include <QString>
#include <array>
module multitap.steam:roster_p;
import :events_p;
import multitap.gamepad;

namespace multitap
{
bool samePlayer(Player a, Player b)
{
    return a.group == b.group && a.guest == b.guest && a.user == b.user;
}

// The most recent request is useful for offering a revoke even if Steam
// never acknowledges a grant. Only an observed setting lights a switch.
struct Inputs {
    int observed = 0, requested = 0, awaiting = 0, unknown = 7;
    std::array<qint64, 3> deadlines{};

    void request(int device, bool enable, qint64 now)
    {
        const int bit = 1 << device;
        requested = enable ? requested | bit : requested & ~bit;
        awaiting |= bit;
        deadlines[device] = now + 3000;
    }

    void settings(const InputSettings &event)
    {
        observed = event.controller | (event.keyboard << 1) | (event.mouse << 2);
        unknown = 0;
        awaiting &= observed ^ requested;
        requested = (requested & awaiting) | (observed & ~awaiting);
    }

    bool expire(qint64 now)
    {
        const int before = awaiting;
        for (int device = 0; device < 3; ++device) {
            const int bit = 1 << device;
            if ((awaiting & bit) && now >= deadlines[device]) {
                awaiting &= ~bit;
                unknown |= bit;
            }
        }
        return before != awaiting;
    }
};

struct Seat {
    Player player;
    QString name, token;
    Number stream = 0;
    Number reservation = 0;
    QString url;
    bool submitted = false;
    qint64 submittedAt = 0;
    Player joined{};
    Inputs inputs;
    pad::State demoPad;
    bool external = false;

    bool link() const { return !stream && player.user == GuestLink; }
    bool accepts(Player p) const
    {
        return p.group && p.guest && player.group == p.group && player.guest == p.guest &&
               (link() || p.user == player.user);
    }
    bool stopped(Stream stopped) const
    {
        return accepts(stopped.player) && stopped.session &&
               stopped.session == (stream ? stream : reservation);
    }
    bool matches(const Connection &connection) const
    {
        const auto &live = connection.stream;
        if (!live.session || !accepts(live.player)) return false;
        if (stream) return live.session == stream;
        // An invitation alone can produce a private stream and a placeholder.
        // A join notification or real display also has to back the public ID.
        return (connection.displaying || samePlayer(joined, live.player)) &&
               (live.player.user != GuestLink || connection.displaying);
    }
    void connect(Stream live, QString nextToken)
    {
        player = live.player;
        stream = live.session;
        token = nextToken;
        reservation = 0;
        url.clear();
        submitted = false;
    }
};
}
