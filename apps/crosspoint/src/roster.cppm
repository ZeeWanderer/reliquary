module;
#include <QSet>
#include <QString>
#include <QVariantList>
#include <algorithm>

export module crosspoint.roster;

namespace crosspoint
{
// A real device keeps its place through disconnects. A temporary entry
// reserves only the position of that exact attachment, never its settings.
export QVariantList editorRoster(const QVariantList &previous, QVariantList current)
{
    QVariantList ordered;
    QSet<QString> placed;
    for (const auto &item : previous) {
        auto old = item.toMap();
        const auto id = old.value("uid").toString();
        if (placed.contains(id))
            continue;
        auto found = std::ranges::find_if(current, [&](const QVariant &row) {
            return row.toMap().value("uid") == id;
        });
        if (found == current.end() && old.value("provisional").toBool()) {
            const auto instance = old.value("instance").toString();
            found = std::ranges::find_if(current, [&](const QVariant &row) {
                const auto device = row.toMap();
                return !instance.isEmpty() && device.value("instance") == instance && device.value("verified").toBool();
            });
            if (found == current.end())
                continue;
        }
        if (found != current.end()) {
            // The same owner can already have a saved or detached row later
            // in the list. Use only the new attachment's complete record.
            placed.insert(found->toMap().value("uid").toString());
            ordered.append(*found);
            current.erase(found);
            continue;
        }
        old["online"] = false;
        if (!old.value("rememberedOnly").toBool())
            old["presence"] = "detached";
        for (const auto *field : {"endpoint", "inputDirectory", "usbPath", "instance", "verified",
                                  "route", "powerOnline", "battery", "charge", "batteryStatus", "discharging", "radioGeneration"})
            old.remove(field);
        ordered.append(old);
    }
    ordered.append(current);
    return ordered;
}
}
