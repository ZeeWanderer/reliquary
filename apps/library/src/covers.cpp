module;
#include <QQuickAsyncImageProvider>
#include <QCache>
#include <QMutex>
#include <QScopeGuard>
#include <QThreadPool>

#include <QBuffer>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QImageReader>
#include <QImageWriter>
#include <QQuickTextureFactory>
#include <QRegularExpression>
#include <QSaveFile>
#include <algorithm>
#include <atomic>
#include <memory>
#include <utility>

module library.covers;
import library.catalog;
import library.epub;
import reliquary.jobs;

class CoverResponse final : public QQuickImageResponse {
public:
    // Qt keeps even cancelled responses alive until finished().
    void cancel() override { cancelled = true; }
    QQuickTextureFactory *textureFactory() const override
    {
        return QQuickTextureFactory::textureFactoryForImage(image);
    }
    void deliver(const QImage &result)
    {
        image = result;
        emit finished();
    }
    std::atomic_bool cancelled = false;
private:
    QImage image;
};

namespace {
QImage missing()
{
    QImage image(1, 1, QImage::Format_ARGB32);
    image.fill(Qt::transparent);
    return image;
}

QByteArray readSource(const QString &source)
{
    if (source.isEmpty() || QFileInfo(source).canonicalFilePath() != source)
        return {};
    if (source.endsWith(".epub")) {
        try {
            return readEpub(source, true).cover;
        } catch (const std::exception &) {
            return {};
        }
    }
    QFile file(source);
    constexpr qint64 limit = 32 * 1024 * 1024;
    if (!file.open(QIODevice::ReadOnly)) return {};
    const auto size = file.size();
    if (size < 0 || size > limit) return {};
    const auto bytes = file.read(size + 1);
    return bytes.size() == size ? bytes : QByteArray{};
}

// Inspect the header before admitting an expansion. Qt's codec limit also
// guards against formats that need a larger intermediate than estimated.
struct Input {
    QByteArray bytes;
    QSize native;
    qsizetype cost = 0;
};

Input inspect(QByteArray bytes, bool preview)
{
    if (bytes.isEmpty()) return {};
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer,preview ? "png" : QByteArray{});
    reader.setAutoDetectImageFormat(!preview);
    const auto size = reader.size();
    const qint64 pixels = qint64(size.width()) * size.height();
    if (size.isEmpty() || pixels > 64000000) return {};
    return {std::move(bytes),size,pixels * 4};
}

QImage decode(Input input, QSize box, bool preview)
{
    QBuffer buffer(&input.bytes);
    buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer,preview ? "png" : QByteArray{});
    reader.setAutoDetectImageFormat(!preview);
    if (preview) return reader.read();
    reader.setAutoTransform(true);
    if (reader.transformation().testFlag(QImageIOHandler::TransformationRotate90))
        box.transpose();
    reader.setScaledSize(input.native.scaled(box,Qt::KeepAspectRatio));
    return reader.read();
}

// Only touch our own versioned previews. A missing, read-only or redirected
// cache must never prevent loading a book or redirect writes out of the library.
bool safeDirectory(const QString &path, bool create)
{
    const auto root = QFileInfo(path).dir().absolutePath();
    for (const auto &part : {root, path}) {
        const QFileInfo info(part);
        if (info.isSymLink())
            return false;
        if (!info.exists() && create)
            QDir().mkdir(part);
        if (QDir(part).canonicalPath() != part)
            return false;
    }
    return true;
}

constexpr qint64 previewBudget = 256 * 1024 * 1024;

