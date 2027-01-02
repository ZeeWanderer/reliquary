#include <QByteArray>
#include <QList>
#include <QString>
#include <QTest>
#include <functional>
#include <optional>
#include <stop_token>

import crosspoint.effects;
import crosspoint.hidpp;
import crosspoint.slottransfer;

using namespace crosspoint;
using namespace crosspoint::hidpp;
using State = SlotChange::State;

namespace
{
QByteArray hex(const char *data) { return QByteArray::fromHex(data); }

// CRCs here are independent fixture constants (crc_hqx, seed 0xffff).
QByteArray mouseImage()
{
    QByteArray data(255, char(0xff));
    data.replace(0, 13, hex("02030290010000b00460094006"));
    data.replace(32, 20, hex("800100018001000280000000000600fc90100000"));
    data.replace(160, 6, hex("a30358000000"));
    data.replace(253, 2, hex("7807"));
    return data;
}

QByteArray keyboardImage()
{
    QByteArray data(255, char(0xff));
    data[0] = 0;
    data.replace(32, 48, hex("80010100").repeated(11) + hex("000500fe"));
    data.replace(96, 16, hex("0002000000060000000500ff80020404"));
    data.replace(160, 6, hex("54004b000000"));
    data.replace(208, 4, hex("01822334"));
    data[219] = 0x16;
    data.replace(253, 2, hex("6b68"));
    return data;
}

// A device with a directory, a pending transfer and independent flash.
// Only directory and selected profile reads are allowed.
struct Peer {
    bool keyboard;
    QByteArray unit = keyboard ? hex("0511111111000eb38240b0c352") : hex("0312345678000c409fc0980000");
    QByteArray layout = keyboard ? hex("01050101010c0600ff0a") : hex("01030105020b1000ff0a");
    QByteArray rows = keyboard ? hex("000101ffffffffff") : hex("0004010000020100000301000001010000050100ffff0000");
    QByteArray active = keyboard ? hex("0001") : hex("0002");
    QByteArray data = keyboard ? keyboardImage() : mouseImage();
    Directory shown{keyboard ? Model::ProXTkl : Model::G502X, unit.leftJustified(16, 0), active,
                    keyboard ? QList<Slot>{{1, true}} : QList<Slot>{{4, true}, {2, true}, {3, true}, {1, true}, {5, true}}};
    QByteArray buffer, effects = hex("00010a151617");
    QByteArray pair;
    QList<int> calls;
    int mode = 1, mask = 0x8b, lost = 0, shortReply = 0;
    bool started = false, refuse = false, partial = false;
    std::function<void(int)> after;

    QByteArray request(int index, int fn, const QByteArray &args)
    {
        if (index == 0 && !fn) {
            if (args == hex("0003")) return hex("020004");
            if (args == hex("8100")) return hex("090000");
            if (!keyboard && args == hex("8060")) return hex("0b0000");
            if (!keyboard && args == hex("2201")) return hex("070002");
            if (keyboard && args == hex("8071")) return hex("080003");
        }
        if (index == 2 && !fn) return unit;
        if (index == 7 && fn == 1) return hex("000064e0326400");
        if (index == 11 && !fn) return QByteArray(1, char(mask));
        if (index == 8 && !fn) {
            if (args == hex("ffff00")) return hex("ff000100220004");
            if (args == hex("00ff00")) return hex("00000001") + char(effects.size());
            if (args.size() == 3 && !args[0] && !args[2] && quint8(args[1]) < effects.size())
                return args.left(2) + char(0) + effects[quint8(args[1])];
        }
        if (index == 9) {
            if (!fn) return layout;
            if (fn == 2) return QByteArray(1, char(mode));
            if (fn == 4) return active;
            if (fn == 5 && args.size() == 4 && !args[0] && !args[2]) {
                if (!args[1]) return rows.mid(quint8(args[3]), 16);
                if (args[1] == (keyboard ? 1 : 4)) return data.mid(quint8(args[3]), 16);
            }
            if (fn == 6 && !started && args == hex(keyboard ? "0001000000ff" : "0004000000ff")) {
                started = true;
                buffer.clear();
            } else if (fn == 7 && started && args.size() == 16 && buffer.size() < 255) {
                buffer += args;
            } else if (fn == 8 && started && args.isEmpty()) {
                started = false;
                if (buffer.size() == 256 && buffer.back() != char(0xff))
                    QTest::qFail("Bad final padding", __FILE__, __LINE__);
                if (!refuse && buffer.size() == 256)
                    data = buffer.left(255);
                else if (partial)
                    data.replace(0, buffer.size(), buffer);
            } else {
                QTest::qFail("Invalid slot transaction", __FILE__, __LINE__);
                throw QStringLiteral("Invalid transfer");
            }
            calls.append(fn);
            if (after) after(fn);
            if (calls.size() == lost)
                throw QStringLiteral("Lost reply");
            return {};
        }
        QTest::qFail("Unexpected feature", __FILE__, __LINE__);
        throw QStringLiteral("Unexpected feature");
    }

