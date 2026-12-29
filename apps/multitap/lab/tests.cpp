module;
#include <QList>
#include <QPointF>
#include <QSizeF>
#include <QString>
#include <limits>
#undef NDEBUG
#include <cassert>

module multitap.direct;

namespace multitap::lab {
int tests() {
    struct Fake final : Source {
        bool available = false;
        int starts = 0, stops = 0;
        bool enable() override { if (available) ++starts; return available; }
        void disable() override { ++stops; }
        void poll(Receiver &) override {}
    } api;
    {
        Receiver b(api);
        b.pixels = {1000, 500};
        b.setFocused(true);
        b.start();
        assert(!b.direct);
        b.setSessions({37, 12});
        b.start();
        assert(!b.direct && api.stops == 0);
        b.start(true);
        b.local({.4, .5});
        b.tick(15);
        b.local({.45, .5});
        b.tick(20);
        b.local({.5, .5});
        assert(b.baseline && b.merged.moves == 3 && b.merged.largest == 15);
        b.tick(20000);
        assert(!b.baseline && api.stops == 0);
        api.available = true;
        b.next();
        b.start();
        b.next();
        assert(b.direct && b.selected == 37);
        b.receive({12, Kind::Motion, {.motion = {true, 1, 0}}});
        b.receive({37, Kind::Motion, {.motion = {true, std::numeric_limits<float>::quiet_NaN(), 0}}});
        assert(!b.remote.moves);
        b.receive({37, Kind::Motion, {.motion = {true, .25f, .75f}}});
        assert(b.cursor == QPointF(.25, .75));
        b.tick(20012);
        b.receive({37, Kind::Motion, {.motion = {false, 0, 0, 250, -125}}});
        assert(b.cursor == QPointF(.5, .5));
        b.receive({37, Kind::Motion, {.motion = {false, 0, 0, 5000, -5000}}});
        assert(b.cursor == QPointF(1, 0) && b.remote.moves == 3);
        assert(b.remote.largest == 12 && b.merged.largest == 15);
        const Input down{37, Kind::Down, {.button = 1}}, space{37, Kind::KeyDown, {.scan = 44}};
        b.receive({37, Kind::KeyDown, {.scan = 4}});
        assert(!b.space);
        b.receive(down);
        b.receive(space);
        b.receive(space);
        assert(b.pressed && b.space && b.spaces == 1);
        b.allow(false, true);
        assert(!b.pressed && b.space);
        b.allow(false, false);
        b.receive(down);
        b.receive(space);
        assert(!b.space && !b.pressed);
        b.allow(true, true);
        b.receive(space);
        b.receive(down);
        b.local({.3, .4});
        b.tick(21011);
        b.receive(down);
        assert(!b.space && !b.pressed);
        b.tick(21012);
        b.receive({37, Kind::Motion, {.motion = {true, .25f, .75f}}});
        assert(b.remote.largest == 12);
        b.receive(down);
        assert(b.pressed);
        b.setOverlay(true);
        b.start();
        assert(!b.direct && !b.pressed && api.stops == 1);
        b.setOverlay(false);
        assert(!b.direct);
        b.start();
        b.setFocused(false);
        b.start();
        assert(!b.direct && api.stops == 2);
        b.setFocused(true);
        b.start();
        b.setSessions({12});
        assert(!b.direct && api.stops == 3);
        b.start();
        b.tick(41012);
        assert(!b.direct && api.stops == 4);
        b.start();
    }
    assert(api.starts == 5 && api.stops == api.starts);
    return 0;
}
}