qint64 trim(const QString &path, const std::atomic_bool &stop)
{
    if (stop || !safeDirectory(path, false))
        return 0;
    // Include the old width-only thumbnails in the same eviction budget.
    static const QRegularExpression pattern("^[a-f0-9]{64}-[0-9]{1,3}(?:x[0-9]{1,3})?\\.png$");
    qint64 bytes = 0;
    auto entries = QDir(path).entryInfoList({"*.png"}, QDir::Files | QDir::NoSymLinks, QDir::Unsorted);
    entries.removeIf([&](const QFileInfo &file) {
        if (!pattern.match(file.fileName()).hasMatch()) return true;
        bytes += file.size();
        return false;
    });
    // Only read timestamps and sort when the cache actually needs eviction.
    if (stop || bytes <= previewBudget) return bytes;
    std::sort(entries.begin(), entries.end(), [](const QFileInfo &a, const QFileInfo &b) {
        return a.lastModified(QTimeZone::UTC) > b.lastModified(QTimeZone::UTC);
    });
    bytes = 0;
    for (const auto &file : entries) {
        if (stop) break;
        if (bytes + file.size() <= previewBudget || !QFile::remove(file.absoluteFilePath()))
            bytes += file.size();
    }
    return bytes;
}

Input preview(const QString &directory, const QString &key, const QSize &box)
{
    if (!safeDirectory(directory, false))
        return {};
    const QFileInfo file(directory + '/' + key + ".png");
    if (file.isSymLink() || !file.isFile() || file.size() > 3 * 1024 * 1024)
        return {};
    QFile bytes(file.filePath());
    if (!bytes.open(QIODevice::ReadOnly) || bytes.peek(8) != QByteArrayLiteral("\x89PNG\r\n\x1a\n"))
        return {};
    auto input = inspect(bytes.read(file.size()),true);
    if (input.native.width() > box.width() || input.native.height() > box.height())
        return {};
    return input;
}

// The provider can receive requests on multiple Qt threads. One short,
// nonblocking sequence owns the products, queues and LRU. Neither disk work
// nor Taskflow decoding occupies it, including when all readers are stuck.
struct Service {
    QThreadPool coordinator, reads, writes;
    std::atomic_int outstanding = 0;
    Service()
    {
        coordinator.setMaxThreadCount(1);
        reads.setMaxThreadCount(3);
        writes.setMaxThreadCount(1);
    }

    template<typename Task>
    auto track(Task task)
    {
        ++outstanding;
        return [this,task=std::move(task)]() mutable {
            const auto done = qScopeGuard([this] {
                if (--outstanding == 0) outstanding.notify_all();
            });
            task();
        };
    }

    void drain()
    {
        while (const auto count = outstanding.load())
            outstanding.wait(count);
    }
};

Service &service()
{
    static Service pool;
    return pool;
}

struct Product {
    QString key, path, directory;
    QSize box;
    std::atomic_bool stopped = false;
    QElapsedTimer elapsed;
    Input input;
    bool preview = false;
};
using Flight = std::shared_ptr<Product>;

struct Request {
    QList<CoverResponse *> clients;
    Flight flight;
    quint64 order = 0;
    bool subscribed() const
    {
        return std::ranges::any_of(clients,[](auto *client) { return !client->cancelled.load(); });
    }
    void deliver(const QImage &image)
    {
        for (auto *client : clients)
            client->deliver(client->cancelled ? QImage{} : image);
    }
};

qint64 persist(const QString &cache, const QString &key, const QImage &image, const std::atomic_bool &stop)
{
    if (stop || !safeDirectory(cache,true)) return 0;
    const QString path = cache + '/' + key + ".png";
    if (QFileInfo(path).isSymLink()) return 0;
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) return 0;
    QImageWriter encoder(&file,"png");
    encoder.setCompression(10);
    if (!encoder.write(image) || stop) return 0;
    const auto bytes = file.pos();
    return file.commit() ? bytes : 0;
}
}

struct Covers::State : std::enable_shared_from_this<State> {
    Sources sources;
    QSet<QString> visible, ahead;
    QString suffix;
    QElapsedTimer motion;
    int lastRow = 0, lastColumns = 0;
    double rowsPerSecond = 0;
    QList<qint64> latency;
    QHash<QString,Request> pending;
    QHash<std::pair<QString,QString>,QList<Flight>> extracting;
    QCache<QString,QImage> images{64 * 1024 * 1024};
    std::atomic_bool detached = false;
    int active = 0;
    quint64 serial = 0;
    qsizetype expanding = 0;
    QList<Flight> ready;
    QStringList writes;
    std::shared_ptr<std::atomic_bool> writing;
    bool sweep = false;
    qint64 previewBytes = 0;
    QString writingKey;
    Stats counters;
    QMutex statsLock;
    Stats snapshot;

