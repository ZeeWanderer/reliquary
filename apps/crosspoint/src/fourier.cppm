module;
#include <array>
#include <cmath>
#include <complex>
#include <numbers>
#include <utility>

export module crosspoint.fourier;

export namespace crosspoint::audio
{
// One immutable plan per window size. The caller owns the sample buffer.
template <int N>
class Fourier
{
    static_assert(N > 1 && (N & (N - 1)) == 0);
    using Complex = std::complex<float>;
    std::array<int, N> reversed{};
    std::array<Complex, N / 2> roots;
public:
    using Frame = std::array<Complex, N>;

    Fourier()
    {
        for (int i = 0; i < N; ++i) {
            reversed[i] = (reversed[i / 2] >> 1) | (i % 2 * N / 2);
            if (i < N / 2)
                roots[i] = std::polar(1.f, -2.f * std::numbers::pi_v<float> * i / N);
        }
    }
    void transform(Frame &bins, bool inverse = false) const noexcept
    {
        for (int i = 0; i < N; ++i)
            if (i < reversed[i])
                std::swap(bins[i], bins[reversed[i]]);
        for (int step = 1; step < N; step *= 2)
            for (int start = 0; start < N; start += 2 * step)
                for (int j = 0; j < step; ++j) {
                    auto &a = bins[start + j];
                    auto &b = bins[start + j + step];
                    const auto root = roots[j * (N / (2 * step))];
                    const auto t = b * (inverse ? std::conj(root) : root);
                    b = a - t;
                    a += t;
                }
        if (inverse)
            for (auto &v : bins)
                v *= 1.f / N;
    }
};
}
