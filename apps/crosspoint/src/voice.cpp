module;
#include <QJsonValue>
#include <QVariantMap>
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <memory>
#include <numbers>
#include <optional>
#include <span>
#include <string>

module crosspoint.voice;
import crosspoint.acoustics;
import :pitch_p;
import :ambience_p;

namespace crosspoint::voice
{
namespace
{
using audio::rate;

double amplitude(double db) { return std::pow(10., db / 20.); }
double response(double ms) { return ms > 0 ? -std::expm1(-1000. / (ms * rate)) : 1.; }
// Keep long stretches of silence out of the CPU's subnormal range.
double quiet(double x) { return std::abs(x) < 1.e-24 ? 0. : x; }

struct Biquad {
    double b0, b1, b2, a1, a2;
    double first = 0, second = 0;

    enum Kind { HighPass, Bell, BandPass };
    Biquad(const Stage &s, Kind kind)
    {
        const double w = 2 * std::numbers::pi * s.hz / rate;
        const double q = kind == HighPass ? std::numbers::sqrt2 / 2 : s.q / (kind == Bell ? 10. : 4.);
        const double alpha = std::sin(w) / (2 * q), c = std::cos(w);
        const double gain = kind == Bell ? amplitude(s.gain / 2.) : 1.;
        const double scale = 1 / (1 + alpha / gain);
        a1 = -2 * c * scale;
        a2 = (1 - alpha / gain) * scale;
        if (kind == HighPass) {
            b0 = b2 = (1 + c) * scale / 2;
            b1 = -2 * b0;
        } else if (kind == Bell) {
            b0 = (1 + alpha * gain) * scale;
            b1 = a1;
            b2 = (1 - alpha * gain) * scale;
        } else {
            // Unity at the detector frequency, independent of bandwidth.
            b0 = alpha * scale;
            b1 = 0;
            b2 = -b0;
        }
    }

    double operator()(double x)
    {
        const double y = b0 * x + first;
        first = quiet(b1 * x - a1 * y + second);
        second = quiet(b2 * x - a2 * y);
        return y;
    }
};

// Estimate stationary noise separately in eight bands. Adjacent low-pass
// differences telescope to the input at unity gain, without a frame delay.
struct Denoiser {
    struct Band {
        double memory = 0, pole = 1, energy = 0, power = 0, noise = 0, gain = 1, target = 1;
    };
    std::array<Band, 8> bands;
    double margin, bias, close, floor;
    const double open = response(2);
    static constexpr int period = rate / 1000;
    int count = 0;

    explicit Denoiser(const Stage &s)
        : margin(amplitude(s.sensitivity)), bias(amplitude(s.bias / 4.)),
          close(response(s.release)), floor(amplitude(s.floor))
    {
        for (int i = 0; i < 7; ++i)
            bands[i].pole = 1 - std::exp(-2 * std::numbers::pi * (125 << i) / rate);
    }

    double operator()(double x)
    {
        double lower = 0, result = 0;
        const bool update = ++count == period;
        if (update)
            count = 0;
        for (auto &b : bands) {
            b.memory = quiet(b.memory + b.pole * (x - b.memory));
            const double part = b.memory - lower;
            lower = b.memory;
            b.energy += part * part;
            if (update) {
                // Learn quiet backgrounds quickly, then let the floor rise
                // slowly under speech. Protect sustained voiced notes.
                b.power = quiet(b.power + .2 * (b.energy / period - b.power));
                b.energy = 0;
                if (b.noise == 0)
                    b.noise = std::min(1.e-5, b.power);
                const double speed = b.power < b.noise ? .05 : .0003;
                b.noise = std::clamp(b.noise + speed * (b.power - b.noise), 1.e-12, 1.e-4);
                const double snr = std::sqrt(b.power / b.noise) / bias;
                b.target = std::clamp((snr - 1.) / margin, floor, 1.);
            }
            b.gain += (b.target > b.gain ? open : close) * (b.target - b.gain);
            result += part * b.gain;
        }
        return result;
    }
};

struct Gate {
    double threshold, attack, release, floor, gain;
    int hold, remaining = 0;

    explicit Gate(const Stage &s)
        : threshold(amplitude(s.threshold)), attack(response(s.attack)),
          release(response(s.release)), floor(amplitude(s.floor)), gain(floor),
          hold(s.hold * rate / 1000) {}

    double operator()(double x)
    {
        if (std::abs(x) >= threshold)
            remaining = hold + 1;
        if (remaining) {
            --remaining;
            gain += attack * (1. - gain);
        } else {
            gain += release * (floor - gain);
        }
        return x * gain;
    }
};

// Smooth the reduction, holding peaks briefly to avoid tracking individual
// waveform cycles. Zero attack acts on the triggering sample itself.
struct Reduction {
    double attack, release, peak = 0, gain = 1;
    const double decay = response(5);

    explicit Reduction(const Stage &s) : attack(response(s.attack)), release(response(s.release)) {}

    double detect(double x)
    {
        peak = std::max(std::abs(x), quiet(peak * (1 - decay)));
        return peak;
    }

    double apply(double target)
    {
        gain += (target < gain ? attack : release) * (target - gain);
        return gain;
    }
};

struct DynamicBand {
    Biquad band;
    Reduction reduction;
    double threshold, floor;

    explicit DynamicBand(const Stage &s)
        : band(s, Biquad::BandPass), reduction(s), threshold(amplitude(s.threshold)),
          floor(amplitude(s.floor)) {}

