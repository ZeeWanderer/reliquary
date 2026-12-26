module;
#include <algorithm>
#include <span>
#include <iterator>
#include <cstdint>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <ctime>
#include <cerrno>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

module multitap.gamepad;

namespace multitap::pad
{
State Mixer::combine(std::span<const Source> inputs)
{
    State result;
    for (const auto &input : inputs) result.pressed |= input.state.pressed;
    // Up + down and left + right cancel. A held button survives a release
    // on another pad. Each stick keeps both axes until its owner lets go.
    for (auto pair : {3u, 12u})
        if ((result.pressed & pair) == pair) result.pressed &= ~pair;
    for (unsigned i = 0; i < 2; ++i) {
        uint64_t winner = 0;
        float best = 0;
        for (const auto &input : inputs) {
            const auto stick = input.state.axes[i];
            if (std::max(std::abs(stick.x), std::abs(stick.y)) < 0.2395f) continue;
            const float strength = stick.x * stick.x + stick.y * stick.y;
            if (strength <= best && owners[i] != input.handle) continue;
            result.axes[i] = stick;
            winner = input.handle;
            best = strength;
            if (winner == owners[i]) break;
        }
        owners[i] = winner;
    }
    return result;
}

bool Policy::allows(unsigned id) const
{
    return enabled && id && std::ranges::find(sessions, id) != std::end(sessions);
}

namespace
{
int64_t now()
{
    timespec t{};
    clock_gettime(CLOCK_BOOTTIME, &t);
    return t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

bool openSocket(Channel &channel, unsigned app, bool server)
{
    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    const int n = std::snprintf(addr.sun_path + 1, sizeof(addr.sun_path) - 1,
                                "multitap.pad.1.%u.%u", getuid(), app);
    const auto size = socklen_t(offsetof(sockaddr_un, sun_path) + 1 + n);
    auto *address = reinterpret_cast<sockaddr *>(&addr);
    channel.fd = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    if (channel.fd < 0) return false;
    if (server ? (bind(channel.fd, address, size) == 0 && listen(channel.fd, 1) == 0)
               : connect(channel.fd, address, size) == 0) return true;
    channel.close();
    return false;
}

bool sameUser(Channel &channel)
{
    ucred credentials{};
    socklen_t size = sizeof(credentials);
    if (!getsockopt(channel.fd, SOL_SOCKET, SO_PEERCRED, &credentials, &size) &&
        size == sizeof(credentials) && credentials.uid == getuid()) return true;
    channel.close();
    return false;
}

template <typename T> bool writePacket(Channel &channel, const T &packet)
{
    if (send(channel.fd, &packet, sizeof(packet), MSG_NOSIGNAL) == sizeof(packet)) return true;
    channel.close();
    return false;
}

template <typename T> bool latest(Channel &channel, T &packet)
{
    bool received = false;
    // Bound per-frame work even with a misbehaving peer.
    for (int i = 0; i < 16; ++i) {
        T next{};
        const auto n = recv(channel.fd, &next, sizeof(next), MSG_TRUNC);
        if (n < 0 && errno == EINTR) continue;
        if (n < 0 && errno == EAGAIN) return received;
        if (n != sizeof(next)) break;
        packet = next;
        received = true;
    }
    channel.close();
    return false;
}
}

void Channel::close()
{
    if (fd >= 0) ::close(fd);
    fd = -1;
}
Channel::~Channel() { close(); }

void Host::reset()
{
    peer.close();
    listener.close();
    detected = false;
    report = {};
    lastSeen = 0;
}

bool Host::publish(unsigned app, Policy policy)
{
    if (listener.fd < 0 && !openSocket(listener, app, true)) return false;
    if (peer.fd < 0) {
        report = {};
        lastSeen = 0;
        peer.fd = accept4(listener.fd, nullptr, nullptr, SOCK_CLOEXEC | SOCK_NONBLOCK);
        if (peer.fd < 0 || !sameUser(peer)) return false;
        accepted = now();
    }
    if (latest(peer, report)) lastSeen = now();
    policy.sent = now();
    if (policy.sent - (lastSeen ? lastSeen : accepted) > 1250) peer.close();
    if (peer.fd < 0 || !writePacket(peer, policy)) return false;
    if (!lastSeen || report.controllers > limit || report.contributors > report.controllers) return false;
    detected = true;
    return true;
}

Policy Client::poll(unsigned app)
{
    if (peer.fd < 0) {
        policy = {};
        const auto time = now();
        if (time < nextAttempt) return {};
        nextAttempt = time + 1000;
        if (!openSocket(peer, app, false) || !sameUser(peer)) return {};
    }
    update = latest(peer, policy);
    return current() ? policy : Policy{};
}

bool Client::current() const
{
    return peer.fd >= 0 && policy.sent && now() - policy.sent <= 750;
}

void Client::respond(Report report)
{
    if (update && peer.fd >= 0) writePacket(peer, report);
    update = false;
}
}