    template<typename Task>
    void post(Task task)
    {
        service().coordinator.start(service().track([self=shared_from_this(),task=std::move(task)]() mutable {
            task(*self);
            self->pump();
            self->maintain();
            self->counters.bytes = self->images.totalCost();
            self->counters.active = self->active;
            self->counters.queued = self->pending.size();
            self->counters.writes = self->writes.size();
            QMutexLocker lock(&self->statsLock);
            self->snapshot = self->counters;
        }));
    }

    void reset()
    {
        visible.clear();
        ahead.clear();
        for (auto &request : pending) {
            if (request.flight) request.flight->stopped = true;
            request.deliver(missing());
        }
        pending.clear();
        images.clear();
        writes.clear();
        if (writing) *writing = true;
        sweep = false;
        previewBytes = 0;
        motion.invalidate();
        latency.clear();
    }

    void install(Sources next)
    {
        if (sources.directory != next.directory) {
            reset();
            sweep = !next.directory.isEmpty();
        } else {
            // A new cover revision can reuse the same source path. Revoke
            // stale work and side effects without disturbing unrelated tiles.
            const auto stale = [&](const QString &key) {
                const auto id = key.section('-',0,0);
                const auto path = next.paths.value(id);
                return path.isEmpty() || sources.paths.value(id) != path;
            };
            for (auto it = pending.begin(); it != pending.end();) {
                if (!stale(it.key())) {
                    ++it;
                    continue;
                }
                if (it->flight) it->flight->stopped = true;
                it->deliver(missing());
                it = pending.erase(it);
            }
            for (const auto &key : images.keys())
                if (stale(key)) images.remove(key);
            writes.removeIf(stale);
            if (writing && !writingKey.isEmpty() && stale(writingKey)) *writing = true;
        }
        sources = std::move(next);
    }

    // Measure actual row crossings, including keyboard and wheel animation.
    // Use the recent 95th percentile from admission to fitted image. A slow
    // mount can extend lookahead by one row, never consume all three slots.
    int horizon(int columns, int firstRow)
    {
        if (columns <= 0) return 64;
        if (!motion.isValid() || columns != lastColumns || motion.elapsed() > 400) {
            rowsPerSecond = 0;
            motion.start();
        } else if (firstRow != lastRow) {
            const auto speed = 1000.0 * std::abs(firstRow-lastRow) / std::max<qint64>(1,motion.restart());
            rowsPerSecond = (rowsPerSecond + speed) / 2;
        }
        lastRow = firstRow;
        lastColumns = columns;
        auto samples = latency;
        std::sort(samples.begin(),samples.end());
        const auto p95 = samples.isEmpty() ? 80 : samples.at((samples.size()-1)*95/100);
        const bool constrained = images.totalCost() > images.maxCost()*7/8;
        const int rows = !constrained && rowsPerSecond * p95 > 1000 ? 2 : 1;
        return std::min(64,columns * rows);
    }

    void request(const QString &key, CoverResponse *client)
    {
        if (detached) {
            if (client) client->deliver({});
            return;
        }
        if (const auto *image = images.object(key)) {
            if (client) {
                ++counters.memory;
                client->deliver(*image);
            }
            return;
        }
        auto &entry = pending[key];
        if (!entry.order) entry.order = ++serial;
        if (client) entry.clients.append(client);
    }

    int priority(const QString &key, const Request &entry) const
    {
        if (visible.contains(key)) return 0;
        if (!entry.clients.isEmpty()) return key.endsWith(suffix) ? 1 : 0;
        return 2;
    }

