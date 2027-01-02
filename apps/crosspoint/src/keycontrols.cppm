module;
#include <QByteArray>
#include <QJsonObject>
#include <QSet>
#include <QString>
#include <QStringList>
#include <atomic>
#include <functional>
#include <optional>

export module crosspoint.keycontrols;
import crosspoint.effects;

export namespace crosspoint
{
using KeyboardRequest = std::function<QByteArray(int index, int function, const QByteArray &data, int timeout)>;
using KeyboardAttached = std::function<bool()>;

namespace gameMode
{
QString role(const QString &key);
bool editable(const QString &key);
QSet<QString> selection(const QString &unit, const QJsonObject &base, const QJsonObject &local);

// A missing selection means inspect only. An empty selection means replace
// the device's list with just the five required TKL controls.
struct State {
    bool active = false, locked = false;
    QStringList unavailable;
};
std::optional<State> readSwitch(const KeyboardRequest &request);
std::optional<State> switchEvent(const QByteArray &packet, int address, int feature);
class Transfer {
    enum { Unsent, Unconfirmed, Acknowledged } write = Unsent;
public:
    enum class Completion { Ignore, Remember, Report };
    enum class Recovery { Pause, WaitForDevice, Recheck };
    State run(const KeyboardRequest &request, const std::atomic_bool &cancelled,
              const KeyboardAttached &attached,
              const std::optional<QSet<QString>> &keys = {}, KeyLayout layout = KeyLayout::US,
              const std::function<void(int)> &observe = {});
    Completion completion(bool cancelled, bool sameGrant, bool sameAttachment = true) const;
    Recovery recovery(bool detached, bool retrying) const;
};
}

namespace fnRow
{
struct State {
    int host;
    bool inverted, factory;
    int capabilities;
    bool operator==(const State &) const = default;
};
struct Change {
    State previous;
    bool inverted;
};
// A feature event is a reason to re-read the current host, never permission
// to change inversion or a substitute for a matching SET acknowledgement.
bool changed(const QByteArray &report, int address, int feature, const State &known);
// A preview also depends on the reported default and capability mask.
bool invalidates(const QByteArray &report, int address, int feature, const State &known);
struct Preview {
    State state;
    int revision;
    std::optional<Change> invert(int reviewed) const
    {
        if (reviewed <= 0 || reviewed != revision)
            return {};
        return Change{state, !state.inverted};
    }
};
std::optional<State> readCurrent(const KeyboardRequest &request);
State transfer(const KeyboardRequest &request, const KeyboardAttached &attached,
               std::optional<Change> change = {}, const std::function<std::optional<State>()> &recheck = {},
               const std::function<bool()> &stillCurrent = {});
}
}

// Both keyboard controls require the ordinary version-zero feature.
// An unsupported capability is distinct from a failed exchange.
namespace crosspoint
{
inline int keyboardFeature(const KeyboardRequest &request, int id)
{
    const auto info = request(0, 0, QByteArray(1, char(id >> 8)) + char(id), 650);
    if (info.size() != 16)
        throw QString::fromLatin1("Incomplete keyboard feature report.");
    return (quint8(info[1]) & 0xe0) || info[2] ? 0 : quint8(info[0]);
}
}
