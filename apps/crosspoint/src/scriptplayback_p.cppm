module;
#include <QList>
#include <QString>
#include <functional>
#include <memory>
#include <utility>

module crosspoint.livescript:playback_p;
import crosspoint.assignments;
import crosspoint.dispatch;
import crosspoint.scriptwire;

namespace crosspoint::scripts
{
// Schedule with the same engine as control bindings, on a separate clock
// gate so a permission recheck cannot stall unrelated devices. The outer
// dispatcher still arbitrates every output. No second virtual device.
class ScriptPlayback
{
    struct Output final : actions::Dispatcher::Sink {
        actions::Dispatcher &sink;
        QString owner;
        std::function<bool(int)> spend;
        Output(actions::Dispatcher &sink, QString owner, std::function<bool(int)> spend)
            : sink(sink), owner(std::move(owner)), spend(std::move(spend)) {}
        QString open(const QList<int> &, const QList<int> &) override { return {}; }
        bool send(int code, bool down) override
        {
            // Reserve the lift at press time. Cleanup is always allowed.
            return (!down || spend(2)) && sink.set(owner, code, down ? QList<int>{code} : QList<int>{});
        }
        bool moveRelative(int, int) override { return false; } // Macros have no motion step.
        bool scroll(actions::Wheel wheel) override { return spend(1) && sink.tick(wheel); }
        void close() override {}
    };

    const QString owner;
    const std::shared_ptr<QString> slot;
    actions::Dispatcher player;
    QString active;
    actions::Macro macro;
    int queued = 0;

    bool press(qint64 now, bool pair)
    {
        return player.apply(owner, {1, {}, macro}, now) &&
               (!pair || player.apply(owner, {1, {}}, now));
    }
    bool settle(qint64 now)
    {
        while (!player.playing(owner)) {
            if (!queued) {
                active.clear();
                if (*slot == owner) slot->clear();
                break;
            }
            --queued;
            if (!press(now, true)) return false;
        }
        return true;
    }
public:
    ScriptPlayback(actions::Dispatcher &sink, const QString &source, std::shared_ptr<QString> shared,
                   std::function<bool(int)> spend)
        : owner(source + "/macro"), slot(shared ? std::move(shared) : std::make_shared<QString>()),
          player(std::make_unique<Output>(sink, owner, std::move(spend))) {}
    const QString &name() const { return active; }
    qint64 deadline() const { return player.deadline(); }
    bool abort()
    {
        queued = 0;
        active.clear();
        if (*slot == owner) slot->clear();
        return player.release(owner);
    }
    bool advance(qint64 now) { return player.advance(now) && settle(now); }
    bool trigger(int action, const QString &name, const actions::Macro &definition, qint64 now)
    {
        if ((!slot->isEmpty() && *slot != owner) || (!active.isEmpty() && active != name)) return true;
        if (action == wire::Lift)
            return active.isEmpty() || (player.apply(owner, {1, {}}, now) && settle(now));
        if (!active.isEmpty() && macro.mode == actions::Mode::Once) {
            if (queued >= 64) return false;
            ++queued;
            return true;
        }
        *slot = owner;
        active = name;
        macro = definition;
        return player.start() && press(now, action == wire::Play) && settle(now);
    }
};
}
