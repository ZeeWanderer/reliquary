#include <QJsonValue>
#include <QLibrary>
#include <QScopeGuard>
#include <QTest>
#include <QVariantMap>
#include <ladspa.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <limits>
#include <numbers>
#include <random>
#include <span>
#include <string>
#include <vector>
import crosspoint.acoustics;
import crosspoint.voice;
import crosspoint.voicegate;

using namespace crosspoint::voice;
using crosspoint::audio::rate;

namespace
{
double energy(std::span<const float> samples)
{
    double sum = 0;
    for (const double sample : samples)
        sum += sample * sample;
    return sum;
}

// Measure the last tenth of a second, after the filters settle.
double responseDb(const QVariantMap &settings, int hz)
{
    std::vector<float> tone(rate / 2);
    for (int i = 0; i < int(tone.size()); ++i)
        tone[i] = .4 * std::sin(2 * std::numbers::pi * hz * i / rate);
    const auto tail = std::span(tone).last(rate / 10);
    const double original = energy(tail);
    Chain processor(settings);
    processor.process(tone);
    return 10 * std::log10(energy(tail) / original);
}

struct Microphone {
    const LADSPA_Descriptor &plugin;
    LADSPA_Handle instance;
    QMap<QString, float> ports;
    unsigned long input = 0, output = 0;

    explicit Microphone(const LADSPA_Descriptor &descriptor)
        : plugin(descriptor), instance(plugin.instantiate(&plugin, rate))
    {
        if (!instance)
            return;
        for (unsigned long i = 0; i < plugin.PortCount; ++i) {
            const QString key = plugin.PortNames[i];
            if (key == "In")
                input = i;
            else if (key == "Out")
                output = i;
            else {
                ports[key] = defaults().value(key).toInt();
                plugin.connect_port(instance, i, &ports[key]);
            }
        }
        plugin.activate(instance);
    }

    ~Microphone()
    {
        if (instance) {
            plugin.deactivate(instance);
            plugin.cleanup(instance);
        }
    }

    void run(std::span<float> source, std::span<float> destination)
    {
        plugin.connect_port(instance, input, source.data());
        plugin.connect_port(instance, output, destination.data());
        plugin.run(instance, source.size());
    }
};
}

class VoiceTest final : public QObject
{
    Q_OBJECT
public:
    QLibrary library;

private:
    const LADSPA_Descriptor *plugin = nullptr;

private slots:
    void initTestCase()
    {
        const auto descriptor = reinterpret_cast<LADSPA_Descriptor_Function>(library.resolve("ladspa_descriptor"));
        QVERIFY2(descriptor, qPrintable(library.errorString()));
        plugin = descriptor(0);
        QVERIFY(plugin && !descriptor(1));
        QCOMPARE(QString(plugin->Label), "crosspoint_voice");
        QVERIFY(!plugin->instantiate(plugin, 44100));
        auto pending = defaults();
        pending["armed"] = false;
        bool input = false, output = false;
        for (unsigned long i = 0; i < plugin->PortCount; ++i) {
            const auto key = QString(plugin->PortNames[i]);
            const auto type = plugin->PortDescriptors[i];
            const auto hint = plugin->PortRangeHints[i];
            if (key == "In") {
                QVERIFY(!input && type == (LADSPA_PORT_INPUT | LADSPA_PORT_AUDIO));
                input = true;
            } else if (key == "Out") {
                QVERIFY(!output && type == (LADSPA_PORT_OUTPUT | LADSPA_PORT_AUDIO));
                output = true;
            } else {
                QVERIFY2(pending.contains(key), qPrintable(key));
                QCOMPARE(type, LADSPA_PORT_INPUT | LADSPA_PORT_CONTROL);
                if (pending.take(key).typeId() == QMetaType::Bool) {
                    QCOMPARE(hint.HintDescriptor, LADSPA_HINT_TOGGLED | LADSPA_HINT_DEFAULT_0);
                } else {
                    QVERIFY(LADSPA_IS_HINT_INTEGER(hint.HintDescriptor));
                    QVERIFY(valid(key, hint.LowerBound) && !valid(key, hint.LowerBound - 1));
                    QVERIFY(valid(key, hint.UpperBound) && !valid(key, hint.UpperBound + 1));
                }
            }
        }
        QVERIFY(input && output && pending.isEmpty());
    }

