module;
#include <QJsonValue>
#include <QVariantMap>
#include <QStringList>
#include <initializer_list>
#include <span>
#include <string>
#include <vector>

module crosspoint.voice;

namespace crosspoint::voice
{
namespace
{
struct Parameter {
    int Stage::*parameter;
    QString key, label, unit;
    int initial, low, high, divisor = 1, step = 1;
    QStringList choices{};
};

// Parameter limits follow the headset controls. The starting values are
// Crosspoint's. Start flat and bypass each stage until explicitly selected.
struct Settings {
    QVariantList stages;
    QVariantMap initial;
    std::vector<Control> fields;
    QMap<QString, size_t> index;

    void add(Stage Setup::*stage, QString key, QString name, QString help,
             std::initializer_list<Parameter> params)
    {
        QVariantList controls;
        initial.insert(key, false);
        index.insert(key, fields.size());
        fields.push_back({key.toStdString(), 0, 0, 1, 1, stage, &Stage::enabled});
        for (const auto &p : params) {
            const auto field = key + p.key;
            initial.insert(field, p.initial);
            index.insert(field, fields.size());
            fields.push_back({field.toStdString(), p.initial, p.low, p.high, p.step, stage, p.parameter});
            controls.append(QVariantMap{{"key", field}, {"label", p.label}, {"unit", p.unit},
                {"from", p.low}, {"to", p.high}, {"divisor", p.divisor}, {"step", p.step}, {"choices", p.choices}});
        }
        stages.append(QVariantMap{{"key", key}, {"name", name}, {"help", help}, {"controls", controls}});
    }

