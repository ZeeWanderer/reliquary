module;
#include <QByteArray>
#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QString>
#include <QSet>
#include <QVariantMap>
#include <QStringList>
#include <numbers>
#include <variant>
#include <algorithm>
#include <cmath>
#include <linux/input-event-codes.h>

module crosspoint.effects;
import crosspoint.typing;

namespace crosspoint
{
std::optional<LightingTime> lightingTime(const QString &field)
{
    if (field == "period") return cyclePeriod;
    if (field == "starPeriod") return starFade;
    if (field == "ripplePeriod") return rippleStep;
    if (typing::fade(field)) return typingDuration;
    return std::nullopt;
}

// After physical geometry come the spectrum band, gradient column and
// height slot / count, then the control ID (independent of LED zone).
// The preview and the headless writer must agree even on staggered rows.
const QList<Key> &keyboard(KeyLayout layout)
{
    static const QList<Key> keys{
        {"ESCAPE", 38, KEY_ESC, 0, 0, 1, 0, 1, 15, 19, 332},
        {"F1", 55, KEY_F1, 2, 0, 1, 1, 2, 7, 9, 246},
        {"F2", 56, KEY_F2, 3, 0, 1, 1, 3, 7, 9, 239},
        {"F3", 57, KEY_F3, 4, 0, 1, 2, 6, 7, 9, 240},
        {"F4", 58, KEY_F4, 5, 0, 1, 2, 7, 7, 9, 241},
        {"F5", 59, KEY_F5, 6.5, 0, 1, 3, 9, 7, 9, 242},
        {"F6", 60, KEY_F6, 7.5, 0, 1, 4, 10, 7, 9, 243},
        {"F7", 61, KEY_F7, 8.5, 0, 1, 4, 11, 7, 9, 244},
        {"F8", 62, KEY_F8, 9.5, 0, 1, 5, 12, 7, 9, 245},
        {"F9", 63, KEY_F9, 11, 0, 1, 6, 16, 7, 9, 333},
        {"F10", 64, KEY_F10, 12, 0, 1, 6, 17, 7, 9, 334},
        {"F11", 65, KEY_F11, 13, 0, 1, 7, 18, 7, 9, 335},
        {"F12", 66, KEY_F12, 14, 0, 1, 7, 19, 6, 8, 336},
        {"TILDE", 50, KEY_GRAVE, 0, 1.35, 1, 0, 1, 12, 19, 267},
        {"1", 27, KEY_1, 1, 1.35, 1, 1, 2, 6, 9, 323},
        {"2", 28, KEY_2, 2, 1.35, 1, 1, 3, 6, 9, 324},
        {"3", 29, KEY_3, 3, 1.35, 1, 2, 6, 6, 9, 325},
        {"4", 30, KEY_4, 4, 1.35, 1, 2, 7, 6, 9, 326},
        {"5", 31, KEY_5, 5, 1.35, 1, 3, 8, 6, 9, 327},
        {"6", 32, KEY_6, 6, 1.35, 1, 3, 9, 6, 9, 328},
        {"7", 33, KEY_7, 7, 1.35, 1, 4, 10, 6, 9, 329},
        {"8", 34, KEY_8, 8, 1.35, 1, 4, 11, 6, 9, 330},
        {"9", 35, KEY_9, 9, 1.35, 1, 5, 12, 6, 9, 331},
        {"0", 36, KEY_0, 10, 1.35, 1, 5, 13, 6, 9, 322},
        {"MINUS", 42, KEY_MINUS, 11, 1.35, 1, 6, 16, 6, 9, 344},
        {"EQUAL", 43, KEY_EQUAL, 12, 1.35, 1, 6, 17, 6, 9, 339},
        {"BACKSPACE", 39, KEY_BACKSPACE, 13, 1.35, 2, 7, 18, 6, 9, 342},
        {"TAB", 40, KEY_TAB, 0, 2.35, 1.5, 0, 1, 11, 19, 268},
        {"Q", 17, KEY_Q, 1.5, 2.35, 1, 1, 2, 5, 9, 306},
        {"W", 23, KEY_W, 2.5, 2.35, 1, 1, 3, 5, 9, 312},
        {"E", 5, KEY_E, 3.5, 2.35, 1, 2, 6, 5, 9, 294},
        {"R", 18, KEY_R, 4.5, 2.35, 1, 2, 7, 5, 9, 307},
        {"T", 20, KEY_T, 5.5, 2.35, 1, 3, 8, 5, 9, 309},
        {"Y", 25, KEY_Y, 6.5, 2.35, 1, 3, 9, 5, 9, 314},
        {"U", 21, KEY_U, 7.5, 2.35, 1, 4, 10, 5, 9, 310},
        {"I", 9, KEY_I, 8.5, 2.35, 1, 4, 11, 5, 9, 298},
        {"O", 15, KEY_O, 9.5, 2.35, 1, 5, 12, 5, 9, 304},
        {"P", 16, KEY_P, 10.5, 2.35, 1, 5, 13, 5, 9, 305},
        {"LBRACKET", 44, KEY_LEFTBRACE, 11.5, 2.35, 1, 6, 16, 5, 9, 346},
        {"RBRACKET", 45, KEY_RIGHTBRACE, 12.5, 2.35, 1, 6, 17, 5, 9, 347},
        {"BACKSLASH", 46, KEY_BACKSLASH, 13.5, 2.35, 1.5, 7, 18, 5, 9, 286},
        {"CAPSLOCK", 54, KEY_CAPSLOCK, 0, 3.35, 1.75, 0, 1, 8, 19, 269},
        {"A", 1, KEY_A, 1.75, 3.35, 1, 1, 2, 4, 9, 290},
        {"S", 19, KEY_S, 2.75, 3.35, 1, 1, 3, 4, 9, 308},
        {"D", 4, KEY_D, 3.75, 3.35, 1, 2, 6, 4, 9, 293},
        {"F", 6, KEY_F, 4.75, 3.35, 1, 2, 7, 4, 9, 295},
        {"G", 7, KEY_G, 5.75, 3.35, 1, 3, 8, 4, 9, 296},
        {"H", 8, KEY_H, 6.75, 3.35, 1, 3, 9, 4, 9, 297},
        {"J", 10, KEY_J, 7.75, 3.35, 1, 4, 10, 4, 9, 299},
        {"K", 11, KEY_K, 8.75, 3.35, 1, 4, 11, 4, 9, 300},
        {"L", 12, KEY_L, 9.75, 3.35, 1, 5, 12, 4, 9, 301},
        {"SEMICOLON", 48, KEY_SEMICOLON, 10.75, 3.35, 1, 5, 13, 4, 9, 348},
        {"QUOTE", 49, KEY_APOSTROPHE, 11.75, 3.35, 1, 6, 16, 4, 9, 349},
        {"ENTER", 37, KEY_ENTER, 12.75, 3.35, 2.25, 7, 18, 4, 9, 341},
        {"LSHIFT", 105, KEY_LEFTSHIFT, 0, 4.35, 2.25, 0, 1, 7, 19, 270},
        {"Z", 26, KEY_Z, 2.25, 4.35, 1, 1, 2, 3, 9, 315},
        {"X", 24, KEY_X, 3.25, 4.35, 1, 2, 6, 3, 9, 313},
        {"C", 3, KEY_C, 4.25, 4.35, 1, 2, 7, 3, 9, 292},
        {"V", 22, KEY_V, 5.25, 4.35, 1, 3, 8, 3, 9, 311},
        {"B", 2, KEY_B, 6.25, 4.35, 1, 3, 9, 3, 9, 291},
        {"N", 14, KEY_N, 7.25, 4.35, 1, 4, 10, 3, 9, 303},
        {"M", 13, KEY_M, 8.25, 4.35, 1, 4, 11, 3, 9, 302},
        {"COMMA", 51, KEY_COMMA, 9.25, 4.35, 1, 5, 12, 3, 9, 352},
        {"PERIOD", 52, KEY_DOT, 10.25, 4.35, 1, 5, 13, 3, 9, 351},
        {"SLASH", 53, KEY_SLASH, 11.25, 4.35, 1, 6, 16, 3, 9, 350},
        {"RSHIFT", 109, KEY_RIGHTSHIFT, 12.25, 4.35, 2.75, 7, 18, 3, 9, 277},
        {"LCTRL", 104, KEY_LEFTCTRL, 0, 5.35, 1.25, 0, 1, 1, 19, 271},
        {"LGUI", 107, KEY_LEFTMETA, 1.25, 5.35, 1.25, 1, 2, 2, 9, 396},
        {"LALT", 106, KEY_LEFTALT, 2.5, 5.35, 1.25, 2, 6, 2, 9, 395},
        {"SPACEBAR", 41, KEY_SPACE, 3.75, 5.35, 6.25, 3, 8, 2, 9, 353},
        {"RALT", 110, KEY_RIGHTALT, 10, 5.35, 1.25, 5, 12, 2, 9, 397},
        {"FN", 111, KEY_FN, 11.25, 5.35, 1.25, 6, 16, 2, 9, 52},
        {"MENU", 98, KEY_COMPOSE, 12.5, 5.35, 1.25, 6, 17, 2, 9, 79},
        {"RCTRL", 108, KEY_RIGHTCTRL, 13.75, 5.35, 1.25, 7, 18, 2, 9, 276},
        {"PRINTSCREEN", 67, KEY_SYSRQ, 15.4, 0, 1, 8, 21, 15, 20, 76},
        {"SCROLLLOCK", 68, KEY_SCROLLLOCK, 16.4, 0, 1, 8, 22, 5, 7, 78},
        {"PAUSE", 69, KEY_PAUSE, 17.4, 0, 1, 8, 23, 5, 7, 77},
        {"INSERT", 70, KEY_INSERT, 15.4, 1.35, 1, 8, 21, 13, 20, 278},
        {"HOME", 71, KEY_HOME, 16.4, 1.35, 1, 8, 22, 4, 7, 280},
        {"PAGEUP", 72, KEY_PAGEUP, 17.4, 1.35, 1, 8, 23, 4, 7, 282},
        {"DELETE", 73, KEY_DELETE, 15.4, 2.35, 1, 8, 21, 12, 20, 279},
        {"END", 74, KEY_END, 16.4, 2.35, 1, 8, 22, 3, 7, 281},
        {"PAGEDOWN", 75, KEY_PAGEDOWN, 17.4, 2.35, 1, 8, 23, 3, 7, 283},
        {"UP", 79, KEY_UP, 16.4, 4.35, 1, 8, 22, 1, 7, 337},
        {"LEFT", 77, KEY_LEFT, 15.4, 5.35, 1, 8, 21, 7, 20, 236},
        {"DOWN", 78, KEY_DOWN, 16.4, 5.35, 1, 8, 22, 0, 7, 338},
        {"RIGHT", 76, KEY_RIGHT, 17.4, 5.35, 1, 8, 23, 0, 7, 235},
    };
    if (layout == KeyLayout::US)
        return keys;
    // INTERNATIONAL retains the long Shift. The key beside Return has
    // usage 50 / CID 361, with the same Linux input as US backslash.
    static const auto international = [] {
        auto result = keys;
        for (auto &key : result) {
            if (key.input == KEY_BACKSLASH) {
                key.x = 12.75;
                key.y = 3.35;
                key.width = 1;
                key.control = 361;
                // The international lamp belongs to the same audio column
                // as right bracket. US backslash shares the Return column.
                key.band = 6;
                key.column = 17;
                key.slot = 4;
            } else if (key.input == KEY_ENTER) {
                key.x = 13.5;
                key.y = 2.35;
                key.width = 1.5;
                key.height = 2;
                key.notch = .25;
            }
        }
        return result;
    }();
    return international;
}

const std::array<Key, 5> &controlLamps()
{
    // Physical order. The last field is the Game Mode control ID, independent
    // of the lamp address and Linux key code. Only media keys trigger Echo.
    static constexpr std::array<Key, 5> row{{
        {"BRIGHTNESS", 150, KEY_RESERVED,      5, -1, 1,  0,  0, 0, 0, 388},
        {"PREVIOUS",   155, KEY_PREVIOUSSONG, 11, -1, 1, 10, 26, 6, 7, 228},
        {"PLAYPAUSE",  152, KEY_PLAYPAUSE,    12, -1, 1,  9, 24, 5, 7, 229},
        {"NEXT",       154, KEY_NEXTSONG,     13, -1, 1, 10, 27, 6, 7, 230},
        {"MUTE",       153, KEY_MUTE,         14, -1, 1,  9, 24, 6, 7, 231},
    }};
    return row;
}

const QList<Key> &lamps(KeyLayout layout)
{
    const auto build = [](KeyLayout code) {
        auto result = keyboard(code);
        result.reserve(result.size() + controlLamps().size());
        for (const auto &control : controlLamps())
            result.append(control);
        return result;
    };
    static const auto us = build(KeyLayout::US);
    static const auto international = build(KeyLayout::International);
    return layout == KeyLayout::International ? international : us;
}

double damageLevel(double center, double phase)
{
    if (phase < 0 || phase >= 1)
        return 0;
    return std::max(0., 1 - std::abs(phase * 1.7 - .32 - std::abs(center - 9) / 9) * 2.7);
}

std::array<int, 3> pulseColor(std::array<int, 3> rest, std::array<int, 3> accent, float amount)
{
    if (amount <= 0 || rest == accent)
        return rest;
    if (amount >= 1)
        return accent;
    // G HUB takes hue and saturation from the byte mix but interpolates
    // HSV value independently. Rescale by the peak to preserve both.
    const int from = std::ranges::max(rest), to = std::ranges::max(accent);
    const float level = from + (to - from) * amount;
    for (int i = 0; i < 3; ++i)
        rest[i] = int(rest[i] + (accent[i] - rest[i]) * amount);
    const int peak = std::ranges::max(rest);
    if (peak == std::ranges::min(rest))
        rest.fill(qRound(level));
    else
        for (int &channel : rest)
            channel = int(channel * level / peak);
    return rest;
}

Effects Effects::withSettings(const Lighting &next, qint64 start) const
{
    Effects result(next, start);
    result.warning = warning;
    result.warningStart = warningStart;
    // An edit on the active profile is not a new key press. Use the new
    // palette immediately and keep the release edge for each held lamp.
    // Only in-flight envelopes depend on the old duration.
    if (!lights.saving && !next.saving && next.brightness && next.pattern != "off") {
        result.flashEnd = flashEnd;
        if (lights.mode == next.mode && next.mode != "off") {
            result.held = held;
            if (lights.fade == next.fade) {
                result.ends = ends;
                result.rippleEnd = rippleEnd;
                result.x = x;
                result.y = y;
            }
        }
    }
    // Preserve pending starts and the direction of each fade when only
    // colors or a different layer changed.
    if (!lights.starZones.isEmpty() && lights.starZones == next.starZones &&
        lights.stars == next.stars && lights.period == next.period && lights.saving == next.saving) {
        result.sky = sky;
        result.stars = stars;
        result.random = random;
        result.reserveAt = reserveAt;
        result.starDue = starDue;
    }
    if (!samples.isEmpty() && next.followsScreen())
        result.reuseScreen(*this);
    if (lights.followsAudio() && next.followsAudio() && lights.visual->sameAnalysis(*next.visual)) {
        result.bars = bars;
        result.filtered = filtered;
        result.envelope = envelope;
        result.levels = levels;
        result.pressure = pressure;
    }
    return result;
}

bool Effects::keyEvent(int code, int value, qint64 now)
{
    if ((value != 0 && value != 1) || lights.mode == "off")
        return false;
    for (const auto &key : lamps(lights.layout)) {
        if (code <= 0 || key.input != code || (key.round() && lights.mode != "echo"))
            continue;
        if (lights.mode == "echo") {
            if (value) {
                if (held.contains(key.zone))
                    return false;
                held.insert(key.zone);
                ends.remove(key.zone);
            } else {
                if (!held.remove(key.zone))
                    return false;
                ends[key.zone] = now + lights.fade;
            }
        } else if (lights.mode == "ripple" && value) {
            x = key.center();
            y = key.centerY();
            rippleEnd = now + lights.fade;
        } else {
            return false;
        }
        return true;
    }
    return false;
}

void Effects::clearTyping()
{
    rippleEnd = 0;
    x = y = 0;
    held.clear();
    ends.clear();
}

namespace
{
// A single key can take part in several shortcuts. Bits 1–5 follow the
// weapon numbers in the applet, with Reload and ordinary actions separate.
constexpr int reloadBinding = 1;
constexpr int actionBinding = 1 << 6;
constexpr int weaponBindings = (actionBinding - 1) & ~reloadBinding;

constexpr int weaponBinding(int slot)
{
    return slot >= 1 && slot <= 5 ? 1 << slot : 0;
}

constexpr struct {
    WaveDirection direction;
    const char *name;
} directions[] = {{WaveDirection::Right, "right"}, {WaveDirection::Down, "down"},
                  {WaveDirection::Out, "out"}, {WaveDirection::In, "in"},
                  {WaveDirection::Left, "left"}, {WaveDirection::Up, "up"}};

double waveOffset(double x, double y, WaveDirection direction)
{
    // Match the per-key preview. Center waves fold the horizontal
    // gradient about the midpoint, keeping the same speed on each half.
    switch (direction) {
    case WaveDirection::Right: return x;
    case WaveDirection::Left: return 1 - x;
    case WaveDirection::Down: return y;
    case WaveDirection::Up: return 1 - y;
    case WaveDirection::Out: return std::abs(x - .5);
    case WaveDirection::In: return 1 - std::abs(x - .5);
    }
    return 0;
}

void blend(QByteArray &rgb, const QByteArray &tint, double gain)
{
    if (gain <= 0)
        return;
    for (int c = 0; c < 3; ++c)
        rgb[c] = char(qRound(std::lerp(double(quint8(rgb[c])), double(quint8(tint[c])), gain)));
}
} // namespace

std::optional<WaveDirection> waveDirection(const QString &name)
{
    for (const auto &item : directions)
        if (name == QLatin1StringView(item.name))
            return item.direction;
    return {};
}

const QStringList &waveNames()
{
    static const auto names = [] {
        QStringList result;
        for (const auto &item : directions)
            result.append(QString::fromLatin1(item.name));
        return result;
    }();
    return names;
}

QString waveName(WaveDirection direction)
{
    for (const auto &item : directions)
        if (direction == item.direction)
            return QString::fromLatin1(item.name);
    return {};
}

bool Lighting::builtInPattern(const QString &name)
{
    static const QStringList patterns{"fixed", "off", "breathe", "cycle", "wave", "dual", "scanner",
                                      "starlight", "audio", "screen", "keyboardRipple"};
    return patterns.contains(name);
}

Lighting lighting(const QVariantMap &values, const QVariantMap &palette, int firstFrame, KeyLayout layout)
{
    Lighting lights;
    lights.layout = layout;
    lights.mode = values.value("typing").toString();
    lights.synchronized = values.value("syncLighting").toBool();
    lights.pattern = values.value("pattern").toString();
    const bool starlight = lights.pattern == "starlight";
    const bool ripple = lights.pattern == "keyboardRipple";
    lights.period = values.value(starlight ? "starPeriod" : ripple ? "ripplePeriod" : "period").toInt();
    lights.reverse = lights.pattern == "cycle" && values.value("reverse").toBool();
    if (lights.pattern == "wave") {
        const auto direction = waveDirection(values.value("waveDirection", "right").toString());
        if (!direction)
            throw QStringLiteral("Invalid color wave direction.");
        lights.direction = *direction;
    }
    lights.stars = values.value("stars").toInt();
    const auto &reaction = typing::fields(lights.mode);
    if (lights.mode != "off")
        lights.fade = values.value(reaction.fade).toInt();
    lights.brightness = values.value("brightness").toInt();
    if (ripple || lights.pattern == "wave" || lights.pattern == "cycle") {
        const int percent = values.value("saturation", 100).toInt();
        if (percent < 0 || percent > 100)
            throw QStringLiteral("Invalid color saturation.");
        lights.saturation = (255 * percent + 50) / 100;
    }
    if (lights.pattern == "breathe")
        lights.breathColor = QByteArray::fromHex(palette.value("background").toString().mid(1).toLatin1());
    if ((lights.mode != "echo" && lights.mode != "ripple" && lights.mode != "off") ||
        !typingDuration.contains(lights.fade))
        throw QStringLiteral("Invalid typing effect.");
    if (values["pattern"].typeId() == QMetaType::QVariantMap) {
        lights.sequence = Keyframes::parse(QJsonObject::fromVariantMap(values["pattern"].toMap()), lights.brightness, firstFrame);
        if (!lights.sequence)
            throw QStringLiteral("Invalid keyboard animation.");
        lights.pattern = "animation";
    }
    if ((!lights.sequence && !Lighting::builtInPattern(lights.pattern)) || lights.brightness < 0 || lights.brightness > 100 ||
        !(ripple ? rippleStep : starlight ? starFade : cyclePeriod).contains(lights.period) ||
        lights.stars < 5 || lights.stars > 100)
        throw QStringLiteral("Invalid lighting settings.");
    if (lights.pattern == "off" || !lights.brightness)
        lights.mode = "off";
    const auto scaled = [&](const QString &color, int rounding = 50) {
        const auto hex = color.mid(1).toLatin1().toLower();
        auto rgb = QByteArray::fromHex(hex);
        if (!color.startsWith('#') || hex.size() != 6 || rgb.toHex() != hex)
            throw QStringLiteral("Invalid key color.");
        for (auto &channel : rgb)
            channel = char((quint8(channel) * lights.brightness + rounding) / 100);
        return rgb;
    };
    if (lights.mode != "off")
        lights.accent = scaled(palette.value(reaction.press).toString());
    lights.secondary = scaled(values.value(starlight ? "starColor" : "patternColor").toString());
    lights.red = scaled("#ff3834");
    if (lights.pattern == "audio") {
        const auto mode = values.value("vizMode").toString();
        if (mode != "fixed" && mode != "reactive" && mode != "gradient")
            throw QStringLiteral("Unknown visualizer color mode.");
        const auto percent = [&](const QString &field) {
            bool ok = false;
            const auto n = values.value(field).toInt(&ok);
            if (!ok || n < 0 || n > 100)
                throw QStringLiteral("Invalid visualizer setting.");
            return n;
        };
        lights.visual = Visualizer{
            mode == "fixed" ? Visualizer::Fixed : mode == "reactive" ? Visualizer::Reactive : Visualizer::Gradient,
            scaled(values[mode == "fixed" ? "vizFixed" : "vizLow"].toString()), scaled(values["vizHigh"].toString()),
            scaled(values["vizBase"].toString()), scaled(values["vizPeak"].toString()),
            percent("vizBoost"), percent("vizManual"), percent("vizBass"), percent("vizTreble"),
            percent("vizThreshold"), values["vizAuto"].toBool(), values["vizSmooth"].toBool(),
            values["vizPeaks"].toBool()};
    }
    static const auto defaults = cs::defaults();
    const auto opt = [&](const QString &name) { return values.value(name, defaults.value(name)); };
    lights.game = {scaled(opt("csT").toString()), scaled(opt("csCT").toString()),
                   scaled(opt("csMenu").toString()), scaled(opt("csAmmo").toString()),
                   scaled(opt("csChat").toString()), scaled("#ff0000"), scaled("#00ff00"), scaled("#0000ff"),
                   opt("csFlashWin").toBool(), opt("csShowChat").toBool(), opt("csShowHealth").toBool(),
                   opt("csFlashHealth").toBool(), opt("csSmooth").toBool(), opt("csFunctions").toBool(),
                   opt("csFlashAmmo").toBool(), opt("csReloadOnly").toBool(),
                   std::clamp(opt("csHealthLimit").toInt(), 0, 100),
                   std::clamp(opt("csAmmoLimit").toInt(), 0, 100), {}};
    // The applet uses a subset of the command catalogue. Compile the
    // physical positions once when the profile changes, never per frame.
    static const auto positions = [] {
        QMap<QByteArray, int> zones;
        for (const auto &key : keyboard())
            zones.insert(key.name, key.zone);
        return zones;
    }();
    const auto bind = [&](const QString &name, int mask) {
        const auto binding = values.value(name, cs::commands().value(name)).toString().toLatin1().split('+');
        for (const auto &key : binding)
            if (const int zone = positions.value(key))
                lights.game.bindings[zone] |= mask;
    };
    bind("cmd:Reload", reloadBinding);
    int slot = 1;
    for (const auto name : {"cmd:Primary", "cmd:Sidearm", "cmd:Knife", "cmd:Grenades", "cmd:Bomb"})
        bind(name, weaponBinding(slot++));
    for (const auto name : {"cmd:Left", "cmd:Buy", "cmd:Right", "cmd:Use", "cmd:Inspect weapon", "cmd:Drop",
                            "cmd:Last weapon", "cmd:Back", "cmd:Forward", "cmd:Chat", "cmd:Jump",
                            "cmd:Scoreboard", "cmd:Walk", "cmd:Crouch"})
        bind(name, actionBinding);
    if (values.contains("dotaRadiant")) {
        const auto field = [&](const QString &name) { return values.value(name, dota::defaults().value(name)); };
        auto &o = lights.dota.emplace();
        o.radiant = scaled(field("dotaRadiant").toString());
        o.dire = scaled(field("dotaDire").toString());
        o.cooldown = scaled(field("dotaCooldown").toString());
        o.menu = scaled("#4d0803");
        o.white = scaled("#ffffff");
        o.health = field("dotaShowHealth").toBool();
        o.mana = field("dotaShowMana").toBool();
        o.flashHealth = field("dotaFlashHealth").toBool();
        o.smooth = field("dotaSmooth").toBool();
        o.functions = field("dotaFunctions").toBool();
        o.numbers = field("dotaNumbers").toBool();
        o.healthLimit = std::clamp(field("dotaHealthLimit").toInt(), 0, 100);
        for (int i = 0; i < int(o.bindings.size()); ++i) {
            const auto name = field(dota::binding(i)).toString().toLatin1();
            const auto &keys = keyboard();
            const auto key = std::find_if(keys.begin(), keys.end(), [&](const Key &k) { return name == k.name; });
            if (key == keys.end())
                throw QStringLiteral("Invalid Dota 2 lighting key.");
            o.bindings[i] = key->zone;
        }
    }
    const auto colors = palette.value("colors").toMap();
    const auto painted = palette.value("painted").toMap();
    const auto sky = starlight ? scaled(values.value("skyColor").toString()) : QByteArray{};
    // Firmware Ripple scales RGB by truncation and has no intensity byte.
    const auto idle = ripple ? scaled(values.value("rippleColor").toString(), 0) : QByteArray{};
    for (const auto &lamp : lamps(layout)) {
        const auto name = "k:" + QString::fromLatin1(lamp.name);
        if (painted.contains(name)) {
            lights.painted.insert(lamp.zone);
        } else if (lights.visual) {
            // Decide once per edit whether playback can affect any lamp.
            // This also avoids running the preview clock for a static board.
            auto &visual = *lights.visual;
            if (!visual.visible && visual.canLight(lamp, lights.brightness))
                visual.visible = true;
            lights.rest.insert(lamp.zone, visual.base);
            continue;
        } else if (ripple) {
            lights.rest.insert(lamp.zone, idle);
            continue;
        } else if (starlight) {
            lights.rest.insert(lamp.zone, sky);
            if (sky != lights.secondary)
                lights.starZones.append(lamp.zone);
            continue;
        }
        lights.rest.insert(lamp.zone, scaled(colors.value(name, palette.value("background")).toString()));
    }
    if (lights.sequence)
        lights.moving = lights.sequence->applyPaint(lights.rest, lights.painted);
    if (lights.pattern == "screen")
        configureSampler(lights, values);
    return lights;
}

namespace
{
struct PatternSample {
    double phase, pulse;

