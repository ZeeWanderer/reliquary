#pragma once

#include "booklookup.h"
#include <QObject>
#include <QSet>
#include <QSize>
#include <QTimer>
#include <QUrl>
#include <functional>
#include <memory>

import library.catalog;

class Covers;
class CatalogWatch;
class Shelf final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString root READ root NOTIFY changed)
    Q_PROPERTY(QString selectedSection READ selectedSection NOTIFY changed)
    Q_PROPERTY(QStringList collections READ collections NOTIFY changed)
    Q_PROPERTY(QVariantList entries READ entries NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(bool filtered READ filtered NOTIFY changed)
    Q_PROPERTY(bool searching READ searching NOTIFY changed)
    Q_PROPERTY(qint64 version READ version NOTIFY changed)
    Q_PROPERTY(BookLookup *lookup READ lookup CONSTANT)
public:
    BookLookup *lookup() { return &editor; }
    explicit Shelf(Covers *covers);
    QString selectedSection() const { return selected; }
    QString root() const { return folder; }
    QString identity() const { return libraryId; }
    bool busy() const { return loading; }
    bool filtered() const { return !search.isEmpty(); }
    bool searching() const { return searchPending; }
    qint64 version() const { return generation; }
    QStringList collections() const;
    QVariantList entries() const { return entriesFor(selected); }
    Q_INVOKABLE QVariantList entriesFor(const QString &section) const;
    Q_INVOKABLE void open(const QUrl &directory);
    Q_INVOKABLE void requestRefresh();
    Q_INVOKABLE void create(const QUrl &directory, const QString &name);
    Q_INVOKABLE void add(const QList<QUrl> &files, const QString &section, bool checkIsbn = false);
    Q_INVOKABLE void launch(const QString &fileId);
    Q_INVOKABLE void openIn(const QString &fileId);
    Q_INVOKABLE void exportEpub(const QString &fileId, const QUrl &destination);
    Q_INVOKABLE void openCalibre(const QString &fileId);
    Q_INVOKABLE void markOpened(const QString &fileId);
    Q_INVOKABLE void filter(const QString &section, const QString &query);
    Q_INVOKABLE void viewport(QStringList visible, QStringList ahead, QSize box, int columns, int firstRow);
    Q_INVOKABLE void saveCollection(const QString &original, const QString &name, qint64 snapshot);
    Q_INVOKABLE void reorderWork(const QString &work, const QString &target, qint64 snapshot);
    Q_INVOKABLE void shiftCollection(const QString &name, int offset, qint64 snapshot);
    Q_INVOKABLE void move(const QStringList &works, const QString &destination, qint64 snapshot);
    Q_INVOKABLE void editBook(const QString &work, qint64 revision, const QVariantMap &patch);
signals:
    void readerRequested(QString fileId, QString path, QString title, QString author, QString root, QString libraryId);
    void changed();
    void aboutToRefresh();
    void refreshed();
    void busyChanged();
    void edited();
    void imported(QVariantMap entry, QString isbn);
    void problem(const QString &message);
private:
    struct Index;
    using Edit = std::function<void(Catalog &)>;
    void load(QString path, bool create, QList<QUrl> files = {}, QString section = {}, bool refresh = false,
              Edit edit = {}, bool checkIsbn = false);
    void patch(const QString &tool, QJsonObject arguments);
    enum class Destination { Default, Chooser, Calibre };
    void dispatch(const QString &fileId, Destination destination);
    void updateNewBooks();
    void projectFilter();
    void publishRefresh(const std::shared_ptr<Index> &next, quint64 serial, const std::function<void()> &apply);
    Covers *covers;
    BookLookup editor;
    QString folder, libraryId, selected, search;
    std::shared_ptr<Index> index;
    std::shared_ptr<Catalog::Snapshot> remainder;
    bool incomplete = false;
    bool searchPending = false;
    QSet<QString> newBooks;
    QList<Collection> sections;
    CatalogWatch *updates;
    QTimer debounce, recheck;
    bool refreshing = false;
    bool refreshPending = false;
    QString refreshError;
    qint64 generation = -1;
    quint64 loadSerial = 0;
    bool loading = false;
};
