module;
#include <QJsonObject>
#include <QList>
#include <QSet>
#include <QVariantMap>
#include <functional>
#include <memory>
#include <optional>

export module crosspoint.output;
import crosspoint.assignments;
import crosspoint.keycontrols;

export namespace crosspoint
{
// Runtime selection is independent from the saved default and from an
// editor trial. A held Shift temporarily covers the selected stage.
struct Stages {
    QList<int> levels;
    int normal = 0, selected = 0, shift = 0;
    actions::Buttons report;
    void configure(const QVariantMap &table);
    bool update(int buttons, bool enabled = true, bool other = false);
    void cancel() { report.cancel(); heldShift = 0; }
    bool held() const { return heldShift != 0; }
    int speed() const { return held() ? shift : selected; }

private:
    struct Layer {
        int hold = 0, up = 0, down = 0, cycle = 0, reset = 0, goToShift = 0;
        bool operator==(const Layer &) const = default;
    };
    Layer primary, alternate;
    int selectors = 0, heldShift = 0;
    bool sharedShift = false;
};

// A switch check belongs to the attachment. Sync follows the active
// profile and may finish without reading the switch at all.
struct GameModeQueue {
    struct Request { QString id; bool check; };
    QSet<QString> checks, writes;
    std::optional<Request> take(bool deferWrites);
    void report(QVariantMap &status, const Request &request,
                const std::optional<gameMode::State> &sample, const QString &error) const;
    bool drain(QVariantMap &status, const QString &id, int fd, int address, int feature) const;
    void interrupt(QVariantMap &status, const QString &id);
};

// Owned by the session. Only an explicit device command can start output.
class Output
{
public:
    Output(QString directory, std::function<void()> changed,
           std::function<void(const QString &)> cycle = {},
           std::function<void(const QString &, std::function<bool()>)> battery = {});
    ~Output();
    void set(const QString &unit, bool enable);
    void perform(const QString &unit, const QString &action, int value = 0);
    void previewAnimation(const QString &unit, const QString &offer, const QString &run, const QByteArray &data);
    void attachmentChanged(const QString &unit);
    void expireDeviceReadings();
    void resumeDevice(const QString &unit);
    void stopMacros();
    void syncAssignments(const QSet<QString> &choices);
    void syncGameMode(const QSet<QString> &choices);
    void syncKeyboards(const QMap<QString, bool> &choices, const QSet<QString> &audio = {});
    void setPower(const QJsonObject &settings);
    void setUnlocked(bool unlocked);
    bool needsLockWatch() const;
    void endTrials();
    // Route, grants and panel locks are one synchronous owner update.
    void setUpdating(bool updating);
    void activate(const QString &profile, const QJsonObject &link = {}, const QJsonObject &approved = {});
    void refresh(const QSet<QString> &panels = {});
    QVariantMap state() const;
    QVariantMap editorState() const;

private:
    class Impl;
    std::unique_ptr<Impl> impl;
};
} // namespace crosspoint