    double operator()(double x)
    {
        const double part = band(x), peak = reduction.detect(part);
        const double target = peak > threshold ? std::max(floor, threshold / peak) : 1.;
        return x + (reduction.apply(target) - 1.) * part;
    }
};

struct Compressor {
    Reduction reduction;
    double pre, post, threshold, exponent;

    explicit Compressor(const Stage &s)
        : reduction(s), pre(amplitude(s.pre)), post(amplitude(s.post)),
          threshold(amplitude(s.threshold)), exponent(1. - 1. / s.ratio) {}

    double operator()(double x)
    {
        x *= pre;
        const double peak = reduction.detect(x);
        const double target = peak > threshold ? std::pow(threshold / peak, exponent) : 1.;
        return x * reduction.apply(target) * post;
    }
};

struct Limiter {
    Reduction reduction;
    double boost;

    explicit Limiter(const Stage &s) : reduction(s), boost(amplitude(s.boost)) {}

    double operator()(double x)
    {
        x *= boost;
        const double peak = reduction.detect(x);
        const double scale = reduction.apply(peak > 1 ? 1 / peak : 1.);
        // A nonzero attack lets transients reach the hard ceiling.
        return std::clamp(x * scale, -1., 1.);
    }
};
}

struct Chain::State {
    std::array<std::optional<Biquad>, 4> filters;
    std::optional<Denoiser> noise;
    std::optional<Gate> gate;
    std::optional<DynamicBand> deEss, dePop;
    std::optional<Compressor> compressor;
    std::optional<Limiter> limiter;
    Pitch pitch;
    Ambience ambience;
    double level = 1;
    bool bypass = true;

    const std::span<const Control> fields = controls();
    Setup current;

    void edit(const QVariantMap &settings)
    {
        Setup setup;
        for (const auto &field : fields) {
            const auto key = QString::fromStdString(field.name);
            const auto it = settings.constFind(key);
            const bool supplied = it != settings.cend() && valid(key, QJsonValue::fromVariant(*it));
            (setup.*field.stage).*field.parameter = supplied ? it->toInt() : field.initial;
        }
        apply(setup);
    }

    // Retain all unrelated stages, e.g. adjusting output must not retrain
    // the noise estimator or abruptly close an open gate.
    void apply(Setup next) noexcept
    {
        if (next.bypass.enabled)
            next = {};
        if (!next.low.gain) next.low.enabled = 0;
        if (!next.mid.gain) next.mid.enabled = 0;
        if (!next.high.gain) next.high.enabled = 0;
        const auto update = [&](auto &effect, Stage Setup::*member, auto... args) {
            const auto &stage = next.*member;
            if (stage == current.*member)
                return;
            current.*member = stage;
            if (stage.enabled)
                effect.emplace(stage, args...);
            else
                effect.reset();
        };
        update(filters[0], &Setup::highPass, Biquad::HighPass);
        update(filters[1], &Setup::low, Biquad::Bell);
        update(filters[2], &Setup::mid, Biquad::Bell);
        update(filters[3], &Setup::high, Biquad::Bell);
        update(noise, &Setup::noise);
        update(gate, &Setup::gate);
        update(deEss, &Setup::deEss);
        update(dePop, &Setup::dePop);
        update(compressor, &Setup::compressor);
        pitch.configure(next);
        ambience.configure(next);
        update(limiter, &Setup::limiter);
        if (current.output != next.output) {
            current.output = next.output;
            const double value = next.output.enabled ? (.95 * next.output.level + 5.) / 100. : 1.;
            level = value * value * value;
        }
        bypass = !filters[0] && !filters[1] && !filters[2] && !filters[3]
              && !noise && !gate && !deEss && !dePop && !compressor && !pitch.active() && !ambience.active() && !limiter;
    }

    double process(double x)
    {
        if (filters[0]) x = (*filters[0])(x);
        if (noise) x = (*noise)(x);
        if (gate) x = (*gate)(x);
        for (size_t i = 1; i < filters.size(); ++i)
            if (filters[i])
                x = (*filters[i])(x);
        if (deEss) x = (*deEss)(x);
        if (dePop) x = (*dePop)(x);
        if (compressor) x = (*compressor)(x);
        if (pitch.active()) x = pitch.process(x);
        if (ambience.active()) x = ambience.process(x);
        if (limiter) x = (*limiter)(x);
        return level * x;
    }
};

Chain::Chain(const QVariantMap &settings) : state(std::make_unique_for_overwrite<State>()) { edit(settings); }
Chain::~Chain() = default;

void Chain::edit(const QVariantMap &settings)
{
    state->edit(settings);
}

void Chain::configure(std::span<const float *const> ports) noexcept
{
    Setup next;
    for (size_t i = 0; i < state->fields.size(); ++i) {
        const auto &field = state->fields[i];
        const float raw = i < ports.size() && ports[i] ? *ports[i] : float(field.initial);
        int value = field.initial;
        if (raw >= field.low && raw <= field.high && raw == int(raw) && field.accepts(int(raw)))
            value = int(raw);
        (next.*field.stage).*field.parameter = value;
    }
    state->apply(next);
}

void Chain::reset() noexcept
{
    state->apply({});
}

void Chain::process(std::span<float> samples) noexcept
{
    if (state->bypass) {
        for (auto &sample : samples)
            sample = std::isfinite(sample) ? float(sample * state->level) : 0.f;
        return;
    }
    for (float &sample : samples) {
        const double y = state->process(std::isfinite(sample) ? sample : 0.f);
        // Keep over-range peaks available to the editor's clip indicator.
        constexpr double limit = std::numeric_limits<float>::max();
        sample = std::isfinite(y) ? float(std::clamp(y, -limit, limit)) : 0.f;
    }
}
}
