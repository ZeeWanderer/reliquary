module;

#include <QSqlQuery>
#include <QSqlRecord>
#include <QString>
#include <QVariant>
#include <memory>
#include <stdexcept>

export module reliquary.sqlite;

namespace reliquary::sqlite { struct Database; }

export namespace reliquary::sqlite {
enum class Open { ReadOnly, ReadWrite, Create };
enum class Begin { Deferred, Immediate };

struct Error : std::runtime_error {
    const int code;
    Error(int code, const QString &message);
};

struct Busy final : Error {
    using Error::Error;
};

// Each handle belongs to the opening thread. Results retain their connection
// until the statement is released, even if the caller has left its scope.
class Query final {
public:
    Q_DISABLE_COPY_MOVE(Query)
    bool next();
    QVariant value(int column) const { return statement.value(column); }
    QVariant value(const QString &name) const { return statement.value(name); }
    bool isNull(int column) const { return statement.isNull(column); }
    QSqlRecord record() const { return statement.record(); }
    int numRowsAffected() const { return statement.numRowsAffected(); }
    void finish() { statement.finish(); }
private:
    friend class Connection;
    Query(const std::shared_ptr<Database> &db, const QString &sql, const QVariantList &args);
    std::shared_ptr<Database> owner;
    QSqlQuery statement;
};

// Explicit commit only. Scope exit rolls back, including a failed commit.
class Transaction final {
public:
    Q_DISABLE_COPY_MOVE(Transaction)
    ~Transaction();
    void commit();
private:
    friend class Connection;
    Transaction(const std::shared_ptr<Database> &db, Begin mode);
    std::shared_ptr<Database> owner;
};

class Connection final {
public:
    Q_DISABLE_COPY_MOVE(Connection)
    Connection(const QString &path, Open mode, int busyTimeoutMs = 3000);
    Query query(const QString &sql, const QVariantList &args = {}) const;
    [[nodiscard]] Transaction begin(Begin mode) const;
private:
    std::shared_ptr<Database> db;
};
}
