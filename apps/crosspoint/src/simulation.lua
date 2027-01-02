-- The draft shares this API with a reviewed run. Only a live worker can
-- request typed actions or receive another event from the parent.
local source, event, button, emit, date, timestamp, start, receive, request, clock = ...
local elapsed, primary = 0, false
local anchor = clock and clock()
local function runningTime()
    if not clock then return elapsed end
    return elapsed + (clock() - anchor)
end
-- The assigned control in OnEvent and a desktop mouse button can have
-- the same number. Only undiverted primary clicks in drafts reach both.
local mouse, keys = {}, {}
local draftClick
local function desktopButton(...)
    local id = ...
    if select("#", ...) ~= 1 or type(id) ~= "number" or
       not math.tointeger(id) or id < 1 or id > 5 then
        error("Expected one mouse button from 1 to 5", 3)
    end
    return math.tointeger(id)
end
local locks = {capslock=false, scrolllock=false, numlock=false}
local scans = {
    [0x2a]="lshift", [0x36]="rshift", [0x1d]="lctrl", [0x11d]="rctrl",
    [0x38]="lalt", [0x138]="ralt", [0x3a]="capslock", [0x46]="scrolllock", [0x45]="numlock",
}
local usages = {
    [0xe1]="lshift", [0xe5]="rshift", [0xe0]="lctrl", [0xe4]="rctrl",
    [0xe2]="lalt", [0xe6]="ralt", [0x39]="capslock", [0x47]="scrolllock", [0x53]="numlock",
}
local env = {
    assert=assert, error=error, ipairs=ipairs, next=next, pairs=pairs, select=select,
    tonumber=tonumber, tostring=tostring, type=type, rawequal=rawequal,
    rawget=rawget, rawset=rawset, rawlen=rawlen, setmetatable=setmetatable,
    getmetatable=getmetatable, pcall=pcall, xpcall=xpcall,
    math=math, table=table, string=string, utf8=utf8, _VERSION=_VERSION,
}
env._G = env
local format, concat = string.format, table.concat
local function log(fmt, ...) emit(format(fmt, ...)) end
local function trace(name, ...)
    local args = {}
    for i = 1, select("#", ...) do args[i] = tostring(select(i, ...)) end
    emit(format("[%d ms] %s(%s)\n", runningTime(), name, concat(args, ", ")))
