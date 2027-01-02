#include <QByteArray>
#include <QCryptographicHash>
#include <QList>
#include <QScopeGuard>
#include <QTest>
#include <array>
#include <functional>
#include <optional>
#include <stop_token>
#include <sys/socket.h>
#include <unistd.h>
#include <utility>
import crosspoint.centurion;
import crosspoint.centurion.wire;
import crosspoint.headset;

using namespace crosspoint::centurion;

namespace
{
QByteArray packet(const char *hex)
{
    return QByteArray::fromHex(hex).leftJustified(64, '\0');
}

// PRO X 2 exchange from zero to one. Use a distinct software ID for
// the final query so the first reading cannot satisfy verification.
const QList<QByteArray> requests{
    packet("51 05 00 00 0a 00 03"),
    packet("51 0a 00 03 1a 00 05 00 00 0a 06 04"),
    packet("51 08 00 03 1a 00 03 00 07 0a"),
    packet("51 0a 00 03 1a 00 05 00 07 1a 01 01"),
    packet("51 08 00 03 1a 00 03 00 07 0b")
};

const QList<QByteArray> powerRequests{
    requests[0],
    packet("51 0a 00 03 1a 00 05 00 00 0a 01 08"),
    packet("51 08 00 03 1a 00 03 00 06 0a"),
    packet("51 09 00 03 1a 00 04 00 06 1a 0f"),
    packet("51 08 00 03 1a 00 03 00 06 0b")
};

const QList<QByteArray> eqRequests{
    requests[0],
    packet("51 0a 00 03 1a 00 05 00 00 0a 06 36"),
    packet("51 08 00 03 1a 00 03 00 09 0a"),
    packet("51 09 00 03 1a 00 04 00 09 1a 80"),
    packet("51 09 00 03 1a 00 04 00 09 1b 00")
};

const QList<QByteArray> chargeRequests{
    packet("51 05 00 00 0d 00 03"),
    packet("51 03 00 03 0d"),
    packet("51 0a 00 03 1d 00 05 00 00 0d 01 04"),
    packet("51 08 00 03 1d 00 03 00 04 0d")
};

struct Receiver {
    QList<QByteArray> sent;
    QList<QByteArray> replies{
        packet("51 06 00 00 0a 03 00 01"),
        packet("51 0b 00 03 10 00 06 00 00 0a 07 00 01"),
        packet("51 0b 00 03 10 00 06 00 07 0a 01 01 00"),
        packet("51 08 00 03 10 00 03 00 07 1a"),
        packet("51 0b 00 03 10 00 06 00 07 0b 01 01 01")
    };
    bool matched = true;

    Exchange exchange()
    {
        return [this](const QByteArray &request, const Replies &filter) {
            const auto &accept = filter.matches;
            const auto step = sent.size();
            sent.append(request);
            const auto reply = replies.value(step);
            if (reply.isEmpty())
                throw QStringLiteral("Receiver timeout.");
            matched &= !accept(packet("51 03 00 03 1a")); // Bridge accepted the command.
            matched &= !accept(packet("51 0b 00 03 10 00 06 00 07 00 01 00 01")); // Level changed.
            matched &= !accept(packet("51 09 00 03 10 00 04 00 06 00 0f")); // Timer notification.
            matched &= !accept(packet("51 0b 00 03 10 00 06 00 07 0c 01 01 01")); // Another client.
            if (request[4] == 0x0d || request[4] == 0x1d) {
                matched &= !accept(packet("51 03 00 03 1d")); // Forwarded
                matched &= !accept(packet("51 05 00 ff 03 1a 01")); // Editor rejection
                matched &= !accept(packet("51 05 00 03 00 00 01")); // Connected
                matched &= !accept(packet("51 0b 00 03 10 00 06 00 04 00 59 59 00")); // Changed
                auto stale = reply;
                stale[step < 2 ? 4 : 9] = 0x0a; // Editor GET
                matched &= !accept(stale);
            }
            matched &= !accept(reply.chopped(1));
            if (step == 4)
                matched &= !accept(replies[2]);
            matched &= accept(reply);
            // Even a transport returning the wrong frame must fail closed.
            return reply;
        };
    }
};

Receiver headset()
{
    Receiver receiver;
    receiver.replies = {
        packet("51 06 00 00 0d 03 00 01"),
        packet("51 08 00 03 0d 03 7a 00 01 01"),
        packet("51 0b 00 03 10 00 06 00 00 0d 04 00 02"),
        packet("51 0b 00 03 10 00 06 00 04 0d 59 59 00")
    };
    return receiver;
}

Receiver timer()
{
    Receiver receiver;
    receiver.replies[1] = packet("51 0b 00 03 10 00 06 00 00 0a 06 00 01");
    receiver.replies[2] = packet("51 09 00 03 10 00 04 00 06 0a 1e");
    receiver.replies[3] = packet("51 08 00 03 10 00 03 00 06 1a");
    receiver.replies[4] = packet("51 09 00 03 10 00 04 00 06 0b 0f");
    return receiver;
}

Receiver equalizer()
{
    Receiver receiver;
    receiver.replies[1] = packet("51 0b 00 03 10 00 06 00 00 0a 09 00 01");
    receiver.replies[2] = packet("51 0e 00 03 10 00 09 00 09 0a 80 18 f4 0c 05 00");
    receiver.replies[3] = packet("51 1e 00 03 10 00 19 00 09 1a 80 05 00 50 ff 02 00 f0 02 02 "
                                 "02 ee 01 02 08 98 03 02 19 c8 03 02");
    receiver.replies[4] = packet("51 1e 00 03 10 00 19 00 09 1b 80 05 00 50 00 02 00 f0 02 02 "
                                 "02 ee 01 02 08 98 03 02 19 c8 fa 03");
    return receiver;
}
}

