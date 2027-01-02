#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QMap>
#include <QString>
#include <QTest>
#include <QVariantMap>
#include <cerrno>
#include <functional>
#include <future>
#include <linux/hidraw.h>
#include <optional>
#include <poll.h>
#include <stop_token>
#include <sys/socket.h>
#include <unistd.h>
#include <utility>
import crosspoint.mouse;
import crosspoint.mousebuttons;
import crosspoint.hidpp;
import crosspoint.receivers;
import crosspoint.keycontrols;
import crosspoint.hardware;
import crosspoint.devices;
import crosspoint.support;
import crosspoint.logitech;

using namespace crosspoint::mouse;
using namespace crosspoint::hidpp;

namespace
{
QByteArray hex(const char *data)
{
    return QByteArray::fromHex(data);
}

// One queued packet per read, like a nonblocking hidraw command handle.
struct ReportPair {
    int sockets[2]{-1, -1};
    bool open() { return ::socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_NONBLOCK | SOCK_CLOEXEC, 0, sockets) == 0; }
    ~ReportPair() { for (int fd : sockets) if (fd >= 0) ::close(fd); }
    bool send(const QByteArray &frame) const
    {
        return ::send(sockets[1], frame.constData(), frame.size(), MSG_NOSIGNAL) == frame.size();
    }
    QByteArray receive(int wait = 0) const
    {
        pollfd peer{sockets[1], POLLIN, 0};
        char data[64];
        if (::poll(&peer, 1, wait) != 1)
            return {};
        const auto count = ::read(peer.fd, data, sizeof data);
        return count > 0 ? QByteArray(data, count) : QByteArray{};
    }
};

struct Mouse {
    // Shape of the G502 X LIGHTSPEED replies with a synthetic unit ID.
    QMap<int, QByteArray> features{{3, hex("020004")}, {0x2201, hex("070002")}, {0x8100, hex("090000")},
                                  {0x8110, hex("0a0000")}, {0x8060, hex("0b0000")}, {0x2121, hex("0c0000")}};
    QByteArray identity = hex("0312345678000c409fc0980000");
    QByteArray running = hex("004d504d3000001401");
    QByteArray directory = hex("0004010000020100000301000001010000050100ffff0000");
    QByteArray range = hex("000064e0326400");
    QByteArray slot = hex("0002");
    QByteArray map = hex("0102030405060708090a0b");
    int mode = 1, interval = 1, dpi = 1600, count = 11, packets = 0, writes = 0;
    int rateMask = 0x8b;
    QList<int> rateWrites;
    int wheelMode = 2, multiplier = 8, wheelWrites = 0;
    bool tracking = false, timeout = false, refuse = false, refuseStop = false, refuseMap = false;

    QByteArray reply(int feature, int fn, const QByteArray &args)
    {
        ++packets;
        if (feature == 0 && fn == 0)
            return features.value((quint8(args[0]) << 8) | quint8(args[1]));
        if (feature == 2 && fn == 0)
            return identity;
        if (feature == 2 && fn == 1)
            return args[0] == 0 ? hex("01424c314800001400") : args[0] == 1 ? running : hex("08");
        if (feature == 9 && fn == 0)
            return hex("01030105020b1000ff0a");
        if (feature == 9 && fn == 5 && args.size() == 4 && !args[0] && !args[1] && !args[2])
            return directory.mid(args[3], 16);
        if (feature == 7 && fn == 1)
            return range;
        if (feature == 7 && fn == 2)
            return QByteArray(1, 0) + char(dpi >> 8) + char(dpi);
        if (feature == 9 && fn == 2)
            return QByteArray(1, char(mode));
        if (feature == 9 && fn == 4)
            return slot;
        if (feature == 10 && fn == 0)
            return QByteArray(1, char(count));
        if (feature == 10 && fn == 3)
            return map;
        if (feature == 11 && fn == 0)
            return QByteArray(1, char(rateMask));
        if (feature == 11 && fn == 1)
            return QByteArray(1, char(interval));
        if (feature == 12 && fn == 0)
            return QByteArray(1, char(multiplier)) + char(8);
        if (feature == 12 && fn == 1)
            return QByteArray(1, char(wheelMode));

        ++writes;
        if (feature == 7 && fn == 3 && args.size() == 3 && !args[0]) {
            dpi = (quint8(args[1]) << 8) | quint8(args[2]);
            if (timeout)
                throw QStringLiteral("Lost DPI reply");
        } else if (feature == 9 && fn == 1) {
            mode = args[0];
            slot = hex("0001");
            dpi = 400;
        } else if (feature == 9 && fn == 3) {
            slot = args;
        } else if (feature == 10 && fn == 4 && args.size() == 11) {
            if (!refuseMap)
                map = args;
        } else if (feature == 10 && (fn == 1 || fn == 2)) {
            tracking = fn == 1;
            if (!tracking && refuseStop)
                throw QStringLiteral("Lost stop reply");
        } else if (feature == 11 && fn == 2 && mode == 2) {
            rateWrites.append(quint8(args[0]));
            if (!refuse)
                interval = args[0];
        } else if (feature == 12 && fn == 2 && args.size() == 1) {
            ++wheelWrites;
            wheelMode = quint8(args[0]);
        } else {
            QTest::qFail("Unexpected HID command", __FILE__, __LINE__);
            throw QStringLiteral("Unexpected command");
        }
        return {};
    }
    Request transport()
    {
        return [this](int feature, int fn, const QByteArray &data) {
            return reply(feature, fn, data).leftJustified(16, 0);
        };
    }

    void restored() const
    {
        QCOMPARE(dpi, 1600);
        QCOMPARE(mode, 1);
        QCOMPARE(slot, hex("0002"));
        QCOMPARE(interval, 1);
        QCOMPARE(map, hex("0102030405060708090a0b"));
        QVERIFY(!tracking);
    }
};
}

class MouseTest final : public QObject
{
    Q_OBJECT
    const QByteArray paired = hex("12345678");

private slots:
    void deviceReading()
    {
        Mouse dev;
        dev.slot = hex("0004");
        const auto value = inspect(dev.transport(), Model::G502X, paired);
        QCOMPARE(value.dpi, 1600);
        QCOMPARE(value.hz, 1000);
        QCOMPARE(value.mode, 1);
        QCOMPARE(value.activeSlot, 1); // The sector number is four.
        QCOMPARE(value.capacity, 5);
        QCOMPARE(value.firmware, "30.0.14");
        dev.directory[2] = 0;
        QCOMPARE(inspect(dev.transport(), Model::G502X, paired).activeSlot, 0);
        dev.running[6] = char(0xab);
        dev.mode = 2;
        dev.interval = 2;
        const auto software = inspect(dev.transport(), Model::G502X, paired);
        QCOMPARE(software.hz, 500);
        QCOMPARE(software.mode, 2);
        QCOMPARE(software.activeSlot, 0);
        QVERIFY(software.firmware.isEmpty());
        const Request changed = [&](int index, int fn, const QByteArray &data) {
            if (index == 7)
                dev.mode = 1;
            return dev.transport()(index, fn, data);
        };
        QVERIFY_THROWS_EXCEPTION(QString, inspect(changed, Model::G502X, paired));
        QCOMPARE(dev.writes, 0);
    }

    void deviceBattery()
    {
        Mouse mouse;
        mouse.features[0x1004] = hex("060003");
        QByteArray capabilities = hex("0f03").leftJustified(16, 0);
        QByteArray reply = hex("250401").leftJustified(16, 0);
        int queries = 0;
        bool swap = false;
        const Request transport = [&](int feature, int fn, const QByteArray &args) {
            if (feature != 6)
                return mouse.transport()(feature, fn, args);
            if (!args.isEmpty() || (fn != 0 && fn != 1))
                QTest::qFail("Unexpected battery command", __FILE__, __LINE__);
            if (!fn)
                return capabilities;
            ++queries;
            if (swap)
                mouse.identity[1] ^= 1;
            return reply;
        };
        const auto read = [&](const QByteArray &route) { return inspect(transport, Model::G502X, route, true); };
        QVERIFY(inspect(transport, Model::G502X, paired).battery.isEmpty());
        QCOMPARE(queries, 0);
        const auto charging = unifiedBattery(transport);
        QCOMPARE(charging.value("charge").toInt(), 37);
        QCOMPARE(charging.value("battery").toString(), "37% charging");
        QCOMPARE(charging.value("discharging"), false);
        QCOMPARE(queries, 1);
        QCOMPARE(read(paired).battery, "37% charging");
        reply[2] = 2;
        QCOMPARE(read({}).battery, "37% charging");
        reply[2] = 3;
        reply[0] = 100;
        QCOMPARE(read({}).battery, "100% full");
        reply[2] = char(0xff);
        QCOMPARE(read(paired).battery, "100%");
        reply[0] = reply[2] = 0;
        QCOMPARE(read(paired).battery, "0%");
        reply[0] = 101;
        QVERIFY(read(paired).battery.isEmpty());
        reply.resize(3);
        const auto partial = read(paired);
        QVERIFY(partial.battery.isEmpty());
        QCOMPARE(partial.dpi, 1600);
        QCOMPARE(partial.firmware, "30.0.14");
        const int before = queries;
        capabilities[1] = 1; // Discrete battery levels only.
        QVERIFY(read(paired).battery.isEmpty());
        capabilities[1] = 3;
        const auto valid = capabilities;
        capabilities.resize(2);
        QVERIFY(read(paired).battery.isEmpty());
        capabilities = valid;
        mouse.features[0x1004][2] = 4;
        QVERIFY(read(paired).battery.isEmpty());
        QCOMPARE(queries, before);
        mouse.features[0x1004][2] = 3;
        swap = true;
        QVERIFY_THROWS_EXCEPTION(QString, read({}));
        QCOMPARE(mouse.writes, 0);
    }

    void independentReadings()
    {
        Mouse mouse;
        const auto read = [&](int feature, int function, bool truncated = false) {
            return inspect([&](int index, int fn, const QByteArray &args) {
                if (index == feature && fn == function) {
                    if (!truncated)
                        throw QStringLiteral("Query rejected");
                    return QByteArray{};
                }
                return mouse.transport()(index, fn, args);
            }, Model::G502X, paired);
        };
        for (bool truncated : {false, true}) {
            const auto noDirectory = read(9, 5, truncated);
            QCOMPARE(noDirectory.mode, 1);
            QCOMPARE(noDirectory.activeSlot, 0);
            QVERIFY(noDirectory.directory.entries.isEmpty());
            QCOMPARE(noDirectory.firmware, "30.0.14");
            QCOMPARE(noDirectory.dpi, 1600);
            QCOMPARE(noDirectory.hz, 1000);
            const auto noFirmware = read(2, 1, truncated);
            QVERIFY(noFirmware.firmware.isEmpty());
            QCOMPARE(noFirmware.activeSlot, 2);
            QCOMPARE(noFirmware.dpi, 1600);
            QCOMPARE(noFirmware.hz, 1000);
            QCOMPARE(read(7, 2, truncated).dpi, 0);
            QCOMPARE(read(11, 1, truncated).hz, 0);
            QVERIFY_THROWS_EXCEPTION(QString, read(2, 0, truncated));
        }
        mouse.features.remove(0x8100);
        mouse.features.remove(0x8060);
        const auto basic = inspect(mouse.transport(), Model::G502X, paired);
        QCOMPARE(basic.firmware, "30.0.14");
        QCOMPARE(basic.dpi, 1600);
        QCOMPARE(basic.hz, 0);
        QCOMPARE(basic.mode, 0);
        QVERIFY(basic.directory.entries.isEmpty());
        const Request swapped = [&](int index, int fn, const QByteArray &args) {
            if (index == 7)
                ++mouse.identity[1];
            return mouse.transport()(index, fn, args);
        };
        QVERIFY_THROWS_EXCEPTION(QString, inspect(swapped, Model::G502X, {}));
        QCOMPARE(mouse.writes, 0);
    }

    void onboardDirectory()
    {
        Mouse mouse;
        // Directory position and sector are independent. Nonzero enable
        // flags are true. The fourth byte may be zero or erased.
        mouse.directory = hex("000401ff000200ff000302000001ff0000050100ffffffff");
        mouse.slot = hex("0005");
        const auto read = [&] { return inspect(mouse.transport(), Model::G502X, paired); };
        const auto enabled = QList<Slot>{{4, true}, {2, false}, {3, true}, {1, true}, {5, true}};
        QCOMPARE(read().directory.entries, enabled);
        QCOMPARE(read().activeSlot, 5);
        mouse.slot = hex("0002");
        QCOMPARE(read().activeSlot, 0);
        mouse.slot = hex("0001");
        QCOMPARE(read().activeSlot, 4);
        mouse.mode = 2;
        const auto software = read();
        QCOMPARE(software.directory.entries, enabled);
        QCOMPARE(software.activeSlot, 0);
        const Request denied = [&](int index, int fn, const QByteArray &data) {
            if (index == 9 && fn == 5)
                throw QStringLiteral("Unavailable");
            if (index == 9 && fn == 4)
                QTest::qFail("No active slot in software mode", __FILE__, __LINE__);
            return mouse.transport()(index, fn, data);
        };
        const auto limited = inspect(denied, Model::G502X, paired);
        QCOMPARE(limited.dpi, 1600);
        QVERIFY(limited.directory.entries.isEmpty());
        mouse.mode = 1;
        const auto valid = mouse.directory;
        mouse.directory.replace(8, 2, hex("ffff"));
        QCOMPARE(read().directory.entries, enabled.first(2));
        QCOMPARE(read().activeSlot, 0);
        for (auto sector : {"0001", "0000", "0006", "0101", "ffff"}) {
            mouse.directory = valid;
            mouse.directory.replace(0, 2, hex(sector));
            const auto broken = read();
            QCOMPARE(broken.activeSlot, 0);
            QVERIFY(broken.directory.entries.isEmpty());
            QCOMPARE(broken.dpi, 1600);
        }
        mouse.directory = valid;
        mouse.directory.replace(20, 2, hex("0000"));
        QVERIFY(read().directory.entries.isEmpty());
        QCOMPARE(mouse.writes, 0);
    }

