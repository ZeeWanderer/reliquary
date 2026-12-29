module;
#include <QByteArray>
#include <QHash>
#include <QList>
#include <QSet>
#include <Zydis/Decoder.h>
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <dlfcn.h>
#include <link.h>
#include <utility>

module multitap.compatibility;

namespace multitap
{
namespace
{
using Address = std::uintptr_t;

// The adapter uses only these typed calls. Steam writes two envelope
// fields, each argument, then a trailer. Replies start with a status byte.
struct Signature {
    Method key;
    const char *name;
    QList<int> arguments;
    int result;
    const char *feature = "Session management";
};
const Signature signatures[] = {
    {StreamPlayer, "GetStreamClientPlayer", {4}, 36},
    {Stop, "StopStreamingSession", {4}, 0},
    {Create, "BCreateRemotePlayGroup", {4}, 1, "Group creation"},
    {Group, "GetLocalRemotePlayTogetherGroupID", {4}, 4},
    {Available, "GetAvailableRemotePlayTogetherGuestID", {}, 4},
    {Invite, "BCreateRemotePlayInviteAndSession", {36, 4}, 1},
    {Cancel, "CancelRemotePlayInviteAndSession", {36}, 0},
    {DesktopEnabled, "BStreamingDesktopToRemotePlayTogetherEnabled", {}, 1, "Desktop sharing"},
    {Desktop, "SetStreamingDesktopToRemotePlayTogetherEnabled", {1}, 0, "Desktop sharing"},
    {PlayerSession, "GetStreamingSessionForRemotePlayer", {36}, 4},
    {Keyboard, "SetPerUserKeyboardInputEnabled", {36, 1}, 0, "Keyboard access"},
    {Mouse, "SetPerUserMouseInputEnabled", {36, 1}, 0, "Mouse access"},
    {Gamepad, "SetPerUserControllerInputEnabled", {36, 1}, 0, "Gamepad access"},
    {UpdateGroup, "UpdateRemotePlayTogetherGroup", {4}, 0, "Group updates"},
    {Show, "ShowRemotePlayTogetherUI", {4}, 0, "Steam overlay"},
    {Moved, "OnRemotePlayUIMovedController", {}, 0, "Controller order"},
    {OrderRevision, "GetGamepadIndexChangeCounter", {}, 4, "Controller order"},
    {ControllerAt, "GetControllerIndexForGamepadIndex", {4}, 4, "Controller order"},
    {ControllerCount, "GetNumConnectedControllers", {}, 4, "Controller count"},
    {SwapSlots, "BSwapGamepadIndex", {4, 4, 4}, 1, "Controller order"},
    {SlotHandle, "GetHandleForGamepadIndex", {4}, 8, "Controller model"},
    {PadDetails, "GetActualControllerDetails", {4}, 1, "Controller model"},
};
static_assert(std::size(signatures) == MethodCount);

Methods unavailable(Service service, const char *reason)
{
    Methods result;
    if (service == Service::Controllers)
        result.issues.append({"Controller order", "IClientControllerSerialized", reason});
    else result.issues.append({"Session management", "IClientRemoteClientManager", reason});
    return result;
}

struct Range {
    Address start = 0, end = 0;
    bool contains(Address at, size_t size = 1) const
    {
        return at >= start && at < end && size <= end - at;
    }
};

template<class T> T read(Address at)
{
    T value;
    std::memcpy(&value, reinterpret_cast<const void *>(at), sizeof(T));
    return value;
}

// Only inspect the module providing CreateInterface. Its read-only unwind
// index gives a start and an upper bound even when methods move or reorder.
struct Image {
    Address base;
    Range code, data, tables, unwind;

    static int collect(dl_phdr_info *info, size_t, void *arg)
    {
        auto &image = *static_cast<Image *>(arg);
        if (info->dlpi_addr != image.base) return 0;
        for (int i = 0; i < info->dlpi_phnum; ++i) {
            const auto &ph = info->dlpi_phdr[i];
            const auto start = image.base + ph.p_vaddr;
            const Range range{start, start + ph.p_filesz};
            if (ph.p_type == PT_GNU_RELRO) image.tables = range;
            if (ph.p_type == PT_GNU_EH_FRAME) image.unwind = range;
            if (ph.p_type != PT_LOAD) continue;
            if (ph.p_flags == (PF_R | PF_X)) image.code = range;
            if (ph.p_flags == PF_R && range.end - start > image.data.end - image.data.start)
                image.data = range;
        }
        return 1;
    }

