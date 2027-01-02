module;
#include <QString>

export module crosspoint.typing;

export namespace crosspoint::typing
{
// These are profile fields for host reactions. The keyboard's own Ripple
// background has separate rippleColor and ripplePeriod controls.
struct Fields {
    QString rest, press, fade;
};
inline const Fields echo{"restColor", "echoColor", "fade"};
inline const Fields ripple{"typingRippleRest", "typingRipplePress", "typingRippleFade"};

inline const Fields &fields(const QString &mode)
{
    return mode == "ripple" ? ripple : echo;
}
inline bool rest(const QString &name) { return name == echo.rest || name == ripple.rest; }
inline bool press(const QString &name) { return name == echo.press || name == ripple.press; }
inline bool fade(const QString &name) { return name == echo.fade || name == ripple.fade; }
inline bool setting(const QString &name) { return rest(name) || press(name) || fade(name); }
}
