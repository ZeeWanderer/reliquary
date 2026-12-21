module;
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonObject>
#include <QLockFile>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QSet>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QUrl>
#include <QVariantMap>
#include <stdexcept>
module tracker.git;
import tracker.store;

namespace tracker::git {
namespace {
QString diagnostic(const QByteArray &output, bool network)
{
    const auto text = QString::fromUtf8(output);
    if (text.contains("non-fast-forward") || text.contains("fetch first") ||
        text.contains("updates were rejected"))
        return "Push rejected. Reconcile the remote branch in Git, then push again. Your local commits are "
               "intact.";
    if (text.contains("Permission denied") || text.contains("Authentication failed") ||
        text.contains("could not read Username"))
        return "Authentication failed. Check access to the repository and unlock your SSH key, then retry.";
    if (text.contains("Host key verification failed"))
        return "SSH could not verify this host. Verify the host key outside Tracker before retrying.";
    if (text.contains("identity unknown") || text.contains("auto-detect email"))
        return "Set user.name and user.email in Git, then commit again.";
    if (text.contains("index.lock")) return "The Git index is busy. Finish the other Git operation and retry.";
    if (text.contains("failed to sign")) return "Git could not sign the commit. Check your signing agent.";
    if (text.contains("nothing to commit")) return "There are no catalogue changes to commit.";
    // Git, hooks and SSH may include URLs, credentials and arbitrary remote text.
    return network ? "Git could not reach or update the repository. Check its address and access permissions."
                   : "Git could not complete the operation. Check the repository and local Git configuration.";
}

class Git {
  public:
    explicit Git(QString directory) : root(QDir(directory).absolutePath()) {}
    const QString root;

    QByteArray call(QStringList args, QByteArray input = {}, bool network = false, bool optional = false) const
    {
        QProcess process;
        auto env = QProcessEnvironment::systemEnvironment();
        for (auto name : {"GIT_DIR", "GIT_COMMON_DIR", "GIT_WORK_TREE", "GIT_INDEX_FILE", "GIT_OBJECT_DIRECTORY",
                          "GIT_ALTERNATE_OBJECT_DIRECTORIES", "GIT_PREFIX", "GIT_NAMESPACE", "GIT_CONFIG",
                          "GIT_GLOB_PATHSPECS", "GIT_NOGLOB_PATHSPECS", "GIT_ICASE_PATHSPECS"})
            env.remove(name);
        env.insert("LC_ALL", "C");
        env.insert("GIT_LITERAL_PATHSPECS", "1");
        env.insert("GIT_OPTIONAL_LOCKS", "0");
        env.insert("GIT_TERMINAL_PROMPT", "0");
        env.insert("GIT_NO_LAZY_FETCH", "1");
        env.insert("GIT_ALLOW_PROTOCOL", network ? "ssh:https:file" : "");
        if (network) {
            if (env.value("SSH_ASKPASS").isEmpty()) {
                const auto helper = QStandardPaths::findExecutable("ksshaskpass");
                if (!helper.isEmpty()) env.insert("SSH_ASKPASS", helper);
            }
            if (!env.value("SSH_ASKPASS").isEmpty() && !env.contains("SSH_ASKPASS_REQUIRE"))
                env.insert("SSH_ASKPASS_REQUIRE", "prefer");
        }
        process.setProcessEnvironment(env);
        process.setWorkingDirectory(root);
        process.setUnixProcessParameters(QProcess::UnixProcessFlag::CreateNewSession);
        process.start("git", args);
        if (!process.waitForStarted(5000)) fail("Cannot start Git. Install the Git command-line tools.");
        if (!input.isEmpty()) process.write(input);
        process.closeWriteChannel();
        if (!process.waitForFinished(network ? 180000 : 45000)) {
            process.kill();
            process.waitForFinished();
            fail("Git timed out. Check the repository before retrying.");
        }
        if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) {
            if (optional && process.exitStatus() == QProcess::NormalExit && process.exitCode() == 1) return {};
            fail(diagnostic(process.readAllStandardError() + process.readAllStandardOutput(), network));
        }
        return process.readAllStandardOutput();
    }

    QString line(QStringList args, bool optional = false) const
    {
        auto data = call(args, {}, false, optional);
        if (data.endsWith('\n')) data.chop(1);
        return QString::fromUtf8(data);
    }

