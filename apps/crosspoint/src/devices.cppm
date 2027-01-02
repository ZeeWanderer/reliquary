module;
#include <QString>
#include <QVariantList>
#include <QVariantMap>
#include <QMap>
#include <QList>
#include <QMutex>
#include <optional>
#include <stop_token>
export module crosspoint.devices;
export import crosspoint.connections;

export namespace crosspoint
{
// The reader confirms the physical unit on the specified attachment.
// A missing regional layout is independent of a successful identity read.
struct UnitFacts {
    QString serial;
    std::optional<int> layout;
};
// A provider may describe portable settings without implementing a command
// protocol. The driver must still verify the current attachment and feature.
enum class DeviceAdapter { None, Hidpp, Centurion };
struct DeviceProvider {
    int vendor;
    std::optional<hardware::Route> (*route)(hardware::UsbId);
    const char *(*batteryDriver)(hardware::UsbId) = nullptr;
    UnitFacts (*identify)(const QString &endpoint, const QString &route, bool layout) = nullptr;
    QVariantMap (*battery)(const QString &endpoint, const QString &route, std::stop_token) = nullptr;
    DeviceAdapter (*adapter)(const hardware::Traits &) = nullptr;
};
DeviceProvider logitechProvider();

class Inventory {
    const QList<DeviceProvider> providers;
    QMutex mutex;
    QMap<QString, UnitFacts> attached;
    QMap<QString, QString> radioOwners;
    const DeviceProvider *provider(hardware::UsbId id) const;
public:
    explicit Inventory(QList<DeviceProvider> providers);
    DeviceAdapter adapter(const hardware::Traits &info) const;
    QVariantList scan(const QString &root, hardware::Survey survey, QVariantList *batteries = nullptr) const;
    QVariantList connected(const QString &root, const QString &directory, QVariantList *batteries = nullptr,
                           const QString &recheckEndpoint = {}, const QString &controlOwner = {});
    QVariantMap control(const QString &root, const QString &directory, const QString &id,
                        const QString &expectedEndpoint = {});
    QVariantList power(const QString &root, const QString &directory, QVariantList *batteries = nullptr);
    QVariantMap wiredBattery(const QString &root, const QString &instance, std::stop_token stop) const;
};

DeviceAdapter deviceAdapter(const hardware::Traits &info);
// Whether the current row can accept a new request. No saved grant or
// attachment observation replaces the driver's check at execution time.
enum class InputGrant { Lighting, GameMode, Assignments, Sensitivity };
bool acceptsGrant(const QVariantMap &row, hardware::Kind kind, InputGrant grant);
bool headsetAudio(const hardware::Traits &info);
bool headsetBatteryReader(const hardware::Traits &info);
QVariantMap batteryReading(int percent, ChargeState state);
QVariantMap logitechBattery(int percent, int status);
QVariantList connectedDevices(const QString &root, const QString &directory);
// A late region reply only blocks operations that address physical keys.
bool keyboardLayoutPending(const QVariantMap &unit);
QVariantList discover(const QString &root, bool details = false, QVariantList *batteryOnly = nullptr);
// Resolve a keyboard or mouse operation against the current HID tree. A
// follow-up to a reading must still address the exact same attachment.
QVariantMap controlDevice(const QString &root, const QString &id, const QString &expectedEndpoint = {});
// Battery inventory never exposes control or typing endpoints.
QVariantList powerDevices(const QString &root, QVariantList *batteryOnly = nullptr);
QVariantMap wiredBattery(const QString &instance, std::stop_token stop);
QVariantList samples();
} // namespace crosspoint
