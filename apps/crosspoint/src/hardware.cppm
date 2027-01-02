module;
#include <QByteArrayView>
#include <QList>
#include <QString>
#include <QVariantMap>
#include <functional>
#include <optional>

export module crosspoint.hardware;

export namespace crosspoint
{
enum class ChargeState { Unknown, Discharging, Charging, Full };

namespace hardware
{
struct UsbId {
    int vendor, product;
    bool operator==(const UsbId &) const = default;
    QString prefix() const;
};

// A profile class selects an editor. It cannot grant access to a protocol.
enum class Kind { Unknown, Keyboard, Mouse, Headset };
enum class Transport { Unknown, Cable, Radio, Receiver };

// Each provider declares the paths it implements. The actual operation
// must still check presence, identity, permissions and the feature reply.
struct Services {
    bool identity = false;
    bool battery = false;
    bool cableBattery = false;
    bool layout = false;
    bool lighting = false;
    bool gameMode = false;
    bool sensitivity = false;
    bool reportRate = false;
    bool assignments = false;
    bool audio = false;
    bool operator==(const Services &) const = default;
};

struct Peripheral {
    Kind kind = Kind::Unknown;
    Transport transport = Transport::Unknown;
    QString family; // Stable across transports within a vendor.
    QString name, link, connectedLink;
    Services services;
    // For existing profiles only. New providers use vendor-scoped keys.
    QString savedRouteKey, savedUnitKey;
    bool allowDuplicateCableSerial = false;
    bool operator==(const Peripheral &) const = default;
};

struct Traits {
    UsbId id{};
    Kind kind = Kind::Unknown;
    Transport transport = Transport::Unknown;
    Services services;
    QString unitKey;
    bool legacyRadio = false;
    bool operator==(const Traits &) const = default;
    bool cable() const { return transport == Transport::Cable; }
    bool radio() const { return transport == Transport::Radio; }
    bool receiver() const { return transport == Transport::Receiver; }
    QString routeSlot() const;
    int page() const;
    bool mouseOutput(bool software) const
    {
        return kind == Kind::Mouse && services.sensitivity &&
               (!software || (services.reportRate && services.assignments));
    }
};
Traits traits(const QVariantMap &row);
Traits traits(UsbId id, const Peripheral &model);
QVariantMap describe(UsbId id, const Peripheral &model);
QVariantMap saved(Kind kind);
QString routeKey(UsbId id, const Peripheral &model);

// An adapter selects the interfaces it understands. An absent interface
// never means "try the first hidraw node".
enum class Role { Device, ReceiverChild, ReceiverFirmware };
struct Route {
    int order = 0;
    int command = -1, keys = -1;
    bool needsUsbPath = false;
    QString (*serial)(const QString &) = nullptr;
    Role role = Role::Device;
    Peripheral model;
};
using Resolve = std::function<std::optional<Route>(UsbId)>;
enum class Survey { Basic, Detailed, Power };

struct Attachment {
    UsbId id;
    Peripheral model;
    QString port, serial, instance, usbPath, endpoint, inputDirectory;
    bool unique = false, ambiguous = false, offline = false, awake = false;
    int percent = -1;
    ChargeState state = ChargeState::Unknown;
};

// Kernel observations have no profile ID or paths. A provider may recognize
// a driver even when it has no command protocol for the product.
struct Battery {
    QString model;
    int percent;
    ChargeState state;
};
struct OtherBatteries {
    std::function<const char *(UsbId)> driver;
    QList<Battery> readings;
};

// No raw I/O. Every path and reading belongs to one attachment.
QByteArrayView usbInterfacePort(QByteArrayView physical);
QList<Attachment> scan(const QString &root, const Resolve &resolve, Survey survey, OtherBatteries *other = nullptr);
std::optional<UsbId> deviceAt(const QString &path);
// A device number may be reused. Compare the original canonical sysfs
// path, including the HID instance, even when the same unit returns.
bool matchesDevice(int fd, const QString &canonicalPath);
}
}
