module;
#include <QVariantMap>

module crosspoint.dota;

namespace crosspoint::dota
{
namespace
{
// The six game commands and four ability lights use different slots.
// The lights default to Q, W, E and R. D and F remain static commands.
struct Binding {
    const char *field;
    const char *keys;
    const char *category;
};

constexpr Binding bindings[] = {
    {"cmd:Ability 1", "Q", "Abilities"},
    {"cmd:Ability 2", "W", "Abilities"},
    {"cmd:Ability 3", "E", "Abilities"},
    {"cmd:Ability 4", "D", "Abilities"},
    {"cmd:Ability 5", "F", "Abilities"},
    {"cmd:Ultimate Ability", "R", "Abilities"},
    {"cmd:Item 1", "Z", "Items"},
    {"cmd:Item 2", "X", "Items"},
    {"cmd:Item 3", "C", "Items"},
    {"cmd:Item 4", "V", "Items"},
    {"cmd:Item 5", "B", "Items"},
    {"cmd:Item 6", "N", "Items"},
    {"cmd:Select Hero", "F1", "Unit Actions"},
    {"cmd:Attack Move or Force Attack", "A", "Unit Actions"},
    {"cmd:Hold Position", "H", "Unit Actions"},
    {"cmd:Learn Ability", "O", "Unit Actions"},
    {"cmd:Upgrade Talents", "U", "Unit Actions"},
    {"cmd:Move", "M", "Unit Actions"},
    {"cmd:Cancel Current Action", "S", "Unit Actions"},
    {"cmd:Activate Glyph", "J", "Unit Actions"},
    {"cmd:Activate Scan", "P", "Unit Actions"},
    {"cmd:Select Courier", "F2", "Shop Actions"},
    {"cmd:Courier Deliver Items", "F3", "Shop Actions"},
    {"cmd:Purchase Quickbuy", "F5", "Shop Actions"},
    {"cmd:Purchase Sticky", "F8", "Shop Actions"},
    {"cmd:Open Shop", "F4", "Shop Actions"},
    {"cmd:Chat to Team", "ENTER", "Chat"},
    {"cmd:Chat to Everyone", "LSHIFT+ENTER", "Chat"},
    {"cmd:Voice Chat (Team)", "G", "Chat"},
    {"cmd:Chat Wheel", "Y", "Chat"},
    {"cmd:Hero Chat Wheel", "K", "Chat"},
    {"cmd:Camera Up", "UP", "Camera Actions"},
    {"cmd:Camera Down", "DOWN", "Camera Actions"},
    {"cmd:Camera Left", "LEFT", "Camera Actions"},
    {"cmd:Camera Right", "RIGHT", "Camera Actions"},
    {"cmd:Show Recent Events", "SPACEBAR", "Camera Actions"},
    {"cmd:Showcase View", "I", "Camera Actions"},
    {"cmd:Pause", "F9", "Interface"},
    {"cmd:Screenshot", "F6", "Interface"},
    {"cmd:Console", "BACKSLASH", "Interface"},
    {"cmd:Next Unit", "TAB", "Control Groups"},
    {"cmd:Group 1", "1", "Control Groups"},
    {"cmd:Group 2", "2", "Control Groups"},
    {"cmd:Group 3", "3", "Control Groups"},
    {"cmd:Group 4", "4", "Control Groups"},
    {"cmd:Group 5", "5", "Control Groups"},
    {"cmd:Group 6", "6", "Control Groups"},
    {"cmd:Group 7", "7", "Control Groups"},
    {"cmd:Group 8", "8", "Control Groups"},
    {"cmd:Group 9", "9", "Control Groups"},
    {"cmd:Group 10", "0", "Control Groups"},
};
} // namespace

const QVariantMap &commands()
{
    static const auto keys = [] {
        QVariantMap result;
        for (const auto &binding : bindings)
            result.insert(binding.field, binding.keys);
        return result;
    }();
    return keys;
}

const QVariantMap &categories()
{
    static const auto byCommand = [] {
        QVariantMap result;
        for (const auto &binding : bindings)
            result.insert(binding.field, binding.category);
        return result;
    }();
    return byCommand;
}
} // namespace crosspoint::dota
