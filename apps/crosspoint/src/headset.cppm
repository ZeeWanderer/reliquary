module;
#include <QString>
#include <QVariantMap>
#include <memory>
#include <stop_token>

export module crosspoint.headset;
import crosspoint.centurion;

export namespace crosspoint
{
QVariantMap headsetBattery(int percent, int status);

// Only the verified receiver's read-only event stream outlives a charge check.
struct HeadsetCharge {
    HeadsetCharge() = default;
    HeadsetCharge(const HeadsetCharge &) = delete;
    HeadsetCharge &operator=(const HeadsetCharge &) = delete;
    ~HeadsetCharge();
    int descriptor = -1;
    int bridge = 0, feature = 0;
    QVariantMap battery;
    void setReading(const centurion::Charge &state);
    enum class Event { None, Refresh, Offline, Lost };
    Event readEvents() const;
};
std::shared_ptr<HeadsetCharge> checkHeadsetCharge(const QString &unit, const QString &usbPath);

// Pass -1 for both levels to read. A change requires a fresh matching
// level on the original HID connection. Pass the connection from the last
// reading to apply a change. Never persist it across connections.
QVariantMap headsetSidetone(const QString &unit, const QString &usbPath, int expected, int requested,
                            const QString &connection = {}, std::stop_token stop = {});
QVariantMap headsetInfo(const QString &unit, const QString &usbPath);
QVariantMap setHeadsetNoise(const QString &unit, const QString &usbPath, bool expected, bool requested,
                            const QString &connection, std::stop_token stop);
QVariantMap headsetEq(const QString &unit, const QString &usbPath);
QVariantMap headsetPower(const QString &unit, const QString &usbPath, int expected, int requested,
                         const QString &connection = {}, std::stop_token stop = {});
}
