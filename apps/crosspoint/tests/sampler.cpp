#include <QByteArray>
#include <QJsonArray>
#include <QJsonObject>
#include <QSet>
#include <QStringList>
#include <QTest>
#include <QVariantMap>
#include <array>
#include <cmath>
#include <linux/input-event-codes.h>
#include <numbers>
#include <optional>
import crosspoint.effects;

using namespace crosspoint;

namespace
{
QJsonObject area(int id = 7, int x = 0, int y = 0, int w = 100, int h = 100)
{
    return {{"id", id}, {"name", "Sample " + QString::number(id)}, {"x", x}, {"y", y}, {"w", w}, {"h", h}};
}

QJsonObject layout(const QJsonArray &regions, const QJsonObject &keys = {})
{
    return {{"regions", regions}, {"keys", keys}};
}

QByteArray solid(const QByteArray &hex)
{
    return QByteArray::fromHex(hex).repeated(samplerWidth * samplerHeight);
}

Lighting settings(const QVariantMap &overrides = {}, const QVariantMap &paint = {},
                  KeyLayout layout = KeyLayout::US)
{
    QVariantMap values{{"typing", "off"}, {"fade", 400}, {"period", 1000}, {"stars", 5},
                       {"brightness", 100}, {"pattern", "screen"}, {"patternColor", "#ffffff"}};
    values.insert(overrides);
    return lighting(values, {{"background", "#102030"}, {"echoColor", "#ff0080"},
                             {"colors", paint}, {"painted", paint}}, 0, layout);
}
}

class SamplerTest final : public QObject
{
    Q_OBJECT
private slots:
    void keyboardPreset()
    {
        const auto defaults = samplerDefaults();
        QVERIFY(validSampler(QJsonObject::fromVariantMap(defaults)));
        const auto regions = defaults.value("regions").toList();
        const QStringList names{"Left", "Mid left", "Middle", "Mid right", "Right"};
        QCOMPARE(regions.size(), 5);
        for (int i = 0; i < regions.size(); ++i) {
            auto expected = area(i + 1, i * 20, 50, 20, 30);
            expected["name"] = names[i];
            QCOMPARE(QJsonObject::fromVariantMap(regions[i].toMap()), expected);
        }
        // Reference assignments use USB keyboard usages. The modifier
        // lamps occupy a different range from the ordinary key lamps.
        const QSet<int> left{4,7,8,20,22,26,27,29,30,31,32,41,43,53,57,58,59,60,224,225,226,227};
        const QSet<int> midLeft{5,6,9,10,11,12,13,14,16,17,21,23,24,25,28,33,34,35,36,37,38,44,54,61,62,63,64,65};
        const auto keys = defaults.value("keys").toMap();
        QCOMPARE(keys.size(), lamps().size());
        for (const auto &key : keyboard()) {
            const int hid = key.zone + (key.zone >= 104 ? 120 : 3);
            const int id = left.contains(hid) ? 1 : midLeft.contains(hid) ? 2 : hid >= 70 && hid <= 82 ? 4 : 3;
            QCOMPARE(keys.value(QString::fromLatin1(key.name)).toInt(), id);
        }
        for (const auto *code : {"BRIGHTNESS", "PREVIOUS", "PLAYPAUSE", "NEXT", "MUTE"})
            QCOMPARE(keys.value(code).toInt(), 5);
        const auto lights = settings();
        QVERIFY(lights.followsScreen());
        QCOMPARE(lights.regions.size(), 5);
        QCOMPARE(lights.screenBoost, 0);
        QVERIFY(!lights.screenSmooth);
        QVERIFY(lights == settings({{"sampler", defaults}}));
    }

