module;
#include <QByteArray>
#include <QEasingCurve>
#include <QJsonObject>
#include <algorithm>
#include <optional>
#include <random>
#include <array>
#include <QList>
#include <QMap>
#include <QString>
#include <QStringList>
#include <QSet>
#include <QVariantMap>

export module crosspoint.effects;
export import crosspoint.gamestate;

export namespace crosspoint
{
enum class KeyLayout { US, International };
constexpr KeyLayout keyLayout(int deviceCode)
{
    return deviceCode == 0x02 || deviceCode == 0x37 ? KeyLayout::International : KeyLayout::US;
}

// Frames, presets and bindings use stable logical key IDs. Translate only
// at the output boundary, before validating the lamp and encoding ranges.
constexpr int lampAddress(KeyLayout layout, int zone)
{
    return layout == KeyLayout::International && zone == 46 ? 47 : zone;
}

struct Key {
    const char *name;
    int zone;
    int input;
    double x, y, width;
    int band, column, slot, count;
    int control;
    double height = 1, notch = 0;
    bool round() const { return y < 0; } // Above the function row.
    double center() const { return x + width / 2; }
    double centerY() const { return y + height / 2; }
};
const QList<Key> &keyboard(KeyLayout layout = KeyLayout::US);
inline constexpr int damageDuration = 1160;
double damageLevel(double center, double phase);
std::array<int, 3> pulseColor(std::array<int, 3> rest, std::array<int, 3> accent, float amount);

using Frame = QMap<int, QByteArray>;
// The five round lamps have no assignment slots. Keep them separate
// from the main typing layout and include them in every lighting design.
const std::array<Key, 5> &controlLamps();
const QList<Key> &lamps(KeyLayout layout = KeyLayout::US);

// Compiled once per edit. The tray samples absolute time, so a slow
// receiver drops frames without lengthening the rest of the animation.
class Keyframes {
public:
    static std::optional<Keyframes> parse(const QJsonObject &source, int brightness = 100, int first = 0);
    int paint(Frame &frame, qint64 elapsed) const;
    bool applyPaint(const Frame &rest, const QSet<int> &masked);
    bool sameTiming(const Keyframes &other) const { return timeline == other.timeline; }
    int delay(qint64 elapsed) const;
    bool operator==(const Keyframes &) const = default;

private:
    struct Step {
        QByteArray colors;
        QEasingCurve curve;
        int duration;
        bool hold;
        bool operator==(const Step &) const = default;
    };
    struct Segment {
        int index;
        qint64 end;
        bool operator==(const Segment &) const = default;
    };
    struct Position {
        int index;
        int next;
        int remaining;
    };
    Position locate(qint64 elapsed) const;
    QList<Step> frames;
    QList<Segment> timeline;
};

// Nine bands for the key field and two more for the media controls.
// FFT state is allocated only when playback actually supplies a block.
using Bands = std::array<float, 11>;
class Spectrum {
public:
    std::optional<Bands> append(const QByteArray &samples);
    static Bands preview(qint64 elapsed);
private:
    QByteArray pending;
};
QVariantMap visualDefaults();
inline constexpr int samplerWidth = 64, samplerHeight = 36;
inline constexpr int samplerBytes = samplerWidth * samplerHeight * 3;
QVariantMap samplerDefaults();
bool validSampler(const QJsonObject &layout);
QVariantMap sampleRegions(const QJsonObject &layout, const QByteArray &frame, int boost);
QByteArray samplerPreview(qint64 elapsed, int scale = 1);

struct Visualizer {
    enum Mode { Fixed, Reactive, Gradient } mode = Fixed;
    QByteArray low, high, base, peak;
    int boost, manual, bass, treble, threshold;
    bool automatic, smooth, peaks;
    bool visible = false;
    int cutoff(int band) const { return band < 3 ? bass : treble; }
    bool highlight(const Key &key) const { return peaks && key.slot * 100 >= threshold * key.count; }
    bool canLight(const Key &key, int brightness) const;
    QStringList activeFields() const;
    bool sameAnalysis(const Visualizer &other) const;
    bool operator==(const Visualizer &) const = default;
};
// Values match the last parameter of the PRO X TKL 0x16 effect.
// The other firmware directions are for different device layouts.
enum class WaveDirection : quint8 { Right = 1, Down = 2, Out = 3, Left = 6, Up = 7, In = 8 };
std::optional<WaveDirection> waveDirection(const QString &name);
QString waveName(WaveDirection direction);
const QStringList &waveNames();

// Periods are milliseconds. The editor step controls gestures only. Preserve
// exact values read from the keyboard, including existing subsecond cycles.
struct LightingTime {
    int minimum, maximum, step;
    constexpr bool contains(int ms) const { return ms >= minimum && ms <= maximum; }
};
inline constexpr LightingTime cyclePeriod{100, 20000, 100};
inline constexpr LightingTime starFade{100, 10000, 100};
inline constexpr LightingTime rippleStep{2, 200, 1};
inline constexpr LightingTime typingDuration{200, 10000, 100};
std::optional<LightingTime> lightingTime(const QString &field);

struct Lighting {
    static bool builtInPattern(const QString &name);
    KeyLayout layout = KeyLayout::US;
    bool hasGameColors(const game::Report &report) const;
    Frame rest;
    QByteArray accent;
    QByteArray red;
    QString mode;
    int fade = 4000;
    QString pattern = "fixed";
    int period = 5000, stars = 20, brightness = 100;
    // Match the keyboard's 8-bit saturation and separate color and intensity.
    int saturation = 255;
    QByteArray breathColor;
    QList<int> starZones;
    WaveDirection direction = WaveDirection::Right;
    bool reverse = false, saving = false, synchronized = false;
    std::optional<Keyframes> sequence;
    std::optional<Visualizer> visual;
    bool followsAudio() const
    {
        return visual && visual->visible && !saving && brightness > 0 && painted.size() < rest.size();
    }
    // The compiled list omits unassigned and fully painted regions.
    struct Region {
        int id, left, top, right, bottom;
        QList<int> lamps;
        bool operator==(const Region &) const = default;
    };
    QList<Region> regions;
    int screenBoost = 0;
    bool screenSmooth = false;
    bool followsScreen() const
    {
        return pattern == "screen" && !saving && brightness > 0 && !regions.isEmpty();
    }
    bool moving = false;
    QByteArray secondary;
    QSet<int> painted;
    struct Options {
        QByteArray t, ct, menu, ammo, chat, red, green, blue;
        bool win, showChat, health, flashHealth, smooth, functions, flashAmmo, reloadOnly;
        int healthLimit, ammoLimit;
        QMap<int, int> bindings;
        bool operator==(const Options &) const = default;
    } game{};
    struct DotaOptions {
        QByteArray radiant, dire, cooldown, menu, white;
        bool health, mana, flashHealth, smooth, functions, numbers;
        int healthLimit;
        std::array<int, 10> bindings;
        bool operator==(const DotaOptions &) const = default;
    };
    std::optional<DotaOptions> dota;
    bool animated() const
    {
        if (visual || pattern == "screen" || pattern == "keyboardRipple")
            return false; // Driven by source updates, with no periodic wakeups.
        if (sequence)
            return moving && brightness > 0;
        if (!saturation && (pattern == "cycle" || pattern == "wave"))
            return false;
        if (pattern == "starlight" && starZones.isEmpty())
            return false;
        return pattern != "fixed" && pattern != "off" && brightness > 0 && painted.size() < rest.size();
    }
    bool operator==(const Lighting &) const = default;
};

Lighting lighting(const QVariantMap &values, const QVariantMap &palette, int firstFrame = 0,
                  KeyLayout layout = KeyLayout::US);
Frame background(const Lighting &lights, qint64 now);
Frame gameFrame(const Lighting &lights, const game::Report &match, qint64 now, qint64 origin = 0);
int nextPreview(const Lighting &lights, const game::Report &match, qint64 now);
int nextFlash(const Lighting &lights, const game::Report &match, qint64 now);

// Only active lamp envelopes survive a press. No key history or text.
class Effects
{
public:
    explicit Effects(Lighting settings = {}, qint64 start = 0) : lights(settings), origin(start) {}
    qint64 started() const { return origin; }
    const Lighting &settings() const { return lights; }
    Effects withSettings(const Lighting &next, qint64 start) const;
    bool keyEvent(int code, int value, qint64 now);
    bool flashing(qint64 now) const { return now < flashEnd; }
    void damage(qint64 now) { flashEnd = now + damageDuration; }
    void clearTyping();
    bool audio(const Bands &magnitudes);
    bool clearAudio();
    bool screen(const QByteArray &frame);
    bool clearScreen();
    bool running(bool covered = false) const
    {
        return ((!covered || lights.saving) && lights.animated()) || flashEnd || rippleEnd || !ends.isEmpty();
    }
    qint64 nextFrame(qint64 now, const game::Report &match);
    qint64 nextFrame(qint64 now, bool covered = false) const
    {
        if (!running(covered))
            return 0;
        const bool overlay = flashEnd || rippleEnd || !ends.isEmpty();
        if (lights.sequence && (!covered || lights.saving) && lights.animated()) {
            const auto delay = lights.sequence->delay(now - origin);
            return now + (overlay ? std::min(33, delay) : delay);
        }
        if (overlay)
            return now + 33;
        return starDue > now ? starDue : now + 33;
    }
    Frame render(qint64 now, const game::Report &match = {});

private:
    Lighting lights;
    cs::Alert warning = cs::Alert::none;
    qint64 warningStart = 0;
    qint64 gameTime(qint64 now, const game::Report &match);
    Bands bars{}, filtered{}, envelope{};
    std::array<int, Bands{}.size()> levels{}, pressure{};
    void paintBars(Frame &frame) const;
    struct Sample {
        std::array<int, 3> latest{}, prior{};
        QByteArray color;
    };
    QList<Sample> samples;
    void reuseScreen(const Effects &previous);
    void paintScreen(Frame &frame) const;
    qint64 origin = 0;
    struct Star {
        int zone;
        qint64 start;
        bool falling = false;
    };
    QList<int> sky = lights.starZones;
    QList<Star> stars;
    std::minstd_rand random;
    qint64 reserveAt = 0, starDue = 0;
    void paintStars(Frame &frame, qint64 now);
    // A stationary held key needs a color, but no animation deadline.
    QSet<int> held;
    QMap<int, qint64> ends;
    qint64 flashEnd = 0, rippleEnd = 0;
    double x = 0, y = 0;
};
} // namespace crosspoint

namespace crosspoint
{
void configureSampler(Lighting &lights, const QVariantMap &values);
}
