// Run with a synthetic Wine table in CI or with an installed Proton
// bridge under the actual launch wrapper in an isolated network namespace.
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <linux/input.h>
#include <limits>
#include <span>
#include <sstream>
#include <string>
#include <unistd.h>
#include <vector>
#undef NDEBUG
#include <cassert>
import multitap.gamepad;
import multitap.livepad;
import multitap.nativeinput;
import multitap.xinput;
import multitap.wine;

using namespace multitap::pad;
namespace w = multitap::wine;
namespace
{
constexpr uint64_t customAction = 0xfedcba9876543210ULL;
// Only the optional installed-library test uses this mock SteamInput006
// vtable. A read through a different method than expected fails the test.
struct FakeInput {
    struct Interface {
        void (*unused0[6])();
        int32_t (*list)(FakeInput *, uint64_t *);
        void (*unused1[9])();
        uint64_t (*digital)(FakeInput *, const char *);
        w::Digital (*button)(FakeInput *, uint64_t, uint64_t);
        void (*unused2[2])();
        uint64_t (*analog)(FakeInput *, const char *);
        w::Analog (*stick)(FakeInput *, uint64_t, uint64_t);
        void (*unused3[23])();
        uint32_t (*session)(FakeInput *, uint64_t);
    };
    const Interface *vtable = &methods;
    static const Interface methods;
    uint64_t order[3]{1, 2, 3};
    int count = 3;
    State actions[5]{};
    uint64_t inactive = 0;
    bool ready = false;
    uint64_t local = 0;
    unsigned sessions = 0, lookups = 0, sessionBase = 100;
    std::array<unsigned, 5> reads{};

    int32_t GetConnectedControllers(uint64_t *handles)
    {
        std::memcpy(handles, order, count * sizeof(*order));
        return count;
    }
    uint32_t GetRemotePlaySessionID(uint64_t handle)
    {
        ++sessions;
        return handle == local ? 0 : sessionBase + handle;
    }
    uint64_t GetDigitalActionHandle(const char *name)
    {
        ++lookups;
        for (unsigned i = 0; ready && i < buttons.size(); ++i)
            if (!std::strcmp(name, buttons[i])) return i + 1;
        return 0;
    }
    uint64_t GetAnalogActionHandle(const char *name) { return !std::strcmp(name, "point") ? 2 : 1; }
    w::Digital GetDigitalActionData(uint64_t handle, uint64_t button)
    {
        ++reads[handle];
        if (handle == inactive) return {};
        if (button == customAction) button = 6;
        assert(button && button <= 32);
        return {uint8_t((actions[handle].pressed >> (button - 1)) & 1), 1};
    }
    w::Analog GetAnalogActionData(uint64_t handle, uint64_t axis)
    {
        ++reads[handle];
        if (axis == customAction) axis = 2;
        assert(axis && axis <= 2);
        const auto stick = actions[handle].axes[axis - 1];
        return {6, stick.x, stick.y, 1};
    }
};

const FakeInput::Interface FakeInput::methods{
    {}, [](FakeInput *p, uint64_t *h) { return p->GetConnectedControllers(h); },
    {}, [](FakeInput *p, const char *name) { return p->GetDigitalActionHandle(name); },
    [](FakeInput *p, uint64_t h, uint64_t a) { return p->GetDigitalActionData(h, a); },
    {}, [](FakeInput *p, const char *name) { return p->GetAnalogActionHandle(name); },
    [](FakeInput *p, uint64_t h, uint64_t a) { return p->GetAnalogActionData(h, a); },
    {}, [](FakeInput *p, uint64_t h) { return p->GetRemotePlaySessionID(h); }
};

struct Game {
    FakeInput steam;
    uint64_t handles[limit]{};
    unsigned endpoint = 0x80000000u + getpid();
    w::Entry read[w::Calls];

    void synthetic()
    {
        std::array<w::Entry, 6> table{
            [](void *) { return 42; },
            [](void *args) {
                auto &r = *static_cast<w::List *>(args);
                r.count = static_cast<FakeInput *>(r.input)->GetConnectedControllers(r.handles);
                return 0;
            },
            [](void *args) {
                auto &r = *static_cast<w::Read<w::Digital> *>(args);
                *r.result = static_cast<FakeInput *>(r.input)->GetDigitalActionData(r.handle, r.action);
                return 0;
            },
            [](void *args) {
                auto &r = *static_cast<w::Read<w::Analog> *>(args);
                *r.result = static_cast<FakeInput *>(r.input)->GetAnalogActionData(r.handle, r.action);
                return 0;
            },
            [](void *args) {
                auto &r = *static_cast<w::Remote *>(args);
                r.session = static_cast<FakeInput *>(r.input)->GetRemotePlaySessionID(r.handle);
                return 0;
            },
            [](void *) { return 43; },
        };
        std::string plan = "input006-v2 6";
        for (unsigned i = 1; i <= w::Calls; ++i)
            plan += " " + std::to_string(i) + " " + std::to_string(uintptr_t(table[i]));
        auto original = table;
        for (auto invalid : {std::string("input006-v1 6"), plan + " extra", plan.substr(0, plan.size()-1)}) {
            assert(!w::attach(table, 0, invalid.c_str(), endpoint));
            assert(table == original);
        }
        assert(!w::attach(table, 1, plan.c_str(), endpoint) && table == original);
        assert(w::attach(table, 0, plan.c_str(), endpoint));
        for (unsigned i = 0; i < table.size(); ++i)
            assert((table[i] != original[i]) == (i >= 1 && i <= 3));
        std::copy_n(table.begin() + 1, w::Calls, read);
    }

