module;
#include <QByteArray>
#include <QString>
#include <array>
#include <functional>
#include <optional>
#include <stop_token>

export module crosspoint.centurion;

export namespace crosspoint::centurion
{
// The caller pins the PRO X 2 receiver's Centurion control collection
// (046d:0af7) before exchanging reports. No unsolicited writes or retries.
struct Replies {
    // Queued reports can contain radio events, but cannot answer a new request.
    std::function<void(const QByteArray &)> queued;
    std::function<bool(const QByteArray &)> matches;
    std::stop_token stop;
};
// Synchronous. Reply callbacks borrow the transaction until exchange returns.
using Exchange = std::function<QByteArray(const QByteArray &, const Replies &)>;

struct Battery {
    int percent;
    int status; // -1 unknown, 0 discharging, 1 charging, 2 USB charging, 3 full
};
Battery battery(const Exchange &exchange);
QString receiverVersion(const Exchange &exchange);
struct HeadsetDetails {
    bool offline = false;
    QString firmware, firmwareError;
    std::optional<bool> noiseReduction;
    QString noiseError;
};
HeadsetDetails headsetDetails(const Exchange &exchange);
bool setNoiseReduction(const Exchange &exchange, bool expected, bool requested, std::stop_token stop = {});

// An offline receiver still reports bridge events. The feature index
// is zero until a connected headset has answered a fresh lookup.
struct Charge {
    int bridge;
    int feature;
    std::optional<Battery> reading;
};
Charge pollCharge(const Exchange &exchange);
enum class ChargeEvent { Ignore, Offline, Refresh };
ChargeEvent chargeEvent(const QByteArray &frame, int bridge, int feature);

bool powerOffChoice(int minutes);

struct PowerReading {
    std::optional<int> minutes;
    std::optional<Battery> battery;
    QString timerError;
    QString batteryError;
};
PowerReading power(const Exchange &exchange, int expected, int requested, std::stop_token stop = {});

struct EqCurve {
    std::array<int, 5> gains;  // Signed dB
    std::array<int, 5> widths; // Q
    bool operator==(const EqCurve &) const = default;
};
struct OnboardEq {
    EqCurve current;
    EqCurve saved;
    bool operator==(const OnboardEq &) const = default;
};
OnboardEq onboardEq(const Exchange &exchange);

// Without a requested value, only read. A write requires the previous
// reading and succeeds only when the receiver confirms the new value.
// Cancellation stops a pending SET and leaves verification of an acknowledged SET intact.
int sidetone(const Exchange &exchange, int expected = -1, int requested = -1, std::stop_token stop = {});
int autoPowerOff(const Exchange &exchange, int expected = -1, int requested = -1, std::stop_token stop = {});
}
