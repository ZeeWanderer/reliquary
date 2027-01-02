module;

#include <QFileInfo>
#include <QFile>
#include <QImage>
#include <QObject>
#include <QProcess>
#include <QSize>
#include <QStringList>
#include <QVariantList>
#include <atomic>
#include <functional>
#include <memory>
#include <stop_token>

export module library.rendering;
import library.epub;

export inline bool pageDocument(const QString &path)
{
    return path.endsWith(".cbz",Qt::CaseInsensitive) || path.endsWith(".pdf",Qt::CaseInsensitive);
}

export inline QString readerWindowFor(const QString &path)
{
    return pageDocument(path) ? "DocumentWindow" : "ReaderWindow";
}

export struct PageLayout {
    QSize size{500,694};
    int font = 19;
    // Sampling density changes the cached pictures, never text locations.
    qreal pixelsPerUnit = 1;
    bool fixed = false;
    bool pageOnly = false; // PDF or CBZ. Fixed EPUB still has a spine and text anchors.
    bool sameFlow(const PageLayout &other) const
    {
        return size == other.size && font == other.font && fixed == other.fixed && pageOnly == other.pageOnly;
    }
    bool operator==(const PageLayout &) const = default;
};

// Reflowable books use text anchors. A printed page number is meaningful
// only for the exact bytes of a fixed-page edition.
export struct ReadingIndex {
    int pageCount = 0;
    QString edition;
    QHash<int,QString> labels;
    int count() const { return pageCount ? pageCount : int(pages.size()); }
    QString text;
    QList<int> starts;
    QList<int> spinePages; // First page of each EPUB spine document, one-based
    QStringList pages;
    QVariantList contents;
    QString location(int page, int offset = 0) const;
    int pageAt(const QString &location, QString *resolvedCursor = nullptr, bool verify = false) const;
    int pageFor(int offset) const;
    QStringView sectionText(int section) const;
    QVariantList search(const QString &query, std::stop_token stop = {}) const;
    void finish(const std::atomic_bool &stop);
};

// Owned and called only by the document's render thread. An interrupted
// exchange invalidates the connection, including any buffered output.
export struct PrintedText {
    QString text;
    QList<QRectF> boxes;
    bool canCopy = false;
};

export class ReaderProcess final {
public:
    explicit ReaderProcess(const QString &path);
    ~ReaderProcess();
    bool running() const;
    ReadingIndex index(PageLayout layout, const QStringList &spine, const std::atomic_bool &stop,
                       int *chapterBase = nullptr);
    QImage paint(PageLayout layout, int page, QSize raster, const std::atomic_bool &stop, QRectF region = {});
    PrintedText text(int page, const std::atomic_bool &stop);
    QVariantList links(int page, const std::atomic_bool &stop);

private:
    void shutdown();
    QProcess process;
};

// One document, one renderer thread. Page requests on a warm layout reuse
// the open book. All process I/O and destruction happen on that same thread.
export class ReaderRenderer final : public QObject {
public:
    using Pages = QHash<int,QImage>;
    using Preview = std::function<void(int,const Pages &)>;

    static ReaderRenderer *create();
    ~ReaderRenderer() override;
    ReadingIndex open(const QString &path, PageLayout layout,
                      const QStringList &spine, const std::atomic_bool &stop,
                      const QString &location, const Preview &preview);
    Pages paint(const QList<int> &numbers, PageLayout layout, const std::atomic_bool &stop);
    QVariantList links(int page, const std::atomic_bool &stop);
    QImage detail(int page, QRectF region, QSize pixels, const std::atomic_bool &stop);
    ReaderRenderer() = default;
private:
    ReaderProcess &connection();
    std::unique_ptr<ReaderProcess> stream;
    QFileInfo source;
    QFile openBook;
};

export struct ResumePoint {
    int page = 0, choice = -1;
    QString cursor;
};

export ResumePoint resolvePosition(ReaderRenderer &renderer, const QString &path, const Publication &book,
    const QList<ReadingPosition> &positions, const ReadingIndex &index, PageLayout layout,
    ReaderRenderer::Pages &pages, const std::atomic_bool &stop, bool verify);
