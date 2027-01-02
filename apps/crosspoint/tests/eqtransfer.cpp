#include <QByteArray>
#include <QByteArrayView>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDeadlineTimer>
#include <QList>
#include <QProcess>
#include <QScopeGuard>
#include <QTest>
#include <array>
#include <fcntl.h>
#include <functional>
#include <stop_token>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>

import crosspoint.centurion;
import crosspoint.centurion.eq;
import crosspoint.centurion.io;
import crosspoint.centurion.transfer;
import crosspoint.centurion.wire;

using namespace crosspoint::centurion;

namespace
{
constexpr OnboardEq original{{{-1, 2, 1, 3, 3}, {2, 2, 2, 2, 2}}, {{0, 2, 1, 3, -6}, {2, 2, 2, 2, 3}}};
constexpr EqCurve edit{{2, 2, 0, 4, 1}, {2, 2, 2, 2, 2}};

QByteArray packet(const char *hex)
{
    return QByteArray::fromHex(hex).leftJustified(64, '\0');
}

const auto forwarded = packet("51 03 00 03 1a");
const auto acknowledged = packet("51 08 00 03 10 00 03 00 09 2a");
const auto offline = packet("51 05 00 03 00 00 00");
const auto online = packet("51 05 00 03 00 00 01");
const auto rejected = packet("51 0a 00 03 10 00 05 00 ff 09 2a 02");

QByteArray curveReply(const EqCurve &curve, int command)
{
    auto result = packet("51 1e 00 03 10 00 19 00 09 1a 80 05 00 50 00 02 00 f0 00 02 "
                         "02 ee 00 02 08 98 00 02 19 c8 00 02");
    result[9] = char(command);
    for (int i = 0; i < 5; ++i) {
        result[14 + i * 4] = char(curve.gains[i]);
        result[15 + i * 4] = char(curve.widths[i]);
    }
    return result;
}

// Decode the reports independently. Keep the simulated headset state
// separate from the receiver's queue and the transaction's return value.
struct Peer {
    OnboardEq state = original;
    QByteArray capacity = packet("51 08 00 03 0a 03 7a 00 01 01");
    QList<QByteArray> queue;
    QList<QByteArray> response{forwarded, acknowledged};
    QList<int> reads, selectors;
    QByteArray message;
    int sent = 0;
    bool matched = true;

    QByteArray answer(const QByteArray &request)
    {
        QByteArray reply;
        if (request == packet("51 05 00 00 0a 00 03"))
            reply = packet("51 06 00 00 0a 03 00 01");
        else if (request == packet("51 0a 00 03 1a 00 05 00 00 0a 06 36"))
            reply = packet("51 0b 00 03 10 00 06 00 00 0a 09 00 01");
        else if (request == packet("51 08 00 03 1a 00 03 00 09 0a"))
            reply = packet("51 0e 00 03 10 00 09 00 09 0a 80 18 f4 0c 05 00");
        else if (request == packet("51 03 00 03 0a"))
            reply = capacity;
        else {
            const int command = request.at(9);
            const bool current = request.at(10) == char(0x80);
            matched &= current ? (command == 0x1a || command == 0x1c) :
                                 (request[10] == 0 && (command == 0x1b || command == 0x1e));
            reads.append(command);
            reply = curveReply(current ? state.current : state.saved, command);
        }
        return reply;
    }

    QByteArray read(const QByteArray &request, const Replies &filter)
    {
        if (request[9] == 0x1c || request[9] == 0x1e) {
            matched &= !filter.matches(curveReply(original.current, 0x1a));
            matched &= !filter.matches(curveReply(original.saved, 0x1b));
        }
        const auto reply = answer(request);
        matched &= filter.matches(reply);
        return reply;
    }

