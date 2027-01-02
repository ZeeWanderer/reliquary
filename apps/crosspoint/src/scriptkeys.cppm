module;
#include <linux/input-event-codes.h>
#include <QHash>
#include <iterator>

export module crosspoint.scriptkeys;
export namespace crosspoint::scripts
{
// Outputs without a matching switch on the tenkeyless board. Keep the
// assignment outputs and the three Lua spellings in the same table.
struct ExtraKey {
    const char *name;
    int scan, usage, code;
};
inline constexpr ExtraKey extraKeys[] = {
    {"F13",0x64,104,KEY_F13}, {"F14",0x65,105,KEY_F14}, {"F15",0x66,106,KEY_F15},
    {"F16",0x67,107,KEY_F16}, {"F17",0x68,108,KEY_F17}, {"F18",0x69,109,KEY_F18},
    {"F19",0x6a,110,KEY_F19}, {"F20",0x6b,111,KEY_F20}, {"F21",0x6c,112,KEY_F21},
    {"F22",0x6d,113,KEY_F22}, {"F23",0x6e,114,KEY_F23}, {"F24",0x76,115,KEY_F24},
    {"NUMLOCK",0x45,83,KEY_NUMLOCK}, {"NUMSLASH",0x135,84,KEY_KPSLASH},
    {"NUMASTERISK",0x37,85,KEY_KPASTERISK}, {"NUMMINUS",0x4a,86,KEY_KPMINUS},
    {"NUMPLUS",0x4e,87,KEY_KPPLUS}, {"NUMENTER",0x11c,88,KEY_KPENTER},
    {"NUM1",0x4f,89,KEY_KP1}, {"NUM2",0x50,90,KEY_KP2}, {"NUM3",0x51,91,KEY_KP3},
    {"NUM4",0x4b,92,KEY_KP4}, {"NUM5",0x4c,93,KEY_KP5}, {"NUM6",0x4d,94,KEY_KP6},
    {"NUM7",0x47,95,KEY_KP7}, {"NUM8",0x48,96,KEY_KP8}, {"NUM9",0x49,97,KEY_KP9},
    {"NUM0",0x52,98,KEY_KP0}, {"NUMPERIOD",0x53,99,KEY_KPDOT},
    {"NON_US_SLASH",0x56,100,KEY_102ND}, {"RGUI",0x15c,231,KEY_RIGHTMETA}
};

inline int hidInput(int value)
{
    // USB keyboard usages, independent of the keyboard's LED zones.
    static constexpr int codes[] = {
        KEY_A,KEY_B,KEY_C,KEY_D,KEY_E,KEY_F,KEY_G,KEY_H,KEY_I,KEY_J,KEY_K,KEY_L,KEY_M,
        KEY_N,KEY_O,KEY_P,KEY_Q,KEY_R,KEY_S,KEY_T,KEY_U,KEY_V,KEY_W,KEY_X,KEY_Y,KEY_Z,
        KEY_1,KEY_2,KEY_3,KEY_4,KEY_5,KEY_6,KEY_7,KEY_8,KEY_9,KEY_0,
        KEY_ENTER,KEY_ESC,KEY_BACKSPACE,KEY_TAB,KEY_SPACE,KEY_MINUS,KEY_EQUAL,KEY_LEFTBRACE,
        KEY_RIGHTBRACE,KEY_BACKSLASH,KEY_BACKSLASH,KEY_SEMICOLON,KEY_APOSTROPHE,KEY_GRAVE,
        KEY_COMMA,KEY_DOT,KEY_SLASH,KEY_CAPSLOCK,KEY_F1,KEY_F2,KEY_F3,KEY_F4,KEY_F5,KEY_F6,
        KEY_F7,KEY_F8,KEY_F9,KEY_F10,KEY_F11,KEY_F12,KEY_SYSRQ,KEY_SCROLLLOCK,KEY_PAUSE,
        KEY_INSERT,KEY_HOME,KEY_PAGEUP,KEY_DELETE,KEY_END,KEY_PAGEDOWN,KEY_RIGHT,KEY_LEFT,KEY_DOWN,KEY_UP
    };
    static constexpr int mods[]{KEY_LEFTCTRL, KEY_LEFTSHIFT, KEY_LEFTALT, KEY_LEFTMETA,
                                KEY_RIGHTCTRL, KEY_RIGHTSHIFT, KEY_RIGHTALT, KEY_RIGHTMETA};
    if (value == 101) return KEY_COMPOSE;
    for (const auto &extra : extraKeys)
        if (extra.usage == value) return extra.code;
    if (value >= 224 && value < 232) return mods[value - 224];
    return value >= 4 && value < int(std::size(codes)) + 4 ? codes[value - 4] : 0;
}

inline int scanInput(int value)
{
    // Set 1 extended codes differ from evdev. Never accept arbitrary Linux
    // keycodes from the worker, even when keyboard output is enabled.
    for (const auto &extra : extraKeys)
        if (extra.scan == value) return extra.code;
    if (value >= 1 && value <= 0x58) return value;
    static const QHash<int,int> extended{
        {0x11d,KEY_RIGHTCTRL},{0x138,KEY_RIGHTALT},{0x15b,KEY_LEFTMETA},
        {0x15d,KEY_COMPOSE},{0x147,KEY_HOME},{0x148,KEY_UP},{0x149,KEY_PAGEUP},{0x14b,KEY_LEFT},
        {0x14d,KEY_RIGHT},{0x14f,KEY_END},{0x150,KEY_DOWN},{0x151,KEY_PAGEDOWN},
        {0x152,KEY_INSERT},{0x153,KEY_DELETE},{0x137,KEY_SYSRQ},{0x146,KEY_PAUSE}};
    return extended.value(value);
}
}
