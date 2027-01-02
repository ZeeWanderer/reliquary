module;
#include <QByteArray>
#include <QFileInfo>
#include <QFile>
#include <QScopeGuard>
#include <QString>
#include <fcntl.h>
#include <linux/hidraw.h>
#include <linux/input.h>
#include <optional>
#include <sys/ioctl.h>
#include <unistd.h>

export module crosspoint.hid;
import crosspoint.hidpp;
import crosspoint.hardware;
import crosspoint.logitech;
import crosspoint.connections;

export namespace crosspoint
{
// HID++ long reports only. Resolve features on the actual endpoint. Do not
// retain a keyboard input handle between commands or consume input events.
class Hid
{
    Q_DISABLE_COPY_MOVE(Hid)
    QByteArray pairedUnit;
    QString node;
    const logitech::Product &product;
    hidpp::Channel channel;
public:
    using Model = hidpp::Model;
    using Purpose = hidpp::Channel::Purpose;
private:
    hidpp::Channel openChannel(const QString &endpoint, const QString &selected, Purpose purpose)
    {
        QFileInfo info(endpoint);
        const auto path = QFile::encodeName("/dev/" + info.fileName());
        const int fd = ::open(path.constData(), O_RDWR | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW);
        if (fd < 0)
            throw QStringLiteral("Cannot open the device. Check the connection and HID permissions.");
        auto cleanup = qScopeGuard([fd] { ::close(fd); });
        hidraw_devinfo raw{};
        if (!info.isDir() || ::ioctl(fd, HIDIOCGRAWINFO, &raw) < 0 || raw.bustype != BUS_USB ||
            quint16(raw.vendor) != product.id.vendor || quint16(raw.product) != product.id.product)
            throw QStringLiteral("The device changed. Reconnect and try again.");
        char physical[256]{};
        int target;
        if (::ioctl(fd, HIDIOCGRAWPHYS(sizeof physical - 1), physical) <= 0 ||
            !(target = hidpp::address(product.id.product, QByteArray(physical))))
            throw QStringLiteral("Cannot identify the device interface.");
        char serial[64]{};
        if ((product.pairedUnit() || !selected.isEmpty()) &&
            ::ioctl(fd, HIDIOCGRAWUNIQ(sizeof serial - 1), serial) <= 0)
            throw QStringLiteral("Cannot identify the connected device.");
        if (!selected.isEmpty() &&
            deviceId(product.routeKey(), logitech::interfaceSerial(product, QString::fromUtf8(serial).trimmed())) != selected)
            throw QStringLiteral("The selected device changed. Reconnect and try again.");
        if (product.pairedUnit()) {
            pairedUnit = QByteArray::fromHex(serial);
            if (pairedUnit.size() != 4 || pairedUnit.toHex('-') != QByteArray(serial).toLower())
                throw QStringLiteral("Unknown wireless mouse identity.");
        }
        node = info.canonicalFilePath();
        if (!hardware::matchesDevice(fd, node))
            throw QStringLiteral("The device changed. Reconnect and try again.");
        cleanup.dismiss();
        return {fd, target, purpose};
    }

public:
    // A read can discover the protocol from the verified descriptor.
    // An operation intended for one model also requires that exact model.
    Hid(const QString &endpoint, std::optional<Model> expected, const QString &selected, Purpose purpose = Purpose::Control)
        : product(logitech::commandDevice(endpoint, expected)),
          channel(openChannel(endpoint, selected, purpose)) {}
    ~Hid() { ::close(channel.fd); }

    int descriptor() const { return channel.fd; }
    Model model() const { return *product.family.hidpp; }
    int address() const { return channel.target; }
    bool interrupted() const { return channel.interrupted(); }
    bool attached() const { return !interrupted() && hardware::matchesDevice(channel.fd, node); }
    bool timedOut() const { return channel.timedOut(); }
    const QByteArray &paired() const { return pairedUnit; }

    QByteArray request(int index, int function, const QByteArray &args = {}, int timeout = 650)
    {
        return channel.request(index, function, args, timeout);
    }
};
}
