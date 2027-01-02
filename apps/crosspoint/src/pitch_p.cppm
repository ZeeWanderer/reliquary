module;
#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <numbers>

module crosspoint.voice:pitch_p;
import crosspoint.fourier;
import crosspoint.acoustics;

namespace crosspoint::voice
{
// One analysis, two independent synthesis paths. Only the vocal changer
// needs a window of latency. The flanger can run by itself on a dry mic.
class Pitch
{
    static constexpr int size = 1024, hop = size / 4, half = size / 2;
    static constexpr double tau = 2 * std::numbers::pi;
    using FFT = audio::Fourier<size>;
    using Spectrum = std::array<float, half + 1>;
    FFT fft;
    std::array<float, size> window, input{};
    Spectrum phase{}, frequency{}, magnitude{}, envelope{};
    std::array<int, half + 1> peak{};
    int pos = 0;

    // Both selectors use the same control numbers as the device protocol.
    // The spectral curves and character voicings are Crosspoint's.
    struct Part {
        int mode = 0, cents = 0;
        float level = 1;
        Spectrum rotation{};
        std::array<float, size> output{};

        void configure(const auto &s, bool gain)
        {
            const int next = s.enabled ? s.mode : 0;
            if (next != mode) {
                output.fill(0);
                rotation.fill(0);
            }
            mode = next;
            cents = s.cents;
            level = gain ? std::pow(10.f, s.gain / 20.f) : 1.f;
        }
    } primary, secondary;

    struct Tap {
        // Cover 100 ms of nominal delay and up to 100% modulation.
        std::array<float, audio::rate / 5 + 2> samples;
        int next = 0, count = 0;

        void reset() { next = count = 0; }
        double step(double x, double frames)
        {
            constexpr int length = int(std::tuple_size_v<decltype(samples)>);
            samples[next] = float(x);
            if (++next == length) next = 0;
            count = std::min(length, count + 1);
            const int k = int(frames);
            if (k >= count) return 0;
            const auto at = [&](int lag) {
                return samples[(next - 1 - lag + length) % length];
            };
            return std::lerp(double(at(k)), k + 1 < count ? double(at(k + 1)) : 0., frames - k);
        }
    } chorus, flange;
    double delay = 0, depth = 0, delayRate = 0, shift = 0, shiftRate = 0, delayPhase = 0, pitchPhase = 0;
    double sweep = 0, speed = 0, amount = 0;
    int sweepMode = 0;
    std::array<double, 12> stages{};

    static double wrap(double phase) { return phase - std::floor(phase); }
    static double sine(double phase) { return std::sin(tau * phase); }

    void analyze()
    {
        FFT::Frame bins;
        for (int i = 0; i < size; ++i)
            bins[i] = window[i] * input[(pos + i) % size];
        fft.transform(bins);
        // Instantaneous frequency follows the residual phase after removing
        // each bin's expected advance between frames.
        double sum = 0;
        std::array<double, half + 2> power{};
        for (int k = 0; k <= half; ++k) {
            const auto angle = std::arg(bins[k]);
            const double diff = (angle - phase[k]) / tau - (k % 4) * .25;
            frequency[k] = k + 4 * (diff - std::round(diff));
            phase[k] = angle;
            magnitude[k] = std::abs(bins[k]);
            power[k + 1] = sum += std::norm(bins[k]);
        }
        // A smoothed spectral envelope lets formants move independently
        // of the harmonic spacing.
        for (int k = 0; k <= half; ++k) {
            const int lo = std::max(0, k - 5), hi = std::min(half + 1, k + 6);
            envelope[k] = std::sqrt((power[hi] - power[lo]) / (hi - lo));
            // Move the main lobe of each partial as a unit. Independent
            // rotations of the neighboring bins cancel even a pure tone.
            peak[k] = k;
            for (int i = std::max(1, k - 2); i <= std::min(half - 1, k + 2); ++i)
                if (magnitude[i] > magnitude[peak[k]])
                    peak[k] = i;
        }
    }

