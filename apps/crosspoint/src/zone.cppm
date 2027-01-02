module;
#include <QByteArray>
#include <QMap>
#include <optional>

export module crosspoint.zone;
import crosspoint.effects;
import crosspoint.hidpp;

export namespace crosspoint::zone
{
// An effect ID is not a zone slot. Bind it only after querying this unit.
struct Effect {
    int id;
    QByteArray parameters;
};
std::optional<Effect> effect(const Lighting &lights, bool overlay, bool unlocked = false);

struct Options {
    bool refresh = false;
    bool packed = false;
    bool redraw = false;
    bool wake = false;
    // Only an approved, identified radio attachment can retain software
    // mode across removal and enumeration of its USB receiver.
    bool resumeRadio = false;
    KeyLayout layout = KeyLayout::US;
};

class Session
{
public:
    enum class Pending { None, Claim, Colors, Delta, Release };
    enum class Loss { Sleep, RadioChange, SilentRead };
    Pending pendingCommand() const { return pending; }
    bool acquired() const { return claimed; }
    bool unconfirmed() const { return pending != Pending::None; }
    bool suspend(Loss cause = Loss::Sleep);
    bool unchanged(const Frame &frame) const { return claimed && pending == Pending::None && sent == frame; }
    // Returns true only while the board is generating the animation itself.
    bool display(const hidpp::Request &request, const Frame &frame, const std::optional<Effect> &effect,
                 Options options = {});
    // True only if this call released our confirmed claim and read back idle.
    bool restore(const hidpp::Request &request);

private:
    Pending pending = Pending::None;
    int rgb = 0, keys = 0, events = -1;
    bool claimed = false, waking = false, supportsEffects = false, inspected = false;
    QByteArray identity, sleepingUnit, current, mask;
    Frame sent;
    KeyLayout sentLayout = KeyLayout::US;
    QMap<int, int> indices;
    void prepare(const hidpp::Request &request);
    void inspect(const hidpp::Request &request);
    void verify(const hidpp::Request &request) const;
};
}