class CenturionTest final : public QObject
{
    Q_OBJECT

private slots:
    void receiverReports()
    {
        // Synthetic incrementing bytes, encoded offline by build 900713.
        // 253 arguments plus radio control, index and command need a 12-bit
        // bridge length. Only the outer USB sequence advances.
        const auto mtu = wire::connectedMtu(QByteArray::fromHex("037a000101"));
        QCOMPARE(mtu, 890);
        QByteArray data(253, Qt::Uninitialized);
        for (int i = 0; i < data.size(); ++i)
            data[i] = char(i);
        const auto frames = wire::reports(3, 9, 0x2a, data, mtu);
        QCOMPARE(frames.size(), 5 * 64);
        QCOMPARE(frames.first(10), QByteArray::fromHex("51 3d 01 03 1a 01 00 00 09 2a"));
        QCOMPARE(frames.mid(64, 5), QByteArray::fromHex("51 3d 03 35 36"));
        QCOMPARE(frames.mid(128, 5), QByteArray::fromHex("51 3d 05 71 72"));
        QCOMPARE(frames.mid(192, 5), QByteArray::fromHex("51 3d 07 ad ae"));
        QCOMPARE(frames.last(64), packet("51 15 08 e9 ea eb ec ed ee ef f0 f1 f2 f3 f4 f5 f6 f7 f8 f9 fa fb fc"));
        QCOMPARE(QCryptographicHash::hash(frames, QCryptographicHash::Sha256).toHex(),
                 "1f95940edcc845fc4fe19bfe78078897a263c3821ca5562882463a287dd1cc8e");
        QCOMPARE(wire::reports(3, 9, 0x2a, data, 256), frames);
        QVERIFY_THROWS_EXCEPTION(QString, wire::reports(3, 9, 0x2a, data, 255));
        QVERIFY_THROWS_EXCEPTION(QString, wire::reports(3, 9, 0x2a, data));
        QVERIFY_THROWS_EXCEPTION(QString, wire::reports(3, 9, 0x2a, {}, 0));
        QVERIFY_THROWS_EXCEPTION(QString, wire::reports(3, 9, 0x2a, QByteArray(4093, 0), 4096));
    }

    void packetBoundaries()
    {
        for (int length : {0, 1, 53, 54, 55, 59, 60, 61, 113, 114, 115, 175, 234, 252, 253, 254, 511, 887}) {
            const auto data = QByteArray(length, char(0xa5));
            const auto reports = wire::reports(3, 9, 0x2a, data, 890);
            QByteArray message;
            for (int i = 0; i < reports.size() / 64; ++i) {
                const auto frame = reports.mid(i * 64, 64);
                const bool more = (i + 1) * 64 < reports.size();
                QCOMPARE(frame[0], char(0x51));
                QCOMPARE(frame[2], char(i * 2 + more));
                const int bytes = quint8(frame[1]) - 1;
                QVERIFY(bytes > 0 && bytes <= 60);
                if (more)
                    QCOMPARE(bytes, 60);
                message += frame.mid(3, bytes);
                QCOMPARE(frame.mid(3 + bytes), QByteArray(61 - bytes, 0));
            }
            const int nested = length + 3;
            QCOMPARE(message.first(2), QByteArray::fromHex("03 1a"));
            QCOMPARE(quint8(message[2]) * 256 + quint8(message[3]), nested);
            QCOMPARE(message.sliced(4), QByteArray::fromHex("00 09 2a") + data);
        }
    }

    void firmwareVersions()
    {
        Receiver receiver;
        receiver.replies = {
            packet("51 06 00 00 0a 02 00 05"),
            packet("51 08 00 02 1a 01 02 00 02 00"),
            packet("51 06 00 00 0a 03 00 01"),
            packet("51 08 00 03 0a 03 7a 00 01 01"),
            packet("51 0b 00 03 10 00 06 00 00 0a 03 00 05"),
            packet("51 0d 00 03 10 00 08 00 03 1a 01 0c 01 03 00"),
            packet("51 0b 00 03 10 00 06 00 00 0c 08 00 01"),
            packet("51 09 00 03 10 00 04 00 08 0c 00")
        };
        QCOMPARE(receiverVersion(receiver.exchange()), "1.2.2");
        const auto details = headsetDetails(receiver.exchange());
        QCOMPARE(details.firmware, "1.12.259");
        QVERIFY(details.noiseReduction && !*details.noiseReduction);
        QVERIFY(receiver.matched);
        QCOMPARE(receiver.sent, QList<QByteArray>({
            packet("51 05 00 00 0a 01 00"),
            packet("51 03 00 02 1a"),
            requests[0],
            packet("51 03 00 03 0a"),
            packet("51 0a 00 03 1a 00 05 00 00 0a 01 00"),
            packet("51 08 00 03 1a 00 03 00 03 1a"),
            packet("51 0a 00 03 1a 00 05 00 00 0c 06 02"),
            packet("51 08 00 03 1a 00 03 00 08 0c")
        }));
        receiver.sent.clear();
        receiver.replies = receiver.replies.mid(2);
        for (int step = 0; step < receiver.replies.size(); ++step) {
            for (const bool queued : {false, true}) {
                auto changing = receiver;
                const Exchange reconnect = [&](const QByteArray &request, const Replies &filter) {
                    if (changing.sent.size() == step) {
                        const auto lost = packet("51 05 00 03 00 00 00");
                        if (queued)
                            filter.queued(lost);
                        else
                            filter.matches(lost);
                        filter.matches(packet("51 05 00 03 00 00 01"));
                    }
                    return changing.exchange()(request, filter);
                };
                QVERIFY_THROWS_EXCEPTION(QString, headsetDetails(reconnect));
                changing.sent.clear();
                QCOMPARE(headsetDetails(changing.exchange()).firmware, "1.12.259");
            }
        }
        receiver.replies[1][8] = 0;
        QVERIFY(headsetDetails(receiver.exchange()).offline);
        QCOMPARE(receiver.sent.size(), 2);
        receiver.sent.clear();
        receiver.replies[1][8] = 1;
        auto otherVersion = receiver;
        otherVersion.replies[2][12] = 6; // Newer versions require an entity selector.
        otherVersion.replies.removeAt(3);
        const auto partial = headsetDetails(otherVersion.exchange());
        QVERIFY(!partial.firmwareError.isEmpty() && partial.firmware.isEmpty());
        QVERIFY(partial.noiseReduction && !*partial.noiseReduction);
        QCOMPARE(otherVersion.sent.size(), 5);
        for (int step : {4, 5}) {
            auto badNoise = receiver;
            badNoise.replies[step][step == 4 ? 12 : 10] = 2;
            const auto info = headsetDetails(badNoise.exchange());
            QCOMPARE(info.firmware, "1.12.259");
            QVERIFY(!info.noiseReduction && !info.noiseError.isEmpty());
            QCOMPARE(badNoise.sent.size(), step + 1);
        }
        receiver.replies[3][14] = 1; // Truncated qualifier.
        QVERIFY(!headsetDetails(receiver.exchange()).firmwareError.isEmpty());
    }

