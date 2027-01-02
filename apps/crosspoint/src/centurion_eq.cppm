module;
#include <QByteArray>
#include <QString>
#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

export module crosspoint.centurion.eq;
import crosspoint.acoustics;
import crosspoint.centurion;

namespace crosspoint::centurion
{
namespace
{
// Centurion 0636 v1, PRO X 2 layout 80 18 f4 0c 05 00. The device
// takes fixed-point sections for both rates, independent of PipeWire.
using Section = std::array<double, 5>; // b0, b1, b2, a1, a2
using Cascade = std::array<Section, audio::bands.size()>;
static_assert(audio::bands.size() == 5);
constexpr double turn = 2 * std::numbers::pi;

Section peak(int rate, int hz, int db, int q)
{
    const double w = turn * hz / rate;
    const double a = std::pow(10., db / 40.);
    const double alpha = std::sin(w) / (2 * q);
    const double divisor = 1 + alpha / a;
    const double middle = -2 * std::cos(w) / divisor;
    return {(1 + alpha * a) / divisor, middle, (1 - alpha * a) / divisor, middle, (1 - alpha / a) / divisor};
}

// Measure the largest response after each section on the 1 Hz grid.
// Rotating by one sample gives (x+z)cos(w)+y and (x-z)sin(w) for the
// real and imaginary components of each quadratic. Keep only five maxima.
auto maxima(const Cascade &sections, int rate)
{
    std::array<double, audio::bands.size()> levels{};
    for (int hz = 0; hz < rate / 2; ++hz) {
        const double c = std::cos(turn * hz / rate);
        const double s2 = 1 - c * c;
        const auto power = [=](double x, double y, double z) {
            const double real = (x + z) * c + y;
            return real * real + (x - z) * (x - z) * s2;
        };
        double level = 1;
        for (size_t i = 0; i < sections.size(); ++i) {
            const auto &[b0, b1, b2, a1, a2] = sections[i];
            level *= power(b0, b1, b2) / power(1., a1, a2);
            levels[i] = std::max(levels[i], level);
        }
    }
    for (double &level : levels)
        level = std::sqrt(level);
    return levels;
}

void word(QByteArray &out, unsigned value)
{
    out.append(char(value)).append(char(value >> 8));
}

void fixed(QByteArray &out, double value, int fractionalBits)
{
    // Signed 24-bit, left aligned. High word first, little-endian per word.
    constexpr int limit = 1 << 23;
    const auto rounded = std::floor(value * (1 << fractionalBits) + .5);
    const auto bits = unsigned(int(std::clamp(rounded, -double(limit), double(limit - 1))));
    word(out, bits >> 8);
    word(out, bits << 8);
}

void appendCascade(QByteArray &out, const EqCurve &curve, int rate)
{
    std::array<int, 5> order{0, 1, 2, 3, 4};
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return curve.gains[a] > curve.gains[b]; });
    Cascade sections;
    for (size_t i = 0; i < order.size(); ++i) {
        const int band = order[i];
        sections[i] = peak(rate, audio::bands[band], curve.gains[band], curve.widths[band]);
    }
    const auto levels = maxima(sections, rate);
    // First stage reserves headroom for the entire cascade. Subsequent
    // stages may amplify cuts only while the partial response stays <= 4.
    const double headroom = 1.19 * std::max(1., levels.back() / 4);
    double master = headroom;
    word(out, 53);
    word(out, sections.size());
    for (size_t i = 0; i < sections.size(); ++i) {
        const auto &b = sections[i];
        double scale = std::max({std::abs(b[0]), std::abs(b[1]) / 2, std::abs(b[2])});
        if (levels[i] > 4 * master * scale)
            scale = std::max(1., scale);
        master *= scale;
        if (i == 0)
            scale *= headroom;
        for (size_t j = 0; j < b.size(); ++j)
            fixed(out, j < 3 ? b[j] / scale : b[j], j == 1 || j == 3 ? 22 : 23);
    }
    fixed(out, master, 18);
}

QByteArray parameters(const EqCurve &curve, char selector)
{
    QByteArray out;
    out.reserve(253);
    out.append(selector).append(char(audio::bands.size()));
    for (size_t i = 0; i < audio::bands.size(); ++i) {
        const int hz = audio::bands[i], db = curve.gains[i], q = curve.widths[i];
        if (db < -12 || db > 12 || q < 1 || q > 127)
            throw QStringLiteral("Invalid headset EQ gain or Q.");
        out.append(char(hz >> 8)).append(char(hz)).append(char(db)).append(char(q));
    }
    out.append(QByteArray::fromHex("055ae300030e0002000000"));
    word(out, 1);
    appendCascade(out, curve, 44100);
    word(out, 2);
    appendCascade(out, curve, 48000);
    return out;
}
}

// Offline F2 payloads only. Save always uses the headset's current curve.
export QByteArray currentParameters(const EqCurve &curve)
{
    return parameters(curve, 0);
}

export QByteArray saveParameters(const OnboardEq &reading)
{
    return parameters(reading.current, char(0x80));
}
}
