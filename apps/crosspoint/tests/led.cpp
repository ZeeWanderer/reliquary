#include <QCoreApplication>
#include <QDateTime>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkProxy>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTest>
#include <QWebSocket>
#include <QWebSocketHandshakeOptions>
#include <QWebSocketServer>
#include <functional>
#include <linux/input-event-codes.h>
#include <memory>
#include <variant>

import crosspoint.ledwire;
import crosspoint.effects;
import crosspoint.feed;

using namespace crosspoint;
extern "C" QObject *crosspointLedV2(quint16, const std::function<void(const game::SdkLights &)> &,
                                    std::function<void(bool)> &, QByteArray &);

namespace
{
// Independent wire fixtures for the desktop runtime. The envelope and
// session vary with each connection. The lighting commands are fixed.
QByteArray field(int tag, const QByteArray &value)
{
    QByteArray out(1, char(tag * 8 + 2));
    auto size = value.size();
    while (size >= 128) {
        out += char(128 | (size & 127));
        size >>= 7;
    }
    return out + char(size) + value;
}

QByteArray request(const QByteArray &route, const QByteArray &type, const QByteArray &data)
{
    return field(1, "seq") + QByteArray::fromHex("1002") + field(3, "/api/v1/" + route)
           + field(6, field(1, "type.googleapis.com/logi.protocol." + type) + field(2, data));
}
const auto registration = request("integration/register", "integrations.SDKIntegration",
                                  field(1, "client.exe") + field(3, "Sample"));
const auto activation = request("integration/activate", "integrations.InstanceInfo",
                                field(1, "a") + QByteArray::fromHex("2001"));
const auto global = QByteArray::fromHex("12210802221d0a0301020312160a140d0000803f150000003f1d0000803e250000803f");
const auto key = QByteArray::fromHex("122208023a1e0801121a0a160a140d0000803e150000003f1d0000403f250000803f1004");
const auto save = QByteArray::fromHex("1209080212050801120103");
const auto restore = QByteArray::fromHex("1209080212050802120103");
const auto restoreA = QByteArray::fromHex("120e08021a0a0802120608021202101e");

QByteArray regionalImage(bool us, bool international)
{
    // Distinct positions of the backslash lamp on the 21 by 6 raster.
    const auto words = QByteArray(55, 0) + (us ? QByteArray::fromHex("ff03") : QByteArray(1, 0))
                     + QByteArray(19, 0) + (international ? QByteArray::fromHex("ff05") : QByteArray(1, 0))
                     + QByteArray(50, 0);
    return field(2, QByteArray::fromHex("0802") + field(6, field(2, words)));
}

QByteArray session(const QByteArray &answer)
{
    return answer.right(20).startsWith(QByteArray::fromHex("1a10")) ? answer.right(18).left(16) : QByteArray{};
}
QByteArray batch(const QByteArray &instance, const QByteArray &commands)
{
    const auto info = field(1, "a") + field(3, instance) + QByteArray::fromHex("2001");
    return request("lighting/master_message_update", "lighting.api.MasterUpdateMessage", field(1, info) + commands);
}
}

class LedTest : public QObject
{
    Q_OBJECT
private slots:
    void commands()
    {
        led::Client client;
        QVERIFY(client.receive(activation).isEmpty());
        QVERIFY(client.receive(registration).contains(field(1, "seq")));
        const auto id = session(client.receive(activation));
        QCOMPARE(id.size(), 16);
        QVERIFY(client.active());
        QVERIFY(client.receive(batch("other", global)).isEmpty());
        QVERIFY(!client.lights().connected);
        QVERIFY(!client.receive(batch(id, global + key)).isEmpty());
        const auto first = client.lights();
        QCOMPARE(first.colors.value(KEY_ESC).toHex(), "ff8040");
        QCOMPARE(first.colors.value(KEY_A).toHex(), "4080bf");
        QCOMPARE(first.colors.value(game::SdkLights::global).toHex(), "ff8040");
        auto single = global;
        single.replace(QByteArray::fromHex("010203"), QByteArray::fromHex("010201"));
        QVERIFY(!client.receive(batch(id, single)).isEmpty());
        QCOMPARE(client.lights(), first);
        QVERIFY(!client.receive(batch(id, save + global)).isEmpty());
        QVERIFY(!client.receive(batch(id, restore)).isEmpty());
        QCOMPARE(client.lights(), first);

        const auto scan = QByteArray::fromHex("123408023a300802121a0a160a140dcdcccc3d15cdcc4c3e1d9a99993e250000803f101e"
                                             "12100a0c0a0a150000803f250000803f1011120e08021a0a0801120608021202101e");
        QVERIFY(!client.receive(batch(id, scan)).isEmpty());
        QCOMPARE(client.lights().colors.value(KEY_W).toHex(), "00ff00");
        const auto savedA = client.lights().colors.value(KEY_A);
        QCOMPARE(savedA.toHex(), "1a334d");
        const auto image = QByteArray::fromHex("1296010802329101128601cc81818101ffd5eee50c")
                           + QByteArray(124, 0) + QByteArray::fromHex("1a0608021202101e");
        QVERIFY(!client.receive(batch(id, image)).isEmpty());
        QCOMPARE(client.lights().colors.value(KEY_ESC).toHex(), "402010");
        QCOMPARE(client.lights().colors.value(KEY_F1).toHex(), "aabbcc");
        QCOMPARE(client.lights().colors.value(KEY_W).toHex(), "00ff00");
        QCOMPARE(client.lights().colors.value(KEY_A), savedA);
        QVERIFY(!client.receive(batch(id, global + restoreA)).isEmpty());
        QCOMPARE(client.lights().colors.value(KEY_A), savedA);
        QCOMPARE(client.lights().colors.value(game::SdkLights::global).toHex(), "ff8040");

        Lighting settings;
        settings.brightness = 50;
        const auto frame = gameFrame(settings, client.lights(), 0);
        QCOMPARE(frame.value(38).toHex(), "804020");
        QCOMPARE(nextFlash(settings, client.lights(), 0), 0);
        settings.saving = true;
        QCOMPARE(gameFrame(settings, client.lights(), 0), background(settings, 0));
    }