    void microphoneNoise()
    {
        Receiver peer;
        peer.replies = {
            packet("51 06 00 00 0a 03 00 01"),
            packet("51 0b 00 03 10 00 06 00 00 0a 08 00 01"),
            packet("51 09 00 03 10 00 04 00 08 0a 00"),
            packet("51 08 00 03 10 00 03 00 08 1a"),
            packet("51 09 00 03 10 00 04 00 08 0b 01")
        };
        const QList<QByteArray> enable{
            requests.first(),
            packet("51 0a 00 03 1a 00 05 00 00 0a 06 02"),
            packet("51 08 00 03 1a 00 03 00 08 0a"),
            packet("51 09 00 03 1a 00 04 00 08 1a 01"),
            packet("51 08 00 03 1a 00 03 00 08 0b")
        };
        auto on = peer;
        QVERIFY(setNoiseReduction(on.exchange(), false, true));
        QCOMPARE(on.sent, enable);
        QVERIFY(on.matched);
        auto off = peer;
        off.replies[2][10] = 1;
        off.replies[3] = packet("51 09 00 03 10 00 04 00 08 1a 00");
        off.replies[4][10] = 0;
        QVERIFY(!setNoiseReduction(off.exchange(), true, false));
        QCOMPARE(off.sent[3], packet("51 09 00 03 1a 00 04 00 08 1a 00"));
        for (int step : {1, 2, 3, 4}) {
            auto bad = peer;
            if (step == 1)
                bad.replies[step][12] = 0;
            else if (step == 2)
                bad.replies[step][10] = 1; // Changed since the panel opened.
            else if (step == 3)
                bad.replies[step].clear();
            else
                bad.replies[step][10] = 0; // No change despite ACK.
            QVERIFY_THROWS_EXCEPTION(QString, setNoiseReduction(bad.exchange(), false, true));
            QCOMPARE(bad.sent, enable.first(step + 1));
        }
        auto cancelled = peer;
        std::stop_source stop;
        auto lock = [&](const auto &request, const Replies &filter) {
            auto reply = cancelled.exchange()(request, filter);
            if (cancelled.sent.size() == 3)
                stop.request_stop();
            return reply;
        };
        QVERIFY_THROWS_EXCEPTION(QString, setNoiseReduction(lock, false, true, stop.get_token()));
        QCOMPARE(cancelled.sent, enable.first(3));
        for (int step : {2, 3, 4}) {
            auto lost = peer;
            auto reset = [&](const auto &request, const Replies &filter) {
                if (lost.sent.size() == step)
                    filter.matches(packet("51 05 00 03 00 00 00"));
                return lost.exchange()(request, filter);
            };
            QVERIFY_THROWS_EXCEPTION(QString, setNoiseReduction(reset, false, true));
            QVERIFY(lost.sent.size() <= 5);
        }
        QVERIFY(crosspoint::setHeadsetNoise({}, {}, false, true, {}, {}).contains("error"));
    }

    void readOnboardEq()
    {
        auto receiver = equalizer();
        const auto eq = onboardEq(receiver.exchange());
        constexpr std::array gains{-1, 2, 1, 3, 3};
        constexpr std::array widths{2, 2, 2, 2, 2};
        QCOMPARE(eq.current.gains, gains);
        QCOMPARE(eq.current.widths, widths);
        constexpr std::array saved{0, 2, 1, 3, -6};
        constexpr std::array savedWidths{2, 2, 2, 2, 3};
        QCOMPARE(eq.saved.gains, saved);
        QCOMPARE(eq.saved.widths, savedWidths);
        QCOMPARE(receiver.sent, eqRequests);
        QVERIFY(receiver.matched);

        auto alternate = equalizer();
        alternate.replies[3][10] = 0;
        alternate.replies[4][10] = 0;
        const auto again = onboardEq(alternate.exchange());
        QCOMPARE(again.current.gains, gains);
        QCOMPARE(again.current.widths, widths);
        QCOMPARE(again.saved.gains, saved);
        QCOMPARE(again.saved.widths, savedWidths);
        QCOMPARE(alternate.sent, eqRequests);

        auto limits = equalizer();
        limits.replies[3][14] = char(-12);
        limits.replies[3][30] = 12;
        limits.replies[3][31] = 7;
        const auto changed = onboardEq(limits.exchange());
        QCOMPARE(changed.current.gains.front(), -12);
        QCOMPARE(changed.current.gains.back(), 12);
        QCOMPARE(changed.current.widths.back(), 7);
        QCOMPARE(limits.sent, eqRequests);
    }

