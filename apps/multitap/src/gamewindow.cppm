module;
#include <QFile>
#include <QFileInfo>
#include <QElapsedTimer>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <poll.h>
#include <sys/syscall.h>
#include <unistd.h>
#include <xcb/xcb.h>

export module multitap.gamewindow;
import multitap.gamepad;

export namespace multitap::live
{
// The separate debugger experiment remains restricted to its validated image.

// A pidfd ties both routes to the XWayland game even if Steam counts us.
class GameWindow {
    const unsigned appId;
    const bool trial;
    xcb_connection_t *display = nullptr;
    xcb_window_t window = 0;
    int pid = -1;
    unsigned ownerPid = 0;
    xcb_atom_t app = 0, owner = 0, clients = 0;
    xcb_window_t root = 0;
    QElapsedTimer rescan;
    bool active = false;
    unsigned queries = 0;

    // Linux distinguishes a job-control stop (T) from a debugger stop (t).
    // Never try to wake a process still controlled by another debugger.
    char untracedState() const
    {
        if (!ownerPid || pid < 0) return 0;
        QFile status("/proc/" + QString::number(ownerPid) + "/status");
        if (!status.open(QIODevice::ReadOnly)) return 0;
        char state = 0;
        for (const auto &line : status.readAll().split('\n')) {
            if (line.startsWith("State:") && line.size() > 7) state = line.at(7);
            if (line.startsWith("TracerPid:")) return line.mid(10).trimmed() == "0" ? state : 0;
        }
        return 0;
    }

    xcb_atom_t atom(const char *name)
    {
        auto *reply = xcb_intern_atom_reply(display, xcb_intern_atom(display, 1, std::strlen(name), name), nullptr);
        const auto id = reply ? reply->atom : 0;
        std::free(reply);
        return id;
    }

    unsigned property(xcb_window_t w, xcb_atom_t name)
    {
        auto request = xcb_get_property(display, 0, w, name, XCB_ATOM_CARDINAL, 0, 1);
        auto *reply = xcb_get_property_reply(display, request, nullptr);
        unsigned value = 0;
        if (reply && reply->format == 32 && reply->value_len == 1)
            std::memcpy(&value, xcb_get_property_value(reply), sizeof(value));
        std::free(reply);
        return value;
    }

    xcb_window_t focus()
    {
        ++queries;
        auto *reply = xcb_get_input_focus_reply(display, xcb_get_input_focus(display), nullptr);
        const auto result = reply ? reply->focus : 0;
        std::free(reply);
        return result;
    }

    void discover()
    {
        rescan.start();
        active = false;
        window = 0;
        const auto current = focus();
        auto request = xcb_get_property(display, 0, root, clients, XCB_ATOM_WINDOW, 0, 4096);
        auto *reply = xcb_get_property_reply(display, request, nullptr);
        if (!reply) return;
        const auto *windows = static_cast<xcb_window_t *>(xcb_get_property_value(reply));
        unsigned candidate = 0;
        for (unsigned i = 0; reply->format == 32 && i < reply->value_len; ++i) {
            if (property(windows[i], app) != appId) continue;
            const auto process = property(windows[i], owner);
            if (process <= 1 || (ownerPid && process != ownerPid)) continue;
            QFile name("/proc/" + QString::number(process) + "/comm");
            if (!name.open(QIODevice::ReadOnly) || QFileInfo(name).ownerId() != getuid()) continue;
            if (trial && (appId != pad::trialApp || name.read(24).trimmed() != QByteArrayView(pad::trialExecutable).first(15))) continue;
            // Subscribe to every matching window. A splash can stay mapped
            // while focus moves to the real game in the same process.
            const uint32_t masks = XCB_EVENT_MASK_FOCUS_CHANGE | XCB_EVENT_MASK_STRUCTURE_NOTIFY |
                                   XCB_EVENT_MASK_PROPERTY_CHANGE;
            xcb_change_window_attributes(display, windows[i], XCB_CW_EVENT_MASK, &masks);
            if (!window || windows[i] == current) {
                window = windows[i];
                candidate = process;
            }
        }
        std::free(reply);
        if (!window) return;
        if (pid < 0) {
            pid = syscall(SYS_pidfd_open, candidate, 0);
            if (pid < 0) return;
            ownerPid = candidate;
        }
        // Subscribe before checking focus again so transitions cannot be lost.
        active = focus() == window && property(window, owner) == ownerPid && property(window, app) == appId;
    }

  public:
    explicit GameWindow(unsigned app = pad::trialApp, bool restricted = true) : appId(app), trial(restricted) {}
    GameWindow(const GameWindow &) = delete;
    ~GameWindow()
    {
        if (pid >= 0) close(pid);
        if (display) xcb_disconnect(display);
    }

    bool open()
    {
        if (!display) {
            display = xcb_connect(nullptr, nullptr);
            if (!valid()) return false;
            root = xcb_setup_roots_iterator(xcb_get_setup(display)).data->root;
            const uint32_t mask = XCB_EVENT_MASK_PROPERTY_CHANGE;
            xcb_change_window_attributes(display, root, XCB_CW_EVENT_MASK, &mask);
        }
        if (!valid()) return false;
        if (!app) app = atom("STEAM_GAME");
        if (!owner) owner = atom("_NET_WM_PID");
        if (!clients) clients = atom("_NET_CLIENT_LIST");
        if (!app || !owner || !clients) return false;
        discover();
        return pid >= 0;
    }

    bool valid() const { return display && !xcb_connection_has_error(display); }
    unsigned processId() const { return ownerPid; }
    bool canStartTrial() const
    {
        const auto state = untracedState();
        return state == 'S' || state == 'R' || state == 'D';
    }
    bool resumeFailedStart() const
    {
        // Use the original pidfd even if the process has since exited.
        return untracedState() == 'T' && syscall(SYS_pidfd_send_signal, pid, SIGCONT, nullptr, 0) == 0;
    }
    unsigned focusQueries() const { return queries; }

    bool running() const
    {
        pollfd watch{pid, POLLIN, 0};
        return pid >= 0 && poll(&watch, 1, 0) == 0 && valid();
    }

    bool focused()
    {
        bool refresh = false;
        while (auto *event = xcb_poll_for_event(display)) {
            switch (event->response_type & 0x7f) {
            case XCB_PROPERTY_NOTIFY: {
                const auto *change = reinterpret_cast<xcb_property_notify_event_t *>(event);
                refresh |= change->window == root ? change->atom == clients :
                           change->atom == owner || change->atom == app;
                break;
            }
            case XCB_FOCUS_IN: case XCB_FOCUS_OUT:
            case XCB_DESTROY_NOTIFY: case XCB_UNMAP_NOTIFY: case XCB_MAP_NOTIFY:
                refresh = true;
                break;
            }
            std::free(event);
        }
        if (refresh || (!window && rescan.hasExpired(250))) discover();
        return active && valid();
    }
};
}
