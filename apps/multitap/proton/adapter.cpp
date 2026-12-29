module;
#include <array>
#include <charconv>
#include <algorithm>
#include <string_view>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <span>
module multitap.wine;
import multitap.gamepad;
import multitap.actions;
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
    bool session(uint64_t handle, uint32_t &id) const
    {
        Remote request{iface, 0, handle};
        if (stock[Session](&request) != 0) return false;
        id = request.session;
        return true;
    }
    template <typename T> bool read(Call method, uint64_t handle, uint64_t action, T &result) const
    {
        Read<T> request{iface, &result, handle, action};
        return stock[method](&request) == 0;
    }
};

class SharedActions {
    Client client;
    Report report;
    unsigned selected = 0, generation = 0, pulse = 0;
    bool returned = false, testing = false;
    std::array<uint64_t, limit> sources{};
    GuestHandles guests;
    Activity activity;
    void *owner = nullptr;
    multitap::native::ActionMixer mixer;
    unsigned sampled = 0, changedBy = 0;

    void clearCheck()
    {
        sampled = changedBy = pulse = 0;
        activity = {};
    }

    void refresh(Input input, const uint64_t *handles, unsigned size, const Policy &policy)
    {
        // Starting a diagnostic check must not reset a held stick.
        bool changed = size != report.controllers;
        const auto previous = selected;
        Report next{.controllers = size};
        selected = 0;
        for (unsigned i = 0; i < size; ++i) {
            auto &d = next.devices[i];
            const auto id = handles[i];
            if (id && input.session(id, d.session) && guests.identify(id, d.session)) {
                d.known = 1;
                if (policy.permits(d.known, d.session)) selected |= 1u << i;
            }
            const auto &old = report.devices[i];
            if (i >= report.controllers || sources[i] != id || d.known != old.known || d.session != old.session) {
                d.generation = ++generation;
                changed = true;
            } else d.generation = old.generation;
        }
        std::copy_n(handles, size, sources.begin());
        testing = policy.testing;
        if ((selected & 1) && policy.enabled) {
            for (unsigned i = 0; i < size; ++i) {
                next.devices[i].contributing = (selected >> i) & 1;
                next.contributors += next.devices[i].contributing;
            }
        } else if ((selected & 1) && policy.driver && policy.primary == next.devices[0].generation) {
            for (unsigned i = 1; i < size; ++i)
                if ((selected & (1u << i)) && next.devices[i].generation == policy.driver)
                    next.driver = i + 1;
        }
        changed |= previous != selected || next.driver != report.driver || next.contributors != report.contributors;
        if (changed || client.changed()) clearCheck();
        if (changed) {
            mixer = {};
            returned = false;
        }
        report = next;
    }

  public:
    void frame(Input input, const uint64_t *handles, int size)
    {
        if (owner != input.iface) {
            guests = {};
            report = {};
            clearCheck();
            mixer = {};
            returned = false;
            owner = input.iface;
        }
        const auto policy = client.poll(endpoint);
        bool valid = handles && size > 0 && size <= limit;
        for (int i = 0; valid && i < size; ++i)
            valid = handles[i] && std::find(handles, handles + i, handles[i]) == handles + i;
        if (!valid || !policy.sent) {
            // A game can stop polling while the host chooses a controller.
            // Retain only unchanged identities across a socket timeout.
            // Re-read every session before considering a fresh request.
            if (!valid || report.controllers != unsigned(size) ||
                !std::equal(handles, handles + size, sources.begin())) report = {};
            selected = 0;
            report.driver = report.contributors = report.returned = report.ready = 0;
            report.sampled = 0;
            for (auto &d : report.devices) d.contributing = d.nativeSample = 0;
            clearCheck();
            mixer = {};
            returned = testing = false;
        } else {
            if (testing && pulse) activity.observe(pulse, report);
            if (client.pending() || report.controllers != unsigned(size) ||
                !std::equal(handles, handles + size, sources.begin()))
                refresh(input, handles, size, policy);
            report.ready = policy.enabled || policy.testing || policy.driver;
            report.sampled = testing && sampled ? policy.testing : 0;
            for (unsigned i = 0; i < report.controllers; ++i)
                report.devices[i].nativeSample = (sampled >> i & 1) * Device::Sampled |
                                                 (changedBy >> i & 1) * Device::Returned;
            report.returned = returned;
        }
        if (client.pending()) {
            activity.write(report);
            client.respond(report);
            clearCheck();
        }
        pulse = 0;
    }

    template<class T> void action(const Read<T> &read, Call method)
    {
        if ((!testing && report.contributors < 2 && !report.driver) ||
            !report.controllers || owner != read.input || !read.action || !read.result ||
            read.handle != sources[0] || !client.current()) return;
        const multitap::native::Sources inputs{
            {sources.data(), report.controllers}, selected, report.contributors > 1, testing, report.driver};
        const auto result = mixer.read(inputs, read.action, *read.result,
            [&](uint64_t handle, uint64_t action, T &sample) {
                return Input{owner}.read(method, handle, action, sample);
            }, [&] { return client.current(); });
        returned |= result.changed || result.handed;
        if (testing) {
            sampled |= result.sampled;
            pulse |= result.activity;
            changedBy |= result.changed;
        }
    }
};

// A game polls and consumes its actions on the same input thread.
thread_local SharedActions sharedActions;

int32_t controllers(void *args)
{
    const auto status = stock[Controllers](args);
    const auto &list = *static_cast<List *>(args);
    sharedActions.frame({list.input}, list.handles, status ? -1 : list.count);
    return status;
}
int32_t button(void *args)
{
    const auto status = stock[Button](args);
    if (!status) sharedActions.action(*static_cast<Read<Digital> *>(args), Button);
    return status;
}
int32_t stick(void *args)
{
    const auto status = stock[wine::Stick](args);
    if (!status) sharedActions.action(*static_cast<Read<Analog> *>(args), wine::Stick);
    return status;
}
}

bool multitap::wine::attach(std::span<Entry> table, uintptr_t base, const char *layout, unsigned app)
{
    std::string_view text = layout ? layout : "";
    const auto version = text.substr(0, text.find(' '));
    if ((version != "input006-v2" && version != "input006-split-v2") || version == text) return false;
    text.remove_prefix(version.size() + 1);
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
        if (!number(slots[i]) || !number(offset) || slots[i] >= count || !table[slots[i]] ||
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