    QByteArray label(Address address) const
    {
        if (!data.contains(address)) return {};
        const auto *s = reinterpret_cast<const char *>(address);
        const size_t limit = std::min<Address>(96, data.end - address);
        const auto n = strnlen(s, limit);
        if (n == limit || n < 6) return {};
        for (size_t i = 0; i < n; ++i) {
            const auto c = s[i];
            if (c != '_' && !(c >= '0' && c <= '9') && !(c >= 'a' && c <= 'z') &&
                !(c >= 'A' && c <= 'Z')) return {};
        }
        return QByteArray(s, n);
    }

    Address bound(Address entry) const
    {
        // GNU .eh_frame_hdr v1, signed data-relative table with 32-bit count.
        const auto hdr = unwind.start;
        if (!unwind.contains(hdr, 12) || read<uint32_t>(hdr) != 0x3b031b01) return 0;
        const Address count = read<uint32_t>(hdr + 8);
        if (!unwind.contains(hdr + 12, count * 8)) return 0;
        const auto at = [hdr](Address index) { return hdr + read<int32_t>(hdr + 12 + index * 8); };
        Address lower = 0, upper = count;
        while (lower < upper) {
            const auto mid = (lower + upper) / 2;
            if (at(mid) < entry) lower = mid + 1;
            else upper = mid;
        }
        if (lower + 1 >= count || at(lower) != entry) return 0;
        const auto end = at(lower + 1);
        return end > entry && end - entry <= 65536 && code.contains(entry, end - entry) ? end : 0;
    }
};

Wrapper observe(const Image &image, const ZydisDecoder &decoder, Address pc, Service service)
{
    Wrapper result;
    const auto end = image.bound(pc);
    int width = 0;
    bool dispatchNext = false;
    QHash<Address, QList<int>> writes;
    while (pc < end) {
        ZydisDecodedInstruction ins;
        ZydisDecodedOperand args[ZYDIS_MAX_OPERAND_COUNT];
        if (!ZYAN_SUCCESS(ZydisDecoderDecodeFull(&decoder, reinterpret_cast<const void *>(pc),
                                                  end - pc, &ins, args))) return {};
        pc += ins.length;
        const auto &dst = args[0];
        if (ins.mnemonic == ZYDIS_MNEMONIC_LEA && args[1].mem.base == ZYDIS_REGISTER_RIP) {
            const auto name = image.label(pc + args[1].mem.disp.value);
            if (name == (service == Service::Controllers ? "IClientControllerSerialized" : "IClientRemoteClientManager"))
                result.scoped = true;
            else if (!name.isEmpty()) {
                if (dst.reg.value == ZYDIS_REGISTER_R8) {
                    result.names.insert(name);
                    dispatchNext = true;
                }
                if (dst.reg.value == ZYDIS_REGISTER_RSI) result.repeats.insert(name);
            }
        }
        if (ins.operand_count_visible && dst.type == ZYDIS_OPERAND_TYPE_REGISTER &&
            dst.reg.value == ZYDIS_REGISTER_EDX && (dst.actions & ZYDIS_OPERAND_ACTION_MASK_WRITE)) {
            width = ins.mnemonic == ZYDIS_MNEMONIC_MOV && args[1].type == ZYDIS_OPERAND_TYPE_IMMEDIATE
                        ? int(args[1].imm.value.u) : 0;
        }
        if (ins.mnemonic != ZYDIS_MNEMONIC_CALL) continue;
        const auto size = std::exchange(width, 0);
        if (dst.type != ZYDIS_OPERAND_TYPE_IMMEDIATE || !dst.imm.is_relative) continue;
        const auto target = pc + dst.imm.value.s;
        if (!image.code.contains(target)) continue;
        if (dispatchNext) {
            if (result.dispatch && result.dispatch != target) return {};
            result.dispatch = target;
            dispatchNext = false;
        } else if (!result.dispatch) {
            writes[target].append(size);
        } else if (size) {
            result.reads.append(size);
        }
    }
    for (auto i = writes.cbegin(); i != writes.cend(); ++i) {
        const auto &fields = i.value();
        if (fields.size() < 3 || fields[0] != 4 || fields[1] != 4 || fields.last() != 4) continue;
        if (result.writer) return {};
        result.writer = i.key();
        result.writes = fields.mid(2, fields.size() - 3);
    }
    return result;
}
}

Methods classify(const QList<Wrapper> &table, Service service)
{
    Methods methods;
    QHash<QByteArray, QSet<int>> claims;
    QHash<Address, int> dispatches, writers;
    int independent = 0;
    for (int i = 0; i < table.size(); ++i) {
        const auto &w = table[i];
        if (!w.scoped) continue;
        for (const auto &name : w.names | w.repeats) claims[name].insert(i);
        if (w.names.size() != 1 || w.names != w.repeats || !w.dispatch) continue;
        const auto &name = *w.names.begin();
        if (std::ranges::any_of(signatures, [&](const auto &s) { return name == s.name; })) continue;
        ++independent;
        ++dispatches[w.dispatch];
        if (w.writer) ++writers[w.writer];
    }
    if (independent <= table.size() / 2) return unavailable(service, "Could not verify the method table");
    for (const auto &signature : signatures) {
        if ((signature.key >= OrderRevision) != (service == Service::Controllers)) continue;
        const auto reject = [&](const char *reason) {
            methods.issues.append({signature.feature, signature.name, reason});
        };
        const auto matches = claims.value(signature.name);
        if (matches.size() != 1) {
            reject(matches.isEmpty() ? "Method not found" : "Multiple matches");
            continue;
        }
        const int index = *matches.begin();
        const auto &w = table[index];
        if (w.names.size() != 1 || w.names != w.repeats) {
            reject("Could not verify method name");
            continue;
        }
        if (dispatches.value(w.dispatch) <= independent / 2 || writers.value(w.writer) <= independent / 2) {
            reject("Unrecognized call structure");
            continue;
        }
        QList<int> reply{1};
        if (signature.result) reply.append(signature.result);
        if (signature.key == PadDetails) reply.append(PadDetailsBytes);
        if (w.reads != reply) {
            reject("Unsupported reply layout");
            continue;
        }
        if (w.writes != signature.arguments) {
            // Only two-argument wrappers with distinguishable wire types
            // have a second typed adapter. Never infer a missing argument.
            if (signature.arguments.size() != 2 ||
                w.writes != QList<int>{signature.arguments[1], signature.arguments[0]}) {
                reject("Unsupported argument layout");
                continue;
            }
            methods.reversed[signature.key] = true;
        }
        methods.positions[signature.key] = index;
    }
    return methods;
}

Methods resolve(void *factory, void *manager, Service service)
{
    const auto failed = [service](const char *reason) { return unavailable(service, reason); };
    Dl_info origin{};
    if (!manager) return failed("Interface unavailable");
    if (!dladdr(factory, &origin)) return failed("Could not identify the Steam library");
    Image image{reinterpret_cast<Address>(origin.dli_fbase), {}, {}, {}, {}};
    dl_iterate_phdr(Image::collect, &image);
    const auto table = read<Address>(reinterpret_cast<Address>(manager));
    if (!image.tables.contains(table - sizeof(Address), sizeof(Address)))
        return failed("Unrecognized method table");
    const auto type = read<Address>(table - sizeof(Address));
    const auto expected = service == Service::Controllers ? "30IClientControllerSerializedMap" : "29IClientRemoteClientManagerMap";
    if (!image.tables.contains(type, 2 * sizeof(Address)) ||
        image.label(read<Address>(type + sizeof(Address))) != expected)
        return failed("Unexpected interface type");
    ZydisDecoder decoder;
    if (!ZYAN_SUCCESS(ZydisDecoderInit(&decoder, ZYDIS_MACHINE_MODE_LONG_64, ZYDIS_STACK_WIDTH_64)))
        return failed("Could not initialize the instruction decoder");
    QList<Wrapper> wrappers;
    for (auto loc = table; image.tables.contains(loc, sizeof(Address)); loc += sizeof(Address)) {
        const auto entry = read<Address>(loc);
        if (!image.code.contains(entry)) {
            // Preserve indices across a vacant slot. A following RTTI
            // header or the end of the mapped table terminates the scan.
            if (entry || !image.tables.contains(loc, 2 * sizeof(Address)) ||
                !image.code.contains(read<Address>(loc + sizeof(Address)))) break;
            wrappers.append(Wrapper{});
        } else {
            wrappers.append(observe(image, decoder, entry, service));
        }
        if (wrappers.size() > 512) return failed("Method table exceeds the supported size");
    }
    return classify(wrappers, service);
}

Support Methods::support() const
{
    for (Method m : {StreamPlayer, Stop, Group, Available, Invite, Cancel, PlayerSession})
        if (!has(m)) return {};
    return {true, has(DesktopEnabled) && has(Desktop), has(Create), has(Show), has(UpdateGroup),
            int(has(Gamepad)) | (int(has(Keyboard)) << 1) | (int(has(Mouse)) << 2)};
}
}
