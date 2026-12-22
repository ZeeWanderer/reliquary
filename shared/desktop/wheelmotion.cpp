#include "wheelmotion.h"

#include <algorithm>

using reliquary::WheelSegment;

void WheelMotion::turn(double current, double delta, double minimum, double maximum, double interfaceScale)
{
    if (!delta || maximum <= minimum)
        return;
    const bool active = running();
    WheelSegment::Sample initial{current, 0};
    double base = current;
    const bool continuing = clock.isValid() && (segment.target - segment.from) * delta > 0;
    const double interval = continuing ? clock.nsecsElapsed() * 1e-9 : 0;
    if (active && continuing) {
        // Sample once per event, including when multiple events arrive
        // between two frames. Reversals instead start at the visible offset.
        initial = segment.sample(interval);
        base = segment.target;
    }
    const double target = std::clamp(base + delta, minimum, maximum);
    if (active && target == segment.target)
        return; // Further ticks at a bound must not extend settling time.

    segment = WheelSegment::start(initial, target, interfaceScale, interval);
    if (segment.duration == 0) {
        stop();
        return;
    }
    clock.start();
    animating = true;
    if (!active)
        emit runningChanged();
}

double WheelMotion::advance()
{
    const double seconds = clock.nsecsElapsed() * 1e-9;
    const auto state = segment.sample(seconds);
    if (seconds >= segment.duration) {
        // Keep the last input time across a natural stop. A drag, reversal
        // or other explicit cancellation starts a fresh sequence.
        animating = false;
        emit runningChanged();
    }
    return state.position;
}

void WheelMotion::stop()
{
    clock.invalidate();
    if (animating) {
        animating = false;
        emit runningChanged();
    }
}
