module;
#include <QByteArray>
#include <QByteArrayView>
#include <QList>
#include <QString>

export module crosspoint.mouse;

import crosspoint.hidpp;
import crosspoint.mousebuttons;

export namespace crosspoint::mouse
{
enum Notification { Ignore = -1, Lost = -2, RecheckMode = -3 };
int buttons(QByteArrayView packet, int address, int feature, int mode = 0);

// One reader per confirmed 2121 diversion. Discard it on Lost.
class WheelReader
{
    int index, multiplier, remainder = 0;

public:
    static constexpr int Lost = -999;
    WheelReader(int feature, int multiplier) : index(feature), multiplier(multiplier) {}
    int consume(QByteArrayView packet, int address);
    void reset() { remainder = 0; }
};

using hidpp::Request;
enum class Update { Edit, Wake, AfterSilence };
enum class Restore { Once, Shutdown };

class Session
{
    int original = 0, last = 0, pending = 0;
    int mode = 0, rate = 0, mapping = 0;
    int previousRate = 0, interval = 0, diverted = 0;
    int pendingInterval = 0, pendingButtons = -1;
    QList<int> rates;
    int wheelIndex = 0, previousWheel = 0, multiplier = 0;
    QByteArray unit, slot, previousMap, returningFrom;
    enum class Control { Idle, Software, Returning };
    Control control = Control::Idle;
    bool listening = false, recovering = false, modeReset = false;

    int sensor(const Request &request, const QByteArray &paired);
    void start(const Request &request);
    int checkMode(const Request &request, bool waking = false);
    QByteArray checkSettings(const Request &request, bool waking = false);
    void setButtons(const Request &request, int assigned, Update update);
    void readRates(const Request &request);
    int effectiveRate(int hz) const;
    void setRate(const Request &request, int hz);
    void releaseWheel(const Request &request);
    QString stop(const Request &request);
    void restoreOnce(const Request &request, const QByteArray &paired);

public:
    bool acquired() const { return original != 0; }
    // Never treat a missing write acknowledgement as a sleeping mouse.
    bool canWaitForReply() const { return acquired() && !recovering; }
    int buttonFeature() const { return control == Control::Software ? mapping : 0; }
    int modeFeature() const { return control == Control::Software ? mode : 0; }
    int wheelFeature() const { return recovering ? 0 : wheelIndex; }
    int wheelMultiplier() const { return wheelFeature() ? multiplier : 0; }
    int confirmAfterSilence(const Request &request, const QByteArray &paired);
    void confirmSoftware(const Request &request, const QByteArray &paired);
    void confirmWheel(const Request &request, const QByteArray &paired);
    int reportRate() const { return control == Control::Software && interval ? 1000 / interval : 0; }
    QList<int> supportedRates() const { return reportRate() ? rates : QList<int>{}; }
    bool needs(int dpi, int hz, int assigned = mousebuttons::defaults, bool wheel = false) const
    {
        return recovering || last != dpi || reportRate() != effectiveRate(hz) ||
               (hz && (diverted != assigned || (wheelIndex != 0) != wheel));
    }
    // Zero Hz requests DPI only. Software mode is a separate grant.
    void apply(const Request &request, int dpi, int hz, const QByteArray &paired,
               int assigned = mousebuttons::defaults, bool wheel = false, Update update = Update::Edit);
    void restore(const Request &request, const QByteArray &paired, Restore policy = Restore::Once);
};
}