    void globalAndBitmap()
    {
        led::Client client;
        QVERIFY(!client.receive(registration).isEmpty());
        const auto id = session(client.receive(activation));
        // Opaque black across the entire keyboard, excluding A by scan code.
        const auto pixels = QByteArray::fromHex("ff01").repeated(126);
        const auto exclude = QByteArray::fromHex("1a0608021202101e");
        const auto image = field(2, QByteArray::fromHex("0802") + field(6, field(2, pixels) + exclude));
        Lighting lights;
        lights.brightness = 50;
        lights.pattern = "wave";
        lights.period = 1000;
        for (const auto &lamp : lamps())
            lights.rest.insert(lamp.zone, QByteArray(3, 0));
        Effects wave(lights);
        // A per-key restore can uncover one moving key while the global
        // color still covers all the media buttons.
        QVERIFY(!client.receive(batch(id, global + restoreA)).isEmpty());
        QVERIFY(!client.lights().colors.contains(KEY_A));
        const auto underlying = background(lights, 250);
        const auto uncovered = wave.render(250, client.lights());
        QCOMPARE(uncovered.value(1), underlying.value(1));
        QCOMPARE(uncovered.value(153).toHex(), "804020");
        QCOMPARE(wave.nextFrame(250, client.lights()), 283);
        QVERIFY(!client.receive(batch(id, restore)).isEmpty());
        QVERIFY(!client.lights().connected);

        QVERIFY(!client.receive(batch(id, key + image + save)).isEmpty());
        const auto partial = client.lights();
        QVERIFY(!partial.colors.contains(game::SdkLights::global));
        QCOMPARE(partial.colors.value(KEY_LEFTALT).toHex(), "000000");
        QCOMPARE(partial.colors.value(KEY_A).toHex(), "4080bf");
        const auto first = wave.render(250, partial);
        QCOMPARE(wave.nextFrame(250, partial), 283);
        for (int zone : {150, 152, 153, 154, 155}) {
            QVERIFY(underlying.contains(zone));
            QCOMPARE(first.value(zone), underlying.value(zone));
        }

        // A later bitmap leaves the global color on all five controls.
        // Restoring a keyboard-only snapshot revokes that color.
        QVERIFY(!client.receive(batch(id, global + image)).isEmpty());
        const auto full = client.lights();
        QCOMPARE(full.colors.value(game::SdkLights::global).toHex(), "ff8040");
        const auto frame = wave.render(250, full);
        QCOMPARE(frame.value(1).toHex(), "804020");
        QCOMPARE(frame.value(106).toHex(), "000000");
        for (int zone : {150, 152, 153, 154, 155})
            QCOMPARE(frame.value(zone).toHex(), "804020");
        QCOMPARE(wave.nextFrame(250, full), 0);
        QVERIFY(!client.receive(batch(id, restore)).isEmpty());
        QCOMPARE(client.lights(), partial);
        QCOMPARE(wave.render(250, client.lights()), first);
        QVERIFY(!client.receive(batch(id, global + save + image + restore)).isEmpty());
        QCOMPARE(client.lights().colors.value(game::SdkLights::global).toHex(), "ff8040");
        QCOMPARE(client.lights().colors.value(KEY_LEFTALT).toHex(), "ff8040");
    }

