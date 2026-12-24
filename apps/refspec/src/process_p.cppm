module;
#include <QByteArray>
#include <QProcessEnvironment>
#include <QStringList>
#include <QTemporaryDir>
#include <functional>
#include <stop_token>

module refspec.git:process_p;

// Only for reads against objects. The private index must never reach a worktree operation.
namespace refspec {
struct Objects {
    Objects(const QString &directory, std::stop_token token);
    QByteArray read(QStringList args, int limit = 1024*1024, bool allowMissing = false,
                    const std::function<void(QByteArrayView)> &consume = {}, const QByteArray &input = {},
                    bool rawChunks = false) const;
    QString line(QStringList args, bool allowMissing = false) const;
    void check() const;

    QString path;
    std::stop_token stop;
    QTemporaryDir scratch;
    QProcessEnvironment env;
};
}
