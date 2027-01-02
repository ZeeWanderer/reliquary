module;
#include <QString>
#include <functional>
#include <memory>

export module crosspoint.textoutput;

export namespace crosspoint
{
// A new user gesture is required after stop, dismissal or loss of the seat.
// Empty status means ready. Explicit stop is silent.
class TextOutput
{
public:
    using Status = std::function<void(const QString &)>;
    explicit TextOutput(Status status);
    ~TextOutput();
    void start();
    void stop();
    bool ready() const;
    bool send(const QString &scalar);

private:
    class Impl;
    std::unique_ptr<Impl> impl;
};
}