    void regionalBitmap()
    {
        led::Client client;
        QVERIFY(!client.receive(registration).isEmpty());
        const auto id = session(client.receive(activation));
        QVERIFY(!client.receive(batch(id, regionalImage(true, true))).isEmpty());
        auto lights = Lighting{};
        QCOMPARE(gameFrame(lights, client.lights(), 0).value(46).toHex(), "010000");
        lights.layout = KeyLayout::International;
        QCOMPARE(gameFrame(lights, client.lights(), 0).value(46).toHex(), "020000");
    }

    void regionalTakeover()
    {
        led::Client client;
        QVERIFY(!client.receive(registration).isEmpty());
        const auto id = session(client.receive(activation));
        Lighting lights;
        lights.pattern = "screen";
        lights.rest.insert(46, QByteArray(3, 0));
        lights.regions.append({1, 0, 0, 100 * samplerWidth, 100 * samplerHeight, {46}});
        const auto blue = QByteArray::fromHex("0080ff");
        for (auto layout : {KeyLayout::US, KeyLayout::International}) {
            lights.layout = layout;
            const bool us = layout == KeyLayout::US;
            Effects screen(lights);
            QVERIFY(screen.screen(blue.repeated(samplerWidth * samplerHeight)));
            client.clearColors();
            QVERIFY(!client.receive(batch(id, regionalImage(!us, us) + save)).isEmpty());
            QVERIFY(client.lights().connected);
            QVERIFY(!lights.hasGameColors(client.lights()));
            QCOMPARE(screen.render(0, client.lights()).value(46), blue);
            QVERIFY(!client.receive(batch(id, regionalImage(us, !us))).isEmpty());
            QVERIFY(lights.hasGameColors(client.lights()));
            QCOMPARE(screen.render(1, client.lights()).value(46).toHex(), us ? "010000" : "020000");
            QVERIFY(!client.receive(batch(id, restore)).isEmpty());
            QVERIFY(!lights.hasGameColors(client.lights()));
        }
    }

    void transparentBitmap()
    {
        led::Client client;
        QVERIFY(!client.receive(registration).isEmpty());
        const auto id = session(client.receive(activation));
        const auto bitmap = [](const QByteArray &words, const QByteArray &excluded = {}) {
            return field(2, QByteArray::fromHex("0802") + field(6, field(2, words) + excluded));
        };
        // Packed BGRA 0x0000ff00 is transparent red. Neither an empty
        // pixel nor one carrying unused RGB may take over the background.
        const auto transparent = bitmap(QByteArray::fromHex("80fe03") + QByteArray(125, 0));
        QVERIFY(!client.receive(batch(id, transparent)).isEmpty());
        QVERIFY(!client.lights().connected);
        QVERIFY(client.lights().colors.isEmpty());

        // Escape is opaque black, F1 is red, and A has an explicit
        // exclusion even though its pixel is opaque black.
        auto pixels = QByteArray::fromHex("ff0181fe03") + QByteArray(62, 0)
                      + QByteArray::fromHex("ff01") + QByteArray(61, 0);
        const auto image = bitmap(pixels, QByteArray::fromHex("1a0608021202101e"));
        QVERIFY(!client.receive(batch(id, key + image + transparent)).isEmpty());
        const auto layer = client.lights();
        QCOMPARE(layer.colors.size(), 3);
        QCOMPARE(layer.colors.value(KEY_ESC).toHex(), "000000");
        QCOMPARE(layer.colors.value(KEY_F1).toHex(), "ff0000");
        QCOMPARE(layer.colors.value(KEY_A).toHex(), "4080bf");

        Lighting lights;
        lights.pattern = "wave";
        lights.period = 1000;
        for (const auto &lamp : lamps())
            lights.rest.insert(lamp.zone, QByteArray(3, 0));
        Effects wave(lights);
        const auto first = wave.render(0, layer);
        QCOMPARE(wave.nextFrame(0, layer), 33);
        const auto next = wave.render(250, layer);
        QCOMPARE(first.value(38).toHex(), "000000"); // Escape
        QCOMPARE(next.value(38), first.value(38));
        QVERIFY(first.value(23) != next.value(23)); // W

        // A short final bitmap must still invalidate the entire batch.
        pixels.chop(1);
        QVERIFY(client.receive(batch(id, global + bitmap(pixels))).isEmpty());
        QCOMPARE(client.lights(), layer);
    }