    void schema()
    {
        const auto edge = area(65535, 98, 98, 2, 2);
        QVERIFY(validSampler(layout({edge}, {{"F1", 65535}})));
        QVERIFY(validSampler(layout({area()})));
        QVERIFY(!validSampler({}));
        QVERIFY(!validSampler(layout({})));
        QVERIFY(!validSampler(layout({area(), area()})));
        QVERIFY(!validSampler(layout({area()}, {{"UNKNOWN", 7}})));
        QVERIFY(!validSampler(layout({area()}, {{"F1", 8}})));
        QVERIFY(!validSampler(layout({area()}, {{"F1", "7"}})));
        QVERIFY(!validSampler(layout({area()}, {{"F1", 0}})));
        auto valid = layout({area()});
        for (const auto &name : valid.keys()) {
            auto bad = valid;
            bad.remove(name);
            QVERIFY(!validSampler(bad));
            bad[name] = false;
            QVERIFY(!validSampler(bad));
        }
        valid["extra"] = true;
        QVERIFY(!validSampler(valid));
        for (const auto &field : area().keys()) {
            auto bad = area();
            bad.remove(field);
            QVERIFY(!validSampler(layout({bad})));
            bad[field] = 1.5;
            QVERIFY(!validSampler(layout({bad})));
        }
        for (const auto &field : QStringList{"x", "y", "w", "h", "id"}) {
            for (const int n : {-1, 65536, 2147483647}) {
                auto bad = area();
                bad[field] = n;
                QVERIFY(!validSampler(layout({bad})));
            }
        }
        for (const auto &bad : QJsonArray{area(0), area(1, 0, 0, 1, 2), area(1, 0, 0, 2, 1),
                                          area(1, 1, 0), area(1, 0, 1), false})
            QVERIFY(!validSampler(layout({bad})));
        auto sample = area();
        for (const auto &bad : QStringList{"", " ", " Title", "Title ", "a\nb", "a\tb", QString(1, QChar::Null),
                                           QString(29, 'x')}) {
            sample["name"] = bad;
            QVERIFY(!validSampler(layout({sample})));
        }
        sample["name"] = QString(28, 'x');
        QVERIFY(validSampler(layout({sample})));
        sample["extra"] = true;
        QVERIFY(!validSampler(layout({sample})));
        QJsonArray regions;
        for (int i = 1; i <= 16; ++i)
            regions.append(area(i));
        QVERIFY(validSampler(layout(regions)));
        regions.append(area(17));
        QVERIFY(!validSampler(layout(regions)));
    }

    void settingsValidation()
    {
        QVERIFY(Lighting::builtInPattern("screen"));
        QVERIFY_THROWS_EXCEPTION(QString, settings({{"sampler", QVariantMap{}}}));
        QVERIFY_THROWS_EXCEPTION(QString, settings({{"screenSmooth", 1}}));
        for (const auto &value : QVariantList{-1, 101, 2.5, "50", false})
            QVERIFY_THROWS_EXCEPTION(QString, settings({{"screenBoost", value}}));
        // An inactive layout must not prevent a different effect from running.
        const auto fixed = settings({{"pattern", "fixed"}, {"sampler", false}});
        QVERIFY(!fixed.followsScreen());
        QVERIFY(!Effects(fixed).screen(samplerPreview(0)));
    }

    void sampleMath()
    {
        const auto map = layout({area(91, 0, 0, 50, 100), area(3, 50, 0, 50, 100), area()});
        const auto row = QByteArray::fromHex("ff0000").repeated(32) + QByteArray::fromHex("0000ff").repeated(32);
        const auto colors = sampleRegions(map, row.repeated(36), 0);
        QCOMPARE(colors.value("91").toString(), "#ff0000");
        QCOMPARE(colors.value("3").toString(), "#0000ff");
        QCOMPARE(colors.value("7").toString(), "#800080");
        QCOMPARE(sampleRegions(map, solid("ffffff"), 0).value("7").toString(), "#ffffff");
        QCOMPARE(sampleRegions(map, solid("808080"), 100).value("7").toString(), "#ffffff");
        QCOMPARE(sampleRegions(map, solid("806060"), 100).value("7").toString(), "#ff0000");
        auto corner = solid("000000");
        corner.replace(samplerBytes - 3, 3, QByteArray::fromHex("ffffff"));
        // Bottom right 2% covers 1.28 × 0.72 pixels. Only the last pixel is white.
        const auto tiny = layout({area(1, 98, 98, 2, 2)});
        QCOMPARE(sampleRegions(tiny, corner, 0).value("1").toString(), "#c7c7c7");
        QVERIFY(sampleRegions({}, corner, 0).isEmpty());
        QVERIFY(sampleRegions(map, corner.chopped(1), 0).isEmpty());
        QVERIFY(sampleRegions(map, corner + "x", 0).isEmpty());
        QVERIFY(sampleRegions(map, corner, -1).isEmpty());
        QVERIFY(sampleRegions(map, corner, 101).isEmpty());
    }