    void installed(const char *path)
    {
        endpoint = unsigned(std::stoul(std::getenv("SteamAppId")));
        auto layout = std::getenv("MULTITAP_PAD_LAYOUT");
        assert(layout && std::getenv("MULTITAP_PAD_STOCK"));
        auto bridge = dlopen(path, RTLD_NOW);
        if (!bridge) std::fprintf(stderr, "%s\n", dlerror());
        assert(bridge);
        auto stock = dlopen(std::getenv("MULTITAP_PAD_STOCK"), RTLD_NOW | RTLD_NOLOAD);
        assert(stock);
        auto entries = [](void *lib, const char *name) {
            auto result = static_cast<w::Entry *>(dlsym(lib, name));
            assert(result);
            return result;
        };
        std::istringstream plan(layout);
        std::string abi;
        unsigned count, slots[w::Calls];
        plan >> abi >> count;
        assert((abi == "input006-v2" || abi == "input006-split-v2") && count <= w::capacity);
        for (auto &slot : slots) {
            uintptr_t offset;
            plan >> slot >> offset;
            assert(plan && slot < count);
        }
        auto table = entries(bridge, "__wine_unix_call_funcs");
        auto original = entries(stock, "__wine_unix_call_funcs");
        for (unsigned i = 0; i < count; ++i)
            assert((table[i] != original[i]) == (i == slots[0] || i == slots[1] || i == slots[2]));
        if (abi == "input006-split-v2")
            assert(!dlsym(stock, "__wine_unix_call_wow64_funcs"));
        else
            assert(std::equal(entries(stock, "__wine_unix_call_wow64_funcs"),
                              entries(stock, "__wine_unix_call_wow64_funcs") + count,
                              entries(bridge, "__wine_unix_call_wow64_funcs")));
        for (unsigned i = 0; i < w::Calls; ++i) read[i] = table[slots[i]];
    }