    void partialOverlay()
    {
        led::Client client;
        QVERIFY(!client.receive(registration).isEmpty());
        const auto id = session(client.receive(activation));
        QVERIFY(!client.receive(batch(id, key)).isEmpty());
        const game::Report partial = client.lights();
        const auto color = QByteArray::fromHex("4080bf");

        Lighting lights;
        lights.pattern = "wave";
        lights.period = 1000;
        lights.mode = "echo";
        lights.accent = QByteArray::fromHex("00ffff");
        for (const auto &lamp : lamps())
            lights.rest.insert(lamp.zone, QByteArray(3, 0));
        Effects wave(lights);
        const auto first = wave.render(0, partial);
        QCOMPARE(first.value(1), color); // A
        QCOMPARE(wave.nextFrame(0, partial), 33);
        const auto second = wave.render(250, partial);
        QCOMPARE(second.value(1), color);
        QVERIFY(first.value(38) != second.value(38)); // Escape keeps moving without another SDK packet.
        QVERIFY(wave.keyEvent(KEY_A, 1, 250));
        QCOMPARE(wave.render(250, partial).value(1), lights.accent);
        QVERIFY(wave.keyEvent(KEY_A, 0, 250));

        QVERIFY(!client.receive(batch(id, global)).isEmpty());
        const game::Report full = client.lights();
        QCOMPARE(wave.nextFrame(250, full), 283); // Only the Echo fade remains.
        const auto end = 250 + lights.fade;
        QCOMPARE(wave.render(end, full).value(1).toHex(), "ff8040");
        QCOMPARE(wave.nextFrame(end, full), 0);
        QVERIFY(!client.receive(batch(id, restore)).isEmpty());
        QVERIFY(!client.lights().connected);
        QCOMPARE(wave.render(end, client.lights()), background(lights, end));
        QCOMPARE(wave.nextFrame(end, client.lights()), end + 33);

        lights.pattern = "starlight";
        lights.starZones = {1, 38};
        lights.secondary = QByteArray::fromHex("ffff00");
        Effects stars(lights), reference(lights);
        bool lit = false;
        for (int t = 0; t < 7000; t += 33) {
            const auto base = reference.render(t);
            const auto shown = stars.render(t, partial);
            QCOMPARE(shown.value(1), color);
            QCOMPARE(shown.value(38), base.value(38));
            QCOMPARE(stars.nextFrame(t, partial), reference.nextFrame(t));
            lit |= shown.value(38) != lights.rest.value(38);
        }
        QVERIFY(lit);
        QCOMPARE(stars.render(7000, full).value(38).toHex(), "ff8040");
        QCOMPARE(stars.nextFrame(7000, full), 0);
    }

    void keyMapping()
    {
        led::Client client;
        QVERIFY(!client.receive(registration).isEmpty());
        const auto id = session(client.receive(activation));
        const auto paint = [&](const QByteArray &kind, const QByteArray &code) {
            const auto color = field(1, QByteArray::fromHex("0d0000803f"));
            const auto group = kind + field(2, field(1, color) + code);
            const auto item = field(2, QByteArray::fromHex("0802") + field(7, group));
            return client.receive(batch(id, item));
        };
        QVERIFY(!paint(QByteArray::fromHex("0801"), QByteArray::fromHex("1059")).isEmpty()); // keypad 1
        QVERIFY(!client.lights().connected);
        QVERIFY(!paint(QByteArray::fromHex("0802"), QByteArray::fromHex("10c502")).isEmpty());
        QCOMPARE(client.lights().colors.value(KEY_PAUSE).toHex(), "ff0000");
        QVERIFY(!paint(QByteArray::fromHex("0802"), QByteArray::fromHex("10c802")).isEmpty());
        QCOMPARE(client.lights().colors.value(KEY_UP).toHex(), "ff0000");
        QCOMPARE(client.lights().colors.size(), 2);
    }

