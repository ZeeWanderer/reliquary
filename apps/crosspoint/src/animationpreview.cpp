module;
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QUuid>
#include <utility>

module crosspoint.animationpreview;
import crosspoint.effects;

namespace crosspoint
{
QByteArray AnimationPreview::pack(const QVariantMap &draft, const Lighting &lighting, int first, qint64 start)
{
    // Only the visible paint goes over the bus. A palette can also contain
    // game commands and ownership information unrelated to playback.
    QJsonObject fixed;
    for (const auto &key : lamps())
        if (lighting.painted.contains(key.zone))
            fixed[QString::fromLatin1(key.name)] = QString::fromLatin1("#" + lighting.rest.value(key.zone).toHex());
    return QJsonDocument(QJsonObject{{"pattern", QJsonObject::fromVariantMap(draft)}, {"first", first},
                                     {"start", start}, {"fixed", fixed}}).toJson(QJsonDocument::Compact);
}

std::optional<AnimationPreview::Clip> AnimationPreview::compile(const QByteArray &data, int brightness, qint64 now)
{
    if (data.isEmpty() || data.size() > maxBytes || brightness <= 0 || brightness > 100)
        return {};
    const auto message = QJsonDocument::fromJson(data).object();
    const qint64 start = message["start"].toInteger(-1);
    if (message.size() != 4 || start < 0 || start > now || now - start > 3000 || !message["fixed"].isObject())
        return {};
    const auto fixed = message["fixed"].toObject();
    auto sequence = Keyframes::parse(message["pattern"].toObject(), brightness, message["first"].toInt(-1));
    if (!sequence)
        return {};
    Frame rest;
    QSet<int> masked;
    for (const auto &key : lamps()) {
        const auto it = fixed.find(QString::fromLatin1(key.name));
        if (it == fixed.end())
            continue;
        const auto hex = it.value().toString().toLatin1();
        const auto digits = hex.mid(1);
        auto color = QByteArray::fromHex(digits);
        if (!hex.startsWith('#') || color.size() != 3 || color.toHex() != digits)
            return {};
        for (auto &channel : color)
            channel = char((quint8(channel) * brightness + 50) / 100);
        rest.insert(key.zone, color);
        masked.insert(key.zone);
    }
    if (masked.size() != fixed.size())
        return {};
    const bool moving = sequence->applyPaint(rest, masked);
    return Clip{std::move(*sequence), start, moving};
}

bool AnimationPreview::allow(bool eligible)
{
    if (eligible == available())
        return false;
    if (eligible) {
        epoch = QUuid::createUuid().toString(QUuid::WithoutBraces);
    } else {
        epoch.clear();
        stop(run);
    }
    return true;
}

bool AnimationPreview::request(const QString &ticket, const QString &id)
{
    if (!available() || ticket != epoch || id.isEmpty() || id == run)
        return false;
    stop(run);
    run = id;
    return true;
}

bool AnimationPreview::install(const QString &ticket, const QString &id, Clip prepared)
{
    if (!available() || ticket != epoch || run.isEmpty() || id != run || playing())
        return false;
    clip.emplace(std::move(prepared));
    return true;
}

bool AnimationPreview::stop(const QString &id)
{
    if (run.isEmpty() || id != run)
        return false;
    run.clear();
    clip.reset();
    shown = false;
    return true;
}

bool AnimationPreview::acknowledge(const QString &id)
{
    if (!playing() || id != run || shown)
        return false;
    shown = true;
    return true;
}

QString AnimationPreview::sample(Frame &frame, qint64 now, qint64 &due) const
{
    if (!playing())
        return {};
    const auto elapsed = now - clip->start;
    clip->frames.paint(frame, elapsed);
    due = clip->moving ? now + clip->frames.delay(elapsed) : 0;
    return run;
}
}
