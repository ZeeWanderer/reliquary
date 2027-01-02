module;
#include <functional>
#include <memory>

export module crosspoint.idle;

export namespace crosspoint
{
// One private Wayland connection for each keyboard with an enabled timer.
// No Qt GUI, surfaces, keyboard objects, pointer objects or polling.
class Idle
{
public:
    enum class Phase { Active, Inactive, Dark, Unavailable };
    using Notify = std::function<void(Phase)>;
    Idle(int inactiveMs, int darkMs, Notify notify);
    ~Idle();
    bool ready() const;
    static bool supported();
private:
    class Impl;
    std::unique_ptr<Impl> impl;
};
} // namespace crosspoint
