// Run with a synthetic Wine table in CI or with an installed Proton
// bridge under the actual launch wrapper in an isolated network namespace.
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <span>
#include <sstream>
#include <string>
#include <unistd.h>
#undef NDEBUG
#include <cassert>
import multitap.gamepad;
import multitap.wine;

using namespace multitap::pad;
namespace w = multitap::wine;
namespace
{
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
    State actions[4]{};
    bool ready = false;
    uint64_t local = 0;

    int32_t GetConnectedControllers(uint64_t *handles)
    {
        std::memcpy(handles, order, sizeof(order));
        return 3;
    }
    uint32_t GetRemotePlaySessionID(uint64_t handle) { return handle == local ? 0 : 100 + handle; }
    uint64_t GetDigitalActionHandle(const char *name)
    {
        for (unsigned i = 0; ready && i < wolf.buttons.size(); ++i)
            if (!std::strcmp(name, wolf.buttons[i])) return i + 1;
        return 0;
    }
    uint64_t GetAnalogActionHandle(const char *name) { return !std::strcmp(name, "point") ? 2 : 1; }
    w::Digital GetDigitalActionData(uint64_t handle, uint64_t button)
    {
        return {int8_t((actions[handle].pressed >> (button - 1)) & 1), 1};
    }
    w::Analog GetAnalogActionData(uint64_t handle, uint64_t axis)
    {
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
        std::array<w::Entry, 8> table{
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
            [](void *args) {
                auto &r = *static_cast<w::Name *>(args);
                r.action = static_cast<FakeInput *>(r.input)->GetDigitalActionHandle(r.name);
                return 0;
            },
            [](void *args) {
                auto &r = *static_cast<w::Name *>(args);
                r.action = static_cast<FakeInput *>(r.input)->GetAnalogActionHandle(r.name);
                return 0;
            },
            [](void *) { return 43; },
        };
        std::string plan = "input006-v1 8";
        for (unsigned i = 1; i <= w::Calls; ++i)
            plan += " " + std::to_string(i) + " " + std::to_string(uintptr_t(table[i]));
        auto original = table;
        for (auto invalid : {std::string("input006-v2 8"), plan + " extra", plan.substr(0, plan.size()-1)}) {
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
        endpoint = wolf.app;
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
        assert(abi == "input006-v1" && count <= w::capacity);
        for (auto &slot : slots) {
            uintptr_t offset;
            plan >> slot >> offset;
            assert(plan && slot < count);
        }
        auto table = entries(bridge, "__wine_unix_call_funcs");
        auto original = entries(stock, "__wine_unix_call_funcs");
        for (unsigned i = 0; i < count; ++i)
            assert((table[i] != original[i]) == (i == slots[0] || i == slots[1] || i == slots[2]));
        assert(std::equal(entries(stock, "__wine_unix_call_wow64_funcs"),
                          entries(stock, "__wine_unix_call_wow64_funcs") + count,
                          entries(bridge, "__wine_unix_call_wow64_funcs")));
        for (unsigned i = 0; i < w::Calls; ++i) read[i] = table[slots[i]];
    }

    void frame()
    {
        w::List p{&steam, 0, handles};
        assert(!read[w::Controllers](&p));
        assert(p.count == 3 && !std::memcmp(handles, steam.order, sizeof(steam.order)));
    }
    bool button(uint64_t handle, uint64_t action)
    {
        w::Digital data{};
        w::Read<w::Digital> p{&steam, &data, handle, action};
        assert(!read[w::Button](&p));
        return data.bActive && data.bState;
    }
    Stick stick(uint64_t handle, uint64_t action)
    {
        w::Analog data{};
        w::Read<w::Analog> p{&steam, &data, handle, action};
        assert(!read[w::Stick](&p));
        assert(data.bActive && data.eMode == 6);
        return {data.x, data.y};
    }
};
}

int main(int argc, char **argv)
{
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
    assert(g.button(1, 5) && !g.button(1, 6));
    policy.enabled = 1;
    tick();
    assert(!g.button(1, 6)); // Action handles are not ready.
    g.steam.ready = true;
    tick();
    assert(g.button(1, 5) && g.button(1, 6) && !g.button(1, 7));
    assert(!g.button(1, 1) && !g.button(1, 2)); // Opposing D-pad inputs.
    assert(!g.button(2, 5) && g.button(2, 6) && g.button(3, 7));
    assert(g.stick(1, 1).x == .5f && g.stick(1, 2).y == -1);
    second.axes[0].y = 1;
    second.pressed |= 16;
    first.pressed = 0;
    tick();
    tick();
    assert(host.report.contributors == 2);
    assert(g.button(1, 5) && g.stick(1, 1).x == .5f && g.stick(1, 1).y == 0);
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
    // Host plus two guests. The host can be last when both guests
    // connected before the host switched their controller on.
    g.steam.local = 3;
    policy.enabled = 0;
    tick();
    policy.enabled = 1;
    first.pressed = 16;
    do {
        tick();
        tick();
        assert(host.report.contributors == 3);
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
    g.steam.local = 1;
    policy.sessions[0] = 101;
    tick();
    assert(g.button(1, 6)); // The first slot is now a local controller.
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
