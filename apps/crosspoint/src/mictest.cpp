#include "mictest.h"
#include "desk.h"
#include <QGuiApplication>
#include <QTimer>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <numbers>
#include <span>
#include <utility>
#include <vector>
import crosspoint.devices;
import crosspoint.acoustics;
import crosspoint.micstream;
import crosspoint.voice;

namespace
{
using crosspoint::audio::rate;
constexpr int seconds = 30;
constexpr int limit = seconds * rate;
constexpr int block = rate / 20;
constexpr int bins = 120;
constexpr int interval = rate / 200;

int decibels(float amplitude)
{
    return qRound(20 * std::log10(std::max(.0001f, amplitude)));
}

QByteArray demoSignal(int offset)
{
    // Same transport clock, no physical input or output in the demo.
    std::array<float, block> samples;
    for (auto &sample : samples) {
        const double t = double(offset++) / rate;
        const double phase = 2 * std::numbers::pi * (170 * t + 3 * std::sin(t * 6));
        sample = .32 * std::max(0., std::sin(t * 14)) * (std::sin(phase) + .45 * std::sin(3 * phase));
    }
    return {reinterpret_cast<const char *>(samples.data()), sizeof(samples)};
}
}

struct MicTest::Take {
    QString unit, usb;
    std::vector<float> samples;
    std::vector<float> envelope;
    crosspoint::audio::MicStream stream;
    QTimer demo, deadline, refresh;
    int offset = 0;
    bool recording = true, playing = false;
    float in = 0, out = 0, peak = 0;
    int input = -80, output = -80;
    bool clipping = false, inputClipped = false;
    std::unique_ptr<crosspoint::voice::Chain> chain;
    bool update = true;
    QVariantMap settings;
    int volume = 36;
    bool original = false, lastOriginal = false;
    float lastWet = 0;

    explicit Take(MicTest &test)
        : envelope(limit / interval),
          stream([&test](const auto &bytes) { test.receive(bytes); }, [&test](const auto &message) {
              test.failure = message;
              test.stop();
          })
    {
        samples.reserve(limit);
        deadline.setSingleShot(true);
        deadline.setTimerType(Qt::PreciseTimer);
        demo.setTimerType(Qt::PreciseTimer);
        connect(&deadline, &QTimer::timeout, &test, &MicTest::stop);
        connect(&demo, &QTimer::timeout, &test, [this, &test] {
            if (recording)
                test.receive(demoSignal(samples.size()));
            else
                test.next();
        });
        connect(&refresh, &QTimer::timeout, &test, [this, &test] {
            input = decibels(std::exchange(in, 0));
            output = decibels(std::exchange(out, 0));
            if (recording)
                emit test.waveformChanged();
            emit test.changed();
        });
    }
};

MicTest::MicTest(Desk &host, QObject *parent) : QObject(parent), desk(host)
{
    // Both endpoints and the USB path can survive a complete radio outage.
    // A take belongs to the connection on which recording was requested.
    connect(&desk, &Desk::headsetConnectionChanged, this, [this](const QString &unit) {
        if (take && take->unit == unit)
            clear();
    });
    const auto ensureTarget = [this] {
        if (take && path(take->unit) != take->usb)
            clear();
    };
    connect(&desk, &Desk::devicesChanged, this, ensureTarget);
    connect(&desk, &Desk::outputChanged, this, ensureTarget);
    connect(qGuiApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState state) {
        if (state != Qt::ApplicationActive && (recording() || playing()))
            stop();
    });
}
MicTest::~MicTest() = default;
bool MicTest::recording() const { return take && take->recording; }
bool MicTest::playing() const { return take && take->playing; }
double MicTest::duration() const { return take ? double(take->samples.size()) / rate : 0; }
double MicTest::position() const { return playing() ? double(take->offset) / rate : 0; }
int MicTest::input() const { return take ? take->input : -80; }
int MicTest::output() const { return take ? take->output : -80; }
bool MicTest::clipped() const { return take && take->clipping; }
bool MicTest::inputClipped() const { return take && take->inputClipped; }
bool MicTest::silent() const { return take && take->peak < .0001f && duration() >= 5; }
QString MicTest::error() const { return failure; }

QString MicTest::path(const QString &unit) const
{
    if (!desk.demo() && (!desk.connected || !desk.output.value("unlocked").toBool()))
        return {};
    for (const auto &entry : desk.devices()) {
        const auto device = entry.toMap();
        if (device.value("uid") == unit && device.value("online").toBool() &&
            device.value("presence") != "receiverOnly" && crosspoint::headsetAudio(crosspoint::hardware::traits(device)))
            return desk.demo() ? QStringLiteral("demo") : device.value("usbPath").toString();
    }
    return {};
}

