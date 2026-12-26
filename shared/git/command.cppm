module;
#include <QByteArray>
#include <QProcessEnvironment>
#include <QStringList>
#include <QTemporaryDir>
#include <functional>
#include <stop_token>

#include <stdexcept>
#include <optional>

export module reliquary.git.command;

export namespace reliquary::git {
struct OwnershipError : std::runtime_error {
    QString path;
    explicit OwnershipError(QString root)
        : std::runtime_error("Git rejected this repository because another account owns it."),path(root) {}
};

enum class Index { Isolated, Worktree };

// Bounded local commands only. The default reader cannot see the worktree index.
class Reader {
public:
    Reader(const QString &directory, const QString &program, std::stop_token token, Index index=Index::Isolated);
    QByteArray read(QStringList args, int limit = 1024*1024, bool allowMissing = false,
                    const std::function<void(QByteArrayView)> &consume = {}, const QByteArray &input = {},
                    bool rawChunks = false) const;
    QString line(QStringList args, bool allowMissing = false) const;
    void check() const;

    QString path;
    std::stop_token stop;
private:
    QString executable;
    std::optional<QTemporaryDir> scratch;
    QProcessEnvironment env;
};
}
