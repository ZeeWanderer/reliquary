"""Draft and persistent event workers. These fixtures never open an input device."""
import struct
import subprocess
import sys

def run(source, event=1, code=7, ok=True):
    data = source.encode() if isinstance(source, str) else source
    result = subprocess.run([sys.argv[1], str(event), str(code)], input=data, capture_output=True, timeout=4)
    assert result.returncode >= 0, (result.returncode, result.stderr)
    assert (result.returncode == 0) == ok, (result.stdout[:180], result.stderr)
    return (result.stdout if ok else result.stderr).decode()

# The profile callbacks end after the event name. Device callbacks add
# a control number and family. Passing dummy values is observable in Lua.
arity = """
local active=false
function OnEvent(...)
    local event, arg, family = ...
    local count = select("#", ...)
    if event == "PROFILE_ACTIVATED" or event == "PROFILE_DEACTIVATED" then
        assert(count == 1 and arg == nil and family == nil)
        assert(active == (event == "PROFILE_DEACTIVATED"))
        active = not active
    else
        assert(active and count == 3 and arg == 2)
        assert(family == (event:match("^MOUSE_") and "mouse" or "kb"))
    end
end
"""
for event, prefix in enumerate(("", "G", "M", "MOUSE_BUTTON")):
    events = run(arity, event, 2).splitlines()
    expected = ["PROFILE_ACTIVATED()"]
    if prefix:
        family = "mouse" if event == 3 else "kb"
        expected += [f"{prefix}_{edge}(2, {family})" for edge in ("PRESSED", "RELEASED")]
    expected.append("PROFILE_DEACTIVATED()")
    assert events == ["[0 ms] " + item for item in expected], events

body = """
assert(io==nil and os==nil and package==nil and debug==nil and require==nil)
assert(dofile==nil and loadfile==nil and load==nil)
function OnEvent(event, arg, family)
    if event=='G_PRESSED' then
        assert(arg == 7 and family == 'kb')
        PressKey("lctrl")
        assert(IsModifierPressed("ctrl"))
        Sleep(125)
        ReleaseKey("lctrl")
        OutputLogMessage("time %d\\n", GetRunningTime())
    end
end
"""
state = """
assert(type(GetDate())=="string")
assert(GetDate("%Y-%m-%d",0)=="1970-01-01")
assert(GetDate("*t",{year=2031, month=2, day=3}).year == 2031)
local seconds = GetDate("%S")
Sleep(1000)
assert(tonumber(GetDate("%S"))==(tonumber(seconds)+1)%60)
assert(os==nil and package==nil and debug==nil)
PressKey(0x11d, 0x2a)
assert(IsModifierPressed("ctrl") and IsModifierPressed("shift") and not IsModifierPressed("lctrl"))
ReleaseKey("rctrl","lshift")
assert(not IsModifierPressed("ctrl") and not IsModifierPressed("shift"))
PressHidKey(0xe2)
assert(IsModifierPressed("alt"))
ReleaseHidKey(0xe2)
assert(not IsModifierPressed("alt"))
for _, key in ipairs({"numlock","capslock","scrolllock"}) do
    assert(not IsKeyLockOn(key))
    PressKey(key)
    PressKey(key)
    ReleaseKey(key)
    assert(IsKeyLockOn(key))
    PressAndReleaseKey(key)
    assert(not IsKeyLockOn(key))
end
PressAndReleaseKey(0x3a)
assert(IsKeyLockOn("capslock"))
PressAndReleaseHidKey(0x39)
assert(not IsKeyLockOn("capslock"))
"""
run(state + body)
trace = run(body)
assert trace.index('PROFILE_ACTIVATED') < trace.index('G_PRESSED') < trace.index('G_RELEASED') < trace.index('PROFILE_DEACTIVATED')
assert '[125 ms] ReleaseKey(lctrl)' in trace and 'time 125' in trace
assert 'G_PRESSED' not in run(body, 0, 1)
assert 'M_RELEASED' in run(body, 2, 2)
pointer = """
function OnEvent(event, arg, family)
    if event=="PROFILE_ACTIVATED" then
        SetMKeyState(2)
        assert(GetMKeyState()==2)
        EnablePrimaryMouseButtonEvents(true)
        MoveMouseTo(100,200)
        MoveMouseRelative(-150,11)
        local x, y = GetMousePosition()
        assert(x==0 and y==211)
        MoveMouseToVirtual(99,99)
        MoveMouseWheel(-1)
        PressMouseButton(3)
        assert(IsMouseButtonPressed(3))
        ReleaseMouseButton(3)
        assert(not IsMouseButtonPressed(3))
        PressAndReleaseMouseButton(2)
        assert(not IsMouseButtonPressed(2))
        PressMacro("sample")
        ReleaseMacro("sample")
        PlayMacro("sample")
        AbortMacro()
    elseif event=="MOUSE_BUTTON_PRESSED" then
        assert(family=="mouse" and arg==1 and IsMouseButtonPressed(1))
        OutputDebugMessage("pressed\\n")
    elseif event=="MOUSE_BUTTON_RELEASED" then
        assert(arg==1 and not IsMouseButtonPressed(1))
        OutputDebugMessage("released\\n")
    end
end
"""
output = run(pointer, 3, 1)
assert "pressed" in output and "released" in output and "AbortMacro()" in output
assert "PlayMacro(sample)" in output and "MoveMouseWheel(-1)" in output
disabled = run(body, 3, 1)
assert 'MOUSE_BUTTON_PRESSED' not in disabled and 'MOUSE_BUTTON_RELEASED' not in disabled
enabled = run("EnablePrimaryMouseButtonEvents(true)\n"+body, 3, 1)
assert enabled.index('MOUSE_BUTTON_PRESSED') < enabled.index('MOUSE_BUTTON_RELEASED')
assert 'MOUSE_BUTTON_RELEASED' in run(body, 3, 5)
assert 'MOUSE_BUTTON_PRESSED(11, mouse)' in run(body, 3, 11)
assert 'Invalid event' in run(body, 3, 12, ok=False)
assert 'draft:2:' in run("-- header\nbroken = ", ok=False)
assert 'draft:2:' in run("function OnEvent()\nSetBacklightColor(1,2,3)\nend", ok=False)
assert 'OnEvent' in run("return 2", ok=False)
assert 'limit' in run("while true do end", ok=False)
assert 'limit' in run('OutputLogMessage(string.rep("x",65537))', ok=False)
assert 'memory' in run('local a = string.rep("A", 180*1024*1024)', ok=False)
assert 'Invalid' in run(b'\0binary', ok=False)
assert 'oversized' in run(b'x' * 131073, ok=False)
assert 'Invalid event' in run(body, 2, 10, False)
assert 'hidden' not in run("OutputLogMessage('hidden') ClearLog() " + body)

