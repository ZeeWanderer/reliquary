#pragma once

#include <QImage>
#include <QPointer>
#include <QQuickItem>
#include <QUrl>
#include <QtQml/qqmlregistration.h>
#include <atomic>
#include <functional>
#include <memory>
#include <stop_token>

import library.rendering;

// Each window owns a small decoded neighborhood. A drag only samples
// resident textures, never an archive, a worker or a newly laid-out chapter.
class ReaderDocument : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool previewing READ previewing NOTIFY pagesChanged)
    Q_PROPERTY(int count READ count NOTIFY pagesChanged)
    Q_PROPERTY(bool available READ available NOTIFY pagesChanged)
    Q_PROPERTY(bool displayable READ displayable NOTIFY pagesChanged)
    Q_PROPERTY(QString location READ location NOTIFY pagesChanged)
    Q_PROPERTY(QVariantList contents READ contents NOTIFY indexChanged)
    Q_PROPERTY(QVariantList marks READ marks NOTIFY indexChanged)
    Q_PROPERTY(bool reflowing READ reflowing NOTIFY pagesChanged)
    Q_PROPERTY(int position READ position NOTIFY pagesChanged)
    Q_PROPERTY(bool rightToLeft READ rightToLeft NOTIFY pagesChanged)
    Q_PROPERTY(bool singlePages READ singlePages NOTIFY pagesChanged)
    Q_PROPERTY(bool fixedLayout READ fixedLayout NOTIFY pagesChanged)
    Q_PROPERTY(bool pageBook READ pageBook NOTIFY indexChanged)
    Q_PROPERTY(QString searchStatus READ searchStatus NOTIFY searchStatusChanged)
    Q_PROPERTY(QVariantMap pageView READ pageView NOTIFY pageViewChanged)
    Q_PROPERTY(Grouping grouping MEMBER grouping NOTIFY groupingChanged)
    Q_PROPERTY(QString resumeWarning READ resumeWarning NOTIFY pagesChanged)
    Q_PROPERTY(QString error READ error NOTIFY pagesChanged)
    Q_PROPERTY(QString title READ title NOTIFY opened)
    Q_PROPERTY(QString author READ author NOTIFY opened)
public:
    enum Grouping { Single, Paired, CoverFirst };
    Q_ENUM(Grouping)
    ~ReaderDocument() override;
    int count() const { return total; }
    bool previewing() const { return preview.page != 0; }
    bool available() const { return total && !previewing() && !reflowing() && !pending && displayable(); }
    bool displayable() const { return previewing() || spreadReady(current); }
    QString location() const { return cursor; }
    QVariantList contents() const { return index.contents; }
    QVariantList marks() const;
    bool reflowing() const { return wanted != layout; }
    int position() const { return previewing() ? preview.page : current; }
    bool rightToLeft() const { return rtl; }
    bool singlePages() const { return single; }
    bool fixedLayout() const { return fixed; }
    bool pageBook() const { return index.pageCount > 0; }
    QVariantMap pageView() const { return view; }
    Q_INVOKABLE QVariantMap defaults(bool comic) const;
    Q_INVOKABLE void setDefaults(bool comic, const QVariantMap &changes);
    Q_INVOKABLE void resetPageView();
    Q_INVOKABLE QVariantMap savedPoint() const { return point; }
    Q_INVOKABLE void rememberPoint(const QVariantMap &anchor);
    Q_INVOKABLE QString label(int page) const { return index.labels.value(page,QString::number(page)); }
    Q_INVOKABLE int pageNumber(const QString &label) const;
    Q_INVOKABLE QVariantList links(int page) const { return hotspots.value(page); }
    Q_INVOKABLE QRectF crop(int page) const { return margins.value(page,{0,0,1,1}); }
    Q_INVOKABLE void selectText(int page, QPointF from, QPointF to);
    Q_INVOKABLE void copySelection();
    QString searchStatus() const { return status; }
    Q_INVOKABLE void setPageView(const QVariantMap &changes);
    Q_INVOKABLE int firstOf(int page, Grouping mode) const;
    Q_INVOKABLE int spanAt(int start, Grouping mode) const;
    QString resumeWarning() const { return warning; }
    Q_INVOKABLE void continueReading() { warning.clear(); emit pagesChanged(); }
    QString error() const { return failure; }
    QString title() const { return bookTitle; }
    QString author() const { return bookAuthor; }
    Q_INVOKABLE void open(const QString &path, const QString &fileId,
                          const QString &libraryRoot, const QString &libraryId);
    Q_INVOKABLE void settle(int page);
    Q_INVOKABLE void browse(int page);
    Q_INVOKABLE void visibleRange(int first, int last);
    Q_INVOKABLE void previewRange(int first, int last);
    QImage thumbnail(int page) const { return thumbnails.value(page); }
    Q_INVOKABLE void jump(int page, const QString &location = {});
    Q_INVOKABLE void repaginate(QSize page, QSize singlePage, int font, qreal pixelsPerUnit = 1);
    Q_INVOKABLE void choose(const QUrl &url);
    Q_INVOKABLE void search(const QString &query);
    Q_INVOKABLE void mark(int page, const QString &kind, const QString &body, const QString &existing = {});
    Q_INVOKABLE bool ready(int page, int columns) const;
    QImage image(int page) const { return (previewing() ? preview.pages : pages).value(page); }