    void lateCurrentEq()
    {
        // A duplicate can arrive between requests, during the second wait,
        // or in the drain behind Saved. Compare the full Current payload.
        for (int phase = 0; phase < 3; ++phase) {
            auto sample = equalizer().replies[3];
            sample.back() = 1; // USB padding.
            auto gain = sample, width = sample;
            ++gain[14];
            ++width[15];
            const auto rejected = packet("51 0a 00 03 10 00 05 00 ff 09 1a 02");
            for (const auto &late : {sample, gain, width, rejected}) {
                auto receiver = equalizer();
                bool injected = false;
                const Exchange delayed = [&](const QByteArray &request, const Replies &filter) {
                    if (request != eqRequests.last())
                        return receiver.exchange()(request, filter);
                    injected = true;
                    if (phase == 0)
                        filter.queued(late);
                    if (phase == 1)
                        filter.matches(late);
                    const auto reply = receiver.exchange()(request, filter);
                    if (phase == 2)
                        filter.matches(late);
                    return reply;
                };
                if (late == sample) {
                    QCOMPARE(onboardEq(delayed).saved.gains.back(), -6);
                } else {
                    QVERIFY_THROWS_EXCEPTION(QString, onboardEq(delayed));
                }
                QVERIFY(injected);
                QVERIFY(receiver.matched);
            }
        }
    }

    void interruptedEq()
    {
        const auto lost = packet("51 05 00 03 00 00 00");
        for (const int step : {3, 4}) {
            for (const bool queued : {false, true}) {
                auto receiver = equalizer();
                const Exchange interrupted = [&](const QByteArray &request, const Replies &filter) {
                    if (receiver.sent.size() == step) {
                        if (queued)
                            filter.queued(lost);
                        else
                            filter.matches(lost);
                    }
                    return receiver.exchange()(request, filter);
                };
                QVERIFY_THROWS_EXCEPTION(QString, onboardEq(interrupted));
                QCOMPARE(receiver.sent, eqRequests.first(step));
            }
        }
        auto receiver = equalizer();
        bool lateAccepted = false;
        const Exchange delayed = [&](const QByteArray &request, const Replies &filter) {
            if (request == eqRequests.last())
                lateAccepted = filter.matches(receiver.replies[3]);
            return receiver.exchange()(request, filter);
        };
        QCOMPARE(onboardEq(delayed).saved.gains.back(), -6);
        QVERIFY(!lateAccepted);
        receiver = equalizer();
        receiver.replies[4] = receiver.replies[3];
        QVERIFY_THROWS_EXCEPTION(QString, onboardEq(receiver.exchange()));
    }

    void rejectUnsupportedEq()
    {
        struct Change { int step, byte, value; };
        constexpr Change changes[] = {
            {1, 12, 2}, // Unknown feature version
            {2, 10, 0}, {2, 11, 23}, {2, 12, -10}, {2, 13, 10}, {2, 14, 4}, {2, 15, 1},
            {3, 10, 1}, {3, 11, 6}, {3, 13, 81}, {3, 28, 0}, // Header, count, frequencies
            {3, 14, -13}, {3, 30, 13}, {3, 15, 0}, {3, 31, -1}, // Gain and Q
            {4, 10, 1}, {4, 11, 0}, {4, 13, 81}, {4, 14, 13}, {4, 31, 0}
        };
        for (const auto &change : changes) {
            auto receiver = equalizer();
            receiver.replies[change.step][change.byte] = char(change.value);
            QVERIFY_THROWS_EXCEPTION(QString, onboardEq(receiver.exchange()));
            QCOMPARE(receiver.sent, eqRequests.first(change.step + 1));
        }
        for (const int step : {2, 3, 4}) {
            auto receiver = equalizer();
            // The envelope and nested lengths agree but a payload byte is missing.
            --receiver.replies[step][1];
            --receiver.replies[step][6];
            QVERIFY_THROWS_EXCEPTION(QString, onboardEq(receiver.exchange()));
            QCOMPARE(receiver.sent, eqRequests.first(step + 1));
        }
    }

    void batteryReadings()
    {
        const QList<QByteArray> expected{requests[0], packet("51 0a 00 03 1a 00 05 00 00 0a 01 04"),
                                         packet("51 08 00 03 1a 00 03 00 04 0a")};
        Receiver fixture;
        fixture.replies[1] = packet("51 0b 00 03 10 00 06 00 00 0a 04 00 02");
        fixture.replies[2] = packet("51 0b 00 03 10 00 06 00 04 0a 59 59 00");
        for (int status : {0, 1, 2, 3, 4, 255}) {
            auto receiver = fixture;
            receiver.replies[2][12] = char(status);
            if (status)
                receiver.replies[2][11] = char(0xff); // Ignore the adjusted percentage.
            const auto reading = battery(receiver.exchange());
            QCOMPARE(reading.percent, 89);
            QCOMPARE(reading.status, status <= 3 ? status : -1);
            QCOMPARE(receiver.sent, expected);
            QVERIFY(receiver.matched);
        }
        fixture.replies[2][10] = 101;
        QVERIFY_THROWS_EXCEPTION(QString, battery(fixture.exchange()));
        QCOMPARE(fixture.sent, expected);
    }

