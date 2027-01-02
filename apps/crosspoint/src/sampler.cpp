module;
#include <QByteArray>
#include <QByteArrayView>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QSet>
#include <QStringList>
#include <QVariantMap>
#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <optional>

module crosspoint.effects;

namespace crosspoint
{
QVariantMap samplerDefaults()
{
    // The keyboard preset assigns navigation to Mid right and both
    // consumer and indicator lamps to Right, even without a keypad.
    static const auto layout = [] {
        constexpr struct { const char *name, *keys; } strips[]{
            {"Left", "ESCAPE F1 F2 F3 TILDE 1 2 3 TAB Q W E CAPSLOCK A S D LSHIFT Z X LCTRL LGUI LALT"},
            {"Mid left", "F4 F5 F6 F7 F8 4 5 6 7 8 9 R T Y U I F G H J K C V B N M COMMA SPACEBAR"},
            {"Middle", "F9 F10 F11 F12 0 MINUS EQUAL BACKSPACE O P LBRACKET RBRACKET BACKSLASH "
                       "L SEMICOLON QUOTE ENTER PERIOD SLASH RSHIFT RALT FN MENU RCTRL"},
            {"Mid right", "PRINTSCREEN SCROLLLOCK PAUSE INSERT HOME PAGEUP DELETE END PAGEDOWN UP LEFT DOWN RIGHT"},
            {"Right", "BRIGHTNESS PREVIOUS PLAYPAUSE NEXT MUTE"}
        };
        QVariantList regions;
        QVariantMap keys;
        int id = 0;
        for (const auto &strip : strips) {
            ++id;
            regions.append(QVariantMap{{"id", id}, {"name", QString::fromLatin1(strip.name)},
                                       {"x", 20 * (id - 1)}, {"y", 50}, {"w", 20}, {"h", 30}});
            for (const auto &key : QString::fromLatin1(strip.keys).split(' ', Qt::SkipEmptyParts))
                keys.insert(key, id);
        }
        return QVariantMap{{"regions", regions}, {"keys", keys}};
    }();
    return layout;
}

namespace
{
using Regions = QList<Lighting::Region>;

std::optional<Regions> parse(const QJsonObject &layout, const QSet<int> &painted = {})
{
    const auto source = layout.value("regions").toArray();
    if (layout.size() != 2 || !layout.value("keys").isObject() || source.isEmpty() || source.size() > 16)
        return {};
    static const auto zones = [] {
        QMap<QString, int> result;
        for (const auto &key : lamps())
            result.insert(QString::fromLatin1(key.name), key.zone);
        return result;
    }();
    Regions regions;
    QMap<int, int> indices;
    for (const auto &value : source) {
        const auto region = value.toObject();
        const int id = region.value("id").toInt();
        const auto name = region.value("name").toString();
        const int x = region.value("x").toInt(-1), y = region.value("y").toInt(-1);
        const int w = region.value("w").toInt(), h = region.value("h").toInt();
        if (region.size() != 6 || id < 1 || id > 65535 || indices.contains(id) ||
            name.isEmpty() || name.size() > 28 || name != name.trimmed() || !name.isValidUtf16() ||
            x < 0 || y < 0 || w < 2 || h < 2 || w > 100 - x || h > 100 - y)
            return {};
        for (const auto c : name)
            if (c.category() == QChar::Other_Control || c == QChar::LineSeparator || c == QChar::ParagraphSeparator)
                return {};
        indices.insert(id, regions.size());
        regions.append(Lighting::Region{id, x * samplerWidth, y * samplerHeight,
                                        (x + w) * samplerWidth, (y + h) * samplerHeight, {}});
    }
    const auto keys = layout.value("keys").toObject();
    for (auto it = keys.begin(); it != keys.end(); ++it) {
        const int zone = zones.value(it.key(), -1), index = indices.value(it.value().toInt(), -1);
        if (zone < 0 || index < 0)
            return {};
        if (!painted.contains(zone))
            regions[index].lamps.append(zone);
    }
    return regions;
}

// Bounds are hundredths of a pixel. Weight edge pixels by covered area so
// touching samples share no excess area and even a 2% strip has a color.
using Rgb = std::array<int, 3>;

Rgb average(const Lighting::Region &region, const QByteArray &frame)
{
    std::array<qint64, 3> sum{};
    for (int y = region.top / 100; y * 100 < region.bottom; ++y) {
        const int h = std::min(region.bottom, y * 100 + 100) - std::max(region.top, y * 100);
        for (int x = region.left / 100; x * 100 < region.right; ++x) {
            const int w = std::min(region.right, x * 100 + 100) - std::max(region.left, x * 100);
            const auto *pixel = frame.constData() + 3 * (y * samplerWidth + x);
            for (int c = 0; c < 3; ++c)
                sum[c] += w * h * quint8(pixel[c]);
        }
    }
    const int area = (region.right - region.left) * (region.bottom - region.top);
    Rgb rgb;
    for (int c = 0; c < 3; ++c)
        rgb[c] = int((sum[c] + area / 2) / area);
    return rgb;
}

Rgb boosted(Rgb rgb, int boost)
{
    if (!boost)
        return rgb;
    // Screen Sampler scales HSV saturation and value independently. Keep
    // hue in turns and truncate colored channels as in the agent.
    const float r = rgb[0] / 255.f, g = rgb[1] / 255.f, b = rgb[2] / 255.f;
    const float high = std::max({r, g, b}), span = high - std::min({r, g, b});
    const float gain = 1 + float(boost * .03);
    const float value = std::min(1.f, high * gain);
    if (!span) {
        rgb.fill(qRound(value * 255));
        return rgb;
    }
    const float saturation = std::min(1.f, (span / high) * gain);
    float degrees = 60 * (high == r ? (g - b) / span : high == g ? 2 + (b - r) / span : 4 + (r - g) / span);
    if (degrees < 0)
        degrees += 360;
    const float hue = degrees / 360;
    const float sector = hue * 360 / 60;
    const float fraction = sector - std::floor(sector);
    const int top = int(value * 255);
    const int low = int((1 - saturation) * value * 255);
    const int fall = int((1 - fraction * saturation) * value * 255);
    const int rise = int((1 - (1 - fraction) * saturation) * value * 255);
    switch (int(sector)) {
    case 0: return {top, rise, low};
    case 1: return {fall, top, low};
    case 2: return {low, top, rise};
    case 3: return {low, fall, top};
    case 4: return {rise, low, top};
    default: return {top, low, fall};
    }
}

std::array<char, 3> convert(Rgb sample, int boost, int brightness = 100)
{
    const auto rgb = boosted(sample, boost);
    std::array<char, 3> color{};
    for (int c = 0; c < 3; ++c)
        color[c] = char((rgb[c] * brightness + 50) / 100);
    return color;
}

bool differs(const Frame &rest, const Lighting::Region &region, const QByteArray &color)
{
    for (int lamp : region.lamps)
        if (rest.value(lamp) != color)
            return true;
    return false;
}
} // namespace

bool validSampler(const QJsonObject &layout)
{
    return parse(layout).has_value();
}

void configureSampler(Lighting &lights, const QVariantMap &values)
{
    const auto layout = values.contains("sampler") ? QJsonValue::fromVariant(values.value("sampler")).toObject()
                                                   : QJsonObject::fromVariantMap(samplerDefaults());
    auto regions = parse(layout, lights.painted);
    const auto smooth = values.value("screenSmooth", false);
    const int boost = QJsonValue::fromVariant(values.value("screenBoost", 0)).toInt(-1);
    if (!regions || boost < 0 || boost > 100 || smooth.typeId() != QMetaType::Bool)
        throw QStringLiteral("Invalid screen sampler settings.");
    regions->removeIf([](const Lighting::Region &region) { return region.lamps.isEmpty(); });
    lights.regions = *regions;
    lights.screenBoost = boost;
    lights.screenSmooth = smooth.toBool();
}

QVariantMap sampleRegions(const QJsonObject &layout, const QByteArray &frame, int boost)
{
    if (frame.size() != samplerBytes || boost < 0 || boost > 100)
        return {};
    const auto regions = parse(layout);
    if (!regions)
        return {};
    QVariantMap result;
    for (const auto &region : *regions) {
        const auto rgb = convert(average(region, frame), boost);
        const auto hex = QByteArrayView(rgb).toByteArray().toHex();
        result.insert(QString::number(region.id), "#" + QString::fromLatin1(hex));
    }
    return result;
}

void Effects::reuseScreen(const Effects &previous)
{
    // A still display may send no further frames. Never reuse a moved or hidden sample.
    const auto &old = previous.lights;
    const bool sameColor = old.brightness == lights.brightness && old.screenBoost == lights.screenBoost &&
                           old.screenSmooth == lights.screenSmooth;
    if (sameColor && old.regions == lights.regions) {
        samples = previous.samples;
        return;
    }
    samples.resize(lights.regions.size());
    for (int i = 0; i < lights.regions.size(); ++i) {
        const auto &region = lights.regions.at(i);
        const auto it = std::ranges::find(old.regions, region.id, &Lighting::Region::id);
        if (it == old.regions.end() || it->left != region.left || it->top != region.top ||
            it->right != region.right || it->bottom != region.bottom)
            continue;
        auto &sample = samples[i];
        sample = previous.samples.at(it - old.regions.begin());
        if (!sameColor && !sample.color.isEmpty()) {
            // A control edit is immediate. Smooth only incoming video.
            sample.prior = sample.latest;
            const auto rgb = convert(sample.latest, lights.screenBoost, lights.brightness);
            sample.color.assign(QByteArrayView(rgb));
        }
    }
}

bool Effects::screen(const QByteArray &frame)
{
    if (!lights.followsScreen() || frame.size() != samplerBytes)
        return false;
    const auto &regions = lights.regions;
    samples.resize(regions.size());
    bool changed = false;
    for (int i = 0; i < regions.size(); ++i) {
        const auto &region = regions.at(i);
        auto &sample = samples[i];
        auto &previous = sample.color;
        const bool first = previous.isEmpty();
        const auto input = average(region, frame);
        auto filtered = input;
        if (lights.screenSmooth && !first) {
            // Weights 1/2, 1/3, 1/6 apply to raw samples before color boost.
            for (int c = 0; c < 3; ++c)
                filtered[c] = (3 * input[c] + 2 * sample.latest[c] + sample.prior[c] + 3) / 6;
        }
        // Prime from the first frame. Advance even when output is unchanged.
        sample.prior = first ? input : sample.latest;
        sample.latest = input;
        const auto color = convert(filtered, lights.screenBoost, lights.brightness);
        if (QByteArrayView(previous) == QByteArrayView(color))
            continue;
        previous.assign(QByteArrayView(color));
        changed |= !first || differs(lights.rest, region, previous);
    }
    return changed;
}

bool Effects::clearScreen()
{
    bool changed = false;
    for (int i = 0; i < samples.size() && !changed; ++i)
        changed = !samples.at(i).color.isEmpty() && differs(lights.rest, lights.regions.at(i), samples.at(i).color);
    samples.clear();
    return changed;
}

void Effects::paintScreen(Frame &frame) const
{
    for (int i = 0; i < samples.size(); ++i) {
        if (samples.at(i).color.isEmpty())
            continue;
        for (int lamp : lights.regions.at(i).lamps)
            frame[lamp] = samples.at(i).color;
    }
}

QByteArray samplerPreview(qint64 elapsed, int scale)
{
    // A moving sunset over water, independent of capture permissions.
    const double phase = (elapsed % 12000) * (2 * std::numbers::pi / 12000);
    const double sun = .5 + .27 * std::sin(phase);
    // Only the editor requests a larger reference for positioning regions.
    scale = std::clamp(scale, 1, 16);
    const int width = samplerWidth * scale, height = samplerHeight * scale;
    QByteArray frame(width * height * 3, Qt::Uninitialized);
    auto *out = frame.data();
    for (int y = 0; y < height; ++y) {
        const double v = (y + .5) / height;
        const bool water = v > .6;
        const double ripple = water ? .035 * std::sin(120 * v + 4 * phase) : 0;
        const double horizon = 1 - std::abs(v - .6);
        for (int x = 0; x < width; ++x) {
            const double u = (x + .5) / width;
            const double dx = (u - sun + ripple) * 16 / 9, dy = (water ? 1.2 - v : v) - .47;
            const double radius2 = dx * dx + dy * dy;
            const double glow = 1 / (1 + 16 * radius2);
            const double light = water ? .65 + ripple * 3 : 1;
            const auto channel = [&](double value) { return char(std::min(255, qRound(value * light))); };
            const bool disc = radius2 < .005;
            *out++ = channel(disc ? 255 : 28 + 82 * u + glow * 240);
            *out++ = channel(disc ? 240 : 28 + 105 * (1 - u) * horizon + glow * 104);
            *out++ = channel(disc ? 160 : 195 - 110 * glow + 35 * (1 - horizon));
        }
    }
    return frame;
}
} // namespace crosspoint