    void slotActivation()
    {
        for (const auto &unit : {QByteArray{}, paired}) {
            Mouse mouse;
            const auto directory = inspect(mouse.transport(), Model::G502X, unit).directory;
            QByteArray data(255, char(0xff));
            data.replace(0, 13, hex("02030290010000b00460094006"));
            data.replace(32, 20, hex("800100018001000280000000000600fc90100000"));
            data.replace(160, 6, hex("a30358000000"));
            data.replace(253, 2, hex("7807"));
            const auto original = data;
            bool refuse = false, timeout = false;
            const Request io = [&](int index, int fn, const QByteArray &args) -> QByteArray {
                if (index == 9 && fn == 5 && args.size() == 4 && args[1])
                    return data.mid(quint8(args[3]), 16);
                if (index == 9 && fn == 3) {
                    if (args != hex("0004"))
                        QTest::qFail("Expected the mapped sector, not the slot number", __FILE__, __LINE__);
                    if (refuse)
                        return QByteArray(16, 0);
                    mouse.transport()(index, fn, args);
                    mouse.interval = 2;
                    mouse.dpi = 1200;
                    if (timeout)
                        throw QStringLiteral("Switch acknowledgement lost");
                    return QByteArray(16, 0);
                }
                return mouse.transport()(index, fn, args);
            };
            const auto reviewed = inspectSlot(io, unit, directory, 1).selectableImage();
            QCOMPARE(reviewed, original);
            QVERIFY(inspectSlot(io, unit, directory, 2).selectableImage().isEmpty());
            bool current = true;
            const Attached attached = [&] { return current; };
            const auto use = [&] { return activateSlot(io, unit, directory, 1, reviewed, attached); };
            QVERIFY_THROWS_EXCEPTION(QString, activateSlot(io, unit, directory, 1, {}, attached));
            QVERIFY_THROWS_EXCEPTION(QString, activateSlot(io, unit, directory, 2, reviewed, attached));
            QVERIFY_THROWS_EXCEPTION(QString, activateSlot(io, unit, directory, 6, reviewed, attached));
            auto keyboard = directory;
            keyboard.model = Model::ProXTkl;
            QVERIFY_THROWS_EXCEPTION(QString, activateSlot(io, unit, keyboard, 1, reviewed, attached));
            mouse.directory[2] = 0;
            const auto disabled = inspect(io, Model::G502X, unit).directory;
            QVERIFY(inspectSlot(io, unit, disabled, 1).selectableImage().isEmpty());
            QVERIFY_THROWS_EXCEPTION(QString, activateSlot(io, unit, disabled, 1, reviewed, attached));
            QVERIFY_THROWS_EXCEPTION(QString, use()); // Changed directory.
            mouse.directory[2] = 1;
            mouse.slot = hex("0003");
            QVERIFY_THROWS_EXCEPTION(QString, use());
            mouse.slot = hex("0002");
            mouse.mode = 2;
            QVERIFY_THROWS_EXCEPTION(QString, use());
            mouse.mode = 1;
            mouse.identity[1] = 9;
            QVERIFY_THROWS_EXCEPTION(QString, use());
            mouse.identity[1] = 0x12;
            data[39] = 4; // Middle click instead of right.
            data.replace(253, 2, hex("839a"));
            QVERIFY(inspectSlot(io, unit, directory, 1).selectableImage().isEmpty());
            QVERIFY_THROWS_EXCEPTION(QString, activateSlot(io, unit, directory, 1, data, attached));
            data = original;
            data[186] = 1; // Valid replacement with identical visible summary.
            data.replace(253, 2, hex("75da"));
            QVERIFY_THROWS_EXCEPTION(QString, use());
            data = original;
            // Cycling profiles during the final directory page invalidates
            // the preview itself, before any request to use that slot.
            int pages = 0;
            const Request cycle = [&](int index, int fn, const QByteArray &args) {
                const auto reply = io(index, fn, args);
                if (index == 9 && fn == 5 && args == hex("00000010") && ++pages == 2)
                    mouse.slot = hex("0005");
                return reply;
            };
            QVERIFY_THROWS_EXCEPTION(QString, inspectSlot(cycle, unit, directory, 1));
            QCOMPARE(mouse.slot, hex("0005"));
            QCOMPARE(mouse.writes, 0);
            mouse.slot = hex("0002");
            pages = 0;
            QVERIFY_THROWS_EXCEPTION(QString, activateSlot(cycle, unit, directory, 1, reviewed, attached));
            QCOMPARE(mouse.slot, hex("0005"));
            mouse.slot = hex("0002");
            QCOMPARE(mouse.writes, 0);
            // Replug the same unit on the same port. Everything in the
            // replies agrees but the open descriptor belongs to the old node.
            current = false;
            QVERIFY_THROWS_EXCEPTION(QString, use());
            QVERIFY_THROWS_EXCEPTION(QString, activateSlot(io, unit, directory, 1, reviewed, {}));
            QCOMPARE(mouse.writes, 0);
            current = true;
            refuse = true;
            QVERIFY_THROWS_EXCEPTION(QString, use());
            refuse = false;
            timeout = !unit.isEmpty();
            const auto after = use();
            QCOMPARE(after.activeSlot, 1);
            QCOMPARE(after.directory.active, hex("0004"));
            QCOMPARE(after.dpi, 1200); // Read the device, not the stored default.
            QCOMPARE(after.hz, 500);
            QCOMPARE(mouse.writes, 1);
            QVERIFY_THROWS_EXCEPTION(QString, use());
            QCOMPARE(mouse.writes, 1);
        }
    }

    void slotDetails()
    {
        Mouse mouse;
        mouse.directory[2] = 0; // Disabled slot 1 points to sector 4.
        const auto directory = inspect(mouse.transport(), Model::G502X, paired).directory;
        QByteArray data(255, char(0xff));
        // Synthetic format 03 with an empty second stage, unsorted speeds,
        // an unassigned button, a macro reference and a firmware action.
        data.replace(0, 13, hex("02030290010000b00460094006"));
        data.replace(32, 20, hex("800100018001000280000000000600fc90100000"));
        data.replace(160, 6, hex("a30358000000"));
        data.replace(253, 2, hex("7807")); // independent CRC-16/CCITT-FALSE
        QList<int> offsets;
        bool overlap = false;
        std::function<void()> onLast;
        const Request request = [&](int index, int fn, const QByteArray &args) {
            if (index != 9 || fn != 5 || args.size() != 4 || !args[1])
                return mouse.transport()(index, fn, args);
            if (args.left(3) != hex("000400"))
                QTest::qFail("Read beyond the inspected slot", __FILE__, __LINE__);
            const int offset = quint8(args[3]);
            offsets.append(offset);
            auto page = data.mid(offset, 16);
            if (offset == 239) {
                if (overlap)
                    page[0] = 0;
                if (onLast)
                    onLast();
            }
            return page;
        };
        const auto read = [&] { return inspectSlot(request, paired, directory, 1); };
        const auto slot = read();
        QCOMPARE(offsets, QList<int>({0, 16, 32, 48, 64, 80, 96, 112, 128, 144, 160, 176, 192, 208, 224, 239}));
        QCOMPARE(slot.levels, QList<int>({400, 1200, 2400, 1600}));
        QCOMPARE(slot.normal, 2400);
        QCOMPARE(slot.shift, 1200);
        QCOMPARE(slot.hz, 500);
        QCOMPARE(slot.name, QStringLiteral("ΣX"));
        QCOMPARE(slot.primary, 1);
        QCOMPARE(slot.buttons, QStringList({"Left click", "Right click", "Unassigned", "Macro reference", "Scroll down"}));
        QVERIFY(slot.shifted.isEmpty());
        mouse.restored();
        offsets.clear();
        for (int number : {-1, 0, 6})
            QVERIFY_THROWS_EXCEPTION(QString, inspectSlot(request, paired, directory, number));
        mouse.mode = 2;
        QVERIFY_THROWS_EXCEPTION(QString, read());
        mouse.mode = 1;
        QVERIFY(offsets.isEmpty());

        const auto valid = data;
        data[253] = 0;
        QVERIFY_THROWS_EXCEPTION(QString, read());
        data.truncate(254);
        QVERIFY_THROWS_EXCEPTION(QString, read());
        data = valid;
        overlap = true;
        QVERIFY_THROWS_EXCEPTION(QString, read());
        overlap = false;
        data[1] = 7;
        data.replace(253, 2, hex("659c"));
        QVERIFY_THROWS_EXCEPTION(QString, read());
        data = valid;
        data[2] = 1;
        data.replace(253, 2, hex("b762"));
        QCOMPARE(read().shift, 0);
        data = valid;
        data.replace(96, 44, hex("8002040480022a00800300e2800300ca8001000480010003900700009003000090040000000f00fe000f00ff"));
        data.replace(253, 2, hex("a54e"));
        const auto layers = read();
        QCOMPARE(layers.buttons, slot.buttons);
        QCOMPARE(layers.shifted, QStringList({"Alt+A", "Shift+Meta+R Shift", "Mute", "Unknown", "Middle click",
                                             "Unknown", "DPI Shift", "DPI up", "DPI down", "Macro reference", "Unknown"}));
        // Factory productivity button banks in a synthetic format 03
        // sector. G6 selects G-Shift, so its own alternate is absent.
        const auto previous = data;
        data.replace(32, 44, hex("80010001 80010002 80010004 80010008 900b0000 80010010"
                                 "90010000 90020000 900a0000 90030000 90040000"));
        data.replace(96, 44, hex("80010001 80010002 80020117 80010008 ffffffff 80010010"
                                 "8002032b 8002012b 80020127 8002011d 8002011b"));
        data.replace(253, 2, hex("ab9c"));
        const auto office = read();
        QCOMPARE(office.buttons, QStringList({"Left click", "Right click", "Middle click", "Back", "G-Shift",
                                              "Forward", "Scroll left", "Scroll right", "Cycle onboard slots", "DPI up", "DPI down"}));
        QCOMPARE(office.shifted, QStringList({"Left click", "Right click", "Ctrl+T", "Back", "", "Forward",
                                              "Ctrl+Shift+Tab", "Ctrl+Tab", "Ctrl+0", "Ctrl+Z", "Ctrl+X"}));
        data[49] = 7; // DPI Shift does not select the alternate layer.
        data.replace(253, 2, hex("340f"));
        QCOMPARE(read().shifted, office.shifted.mid(0, 4));
        data = previous;
        onLast = [&] { mouse.slot = hex("0004"); };
        QVERIFY_THROWS_EXCEPTION(QString, read());
        mouse.slot = hex("0002");
        onLast = [&] { mouse.directory[2] = 1; };
        QVERIFY_THROWS_EXCEPTION(QString, read());
        mouse.directory[2] = 0;
        onLast = [&] { mouse.identity[2] = 0; };
        QVERIFY_THROWS_EXCEPTION(QString, read());
        QCOMPARE(mouse.writes, 0);
    }

    void keyboardDimmer()
    {
        QByteArray identity = hex("0511111111000eb38240b0c352").leftJustified(16, 0);
        QByteArray range = hex("0064050300000000").leftJustified(16, 0);
        int value = 12, writes = 0, version = 0;
        bool loseReply = false, roundDown = false, swapped = false;
        const Request request = [&](int index, int function, const QByteArray &args) -> QByteArray {
            if (!index && !function && args == hex("0003"))
                return hex("020004").leftJustified(16, 0);
            if (!index && !function && args == hex("8040"))
                return (hex("1000") + char(version)).leftJustified(16, 0);
            if (index == 2 && !function && args.isEmpty())
                return identity;
            if (index == 16 && !function && args.isEmpty())
                return range;
            if (index == 16 && function == 1 && args.isEmpty())
                return (QByteArray(1, 0) + char(value)).leftJustified(16, 0);
            if (index == 16 && function == 2 && args.size() == 2 && !args[0]) {
                ++writes;
                value = quint8(args[1]) - int(roundDown);
                if (loseReply)
                    throw QStringLiteral("Timeout");
                if (swapped)
                    ++identity[1];
                return QByteArray(16, 0);
            }
            QTest::qFail("Unexpected HID command", __FILE__, __LINE__);
            return {};
        };
        const auto shown = keyboardBrightness(request);
        QCOMPARE(shown.value, 12);
        bool current = false;
        const Attached attached = [&] { return current; };
        QVERIFY_THROWS_EXCEPTION(QString, setKeyboardBrightness(request, shown, 0, attached));
        QVERIFY_THROWS_EXCEPTION(QString, setKeyboardBrightness(request, shown, 0, {}));
        QCOMPARE(writes, 0);
        current = true;
        QCOMPARE(setKeyboardBrightness(request, shown, 12, attached).value, 12);
        QVERIFY_THROWS_EXCEPTION(QString, setKeyboardBrightness(request, shown, 101, attached));
        QVERIFY_THROWS_EXCEPTION(QString, setKeyboardBrightness(request, shown, -1, attached));
        value = 25;
        QVERIFY_THROWS_EXCEPTION(QString, setKeyboardBrightness(request, shown, 0, attached));
        value = 12;
        ++identity[1];
        QVERIFY_THROWS_EXCEPTION(QString, setKeyboardBrightness(request, shown, 0, attached));
        --identity[1];
        version = 1;
        QVERIFY_THROWS_EXCEPTION(QString, setKeyboardBrightness(request, shown, 0, attached));
        version = 0;
        range[1] = 99;
        QVERIFY_THROWS_EXCEPTION(QString, setKeyboardBrightness(request, shown, 0, attached));
        range[1] = 100;
        QCOMPARE(writes, 0);
        const auto off = setKeyboardBrightness(request, shown, 0, attached);
        QCOMPARE(off.value, 0);
        const auto full = setKeyboardBrightness(request, off, 100, attached);
        QCOMPARE(full.value, 100);
        roundDown = true;
        const auto low = setKeyboardBrightness(request, full, 13, attached);
        QCOMPARE(low.value, 12);
        roundDown = false;
        loseReply = true;
        QVERIFY_THROWS_EXCEPTION(QString, setKeyboardBrightness(request, low, 50, attached));
        QCOMPARE(writes, 4); // No retry after an ambiguous write.
        loseReply = false;
        swapped = true;
        const auto refreshed = keyboardBrightness(request);
        QVERIFY_THROWS_EXCEPTION(QString, setKeyboardBrightness(request, refreshed, 80, attached));
        QCOMPARE(writes, 5);
    }