    void render(Part &part, double mod)
    {
        const double factor = std::exp2((part.cents + mod) / 1200.);
        const int mode = part.mode;
        double ratio = factor, formant = factor;
        switch (mode) {
        case 2: formant = 1; break; // Preserve vowels on pitch shift.
        case 3: ratio = std::exp2(mod / 1200.); break;
        case 7: ratio *= .75; formant *= .62; break;
        case 8: formant *= 1.4; break;
        case 9: ratio *= 1.5; formant *= 1.8; break;
        case 10: ratio *= .5; break;
        case 11: ratio *= 1.25; formant *= .8; break;
        case 13: ratio *= .5; formant *= .5; break;
        default: break;
        }
        FFT::Frame bins{};
        const auto envelopeAt = [&](double at) {
            at = std::clamp(at, 0., double(half));
            const auto a = int(at);
            return std::lerp(envelope[a], envelope[std::min(a + 1, half)], float(at - a));
        };
        for (int k = 1; k < half; ++k)
            part.rotation[k] = wrap(part.rotation[k] + frequency[k] * (ratio - 1) * hop / size);
        for (int k = 1; k < half; ++k) {
            const int center = peak[k];
            const double offset = frequency[center] * (ratio - 1);
            const auto dest = k + int(std::round(offset));
            if (dest < 1 || dest >= half || magnitude[k] < 1.e-9f)
                continue;
            const float hz = float(dest * audio::rate) / size;
            float gain = 1.f;
            if (formant != ratio) {
                const auto target = envelopeAt(center * ratio / formant);
                // A lone harmonic has no vocal envelope at its new pitch.
                // Correct vowels without suppressing a sparse voiced note.
                const float original = envelope[center];
                if (mode != 2 || target > original * .05f)
                    gain = std::clamp(target / (original + 1.e-8f), .25f, 3.f);
            }
            double angle = phase[k] + tau * part.rotation[center];
            // Character modes shape harmonics and their phases on top of
            // the adjustable pitch and formant controls.
            switch (mode) {
            case 4: angle = std::numbers::pi * dest; break;
            case 5: angle = phase[k] * 13. + k * 73.; gain *= std::min(1.f, hz / 1100); break;
            case 6: gain *= (hz < 350 || hz > 3500) ? .06f : 1.3f; break;
            case 7: gain *= 1.4f / (1 + hz / 2500); break;
            case 8: gain *= std::min(2.f, .35f + hz / 1600); break;
            case 9: angle += .15 * std::sin(k * .7); break;
            case 10: angle = std::numbers::pi * dest + .5 * std::sin(phase[k]); break;
            case 11: angle = std::round(angle * 1.5) / 1.5; break;
            case 12: gain *= std::min(1.f, 220.f / (1 + std::abs(std::remainder(hz, 440.f)) * 6)); break;
            case 13: gain *= std::min(1.f, 300.f / hz); break;
            case 14: gain /= 1 + std::pow(hz / 900.f, 4.f); break;
            default: break;
            }
            bins[dest] += std::polar(gain * magnitude[k], float(angle));
        }
        for (int k = 1; k < half; ++k)
            bins[size - k] = std::conj(bins[k]);
        fft.transform(bins, true);
        // Four overlapping Hann windows have a squared sum of 3/2.
        for (int i = 0; i < size; ++i)
            part.output[(pos + i) % size] += bins[i].real() * window[i] * (2.f / 3);
    }

    double modulate(double x)
    {
        sweep = wrap(sweep + speed);
        const double wave = .5 + .5 * sine(sweep);
        if (sweepMode < 3) {
            const double position = sweepMode == 2 ? wave : sweepMode == 1 ? sweep : 1 - sweep;
            const double y = flange.step(x, (0.0004 + .007 * position) * audio::rate);
            // Fade the join of a one-way sweep.
            const auto edge = sweepMode == 2 ? 1. : std::min(1., std::min(sweep, 1 - sweep) * 35);
            return std::lerp(x, y, amount * .5 * edge);
        }
        double y = x;
        const double center = 280 + wave * (sweepMode - 1) * 650;
        const double w = std::tan(std::numbers::pi * center / audio::rate);
        const double a = (w - 1) / (w + 1);
        for (int i = 0; i < (sweepMode - 2) * 4; ++i) {
            const double out = a * y + stages[i];
            stages[i] = y - a * out;
            if (std::abs(stages[i]) < 1.e-20) stages[i] = 0;
            y = out;
        }
        return std::lerp(x, y, .5 * amount);
    }

public:
    Pitch()
    {
        for (int i = 0; i < size; ++i)
            window[i] = .5 - .5 * std::cos(tau * i / size);
    }
    bool active() const noexcept { return primary.mode || secondary.mode || amount; }

    void configure(const auto &setup) noexcept
    {
        const bool prior = primary.mode || secondary.mode;
        const auto &s = setup.chorus;
        const auto &p = setup.phaser;
        const bool secondChanged = secondary.mode != (setup.secondary.enabled ? setup.secondary.mode : 0);
        primary.configure(setup.primary, setup.secondary.enabled);
        secondary.configure(setup.secondary, setup.secondary.enabled);
        if (prior && !primary.mode && !secondary.mode) {
            pos = 0;
            phase.fill(0);
            input.fill(0);
        }
        if (!secondary.mode || !s.enabled || secondChanged || delay != s.delay * (audio::rate / 1000)) {
            chorus.reset();
            pitchPhase = delayPhase = 0;
        }
        delay = s.enabled ? s.delay * (audio::rate / 1000) : 0;
        depth = s.depth / 100.;
        delayRate = s.rate / (100. * audio::rate);
        shift = s.enabled ? s.cents * .5 : 0;
        shiftRate = s.pitchRate * hop / (100. * audio::rate);
        if (!p.enabled || sweepMode != p.mode || !p.depth) {
            flange.reset();
            sweep = 0;
            stages.fill(0);
        }
        sweepMode = p.mode;
        amount = p.enabled ? p.depth / 100. : 0;
        speed = p.rate / (10. * audio::rate);
    }

    double process(double x) noexcept
    {
        if (primary.mode || secondary.mode) {
            const auto read = [this](Part &part) {
                const auto value = part.output[pos];
                part.output[pos] = 0;
                return value;
            };
            double mixed = (primary.mode ? read(primary) : input[pos]) * primary.level;
            if (secondary.mode) {
                double y = read(secondary);
                if (delay > 0) {
                    delayPhase = wrap(delayPhase + delayRate);
                    y = chorus.step(y, delay * (1 + depth * sine(delayPhase)));
                }
                mixed += y * secondary.level;
            }
            input[pos] = float(std::clamp(x, -64., 64.));
            pos = (pos + 1) % size;
            if (!(pos % hop)) {
                analyze();
                if (primary.mode) render(primary, 0);
                if (secondary.mode) {
                    pitchPhase = wrap(pitchPhase + shiftRate);
                    render(secondary, shift * sine(pitchPhase));
                }
            }
            x = mixed;
        }
        return amount ? modulate(x) : x;
    }
};
}
