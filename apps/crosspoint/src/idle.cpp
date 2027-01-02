module;
#include <QObject>
#include <QSocketNotifier>
#include <QTimer>
#include <cerrno>
#include <cstring>
#include <functional>
#include <memory>
#include <utility>
#ifdef CROSSPOINT_IDLE
#include <wayland-client.h>
#include "ext-idle-notify-client.h"
#endif

module crosspoint.idle;

namespace crosspoint
{
class Idle::Impl final : public QObject
{
public:
    Impl(int idle, int dark, Notify callback) : notify(std::move(callback))
    {
#ifdef CROSSPOINT_IDLE
        first.delay = idle;
        last.delay = dark;
        display = wl_display_connect(nullptr);
        if (display) {
            const auto fd = wl_display_get_fd(display);
            auto *reader = new QSocketNotifier(fd, QSocketNotifier::Read, this);
            writer = new QSocketNotifier(fd, QSocketNotifier::Write, this);
            connect(reader, &QSocketNotifier::activated, this, [this, reader] {
                if (wl_display_dispatch(display) < 0 || !flush() || failed) {
                    reader->setEnabled(false);
                    writer->setEnabled(false);
                    notify(Phase::Unavailable);
                    return;
                }
                const auto phase = last.elapsed ? Phase::Dark : first.elapsed ? Phase::Inactive : Phase::Active;
                if (phase != previous) {
                    previous = phase;
                    notify(phase);
                }
            });
            connect(writer, &QSocketNotifier::activated, this, [this, reader] {
                if (!flush()) {
                    reader->setEnabled(false);
                    writer->setEnabled(false);
                    notify(Phase::Unavailable);
                }
            });
            registry = wl_display_get_registry(display);
            static constexpr wl_registry_listener globals{add, remove};
            wl_registry_add_listener(registry, &globals, this);
            sync = wl_display_sync(display);
            static constexpr wl_callback_listener ready{setup};
            wl_callback_add_listener(sync, &ready, this);
            if (flush())
                return;
            reader->setEnabled(false);
            writer->setEnabled(false);
        }
#endif
        QTimer::singleShot(0, this, [this] { notify(Phase::Unavailable); });
    }
    bool ready() const
    {
#ifdef CROSSPOINT_IDLE
        return !failed && (first.watch || last.watch);
#else
        return false;
#endif
    }
#ifdef CROSSPOINT_IDLE
    ~Impl() override
    {
        if (!display)
            return;
        if (sync)
            wl_callback_destroy(sync);
        for (auto *alarm : {&first, &last})
            if (alarm->watch)
                ext_idle_notification_v1_destroy(alarm->watch);
        if (notifier)
            ext_idle_notifier_v1_destroy(notifier);
        if (seat)
            wl_seat_destroy(seat);
        wl_registry_destroy(registry);
        wl_display_disconnect(display);
    }

private:
    struct Alarm {
        int delay = 0;
        bool elapsed = false;
        ext_idle_notification_v1 *watch = nullptr;
    } first, last;
    Phase previous = Phase::Active;
    wl_display *display = nullptr;
    wl_registry *registry = nullptr;
    wl_callback *sync = nullptr;
    wl_seat *seat = nullptr;
    ext_idle_notifier_v1 *notifier = nullptr;
    uint32_t seatName = 0, notifierName = 0;
    bool failed = false;
    QSocketNotifier *writer = nullptr;

    bool flush()
    {
        const bool pending = wl_display_flush(display) < 0;
        if (pending && errno != EAGAIN)
            return false;
        writer->setEnabled(pending);
        return true;
    }
    static void add(void *data, wl_registry *list, uint32_t name, const char *api, uint32_t version)
    {
        auto &self = *static_cast<Impl *>(data);
        if (!self.seat && !std::strcmp(api, wl_seat_interface.name)) {
            self.seat = static_cast<wl_seat *>(wl_registry_bind(list, name, &wl_seat_interface, 1));
            self.seatName = name;
        } else if (!self.notifier && !std::strcmp(api, ext_idle_notifier_v1_interface.name)) {
            self.notifier = static_cast<ext_idle_notifier_v1 *>(wl_registry_bind(
                list, name, &ext_idle_notifier_v1_interface, version >= 2 ? 2 : 1));
            self.notifierName = name;
        }
    }
    static void remove(void *data, wl_registry *, uint32_t name)
    {
        auto &self = *static_cast<Impl *>(data);
        if (name == self.seatName || name == self.notifierName)
            self.failed = true;
    }
    static void setup(void *data, wl_callback *done, uint32_t)
    {
        auto &self = *static_cast<Impl *>(data);
        wl_callback_destroy(done);
        self.sync = nullptr;
        if (!self.seat || !self.notifier || self.failed) {
            self.failed = true;
            return;
        }
        static constexpr ext_idle_notification_v1_listener events{
            [](void *data, auto *) { static_cast<Alarm *>(data)->elapsed = true; },
            [](void *data, auto *) { static_cast<Alarm *>(data)->elapsed = false; }};
        for (auto *alarm : {&self.first, &self.last}) {
            if (!alarm->delay)
                continue;
            // Version 2 tracks actual input even when a game inhibits display sleep.
            if (ext_idle_notifier_v1_get_version(self.notifier) >= 2)
                alarm->watch = ext_idle_notifier_v1_get_input_idle_notification(
                    self.notifier, alarm->delay, self.seat);
            else
                alarm->watch = ext_idle_notifier_v1_get_idle_notification(
                    self.notifier, alarm->delay, self.seat);
            ext_idle_notification_v1_add_listener(alarm->watch, &events, alarm);
        }
    }
#endif
    Notify notify;
};

bool Idle::supported()
{
#ifdef CROSSPOINT_IDLE
    return true;
#else
    return false;
#endif
}
Idle::Idle(int inactiveMs, int darkMs, Notify notify)
    : impl(std::make_unique<Impl>(inactiveMs, darkMs, std::move(notify))) {}
Idle::~Idle() = default;
bool Idle::ready() const { return impl->ready(); }
} // namespace crosspoint