    // All queued work is re-ranked on a direction or viewport change.
    // Keep one slot free for a jump or a detail request during prefetch.
    void pump()
    {
        for (auto it = pending.begin(); it != pending.end();) {
            if (detached || (!it->subscribed() && !visible.contains(it.key()) && !ahead.contains(it.key()))) {
                if (it->flight) it->flight->stopped = true;
                it->deliver({});
                it = pending.erase(it);
            } else ++it;
        }
        admitDecodes();
        while (active < 3 && !pending.isEmpty()) {
            auto best = pending.end();
            int rank = 3;
            for (auto it = pending.begin(); it != pending.end(); ++it) {
                if (it->flight) continue;
                const int score = priority(it.key(),*it);
                if (score < rank || (score == rank && it->order < best->order)) {
                    best = it;
                    rank = score;
                }
            }
            if (best == pending.end() || (rank && active >= 2)) return;
            const auto key = best.key();
            const auto path = sources.paths.value(key.section('-',0,0));
            const auto dimensions = key.section('-',1);
            const QSize box(dimensions.section('x',0,0).toInt(),dimensions.section('x',1).toInt());
            if (path.isEmpty() || box.isEmpty() || box.width() > 600 || box.height() > 820 ||
                dimensions != QString::number(box.width()) + 'x' + QString::number(box.height())) {
                best->deliver(missing());
                pending.erase(best);
                continue;
            }
            auto flight = std::make_shared<Product>();
            flight->elapsed.start();
            flight->key = key;
            flight->path = path;
            flight->directory = sources.directory;
            flight->box = box;
            best->flight = flight;
            ++active;
            if (flight->directory.isEmpty()) {
                extract(flight);
                continue;
            }
            service().reads.start(service().track([self=shared_from_this(),flight] {
                auto input = flight->stopped ? Input{} : preview(flight->directory,flight->key,flight->box);
                self->post([flight,input=std::move(input)](State &state) mutable {
                    if (input.bytes.isEmpty()) state.extract(flight);
                    else state.enqueue(flight,std::move(input),true);
                });
            }));
        }
    }

    void extract(const Flight &flight)
    {
        if (flight->stopped || detached) return finish(flight,{});
        // Concurrent shelf and detail requests share a validated source
        // read while their exact pixel products remain independent.
        const auto identity = std::pair{flight->path,flight->key.section('-',0,0)};
        auto &group = extracting[identity];
        group.append(flight);
        if (group.size() > 1) return;
        service().reads.start(service().track([self=shared_from_this(),identity] {
            const auto input = self->detached ? Input{} : inspect(readSource(identity.first),false);
            self->post([identity,input](State &state) {
                const auto group = state.extracting.take(identity);
                for (const auto &item : group) state.enqueue(item,input,false);
            });
        }));
    }

    void enqueue(const Flight &flight, Input input, bool preview)
    {
        if (input.bytes.isEmpty() || flight->stopped || detached)
            return finish(flight,{});
        flight->input = std::move(input);
        flight->preview = preview;
        ready.append(flight);
    }

    void admitDecodes()
    {
        constexpr qsizetype budget = 256 * 1024 * 1024;
        for (auto it = ready.begin(); it != ready.end();) {
            const auto flight = *it;
            if (flight->stopped || detached) {
                it = ready.erase(it);
                finish(flight,{});
                continue;
            }
            const auto cost = flight->input.cost;
            if (cost + expanding > budget) {
                ++it;
                continue;
            }
            it = ready.erase(it);
            expanding += cost;
            reliquary::jobs::compute("library.cover.fit",service().track([self=shared_from_this(),flight,cost] {
                const auto image = flight->stopped ? QImage{} :
                    decode(std::move(flight->input),flight->box,flight->preview);
                self->post([flight,image,cost](State &state) {
                    state.expanding -= cost;
                    if (flight->preview && image.isNull()) state.extract(flight);
                    else state.finish(flight,image);
                });
            }));
        }
    }