    void colorBoost()
    {
        // Synthetic region colors from G HUB 900713. Zero bypasses boost.
        const auto map = layout({area()});
        const auto color = [&](const QByteArray &rgb, int boost) {
            return sampleRegions(map, solid(rgb), boost).value("7").toString();
        };
        QCOMPARE(color("283c46", 0), "#283c46");
        QCOMPARE(color("283c46", 1), "#283d48");
        QCOMPARE(color("283c46", 25), "#1e5b7a");
        QCOMPARE(color("283c46", 50), "#0074af");
        QCOMPARE(color("283c46", 100), "#00a9ff");
        QCOMPARE(color("808080", 25), "#e0e0e0");
        QCOMPARE(color("000000", 100), "#000000");
        QCOMPARE(color("600050", 25), "#a8008c");
        QCOMPARE(color("80bf60", 25), "#6bff21");
        QCOMPARE(color("0a1432", 25), "#001557");
    }

    void previewMatchesLamps()
    {
        const auto frame = samplerPreview(0);
        QCOMPARE(frame.size(), 64 * 36 * 3);
        QCOMPARE(samplerPreview(12000), frame);
        QVERIFY(frame != samplerPreview(3000));
        const auto layout = QJsonObject::fromVariantMap(samplerDefaults());
        const auto colors = sampleRegions(layout, frame, 57);
        QCOMPARE(colors.size(), 5);
        QVERIFY(colors["1"] != colors["4"]);
        Effects effect(settings({{"screenBoost", 57}}));
        QVERIFY(effect.screen(frame));
        const auto output = effect.render(0);
        const auto keys = layout["keys"].toObject();
        for (const auto &key : lamps()) {
            const auto region = keys.value(QString::fromLatin1(key.name)).toInt();
            QCOMPARE("#" + QString::fromLatin1(output.value(key.zone).toHex()), colors.value(QString::number(region)).toString());
        }
    }

    void rightRegion()
    {
        // Change only pixels wholly inside the fifth sample. Navigation
        // remains on Mid right and fixed paint masks an individual lamp.
        Effects effect(settings({}, {{"k:PREVIOUS", "#ff00ff"}}));
        auto frame = solid("000000");
        QVERIFY(effect.screen(frame));
        for (int y = 0; y < samplerHeight; ++y)
            frame.replace((y * samplerWidth + 52) * 3, 36, QByteArray(36, char(255)));
        QVERIFY(effect.screen(frame));
        const auto output = effect.render(0);
        for (int zone : {150, 152, 153, 154})
            QCOMPARE(output.value(zone).toHex(), "efefef"); // 12 of 12.8 pixels
        QCOMPARE(output.value(155).toHex(), "ff00ff");
        QCOMPARE(output.value(69).toHex(), "000000");

        // Preserve old layouts and intentionally unlinked controls.
        auto map = samplerDefaults();
        auto keys = map.value("keys").toMap();
        keys.remove("BRIGHTNESS");
        keys.insert("NEXT", 4);
        map.insert("keys", keys);
        const auto moved = effect.withSettings(settings({{"sampler", map}}), 0).render(0);
        QCOMPARE(moved.value(150).toHex(), "102030");
        QCOMPARE(moved.value(154).toHex(), "000000");
        QCOMPARE(moved.value(155).toHex(), "efefef");
    }