    void trayCharge()
    {
        auto receiver = headset();
        const auto charge = pollCharge(receiver.exchange());
        QCOMPARE(charge.bridge, 3);
        QCOMPARE(charge.feature, 4);
        QVERIFY(charge.reading.has_value());
        QCOMPARE(charge.reading->percent, 89);
        QCOMPARE(charge.reading->status, 0);
        QCOMPARE(receiver.sent, chargeRequests);
        QVERIFY(receiver.matched);

        crosspoint::HeadsetCharge sample;
        sample.setReading(charge);
        QCOMPARE(sample.battery.value("battery").toString(), "89% · ≈45 h");
        QCOMPARE(sample.battery.value("charge").toInt(), 89);
        QVERIFY(sample.battery.value("discharging").toBool());
        for (const int status : {0, 1, 2, 3, 255}) {
            auto low = headset();
            low.replies[3][10] = 14;
            low.replies[3][12] = char(status);
            sample.setReading(pollCharge(low.exchange()));
            QCOMPARE(sample.battery.value("charge").toInt(), 14);
            QCOMPARE(sample.battery.contains("discharging"), status != 255);
            QCOMPARE(sample.battery.value("discharging").toBool(), status == 0);
            QCOMPARE(sample.battery.value("batteryStatus").toInt(), status == 255 ? -1 : status);
            QCOMPARE(sample.battery.contains("estimatedHours"), status == 0);
            const auto label = status == 1 || status == 2 ? "14% charging" : status == 3 ? "14% full"
                             : status == 0 ? "14% · ≈7 h" : "14%";
            QCOMPARE(sample.battery.value("battery").toString(), label);
        }
        // The two observed G HUB power screens show 69% at about 35 h
        // and 92% at about 46 h. Use the same half-up rounding at 1%.
        for (const auto &[percent, hours] : {std::pair{1, 1}, {69, 35}, {92, 46}, {100, 50}}) {
            auto level = headset();
            level.replies[3][10] = char(percent);
            sample.setReading(pollCharge(level.exchange()));
            QCOMPARE(sample.battery.value("estimatedHours").toInt(), hours);
        }
        QVERIFY(!crosspoint::headsetBattery(0, 0).contains("estimatedHours"));
        QVERIFY(crosspoint::headsetBattery(101, 0).isEmpty());
        QVERIFY(crosspoint::headsetBattery(-1, 0).isEmpty());

        auto disconnected = headset();
        disconnected.replies[1] = packet("51 07 00 03 0d 03 7a 00 00");
        const auto offline = pollCharge(disconnected.exchange());
        QCOMPARE(offline.bridge, 3);
        QCOMPARE(offline.feature, 0);
        QVERIFY(!offline.reading);
        sample.setReading(offline);
        QVERIFY(sample.battery.isEmpty());
        QCOMPARE(disconnected.sent, chargeRequests.first(2));
        QVERIFY(disconnected.matched);
    }

    void trayChargeReconnect()
    {
        const auto lost = packet("51 05 00 03 00 00 00");
        const auto back = packet("51 05 00 03 00 00 01");
        for (const int step : {0, 1, 2, 3}) {
            for (const bool queued : {false, true}) {
                auto receiver = headset();
                const auto reading = pollCharge([&](const QByteArray &request, const Replies &filter) {
                    const bool interrupt = receiver.sent.size() == step;
                    filter.queued(packet("51 05 00 02 00 00 00")); // Another bridge.
                    if (interrupt && queued) {
                        filter.queued(lost);
                        filter.queued(back);
                    }
                    const auto reply = receiver.exchange()(request, filter);
                    if (interrupt && !queued) {
                        filter.matches(lost);
                        filter.matches(back);
                    }
                    return reply;
                });
                QCOMPARE(reading.bridge, 3);
                QCOMPARE(reading.feature, 0);
                QVERIFY(!reading.reading);
                QVERIFY(receiver.matched);
                auto fresh = headset();
                fresh.replies[3][10] = 71;
                const auto after = pollCharge(fresh.exchange());
                QVERIFY(after.reading);
                QCOMPARE(after.reading->percent, 71);
            }
        }
    }

    void trayChargeErrors()
    {
        struct Invalid { int step; const char *reply; };
        constexpr Invalid invalid[] = {
            {0, "51 06 00 00 0a 03 00 01"}, // Editor GET
            {1, "51 06 00 03 0d 03 7a 00"}, // Truncated status
            {1, "51 08 00 03 0d 00 00 00 01 01"}, // Online mask but no radio capacity
            {1, "51 09 00 03 0d 03 7a 00 01 01 00"}, // Unknown bridge layout
            {1, "51 07 00 03 0d 03 7a 01 01"}, // Different subdevice
            {1, "51 07 00 03 0d 03 7a 00 02"}, // Unknown link state
            {2, "51 05 00 ff 03 1d 01"}, // Bridge rejected forwarding
            {2, "51 0b 00 03 10 00 06 00 00 0d 04 00 01"}, // Unsupported battery version
            {3, "51 0b 00 03 10 00 06 00 04 0a 59 59 00"}, // Editor GET
            {3, "51 0b 00 03 10 00 06 00 04 00 59 59 00"}, // Unsolicited
            {3, "51 0a 00 03 10 00 05 00 04 0d 59 59"},
            {3, "51 0b 00 03 10 00 06 00 04 0d 65 59 00"}
        };
        for (const auto &item : invalid) {
            auto receiver = headset();
            receiver.replies[item.step] = packet(item.reply);
            QVERIFY_THROWS_EXCEPTION(QString, pollCharge(receiver.exchange()));
            QCOMPARE(receiver.sent, chargeRequests.first(item.step + 1));
        }
    }