    void raceTelemetry()
    {
        led::Client client;
        QVERIFY(!client.receive(registration).isEmpty());
        const auto id = session(client.receive(activation));
        // The racing applet can split one update across messages. The
        // number pad and empty cells in its map have no LEDs on the TKL.
        const auto paint = [](const char *channel, const char *scan) {
            return field(2, field(1, field(1, QByteArray::fromHex(channel))) + QByteArray::fromHex(scan));
        };
        const auto send = [&](const QByteArray &cells) {
            const auto set = field(7, QByteArray::fromHex("0802") + cells);
            return client.receive(batch(id, field(2, QByteArray::fromHex("0802") + set)));
        };
        const auto green = "150000803f250000803f";
        const auto red = "0d0000803f250000803f";
        QVERIFY(!send(paint(green, "1045") + paint(red, "109c02") + paint(red, "")).isEmpty());
        QVERIFY(!client.lights().connected);
        QVERIFY(!send(paint(green, "101e") + paint(red, "10d102")).isEmpty());
        QVERIFY(!send(paint(green, "10d302") + paint(green, "10b502")).isEmpty());
        const auto &colors = client.lights().colors;
        QCOMPARE(colors.size(), 3);
        QCOMPARE(colors.value(KEY_A).toHex(), "00ff00");
        QCOMPARE(colors.value(KEY_PAGEDOWN).toHex(), "ff0000");
        QCOMPARE(colors.value(KEY_DELETE).toHex(), "00ff00");

        // Damage saves each target separately, interleaves pedal updates
        // with red and black frames, then restores the pre-impact layer.
        const auto before = colors;
        const auto command = [](int tag, const QByteArray &value) {
            return field(2, QByteArray::fromHex("0802") + field(tag, value));
        };
        const auto state = [&](char operation) {
            QByteArray commands;
            for (char type : {1, 2, 3})
                commands += command(2, QByteArray(1, 8) + operation + field(2, QByteArray(1, type)));
            return commands;
        };
        const auto frame = [&](const char *channel) {
            QByteArray commands;
            for (char type : {1, 2, 3})
                commands += command(4, field(1, QByteArray(1, type)) + field(2, field(1, QByteArray::fromHex(channel))));
            return commands;
        };
        const auto black = frame("250000803f");
        const auto impact = frame(red);
        QVERIFY(!client.receive(batch(id, state(1) + black + black)).isEmpty());
        QCOMPARE(colors.value(KEY_A).toHex(), "000000");
        QVERIFY(!client.receive(batch(id, black + impact + impact)).isEmpty());
        QCOMPARE(colors.value(KEY_A).toHex(), "ff0000");
        QCOMPARE(colors.value(KEY_DELETE).toHex(), "ff0000");
        QVERIFY(!send(paint(green, "10d102")).isEmpty());
        QCOMPARE(colors.value(KEY_PAGEDOWN).toHex(), "00ff00");
        QVERIFY(!client.receive(batch(id, impact + state(2))).isEmpty());
        QCOMPARE(colors, before);
    }

    void invalidBatch()
    {
        led::Client client;
        QVERIFY(!client.receive(registration).isEmpty());
        const auto id = session(client.receive(activation));
        const auto valid = batch(id, global);
        for (int i = 0; i < valid.size(); ++i)
            QVERIFY(client.receive(valid.left(i)).isEmpty());
        auto nan = global;
        nan.replace(QByteArray::fromHex("0000803f"), QByteArray::fromHex("0000c07f"));
        QVERIFY(client.receive(batch(id, key + nan)).isEmpty());
        QVERIFY(client.receive(batch(id, key + QByteArray::fromHex("120708023203120180"))).isEmpty());
        QVERIFY(client.receive(batch(id, key + QByteArray::fromHex("120708023203120100"))).isEmpty());
        QVERIFY(client.receive(batch(id, key + QByteArray::fromHex("12020802"))).isEmpty());
        QVERIFY(client.receive(QByteArray(65537, 0)).isEmpty());
        QVERIFY(!client.lights().connected);
    }

