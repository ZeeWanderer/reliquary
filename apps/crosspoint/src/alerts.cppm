module;
#include <QJsonObject>
#include <QString>
#include <QVariantMap>

export module crosspoint.alerts;

export namespace crosspoint
{
// Store only explicit opt-outs. The master switch never changes its children.
struct Alerts {
    bool desktop, dpi, battery, surround, equalizer;

    static Alerts read(const QJsonObject &index)
    {
        const auto options = index.value("alerts");
        const auto fields = options.toObject();
        const auto enabled = [&](const QString &key) {
            const auto value = fields.value(key);
            return value.isUndefined() || value.toBool();
        };
        return {(options.isUndefined() || options.isObject()) && enabled("desktop"),
                enabled("dpi"), enabled("battery"), enabled("surround"), enabled("equalizer")};
    }

    QVariantMap fields() const
    {
        return {{"desktop", desktop}, {"dpi", dpi}, {"battery", battery},
                {"surround", surround}, {"equalizer", equalizer}};
    }

    static bool store(QJsonObject &index, const QString &key, bool enabled)
    {
        const auto options = read(index).fields();
        if (!options.contains(key) || options.value(key).toBool() == enabled)
            return false;
        auto fields = index.value("alerts").toObject();
        if (enabled)
            fields.remove(key);
        else
            fields[key] = false;
        if (fields.isEmpty())
            index.remove("alerts");
        else
            index["alerts"] = fields;
        return true;
    }
};
}
