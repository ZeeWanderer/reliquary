module;
#include <QList>
#include <QPointF>
#include <QSizeF>
#include <QString>
#include <algorithm>
#include <cmath>
#include <memory>

export module multitap.direct;

export namespace multitap::lab {

// Steamworks ISteamRemotePlay v004, Linux RemotePlayInput_t. Only the
// scancode for the exercise key is consulted. Never retain text or modifiers.
enum class Kind : int { Unknown, Motion, Down, Up, Wheel, KeyDown, KeyUp };
struct Input {
    quint32 session;
    Kind kind;
    union {
        struct { bool absolute; float x, y; int dx, dy; } motion;
        int button;
        int scan;
        char reserved[56];
    };
};
static_assert(sizeof(Input) == 64 && offsetof(Input, motion) == 8);
static_assert(offsetof(Input, scan) == 8 && offsetof(Input, button) == 8);
static_assert(int(Kind::Down) == 2 && int(Kind::KeyDown) == 5);

struct Receiver;
struct Source {
    virtual ~Source() = default;
    virtual bool enable() = 0;
    virtual void disable() = 0;
    virtual void poll(Receiver &board) = 0;
};
std::unique_ptr<Source> live(const QString &path);
int tests();

struct Motion {
    unsigned moves = 0;
    qint64 last = -1, largest = -1;
    void sample(qint64 now) {
        if (last >= 0) largest = std::max(largest, now - last);
        ++moves;
        last = now;
    }
};

struct Receiver {
    explicit Receiver(Source &source) : source(source) {}
    Receiver(const Receiver &) = delete;
    ~Receiver() { stop(); }

    Source &source;
    QList<quint32> sessions;
    quint32 selected = 0;
    bool direct = false, baseline = false, overlay = false, focused = false;
    bool mouse = true, keyboard = true, pressed = false, space = false;
    qint64 now = 0, end = 0, hold = 0;
    QPointF cursor{.5, .5};
    QSizeF pixels{900, 520};
    Motion merged, remote;
    unsigned clicks = 0, spaces = 0;
    QString status;

    void stop(const QString &reason = {}) {
        if (baseline || direct) status = reason;
        if (direct) source.disable();
        direct = baseline = false;
        pressed = space = false;
        hold = 0;
    }
    void tick(qint64 time) {
        now = time;
        if ((baseline || direct) && now >= end) stop("Time up");
    }
    void setOverlay(bool visible) {
        overlay = visible;
        if (visible) stop("Steam overlay opened");
    }
    void setFocused(bool active) {
        focused = active;
        if (!active) stop("Window inactive");
    }
    void setSessions(QList<quint32> ids) {
        std::ranges::sort(ids);
        if (sessions == ids) return;
        stop("Guests changed");
        sessions = ids;
        if (!sessions.contains(selected)) selected = sessions.value(0);
    }
    void next() {
        if (!direct && !sessions.empty())
            selected = sessions.at((sessions.indexOf(selected) + 1) % sessions.size());
    }
    void start(bool measureMerged = false) {
        if (!focused || overlay || direct || (!measureMerged && !selected)) return;
        if (!measureMerged && !source.enable()) {
            status = "Steam declined Direct Input";
            return;
        }
        baseline = measureMerged;
        direct = !baseline;
        (baseline ? merged : remote) = {};
        end = now + 20000;
        clicks = spaces = 0;
        pressed = space = false;
        status.clear();
    }
    void allow(bool pointer, bool keys) {
        mouse = pointer;
        keyboard = keys;
        if (!mouse) {
            pressed = false;
            remote.last = -1;
        }
        if (!keyboard) space = false;
    }
    void local(QPointF point) {
        if (!focused || overlay) return;
        if (direct) {
            hold = now + 1000;
            remote.last = -1;
            pressed = space = false;
        } else if (baseline) {
            merged.sample(now);
        }
        cursor = point;
    }
    void receive(const Input &event) {
        if (!direct || event.session != selected || now < hold) return;
        if (event.kind == Kind::KeyDown || event.kind == Kind::KeyUp) {
            if (!keyboard || event.scan != 44) return;
            const bool down = event.kind == Kind::KeyDown;
            if (down && !space) ++spaces;
            space = down;
        } else if (mouse && event.kind == Kind::Motion) {
            const auto &m = event.motion;
            if (pixels.isEmpty()) return;
            const auto x = m.absolute ? m.x : cursor.x() + m.dx / pixels.width();
            const auto y = m.absolute ? m.y : cursor.y() + m.dy / pixels.height();
            if (!std::isfinite(x) || !std::isfinite(y)) return;
            cursor = {std::clamp(x, 0., 1.), std::clamp(y, 0., 1.)};
            remote.sample(now);
        } else if (mouse && (event.kind == Kind::Down || event.kind == Kind::Up) && event.button == 1) {
            const bool down = event.kind == Kind::Down;
            if (down && !pressed) ++clicks;
            pressed = down;
        }
    }
};

}
