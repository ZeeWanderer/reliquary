module;
#include <QByteArray>
#include <QString>
#include <QVariantMap>
#include <optional>

export module crosspoint.animationpreview;
import crosspoint.effects;

export namespace crosspoint
{
// One editor draft, one physical attachment. The offer identifies an
// uninterrupted opportunity to play. The run identifies a single press
// of Play within that opportunity, including preparation and first I/O.
class AnimationPreview {
public:
    struct Clip {
        Keyframes frames;
        qint64 start;
        bool moving;
    };
    static constexpr int maxBytes = 1024 * 1024;
    static QByteArray pack(const QVariantMap &draft, const Lighting &lighting, int first, qint64 start);
    static std::optional<Clip> compile(const QByteArray &data, int brightness, qint64 now);

    QString offer() const { return epoch; }
    QString confirmed() const { return shown ? run : QString{}; }
    bool available() const { return !epoch.isEmpty(); }
    bool playing() const { return clip.has_value(); }
    bool allow(bool eligible);
    bool request(const QString &ticket, const QString &id);
    bool install(const QString &ticket, const QString &id, Clip prepared);
    bool stop(const QString &id);
    bool acknowledge(const QString &id);
    QString sample(Frame &frame, qint64 now, qint64 &due) const;

private:
    QString epoch, run;
    bool shown = false;
    std::optional<Clip> clip;
};
}
