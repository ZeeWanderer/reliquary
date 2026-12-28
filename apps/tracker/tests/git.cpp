#include "drawer.h"
#include "gitpanel.h"
#include <QDir>
#include <QFile>
#include <QProcess>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSettings>
#include <QTemporaryDir>
#include <QTest>
import tracker.git;
import tracker.store;

#define check(condition)                                                                                         \
    do {                                                                                                         \
        if (!(condition)) qFatal("Git check failed at %d: %s", __LINE__, #condition);                            \
    } while (false)

namespace {
using namespace tracker::git;
QByteArray git(const QString &root, const QStringList &arguments)
{
    QProcess process;
    process.setWorkingDirectory(root);
    process.start("git", arguments);
    if (!process.waitForFinished(5000) || process.exitCode())
        qFatal("Git fixture failed: %s", process.readAllStandardError().constData());
    return process.readAllStandardOutput().trimmed();
}

void write(const QString &path, const QByteArray &content)
{
    QFile file(path);
    check(file.open(QIODevice::WriteOnly));
    check(file.write(content) == content.size());
}

Report success(const Request &request)
{
    auto result = run(request);
    if (result.failed) qFatal("Git action failed: %s", qPrintable(result.message));
    return result;
}

void checkScope(const QString &base)
{
    git(base, {"init", "-q"});
    const auto root = base + "/existing";
    tracker::Store catalogue(root);
    check(!tracker::Store(root).created());
    check(success({Action::Inspect, root}).details["canInit"].toBool());
    check(!QFile::exists(root + "/.git"));
    check(QFile::link(base + "/.git",root + "/.git"));
    check(run({Action::Inspect,root}).failed);
    check(QFile::remove(root + "/.git"));
    const auto initial = success({Action::Initialize, root});
    check(initial.details["setup"] == 3 && initial.details["head"].toString().isEmpty());
    check(git(base, {"ls-files"}).isEmpty());
    check(run({Action::Commit, root, "two\nlines", {}, initial.snapshot}).failed);
    check(run({Action::AddOrigin, root, "https://me:secret@example.org/project"}).failed);
    check(run({Action::AddOrigin, root, "ext::command"}).failed);
    check(git(root, {"remote"}).isEmpty());
    const auto created = base + "/new";
    check(success({Action::Create, root, {}, created}).opened == created);
    check(success({Action::Inspect, created}).details["repository"].toBool());
    check(success({Action::Open, root, {}, created}).opened == created);
    check(run({Action::Create, root, {}, created}).failed);

    const auto folders = created + "/folders.json";
    write(folders, R"({"version":1,"folders":[{}]})");
    const auto invalid = success({Action::Inspect, created});
    check(invalid.details["folders"].toBool());
    check(run({Action::Open, root, {}, created}).failed);
    check(run({Action::Commit, created, "invalid folders", {}, invalid.snapshot}).failed);
    check(git(created, {"ls-files"}).isEmpty());
    write(folders, R"({"version":1,"folders":[]})");
    const auto valid = success({Action::Inspect, created});
    success({Action::Commit, created, "initial catalogue", {}, valid.snapshot});
    check(git(created, {"show", "HEAD:folders.json"}) == R"({"version":1,"folders":[]})");
    // The shared reader must preserve the entire tracked path, even across
    // spaces and newlines. A matching suffix is outside the catalogue.
    const auto unrelated=QStringLiteral("unrelated\nfile tracker.json");
    write(created+"/"+unrelated,"before");
    git(created, {"add","--",unrelated});
    git(created, {"commit","-qm","Unrelated path"});
    write(created+"/"+unrelated,"after");
    const auto scoped=success({Action::Inspect,created});
    check(scoped.details["count"]==0 && scoped.details["excluded"]==1);
    write(folders, "{");
    git(created, {"commit", "-qam", "invalid external edit"});
    const auto badClone = base + "/broken-folders";
    check(run({Action::Clone, root, created, badClone}).failed);
    check(!QFile::exists(badClone));

    write(base + "/README", "Not a catalogue");
    git(base, {"add", "README"});
    git(base, {"commit", "-qm", "fixture"});
    const auto refused = base + "/invalid";
    check(run({Action::Clone, root, base, refused}).failed);
    check(!QFile::exists(refused));
    check(!QFile::exists(base + "/tracker.json"));
    const auto path = qgetenv("PATH");
    qputenv("PATH", "/nonexistent");
    const auto offline = base + "/offline";
    check(success({Action::Create, root, {}, offline}).opened == offline);
    check(success({Action::Inspect, offline}).details["missingGit"].toBool());
    check(!QFile::exists(offline + "/.git"));
    qputenv("PATH", path);
}

void checkSsh(const QString &base, const QString &root, const QString &remote)
{
    // Exercise Git's actual SSH transport without using a key or a network.
    const auto stub = base + "/fixture-ssh";
    write(stub, R"(#!/bin/sh
set -eu
test "$SSH_AUTH_SOCK" = /fixture/agent
test "$SSH_ASKPASS" = /fixture/prompt
test "$SSH_ASKPASS_REQUIRE" = prefer
test "$GIT_TERMINAL_PROMPT" = 0
test "$1" = git@tracker.invalid
case "$2" in
  "git-upload-pack 'catalogue.git'") exec git-upload-pack "$FIXTURE_REMOTE" ;;
  "git-receive-pack 'catalogue.git'") exec git-receive-pack "$FIXTURE_REMOTE" ;;
  *) exit 1 ;;
esac
)");
    check(QFile::setPermissions(stub, QFile::ReadOwner | QFile::ExeOwner));
    qunsetenv("GIT_SSH_COMMAND");
    qputenv("GIT_SSH", stub.toUtf8());
    qputenv("GIT_SSH_VARIANT", "simple");
    qputenv("SSH_AUTH_SOCK", "/fixture/agent");
    qputenv("SSH_ASKPASS", "/fixture/prompt");
    qunsetenv("SSH_ASKPASS_REQUIRE");
    qputenv("FIXTURE_REMOTE", remote.toUtf8());
    const auto copy = base + "/ssh-copy";
    const QString address = "git@tracker.invalid:catalogue.git";
    success({Action::Clone, root, address, copy});
    const auto review = success({Action::Inspect, copy});
    check(review.details["url"] == address);
    git(copy, {"remote", "set-url", "--push", "origin", "git@tracker.invalid:other.git"});
    check(run({Action::Push, copy, {}, {}, review.snapshot}).message.contains("Review"));
    git(copy, {"remote", "set-url", "--push", "origin", address});
    success({Action::Push, copy, {}, {}, review.snapshot});
}

