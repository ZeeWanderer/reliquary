module;
#include <algorithm>
#include <bit>
#include <span>
#include <iterator>
#include <cstdint>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <ctime>
#include <cerrno>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <poll.h>
#include <sys/un.h>
#include <unistd.h>

module multitap.gamepad;

namespace multitap::pad
{
bool Stick::active() const
{
    return std::max(std::abs(x), std::abs(y)) >= 0.2395f;
}

bool State::active() const
{
    return pressed || axes[0].active() || axes[1].active();
}

State Mixer::combine(std::span<const Source> inputs)
{
    State result;
    for (const auto &input : inputs) result.pressed |= input.state.pressed;
    // Up + down and left + right cancel. A held button survives a release
    // on another pad. Each stick keeps both axes until its owner lets go.
    result.pressed = resolveDirections(result.pressed);
    for (unsigned i = 0; i < 2; ++i) {
        uint64_t winner = 0;
        float best = 0;
        for (const auto &input : inputs) {
            const auto stick = input.state.axes[i];
            if (!stick.active()) continue;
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

bool GuestHandles::identify(uint64_t handle, unsigned session)
{
    if (!handle) return false;
    const auto end = guests.begin() + count;
    const auto pos = std::lower_bound(guests.begin(), end, handle);
    if (pos != end && *pos == handle) return session != 0;
    if (!session) return !saturated;
    if (count == guests.size()) saturated = true;
    else {
        std::move_backward(pos, end, end + 1);
        *pos = handle;
        ++count;
    }
    return true;
}

bool Policy::allows(unsigned id) const
{
    return id && std::ranges::find(sessions, id) != std::end(sessions);
}

void Activity::observe(unsigned mask, const Report &report)
{
    if (!mask) return;
    pulses |= mask;
    peak = std::max(peak, unsigned(std::popcount(mask)));
    // A guest may expose both a physical pad and an emulated copy.
    // Peak counts devices. Solo and overlap describe who was playing.
    unsigned local = 0, guests = 0;
    const auto first = report.devices[std::countr_zero(mask)].session;
    bool single = true;
    for (unsigned i = 0; i < report.controllers; ++i) {
        if (!(mask & (1u << i))) continue;
        const auto &device = report.devices[i];
        if (!device.known || device.session != first) single = false;
        if (device.known) (device.session ? guests : local) |= 1u << i;
    }
    if (single) solo |= mask;
    if (local) withHost |= guests;
}

void Activity::write(Report &report) const
{
    report.peak = peak;
    for (unsigned i = 0; i < report.controllers; ++i)
        report.devices[i].active = ((pulses >> i) & 1) * Device::Input |
                                   ((solo >> i) & 1) * Device::Solo |
                                   ((withHost >> i) & 1) * Device::WithHost;
}

namespace
{
// A permissions change can race an in-flight report. Match the reply to
// the policy that authorized it, including across a quick stop and restart.
struct Request {
    uint64_t revision;
    Policy policy;
};
struct Reply {
    uint64_t revision;
    int64_t sent;
    Report report;
};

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
                                "multitap.pad.5.%u.%u", getuid(), app);
    const auto size = socklen_t(offsetof(sockaddr_un, sun_path) + 1 + n);
    auto *address = reinterpret_cast<sockaddr *>(&addr);
    channel.fd = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    if (channel.fd < 0) return false;
    if (server ? (bind(channel.fd, address, size) == 0 && listen(channel.fd, 1) == 0)
               : connect(channel.fd, address, size) == 0) return true;
    channel.close();
    return false;
}

int peerProcess(Channel &channel)
{
    ucred credentials{};
    socklen_t size = sizeof(credentials);
    if (!getsockopt(channel.fd, SOL_SOCKET, SO_PEERCRED, &credentials, &size) &&
        size == sizeof(credentials) && credentials.uid == getuid())
        return credentials.pid;
    channel.close();
    return -1;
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
    lifetime.close();
    owner = 0;
    detected = false;
    report = {};
    desired = {};
    revision = 0;
    lastSeen = 0;
}

bool Host::instanceEnded() const
{
    if (lifetime.fd < 0) return false;
    pollfd process{lifetime.fd, POLLIN, 0};
    return ::poll(&process, 1, 0) != 0 && (process.revents || errno != EINTR);
}

// The live pad has an inherited, single-use connection. It must never
// discover or compete with the per-game launcher's socket.
int Host::openPair()
{
    int fds[2];
    if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_NONBLOCK | SOCK_CLOEXEC, 0, fds)) return -1;
    reset();
    peer.fd = fds[0];
    accepted = now();
    return fds[1];
}

bool Host::publish(unsigned app, Policy policy)
{
    if (!app && peer.fd < 0) return false;
    if (app && listener.fd < 0 && !openSocket(listener, app, true)) return false;
    if (peer.fd < 0) {
        report = {};
        lastSeen = 0;
        peer.fd = accept4(listener.fd, nullptr, nullptr, SOCK_CLOEXEC | SOCK_NONBLOCK);
        if (peer.fd < 0) return false;
        const auto pid = peerProcess(peer);
        if (pid <= 0 || (owner && owner != pid)) {
            peer.close();
            return false;
        }
        // The AppID names the socket, not the game instance. Retain the
        // original process across focus timeouts, even if Steam never
        // reports an idle tick between two launches of the same title.
        if (!owner) {
#ifdef SO_PEERPIDFD
            socklen_t size = sizeof(lifetime.fd);
            if (getsockopt(peer.fd, SOL_SOCKET, SO_PEERPIDFD, &lifetime.fd, &size) < 0)
#endif
                lifetime.fd = syscall(SYS_pidfd_open, pid, 0);
            if (lifetime.fd < 0) {
                peer.close();
                return false;
            }
            owner = pid;
        }
        accepted = now();
    }
    if (app && instanceEnded()) {
        peer.close();
        report = {};
        return false;
    }
    if (desired != policy) {
        // Ignore previous pulses immediately. Starting or stopping a test
        // does not interrupt sharing or change the contributor lights.
        for (auto &device : report.devices) device.active = device.nativeSample = 0;
        report.sampled = report.peak = 0;
        desired.testing = policy.testing;
        if (desired != policy) {
            report.contributors = 0;
            report.returned = report.driver = 0;
            for (auto &device : report.devices) device.contributing = 0;
        }
        desired = policy;
        ++revision;
    }
    Reply reply{};
    const bool received = latest(peer, reply);
    policy.sent = now();
    if (received) {
        if (reply.sent <= 0 || reply.sent > policy.sent || reply.report.controllers > limit ||
            reply.report.outputSlot > reply.report.controllers + 1 || reply.report.outputSlot > limit ||
            reply.report.contributors > reply.report.controllers || reply.report.peak > reply.report.controllers ||
            reply.report.driver > reply.report.controllers || reply.report.driver == 1) {
            peer.close();
            report = {};
            return false;
        }
        if (reply.revision == revision) report = reply.report;
        lastSeen = reply.sent;
    }
    if (policy.sent - (lastSeen ? lastSeen : accepted) > 1250) peer.close();
    if (peer.fd < 0 || !writePacket(peer, Request{revision, policy})) {
        report = {};
        return false;
    }
    if (!lastSeen) return false;
    if (policy.sent - lastSeen > 250) {
        report.returned = report.driver = 0;
        // Games can stop polling on focus loss. Never leave a test light on.
        for (auto &device : report.devices) device.active = device.nativeSample = 0;
        report.sampled = report.peak = 0;
    }
    detected = true;
    return true;
}

Policy Client::poll(unsigned app)
{
    if (peer.fd < 0) {
        policy = {};
        if (!app) return {};
        const auto time = now();
        if (time < nextAttempt) return {};
        nextAttempt = time + 1000;
        // Inside a PID namespace the same user's outer host can have PID
        // zero. Only the host needs a visible PID to track the game.
        if (!openSocket(peer, app, false) || peerProcess(peer) < 0) return {};
    }
    Request request{};
    update = latest(peer, request);
    if (update) {
        revised = revision != request.revision || !current();
        policy = request.policy;
        revision = request.revision;
    }
    return current() ? policy : Policy{};
}

bool Client::current() const
{
    return peer.fd >= 0 && policy.sent && now() - policy.sent <= 750;
}

void Client::respond(const Report &report)
{
    if (update && peer.fd >= 0) writePacket(peer, Reply{revision, now(), report});
    update = false;
}
}