    void changedFramesOnly()
    {
        Effects effect(settings());
        const auto rest = effect.render(0);
        QCOMPARE(effect.nextFrame(0), 0);
        QVERIFY(!effect.clearScreen());
        QVERIFY(!effect.screen(solid("102030")));
        QVERIFY(!effect.clearScreen());
        const auto blue = solid("0080ff");
        QVERIFY(effect.screen(blue));
        QVERIFY(!effect.screen(blue));
        QVERIFY(!effect.screen({}));
        QVERIFY(!effect.screen(blue + "x"));
        QVERIFY(!effect.screen(blue.chopped(1)));
        QCOMPARE(effect.render(1000).value(1).toHex(), "0080ff");
        QVERIFY(!effect.running());
        QCOMPARE(effect.nextFrame(1000), 0);
        QVERIFY(effect.clearScreen());
        QCOMPARE(effect.render(1001), rest);
        QVERIFY(!effect.clearScreen());
    }

    void staticSampleEdits()
    {
        Effects effect(settings({{"typing", "echo"}}));
        QVERIFY(effect.screen(solid("00ff00")));
        const auto pending = effect;
        auto next = effect.settings();
        next.fade += 100;
        QCOMPARE(pending.withSettings(next, 0).render(100).value(1).toHex(), "00ff00");
        // A later sample can arrive during the write. Apply the edit to
        // that frame on completion, never restore the worker snapshot.
        QVERIFY(effect.screen(solid("0000ff")));
        effect = effect.withSettings(next, 0);
        QCOMPARE(effect.render(200).value(1).toHex(), "0000ff");
        QCOMPARE(effect.nextFrame(200), 0);
        auto different = next;
        different.regions.first().left++;
        const auto moved = effect.withSettings(different, 0).render(300);
        QCOMPARE(moved.value(1), different.rest.value(1));
        QCOMPARE(moved.value(7).toHex(), "0000ff"); // G still samples Mid left.
        different = next;
        different.saving = true;
        auto idle = effect.withSettings(different, 0);
        QCOMPARE(idle.withSettings(next, 0).render(400), next.rest);
        QVERIFY(effect.clearScreen());
        QCOMPARE(effect.withSettings(next, 0).render(500), next.rest);
    }

    void staticColorControls()
    {
        const auto frame = solid("6080a0");
        Effects current(settings());
        QVERIFY(current.screen(frame));
        for (const auto &next : {settings({{"brightness", 48}}),
                                 settings({{"brightness", 48}, {"screenBoost", 100}}),
                                 settings({{"screenSmooth", true}, {"screenBoost", 100}}),
                                 settings()}) {
            Effects reference(next);
            QVERIFY(reference.screen(frame));
            current = current.withSettings(next, 0);
            QCOMPARE(current.render(0), reference.render(0));
            QCOMPARE(current.nextFrame(0), 0);
        }
        QCOMPARE(current.render(0).value(1).toHex(), "6080a0");

        // The latest input still matters when the displayed colors were
        // identical at a very low brightness.
        current = current.withSettings(settings({{"brightness", 1}}), 0);
        QVERIFY(!current.screen(solid("607fa0")));
        current = current.withSettings(settings(), 0);
        QCOMPARE(current.render(0).value(1).toHex(), "607fa0");
        current = current.withSettings(settings({{"brightness", 0}}), 0);
        current = current.withSettings(settings(), 0);
        QCOMPARE(current.render(0), current.settings().rest);
    }

    void staticRegionEdits()
    {
        const auto top = area(7, 0, 0, 100, 50), bottom = area(9, 0, 50, 100, 50);
        const auto map = [&](QJsonArray regions, QJsonObject keys, QVariantMap paint = {}) {
            return settings({{"sampler", layout(regions, keys).toVariantMap()}}, paint);
        };
        const auto image = solid("ff0000").first(samplerBytes / 2) + solid("00ff00").last(samplerBytes / 2);
        Effects current(map({top, bottom}, {{"A", 7}, {"D", 9}}));
        QVERIFY(current.screen(image));
        const auto next = map({bottom, top}, {{"A", 9}, {"D", 7}, {"S", 7}}, {{"k:S", "#ff00ff"}});
        current = current.withSettings(next, 0);
        const auto remapped = current.render(0);
        QCOMPARE(remapped.value(1).toHex(), "00ff00");
        QCOMPARE(remapped.value(4).toHex(), "ff0000");
        QCOMPARE(remapped.value(19).toHex(), "ff00ff");

        // Masking the last lamp discards this region's aggregate. A new
        // assignment must wait for video, without blanking other regions.
        current = current.withSettings(map({top, bottom}, {{"A", 9}, {"D", 7}}, {{"k:D", "#123456"}}), 0);
        current = current.withSettings(next, 0);
        const auto masked = current.render(0);
        QCOMPARE(masked.value(4), next.rest.value(4));
        QCOMPARE(masked.value(1).toHex(), "00ff00");
        QVERIFY(current.screen(image));
        QCOMPARE(current.render(0), remapped);
        QVERIFY(current.clearScreen());
        QCOMPARE(current.render(0), next.rest);
    }