void checkUpdates(const QString &root, const QString &copy, const QString &remote, const QString &card)
{
    const auto file = copy + "/" + card;
    QFile input(file);
    check(input.open(QIODevice::ReadOnly));
    const auto bytes = input.readAll();
    input.close();
    write(file, bytes + " ");
    auto edit = success({Action::Inspect, copy});
    check(edit.details["edited"] == 1);
    write(file, bytes + "  ");
    auto stale = run({Action::Commit, copy, "update(catalogue): edit card", {}, edit.snapshot});
    check(stale.failed && stale.snapshot != edit.snapshot);
    git(copy, {"add", card});
    write(file, bytes + "   ");
    const auto partial = success({Action::Inspect, copy});
    check(partial.details.contains("problem"));
    check(run({Action::Commit, copy, "update(catalogue): edit card", {}, partial.snapshot}).failed);
    check(git(copy, {"diff", "--cached", "--name-only"}) == card.toUtf8());
    check(!git(copy, {"diff", "--name-only"}).isEmpty());
    git(copy, {"add", card});
    const auto staged = success({Action::Inspect, copy});
    const auto updated =
        success({Action::Commit, copy, staged.details.value("title").toString(), {}, staged.snapshot});
    check(updated.details["ahead"] == 1);
    success({Action::Push, copy, {}, {}, updated.snapshot});
    const auto head = git(remote, {"rev-parse", "HEAD"});
    check(QFile::remove(root + "/" + card));
    const auto deletion = success({Action::Inspect, root});
    check(deletion.details["removed"] == 1);
    const auto deleted = success({Action::Commit, root, "update(catalogue): remove card", {}, deletion.snapshot});
    const auto rejected = run({Action::Push, root, {}, {}, deleted.snapshot});
    check(rejected.failed && rejected.message.contains("rejected"));
    check(git(remote, {"rev-parse", "HEAD"}) == head);
    check(git(root, {"log", "-1", "--format=%s"}) == "update(catalogue): remove card");
    check(git(root, {"diff", "--cached", "--name-only"}) == "unrelated.txt");
}
}

