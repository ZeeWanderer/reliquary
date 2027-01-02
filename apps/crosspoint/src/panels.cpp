module;
#include <QFile>
#include <QJsonObject>
#include <QMap>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <cerrno>
#include <functional>
#include <optional>
#include <mutex>
#include <memory>
#include <sys/stat.h>

module crosspoint.profiles;
import crosspoint.voice;
import crosspoint.mousebuttons;
import crosspoint.assignments;
import crosspoint.typing;

namespace crosspoint
{
namespace
{
struct Panel {
    int page;
    const char *id;
    const char *label;
    bool routable;
};
constexpr Panel panels[] = {
    {0, "lighting", "Lighting", true}, {0, "gameMode", "Game Mode", true}, {0, "assignments", "Assignments", false},
    {1, "sensitivity", "Sensitivity", true}, {1, "rate", "Report rate", true}, {1, "buttons", "Buttons", false},
    {2, "surround", "Surround", true}, {2, "eq", "Equalizer", true}, {2, "voice", "Voice", true}
};

const Panel *findPanel(const QString &id)
{
    for (const auto &panel : panels)
        if (id == panel.id)
            return &panel;
    return nullptr;
}
}

QVariantList profilePanels(std::optional<int> page)
{
    QVariantList result;
    for (const auto &panel : panels)
        if (!page || panel.page == *page)
            result.append(QVariantMap{{"id", panel.id}, {"label", panel.label}});
    return result;
}

bool routingPanel(const QString &id)
{
    const auto *panel = findPanel(id);
    return panel && panel->routable;
}

int panelPage(const QString &id)
{
    const auto *panel = findPanel(id);
    return panel ? panel->page : -1;
}

QStringList routingPanels(int page)
{
    QStringList result;
    for (const auto &panel : panels)
        if (panel.routable && (page < 0 || panel.page == page))
            result.append(panel.id);
    return result;
}

bool setPanelOwner(QJsonObject &index, const QString &unit, const QString &panel, const QString &profile)
{
    if (unit.isEmpty() || unit.contains('/') || panel.isEmpty() || panel.contains('/'))
        return false;
    const auto saved = index.value("locks");
    if (!saved.isUndefined() && !saved.isObject())
        return false;
    auto locks = saved.toObject();
    const auto key = unit + "/" + panel;
    if (profile.isEmpty()) {
        // Recovery must work even if the source or its panel is no longer available.
        if (!locks.contains(key))
            return false;
        locks.remove(key);
    } else {
        if (locks.contains(key) || profile == "Defaults" ||
            (profile != "Desktop" && !index.value("games").toObject().contains(profile)) ||
            !findPanel(panel))
            return false;
        locks.insert(key, profile);
    }
    if (locks.isEmpty())
        index.remove("locks");
    else
        index.insert("locks", locks);
    return true;
}

// Game commands and telemetry still belong to the game. Output permissions
// and physical mixer controls never enter a profile.
QString panelFor(const QString &field)
{
    if (field == actions::shiftField(true) || mousebuttons::binding(field))
        return "buttons";
    if (field == actions::shiftField(false) || field.startsWith("assign:") || field.startsWith("layer:"))
        return "assignments";
    if (field.startsWith("block:"))
        return "gameMode";
    if (field == "dpi")
        return "sensitivity";
    if (field == "rate")
        return "rate";
    static const QStringList eq{"eq80", "eq240", "eq750", "eq2200", "eq6600"};
    static const QStringList surround{"spatial", "stereoStage", "surroundRoom", "level", "trimFL", "trimFR", "trimFC", "trimLFE",
                                      "trimRL", "trimRR", "trimSL", "trimSR"};
    static const QStringList lighting{"syncLighting", "brightness", "baseColor", "pattern", "period", "saturation", "reverse", "waveDirection", "stars",
                                      "skyColor", "starColor", "starPeriod", "rippleColor", "ripplePeriod", "sampler", "screenBoost", "screenSmooth",
                                      "patternColor", "typing"};
    if (eq.contains(field))
        return "eq";
    if (surround.contains(field))
        return "surround";
    if (field.startsWith("voice") && voice::defaults().contains(field))
        return "voice";
    if (field.startsWith("g:") || field.startsWith("k:") || field.startsWith("viz") || typing::setting(field) || lighting.contains(field))
        return "lighting";
    return {};
}

QString panelKey(const QString &key)
{
    const auto slash = key.indexOf('/');
    if (slash <= 0)
        return {};
    const auto panel = panelFor(key.sliced(slash + 1));
    return panel.isEmpty() ? QString{} : key.first(slash + 1) + panel;
}

QString editOwner(const QJsonObject &index, const QString &profile, const QString &key)
{
    if (profile == "Defaults")
        return profile;
    const auto locks = index.value("locks").toObject();
    return locks.isEmpty() ? profile : locks.value(panelKey(key)).toString(profile);
}

void reassignLocks(QJsonObject &index, const QString &from, const QString &to)
{
    // A rename keeps an explicit grant. A removed profile cannot pass it
    // to a future application with the same title.
    auto plans = index.value("profileOutputs").toObject();
    if (plans.contains(from)) {
        const auto devices = plans.take(from);
        if (!to.isEmpty()) plans.insert(to, devices);
        if (plans.isEmpty()) index.remove("profileOutputs");
        else index.insert("profileOutputs", plans);
        if (to.isEmpty() && index.contains("visualizers")) {
            const auto remaining = keyboardSettings(index);
            auto playback = index.value("visualizers").toObject();
            for (const auto &id : devices.toObject().keys())
                if (!remaining.contains(id)) playback.remove(id);
            if (playback.isEmpty()) index.remove("visualizers");
            else index.insert("visualizers", playback);
        }
    }
    auto locks = index.value("locks").toObject();
    for (const auto &key : locks.keys()) {
        if (locks.value(key) != from)
            continue;
        if (to.isEmpty())
            locks.remove(key);
        else
            locks.insert(key, to);
    }
    if (locks.isEmpty())
        index.remove("locks");
    else
        index["locks"] = locks;
}

// Overlay each panel from its source's sparse edits, before inheritance.
// Missing fields must fall back to Defaults even if the target stores a value.
// Group by owner to read any given profile at most once per update.
std::optional<QJsonObject> resolvePanels(const QJsonObject &index, const QString &profile,
                                         QJsonObject local, const QString &unit, const ProfileReader &read)
{
    const auto locks = index.value("locks").toObject();
    if (profile == "Defaults" || locks.isEmpty())
        return local;
    QMap<QString, QStringList> sources;
    for (auto it = locks.begin(); it != locks.end(); ++it) {
        if (!unit.isEmpty() && !it.key().startsWith(unit + "/"))
            continue;
        const auto owner = it.value().toString();
        if (owner.isEmpty() || (owner != "Desktop" && !index.value("games").toObject().contains(owner)))
            return std::nullopt;
        if (owner != profile)
            sources[owner].append(it.key());
    }
    for (auto it = sources.cbegin(); it != sources.cend(); ++it) {
        const auto source = read(it.key());
        if (!source)
            return std::nullopt;
        for (const auto &key : local.keys())
            if (it.value().contains(panelKey(key)))
                local.remove(key);
        for (auto field = source->begin(); field != source->end(); ++field)
            if (it.value().contains(panelKey(field.key())))
                local.insert(field.key(), field.value());
    }
    return local;
}

namespace {
struct LayerSources {
    QString directory, profile;
    QJsonObject approved;
    QMap<QString, std::optional<QJsonObject>> sources;