end
env.OutputLogMessage = log
env.OutputDebugMessage = log
env.ClearLog = function() emit(nil) end
env.print = function(...) trace("print", ...) end
env.GetRunningTime = runningTime
env.GetDate = function(fmt, when)
    if type(when) == "table" then when = timestamp(when) end
    return date(fmt or "%c", when or (start + runningTime() // 1000))
end
env.Sleep = function(ms)
    if math.type(ms) ~= "integer" or ms < 0 or ms > 2147483647 then
        error("Sleep needs a nonnegative duration in milliseconds", 2)
    end
    if request then request(5, 0, ms) end
    elapsed = elapsed + ms
end
env.EnablePrimaryMouseButtonEvents = function(value)
    if type(value) ~= "boolean" then error("Expected true or false", 2) end
    primary = value
end
env.IsMouseButtonPressed = function(...)
    local id = desktopButton(...)
    return draftClick == id or mouse[id] == true
end
env.IsModifierPressed = function(key)
    return keys[key] or keys["l"..key] or keys["r"..key] or false
end
env.IsKeyLockOn = function(key) return locks[key] or false end
local x, y, mode = 32768, 32768, 1
env.GetMousePosition = function()
    if request then error("GetMousePosition is not available live", 2) end
    return x,y
end
env.GetMKeyState = function() return mode end
env.SetMKeyState = function(n, family)
    if not (n==1 or n==2 or n==3) then error("Choose M1, M2 or M3",2) end
    mode = n
    trace("SetMKeyState", n, family or "kb")
end
for category, kind in ipairs({"Key","HidKey","MouseButton"}) do
    for modeId, action in ipairs({"Press","Release","PressAndRelease"}) do
        local name = action..kind
        env[name] = function(...)
            if kind == "MouseButton" then
                local id = desktopButton(...)
                if request then request(category, modeId, id) end
                mouse[id] = action == "Press" or nil
                return trace(name, id)
            end
            if select("#",...) == 0 then error(name.." needs a button or key",2) end
            for i=1, select("#",...) do
                local code = select(i,...)
                if request then request(category, modeId, code) end
                if type(code) ~= "number" and type(code) ~= "string" then error("Invalid input",2) end
                if type(code) == "number" then
                    if kind == "HidKey" then code = usages[code] or ("hid:"..code)
                    else code = scans[code] or code end
                end
                if locks[code] ~= nil and action ~= "Release" and not keys[code] then
                    locks[code] = not locks[code]
                end
                keys[code] = action == "Press" or nil
            end
            trace(name,...)
        end
    end
end
for _, name in ipairs({"MoveMouseTo", "MoveMouseRelative", "MoveMouseToVirtual"}) do
    env[name] = function(...)
        local a,b = ...
        if select("#", ...) ~= 2 or type(a) ~= "number" or type(b) ~= "number" or
           not math.tointeger(a) or not math.tointeger(b) then
            error(name.." needs two integer coordinates", 2)
        end
        if request then
            if name ~= "MoveMouseRelative" then error(name.." is not available live",2) end
            request(7, a, b)
            return trace(name, a, b)
        end
        if name == "MoveMouseRelative" then a,b=x+a,y+b end
        x,y = math.min(65535,math.max(0,a)),math.min(65535,math.max(0,b))
        trace(name,x,y)
    end
end
function env.MoveMouseWheel(ticks)
    if request then request(4, 0, ticks) end
    trace("MoveMouseWheel", ticks)
end
for action, name in ipairs({"PlayMacro","PressMacro","ReleaseMacro","AbortMacro"}) do
    env[name] = function(...)
        local macro = ...
        if action == 4 then
            if select("#",...) ~= 0 then error("AbortMacro takes no arguments",2) end
        elseif select("#",...) ~= 1 or type(macro) ~= "string" or #macro == 0 or
               #macro > 192 or string.find(macro, "\0", 1, true) then
            error("Invalid macro name",2)
        end
        if request then request(6, action, macro or 0) end
        trace(name,...)
    end
end
for _, name in ipairs({"SetBacklightColor","SetMouseDPITable","SetMouseDPITableIndex",
    "SetSteeringWheelProperty","ClearLCD","OutputLCDMessage","GetMouseSpeed","SetMouseSpeed",
    "IncrementMouseSpeed","DecrementMouseSpeed"}) do
    env[name] = function() error(name..(request and " is unavailable live" or " is unavailable in simulation"),2) end
end
local chunk, err = load(source, "@draft", "t", env)
if not chunk then error(err,0) end
chunk()
if type(env.OnEvent) ~= "function" then error("Define function OnEvent(event, arg, family)",0) end
-- Profile callbacks carry the name alone. Passing zero or an empty
-- family would change both select("#", ...) and ordinary Lua truth tests.
local function send(name, ...)
    trace(name, ...)
    env.OnEvent(name, ...)
end
send("PROFILE_ACTIVATED")
if receive then
    while true do
        -- Sleep is projected while validating the callback. The parent
        -- pays that delay before the next event, so never add it twice.
        local previous = runningTime()
        local n, pointer, now = receive()
        anchor = clock()
        elapsed = now > previous and now or previous
        if n == 0 then break end
        local arg = n > 0 and n or -n
        if pointer then
            send(n > 0 and "MOUSE_BUTTON_PRESSED" or "MOUSE_BUTTON_RELEASED", arg, "mouse")
        else
            send(n > 0 and "G_PRESSED" or "G_RELEASED", arg, "kb")
        end
    end
elseif event == 1 then
    send("G_PRESSED", button, "kb")
    send("G_RELEASED", button, "kb")
elseif event == 2 then
    mode = button
    send("M_PRESSED", button, "kb")
    send("M_RELEASED", button, "kb")
elseif event == 3 then
    if primary or button ~= 1 then
        draftClick = button == 1 and 1 or button == 2 and 3 or nil
        send("MOUSE_BUTTON_PRESSED", button, "mouse")
        draftClick = nil
        send("MOUSE_BUTTON_RELEASED", button, "mouse")
    else
        emit("Primary mouse events are off. Call EnablePrimaryMouseButtonEvents(true) during activation.\n")
    end
end
send("PROFILE_DEACTIVATED")