    void liveControls()
    {
        Microphone mic(*plugin);
        QVERIFY(mic.instance);
        std::array source{.25f, -.8f, -1.5f, 1.5f, std::numeric_limits<float>::quiet_NaN(),
                          std::numeric_limits<float>::infinity()};
        auto out = source;
        mic.run(source, out);
        QCOMPARE(energy(out), 0.);
        mic.ports["armed"] = 1;
        mic.run(source, out);
        const std::array expected{.25f, -.8f, -1.f, 1.f, 0.f, 0.f};
        QVERIFY(out == expected);
        mic.ports["voiceOutput"] = 1;
        mic.ports["voiceOutputLevel"] = 50;
        mic.run(source, out);
        QVERIFY(std::abs(out.front() - .25 * .525 * .525 * .525) < 1.e-7);
        for (const float invalid : {-1.f, 50.5f, 1.e20f, std::numeric_limits<float>::quiet_NaN()}) {
            mic.ports["voiceOutputLevel"] = invalid;
            mic.run(source, out);
            QVERIFY(out == expected);
        }
        mic.ports["voiceCompressor"] = 1;
        mic.ports["voiceCompressorRatio"] = 1;
        mic.ports["voiceCompressorPost"] = 12;
        mic.run(source, source);
        QCOMPARE(source[1], -1.f);
        QVERIFY(source.front() > .99f);
    }

    void liveHistory()
    {
        Microphone mic(*plugin);
        QVERIFY(mic.instance);
        mic.ports["armed"] = 1;
        mic.ports["voiceHighPass"] = 1;
        mic.ports["voiceHighPassHz"] = 180;
        std::array impulse{.5f};
        std::array sample{0.f};
        mic.run(impulse, sample);
        mic.ports["voiceOutput"] = 1;
        mic.ports["voiceOutputLevel"] = 50;
        sample.fill(0);
        mic.run(sample, sample);
        QVERIFY(sample.front() < -.001f); // Output edits retain the high-pass tail.
        for (const float disarm : {0.f, .5f, std::numeric_limits<float>::quiet_NaN()}) {
            mic.ports["armed"] = disarm;
            mic.run(impulse, sample);
            QCOMPARE(sample.front(), 0.f);
            mic.ports["armed"] = 1;
            mic.run(sample, sample);
            QCOMPARE(sample.front(), 0.f);
            mic.run(impulse, sample);
            QVERIFY(sample.front() > 0);
        }
        plugin->deactivate(mic.instance);
        plugin->activate(mic.instance);
        sample.fill(0);
        mic.run(sample, sample);
        QCOMPARE(sample.front(), 0.f);
    }

