module;
#include <QList>
#include <QString>
#include <QStringList>
#include <functional>
#include <memory>

export module crosspoint.dispatch;
import crosspoint.assignments;

export namespace crosspoint::actions
{
// Each source slot owns its held keys and buttons. A shared output goes
// up only after its last owner releases it.
class Dispatcher
{
public:
    struct Sink {
        virtual ~Sink() = default;
        virtual QString open(const QList<int> &keys, const QList<int> &buttons) = 0;
        virtual bool send(int code, bool down) = 0;
        virtual bool scroll(Wheel direction) = 0;
        virtual bool moveRelative(int dx, int dy) = 0;
        virtual void close() = 0;
    };

    Dispatcher();
    explicit Dispatcher(std::unique_ptr<Sink> sink);
    ~Dispatcher();
    Dispatcher(const Dispatcher &) = delete;
    Dispatcher &operator=(const Dispatcher &) = delete;

    bool start();
    // Enqueue one intact Unicode scalar at a time. Clearing the callback
    // cancels text macros and releases the keys they own.
    bool setTextOutput(std::function<bool(const QString &)> output);
    // One check covers all three lanes before any key goes down. The
    // resulting launcher is bound to this activation. Each external step
    // then waits for its own acknowledgment, even on the release lane.
    using Launch = std::function<bool(const QString &id, quint64 ticket, qint64 now)>;
    using Prepare = std::function<void(const QString &unit, const QStringList &ids,
                                       quint64 check, qint64 now)>;
    void setExternalOutput(Prepare prepare, std::function<void(quint64 ticket)> cancel = {});
    bool awaitingCheck(quint64 check) const;
    bool finishCheck(quint64 check, Launch launch, qint64 now);
    bool awaitingLaunch(quint64 ticket) const;
    void finishLaunch(quint64 ticket, bool success, qint64 now);
    bool cancelLaunches();
    bool set(const QString &unit, int slot, const QList<int> &codes);
    // All times are milliseconds on the caller's monotonic clock.
    bool moveRelative(int dx, int dy);
    bool tick(Wheel direction); // one authorized wheel detent without auto-repeat
    bool turn(const QString &unit, const Map &map, int detents, bool shifted);
    bool apply(const QString &unit, const Edge &edge, qint64 now);
    bool advance(qint64 now);
    qint64 deadline() const; // -1 if no timer is needed.
    bool playing(const QString &unit) const;
    // A named script macro feeds its keys through a separate owner.
    // Release it with the selected controls, preserving other held actions.
    bool cancelMacros(const QString &unit, const QString &namedOwner = {});
    bool cancelAllMacros(const QString &namedOwner = {});
    bool release(const QString &unit);
    bool releaseAll();
    void stop();
    QString error() const;

private:
    bool begin(const QString &unit, int slot, const Macro &macro, bool lifted, qint64 now);
    bool play(const QString &unit, int slot, qint64 now);
    bool endPass(const QString &unit, int slot, qint64 now);
    class Impl;
    std::unique_ptr<Impl> impl;
};
}
