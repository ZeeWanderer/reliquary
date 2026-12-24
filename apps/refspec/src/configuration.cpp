module;
#include <QDir>
#include <QSettings>
#include <QFileInfo>
#include <QJsonDocument>
#include <QCryptographicHash>
#include <QRegularExpression>
#include <QUrl>
#include <QSet>
#include <QVariant>
#include <stdexcept>
#include <stop_token>
#include <functional>

module refspec.git;
import :command_p;

namespace refspec {
// Pick one executable for the process. A preference edit cannot change Git
// between reviewing a target, running the command and rechecking the result.
QString gitProgram()
{
    static const QString executable=[] {
        const auto json=QSettings().value("preferences").toByteArray();
        const auto settings=QJsonDocument::fromJson(json).toVariant().toMap();
        const QFileInfo file(settings.value("gitProgram").toString());
        return file.isAbsolute() && file.isFile() && file.isExecutable() ? file.absoluteFilePath() : QString("git");
    }();
    return executable;
}

QString effectiveGit() { return gitProgram(); }

namespace {
const QStringList writable{
    "user.name","user.email","user.signingkey","user.useconfigonly","core.autocrlf","core.safecrlf",
    "core.eol","core.whitespace","init.defaultbranch","commit.gpgsign","tag.gpgsign","gpg.format",
    "gpg.program","gpg.ssh.program","gpg.x509.program","fetch.prune","fetch.prunetags",
    "pull.rebase","pull.ff","rebase.autostash","merge.autostash","push.default",
    "push.autosetupremote","remote.pushdefault","rerere.enabled","merge.conflictstyle",
    "diff.algorithm","diff.renames","submodule.recurse","commit.template","commit.cleanup","http.proxy"
};

QVariantMap values(const Runner &git, const QString &scope)
{
    QStringList args{"config","--null","--show-scope","--show-origin"};
    if (!scope.isEmpty()) args << "--"+scope << "--no-includes";
    QStringList names;
    for (const auto &key : writable) names << QRegularExpression::escape(key);
    const auto records=git.run(args << "--get-regexp" << "^("+names.join('|')+")$",{},false,true).split('\0');
    QVariantMap result;
    for (int i=0;i+2<records.size();i+=3) {
        const auto &field=records[i+2];
        const auto key=QString::fromUtf8(field.split('\n').first());
        if (!writable.contains(key)) continue;
        const auto prior=result.value(key).toMap();
        const auto pos=field.indexOf('\n');
        result[key]=QVariantMap{{"scope",QString::fromUtf8(records[i])},
            {"origin",QString::fromUtf8(records[i+1])},{"count",prior.value("count").toInt()+1},
            {"value",pos<0 ? QStringLiteral("true") : QString::fromUtf8(field.mid(pos+1))}};
        if (key=="http.proxy" && (field.contains('@') || field.contains('?'))) {
            auto masked=result[key].toMap();
            masked["value"]="(private proxy)";
            masked["digest"]=QString::fromLatin1(QCryptographicHash::hash(field,QCryptographicHash::Sha256).toHex());
            result[key]=masked;
        }
    }
    return result;
}

bool safePath(const QUrl &url)
{
    const auto path=url.path();
    return path.size()>1 && path.startsWith('/') && !path.contains("//") && !path.contains('\\') &&
           !path.split('/').contains("..") && !path.split('/').contains(".") &&
           !path.contains(QRegularExpression("[\\x00-\\x1f\\x7f]"));
}
}

void trustDirectory(const QString &path,std::stop_token token)
{
    if (!QDir::isAbsolutePath(path) || path.contains('*') || path.contains(QChar::Null) ||
        path.contains('\n') || path.contains('\r') || QFileInfo(path).canonicalFilePath()!=path)
        throw std::runtime_error("Select a single existing repository folder.");
    try { discover(path,token); }
    catch (const OwnershipError &error) {
        if (error.path==path) {
            Runner{QDir::homePath(),token,true}.run({"config","--global","--add","safe.directory",path});
            return;
        }
    }
    throw std::runtime_error("Repository ownership changed. Retry opening the project.");
}

QVariantMap gitSettings(const QString &path,bool local)
{
    if (local && path.isEmpty()) throw std::runtime_error("Open a repository first.");
    Runner git{path.isEmpty()?QDir::homePath():path,{}};
    const auto scope=local ? "local" : "global";
    const auto direct=values(git,scope);
    auto effective=path.isEmpty() ? direct : values(git,{});
    QVariantList fields;
    for (const auto &key : writable) {
        auto entry=effective.value(key).toMap();
        entry["key"]=key;
        if (direct.contains(key)) entry["explicit"]=direct.value(key);
        fields<<entry;
    }
    return {{"path",path},{"local",local},{"fields",fields}};
}

void changeSetting(const QString &path,bool local,const QVariantMap &expected,const QString &value,bool remove)
{
    const auto key=expected.value("key").toString();
    if (!writable.contains(key) || value.contains(QChar::Null) || value.contains('\n') || value.contains('\r'))
        throw std::runtime_error("Choose a supported setting and a single-line value.");
    static const QHash<QString,QStringList> allowed{
        {"core.autocrlf",{"true","false","input"}},{"core.eol",{"lf","crlf","native"}},
        {"core.safecrlf",{"true","false","warn"}},{"gpg.format",{"openpgp","ssh","x509"}},
        {"pull.ff",{"true","false","only"}},{"pull.rebase",{"false","true","merges","interactive"}},
        {"diff.algorithm",{"myers","minimal","patience","histogram"}},
        {"push.default",{"simple","nothing","current","upstream","matching"}},
        {"merge.conflictstyle",{"merge","diff3","zdiff3"}},
        {"commit.cleanup",{"strip","whitespace","verbatim","scissors","default"}}
    };
    static const QSet<QString> flags{"commit.gpgsign","tag.gpgsign","fetch.prune","fetch.prunetags","user.useconfigonly",
        "rebase.autostash","merge.autostash","push.autosetupremote","rerere.enabled","submodule.recurse","diff.renames"};
    if (!remove && ((flags.contains(key) && value!="true" && value!="false") ||
                    (allowed.contains(key) && !allowed[key].contains(value))))
        throw std::runtime_error("Choose a supported value for this Git option.");
    if (!remove && key=="http.proxy") {
        const QUrl proxy(value,QUrl::StrictMode);
        if (!proxy.isValid() || proxy.host().isEmpty() || !proxy.userInfo().isEmpty() ||
            proxy.hasQuery() || proxy.hasFragment() ||
            !QStringList{"http","https","socks4","socks5","socks5h"}.contains(proxy.scheme()))
            throw std::runtime_error("Use a proxy URL with a scheme and no credentials.");
    }
    const auto read=[&]{return gitSettings(path,local).value("fields").toList().at(writable.indexOf(key)).toMap();};
    const auto now=read();
    const auto previous=now.value("explicit").toMap();
    if (now!=expected) throw std::runtime_error("Configuration changed. Reload and review the new value.");
    if (previous.value("count").toInt()>1) throw std::runtime_error("This key has multiple values. Edit it in Git.");
    if (remove && previous.isEmpty()) throw std::runtime_error("This scope has no override.");
    Runner git{path.isEmpty()?QDir::homePath():path,{},true};
    QStringList args{"config",local?"--local":"--global"};
    if (remove) args<<"--unset"<<key;
    else args<<key<<value;
    git.run(args);
    const auto result=read().value("explicit").toMap();
    if (remove ? !result.isEmpty() : result.isEmpty() || result["value"].toString()!=value)
        throw std::runtime_error("Git wrote a different value. Reload before editing again.");
}

namespace {
// Only recognized providers get an action. A web base for a private host
// permits a project visit, but does not identify its comparison protocol.
QString comparisonType(const QString &host)
{
    if (host=="github.com" || host=="gitlab.com") return "branch";
    if (host=="codeberg.org") return "pair";
    if (host=="bitbucket.org" || host=="gitee.com" || host=="gitea.org" || host=="dev.azure.com" ||
        host.endsWith(".visualstudio.com")) return "source";
    return {};
}
}

QVariantMap webRemotes(const QString &path,const QVariantMap &bases)
{
    QVariantMap links,unresolved,comparisons;
    const auto config=Runner{path,{}}.run({"config","-z","--get-regexp",R"(^remote\..*\.url$)"},{},false,true);
    static const QRegularExpression scp(R"(^(?:[\w.-]+@)?([A-Za-z0-9][\w.-]*):([^/].*)$)");
    const QStringList known{"github.com","gitlab.com","bitbucket.org","codeberg.org","gitee.com","gitea.org"};
    QSet<QString> found;
    for (const auto &record : config.split('\0')) {
        const auto split=record.indexOf('\n');
        if (split<0) continue;
        const auto name=QString::fromUtf8(record.first(split)).section('.',1,-2);
        if (found.contains(name)) continue;
        found.insert(name);
        auto raw=record.sliced(split+1);
        const auto match=scp.match(QString::fromUtf8(raw));
        if (match.hasMatch()) raw=("ssh://"+match.captured(1)+"/"+match.captured(2)).toUtf8();
        auto url=QUrl::fromEncoded(raw,QUrl::StrictMode);
        if (!url.isValid() || url.host().isEmpty() || url.hasQuery() || url.hasFragment() ||
            !safePath(url) || !url.password().isEmpty()) continue;
        if (url.scheme()=="ssh") {
            if (url.port()!=-1 || !known.contains(url.host())) {
                const auto base=QUrl(bases.value(name).toString(),QUrl::StrictMode);
                if (base.scheme()!="https" || base.host().isEmpty() || !base.userInfo().isEmpty() ||
                    base.hasQuery() || base.hasFragment() || !base.isValid()) {
                    unresolved[name]=url.host();
                    continue;
                }
                auto prefix=base.path();
                if (prefix.endsWith('/')) prefix.chop(1);
                auto resolved=base;
                resolved.setPath(prefix+url.path());
                url=resolved;
            } else {
                url.setScheme("https");
                url.setUserInfo({});
            }
        }
        if (url.scheme()!="https" || !url.userInfo().isEmpty() || !safePath(url)) continue;
        auto value=url.toString(QUrl::FullyEncoded);
        if (value.endsWith('/')) value.chop(1);
        if (value.endsWith(".git")) value.chop(4);
        links.insert(name,value);
        const auto type=comparisonType(url.host());
        if (!type.isEmpty()) comparisons[name]=type;
    }
    return {{"links",links},{"aliases",unresolved},{"comparisons",comparisons}};
}

QString webDestination(const QString &path,const QVariantMap &bases,const QString &name,const QString &expected,
                       const QString &source,const QString &base,const QString &local)
{
    const auto actual=webRemotes(path,bases).value("links").toMap().value(name).toString();
    if (actual.isEmpty() || actual!=expected) return {};
    if (source.isEmpty()) return base.isEmpty() && local.isEmpty() ? actual : QString{};
    const auto host=QUrl(actual).host();
    const auto type=comparisonType(host);
    if (type.isEmpty() || source==base || (type=="pair" && base.isEmpty()) ||
        (type=="source" && !base.isEmpty())) return {};
    const auto branch="refs/remotes/"+name+"/"+source;
    const auto target="refs/remotes/"+name+"/"+base;
    const auto owner="refs/heads/"+local;
    QStringList args{"for-each-ref","--format=%(refname)%00%(upstream)","--",branch};
    if (!base.isEmpty()) args<<target;
    if (!local.isEmpty()) args<<owner;
    const auto rows=Runner{path,{}}.run(args).split('\n');
    if (!rows.contains(branch.toUtf8()+'\0') || (!base.isEmpty() && !rows.contains(target.toUtf8()+'\0')) ||
        (!local.isEmpty() && !rows.contains(owner.toUtf8()+'\0'+branch.toUtf8()))) return {};
    const auto from=QUrl::toPercentEncoding(source), to=QUrl::toPercentEncoding(base);
    auto bytes=actual.toUtf8();
    if (host=="github.com") bytes+="/compare/"+(to.isEmpty()?QByteArray{}:to+"...")+from+"?expand=1";
    else if (host=="gitlab.com") {
        bytes+="/-/merge_requests/new?merge_request%5Bsource_branch%5D="+from;
        if (!to.isEmpty()) bytes+="&merge_request%5Btarget_branch%5D="+to;
    } else if (host=="codeberg.org") bytes+="/compare/"+to+"..."+from;
    else if (host=="bitbucket.org") bytes+="/pull-requests/new?source="+from;
    else if (host=="gitee.com") bytes+="/pulls/new?source="+from;
    else if (host=="gitea.org") bytes+="/compare/"+from;
    else bytes+="/pullrequestcreate?sourceRef="+from;
    return QString::fromUtf8(bytes);
}
}