    void visualizerPreview()
    {
        auto values = visualDefaults();
        values["pattern"] = "audio";
        values["vizAuto"] = false;
        int previous = 0;
        for (int gain : {100, 50, 20}) {
            values["vizManual"] = gain;
            Effects effect(settings(values));
            const auto rest = effect.render(0);
            int lit = 0, frames = 0;
            for (int elapsed = 0; elapsed < 3000; elapsed += 33) {
                effect.audio(Spectrum::preview(elapsed));
                const auto frame = effect.render(elapsed);
                if (elapsed < 300) continue; // Let the smoothing filter settle.
                QVERIFY(frame != rest);
                ++frames;
                lit += frame.value(46) != rest.value(46);
            }
            // Fixed input lets the preview demonstrate the sensitivity change.
            QVERIFY(lit > previous && lit < frames);
            previous = lit;
        }
        values["vizBass"] = values["vizTreble"] = 100;
        Effects muted(settings(values));
        QVERIFY(!muted.audio(Spectrum::preview(500)));
    }
    void visualizerLayout()
    {
        auto values = visualDefaults();
        values["pattern"] = "audio";
        values["vizSmooth"] = false;
        values["vizFixed"] = "#336699";
        for (const auto layout : {KeyLayout::US, KeyLayout::International}) {
            const auto config = [&] { return settings(values, {}, layout); };
            values["vizMode"] = "fixed";
            auto fields = config().visual->activeFields();
            QVERIFY(fields.contains("vizFixed") && !fields.contains("vizLow"));
            QVERIFY(fields.contains("vizAuto") && !fields.contains("vizManual"));
            QVERIFY(!fields.contains("vizSmooth") && !fields.contains("vizPeak"));
            Effects effect(config());
            const bool international = layout == KeyLayout::International;
            Bands bands{};
            bands[international ? 7 : 6] = 100;
            QVERIFY(effect.audio(bands));
            QCOMPARE(effect.render(0).value(46).toHex(), "000000");
            bands = {};
            bands[international ? 6 : 7] = 100;
            QVERIFY(effect.audio(bands));
            QCOMPARE(effect.render(0).value(46).toHex(), "336699");
            values["vizMode"] = "gradient";
            fields = config().visual->activeFields();
            QVERIFY(!fields.contains("vizFixed") && !fields.contains("vizHigh"));
            effect = effect.withSettings(config(), 0);
            QCOMPARE(effect.render(0).value(46).toHex(), international ? "00ff00" : "007f7f");
            values["vizMode"] = "reactive";
            effect = effect.withSettings(config(), 0);
            QCOMPARE(effect.render(0).value(46).toHex(), "ff0000");
        }
        values["vizAuto"] = false;
        values["vizPeaks"] = true;
        values["vizBass"] = 0;
        const auto fields = settings(values).visual->activeFields();
        QVERIFY(fields.contains("vizLow") && fields.contains("vizHigh") && !fields.contains("vizFixed"));
        QVERIFY(fields.contains("vizManual") && !fields.contains("vizAuto"));
        QVERIFY(fields.contains("vizThreshold") && fields.contains("vizPeak") && !fields.contains("vizBass"));

        // If only this key is visible, use its real column when deciding
        // whether to open a playback monitor in the first place.
        QVariantMap mask;
        for (const auto &key : lamps())
            if (key.zone != 46)
                mask.insert("k:" + QString::fromLatin1(key.name), "#112233");
        values["vizPeaks"] = false;
        values["vizMode"] = "gradient";
        values["vizBase"] = "#00ff00";
        QVERIFY(settings(values, mask, KeyLayout::US).followsAudio());
        QVERIFY(!settings(values, mask, KeyLayout::International).followsAudio());
    }
    void visualizerDemand()
    {
        auto values = visualDefaults();
        values["pattern"] = "audio";
        const auto visible = [&](const QVariantMap &paint = {}) { return settings(values, paint).followsAudio(); };
        QVERIFY(visible());
        values["vizBass"] = 100;
        QVERIFY(visible());
        QVariantMap mask;
        for (const auto &key : lamps())
            if (key.band >= 3)
                mask.insert("k:" + QString::fromLatin1(key.name), "#ffeedd");
        QVERIFY(!visible(mask));
        mask.remove("k:MUTE");
        QVERIFY(visible(mask));
        values["vizTreble"] = 100;
        QVERIFY(!visible());
        values["vizBass"] = 99;
        QVERIFY(visible(mask));

        // Only the colors that can reach unpainted lamps create demand.
        values["vizLow"] = values["vizBase"];
        QVERIFY(visible());
        values["vizFixed"] = values["vizBase"];
        QVERIFY(!visible());
        values["vizMode"] = "reactive";
        QVERIFY(visible());
        values["vizHigh"] = values["vizBase"];
        QVERIFY(!visible());
        values["vizPeaks"] = true;
        QVERIFY(visible());
        values["vizMode"] = "gradient";
        values["vizThreshold"] = 0;
        values["vizPeak"] = values["vizBase"];
        QVERIFY(!visible());
        values["vizPeaks"] = false;
        QVERIFY(visible());
        values["brightness"] = 0;
        QVERIFY(!visible());
    }