    void keyboardShortcuts()
    {
        // Synthetic virtual effects in a different order from the key
        // zone. Only the TKL's two custom selectors can be queried.
        const auto identity = hex("0511111111000eb38240b0c352").leftJustified(16, 0);
        const Directory shown{Model::ProXTkl, identity, {}, {}};
        const auto header = hex("ff00010022000403").leftJustified(16, 0);
        QMap<QByteArray, QByteArray> replies{
            {"00000003", hex("020004")}, {"0200", identity}, {"00008071", hex("080003")},
            {"0800ffff00", header}, {"0800ff000000", hex("ff00000f")},
            {"0800ff010000", hex("ff01000c")}, {"0800ff020000", hex("ff020019")},
            {"0803000020", hex("0000200103")}};
        const auto setName = [&](int slot, QByteArray bytes) {
            auto selector = hex("ff00010000");
            selector[3] = char(slot);
            for (int i = 0; i < 7; ++i) {
                selector[4] = char(i);
                replies["0800" + selector.toHex()] = selector + (i >= 4 ?
                    bytes.mid(11 * (i - 4), 11) : QByteArray(11, i ? 'x' : 1));
            }
        };
        const QString full = "0123456789abcdefghijABCDEFGHIJø";
        QCOMPARE(full.toUtf8().size(), 32);
        setName(0, full.toUtf8() + "x");
        setName(1, QByteArray("Dusk\0padding", 12));
        int pages = 0, fades = 0;
        bool replace = false, changed = false;
        QByteArray reject;
        const Request read = [&](int index, int fn, const QByteArray &args) {
            const auto key = (QByteArray(1, char(index)) + char(fn) + args).toHex();
            if (!replies.contains(key))
                QTest::qFail(qPrintable("Unexpected HID command " + key), __FILE__, __LINE__);
            if (key == reject)
                throw QStringLiteral("Timeout");
            if (key.startsWith("0800ff0001"))
                ++pages;
            if (key == "0803000020")
                ++fades;
            if (key == "0800ff00010106") {
                if (replace)
                    replies["0200"][2] = 2;
                if (changed)
                    replies["0800ffff00"][7] = 0;
            }
            return replies.value(key).leftJustified(16, 0);
        };
        const auto saved = storedLighting(read, hex("22222222"), shown);
        QCOMPARE(saved.specialEffects, QList<int>({15, 12, 25}));
        QCOMPARE(saved.customNames, QStringList({full, "Dusk"}));
        QVERIFY(saved.sleepFade && *saved.sleepFade);
        QCOMPARE(pages, 14);
        QCOMPARE(fades, 1);
        const auto wired = [&] { return storedLighting(read, {}, shown); };
        // The physical USB keyboard returned the same first five bytes
        // for all fourteen pages. Replay that framing with distinct names.
        const auto fixed = [&](int index, int fn, const QByteArray &args) {
            auto result = read(index, fn, args);
            if (args.startsWith(hex("ff0001")))
                result[3] = result[4] = 0;
            return result;
        };
        replies["0803000020"] = hex("000020011e");
        const auto shortcuts = storedLighting(fixed, {}, shown);
        QCOMPARE(shortcuts.customNames, saved.customNames);
        QVERIFY(shortcuts.sleepFade && *shortcuts.sleepFade);
        for (int slot : {0, 1}) {
            const auto key = QByteArray("0800ff00010") + QByteArray::number(slot) + "00";
            replies[key][5] = 0;
        }
        pages = 0;
        QCOMPARE(storedLighting(fixed, {}, shown).customNames, QStringList({"", ""}));
        QCOMPARE(pages, 2); // The two actual validity flags were zero.
        setName(0, full.toUtf8() + "x");
        setName(1, QByteArray("Dusk\0padding", 12));
        // Don't combine an unrelated or differently addressed page
        // with the rest of a name, even if its text looks valid.
        replies["0800ff00010005"][4] = 0;
        QCOMPARE(wired().customNames, QStringList({"", "Dusk"}));
        setName(0, full.toUtf8() + "x");
        replies["0800ff00010104"][2] = 0;
        QCOMPARE(storedLighting(fixed, {}, shown).customNames, QStringList({full, ""}));
        setName(1, QByteArray("Dusk\0padding", 12));
        replies["0803000020"] = hex("0000200200");
        const auto disabled = wired();
        QVERIFY(disabled.sleepFade && !*disabled.sleepFade);
        reject = "0803000020";
        const auto partial = wired();
        QVERIFY(!partial.sleepFade);
        QCOMPARE(partial.customNames, saved.customNames);
        for (int i = 0; i < 7; ++i) {
            reject = "0800ff0001000" + QByteArray::number(i);
            QCOMPARE(wired().customNames, QStringList({"", "Dusk"}));
        }
        reject.clear();
        for (const auto &bad : {hex("c080"), hex("4ae280ae41"), hex("410a42"), QByteArray{}}) {
            setName(0, bad);
            QCOMPARE(wired().customNames, QStringList({"", "Dusk"}));
        }
        setName(0, "Dawn");
        for (const auto &field : {"0800ff00010000", "0800ff00010003", "0800ff00010006"}) {
            replies[field][4] = 7;
            QCOMPARE(wired().customNames, QStringList({"", "Dusk"}));
            setName(0, "Dawn");
        }
        replies["0800ff00010000"][5] = 0;
        QCOMPARE(wired().customNames, QStringList({"", "Dusk"}));
        setName(0, "Dawn");
        pages = fades = 0;
        replies["0800ffff00"][4] = 0x41; // Startup and shutdown only.
        for (const char *row : {"ff010010", "ff02000c"}) {
            replies["0800ff010000"] = hex(row);
            QVERIFY(wired().customNames.isEmpty());
        }
        replies["0800ff010000"] = hex("ff01000c");
        replies["0800ff020000"] = hex("ff02000c");
        QVERIFY(wired().customNames.isEmpty());
        replies["0800ff020000"] = hex("ff020019");
        for (int count : {0, 17, 255}) {
            replies["0800ffff00"][7] = char(count);
            QVERIFY(wired().customNames.isEmpty());
        }
        QCOMPARE(pages, 0);
        QCOMPARE(fades, 0);
        replies["0800ffff00"] = header;
        replace = true;
        QVERIFY_THROWS_EXCEPTION(QString, wired());
        replace = false;
        QVERIFY_THROWS_EXCEPTION(QString, wired());
        replies["0200"] = identity;
        changed = true;
        QVERIFY_THROWS_EXCEPTION(QString, wired());
        replies["00008071"] = hex("020003");
        QVERIFY_THROWS_EXCEPTION(QString, wired());
        replies["00008071"] = hex("080004");
        QVERIFY_THROWS_EXCEPTION(QString, wired());
        QVERIFY_THROWS_EXCEPTION(QString, storedLighting(read, {}, Directory{}));
    }

    void keyboardReading()
    {
        // Paired PRO X TKL with distinct, synthetic pairing and unit IDs.
        // Reject any extra command, including the replacement mask at 4523:0.
        QMap<QByteArray, QByteArray> replies{
            {"00000003", "020004"}, {"00008100", "110000"}, {"00008060", "120000"},
            {"00001004", "060003"}, {"0600", "0f03"}, {"0601", "3f0400"},
            {"00008071", "080003"}, {"0800ffff00", "ff000100220004"}, {"080000ff00", "00000001060000"},
            {"0800000000", "00000000"}, {"0800000100", "00010001"}, {"0800000200", "0002000a"},
            {"0800000300", "00030015"}, {"0800000400", "00040016"}, {"0800000500", "00050017"},
            {"00008040", "100000"}, {"1000", "0064050300000000"}, {"1001", "000c"},
            {"000040a3", "0b0000"}, {"00004523", "0d0000"}, {"0200", "0511111111000eb38240b0c352"},
            {"020100", "01424f544000000800"}, {"020101", "050000000000012500"},
            {"020102", "004d504b2300000801"}, {"1100", "01050101010c0600ff0a"},
            {"1102", "01"}, {"1104", "0001"}, {"110500000000", "000101ffffffffffffffffffffffffff"},
            {"0b00ff0000", "ff010001"}, {"0d01", "0c"}, {"1201", "01"}};
        bool replace = false;
        const Request read = [&](int index, int fn, const QByteArray &args) {
            const auto key = (QByteArray(1, char(index)) + char(fn) + args).toHex();
            if (!replies.contains(key))
                QTest::qFail(qPrintable("Unexpected HID command " + key), __FILE__, __LINE__);
            if (replace && key == "1201")
                replies["0200"] = "0522222222000eb38240b0c352";
            return QByteArray::fromHex(replies.value(key)).leftJustified(16, 0);
        };
        const auto value = inspect(read, Model::ProXTkl, paired, true);
        QCOMPARE(value.battery, "63%");
        // The bootloader can answer even if the application entity fails.
        // Keep the other observations and retry the version on Refresh.
        const auto noFirmware = inspect([&](int index, int fn, const QByteArray &args) {
            if (index == 2 && fn == 1 && args == hex("02"))
                throw QStringLiteral("Query rejected");
            return read(index, fn, args);
        }, Model::ProXTkl, paired, true);
        QVERIFY(noFirmware.firmware.isEmpty());
        QCOMPARE(noFirmware.battery, value.battery);
        QCOMPARE(noFirmware.activeSlot, value.activeSlot);
        QCOMPARE(noFirmware.hz, value.hz);
        QCOMPARE(noFirmware.brightness, value.brightness);
        QCOMPARE(noFirmware.inverted, value.inverted);
        QCOMPARE(noFirmware.gameMode, value.gameMode);
        QCOMPARE(inspect(read, Model::ProXTkl, paired).firmware, "23.0.8");
        // Either the feature lookup or its value can time out independently.
        for (const auto &address : {paired, QByteArray{}}) {
            for (const QByteArray missing : {"000040a3", "0b00ff0000", "00004523", "0d01"}) {
                const auto observed = inspect([&](int index, int fn, const QByteArray &args) {
                    if ((QByteArray(1, char(index)) + char(fn) + args).toHex() == missing)
                        throw QStringLiteral("No device reply.");
                    return read(index, fn, args);
                }, Model::ProXTkl, address, true);
                const bool lostFn = missing == "000040a3" || missing == "0b00ff0000";
                QCOMPARE(observed.inverted, lostFn ? std::nullopt : value.inverted);
                QCOMPARE(observed.gameMode, lostFn ? value.gameMode : std::nullopt);
                QCOMPARE(observed.brightness, value.brightness);
                QCOMPARE(observed.firmware, value.firmware);
                QCOMPARE(observed.activeSlot, value.activeSlot);
                QCOMPARE(observed.hz, value.hz);
                QCOMPARE(observed.battery, value.battery);
            }
        }
        const Request malformed = [&](int index, int fn, const QByteArray &args) {
            if (index == 11)
                return hex("ff020001").leftJustified(16, 0);
            if (index == 13)
                return QByteArray{};
            return read(index, fn, args);
        };
        const auto unknown = inspect(malformed, Model::ProXTkl, paired);
        QVERIFY(!unknown.inverted && !unknown.gameMode && !unknown.locked);
        QCOMPARE(unknown.hz, value.hz);
        replace = true;
        QVERIFY_THROWS_EXCEPTION(QString, inspect(malformed, Model::ProXTkl, paired));
        replace = false;
        replies["0200"] = value.directory.identity.toHex();
        const auto recovered = inspect(read, Model::ProXTkl, paired);
        QCOMPARE(recovered.inverted, value.inverted);
        QCOMPARE(recovered.gameMode, value.gameMode);
        QCOMPARE(value.zones.size(), 1);
        QCOMPARE(value.zones.first().location, 1);
        QCOMPARE(value.zones.first().effects, QList<int>({0, 1, 10, 21, 22, 23}));
        QVERIFY(value.wholeEffects && value.wholeEffects->isEmpty());
        // C352 reported Custom, Streaming, Wave and Ripple in the virtual zone.
        replies["0800ffff00"] = "ff00010022000404";
        replies["0800ff000000"] = "ff00000c";
        replies["0800ff010000"] = "ff010013";
        replies["0800ff020000"] = "ff020016";
        replies["0800ff030000"] = "ff030017";
        replies["0601"] = "3f0401";
        const auto usb = inspect(read, Model::ProXTkl, {}, true);
        QCOMPARE(usb.battery, "63% charging");
        QVERIFY(usb.wholeEffects);
        QCOMPARE(*usb.wholeEffects, QList<int>({12, 19, 22, 23}));
        QCOMPARE(usb.zones.first().effects, value.zones.first().effects);
        // A wired response can differ. Do not reuse the paired inventory.
        replies["0800ffff00"] = "ff00010022000403";
        replies["0800ff010000"] = "ff010018";
        replies["0800ff020000"] = "ff02001b";
        replies["080000ff00"] = "0000000103";
        replies["0800000200"] = "00021234";
        const auto wired = inspect(read, Model::ProXTkl, {});
        QCOMPARE(wired.zones.size(), 1);
        QCOMPARE(wired.zones.first().effects, QList<int>({0, 1, 0x1234}));
        QVERIFY(wired.wholeEffects);
        QCOMPARE(*wired.wholeEffects, QList<int>({12, 24, 27}));
        replies["0800ff020000"] = "ff01001b";
        const auto incomplete = inspect(read, Model::ProXTkl, {});
        QVERIFY(!incomplete.wholeEffects);
        QCOMPARE(incomplete.zones.first().effects, wired.zones.first().effects);
        QCOMPARE(incomplete.firmware, value.firmware);
        replies["0800ffff00"] = "ff00010022000411";
        QVERIFY(!inspect(read, Model::ProXTkl, {}).wholeEffects);
        replies["0800ffff00"] = "ff00010022000403";
        replies["0800ff020000"] = "ff02001b";
        replies["0800000200"] = "00031234";
        const auto stale = inspect(read, Model::ProXTkl, {});
        QVERIFY(stale.zones.isEmpty());
        QCOMPARE(stale.wholeEffects, wired.wholeEffects);
        QCOMPARE(stale.firmware, value.firmware);
        QCOMPARE(stale.brightness, value.brightness);
        replies["00008071"] = "080004";
        QVERIFY(inspect(read, Model::ProXTkl, paired).zones.isEmpty());
        QCOMPARE(value.firmware, "23.0.8");
        QCOMPARE(value.dpi, 0);
        QCOMPARE(value.hz, 1000);
        QCOMPARE(value.mode, 1);
        QCOMPARE(value.capacity, 1);
        QCOMPARE(value.activeSlot, 1);
        QVERIFY(value.brightness && value.brightness->value == 12);
        QVERIFY(value.inverted && *value.inverted);
        QVERIFY(value.gameMode && !*value.gameMode && !value.locked);
        // A new profile or report-rate feature version cannot hide the
        // independently verified dimmer, switches or active firmware.
        replies["00008100"] = "110001";
        replies["00008060"] = "120001";
        const auto partial = inspect(read, Model::ProXTkl, paired);
        QCOMPARE(partial.directory.identity, value.directory.identity);
        QCOMPARE(partial.mode, 0);
        QCOMPARE(partial.hz, 0);
        QCOMPARE(partial.firmware, value.firmware);
        QCOMPARE(partial.brightness, value.brightness);
        QCOMPARE(partial.inverted, value.inverted);
        QCOMPARE(partial.gameMode, value.gameMode);
        replies["00008100"] = "110000";
        replies["00008060"] = "120000";
        // Format 05 shares the bank layout but has no mouse DPI header.
        // The second lighting record must never replace the first.
        QByteArray data(255, char(0xff));
        data[0] = 0;
        data.replace(32, 48, hex("80010100").repeated(11) + hex("000500fe"));
        data.replace(96, 16, hex("0002000000060000000500ff80020404"));
        data.replace(160, 6, hex("54004b000000"));
        data[219] = 0x16;
        const Request profile = [&](int index, int fn, const QByteArray &args) {
            if (index == 17 && fn == 5 && args.size() == 4 && args.left(3) == hex("000100"))
                return data.mid(quint8(args[3]), 16);
            return read(index, fn, args);
        };
        const auto detail = [&](const char *effect, const char *crc) {
            data.replace(208, hex(effect).size(), hex(effect));
            data.replace(253, 2, hex(crc));
            return inspectSlot(profile, paired, value.directory, 1);
        };
        const auto saved = detail("01822334", "6b68");
        QCOMPARE(saved.name, "TK");
        QCOMPARE(saved.lighting, "Fixed #822334");
        QCOMPARE(saved.background, QVariantMap({{"pattern", "fixed"}, {"baseColor", "#822334"}}));
        QCOMPARE(saved.buttons.size(), 12);
        QCOMPARE(saved.buttons.last(), "Macro reference");
        QCOMPARE(saved.shifted, QStringList({"Macro reference", "Unknown", "Unknown", "Alt+A"}));
        QVERIFY(saved.levels.isEmpty());
        QCOMPARE(saved.primary, 0);
        QCOMPARE(saved.hz, 0);
        QCOMPARE(detail("ff822334", "64e2").lighting, QString{});
        QCOMPARE(detail("00822334", "bf4b").lighting, "Off");
        QCOMPARE(detail("17822334", "207d").lighting, "Ripple");
        QCOMPARE(detail("03822334", "d30f").lighting, "Unknown");
        QVERIFY(detail("03822334", "d30f").background.isEmpty());
        QCOMPARE(detail("00822334", "bf4b").background, QVariantMap({{"pattern", "off"}}));
        QCOMPARE(detail("0a8223340bb8001e000000", "da97").background,
                 QVariantMap({{"pattern", "breathe"}, {"baseColor", "#822334"}, {"period", 3000}, {"brightness", 30}}));
        QCOMPARE(detail("1500ff0000000007d00000", "aa5a").background,
                 QVariantMap({{"pattern", "cycle"}, {"period", 2000}, {"brightness", 100},
                              {"saturation", 100}, {"reverse", false}}));
        QCOMPARE(detail("1600800000000007d03c06", "8faf").background,
                 QVariantMap({{"pattern", "wave"}, {"period", 2000}, {"brightness", 60},
                              {"saturation", 50}, {"waveDirection", "left"}}));
        QCOMPARE(detail("1600800000000007d03c01", "aa05").background.value("waveDirection").toString(), "right");
        QCOMPARE(detail("1600800000000007d03c02", "035a").background.value("waveDirection").toString(), "down");
        QCOMPARE(detail("1600800000000007d03c03", "646f").background.value("waveDirection").toString(), "out");
        QCOMPARE(detail("1600800000000007d03c07", "e89a").background.value("waveDirection").toString(), "up");
        QCOMPARE(detail("1600800000000007d03c08", "c4fb").background.value("waveDirection").toString(), "in");
        QVERIFY(detail("1600800000000007d03c04", "41c5").background.isEmpty());
        QVERIFY(detail("1600800000000007d03c05", "26f0").background.isEmpty());
        QVERIFY(detail("1600800000000007d06501", "9c35").background.isEmpty());
        QCOMPARE(detail("17822334cc000000c80000", "2fae").background,
                 QVariantMap({{"pattern", "keyboardRipple"}, {"ripplePeriod", 200},
                              {"saturation", 80}, {"rippleColor", "#822334"}}));
        QVERIFY(detail("17822334cc000000c90000", "dbe5").background.isEmpty());
        QVERIFY(detail("0a82233400000000000000", "564f").background.isEmpty());
        QVERIFY_THROWS_EXCEPTION(QString, inspectSlot(profile, paired, value.directory, 2));
        replies["1100"] = "01050101010c0600ff1a";
        QVERIFY_THROWS_EXCEPTION(QString, inspectSlot(profile, paired, value.directory, 1));
        replies["1100"] = "01050101010c0600ff0a";
        QVERIFY_THROWS_EXCEPTION(QString, inspect(read, Model::G502X, {}));
        replies["0b00ff0000"] = "ff000001";
        replies["0d01"] = "0f";
        replies["1100"] = "01050102010c0600ff0a";
        const auto other = inspect(read, Model::ProXTkl, paired);
        QVERIFY(other.inverted && !*other.inverted);
        QVERIFY(other.gameMode && *other.gameMode && other.locked);
        QCOMPARE(other.capacity, 0);
        QCOMPARE(other.activeSlot, 0);
        replies["00008040"] = "000000";
        replies["00008071"] = "000000";
        replies["000040a3"] = "000000";
        replies["00004523"] = "0d0001";
        const auto limited = inspect(read, Model::ProXTkl, paired);
        QVERIFY(!limited.gameMode && !limited.inverted && !limited.brightness);
        QCOMPARE(limited.firmware, "23.0.8");
        QCOMPARE(limited.hz, 1000);
        replace = true;
        QVERIFY_THROWS_EXCEPTION(QString, inspect(read, Model::ProXTkl, paired));
    }