    void listener()
    {
        QList<game::SdkLights> layers;
        std::function<void(bool)> focus;
        QByteArray resume;
        std::unique_ptr<QObject> owner(crosspointLedV2(0, [&](const auto &s) { layers.append(s); }, focus, resume));
        auto *server = qobject_cast<QWebSocketServer *>(owner.get());
        QVERIFY(server);
        const QUrl address(QStringLiteral("ws://127.0.0.1:%1/").arg(server->serverPort()));
        QWebSocketHandshakeOptions options;
        options.setSubprotocols({"protobuf"});
        QWebSocket browser(QStringLiteral("https://example.invalid"));
        QSignalSpy rejected(&browser, &QWebSocket::disconnected);
        browser.open(address, options);
        QTRY_VERIFY(!rejected.isEmpty());
        QWebSocket socket;
        QSignalSpy replies(&socket, &QWebSocket::binaryMessageReceived);
        socket.open(address, options);
        QTRY_VERIFY(socket.isValid());
        socket.sendBinaryMessage(registration);
        socket.sendBinaryMessage(activation);
        QTRY_COMPARE(replies.size(), 2);
        const auto id = session(replies.last().first().toByteArray());
        QCOMPARE(id.size(), 16);
        socket.sendBinaryMessage(batch(id, global));
        QTRY_COMPARE(replies.size(), 3);
        QVERIFY(layers.isEmpty());
        focus(true);
        socket.sendBinaryMessage(batch(id, global));
        socket.sendBinaryMessage(batch(id, global));
        QTRY_COMPARE(replies.size(), 5);
        QCOMPARE(layers.size(), 1);
        QVERIFY(layers.last().connected);
        focus(false);
        socket.sendBinaryMessage(batch(id, key));
        QTRY_COMPARE(replies.size(), 6);
        QCOMPARE(layers.size(), 1);
        focus(true);
        socket.sendBinaryMessage(batch(id, key));
        QTRY_COMPARE(layers.size(), 2);
        QVERIFY(!layers.last().colors.contains(KEY_ESC));
        socket.sendBinaryMessage(batch(id, restore));
        QTRY_COMPARE(layers.size(), 3);
        QVERIFY(!layers.last().connected);
        socket.sendBinaryMessage(batch(id, key));
        QTRY_COMPARE(layers.size(), 4);
        QWebSocket bad;
        bad.open(address, options);
        QTRY_VERIFY(bad.isValid());
        bad.sendBinaryMessage(activation);
        QTRY_VERIFY(!bad.isValid());
        QVERIFY(socket.isValid());
        QCOMPARE(layers.size(), 4);
        QWebSocket replacement;
        QSignalSpy next(&replacement, &QWebSocket::binaryMessageReceived);
        replacement.open(address, options);
        QTRY_VERIFY(replacement.isValid());
        replacement.sendBinaryMessage(registration);
        replacement.sendBinaryMessage(activation);
        QTRY_COMPARE(next.size(), 2);
        QTRY_VERIFY(!socket.isValid());
        QTRY_COMPARE(layers.size(), 5);
        QVERIFY(!layers.last().connected);
        const auto latest = session(next.last().first().toByteArray());
        replacement.sendBinaryMessage(batch(latest, global));
        QTRY_COMPARE(layers.size(), 6);
        replacement.abort();
        QTRY_COMPARE(layers.size(), 7);
        QVERIFY(!layers.last().connected);
        QWebSocket reconnected;
        reconnected.open(address, options);
        QTRY_VERIFY(reconnected.isValid());
        reconnected.sendBinaryMessage(batch(id, key));
        QTRY_VERIFY(!reconnected.isValid());
        QCOMPARE(layers.size(), 7);
        reconnected.open(address, options);
        QTRY_VERIFY(reconnected.isValid());
        reconnected.sendBinaryMessage(batch(latest, key));
        QTRY_COMPARE(layers.size(), 8);
        QVERIFY(!layers.last().colors.contains(KEY_ESC));
        const auto info = field(1, "a") + field(3, latest) + QByteArray::fromHex("2001");
        reconnected.sendBinaryMessage(request("integration/deactivate", "integrations.InstanceInfo", info));
        QTRY_VERIFY(resume.isEmpty());
        QTRY_COMPARE(layers.size(), 9);
        QVERIFY(!layers.last().connected);
        QVERIFY(reconnected.isValid());
        reconnected.close();
    }

    void nativeSwitch_data()
    {
        QTest::addColumn<int>("appId");
        QTest::newRow("CS2") << 730;
        QTest::newRow("Dota 2") << 570;
    }

