module;
#include <QJsonValue>
#include <QVariantMap>
#include <memory>
#include <span>
#include <string>

export module crosspoint.voice;

namespace crosspoint::voice
{
// Resolve profile keys once, outside the audio callback. Each binding
// addresses one integer in one stage, independent of port ordering.
struct Stage {
    int enabled = 0, hz = 0, q = 0, gain = 0, sensitivity = 0, bias = 0;
    int threshold = 0, attack = 0, release = 0, hold = 0, floor = 0;
    int ratio = 0, pre = 0, post = 0, boost = 0, level = 0;
    int mode = 0, cents = 0, depth = 0, rate = 0, delay = 0, pitchRate = 0;
    int mix = 0, left = 0, right = 0, feedback = 0, cross = 0, tone = 0, size = 0, late = 0;
    bool operator==(const Stage &) const = default;
};

struct Setup {
    Stage highPass, low, mid, high, noise, gate, deEss, dePop, compressor, limiter, output;
    Stage bypass, primary, secondary, chorus, phaser, ring, delay, reverb;
};
}

export namespace crosspoint::voice
{
// The editor, preset reader and profile validator share one set of ranges.
// All audio stays outside the settings objects.
const QVariantMap &defaults();
const QVariantList &stages();
bool valid(const QString &field, const QJsonValue &value);

struct Control {
    std::string name;
    int initial, low, high, step;
    Stage Setup::*stage;
    int Stage::*parameter;
    bool toggle() const { return parameter == &Stage::enabled; }
    bool accepts(int value) const
    {
        // A physical minimum of 1 Hz or 1% replaces the first zero stop.
        return value == low || value == high ||
               (value > low && value < high && (value - (low == 1 ? 0 : low)) % step == 0);
    }
};
std::span<const Control> controls();

// Mono at the headset test rate. Preserve filter history across arbitrary
// block boundaries. Construct a fresh chain for a new take.
class Chain
{
public:
    explicit Chain(const QVariantMap &settings);
    ~Chain();
    // Editor settings use the same per-stage update as the live ports.
    void edit(const QVariantMap &settings);
    void process(std::span<float> samples) noexcept;

    // Live controls follow controls() order. Neither operation allocates.
    void configure(std::span<const float *const> ports) noexcept;
    void reset() noexcept;

private:
    struct State;
    std::unique_ptr<State> state;
};
}
