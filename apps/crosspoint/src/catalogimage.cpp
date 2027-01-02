#include "catalogimage.h"
#include <QIcon>
#include <QQuickWindow>
#include <QSGImageNode>
#include <algorithm>
#include <mutex>
#include <stop_token>

import crosspoint.catalogart;
import reliquary.jobs;

namespace jobs = reliquary::jobs;
namespace art = crosspoint::art;

struct GamePictures::Icons {
    QString theme;
    std::once_flag once;
    QStringList folders;
};

GamePictures::GamePictures(QObject *parent) : QObject(parent)
{
    wake.setSingleShot(true);
    connect(&wake, &QTimer::timeout, this, &GamePictures::pump);
}

void GamePictures::reset(const QString &steamHome)
{
    steam = steamHome;
    clear();
}

void GamePictures::clear()
{
    cache.clear();
    icons.reset();
    emit invalidated();
}

void GamePictures::withdraw(CatalogImage *item)
{
    waiting.removeOne(item);
    if (running.remove(item)) {
        jobs::cancel(item, "crosspoint.catalog.image");
        if (!waiting.isEmpty()) wake.start(0);
    }
}

void GamePictures::pump()
{
    while (running.size() < 2 && !waiting.isEmpty()) {
        auto *item = waiting.takeFirst();
        const auto key = item->token;
        if (auto *hit = cache.object(key)) {
            item->show(*hit);
            continue;
        }
        // The selected poster is often the same size as the visible cell.
        if (std::ranges::any_of(running, [&](auto *active) { return active->token == key; })) {
            waiting.append(item);
            if (std::ranges::all_of(waiting, [&](auto *next) { return next->token == key; }))
                break;
            continue;
        }
        const auto id = item->entry.startsWith("Steam:") ? item->entry.sliced(6) : QString{};
        if (!icons) {
            icons = std::make_shared<Icons>();
            icons->theme = QIcon::themeName();
        }
        const auto priority = item->detail ? jobs::Priority::Foreground : jobs::Priority::Visible;
        if (!jobs::submit(item, "crosspoint.catalog.image", jobs::Lane::Io, priority,
              [this, item, key, home=steam, id, roots=icons, icon=item->icon, pixels=item->pixels,
               banner=item->backdrop](std::stop_token stop) {
            const bool named = !banner && !icon.isEmpty() && !icon.startsWith('/');
            if (named && !stop.stop_requested())
                std::call_once(roots->once, [&] { roots->folders = art::iconFolders(roots->theme); });
            auto result = art::read(home, id, icon, named ? roots->folders : QStringList{}, pixels, banner, stop);
            return [this, item, key, result] {
                if (item->owner != this || key != item->token || !running.remove(item)) return;
                cache.insert(key, new QImage(result), int(result.sizeInBytes()) + 2048);
                item->show(result);
                if (!waiting.isEmpty()) wake.start(0);
            };
        }, {.bytes=40 * 1024 * 1024})) {
            waiting.prepend(item);
            wake.start(50);
            return;
        }
        ++submitted;
        running.insert(item);
    }
}

CatalogImage::CatalogImage()
{
    setFlag(ItemHasContents);
    connect(this, &CatalogImage::sourceChanged, this, &CatalogImage::request);
    connect(this, &QQuickItem::visibleChanged, this, &CatalogImage::request);
}

CatalogImage::~CatalogImage()
{
    if (owner) owner->withdraw(this);
}

void CatalogImage::setCollection(QObject *value)
{
    if (owner == value) return;
    if (owner) {
        owner->withdraw(this);
        disconnect(owner, nullptr, this, nullptr);
    }
    owner = qobject_cast<GamePictures *>(value);
    if (owner)
        connect(owner, &GamePictures::invalidated, this, &CatalogImage::request);
    emit collectionChanged();
    request();
}

void CatalogImage::request()
{
    if (owner) owner->withdraw(this);
    token.clear();
    const bool steam = entry.startsWith("Steam:");
    if (!owner || owner->steam.isEmpty() || !isVisible() || pixels <= 0 || entry.isEmpty() ||
        (!steam && (backdrop || icon.isEmpty()))) {
        show({});
        return;
    }
    token = (backdrop ? "banner/" : "poster/") + QString::number(pixels) + '/' + entry;
    if (const auto *hit = owner->cache.object(token)) {
        show(*hit);
        return;
    }
    show({});
    if (detail) owner->waiting.prepend(this);
    else owner->waiting.append(this);
    if (!owner->wake.isActive()) owner->wake.start(0);
}

void CatalogImage::show(const QImage &result)
{
    if (image.cacheKey() == result.cacheKey()) return;
    const bool before = ready();
    image = result;
    upload = true;
    update();
    if (before != ready()) emit readyChanged();
}

QSGNode *CatalogImage::updatePaintNode(QSGNode *oldNode, UpdatePaintNodeData *)
{
    auto *node = static_cast<QSGImageNode *>(oldNode);
    if (image.isNull() || width() <= 0 || height() <= 0) {
        delete node;
        return nullptr;
    }
    if (!node || upload) {
        delete node;
        auto *texture = window()->createTextureFromImage(image);
        if (!texture) return nullptr;
        node = window()->createImageNode();
        node->setOwnsTexture(true);
        node->setTexture(texture);
        node->setFiltering(QSGTexture::Linear);
        upload = false;
    }
    QRectF target = boundingRect(), source = image.rect();
    if (backdrop) {
        source.setSize(target.size().scaled(image.size(), Qt::KeepAspectRatio));
        source.moveCenter(QRectF(image.rect()).center());
    } else {
        target.setSize(QSizeF(image.size()).scaled(target.size(), Qt::KeepAspectRatio));
        target.moveCenter(boundingRect().center());
    }
    node->setRect(target);
    node->setSourceRect(source);
    return node;
}