    void mediaBands()
    {
        auto values = visualDefaults();
        values["pattern"] = "audio";
        values["vizSmooth"] = false;
        values["vizMode"] = "gradient";
        values["vizBase"] = "#112233";
        Effects effect(settings(values));
        Spectrum analyzer;
        for (const auto bin : {192, 236}) {
            // Stereo at 48 kHz. Both tones fall exactly on FFT bins.
            std::array<float, 4096> samples;
            for (int i = 0; i < 2048; ++i)
                samples[2*i] = samples[2*i+1] = .1f * std::sin(2 * std::numbers::pi * bin * i / 2048);
            const auto measured = analyzer.append(QByteArray(reinterpret_cast<const char *>(samples.data()),
                                                             sizeof(samples)));
            QVERIFY(measured);
            const bool lower = bin == 192;
            QVERIFY((*measured)[lower ? 9 : 10] > 55);
            QVERIFY((*measured)[lower ? 10 : 9] < .01f);
            QVERIFY(effect.audio(*measured));
            const auto output = effect.render(0);
            QCOMPARE(output.value(152).toHex(), lower ? "4d00ff" : "112233"); // play/pause
            QCOMPARE(output.value(153).toHex(), lower ? "4d00ff" : "112233"); // mute
            QCOMPARE(output.value(155).toHex(), lower ? "112233" : "8a00ff"); // previous
            QCOMPARE(output.value(154).toHex(), lower ? "112233" : "ff0000"); // next wraps at 27
            QCOMPARE(output.value(150).toHex(), "112233");
            QCOMPARE(output.value(69).toHex(), "112233");
        }
    }

    void smoothing()
    {
        Effects effect(settings({{"screenSmooth", true}}));
        QVERIFY(effect.screen(solid("000000")));
        QCOMPARE(effect.render(0).value(1).toHex(), "000000");
        QVERIFY(effect.screen(solid("ffffff")));
        QCOMPARE(effect.render(1).value(1).toHex(), "808080");
        QCOMPARE(effect.render(500).value(1).toHex(), "808080");
        QCOMPARE(effect.nextFrame(500), 0);
        for (int i = 0; i < 10; ++i)
            effect.screen(solid("010101"));
        QVERIFY(!effect.screen(solid("010101")));
        QCOMPARE(effect.render(501).value(1).toHex(), "010101");
        QVERIFY(effect.clearScreen());
        QVERIFY(effect.screen(solid("ffffff")));
        QCOMPARE(effect.render(502).value(1).toHex(), "ffffff");
    }