    bool ownRepository() const
    {
        const QFileInfo dot(root + "/.git");
        if (dot.isSymLink()) fail("The catalogue’s .git entry must not be a symbolic link.");
        if (!dot.exists()) return false;
        if (QFileInfo(line({"rev-parse", "--show-toplevel"})).canonicalFilePath() !=
            QFileInfo(root).canonicalFilePath())
            fail("The Git working tree must be rooted at this catalogue.");
        return true;
    }
};

bool acceptedAddress(const QString &value)
{
    if (value.isEmpty() || value.startsWith('-') || value.contains(QRegularExpression("[\\x00-\\x1f\\x7f]")))
        return false;
    if (QDir::isAbsolutePath(value)) return true;
    static const QRegularExpression scp(R"(^(?:[\w.\-]+@)?[\w.\-]+:(?![:/]{2})[^:\s]+$)");
    if (scp.match(value).hasMatch()) return true;
    const QUrl url(value, QUrl::StrictMode);
    if (!url.isValid() || url.hasQuery() || url.hasFragment() || !url.password().isEmpty()) return false;
    if (url.isLocalFile()) return url.host().isEmpty() && QDir::isAbsolutePath(url.toLocalFile());
    return !url.host().isEmpty() && !url.path().isEmpty() &&
           (url.scheme() == "ssh" || (url.scheme() == "https" && url.userInfo().isEmpty()));
}

void requireAddress(const QString &value)
{
    if (!acceptedAddress(value))
        fail("Use an SSH address, an HTTPS URL without credentials, or an absolute local repository path.");
}

struct Review {
    Report report;
    QByteArray paths, untracked;
    QString branch, remote, target, head;
};

void destination(const Git &git, Review &r)
{
    auto &view = r.report.details;
    r.remote = git.line({"config", "--get", "branch." + r.branch + ".remote"}, true);
    r.target = git.line({"config", "--get", "branch." + r.branch + ".merge"}, true);
    const auto remotes = git.line({"remote"}).split('\n', Qt::SkipEmptyParts);
    if (r.remote.isEmpty()) {
        if (remotes.contains("origin"))
            r.remote = "origin";
        else if (remotes.size() == 1)
            r.remote = remotes.first();
    }
    if (r.remote.isEmpty()) {
        view["canAddOrigin"] = true;
        return;
    }
    if (r.target.isEmpty()) r.target = "refs/heads/" + r.branch;
    if (!remotes.contains(r.remote) || !r.target.startsWith("refs/heads/") || r.remote.startsWith('-') ||
        git.line({"config", "--bool", "--get", "remote." + r.remote + ".mirror"}, true) == "true") {
        view["remoteIssue"] = "Set a single, non-mirrored branch remote in Git to enable push.";
        return;
    }
    const auto url = git.line({"remote", "get-url", "--push", "--all", r.remote});
    if (!acceptedAddress(url)) {
        view["remoteIssue"] = "Configure one push address without embedded credentials.";
        return;
    }
    view["remote"] = r.remote;
    view["url"] = url;
    view["target"] = r.target.mid(11);
}

Review inspect(const Git &git)
{
    Review r;
    auto &view = r.report.details;
    if (QStandardPaths::findExecutable("git").isEmpty()) {
        view["missingGit"] = true;
        return r;
    }
    if (!git.ownRepository()) {
        view["canInit"] = true;
        return r;
    }
    view["repository"] = true;
    const auto raw =
        git.call({"status", "--porcelain=v2", "--branch", "-z", "--no-renames", "--untracked-files=all"});
    static const QRegularExpression card(R"(^cards/[0-9a-f]{8}-(?:[0-9a-f]{4}-){3}[0-9a-f]{12}\.json\z)");
    int added = 0, edited = 0, removed = 0, setup = 0, excluded = 0;
    QSet<QByteArray> included;
    QCryptographicHash hash(QCryptographicHash::Sha256);
    for (const auto &record : raw.split('\0')) {
        if (record.isEmpty()) continue;
        if (record.startsWith("# branch.head ")) r.branch = QString::fromUtf8(record.mid(14));
        if (record.startsWith("# branch.oid ")) r.head = QString::fromLatin1(record.mid(13));
        if (record.startsWith("# branch.ab ")) {
            const auto counts = record.split(' ');
            view["ahead"] = counts.value(2).toInt();
            view["behind"] = -counts.value(3).toInt();
        }
        if (record.startsWith("# ")) continue;
        if (record.startsWith("u ")) {
            view["problem"] = "Resolve the merge conflicts in Git before committing.";
            continue;
        }
        const bool untracked = record.startsWith("? ");
        if (!untracked && !record.startsWith("1 ")) {
            ++excluded;
            continue;
        }
        const auto path = untracked ? record.mid(2) : record.mid(record.lastIndexOf(' ') + 1);
        const bool isCard = card.match(QString::fromUtf8(path)).hasMatch();
        if ((!isCard && path != "tracker.json" && path != ".gitignore" && path != ".gitattributes") ||
            (!untracked && record.count(' ') != 8)) {
            ++excluded;
            continue;
        }
        const auto xy = record.mid(2, 2);
        // A staged deletion followed by a new file at the same path is
        // reported as two records, unlike a regular partially staged edit.
        if (included.contains(path) || (!untracked && xy[0] != '.' && xy[1] != '.'))
            view["problem"] =
                "A catalogue file is partially staged. Finish staging or unstaging it in Git first.";
        if (included.contains(path)) continue;
        included.insert(path);
        if (!isCard)
            ++setup;
        else if (untracked || xy.contains('A'))
            ++added;
        else if (xy.contains('D'))
            ++removed;
        else
            ++edited;
        r.paths += path + '\0';
        if (untracked) r.untracked += path + '\0';
        hash.addData(record);
        QFile file(git.root + "/" + QString::fromUtf8(path));
        const QFileInfo info(file);
        if (info.isSymLink() ||
            (info.exists() && (!info.isFile() || !file.open(QIODevice::ReadOnly) || !hash.addData(&file))))
            view["problem"] = "Cannot commit a link or unreadable catalogue file.";
    }
    const bool initial = r.head == "(initial)";
    if (r.branch.isEmpty() || r.branch == "(detached)")
        view["problem"] = "Check out a branch in Git first.";
    else
        destination(git, r);
    view["branch"] = r.branch;
    view["head"] = initial ? QString{} : r.head.left(10);
    view["added"] = added;
    view["edited"] = edited;
    view["removed"] = removed;
    view["setup"] = setup;
    view["excluded"] = excluded;
    view["count"] = added + edited + removed + setup;
    const auto cards = [](int count) { return QString::number(count) + (count == 1 ? " card" : " cards"); };
    if (initial) {
        view["title"] = added ? "init(catalogue): track " + cards(added) : "init(catalogue): start tracking";
    } else {
        QStringList actions;
        if (added) actions << "add " + cards(added);
        if (edited) actions << "edit " + cards(edited);
        if (removed) actions << "remove " + cards(removed);
        view["title"] = actions.isEmpty() ? "chore(catalogue): update setup files"
                                          : "update(catalogue): " + actions.join(", ");
    }
    hash.addData(r.head.toUtf8());
    hash.addData(r.branch.toUtf8());
    for (const auto key : {"remote", "target", "url"}) {
        hash.addData(QByteArray(1, '\0'));
        hash.addData(view.value(key).toString().toUtf8());
    }
    r.report.snapshot = hash.result();
    return r;
}

void validateFolder(const QString &path)
{
    QStringList errors;
    Store(path, Store::Mode::Existing).load(errors);
    if (!errors.isEmpty())
        fail(QString("Fix %1 unreadable or invalid card files before continuing.").arg(errors.size()));
}

void init(const Git &git)
{
    if (git.ownRepository()) return;
    Store existing(git.root, Store::Mode::Existing);
    git.call({"init", "--quiet", "."});
}

QString commit(const Git &git, const Request &request)
{
    if (request.argument.trimmed().isEmpty() || request.argument.size() > 180 ||
        request.argument.contains(QRegularExpression("[\\x00-\\x1f\\x7f]")))
        fail("Enter a single commit title.");
    QLockFile lock(git.root + "/.write.lock");
    if (!lock.tryLock(2000)) fail("The catalogue is busy. Retry after saving.");
    const auto review = inspect(git);
    if (review.report.snapshot != request.reviewed || !review.report.details.value("repository").toBool())
        fail("The catalogue changed. Review the new totals and commit again.");
    if (review.report.details.contains("problem")) fail(review.report.details.value("problem").toString());
    if (review.paths.isEmpty()) fail("No catalogue changes to commit.");
    validateFolder(git.root);
    // Let Git handle its real index and hooks. Only new paths need an
    // intent-to-add entry. --only preserves staged work outside the scope.
    if (!review.untracked.isEmpty())
        git.call({"add", "--intent-to-add", "--pathspec-from-file=-", "--pathspec-file-nul"}, review.untracked);
    git.call(
        {"commit", "--only", "-m", request.argument.trimmed(), "--pathspec-from-file=-", "--pathspec-file-nul"},
        review.paths);
    return "Committed locally as " + git.line({"rev-parse", "--short", "HEAD"}) + ".";
}

QString push(const Git &git, const Request &request)
{
    const auto review = inspect(git);
    const auto &view = review.report.details;
    if (review.report.snapshot != request.reviewed || !view.contains("url") ||
        view.value("head").toString().isEmpty() || view.contains("problem"))
        fail("Review the current branch and push destination again.");
    git.call({"push", "--porcelain", "--set-upstream", "--no-follow-tags", "--recurse-submodules=no", "--",
              review.remote, "refs/heads/" + review.branch + ":" + review.target},
             {}, true);
    return "Pushed " + review.branch + " to " + review.remote + ".";
}

QString folder(const Request &request)
{
    const auto path = QDir::cleanPath(request.destination.trimmed());
    if (!QDir::isAbsolutePath(path)) fail("Choose an absolute folder path.");
    if (request.action == Action::Open) {
        if (!QFileInfo::exists(path + "/tracker.json")) fail("Choose a folder containing tracker.json.");
        Store existing(path);
        validateFolder(path);
        return path;
    }
    const QFileInfo target(path);
    if (target.exists() || target.isSymLink())
        fail("Choose a new folder name. Existing folders are left intact.");
    if (!target.dir().exists()) fail("Choose an existing parent folder.");
    if (request.action == Action::Clone) requireAddress(request.argument);
    // Clone and validate in a private sibling. A failed transfer or an
    // unrelated repository cannot replace the current catalogue.
    QTemporaryDir temporary(target.dir().filePath(".tracker-XXXXXX"));
    if (!temporary.isValid()) fail("Cannot create a folder here.");
    const Git git(temporary.path());
    if (request.action == Action::Clone) {
        git.call({"clone", "--quiet", "--no-recurse-submodules", "--no-local", "--", request.argument, "."}, {},
                 true);
        if (!QFileInfo::exists(git.root + "/tracker.json") || !git.ownRepository())
            fail("This repository does not contain a Tracker catalogue.");
    }
    // Empty cards directories are absent from a fresh checkout.
    Store catalogue(git.root);
    validateFolder(git.root);
    if (request.action == Action::Create && !QStandardPaths::findExecutable("git").isEmpty()) init(git);
    if (QFileInfo::exists(path) || !QDir().rename(temporary.path(), path))
        fail("Cannot move the new catalogue into place.");
    temporary.setAutoRemove(false);
    return path;
}
}

Report run(const Request &request)
{
    const Git git(request.root);
    Report report;
    try {
        switch (request.action) {
        case Action::Inspect:
            return inspect(git).report;
        case Action::Initialize:
            init(git);
            report.message = "Initialized a local repository. Commit when ready.";
            break;
        case Action::Commit:
            report.message = commit(git, request);
            break;
        case Action::AddOrigin:
            requireAddress(request.argument);
            if (!git.ownRepository()) fail("Initialize the catalogue repository first.");
            git.call({"remote", "add", "--", "origin", request.argument});
            report.message = "Added origin locally. Push when ready.";
            break;
        case Action::Push:
            report.message = push(git, request);
            break;
        case Action::Clone:
        case Action::Create:
        case Action::Open:
            report.opened = folder(request);
            return report;
        }
    } catch (const std::exception &e) {
        report.failed = true;
        report.message = QString::fromUtf8(e.what());
        if (request.action == Action::Inspect) return report;
    }
    try {
        const auto current = inspect(git).report;
        report.details = current.details;
        report.snapshot = current.snapshot;
    } catch (const std::exception &e) {
        if (!report.failed) {
            report.message += " " + QString::fromUtf8(e.what());
            report.failed = true;
        }
    }
    return report;
}
}
