module;
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <numbers>

module crosspoint.voice:ambience_p;
import crosspoint.acoustics;

namespace crosspoint::voice
{
class Ambience
{
    static constexpr int rate = audio::rate;
    static constexpr int ms = rate / 1000;

    static double pole(int hz) noexcept
    {
        return -std::expm1(-2 * std::numbers::pi * hz / rate);
    }

    static double clean(double value) noexcept
    {
        // Allow over-range peaks through to the limiter but keep failed
        // samples and subnormal tails out of the feedback paths.
        return std::isfinite(value) && std::abs(value) >= 1e-24 ? std::clamp(value, -1e6, 1e6) : 0.;
    }

    template<int capacity>
    struct History {
        std::array<float, capacity> data;
        int next = 0, available = 0;

        // Invalidating a full two-second line must take the same time as
        // resetting an empty one. Never read samples from an earlier session.
        void reset() noexcept { next = available = 0; }
        double read(int age) const noexcept
        {
            if (age <= 0 || age > available)
                return 0.;
            return data[next < age ? next + capacity - age : next - age];
        }
        void push(double value) noexcept
        {
            data[next] = float(clean(value));
            if (++next == capacity)
                next = 0;
            available = std::min(available + 1, capacity);
        }
    };

    struct Ring {
        // Interpolate the five periodic waveforms from 256 phase points.
        // The half-wave starts at the crest, the sine at a rising zero.
        static constexpr int points = 256;
        inline static const auto table = [] {
            std::array<std::array<double, points>, 5> waves;
            for (int i = 0; i < points; ++i) {
                const double t = double(i) / points;
                waves[0][i] = std::sin(2 * std::numbers::pi * t);
                waves[1][i] = t <= .75 ? 1. - std::abs(4. * t - 1.) : 4. * t - 4.;
                waves[2][i] = 2. * t - 1.;
                waves[3][i] = t < .5 ? 1. : -1.;
                waves[4][i] = std::max(0., std::cos(2 * std::numbers::pi * t));
            }
            return waves;
        }();
        int phase = 0, hz = 0, shape = 0, percent = 0;
        double mix = 0;

        void configure(const auto &stage) noexcept
        {
            const int amount = stage.enabled ? stage.mix : 0;
            if (percent != amount) {
                percent = amount;
                // The middle of the carrier blend is steeper than the
                // end stops. Preserve exact dry and wet at both extremes.
                mix = !amount ? 0. : amount == 100 ? 1. : 1. / (1. + std::pow(10., 2.5 - .05 * amount));
                if (!mix)
                    phase = 0;
            }
            hz = stage.hz;
            shape = stage.mode;
        }

        double process(double x) noexcept
        {
            const auto &wave = table[shape];
            const int index = phase * points / rate;
            const double fraction = double(phase * points % rate) / rate;
            const double carrier = std::lerp(wave[index], wave[(index + 1) % points], fraction);
            phase += hz;
            if (phase >= rate)
                phase -= rate;
            return x * (1. - mix + mix * carrier);
        }
    } ring;

    struct Delay {
        struct Line {
            History<2 * rate> history;
            int previous = 0, target = 0, fade = 0;
            double bass = 0, treble = 0;

            void reset() noexcept
            {
                history.reset();
                target = fade = 0;
                bass = treble = 0;
            }
            void time(int length) noexcept
            {
                if (target == length)
                    return;
                previous = target;
                target = length;
                fade = previous ? 5 * ms : 0;
            }
            double read() noexcept
            {
                const double sample = history.read(target);
                if (!fade)
                    return sample;
                return std::lerp(sample, history.read(previous), double(fade--) / (5 * ms));
            }
            // Trapezoidal one-pole stages. Both newly injected audio and
            // the returning echo pass through the same band limits.
            static double filter(double x, double alpha, double &state) noexcept
            {
                const double step = alpha * (x - state);
                const double y = state + step;
                state = clean(y + step);
                return y;
            }
            void push(double x, double highPass, double lowPass) noexcept
            {
                x -= filter(x, highPass, bass);
                history.push(filter(x, lowPass, treble));
            }
        } left, right;
        double wet = 0, dry = 1, feedback = 0, highPass = 0, lowPass = 0;
        int mode = 0, tone = -1;
        bool cross = false;

        void configure(const auto &stage) noexcept
        {
            if (!stage.enabled || !stage.mix) {
                if (wet) {
                    left.reset();
                    right.reset();
                    wet = 0;
                }
                return;
            }
            wet = std::sqrt(.01 * stage.mix);
            dry = std::sqrt(.01 * (100 - stage.mix));
            left.time(stage.left * ms);
            right.time(stage.right * ms);
            mode = stage.mode;
            cross = stage.cross != 0;
            feedback = stage.feedback * .01;
            if (tone != stage.tone) {
                tone = stage.tone;
                const auto coefficient = [](int hz) {
                    const double g = std::tan(std::numbers::pi * hz / rate);
                    return g / (1. + g);
                };
                highPass = coefficient(std::array{60, 80, 1000}[tone]);
                lowPass = coefficient(std::array{18000, 800, 10000}[tone]);
            }
        }

        double process(double x) noexcept
        {
            const double l = left.read(), r = right.read();
            // Normal and crossed inputs coincide on a mono microphone.
            // A single-sided input can still alternate via crossed feedback.
            const double input = wet * x;
            const double inputL = mode == 2 ? input : mode == 3 ? 0. : .5 * input;
            const double inputR = input - inputL;
            left.push(inputL + feedback * (cross ? r : l), highPass, lowPass);
            right.push(inputR + feedback * (cross ? l : r), highPass, lowPass);
            return dry * x + l + r;
        }
    } delay;