signals:
    void pagesChanged();
    void thumbnailsChanged();
    void groupingChanged();
    void pageViewChanged();
    void opened();
    void indexChanged();
    void found(QVariantList results);
    void searchStatusChanged();
    void selectedText(int page, QVariantList regions, QString message);
private:
    void prepare();
    bool spreadReady(int page) const;
    Grouping grouping = Single;
    QString viewFile;
    friend class ReaderLeaf;
    QVariantMap view, overrides, point;
    void resolveView();
    void searchPdf(const QString &term);
    void setStatus(QString value);
    std::shared_ptr<std::atomic_bool> finding, selecting;
    QString status, selection;
    QHash<int,QVariantList> hotspots;
    QHash<int,QRectF> margins;
    QHash<int,qreal> aspects;
    void flushProgress();
    void write(std::function<void()> task);
    std::function<void()> pendingExport;
    bool embeddedProgress = false;
    ReaderRenderer *worker = nullptr;
    PageLayout wanted, layout;
    QSize openingSingle;
    ReadingIndex index;
    // One previous layout suffices for windowed/fullscreen toggles. Keep
    // just its visible spread, never a second full prefetch neighborhood.
    struct Previous {
        PageLayout layout;
        ReadingIndex index;
        QHash<int,QImage> pages;
    } previous;
    // Paint only. Interactions continue to use a complete index.
    struct Preview {
        int page = 0;
        QHash<int,QImage> pages;
    } preview;
    QVariantList annotations;
    QString cursor, pendingLocation;
    int pending = 0, browsing = 0;
    int previewFirst = 0, previewLast = 0;
    int visibleFirst = 0, visibleLast = 0;
    QHash<int,QImage> thumbnails;
    QString path, fileId, root, libraryId, failure, warning;
    QString localState, bookTitle, bookAuthor;
    std::stop_source searchStop;
    bool announced = false;
    QHash<int,QImage> pages;
    int current = 1, total = 0;
    bool rtl = false, single = false, fixed = false, working = false;
    std::shared_ptr<std::atomic_bool> stopped = std::make_shared<std::atomic_bool>(false);
};

class ReaderLeaf : public QQuickItem {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(ReaderDocument *document READ document WRITE setDocument NOTIFY documentChanged)
    Q_PROPERTY(bool patch MEMBER patch NOTIFY patchChanged)
    Q_PROPERTY(int tone MEMBER tone NOTIFY toneChanged)
    Q_PROPERTY(bool thumbnail MEMBER small NOTIFY thumbnailChanged)
    Q_PROPERTY(bool loaded READ loaded NOTIFY aspectChanged)
    Q_PROPERTY(qreal aspect READ aspect NOTIFY aspectChanged)
    Q_PROPERTY(int number READ number WRITE setNumber NOTIFY numberChanged)
public:
    Q_INVOKABLE void detail(QRectF region, QSize pixels);
    ReaderLeaf() {
        setFlag(ItemHasContents);
        connect(this,&ReaderLeaf::thumbnailChanged,this,&ReaderLeaf::refresh);
        connect(this,&ReaderLeaf::toneChanged,this,[this] { dirty = true; update(); });
    }
    ~ReaderLeaf() override { if (refining) *refining = true; }
    ReaderDocument *document() const { return book; }
    void setDocument(ReaderDocument *value);
    bool loaded() const { return !sheet.isNull(); }
    qreal aspect() const;
    int number() const { return page; }
    void setNumber(int value);
signals:
    void documentChanged();
    void numberChanged();
    void aspectChanged();
    void thumbnailChanged();
    void toneChanged();
    void patchChanged();
protected:
    QSGNode *updatePaintNode(QSGNode *, UpdatePaintNodeData *) override;
private:
    void refresh();
    QPointer<ReaderDocument> book;
    int page = 0;
    QImage sheet;
    bool patch = false;
    int tone = 0;
    std::shared_ptr<std::atomic_bool> refining;
    bool dirty = false, small = false, fixedSheet = false;
};