    void providerHandoff()
    {
        using namespace crosspoint::hardware;
        QTemporaryDir bus, home;
        QVERIFY(bus.isValid() && home.isValid());
        const auto attach = [&](const QString &node) {
            const auto path = bus.filePath(node);
            QVERIFY(QDir().mkpath(path + "/hidraw/hidraw1"));
            QFile event(path + "/uevent");
            QVERIFY(event.open(QIODevice::WriteOnly));
            event.write("HID_PHYS=usb-test/input2\nHID_UNIQ=12345678\n");
        };
        // Same port, PID, transport serial, physical serial and displayed name.
        // These readers have no hardware access.
        auto logitech = crosspoint::logitechProvider();
        logitech.identify = [](const QString &, const QString &, bool) {
            return crosspoint::UnitFacts{QStringLiteral("12345678")};
        };
        static bool replacement, failed;
        replacement = failed = false;
        const crosspoint::DeviceProvider family{
            .vendor = 0x1234,
            .route = [](UsbId id) -> std::optional<Route> {
                if ((id.product & 0xff00) != 0xc000)
                    return {};
                const bool cable = id.product & 1;
                return Route{.command = 2, .model = {
                    .kind = Kind::Mouse, .transport = cable ? Transport::Cable : Transport::Radio,
                    .family = "pointer", .name = "G502 X", .link = cable ? "Wired" : "USB",
                    .services = {.identity = true, .battery = true, .cableBattery = cable, .sensitivity = true}}};
            },
            .identify = [](const QString &, const QString &, bool) {
                if (failed)
                    return crosspoint::UnitFacts{};
                return crosspoint::UnitFacts{replacement ? QStringLiteral("87654321") : QStringLiteral("12345678")};
            },
            .battery = [](const QString &, const QString &, std::stop_token) {
                return crosspoint::batteryReading(52, crosspoint::ChargeState::Charging);
            }
        };
        crosspoint::Inventory inventory({family, logitech});
        attach("0003:046D:C098.0001");
        attach("0003:1234:C098.0002");
        const auto scan = [&] { return inventory.connected(bus.path(), home.path()); };
        const auto initial = scan();
        QCOMPARE(initial.size(), 2);
        const auto byVendor = [](const QVariantList &list, int vendor = 0x1234) {
            for (const auto &value : list) {
                const auto row = value.toMap();
                if (traits(row).id.vendor == vendor)
                    return row;
            }
            return QVariantMap{};
        };
        const auto real = byVendor(initial, logitech.vendor);
        const auto radio = byVendor(initial);
        QCOMPARE(real["uid"], crosspoint::deviceId("C098", "12345678"));
        QVERIFY(radio["verified"].toBool() && real["verified"].toBool());
        QVERIFY(radio["uid"] != real["uid"]);
        QVERIFY(traits(radio).radio());
        QVERIFY(!traits(radio).services.assignments);
        QVERIFY(!radio["batteryAction"].toBool());
        QVERIFY(traits(radio).mouseOutput(false));
        QVERIFY(!traits(radio).mouseOutput(true));
        QVERIFY(traits(real).mouseOutput(true));
        // The second vendor implements discovery and battery, not HID++.
        QCOMPARE(inventory.adapter(traits(real)), crosspoint::DeviceAdapter::Hidpp);
        QCOMPARE(inventory.adapter(traits(radio)), crosspoint::DeviceAdapter::None);
        QCOMPARE(crosspoint::Inventory({logitech, logitech}).adapter(traits(real)), crosspoint::DeviceAdapter::None);
        QCOMPARE(crosspoint::deviceInstrument(real), "mouse");
        QVERIFY(crosspoint::deviceInstrument(radio).isEmpty());
        QVERIFY(crosspoint::acceptsGrant(real, Kind::Mouse, crosspoint::InputGrant::Sensitivity));
        QVERIFY(!crosspoint::acceptsGrant(radio, Kind::Mouse, crosspoint::InputGrant::Sensitivity));
        QVERIFY(!real["batteryAction"].toBool());
        const UsbId wireless{logitech.vendor, 0x409f};
        auto wirelessModel = crosspoint::logitech::product(wireless)->description();
        wirelessModel.link = "USB";
        QVERIFY(describe(wireless, wirelessModel)["batteryAction"].toBool());
        QVERIFY(inventory.wiredBattery(bus.path(), radio["instance"].toString(), {}).isEmpty());
        auto renamed = radio;
        renamed["page"] = 2;
        renamed["kind"] = "Headset";
        renamed["name"] = "Other";
        renamed["link"] = "USB receiver";
        const auto summary = crosspoint::deviceSummary(renamed);
        QCOMPARE(summary["profilePanels"].toArray(), QJsonArray{"sensitivity"});
        QCOMPARE(summary["lockablePanels"], summary["profilePanels"]);
        QVERIFY(!summary.contains("endpoint") && !summary.contains("deviceTraits") && !summary.contains("instance"));
        QVERIFY(!traits(renamed).services.audio);
        auto detached = renamed;
        detached["online"] = false;
        QCOMPARE(crosspoint::deviceSummary(detached)["profilePanels"], summary["profilePanels"]);
        detached["provisional"] = true;
        QVERIFY(crosspoint::devicePanels(detached).isEmpty());
        const auto remembered = saved(Kind::Mouse);
        QVERIFY(crosspoint::devicePanels(remembered).isEmpty());
        QCOMPARE(crosspoint::devicePanels(remembered, {"rate", "lighting"}).size(), 1);
        QVERIFY(crosspoint::deviceInstrument(remembered).isEmpty());
        const auto renamedScan = crosspoint::resolveConnections({renamed}, home.path(),
            [](const QVariantMap &) { return QStringLiteral("12345678"); });
        QCOMPARE(byVendor(renamedScan)["uid"], radio["uid"]);
        QVERIFY(byVendor(renamedScan)["verified"].toBool());
        attach("0003:1234:C099.0003");
        const auto both = scan();
        QCOMPARE(both.size(), 2);
        const auto wired = byVendor(both);
        QCOMPARE(wired["uid"], radio["uid"]);
        const auto id = radio["uid"].toString();
        QCOMPARE(inventory.control(bus.path(), home.path(), id)["endpoint"], wired["endpoint"]);
        QVERIFY(inventory.control(bus.path(), home.path(), id, radio["endpoint"].toString()).isEmpty());
        QVERIFY(traits(wired).cable());
        QCOMPARE(inventory.wiredBattery(bus.path(), wired["instance"].toString(), {})["charge"], 52);
        const auto power = byVendor(inventory.power(bus.path(), home.path()));
        QCOMPARE(power["uid"], radio["uid"]);
        QVERIFY(!power.contains("endpoint") && !power.contains("route"));
        const auto passive = crosspoint::inspectConnections(inventory.scan(bus.path(), Survey::Detailed), home.path(), {});
        QCOMPARE(passive.size(), 2);
        QCOMPARE(byVendor(passive)["uid"], radio["uid"]);
        QVERIFY(!byVendor(passive).contains("endpoint"));
        QVERIFY(QDir(bus.filePath("0003:1234:C099.0003")).removeRecursively());
        const auto endpoint = radio["endpoint"].toString();
        failed = true;
        const auto pending = byVendor(inventory.connected(bus.path(), home.path(), nullptr, endpoint));
        QVERIFY(pending["retryIdentity"].toBool());
        QVERIFY(!pending.contains("endpoint") && !pending["identified"].toBool());
        QVERIFY(inventory.control(bus.path(), home.path(), id).isEmpty());
        failed = false;
        QCOMPARE(byVendor(scan())["uid"], id);
        // A fresh request for continuous output has no pinned endpoint.
        // The receiver can be reassigned without a timeout or a new node.
        replacement = true;
        QVERIFY(inventory.control(bus.path(), home.path(), id).isEmpty());
        const auto replaced = byVendor(scan());
        QVERIFY(replaced["verified"].toBool());
        QVERIFY(inventory.control(bus.path(), home.path(), id, endpoint).isEmpty());
        QVERIFY(replaced["uid"] != radio["uid"] && replaced["uid"] != real["uid"]);
        crosspoint::Inventory conflict({family, family});
        QVERIFY(conflict.scan(bus.path(), Survey::Detailed).isEmpty());
    }

    void legacyProviderLayout()
    {
        QTemporaryDir bus, home;
        QVERIFY(bus.isValid() && home.isValid());
        const auto path = bus.filePath("0003:046D:C352.0001");
        QVERIFY(QDir().mkpath(path + "/hidraw/hidraw1"));
        QFile event(path + "/uevent");
        QVERIFY(event.open(QIODevice::WriteOnly));
        event.write("HID_PHYS=usb-test/input2\nHID_UNIQ=00-ab-cd-ef\n");
        event.close();
        // The profile and its grants predate provider registration.
        const auto owner = crosspoint::deviceId("40B0", "paired");
        const auto unit = crosspoint::deviceId("PRO X TKL", "12345678");
        const auto usb = crosspoint::deviceId("C352", "00ABCDEF");
        QFile record(home.filePath("connections.json"));
        QVERIFY(record.open(QIODevice::WriteOnly));
        const QJsonObject prior{{"id", owner}, {"LIGHTSPEED", owner}, {"USB", usb}};
        const auto initial = QJsonDocument(QJsonObject{{unit, prior}}).toJson();
        record.write(initial);
        record.close();
        static int reads;
        reads = 0;
        auto adapter = crosspoint::logitechProvider();
        adapter.identify = [](const QString &, const QString &, bool layout) {
            crosspoint::UnitFacts result{QStringLiteral("12345678")};
            if (layout && ++reads > 1)
                result.layout = 2;
            return result;
        };
        crosspoint::Inventory inventory({adapter});
        const auto scan = [&] { return inventory.connected(bus.path(), home.path()).value(0).toMap(); };
        const auto waiting = scan();
        QCOMPARE(waiting["uid"], owner);
        QCOMPARE(waiting["route"], usb);
        QVERIFY(waiting["verified"].toBool() && waiting["retryIdentity"].toBool());
        QVERIFY(crosspoint::keyboardLayoutPending(waiting));
        const auto ready = scan();
        QCOMPARE(ready["uid"], owner);
        QVERIFY(!ready.contains("retryIdentity"));
        QVERIFY(!crosspoint::keyboardLayoutPending(ready));
        QCOMPARE(ready["keyboardLayout"], 2);
        QCOMPARE(scan()["uid"], owner);
        QCOMPARE(reads, 2);
        QVERIFY(record.open(QIODevice::ReadOnly));
        QCOMPARE(record.readAll(), initial);
    }

    void compatibleFamily()
    {
        namespace logitech = crosspoint::logitech;
        using namespace crosspoint::hardware;
        // An extra product can use an existing family without copying its
        // identity check, profile ownership or old per-route disk key.
        const logitech::Product sibling{{logitech::vendor, 0x9999}, logitech::proXTkl,
                                       logitech::Link::Cable, "Another label", 0};
        const auto *radio = logitech::product({logitech::vendor, 0x40b0});
        QVERIFY(radio);
        const auto wired = traits(describe(sibling.id, sibling.description()));
        const auto wireless = traits(describe(radio->id, radio->description()));
        QCOMPARE(wired.unitKey, wireless.unitKey);
        QVERIFY(wired.services.lighting && wireless.services.lighting);
        QVERIFY(!wired.services.sensitivity && wired.services.cableBattery && !wireless.services.cableBattery);
        QCOMPARE(sibling.routeKey(), "usb:046d:route:9999");
        QCOMPARE(radio->routeKey(), "40B0");
        QVERIFY(!logitech::route(sibling.id)); // No actual product was registered.
        QCOMPARE(crosspoint::deviceAdapter(wired), crosspoint::DeviceAdapter::None);
        QCOMPARE(crosspoint::deviceAdapter(wireless), crosspoint::DeviceAdapter::Hidpp);
        const auto keyboard = [](int, int, const QByteArray &) {
            return hex("0511111111000eb38240b0c352").leftJustified(16, 0);
        };
        QVERIFY(!deviceInfo(keyboard, 2, Model::ProXTkl, {}).isEmpty());
        QVERIFY_THROWS_EXCEPTION(QString, deviceInfo(keyboard, 2, Model::G502X, {}));
        QVERIFY_THROWS_EXCEPTION(QString, deviceInfo(keyboard, 2, static_cast<Model>(99), {}));
    }

    void deviceOperations()
    {
        namespace logitech = crosspoint::logitech;
        using namespace crosspoint::hardware;
        using crosspoint::InputGrant;
        const auto &keyboard = logitech::products[0];
        auto model = keyboard.description();
        model.services.assignments = false;
        auto row = describe(keyboard.id, model);
        row.insert(QVariantMap{{"uid", "sample"}, {"online", true}, {"identified", true}});
        QVERIFY(crosspoint::acceptsGrant(row, Kind::Keyboard, InputGrant::Lighting));
        QVERIFY(!crosspoint::acceptsGrant(row, Kind::Keyboard, InputGrant::Assignments));
        QVERIFY(!crosspoint::acceptsGrant(row, Kind::Mouse, InputGrant::Sensitivity));
        QCOMPARE(crosspoint::devicePanels(row).size(), 2);
        for (const auto field : {"provisional", "unconfirmed"}) {
            row.insert(field, true);
            QVERIFY(!crosspoint::acceptsGrant(row, Kind::Keyboard, InputGrant::Lighting));
            row.remove(field);
        }
        row["online"] = false;
        QVERIFY(!crosspoint::acceptsGrant(row, Kind::Keyboard, InputGrant::Lighting));
        QCOMPARE(crosspoint::devicePanels(row).size(), 2);

        const auto *receiver = logitech::product(logitech::headset);
        QVERIFY(receiver);
        auto info = traits(receiver->id, receiver->description());
        QVERIFY(crosspoint::headsetAudio(info));
        QVERIFY(crosspoint::headsetBatteryReader(info));
        info.services.audio = false;
        QVERIFY(!crosspoint::headsetAudio(info));
        QVERIFY(crosspoint::headsetBatteryReader(info));
        info.services.audio = true;
        info.services.battery = false;
        QVERIFY(crosspoint::headsetAudio(info));
        QVERIFY(!crosspoint::headsetBatteryReader(info));
        info.services.battery = true;
        info.id.vendor = 0x1234;
        QVERIFY(!crosspoint::headsetAudio(info));
        QVERIFY(!crosspoint::headsetBatteryReader(info));
    }

