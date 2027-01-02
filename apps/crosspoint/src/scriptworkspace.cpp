#include "scriptstudio.h"
#include "desk.h"
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileSystemWatcher>
#include <QProcess>
#include <QSaveFile>
#include <QStandardPaths>
#include <stop_token>
#include <utility>
import crosspoint.scripts;
import reliquary.jobs;

namespace
{
bool folder(const QString &path, bool create)
{
    const QFileInfo info(path);
    if (info.isSymLink()) return false;
    if (info.exists()) return info.isDir();
    return create && QDir().mkpath(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
}

bool seed(const QString &path, const QByteArray &data)
{
    // A draft can outlive the window or be open in another process.
    const QFileInfo info(path);
    if (info.isSymLink()) return false;
    if (info.exists()) return info.isFile();
    QFile out(path);
    if (!out.open(QIODevice::WriteOnly | QIODevice::NewOnly)) return false;
    if (out.write(data) == data.size() && out.flush()) return true;
    out.remove();
    return false;
}

bool prepare(const QString &dir, const QString &source)
{
    if (!folder(dir + "/library", true) || !folder(dir + "/.vscode", true)) return false;
    for (const auto &file : {QStringLiteral("/.luarc.json"), QStringLiteral("/.vscode/extensions.json"),
                             QStringLiteral("/library/crosspoint.lua")}) {
        QFile resource(":/lua" + file);
        if (!resource.open(QIODevice::ReadOnly)) return false;
        const auto bytes = resource.readAll();
        const auto path = dir + file;
        if (file.endsWith(".json")) {
            if (!seed(path, bytes)) return false;
        } else {
            // Refresh only the generated API declarations when Crosspoint changes.
            if (QFileInfo(path).isSymLink()) return false;
            QSaveFile out(path);
            if (!out.open(QIODevice::WriteOnly) || out.write(bytes) != bytes.size() || !out.commit()) return false;
        }
    }
    return seed(dir + "/script.lua", source.toUtf8());
}

bool launch(const QString &dir, const QString &file, int line)
{
    auto program = qEnvironmentVariable("CROSSPOINT_EDITOR");
    if (program.isEmpty()) program = QStandardPaths::findExecutable("codium");
    if (program.isEmpty()) program = QStandardPaths::findExecutable("code");
    if (program.isEmpty()) return false;
    const auto name = QFileInfo(program).fileName();
    QStringList args{file};
    if (name == "codium" || name == "code" || name == "code-insiders")
        args = {dir, "--goto", file + ":" + QString::number(line)};
    return QProcess::startDetached(program, args, dir);
}
}

void ScriptStudio::detach()
{
    delete std::exchange(watcher, nullptr);
}

void ScriptStudio::workspace(const QString &id, int line)
{
    namespace jobs = reliquary::jobs;
    if (working || process || !loaded || !entries.contains(id)) return;
    const bool edit = line > 0;
    // IDs are canonical UUIDs in the validated book. Titles never become paths.
    const auto root = host->directory.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::CacheLocation)
                                                : host->directory;
    const auto base = root + "/workspaces";
    const auto dir = base + "/" + id;
    const auto file = dir + "/script.lua";
    working = jobs::submit(this, "crosspoint.script.workspace", edit ? jobs::Lane::Write : jobs::Lane::Io,
        jobs::Priority::Visible, [this, base, dir, file, line, edit, saved=source(id)](std::stop_token) {
            QString issue, text;
            bool fallback = false;
            if (!folder(base, edit) || !folder(dir, edit) || (edit && !prepare(dir, saved)))
                issue = "Check the script folder and its permissions, then try again.";
            else if (auto data = crosspoint::scripts::loadFile(QUrl::fromLocalFile(file))) {
                text = *data;
                fallback = edit && !launch(dir, file, line);
            } else {
                issue = "Cannot load script.lua. Use a regular UTF-8 file up to 128 KiB, then reload.";
            }
            return [this, dir, file, text, issue, fallback] {
                if (issue.isEmpty()) {
                    if (!watcher) {
                        watcher = new QFileSystemWatcher(this);
                        connect(watcher, &QFileSystemWatcher::directoryChanged, this, &ScriptStudio::fileChanged);
                        connect(watcher, &QFileSystemWatcher::fileChanged, this, &ScriptStudio::fileChanged);
                    }
                    // Atomic saves replace the inode and invalidate the file watch.
                    if (watcher->directories().isEmpty()) watcher->addPath(dir);
                    if (watcher->files().isEmpty()) watcher->addPath(file);
                    if (fallback) QDesktopServices::openUrl(QUrl::fromLocalFile(dir));
                }
                working = false;
                emit busyChanged();
                emit workspaceReady(text, issue.isEmpty() ? file : QString{}, issue);
            };
        }, {.onFailure=[this] {
            working = false;
            emit busyChanged();
            emit workspaceReady({}, {}, "Could not open the working copy. Check the folder and retry.");
        }});
    emit busyChanged();
    if (!working) emit workspaceReady({}, {}, "File service busy. Try again.");
}
