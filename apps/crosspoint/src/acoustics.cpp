module;
#include <QLibrary>
#include <QStringList>
#include <QVariantMap>
#include <array>
#include <cmath>
#include <memory>
#include <numbers>
#include <random>

module crosspoint.acoustics;

namespace crosspoint::audio
{
QVariantMap defaults()
{
    // Existing profiles use the front HRTFs with no room reflections.
    QVariantMap values{{"level", 36}, {"spatial", true}, {"stereoStage", "front"}, {"surroundRoom", "gaming"}};
    for (const auto name : channels)
        values[QString("trim") + name] = 100;
    for (const int hz : bands)
        values["eq" + QString::number(hz)] = 0;
    return values;
}

const QVariantMap &listeningModes()
{
    static const QVariantMap choices{
        {"surroundRoom", QStringList{"entertainment", "gaming", "sports"}},
        {"stereoStage", QStringList{"off", "front", "wide", "traditional"}}
    };
    return choices;
}

bool validStage(const QString &field, const QString &value)
{
    return listeningModes().value(field).toStringList().contains(value);
}

QByteArray testSignal(bool bass)
{
    std::array<short, rate * 46 / 100> samples;
    std::minstd_rand random(35);
    std::uniform_real_distribution<double> noise(-1, 1);
    for (size_t i = 0; i < samples.size(); ++i) {
        const auto t = double(i) / rate, u = t < .19 ? t : t - .19;
        const double phase = 2 * std::numbers::pi * (t < .19 ? (bass ? 72 : 720) : (bass ? 90 : 1080)) * u;
        samples[i] = short(12000 * std::min(1., u / .003) * std::exp(-23 * u) *
                           (bass ? .7 * std::sin(phase) : .43 * std::sin(phase) + .15 * std::sin(2.49 * phase) + .42 * noise(random)));
    }
    return QByteArray(reinterpret_cast<const char *>(samples.data()), sizeof(samples));
}

// Only the offline filter generator loads OpenAL Soft.
struct Renderer::Output {
    QLibrary library{"openal", 1};
    void *device = nullptr, *context = nullptr;
    unsigned source = 0, buffer = 0;
    void (*render)(void *, void *, int) = nullptr;
    void *(*openDevice)(const char *);
    char (*closeDevice)(void *);
    char (*hasExtension)(void *, const char *);
    void *(*create)(void *, const int *);
    void (*destroy)(void *);
    char (*current)(void *);
    void (*query)(void *, int, int, int *);
    void (*genBuffers)(int, unsigned *);
    void (*genSources)(int, unsigned *);
    void (*deleteBuffers)(int, const unsigned *);
    void (*deleteSources)(int, const unsigned *);
    void (*position)(unsigned, int, float, float, float);
    void (*gain)(unsigned, int, float);
    void (*bind)(unsigned, int, int);
    void (*data)(unsigned, int, const void *, int, int);
    void (*start)(unsigned);
    void (*stop)(unsigned);
    int (*error)();
    ~Output()
    {
        if (context) {
            if (source)
                deleteSources(1, &source);
            if (buffer)
                deleteBuffers(1, &buffer);
            current(nullptr);
            destroy(context);
        }
        if (device)
            closeDevice(device);
    }
    QString setup()
    {
        auto get = [&]<typename T>(T &value, const char *name) {
            value = reinterpret_cast<T>(library.resolve(name));
            return value != nullptr;
        };
        if (!get(openDevice, "alcLoopbackOpenDeviceSOFT") || !get(closeDevice, "alcCloseDevice") ||
            !get(hasExtension, "alcIsExtensionPresent") || !get(create, "alcCreateContext") ||
            !get(destroy, "alcDestroyContext") || !get(current, "alcSetThreadContext") || !get(render, "alcRenderSamplesSOFT") ||
            !get(query, "alcGetIntegerv") || !get(genBuffers, "alGenBuffers") ||
            !get(genSources, "alGenSources") || !get(deleteBuffers, "alDeleteBuffers") ||
            !get(deleteSources, "alDeleteSources") || !get(position, "alSource3f") ||
            !get(gain, "alSourcef") || !get(bind, "alSourcei") || !get(data, "alBufferData") ||
            !get(start, "alSourcePlay") || !get(stop, "alSourceStop") || !get(error, "alGetError"))
            return "Install OpenAL Soft with loopback support.";
        device = openDevice(nullptr);
        if (!device)
            return "Cannot start the headphone renderer.";
        constexpr int hrtf = 0x1992;
        if (!hasExtension(device, "ALC_SOFT_HRTF"))
            return "OpenAL Soft HRTF unavailable";
        // ALC_SOFT_loopback, ALC_SOFT_HRTF and ALC_SOFT_output_limiter.
        constexpr int frequency = 0x1007, channels = 0x1990, stereo = 0x1501;
        constexpr int format = 0x1991, float32 = 0x1406, limiter = 0x199a;
        const int measure[]{frequency, rate, channels, stereo, format, float32, hrtf, 1, limiter, 0, 0};
        context = create(device, measure);
        if (!context || !current(context))
            return "Could not start playback";
        int actual = 0;
        query(device, hrtf, 1, &actual);
        if (!actual)
            return "OpenAL Soft could not enable headphone spatialization.";

        genBuffers(1, &buffer);
        genSources(1, &source);
        // A quiet impulse leaves headroom for the near ear.
        std::array<short, 1024> probe{};
        probe[32] = 4096;
        data(buffer, 0x1101, probe.data(), sizeof(probe), rate);
        bind(source, 0x1009, int(buffer));
        return error() ? "Cannot prepare the headphone test." : QString{};
    }
};

Renderer::Renderer() : output(std::make_unique<Output>())
{
    if (auto problem = output->setup(); !problem.isEmpty())
        throw problem;
}

Renderer::~Renderer() = default;

Response Renderer::impulse(double degrees)
{
    auto &o = *output;
    const double angle = degrees * std::numbers::pi / 180;
    o.stop(o.source);
    o.position(o.source, 0x1004, std::sin(angle), 0, -std::cos(angle));
    o.gain(o.source, 0x100a, 1.f);
    o.start(o.source);
    if (o.error())
        throw QStringLiteral("Cannot render the headphone response.");
    std::array<float, 4096> samples{};
    o.render(o.device, samples.data(), samples.size() / 2);
    Response response;
    double energy = 0;
    int last = 0;
    for (int frame = 32; frame < int(samples.size()) / 2; ++frame) {
        for (int ear = 0; ear < 2; ++ear) {
            const float value = samples[frame * 2 + ear];
            if (std::abs(value) > 1e-7f)
                last = frame;
            energy += double(value) * value;
        }
    }
    if (!std::isfinite(energy) || energy < 1e-7 || last >= 1024)
        throw QStringLiteral("OpenAL returned an unsupported headphone response.");
    // Match the total power of a single channel in the stereo downmix.
    const float scale = float(1 / std::sqrt(energy));
    for (int frame = 32; frame <= last; ++frame)
        for (int ear = 0; ear < 2; ++ear)
            response[ear].append(samples[frame * 2 + ear] * scale);
    return response;
}
} // namespace crosspoint::audio
