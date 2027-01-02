module;
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QScopeGuard>
#include <QSocketNotifier>
#include <array>
#include <cerrno>
#include <fcntl.h>
#include <functional>
#include <linux/input.h>
#include <memory>
#include <sys/ioctl.h>
#include <unistd.h>

module crosspoint.output:press_p;
import crosspoint.effects;
import crosspoint.hardware;
import crosspoint.logitech;

namespace crosspoint
{
// A non-exclusive subscription scoped to one keyboard attachment.
class KeyLights final : public QObject
{
    static constexpr int media[] = {KEY_PREVIOUSSONG, KEY_PLAYPAUSE, KEY_NEXTSONG, KEY_MUTE};
    static constexpr int bits = sizeof(unsigned long) * 8;
    using Keys = std::array<unsigned long, (KEY_CNT + bits - 1) / bits>;
    struct Source {
        QFile file;
        std::unique_ptr<QSocketNotifier> ready;
        Keys allowed{};
        bool dropped = false;
    } primary, consumer;
    const bool echoMode;

    static QString eventPath(const QDir &input)
    {
        const auto events = input.entryList({"event*"}, QDir::Dirs | QDir::NoSymLinks);
        return events.size() == 1 ? QFileInfo(input.filePath(events.first())).canonicalFilePath() : QString{};
    }

    static QString keyboardEvent(QDir input)
    {
        const auto nodes = input.entryList({"input*"}, QDir::Dirs | QDir::NoSymLinks);
        return nodes.size() == 1 && input.cd(nodes.first()) ? eventPath(input) : QString{};
    }

    static bool hasMedia(const QDir &input)
    {
        // sysfs lists the most significant word first. Select the consumer
        // event before opening anything on the shared USB interface.
        QFile file(input.filePath("capabilities/key"));
        if (!file.open(QIODevice::ReadOnly))
            return false;
        const auto words = file.readLine().simplified().split(' ');
        for (int code : media) {
            const auto index = words.size() - 1 - code / bits;
            if (index < 0 || !(words[index].toULong(nullptr, 16) & (1ul << (code % bits))))
                return false;
        }
        return true;
    }

    static QString wiredMedia(const QString &keyboardPath, const logitech::Product &model)
    {
        // C352 interface 0 carries typing. Only consider interface 1 of
        // this same USB device, which also exposes mouse and system inputs.
        auto iface = QFileInfo(keyboardPath).dir(); // input/inputN
        if (!iface.cdUp() || !iface.cdUp() || !iface.cdUp() || !iface.dirName().endsWith(":1.0"))
            return {};
        QDir sibling(iface.path().chopped(1) + '1');
        const auto nodes = sibling.entryList({model.id.prefix() + "*"}, QDir::Dirs | QDir::NoSymLinks);
        if (nodes.size() != 1 || !sibling.cd(nodes.first()) || !sibling.cd("input") ||
            sibling.canonicalPath() != sibling.absolutePath())
            return {};
        QString found;
        for (const auto &name : sibling.entryList({"input*"}, QDir::Dirs | QDir::NoSymLinks)) {
            const QDir input(sibling.filePath(name));
            if (!hasMedia(input))
                continue;
            if (!found.isEmpty())
                return {};
            found = eventPath(input);
            if (found.isEmpty())
                return {};
        }
        return found;
    }