    LayerSources(QString path, QString selected, QJsonObject index)
        : directory(std::move(path)), profile(std::move(selected)), approved(std::move(index)) {}

    void load(const QString &onlyUnit = {})
    {
        // A directory exchange can fall between opening Defaults and a
        // shared panel owner. Accept one directory or retry the whole set.
        const auto path = QFile::encodeName(directory + "/profiles");
        const auto generation = [&]() -> std::optional<QPair<dev_t, ino_t>> {
            struct stat state{};
            if (::stat(path, &state) != 0) {
                if (errno != ENOENT)
                    return std::nullopt;
                return QPair<dev_t, ino_t>{};
            }
            return QPair{state.st_dev, state.st_ino};
        };
        QSet<QString> names{"Defaults", profile};
        const auto locks = approved.value("locks").toObject();
        const auto games = approved.value("games").toObject();
        for (auto it = locks.begin(); it != locks.end(); ++it) {
            if (!onlyUnit.isEmpty() && !it.key().startsWith(onlyUnit + "/"))
                continue;
            const auto name = it.value().toString();
            if (name == "Desktop" || games.contains(name))
                names.insert(name);
        }
        auto start = generation();
        for (int attempt = 0; attempt < 2 && start; ++attempt) {
            for (const auto &name : names)
                sources.insert(name, readOverrides(directory, name, approved));
            const auto end = generation();
            if (start == end)
                return;
            sources.clear();
            start = end;
        }
    }

    std::optional<ProfileLayers> resolve(const QString &unit) const
    {
        const auto base = sources.value("Defaults");
        auto local = sources.value(profile);
        if (!base || !local)
            return std::nullopt;
        auto active = resolvePanels(approved, profile, std::move(*local), unit,
                                    [this](const QString &name) { return sources.value(name); });
        if (!active)
            return std::nullopt;
        return ProfileLayers{*base, std::move(*active)};
    }
};

} // namespace

struct ProfileSnapshot::Data final : LayerSources {
    using LayerSources::LayerSources;
    std::once_flag loaded;
};

ProfileSnapshot::ProfileSnapshot(QString directory, QString profile, QJsonObject approved)
    : data(std::make_shared<Data>(std::move(directory), std::move(profile), std::move(approved))) {}

const QString &ProfileSnapshot::name() const { return data->profile; }
const QJsonObject &ProfileSnapshot::index() const { return data->approved; }

std::optional<ProfileLayers> ProfileSnapshot::layers(const QString &unit) const
{
    std::call_once(data->loaded, [&] { data->load(); });
    return data->resolve(unit);
}

std::optional<ProfileLayers> readProfileLayers(const QString &directory, const QString &profile,
                                              const QJsonObject &index, const QString &unit)
{
    LayerSources input(directory, profile, index);
    input.load(unit);
    return input.resolve(unit);
}
} // namespace crosspoint