    void hardwareProviders()
    {
        using namespace crosspoint::hardware;
        namespace logitech = crosspoint::logitech;
        QTemporaryDir root;
        QVERIFY(root.isValid());
        const auto add = [&](QString node, int number) {
            const auto path = root.filePath(node);
            QVERIFY(QDir().mkpath(path + "/hidraw/hidraw1"));
            QFile event(path + "/uevent");
            QVERIFY(event.open(QIODevice::WriteOnly));
            event.write("HID_PHYS=usb-port/input" + QByteArray::number(number) + "\nHID_UNIQ=00-ab-cd-ef\n");
        };
        add("0003:046D:C098.0001", 2);
        add("0003:1234:C098.0002", 2); // same port, product and serial
        add("0003:1234:C098.0003", 4);
        add("0003:1234:C071.0004", 4);
        add("0003:1234:A071.0005", 4);
        // A second provider supports one family with a different control
        // interface. No per-model table and no access to typing events.
        const auto resolve = [](UsbId id) -> std::optional<Route> {
            if (id.vendor == 0x1234 && (id.product & 0xff00) == 0xc000)
                return Route{.order = 10, .command = 4};
            return logitech::route(id);
        };
        const auto list = scan(root.path(), resolve, Survey::Detailed);
        QCOMPARE(list.size(), 3);
        QVERIFY(list[0].unique && list[1].unique && list[2].unique);
        QCOMPARE(list[0].serial, "00ABCDEF");
        QCOMPARE(list[2].serial, "00-ab-cd-ef");
        QVERIFY(list[2].endpoint.contains("C098.0003/"));
        QVERIFY(list[2].inputDirectory.isEmpty());
        QVERIFY(!logitech::endpoint(list[2].endpoint, logitech::Kind::Mouse));
        QVERIFY(!logitech::endpoint(list[0].endpoint, logitech::Kind::Keyboard));
        QVERIFY(logitech::endpoint(list[0].endpoint, logitech::Kind::Mouse));
        QCOMPARE(*logitech::commandDevice(list[0].endpoint).family.hidpp, Model::G502X);
        QVERIFY_THROWS_EXCEPTION(QString, logitech::commandDevice(list[0].endpoint, Model::ProXTkl));
        QVERIFY_THROWS_EXCEPTION(QString, logitech::commandDevice(list[2].endpoint));
        QVERIFY_THROWS_EXCEPTION(QString, logitech::commandDevice("/0003:046D:0AF7.1/hidraw/hidraw3"));
        QVERIFY_THROWS_EXCEPTION(QString, logitech::commandDevice("/0003:046D:1234.1/hidraw/hidraw3"));
        for (const auto *code : {"C352", "40B0"}) {
            const auto path = QStringLiteral("/0003:046D:%1.1/hidraw/hidraw2").arg(code);
            QCOMPARE(*logitech::commandDevice(path).family.hidpp, Model::ProXTkl);
            QVERIFY_THROWS_EXCEPTION(QString, logitech::commandDevice(path, Model::G502X));
        }
        QVERIFY(!logitech::endpoint("/unclassified/hidraw/hidraw1", logitech::Kind::Mouse));
        QCOMPARE(scan(root.path(), logitech::route, Survey::Basic).size(), 1);
        for (const auto &item : scan(root.path(), resolve, Survey::Power))
            QVERIFY(item.inputDirectory.isEmpty() && item.endpoint.isEmpty());
        add("0003:1234:C098.0006", 4);
        const auto ambiguous = scan(root.path(), resolve, Survey::Detailed).last();
        QVERIFY(ambiguous.ambiguous && !ambiguous.unique && ambiguous.endpoint.isEmpty());
    }

    void childAddress()
    {
        QCOMPARE(address(0xc352, "usb-device/input2"), 255);
        QCOMPARE(address(0xc352, "usb-device/input0"), 0);
        QCOMPARE(address(0x40b0, "usb-device/input2:1"), 1);
        QCOMPARE(address(0x40b0, "usb-device/input2:6"), 6);
        QCOMPARE(address(0x40b0, "usb-device/input2:7"), 0);
        QCOMPARE(address(0x40b0, "usb-device/input2"), 0);
        QCOMPARE(address(0xc098, "usb-device/input2"), 255);
        QCOMPARE(address(0xc098, "usb-device/input2:1"), 0);
        QCOMPARE(address(0x409f, "usb-device/input2:1"), 1);
        QCOMPARE(address(0x409f, "usb-device/input2:2"), 2);
        QCOMPARE(address(0x409f, "usb-device/input2:11"), 0);
        QCOMPARE(address(0x409f, "usb-device/input2:0"), 0);
        QCOMPARE(address(0x409f, "usb-device/input0:1"), 0);
        QCOMPARE(address(0x409f, "usb-device/input2"), 0);
        QCOMPARE(address(0xc547, "usb-device/input2"), 0);
        const auto pressed = hex("11020a000611").leftJustified(20, 0);
        QCOMPARE(buttons(pressed, 2, 10), 0x610);
        QCOMPARE(buttons(hex("11020a00ffff").leftJustified(20, 0), 2, 10), 0x7fc);
        QCOMPARE(buttons(hex("11ff0a0001ec").leftJustified(20, 0), 255, 10), 0x1ec);
        QCOMPARE(buttons(hex("02020a0000000000"), 2, 10), int(Ignore));
        QCOMPARE(buttons(hex("01010a000010").leftJustified(20, 0), 1, 10), int(Ignore));
        QCOMPARE(buttons(pressed, 1, 10), int(Ignore));
        QCOMPARE(buttons(pressed, 255, 10), int(Ignore));
        QCOMPARE(buttons(pressed, 2, 11), int(Ignore));
        QCOMPARE(buttons(hex("11020a060610").leftJustified(20, 0), 2, 10), int(Ignore));
        QCOMPARE(buttons(hex("11020a00").leftJustified(20, 0), 2, 10), 0);
        QCOMPARE(buttons(hex("11ff0a000400").leftJustified(20, 0), 255, 10), 0x400);
        QCOMPARE(buttons(pressed.chopped(1), 2, 10), int(Lost));
        QCOMPARE(buttons(hex("10024000000000"), 2, 10), int(Lost));
        QCOMPARE(buttons(hex("10014100000000"), 2, 10), int(Ignore));
    }

    void modeReports()
    {
        for (int address : {0xff, 2}) {
            const auto report = [address](const char *payload) {
                return (QByteArray(1, 0x11) + char(address) + hex(payload)).leftJustified(20, 0);
            };
            const auto onboard = report("092901");
            QCOMPARE(buttons(onboard, address, 10, 9), int(RecheckMode));
            QCOMPARE(buttons(report("0915"), address, 10, 9), int(RecheckMode));
            QCOMPARE(buttons(report("092902"), address, 10, 9), int(Ignore));
            QCOMPARE(buttons(report("092001"), address, 10, 9), int(Ignore));
            QCOMPARE(buttons(onboard, 1, 10, 9), int(Ignore));
            QCOMPARE(buttons(onboard, address, 10, 8), int(Ignore));
            QCOMPARE(buttons(onboard.chopped(1), address, 10, 9), int(Ignore));
            QCOMPARE(buttons(report("0a000610"), address, 10, 9), 0x610);
        }
    }

    void wheelReports()
    {
        for (int address : {0xff, 2}) {
            const auto report = [address](const char *payload) {
                auto packet = hex("11000c00") + hex(payload);
                packet[1] = char(address);
                return packet.leftJustified(20, 0);
            };
            WheelReader wheel(12, 8);
            const auto read = [&](const char *data) { return wheel.consume(report(data), address); };
            QCOMPARE(read("1f0005"), 0); // Periods do not scale the delta.
            QCOMPARE(read("11000d"), 2);
            QCOMPARE(read("110006"), 1);
            QCOMPARE(read("10fffa"), 0);
            QCOMPARE(read("10fff6"), -2);
            QCOMPARE(read("110007"), 0);
            QCOMPARE(read("11ffff"), 0); // Reversal drops the old fraction.
            QCOMPARE(read("11fff9"), -1);
            QCOMPARE(read("110004"), 0);
            wheel.reset();
            QCOMPARE(read("110004"), 0);
            QCOMPARE(read("010002"), 2); // Low resolution is already in detents.
            QCOMPARE(read("110004"), 0);
            QCOMPARE(read("008000"), -32);
            QCOMPARE(read("007fff"), 32);
            QCOMPARE(read("010000"), 0);
            auto packet = report("110008");
            QCOMPARE(wheel.consume(packet, address == 2 ? 0xff : 2), 0);
            QCOMPARE(wheel.consume(packet.chopped(1), address), WheelReader::Lost);
            QCOMPARE(read("210008"), WheelReader::Lost);
            packet[0] = 0x10;
            QCOMPARE(wheel.consume(packet, address), WheelReader::Lost);
            QCOMPARE(wheel.consume(packet.left(7), address), 1);
        }
        WheelReader wheel(12, 8);
        const auto read = [&](const char *data) { return wheel.consume(hex(data).leftJustified(20, 0), 2); };
        QCOMPARE(read("02020c00110008"), 0); // Ordinary HID mouse.
        QCOMPARE(read("11020a00110008"), 0); // 8110 buttons.
        QCOMPARE(read("11020c08110008"), 0); // F0 reply.
        QCOMPARE(read("11020c1000"), 0); // Ratchet notification.
        QCOMPARE(read("11020c1f03"), 0);
        QCOMPARE(read("11020c1f02"), WheelReader::Lost); // Observed return to HID.
        QCOMPARE(read("11020c2f02"), WheelReader::Lost); // Kernel write.
        QCOMPARE(read("11020c2403"), WheelReader::Lost); // Other userspace writer.
        QCOMPARE(wheel.consume(hex("10024100000000"), 2), WheelReader::Lost);
        QCOMPARE(wheel.consume(hex("10014100000000"), 2), 0);
        QCOMPARE(WheelReader(12, 0).consume(hex("10020c00110008"), 2), WheelReader::Lost);
    }

    void replyIdentity()
    {
        const auto parse = [](const QByteArray &data) { return reply(data, 2, 10, 0x86); };
        const auto packet = hex("11020a86").leftJustified(20, 0x3d);
        QCOMPARE(parse(packet), packet.mid(4));
        QVERIFY(parse({}).isEmpty());
        QVERIFY(parse(packet.chopped(1)).isEmpty());
        QVERIFY(parse(packet + 'x').isEmpty());
        for (const auto *header : {"10020a86", "02020a86", "11010a86", "11020986", "11020a87"})
            QVERIFY(parse(hex(header) + packet.mid(4)).isEmpty());
        QVERIFY(parse(hex("1002ff0a870200")).isEmpty());
        QVERIFY(parse(hex("1102ff0a860200")).isEmpty());
        QVERIFY_THROWS_EXCEPTION(QString, parse(hex("1002ff0a860200")));
        QVERIFY_THROWS_EXCEPTION(QString, parse(hex("1102ff0a860200").leftJustified(20, 0)));
        QCOMPARE(reply(hex("11ff0a86") + packet.mid(4), 255, 10, 0x86), packet.mid(4));
    }

    void receiverSurveyEvents()
    {
        using namespace crosspoint::receivers;
        using Exchange = std::pair<const char *, const char *>;
        const Children children{{1, 0x40b0}, {2, 0x409f}};
        const QList<Exchange> legacy{{"10ff000b000300", "10ff8f000b0100"},
                                     {"10ff83b5030000", "11ff83b503123456780002000002"},
                                     {"10ff83b5200000", "11ff83b520000040b0"},
                                     {"10ff83b5210000", "11ff83b5210000409f"}};
        const QList<Exchange> feature{{"10ff000b000300", "10ff000b000000"},
                                      {"10ff000c189400", "10ff000c070000"},
                                      {"10ff0711000000", "11ff0711000002"},
                                      {"10ff0762010000", "11ff0762017140b0"},
                                      {"10ff0763020000", "11ff07630203409f"}};
        const QList<Exchange> end{{"10ff8102000000", "10ff810200011c"},
                                  {"10ff81f1010000", "10ff81f1010402"},
                                  {"10ff81f1020000", "10ff81f1020009"}};
        for (const auto &script : {legacy + end, feature + end}) {
            ReportPair pair;
            QVERIFY(pair.open());
            auto check = [&](int interrupt, const QByteArray &event) {
                if (interrupt == -1)
                    QVERIFY(pair.send(event));
                auto survey = std::async(std::launch::async, [&] {
                    return inspectChannel(children, pair.sockets[0]);
                });
                for (int i = 0; i <= interrupt && i < script.size(); ++i) {
                    const auto &[query, reply] = script.at(i);
                    QCOMPARE(pair.receive(1000), hex(query));
                    if (i == interrupt) {
                        QVERIFY(pair.send(event));
                        break;
                    }
                    // Irrelevant child traffic and events with a different
                    // protocol must not interrupt a valid survey.
                    QVERIFY(pair.send(hex("10010700000000")));
                    QVERIFY(pair.send(hex("10014001000000")));
                    QVERIFY(pair.send(hex("10024102000000")));
                    QVERIFY(pair.send(hex("10074104009f40")));
                    auto packet = hex(reply);
                    if (packet.front() == 0x11)
                        packet = packet.leftJustified(20, 0);
                    QVERIFY(pair.send(packet));
                }
                const auto result = survey.get();
                QVERIFY(pair.receive().isEmpty());
                if (interrupt < script.size()) {
                    QVERIFY(result.contains("issue"));
                    QVERIFY(!result.contains("records"));
                    QVERIFY(!result.contains("connections"));
                    QVERIFY(!result.contains("capacity"));
                } else {
                    QVERIFY(!result.contains("issue"));
                    QCOMPARE(result["capacity"], 2);
                    QCOMPARE(result["connections"], 1);
                    QCOMPARE(result["firmware"], "4.2.9");
                    QCOMPARE(result["records"].toList().size(), 2);
                }
            };
            for (auto event : {"10024002000000", "1001410402b040", "10024104429f40",
                               "10ff4a01000000", "10ff4a00000000"}) {
                for (int step = -1; step < script.size(); ++step)
                    check(step, hex(event));
                // Recovery is a fresh survey. Never replay a failed command.
                check(script.size(), {});
            }
        }
    }

    void pendingReports()
    {
        for (int target : {0xff, 2}) {
            ReportPair pair;
            QVERIFY(pair.open());
            const auto header = QByteArray(1, 0x11) + char(target);
            for (auto purpose : {Channel::Purpose::Control, Channel::Purpose::Identify}) {
                // Put both an error and an old sensor value ahead of the
                // new reply for every possible software ID.
                for (int id = 1; id <= 14; ++id) {
                    const char command = char(0x20 | id);
                    QVERIFY(pair.send((header + hex("ff07") + command + char(2)).leftJustified(20, 0)));
                    QVERIFY(pair.send((header + char(7) + command + hex("0004b0")).leftJustified(20, 0)));
                }
                Channel channel(pair.sockets[0], target, purpose);
                auto answer = std::async(std::launch::async, [&] { return channel.request(7, 2); });
                const auto request = pair.receive(1000);
                QCOMPARE(request.size(), 20);
                QCOMPARE(request.left(3), hex("11ff07"));
                const int id = request[3] & 15;
                QVERIFY(purpose == Channel::Purpose::Identify ? id == 13 || id == 14 : id >= 1 && id <= 12);
                QVERIFY(pair.send(hex("10014100000000"))); // different receiver slot
                QVERIFY(pair.send((header + request.mid(2, 2) + hex("0007d0")).leftJustified(20, 0)));
                QCOMPARE(answer.get(), hex("0007d0").leftJustified(16, 0));
                QVERIFY(pair.receive().isEmpty());
            }
        }
    }

