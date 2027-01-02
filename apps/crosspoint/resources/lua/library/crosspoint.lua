---@meta _

-- Editor declarations for the Lua 5.4 environment in simulation.lua.
-- Crosspoint loads only script.lua, with no filesystem or module loader.

---@alias CrosspointEvent
---| "PROFILE_ACTIVATED"
---| "PROFILE_DEACTIVATED"
---| "G_PRESSED"
---| "G_RELEASED"
---| "MOUSE_BUTTON_PRESSED"
---| "MOUSE_BUTTON_RELEASED"
---| "M_PRESSED" # Test only
---| "M_RELEASED" # Test only

---@alias CrosspointFamily "kb" | "mouse"
---@alias CrosspointHandler fun(event: CrosspointEvent, arg?:integer, family?:CrosspointFamily)
---@alias CrosspointMode 1 | 2 | 3
---@alias CrosspointButton
---| 1 # Left
---| 2 # Middle
---| 3 # Right
---| 4 # Back
---| 5 # Forward

---Define this global callback in script.lua. Profile events pass the event name alone.
---Live runs deliver assigned controls only. Mouse event numbers follow physical
---positions and can differ from printed labels and desktop button numbers.
---Crosspoint validates up to 128 actions per callback before sending any output.
---Deactivation releases held input and discards any new commands.
---@param event CrosspointEvent
---@param arg? integer Control number shown in Live access.
---@param family? CrosspointFamily
function OnEvent(event, arg, family) end

---Write formatted text to the script log. Include \n for a line break.
---@param format string
---@param ... any
function OutputLogMessage(format, ...) end

---Write formatted text to the same script log as OutputLogMessage.
---@param format string
---@param ... any
function OutputDebugMessage(format, ...) end

---Clear buffered text. The 64 KiB output limit still counts cleared text.
function ClearLog() end

---Return elapsed milliseconds, including queued delays. Only Sleep advances test time.
---@return integer
function GetRunningTime() end

---Advance the test clock or queue a live delay. Live delays may total 30 seconds per callback.
---@param ms integer Nonnegative milliseconds.
function Sleep(ms) end

---@class CrosspointDate
---@field year integer
---@field month integer
---@field day integer
---@field hour? integer
---@field min? integer
---@field sec? integer
---@field wday? integer
---@field yday? integer
---@field isdst? boolean

---Format a UTC date. Defaults to the script clock. Use "*t" for a date table.
---@overload fun(format: "*t"|"!*t", when?: integer|CrosspointDate): CrosspointDate
---@param format? string
---@param when? integer|CrosspointDate Unix seconds or a UTC date table.
---@return string
function GetDate(format, when) end

---Include button 1 in mouse tests. Call during PROFILE_ACTIVATED.
---This cannot enable live capture of primary clicks.
---@param enabled boolean
function EnablePrimaryMouseButtonEvents(enabled) end

---Check the desktop button held by this script. Tests also reflect simulated
---primary clicks. Track assigned controls with OnEvent.
---@param button CrosspointButton
---@return boolean
function IsMouseButtonPressed(button) end

---Check the script's own modifier state. Use lowercase key names.
---@param key "ctrl"|"lctrl"|"rctrl"|"shift"|"lshift"|"rshift"|"alt"|"lalt"|"ralt"
---@return boolean
function IsModifierPressed(key) end

---Read this script's lock state. Locks start off, independent of the desktop.
---@param key "capslock"|"numlock"|"scrolllock"
---@return boolean
function IsKeyLockOn(key) end

---Read this script's local mode, initially M1. All families share it.
---@param family? "kb"|"lhc"
---@return CrosspointMode
function GetMKeyState() end

---Set the local mode. All families share it. Hardware remains unchanged.
---@param mode CrosspointMode
---@param family? "kb"|"lhc"
function SetMKeyState(mode, family) end

---@alias CrosspointKey string|integer Key name such as "lctrl" or a Set 1 scan code.

---Hold one or more keys. Live use requires keyboard output.
---@param key CrosspointKey
---@param ... CrosspointKey
function PressKey(key, ...) end

---Release keys held by the script.
---@param key CrosspointKey
---@param ... CrosspointKey
function ReleaseKey(key, ...) end

