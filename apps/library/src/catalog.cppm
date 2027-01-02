module;

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <QVariant>
#include <functional>
#include <optional>
#include <stop_token>

export module library.catalog;
import library.coverimage;
import library.epub;
import reliquary.sqlite;

namespace sql = reliquary::sqlite;

export struct Import {
    QString source;
    QString section;
    // Explicit associations only. Never infer shared identity from the filename.
    QString editionId;
    QString releaseId;
    int releaseRevision = 0;
    QString series, sequence;
};

export struct Book {
    QString workId, editionId, fileId;
    QString title, author, section, path, locator;
    QString series, sequence, tags, originalPath, coverPath;
    qint64 revision = 0;
    QString coverKey;
    bool customCover = false;
    QString lookupId;
};

export struct Collection { QString id, name; qint64 revision; };

// Each instance belongs to its calling thread. Keep connections out of QML.
export class Catalog final {
public:
    static QString create(const QString &path);
    enum class Access { Desktop, ReadOnly, Curation };
    using Busy = sql::Busy;
    struct Snapshot {
        qint64 generation = -1;
        QList<Collection> sections;
        QList<Book> books;

        // A desktop launch can publish the labels and first screen before
        // probing the remaining files. Unchecked rows expose no usable paths.
        void resolve(std::stop_token stop = {}, int limit = 0, const QString &sectionId = {});
        bool incomplete() const { return !files.isEmpty(); }
    private:
        friend class Catalog;
        struct File {
            QString relative, artwork, embedded;
            QByteArray digest;
        };
        QHash<QString,File> files;
        QDir folder;
    };
    explicit Catalog(const QString &path, Access access = Access::Desktop, const QString &expectedId = {});
    QList<Collection> collections() const;
    qint64 generation() const;
    std::optional<Snapshot> snapshot(qint64 previous = -1, bool deferFiles = false) const;
    Q_DISABLE_COPY_MOVE(Catalog)

    QString id() const { return libraryId; }
    void refreshInstructions() const;
    QString importFile(const Import &request, QString *isbn = nullptr);
    void moveWorks(const QStringList &works, const QString &destination, qint64 expectedGeneration);
    void reorderWork(const QString &work, const QString &target, qint64 expectedGeneration);
    void shiftCollection(const QString &name, int offset, qint64 expectedGeneration);
    QList<Book> books() const;
    QString filePath(const QString &fileId) const;
    using Position = ReadingPosition;
    QList<Position> readingPositions(const QString &fileId) const;
    Position readingPosition(const QString &fileId) const;
    void saveLocation(const QString &fileId, const Position &position);
    void upgradeLocation(const QString &fileId, const Position &original, const Position &converted);
    void exportEpub(const QString &fileId, const QString &destination) const;
    QVariantList readerMarks(const QString &fileId) const;
    void setReaderMark(const QString &fileId, const QString &location, const QString &kind,
                       const QString &body, bool remove);

private:
    friend class Curation;
    bool hasCoverChoices() const;
    QJsonObject coverDetails(const QString &work) const;
    // Both inode locks must live through SQLite commit or rollback.
    struct CoverEdit {
        QFile original, replacement;
        EpubCover slot;
        QStringList retire;
    };
    QJsonObject planCover(const QString &work, const QString &preferred, CoverImage &image, CoverEdit &edit) const;
    void writeCover(const QString &work, const CoverImage &image, const QJsonObject &plan,
                    const QString &request, CoverEdit &edit);
    void storeAttachment(const CoverImage &image);
    void recoverCover(const QJsonObject &record);
    void releaseCovers(const QStringList &paths);
    void writeReaderState(const QString &fileId, const std::function<void()> &write);
    void editShelf(qint64 expectedGeneration, const std::function<bool()> &edit);
    void recordAcquisition(const QString &release, qint64 revision, const QString &file);
    QString publish(const Import &request, QString *isbn, QFile &input,
                    const QByteArray &expected = {}, qint64 generation = -1,
                    const QString &title = {}, const QString &author = {});
    static QByteArray importIntent(const Import &request, const QString &title, const QString &author);
    static QString readerOrder() { return "(f.id=w.preferred_file) DESC,f.id"; }
    Catalog(const QString &path, bool initialize, Access access = Access::Desktop, const QString &expectedId = {});
    struct Format { int version; QString id; };
    Format inspectFormat() const;
    void upgradeCatalog();
    void checkIdentity() const;
    void recoverPublication();
    sql::Query query(const QString &sql, const QVariantList &args = {}) const;
    QString booksId() const;
    sql::Query queryShelves(const QString &sql, const QVariantList &args = {}) const;
    void ensureDestination(const QString &id);
    qint64 reserveFront(const QString &sectionId, qsizetype count);
    void describe(Snapshot &snapshot) const;
    QString checkedFile(const QString &id, const QString &relative) const;
    QDir root;
    sql::Connection connection;
    const Access mode;
    QString libraryId;
    QString databaseIdentity;
};

// One local catalog per session. Each call checks identity on a fresh connection.
export class Curation final {
public:
    Curation(const QString &directory, bool readOnly);
    QJsonArray tools() const;
    QJsonObject call(const QString &tool, const QJsonObject &args);
    void stage(const CoverImage &image) { staged = image; }
    QByteArray thumbnail() const { return staged.thumbnail(); }

private:
    QString root, libraryId, inbox;
    QJsonObject intake(const QJsonObject &args) const;
    bool readOnly;
    CoverImage staged;
    QJsonObject search(Catalog &catalog, const QJsonObject &args) const;
    QJsonObject inspect(Catalog &catalog, const QString &id, const QJsonObject &args) const;
    QJsonObject read(Catalog &catalog, const QString &tool, const QJsonObject &args) const;
    QJsonObject change(Catalog &catalog, const QString &tool, const QJsonObject &args, Catalog::CoverEdit &edit) const;
};