# Exercise both ends of a callback without a device or an input sink.
event = struct.Struct("=iIq")
reply = struct.Struct("=II")
command = struct.Struct("=iii196s")

def stream(source, events):
    data = source.encode()
    return subprocess.run([sys.argv[1], "--events", str(len(data))],
                          input=data + b"".join(event.pack(*e) for e in events),
                          capture_output=True, timeout=4)

sequence = """
local count = 0
function OnEvent(...)
    local name, arg, family = ...
    if name == "PROFILE_ACTIVATED" then assert(select("#", ...) == 1); return end
    if name == "PROFILE_DEACTIVATED" then
        assert(count == 100 and select("#", ...) == 1)
        PressKey("x") -- no more output authority
        return
    end
    assert(select("#", ...) == 3 and arg == 11 and family == "mouse")
    assert(not pcall(IsMouseButtonPressed, arg))
    assert(GetRunningTime() >= count * 15)
    count = count + 1
    MoveMouseWheel(1)
    OutputLogMessage("event %d", count)
end
"""
result = stream(sequence, [(11 if i % 2 == 0 else -11, 1, i * 15) for i in range(100)] + [(0, 0, 1600)])
assert result.returncode == 0, result.stderr
data = result.stdout
for i in range(101):
    count, size = reply.unpack_from(data)
    assert count == int(i != 0) and size <= 65536
    if count:
        assert command.unpack_from(data, reply.size)[:3] == (4, 0, 1)
    start = reply.size + count * command.size
    assert len(data) >= start + size
    if i:
        assert data[start:start+size].endswith(f"event {i}".encode())
    data = data[start+size:]
assert not data