    void audienceBoundaries()
    {
        using namespace crosspoint::audio::voicegate;
        Mapping owner;
        auto *buffer = owner.get();
        QVERIFY(buffer);
        const auto previous = qgetenv(descriptor);
        const auto restore = qScopeGuard([&] {
            if (previous.isNull())
                qunsetenv(descriptor);
            else
                qputenv(descriptor, previous);
        });
        QVERIFY(qputenv(descriptor, "0"));
        Microphone invalid(*plugin);
        QVERIFY(!invalid.instance);
        QVERIFY(qputenv(descriptor, QByteArray::number(owner.handle())));
        buffer->permit(Gate::Open);
        const auto audience = buffer->audience.load();
        {
            Microphone mic(*plugin);
            QVERIFY(mic.instance && buffer->running.load());
            QCOMPARE(buffer->audience.load(), audience);
            mic.ports["armed"] = mic.ports["voiceFxDelay"] = 1;
            mic.ports["voiceFxDelayLeft"] = mic.ports["voiceFxDelayRight"] = 10;
            mic.ports["voiceFxDelayMix"] = 100;
            std::array<float, rate / 100> block{};
            for (const auto boundary : {Gate::Open, Gate::Muted, Gate::NoListener}) {
                block.fill(0);
                block.front() = 1;
                mic.run(block, block);
                QCOMPARE(energy(block), 0.);
                buffer->permit(boundary);
                // A listener can be replaced in the same graph event.
                if (boundary == Gate::NoListener)
                    buffer->permit(Gate::Open);
                mic.run(block, block);
                if (boundary == Gate::Open)
                    QVERIFY(block.front() > .5f);
                else
                    QCOMPARE(energy(block), 0.);
                buffer->permit(Gate::Open);
                mic.ports["voiceFxDelay"] = 0;
                block.fill(0);
                mic.run(block, block);
                mic.ports["voiceFxDelay"] = 1;
            }
            mic.ports["voiceFxDelay"] = 0;
            buffer->permit(Gate::Muted);
            block.fill(.25f);
            mic.run(block, block);
            QCOMPARE(energy(block), 0.);
            buffer->permit(Gate::Open);

            // A filter can deactivate without losing any PipeWire links.
            const auto before = buffer->audience.load();
            plugin->deactivate(mic.instance);
            QVERIFY(!buffer->running.load());
            QVERIFY(buffer->audience.load() != before);
            plugin->activate(mic.instance);
            QVERIFY(buffer->running.load());
        }
        QVERIFY(!buffer->attached.load() && !buffer->running.load());
        const auto detached = buffer->audience.load();
        Microphone replacement(*plugin);
        QVERIFY(replacement.instance && buffer->running.load());
        QCOMPARE(buffer->audience.load(), detached);
        replacement.ports["armed"] = 1;
        std::array sample{.25f};
        replacement.run(sample, sample);
        QCOMPARE(sample.front(), .25f);
        // A duplicate instance cannot take over the mapping or run ungated.
        Microphone duplicate(*plugin);
        QVERIFY(!duplicate.instance);
        QVERIFY(buffer->running.load());
    }

    void liveMatchesEditor()
    {
        Microphone mic(*plugin);
        QVERIFY(mic.instance);
        mic.ports["armed"] = 1;
        auto profile = defaults();
        for (const auto &entry : stages()) {
            const auto stage = entry.toMap();
            profile[stage["key"].toString()] = true;
            for (const auto &item : stage["controls"].toList()) {
                const auto parameter = item.toMap();
                const auto key = parameter["key"].toString();
                const int step = parameter["step"].toInt();
                profile[key] = std::min(parameter["to"].toInt(), parameter["from"].toInt() + 2 * step);
                if (!valid(key, profile[key].toInt()))
                    profile[key] = parameter["to"].toInt();
            }
        }
        for (auto it = profile.cbegin(); it != profile.cend(); ++it)
            mic.ports[it.key()] = it->toInt();
        std::vector<float> signal(rate / 4);
        std::minstd_rand random(734);
        for (float &sample : signal)
            sample = std::uniform_real_distribution<float>(-.6, .6)(random);
        auto expected = signal;
        Chain editor(profile);
        editor.process(expected);
        auto remaining = std::span(signal);
        while (!remaining.empty()) {
            const auto chunk = remaining.first(std::min<size_t>(remaining.size(), 173));
            mic.run(chunk, chunk);
            remaining = remaining.subspan(chunk.size());
        }
        QVERIFY(energy(expected) > 0.);
        QVERIFY(signal == expected);
    }

    void voiceFields()
    {
        auto remaining = defaults();
        QVERIFY(remaining.contains("voiceBypass") && !remaining.take("voiceBypass").toBool());
        for (const auto &entry : stages()) {
            const auto stage = entry.toMap();
            const auto toggle = stage["key"].toString();
            QVERIFY(remaining.contains(toggle) && !remaining.take(toggle).toBool());
            QVERIFY(valid(toggle, true));
            QVERIFY(!valid(toggle, 1));
            for (const auto &item : stage["controls"].toList()) {
                const auto control = item.toMap();
                const auto key = control["key"].toString();
                QVERIFY(valid(key, QJsonValue::fromVariant(remaining.take(key))));
                const int low = control["from"].toInt(), high = control["to"].toInt();
                QVERIFY(valid(key, low) && valid(key, high));
                QVERIFY(!valid(key, low - 1) && !valid(key, high + 1));
                QVERIFY(!valid(key, low + .5));
                if (control["step"].toInt() > 1)
                    QVERIFY(!valid(key, low + 1));
            }
        }
        QVERIFY(remaining.isEmpty());
        QVERIFY(!valid("voiceUnknown", false));
    }