    Settings()
    {
        initial.insert("voiceBypass", false);
        index.insert("voiceBypass", fields.size());
        fields.push_back({"voiceBypass", 0, 0, 1, 1, &Setup::bypass, &Stage::enabled});
        add(&Setup::highPass, "voiceHighPass", "High-pass", "Roll off desk vibration and low rumble below the cutoff.", {
            {&Stage::hz, "Hz", "Cutoff", " Hz", 80, 20, 400}});
        const auto band = [&](Stage Setup::*stage, QString key, QString name, int hz, int low, int high, QString help) {
            add(stage, key, name, help, {{&Stage::gain, "Gain", "Gain", " dB", 0, -12, 12},
                {&Stage::hz, "Hz", "Center", " Hz", hz, low, high}, {&Stage::q, "Q", "Width (Q)", "", 10, 5, 100, 10}});
        };
        band(&Setup::low, "voiceLow", "Low EQ", 100, 5, 500, "Shape the weight of your voice. Higher Q narrows the band.");
        band(&Setup::mid, "voiceMid", "Mid EQ", 400, 400, 5000, "Shape the body of your voice. Higher Q narrows the band.");
        band(&Setup::high, "voiceHigh", "High EQ", 3000, 1000, 12000, "Shape consonants and clarity. Higher Q narrows the band.");
        const Parameter attack{&Stage::attack, "Attack", "Attack", " ms", 5, 0, 200};
        const Parameter release{&Stage::release, "Release", "Release", " ms", 150, 50, 1000};
        const Parameter floor{&Stage::floor, "Floor", "Max cut", " dB", -24, -60, 0};
        add(&Setup::noise, "voiceNoise", "Noise reduction", "Reduce steady background noise. Check quiet syllables as you increase sensitivity.", {
            {&Stage::sensitivity, "Sensitivity", "Sensitivity", " dB", 8, 0, 40}, {&Stage::bias, "Bias", "Bias", " dB", 4, 0, 20, 4},
            {&Stage::release, "Release", "Release", " ms", 150, 0, 1000}, floor});
        add(&Setup::gate, "voiceGate", "Noise gate", "Turn down quiet gaps. Hold keeps the gate open through short pauses.", {
            {&Stage::threshold, "Threshold", "Threshold", " dB", -45, -80, -6}, attack, {&Stage::hold, "Hold", "Hold", " ms", 60, 0, 200}, release, floor});
        const auto dynamic = [&](Stage Setup::*stage, QString key, QString name, Parameter hz, QString help) {
            add(stage, key, name, help, {{&Stage::threshold, "Threshold", "Threshold", " dB", -24, -50, 0}, hz,
                {&Stage::q, "Q", "Width (Q)", "", 4, 1, 80, 4}, attack,
                {&Stage::release, "Release", "Release", " ms", 100, 20, 1000}, floor});
        };
        dynamic(&Setup::deEss, "voiceDeEss", "De-esser", {&Stage::hz, "Hz", "Center", " Hz", 6000, 1000, 10000, 1, 50},
                "Tame sharp S sounds above the threshold in this band.");
        dynamic(&Setup::dePop, "voiceDePop", "De-popper", {&Stage::hz, "Hz", "Center", " Hz", 120, 60, 1000, 1, 10},
                "Reduce bursts of air on P and B sounds in this band.");
        add(&Setup::compressor, "voiceCompressor", "Compressor", "Reduce loud peaks above the threshold. Add output gain to compensate.", {
            {&Stage::threshold, "Threshold", "Threshold", " dB", -18, -40, 0}, {&Stage::ratio, "Ratio", "Ratio", ":1", 3, 1, 20},
            {&Stage::pre, "Pre", "Input gain", " dB", 0, -12, 12}, {&Stage::post, "Post", "Output gain", " dB", 0, -12, 12}, attack, release});
        add(&Setup::limiter, "voiceLimiter", "Limiter", "Control peaks after boosting the processed signal.", {
            {&Stage::boost, "Boost", "Boost", " dB", 0, -20, 20}, {&Stage::attack, "Attack", "Attack", " ms", 0, 0, 10},
            {&Stage::release, "Release", "Release", " ms", 80, 10, 500}});
        add(&Setup::output, "voiceOutput", "Voice output", "Adjust the final processed voice. Headphone volume is independent.", {
            {&Stage::level, "Level", "Level", "%", 100, 0, 100}});
        // Off is the stage switch. Keep the most recent style and factor
        // when the user drops a voice out of the mix.
        const auto vocal = [&](Stage Setup::*member, QString key, QString name, int gain, QString help) {
            add(member, key, name, help, {
                {&Stage::mode, "Mode", "Style", "", 2, 1, 14, 1, 1,
                    {"Warp", "Pitch shift", "Formant shift", "Robot", "Whisper", "Notice", "Growl",
                     "Air", "Ether", "Housetron", "Funkbot", "Talkbox", "Subby", "No treble"}},
                {&Stage::cents, "Cents", "Shift", " ct", 0, -2400, 2400, 1, 50},
                {&Stage::gain, "Gain", "Gain", " dB", gain, -60, 0}});
        };
        vocal(&Setup::primary, "voiceFxPrimary", "Primary voice", 0,
              "Shift pitch or reshape the voice. Gain balances the two voices when both are on.");
        vocal(&Setup::secondary, "voiceFxSecondary", "Second voice", -3,
              "Add a second voice. Tune it in cents. One octave is 1200 cents.");
        add(&Setup::chorus, "voiceFxChorus", "Chorus", "Vary the timing and pitch of the second voice. Enable the second voice to hear it.", {
            {&Stage::delay, "Delay", "Delay", " ms", 0, 0, 100},
            {&Stage::depth, "Depth", "Delay mod", "%", 0, 0, 100},
            {&Stage::rate, "Rate", "Delay rate", " Hz", 0, 0, 200, 100, 5},
            {&Stage::cents, "Cents", "Pitch mod", " ct", 0, -600, 600, 1, 10},
            {&Stage::pitchRate, "PitchRate", "Pitch rate", " Hz", 0, 0, 200, 100, 5}});
        add(&Setup::phaser, "voiceFxPhaser", "Flanger / phaser", "Sweep a short delay or a cascade of phase filters through both voices.", {
            {&Stage::mode, "Mode", "Sweep", "", 0, 0, 5, 1, 1, {"Up", "Down", "Oscillate", "Stun", "Heavy", "Kill"}},
            {&Stage::depth, "Depth", "Depth", "%", 100, 0, 100, 1, 5},
            {&Stage::rate, "Rate", "Rate", " Hz", 10, 0, 50, 10}});
        const Parameter mix{&Stage::mix, "Mix", "Mix", "%", 50, 0, 100, 1, 5};
        add(&Setup::ring, "voiceFxRing", "Ring mod", "Multiply the voice by a carrier wave. Choose its shape and frequency.", {
            {&Stage::mode, "Mode", "Shape", "", 0, 0, 4, 1, 1, {"Sine", "Triangle", "Sawtooth", "Square", "Half wave"}},
            {&Stage::hz, "Hz", "Carrier", " Hz", 400, 1, 2000, 1, 10},
            {&Stage::mix, "Mix", "Mix", "%", 70, 0, 100, 1, 5}});
        add(&Setup::delay, "voiceFxDelay", "Delay", "Feed two echo paths and mix them back to mono. Cross feedback to alternate the delays.", {
            {&Stage::mode, "Mode", "Input", "", 0, 0, 3, 1, 1, {"Normal", "Crossed", "Left", "Right"}},
            {&Stage::left, "Left", "Left", " ms", 400, 10, 2000, 1, 10},
            {&Stage::right, "Right", "Right", " ms", 400, 10, 2000, 1, 10},
            {&Stage::feedback, "Feedback", "Feedback", "%", 20, 0, 60, 1, 5},
            {&Stage::cross, "Cross", "Return", "", 0, 0, 1, 1, 1, {"Normal", "Crossed"}},
            {&Stage::tone, "Tone", "Tone", "", 0, 0, 2, 1, 1, {"Full", "Dark", "Bright"}}, mix});
        add(&Setup::reverb, "voiceFxReverb", "Reverb", "Balance early reflections against the fading tail. Size changes the room.", {
            {&Stage::mode, "Mode", "Reflections", "", 1, 0, 9, 1, 1,
                {"None", "Tight", "Midmix", "Large diffuse", "Single echo", "Two echoes", "Three echoes", "Flutter", "Stereo flutter", "Echo flutter"}},
            {&Stage::hz, "Hz", "Low-pass", " Hz", 450, 10, 10000, 1, 20},
            {&Stage::late, "Late", "Early / late", "%", 50, 0, 100, 1, 5},
            {&Stage::size, "Size", "Room size", "%", 45, 1, 100, 1, 5}, mix});
    }
};

const Settings &settings()
{
    static const Settings controls;
    return controls;
}
}

const QVariantMap &defaults() { return settings().initial; }
const QVariantList &stages() { return settings().stages; }
std::span<const Control> controls() { return settings().fields; }

bool valid(const QString &field, const QJsonValue &value)
{
    const auto &data = settings();
    const auto found = data.index.constFind(field);
    if (found == data.index.cend())
        return false;
    const auto &control = data.fields[*found];
    if (control.toggle())
        return value.isBool();
    const int n = value.toInt(control.low - 1);
    return control.accepts(n);
}
}