    void functionRowSetup()
    {
        for (int target : {0xff, 2}) {
            ReportPair pair;
            QVERIFY(pair.open());
            const auto header = QByteArray(1, 0x11) + char(target);
            const auto send = [&](const char *packet) {
                return pair.send((header + hex(packet)).leftJustified(20, 0));
            };
            const auto check = [&](bool inverted) {
                return clearPending(pair.sockets[0], target, [&](const QByteArray &packet) {
                    return crosspoint::fnRow::changed(packet, target, 11, {0, inverted, true, 1});
                });
            };
            // Replies, another host and key masks received before activation
            // cannot start an action. A real state change requires a fresh GET.
            QVERIFY(send("0b0100000101"));
            QVERIFY(send("0b0001000101"));
            QVERIFY(send("0e000300"));
            QVERIFY(send("0b0000010101"));
            QCOMPARE(check(true), Readiness::Ready);
            char byte;
            QVERIFY(::recv(pair.sockets[0], &byte, 1, MSG_DONTWAIT) == -1 && errno == EAGAIN);
            QVERIFY(send("0e000300"));
            QVERIFY(send("0b0000000101"));
            QCOMPARE(check(true), Readiness::Interrupted);
            QVERIFY(send("0b0000010101"));
            QCOMPARE(check(false), Readiness::Interrupted);
            if (target != 0xff) {
                QVERIFY(pair.send(hex("10014100000000")));
                QCOMPARE(check(true), Readiness::Ready);
                QVERIFY(pair.send(hex("10024100000000")));
                QCOMPARE(check(true), Readiness::Interrupted);
            }
        }
    }

    void lateReplyAfterTimeout()
    {
        ReportPair pair;
        QVERIFY(pair.open());
        Channel first(pair.sockets[0], 2);
        QVERIFY_THROWS_EXCEPTION(QString, first.request(7, 3, hex("0004b0"), 5));
        QVERIFY(!first.interrupted());
        QVERIFY(first.timedOut());
        auto old = pair.receive();
        QCOMPARE(old.size(), 20);
        QVERIFY(pair.receive().isEmpty()); // no automatic replay of a setter
        old[1] = 2;
        Channel next(pair.sockets[0], 2);
        auto answer = std::async(std::launch::async, [&] { return next.request(7, 3, hex("0007d0")); });
        auto request = pair.receive(1000);
        QCOMPARE(request.size(), 20);
        QVERIFY(request[3] != old[3]);
        request[1] = 2;
        QVERIFY(pair.send(old));
        QVERIFY(pair.send(request));
        QCOMPARE(answer.get(), request.mid(4));
    }

    void repeatedCommandIds()
    {
        for (auto purpose : {Channel::Purpose::Identify, Channel::Purpose::Control}) {
            ReportPair pair;
            QVERIFY(pair.open());
            const bool discovery = purpose == Channel::Purpose::Identify;
            Channel previous(pair.sockets[0], 2, purpose);
            const int feature = discovery ? 2 : 27;
            QVERIFY_THROWS_EXCEPTION(QString, previous.request(feature, 0, {}, 0));
            auto old = pair.receive();
            QCOMPARE(old.size(), 20);
            old[1] = 2;
            // Simulate an intervening lookup or a full inspection cycle.
            // No elapsed-time assumptions or shared sequence starting value.
            Channel next(pair.sockets[0], 2, purpose);
            for (int i = 0; i < (discovery ? 1 : 11); ++i) {
                QVERIFY_THROWS_EXCEPTION(QString, next.request(0, 0, hex("0003"), 0));
                QCOMPARE(pair.receive().size(), 20);
            }
            auto answer = std::async(std::launch::async, [&] { return next.request(feature, 0); });
            auto request = pair.receive(1000);
            QCOMPARE(request.size(), 20);
            QVERIFY(request[3] != old[3]);
            request[1] = 2;
            request[4] = 1;
            QVERIFY(pair.send(old));
            QVERIFY(pair.send(request));
            QCOMPARE(answer.get(), request.mid(4));
        }
    }

    void interruptedChannel()
    {
        for (bool pending : {false, true}) {
            ReportPair pair;
            QVERIFY(pair.open());
            Channel channel(pair.sockets[0], 2);
            if (pending) {
                QVERIFY(pair.send(hex("10024000000000")));
                QVERIFY_THROWS_EXCEPTION(QString, channel.request(7, 3, hex("0007d0")));
            } else {
                auto answer = std::async(std::launch::async, [&] { return channel.request(7, 2); });
                auto request = pair.receive(1000);
                QCOMPARE(request.size(), 20);
                request[1] = 2;
                QVERIFY(pair.send(hex("10024100000000")));
                QVERIFY(pair.send(request));
                QVERIFY_THROWS_EXCEPTION(QString, answer.get());
            }
            QVERIFY_THROWS_EXCEPTION(QString, channel.request(7, 3, hex("0007d0")));
            QVERIFY(channel.interrupted());
            QVERIFY(!channel.timedOut());
            QVERIFY(pair.receive().isEmpty());
        }
        ReportPair busy;
        QVERIFY(busy.open());
        Channel channel(busy.sockets[0], 0xff);
        for (int i = 0; i < HIDRAW_BUFFER_SIZE; ++i)
            QVERIFY(busy.send(hex("11010a00000000")));
        QVERIFY_THROWS_EXCEPTION(QString, channel.request(7, 3, hex("0007d0")));
        QVERIFY(!channel.interrupted());
        QVERIFY(busy.receive().isEmpty());
    }

    void dpiOnly()
    {
        Mouse dev;
        dev.features.remove(0x8110);
        Session session;
        session.apply(dev.transport(), 1600, 0, {});
        QCOMPARE(dev.writes, 0);
        const int packets = dev.packets;
        session.apply(dev.transport(), 1600, 0, {});
        QCOMPARE(dev.packets, packets);
        session.apply(dev.transport(), 800, 0, {});
        QCOMPARE(dev.dpi, 800);
        QCOMPARE(dev.writes, 1);
        dev.dpi = 2000;
        session.restore(dev.transport(), {});
        QCOMPARE(dev.dpi, 2000);
    }

    void softwareControl()
    {
        for (const auto &unit : {QByteArray{}, paired}) {
            Mouse dev;
            Session session;
            session.apply(dev.transport(), 1600, 500, unit);
            QCOMPARE(dev.dpi, 1600);
            QCOMPARE(dev.interval, 2);
            QCOMPARE(dev.mode, 2);
            QCOMPARE(dev.map, hex("0102000000000000000000"));
            QVERIFY(dev.tracking);
            QCOMPARE(session.buttonFeature(), 10);
            QCOMPARE(session.reportRate(), 500);
            session.apply(dev.transport(), 450, 125, unit);
            QCOMPARE(dev.dpi, 450);
            QCOMPARE(dev.interval, 8);
            session.apply(dev.transport(), 1600, 0, unit);
            dev.restored();
            QVERIFY(session.acquired());
            QCOMPARE(session.reportRate(), 0);
            session.apply(dev.transport(), 800, 250, unit);
            session.restore(dev.transport(), unit);
            dev.restored();
            QVERIFY(!session.acquired());
        }
    }

    void supportedRates()
    {
        for (const auto &unit : {QByteArray{}, paired}) {
            Mouse dev;
            Session session;
            const auto native = dev.map;
            const auto request = dev.transport();
            dev.rateMask = 0x07; // Also advertises 3 ms, outside the profile choices.
            session.apply(request, 800, 250, unit);
            QCOMPARE(session.supportedRates(), QList<int>({500, 1000}));
            QCOMPARE(session.reportRate(), 1000);
            QVERIFY(dev.rateWrites.isEmpty());
            QVERIFY(dev.tracking);
            QVERIFY(dev.map != native);
            QCOMPARE(dev.dpi, 800);
            const auto packets = dev.packets;
            QVERIFY(!session.needs(800, 250));
            session.apply(request, 800, 250, unit);
            QCOMPARE(dev.packets, packets);
            session.apply(request, 800, 500, unit);
            QCOMPARE(session.reportRate(), 500);
            session.apply(request, 1600, 125, unit, 8);
            QCOMPARE(session.reportRate(), 1000);
            QCOMPARE(dev.rateWrites, QList<int>({2, 1}));
            const auto assigned = dev.map;
            dev.rateMask = 0x8b;
            session.apply(request, 1600, 125, unit, 8, false, Update::Wake);
            QCOMPARE(session.supportedRates(), QList<int>({125, 250, 500, 1000}));
            QCOMPARE(session.reportRate(), 125);
            dev.rateMask = 1;
            session.apply(request, 1600, 125, unit, 8, false, Update::Wake);
            QCOMPARE(session.supportedRates(), QList<int>({1000}));
            QCOMPARE(session.reportRate(), 1000);
            QCOMPARE(dev.rateWrites, QList<int>({2, 1, 8, 1}));
            QCOMPARE(dev.map, assigned);
            QVERIFY(dev.tracking);
            session.restore(request, unit);
            QVERIFY(session.supportedRates().isEmpty());
            dev.restored();
        }
    }

    void rateReadback()
    {
        for (const auto &unit : {QByteArray{}, paired}) {
            for (int fn : {0, 1}) {
                Mouse dev;
                Session session;
                const Request shortReply = [&](int feature, int command, const QByteArray &args) {
                    const auto reply = dev.transport()(feature, command, args);
                    return feature == 11 && command == fn ? reply.left(1) : reply;
                };
                QVERIFY_THROWS_EXCEPTION(QString, session.apply(shortReply, 800, 500, unit));
                session.restore(dev.transport(), unit);
                QCOMPARE(dev.writes, 0);
                dev.restored();
                session.apply(dev.transport(), 800, 500, unit);
                if (fn == 1) {
                    QVERIFY_THROWS_EXCEPTION(QString, session.apply(shortReply, 800, 250, unit));
                    QCOMPARE(dev.rateWrites, QList<int>({2}));
                }
                session.restore(dev.transport(), unit);
                dev.restored();
            }
        }
    }

    void buttonFallback()
    {
        for (const auto &unit : {QByteArray{}, paired}) {
            Mouse dev;
            Session session;
            const auto request = dev.transport();
            const auto original = dev.map;
            session.apply(request, 1200, 0, unit);
            for (const bool wheel : {false, true}) {
                // Software mode can be requested again after the virtual
                // input device becomes available. Keep the DPI baseline.
                session.apply(request, 800, 500, unit, 0x408, wheel);
                QVERIFY(dev.tracking);
                QCOMPARE(dev.map[3], char(0));
                QCOMPARE(dev.map[10], char(0));
                session.apply(request, 1200, 0, unit, 0);
                QCOMPARE(dev.mode, 1);
                QCOMPARE(dev.slot, hex("0002"));
                QCOMPARE(dev.map, original);
                QCOMPARE(dev.interval, 1);
                QCOMPARE(dev.wheelMode, 2);
                QVERIFY(!dev.tracking);
                QCOMPARE(dev.dpi, 1200);
                QVERIFY(!session.needs(1200, 0, 0));
            }
            session.restore(request, unit);
            dev.restored();
        }
    }

    void wheelControl()
    {
        for (const auto &unit : {QByteArray{}, paired}) {
            Mouse dev;
            Session session;
            const auto request = dev.transport();
            const auto original = dev.wheelMode = unit.isEmpty() ? 0x0c : 0x02;
            dev.multiplier = unit.isEmpty() ? 4 : 8;
            const auto feature = dev.features.take(0x2121);
            session.apply(request, 1600, 500, unit, 0); // 8110 works without 2121.
            QCOMPARE(session.wheelFeature(), 0);
            QVERIFY(session.needs(1600, 500, 0, true));
            dev.features[0x2121] = feature;
            session.apply(request, 1600, 500, unit, 0, true);
            QCOMPARE(dev.map, hex("0102030405060708090a0b"));
            QCOMPARE(dev.wheelMode, original | 1);
            QCOMPARE(session.wheelFeature(), 12);
            QCOMPARE(session.wheelMultiplier(), dev.multiplier);
            session.confirmWheel(request, unit);
            QVERIFY(!session.needs(1600, 500, 0, true));
            session.apply(request, 800, 250, unit, 8, true);
            QCOMPARE(dev.wheelWrites, 1);
            QVERIFY(session.needs(800, 250, 8));
            session.apply(request, 800, 250, unit, 8);
            QCOMPARE(dev.wheelMode, original);
            QCOMPARE(session.wheelFeature(), 0);
            QCOMPARE(session.wheelMultiplier(), 0);
            QCOMPARE(dev.map, hex("0102030005060708090a0b"));
            session.apply(request, 800, 250, unit, 8, true);
            session.apply(request, 1600, 0, unit, 0, true);
            dev.restored();
            QCOMPARE(dev.wheelMode, original);
            session.apply(request, 800, 500, unit, 0, true);
            session.restore(request, unit);
            QCOMPARE(dev.wheelWrites, 6);
            QCOMPARE(dev.wheelMode, original);
            dev.restored();
        }
    }

    void wheelWake()
    {
        for (const auto &unit : {QByteArray{}, paired}) {
            for (int observed : {2, 3, 6, 7}) {
                for (bool enabled : {false, true}) {
                    Mouse dev;
                    Session session;
                    const auto request = dev.transport();
                    session.apply(request, 800, 500, unit, 8, true);
                    QCOMPARE(dev.wheelMode, 3);
                    if (observed == 6)
                        dev = Mouse{}; // Wake in the original onboard profile.
                    dev.wheelMode = observed;
                    const int before = dev.writes;
                    const auto wake = [&] { session.apply(request, 1200, 250, unit, 4, enabled, Update::Wake); };
                    if (observed == 6 || observed == 7) {
                        // The resolution or another mode bit changed. Neither the
                        // profile refresh nor its cleanup may touch this owner.
                        QVERIFY_THROWS_EXCEPTION(QString, wake());
                        QVERIFY(!session.acquired());
                        session.restore(request, unit);
                        QCOMPARE(dev.writes, before);
                        QCOMPARE(dev.wheelMode, observed);
                        continue;
                    }
                    wake();
                    QCOMPARE(dev.dpi, 1200);
                    QCOMPARE(dev.interval, 4);
                    QCOMPARE(dev.wheelMode, enabled ? 3 : 2);
                    QCOMPARE(dev.wheelWrites, 1 + (observed != dev.wheelMode));
                    if (enabled)
                        session.confirmWheel(request, unit);
                    else
                        QCOMPARE(session.wheelFeature(), 0);
                    session.restore(request, unit);
                    QCOMPARE(dev.wheelMode, 2);
                    dev.restored();
                }
            }
        }
    }

    void wheelOwnership()
    {
        for (int i = 0; i < 4; ++i) {
            Mouse dev;
            Session session;
            switch (i) {
            case 0: dev.features.remove(0x2121); break;
            case 1: dev.features[0x2121][2] = 1; break;
            case 2: dev.multiplier = 0; break;
            case 3: dev.wheelMode = 3; break;
            }
            QVERIFY_THROWS_EXCEPTION(QString, session.apply(dev.transport(), 800, 500, paired, 0, true));
            session.restore(dev.transport(), paired);
            QCOMPARE(dev.writes, 0);
        }
        for (int mode : {0, 2, 7}) {
            Mouse dev;
            Session session;
            session.apply(dev.transport(), 800, 500, paired, 0, true);
            dev.wheelMode = mode;
            QVERIFY_THROWS_EXCEPTION(QString, session.confirmWheel(dev.transport(), paired));
            QCOMPARE(session.wheelFeature(), 0);
            session.restore(dev.transport(), paired);
            QCOMPARE(dev.wheelWrites, 1);
            QCOMPARE(dev.wheelMode, mode);
            dev.restored();
        }
    }

