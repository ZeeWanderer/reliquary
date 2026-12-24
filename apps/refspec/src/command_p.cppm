module;
#include <QByteArray>
#include <QStringList>
#include <stop_token>
#include <functional>

module refspec.git:command_p;

namespace refspec {
QString gitProgram();

struct Runner {
    QString root;
    std::stop_token stop;
    bool writing = false;
    std::function<void(const QString &)> progress = {};
    QByteArray run(QStringList args, QByteArray input = {}, bool network = false,
                   bool optional = false, int limit = 4*1024*1024) const;
    QString line(QStringList args, bool optional = false) const;
    QByteArray saveStash(bool untracked,const QString &message,bool keepIndex=false) const;
};

QByteArray invoke(const QString &root, const QString &program, QStringList args,
                  QByteArray input, std::stop_token token, int limit, int timeout,
                  bool network = false, bool optional = false,
                  const std::function<void(const QString &)> &progress = {},
                  const QString &sequence={},const QString &messageFile={});
struct Flow {
    QString program,production,development;
    QString feature,release,hotfix;
    QString family(const QString &branch) const;
    QString prefix(const QString &kind) const;
};
Flow configuredFlow(const Runner &git);
QByteArray fetchConfig(const Runner &git);
QByteArray stamp(const QString &root, const QByteArray &path);
QString localName(const QByteArray &bytes);
QString interrupted(const QString &gitDir);
QString cleanMessage(QString message);
}
