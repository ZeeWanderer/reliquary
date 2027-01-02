module;
#include <QDBusUnixFileDescriptor>
#include <QLibrary>
#include <QSocketNotifier>
#include <QTimer>
#include <cstdint>
#include <fcntl.h>
#include <memory>
#include <utility>

module crosspoint.textoutput;
import crosspoint.portal;

namespace crosspoint
{
namespace
{
// Optional libei.so.1 sender ABI. Older installations lack the 1.6 text
// functions. Resolve them before showing a desktop approval prompt.
struct Context;
struct Event;
struct Seat;
struct Device;
enum EventType : unsigned {
    Disconnect = 2, SeatAdded = 3, DeviceRemoved = 6,
    DevicePaused = 7, DeviceResumed = 8
};
enum Capability : unsigned { Text = 1u << 6 };
struct Sender {
    QLibrary library{"ei", 1};
    Context *(*create)(void *);
    Context *(*destroy)(Context *);
    void (*name)(Context *, const char *);
    int (*setup)(Context *, int);
    int (*descriptor)(Context *);
    void (*dispatch)(Context *);
    uint64_t (*now)(Context *);
    Event *(*next)(Context *);
    Event *(*release)(Event *);
    EventType (*type)(Event *);
    Seat *(*seat)(Event *);
    bool (*offers)(Seat *, Capability);
    void (*bind)(Seat *, ...);
    Device *(*device)(Event *);
    bool (*provides)(Device *, Capability);
    Device *(*retain)(Device *);
    Device *(*drop)(Device *);
    void (*start)(Device *, uint32_t);
    void (*stop)(Device *);
    void (*utf8)(Device *, const char *);
    void (*keysym)(Device *, uint32_t, bool);
    void (*frame)(Device *, uint64_t);

    bool load()
    {
        const auto get = [this]<typename T>(T &fn, const char *symbol) {
            fn = reinterpret_cast<T>(library.resolve(symbol));
            return fn != nullptr;
        };
        return get(utf8, "ei_device_text_utf8") && get(keysym, "ei_device_text_keysym") &&
            get(create, "ei_new_sender") && get(destroy, "ei_unref") && get(name, "ei_configure_name") &&
            get(setup, "ei_setup_backend_fd") && get(descriptor, "ei_get_fd") &&
            get(dispatch, "ei_dispatch") && get(now, "ei_now") && get(next, "ei_get_event") &&
            get(release, "ei_event_unref") && get(type, "ei_event_get_type") &&
            get(seat, "ei_event_get_seat") && get(offers, "ei_seat_has_capability") &&
            get(bind, "ei_seat_bind_capabilities") && get(device, "ei_event_get_device") &&
            get(provides, "ei_device_has_capability") && get(retain, "ei_device_ref") &&
            get(drop, "ei_device_unref") && get(start, "ei_device_start_emulating") &&
            get(stop, "ei_device_stop_emulating") && get(frame, "ei_device_frame");
    }
};
}

class TextOutput::Impl final : public QObject
{
public:
    explicit Impl(Status status) : status(std::move(status)) {}
    Status status;
    class Session;
    Session *session = nullptr;
    void stop();
};

class TextOutput::Impl::Session final : public QObject
{
    Impl &owner;
    Sender api;
    Context *context = nullptr;
    Device *device = nullptr;
    QSocketNotifier *watch = nullptr;
    QTimer deadline;
    Portal portal{Portal::Kind::Keyboard,
        [this](const QDBusUnixFileDescriptor &fd, const QString &) { attach(fd); },
        [this](const QString &reason) { fail(reason); }};

    void fail(const QString &reason)
    {
        if (owner.session != this)
            return;
        owner.stop();
        owner.status(reason);
    }

    void attach(const QDBusUnixFileDescriptor &remote)
    {
        if (owner.session != this)
            return;
        context = api.create(nullptr);
        if (!context)
            return fail("Cannot initialize text output.");
        api.name(context, "Crosspoint macro text");
        // libei takes ownership, including on setup failure.
        const int fd = fcntl(remote.fileDescriptor(), F_DUPFD_CLOEXEC, 3);
        if (fd < 0 || api.setup(context, fd) != 0 || api.descriptor(context) < 0)
            return fail("Cannot connect to desktop text input.");
        watch = new QSocketNotifier(api.descriptor(context), QSocketNotifier::Read, this);
        connect(watch, &QSocketNotifier::activated, this, &Session::read);
        deadline.start(5000);
        read();
    }

    void read()
    {
        if (!context)
            return;
        api.dispatch(context);
        const bool wasReady = device != nullptr;
        while (auto *event = api.next(context)) {
            const auto kind = api.type(event);
            if (kind == SeatAdded) {
                auto *seat = api.seat(event);
                if (api.offers(seat, Text))
                    api.bind(seat, Text, nullptr);
            } else if (kind == DeviceResumed && !device && api.provides(api.device(event), Text)) {
                device = api.retain(api.device(event));
                api.start(device, 1);
            } else if (kind == Disconnect ||
                       (device && (kind == DevicePaused || kind == DeviceRemoved) && api.device(event) == device)) {
                api.release(event);
                if (device)
                    device = api.drop(device);
                return fail("Text access ended. Choose Allow text to reconnect.");
            }
            api.release(event);
        }
        if (device && !wasReady) {
            deadline.stop();
            owner.status({});
        }
    }

public:
    explicit Session(Impl &owner) : QObject(&owner), owner(owner)
    {
        deadline.setSingleShot(true);
        connect(&deadline, &QTimer::timeout, this, [this] {
            fail("This desktop did not offer Unicode text input.");
        });
    }
    void begin()
    {
        if (!api.load())
            return fail("Install libei 1.6 or newer for text macros.");
        portal.start();
    }
    void shutdown()
    {
        deadline.stop();
        if (watch)
            watch->setEnabled(false);
        if (device) {
            api.stop(device);
            device = api.drop(device);
        }
        if (context)
            context = api.destroy(context);
        portal.stop();
    }
    bool ready() const { return device; }
    bool send(const QString &scalar)
    {
        if (!device || scalar.isEmpty() || scalar.size() > 2 || !scalar.isValidUtf16() ||
            (scalar.size() == 2 && !scalar.front().isHighSurrogate()) ||
            scalar.front().isNull() || scalar == "\r")
            return false;
        if (scalar == "\n") {
            constexpr uint32_t enter = 0xff0d; // XKB_KEY_Return
            api.keysym(device, enter, true);
            api.frame(device, api.now(context));
            api.keysym(device, enter, false);
        } else {
            api.utf8(device, scalar.toUtf8().constData());
        }
        api.frame(device, api.now(context));
        return true;
    }
};

void TextOutput::Impl::stop()
{
    if (auto *old = std::exchange(session, nullptr)) {
        old->shutdown();
        old->deleteLater();
    }
}

TextOutput::TextOutput(Status status) : impl(std::make_unique<Impl>(std::move(status))) {}
TextOutput::~TextOutput() { stop(); }
void TextOutput::start()
{
    if (impl->session)
        return;
    impl->session = new Impl::Session(*impl);
    impl->session->begin();
}
void TextOutput::stop() { impl->stop(); }
bool TextOutput::ready() const { return impl->session && impl->session->ready(); }
bool TextOutput::send(const QString &scalar) { return ready() && impl->session->send(scalar); }
}
