module;
#include <QByteArray>
#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstring>
#include <numbers>
#include <optional>

module crosspoint.effects;
import crosspoint.fourier;

namespace crosspoint
{
namespace
{
constexpr int size = 2048;
constexpr int rate = 48000;
constexpr int stride = 2 * sizeof(float);
constexpr int windowBytes = size * stride;
using Complex = std::complex<float>;

struct Plan {
    audio::Fourier<size> fft;
    std::array<float, size> window;
    Plan()
    {
        for (int i = 0; i < size; ++i) {
            const float phase = -2.f * std::numbers::pi_v<float> * i / size;
            window[i] = .54f - .46f * std::cos(phase * size / (size - 1));
        }
    }
};

Bands analyze(const char *input)
{
    static const Plan plan;
    // The reference analyzes a mono mix, including phase cancellation.
    std::array<Complex, size> bins;
    for (int i = 0; i < size; ++i) {
        float pair[2];
        std::memcpy(pair, input + stride * i, stride);
        for (auto &v : pair)
            v = std::isfinite(v) ? std::clamp(v, -1.f, 1.f) : 0.f;
        bins[i] = .5f * (pair[0] + pair[1]) * plan.window[i];
    }
    plan.fft.transform(bins);
    // The two highest bands drive the media controls on the PRO X TKL.
    constexpr int edges[]{60, 170, 310, 600, 1000, 1500, 2000, 2500, 3000, 4000, 5000, 6000};
    static_assert(std::size(edges) == Bands{}.size() + 1);
    Bands result{};
    for (int i = 0; i < int(result.size()); ++i) {
        float power = 0;
        for (int k = edges[i] * size / rate; k <= edges[i + 1] * size / rate; ++k)
            power = std::max(power, std::norm(bins[k]));
        result[i] = std::sqrt(power);
    }
    return result;
}
} // namespace

std::optional<Bands> Spectrum::append(const QByteArray &samples)
{
    if (samples.isEmpty()) {
        pending = {};
        return std::nullopt;
    }
    // Bound storage even if a delayed pipe delivers many frames at once.
    const auto count = pending.size() + samples.size();
    if (count < windowBytes) {
        pending.append(samples);
        return std::nullopt;
    }
    const auto skip = (count / windowBytes - 1) * windowBytes;
    const auto offset = std::max(qsizetype(0), skip - pending.size());
    pending.remove(0, skip);
    pending.append(samples.constData() + offset, samples.size() - offset);
    const auto result = analyze(pending.constData());
    pending.remove(0, windowBytes);
    return result;
}

Bands Spectrum::preview(qint64 elapsed)
{
    // A quiet bed and staggered peaks exercise the full manual range.
    // Keep the same input at every gain so adjustments remain visible.
    Bands result;
    const double t = elapsed / 1000.;
    for (int i = 0; i < int(result.size()); ++i) {
        const double pulse = .5 + .5 * std::sin(4 * t - i * .76);
        const double peak = pulse * pulse;
        result[i] = float((5 + 4 * std::sin(2.1 * t + i)) * pulse + 100 * peak * peak);
    }
    return result;
}
} // namespace crosspoint
