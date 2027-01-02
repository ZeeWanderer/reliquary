module;
#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <array>
#include <cmath>
#include <linux/input-event-codes.h>

module crosspoint.animations;
import crosspoint.effects;

namespace crosspoint::animations
{
namespace
{
struct Draft {
    QJsonArray frames;

    void add(const QString &fill, int ticks, const QString &curve = "linear", const QJsonObject &keys = {})
    {
        frames.append(QJsonObject{{"length", ticks}, {"color", fill}, {"curve", curve}, {"keys", keys}});
    }

    // Evaluate against actual key positions. Navigation and modifier keys
    // keep their spacing. The profile only needs exceptions to the fill.
    void paint(const QString &fill, int ticks, const QString &curve, auto color)
    {
        QJsonObject keys;
        for (const auto &key : lamps()) {
            const QString rgb = color(key);
            if (rgb != fill)
                keys.insert(QString::fromLatin1(key.name), rgb);
        }
        add(fill, ticks, curve, keys);
    }

    QJsonObject finish(int speed, const QString &direction = "cycle") const
    {
        return {{"type", "animation"}, {"direction", direction}, {"speed", speed}, {"frames", frames}};
    }
};

QJsonObject contrast()
{
    Draft draft;
    constexpr std::array colors{"#0000ff", "#ff0000", "#00ff00"};
    for (int i = 0; i < 3; ++i)
        draft.paint(colors[i], 15, "linear", [i, &colors](const Key &key) {
            if (key.round())
                return colors[i == 2 ? 2 : 1 - i];
            return colors[(i + (key.y < 1 || key.center() > 15)) % 3];
        });
    return draft.finish(200);
}

QJsonObject storm()
{
    Draft draft;
    constexpr std::array pauses{25, 35, 70, 45};
    constexpr std::array positions{4.0, 15.6, 10.0, 6.5};
    for (int i = 0; i < 4; ++i) {
        // The reference agent renders its NONE curve linearly. Keep
        // Hold for an explicit user choice in editable sequences.
        draft.add("#00127c", pauses[i]);
        for (int echo = 0; echo < 2; ++echo) {
            if (echo)
                draft.add("#00127c", i == 1 ? 4 : 3);
            const bool sheet = (i == 2 || (i == 3 && echo));
            draft.paint(sheet ? "#94a2ff" : "#00127c", i == 3 && echo ? 10 : 3,
                        echo ? "inCirc" : "outInBack", [=](const Key &key) {
                // Consumer controls follow the flash, independent of bolt position.
                if (key.round())
                    return i == 1 || (!i && !echo && !key.input) ? "#94a2ff" : "#2f3c81";
                const double x = key.center(), y = key.y;
                const double strike = positions[i] + .6 * echo + .7 * std::sin(2 * y + i) - y * .36;
                const double d = std::abs(x - strike);
                if (d < .75 || (sheet && d < 3))
                    return "#ffffff";
                if (sheet || d < 1.8)
                    return "#94a2ff";
                return d < 3.5 ? "#2f3c81" : "#00127c";
            });
        }
    }
    return draft.finish(100);
}

QJsonObject ocean()
{
    Draft draft;
    for (int i = 0; i < 27; ++i) {
        const double edge = i <= 13 ? i * .72 - 1 : (26 - i) * .72 - 1;
        const int ticks = i == 0 ? 9 : i == 13 ? 44 : i == 26 ? 23 : 5;
        draft.paint(edge < 3.5 ? "#ffc284" : "#0048ff", ticks,
                    i == 0 || i == 13 ? "inCirc" : "linear", [=](const Key &key) {
            // The control banks have a separate sweep. The crest reaches
            // Play before Previous and Next, then drains across all three.
            if (key.round()) {
                if (!key.input || key.input == KEY_MUTE) {
                    const int start = key.input ? 6 : 4;
                    if (i < start)
                        return "#ffc284";
                    if (i < (key.input ? 10 : 9))
                        return "#00dcff";
                    return i == 26 ? "#ffffff" : "#0048ff";
                }
                const bool play = key.input == KEY_PLAYPAUSE;
                const bool previous = key.input == KEY_PREVIOUSSONG;
                const int crest = play ? 6 : previous ? 8 : 11;
                const int shallows = play ? 10 : previous ? 11 : 13;
                if (i < crest || i == 26)
                    return "#ffc284";
                if (i == 25 || i < shallows)
                    return "#ffffff";
                return i < (play ? 11 : 13) ? "#00dcff" : "#0048ff";
            }
            const double x = key.center(), y = key.y;
            const double crest = edge - .028 * (x - 9) * (x - 9)
                               + .38 * std::sin(x * .94 + i * .67) + .22 * std::sin(2.2 * x - i);
            const double depth = crest - y;
            if (depth < 0)
                return "#ffc284";
            if (depth < .55)
                return "#ffffff";
            return depth < 1.5 ? "#00eaff" : "#0048ff";
        });
    }
    return draft.finish(100);
}

QJsonObject washes()
{
    Draft draft;
    draft.add("#ff0000", 15);
    draft.add("#ffffff", 15);
    draft.add("#0000ff", 25);
    return draft.finish(100, "random");
}

QJsonObject vertical()
{
    Draft draft;
    for (int i = 0; i < 15; ++i)
        draft.paint(i < 4 ? "#00ff00" : "#8000ff", 8, "linear", [i](const Key &key) {
            const double arrival = key.round() ? (key.input && key.input != KEY_MUTE ? 6 : 14) : 6 - key.y;
            return i >= arrival ? "#8000ff" : "#00ff00";
        });
    return draft.finish(100, "bounce");
}

constexpr struct {
    const char *name;
    QJsonObject (*build)();
} catalog[] = {{"Contrastic", contrast}, {"Lightning", storm}, {"Ocean Wave", ocean},
               {"Red White and Blue", washes}, {"Verticool", vertical}};
}

QStringList names()
{
    QStringList names;
    for (const auto &item : catalog)
        names.append(QString::fromLatin1(item.name));
    return names;
}

QJsonObject create(const QString &name)
{
    for (const auto &item : catalog)
        if (name == item.name)
            return item.build();
    return {};
}
} // namespace crosspoint::animations
