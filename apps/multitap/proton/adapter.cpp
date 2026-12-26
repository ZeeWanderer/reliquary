module;
#include <array>
#include <charconv>
#include <string_view>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <span>
module multitap.wine;
import multitap.gamepad;
using namespace multitap::wine;
namespace wine = multitap::wine;

namespace
{
using namespace multitap::pad;
Entry stock[Calls]{};
unsigned endpoint;

// Even auxiliary reads go through Proton. This keeps native Steam C++
// virtual methods and the lifetime of the interface entirely on its side.
struct Input {
    void *iface;
    uint64_t find(Call method, const char *name) const
    {
        Name request{iface, 0, name};
        return stock[method](&request) == 0 ? request.action : 0;
    }
    bool session(uint64_t handle, uint32_t &id) const
    {
        Remote request{iface, 0, handle};
        if (stock[Session](&request) != 0) return false;
        id = request.session;
        return true;
    }
    template <typename T> T read(Call method, uint64_t handle, uint64_t action) const
    {
        T result{};
        Read<T> request{iface, &result, handle, action};
        return stock[method](&request) == 0 ? result : T{};
    }
};

class SharedActions {
    Client client;
    Report report;
    unsigned selected = 0, activeButtons = 0, activeSticks = 0;
    Mixer mixer;
    State state;
    uint64_t primary = 0;
    std::array<uint64_t, wolf.buttons.size()> digital{};
    std::array<uint64_t, wolf.sticks.size()> analog{};
    std::array<uint64_t, limit> sources{};
    Policy previous;
    unsigned count = 0;
    bool manifest = false;
    void *owner = nullptr;
  public:
    void frame(Input input, const uint64_t *handles, int size)
    {
        if (owner != input.iface) {
            manifest = false;
            count = 0;
            mixer = {};
            owner = input.iface;
        }
        primary = 0;
        sample(input, handles, size, client.poll(endpoint));
        client.respond(report);
    }

  private:
    void sample(Input input, const uint64_t *handles, int size, const Policy &policy)
    {
        report = {};
        if (handles && size > 0 && size <= limit) report.controllers = size;
        if (!handles || size < 1 || size > limit || !policy.enabled) {
            count = 0;
            previous = {};
            mixer = {};
            return;
        }
        if (!manifest) {
            for (unsigned i = 0; i < wolf.buttons.size(); ++i)
                if (!(digital[i] = input.find(ButtonName, wolf.buttons[i]))) return;
            for (unsigned i = 0; i < wolf.sticks.size(); ++i)
                if (!(analog[i] = input.find(StickName, wolf.sticks[i]))) return;
            manifest = true;
        }
        // Session identity may require a round trip to Steam. Refresh on
        // a policy heartbeat or device change, never once per action.
        if (previous != policy || count != unsigned(size) ||
            std::memcmp(sources.data(), handles, size * sizeof(uint64_t))) {
            count = size;
            previous = policy;
            std::memcpy(sources.data(), handles, size * sizeof(uint64_t));
            selected = 0;
            for (int i = 0; i < size; ++i) {
                uint32_t session;
                if (!input.session(handles[i], session)) continue;
                // Steam reports zero for a local pad in any slot. Only the
                // destination is slot-specific, never the host's participation.
                if (!session || policy.allows(session)) selected |= 1u << i;
            }
        }
        // Never redirect a different guest's controls into an unselected guest.
        constexpr auto target = 1u << wolf.destination;
        if (!(selected & target) || selected == target) {
            report.contributors = selected == target;
            mixer = {};
            return;
        }
        activeButtons = activeSticks = 0;
        std::array<Source, limit> inputs{};
        for (int i = 0; i < size; ++i) {
            if (!(selected & (1u << i))) continue;
            auto &source = inputs[report.contributors++];
            source.handle = handles[i];
            for (unsigned j = 0; j < digital.size(); ++j) {
                auto data = input.read<Digital>(Button, handles[i], digital[j]);
                if (!data.bActive) continue;
                activeButtons |= 1u << j;
                if (data.bState) source.state.pressed |= 1u << j;
            }
            for (unsigned j = 0; j < analog.size(); ++j) {
                auto data = input.read<Analog>(wine::Stick, handles[i], analog[j]);
                if (!data.bActive) continue;
                activeSticks |= 1u << j;
                source.state.axes[j] = {data.x, data.y};
            }
        }
        primary = handles[wolf.destination];
        state = mixer.combine({inputs.data(), report.contributors});
    }

  public:
    void button(const Read<Digital> &read) const
    {
        if (!primary || owner != read.input || primary != read.handle || !client.current()) return;
        auto &data = *read.result;
        for (unsigned i = 0; i < digital.size(); ++i)
            if (digital[i] == read.action) {
                data.bState = (state.pressed >> i) & 1;
                data.bActive = (activeButtons >> i) & 1;
                return;
            }
    }

    void stick(const Read<Analog> &read) const
    {
        if (!primary || owner != read.input || primary != read.handle || !client.current()) return;
        auto &data = *read.result;
        for (unsigned i = 0; i < analog.size(); ++i)
            if (analog[i] == read.action) {
                data.x = state.axes[i].x;
                data.y = state.axes[i].y;
                data.bActive = (activeSticks >> i) & 1;
                return;
            }
    }
};

// A game polls and consumes its actions on the same input thread.
thread_local SharedActions sharedActions;

int32_t controllers(void *args)
{
    const auto status = stock[Controllers](args);
    const auto &list = *static_cast<List *>(args);
    sharedActions.frame({list.input}, list.handles, status ? 0 : list.count);
    return status;
}
int32_t button(void *args)
{
    const auto status = stock[Button](args);
    if (!status) sharedActions.button(*static_cast<Read<Digital> *>(args));
    return status;
}
int32_t stick(void *args)
{
    const auto status = stock[wine::Stick](args);
    if (!status) sharedActions.stick(*static_cast<Read<Analog> *>(args));
    return status;
}
}

bool multitap::wine::attach(std::span<Entry> table, uintptr_t base, const char *layout, unsigned app)
{
    std::string_view text = layout ? layout : "";
    constexpr std::string_view profile = "input006-v1 ";
    if (!text.starts_with(profile)) return false;
    text.remove_prefix(profile.size());
    auto number = [&](auto &value) {
        const auto [next, error] = std::from_chars(text.data(), text.data() + text.size(), value);
        if (error != std::errc{}) return false;
        text.remove_prefix(next - text.data());
        if (text.starts_with(' ')) text.remove_prefix(1);
        return true;
    };
    unsigned count, slots[Calls];
    if (!number(count) || count != table.size()) return false;
    for (unsigned i = 0; i < Calls; ++i) {
        uintptr_t offset;
        if (!number(slots[i]) || !number(offset) || slots[i] >= count ||
            reinterpret_cast<uintptr_t>(table[slots[i]]) - base != offset) return false;
        for (unsigned j = 0; j < i; ++j)
            if (slots[j] == slots[i]) return false;
    }
    if (!text.empty()) return false;
    endpoint = app;
    for (unsigned i = 0; i < Calls; ++i) stock[i] = table[slots[i]];
    table[slots[Controllers]] = controllers;
    table[slots[Button]] = button;
    table[slots[Stick]] = stick;
    return true;
}