    void trayChargeEvents()
    {
        const auto link = packet("51 05 00 03 00 00 01");
        QCOMPARE(chargeEvent(link, 3, 0), ChargeEvent::Refresh);
        QCOMPARE(chargeEvent(packet("51 05 00 03 00 00 00"), 3, 4), ChargeEvent::Offline);
        QCOMPARE(chargeEvent(link, 0, 0), ChargeEvent::Ignore);
        QCOMPARE(chargeEvent(link.chopped(1), 3, 4), ChargeEvent::Ignore);
        const auto changed = packet("51 0b 00 03 10 00 06 00 04 00 59 59 02");
        QCOMPARE(chargeEvent(changed, 3, 4), ChargeEvent::Refresh);
        QCOMPARE(chargeEvent(changed, 3, 0), ChargeEvent::Ignore);
        QCOMPARE(chargeEvent(changed, 3, 5), ChargeEvent::Ignore);
        QCOMPARE(chargeEvent(changed, 2, 4), ChargeEvent::Ignore);
        const auto receiver = headset();
        for (const auto &reply : receiver.replies)
            QCOMPARE(chargeEvent(reply, 3, 4), ChargeEvent::Ignore);
        for (const auto *other : {"51 05 00 03 00 00 02", "51 05 00 03 00 01 00", "51 04 00 03 00 00",
                                  "51 0b 00 03 10 00 06 00 04 10 59 59 02",
                                  "51 0b 00 03 10 00 05 00 04 00 59 59 02",
                                  "51 0b 00 03 10 00 06 01 04 00 59 59 02",
                                  "51 0b 00 03 10 00 06 00 04 00 65 59 02",
                                  "51 0b 00 03 10 00 06 00 04 00 59 59 ff",
                                  "51 0a 00 03 10 00 05 00 04 00 59 59",
                                  "51 09 00 03 10 00 04 00 06 00 0f"})
            QCOMPARE(chargeEvent(packet(other), 3, 4), ChargeEvent::Ignore);
    }

    void consecutiveRadioEvents()
    {
        using Charge = crosspoint::HeadsetCharge;
        int pair[2];
        QVERIFY(::socketpair(AF_UNIX, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0, pair) == 0);
        Charge sample;
        sample.descriptor = pair[0];
        sample.bridge = 3;
        sample.feature = 4;
        const auto closePeer = qScopeGuard([&] { ::close(pair[1]); });
        for (const auto *hex : {"51 05 00 03 00 00 00", "51 05 00 03 00 00 01"}) {
            const auto frame = packet(hex);
            QCOMPARE(::write(pair[1], frame.constData(), frame.size()), frame.size());
        }
        QCOMPARE(sample.readEvents(), Charge::Event::Offline);
        QCOMPARE(sample.readEvents(), Charge::Event::Refresh);
        QCOMPARE(sample.readEvents(), Charge::Event::None);
    }

    void independentFeatures()
    {
        auto receiver = timer();
        // A receiver with an unsupported battery version can still have
        // a supported timer. Resolve each feature independently.
        receiver.replies = {receiver.replies[0], packet("51 0b 00 03 10 00 06 00 00 0a 04 00 01"),
                            receiver.replies[0], receiver.replies[1], receiver.replies[2]};
        const auto exchange = receiver.exchange();
        QVERIFY_THROWS_EXCEPTION(QString, battery(exchange));
        QCOMPARE(receiver.sent.size(), 2);
        QCOMPARE(autoPowerOff(exchange), 30);
        QCOMPARE(receiver.sent.mid(2), powerRequests.first(3));
        auto unsupported = timer();
        unsupported.replies[1][12] = 2;
        QVERIFY_THROWS_EXCEPTION(QString, autoPowerOff(unsupported.exchange(), 30, 15));
        QCOMPARE(unsupported.sent.size(), 2);
    }

    void powerSession()
    {
        const auto chargeIndex = packet("51 0b 00 03 10 00 06 00 00 0c 04 00 02");
        const auto charge = packet("51 0b 00 03 10 00 06 00 04 0c 59 59 02");
        auto both = timer();
        both.replies.append(chargeIndex);
        both.replies.append(charge);
        auto receiver = both;
        const auto result = power(receiver.exchange(), 30, 15);
        QVERIFY(result.minutes == 15 && result.battery && result.battery->percent == 89);
        QVERIFY(result.timerError.isEmpty() && result.batteryError.isEmpty());
        QVERIFY(receiver.matched);
        auto expected = powerRequests;
        expected.append(packet("51 0a 00 03 1a 00 05 00 00 0c 01 04"));
        expected.append(packet("51 08 00 03 1a 00 03 00 04 0c"));
        QCOMPARE(receiver.sent, expected);

        // One unsupported feature must not hide the other one.
        receiver = both;
        receiver.replies[5][12] = 1;
        auto partial = power(receiver.exchange(), 30, 15);
        QVERIFY(partial.minutes == 15 && !partial.battery && !partial.batteryError.isEmpty());
        QCOMPARE(receiver.sent, expected.first(6));
        receiver = both;
        receiver.replies = {both.replies[0], {}, chargeIndex, charge};
        const Exchange delayed = [&](const QByteArray &request, const Replies &filter) {
            if (receiver.sent.size() == 2)
                receiver.matched &= !filter.matches(both.replies[1]);
            return receiver.exchange()(request, filter);
        };
        partial = power(delayed, -1, -1);
        QVERIFY(!partial.minutes && !partial.timerError.isEmpty() && partial.battery && partial.battery->percent == 89);
        QVERIFY(receiver.matched);
        QCOMPARE(receiver.sent, expected.first(2) + expected.last(2));

        // The timer has already been verified. A radio reset during either
        // remaining exchange invalidates that earlier observation as well.
        for (int step : {5, 6}) {
            for (bool queued : {false, true}) {
                receiver = both;
                const Exchange reset = [&](const QByteArray &request, const Replies &filter) {
                    if (receiver.sent.size() == step) {
                        const auto lost = packet("51 05 00 03 00 00 00");
                        if (queued)
                            filter.queued(lost);
                        else
                            filter.matches(lost);
                    }
                    return receiver.exchange()(request, filter);
                };
                QVERIFY_THROWS_EXCEPTION(QString, power(reset, 30, 15));
                QCOMPARE(receiver.sent, expected.first(step));
            }
        }
    }

