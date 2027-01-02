#include <array>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <cstddef>
#include <cstdlib>
#include <csignal>
#include <cstring>
#include <ctime>
#include <linux/audit.h>
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>
extern "C" {
#include <lua.h>
#include <lauxlib.h>
#include <lualib.h>
}

import crosspoint.scriptwire;

namespace
{
namespace wire = crosspoint::wire;
wire::Command commands[wire::maxCommands];
unsigned count = 0;
constexpr char simulation[] =
#include "simulation.inc"
;
char source[128 * 1024 + 1];
char logBuffer[wire::maxLog];
size_t length = 0;
size_t total = 0;

void send(int fd, const char *data, size_t size)
{
    while (size) {
        const auto n = ::write(fd, data, size);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return;
        data += n;
        size -= n;
    }
}

int failure(const char *message)
{
    send(STDERR_FILENO, message, strnlen(message, 4096));
    return 1;
}

// All loading, including libraries and initial input, precedes this filter.
// No file access, devices, networking, new processes or desktop connections.
bool isolate(bool live)
{
    const rlimit cpu{1, 2}, memory{96U << 20, 96U << 20}, none{};
    // Live events have independent instruction and parent watchdog limits.
    if ((!live && setrlimit(RLIMIT_CPU, &cpu)) || setrlimit(RLIMIT_AS, &memory) || setrlimit(RLIMIT_CORE, &none))
        return false;
#if defined(__x86_64__)
    constexpr auto arch = AUDIT_ARCH_X86_64;
#elif defined(__aarch64__)
    constexpr auto arch = AUDIT_ARCH_AARCH64;
#else
    constexpr auto arch = 0; // No policy for this ABI.
#endif
#define PERMIT(n) BPF_JUMP(BPF_JMP|BPF_JEQ|BPF_K, SYS_##n, 0, 1), BPF_STMT(BPF_RET|BPF_K, SECCOMP_RET_ALLOW)
    sock_filter filter[] = {
        BPF_STMT(BPF_LD|BPF_W|BPF_ABS, offsetof(seccomp_data, arch)),
        BPF_JUMP(BPF_JMP|BPF_JEQ|BPF_K, arch, 1, 0),
        BPF_STMT(BPF_RET|BPF_K, SECCOMP_RET_KILL_PROCESS),
        BPF_STMT(BPF_LD|BPF_W|BPF_ABS, offsetof(seccomp_data, nr)),
        PERMIT(exit), PERMIT(exit_group), PERMIT(rt_sigreturn), PERMIT(brk),
        PERMIT(mmap), PERMIT(mremap), PERMIT(munmap), PERMIT(mprotect), PERMIT(madvise),
        PERMIT(futex), PERMIT(clock_gettime),
        BPF_JUMP(BPF_JMP|BPF_JEQ|BPF_K, SYS_read, 0, 4),
        BPF_STMT(BPF_LD|BPF_W|BPF_ABS, offsetof(seccomp_data, args[0])),
        BPF_JUMP(BPF_JMP|BPF_JEQ|BPF_K, STDIN_FILENO, 0, 1),
        BPF_STMT(BPF_RET|BPF_K, live ? SECCOMP_RET_ALLOW : SECCOMP_RET_KILL_PROCESS),
        BPF_STMT(BPF_RET|BPF_K, SECCOMP_RET_KILL_PROCESS),
        BPF_JUMP(BPF_JMP|BPF_JEQ|BPF_K, SYS_write, 1, 0),
        BPF_STMT(BPF_RET|BPF_K, SECCOMP_RET_KILL_PROCESS),
        BPF_STMT(BPF_LD|BPF_W|BPF_ABS, offsetof(seccomp_data, args[0])),
        BPF_JUMP(BPF_JMP|BPF_JEQ|BPF_K, STDOUT_FILENO, 2, 0),
        BPF_JUMP(BPF_JMP|BPF_JEQ|BPF_K, STDERR_FILENO, 1, 0),
        BPF_STMT(BPF_RET|BPF_K, SECCOMP_RET_KILL_PROCESS),
        BPF_STMT(BPF_RET|BPF_K, SECCOMP_RET_ALLOW)
    };
#undef PERMIT
    sock_fprog program{static_cast<unsigned short>(std::size(filter)), filter};
    return arch && !prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) &&
           !prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &program);
}

int append(lua_State *vm)
{
    if (lua_isnil(vm, 1)) {
        length = 0;
        return 0;
    }
    size_t size;
    const char *value = luaL_checklstring(vm, 1, &size);
    if (size > sizeof(logBuffer) - total)
        return luaL_error(vm, "Console limit of 64 KiB reached");
    std::memcpy(logBuffer + length, value, size);
    total += size;
    length += size;
    return 0;
}

int number(const char *str)
{
    int value = -1;
    const auto end = str + std::strlen(str);
    const auto parsed = std::from_chars(str, end, value);
    return parsed.ec == std::errc{} && parsed.ptr == end ? value : -1;
}

void limit(lua_State *vm, lua_Debug *)
{
    luaL_error(vm, "Script reached its instruction limit");
}

