module;
#include <atomic>
#include <cstdint>
#include <fcntl.h>
#include <new>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

export module crosspoint.voicegate;

export namespace crosspoint::audio::voicegate
{
// Keep the descriptor name across versions. A running tray and a freshly
// rebuilt plugin must reject incompatible layouts before audio can pass.
inline constexpr char descriptor[] = "CROSSPOINT_VOICE_SAMPLE_FD";
enum class Gate { Unavailable, NoListener, Muted, Open };

// Only the route worker changes the gate. The filter observes one audience
// per render block and drops effect tails when a mute or link change happens
// between blocks. This shared mapping never contains microphone audio.
struct State {
    static constexpr uint32_t version = 0x43504701;
    const uint32_t format = version;
    std::atomic<bool> attached{false};
    std::atomic<bool> running{false};
    std::atomic<Gate> gate{Gate::Unavailable};
    std::atomic<uint64_t> audience{1};

    void permit(Gate next) noexcept
    {
        if (gate.load() == next)
            return;
        gate.store(next);
        if (next != Gate::Open)
            ++audience;
    }

    void deactivate() noexcept
    {
        if (running.exchange(false))
            ++audience;
    }
};
static_assert(std::atomic<uint64_t>::is_always_lock_free &&
              std::atomic<Gate>::is_always_lock_free && std::atomic<bool>::is_always_lock_free);

// One anonymous, size-sealed region per graph. Only its own child inherits
// the descriptor. No audio file, persistent socket or desktop audio node.
class Mapping {
    static constexpr int seals = F_SEAL_GROW | F_SEAL_SHRINK | F_SEAL_SEAL;
    int fd = -1;
    State *data = nullptr;

    static void *map(int fd)
    {
        return mmap(nullptr, sizeof(State), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    }

public:
    Mapping()
    {
        const int handle = memfd_create("crosspoint-voice", MFD_ALLOW_SEALING | MFD_CLOEXEC);
        if (handle >= 3 && !ftruncate(handle, sizeof(State)) && !fcntl(handle, F_ADD_SEALS, seals)) {
            if (auto *address = map(handle); address != MAP_FAILED) {
                fd = handle;
                data = new (address) State;
                return;
            }
        }
        if (handle >= 0)
            close(handle);
    }

    explicit Mapping(int handle)
    {
        struct stat info{};
        if (handle < 3 || fstat(handle, &info) || info.st_size != sizeof(State) ||
            fcntl(handle, F_GET_SEALS) != seals)
            return;
        auto *memory = static_cast<State *>(map(handle));
        if (memory == MAP_FAILED)
            return;
        if (memory->format != State::version || memory->attached.exchange(true)) {
            munmap(memory, sizeof(State));
            return;
        }
        fcntl(handle, F_SETFD, FD_CLOEXEC);
        data = memory;
        data->running.store(true);
    }

    ~Mapping()
    {
        if (fd >= 0)
            close(fd);
        else if (data) {
            data->deactivate();
            data->attached.store(false);
        }
        if (data)
            munmap(data, sizeof(State));
    }
    Mapping(const Mapping &) = delete;
    Mapping &operator=(const Mapping &) = delete;
    int handle() const { return fd; }
    State *get() const { return data; }
};
}