    PatternSample(const Lighting &lights, qint64 now)
    {
        const double t = double(now % lights.period) / lights.period;
        phase = lights.reverse ? 1 - t : t;
        pulse = .5 - .5 * std::cos(phase * 2 * std::numbers::pi);
    }

    void paint(QByteArray &rgb, const Lighting &lights, double x, double y) const
    {
        if (lights.pattern == "off")
            rgb.fill(0);
        else if (lights.pattern == "breathe")
            blend(rgb, black, pulse);
        else if (lights.pattern == "dual")
            blend(rgb, lights.secondary, pulse);
        else if (lights.pattern == "scanner")
            blend(rgb, lights.secondary, 1 - std::abs(x - pulse) * 6);
        else {
            const double hue = phase + (lights.pattern == "wave" ? 1 - waveOffset(x, y, lights.direction) : 0);
            for (int c = 0; c < 3; ++c) {
                const double v = std::fmod(hue * 6 + 6 - 2 * c, 6.);
                const double amount = std::clamp(std::abs(v - 3) - 1, 0., 1.);
                const double channel = 255 - (1 - amount) * lights.saturation;
                rgb[c] = char(qRound(channel * lights.brightness / 100));
            }
        }
    }
    inline static const QByteArray black = QByteArray(3, 0);
};
} // namespace

Frame background(const Lighting &lights, qint64 now)
{
    if (lights.pattern == "fixed" || lights.pattern == "screen" || lights.pattern == "keyboardRipple" ||
        lights.pattern == "starlight" || lights.visual || !lights.brightness)
        return lights.rest;
    auto frame = lights.rest;
    if (lights.sequence) {
        lights.sequence->paint(frame, now);
        return frame;
    }
    const PatternSample sample(lights, now);
    for (const auto &key : lamps(lights.layout)) {
        if (lights.pattern != "off" && lights.painted.contains(key.zone))
            continue;
        auto &rgb = frame[key.zone];
        if (rgb.size() != 3)
            continue;
        sample.paint(rgb, lights, key.center() / 18.4, std::max(0., key.centerY() / 6.35));
    }
    return frame;
}

namespace
{
bool lowAmmo(const Lighting::Options &o, const cs::Match &m)
{
    return o.flashAmmo && m.ammo >= 0 && m.ammo < o.ammoLimit;
}

cs::Alert alert(const Lighting &lights, const game::Report &report)
{
    using enum cs::Alert;
    const auto *m = std::get_if<cs::Match>(&report);
    if (!m || !m->connected || lights.saving || !lights.brightness || lights.pattern == "off")
        return none;
    const auto &o = lights.game;
    // The applet has a single effect slot. Chat outranks the winner,
    // then health and finally ammunition. Reload-only uses the bitmap.
    if (o.showChat && m->chat)
        return chat;
    if (o.win && m->winner != cs::Team::none)
        return m->winner == cs::Team::ct ? ctWin : tWin;
    if (m->team == cs::Team::none || m->chat)
        return none;
    if (o.health && o.flashHealth && m->health >= 0 && m->health < o.healthLimit)
        return health;
    if (!o.reloadOnly && lowAmmo(o, *m))
        return ammo;
    return none;
}

Frame dotaFrame(const Lighting &lights, const dota::Match &match)
{
    const auto &o = *lights.dota;
    const QByteArray dark(3, 0);
    const auto &ready = match.team == dota::Side::radiant ? o.radiant :
                        match.team == dota::Side::dire ? o.dire : dark;
    const bool flash = o.flashHealth && match.warnings[o.healthLimit].dark;
    Frame frame;
    int health = 0, mana = 0;
    for (const auto &key : lamps(lights.layout)) {
        auto &rgb = frame[key.zone];
        rgb = match.menu ? o.menu : dark;
        if (match.menu || key.round())
            continue;
        if (o.health && match.health >= 0 && key.y == 0 &&
            (!o.functions || (key.zone >= 55 && key.zone <= 66))) {
            const int remaining = match.health * (o.functions ? 12 : 16) - health++ * 100;
            rgb = remaining >= 100 ? lights.game.green : flash ? dark : lights.game.red;
            if (o.smooth && remaining > 0 && remaining < 100) {
                rgb[0] = char(quint8(rgb[0]) * (100 - remaining) / 100);
                rgb[1] = char(quint8(lights.game.green[1]) * remaining / 100);
            }
        } else if (o.mana && match.mana >= 0 && key.y > 1 && key.y < 2 &&
                   (!o.numbers || (key.x >= 1 && key.x < 15))) {
            rgb = ++mana * 100 <= match.mana * (o.numbers ? 13 : 17) ? lights.game.blue : o.white;
        }
    }
    // Empty slots leave underlying bars alone. Later slots own overlaps.
    if (!match.menu) {
        for (size_t i = 0; i < match.actions.size(); ++i) {
            if (match.actions[i] != dota::Light::dark)
                frame[o.bindings[i]] = match.actions[i] == dota::Light::ready ? ready : o.cooldown;
        }
    }
    return frame;
}

// The shared SDK layer can hold both raster cells for the backslash key.
// Count only the one present on this board. The global entry covers the
// five round controls together.
qsizetype mappedColors(const game::SdkLights &sdk, KeyLayout layout)
{
    const int unused = layout == KeyLayout::International ? KEY_BACKSLASH : game::SdkLights::internationalBackslash;
    return sdk.colors.size() - sdk.colors.contains(unused);
}

bool coversBackground(const game::Report &report, KeyLayout layout)
{
    // SDK batches contain only mapped keys. A single persistent override
    // still leaves the rest of the keyboard on the profile clock.
    if (const auto *sdk = std::get_if<game::SdkLights>(&report)) {
        return sdk->connected && sdk->colors.contains(game::SdkLights::global)
            && mappedColors(*sdk, layout) == keyboard(layout).size() + 1;
    }
    return game::connected(report);
}

void paintSdk(Frame &frame, const Lighting &lights, const game::SdkLights &sdk)
{
    for (const auto &key : lamps(lights.layout)) {
        const int cell = key.round() ? game::SdkLights::global
                       : key.input == KEY_BACKSLASH && lights.layout == KeyLayout::International
                       ? game::SdkLights::internationalBackslash : key.input;
        auto rgb = sdk.colors.value(cell);
        if (rgb.size() != 3)
            continue;
        for (auto &channel : rgb)
            channel = char((quint8(channel) * lights.brightness + 50) / 100);
        frame[key.zone] = rgb;
    }
}
} // namespace

bool Lighting::hasGameColors(const game::Report &report) const
{
    if (const auto *sdk = std::get_if<game::SdkLights>(&report))
        return sdk->connected && mappedColors(*sdk, layout) > 0;
    return game::connected(report);
}

qint64 Effects::gameTime(qint64 now, const game::Report &match)
{
    const auto next = alert(lights, match);
    if (next != warning || now < warningStart) {
        warning = next;
        warningStart = now;
    }
    return warning == cs::Alert::none ? now : now - warningStart;
}

qint64 Effects::nextFrame(qint64 now, const game::Report &match)
{
    const auto due = nextFrame(now, coversBackground(match, lights.layout));
    const auto delay = nextFlash(lights, match, gameTime(now, match));
    return delay && (!due || now + delay < due) ? now + delay : due;
}

// Chat switches at discrete edges. The SDK sends whole-device pulses
// as RGB frames at roughly 30 Hz, with a half-cycle of 500 or 2000 ms.
int nextFlash(const Lighting &lights, const game::Report &report, qint64 elapsed)
{
    const auto effect = alert(lights, report);
    if (effect == cs::Alert::none)
        return 0;
    if (effect == cs::Alert::chat)
        return 350 - int(elapsed % 350);
    return 33;
}

int nextPreview(const Lighting &lights, const game::Report &report, qint64 now)
{
    // In a preview there are no incoming reports to advance these blinks.
    if (lights.pattern != "off") {
        if (const auto *match = std::get_if<cs::Match>(&report);
            match && lights.game.reloadOnly && lowAmmo(lights.game, *match))
            return 500;
        if (const auto *match = std::get_if<dota::Match>(&report); match && lights.dota && !match->menu) {
            const auto &o = *lights.dota;
            if (o.health && o.flashHealth && match->health <= o.healthLimit)
                return 500;
        }
    }
    return nextFlash(lights, report, now);
}

namespace
{
Frame strikeFrame(const Lighting &lights, const cs::Match &match, const game::Report &report, qint64 now)
{
    const auto &o = lights.game;
    const auto effect = alert(lights, report);
    const bool chat = effect == cs::Alert::chat;
    Frame frame;
    if (!chat && effect != cs::Alert::none) {
        const bool won = effect == cs::Alert::ctWin || effect == cs::Alert::tWin;
        const int interval = won ? 2000 : 500;
        const int level = std::abs(int(now % (2 * interval)) - interval);
        auto rgb = won ? (effect == cs::Alert::ctWin ? o.ct : o.t)
                       : effect == cs::Alert::health ? o.red : o.ammo;
        for (char &c : rgb)
            c = char((quint8(c) * level + interval / 2) / interval);
        for (const auto &lamp : lamps(lights.layout))
            frame.insert(lamp.zone, rgb);
        return frame;
    }

    const QByteArray dark(3, 0);
    const auto &team = match.team == cs::Team::ct ? o.ct : o.t;
    const bool menu = match.team == cs::Team::none;
    const int activeWeapons = o.flashAmmo ? weaponBinding(match.slot) : weaponBindings;
    const bool reload = o.reloadOnly && lowAmmo(o, match);
    // The bitmap only addresses the typing field. The planted-bomb
    // animation occupies the number pad, which is absent on this TKL.
    for (const auto &lamp : controlLamps())
        frame.insert(lamp.zone, chat ? o.chat : menu || match.menuSeen ? o.menu : dark);
    int strip = 0;
    const double extent = float(match.health) / 100.f * (o.functions ? 12 : 16);
    for (const auto &key : keyboard(lights.layout)) {
        auto &rgb = frame[key.zone];
        if (chat) {
            rgb = key.input == KEY_ENTER ? (now / 350 % 2 == 0 ? dark : o.blue) : o.chat;
            continue;
        }
        if (menu) {
            rgb = o.menu;
            continue;
        }
        const int binding = o.bindings.value(key.zone);
        rgb = (binding & (actionBinding | reloadBinding)) ? team : dark;
        if (o.health && match.health >= 0 && key.y == 0 &&
            (!o.functions || (key.zone >= 55 && key.zone <= 66))) {
            const double amount = extent - strip++;
            rgb = amount >= 1. ? o.green : o.red;
            if (o.smooth && amount > 0. && amount < 1.) {
                rgb[0] = char(quint8(o.red[0]) * (1. - amount));
                rgb[1] = char(quint8(o.green[1]) * amount);
            }
        }
        if (binding & activeWeapons)
            rgb = team;
        if (reload && (binding & reloadBinding))
            rgb = match.reloadLit ? o.ammo : dark;
    }
    return frame;
}

struct Render {
    const Lighting &lights;
    const game::Report &report;
    qint64 now, origin;

