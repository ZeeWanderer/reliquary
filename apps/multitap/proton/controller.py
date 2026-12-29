"""GDB side of the experimental first-pad route. Bundled with the Proton profile."""
import gdb
import math
import socket
import time

# The worker owns the Steam connection. The only messages here are the
# fixed action manifest and short-lived, already authorized controller values.
channel = socket.socket(fileno=3)
manifest = Struct("<13Q")
sample = Struct("<QQQII4f")
receipt = Struct("<Q")
confirmed = None
lease = 60_000_000
inputs = None
pending = {}
enabled = (False, False)


def bridge(process):
    # The parent has already matched the installed executable and XWayland
    # window. Require one stock native bridge, including the mapped inode.
    matches = []
    for line in (process / "maps").read_text().splitlines():
        fields = line.split(maxsplit=5)
        if len(fields) != 6 or not fields[5].endswith("/x86_64-unix/lsteamclient.so"):
            continue
        address, flags, offset, _, inode, path = fields
        if int(offset, 16) or flags != "r--p":
            continue
        binary = process / "root" / path.lstrip("/")
        info = binary.stat()
        require(info.st_ino == int(inode) and info.st_size < 32 << 20)
        matches.append((int(address.split("-")[0], 16), binary))
    (result,) = matches
    return result


class Action(gdb.Breakpoint):
    """At the two verified SteamInput006 calls, remember the controller
    and action, then supply only their button or stick return fields."""
    def __init__(self, method, stick, returned):
        self.stick, self.returned = stick, returned
        # Both verified profiles use the same argument and result boundaries.
        super().__init__("*%#x" % (method + (36 if returned else 30)),
                         gdb.BP_HARDWARE_BREAKPOINT, internal=True)
        self.enabled = False

    def stop(self):
        global confirmed
        try:
            key = (gdb.selected_thread().global_num, self.stick)
            current = inputs
            if not self.returned:
                pending.pop(key, None)
                if current and current[1] == int(gdb.parse_and_eval("$rsi")):
                    action = int(gdb.parse_and_eval("$rdx"))
                    if action in current[2 + self.stick]:
                        pending[key] = (current[1], action, current[4])
                return False
            match = pending.pop(key, None)
            if (not match or not current or match[0] != current[1] or match[2] != current[4] or
                    current[0] < time.monotonic_ns()):
                return False
            value = current[2 + self.stick].get(match[1])
            if value is None:
                return False
            if self.stick:
                # Preserve the controller's original analog mode. Steam
                # returns two packed floats and an active flag after it.
                mode = int(gdb.parse_and_eval("$eax")) & 0xffffffff
                gdb.parse_and_eval("$rax").assign((value[0] << 32) | mode)
                gdb.parse_and_eval("$rdx").assign((1 << 32) | value[1])
            else:
                gdb.parse_and_eval("$ax").assign(256 | value)
            if confirmed != current[4]:
                channel.send(receipt.pack(current[4]), socket.MSG_DONTWAIT)
                confirmed = current[4]
            return False
        except Exception:
            return True  # End the trial and detach on any debugger error.


def decode(data, actions):
    sent, handle, version, delta, pressed, *axes = sample.unpack(data)
    if not handle or not 0 <= time.monotonic_ns() - sent < lease:
        return None
    require(delta < 8192 and pressed < 2048 and all(math.isfinite(x) and abs(x) <= 1 for x in axes))
    buttons = {actions[i]: (pressed >> i) & 1 for i in range(11) if delta & (1 << i)}
    sticks = {actions[11 + i]: unpack_from("<II", data, 32 + 8*i) for i in range(2) if delta & (2048 << i)}
    return sent + lease, handle, buttons, sticks, version


def switch():
    global enabled
    try:
        current = inputs
        next_pair = (bool(current and current[2]), bool(current and current[3]))
        for point in points:
            if enabled[point.stick] != next_pair[point.stick]:
                point.enabled = next_pair[point.stick]
        enabled = next_pair
    except Exception:
        gdb.execute("interrupt -a")


def receive():
    global inputs
    try:
        while True:
            try:
                data = channel.recv(sample.size + 1)
            except TimeoutError:
                break
            if not data:
                break
            next_input = decode(data, actions)
            inputs = next_input
            wanted = (bool(next_input and next_input[2]), bool(next_input and next_input[3]))
            if wanted != enabled:
                gdb.post_event(switch)
    finally:
        inputs = None
        gdb.post_event(lambda: gdb.execute("interrupt -a"))


def follow():
    global points, actions
    actions = manifest.unpack(channel.recv(manifest.size + 1))
    require(all(actions) and len(set(actions[:11])) == 11 and actions[11] != actions[12])
    inferior = gdb.selected_inferior()
    require(inferior.pid and not gdb.parameter("may-write-memory") and not gdb.parameter("may-call-functions"))
    base, library = bridge(Path("/proc") / str(inferior.pid))

    def loaded(offset, body):
        require(bytes(inferior.read_memory(base + offset, len(body))) == body)

    profile, _, calls = inspect(library.read_bytes(), verify=loaded)
    require(profile == "input006-v1")
    points = [Action(base + calls[1 + stick][1], stick, returned)
              for stick in (False, True) for returned in (False, True)]
    channel.send(b"ready")
    channel.settimeout(.35)
    gdb.Thread(target=receive, daemon=True).start()
    gdb.execute("continue -a")


try:
    follow()
finally:
    if gdb.selected_inferior().pid:
        gdb.execute("detach")
