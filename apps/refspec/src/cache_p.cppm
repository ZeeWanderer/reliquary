module;
#include <QByteArray>
#include <QCache>
#include <QList>
#include <QString>
#include <QMutex>
#include <optional>
#include <stop_token>

module refspec.git:cache_p;
import :command_p;

namespace refspec {
// One store per window and input kind. Only immutable, bounded paths cross
// worker lifetimes. Invalidation also retires outstanding fills.
class PathCache {
    struct Key {
        QString gitDir, common, program;
        QByteArray stamp;
        bool operator==(const Key &) const = default;
    };
    struct Value { Key key; QList<QByteArray> paths; };
    QMutex mutex;
    QCache<QString,Value> entries{2*1024*1024};
    quint64 generation=0;
public:
    struct Lookup {
        Key key;
        quint64 generation;
        std::optional<QList<QByteArray>> paths;
    };

    Lookup lookup(const QString &root,const QString &gitDir,const QString &common,const QByteArray &stamp)
    {
        Key key{gitDir,common,gitProgram(),stamp};
        QMutexLocker lock(&mutex);
        auto *value=entries.object(root);
        if (value && value->key==key) return {key,generation,value->paths};
        entries.remove(root);
        return {key,generation,{}};
    }

    void store(const QString &root,const Lookup &input,const QList<QByteArray> &paths,std::stop_token stop)
    {
        qsizetype cost=256+2*(root.size()+input.key.gitDir.size()+input.key.common.size()+input.key.program.size())
                        +input.key.stamp.size();
        for (const auto &path : paths) cost+=path.size()+64;
        QMutexLocker lock(&mutex);
        if (generation==input.generation && !stop.stop_requested() && cost<=entries.maxCost())
            entries.insert(root,new Value{input.key,paths},cost);
    }

    void invalidate(const QString &root)
    {
        QMutexLocker lock(&mutex);
        ++generation;
        entries.remove(root);
    }
};
}