    void nativeSwitch()
    {
        QFETCH(int, appId);
        QTcpServer reserved;
        reserved.setProxy(QNetworkProxy::NoProxy);
        QVERIFY(reserved.listen(QHostAddress::LocalHost));
        const auto port = reserved.serverPort();
        const QUrl address(QStringLiteral("ws://127.0.0.1:%1/").arg(port));
        reserved.close();
        game::Feed feed([] {}, port);
        const QJsonObject sdk{{"sdk", "example"}};
        feed.select(sdk, true, true);
        QVERIFY2(feed.status().startsWith("Waiting for LED SDK"), qPrintable(feed.status()));
        QWebSocketHandshakeOptions options;
        options.setSubprotocols({"protobuf"});
        QWebSocket client;
        client.setProxy(QNetworkProxy::NoProxy);
        QSignalSpy answers(&client, &QWebSocket::binaryMessageReceived);
        client.open(address, options);
        QTRY_VERIFY(client.isValid());
        client.sendBinaryMessage(registration);
        client.sendBinaryMessage(activation);
        QTRY_COMPARE(answers.size(), 2);
        const auto id = session(answers.last().first().toByteArray());
        QCOMPARE(id.size(), 16);
        const auto send = [&](const QByteArray &commands) {
            answers.clear();
            client.sendBinaryMessage(batch(id, commands));
            QTRY_COMPARE(answers.size(), 1);
        };
        Lighting lights;
        lights.layout = KeyLayout::International;
        lights.pattern = "wave";
        for (const auto &lamp : lamps(lights.layout))
            lights.rest.insert(lamp.zone, QByteArray(3, 0));
        Effects wave(lights);
        send(key + regionalImage(true, true) + save + global + restoreA);
        QVERIFY(game::connected(feed.match()));
        const auto full = wave.render(0, feed.match());
        QCOMPARE(full.value(1).toHex(), "4080bf");
        QCOMPARE(full.value(46).toHex(), "ff8040");
        QCOMPARE(full.value(153).toHex(), "ff8040");
        QCOMPARE(wave.nextFrame(0, feed.match()), 0);
        send(restore);
        const auto partial = wave.render(250, feed.match());
        QCOMPARE(partial.value(1).toHex(), "4080bf");
        QCOMPARE(partial.value(46).toHex(), "020000");
        QCOMPARE(partial.value(153), background(lights, 250).value(153));
        QCOMPARE(wave.nextFrame(250, feed.match()), 283);

        QVERIFY(reserved.listen(QHostAddress::LocalHost));
        const auto gamePort = reserved.serverPort();
        reserved.close();
        const auto token = QString(32, 'e');
        QJsonObject native{{"port", gamePort}, {"token", token}, {"sdkStandby", true}};
        if (appId == 570)
            native.insert("appid", appId);
        feed.select(native, true, true);
        QCOMPARE(feed.source(), QString::number(appId));
        QVERIFY(!game::connected(feed.match()));
        const auto post = [&](qint64 prior = 0) {
            const QJsonObject provider{{"appid", appId},
                                       {"timestamp", prior ? prior : QDateTime::currentSecsSinceEpoch()}};
            const QJsonObject event{{"provider", provider}, {"auth", QJsonObject{{"token", token}}}};
            const auto body = QJsonDocument(event).toJson(QJsonDocument::Compact);
            QTcpSocket socket;
            socket.setProxy(QNetworkProxy::NoProxy);
            socket.connectToHost(QHostAddress::LocalHost, gamePort);
            QTRY_COMPARE(socket.state(), QAbstractSocket::ConnectedState);
            socket.write("POST / HTTP/1.1\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body);
            QTRY_VERIFY(socket.bytesAvailable());
            if (prior) {
                QVERIFY(socket.readAll().startsWith("HTTP/1.1 400"));
                QVERIFY(!game::connected(feed.match()));
                return;
            }
            QVERIFY(socket.readAll().startsWith("HTTP/1.1 200"));
            QVERIFY(game::connected(feed.match()));
        };
        post();
        const auto match = feed.match();
        send(global + save);
        QVERIFY(feed.match() == match);
        feed.select(sdk, true, true);
        QVERIFY(!game::connected(feed.match()));
        // Neither the pre-switch snapshot nor the background save survives.
        send(restore + key);
        QVERIFY(game::connected(feed.match()));
        const auto *layer = std::get_if<game::SdkLights>(&feed.match());
        QVERIFY(layer && layer->colors.size() == 1 && layer->colors.contains(KEY_A));

        // Lock while the native game is selected. A batch alone restores the
        // original session on unlock, without giving it the native layer.
        feed.select(native, true, true);
        feed.select(native, true, false);
        QTRY_VERIFY(!client.isValid());
        const auto beforeUnlock = QDateTime::currentSecsSinceEpoch() - 1;
        feed.select(native, true, true);
        post(beforeUnlock);
        client.open(address, options);
        QTRY_VERIFY(client.isValid());
        send(global);
        QVERIFY(!game::connected(feed.match()));
        post();
        // The SDK-only pause closes its socket while the native match and
        // its listener keep running. Resume accepts the known instance.
        auto paused = native;
        paused.remove("sdkStandby");
        paused.insert("sdkPaused", true);
        feed.select(paused, true, true);
        QTRY_VERIFY(!client.isValid());
        QVERIFY(feed.match() == match);
        QVERIFY(reserved.listen(QHostAddress::LocalHost, port));
        reserved.close();
        post();
        feed.select(native, true, true);
        QVERIFY(feed.match() == match);
        client.open(address, options);
        QTRY_VERIFY(client.isValid());
        send(global + save);
        QVERIFY(feed.match() == match);
        feed.select(sdk, true, true);
        QVERIFY(!game::connected(feed.match()));
        send(restore + key);
        QVERIFY(game::connected(feed.match()));
        QCOMPARE(std::get<game::SdkLights>(feed.match()).colors.size(), 1);

        // Revoking the last grant during a pause must also clear the
        // cached instance, independent of whether a listener is running.
        feed.select({{"sdkPaused", true}}, true, true);
        QTRY_VERIFY(!client.isValid());
        QVERIFY(feed.source().isEmpty());
        QVERIFY(!game::connected(feed.match()));
        feed.select(paused, true, true);
        post();
        native.remove("sdkStandby");
        feed.select(native, true, true);
        QVERIFY(feed.match() == match);
        // A later grant requires fresh registration after revocation.
        feed.select(sdk, true, true);
        client.open(address, options);
        QTRY_VERIFY(client.isValid());
        client.sendBinaryMessage(batch(id, key));
        QTRY_VERIFY(!client.isValid());
        QVERIFY(!game::connected(feed.match()));

        // A valid token survives a profile switch or a keyboard replug.
        // A delayed report from the previous listener must not repaint it.
        const auto beforeFocus = QDateTime::currentSecsSinceEpoch() - 1;
        feed.select(native, true, true);
        post(beforeFocus);
        post();
        feed.select(native, false, true);
        QVERIFY(!game::connected(feed.match()));
        const auto beforeReplug = QDateTime::currentSecsSinceEpoch() - 1;
        feed.select(native, true, true);
        post(beforeReplug);
        post();
    }

    void feed()
    {
        QList<QByteArray> colors;
        bool throttle = false, brake = false, impact = false, recovered = false, bitmap = false;
        game::Feed feed([&] {
            const auto &state = std::get<game::SdkLights>(feed.match());
            colors.append(state.colors.value(KEY_A).toHex());
            if (state.colors.value(KEY_ESC).toHex() == "402010" && state.colors.value(KEY_F1).toHex() == "aabbcc")
                bitmap = colors.last() == "1a334d" && state.colors.value(KEY_W).toHex() == "00ff00";
            throttle |= state.colors.value(KEY_DELETE).toHex() == "00ff00";
            brake |= state.colors.value(KEY_PAGEDOWN).toHex() == "ff0000";
            if (colors.last() == "ff0000" && state.colors.value(KEY_DELETE).toHex() == "ff0000")
                impact = true;
            if (impact && colors.last() == "00ff00" && state.colors.value(KEY_DELETE).toHex() == "00ff00")
                recovered = true;
        });
        const QJsonObject link{{"sdk", "example"}};
        feed.select(link, false, true);
        QVERIFY(feed.source().isEmpty());
        feed.select(link, true, false);
        QVERIFY(feed.status().contains("unlocked"));
        // Optional interoperability check in an isolated network namespace.
        const auto sample = qEnvironmentVariable("CROSSPOINT_TEST_LED_SAMPLE");
        if (sample == "race" || sample == "race-damage") {
            feed.select(link, true, true);
            QTRY_VERIFY_WITH_TIMEOUT(colors.contains("00ff00") && throttle && brake, 20000);
            if (sample == "race-damage")
                QTRY_VERIFY_WITH_TIMEOUT(impact && recovered, 15000);
            QTRY_VERIFY_WITH_TIMEOUT(colors.last().isEmpty(), 15000);
        } else if (sample == "resume") {
            feed.select(link, true, true);
            QTRY_VERIFY_WITH_TIMEOUT(colors.size() >= 2, 10000);
            // Keep the actual SDK client running in the background while
            // both native feeds take focus, then require fresh output.
            QTcpServer reserved;
            reserved.setProxy(QNetworkProxy::NoProxy);
            QVERIFY(reserved.listen(QHostAddress::LocalHost));
            const auto port = reserved.serverPort();
            reserved.close();
            colors.clear();
            for (const int game : {730, 570}) {
                feed.select({{"appid", game}, {"port", port}, {"token", QString(32, 'e')},
                             {"sdkStandby", true}}, true, true);
                QCOMPARE(feed.source(), QString::number(game));
                QTest::qWait(550);
                QVERIFY(colors.isEmpty() && !game::connected(feed.match()));
            }
            feed.select(link, true, true);
            QTRY_VERIFY_WITH_TIMEOUT(colors.size() >= 2, 2500);
            feed.select(link, true, false);
            QVERIFY(!game::connected(feed.match()));
            colors.clear();
            QTest::qWait(1200);
            QVERIFY(colors.isEmpty());
            feed.select(link, true, true);
            QTRY_VERIFY_WITH_TIMEOUT(colors.size() >= 2, 5000);
            QTRY_VERIFY_WITH_TIMEOUT(colors.last().isEmpty(), 10000);
            QTest::qWait(500);
        } else if (sample == "1") {
            feed.select({{"sdkStandby", true}}, true, true);
            QVERIFY2(feed.status().startsWith("LED SDK ready"), qPrintable(feed.status()));
            QTest::qWait(1900);
            feed.select(link, true, true);
            QVERIFY2(feed.status().startsWith("Waiting for LED SDK"), qPrintable(feed.status()));
            QTRY_VERIFY_WITH_TIMEOUT(colors.contains("ff8040") && colors.contains("4080bf") &&
                                     colors.last().isEmpty(), 15000);
            QVERIFY2(bitmap, "The SDK bitmap must keep excluded A and transparent W unchanged");
            // Leave the connection up through the runtime's shutdown request.
            QTest::qWait(1800);
        }
        feed.select({}, true, true);
        QVERIFY(feed.source().isEmpty());
        QVERIFY(!game::connected(feed.match()));
    }
};
QTEST_GUILESS_MAIN(LedTest)
#include "led.moc"
