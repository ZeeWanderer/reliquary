module;
#include <QByteArrayView>
#include <QSocketNotifier>
#include <atomic>
#include <cerrno>
#include <functional>
#include <memory>
#include <optional>
#include <utility>
#include <unistd.h>

module crosspoint.output:mouse_p;
import crosspoint.hid;
import crosspoint.mouse;

namespace crosspoint
{
// Revoked by the HID worker before its own mode change can appear on
// the listener as a competing writer. A new lease gets a fresh token.
struct WheelLease {
    std::atomic_bool active{true};
    int feature, multiplier;
    WheelLease(int index, int scale) : feature(index), multiplier(scale) {}
};

// The HID worker opens the second descriptor before enabling notifications.
// Waiting for a DPI reply on the writer cannot consume a button release.
class MouseButtons final : public QObject
{
    std::shared_ptr<Hid> hid;
    QSocketNotifier ready;
    std::shared_ptr<WheelLease> lease;
    std::optional<mouse::WheelReader> reader;
    bool confirmed = false;
    std::function<void()> drain;

public:
    MouseButtons(std::shared_ptr<Hid> channel, int feature, int mode, std::function<void(int)> change,
                 std::function<void(int)> turn, std::function<void()> recheck, std::function<void()> lost)
        : hid(std::move(channel)), ready(hid->descriptor(), QSocketNotifier::Read)
    {
        drain = [this, feature, mode, change, turn, recheck, lost] {
            bool verify = false;
            for (;;) {
                char data[64];
                const auto bytes = ::read(hid->descriptor(), data, sizeof(data));
                if (bytes < 0 && errno == EINTR)
                    continue;
                if (bytes < 0 && errno == EAGAIN) {
                    if (verify) recheck();
                    return;
                }
                if (bytes <= 0)
                    break;
                const auto mask = mouse::buttons({data, bytes}, hid->address(), feature, mode);
                if (mask == mouse::Lost)
                    break;
                if (mask == mouse::RecheckMode)
                    verify = true;
                else if (mask != mouse::Ignore)
                    change(mask);
                else if (reader && lease->active) {
                    const int detents = reader->consume({data, bytes}, hid->address());
                    if (detents == mouse::WheelReader::Lost) break;
                    if (!confirmed) reader->reset();
                    else if (detents) turn(detents);
                }
            }
            ready.setEnabled(false);
            QMetaObject::invokeMethod(this, lost, Qt::QueuedConnection);
        };
        connect(&ready, &QSocketNotifier::activated, this, drain);
    }

    bool tracking() const { return lease && lease->active; }
    std::shared_ptr<WheelLease> awaitingCheck() const { return confirmed ? nullptr : lease; }
    void wheel(const std::shared_ptr<WheelLease> &next, bool checked)
    {
        if (lease == next) {
            if (checked && tracking()) confirmed = true;
            return;
        }
        confirmed = false;
        reader.reset();
        lease = next;
        if (!tracking() || !ready.isEnabled()) return;
        // Preserve queued button releases while discarding setup traffic.
        // Arm the loss detector before asking the worker for another F1.
        // No notch is dispatched until that readback closes the gap.
        drain();
        if (ready.isEnabled() && tracking())
            reader.emplace(lease->feature, lease->multiplier);
    }
    void resetMotion()
    {
        if (reader) reader->reset();
    }
};
} // namespace crosspoint
