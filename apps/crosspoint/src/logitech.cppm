module;
#include <QByteArray>
#include <QByteArrayView>
#include <QString>
#include <optional>

export module crosspoint.logitech;
import crosspoint.hardware;

export namespace crosspoint::logitech
{
using hardware::UsbId;
inline constexpr int vendor = 0x046d;
using hardware::Kind;
enum class Link { Cable, Lightspeed, Receiver };
enum class HidppModel { G502X, ProXTkl };

// The same HID++ family can use multiple product IDs and interfaces.
// Family identity and supported operations are independent of its label.
struct Family {
    Kind kind;
    const char *key;
    hardware::Services services;
    std::optional<HidppModel> hidpp;
    QByteArrayView identity; // Feature 0003, transport mask followed by product IDs.
    bool pairingIdentifiesUnit = false;
    bool allowDuplicateCableSerial = false;
    const char *savedUnitKey = nullptr;
};

struct Product {
    UsbId id;
    const Family &family;
    Link link;
    const char *name;
    int keys = -1;
    bool legacyRoute = false;
    bool cable() const { return link == Link::Cable; }
    bool wireless() const { return link == Link::Lightspeed; }
    bool pairedUnit() const { return wireless() && family.pairingIdentifiesUnit; }
    QString routeKey() const;
    hardware::Peripheral description() const;
};

inline constexpr Family proXTkl{
    Kind::Keyboard, "pro-x-tkl",
    {.identity=true, .battery=true, .cableBattery=true, .layout=true, .lighting=true,
     .gameMode=true, .assignments=true},
    HidppModel::ProXTkl, "\x0e\xb3\x82\x40\xb0\xc3\x52", false, false, "PRO X TKL"
};
inline constexpr Family g502X{
    Kind::Mouse, "g502-x",
    {.identity=true, .battery=true, .cableBattery=true, .sensitivity=true, .reportRate=true, .assignments=true},
    HidppModel::G502X, "\x0c\x40\x9f\xc0\x98", true, true, "G502 X"
};
inline constexpr Family proX2{
    Kind::Headset, "pro-x-2", {.battery=true, .audio=true}, {}, {}, false, false, "PRO X 2"
};

inline constexpr UsbId headset{vendor, 0x0af7};
inline constexpr UsbId receiverFirmware{vendor, 0xab06};
inline constexpr Product products[] = {
    {{vendor, 0x40b0}, proXTkl, Link::Lightspeed, "PRO X TKL", 2, true},
    {{vendor, 0xc098}, g502X, Link::Cable, "G502 X", -1, true},
    {headset, proX2, Link::Receiver, "PRO X 2", -1, true},
    {{vendor, 0xc352}, proXTkl, Link::Cable, "PRO X TKL", 0, true},
    {{vendor, 0x409f}, g502X, Link::Lightspeed, "G502 X", -1, true},
};

const Family *family(HidppModel model);
const Product *product(UsbId id);
const Product *endpoint(const QString &path, Kind kind);
const Product &commandDevice(const QString &path, std::optional<HidppModel> expected = {});
std::optional<hardware::Route> route(UsbId id);
const char *batteryDriver(UsbId id);
QString interfaceSerial(const Product &product, const QString &serial);
}
