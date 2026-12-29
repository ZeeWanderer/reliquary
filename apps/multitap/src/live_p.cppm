module;
#include <QFile>
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <span>
#include <dlfcn.h>
#include <fcntl.h>
#include <linux/uinput.h>
#include <sys/ioctl.h>
#include <unistd.h>

module multitap.steam:live_p;
import :first_p;
import :interface_p;
import multitap.local;
import multitap.gamepad;
import multitap.livepad;
import multitap.nativeinput;
import multitap.gamewindow;

namespace multitap::live
{
using Trial = FirstPad;

bool writable() { return !access("/dev/uinput", W_OK); }

struct Game : GameWindow {
    using GameWindow::GameWindow;
    QString steamRoot() const { return local::steamRoot(); }
};

class Output {
    int fd = -1;
    Controls previous;
  public:
    bool create()
    {
        fd = open("/dev/uinput", O_WRONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0 || ioctl(fd, UI_SET_EVBIT, EV_KEY) || ioctl(fd, UI_SET_EVBIT, EV_ABS)) return false;
        for (auto code : Controls::buttons)
            if (ioctl(fd, UI_SET_KEYBIT, code)) return false;
        for (const auto code : Controls::axes) {
            uinput_abs_setup axis{};
            axis.code = code;
            if (code == ABS_HAT0X || code == ABS_HAT0Y) {
                axis.absinfo.minimum = -1;
                axis.absinfo.maximum = 1;
            } else if (code == ABS_Z || code == ABS_RZ) {
                axis.absinfo.maximum = 255;
            } else {
                axis.absinfo.minimum = -32768;
                axis.absinfo.maximum = 32767;
                axis.absinfo.flat = 128;
            }
            if (ioctl(fd, UI_SET_ABSBIT, code) || ioctl(fd, UI_ABS_SETUP, &axis)) return false;
        }
        uinput_setup setup{};
        // SDL's Xbox 360 mapping, including both hats and independent triggers.
        setup.id = {BUS_USB, 0x045e, 0x028e, 0x0114};
        std::snprintf(setup.name, sizeof(setup.name), "Multitap Shared Controller");
        return !ioctl(fd, UI_SET_PHYS, "multitap/shared") && !ioctl(fd, UI_DEV_SETUP, &setup) &&
               !ioctl(fd, UI_DEV_CREATE);
    }

    bool send(const Controls &next)
    {
        return previous.send(next, [this](std::span<const input_event> events) {
            return write(fd, events.data(), events.size_bytes()) == ssize_t(events.size_bytes());
        });
    }

    ~Output()
    {
        if (fd < 0) return;
        send(Controls{});
        ioctl(fd, UI_DEV_DESTROY);
        close(fd);
    }
};

// Linux SteamClient021 with the public SteamInput006 interface. Only the
// worker's own Steam pipe has a game context. Never set an action set,
// configuration or input permission from this connection.
using native::Digital;
using native::Analog;
class Reader {
    Interface client, input;
    void *library = nullptr;
    int pipe = 0, user = 0;
    bool initialized = false;
    std::array<Handle, pad::buttons.size()> buttons{};
    std::array<Handle, pad::sticks.size()> sticks{};
    Inventory inventory;
    static inline thread_local native::Events *collecting = nullptr;
    static void receive(native::ActionEvent *event)
    {
        if (event && collecting) collecting->observe(*event);
    }
    const bool checking;
    const unsigned app;
  public:
    Reader(unsigned id, pad::Worker mode) : checking(mode == pad::Worker::Check), app(id) {}

    bool open()
    {
        const auto path = (local::steamRoot() + "/linux64/steamclient.so").toUtf8();
        if (!library) library = dlopen(path.constData(), RTLD_LOCAL | RTLD_NOW);
        if (!library) return false;
        const auto factory = reinterpret_cast<void *(*)(const char *, int *)>(dlsym(library, "CreateInterface"));
        if (!factory || !(client.object = factory("SteamClient021", nullptr)) ||
            !(pipe = client.call<int>(0)) || !(user = client.call<int>(2, pipe))) return false;
        Interface utils{client.call<void *>(9, pipe, "SteamUtils010")};
        if (utils.call<unsigned>(9) != app) return false;
        input.object = client.call<void *>(36, user, pipe, "SteamInput006");
        initialized = input.call<bool>(0, true);
        if (initialized && checking) input.call<void>(8, &receive);
        return initialized;
    }
    void close()
    {
        if (initialized) input.call<bool>(1);
        if (user) client.call<void>(4, pipe, user);
        if (pipe) client.call<bool>(1, pipe);
        initialized = false;
        user = pipe = 0;
        input = {};
        client = {};
    }
    ~Reader() { close(); }
    bool reconnect()
    {
        close();
        return open();
    }
    bool actions()
    {
        for (unsigned i = 0; i < buttons.size(); ++i)
            if (!(buttons[i] = input.call<Handle>(16, pad::buttons[i]))) return false;
        for (unsigned i = 0; i < sticks.size(); ++i)
            if (!(sticks[i] = input.call<Handle>(20, pad::sticks[i]))) return false;
        return true;
    }
    auto manifest() const
    {
        std::array<Handle, pad::buttons.size() + pad::sticks.size()> result{};
        auto next = std::copy(buttons.begin(), buttons.end(), result.begin());
        std::copy(sticks.begin(), sticks.end(), next);
        return result;
    }
    int describe(Handle id, native::Context &context, bool permitted) const
    {
        if (permitted) {
            context.set = input.call<Handle>(11, id);
            if (context.set) context.count = input.call<int>(15, id, context.layers.data());
        }
        return native::verifiedSlot(id, input.call<int>(39, id),
                                    [this](int index) { return input.call<Handle>(38, index); });
    }
    bool list(std::span<const Controller> &pads, bool refresh, native::Events *events = nullptr)
    {
        collecting = events;
        input.call<void>(3, true);
        collecting = nullptr;
        Handle handles[pad::limit]{};
        int n = input.call<int>(6, handles);
        if (n < 0 || n > pad::limit) return false;
        if (!inventory.update({handles, unsigned(n)}, refresh, [this](Handle id) {
                const auto type = input.call<unsigned>(37, id);
                return Controller{id, input.call<unsigned>(45, id), type == 2, true, type};
            })) return false;
        pads = inventory.devices();
        return true;
    }
    pad::State read(Handle id)
    {
        pad::State state;
        for (unsigned i = 0; i < buttons.size(); ++i) {
            auto v = input.call<Digital>(17, id, buttons[i]);
            if (v.active && v.pressed) state.pressed |= 1u << i;
        }
        for (unsigned i = 0; i < sticks.size(); ++i) {
            auto v = input.call<Analog>(21, id, sticks[i]);
            if (v.active) state.axes[i] = {v.x, v.y};
        }
        return state;
    }
};
}