---Tap each key in order. For a chord, hold modifiers with PressKey first.
---@param key CrosspointKey
---@param ... CrosspointKey
function PressAndReleaseKey(key, ...) end

---Hold keys by USB keyboard usage ID. Live use requires keyboard output.
---@param usage integer
---@param ... integer
function PressHidKey(usage, ...) end

---Release keys by USB keyboard usage ID.
---@param usage integer
---@param ... integer
function ReleaseHidKey(usage, ...) end

---Tap each USB keyboard usage ID in order.
---@param usage integer
---@param ... integer
function PressAndReleaseHidKey(usage, ...) end

---Hold one desktop button. Live use requires mouse button output.
---@param button CrosspointButton
function PressMouseButton(button) end

---Release a desktop button held by the script.
---@param button CrosspointButton
function ReleaseMouseButton(button) end

---Click one desktop button.
---@param button CrosspointButton
function PressAndReleaseMouseButton(button) end

---Send one relative step. Live motion requires permission and uses desktop acceleration.
---@param x integer Positive moves right. Live range -32767 to 32767.
---@param y integer Positive moves down. Live range -32767 to 32767.
function MoveMouseRelative(x, y) end

---Scroll vertically. Tests only log the request.
---@param ticks integer Live range -32 to 32.
function MoveMouseWheel(ticks) end

---Test only. Return the simulated pointer position. Live calls raise an error.
---@return integer x
---@return integer y
function GetMousePosition() end

---Test only. Move the simulated pointer. Live calls raise an error.
---@param x integer Clamped to 0–65535.
---@param y integer Clamped to 0–65535.
function MoveMouseTo(x, y) end

---Test only. Uses the same simulated coordinates as MoveMouseTo. Live calls raise an error.
---@param x integer
---@param y integer
function MoveMouseToVirtual(x, y) end

---Tap a shared macro. Enable the macro and its outputs for live use.
---Tests only log macro requests.
---@param name string Exact macro name.
function PlayMacro(name) end

---Hold a shared macro's trigger until ReleaseMacro.
---@param name string Exact macro name.
function PressMacro(name) end

---Release the named macro's trigger.
---@param name string Exact macro name.
function ReleaseMacro(name) end

---Stop this script's macro and clear its queued repeats.
function AbortMacro() end

-- The worker exposes only part of LuaLS's basic library. Keep the full
-- math, string, table and utf8 libraries supplied by the language server.

---@class _G
_G = {}
_VERSION = "Lua 5.4"

---@generic T
---@param value T
---@param message? any
---@param ... any
---@return T, any ...
function assert(value, message, ...) end

---@param message any
---@param level? integer
function error(message, level) end

---@param ... any
function print(...) end

---@param value any
---@return string
function type(value) end

---@param value any
---@return string
function tostring(value) end

---@param value any
---@param base? integer
---@return number?
function tonumber(value, base) end

---@param index integer|"#"
---@param ... any
---@return any ...
function select(index, ...) end

---@generic K, V
---@param t table<K,V>
---@param key? K
---@return K?, V?
function next(t, key) end

---@generic K, V
---@param t table<K,V>
---@return fun(t:table<K,V>, key?:K): K, V
---@return table<K,V>, nil
function pairs(t) end

---@generic V
---@param t V[]
---@return fun(t:V[], i:integer): integer, V
---@return V[], integer
function ipairs(t) end

---@param fn function
---@param ... any
---@return boolean, any ...
function pcall(fn, ...) end

---@param fn function
---@param handler function
---@param ... any
---@return boolean, any ...
function xpcall(fn, handler, ...) end

---@param value any
---@return table?
function getmetatable(value) end

---@generic T: table
---@param t T
---@param mt table?
---@return T
function setmetatable(t, mt) end

---@param a any
---@param b any
---@return boolean
function rawequal(a, b) end

---@param value table|string
---@return integer
function rawlen(value) end

---@generic K, V
---@param t table<K,V>
---@param key K
---@return V?
function rawget(t, key) end

---@generic T: table
---@param t T
---@param key any
---@param value any
---@return T
function rawset(t, key, value) end
