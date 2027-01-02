module;
#include <QByteArray>
#include <QByteArrayView>
#include <QString>
#include <array>
#include <functional>
#include <stop_token>

export module crosspoint.centurion.transfer;
import crosspoint.centurion;
import crosspoint.centurion.eq;
import crosspoint.centurion.io;
import crosspoint.centurion.link;
import crosspoint.centurion.wire;

namespace crosspoint::centurion
{
// One pinned, exclusive receiver session. Only the test target supplies
// this interface. The live transport cannot dispatch a multi-report SET.
export struct EqTransport {
    Exchange read;
    std::function<qsizetype(QByteArrayView)> send;
    using Mode = Channel::Mode;
    std::function<QByteArray(Mode)> receive;
};

export EqTransport eqTransport(Channel &channel)
{
    return {
        [&](const QByteArray &request, const Replies &replies) { return channel.exchange(request, replies); },
        [&](QByteArrayView frame) { return channel.send(frame); },
        [&](EqTransport::Mode mode) { return channel.receive(mode); }
    };
}

namespace
{
constexpr int setEq = 0x2a;

void checkStop(std::stop_token stop)
{
    if (stop.stop_requested())
        throw QStringLiteral("Headset EQ change cancelled.");
}

void receive(const EqTransport &io, link::EqReader &eq, bool started, EqTransport::Mode mode)
{
    // A queued ACK cannot confirm the last report. A rejection or a
    // premature nested reply during a split transfer invalidates it.
    for (int n = 0; n < 64; ++n) {
        const auto frame = io.receive(mode);
        if (frame.isEmpty()) {
            if (mode == EqTransport::Mode::Poll)
                return;
            throw QStringLiteral("No EQ acknowledgment from the headset.");
        }
        eq.bridge.radio.observe(frame);
        eq.bridge.radio.check(eq.bridge.index);
        for (const auto &reply : eq.pair)
            reply.check(frame);
        if (!started)
            continue;
        const auto ack = link::identify(frame, eq.bridge.index, eq.feature, setEq);
        if (ack.match == link::Match::Ignore)
            continue;
        if (ack.match == link::Match::Rejected)
            throw QStringLiteral("The receiver rejected the headset EQ change.");
        if (mode == EqTransport::Mode::Poll || !ack.data.isEmpty())
            throw QStringLiteral("Unexpected headset EQ acknowledgment.");
        return;
    }
    throw QStringLiteral("The receiver is busy.");
}

OnboardEq change(const EqTransport &io, const OnboardEq &expected, const EqCurve *current, std::stop_token stop)
{
    checkStop(stop);
    if (!io.send || !io.receive)
        throw QStringLiteral("EQ transfer is unavailable.");
    link::EqReader eq(io.read);
    const auto before = eq.curves();
    if (before != expected)
        throw QStringLiteral("Headset EQ has changed. Refresh both curves before applying.");
    const OnboardEq target = current ? OnboardEq{*current, before.saved} : OnboardEq{before.current, before.current};
    if (target == before)
        return before;
    const auto args = current ? currentParameters(*current) : saveParameters(before);
    const auto reports = wire::reports(eq.bridge.index, eq.feature, setEq, args, eq.bridge.capacity(eq.pair));
    bool attempted = false;
    try {
        for (qsizetype pos = 0; pos < reports.size(); pos += wire::reportSize) {
            receive(io, eq, attempted, EqTransport::Mode::Poll);
            checkStop(stop);
            attempted = true;
            const auto part = QByteArrayView(reports).sliced(pos, wire::reportSize);
            if (io.send(part) != part.size())
                throw QStringLiteral("Incomplete headset EQ transfer.");
        }
        // After the last report, finish verification even if the editor
        // has gone away. Never silently retry or roll back a storage write.
        receive(io, eq, true, EqTransport::Mode::Wait);
        const auto actual = eq.curves({link::Operation::Verify, setEq});
        // A loss can already be queued behind the second verification.
        receive(io, eq, true, EqTransport::Mode::Poll);
        if (actual != target)
            throw QStringLiteral("The headset did not confirm both EQ curves.");
        return actual;
    } catch (const QString &error) {
        if (!attempted)
            throw;
        throw error + QStringLiteral(" The result is uncertain. Refresh both curves before another change.");
    }
}
}

export OnboardEq setCurrentEq(const EqTransport &io, const OnboardEq &expected, const std::array<int, 5> &gains,
                              std::stop_token stop = {})
{
    // The profile supplies gains only. Reuse the headset's current Q
    // values, verified along with both gain arrays before dispatch.
    const EqCurve curve{gains, expected.current.widths};
    return change(io, expected, &curve, stop);
}

// An explicit restore may need to reinstate different Q values from a
// previous hardware reading. Keep it separate from regular gain edits.
export OnboardEq restoreCurrentEq(const EqTransport &io, const OnboardEq &expected, const EqCurve &previous)
{
    return change(io, expected, &previous, {});
}

export OnboardEq saveCurrentEq(const EqTransport &io, const OnboardEq &expected, std::stop_token stop = {})
{
    return change(io, expected, nullptr, stop);
}
}
