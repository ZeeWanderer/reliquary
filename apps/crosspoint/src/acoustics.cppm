module;
#include <QByteArray>
#include <QList>
#include <QString>
#include <QVariantMap>
#include <array>
#include <memory>

export module crosspoint.acoustics;

export namespace crosspoint::audio
{
inline constexpr int rate = 48000;
inline constexpr std::array channels{"FL", "FR", "FC", "LFE", "RL", "RR", "SL", "SR"};
inline constexpr std::array angles{-30, 30, 0, 0, -150, 150, -90, 90};
inline constexpr std::array bands{80, 240, 750, 2200, 6600};
// A profile stores individual band gains. Both the editor and the session
// recognize a built-in curve by the same ordered set of gains.
struct EqualizerCurve {
    const char *name;
    std::array<int, bands.size()> gains;
};
inline constexpr std::array<EqualizerCurve, 8> equalizerCurves{{
    {"Flat", {0, 0, 0, 0, 0}},
    {"FPS", {2, 2, 0, 4, 1}},
    {"MOBA", {0, -2, 3, 3, 3}},
    {"TSM Bjergsen", {2, 2, -1, 4, 4}},
    {"TSM Hamlinz", {1, 1, 2, 3, -1}},
    {"TSM Myth", {3, 1, 2, 3, 2}},
    {"London Spitfire Profit", {-2, -1, 1, 2, 3}},
    {"G2 shox", {1, -1, -2, 1, 2}}
}};
QVariantMap defaults();
const QVariantMap &listeningModes();
bool validStage(const QString &field, const QString &value);
QByteArray testSignal(bool bass = false);
using Response = std::array<QList<float>, 2>;

// Only the isolated filter generator measures the stereo impulses.
class Renderer
{
public:
    Renderer();
    ~Renderer();
    Response impulse(double degrees);

private:
    struct Output;
    std::unique_ptr<Output> output;
};
}
