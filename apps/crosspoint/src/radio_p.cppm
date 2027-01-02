module;
#include <QSocketNotifier>
#include <QTimer>
#include <functional>
#include <memory>
#include <utility>

module crosspoint.output:radio_p;
import crosspoint.hid;

namespace crosspoint
{
// Observe only readiness on the quiet command descriptor. Never read
// queued reports, open an input node or reuse the handle for a command.
// The worker must identify the device again on a fresh handle.
class RadioWait final : public QObject
{
    std::shared_ptr<Hid> hid;
    QSocketNotifier ready;
    QTimer retry;
    int remaining;
public:
    RadioWait(std::shared_ptr<Hid> channel, const std::shared_ptr<RadioWait> &previous,
              std::function<void()> check)
        : hid(std::move(channel)), ready(hid->descriptor(), QSocketNotifier::Read),
          remaining(previous ? previous->remaining : 2)
    {
        retry.setSingleShot(true);
        if (remaining) {
            retry.start(remaining == 2 ? 650 : 1800);
            --remaining;
        }
        connect(&ready, &QSocketNotifier::activated, this, [this] {
            ready.setEnabled(false);
            retry.start(100);
        });
        connect(&retry, &QTimer::timeout, this, [this, check = std::move(check)] {
            ready.setEnabled(false);
            hid.reset();
            check();
        });
    }
};
} // namespace crosspoint