    void serve(int fd)
    {
        const auto post = [fd](const QByteArray &frame) {
            return ::send(fd, frame.data(), frame.size(), MSG_NOSIGNAL) == frame.size();
        };
        char bytes[65];
        while (::recv(fd, bytes, sizeof bytes, 0) == 64) {
            const QByteArray frame(bytes, 64);
            if (frame[2]) {
                send(frame);
                while (!queue.isEmpty())
                    matched &= post(queue.takeFirst());
            } else {
                // Old GET replies may be interleaved with fresh verification.
                if (frame[9] == 0x1c || frame[9] == 0x1e)
                    matched &= post(curveReply(original.current, 0x1a));
                matched &= post(answer(frame));
            }
        }
    }

    qsizetype send(QByteArrayView frame)
    {
        static constexpr int controls[]{1, 3, 5, 7, 8};
        const int part = sent++ % 5;
        matched &= frame.size() == 64 && frame[0] == 0x51 && frame[2] == controls[part];
        matched &= frame[1] == (part < 4 ? 61 : 21);
        message.append(frame.sliced(3, frame[1] - 1));
        if (part == 4) {
            matched &= message.size() == 260 && message.startsWith(QByteArray::fromHex("03 1a 01 00 00 09 2a"));
            const int selector = quint8(message[7]);
            selectors.append(selector);
            EqCurve decoded{};
            for (int i = 0; i < 5; ++i) {
                decoded.gains[i] = qint8(message.at(11 + 4 * i));
                decoded.widths[i] = qint8(message.at(12 + 4 * i));
            }
            if (selector == 0) {
                state.current = decoded;
            } else {
                matched &= selector == 0x80 && decoded == state.current;
                state.saved = decoded;
            }
            message.clear();
            queue.append(response);
        }
        return frame.size();
    }

    EqTransport transport()
    {
        return {
            [this](const QByteArray &request, const Replies &filter) { return read(request, filter); },
            [this](QByteArrayView frame) { return send(frame); },
            [this](EqTransport::Mode) { return queue.isEmpty() ? QByteArray{} : queue.takeFirst(); }
        };
    }
};
}

class EqTransferTest final : public QObject
{
    Q_OBJECT

private slots:
    void eqCoefficients()
    {
        // Offline 900713 vectors, from the five input gains and Q values
        // through both sample rates and all five padded receiver reports.
        const auto digest = [](const QByteArray &args) {
            return QCryptographicHash::hash(wire::reports(3, 9, 0x2a, args, 890), QCryptographicHash::Sha256).toHex();
        };
        const auto check = [&](const EqCurve &curve, const char *expected) {
            const auto args = currentParameters(curve);
            QCOMPARE(args.size(), 253);
            QCOMPARE(args.mid(22, 17), QByteArray::fromHex("055ae300030e0002000000 0100 3500 0500"));
            QCOMPARE(args.mid(143, 6), QByteArray::fromHex("0200 3500 0500"));
            QCOMPARE(digest(args), QByteArray(expected));
        };
        check({{0, 0, 0, 0, 0}, {2, 2, 2, 2, 2}},
              "dceebd7dd56262f57b4c55298d4debaca05c59dcb8b42a6ea17675ad9a88ca08");
        check({{3, -2, 0, 2, -1}, {2, 2, 2, 2, 2}},
              "03d2fdf2c59a8b0738bd608958a7991d636faf5cf92bf6ebb10d2de21a159e66");
        check({{2, 2, 0, 4, 1}, {2, 2, 2, 2, 2}},
              "d3c407215e1bcd18303afeeac74059c6fa66dce9292d8177b023ada0607c9b30");
        check({{-2, -1, 1, 2, 3}, {2, 2, 2, 2, 2}},
              "02a0fd7a2c0f7a8e4efae2c7acddd225d99224f49f4c8183d96f559db7e55a1c");
        check({{12, 12, 12, 12, 12}, {2, 2, 2, 2, 2}},
              "307f51a1a041441033a27c476f005d683260ea3576d2e21bcdbf498525ec7e9c");
        check({{-12, -12, -12, -12, -12}, {2, 2, 2, 2, 2}},
              "bb478802835f53fe90bb652b2543c9a03d0ccc38438783ec44787c26e9efb3a5");
        check({{12, 12, 12, 12, 12}, {1, 1, 1, 1, 1}},
              "05c16f831189c6ee86320d09d4111c1ed006f6a05c0a6507bfcc9b8a7e1c568a");
        check({{-1, 2, 1, 3, 3}, {2, 2, 2, 2, 3}},
              "790138624090cca88f0249d81a112a66568a913aad795e06101674d17ade2882");
        check({{12, -12, -12, -12, -12}, {1, 1, 1, 1, 1}},
              "2d9d13f6626bef578115f8f11c59a8c78c53ec73bacfdc421e0a9c357273784a");
        check({{-12, 12, -12, 12, -12}, {2, 3, 4, 2, 1}},
              "1495bc6861b5b70e9d69753982118f301f509c33827cfae6d96a7e2ae2eae953");
        check({{12, 11, 11, 11, 12}, {1, 3, 1, 3, 1}},
              "ba050bf196876cd435f2c044736fb4b52a498de50e3a5e0d94cd46260ba36586");
        check({{0, 0, 0, 0, 0}, {1, 3, 5, 6, 8}},
              "7570796facdad491d7f350e3323fb300c294649fe37037d79041959876db454d");
        check({{1, 2, 3, 4, 5}, {1, 2, 3, 4, 5}},
              "f13d8f7290314e3bb933be41aa7f42ed2befd8de50ff77fff908b4294bd41535");

        const OnboardEq reading{{{-1, 2, 1, 3, 3}, {2, 2, 2, 2, 3}}, {{0, 0, 0, 0, 0}, {2, 2, 2, 2, 2}}};
        const auto save = saveParameters(reading);
        QCOMPARE(quint8(save[0]), 0x80);
        QCOMPARE(save.sliced(1), currentParameters(reading.current).sliced(1));
        QCOMPARE(digest(save), "e6c23880cc4f7203b3b23d6b2650a5a1841cae74fa493795f01af6051a71b6e2");
    }