void checkGit(QQuickWindow *window, Drawer &drawer, const QString &capture)
{
    for (const auto &name : git(drawer.path(), {"rev-parse", "--local-env-vars"}).split('\n'))
        qunsetenv(name.constData());
    qputenv("GIT_CONFIG_NOSYSTEM", "1");
    qputenv("GIT_CONFIG_GLOBAL", "/dev/null");
    qputenv("GIT_AUTHOR_NAME", "Tracker Test");
    qputenv("GIT_AUTHOR_EMAIL", "tracker@example.invalid");
    qputenv("GIT_COMMITTER_NAME", "Tracker Test");
    qputenv("GIT_COMMITTER_EMAIL", "tracker@example.invalid");
    QTemporaryDir sandbox;
    check(sandbox.isValid());
    const auto root = drawer.path(), remote = sandbox.filePath("private repository.git"),
               copy = sandbox.filePath("clone");
    auto *panel = qobject_cast<GitPanel *>(drawer.gitPanel());
    check(panel && !window->findChild<QObject *>("gitSheet"));
    auto wait = [&] {
        check(QTest::qWaitFor([&] { return panel->activity().isEmpty(); }));
        if (panel->failed()) qFatal("Git panel failed: %s", qPrintable(panel->message()));
        QTest::qWait(40);
    };
    auto item = [&](const char *name) {
        auto *button = window->findChild<QQuickItem *>(name);
        if (!button) qFatal("Missing %s", name);
        return button;
    };
    auto click = [&](const char *name) {
        auto *button = item(name);
        QTest::qWait(45);
        if (!button->isVisible() || !button->isEnabled()) qFatal("Cannot click %s", name);
        QTest::mouseClick(window, Qt::LeftButton, {},
                          button->mapToScene(button->boundingRect().center()).toPoint());
    };

    drawer.reload();
    drawer.watch();
    wait();
    check(panel->details()["repository"].toBool());
    check(drawer.edit({{"title", "Sample"}, {"status", "active"}, {"kind", "novel"}}, true));
    const auto card = "cards/" + drawer.current()["id"].toString() + ".json";
    write(root + "/unrelated.txt", "personal file");
    git(root, {"add", "unrelated.txt"});
    window->resize(window->minimumSize());
    click("menuKey");
    click("catalogueGit");
    wait();
    auto *sheet = window->findChild<QObject *>("gitSheet");
    check(sheet && sheet->property("visible").toBool());
    check(panel->details()["added"] == 1 && panel->details()["excluded"] == 1);
    check(item("gitTitle")->property("text") == "init(catalogue): track 1 card");
    if (!capture.isEmpty()) check(window->grabWindow().save(capture));
    click("gitCommit");
    wait();
    check(panel->details()["count"] == 0);
    check(git(root, {"ls-tree", "-r", "--name-only", "HEAD"}) ==
          (".gitattributes\n.gitignore\n" + card + "\ntracker.json").toUtf8());
    check(git(root, {"diff", "--cached", "--name-only"}) == "unrelated.txt");
    check(git(root, {"log", "-1", "--format=%B"}) == "init(catalogue): track 1 card");

    git(sandbox.path(), {"init", "-q", "--bare", remote});
    click("gitOrigin");
    check(item("gitAddress")->setProperty("text", remote));
    click("gitSubmit");
    wait();
    check(panel->details()["url"] == remote);
    click("gitPush");
    check(sheet->property("page") == "push");
    check(git(remote, {"for-each-ref"}).isEmpty());
    click("gitSubmit");
    wait();
    check(git(remote, {"rev-parse", "HEAD"}) == git(root, {"rev-parse", "@{upstream}"}));
    click("gitClone");
    check(item("gitAddress")->setProperty("text", remote));
    check(item("gitFolder")->setProperty("text", copy));
    click("gitSubmit");
    wait();
    check(QTest::qWaitFor([&] { return !drawer.loading() && drawer.path() == copy; }));
    check(!sheet->property("visible").toBool() && drawer.total() == 1);
    check(QTest::qWaitFor([&] { return QSettings("tracker", "tracker").value("catalogue") == copy; }));
    check(run({Action::Clone, root, remote, copy}).failed);
    checkUpdates(root, copy, remote, card);
    checkScope(sandbox.path());
    checkSsh(sandbox.path(), root, remote);
}