    void frame()
    {
        w::List p{&steam, 0, handles};
        assert(!read[w::Controllers](&p));
        assert(p.count == steam.count && !std::memcmp(handles, steam.order, p.count * sizeof(*handles)));
        // Only game-requested actions can be observed. This test game reads
        // a small control set each time through its menu.
        if (steam.ready && steam.count && handles[0]) {
            for (unsigned i = 1; i <= 7; ++i) button(handles[0], i);
            stick(handles[0], 1);
            stick(handles[0], 2);
        }
    }
    bool button(uint64_t handle, uint64_t action)
    {
        w::Digital data{};
        w::Read<w::Digital> p{&steam, &data, handle, action};
        assert(!read[w::Button](&p));
        return data.active && data.pressed;
    }
    Stick stick(uint64_t handle, uint64_t action)
    {
        w::Analog data{};
        w::Read<w::Analog> p{&steam, &data, handle, action};
        assert(!read[w::Stick](&p));
        assert(data.active && data.mode == 6);
        return {data.x, data.y};
    }
};

void checkNativeMix()
{
    namespace n = multitap::native;
    constexpr std::array<uint64_t, 3> handles{3, customAction, 5};
    n::Sources sources{handles, 3, true, true, 0};
    n::ActionMixer mixer;
    bool current = true;
    auto read = [&](auto &original, auto other) {
        return mixer.read(sources, customAction, original,
            [&](uint64_t device, uint64_t action, auto &result) {
                assert(device == handles[1] && action == customAction);
                result = other;
                return true;
            }, [&] { return current; });
    };
    const n::Digital down{1, 1}, up{0, 1};
    n::Digital button{};
    assert(!read(button, down).changed && !button.active);
    button = up;
    current = false;
    assert(!read(button, down).changed && !button.pressed);
    current = true;
    assert(read(button, down).changed == 2 && button.pressed);
    assert(!read(button, down).changed && button.pressed);
    assert(!read(button, up).changed && button.pressed);
    button = up;
    assert(!read(button, up).activity && !button.pressed);
    const n::Analog right{6, 1, 0, 1}, left{6, -.5f, 0, 1}, neutral{6, 0, 0, 1};
    n::Analog axis = neutral;
    for (const auto invalid : {n::Analog{5, .8f, 0, 1}, n::Analog{6, 1.1f, 0, 1},
                               n::Analog{6, 0, std::numeric_limits<float>::quiet_NaN(), 1},
                               n::Analog{6, 1, 0, 0}, n::Analog{10, .5f, 0, 1}})
        assert(!read(axis, invalid).changed && !axis.x && !axis.y);
    assert(read(axis, left).changed == 2 && axis.x == -.5f);
    assert(read(button, down).changed == 2); // Same numeric ID, different kind.
    axis = right;
    assert(read(axis, left).changed == 2 && axis.x == -.5f);
    axis = {};
    assert(!read(axis, left).changed && !axis.active);
    axis = right;
    assert(!read(axis, left).changed && axis.x == 1); // Inactivity released ownership.
    axis = {10, .4f, 0, 1};
    assert(!read(axis, n::Analog{10, -1, 0, 1}).changed && axis.x == .4f);
    assert(!read(axis, n::Analog{10, 1, 1, 1}).changed && axis.x == .4f);
    assert(read(axis, n::Analog{10, .8f, 0, 1}).changed == 2 && axis.x == .8f);
    axis = {5, 11, -8, 1};
    assert(!read(axis, right).changed && axis.x == 11 && axis.y == -8);
    sources.sharing = false;
    sources.driver = 2;
    current = false;
    button = up;
    assert(!read(button, down).handed && !button.pressed);
}

void checkActionEvents()
{
    namespace n = multitap::native;
    using multitap::live::Controller;
    using multitap::live::Handle;
    n::Check observer;
    Policy policy{.sessions = {101}, .testing = 1};
    std::array devices{Controller{11, 0}, Controller{22, 101}, Controller{33, 102}};
    const auto reverse = [](int index) -> Handle { assert(index == 0); return 22; };
    assert(n::verifiedSlot(11, -1, reverse) == Device::Unassigned);
    assert(n::verifiedSlot(22, 0, reverse) == 1);
    assert(n::verifiedSlot(33, 0, reverse) == Device::Unverified);
    assert(n::verifiedSlot(11, limit, reverse) == Device::Unverified);
    Handle current = 500, layer = 0;
    auto frame = [&](bool focused = true, bool changed = false) {
        observer.frame(devices, policy, focused, true, changed,
            [&](Handle id, n::Context &context, bool permitted) {
                if (permitted) {
                    context.set = current;
                    if (layer) {
                        context.count = 1;
                        context.layers[0] = layer;
                    }
                }
                return n::verifiedSlot(id, id == 11 ? -1 : 0, reverse);
            });
        observer.events.begin();
        observer.sent();
        return observer.report;
    };
    auto digital = [&](Handle id, Handle action, bool down, bool active = true) {
        observer.events.observe({id, 0, action, {.digital = {uint8_t(down), uint8_t(active)}}});
    };
    auto analog = [&](Handle id, unsigned mode, float x) {
        observer.events.observe({id, 1, customAction, {.analog = {mode, x, 0, 1}}});
    };
    digital(11, 0, true);
    digital(33, customAction, true);  // Not permitted.
    digital(44, customAction, true);  // Missing from the roster.
    analog(11, 5, .9f);              // Relative mouse.
    analog(22, 6, std::numeric_limits<float>::quiet_NaN());
    assert(!frame().sampled);
    digital(11, customAction, true);
    auto one = frame();
    assert(one.sampled && one.peak == 1 && one.devices[0].active & Device::Solo);
    assert(!one.devices[1].nativeSample);
    analog(22, 10, .9f);
    auto two = frame();
    assert(two.peak == 2 && two.devices[1].active & Device::WithHost);
    assert(frame().peak == 2); // Held across RunFrame calls without new events.
    analog(11, 6, 1.f);
    digital(11, customAction, false);
    assert(frame().peak == 2); // A digital release cannot release an analog action.
    analog(11, 6, 0.f);
    assert(frame().peak == 1);
    layer = 600;
    assert(!frame().peak);
    digital(11, customAction, true);
    assert(frame().peak == 1);
    ++current;
    assert(!frame().peak);
    digital(11, customAction, true);
    digital(11, customAction, false);
    assert(frame().peak == 1 && !frame().peak); // A complete tap in one callback batch.
    digital(22, customAction, true);
    assert(frame().peak == 1);
    digital(22, customAction, true, false);
    assert(!frame().peak);
    digital(22, customAction, true);
    assert(frame().peak == 1);
    policy.sessions[0] = 0;
    assert(!frame(true, true).peak && !frame().sampled);
    policy.sessions[0] = 101;
    assert(!frame(true, true).peak);
    digital(11, customAction, true);
    assert(!frame(false).sampled && !frame().peak);
    digital(11, customAction, true);
    assert(frame().peak == 1);
    std::swap(devices[0], devices[1]);
    assert(!frame().peak);
    for (int i = 0; i < 5000; ++i) digital(22, customAction, true);
    assert(!frame().sampled && !frame().peak); // Bounded overflow, next frame recovers.
    digital(22, customAction, true);
    assert(frame().devices[0].active);
}

void checkGamepadState()
{
    namespace x = multitap::xinput;
    constexpr uint32_t disconnected = 1167;
    x::Primary primary;
    x::Snapshot snapshot{.selected = x::Snapshot::Family::XInput, .game = 1, .revision = 1,
                         .focused = true, .policy = {.enabled = 1, .sessions = {93}}};
    auto &slots = snapshot.slots;
    slots[0] = {11, 0, 0, 1, true};
    slots[1] = {22, 1, 93, 2, true};
    slots[2] = {33, 2, 92, 3, true}; // No permission.
    slots[3] = {44, -1, 93, 4, true}; // No verified reverse mapping.
    x::State host{35, {0x0401, {12, 232}, {{-9000, 1}, {2, 3}}}};
    x::State guest{7, {0x8802, {201, 127}, {{-32768, -32768}, {24999, -30000}}}};
    unsigned reads = 0;
    bool online = true, expireDuringRead = false;
    auto poll = [&](unsigned index = 0, uint32_t status = 0) {
        reads = 0;
        auto sample = host;
        uint64_t revision = snapshot.revision;
        const auto result = primary.poll(index, status, sample, snapshot,
            [&](uint64_t game, uint64_t epoch) { return snapshot.game == game && epoch == revision; },
            [&](unsigned source, x::State &state) {
                assert(source == 1);
                ++reads;
                if (expireDuringRead) ++revision;
                if (!online) return disconnected;
                state = guest;
                return 0u;
            });
        assert(result == status);
        return sample;
    };
    assert(poll(1) == host && !reads);
    assert(poll(0, disconnected) == host && !reads);
    snapshot.selected = x::Snapshot::Family::Native;
    assert(poll() == host && !reads);
    snapshot.selected = x::Snapshot::Family::XInput;
    snapshot.policy.enabled = 0;
    assert(poll() == host && !reads);
    snapshot.policy.enabled = 1;
    slots[0].known = false;
    assert(poll() == host && !reads);
    slots[0].known = true;
    slots[1].reverseIndex = 0;
    assert(poll() == host && !reads);
    slots[1].reverseIndex = 1;
    slots[3].handle = slots[1].handle;
    assert(poll() == host && !reads);
    slots[3].handle = 44;
    expireDuringRead = true;
    assert(poll() == host && reads == 1);
    expireDuringRead = false;
    online = false;
    assert(poll() == host && reads == 1);
    // Release the host stick before the guest takes it. A held stick
    // keeps its owner across a secondary reconnect.
    host.pad.sticks[0] = {};
    assert(poll() == host && reads == 1);
    online = true;
    auto first = poll();
    assert(reads == 1 && first.packet == 36 && first.pad.buttons == 0x8400);
    assert(first.pad.triggers[0] == 201 && first.pad.triggers[1] == 232);
    assert(first.pad.sticks[0] == guest.pad.sticks[0] && first.pad.sticks[1] == guest.pad.sticks[1]);
    ++guest.packet;
    assert(poll() == first); // No change in the delivered state.
    host.pad.sticks[0] = {32767, 32767};
    guest.pad.sticks[0] = {10001, 2};
    auto held = poll();
    assert(held.packet == 37 && held.pad.sticks[0] == guest.pad.sticks[0]);
    ++slots[1].generation;
    ++snapshot.revision;
    assert(poll().pad.sticks[0] == host.pad.sticks[0]); // Replacement cannot inherit ownership.
    host.pad.buttons |= 0x8000;
    guest.pad.buttons &= ~0x8000;
    auto overlap = poll();
    assert(overlap.pad.buttons == 0x8400);
    guest.pad.buttons |= 0x8000;
    host.pad.buttons &= ~0x8000;
    assert(poll() == overlap);
    ++snapshot.revision;
    snapshot.policy.sessions[0] = 0;
    host.packet = overlap.packet;
    const auto released = poll();
    assert(!reads && released.pad == host.pad && released.packet == overlap.packet + 1);
    assert(poll() == released);
    snapshot.policy.sessions[0] = 93;
    snapshot.focused = false;
    assert(poll() == host && !reads);
    snapshot.focused = true;
    ++snapshot.game;
    host.packet = UINT32_MAX;
    assert(poll().packet == 0);
    online = false;
    assert(poll().packet == 1);
    assert(poll(0, disconnected) == host && !reads);
    assert(poll() == host);
}

void checkFirstPad()
{
    {
        Report report{.controllers = 3};
        report.devices[0].known = report.devices[1].known = report.devices[2].known = 1;
        report.devices[1].session = report.devices[2].session = 101;
        Activity activity;
        activity.observe(6, report);
        activity.write(report);
        assert(report.peak == 2 && !report.devices[0].active);
        for (unsigned i : {1, 2}) assert(report.devices[i].active == (Device::Input | Device::Solo));
        activity.observe(7, report);
        activity.write(report);
        assert(report.devices[0].active == Device::Input);
        for (unsigned i : {1, 2}) assert(report.devices[i].active & Device::WithHost);
    }
    using namespace multitap::live;
    Router router(true);
    std::array devices{Controller{1, 0}, Controller{2, 101}, Controller{3, 102}};
    Policy policy{.enabled = 1, .sessions = {101, 102}, .testing = 1};
    auto frame = [&](bool focus = true) {
        return router.frame(devices, policy, focus, true, [](Handle id) {
            if (id == 1) return State{16 | 1, {{.5f, 0}, {}}};
            if (id == 2) return State{32 | 2, {{}, {0, -1}}};
            return State{64};
        });
    };
    auto combined = frame();
    assert(combined.pressed == 112 && router.overrides == (99 | 4096));
    assert(combined.axes[0].x == .5f && combined.axes[1].y == -1);
    assert(router.report.peak == 3 && router.report.contributors == 3);
    policy.sessions[0] = 0;
    combined = frame();
    assert(combined.pressed == 81 && !combined.axes[1].y && router.report.contributors == 2);
    std::swap(devices[0], devices[1]);
    assert(!frame().active() && !router.report.contributors);
    policy.sessions[0] = 101;
    assert(frame().pressed == 112 && router.overrides == (83 | 2048));
    assert(!frame(false).active() && !router.report.contributors);
    assert(frame().pressed == 112);
    devices[0].known = false;
    assert(!frame().active() && !router.report.contributors);
    assert(!router.overrides);
}

void checkFirstPadHolds()
{
    using namespace multitap::live;
    Router router(true);
    const std::array devices{Controller{1, 0}, Controller{2, 101}};
    Policy policy{.enabled = 1};
    State first{16, {{.5f, .1f}, {}}}, guest{16, {{1.f, 0}, {}}};
    auto poll = [&](bool focused = true) {
        return router.frame(devices, policy, focused, false, [&](Handle handle) {
            return handle == 1 ? first : guest;
        });
    };
    // A guest joining with a stronger stick must wait for the first pad to center.
    assert(poll().pressed == 16 && router.overrides == 0);
    policy.sessions[0] = 101;
    assert(poll().axes[0].x == .5f && router.overrides == 16);
    first = {};
    assert(poll().axes[0].x == 1.f && router.overrides == (16 | 2048));
    // Even identical samples need ownership until the guest lets go.
    first = guest;
    assert(poll().pressed == 16 && router.overrides == (16 | 2048));
    guest = {};
    assert(poll().pressed == 16 && router.overrides == 0);
    first = {};
    assert(!poll().active() && router.overrides == 0);
    guest = {16, {{}, {0, -1}}};
    assert(poll().pressed == 16 && router.overrides == (16 | 4096));
    assert(!poll(false).active() && !router.overrides);
    assert(poll().pressed == 16 && router.overrides == (16 | 4096));
    policy.sessions[0] = 0;
    assert(!poll().active() && !router.overrides);
}

void checkFirstPadReconnect()
{
    using namespace multitap::live;
    Inventory inventory;
    Router router(true);
    Policy policy{.enabled = 1, .sessions = {101}};
    unsigned session = 101;
    auto poll = [&](std::initializer_list<Handle> order) {
        assert(inventory.update(order, true, [&](Handle id) {
            return Controller{id, id == 1 ? 0u : session};
        }));
        return router.frame(inventory.devices(), policy, true, false, [&](Handle id) {
            assert(id == 1 || (session && policy.allows(session)));
            return State{.pressed = id == 1 ? 16u : 32u};
        });
    };
    // Two controllers on one guest can disappear independently while
    // Steam rebuilds its order. A stale permission cannot authorize either.
    assert(poll({1, 2, 3}).pressed == 48);
    assert(poll({1, 3}).pressed == 48);
    session = 0;
    assert(!poll({2, 1, 3}).active() && !router.overrides);
    assert(!router.report.devices[0].known && !router.report.devices[2].known);
    assert(!poll({}).active());
    assert(poll({1, 3, 2}).pressed == 16 && router.report.contributors == 1);
    session = 102;
    assert(!poll({2, 1, 3}).active());
    policy.sessions[0] = session;
    assert(poll({2, 1, 3}).pressed == 48 && router.report.contributors == 3);
    policy.sessions[0] = 0;
    assert(!poll({2, 1, 3}).active() && !router.overrides);

    // A long session can see more than sixteen distinct guest devices.
    GuestHandles history;
    for (unsigned i = 2 * limit; i; --i) assert(history.identify(i, 101));
    for (unsigned i = 1; i <= 2 * limit; ++i) assert(!history.identify(i, 0));
    assert(history.identify(2 * limit + 1, 0));
    for (unsigned i = 2 * limit + 1; i <= 512; ++i) assert(history.identify(i, 101));
    assert(!history.identify(1, 0) && !history.identify(512, 0));
}

void checkLive()
{
    using namespace multitap::live;
    Router router;
    Controller host{1, 0, true}, guest{2, 101, true}, other{3, 102, true}, output{4, 0, true};
    std::array controllers{host, guest, other, output};
    router.beforeCreation(std::span(controllers).first(3));
    Policy policy{.enabled = 1, .sessions = {101, 102}, .testing = 1};
    unsigned read = 0;
    auto update = [&](bool focus = true) {
        read = 0;
        assert(router.identify(controllers));
        return Controls(router.frame(controllers, policy, focus, false, [&](Handle id) {
            assert(id && id <= 3);
            read |= 1u << id;
            State state;
            if (id == 1) state = {16 | 2, {{0, .5f}, {}}};
            if (id == 2) state = {16 | 1 | 32, {{}, {1, 0}}};
            if (id == 3) state.pressed = (1u << 8) | (1u << 10);
            return state;
        }));
    };
    assert(update() == Controls{} && !read && router.report.route == Route::Reorder);
    assert(router.report.outputSlot == 4);
    std::swap(controllers[0], controllers[3]);
    const auto shared = update();
    assert(read == 14 && router.report.controllers == 3 && router.report.contributors == 3);
    assert(router.report.outputSlot == 1);
    assert(router.report.sampled && router.report.peak == 3);
    assert(shared.key[0] && shared.key[1] && shared.key[4] && shared.axis[4] == 255);
    assert(shared.axis[1] == -16384 && shared.axis[2] == 32767 && !shared.axis[7]);
    assert(router.report.devices[0].session == 101 && router.report.devices[0].active);
    assert(router.report.devices[1].active && router.report.devices[2].active);
    router.sent();
    policy.sessions[0] = 0;
    const auto revoked = update();
    assert(read == 10 && revoked.key[0] && !revoked.key[1] && !revoked.axis[2] && revoked.axis[7] == 1);
    assert(!router.report.devices[0].active && !router.report.devices[0].contributing);
    assert(router.report.peak == 2);
    policy.sessions[1] = 0;
    assert(update().key[0] && read == 2 && router.report.contributors == 1);
    assert(update(false) == Controls{} && !read && router.report.route == Route::Focus);
    assert(!router.report.sampled && !router.report.peak);
    assert(update().key[0]);
    std::swap(controllers[0], controllers[2]);
    assert(update() == Controls{} && !read);
    assert(!router.identify(std::span(controllers).first(2)));
    Router ambiguous;
    assert(!ambiguous.identify(controllers));

    Host server;
    int fd = server.openPair();
    assert(fd >= 0);
    Client worker(fd);
    assert(!server.publish(0, policy));
    assert(worker.poll(0).enabled);
    worker.respond(router.report);
    assert(server.publish(0, policy) && server.report == router.report);
    server.reset();
    assert(!worker.poll(0).enabled && !worker.current());
}

void checkLiveHolds()
{
    // Exercise the real policy channel and the Linux event batches without
    // opening a device or sending input to Steam.
    using namespace multitap::live;
    Host server;
    int fd = server.openPair();
    assert(fd >= 0);
    Client worker(fd);
    Policy request{.enabled = 1, .testing = 1};
    Inventory inventory;
    Router router;
    Controls output;
    unsigned remote = 101;
    std::array<State, 4> state{};
    std::vector<input_event> events;
    unsigned reads = 0;
    auto tick = [&](std::initializer_list<Handle> handles) {
        server.publish(0, request);
        const auto policy = worker.poll(0);
        assert(worker.pending());
        assert(inventory.update(handles, true, [&](Handle id) {
            return Controller{id, id == 2 ? remote : 0u, id == 4};
        }));
        assert(router.identify(inventory.devices()));
        reads = 0;
        const auto mixed = router.frame(inventory.devices(), policy, true, worker.changed(), [&](Handle id) {
            assert(id >= 1 && id <= 3);
            reads |= 1u << id;
            return state[id];
        });
        events.clear();
        assert(output.send(Controls(mixed), [&](std::span<const input_event> batch) {
            assert(events.empty() && batch.size() >= 2);
            assert(batch.back().type == EV_SYN && batch.back().code == SYN_REPORT);
            events.assign(batch.begin(), batch.end() - 1);
            return true;
        }));
        worker.respond(router.report);
        router.sent();
    };
    auto only = [&](int type, int code, int value) {
        assert(events.size() == 1 && events.front().type == type &&
               events.front().code == code && events.front().value == value);
    };
    // Connect a guest with the same button held. No read before permission,
    // no new press on grant and no release until the last source lets go.
    state[1].pressed = state[2].pressed = 16;
    state[2].axes[0].x = 1;
    tick({4, 1});
    only(EV_KEY, BTN_SOUTH, 1);
    tick({4, 1, 2});
    assert(reads == 2 && events.empty());
    request.sessions[0] = remote;
    tick({4, 1, 2});
    only(EV_ABS, ABS_X, 32767);
    assert(reads == 6 && router.report.contributors == 2);
    state[1].pressed = 0;
    tick({4, 2, 1});
    assert(events.empty());
    state[1].pressed = 16;
    request.sessions[0] = 0;
    tick({4, 2, 1});
    only(EV_ABS, ABS_X, 0);
    assert(reads == 2 && !server.report.contributors);
    // A zero session during teardown cannot turn this guest into the host,
    // even if the device moves slots or the previous grant is restored.
    remote = 0;
    request.sessions[0] = 101;
    tick({4, 1, 2});
    assert(!router.report.devices[1].known && reads == 2 && events.empty());
    state[1].pressed = 0;
    tick({4, 2, 1});
    only(EV_KEY, BTN_SOUTH, 0);
    assert(!router.report.devices[0].known && reads == 2);
    remote = 102;
    tick({4, 2, 1});
    assert(reads == 2 && events.empty());
    request.sessions[0] = remote;
    tick({4, 2, 1});
    assert(reads == 6 && events.size() == 2);
    assert(events[0].type == EV_KEY && events[0].code == BTN_SOUTH && events[0].value == 1);
    assert(events[1].type == EV_ABS && events[1].code == ABS_X && events[1].value == 32767);
    tick({4, 1});
    assert(events.size() == 2 && !events[0].value && !events[1].value);
    assert(events[0].type == EV_KEY && events[0].code == BTN_SOUTH);
    assert(events[1].type == EV_ABS && events[1].code == ABS_X);
    tick({4, 1});
    assert(events.empty());
    // Reconnection alone cannot make a guest local. A fresh host pad
    // with a different identity can still join in the vacated slot.
    remote = 0;
    state[2].axes[0].x = 0;
    tick({4, 1, 2});
    assert(!router.report.devices[1].known && reads == 2 && events.empty());
    state[3] = state[2];
    tick({4, 1, 3});
    only(EV_KEY, BTN_SOUTH, 1);
    assert(router.report.devices[1].known && reads == 10);
    request.enabled = 0;
    tick({4, 1, 3});
    only(EV_KEY, BTN_SOUTH, 0);
    assert(reads == 10 && router.report.sampled && !router.report.contributors);
    request.testing = 0;
    tick({4, 1, 3});
    assert(!reads);
}

void checkActivity(Game &game, const Host &host, Policy &policy, auto tick)
{
    auto &steam = game.steam;
    const auto previous = steam;
    const auto &report = host.report;
    const auto &pads = report.devices;
    policy.testing = 1;
    tick();
    tick();
    tick();
    assert(report.ready && !report.contributors && report.controllers == 3);
    assert(pads[2].known && !pads[2].session);
    assert(!pads[0].active && pads[1].active && pads[2].active); // Ignore stick drift.
    assert(!game.button(1, 6)); // A test alone must never redirect actions.
    for (auto &action : steam.actions) action = {};
    // Action reads follow enumeration. Finish the previous frame, report
    // the neutral frame on the next poll and consume its reply.
    tick();
    tick();
    tick();
    assert(!pads[1].active && !pads[2].active && report.controllers == 3);

    // A tap between two polls survives exactly one reply.
    steam.actions[2].pressed = 16;
    game.frame();
    steam.actions[2] = {};
    game.frame();
    tick();
    tick();
    assert(pads[1].active);
    assert(report.sampled && report.peak == 1);
    tick();
    assert(!pads[1].active);
    // Two taps delivered in one heartbeat can still be separate polls.
    steam.actions[2].pressed = 16;
    game.frame();
    steam.actions[2] = {};
    steam.actions[steam.local].pressed = 32;
    game.frame();
    steam.actions[steam.local] = {};
    tick();
    tick();
    assert(pads[1].active && pads[2].active && report.peak == 1);

    // A device replacement must not inherit the previous pad's activity.
    const auto originalGeneration = pads[1].generation;
    steam.actions[2].axes[1].x = .7f;
    game.frame();
    steam.actions[2] = {};
    std::swap(steam.order[1], steam.order[2]);
    tick();
    tick();
    assert(!pads[1].session && pads[2].session == 102 && !pads[1].active && !pads[2].active);
    assert(pads[1].generation != originalGeneration);
    std::swap(steam.order[1], steam.order[2]);
    steam.actions[2].axes[1].x = .7f;
    tick();
    tick();
    tick();
    assert(pads[1].active);
    // Revoke while another pulse is in flight. Blocked pads aren't read.
    const auto reads = steam.reads[2];
    policy.sessions[1] = 0;
    tick();
    assert(!pads[1].active);
    tick();
    assert(!pads[1].active && steam.reads[2] == reads);
    steam.order[0] = 0;
    tick();
    tick();
    assert(!pads[0].known && !pads[0].active && !steam.reads[0]);
    steam = previous;
    policy.sessions[1] = 102;
    policy.testing = 0;
    tick();
    tick();
    assert(!report.ready && !pads[1].active && !pads[2].active);
}
}