    void wheelHandoff()
    {
        Mouse dev;
        Session session;
        const auto request = dev.transport();
        const int original = dev.wheelMode;
        session.apply(request, 800, 500, paired, 0, true);
        const Request incomplete = [&](int index, int fn, const QByteArray &args) {
            if (index == 12 && fn == 1) return QByteArray{};
            return request(index, fn, args);
        };
        QVERIFY_THROWS_EXCEPTION(QString, session.confirmWheel(incomplete, paired));
        session.restore(request, paired);
        QCOMPARE(dev.wheelMode, original);
        QCOMPARE(dev.wheelWrites, 2);
        QVERIFY_THROWS_EXCEPTION(QString, session.confirmWheel(request, paired));
        dev.restored();
    }

    void wheelRecovery()
    {
        for (bool releasing : {false, true}) {
            for (bool lostReply : {false, true}) {
                Mouse dev;
                Session session;
                const auto good = dev.transport();
                const Request fault = [&](int index, int fn, const QByteArray &args) {
                    if (index != 12 || fn != 2)
                        return good(index, fn, args);
                    if (!lostReply)
                        return QByteArray(16, 0); // Acknowledge but ignore the write.
                    good(index, fn, args);
                    throw QStringLiteral("Missing wheel acknowledgement");
                };
                if (releasing) {
                    session.apply(good, 800, 500, paired, 8, true);
                    QVERIFY_THROWS_EXCEPTION(QString, session.restore(fault, paired));
                    dev.restored(); // Other settings recover independently.
                } else {
                    QVERIFY_THROWS_EXCEPTION(QString, session.apply(fault, 800, 500, paired, 8, true));
                }
                QCOMPARE(session.wheelFeature(), 0);
                QVERIFY(session.needs(800, 500, 8, true));
                session.restore(good, paired);
                QCOMPARE(dev.wheelMode, 2);
                QCOMPARE(dev.wheelWrites, (releasing || lostReply) ? 2 : 0);
                dev.restored();
            }
        }
    }

    void wheelReadback()
    {
        for (bool duringSetup : {true, false}) {
            Mouse dev;
            Session session;
            int reads = 0;
            const Request request = [&](int index, int fn, const QByteArray &args) {
                if (index == 12 && fn == 1) {
                    ++reads;
                    if (duringSetup && reads == 2)
                        dev.wheelMode = 7; // Another client acquired it after preflight.
                    if (!duringSetup && dev.wheelWrites)
                        return QByteArray{}; // Unconfirmed F2, restore still required.
                }
                return dev.transport()(index, fn, args);
            };
            QVERIFY_THROWS_EXCEPTION(QString, session.apply(request, 800, 500, paired, 0, true));
            QCOMPARE(session.wheelFeature(), 0);
            session.restore(dev.transport(), paired);
            QCOMPARE(dev.wheelWrites, duringSetup ? 0 : 2);
            QCOMPARE(dev.wheelMode, duringSetup ? 7 : 2);
            dev.restored();
        }
    }

    void physicalMouseControls()
    {
        using namespace crosspoint::mousebuttons;
        // Observed 8110 press masks on both C098 and 409F. In particular
        // the thumb paddle lies between Back and Forward in the report.
        constexpr struct { const char *field; int mask; } observed[] = {
            {"g6", 0x010}, {"g4", 0x008}, {"g5", 0x020}, {"g8", 0x200}, {"g7", 0x400},
            {"g9", 0x100}, {"g3", 0x004}, {"tiltLeft", 0x040}, {"tiltRight", 0x080},
        };
        QVariantMap pass;
        for (const auto &key : observed)
            pass.insert(key.field, "native");
        QCOMPARE(assigned(pass), 0);
        for (const auto &unit : {QByteArray{}, paired}) {
            const int target = unit.isEmpty() ? 255 : 2;
            Mouse dev;
            const auto original = dev.map;
            const auto request = dev.transport();
            Session session;
            auto report = hex("11ff0a00").leftJustified(20, 0);
            report[1] = char(target);
            for (const auto &key : observed) {
                auto edits = pass;
                edits.insert(key.field, "off");
                session.apply(request, 1600, 1000, unit, assigned(edits));
                QVERIFY(dev.tracking);
                for (int i = 0; i < original.size(); ++i)
                    QCOMPARE(dev.map[i], (1 << i) == key.mask ? char(0) : original[i]);
                report[4] = char(key.mask >> 8);
                report[5] = char(key.mask);
                QCOMPARE(buttons(report, target, 10), assigned(edits));
                report[4] = report[5] = 0;
                QCOMPARE(buttons(report, target, 10), 0);
            }
            session.restore(request, unit);
            dev.restored();
        }
    }

    void profileButtons()
    {
        using namespace crosspoint;
        for (const auto &unit : {QByteArray{}, paired}) {
            Mouse dev;
            const auto original = dev.map = hex("01020804060b070509030a");
            const auto request = dev.transport();
            Session session;
            QCOMPARE(mousebuttons::assigned({}), 0x7fc);
            QVERIFY_THROWS_EXCEPTION(QString, session.apply(request, 1600, 500, unit, 1));
            QCOMPARE(dev.writes, 0);
            session.apply(request, 1600, 500, unit);
            QCOMPARE(dev.map, hex("0102000000000000000000"));
            session.apply(request, 1600, 500, unit, mousebuttons::assigned({{"g9", "native"}}));
            QCOMPARE(dev.map, hex("0102000000000000090000"));
            const int selected = mousebuttons::assigned({{"g6", "native"}, {"g8", "native"},
                {"g4", "native"}, {"tiltLeft", "native"},
                {"g3", "off"}, {"g5", "key:X"}, {"tiltRight", "wheel:down"}, {"g9", "profileCycle"}});
            QCOMPARE(selected, 0x5a4);
            QVERIFY(session.needs(1600, 500, selected));
            const int writes = dev.writes;
            session.apply(request, 1600, 500, unit, selected);
            QCOMPARE(dev.writes, writes + 1); // Mapping only, no sensor or rate changes.
            QCOMPARE(dev.map, hex("0102000406000700000300"));
            const int calls = dev.packets;
            session.apply(request, 1600, 500, unit, selected);
            QCOMPARE(dev.packets, calls);
            session.apply(request, 1600, 500, unit, 0x7fc);
            QCOMPARE(dev.map, hex("0102000000000000000000"));
            session.apply(request, 1600, 500, unit, 0);
            QCOMPARE(dev.map, original);
            session.apply(request, 1600, 500, unit, 0x140);
            dev.refuseMap = true;
            QVERIFY_THROWS_EXCEPTION(QString, session.apply(request, 1600, 500, unit, 8));
            dev.refuseMap = false;
            session.restore(request, unit);
            QCOMPARE(dev.map, original);
            QVERIFY(!dev.tracking);
            QCOMPARE(dev.slot, hex("0002"));
            QCOMPARE(dev.dpi, 1600);
            QCOMPARE(dev.interval, 1);
            QCOMPARE(dev.mode, 1);
        }
    }

    void wrongDevice()
    {
        for (int i = 0; i < 8; ++i) {
            Mouse dev;
            switch (i) {
            case 0: dev.identity[2] = 0; break;
            case 1: dev.identity[7] = 0; break;
            case 2: dev.features[0x8110][2] = 1; break;
            case 3: dev.count = 12; break;
            case 4: dev.map[1] = 4; break;
            case 5: dev.mode = 2; break;
            case 6: dev.range[3] = 0; break;
            case 7: dev.features.remove(0x8060); break;
            }
            Session session;
            QVERIFY_THROWS_EXCEPTION(QString, session.apply(dev.transport(), 800, 500, paired));
            QCOMPARE(dev.writes, 0);
        }
        Mouse dev;
        Session session;
        session.apply(dev.transport(), 800, 500, paired);
        const int writes = dev.writes;
        dev.identity[2] = 0;
        QVERIFY_THROWS_EXCEPTION(QString, session.restore(dev.transport(), dev.identity.mid(1, 4)));
        QCOMPARE(dev.writes, writes);
    }

    void unsupportedBaseline()
    {
        for (const auto &unit : {QByteArray{}, paired}) {
            const auto reject = [&](Mouse dev) {
                Session session;
                QVERIFY_THROWS_EXCEPTION(QString, session.apply(dev.transport(), 800, 500, unit));
                session.restore(dev.transport(), unit);
                QCOMPARE(dev.writes, 0);
            };
            for (int ms : {0, 3, 5, 6, 7, 9, 255}) {
                Mouse dev;
                dev.interval = ms;
                reject(dev);
            }
            for (int mask : {0, 2, 0x8a}) {
                Mouse dev;
                dev.rateMask = mask;
                reject(dev);
            }
            for (const auto *slot : {"0000", "0006", "0101", "ffff"}) {
                Mouse dev;
                dev.slot = hex(slot);
                reject(dev);
            }
        }
    }

    void silentRead()
    {
        const Request silent = [](int, int, const QByteArray &) -> QByteArray {
            throw QStringLiteral("No reply");
        };
        for (int rate : {0, 500}) {
            Mouse dev;
            Session session;
            const auto request = dev.transport();
            const auto resume = [&] { session.apply(request, 2400, rate, paired, 8, false, Update::AfterSilence); };
            QVERIFY_THROWS_EXCEPTION(QString, session.apply(silent, 800, rate, paired, 8));
            QVERIFY(!session.canWaitForReply());
            QVERIFY_THROWS_EXCEPTION(QString, resume());
            QCOMPARE(dev.writes, 0);

            session.apply(request, 800, rate, paired, 8);
            QVERIFY_THROWS_EXCEPTION(QString, session.apply(silent, 1200, rate, paired, 8));
            QVERIFY(session.canWaitForReply());
            resume(); // The requested profile changed while the receiver was silent.
            QCOMPARE(dev.dpi, 2400);
            QCOMPARE(dev.tracking, bool(rate));
            session.restore(request, paired);
            dev.restored();

            // Stop can arrive after the mouse wakes but before the next
            // scheduled check. Verify the old grant without reapplying it.
            session.apply(request, 800, rate, paired, 8);
            const int before = dev.writes;
            QVERIFY_THROWS_EXCEPTION(QString, session.confirmAfterSilence(silent, paired));
            QCOMPARE(session.confirmAfterSilence(request, paired), 7);
            QCOMPARE(dev.writes, before);
            session.restore(request, paired);
            dev.restored();

            session.apply(request, 800, rate, paired, 8);
            dev.timeout = true;
            QVERIFY_THROWS_EXCEPTION(QString, session.apply(request, 1200, rate, paired, 8));
            QCOMPARE(dev.dpi, 1200);
            QVERIFY(!session.canWaitForReply());
            const auto writes = dev.writes;
            QVERIFY_THROWS_EXCEPTION(QString, resume());
            QCOMPARE(dev.writes, writes);
            dev.timeout = false;
            session.restore(request, paired);
            dev.restored();
        }
    }

    void silentTakeover()
    {
        for (int field = 0; field < 6; ++field) {
            Mouse dev;
            Session session;
            const int rate = field == 0 ? 0 : 500;
            session.apply(dev.transport(), 800, rate, paired, 8, bool(rate));
            if (field == 0) dev.dpi = 1200;
            if (field == 1) dev.mode = 1;
            if (field == 2) dev.interval = 4;
            if (field == 3) dev.map[4] = 10;
            if (field == 4) dev.wheelMode = 2;
            if (field == 5) dev.identity[3] = 0;
            const auto writes = dev.writes;
            QVERIFY_THROWS_EXCEPTION(QString, session.apply(dev.transport(), 2400, rate, paired, 8,
                                                            bool(rate), Update::AfterSilence));
            QCOMPARE(dev.writes, writes);
            if (field != 5)
                QVERIFY(!session.acquired());
        }
    }

    void sensorWake()
    {
        for (const auto &unit : {QByteArray{}, paired}) {
            Mouse dev;
            Session session;
            const auto request = dev.transport();
            auto wake = [&] { session.apply(request, 800, 0, unit, 0, false, Update::Wake); };
            session.apply(request, 800, 0, unit);
            const auto packets = dev.packets;
            const auto writes = dev.writes;
            session.apply(request, 800, 0, unit);
            QCOMPARE(dev.packets, packets);
            wake();
            QVERIFY(dev.packets > packets);
            QCOMPARE(dev.writes, writes);
            session.restore(request, unit);
            dev.restored(); // The unchanged sensor kept its original baseline.

            session.apply(request, 800, 0, unit);
            dev.dpi = 2400;
            session.apply(request, 800, 0, unit);
            QCOMPARE(dev.dpi, 2400); // Ordinary refresh leaves a manual change alone.
            wake();
            QCOMPARE(dev.dpi, 800);
            QCOMPARE(dev.mode, 1);
            QVERIFY(!dev.tracking);
            wake();
            session.restore(request, unit);
            QCOMPARE(dev.dpi, 2400);

            session.apply(request, 800, 0, unit);
            dev.dpi = 1600;
            dev.timeout = true;
            QVERIFY_THROWS_EXCEPTION(QString, wake());
            dev.timeout = false;
            session.restore(request, unit);
            dev.restored();

            session.apply(request, 800, 0, unit);
            dev.identity[1] = 0x41;
            const int before = dev.writes;
            QVERIFY_THROWS_EXCEPTION(QString, wake());
            QCOMPARE(dev.writes, before);
        }
    }

    void softwareWake()
    {
        for (const auto &unit : {QByteArray{}, paired}) {
            Mouse dev;
            Session session;
            const auto request = dev.transport();
            auto wake = [&] { session.apply(request, 800, 500, unit, 8, false, Update::Wake); };
            const auto native = dev.map;
            session.apply(request, 800, 500, unit, 8);
            const auto assigned = dev.map;
            QVERIFY(assigned != native);
            dev.tracking = false;
            dev.interval = 1;
            dev.map = native;
            dev.dpi = 400;
            wake();
            QCOMPARE(dev.dpi, 800);
            QCOMPARE(dev.interval, 2);
            QCOMPARE(dev.map, assigned);
            QVERIFY(dev.tracking);
            const auto before = dev.writes;
            wake();
            QCOMPARE(dev.writes, before + 1); // Re-arm notifications only.
            session.restore(request, unit);
            dev.restored();

            // Sleep returned to the original onboard profile on the same node.
            session.apply(request, 800, 500, unit, 8);
            dev = Mouse{};
            dev.dpi = 2400;
            wake();
            QCOMPARE(dev.mode, 2);
            QCOMPARE(dev.dpi, 800);
            QCOMPARE(dev.interval, 2);
            QCOMPARE(dev.map, assigned);
            QVERIFY(dev.tracking);
            session.restore(request, unit);
            QCOMPARE(dev.dpi, 2400);
            QCOMPARE(dev.mode, 1);

            // The same signal cannot authorize taking over a changed profile.
            for (int field : {0, 1, 2, 3, 4}) {
                session.apply(request, 800, 500, unit, 8);
                dev = Mouse{};
                if (field >= 3) dev.mode = 2;
                if (field == 0) dev.slot = hex("0004");
                if (field == 1 || field == 3) dev.interval = 4;
                if (field == 2 || field == 4) dev.map[3] = 9;
                QVERIFY_THROWS_EXCEPTION(QString, wake());
                QVERIFY(!session.acquired());
                session.restore(request, unit);
                QCOMPARE(dev.writes, 0);
                dev = Mouse{};
            }
        }
    }