    struct Reverb {
        // Nominal time in milliseconds at maximum size, left and right
        // levels in dB, and which reflections pass through the low-pass.
        struct Reflection { double time; int left, right; bool filtered; };
        static constexpr Reflection patterns[10][8] = {
            {},
            {{13.4, -15, -15, false}, {18, -12, -27, false}, {25.2, -18, -18, false}},
            {{26, -12, -12, false}, {52, -15, -30, false}, {55, -35, -20, true}, {80, -18, -18, true}},
            {{26, -12, -12, false}, {52, -15, -30, false}, {55, -35, -20, false}, {80, -18, -18, true},
             {150, -18, -33, true}, {200, -35, -20, true}, {235, -20, -35, true}, {300, -23, -23, true}},
            {{1500, -12, -12, true}},
            {{1500, -12, -12, true}, {3000, -18, -18, true}},
            {{1500, -12, -12, true}, {3000, -18, -18, true}, {4500, -23, -23, true}},
            {{200, -9, -9, false}, {400, -12, -12, false}, {600, -15, -15, false}, {800, -18, -18, false},
             {1000, -21, -21, false}, {1200, -23, -23, false}, {1400, -26, -26, false}},
            {{200, -6, -21, false}, {400, -24, -9, false}, {600, -12, -27, false}, {800, -30, -15, false},
             {1000, -18, -33, false}, {1200, -35, -20, false}, {1400, -23, -38, false}},
            {{1700, -9, -12, true}, {1800, -15, -12, true}, {1900, -15, -18, true}, {2000, -21, -18, true},
             {2100, -21, -24, true}, {2200, -26, -23, true}, {2300, -26, -29, true}}
        };
        struct Tap { int time; double gain; bool filtered; };
        History<4500 * ms> reflections;
        std::array<Tap, 8> taps;
        int count = 0, size = 0, mode = 0, hz = 0;
        double mix = 0, late = 0, low = 0, alpha = 0;

        // An orthogonal eight-line feedback network builds the diffuse tail.
        // Each line attenuates by 60 dB over the same time, independently
        // of its length. Additional damping shortens the high-frequency tail.
        static constexpr std::array lengths{1181, 1327, 1489, 1619, 1789, 2003, 2267, 2539};
        struct Path {
            History<lengths.back()> history;
            int length = 0;
            double feedback = 0, damped = 0;
        };
        std::array<Path, lengths.size()> lines;

        void configure(const auto &stage) noexcept
        {
            if (!stage.enabled || !stage.mix) {
                if (!mix)
                    return;
                mix = 0;
                reflections.reset();
                low = 0;
                for (auto &line : lines) {
                    line.history.reset();
                    line.damped = 0;
                }
                return;
            }
            mix = stage.mix * .01;
            late = stage.late * .01;
            if (hz != stage.hz) {
                hz = stage.hz;
                alpha = pole(hz);
            }
            if (size == stage.size && mode == stage.mode)
                return;
            size = stage.size;
            if (mode != stage.mode) {
                mode = stage.mode;
                low = 0;
            }
            const double scale = .2 + .008 * size;
            count = 0;
            for (const auto tap : patterns[mode]) {
                if (!tap.time)
                    break;
                const double mono = .5 * (std::pow(10., tap.left * .05) + std::pow(10., tap.right * .05));
                taps[count++] = {int(std::round(tap.time * ms * size / 100.)), mono, tap.filtered};
            }
            const double decay = (.24 + .026 * size) * rate;
            for (std::size_t i = 0; i < lines.size(); ++i) {
                auto &line = lines[i];
                line.length = int(std::round(lengths[i] * scale));
                line.feedback = std::pow(.001, line.length / decay);
            }
        }

        double process(double x) noexcept
        {
            double early = 0, filtered = 0;
            for (int i = 0; i < count; ++i) {
                const auto &tap = taps[i];
                (tap.filtered ? filtered : early) += tap.gain * reflections.read(tap.time);
            }
            // A shared low-pass after summing the selected taps needs
            // only one history of the microphone signal.
            low = clean(low + alpha * (filtered - low));
            early += low;
            reflections.push(x);

            double sum = 0, tail = 0;
            for (std::size_t i = 0; i < lines.size(); ++i) {
                auto &line = lines[i];
                const double y = line.history.read(line.length);
                line.damped = clean(.64 * y + .36 * line.damped);
                sum += line.damped;
                tail += i % 2 ? -y : y;
            }
            constexpr double norm = 1. / (2 * std::numbers::sqrt2);
            for (auto &line : lines)
                line.history.push(norm * (x + early) + line.feedback * (.25 * sum - line.damped));
            return std::lerp(x, std::lerp(early, norm * tail, late), mix);
        }
    } reverb;

public:
    void configure(const auto &setup) noexcept
    {
        ring.configure(setup.ring);
        delay.configure(setup.delay);
        reverb.configure(setup.reverb);
    }

    bool active() const noexcept { return ring.mix || delay.wet || reverb.mix; }

    double process(double mono) noexcept
    {
        if (ring.mix) mono = ring.process(mono);
        if (delay.wet) mono = delay.process(mono);
        if (reverb.mix) mono = reverb.process(mono);
        return mono;
    }
};
}
