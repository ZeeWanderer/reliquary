module;
#include <QElapsedTimer>
#include <QProcess>
#include <functional>
#include <stdexcept>
#include <stop_token>

module reliquary.git.command;
import reliquary.git;

namespace reliquary::git {
Reader::Reader(const QString &directory,const QString &program,std::stop_token token,Index index)
    : path(directory), stop(token), executable(program), env(environment())
{
    if (index==Index::Isolated) {
        if (!scratch.emplace().isValid()) throw std::runtime_error("Cannot create the temporary index directory.");
        env.insert("GIT_INDEX_FILE", scratch->filePath("index"));
    }
    env.insert("GIT_PAGER", "cat");
    env.remove("GIT_CONFIG_PARAMETERS");
    env.remove("GIT_CONFIG_COUNT");
    env.remove("GIT_SHALLOW_FILE");
    env.remove("GIT_REPLACE_REF_BASE");
    env.remove("GIT_DIFF_OPTS");
    env.remove("GIT_EXTERNAL_DIFF");
}

void Reader::check() const
{
    if (stop.stop_requested()) throw std::runtime_error("Read cancelled.");
}

QByteArray Reader::read(QStringList args, int limit, bool allowMissing,
                         const std::function<void(QByteArrayView)> &consume, const QByteArray &input,bool rawChunks) const
{
    check();
    QProcess child;
    child.setWorkingDirectory(path);
    const bool opening=args.contains("--absolute-git-dir") && args.contains("--is-bare-repository");
    auto environment=env;
    if (opening) environment.insert("LC_ALL","C");
    child.setProcessEnvironment(environment);
    if (input.isEmpty()) child.setStandardInputFile(QProcess::nullDevice());
    if (!opening) child.setStandardErrorFile(QProcess::nullDevice());
    QStringList options{"--no-pager", "-c", "log.showSignature=false", "-c", "color.ui=false"};
    if (scratch) options << "-c" << "core.fsmonitor=false";
    child.setUnixProcessParameters(QProcess::UnixProcessFlag::CreateNewSession);
    child.start(executable, options + args, input.isEmpty() ? QIODevice::ReadOnly : QIODevice::ReadWrite);
    if (!child.waitForStarted(3000))
        throw std::runtime_error("Cannot start Git. Check the directory and Git installation.");

    if (!input.isEmpty()) {
        child.write(input);
        child.closeWriteChannel();
    }
    QElapsedTimer timer;
    timer.start();
    QByteArray data;
    const int timeout = consume ? 120000 : scratch ? 15000 : 45000;
    auto collect = [&] {
        data += child.readAllStandardOutput();
        if (!consume) return;
        int begin = 0;
        try {
            if (rawChunks) {
                if (!data.isEmpty()) consume(data);
                data.clear();
                return;
            }
            for (;;) {
                const auto end = data.indexOf('\n',begin);
                if (end<0) break;
                consume(QByteArrayView(data).sliced(begin,end-begin));
                begin = end+1;
            }
            data.remove(0,begin);
        } catch (...) {
            child.kill();
            child.waitForFinished(1000);
            throw;
        }
    };
    // Bound even a continuous stream. Only the active worker owns the child.
    while (child.state() != QProcess::NotRunning) {
        child.waitForReadyRead(25);
        collect();
        if (stop.stop_requested() || timer.elapsed() > timeout || data.size() > limit) {
            child.kill();
            child.waitForFinished(1000);
            check();
            if (timer.elapsed() > timeout) throw std::runtime_error("Git timed out. Retry when storage is available.");
            throw std::runtime_error("This result is too large to display.");
        }
    }
    collect();
    check();
    if (data.size() > limit) throw std::runtime_error("This result is too large to display.");
    if (opening && child.exitCode()!=0) {
        const auto line=child.readAllStandardError().split('\n').first();
        const QByteArray prefix="fatal: detected dubious ownership in repository at '";
        if (line.startsWith(prefix) && line.endsWith('\'')) {
            const auto root=line.sliced(prefix.size(),line.size()-prefix.size()-1);
            if (root.isValidUtf8()) throw OwnershipError(QString::fromUtf8(root));
        }
    }
    if (child.exitStatus() != QProcess::NormalExit ||
        (child.exitCode() && !(allowMissing && child.exitCode() == 1)))
        throw std::runtime_error("Git could not read this repository. Check local files and Git configuration.");
    return data;
}

QString Reader::line(QStringList args, bool allowMissing) const
{
    auto value = read(std::move(args), 65536, allowMissing);
    if (value.endsWith('\n')) value.chop(1);
    return QString::fromUtf8(value);
}
}
