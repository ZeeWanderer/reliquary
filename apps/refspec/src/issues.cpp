module;
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSaveFile>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QVariant>
#include <stdexcept>
#include <stop_token>
#include <functional>

module refspec.git;
import :command_p;

namespace refspec {
namespace {
void check(bool ok,const char *message)
{
    if (!ok) throw std::runtime_error(message);
}

QByteArray readRules(const QString &name)
{
    const QFileInfo file(name);
    check(!file.isSymLink(),"Cannot use a symbolic link for .issuetracker.");
    if (!file.exists()) return {};
    QFile input(name);
    check(file.isFile() && input.open(QIODevice::ReadOnly),"Cannot read .issuetracker.");
    const auto bytes=input.read(512*1024+1);
    check(bytes.size()<=512*1024 && input.error()==QFile::NoError,"Check the size and contents of .issuetracker.");
    return bytes;
}

QString revision(const QByteArray &bytes)
{
    return QString::fromLatin1(QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex());
}

// Always parse a private copy. Git handles quoting and preserves unrelated
// sections. Includes in a worktree file must never supply external rules.
struct Rules {
    QTemporaryDir directory;
    QString name;
    QByteArray bytes;
    Runner git;
    QStringList args{"config","--no-includes","--file","rules"};

    explicit Rules(const QString &path)
        : name(QDir(path).filePath(".issuetracker")),bytes(readRules(name)),git{directory.path(),{}}
    {
        check(!path.isEmpty() && directory.isValid(),"Cannot prepare issue rules.");
        QFile file(directory.filePath("rules"));
        check(file.open(QIODevice::WriteOnly|QIODevice::NewOnly) && file.write(bytes)==bytes.size() &&
              file.flush(),"Cannot prepare issue rules.");
    }

    QVariantList entries() const
    {
        QMap<QString,QVariantMap> rules;
        static const QRegularExpression field(R"(^issuetracker\.(.+)\.(url|regex)$)");
        for (const auto &entry : git.run(args+QStringList{"-z","--list"}).split('\0')) {
            const auto end=entry.indexOf('\n');
            if (end<0) continue;
            const auto match=field.match(QString::fromUtf8(entry.first(end)));
            if (!match.hasMatch()) continue;
            const auto label=match.captured(1);
            auto &rule=rules[label];
            const bool url=match.captured(2)=="url";
            const auto key=url ? "url" : "pattern";
            check(entry.isValidUtf8() && !rule.contains(key),"Resolve invalid or duplicate issue rules first.");
            auto value=QString::fromUtf8(entry.mid(end+1));
            if (url) value.replace(QRegularExpression(R"(\$1(?!\d))"),"{id}");
            rule["label"]=label;
            rule[key]=value;
        }
        QVariantList list;
        for (const auto &rule : std::as_const(rules)) list<<rule;
        return list;
    }
};
}

QVariantMap sharedIssues(const QString &path)
{
    Rules file(path);
    return {{"rules",file.entries()},{"revision",revision(file.bytes)}};
}

void shareIssue(const QString &path,const QString &expected,const QVariantMap &rule,bool remove)
{
    Rules file(path);
    const auto label=rule.value("label").toString();
    check(!label.trimmed().isEmpty() && !label.contains('\n') && !label.contains('\r') && !label.contains(QChar::Null),
          "Enter a valid issue rule name.");
    check(revision(file.bytes)==expected,"The shared rules changed. Review them again.");
    const auto rules=file.entries();
    const auto prefix="issuetracker."+label+".";
    const auto url=rule.value("url").toString();
    if (remove) {
        QVariantMap found;
        for (const auto &item : rules)
            if (item.toMap().value("label")==label) found=item.toMap();
        check(!found.isEmpty(),"No matching shared rule.");
        if (found.contains("pattern")) file.git.run(file.args+QStringList{"--unset",prefix+"regex"});
        if (found.contains("url")) file.git.run(file.args+QStringList{"--unset",prefix+"url"});
    } else {
        check(!url.contains(QRegularExpression(R"(\$\d)")),"Use {id} for the captured issue number.");
        auto address=url;
        file.git.run(file.args+QStringList{prefix+"regex",rule.value("pattern").toString()});
        file.git.run(file.args+QStringList{prefix+"url",address.replace("{id}","$1")});
    }
    const auto updated=readRules(file.directory.filePath("rules"));
    QFile lock(file.name+".lock");
    check(lock.open(QIODevice::WriteOnly|QIODevice::NewOnly),"Another editor is changing .issuetracker.");
    const auto unlock=qScopeGuard([&] { lock.remove(); });
    QSaveFile output(file.name);
    check(output.open(QIODevice::WriteOnly) && output.write(updated)==updated.size(),"Cannot write .issuetracker.");
    check(readRules(file.name)==file.bytes,"The shared rules changed. Review them again.");
    check(output.commit(),"Cannot replace .issuetracker.");
}
}