    void invalidEqParameters()
    {
        EqCurve curve{{}, {2, 2, 2, 2, 2}};
        for (int gain : {-13, 13}) {
            curve.gains.back() = gain;
            QVERIFY_THROWS_EXCEPTION(QString, currentParameters(curve));
        }
        curve.gains.back() = 0;
        for (int width : {-1, 0, 128}) {
            curve.widths[2] = width;
            QVERIFY_THROWS_EXCEPTION(QString, saveParameters(OnboardEq{curve, {}}));
        }
    }

    void currentSaveAndRestore()
    {
        Peer peer;
        const auto io = peer.transport();
        // These are separate requests. A failed operation never triggers
        // an implicit second write, including a write to undo it.
        auto changed = setCurrentEq(io, original, edit.gains);
        QVERIFY(changed == (OnboardEq{edit, original.saved}));
        QCOMPARE(peer.reads, QList<int>({0x1a, 0x1b, 0x1c, 0x1e}));
        auto stored = saveCurrentEq(io, changed);
        QVERIFY(stored == (OnboardEq{edit, edit}));
        QCOMPARE(peer.sent, 10);
        QVERIFY(saveCurrentEq(io, stored) == stored);
        QVERIFY(setCurrentEq(io, stored, edit.gains) == stored);
        QCOMPARE(peer.sent, 10);

        // The two originals have different Q values. Restore saved first,
        // then return current to its own curve.
        changed = restoreCurrentEq(io, stored, original.saved);
        stored = saveCurrentEq(io, changed);
        QVERIFY(stored == (OnboardEq{original.saved, original.saved}));
        QVERIFY(restoreCurrentEq(io, stored, original.current) == original);
        QVERIFY(onboardEq(io.read) == original);
        QCOMPARE(peer.selectors, QList<int>({0, 128, 0, 128, 0}));
        QCOMPARE(peer.sent, 25);
        QVERIFY(peer.matched);
    }