# The wheel switch produces event 3. It cannot set or clear desktop button
# 3 (right click), even if a script holds that output across both callbacks.
ownership = """
function OnEvent(ev, arg)
    if ev == "MOUSE_BUTTON_PRESSED" then
        assert(arg==3 and not IsMouseButtonPressed(3))
        PressMouseButton(3)
    elseif ev == "MOUSE_BUTTON_RELEASED" then
        assert(arg==3 and IsMouseButtonPressed(3))
        ReleaseMouseButton(3)
        assert(not IsMouseButtonPressed(3))
    end
end
"""
assert 'ReleaseMouseButton(3)' in run(ownership, 3, 3)
result = stream(ownership, [(3,1,10),(-3,1,20),(0,0,30)])
assert result.returncode == 0, result.stderr
for name in ('PressMouseButton','ReleaseMouseButton','PressAndReleaseMouseButton','IsMouseButtonPressed'):
    for args in ('', '0', '6', '11', '1,2', '1.5', 'false'):
        invalid = f"function OnEvent() {name}({args}) end"
        assert 'one mouse button' in run(invalid, ok=False)
        result = stream(invalid, [(0,0,10)])
        assert result.returncode == 1 and not result.stdout and b'one mouse button' in result.stderr

# A callback can measure work before it queues any delay. Use artificial
# parent timestamps to cover both sides of a wait without actually waiting.
timing = """
local last
function OnEvent(name)
    assert(os == nil and clock == nil)
    local t = GetRunningTime()
    if name == "PROFILE_ACTIVATED" or name == "G_PRESSED" then
        repeat until GetRunningTime() > t
        Sleep(20000)
        last = GetRunningTime()
        assert(last > t + 20000)
    elseif name == "G_RELEASED" then
        assert(t >= last)
    else
        assert(t >= 70000 and t < 90000)
    end
end
"""
result = stream(timing, [(2, 0, 30000), (-2, 0, 30000), (0, 0, 70000)])
assert result.returncode == 0, result.stderr
assert reply.unpack_from(result.stdout)[0] == 1
assert command.unpack_from(result.stdout, reply.size)[:3] == (5, 0, 20000)

result = stream('function OnEvent(ev) if ev == "PROFILE_ACTIVATED" then MoveMouseRelative(-32767, 32767) end end',
                [(0, 0, 1)])
assert result.returncode == 0 and reply.unpack_from(result.stdout)[0] == 1, result.stderr
assert command.unpack_from(result.stdout, reply.size)[:3] == (7, -32767, 32767)
assert b"MoveMouseRelative(-32767, 32767)" in result.stdout[reply.size + command.size:]

name = "拍" * 64
result = stream(f'function OnEvent() PlayMacro("{name}") PressMacro("A") ReleaseMacro("A") AbortMacro() end', [(0, 0, 1)])
assert result.returncode == 0 and reply.unpack_from(result.stdout)[0] == 4, result.stderr
for i, label in enumerate([name, "A", "A", ""]):
    kind, action, value, field = command.unpack_from(result.stdout, reply.size + command.size * i)
    assert (kind, action, value, field.rstrip(b"\0").decode()) == (6, i+1, 0, label)

for action, reason in [
    ('for i=1,129 do PressKey("x") end', b'Too many actions'),
    ('OutputLogMessage(string.rep("x",65537))', b'Console limit'),
    ('while true do end', b'instruction limit'),
    ('MoveMouseTo(1,2)', b'not available live'),
    ('MoveMouseToVirtual(1,2)', b'not available live'),
    ('MoveMouseRelative(10,20) GetMousePosition()', b'GetMousePosition is not available live'),
    ('MoveMouseRelative(1)', b'two integer coordinates'),
    ('MoveMouseRelative(1,0,3)', b'two integer coordinates'),
    ('MoveMouseRelative(1.5,2)', b'two integer coordinates'),
    ('MoveMouseRelative(4294967297,0)', b'Pointer deltas'),
    ('MoveMouseRelative(0,-32768)', b'Pointer deltas'),
    ('PressKey("a") PressMacro(1)', b'Invalid macro name'),
    ('PlayMacro("a", "b")', b'Invalid macro name'),
    ('ReleaseMacro("")', b'Invalid macro name'),
    ('PlayMacro("a" .. string.char(0))', b'Invalid macro name'),
    ('AbortMacro("test")', b'takes no arguments'),
    ('PressKey("a" .. string.char(0))', b'Invalid key name'),
]:
    result = stream("function OnEvent(ev) if ev=='G_PRESSED' then " + action + " end end", [(1, 0, 200)])
    assert result.returncode == 1 and reason in result.stderr, result.stderr
    # No commands from the failed callback, even if it started a sequence.
    count, size = reply.unpack_from(result.stdout)
    assert count == 0 and len(result.stdout) == reply.size + size
