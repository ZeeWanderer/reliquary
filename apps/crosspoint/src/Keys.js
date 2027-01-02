.pragma library
// Use Qt key codes only. Neither text nor input events leave the focused preview.
const named = {
    [Qt.Key_Space]:"SPACEBAR", [Qt.Key_Backspace]:"BACKSPACE", [Qt.Key_Return]:"ENTER",
    [Qt.Key_Enter]:"ENTER", [Qt.Key_Shift]:"LSHIFT", [Qt.Key_CapsLock]:"CAPSLOCK",
    [Qt.Key_Minus]:"MINUS", [Qt.Key_Equal]:"EQUAL", [Qt.Key_QuoteLeft]:"TILDE",
    [Qt.Key_BracketLeft]:"LBRACKET", [Qt.Key_BracketRight]:"RBRACKET", [Qt.Key_Backslash]:"BACKSLASH",
    [Qt.Key_Semicolon]:"SEMICOLON", [Qt.Key_Apostrophe]:"QUOTE", [Qt.Key_Comma]:"COMMA",
    [Qt.Key_Period]:"PERIOD", [Qt.Key_Slash]:"SLASH",
    [Qt.Key_Left]:"LEFT", [Qt.Key_Right]:"RIGHT", [Qt.Key_Up]:"UP", [Qt.Key_Down]:"DOWN",
    [Qt.Key_Home]:"HOME", [Qt.Key_End]:"END", [Qt.Key_PageUp]:"PAGEUP", [Qt.Key_PageDown]:"PAGEDOWN",
    [Qt.Key_Delete]:"DELETE", [Qt.Key_Insert]:"INSERT",
    [Qt.Key_MediaPrevious]:"PREVIOUS", [Qt.Key_MediaNext]:"NEXT", [Qt.Key_VolumeMute]:"MUTE",
    [Qt.Key_MediaTogglePlayPause]:"PLAYPAUSE", [Qt.Key_MediaPlay]:"PLAYPAUSE", [Qt.Key_MediaPause]:"PLAYPAUSE"
}
function legend(key) {
    if ((key >= Qt.Key_A && key <= Qt.Key_Z) || (key >= Qt.Key_0 && key <= Qt.Key_9))
        return String.fromCharCode(key)
    if (key >= Qt.Key_F1 && key <= Qt.Key_F12)
        return "F"+(1+key-Qt.Key_F1)
    return named[key] || ""
}
const legends = {
    ESCAPE:"Esc", LSHIFT:"Shift",RSHIFT:"Shift",LCTRL:"Ctrl",RCTRL:"Ctrl",LALT:"Alt",RALT:"Alt",
    LGUI:"◆", CAPSLOCK:"Caps",TAB:"Tab", SPACEBAR:"", ENTER:"Enter", BACKSPACE:"⌫", TILDE:"~",
    MINUS:"−", EQUAL:"=", LBRACKET:"[",RBRACKET:"]",BACKSLASH:"\\", SEMICOLON:";",QUOTE:"'",
    COMMA:",", PERIOD:".", SLASH:"/", INSERT:"Ins", DELETE:"Del", HOME:"Home", END:"End",
    PAGEUP:"PgUp", PAGEDOWN:"PgDn", UP:"↑",DOWN:"↓",LEFT:"←",RIGHT:"→",
    PRINTSCREEN:"Prt", SCROLLLOCK:"Scr", PAUSE:"Pau", MENU:"☰", FN:"Fn"
}
const controls = {
    BRIGHTNESS:"Brightness", PREVIOUS:"Previous track", PLAYPAUSE:"Play or pause", NEXT:"Next track", MUTE:"Mute"
}
function title(code) { return controls[code] ?? code }
function label(code) { return legends[code] ?? title(code) }
const compactLegends = { HOME:"Hm", PAGEUP:"Pg↑", PAGEDOWN:"Pg↓" }
function compact(code) { return compactLegends[code] ?? label(code) }

// The three status controls use the same round faces as the five lamps.
const symbols = {
    lightspeed:"M1 7 Q8 0 15 7 M4 10 Q8 6 12 10 M7 13 L9 13",
    bluetooth:"M4 4 L12 11 L8 15 V1 L12 5 L4 12",
    gameMode:"M8 10 V6 M6 4 A2 2 0 1 0 10 4 A2 2 0 1 0 6 4 M4 8 L1 10 L8 14 L15 10 L12 8",
    BRIGHTNESS:"M5 8 A3 3 0 1 0 11 8 A3 3 0 1 0 5 8 M8 1 V2 M8 14 V15 M1 8 H2 M14 8 H15 M3 3 L4 4 M12 12 L13 13 M3 13 L4 12 M12 4 L13 3",
    PREVIOUS:"M3 3 V13 M13 3 L6 8 L13 13 Z",
    PLAYPAUSE:"M2 3 L8 8 L2 13 Z M11 3 V13 M14 3 V13",
    NEXT:"M13 3 V13 M3 3 L10 8 L3 13 Z",
    MUTE:"M1 6 H4 L8 2 V14 L4 10 H1 Z M11 6 L15 10 M11 10 L15 6"
}
function symbol(code) { return symbols[code] ?? "" }
function filled(code) { return code !== "BRIGHTNESS" && code in controls }
