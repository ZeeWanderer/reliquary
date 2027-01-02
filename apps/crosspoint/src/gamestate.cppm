module;
#include <QByteArray>
#include <QJsonObject>
#include <QMap>
#include <QString>
#include <QStringList>
#include <QList>
#include <QVariantMap>
#include <optional>
#include <variant>

export module crosspoint.gamestate;
export import crosspoint.counterstrike;
export import crosspoint.dota;

export namespace crosspoint::game
{
struct SdkLights {
    // The SDK raster addresses HID 49 and 50 independently. Linux maps
    // both to KEY_BACKSLASH. Keep the second cell out of the input range.
    static constexpr int internationalBackslash = -50;
    // Only an explicit SDK global color reaches the non-keyboard groups.
    // A fully opaque keyboard bitmap leaves this entry unchanged.
    static constexpr int global = -51;
    bool connected = false;
    QMap<int, QByteArray> colors; // Input code, regional cell or global color -> RGB.
    bool operator==(const SdkLights &) const = default;
};
using Report = std::variant<cs::Match, dota::Match, SdkLights>;
bool connected(const Report &report);

// A native game state source owns its schema. The transport, grants and
// profile lifecycle belong to Crosspoint. Keep editor data off the tray path.
struct Integration {
    int id;
    QString key, name, shortName;
    QString configPath;
    bool createSubdirectory;
    const char *subscription;
    const QVariantMap &(*defaults)();
    const QVariantMap &(*commands)();
    const QVariantMap &(*categories)();
    QVariantMap (*palette)();
    QStringList (*keyFields)();
    QVariantMap (*editor)();
    Report (*preview)(int scene, int elapsed);
    std::optional<Report> (*decode)(const QJsonObject &, const Report &, int reloadThreshold);

    QString appId() const { return QString::number(id); }
    QByteArray configuration(const QJsonObject &link) const;
};

struct NativeLink {
    enum State { Missing, Invalid, Configured } state = Missing;
    // Only a permitted, well-formed link can be used by the resident.
    QJsonObject registration;
};

struct GameAccess {
    QJsonObject permissions;
    // Every registered application has a row, even without a saved link.
    QMap<QString, NativeLink> native;
};

class Catalog {
    QList<Integration> sources;
public:
    explicit Catalog(QList<Integration> entries);
    const QList<Integration> &all() const { return sources; }
    const Integration *find(int id) const;
    const Integration *find(const QString &appId) const;
    QJsonObject lightingAccess(const QJsonObject &index) const;
    GameAccess gameAccess(const QJsonObject &index) const;
    std::optional<Report> parse(int appId, const QJsonObject &message, const QString &token,
                                qint64 now, qint64 &latest, const Report &previous = {},
                                int reloadThreshold = 0) const;
};
const Catalog &catalog();
QString linkKey(const QString &appId);
const Integration *registeredSource(const QJsonObject &link);
QJsonObject lightingAccess(const QJsonObject &index);
bool valid(const QJsonObject &link);
QByteArray configuration(int appId, const QJsonObject &link);
std::optional<Report> parse(int appId, const QJsonObject &message, const QString &token,
                            qint64 now, qint64 &latest, const Report &previous = {},
                            int reloadThreshold = 0);
}