    void voiceBypass()
    {
        std::array samples{.5f, -.9f, 1.4f, std::numeric_limits<float>::quiet_NaN(),
                           std::numeric_limits<float>::infinity(), -1.3f, 0.f};
        const std::array clean{.5f, -.9f, 1.4f, 0.f, 0.f, -1.3f, 0.f};
        Chain raw({});
        raw.process(samples);
        QVERIFY(samples == clean);
        Chain invalid({{"voiceOutput", true}, {"voiceOutputLevel", -1},
                       {"voiceHighPass", "true"}, {"voiceHighGain", 12}});
        invalid.process(samples);
        QVERIFY(samples == clean);
        Chain bypass({{"voiceBypass", true}, {"voiceHighPass", true}, {"voiceOutput", true},
                      {"voiceOutputLevel", 20}, {"voiceFxRing", true}, {"voiceFxDelay", true}});
        bypass.process(samples);
        QVERIFY(samples == clean);
    }

    void voicePitch()
    {
        // Inspect the steady-state frequency, not just a changed waveform.
        auto measure = [](const QVariantMap &settings) {
            std::vector<float> tone(rate / 2);
            for (int i = 0; i < int(tone.size()); ++i)
                tone[i] = .25f * std::sin(2 * std::numbers::pi * 440 * i / rate);
            Chain(settings).process(tone);
            auto tail = std::span(tone).last(rate / 4);
            int crossings = 0;
            for (int i = 1; i < int(tail.size()); ++i)
                crossings += tail[i - 1] < 0 && tail[i] >= 0;
            return std::pair{crossings * 4, energy(tail)};
        };
        QVariantMap profile{{"voiceFxPrimary", true}, {"voiceFxPrimaryMode", 2}};
        for (int cents : {-1200, 0, 1200}) {
            profile["voiceFxPrimaryCents"] = cents;
            const auto [hz, power] = measure(profile);
            QVERIFY2(std::abs(hz - 440 * std::exp2(cents / 1200.)) <= 8, qPrintable(QString::number(hz)));
            // The reference 440 Hz input has energy 375 in this window.
            QVERIFY2(power > 220. && power < 510., qPrintable(QString::number(power)));
        }
        profile["voiceFxPrimaryMode"] = 3;
        const auto [hz, power] = measure(profile);
        QVERIFY(std::abs(hz - 440) <= 8 && power > 1.);
        profile["voiceFxSecondary"] = true;
        profile["voiceFxChorus"] = true;
        profile["voiceFxChorusDelay"] = 80;
        profile["voiceFxChorusCents"] = 400;
        profile["voiceFxChorusPitchRate"] = 150;
        profile["voiceFxPhaser"] = true;
        for (int mode = 1; mode <= 14; ++mode) {
            profile["voiceFxPrimaryMode"] = mode;
            profile["voiceFxPhaserMode"] = mode % 6;
            auto [frequency, result] = measure(profile);
            QVERIFY(std::isfinite(result) && result > 1.);
        }
    }

    void voiceBlocks()
    {
        auto settings = defaults();
        for (const auto &entry : stages())
            settings[entry.toMap()["key"].toString()] = true;
        settings["voiceLowHz"] = 5;
        settings["voiceLowQ"] = 100;
        settings["voiceLowGain"] = 12;
        settings["voiceMidGain"] = -8;
        settings["voiceHighGain"] = 5;
        settings["voiceLimiterBoost"] = 20;
        std::vector<float> full(rate);
        std::minstd_rand random(734);
        for (int i = 0; i < rate / 2; ++i)
            full[i] = std::uniform_real_distribution<float>(-1, 1)(random);
        full[500] = std::numeric_limits<float>::quiet_NaN();
        auto split = full;
        Chain continuous(settings), blocked(settings);
        continuous.process(full);
        auto remaining = std::span(split);
        blocked.process({});
        while (!remaining.empty()) {
            const auto size = std::min<size_t>(remaining.size(), 1 + random() % 707);
            blocked.process(remaining.first(size));
            remaining = remaining.subspan(size);
        }
        QVERIFY(energy(full) > 1);
        QVERIFY(std::ranges::all_of(full, [](float sample) { return std::abs(sample) <= 1.f; }));
        QVERIFY(full == split);
    }