    Request io()
    {
        return [this](int index, int fn, const QByteArray &args) {
            const auto result = request(index, fn, args);
            return result.leftJustified(fn >= 6 && shortReply == calls.size() ? 1 : 16, 0);
        };
    }

    SlotChange rate() { return SlotChange::mouse(io(), pair, shown, 1, {}, 1000); }
};

Lighting fixed()
{
    Lighting lights;
    lights.mode = "off";
    lights.rest.insert(1, hex("010203"));
    return lights;
}
}

class SlotTransferTest final : public QObject
{
    Q_OBJECT
private slots:
    void mouse()
    {
        for (const auto &pair : {QByteArray{}, hex("12345678")}) {
            Peer p{false};
            p.pair = pair;
            const auto original = p.data;
            const auto rate = p.rate();
            QVERIFY(p.calls.isEmpty());
            QCOMPARE(rate.apply(p.io()), State::Revised);
            auto expected = original;
            expected[0] = 1;
            expected.replace(253, 2, hex("426e"));
            QCOMPARE(p.data, expected);
            QCOMPARE(p.calls.size(), 18);
            QCOMPARE(p.active, hex("0002"));
            QVERIFY_THROWS_EXCEPTION(QString, rate.apply(p.io()));
            QCOMPARE(p.calls.size(), 18);
            QCOMPARE(rate.restore(p.io()), State::Original);
            QCOMPARE(p.data, original);

            const SlotSpeeds stages{{800, 1600, 12800}, 1600, 800};
            const auto change = SlotChange::mouse(p.io(), pair, p.shown, 1, stages, 1000);
            QCOMPARE(change.apply(p.io()), State::Revised);
            expected.replace(0, 13, hex("01010020034006003200000000"));
            expected.replace(253, 2, hex("101f"));
            QCOMPARE(p.data, expected);
            const auto view = inspectSlot(p.io(), pair, p.shown, 1);
            QCOMPARE(view.levels, stages.levels);
            QCOMPARE(view.normal, 1600);
            QCOMPARE(view.shift, 800);
            QCOMPARE(view.hz, 1000);
            QCOMPARE(change.restore(p.io()), State::Original);
            QCOMPARE(p.data, original);

            const SlotSpeeds roles{{400, 1200, 2400, 1600}, 1200, 1600};
            const auto changeRoles = SlotChange::mouse(p.io(), pair, p.shown, 1, roles, {});
            QCOMPARE(changeRoles.apply(p.io()), State::Revised);
            QCOMPARE(p.data.mid(1, 2), hex("0204"));
            QCOMPARE(p.data.mid(3, 250), original.mid(3, 250));
            QCOMPARE(changeRoles.restore(p.io()), State::Original);
            QCOMPARE(p.data, original);
        }
    }