    bool open(Source &source, const QString &path, const logitech::Product &model)
    {
        if (path.isEmpty())
            return false;
        const auto device = QFileInfo(path).fileName();
        const int fd = ::open(QFile::encodeName("/dev/input/" + device).constData(),
                              O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW);
        if (fd < 0)
            return false;
        auto cleanup = qScopeGuard([fd] { ::close(fd); });
        input_id id{};
        if (::ioctl(fd, EVIOCGID, &id) < 0 || id.bustype != BUS_USB || id.vendor != model.id.vendor ||
            id.product != model.id.product || QDir("/sys/class/input/" + device).canonicalPath() != path ||
            !hardware::matchesDevice(fd, path))
            return false;

        const bool separate = &source == &consumer;
        if (!separate)
            for (const auto &key : keyboard())
                source.allowed[key.input / bits] |= 1ul << (key.input % bits);
        // LIGHTSPEED delivers consumer and typing keys on the same event.
        if (separate || (echoMode && model.wireless())) {
            Keys advertised{};
            bool supported = ::ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(advertised)), advertised.data()) >= 0;
            for (int code : media)
                supported &= bool(advertised[code / bits] & (1ul << (code % bits)));
            if (!supported && separate)
                return false;
            if (supported)
                for (int code : media)
                    source.allowed[code / bits] |= 1ul << (code % bits);
        }
        // Kernel filters apply only to this file descriptor.
        unsigned long types = 1ul << EV_KEY;
        input_mask allowed{EV_SYN, sizeof(types), quintptr(&types)};
        input_mask lamps{EV_KEY, sizeof(source.allowed), quintptr(source.allowed.data())};
        if (::ioctl(fd, EVIOCSMASK, &allowed) || ::ioctl(fd, EVIOCSMASK, &lamps) ||
            !source.file.open(fd, QIODevice::ReadOnly | QIODevice::Unbuffered, QFileDevice::AutoCloseHandle))
            return false;
        cleanup.dismiss();
        source.ready = std::make_unique<QSocketNotifier>(fd, QSocketNotifier::Read);
        return true;
    }

    void watch(Source &source, std::function<void(int, int)> key,
               std::function<void()> interrupted, std::function<void()> lost)
    {
        connect(source.ready.get(), &QSocketNotifier::activated, this, [this, &source, key, interrupted, lost] {
            input_event events[32];
            const auto size = ::read(source.file.handle(), events, sizeof(events));
            if (size < 0 && (errno == EAGAIN || errno == EINTR))
                return;
            if (size <= 0 || size % sizeof(input_event)) {
                source.ready->setEnabled(false);
                source.file.close();
                if (&source == &primary) {
                    if (consumer.ready)
                        consumer.ready->setEnabled(false);
                    QMetaObject::invokeMethod(this, lost, Qt::QueuedConnection);
                } else {
                    interrupted();
                }
                return;
            }
            for (size_t n = 0; n < size_t(size) / sizeof(input_event); ++n) {
                const auto &event = events[n];
                if (event.type == EV_SYN) {
                    // A lost release would leave a lamp held indefinitely.
                    // Discard until the next complete report, even across reads.
                    if (event.code == SYN_DROPPED) {
                        source.dropped = true;
                        interrupted();
                    } else if (event.code == SYN_REPORT) {
                        source.dropped = false;
                    }
                } else if (!source.dropped && event.type == EV_KEY && (event.value == 0 || event.value == 1) &&
                           event.code < KEY_CNT && (source.allowed[event.code / bits] & (1ul << (event.code % bits)))) {
                    key(event.code, event.value);
                }
            }
        });
    }

public:
    KeyLights(const QString &directory, bool echo, std::function<void(int, int)> key,
              std::function<void()> interrupted, std::function<void()> lost)
        : echoMode(echo)
    {
        const auto *model = logitech::endpoint(directory, logitech::Kind::Keyboard);
        const auto path = model && model->keys >= 0 ? keyboardEvent(QDir(directory)) : QString{};
        if (!model || !open(primary, path, *model))
            throw QStringLiteral("Key effects unavailable. Check access to this keyboard.");
        if (echoMode && model->cable() && open(consumer, wiredMedia(path, *model), *model)) {
            // The USB port may have been reused while inspecting its sibling.
            if (!hardware::matchesDevice(primary.file.handle(), path))
                throw QStringLiteral("Keyboard input disconnected");
            // Missing media input never restarts typing or wakes the board.
            // Retry and attachment changes create a fresh pair of listeners.
            watch(consumer, key, [key] {
                for (int code : media)
                    key(code, 0);
            }, {});
        }
        watch(primary, key, interrupted, lost);
    }
    bool echo() const { return echoMode; }
};
} // namespace crosspoint
