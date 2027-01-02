module;
#include <QByteArray>
#include <QByteArrayView>
#include <QDeadlineTimer>
#include <QString>
#include <QThread>
#include <cerrno>
#include <functional>
#include <poll.h>
#include <stop_token>
#include <unistd.h>

export module crosspoint.centurion.io;
import crosspoint.centurion;
import crosspoint.centurion.wire;

namespace crosspoint::centurion
{
namespace
{
const auto changed = QStringLiteral("The headset receiver changed. Reconnect it and refresh.");
const auto busy = QStringLiteral("The receiver is busy. Refresh in a moment.");
const auto timeout = QStringLiteral("No headset reply. Wake the headset or reconnect its receiver.");
}

// One borrowed, nonblocking, exclusively locked receiver. The overall
// deadline includes discovery and locking. Only a send starts a reply timer.
export class Channel {
    int fd;
    QDeadlineTimer session, reply;

    void check() const
    {
        if (QThread::currentThread()->isInterruptionRequested() || session.hasExpired())
            throw timeout;
    }

    static bool valid(const QByteArray &frame)
    {
        return frame.size() == wire::reportSize && frame.front() == wire::reportId;
    }

    void drain(const auto &observe)
    {
        for (int n = 0; n < 64; ++n) {
            const auto frame = receive(Mode::Poll);
            if (frame.isEmpty())
                return;
            if (valid(frame))
                observe(frame);
        }
        throw busy;
    }

public:
    enum class Mode { Poll, Wait };

    Channel(int descriptor, QDeadlineTimer deadline) : fd(descriptor), session(deadline) {}
    Channel(const Channel &) = delete;
    Channel &operator=(const Channel &) = delete;

    qsizetype send(QByteArrayView report, std::stop_token stop = {})
    {
        if (report.size() != wire::reportSize || report[0] != wire::reportId)
            throw QStringLiteral("Invalid headset request.");
        check();
        if (stop.stop_requested())
            throw changed;
        reply = QDeadlineTimer(650, Qt::PreciseTimer);
        // A failed or partial write might already have reached the device.
        // Never repeat it, even on EINTR.
        return ::write(fd, report.data(), report.size());
    }

    QByteArray receive(Mode mode)
    {
        for (;;) {
            check();
            if (mode == Mode::Wait) {
                const auto left = qMin(session.remainingTime(), reply.remainingTime());
                if (left <= 0)
                    throw timeout;
                pollfd channel{fd, POLLIN, 0};
                const auto ready = ::poll(&channel, 1, int(left));
                if (ready < 0 && errno == EINTR)
                    continue;
                if (!ready)
                    throw timeout;
                if (ready < 0 || (channel.revents & (POLLERR | POLLHUP | POLLNVAL)))
                    throw changed;
            }
            char bytes[wire::reportSize + 1]; // Detect oversized reports.
            const auto size = ::read(fd, bytes, sizeof bytes);
            if (size < 0 && errno == EINTR)
                continue;
            if (size < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
                if (mode == Mode::Poll)
                    return {};
                continue;
            }
            if (size <= 0)
                throw changed;
            check();
            if (mode == Mode::Wait && reply.hasExpired())
                throw timeout;
            return QByteArray(bytes, size);
        }
    }

    QByteArray exchange(const QByteArray &request, const Replies &replies)
    {
        if (request.size() != wire::reportSize || request.front() != wire::reportId ||
            request[2] != 0 || !replies.matches || !replies.queued)
            throw QStringLiteral("Invalid headset request.");
        // Hidraw queues reports separately per open, including while
        // waiting for flock. Retain radio events, never an old answer.
        drain(replies.queued);
        if (send(request, replies.stop) != request.size())
            throw QStringLiteral("The receiver could not accept the headset request.");
        for (;;) {
            const auto frame = receive(Mode::Wait);
            if (valid(frame) && replies.matches(frame)) {
                // Observe a disconnect queued behind the matching reply
                // before returning it. A SET still gets its verification.
                drain(replies.matches);
                return frame;
            }
        }
    }
};
}