int request(lua_State *vm)
{
    if (count == wire::maxCommands) return luaL_error(vm, "Too many actions in one event");
    auto &out = commands[count];
    out = {};
    out.kind = int(luaL_checkinteger(vm, 1));
    if (out.kind == wire::Relative) {
        const auto x = luaL_checkinteger(vm, 2), y = luaL_checkinteger(vm, 3);
        if (!wire::validDelta(x) || !wire::validDelta(y))
            return luaL_error(vm, "Pointer deltas must be between -32767 and 32767");
        out.action = int(x);
        out.value = int(y);
        ++count;
        return 0;
    }
    out.action = int(luaL_checkinteger(vm, 2));
    if (lua_isinteger(vm, 3)) {
        const auto n = lua_tointeger(vm, 3);
        if (n < -32 || n > 30000) return luaL_error(vm, "Action value out of range");
        out.value = int(n);
    } else {
        if ((out.kind != wire::Key && out.kind != wire::Named) || lua_type(vm, 3) != LUA_TSTRING)
            return luaL_error(vm, "Expected an integer");
        size_t n;
        const auto *name = lua_tolstring(vm, 3, &n);
        if (!n || n > (out.kind == wire::Named ? 192U : 23U) || std::memchr(name, 0, n))
            return luaL_error(vm, out.kind == wire::Named ? "Invalid macro name" : "Invalid key name");
        std::memcpy(out.name, name, n);
    }
    ++count;
    return 0;
}

int monotonicMilliseconds(lua_State *vm)
{
    using namespace std::chrono;
    lua_pushinteger(vm, duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
    return 1;
}

int nextEvent(lua_State *vm)
{
    const wire::Reply reply{count, unsigned(length)};
    send(1, reinterpret_cast<const char *>(&reply), sizeof(reply));
    send(1, reinterpret_cast<const char *>(commands), count * sizeof(commands[0]));
    send(1, logBuffer, length);
    count = total = length = 0;
    wire::Event event{};
    size_t used = 0;
    while (used < sizeof(event)) {
        const auto n = ::read(0, reinterpret_cast<char *>(&event) + used, sizeof(event) - used);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) _exit(0);
        used += n;
    }
    if (event.elapsed < 0 || event.mouse > 1 || event.number < -12 || event.number > 12)
        return luaL_error(vm, "Invalid control event");
    lua_sethook(vm, limit, LUA_MASKCOUNT, 5'000'000);
    lua_pushinteger(vm, event.number);
    lua_pushboolean(vm, event.mouse);
    lua_pushinteger(vm, event.elapsed);
    return 3;
}

int traceback(lua_State *vm)
{
    const char *msg = lua_tostring(vm, 1);
    luaL_traceback(vm, vm, msg ? msg : "Script error", 1);
    return 1;
}
}

int main(int argc, char **argv)
{
    if (argc != 3) return failure("Expected event type and control number");
    const bool live = !std::strcmp(argv[1], "--events");
    if (live && ::prctl(PR_SET_PDEATHSIG, SIGKILL)) return failure("Cannot monitor the session");
    const int event = live ? 0 : number(argv[1]), code = number(argv[2]);
    if (event < 0 || event > 3 || code < 1 ||
        code > (live ? int(sizeof(source) - 1) : event == 2 ? 3 : event == 3 ? 11 : 18))
        return failure("Invalid event");
    size_t size = 0;
    const auto limitBytes = live ? size_t(code) : sizeof(source);
    while (size < limitBytes) {
        const auto n = ::read(STDIN_FILENO, source + size, limitBytes - size);
        if (n < 0 && errno == EINTR) continue;
        if (n < 0) return failure("Cannot read the draft");
        if (!n) break;
        size += n;
    }
    if ((live && size != limitBytes) || size >= sizeof(source) || std::memchr(source, 0, size)) return failure("Invalid or oversized source");
    auto *vm = luaL_newstate();
    if (!vm) return failure("Could not create the test interpreter");
    const luaL_Reg libraries[] = {{"_G", luaopen_base}, {"math", luaopen_math}, {"table", luaopen_table},
                                  {"string", luaopen_string}, {"utf8", luaopen_utf8}};
    for (const auto &library : libraries) {
        luaL_requiref(vm, library.name, library.func, 1);
        lua_pop(vm, 1);
    }
    lua_pushcfunction(vm, traceback);
    if (luaL_loadbufferx(vm, simulation, sizeof(simulation) - 1, "@simulation", "t"))
        return failure(lua_tostring(vm, -1));
    lua_pushlstring(vm, source, size);
    lua_pushinteger(vm, event);
    lua_pushinteger(vm, code);
    lua_pushcfunction(vm, append);
    // Resolve UTC before isolation. Only the trusted simulation has a date
    // formatter and timestamp converter. Never register the OS library.
    if (::setenv("TZ", "UTC0", 1)) return failure("Cannot set simulation time");
    ::tzset();
    luaopen_os(vm);
    lua_getfield(vm, -1, "date");
    lua_getfield(vm, -2, "time");
    lua_remove(vm, -3);
    lua_pushinteger(vm, std::time(nullptr));
    if (live) {
        lua_pushcfunction(vm, nextEvent);
        lua_pushcfunction(vm, request);
        lua_pushcfunction(vm, monotonicMilliseconds);
    }
    if (!isolate(live)) return failure("Cannot isolate the test worker on this system");
    lua_sethook(vm, limit, LUA_MASKCOUNT, 5'000'000);
    const auto result = lua_pcall(vm, live ? 10 : 7, 0, 1);
    if (!live) send(STDOUT_FILENO, logBuffer, length);
    const int status = result ? failure(lua_tostring(vm, -1) ? lua_tostring(vm, -1) : "Script error") : 0;
    // Do not run script-controlled finalizers on shutdown.
    _exit(status);
}