    void voiceEqualization()
    {
        const QVariantMap highPass{{"voiceHighPass", true}, {"voiceHighPassHz", 200}};
        QVERIFY(responseDb(highPass, 40) < -27);
        QVERIFY(std::abs(responseDb(highPass, 2000)) < .01);
        for (const auto &band : {QString("voiceLow"), QString("voiceMid"), QString("voiceHigh")}) {
            const int hz = defaults().value(band + "Hz").toInt();
            for (const int gain : {-12, 6}) {
                const QVariantMap profile{{band, true}, {band + "Gain", gain}, {band + "Q", 20}};
                QVERIFY(std::abs(responseDb(profile, hz) - gain) < .01);
                QVERIFY(std::abs(responseDb(profile, hz * 3)) < 1);
            }
        }
    }

    void voiceNoise()
    {
        Chain processor({{"voiceNoise", true}, {"voiceNoiseFloor", -30}, {"voiceNoiseRelease", 40}});
        std::vector<float> room(rate);
        std::minstd_rand random(144);
        for (auto &sample : room)
            sample = std::uniform_real_distribution<float>(-.003f, .003f)(random);
        const auto tail = std::span(room).last(rate / 4);
        const auto before = energy(tail);
        processor.process(room);
        QVERIFY(energy(tail) < before * .1);
        // A loud new signal in the same noise must open the affected bands.
        for (int i = 0; i < rate; ++i)
            room[i] = .3 * std::sin(2 * std::numbers::pi * 750 * i / rate)
                    + std::uniform_real_distribution<float>(-.003f, .003f)(random);
        const auto voiced = energy(tail);
        processor.process(room);
        QVERIFY(energy(tail) > voiced * .7);
    }

    void voiceGate()
    {
        Chain gate({{"voiceGate", true}, {"voiceGateThreshold", -20}, {"voiceGateFloor", -40},
                    {"voiceGateAttack", 0}, {"voiceGateHold", 80}, {"voiceGateRelease", 50}});
        std::vector<float> samples(rate / 2, .01f);
        samples[1] = .5f;
        gate.process(samples);
        QVERIFY(std::abs(samples[0] - .0001f) < 1.e-7f);
        QCOMPARE(samples[1], .5f);
        QCOMPARE(samples[1 + 80 * rate / 1000], .01f);
        QVERIFY(samples[1 + 90 * rate / 1000] < .009f);
        QVERIFY(samples.back() < .00011f);
    }

    void voiceSelectiveReduction()
    {
        for (const auto &band : {QString("voiceDeEss"), QString("voiceDePop")}) {
            const int hz = defaults().value(band + "Hz").toInt();
            const QVariantMap profile{{band, true}, {band + "Threshold", -40},
                                      {band + "Floor", -12}, {band + "Q", 16}};
            QVERIFY(std::abs(responseDb(profile, hz) + 12) < .1);
            QVERIFY(std::abs(responseDb(profile, hz < 1000 ? 6000 : 120)) < .1);
        }
    }

    void voiceRing()
    {
        // One 1 kHz period, sampled at eighth turns. Distinguish the
        // triangle from the sine and verify the half-wave starts high.
        constexpr int period = rate / 1000;
        const double q = std::numbers::sqrt2 / 2.;
        const double expected[5][8] = {
            {0, q, 1, q, 0, -q, -1, -q}, {0, .5, 1, .5, 0, -.5, -1, -.5},
            {-1, -.75, -.5, -.25, 0, .25, .5, .75}, {1, 1, 1, 1, -1, -1, -1, -1},
            {1, q, 0, 0, 0, 0, 0, q}
        };
        QVariantMap profile{{"voiceFxRing", true}, {"voiceFxRingHz", 1000}, {"voiceFxRingMix", 100}};
        for (int shape = 0; shape < 5; ++shape) {
            profile["voiceFxRingMode"] = shape;
            Chain ring(profile);
            std::array<float, period * 2> signal;
            signal.fill(1);
            ring.process(signal);
            for (int i = 0; i < 16; ++i)
                QVERIFY(std::abs(signal[i * period / 8] - expected[shape][i % 8]) < 1.e-6);
        }
        profile["voiceFxRingMode"] = 0;
        profile["voiceFxRingMix"] = 70;
        std::array sample{1.f};
        Chain(profile).process(sample);
        QVERIFY(std::abs(sample[0] - 1. / 11.) < 1.e-6);
    }

