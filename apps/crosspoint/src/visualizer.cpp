module;
#include <QByteArray>
#include <QStringList>
#include <QVariantMap>
#include <algorithm>
#include <array>
#include <cmath>

module crosspoint.effects;

namespace crosspoint
{
QVariantMap visualDefaults()
{
    return {{"vizMode", "fixed"}, {"vizBase", "#000000"}, {"vizFixed", "#00ffff"}, {"vizLow", "#00ffff"},
            {"vizHigh", "#ff0000"}, {"vizPeak", "#ff0000"}, {"vizBoost", 50},
            {"vizManual", 20}, {"vizBass", 40}, {"vizTreble", 50}, {"vizThreshold", 55},
            {"vizAuto", true}, {"vizSmooth", true}, {"vizPeaks", false}};
}

namespace
{
struct Hsv {
    float hue, saturation, value;
};

Hsv hsv(const QByteArray &color)
{
    const float r = quint8(color[0]), g = quint8(color[1]), b = quint8(color[2]);
    const auto hi = std::max({r, g, b}), span = hi - std::min({r, g, b});
    if (span == 0)
        return {0, 0, hi};
    const float h = hi == r ? (g-b)/span : hi == g ? 2+(b-r)/span : 4+(r-g)/span;
    return {h < 0 ? h + 6 : h, span / hi, hi};
}

QByteArray reactive(const Hsv &a, const Hsv &b, float amount)
{
    const float h = std::lerp(a.hue, b.hue, amount);
    const float s = std::lerp(a.saturation, b.saturation, amount);
    const float v = std::lerp(a.value, b.value, amount);
    QByteArray color(3, 0);
    for (int c = 0; c < 3; ++c) {
        const float offset = std::fmod(h + 6 - 2*c, 6.f);
        color[c] = char(qRound(v * (1 - s * std::clamp(2 - std::abs(offset - 3), 0.f, 1.f))));
    }
    return color;
}

QByteArray gradient(int column, int brightness)
{
    constexpr int stops[]{0xff0000, 0xff4000, 0xff7f00, 0xd4ff00, 0xffff00,
                          0x7fff00, 0x00ff00, 0x007f7f, 0x0000ff, 0x4d00ff, 0x8a00ff};
    constexpr int starts[]{0, 2, 4, 8, 10, 12, 16, 18, 20, 23, 25};
    const auto index = std::upper_bound(std::begin(starts), std::end(starts), column % 27) - starts - 1;
    const auto rgb = stops[index];
    QByteArray color(3, 0);
    for (int c = 0; c < 3; ++c)
        color[c] = char(((rgb >> (16 - 8*c) & 255) * brightness + 50) / 100);
    return color;
}
} // namespace

bool Visualizer::canLight(const Key &key, int brightness) const
{
    if (!key.count || cutoff(key.band) == 100)
        return false;
    if (highlight(key))
        return peak != base;
    if (mode == Gradient)
        return gradient(key.column, brightness) != base;
    return low != base || (mode == Reactive && high != base);
}

bool Visualizer::sameAnalysis(const Visualizer &other) const
{
    // Palettes and peak markers only affect painting. Editing either must
    // not restart adaptive gain or make the bars drop to zero.
    return automatic == other.automatic && (automatic || manual == other.manual) &&
           smooth == other.smooth && boost == other.boost && bass == other.bass && treble == other.treble;
}

QStringList Visualizer::activeFields() const
{
    QStringList result{"vizMode", "vizBase", "vizBoost", automatic ? "vizAuto" : "vizManual"};
    if (mode == Fixed) result << "vizFixed";
    if (mode == Reactive) result << "vizLow" << "vizHigh";
    if (smooth) result << "vizSmooth";
    if (bass) result << "vizBass";
    if (treble) result << "vizTreble";
    if (peaks) result << "vizPeaks" << "vizThreshold" << "vizPeak";
    return result;
}

bool Effects::clearAudio()
{
    const bool visible = bars != Bands{};
    bars = filtered = envelope = {};
    levels = pressure = {};
    return visible;
}

bool Effects::audio(const Bands &magnitudes)
{
    if (!lights.followsAudio())
        return false;
    const auto &v = *lights.visual;
    constexpr float steps[]{6, 6.5, 7, 7.5, 8, 8.5, 9, 9.5, 10, 12.5, 15, 17.5, 20, 22.5, 25,
                            27.5, 30, 32.5, 35, 37.5, 40, 42.5, 45, 47.5, 50, 52.5, 55, 57.5,
                            60, 65, 70, 75, 80, 85, 90, 95, 100};
    const auto previous = bars;
    for (int i = 0; i < int(bars.size()); ++i) {
        float magnitude = magnitudes[i];
        if (v.smooth) {
            filtered[i] = (filtered[i] + magnitude) * .5f;
            envelope[i] += (filtered[i] - envelope[i]) / (filtered[i] > envelope[i] ? 2 : 3);
            magnitude = envelope[i] < .251f ? 0.f : envelope[i];
        }
        const float scale = v.automatic ? steps[levels[i] + 2] : std::max(1, v.manual);
        float amplitude = std::min(1.f, magnitude / scale);
        if (v.automatic) {
            pressure[i] += (amplitude > .8f) - (amplitude < .4f);
            if (std::abs(pressure[i]) >= 6) {
                levels[i] = std::clamp(levels[i] + (pressure[i] > 0 ? 1 : -1), -2, int(std::size(steps)) - 3);
                pressure[i] = 0;
            }
        }
        const int threshold = v.cutoff(i);
        const float level = amplitude * (100 + v.boost);
        bars[i] = threshold == 100 ? 0.f : std::clamp((level - threshold) / (100 - threshold), 0.f, 1.f);
    }
    return bars != previous;
}

void Effects::paintBars(Frame &frame) const
{
    if (bars == Bands{})
        return;
    const auto &v = *lights.visual;
    std::array<QByteArray, Bands{}.size()> colors;
    if (v.mode == Visualizer::Reactive) {
        const auto low = hsv(v.low), high = hsv(v.high);
        for (int i = 0; i < int(bars.size()); ++i)
            colors[i] = reactive(low, high, bars[i]);
    }
    for (const auto &key : lamps(lights.layout)) {
        if (!key.count)
            continue;
        const auto level = bars[key.band];
        if (level <= 0 || lights.painted.contains(key.zone))
            continue;
        float amount = std::clamp(level * key.count - key.slot + 1, 0.f, 1.f);
        if (!v.smooth)
            amount = std::round(amount);
        if (amount <= 0)
            continue;
        const auto color = v.highlight(key) ? v.peak :
                           v.mode == Visualizer::Reactive ? colors[key.band] :
                           v.mode == Visualizer::Gradient ? gradient(key.column, lights.brightness) : v.low;
        auto &rgb = frame[key.zone];
        if (amount == 1) {
            rgb = color;
        } else {
            for (int c = 0; c < 3; ++c)
                rgb[c] = char(int(std::lerp(float(quint8(v.base[c])), float(quint8(color[c])), amount)));
        }
    }
}
} // namespace crosspoint