    void powerOffChanges()
    {
        for (int minutes : {0, 1, 2, 5, 10, 15, 30}) {
            QVERIFY(powerOffChoice(minutes));
            auto receiver = timer();
            auto expected = powerRequests;
            receiver.replies[4][10] = expected[3][10] = char(minutes);
            QCOMPARE(autoPowerOff(receiver.exchange(), 30, minutes), minutes);
            QCOMPARE(receiver.sent, minutes == 30 ? expected.first(3) : expected);
            QVERIFY(receiver.matched);
        }
        auto echo = timer();
        echo.replies[3] = packet("51 09 00 03 10 00 04 00 06 1a 0f");
        QCOMPARE(autoPowerOff(echo.exchange(), 30, 15), 15);
        QCOMPARE(echo.sent, powerRequests);
    }

    void powerOffGuards()
    {
        auto receiver = timer();
        for (int minutes : {-2, 3, 4, 9, 20, 31, 255, 256}) {
            QVERIFY(!powerOffChoice(minutes));
            QVERIFY_THROWS_EXCEPTION(QString, autoPowerOff(receiver.exchange(), 30, minutes));
        }
        QVERIFY_THROWS_EXCEPTION(QString, autoPowerOff(receiver.exchange(), -1, 0));
        QVERIFY_THROWS_EXCEPTION(QString, autoPowerOff(receiver.exchange(), 256, 0));
        QVERIFY(receiver.sent.isEmpty());
        QVERIFY_THROWS_EXCEPTION(QString, autoPowerOff(receiver.exchange(), 15, 0));
        QCOMPARE(receiver.sent, powerRequests.first(3));
        auto other = timer();
        other.replies[2][10] = char(180);
        QCOMPARE(autoPowerOff(other.exchange()), 180);
        auto malformed = timer();
        malformed.replies[2] = packet("51 0a 00 03 10 00 05 00 06 0a 1e 00");
        QVERIFY_THROWS_EXCEPTION(QString, autoPowerOff(malformed.exchange(), 30, 15));
        QCOMPARE(malformed.sent, powerRequests.first(3));
    }

    void unconfirmedPowerOff()
    {
        for (const auto &reply : {QByteArray{}, packet("51 09 00 03 10 00 04 00 06 1a 01"),
                                  packet("51 0a 00 03 10 00 05 00 06 1a 0f 00")}) {
            auto receiver = timer();
            receiver.replies[3] = reply;
            QVERIFY_THROWS_EXCEPTION(QString, autoPowerOff(receiver.exchange(), 30, 15));
            QCOMPARE(receiver.sent, powerRequests.first(4));
        }
        auto receiver = timer();
        receiver.replies[4][10] = 30;
        QVERIFY_THROWS_EXCEPTION(QString, autoPowerOff(receiver.exchange(), 30, 15));
        QCOMPARE(receiver.sent, powerRequests);
    }

    void readAndCompare()
    {
        Receiver read;
        QCOMPARE(sidetone(read.exchange()), 0);
        QCOMPARE(read.sent, requests.first(3));
        Receiver unchanged;
        QCOMPARE(sidetone(unchanged.exchange(), 0, 0), 0);
        QCOMPARE(unchanged.sent, requests.first(3));
        Receiver stale;
        QVERIFY_THROWS_EXCEPTION(QString, sidetone(stale.exchange(), 1, 2));
        QCOMPARE(stale.sent, requests.first(3));
    }

    void writeAndVerify()
    {
        Receiver receiver;
        QCOMPARE(sidetone(receiver.exchange(), 0, 1), 1);
        QCOMPARE(receiver.sent, requests);
        QVERIFY(receiver.matched);
    }

    void cancelAtWriteBoundary()
    {
        for (const bool power : {false, true}) {
            for (const int cancelAfter : {3, 4}) {
                auto receiver = power ? timer() : Receiver{};
                const auto &commands = power ? powerRequests : requests;
                std::stop_source stop;
                const Exchange io = [&, send=receiver.exchange()](const QByteArray &request, const Replies &filter) {
                    const auto reply = send(request, filter);
                    if (receiver.sent.size() == cancelAfter)
                        stop.request_stop();
                    return reply;
                };
                const auto apply = [&] {
                    return power ? autoPowerOff(io, 30, 15, stop.get_token()) : sidetone(io, 0, 1, stop.get_token());
                };
                if (cancelAfter == 3) {
                    // Same USB receiver, same value, but the link retired during GET.
                    QVERIFY_THROWS_EXCEPTION(QString, apply());
                    QCOMPARE(receiver.sent, commands.first(3));
                } else {
                    // A SET already sent must still get its one verification.
                    QCOMPARE(apply(), power ? 15 : 1);
                    QCOMPARE(receiver.sent, commands);
                }
                QVERIFY(receiver.matched);
            }
        }
    }