    void finish(const Flight &flight, const QImage &image)
    {
        --active;
        if (flight->stopped) return;
        const auto &key = flight->key;
        auto entry = pending.take(key);
        if (detached || (!entry.subscribed() && !visible.contains(key) && !ahead.contains(key))) {
            entry.deliver({});
            return;
        }
        if (!image.isNull()) {
            if (latency.size() == 32) latency.removeFirst();
            latency.append(flight->elapsed.elapsed());
            if (flight->preview) ++counters.disk;
            else ++counters.decoded;
            if (entry.clients.isEmpty()) ++counters.warmed;
            images.insert(key,new QImage(image),image.sizeInBytes());
            if (!flight->preview && !sources.directory.isEmpty() && writes.size() < 32)
                writes.append(key);
        }
        // Transient read errors must not poison future requests.
        entry.deliver(image.isNull() ? missing() : image);
    }

    void maintain()
    {
        // Queue keys only. A single optional writer can pin one fitted image.
        if (writing || detached || sources.directory.isEmpty()) return;
        while (!writes.isEmpty() || sweep) {
            const auto key = sweep ? QString{} : writes.takeFirst();
            if (key.isEmpty()) sweep = false;
            const auto *cached = key.isEmpty() ? nullptr : images.object(key);
            if (!key.isEmpty() && !cached) continue;
            writingKey = key;
            writing = std::make_shared<std::atomic_bool>(false);
            service().writes.start(service().track([self=shared_from_this(),key,cache=sources.directory,
                                                    stop=writing,image=cached ? *cached : QImage{}] {
                qint64 bytes = 0;
                if (!*stop && !self->detached)
                    bytes = key.isEmpty() ? trim(cache,*stop) : persist(cache,key,image,*stop);
                self->post([bytes](State &state) {
                    if (!*state.writing) {
                        if (state.writingKey.isEmpty()) state.previewBytes = bytes;
                        else if (bytes > 0) {
                            state.previewBytes += bytes;
                            // Allow a short burst at the limit. Sweeping on
                            // every write would be as expensive as a miss.
                            const bool periodic = ++state.counters.written % 128 == 0;
                            state.sweep |= periodic || state.previewBytes > previewBudget + 4 * 1024 * 1024;
                        }
                    }
                    state.writing.reset();
                    state.writingKey.clear();
                });
            }));
            return;
        }
    }
};

Covers::Covers() : state(std::make_shared<State>()) {}

Covers::~Covers()
{
    state->detached = true;
    state->post([](State &state) { state.reset(); });
}

void Covers::waitForDone()
{
    service().drain();
}

Covers::Stats Covers::stats() const
{
    QMutexLocker lock(&state->statsLock);
    return state->snapshot;
}

Covers::Sources Covers::prepareSources(const QString &folder, const QList<Book> &books)
{
    Sources result;
    result.paths.reserve(books.size());
    for (const auto &book : books) {
        if (!book.coverKey.isEmpty())
            result.paths.insert(book.coverKey,book.coverPath.isEmpty() ? book.path : book.coverPath);
    }
    const auto base = QDir(folder).canonicalPath();
    if (!base.isEmpty()) result.directory = base + "/cache/covers-v1";
    return result;
}

void Covers::install(Sources sources)
{
    state->post([sources=std::move(sources)](State &state) mutable {
        state.install(std::move(sources));
    });
}

QQuickImageResponse *Covers::requestImageResponse(const QString &id, const QSize &)
{
    auto *response = new CoverResponse;
    state->post([id,response](State &state) { state.request(id,response); });
    return response;
}

void Covers::viewport(QStringList visible, QStringList ahead, QSize box, int columns, int firstRow)
{
    state->post([visible=std::move(visible),ahead=std::move(ahead),box,columns,firstRow](State &state) {
        state.visible.clear();
        state.ahead.clear();
        state.suffix = '-' + QString::number(box.width()) + 'x' + QString::number(box.height());
        for (const auto &id : visible) {
            if (!state.sources.paths.contains(id)) continue;
            const auto key = id + state.suffix;
            state.visible.insert(key);
            state.images.object(key); // Keep visible products hot during prefetch.
        }
        const auto limit = state.horizon(columns,firstRow);
        for (const auto &id : ahead) {
            if (state.ahead.size() >= limit) break;
            if (!state.sources.paths.contains(id)) continue;
            const auto key = id + state.suffix;
            state.ahead.insert(key);
            state.request(key,nullptr);
        }
    });
}
