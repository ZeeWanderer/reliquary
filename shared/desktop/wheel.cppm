export module reliquary.wheel;

export namespace reliquary {
// Positions are in view coordinates. Velocity is in those points per second.
struct WheelSegment {
    struct Sample { double position, velocity; };
    static WheelSegment start(Sample initial, double target, double interfaceScale, double interval = 0);
    Sample sample(double seconds) const;

    double from = 0;
    double target = 0;
    double duration = 0;
    double y1 = 0;
};
}