    void disconnectDuringChange()
    {
        const auto lost = packet("51 05 00 03 00 00 00");
        const auto back = packet("51 05 00 03 00 00 01");
        for (const bool power : {false, true}) {
            for (const int step : {0, 1, 2, 3, 4}) {
                // Inject once before sending and once while awaiting a reply.
                for (const bool queued : {false, true}) {
                    auto receiver = power ? timer() : Receiver{};
                    const auto &commands = power ? powerRequests : requests;
                    const Exchange io = [&](const QByteArray &request, const Replies &filter) {
                        const auto current = receiver.sent.size();
                        // A stale root lookup and a different bridge's offline
                        // notification must not invalidate this transaction.
                        filter.queued(packet("51 06 00 00 0a 02 00 05"));
                        filter.queued(packet("51 05 00 02 00 00 00"));
                        if (current == step && queued) {
                            filter.queued(lost);
                            filter.queued(back);
                        }
                        receiver.sent.append(request);
                        if (current == step && !queued) {
                            receiver.matched &= !filter.matches(lost);
                            receiver.matched &= !filter.matches(back);
                        }
                        const auto reply = receiver.replies.value(current);
                        receiver.matched &= filter.matches(reply);
                        return reply;
                    };
                    const auto apply = [&] { return power ? autoPowerOff(io, 30, 15) : sidetone(io, 0, 1); };
                    if (step < 3 || (step == 3 && queued)) {
                        QVERIFY_THROWS_EXCEPTION(QString, apply());
                        // The root lookup is required to identify our bridge.
                        const int sent = queued ? qMax(1, step) : step + 1;
                        QCOMPARE(receiver.sent, commands.first(sent));
                    } else {
                        // The one verification still runs. Even a matching
                        // value after a reconnect cannot confirm the old SET.
                        QVERIFY_THROWS_EXCEPTION(QString, apply());
                        QCOMPARE(receiver.sent, commands);
                        auto fresh = power ? timer() : Receiver{};
                        fresh.replies[2][power ? 10 : 12] = power ? 15 : 1;
                        QCOMPARE(power ? autoPowerOff(fresh.exchange()) : sidetone(fresh.exchange()), power ? 15 : 1);
                        QCOMPARE(fresh.sent, commands.first(3));
                    }
                    QVERIFY(receiver.matched);
                }
            }
        }
    }

    void discoverIndexes()
    {
        Receiver receiver;
        auto commands = requests;
        receiver.replies[0][5] = char(0x81);
        receiver.replies[1][10] = char(0x85);
        for (int i = 1; i < 5; ++i) {
            commands[i][3] = receiver.replies[i][3] = char(0x81);
            if (i > 1)
                commands[i][8] = receiver.replies[i][8] = char(0x85);
        }
        receiver.replies[4][12] = commands[3][11] = 100;
        QCOMPARE(sidetone(receiver.exchange(), 0, 100), 100);
        QCOMPARE(receiver.sent, commands);
        QVERIFY(receiver.matched);
    }

    void invalidChange()
    {
        Receiver receiver;
        QVERIFY_THROWS_EXCEPTION(QString, sidetone(receiver.exchange(), -1, 0));
        QVERIFY_THROWS_EXCEPTION(QString, sidetone(receiver.exchange(), -2, 0));
        QVERIFY_THROWS_EXCEPTION(QString, sidetone(receiver.exchange(), 101, 0));
        QVERIFY_THROWS_EXCEPTION(QString, sidetone(receiver.exchange(), 0, -2));
        QVERIFY_THROWS_EXCEPTION(QString, sidetone(receiver.exchange(), 0, 101));
        QVERIFY(receiver.sent.isEmpty());
    }

    void malformedOrUnsupported()
    {
        struct Change { int step, byte, value; };
        constexpr Change changes[] = {
            {0, 0, 0x52}, {0, 1, 63}, {0, 2, 1}, {0, 5, 0}, {0, 7, 2},
            {1, 3, 4}, {1, 4, 0x1a}, {1, 5, 1}, {1, 6, 7}, {1, 7, 1}, {1, 10, 255}, {1, 12, 2},
            {2, 8, 8}, {2, 9, 0}, {2, 10, 2}, {2, 11, 2}, {2, 12, 101}
        };
        for (const auto &change : changes) {
            Receiver receiver;
            receiver.replies[change.step][change.byte] = char(change.value);
            QVERIFY_THROWS_EXCEPTION(QString, sidetone(receiver.exchange(), 0, 1));
            QCOMPARE(receiver.sent, requests.first(change.step + 1));
        }
    }

    void contradictorySettingReplies()
    {
        const auto rejected = packet("51 0a 00 03 10 00 05 00 ff 07 1a 02");
        for (int step : {2, 3, 4}) {
            Receiver receiver;
            auto exchange = receiver.exchange();
            const Exchange io = [&](const QByteArray &request, const Replies &filter) {
                const auto reply = exchange(request, filter);
                if (receiver.sent.size() == step + 1) {
                    auto other = reply;
                    if (step == 3)
                        other = rejected;
                    else
                        ++other[12];
                    filter.matches(other);
                }
                return reply;
            };
            QVERIFY_THROWS_EXCEPTION(QString, sidetone(io, 0, 1));
            QCOMPARE(receiver.sent, requests.first(step + 1));
        }
        for (const bool queued : {false, true}) {
            Receiver receiver;
            auto exchange = receiver.exchange();
            const Exchange io = [&](const QByteArray &request, const Replies &filter) {
                if (request == requests.last() && queued)
                    filter.queued(rejected);
                const auto reply = exchange(request, filter);
                if (request == requests.last() && !queued)
                    filter.matches(rejected);
                return reply;
            };
            QVERIFY_THROWS_EXCEPTION(QString, sidetone(io, 0, 1));
            QCOMPARE(receiver.sent, requests);
        }
    }

    void neverRetryWrite()
    {
        for (const auto &ack : {QByteArray{}, packet("51 05 00 ff 03 1a 01"),
                                packet("51 0a 00 03 10 00 05 00 ff 07 1a 02"),
                                packet("51 0b 00 03 10 00 06 00 07 00 01 00 01"),
                                packet("51 09 00 03 10 00 04 00 07 1a 00")}) {
            Receiver receiver;
            receiver.replies[3] = ack;
            QVERIFY_THROWS_EXCEPTION(QString, sidetone(receiver.exchange(), 0, 1));
            QCOMPARE(receiver.sent, requests.first(4));
        }
        Receiver mismatch;
        mismatch.replies[4][12] = 0;
        QVERIFY_THROWS_EXCEPTION(QString, sidetone(mismatch.exchange(), 0, 1));
        QCOMPARE(mismatch.sent, requests);
    }
};

QTEST_GUILESS_MAIN(CenturionTest)
#include "centurion.moc"