void MicTest::record(const QString &unit)
{
    const auto receiver = path(unit);
    if (recording() || playing())
        return;
    if (receiver.isEmpty()) {
        failure = "Check the receiver and unlock Plasma before recording.";
        emit changed();
        return;
    }
    failure.clear();
    take = std::make_unique<Take>(*this);
    take->usb = receiver;
    take->unit = unit;
    if (desk.demo())
        take->demo.start(50);
    else
        take->stream.record(receiver);
    take->deadline.start(seconds * 1000);
    take->refresh.start(100);
    emit waveformChanged();
    emit changed();
}

void MicTest::receive(const QByteArray &bytes)
{
    if (!recording())
        return;
    auto &t = *take;
    const int start = t.samples.size();
    const int count = std::min<int>(bytes.size() / sizeof(float), limit - start);
    t.samples.resize(start + count);
    std::memcpy(t.samples.data() + start, bytes.constData(), count * sizeof(float));
    for (int i = start; i < start + count; ++i) {
        auto &sample = t.samples[i];
        if (!std::isfinite(sample))
            sample = 0;
        t.inputClipped |= std::abs(sample) >= 1;
        sample = std::clamp(sample, -1.f, 1.f);
        auto &bar = t.envelope[i / interval];
        bar = std::max(bar, std::abs(sample));
        t.in = std::max(t.in, bar);
    }
    t.clipping = t.inputClipped;
    t.peak = std::max(t.peak, t.in);
    if (t.samples.size() == limit)
        stop();
}

QVariantList MicTest::peaks() const
{
    QVariantList bars;
    if (!take || take->samples.empty())
        return bars;
    const int count = (take->samples.size() + interval - 1) / interval;
    const auto first = take->envelope.begin();
    bars.reserve(bins);
    for (int i = 0; i < bins; ++i) {
        const auto a = first + i * count / bins;
        const auto b = first + ((i + 1) * count + bins - 1) / bins;
        bars.append(*std::max_element(a, b));
    }
    return bars;
}

void MicTest::configure(const QVariantMap &fields, bool original, int volume)
{
    if (!take)
        return;
    auto &t = *take;
    t.volume = std::clamp(volume, 0, 100);
    t.original = original;
    if (t.settings != fields) {
        t.settings = fields;
        t.update = true;
    }
}

void MicTest::play()
{
    if (!take || recording() || playing() || take->samples.empty())
        return;
    if (path(take->unit) != take->usb)
        return clear();
    failure.clear();
    take->playing = true;
    take->clipping = false;
    take->chain = std::make_unique<crosspoint::voice::Chain>(take->settings);
    take->lastOriginal = take->original;
    take->lastWet = 0;
    take->update = false;
    take->offset = 0;
    if (desk.demo())
        take->demo.start(50);
    else
        take->stream.play(take->usb, [this] { return next(); });
    take->refresh.start(100);
    emit changed();
}

QByteArray MicTest::next()
{
    if (!playing())
        return {};
    auto &t = *take;
    std::array<float, block> data;
    const int n = t.samples.size();
    for (auto &v : data) {
        // Taper the splice at the end of each repeat, including very short takes.
        const int end = std::min(t.offset, n - t.offset - 1);
        v = t.samples[t.offset] * std::min(1.f, float(end) / (rate / 500));
        t.in = std::max(t.in, std::abs(v));
        if (++t.offset == n)
            t.offset = 0;
    }
    // Keep the comparison at the same point in the same take, including
    // echoes and the noise estimate while listening to the original.
    const auto dry = data;
    if (t.update)
        t.chain->edit(t.settings);
    t.chain->process(data);
    if (t.update) {
        // Ease the boundary of a parameter change over two milliseconds.
        constexpr int ramp = rate / 500;
        for (int i = 0; i < ramp; ++i)
            data[i] = std::lerp(t.lastWet, data[i], float(i + 1) / ramp);
        t.update = false;
        t.clipping = false;
    }
    t.lastWet = data.back();
    if (t.original != t.lastOriginal) {
        for (int i = 0; i < block; ++i) {
            const float mix = float(i + 1) / block;
            data[i] = std::lerp(dry[i], data[i], t.original ? 1.f - mix : mix);
        }
        t.lastOriginal = t.original;
        t.clipping = false;
    } else if (t.original) {
        data = dry;
    }
    for (auto &v : data) {
        t.clipping |= std::abs(v) >= 1;
        t.out = std::max(t.out, std::abs(v));
        v = std::clamp(v, -1.f, 1.f) * (t.volume / 100.f);
    }
    return {reinterpret_cast<const char *>(data.data()), sizeof(data)};
}

void MicTest::stop()
{
    if (!take)
        return;
    auto &t = *take;
    t.stream.stop();
    t.demo.stop();
    t.deadline.stop();
    t.refresh.stop();
    t.chain.reset();
    t.in = t.out = 0;
    t.input = t.output = -80;
    t.clipping = t.inputClipped;
    t.playing = t.recording = false;
    if (t.samples.empty())
        take.reset();
    emit waveformChanged();
    emit changed();
}

void MicTest::clear()
{
    take.reset();
    failure.clear();
    emit waveformChanged();
    emit changed();
}
