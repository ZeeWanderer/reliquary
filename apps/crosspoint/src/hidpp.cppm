module;
#include <QByteArray>
#include <QByteArrayView>
#include <QList>
#include <QString>
#include <QStringList>
#include <QVariantMap>
#include <functional>
#include <optional>

export module crosspoint.hidpp;
import crosspoint.logitech;

export namespace crosspoint::hidpp
{
using Model = logitech::HidppModel;
using Request = std::function<QByteArray(int index, int function, const QByteArray &args)>;
using Attached = std::function<bool()>;

// The paired HID child and a wired device have different reply addresses.
int address(int product, QByteArrayView physical);
bool radioChanged(QByteArrayView packet, int target);
// Drain a nonblocking command descriptor or an event queue before activation.
// A listener must keep any state changes that invalidate its initial reading.
enum class Readiness { Ready, Interrupted, Busy };
Readiness clearPending(int fd, int target, const std::function<bool(const QByteArray &)> &changed = {});

class Channel
{
    Q_DISABLE_COPY_MOVE(Channel)
    Readiness state = Readiness::Ready;
    bool expired = false;
public:
    enum class Purpose { Control, Identify };
    const int fd, target;
    const Purpose purpose;
    Channel(int descriptor, int address, Purpose role = Purpose::Control)
        : fd(descriptor), target(address), purpose(role) {}
    bool interrupted() const { return state == Readiness::Interrupted; }
    bool timedOut() const { return expired; }
    QByteArray request(int index, int function, const QByteArray &args = {}, int timeout = 650);
};

// Ignore unrelated reports. A matching error rejects the outstanding request.
QByteArray reply(QByteArrayView packet, int target, int index, int command);
struct Feature {
    int index, version;
};
Feature resolve(const Request &request, int id);
int feature(const Request &request, int id, int version);
int keyboardLayout(const Request &request);
QVariantMap unifiedBattery(const Request &request);
QByteArray deviceInfo(const Request &request, int index, Model model, const QByteArray &paired);
bool validDpi(int value);
bool validProfileSector(QByteArrayView slot, Model model);
int readDpi(const Request &request, int sensor);

struct Slot {
    int sector;
    bool enabled;
    bool operator==(const Slot &) const = default;
};
struct Directory {
    // Retained in the resident for the open device sheet only.
    Model model = Model::G502X;
    QByteArray identity, active;
    QList<Slot> entries;
};
struct SlotDetails {
    QString name, lighting;
    QVariantMap background;
    QList<int> levels;
    int normal = 0, shift = 0, hz = 0;
    QStringList buttons, shifted;
    int primary = 0;
    // Only the resident sees the checked image. It may retain an
    // activation target but must never publish bytes to the editor.
    QByteArray image;
    bool selectable = false;
    QByteArray selectableImage() const { return selectable ? image : QByteArray{}; }
};
quint16 profileChecksum(QByteArrayView data);
QVariantMap slotBackground(QByteArrayView zone);
struct Brightness {
    QByteArray identity;
    int value;
    bool operator==(const Brightness &) const = default;
};
Brightness keyboardBrightness(const Request &request);
Brightness setKeyboardBrightness(const Request &request, const Brightness &shown, int target, const Attached &attached);

// The position in the list is the device's slot, not the wire effect ID.
struct LightingZone {
    int location;
    QList<int> effects;
};
QList<LightingZone> lightingZones(const Request &request, int rgb, int maxZones = 8);

struct StoredLighting {
    // The virtual effect list is independent of both the key zone and 8100.
    QList<int> specialEffects;
    QStringList customNames;
    std::optional<bool> sleepFade;
};
StoredLighting storedLighting(const Request &request, const QByteArray &paired, const Directory &shown);

struct Reading {
    int dpi = 0, hz = 0, mode = 0, activeSlot = 0, capacity = 0;
    Directory directory;
    QString firmware, battery;
    std::optional<bool> inverted, gameMode;
    std::optional<Brightness> brightness;
    QList<LightingZone> zones;
    std::optional<QList<int>> wholeEffects;
    bool locked = false;
};
Reading inspect(const Request &request, Model model, const QByteArray &paired, bool needBattery = false);
SlotDetails inspectSlot(const Request &request, const QByteArray &paired, const Directory &shown, int number);
Reading activateSlot(const Request &request, const QByteArray &paired, const Directory &shown,
                     int number, const QByteArray &reviewed, const Attached &attached);
}

namespace crosspoint::hidpp
{
QByteArray lightingHeader(const Request &request, int rgb, int maxZones);
std::optional<QList<int>> wholeKeyboardEffects(const Request &request, int rgb, int count);

// Feature 8100 v0 layouts accepted by profileCount(). Each sector after
// the profile area and before sectors can hold macro data.
struct ProfileFormat {
    int profiles, buttons, sectors;
};
constexpr ProfileFormat format(Model model)
{
    return model == Model::G502X ? ProfileFormat{5, 11, 16} : ProfileFormat{1, 12, 6};
}
SlotDetails readProfile(const Request &request, Model model, int profile, int sector);
}
