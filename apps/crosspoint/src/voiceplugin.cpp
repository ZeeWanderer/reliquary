#include <QVariantMap>
#include <ladspa.h>
#include <algorithm>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>
import crosspoint.acoustics;
import crosspoint.voice;
import crosspoint.voicegate;

namespace
{
using namespace crosspoint::voice;
enum Port : unsigned long { Input, Output, Armed, FirstSetting };

struct Instance {
    explicit Instance(unsigned long count) : ports(count) {}

    std::vector<float *> ports;
    crosspoint::audio::voicegate::Mapping gate{
        qEnvironmentVariableIntValue(crosspoint::audio::voicegate::descriptor)};
    Chain chain{{}};
    bool active = false;
    uint64_t audience = 0;

    void mute() noexcept
    {
        if (active)
            chain.reset();
        active = false;
    }

    void run(unsigned long count) noexcept
    {
        auto *out = ports[Output];
        const auto *in = ports[Input];
        auto *buffer = gate.get();
        const auto generation = buffer ? buffer->audience.load() : 0;
        const auto permitted = [&] {
            return !buffer || (buffer->running.load() &&
                buffer->gate.load() == crosspoint::audio::voicegate::Gate::Open &&
                buffer->audience.load() == generation);
        };
        // The route owns this switch. Missing, stale or invalid data must
        // never start processing or pass through a previous user's audio.
        if (!out || !in || !ports[Armed] || *ports[Armed] != 1.f || !permitted()) {
            mute();
            if (out)
                std::fill_n(out, count, 0.f);
            return;
        }
        // A change of listeners or a mute/unmute can fall entirely between
        // two render blocks. Discard delayed speech even if still armed.
        if (generation != audience) {
            mute();
            audience = generation;
        }
        chain.configure({ports.data() + FirstSetting, ports.size() - FirstSetting});
        active = true;
        if (out != in)
            std::copy_n(in, count, out);
        std::span<float> samples(out, count);
        chain.process(samples);
        // The editor meters over-range peaks. A microphone must clip them.
        for (auto &sample : samples)
            sample = std::clamp(sample, -1.f, 1.f);
        if (!permitted()) {
            mute();
            std::fill_n(out, count, 0.f);
        }
    }
};

LADSPA_PortRangeHint hint(const Control &field)
{
    if (field.toggle())
        return {LADSPA_HINT_TOGGLED | LADSPA_HINT_DEFAULT_0, 0.f, 1.f};
    int flags = LADSPA_HINT_INTEGER | LADSPA_HINT_BOUNDED_BELOW | LADSPA_HINT_BOUNDED_ABOVE;
    // The route supplies every control. Advertise defaults only where the
    // fixed set of LADSPA hints can represent the exact initial value.
    if (field.initial == 0) flags |= LADSPA_HINT_DEFAULT_0;
    else if (field.initial == 1) flags |= LADSPA_HINT_DEFAULT_1;
    else if (field.initial == 100) flags |= LADSPA_HINT_DEFAULT_100;
    else if (field.initial == field.low) flags |= LADSPA_HINT_DEFAULT_MINIMUM;
    else if (field.initial == field.high) flags |= LADSPA_HINT_DEFAULT_MAXIMUM;
    return {flags, float(field.low), float(field.high)};
}

struct Plugin {
    LADSPA_Descriptor descriptor{};
    std::vector<LADSPA_PortDescriptor> types;
    std::vector<const char *> names;
    std::vector<LADSPA_PortRangeHint> hints;

    Plugin()
    {
        const auto fields = controls();
        const auto count = FirstSetting + fields.size();
        types.assign(count, LADSPA_PORT_INPUT | LADSPA_PORT_CONTROL);
        types[Input] = LADSPA_PORT_INPUT | LADSPA_PORT_AUDIO;
        types[Output] = LADSPA_PORT_OUTPUT | LADSPA_PORT_AUDIO;
        names = {"In", "Out", "armed"};
        hints.resize(FirstSetting);
        hints[Armed] = {LADSPA_HINT_TOGGLED | LADSPA_HINT_DEFAULT_0, 0.f, 1.f};
        for (const auto &field : fields) {
            names.push_back(field.name.c_str());
            hints.push_back(hint(field));
        }
        descriptor.UniqueID = 0x435056; // CPV, private to the bundled route
        descriptor.Label = "crosspoint_voice";
        descriptor.Name = "Crosspoint Voice";
        descriptor.Maker = "Reliquary";
        descriptor.Copyright = "Reliquary contributors";
        descriptor.PortCount = count;
        descriptor.PortDescriptors = types.data();
        descriptor.PortNames = names.data();
        descriptor.PortRangeHints = hints.data();
        descriptor.instantiate = [](const LADSPA_Descriptor *plugin, unsigned long rate) -> LADSPA_Handle {
            if (rate != crosspoint::audio::rate)
                return nullptr;
            try {
                auto instance = std::make_unique<Instance>(plugin->PortCount);
                // Standalone LADSPA hosts need no route. A live Crosspoint
                // graph must have its gate before it can process any audio.
                if (qEnvironmentVariableIsSet(crosspoint::audio::voicegate::descriptor) && !instance->gate.get())
                    return nullptr;
                return instance.release();
            } catch (...) {
                return nullptr;
            }
        };
        descriptor.connect_port = [](LADSPA_Handle handle, unsigned long index, float *data) {
            auto &ports = static_cast<Instance *>(handle)->ports;
            if (index < ports.size())
                ports[index] = data;
        };
        descriptor.activate = [](LADSPA_Handle handle) {
            auto &instance = *static_cast<Instance *>(handle);
            instance.mute();
            if (auto *buffer = instance.gate.get())
                buffer->running.store(true);
        };
        descriptor.deactivate = [](LADSPA_Handle handle) {
            auto &instance = *static_cast<Instance *>(handle);
            if (auto *buffer = instance.gate.get())
                buffer->deactivate();
            instance.mute();
        };
        descriptor.run = [](LADSPA_Handle handle, unsigned long count) {
            static_cast<Instance *>(handle)->run(count);
        };
        descriptor.cleanup = [](LADSPA_Handle handle) { delete static_cast<Instance *>(handle); };
    }
};
}

extern "C" Q_DECL_EXPORT const LADSPA_Descriptor *ladspa_descriptor(unsigned long index)
{
    if (index != 0)
        return nullptr;
    try {
        static const Plugin plugin;
        return &plugin.descriptor;
    } catch (...) {
        return nullptr;
    }
}