    void voiceDelay()
    {
        constexpr int ms = rate / 1000;
        QVariantMap profile{{"voiceFxDelay", true}, {"voiceFxDelayLeft", 10}, {"voiceFxDelayRight", 20},
                            {"voiceFxDelayFeedback", 0}, {"voiceFxDelayMix", 100}};
        const auto impulse = [&](int length) {
            std::vector<float> signal(length);
            signal.front() = 1.f;
            Chain(profile).process(signal);
            return signal;
        };
        const auto normal = impulse(40 * ms);
        QCOMPARE(energy(std::span(normal).first(10 * ms)), 0.);
        QVERIFY(normal[10 * ms] > .25f && normal[20 * ms] > .25f);
        // A preview gain change must reach a pending echo on each side.
        // Replacing the processor would drop both echoes.
        Chain preview(profile);
        std::vector<float> edited(normal.size());
        edited.front() = 1;
        preview.process(std::span(edited).first(5 * ms));
        auto quieter = profile;
        quieter["voiceOutput"] = true;
        quieter["voiceOutputLevel"] = 50;
        preview.edit(quieter);
        preview.process(std::span(edited).subspan(5 * ms));
        for (int offset : {10 * ms, 20 * ms})
            QVERIFY(std::abs(edited[offset] / normal[offset] - std::pow(.525, 3)) < .00001);
        preview.reset();
        preview.edit(profile);
        std::ranges::fill(edited, 0.f);
        preview.process(edited);
        QCOMPARE(energy(edited), 0.);
        profile["voiceFxDelayMode"] = 1;
        QVERIFY(impulse(40 * ms) == normal); // Crossed input on a mono source.
        profile["voiceFxDelayMode"] = 2;
        profile["voiceFxDelayFeedback"] = 50;
        profile["voiceFxDelayCross"] = 1;
        const auto crossed = impulse(45 * ms);
        QVERIFY(crossed[10 * ms] > .5f);
        QVERIFY(std::abs(crossed[20 * ms]) < .001f);
        QVERIFY(crossed[30 * ms] > .15f && crossed[40 * ms] > .05f);
        profile["voiceFxDelayMode"] = 3;
        profile["voiceFxDelayRight"] = 2000;
        const auto longest = impulse(2 * rate + 1);
        QCOMPARE(energy(std::span(longest).first(2 * rate)), 0.);
        QVERIFY(longest.back() > .5f);

        profile["voiceFxDelayRight"] = 10;
        profile["voiceFxDelayFeedback"] = 0;
        profile["voiceFxDelayTone"] = 1;
        QVERIFY(responseDb(profile, 4000) < -10);
        QVERIFY(responseDb(profile, 250) > -2);
        profile["voiceFxDelayTone"] = 2;
        QVERIFY(responseDb(profile, 250) < -10);
        QVERIFY(responseDb(profile, 4000) > -2);

        // Keep pending echoes through a live edit. Disarming the mic must
        // invalidate both delay lines before a new consumer can listen.
        Microphone mic(*plugin);
        QVERIFY(mic.instance);
        mic.ports["armed"] = mic.ports["voiceFxDelay"] = 1;
        mic.ports["voiceFxDelayLeft"] = mic.ports["voiceFxDelayRight"] = 10;
        mic.ports["voiceFxDelayMix"] = 100;
        std::array<float, 10 * ms> block{};
        block.front() = 1;
        mic.run(block, block);
        QCOMPARE(energy(block), 0.);
        mic.ports["voiceFxDelayFeedback"] = 55;
        mic.run(block, block);
        QVERIFY(block.front() > .5f);
        mic.ports["armed"] = 0;
        mic.run(block, block);
        mic.ports["armed"] = 1;
        mic.run(block, block);
        QCOMPARE(energy(block), 0.);
    }

