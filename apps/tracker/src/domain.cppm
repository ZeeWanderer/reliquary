module;
#include <QJsonArray>
#include <QJsonObject>
#include <QStringList>
#include <QUrl>
#include <stdexcept>

export module tracker.domain;

export namespace tracker {
using Card = QJsonObject;

[[noreturn]] inline void fail(const QString &message) { throw std::runtime_error(message.toStdString()); }

inline const QStringList kinds{"novel", "manga", "series", "anime", "movie"};
inline const QStringList states{"active", "planned", "on-hold", "completed", "dropped"};

struct Episode {
    int season = -1, episode = 0;
    explicit operator bool() const { return season >= 0; }
    QString text(const QString &style = {}) const;
    auto operator<=>(const Episode &) const = default;
};
Episode parseEpisode(const QString &text);
bool safeUrl(const QString &address);
QString providerId(const QString &provider, const QString &input, const QString &kind = {});
QString linkedId(const Card &card, const QString &provider);
bool episodic(const Card &card);
void validate(const Card &card);
QString position(const Card &card);
QString progressLabel(const Card &card);
QString latest(const Card &card);
void syncReleases(Card &card);
bool hasNew(const Card &card);
QStringList addresses(const Card &card);
QJsonArray sites(const Card &card);
class CardQuery {
public:
    explicit CardQuery(QString foldedText = {});
    bool exactProvider() const { return !provider.isEmpty(); }
    bool matches(const Card &card, QString *cachedText = nullptr) const;
private:
    QString text, provider, id;
};
Card editCard(Card card, const Card &patch);
bool needsReview(const Card &card);
void setProgress(Card &card, QString text, bool repeat = false);
bool advance(Card &card, bool repeat = false);
bool retreat(Card &card, bool repeat = false);

// Order and role are presentation choices. Counts and watch marks belong
// to a particular release, including extras outside the numbered seasons.
struct Slot {
    int index, season;
    int offset; // -1 means an earlier cour has no known length
    int total, watched;
    Episode episode(int number) const {
        if (!season || offset<0 || number<=0 || number>9999) return {};
        return {season,offset+number};
    }
};
QList<Slot> layout(const QJsonArray &parts);
QJsonArray distribute(const QJsonArray &parts, Episode position);
}
