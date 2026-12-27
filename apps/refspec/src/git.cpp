module;
#include <QByteArray>
#include <QFile>
#include <QVariant>
#include <stop_token>

module refspec.git;
import :command_p;
import :cache_p;

namespace refspec {
Navigation::Navigation() : declarations(std::make_shared<PathCache>()) {}
void Navigation::invalidate(const QString &path) const { declarations->invalidate(path); }
WatchPlans::WatchPlans() : plans(std::make_shared<PathCache>()) {}
void WatchPlans::invalidate(const QString &path) const { plans->invalidate(path); }

Snapshot workPage(const QString &path,WorkPage page,std::stop_token stop,WorktreeEvents *watch)
{
    Runner git{path,stop};
    Snapshot result;
    result.location = identify(git);
    if (page==WorkPage::Changes && !result.location.operation.isEmpty()) {
        QFile todo(result.location.gitDir+"/sequencer/todo");
        if (todo.open(QIODevice::ReadOnly)) {
            const auto steps=todo.read(1024*1024).trimmed().split('\n');
            if (!steps.first().isEmpty()) result.info["progress"]=QString(" · %1 remaining · ").arg(steps.size())+
                QString::fromUtf8(steps.first()).section(' ',1).left(96);
        }
    }
    if (page==WorkPage::Stashes) {
        const auto log = git.run({"stash","list","--max-count=500","--format=%H%x00%P%x00%gs%x00%cr","-z"});
        const auto fields = log.split('\0');
        for (int i=0;i+3<fields.size();i+=4) {
            auto parents = QString::fromLatin1(fields.at(i+1)).split(' ',Qt::SkipEmptyParts);
            result.stashes << QVariantMap{{"id",QString::fromLatin1(fields.at(i))},{"parents",parents},
                {"title",QString::fromUtf8(fields.at(i+2))},{"age",QString::fromUtf8(fields.at(i+3))}};
        }
        if (result.stashes.size()<500) result.tallies.stashes=int(result.stashes.size());
    } else {
        result.tallies = readStatus(path,stop,&result.entries,watch);
    }
    checkLocation(git,result.location);
    return result;
}
}