int main(int argc, char **argv)
{
    // The helper fixture uses a private endpoint outside the Steam ID
    // range. Exercise its real policy socket with two distinct actions.
    if (argc == 3 && !std::strcmp(argv[1], "--fixture")) {
        Game game;
        const auto pid = std::stoul(argv[2]);
        assert(pid && pid < 0x80000000u);
        game.endpoint = 0x80000000u + pid;
        game.synthetic();
        game.steam.count = 2;
        game.steam.local = 1;
        game.steam.sessionBase = 91;
        game.steam.actions[1].pressed = 16;
        game.steam.actions[2].pressed = 32;
        char command;
        while (std::scanf(" %c", &command) == 1) {
            if (command == 'r') game.steam.order[1] = 3;
            if (command == 'm') game.steam.actions[2].pressed = 16;
            if (command == 'g') game.steam.actions[2].pressed = 32;
            game.frame();
            const bool host = game.button(1, 5);
            const bool guest = game.button(1, customAction);
            std::puts(host ? (guest ? "both" : "host") : (guest ? "guest" : "neither"));
            std::fflush(stdout);
        }
        return 0;
    }
    checkNativeMix();
    checkActionEvents();
    checkGamepadState();
    checkFirstPad();
    checkFirstPadHolds();
    checkFirstPadReconnect();
    checkLive();
    checkLiveHolds();
    Game g;
    if (argc > 1) g.installed(argv[1]);
    else g.synthetic();
    auto &first = g.steam.actions[1];
    auto &second = g.steam.actions[2];
    first = {1 | 16, {{.5f, 0}, {0, 0}}};
    second = {2 | 32, {{0, .4f}, {0, -1}}};
    g.steam.actions[3].pressed = 64;
    Policy policy{0, 0, {101, 102}};
    Host host;
    assert(!host.detected);
    auto tick = [&] {
        host.publish(g.endpoint, policy);
        g.frame();
    };
    tick();
    tick();
    tick();
    assert(host.detected && host.report.controllers == 3 && !host.report.contributors);
    for (unsigned i = 0; i < 3; ++i) {
        const auto &pad = host.report.devices[i];
        assert(pad.known && pad.session == 101 + i && !pad.contributing && !pad.active);
    }
    const auto sessions = g.steam.sessions;
    for (int i = 0; i < 10; ++i) g.frame();
    assert(sessions && g.steam.sessions == sessions && !g.steam.lookups);
    assert(std::ranges::all_of(g.steam.reads, [](unsigned reads) { return !reads; }));
    assert(g.button(1, 5) && !g.button(1, 6));
    // Separate can pass player one to a single controller even when the
    // title only consumes native actions. No emulated slots are involved.
    policy.primary = host.report.devices[0].generation;
    policy.driver = host.report.devices[1].generation;
    tick();
    tick();
    assert(host.report.driver == 2 && !host.report.contributors);
    assert(!host.report.returned); // Enumeration alone does not prove delivery.
    assert(!g.button(1, 5) && g.button(1, customAction));
    g.steam.inactive = 2;
    assert(!g.button(1, 5) && !g.button(1, 6));
    g.steam.inactive = 0;
    assert(g.stick(1, customAction).y == -1 && !g.stick(1, 1).x);
    assert(g.button(2, 6) && !g.button(2, 5) && g.button(3, 7));
    tick();
    tick();
    assert(host.report.driver == 2 && host.report.returned);
    policy.sessions[1] = 0;
    tick();
    assert(g.button(1, 5) && !g.button(1, 6));
    policy.sessions[1] = 102;
    std::swap(g.steam.order[1], g.steam.order[2]);
    tick();
    std::swap(g.steam.order[1], g.steam.order[2]);
    tick();
    tick();
    assert(!host.report.driver && g.button(1, 5) && !g.button(1, 6));
    policy.driver = host.report.devices[1].generation;
    tick();
    assert(!g.button(1, 5));
    policy.driver = policy.primary = 0;
    tick();
    assert(g.button(1, 5) && !g.button(1, 6));
    policy.enabled = 1;
    tick();
    g.steam.inactive = 1;
    assert(!g.button(1, 6));
    g.steam.inactive = 0;
    assert(g.button(1, 6)); // No action-name lookups are required.
    assert(g.button(1, customAction) && g.stick(1, customAction).y == -1 && !g.steam.lookups);
    g.steam.ready = true;
    tick();
    assert(host.report.ready && host.report.controllers == 3);
    assert(g.button(1, 5) && g.button(1, 6) && !g.button(1, 7));
    assert(g.button(1, 1) && g.button(1, 2)); // Independent opaque actions.
    assert(!g.button(2, 5) && g.button(2, 6) && g.button(3, 7));
    assert(g.stick(1, 1).x == .5f && g.stick(1, 2).y == -1);
    second.axes[0].y = 1;
    second.pressed |= 16;
    first.pressed = 0;
    tick();
    tick();
    assert(host.report.ready && host.report.contributors == 2);
    assert(host.report.devices[0].contributing && host.report.devices[1].contributing);
    assert(!host.report.devices[2].contributing);
    assert(g.button(1, 5) && g.stick(1, 1).x == .5f && g.stick(1, 1).y == 0);
    policy.testing = 1;
    tick();
    assert(host.report.contributors == 2 && g.button(1, 6));
    assert(g.stick(1, 1).x == .5f); // A check cannot transfer a held stick.
    tick();
    tick();
    assert(host.report.devices[0].active && host.report.devices[1].active);
    assert(!host.report.devices[2].active && host.report.contributors == 2);
    assert(host.report.devices[1].nativeSample & Device::Returned);
    assert(!(host.report.devices[0].nativeSample & Device::Returned));
    policy.testing = 2;
    g.steam.ready = false;
    tick();
    tick();
    assert(!host.report.sampled && !host.report.devices[1].nativeSample);
    assert(g.button(1, 6));
    g.frame(); // A short read between two replies survives enumeration.
    tick();
    tick();
    assert(host.report.sampled == 2 && (host.report.devices[1].nativeSample & Device::Returned));
    g.steam.ready = true;
    policy.testing = 0;
    tick();
    assert(!host.report.devices[0].active && !host.report.devices[1].active);
    second.pressed = 32;
    first.axes[0].x = .01f;
    g.frame();
    assert(!g.button(1, 5) && g.stick(1, 1).y == 1);
    policy.sessions[1] = 0;
    tick();
    assert(!g.button(1, 6) && !g.stick(1, 2).y);
    policy.sessions[1] = 102;
    tick();
    std::swap(g.steam.order[0], g.steam.order[2]);
    g.frame();
    assert(!g.button(3, 6) && !g.button(1, 6));
    std::swap(g.steam.order[0], g.steam.order[2]);
    g.frame();
    assert(g.button(1, 6));
    // A guest losing its session while still attached is not the host.
    const auto before = g.steam.reads[3];
    g.steam.local = 3;
    tick();
    std::swap(g.steam.order[1], g.steam.order[2]);
    tick();
    tick();
    assert(!host.report.devices[1].known && !host.report.devices[1].contributing);
    assert(g.steam.reads[3] == before && !g.button(1, 7) && g.button(1, 6));
    std::swap(g.steam.order[1], g.steam.order[2]);
    // Both partial and empty lists can be temporary. Losing the session
    // must not make a previously blocked handle eligible after either.
    for (int count : {2, 0}) {
        g.steam.count = count;
        tick();
        g.steam.count = 3;
        tick();
        tick();
        assert(!host.report.devices[2].known && !g.button(1, 7));
        assert(g.steam.reads[3] == before);
    }
    g.steam.actions[4] = g.steam.actions[3];
    g.steam.local = g.steam.order[2] = 4;
    policy.enabled = 0;
    tick();
    checkActivity(g, host, policy, tick);
    policy.enabled = 1;
    first.pressed = 16;
    do {
        tick();
        tick();
        assert(host.report.contributors == 3);
        for (unsigned i = 0; i < 3; ++i) {
            const auto &pad = host.report.devices[i];
            const auto handle = g.steam.order[i];
            assert(pad.known && pad.contributing && !pad.active);
            assert(pad.session == (handle == g.steam.local ? 0 : 100 + handle));
        }
        const auto primary = g.steam.order[0];
        assert(g.button(primary, 5) && g.button(primary, 6) && g.button(primary, 7));
    } while (std::next_permutation(g.steam.order, g.steam.order + 3));
    policy.sessions[1] = 0;
    tick();
    assert(g.button(1, 5) && !g.button(1, 6) && g.button(1, 7));
    policy.sessions[1] = 102;
    policy.sessions[0] = 0;
    tick();
    assert(!g.button(1, 6)); // First guest lost access.
    tick();
    assert(!host.report.contributors && !host.report.devices[2].contributing);
    g.steam.local = 1;
    policy.sessions[0] = 101;
    tick();
    assert(!g.button(1, 6)); // No redirection into an unidentified first slot.
    std::swap(g.steam.order[0], g.steam.order[2]);
    g.steam.count = 2;
    tick();
    g.steam.count = 3;
    std::swap(g.steam.order[0], g.steam.order[2]);
    tick();
    assert(!g.button(1, 6)); // The same guest handle is still unidentified.
    g.steam.local = 0; // Session 101 is identified again.
    tick();
    assert(g.button(1, 6));
    usleep(800000);
    assert(!g.button(1, 6));
    g.frame();
    assert(!g.button(1, 6));
    tick();
    assert(g.button(1, 6));
    // Many games stop polling while the host switches to Multitap.
    // Settings must stay reachable, even with no fresh controller report.
    assert(host.publish(g.endpoint, policy)); // Consume the last in-flight report.
    usleep(1300000);
    assert(!host.publish(g.endpoint, policy) && host.detected);
    assert(host.report == Report{});
    assert(!g.button(1, 6));
    g.frame();
    tick();
    tick();
    tick();
    assert(g.button(1, 6) && host.report.contributors == 2);
    host.reset();
    assert(!host.detected);
    g.frame();
    assert(!g.button(1, 6));
}