    void smoothingBeforeBoost()
    {
        Effects effect(settings({{"screenSmooth", true}, {"screenBoost", 25}}));
        const auto dark = solid("000000");
        QVERIFY(effect.screen(dark));
        QVERIFY(effect.screen(solid("784806")));
        QCOMPARE(effect.render(1).value(1).toHex(), "693c00");
        auto next = effect.settings();
        next.fade += 100;
        effect = effect.withSettings(next, 1);
        QVERIFY(effect.screen(dark));
        QCOMPARE(effect.render(2).value(1).toHex(), "462800");
        QVERIFY(effect.screen(dark));
        QCOMPARE(effect.render(3).value(1).toHex(), "231400");
        QVERIFY(effect.screen(dark));
        QCOMPARE(effect.render(4).value(1).toHex(), "000000");
        QVERIFY(!effect.screen(dark));

        // A changed control immediately reuses the last sample, even if
        // the display goes still in the middle of a transition.
        QVERIFY(effect.screen(solid("784806")));
        next.screenBoost = 0;
        effect = effect.withSettings(next, 5);
        QCOMPARE(effect.render(5).value(1).toHex(), "784806");
        QVERIFY(!effect.screen(solid("784806")));
    }

    void maskingAndPower()
    {
        const auto map = layout({area()}, {{"A", 7}, {"D", 7}});
        const QVariantMap config{{"sampler", map.toVariantMap()}, {"brightness", 50}};
        const auto lights = settings(config, {{"k:A", "#0080ff"}});
        Effects effect(lights);
        QVERIFY(effect.screen(solid("ff0000")));
        const auto frame = effect.render(0);
        QCOMPARE(frame.value(1).toHex(), "004080"); // painted A
        QCOMPARE(frame.value(4).toHex(), "800000"); // assigned D
        QCOMPARE(frame.value(19).toHex(), "081018"); // unassigned S
        QVERIFY(!settings(config, {{"k:A", "#ffffff"}, {"k:D", "#ffffff"}}).followsScreen());
        QVERIFY(!settings({{"sampler", layout({area()}).toVariantMap()}}).followsScreen());
        QVERIFY(!settings({{"brightness", 0}}).followsScreen());
        auto saving = lights;
        saving.saving = true;
        QVERIFY(!saving.followsScreen());
        Effects idle(saving);
        QVERIFY(!idle.screen(solid("ffffff")));
        QCOMPARE(idle.render(0), lights.rest);
    }

    void overlays()
    {
        Effects effect(settings({{"typing", "echo"}}));
        QVERIFY(effect.screen(solid("00ff00")));
        cs::Match game;
        game.connected = true;
        game.team = cs::Team::ct;
        QCOMPARE(effect.render(0, game).value(1).toHex(), "0000ff");
        QCOMPARE(effect.nextFrame(0, true), 0);
        QVERIFY(effect.keyEvent(KEY_A, 1, 100));
        QCOMPARE(effect.render(100, game).value(1).toHex(), "ff0080");
        QCOMPARE(effect.nextFrame(100, true), 0);
        QCOMPARE(effect.render(100).value(1).toHex(), "ff0080");
        QCOMPARE(effect.nextFrame(100), 0);
        QVERIFY(effect.keyEvent(KEY_A, 0, 100));
        QCOMPARE(effect.nextFrame(100, true), 133);
        QCOMPARE(effect.render(500, game).value(1).toHex(), "0000ff");
        QCOMPARE(effect.render(501).value(1).toHex(), "00ff00");
        effect.damage(600);
        QVERIFY(effect.render(1340).value(1).toHex() != "00ff00");
        QCOMPARE(effect.render(600 + damageDuration).value(1).toHex(), "00ff00");
        QCOMPARE(effect.nextFrame(600 + damageDuration), 0);
    }
};

QTEST_APPLESS_MAIN(SamplerTest)
#include "sampler.moc"