    void onboardTakeover()
    {
        for (const auto &unit : {QByteArray{}, paired}) {
            for (int hz : {-1, 0, 500}) {
                Mouse dev;
                Session session;
                const auto request = dev.transport();
                session.apply(request, 800, 500, unit);
                dev.mode = 1;
                dev.tracking = false;
                dev.slot = hex("0004");
                dev.interval = 4;
                dev.dpi = 3200;
                const auto map = dev.map = hex("01020804060b070509030a");
                const auto writes = dev.writes;
                if (hz < 0)
                    QVERIFY_THROWS_EXCEPTION(QString, session.restore(request, unit));
                else
                    QVERIFY_THROWS_EXCEPTION(QString, session.apply(request, 1200, hz, unit));
                QVERIFY(!session.acquired());
                QCOMPARE(session.buttonFeature(), 0);
                session.restore(request, unit); // The worker retries on error.
                QCOMPARE(dev.writes, writes);

                session.apply(request, 1200, 500, unit);
                session.restore(request, unit);
                QCOMPARE(dev.mode, 1);
                QCOMPARE(dev.slot, hex("0004"));
                QCOMPARE(dev.interval, 4);
                QCOMPARE(dev.map, map);
                QCOMPARE(dev.dpi, 3200);
                QVERIFY(!dev.tracking);
            }
        }
    }

    void modeVerification()
    {
        for (const auto &unit : {QByteArray{}, paired}) {
            Mouse dev;
            Session session;
            const auto request = dev.transport();
            session.apply(request, 800, 500, unit, 8, true);
            QCOMPARE(session.modeFeature(), 9);
            const int writes = dev.writes;
            session.confirmSoftware(request, unit); // A stale report during startup.
            QCOMPARE(dev.writes, writes);
            QCOMPARE(session.reportRate(), 500);
            dev.mode = 1;
            dev.slot = hex("0003");
            dev.dpi = 3200;
            QVERIFY_THROWS_EXCEPTION(QString, session.confirmSoftware(request, unit));
            QCOMPARE(session.modeFeature(), 0);
            QVERIFY(!session.acquired());
            QCOMPARE(dev.wheelMode, 2);
            QCOMPARE(dev.writes, writes + 1); // Only return our independent wheel diversion.
            QCOMPARE(dev.slot, hex("0003"));
            QCOMPARE(dev.dpi, 3200);
        }
    }

    void softwareTakeover()
    {
        for (const auto &unit : {QByteArray{}, paired}) {
            for (bool mapping : {false, true}) {
                for (int action = 0; action < 5; ++action) {
                    Mouse dev;
                    Session session;
                    const auto request = dev.transport();
                    session.apply(request, 800, 500, unit, 8);
                    if (mapping)
                        dev.map[4] = 10;
                    else
                        dev.interval = 4;
                    const int writes = dev.writes;
                    const auto next = [&] {
                        switch (action) {
                        case 0: session.confirmSoftware(request, unit); break;
                        case 1: session.apply(request, 1600, 250, unit, 8); break;
                        case 2: session.apply(request, 1600, 500, unit, 4); break;
                        case 3: session.apply(request, 800, 0, unit); break;
                        case 4: session.restore(request, unit, Restore::Shutdown); break;
                        }
                    };
                    QVERIFY_THROWS_EXCEPTION(QString, next());
                    QVERIFY(!session.acquired());
                    session.restore(request, unit);
                    QCOMPARE(dev.writes, writes);
                    QCOMPARE(dev.mode, 2);
                }
            }
            Mouse dev;
            Session session;
            const auto request = dev.transport();
            session.apply(request, 800, 500, unit, 8);
            const Request noExtraReads = [&](int feature, int fn, const QByteArray &data) {
                if (feature == 10 || feature == 11)
                    throw QStringLiteral("A DPI step should not reread bindings or rates.");
                return request(feature, fn, data);
            };
            session.apply(noExtraReads, 1200, 500, unit, 8);
            QCOMPARE(dev.dpi, 1200);
            const Request incomplete = [&](int feature, int fn, const QByteArray &data) {
                if (feature == 10 && fn == 3)
                    return dev.map;
                return request(feature, fn, data);
            };
            const int writes = dev.writes;
            QVERIFY_THROWS_EXCEPTION(QString, session.restore(incomplete, unit));
            QCOMPARE(dev.writes, writes);
            QVERIFY(session.acquired());
            session.restore(request, unit);
            dev.restored();
        }
    }

    void interruptedSettings()
    {
        for (const auto &unit : {QByteArray{}, paired}) {
            for (const auto &[feature, command] : {std::pair{10, 4}, std::pair{11, 2}}) {
                for (bool delivered : {false, true}) {
                    for (bool changed : {false, true}) {
                        Mouse dev;
                        Session session;
                        const auto good = dev.transport();
                        session.apply(good, 800, 500, unit, 8);
                        const Request lose = [&](int index, int fn, const QByteArray &args) {
                            if (index != feature || fn != command)
                                return good(index, fn, args);
                            if (delivered)
                                good(index, fn, args);
                            throw QStringLiteral("Lost settings reply");
                        };
                        QVERIFY_THROWS_EXCEPTION(QString, session.apply(lose, 1200, 250, unit, 4));
                        if (changed) {
                            if (feature == 10)
                                dev.map[5] = 10;
                            else
                                dev.interval = 8;
                            const int writes = dev.writes;
                            QVERIFY_THROWS_EXCEPTION(QString, session.restore(good, unit));
                            QVERIFY(!session.acquired());
                            QCOMPARE(dev.writes, writes);
                        } else {
                            session.restore(good, unit);
                            dev.restored();
                        }
                    }
                }
            }
        }
    }

    void interruptedModeChange()
    {
        for (const auto &unit : {QByteArray{}, paired}) {
            for (bool lostReply : {false, true}) {
                Mouse dev;
                Session session;
                const auto good = dev.transport();
                session.apply(good, 800, 500, unit);
                const auto writes = dev.writes;
                const Request fail = [&](int index, int fn, const QByteArray &data) {
                    if (index == 9 && fn == 2 && !lostReply)
                        return QByteArray{};
                    const auto response = good(index, fn, data);
                    if (index == 9 && fn == 1 && lostReply)
                        throw QStringLiteral("Lost onboard mode reply");
                    return response;
                };
                QVERIFY_THROWS_EXCEPTION(QString, session.restore(fail, unit));
                QVERIFY(session.acquired());
                if (!lostReply)
                    QCOMPARE(dev.writes, writes);
                session.restore(good, unit);
                dev.restored();
            }
        }
    }

    void shutdownRecovery()
    {
        for (const auto &unit : {QByteArray{}, paired}) {
            for (const auto &[feature, function] : {std::pair{9, 1}, std::pair{9, 3}, std::pair{7, 3}}) {
                Mouse dev;
                Session session;
                const auto good = dev.transport();
                session.apply(good, 1200, 500, unit);
                int commands = 0;
                const Request lost = [&](int index, int fn, const QByteArray &data) {
                    const auto reply = good(index, fn, data);
                    if (index == feature && fn == function && ++commands == 1)
                        throw QStringLiteral("Lost shutdown reply");
                    return reply;
                };
                session.restore(lost, unit, Restore::Shutdown);
                QCOMPARE(commands, 1); // Confirm an applied change without replaying it.
                QVERIFY(!session.acquired());
                dev.restored();
            }
            Mouse dev;
            Session session;
            session.apply(dev.transport(), 1200, 500, unit);
            int attempts = 0;
            const Request disconnected = [&](int, int, const QByteArray &) -> QByteArray {
                ++attempts;
                throw QStringLiteral("No response");
            };
            QVERIFY_THROWS_EXCEPTION(QString, session.restore(disconnected, unit, Restore::Shutdown));
            QCOMPARE(attempts, 2);
        }
    }

    void interruptedModeReturn()
    {
        for (const auto &unit : {QByteArray{}, paired}) {
            for (bool slotReadable : {false, true}) {
                Mouse dev;
                Session session;
                const auto good = dev.transport();
                session.apply(good, 1200, 500, unit);
                const Request lost = [&](int index, int fn, const QByteArray &data) {
                    const auto response = good(index, fn, data);
                    if (index == 9 && fn == 1)
                        throw QStringLiteral("Lost mode reply");
                    if (index == 9 && fn == 4 && !slotReadable)
                        return response.left(1);
                    return response;
                };
                QVERIFY_THROWS_EXCEPTION(QString, session.restore(lost, unit));
                QCOMPARE(dev.mode, 1);
                QCOMPARE(dev.slot, hex("0001"));
                QCOMPARE(dev.dpi, 400);
                // A later selection and an unknown reset slot both
                // preclude replaying the old profile.
                if (slotReadable) {
                    dev.slot = hex("0004");
                    dev.dpi = 3200;
                }
                const int writes = dev.writes;
                QVERIFY_THROWS_EXCEPTION(QString, session.restore(good, unit));
                QVERIFY(!session.acquired());
                session.restore(good, unit);
                QCOMPARE(dev.writes, writes);
                QCOMPARE(dev.slot, hex(slotReadable ? "0004" : "0001"));
                QCOMPARE(dev.dpi, slotReadable ? 3200 : 400);
            }
        }
    }

    void interruptedSlotReturn()
    {
        for (const auto &unit : {QByteArray{}, paired}) {
            for (bool delivered : {false, true}) {
                for (bool moved : {false, true}) {
                    Mouse dev;
                    Session session;
                    const auto good = dev.transport();
                    session.apply(good, 1200, 500, unit);
                    const Request loseSlot = [&](int index, int fn, const QByteArray &data) {
                        if (index != 9 || fn != 3)
                            return good(index, fn, data);
                        if (delivered)
                            good(index, fn, data);
                        throw QStringLiteral("Lost slot reply");
                    };
                    QVERIFY_THROWS_EXCEPTION(QString, session.restore(loseSlot, unit));
                    QCOMPARE(dev.mode, 1);
                    QCOMPARE(dev.slot, hex(delivered ? "0002" : "0001"));
                    QCOMPARE(dev.dpi, 400); // No sensor write on an unverified slot.
                    if (moved) {
                        dev.slot = hex("0004");
                        dev.dpi = 3200;
                        const int writes = dev.writes;
                        QVERIFY_THROWS_EXCEPTION(QString, session.restore(good, unit));
                        QVERIFY(!session.acquired());
                        session.restore(good, unit);
                        QCOMPARE(dev.writes, writes);
                        QCOMPARE(dev.slot, hex("0004"));
                        QCOMPARE(dev.dpi, 3200);
                    } else {
                        session.restore(good, unit);
                        dev.restored();
                    }
                }
            }
        }
    }

    void interruptedSensorReturn()
    {
        for (const auto &unit : {QByteArray{}, paired}) {
            for (bool dpiOnly : {false, true}) {
                for (bool delivered : {false, true}) {
                    Mouse dev;
                    Session session;
                    const auto good = dev.transport();
                    session.apply(good, 1200, 500, unit);
                    const Request loseDpi = [&](int index, int fn, const QByteArray &data) {
                        if (index != 7 || fn != 3)
                            return good(index, fn, data);
                        if (delivered)
                            good(index, fn, data);
                        throw QStringLiteral("Lost sensor reply");
                    };
                    if (dpiOnly)
                        QVERIFY_THROWS_EXCEPTION(QString, session.apply(loseDpi, 800, 0, unit));
                    else
                        QVERIFY_THROWS_EXCEPTION(QString, session.restore(loseDpi, unit));
                    QCOMPARE(dev.slot, hex("0002"));
                    QCOMPARE(dev.dpi, delivered ? (dpiOnly ? 800 : 1600) : 400);
                    dev.dpi = 3200;
                    const int writes = dev.writes;
                    session.restore(good, unit);
                    QVERIFY(!session.acquired());
                    QCOMPARE(dev.dpi, 3200);
                    QCOMPARE(dev.writes, writes);
                }
            }
        }
    }

    void changedReturnTarget()
    {
        for (const auto &unit : {QByteArray{}, paired}) {
            for (int field = 0; field < 4; ++field) {
                Mouse dev;
                Session session;
                const auto good = dev.transport();
                session.apply(good, 1200, 500, unit);
                dev.timeout = true;
                QVERIFY_THROWS_EXCEPTION(QString, session.restore(good, unit));
                dev.timeout = false;
                // Another owner can choose even the initial sector from
                // before the selection. The saved sector was confirmed.
                if (field == 0) dev.slot = hex("0001");
                if (field == 1) dev.mode = 2;
                if (field == 2) dev.interval = 4;
                if (field == 3) dev.map[5] = 9;
                const int writes = dev.writes;
                QVERIFY_THROWS_EXCEPTION(QString, session.restore(good, unit));
                QVERIFY(!session.acquired());
                session.restore(good, unit);
                QCOMPARE(dev.writes, writes);
            }
        }
    }

    void modeResetRecovery()
    {
        for (const auto &unit : {QByteArray{}, paired}) {
            for (bool stopOnly : {true, false}) {
                Mouse dev;
                Session session;
                const auto good = dev.transport();
                session.apply(good, 1200, 500, unit);
                const Request reject = [&](int index, int fn, const QByteArray &data) {
                    if (index == 7 && fn == 3)
                        throw QStringLiteral("DPI write refused");
                    return good(index, fn, data);
                };
                if (stopOnly)
                    QVERIFY_THROWS_EXCEPTION(QString, session.restore(reject, unit));
                else
                    QVERIFY_THROWS_EXCEPTION(QString, session.apply(reject, 800, 0, unit));
                QCOMPARE(dev.mode, 1);
                QCOMPARE(dev.dpi, 400);
                QVERIFY(session.acquired());
                session.restore(good, unit);
                dev.restored();
            }
            Mouse dev;
            Session session;
            session.apply(dev.transport(), 1200, 500, unit);
            session.apply(dev.transport(), 800, 0, unit);
            dev.dpi = 2400; // A later manual change in DPI-only mode wins.
            session.restore(dev.transport(), unit);
            QCOMPARE(dev.dpi, 2400);
        }
    }

    void unconfirmedStop()
    {
        for (const auto &unit : {QByteArray{}, paired}) {
            for (int rate : {0, 500}) {
                Mouse dev;
                Session session;
                const auto request = dev.transport();
                session.apply(request, 800, rate, unit);
                dev.timeout = true;
                QVERIFY_THROWS_EXCEPTION(QString, session.restore(request, unit));
                dev.restored(); // The original DPI was applied but its reply was lost.
                QVERIFY(session.needs(800, rate));
                dev.timeout = false;
                session.apply(request, 800, rate, unit);
                QCOMPARE(dev.dpi, 800);
                QCOMPARE(dev.mode, rate ? 2 : 1);
                QCOMPARE(dev.tracking, rate != 0);
                session.restore(request, unit);
                dev.restored();
            }
        }
    }

    void recover()
    {
        Mouse dev;
        Session session;
        dev.timeout = true;
        QVERIFY_THROWS_EXCEPTION(QString, session.apply(dev.transport(), 800, 0, paired));
        dev.timeout = false;
        session.restore(dev.transport(), paired);
        dev.restored();
        dev.refuse = true;
        QVERIFY_THROWS_EXCEPTION(QString, session.apply(dev.transport(), 800, 500, paired));
        session.restore(dev.transport(), paired);
        dev.restored();
        dev.refuse = false;
        session.apply(dev.transport(), 800, 500, paired);
        dev.refuseStop = true;
        QVERIFY_THROWS_EXCEPTION(QString, session.restore(dev.transport(), paired));
        dev.restored();
    }
};

QTEST_GUILESS_MAIN(MouseTest)
#include "mouse.moc"