    void voiceReverb()
    {
        constexpr int ms = rate / 1000;
        QVariantMap profile{{"voiceFxReverb", true}, {"voiceFxReverbMix", 100},
                            {"voiceFxReverbLate", 0}, {"voiceFxReverbHz", 10000}, {"voiceFxReverbSize", 10}};
        const auto impulse = [&](int length) {
            std::vector<float> signal(length);
            signal.front() = 1.f;
            Chain(profile).process(signal);
            return signal;
        };
        constexpr std::array expected{0, 3, 4, 8, 1, 2, 3, 7, 7, 7};
        for (int mode = 0; mode < int(expected.size()); ++mode) {
            profile["voiceFxReverbMode"] = mode;
            const auto reflections = impulse(rate / 2);
            int peaks = 0;
            for (size_t i = 1; i + 1 < reflections.size(); ++i)
                if (reflections[i] > .01f && reflections[i] > reflections[i - 1] && reflections[i] > reflections[i + 1])
                    ++peaks;
            QCOMPARE(peaks, expected[mode]);
        }
        // At maximum size, all three echoes must fit before the history wraps.
        profile["voiceFxReverbSize"] = 100;
        profile["voiceFxReverbMode"] = 6;
        const auto echoes = impulse(4500 * ms + 1);
        QCOMPARE(energy(std::span(echoes).first(1500 * ms)), 0.);
        QVERIFY(echoes[1500 * ms] > .15f && echoes[3000 * ms] > .08f && echoes.back() > .04f);
        profile["voiceFxReverbHz"] = 10;
        QVERIFY(impulse(1500 * ms + 1).back() < .001f);

        profile["voiceFxReverbMode"] = 0;
        profile["voiceFxReverbLate"] = 100;
        const auto tail = impulse(4 * rate);
        const double initial = energy(std::span(tail).first(rate / 4));
        QVERIFY(initial > .05);
        QVERIFY(energy(std::span(tail).last(rate)) < initial * 1.e-5);

        Microphone mic(*plugin);
        QVERIFY(mic.instance);
        mic.ports["armed"] = mic.ports["voiceFxReverb"] = 1;
        mic.ports["voiceFxReverbMode"] = 6;
        mic.ports["voiceFxReverbSize"] = 10;
        std::vector<float> block(rate / 2);
        block.front() = 1;
        mic.run(block, block);
        QVERIFY(energy(block) > 0.);
        mic.ports["voiceBypass"] = 1;
        std::ranges::fill(block, 0.f);
        mic.run(block, block);
        mic.ports["voiceBypass"] = 0;
        mic.run(block, block);
        QCOMPARE(energy(block), 0.);
    }

    void voiceDynamics()
    {
        // 0 dB input, -20 dB threshold and 4:1 ratio should land at -15 dB.
        std::vector<float> signal(rate / 2, 1.f);
        Chain compressor({{"voiceCompressor", true}, {"voiceCompressorThreshold", -20},
                          {"voiceCompressorRatio", 4}, {"voiceCompressorAttack", 10}});
        compressor.process(signal);
        QVERIFY(signal.front() > .99f);
        QVERIFY(std::abs(20 * std::log10(signal.back()) + 15) < .01);
        Chain makeup({{"voiceCompressor", true}, {"voiceCompressorRatio", 1},
                      {"voiceCompressorPre", 6}, {"voiceCompressorPost", 6}});
        std::array peak{.5f, -.5f, .5f};
        makeup.process(peak);
        QVERIFY(peak[0] > 1.98f && peak[1] < -1.98f);
        Chain limiter({{"voiceLimiter", true}, {"voiceLimiterBoost", 6}, {"voiceLimiterAttack", 5}});
        limiter.process(peak);
        QCOMPARE(peak[0], 1.f);
        QCOMPARE(peak[1], -1.f);
        Chain output({{"voiceOutput", true}, {"voiceOutputLevel", 50}});
        output.process(peak);
        QVERIFY(std::abs(peak[0] - .525 * .525 * .525) < 1.e-6);
    }
};

int main(int argc, char **argv)
{
    if (argc < 2)
        return 1;
    VoiceTest test;
    test.library.setFileName(QString::fromLocal8Bit(argv[1]));
    return QTest::qExec(&test, argc - 1, argv + 1);
}
#include "voice.moc"
