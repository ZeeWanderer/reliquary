module;
#include <QByteArray>
#include <QByteArrayView>
#include <QDeadlineTimer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QScopeGuard>
#include <QString>
#include <QThread>
#include <QVariantList>
#include <QVariantMap>
#include <cerrno>
#include <fcntl.h>
#include <functional>
#include <memory>
#include <linux/hidraw.h>
#include <linux/input.h>
#include <stop_token>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <unistd.h>

module crosspoint.headset;
import crosspoint.centurion;
import crosspoint.centurion.io;
import crosspoint.centurion.wire;
import crosspoint.devices;
import crosspoint.logitech;

namespace crosspoint
{
namespace
{
const auto changed = QStringLiteral("The headset receiver changed. Reconnect it and refresh.");

QByteArray attribute(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        throw changed;
    return file.read(32).trimmed();
}

QString endpoint(const QString &unit, const QString &usbPath, bool charge)
{
    const QDir bus("/sys/bus/hid/devices");
    const auto usb = "/sys" + usbPath.chopped(1);
    // Keep the HID instance number in the canonical path. A replug can
    // reuse both the physical USB port and the /dev/hidrawN number.
    QString path;
    constexpr auto id = logitech::headset;
    for (const auto &node : bus.entryList({id.prefix() + "*"}, QDir::Dirs)) {
        const auto hid = QFileInfo(bus.filePath(node)).canonicalFilePath();
        const auto interface = QFileInfo(hid).path();
        if (hid.isEmpty() || QFileInfo(interface).path() != usb || attribute(interface + "/bInterfaceNumber") != "03")
            continue;
        const QDir raw(hid + "/hidraw");
        const auto entries = raw.entryList({"hidraw[0-9]*"}, QDir::Dirs | QDir::NoSymLinks);
        if (!path.isEmpty() || entries.size() != 1)
            throw changed;
        path = raw.filePath(entries.first());
    }
    if (path.isEmpty() || QFileInfo(usb).canonicalFilePath() != usb ||
        attribute(usb + "/idVendor").toInt(nullptr, 16) != id.vendor ||
        attribute(usb + "/idProduct").toInt(nullptr, 16) != id.product)
        throw changed;

    bool matched = false;
    for (const auto &record : discover(bus.path(), true)) {
        const auto device = record.toMap();
        const auto info = hardware::traits(device);
        if (!(charge ? headsetBatteryReader(info) : headsetAudio(info)))
            continue;
        const bool sameUnit = device.value("uid") == unit;
        const bool samePath = device.value("usbPath") == usbPath;
        if (!sameUnit && !samePath)
            continue;
        if (matched || !sameUnit || !samePath)
            throw changed;
        matched = true;
    }
    if (!matched)
        throw changed;
    return path;
}

void verify(int fd, const QString &path)
{
    hidraw_devinfo info{};
    if (::ioctl(fd, HIDIOCGRAWINFO, &info) < 0 ||
        info.bustype != BUS_USB || info.vendor != logitech::headset.vendor || info.product != logitech::headset.product)
        throw changed;
    if (!hardware::matchesDevice(fd, path))
        throw changed;

    // Accept only this receiver's vendor application collection (FFA0:1),
    // report 0x51, with 63 one-byte output and input fields.
    static const auto collection = QByteArray::fromHex("06a0ff0901a101150026ff00855109017508953f910009028102c0");
    hidraw_report_descriptor descriptor{};
    int size = 0;
    if (::ioctl(fd, HIDIOCGRDESCSIZE, &size) < 0 || size < collection.size() || size > int(sizeof descriptor.value))
        throw changed;
    descriptor.size = quint32(size);
    if (::ioctl(fd, HIDIOCGRDESC, &descriptor) < 0 || descriptor.size != quint32(size) ||
        !QByteArrayView(reinterpret_cast<const char *>(descriptor.value), size).endsWith(collection))
        throw QStringLiteral("This headset receiver has an unsupported control interface.");
}

template <class Operation>
QVariantMap onReceiver(const QString &unit, const QString &usbPath, const QString &connection, Operation run,
                       HeadsetCharge *monitor = nullptr)
{
    if (unit.size() != 24 || QString::fromLatin1(QByteArray::fromHex(unit.toLatin1()).toHex()) != unit ||
        !usbPath.startsWith("/devices/") || usbPath.size() <= 9 || !usbPath.endsWith('/') ||
        usbPath.contains(QChar::Null) || QDir::cleanPath(usbPath) != usbPath.chopped(1))
        return {{"error", QStringLiteral("Invalid headset request.")}};
    try {
        QDeadlineTimer session(4000, Qt::PreciseTimer);
        const auto path = endpoint(unit, usbPath, monitor != nullptr);
        // Even the same serial on the same USB port must be re-read
        // after reconnect. The kernel assigns a new HID instance.
        if (!connection.isEmpty() && connection != path)
            throw changed;
        const auto node = QFile::encodeName("/dev/" + QFileInfo(path).fileName());
        const int fd = ::open(node.constData(), O_RDWR | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW | O_NOCTTY);
        if (fd < 0)
            throw QStringLiteral("Cannot open the headset receiver. Check the connection and HID permissions.");
        auto close = qScopeGuard([fd] { ::close(fd); });
        verify(fd, path);
        // Serialize whole exchanges across the two processes. Background
        // checks yield immediately. Editor commands get a short grace period
        // before showing a retry message. Never retry a transmitted write.
        QDeadlineTimer wait(750);
        while (::flock(fd, LOCK_EX | LOCK_NB) != 0) {
            if (monitor || errno != EWOULDBLOCK || wait.hasExpired())
                throw QStringLiteral("The receiver is busy. Refresh in a moment.");
            QThread::msleep(15);
        }
        if (monitor) {
            monitor->descriptor = ::open(node.constData(), O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW | O_NOCTTY);
            if (monitor->descriptor >= 0)
                verify(monitor->descriptor, path);
        }
        centurion::Channel channel(fd, session);
        auto result = run([&](const QByteArray &request, const centurion::Replies &replies) {
            return channel.exchange(request, replies);
        });
        if (!hardware::matchesDevice(fd, path))
            throw changed;
        result.insert("connection", path);
        return result;
    } catch (const QString &message) {
        return {{"error", message}};
    }
}
} // namespace

HeadsetCharge::~HeadsetCharge()
{
    if (descriptor >= 0)
        ::close(descriptor);
}

HeadsetCharge::Event HeadsetCharge::readEvents() const
{
    auto event = Event::None;
    // Ignore ordinary responses, including the editor's own transactions.
    // Bound the drain so a noisy receiver cannot starve the event loop.
    for (int i = 0; i < 32; ++i) {
        char bytes[centurion::wire::reportSize + 1];
        const auto size = ::read(descriptor, bytes, sizeof bytes);
        if (size < 0 && errno == EINTR)
            continue;
        if (size < 0 && (errno == EAGAIN || errno == EWOULDBLOCK))
            break;
        if (size <= 0)
            return Event::Lost;
        switch (centurion::chargeEvent(QByteArray::fromRawData(bytes, size), bridge, feature)) {
        // Preserve the disconnect even if a reconnect is already queued.
        // The notifier will wake us again for the following reports.
        case centurion::ChargeEvent::Offline: return Event::Offline;
        case centurion::ChargeEvent::Refresh: event = Event::Refresh; break;
        case centurion::ChargeEvent::Ignore: break;
        }
    }
    return event;
}

QVariantMap headsetBattery(int percent, int status)
{
    auto result = logitechBattery(percent, status);
    if (result.isEmpty())
        return {};
    result["batteryStatus"] = status;
    // This adapter verifies 046d:0af7. Its G HUB percentage model uses
    // the rated runtime, not an observed discharge rate or a HID timer.
    if (status == 0 && percent > 0) {
        constexpr int ratedHours = 50;
        const auto hours = (percent * ratedHours + 50) / 100;
        result["estimatedHours"] = hours;
        result["battery"] = QStringLiteral("%1% · ≈%2 h").arg(percent).arg(hours);
    }
    return result;
}

void HeadsetCharge::setReading(const centurion::Charge &state)
{
    bridge = state.bridge;
    feature = state.feature;
    battery.clear();
    if (const auto &level = state.reading)
        battery = headsetBattery(level->percent, level->status);
}

std::shared_ptr<HeadsetCharge> checkHeadsetCharge(const QString &unit, const QString &usbPath)
{
    auto sample = std::make_shared<HeadsetCharge>();
    const auto result = onReceiver(unit, usbPath, {}, [&](const centurion::Exchange &io) {
        sample->setReading(centurion::pollCharge(io));
        return QVariantMap{};
    }, sample.get());
    return result.contains("error") ? nullptr : sample;
}

QVariantMap headsetSidetone(const QString &unit, const QString &usbPath, int expected, int requested,
                            const QString &connection, std::stop_token stop)
{
    const bool readOnly = expected == -1 && requested == -1;
    if (!readOnly && (connection.isEmpty() || expected < 0 || expected > 100 || requested < 0 || requested > 100))
        return {{"error", QStringLiteral("Invalid sidetone request.")}};
    return onReceiver(unit, usbPath, connection, [&](const centurion::Exchange &io) {
        if (stop.stop_requested())
            throw changed;
        return QVariantMap{{"level", centurion::sidetone(io, expected, requested, stop)}};
    });
}

QVariantMap headsetInfo(const QString &unit, const QString &usbPath)
{
    return onReceiver(unit, usbPath, {}, [](const centurion::Exchange &io) {
        QVariantMap result;
        try {
            result["receiver"] = centurion::receiverVersion(io);
        } catch (const QString &message) {
            result["error"] = "USB receiver · " + message;
        }
        try {
            const auto details = centurion::headsetDetails(io);
            result["headset"] = details.firmware;
            result["offline"] = details.offline;
            if (!details.firmwareError.isEmpty())
                result["error"] = "Headset · " + details.firmwareError;
            if (details.noiseReduction)
                result["noise"] = *details.noiseReduction;
            else if (!details.noiseError.isEmpty())
                result["noiseError"] = details.noiseError;
        } catch (const QString &message) {
            result["error"] = "Headset · " + message;
        }
        return result;
    });
}

QVariantMap setHeadsetNoise(const QString &unit, const QString &usbPath, bool expected, bool requested,
                            const QString &connection, std::stop_token stop)
{
    if (connection.isEmpty() || expected == requested || stop.stop_requested())
        return {{"error", QStringLiteral("Refresh the headset before changing noise reduction.")}};
    return onReceiver(unit, usbPath, connection, [&](const centurion::Exchange &io) {
        return QVariantMap{{"noise", centurion::setNoiseReduction(io, expected, requested, stop)}};
    });
}

QVariantMap headsetEq(const QString &unit, const QString &usbPath)
{
    return onReceiver(unit, usbPath, {}, [](const centurion::Exchange &io) {
        const auto eq = centurion::onboardEq(io);
        return QVariantMap{{"gains", QVariantList(eq.current.gains.begin(), eq.current.gains.end())},
                           {"widths", QVariantList(eq.current.widths.begin(), eq.current.widths.end())},
                           {"savedGains", QVariantList(eq.saved.gains.begin(), eq.saved.gains.end())},
                           {"savedWidths", QVariantList(eq.saved.widths.begin(), eq.saved.widths.end())}};
    });
}

QVariantMap headsetPower(const QString &unit, const QString &usbPath, int expected, int requested,
                         const QString &connection, std::stop_token stop)
{
    const bool readOnly = expected == -1 && requested == -1;
    if (!readOnly && (connection.isEmpty() || expected < 0 || expected > 255 || !centurion::powerOffChoice(requested)))
        return {{"error", QStringLiteral("Invalid power-off delay.")}};
    return onReceiver(unit, usbPath, connection, [&](const centurion::Exchange &io) {
        if (stop.stop_requested())
            throw changed;
        const auto reading = centurion::power(io, expected, requested, stop);
        QVariantMap result;
        if (reading.minutes)
            result["minutes"] = *reading.minutes;
        if (reading.battery)
            result["chargeReading"] = headsetBattery(reading.battery->percent, reading.battery->status);
        if (!reading.timerError.isEmpty())
            result["error"] = reading.timerError;
        if (!reading.batteryError.isEmpty())
            result["batteryError"] = reading.batteryError;
        return result;
    });
}
}
