#include "sessionpipe.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QJsonDocument>
#include <QPointer>
#include <QThread>
#include <QTimer>
import reliquary.jobs;

namespace {
constexpr qsizetype maxFrame = 512 * 1024;
constexpr qsizetype maxFriends = 20000;
}

SessionPipe::SessionPipe()
{
    setStandardErrorFile(nullDevice());
    connect(this,&QProcess::readyReadStandardOutput,this,&SessionPipe::drain);
    connect(this,&QProcess::finished,this,[this] {
        ended = true;
        drain();
    });
    connect(this,&QProcess::errorOccurred,this,[this](ProcessError error) {
        if (error!=FailedToStart) return;
        if (retired) thread()->quit();
        else emit stopped(true);
    });
    auto *loop = new QThread(qApp);
    loop->setObjectName("Multitap session");
    moveToThread(loop);
    connect(loop,&QThread::finished,this,&QObject::deleteLater);
    connect(loop,&QThread::finished,loop,&QObject::deleteLater);
    loop->start();
    // The window can go away while the helper is still releasing seats.
    // Join only after the GUI event loop exits, while Qt can still pump EOF.
    reliquary::jobs::beforeDrain([retiring=QPointer<QThread>(loop)] {
        if (retiring) retiring->wait();
    });
}

void SessionPipe::launch(const QString &path, const QStringList &arguments)
{
    waiting = ended = rejected = false;
    directory = {};
    total = 0;
    start(path,arguments);
}

void SessionPipe::shutdown()
{
    retired = true;
    if (state()==NotRunning) return thread()->quit();
    closeWriteChannel();
    QTimer::singleShot(3000,this,[this] {
        if (state()!=NotRunning) kill();
    });
}

void SessionPipe::acknowledge()
{
    waiting = false;
    drain();
}

void SessionPipe::reject()
{
    rejected = true;
    directory = {};
    if (state()!=NotRunning) kill();
}

void SessionPipe::drain()
{
    if (retired) {
        readAllStandardOutput();
        if (ended) thread()->quit();
        return;
    }
    // Limit even an unterminated line. The normal producer emits directory
    // pages and small control frames, never an unbounded dump.
    if (bytesAvailable()>8*maxFrame) reject();
    if (waiting) return;
    QElapsedTimer elapsed;
    elapsed.start();
    QList<QJsonObject> batch;
    qsizetype bytes = 0;
    for (int n=0;n<16 && !rejected && canReadLine();++n) {
        const auto line = readLine(maxFrame+1);
        if (!line.endsWith('\n')) { reject(); break; }
        bytes += line.size();
        auto frame = QJsonDocument::fromJson(line).object();
        if (frame.contains("friends")) {
            const auto rows = frame.value("friends").toArray();
            const int offset = frame.value("offset").toInt();
            const int count = frame.value("total").toInt(rows.size());
            const auto owner = frame.value("owner").toString();
            if (!offset) {
                directory = {};
                total = count;
                account = owner;
            }
            if (count<0 || count>maxFriends || count!=total || owner!=account ||
                offset!=directory.size() || offset+rows.size()>count) {
                reject();
                break;
            }
            for (const auto &row : rows) directory.append(row);
            if (directory.size()==count) {
                frame.insert("friends",directory);
                directory = {};
                batch.append(frame);
            }
        } else if (!frame.isEmpty()) batch.append(frame);
        if (bytes>=maxFrame || elapsed.nsecsElapsed()>=1000000) break;
    }
    if (!rejected && !canReadLine() && bytesAvailable()>maxFrame) reject();
    if (rejected) readAllStandardOutput();
    if (!batch.isEmpty()) {
        waiting = true;
        emit frames(batch);
    } else if (!rejected && canReadLine()) {
        QTimer::singleShot(0,this,&SessionPipe::drain);
    } else if (ended) {
        ended = false;
        emit stopped(false);
    }
}