    void keyboard()
    {
        for (const auto &pair : {QByteArray{}, hex("12345678")}) {
            Peer p{true};
            const auto original = p.data;
            auto lights = fixed();
            const auto check = [&](const char *effect, const char *crc) {
                const auto change = SlotChange::keyboard(p.io(), pair, p.shown, lights);
                QCOMPARE(change.apply(p.io()), State::Revised);
                auto expected = original;
                expected.replace(208, 11, hex(effect));
                expected.replace(253, 2, hex(crc));
                QCOMPARE(p.data, expected);
                QCOMPARE(change.restore(p.io()), State::Original);
                QCOMPARE(p.data, original);
            };
            check("0101020302000000000000", "cff8");
            lights.pattern = "off";
            check("0000000000000000000000", "b396");
            lights.pattern = "breathe";
            lights.breathColor = hex("822334");
            lights.period = 3000;
            lights.brightness = 30;
            check("0a8223340bb8001e000000", "da97");
            lights.pattern = "cycle";
            lights.period = 2000;
            lights.brightness = 100;
            check("1500ff0000000007d06400", "86d1");
            lights.pattern = "wave";
            lights.saturation = 128;
            lights.brightness = 60;
            lights.direction = WaveDirection::Left;
            check("1600800000000007d03c06", "8faf");
            lights.pattern = "keyboardRipple";
            lights.period = 200;
            lights.saturation = 204;
            lights.brightness = 100;
            lights.rest[1] = hex("822334");
            check("17822334cc000000c80000", "2fae");
        }
    }

    void equivalentLighting()
    {
        Peer p{true};
        auto lights = fixed();
        lights.pattern = "cycle";
        lights.period = 2000;
        p.data.replace(208, 11, hex("1500ff0000000007d00000"));
        p.data.replace(253, 2, hex("aa5a"));
        const auto original = p.data;
        const auto before = inspectSlot(p.io(), {}, p.shown, 1);
        QCOMPARE(before.background, slotBackground(hex("1500ff0000000007d06400")));
        QCOMPARE(slotBackground(hex("16007f0000000007d03c06")), slotBackground(hex("1600800000000007d03c06")));
        QVERIFY(slotBackground(hex("1500ff")).isEmpty());
        QVERIFY_THROWS_EXCEPTION(QString, SlotChange::keyboard(p.io(), {}, p.shown, lights));
        QVERIFY(p.calls.isEmpty());
        lights.brightness = 60;
        const auto changed = SlotChange::keyboard(p.io(), {}, p.shown, lights);
        QCOMPARE(changed.apply(p.io()), State::Revised);
        QCOMPARE(p.data.mid(208, 11), hex("1500ff0000000007d03c00"));
        QCOMPARE(changed.restore(p.io()), State::Original);
        QCOMPARE(p.data, original);
    }

    void validation()
    {
        Peer p{false};
        const auto rate = p.rate();
        QVERIFY_THROWS_EXCEPTION(QString, rate.restore(p.io()));
        for (int hz : {0, 500, 501, 2000})
            QVERIFY_THROWS_EXCEPTION(QString, SlotChange::mouse(p.io(), {}, p.shown, 1, {}, hz));
        for (const SlotSpeeds &invalid : QList<SlotSpeeds>{
                 {{}, 0, 0}, {{800, 1600}, 800, 400}, {{800, 800}, 800, 800},
                 {{400, 800, 1200, 1600, 2000, 2400}, 400, 800}, {{801}, 801, 801},
                 {{400, 1200, 2400, 1600}, 2400, 1200}})
            QVERIFY_THROWS_EXCEPTION(QString, SlotChange::mouse(p.io(), {}, p.shown, 1, invalid, {}));
        QVERIFY_THROWS_EXCEPTION(QString, SlotChange::keyboard(p.io(), {}, p.shown, fixed()));
        p.mask = 1;
        QVERIFY_THROWS_EXCEPTION(QString, rate.apply(p.io()));
        p.mask = 0x8b;
        p.mode = 2;
        QVERIFY_THROWS_EXCEPTION(QString, rate.apply(p.io()));
        p.mode = 1;
        p.active = hex("0004");
        QVERIFY_THROWS_EXCEPTION(QString, rate.apply(p.io()));
        p.active = hex("0002");
        p.rows[2] = 0;
        QVERIFY_THROWS_EXCEPTION(QString, rate.apply(p.io()));
        p.shown.entries[0].enabled = false;
        QVERIFY_THROWS_EXCEPTION(QString, p.rate());
        QVERIFY(p.calls.isEmpty());

        Peer k{true};
        const auto edit = SlotChange::keyboard(k.io(), {}, k.shown, fixed());
        const auto invalid = [&](const Lighting &lights) {
            QVERIFY_THROWS_EXCEPTION(QString, SlotChange::keyboard(k.io(), {}, k.shown, lights));
        };
        auto lights = fixed();
        lights.mode = "echo";
        invalid(lights);
        lights = fixed();
        lights.rest[1] = hex("822334");
        invalid(lights);
        lights = fixed();
        lights.rest[2] = hex("ff0000");
        invalid(lights);
        lights = fixed();
        lights.pattern = "cycle";
        lights.reverse = true;
        invalid(lights);
        lights.pattern = "wave";
        lights.direction = WaveDirection(4);
        invalid(lights);
        lights = fixed();
        lights.pattern = "keyboardRipple";
        lights.period = 201;
        invalid(lights);
        k.effects = hex("000a151617");
        QVERIFY_THROWS_EXCEPTION(QString, edit.apply(k.io()));
        k.layout[9] = 0;
        QCOMPARE(edit.check(k.io()), State::Unknown);
        QVERIFY(k.calls.isEmpty());
    }

