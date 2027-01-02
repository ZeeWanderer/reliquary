module;
#include <QByteArray>
#include <QByteArrayView>
#include <QMap>
#include <QString>
#include <QVariantList>
#include <functional>
#include <stop_token>

export module crosspoint.receivers;

export namespace crosspoint::receivers
{
inline int slotAddress(QByteArrayView physical)
{
    if (physical.startsWith("usb-") && physical.chopped(1).endsWith("/input2:") &&
        physical.back() >= '1' && physical.back() <= '6')
        return physical.back() - '0';
    return 0;
}

// Each child is a kernel HID interface keyed by receiver slot. A duplicate
// index has value zero and cannot establish a model match.
using Children = QMap<int, int>;
using Read = std::function<QByteArray(const QByteArray &)>;
QVariantMap inspect(const Children &children, const Read &read, std::stop_token stop = {});
// Borrow an exclusively held, nonblocking receiver control descriptor for one survey.
QVariantMap inspectChannel(const Children &children, int fd, std::stop_token stop = {});
// Supplying a register transport keeps the scan entirely off hidraw.
QVariantList scan(const QString &root, std::stop_token stop, const Read &transport = {});
}