    void interruptedSaveProcess()
    {
        for (int part = 1; part <= 5; ++part) {
            // The sender exits at a report boundary and cannot perform
            // cleanup. The simulated receiver outlives the sending process.
            int fd[2];
            QVERIFY(::socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, fd) == 0);
            auto close = qScopeGuard([&] { ::close(fd[0]); ::close(fd[1]); });
            Peer receiver;
            receiver.response.clear();
            QProcess sender;
            sender.setChildProcessModifier([socket = fd[0]] {
                if (::dup2(socket, STDIN_FILENO) < 0)
                    ::_exit(2);
            });
            sender.start(QCoreApplication::applicationFilePath(), {"--interrupt-fixture", QString::number(part)});
            QVERIFY(sender.waitForStarted());
            {
                std::jthread listen([&] { receiver.serve(fd[1]); });
                auto done = qScopeGuard([&] { ::shutdown(fd[0], SHUT_WR); });
                QVERIFY(sender.waitForFinished(4000));
                QCOMPARE(sender.exitStatus(), QProcess::NormalExit);
                QCOMPARE(sender.exitCode(), 0);
            }
            QCOMPARE(receiver.sent, part);
            QVERIFY(receiver.matched);
            const OnboardEq committed{original.current, original.current};
            QVERIFY(receiver.state == (part == 5 ? committed : original));

            // New session with no sender-side cache. Test both storage
            // outcomes after the final report, including power cycling
            // back to the saved curve before the receiver is reopened.
            for (const bool stored : {false, true}) {
                if (stored && part != 5)
                    continue;
                for (const bool powerCycle : {false, true}) {
                    Peer fresh;
                    fresh.state = stored ? receiver.state : original;
                    if (powerCycle)
                        fresh.state.current = fresh.state.saved;
                    const auto io = fresh.transport();
                    auto reading = onboardEq(io.read);
                    QVERIFY(reading == fresh.state);
                    if (reading != original)
                        QVERIFY_THROWS_EXCEPTION(QString, saveCurrentEq(io, original));
                    QCOMPARE(fresh.sent, 0);

                    // Explicit recovery only. Load the original saved
                    // parameters first if flash actually changed.
                    if (stored) {
                        reading = restoreCurrentEq(io, reading, original.saved);
                        reading = saveCurrentEq(io, reading);
                    }
                    if (reading.current != original.current)
                        reading = restoreCurrentEq(io, reading, original.current);
                    QVERIFY(reading == original);
                    QVERIFY(onboardEq(io.read) == original);
                    QCOMPARE(fresh.sent, stored ? 15 : powerCycle ? 5 : 0);
                    QVERIFY(fresh.matched);
                }
            }
        }
    }

    void receiverSession()
    {
        // Use real packet boundaries, poll and nonblocking reads. No HID
        // nodes, audio or real storage are involved.
        int fd[2];
        QVERIFY(::socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, fd) == 0);
        auto close = qScopeGuard([&] { ::close(fd[0]); ::close(fd[1]); });
        QVERIFY(::fcntl(fd[0], F_SETFL, O_NONBLOCK) == 0);
        Channel channel(fd[0], QDeadlineTimer(4000, Qt::PreciseTimer));
        auto io = eqTransport(channel);
        Peer peer;
        peer.state.current.widths = {1, 3, 2, 4, 2};
        const auto before = peer.state;
        {
            std::jthread receiver([&] { peer.serve(fd[1]); });
            auto done = qScopeGuard([&] { ::shutdown(fd[0], SHUT_WR); });
            auto next = before;
            --next.current.gains[2];
            QVERIFY(setCurrentEq(io, before, next.current.gains) == next);
            QVERIFY(onboardEq(io.read) == next);
            QVERIFY_THROWS_EXCEPTION(QString, setCurrentEq(io, before, edit.gains));
            QVERIFY(setCurrentEq(io, next, before.current.gains) == before);
            QVERIFY(onboardEq(io.read) == before);

            // Queue an interruption at the exact moment the last read
            // matches. A subsequent reconnect does not validate the pair.
            bool injected = false;
            io.read = [&](const QByteArray &request, const Replies &filter) {
                auto intercept = filter;
                intercept.matches = [&](const QByteArray &frame) {
                    const bool accepted = filter.matches(frame);
                    if (request[9] == 0x1b && accepted) {
                        injected = ::write(fd[1], offline.data(), 64) == 64 &&
                                   ::write(fd[1], online.data(), 64) == 64;
                    }
                    return accepted;
                };
                return channel.exchange(request, intercept);
            };
            QVERIFY_THROWS_EXCEPTION(QString, onboardEq(io.read));
            QVERIFY(injected);
            QVERIFY(onboardEq(eqTransport(channel).read) == before);
        }
        QVERIFY(peer.matched);
        QVERIFY(peer.state == before);
        QCOMPARE(peer.selectors, QList<int>({0, 0}));
        QCOMPARE(peer.sent, 10);
    }

    void conflictingEqReplies()
    {
        int fd[2];
        QVERIFY(::socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, fd) == 0);
        auto close = qScopeGuard([&] { ::close(fd[0]); ::close(fd[1]); });
        QVERIFY(::fcntl(fd[0], F_SETFL, O_NONBLOCK) == 0);
        Channel channel(fd[0], QDeadlineTimer(4000, Qt::PreciseTimer));
        Peer peer;
        std::jthread receiver([&] { peer.serve(fd[1]); });
        auto done = qScopeGuard([&] { ::shutdown(fd[0], SHUT_WR); });
        for (const int id : {0x1a, 0x1b}) {
            const auto curve = id == 0x1a ? original.current : original.saved;
            auto duplicate = curveReply(curve, id);
            duplicate.back() = 42; // USB padding is not part of the answer.
            auto different = duplicate;
            ++different[15]; // Same gain, different Q.
            auto error = rejected;
            error[10] = char(id);
            for (const auto &extra : {duplicate, different, error}) {
                bool injected = false;
                const Exchange read = [&](const QByteArray &request, const Replies &filter) {
                    auto intercept = filter;
                    intercept.matches = [&](const QByteArray &frame) {
                        const bool accepted = filter.matches(frame);
                        if (!injected && request[9] == id && accepted)
                            injected = ::write(fd[1], extra.data(), 64) == 64;
                        return accepted;
                    };
                    return channel.exchange(request, intercept);
                };
                if (extra == duplicate) {
                    QVERIFY(onboardEq(read) == original);
                } else {
                    QVERIFY_THROWS_EXCEPTION(QString, onboardEq(read));
                }
                QVERIFY(injected);
                QVERIFY(onboardEq(eqTransport(channel).read) == original);
            }
        }
    }

    void lateCurveDuringChange()
    {
        for (const bool saved : {false, true}) {
            for (const bool after : {false, true}) {
                Peer peer;
                auto io = peer.transport();
                const int id = after ? (saved ? 0x1e : 0x1c) : (saved ? 0x1b : 0x1a);
                auto late = curveReply(after || !saved ? original.current : original.saved, id);
                ++late[15]; // Same gains, different width.
                io.read = [&](const QByteArray &request, const Replies &filter) {
                    const auto reply = peer.read(request, filter);
                    if (request == packet("51 03 00 03 0a") && !after)
                        filter.matches(late);
                    if (request[9] == 0x1e && after)
                        peer.queue.append(late);
                    return reply;
                };
                QVERIFY_THROWS_EXCEPTION(QString, saveCurrentEq(io, original));
                QCOMPARE(peer.sent, after ? 5 : 0);
                QVERIFY(peer.matched);
            }
        }

        // A prior read can also be contradicted after the bridge check,
        // between outgoing reports, or during the verification pair.
        for (const int part : {0, 2, 5}) {
            Peer peer;
            auto io = peer.transport();
            bool injected = false;
            io.receive = [&](EqTransport::Mode mode) {
                if (part < 5 && !injected && peer.sent == part) {
                    injected = true;
                    return curveReply(edit, 0x1b);
                }
                return peer.transport().receive(mode);
            };
            io.read = [&](const QByteArray &request, const Replies &filter) {
                if (part == 5 && request[9] == 0x1e) {
                    injected = true;
                    filter.queued(curveReply(edit, 0x1c));
                }
                return peer.read(request, filter);
            };
            QVERIFY_THROWS_EXCEPTION(QString, saveCurrentEq(io, original));
            QCOMPARE(peer.sent, part);
            QVERIFY(injected && peer.matched);
        }
    }

    void lateEqRejection()
    {
        for (const int id : {0x1c, 0x1e}) {
            for (const bool queued : {false, true}) {
                Peer peer;
                auto io = peer.transport();
                io.read = [&](const QByteArray &request, const Replies &filter) {
                    if (request[9] == id && queued)
                        filter.queued(rejected);
                    const auto reply = peer.read(request, filter);
                    if (request[9] == id && !queued)
                        filter.matches(rejected);
                    return reply;
                };
                try {
                    saveCurrentEq(io, original);
                    QFAIL("A delayed rejection contradicted the storage acknowledgment.");
                } catch (const QString &error) {
                    QVERIFY(error.contains("uncertain"));
                }
                QCOMPARE(peer.sent, 5);
                QVERIFY(onboardEq(io.read) == (OnboardEq{original.current, original.current}));
                QVERIFY(peer.matched);
            }
        }
    }

    void lostAcknowledgment()
    {
        int fd[2];
        QVERIFY(::socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, fd) == 0);
        auto close = qScopeGuard([&] { ::close(fd[0]); ::close(fd[1]); });
        QVERIFY(::fcntl(fd[0], F_SETFL, O_NONBLOCK) == 0);
        Channel channel(fd[0], QDeadlineTimer(4000, Qt::PreciseTimer));
        const auto io = eqTransport(channel);
        Peer peer;
        peer.response = {forwarded, acknowledged.first(10), acknowledged + 'x'};
        // A matching ACK already in the queue must not answer a new SET.
        QCOMPARE(::write(fd[1], acknowledged.data(), 64), 64);
        {
            std::jthread receiver([&] { peer.serve(fd[1]); });
            auto done = qScopeGuard([&] { ::shutdown(fd[0], SHUT_WR); });
            try {
                setCurrentEq(io, original, edit.gains);
                QFAIL("Missing nested reply must leave the result uncertain.");
            } catch (const QString &error) {
                QVERIFY(error.contains("uncertain"));
            }
            QVERIFY(onboardEq(io.read) == (OnboardEq{edit, original.saved}));
        }
        QVERIFY(peer.matched);
        QCOMPARE(peer.sent, 5);
        QCOMPARE(peer.selectors, QList<int>{0});
    }

    void interruptedSession()
    {
        int fd[2];
        QVERIFY(::socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_NONBLOCK | SOCK_CLOEXEC, 0, fd) == 0);
        auto close = qScopeGuard([&] { ::close(fd[0]); ::close(fd[1]); });
        Channel expired(fd[0], QDeadlineTimer(0));
        QVERIFY_THROWS_EXCEPTION(QString, onboardEq(eqTransport(expired).read));
        Channel channel(fd[0], QDeadlineTimer(4000, Qt::PreciseTimer));
        auto io = eqTransport(channel);
        const Replies filter{[](const QByteArray &) {}, [](const QByteArray &) { return true; }, {}};
        QVERIFY_THROWS_EXCEPTION(QString, io.read(packet("51 3d 01"), filter));
        for (int i = 0; i < 64; ++i)
            QCOMPARE(::write(fd[1], online.data(), 64), 64);
        QVERIFY_THROWS_EXCEPTION(QString, onboardEq(io.read));
        char bytes[65];
        QCOMPARE(::read(fd[1], bytes, sizeof bytes), -1);
        QCOMPARE(errno, EAGAIN);
        Peer peer;
        io.read = peer.transport().read;
        io.send = [&](QByteArrayView report) {
            const auto size = channel.send(report);
            if (::read(fd[1], bytes, sizeof bytes) != 64)
                return qsizetype(-1);
            peer.send(QByteArrayView(bytes, 64));
            if (peer.sent == 2)
                ::shutdown(fd[1], SHUT_RDWR);
            return size;
        };
        QVERIFY_THROWS_EXCEPTION(QString, setCurrentEq(io, original, edit.gains));
        QCOMPARE(peer.sent, 2);
        QVERIFY(peer.matched);
        QVERIFY(peer.state == original);
    }

    void refuseStaleOrSmall()
    {
        Peer peer;
        const auto io = peer.transport();
        auto stale = original;
        stale.saved.widths[4] = 2;
        QVERIFY_THROWS_EXCEPTION(QString, setCurrentEq(io, stale, edit.gains));
        stale = original;
        ++stale.current.gains.front();
        QVERIFY_THROWS_EXCEPTION(QString, saveCurrentEq(io, stale));
        for (const auto *capacity : {"51 08 00 03 0a 03 7a 00 00 01", "51 08 00 03 0a 00 ff 00 01 01"}) {
            peer.capacity = packet(capacity);
            QVERIFY_THROWS_EXCEPTION(QString, saveCurrentEq(io, original));
        }
        QCOMPARE(peer.sent, 0);
        QVERIFY(peer.matched);
    }

    void stopBetweenReports()
    {
        for (int limit = 0; limit <= 5; ++limit) {
            Peer peer;
            auto io = peer.transport();
            std::stop_source cancel;
            if (!limit)
                cancel.request_stop();
            io.send = [&](QByteArrayView report) {
                const auto size = peer.send(report);
                if (peer.sent == limit)
                    cancel.request_stop();
                return size;
            };
            const auto apply = [&] { return setCurrentEq(io, original, edit.gains, cancel.get_token()); };
            if (limit < 5) {
                QVERIFY_THROWS_EXCEPTION(QString, apply());
                QVERIFY(peer.state == original);
            } else {
                QVERIFY(apply() == (OnboardEq{edit, original.saved}));
                QCOMPARE(peer.reads, QList<int>({0x1a, 0x1b, 0x1c, 0x1e}));
            }
            QCOMPARE(peer.sent, limit);
            QVERIFY(peer.matched);
        }
    }

    void shortReport()
    {
        for (int limit = 1; limit <= 5; ++limit) {
            Peer peer;
            auto io = peer.transport();
            io.send = [&](QByteArrayView report) {
                const auto size = peer.send(report);
                return peer.sent == limit ? size - 1 : size;
            };
            try {
                saveCurrentEq(io, original);
                QFAIL("A short transfer cannot confirm an EQ change.");
            } catch (const QString &error) {
                QVERIFY(error.contains("uncertain"));
            }
            QCOMPARE(peer.sent, limit);
            QCOMPARE(peer.reads.size(), 2);
            // A short write of the last report might still have applied.
            const auto recovered = onboardEq(io.read);
            QVERIFY(recovered.saved == (limit == 5 ? original.current : original.saved));
            QCOMPARE(peer.sent, limit);
            QVERIFY(peer.matched);
        }
    }

    void loseLink()
    {
        {
            Peer peer;
            auto io = peer.transport();
            io.read = [&](const QByteArray &request, const Replies &filter) {
                const auto reply = peer.read(request, filter);
                if (request[9] == 0x1e)
                    peer.queue = {offline, online};
                return reply;
            };
            QVERIFY_THROWS_EXCEPTION(QString, setCurrentEq(io, original, edit.gains));
            QCOMPARE(peer.sent, 5);
        }
        for (int limit = 0; limit <= 5; ++limit) {
            Peer peer;
            auto io = peer.transport();
            auto receive = io.receive;
            io.receive = [&](EqTransport::Mode mode) {
                if (peer.sent == limit) {
                    peer.queue.prepend(online);
                    peer.queue.prepend(offline);
                }
                return receive(mode);
            };
            QVERIFY_THROWS_EXCEPTION(QString, saveCurrentEq(io, original));
            QCOMPARE(peer.sent, limit);
            QVERIFY(peer.matched);
        }
        for (int verify : {0x1c, 0x1e}) {
            Peer peer;
            auto io = peer.transport();
            io.read = [&](const QByteArray &request, const Replies &filter) {
                if (request[9] == verify)
                    filter.queued(offline);
                return peer.read(request, filter);
            };
            QVERIFY_THROWS_EXCEPTION(QString, setCurrentEq(io, original, edit.gains));
            QCOMPARE(peer.sent, 5);
            QVERIFY(peer.matched);
        }
    }

    void ackAndRecovery()
    {
        for (const auto &response : {QList<QByteArray>{}, QList<QByteArray>{forwarded},
             QList<QByteArray>{forwarded, rejected}, QList<QByteArray>{packet("51 05 00 ff 03 1a 01")},
             QList<QByteArray>{packet("51 08 00 03 10 00 03 00 09 2b")},
             QList<QByteArray>{packet("51 09 00 03 10 00 04 00 09 2a 00")}}) {
            Peer peer;
            const auto io = peer.transport();
            peer.queue = {acknowledged}; // Late reply from an earlier command.
            peer.response = response;
            QVERIFY_THROWS_EXCEPTION(QString, saveCurrentEq(io, original));
            QCOMPARE(peer.reads.size(), 2);
            QCOMPARE(peer.sent, 5);
            // Lost ACK with a successful change. An independent read
            // discovers the new state. The old snapshot can no longer write.
            const auto recovered = onboardEq(io.read);
            QVERIFY(recovered == (OnboardEq{original.current, original.current}));
            QVERIFY_THROWS_EXCEPTION(QString, saveCurrentEq(io, original));
            QCOMPARE(peer.sent, 5);
            QVERIFY(peer.matched);
        }
        for (const auto &early : {acknowledged, rejected}) {
            Peer peer;
            auto io = peer.transport();
            io.send = [&](QByteArrayView report) {
                peer.queue.append(early);
                return peer.send(report);
            };
            QVERIFY_THROWS_EXCEPTION(QString, saveCurrentEq(io, original));
            QCOMPARE(peer.sent, 1);
            QVERIFY(peer.matched);
        }
    }

    void verifyBoth()
    {
        for (const bool saving : {false, true}) {
            for (const bool saved : {false, true}) {
                Peer peer;
                auto io = peer.transport();
                io.read = [&](const QByteArray &request, const Replies &filter) {
                    if (request[9] == (saved ? 0x1e : 0x1c))
                        ++(saved ? peer.state.saved : peer.state.current).widths[2];
                    return peer.read(request, filter);
                };
                if (saving) {
                    QVERIFY_THROWS_EXCEPTION(QString, saveCurrentEq(io, original));
                } else {
                    QVERIFY_THROWS_EXCEPTION(QString, setCurrentEq(io, original, edit.gains));
                }
                QCOMPARE(peer.reads, QList<int>({0x1a, 0x1b, 0x1c, 0x1e}));
                QCOMPARE(peer.sent, 5);
                QVERIFY(peer.matched);
            }
        }
    }
};

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    if (argc == 3 && QByteArrayView(argv[1]) == "--interrupt-fixture") {
        // Only the test's anonymous local packet socket can be a peer.
        int domain = 0, type = 0;
        socklen_t size = sizeof(int);
        if (::getsockopt(0, SOL_SOCKET, SO_DOMAIN, &domain, &size) || domain != AF_UNIX ||
            ::getsockopt(0, SOL_SOCKET, SO_TYPE, &type, &size) || type != SOCK_SEQPACKET ||
            ::fcntl(0, F_SETFL, O_NONBLOCK))
            return 2;
        const int limit = QByteArray(argv[2]).toInt();
        Channel channel(0, QDeadlineTimer(3000, Qt::PreciseTimer));
        auto io = eqTransport(channel);
        int sent = 0;
        io.send = [&](QByteArrayView frame) {
            const auto written = channel.send(frame);
            if (written == frame.size() && ++sent == limit)
                ::_exit(0);
            return written;
        };
        try {
            saveCurrentEq(io, original);
        } catch (const QString &) {
            return 3;
        }
        return 4;
    }
    EqTransferTest test;
    return QTest::qExec(&test, argc, argv);
}
#include "eqtransfer.moc"