    void interrupted()
    {
        for (bool keyboard : {false, true}) {
            for (int lost = 1; lost <= 18; ++lost) {
                Peer p{keyboard};
                const auto original = p.data;
                const auto edit = keyboard ? SlotChange::keyboard(p.io(), {}, p.shown, fixed()) : p.rate();
                p.lost = lost;
                const auto state = edit.apply(p.io());
                // A dropped last page acknowledgement still leaves the entire
                // image available to the simulated device at EndWrite.
                QCOMPARE(state, lost >= 17 ? State::Revised : State::Original);
                QCOMPARE(p.calls.count(6), 1);
                QCOMPARE(p.calls.count(7), std::min(lost - 1, 16));
                QCOMPARE(p.calls.count(8), int(lost > 1));
                if (state == State::Revised)
                    QCOMPARE(edit.restore(p.io()), State::Original);
                QCOMPARE(p.data, original);
            }
        }

        Peer p{false};
        const auto edit = p.rate();
        p.shortReply = 5;
        p.partial = true;
        QCOMPARE(edit.apply(p.io()), State::Unknown);
        QCOMPARE(p.calls.size(), 6);
        QVERIFY_THROWS_EXCEPTION(QString, edit.restore(p.io()));
        QVERIFY_THROWS_EXCEPTION(QString, edit.apply(p.io()));
        QCOMPARE(p.calls.size(), 6);
    }

    void replacement()
    {
        Peer p{false};
        const auto edit = p.rate();
        p.refuse = true;
        QCOMPARE(edit.apply(p.io()), State::Original);
        QCOMPARE(p.calls.size(), 18);
        p.refuse = false;
        p.after = [&](int fn) { if (fn == 8) ++p.unit[1]; };
        QCOMPARE(edit.apply(p.io()), State::Unknown);
        QVERIFY_THROWS_EXCEPTION(QString, edit.restore(p.io()));
        QCOMPARE(p.calls.size(), 36);
        --p.unit[1];
        QCOMPARE(edit.check(p.io()), State::Revised);
        // Same displayed settings and valid CRC, different opaque bytes.
        p.data[148] = char(0xfc);
        p.data.replace(253, 2, hex("4f66"));
        QCOMPARE(inspectSlot(p.io(), {}, p.shown, 1).hz, 1000);
        QCOMPARE(edit.check(p.io()), State::Unknown);
        QVERIFY_THROWS_EXCEPTION(QString, edit.restore(p.io()));
        QCOMPARE(p.calls.size(), 36);
    }

    void cancellation()
    {
        Peer p{false};
        const auto edit = p.rate();
        std::stop_source cancel;
        cancel.request_stop();
        QVERIFY_THROWS_EXCEPTION(QString, edit.apply(p.io(), cancel.get_token()));
        QVERIFY(p.calls.isEmpty());
        std::stop_source close;
        p.after = [&](int fn) { if (fn == 7) close.request_stop(); };
        QCOMPARE(edit.apply(p.io(), close.get_token()), State::Revised);
        QCOMPARE(p.calls.size(), 18);
        QCOMPARE(edit.restore(p.io()), State::Original);
    }
};

QTEST_GUILESS_MAIN(SlotTransferTest)
#include "slottransfer.moc"
