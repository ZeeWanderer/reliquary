module;

#include <QFileInfo>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QThread>
#include <QUrl>
#include <QUuid>
#include <QVariant>
#include <memory>
#include <stdexcept>

module reliquary.sqlite;

namespace reliquary::sqlite {
Error::Error(int code, const QString &message)
    : std::runtime_error(message.toStdString()), code(code) {}

[[noreturn]] static void fail(const QSqlError &error)
{
    // The low byte of an extended SQLite result is its primary code.
    // SQLITE_LOCKED can mean a conflicting statement on this connection.
    constexpr int sqliteBusy = 5;
    const int code = error.nativeErrorCode().toInt();
    if ((code & 0xff) == sqliteBusy)
        throw Busy(code, "The database is busy. Try again in a moment.");
    throw Error(code,error.text());
}

struct Database {
    QSqlDatabase handle = QSqlDatabase::addDatabase("QSQLITE",QUuid::createUuid().toString(QUuid::WithoutBraces));

    ~Database()
    {
        const auto name = handle.connectionName();
        handle.close();
        handle = {};
        QSqlDatabase::removeDatabase(name);
    }

    QSqlQuery execute(const QString &sql, const QVariantList &args = {}) const
    {
        if (handle.thread() != QThread::currentThread())
            throw std::logic_error("Use a separate SQLite connection on each thread.");
        QSqlQuery statement(handle);
        // The cursor only advances. Avoid caching every row of a large read.
        statement.setForwardOnly(true);
        if (!statement.prepare(sql)) fail(statement.lastError());
        for (const auto &arg : args) statement.addBindValue(arg);
        if (!statement.exec()) fail(statement.lastError());
        return statement;
    }
};

Connection::Connection(const QString &path, Open mode, int busyTimeoutMs)
{
    if (path.isEmpty() || path.contains(QChar::Null) || busyTimeoutMs < 0)
        throw std::invalid_argument("Invalid SQLite path or busy timeout.");
    // URI mode=rw protects existing-only opens even if the file disappears
    // between validation by the app and the SQLite open call.
    auto uri = QUrl::fromLocalFile(QFileInfo(path).absoluteFilePath());
    uri.setQuery(mode == Open::Create ? "mode=rwc" : mode == Open::ReadOnly ? "mode=ro" : "mode=rw");
    db = std::make_shared<Database>();
    db->handle.setDatabaseName(uri.toString(QUrl::FullyEncoded));
    auto options = QString("QSQLITE_OPEN_URI;QSQLITE_BUSY_TIMEOUT=%1").arg(busyTimeoutMs);
    if (mode == Open::ReadOnly) options += ";QSQLITE_OPEN_READONLY";
    db->handle.setConnectOptions(options);
    if (!db->handle.open()) fail(db->handle.lastError());
}

Query Connection::query(const QString &sql, const QVariantList &args) const
{
    return Query(db,sql,args);
}

Query::Query(const std::shared_ptr<Database> &db, const QString &sql, const QVariantList &args)
    : owner(db), statement(db->execute(sql,args)) {}

bool Query::next()
{
    if (statement.next()) return true;
    // SQLite can fail while fetching a later row. Never publish a partial
    // result as if the cursor had reached the end normally.
    const auto error = statement.lastError();
    if (error.isValid()) fail(error);
    return false;
}

Transaction Connection::begin(Begin mode) const
{
    return Transaction(db,mode);
}

Transaction::Transaction(const std::shared_ptr<Database> &db, Begin mode) : owner(db)
{
    owner->execute(mode == Begin::Immediate ? "BEGIN IMMEDIATE" : "BEGIN");
}

void Transaction::commit()
{
    if (!owner) throw std::logic_error("This SQLite transaction is already committed.");
    owner->execute("COMMIT");
    owner.reset();
}

Transaction::~Transaction()
{
    // A failed statement may already have ended the transaction. Preserve
    // the original exception during stack unwinding.
    if (owner) owner->handle.rollback();
}
}