    Frame operator()(const game::SdkLights &sdk) const
    {
        auto frame = background(lights, lights.sequence ? now - origin : now);
        paintSdk(frame, lights, sdk);
        return frame;
    }
    Frame operator()(const dota::Match &match) const
    {
        return lights.dota ? dotaFrame(lights, match) : background(lights, now);
    }
    Frame operator()(const cs::Match &match) const
    {
        return strikeFrame(lights, match, report, now);
    }
};
}

Frame gameFrame(const Lighting &lights, const game::Report &report, qint64 now, qint64 origin)
{
    if (lights.saving || !lights.hasGameColors(report) || !lights.brightness || lights.pattern == "off")
        return background(lights, lights.sequence ? now - origin : now);
    return std::visit(Render{lights, report, now, origin}, report);
}

namespace
{
void pulse(QByteArray &rgb, const QByteArray &accent, float amount)
{
    const auto channels = [](const QByteArray &bytes) {
        return std::array<int, 3>{quint8(bytes[0]), quint8(bytes[1]), quint8(bytes[2])};
    };
    const auto color = pulseColor(channels(rgb), channels(accent), amount);
    for (int c = 0; c < 3; ++c)
        rgb[c] = char(color[c]);
}
} // namespace

void Effects::paintStars(Frame &frame, qint64 now)
{
    // A sleeping lamp is reserved just like one that is visibly fading.
    // Each LED belongs to exactly one of sky or stars, even at count 100.
    starDue = 0;
    bool moving = false;
    const auto wake = [this](qint64 at) {
        if (!starDue || at < starDue)
            starDue = at;
    };
    for (auto it = stars.begin(); it != stars.end();) {
        if (it->start > now) {
            wake(it->start);
            ++it;
            continue;
        }
        if (now - it->start >= lights.period) {
            if (it->falling) {
                sky.append(it->zone);
                it = stars.erase(it);
                continue;
            }
            // A late sample still reaches the peak. Start the second
            // fade at this frame instead of backdating it by the overrun.
            it->falling = true;
            it->start = now;
        }
        const auto phase = float(now - it->start) / lights.period;
        pulse(frame[it->zone], lights.secondary, it->falling ? 1.f - phase : phase);
        moving = true;
        ++it;
    }
    // Reserve at most one lamp per animation tick. Input, damage and
    // unrelated profile refreshes can request frames more frequently.
    if (!sky.isEmpty() && stars.size() < lights.stars && now >= reserveAt) {
        const int zone = sky.takeAt(random() % sky.size());
        const qint64 wait = random() % (5 * lights.period);
        stars.append({zone, now + wait});
        reserveAt = now + 33;
        wake(now + std::max<qint64>(1, wait));
    }
    if (!sky.isEmpty() && stars.size() < lights.stars)
        wake(reserveAt);
    // Sample moving stars together. Individual phase boundaries must not
    // each submit a whole keyboard update a few milliseconds apart.
    if (moving)
        starDue = now + 33;
}

Frame Effects::render(qint64 now, const game::Report &match)
{
    if (flashEnd <= now)
        flashEnd = 0;
    if (rippleEnd <= now)
        rippleEnd = 0;
    ends.removeIf([now](auto it) { return it.value() <= now; });
    const auto elapsed = gameTime(now, match);
    Frame frame;
    if (!lights.starZones.isEmpty() && (lights.saving || !coversBackground(match, lights.layout))) {
        frame = lights.rest;
        paintStars(frame, now);
        if (const auto *sdk = std::get_if<game::SdkLights>(&match); sdk && sdk->connected && !lights.saving)
            paintSdk(frame, lights, *sdk);
    } else {
        frame = gameFrame(lights, match, elapsed, origin);
    }
    if (lights.followsAudio() && !lights.hasGameColors(match))
        paintBars(frame);
    if (lights.followsScreen() && !lights.hasGameColors(match))
        paintScreen(frame);
    if (!flashEnd && !rippleEnd && ends.isEmpty() && held.isEmpty())
        return frame;

    for (const auto &key : lamps(lights.layout)) {
        double press = held.contains(key.zone) ? 1. : 0.;
        if (const auto end = ends.value(key.zone))
            press = double(end - now) / lights.fade;
        if (rippleEnd && !key.round()) {
            const double radius = 22. * (1 - double(rippleEnd - now) / lights.fade);
            press = 1 - std::abs(std::hypot(key.center() - x, key.centerY() - y) - radius) / 2.4;
        }
        const double hit =
            flashEnd && !key.round() ? damageLevel(key.center(), 1 - double(flashEnd - now) / damageDuration) : 0;
        if ((press <= 0 && hit <= 0) || !frame.contains(key.zone))
            continue;
        auto &rgb = frame[key.zone];
        if (rgb.size() != 3)
            continue;
        if (press > 0 && lights.mode == "echo")
            pulse(rgb, lights.accent, float(press));
        else
            blend(rgb, lights.accent, press);
        blend(rgb, lights.red, hit);
    }
    return frame;
}
} // namespace crosspoint
