#include "workspace.h"
#include <QClipboard>
#include <QIcon>
#include <QImageReader>
#include <QBuffer>
#include <QFontDatabase>
#include <QCache>
#include <QLocale>
#include <QRegularExpression>
#include <QSet>
#include <QUrl>
#include <QUuid>
#include <QGuiApplication>
#include <QFile>
#include <QTemporaryDir>
#include <QCryptographicHash>
#include <QDateTime>
#include <QElapsedTimer>
#include <QDesktopServices>
#include <QDir>
#include <QFutureWatcher>
#include <QJsonDocument>
#include <QProcess>
#include <QPromise>
#include <QSettings>
#include <QSocketNotifier>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTimer>
#include <algorithm>
#include <functional>
#include <stop_token>
#include <stdexcept>

import refspec.git;
import refspec.tools;
import refspec.requests;
import reliquary.settings;

namespace jobs = reliquary::jobs;

namespace {
using Delivery = std::function<void()>;
using Read = std::function<Delivery(std::stop_token)>;
struct Result {
    QString output, error;
};
struct Position {
    QString section = "dashboard";
    QByteArray path;
    bool staged = false;
    QString stash;
    QByteArray stashPath;
    // Retain the last count while rechecking a previously open worktree.
    QString countedHead;
    int changes = -1;
};
QString key(const QString &path, const QString &branch)
{
    return "drafts/"+QString::fromLatin1(QCryptographicHash::hash(path.toUtf8()+'\0'+branch.toUtf8(),
                                                                 QCryptographicHash::Sha256).toHex());
}
QString iconData(const QImage &image)
{
    QBuffer buffer;
    buffer.open(QIODevice::WriteOnly);
    if (!image.isNull() && image.save(&buffer,"PNG"))
        return "data:image/png;base64,"+QString::fromLatin1(buffer.data().toBase64());
    return {};
}

QString themeIcon(const QString &name)
{
    // The platform theme and pixmap cache belong to the GUI thread.
    static QCache<QString,QString> icons(32);
    if (const auto *saved=icons.object(name)) return *saved;
    const auto icon=QIcon::fromTheme(name);
    const auto value=icon.isNull()?QString{}:iconData(icon.pixmap(40,40).toImage());
    icons.insert(name,new QString(value));
    return value;
}

QVariantList editorIcons(const QString &preferred,const QString &path)
{
    auto tools=refspec::editorMenu(preferred,path);
    for (auto &value : tools) {
        auto item=value.toMap();
        const auto icon=item.value("icon").toString();
        if (!QDir::isAbsolutePath(icon)) continue;
        QImageReader reader(icon);
        const auto size=reader.size();
        if (size.isValid()) reader.setScaledSize(size.scaled(40,40,Qt::KeepAspectRatio));
        item["image"]=iconData(reader.read());
        value=item;
    }
    return tools;
}

QString projectKey(const QString &path)
{
    return "overrides/"+QString::fromLatin1(path.toUtf8().toHex());
}

QVariantList entries(const refspec::Snapshot &state)
{
    QVariantList rows;
    for (const auto &f : state.entries)
        rows << QVariantMap{{"path",refspec::displayPath(f.path)},{"status",f.status},
                            {"partial",f.partial},{"staged",f.staged},{"conflict",f.conflict},
                            {"name",f.path.isValidUtf8() ? QString::fromUtf8(f.path) : QString{}},{"index",rows.size()}};
    return rows;
}
QVariantList fileRows(const refspec::Details &details)
{
    QVariantList rows;
    for (const auto &f : details.paths)
        rows << QVariantMap{{"path",refspec::displayPath(f.after)},{"name",f.after.isValidUtf8() ? QString::fromUtf8(f.after) : QString{}},{"status",f.status},{"index",rows.size()}};
    return rows;
}
}

struct Workspace::State {
    Workspace &ui;
    reliquary::Settings settings;
    bool remember = false, bare = false, busy = false, writing = false, stale = false, recovered = false;
    QString root, branch, head, owner, error, previewError, notice, draft;
    bool scanning=false;
    QString afterScan;
    QVariantMap afterTarget;
    bool inspectCheckout=false, modulesDue=false;
    QHash<QString,Position> positions;
    QString gitDir, commonDir;
    QHash<QString,int> stashCounts;
    QHash<QByteArray,QString> resolutions;
    QByteArray resolutionKey() const
    {
        if (selected<0 || !preview.editable) return {};
        const auto &entry = snapshot.entries.at(selected);
        return root.toUtf8()+'\0'+entry.path+'\0'+entry.stamp+'\0'+snapshot.location.index;
    }
    QVariantMap incidents, recoveries;
    QStringList log;
    QString projectGroup,initializeAfterOpen;
    QVariantMap prefs, context, options, diff;
    bool loadingOptions = false, saving=false;
    int request = 0;
    QHash<QString,QVariantMap> temporary;
    QVariantMap readPreferences(const QString &key) const
    {
        auto result=remember ? QJsonDocument::fromJson(settings.value(key).toByteArray()).toVariant().toMap()
                             : temporary.value(key);
        return normalized(key,std::move(result));
    }
    static QVariantMap normalized(const QString &key,QVariantMap result)
    {
        for (const auto collection : {"actions","templates"}) {
            if (!result.contains(collection)) continue;
            auto actions=result.value(collection).toList();
            for (auto &item : actions) {
                auto row=item.toMap();
                if (!row.value("uid").toString().isEmpty()) continue;
                // Give old definitions deterministic identities until the next explicit save.
                row["uid"]=QUuid::createUuidV5({},key+QChar(0)+row.value("label").toString()).toString();
                item=row;
            }
            result[collection]=actions;
        }
        return result;
    }
    void storePreferences(const QString &key,const QVariantMap &values)
    {
        if (!remember) temporary[key]=values;
        else if (values.isEmpty()) settings.remove(key);
        else settings.setValue(key,QJsonDocument::fromVariant(values).toJson(QJsonDocument::Compact));
    }
    void applyPreferences(bool resetDiff=false)
    {
        auto effective = readPreferences("preferences");
        const auto overrides=root.isEmpty() ? QVariantMap{} : readPreferences(projectKey(root));
        effective.insert(overrides);
        effective["localActions"]=overrides.contains("actions");
        if (effective==prefs && (!resetDiff || diff.isEmpty())) return;
        const auto previous=refspec::Preferences(ui.diffOptions());
        if (resetDiff) diff.clear();
        if (effective!=prefs) {
            for (const auto &key : {"colors","marks","contextLines","fullText","ignoreCR","ignoreSpaces"})
                if (effective.value(key)!=prefs.value(key)) diff.remove(key);
            prefs = effective;
            emit ui.preferencesChanged();
        }
        if (previous!=refspec::Preferences(ui.diffOptions())) emit ui.diffOptionsChanged();
    }
    refspec::Snapshot snapshot, prepared;
    refspec::Details saved;
    refspec::Preview preview;
    QVariantList files;
    int selected = -1, stash = -1, pendingFile = -1;
    // The native watch plan, event drain and private status cache are a
    // single mutable resource. Serialize access without a window-owned pool.
    jobs::Options reader;
    std::stop_source stop, transferStop;
    QString transfer;
    using Events=refspec::WorktreeEvents;
    struct TallyResult {
        refspec::Tallies totals;
        int statusMs=0;
    };
    std::shared_ptr<Events> events;
    refspec::WatchPlans plans;
    std::unique_ptr<QSocketNotifier> notifier;
    std::stop_source observation,tallyStop;
    QTimer delay, draftReceipt;
    quint64 draftRevision=0, confirmedDraft=0;
    QElapsedTimer burst;
    static constexpr unsigned Totals=16;
    unsigned pending=0, refreshing=0;
    bool tallyVisible=false, counting=false, held=false, browsing=false, installing=false;
    QElapsedTimer lastCheck;
    bool returning=false, notified=false;
    int countMs=0,scanMs=0;

    explicit State(Workspace &w) : ui(w)
    {
        draftReceipt.setSingleShot(true);
        QObject::connect(&draftReceipt,&QTimer::timeout,&ui,[this] {
            reliquary::saveSettings(&ui,[this,revision=draftRevision](bool saved) {
                if (saved) confirmedDraft=qMax(confirmedDraft,revision);
            });
        });
        delay.setSingleShot(true);
        QObject::connect(&delay,&QTimer::timeout,&ui,[this] { reconcile(); });
    }
    ~State() { observation.request_stop(); stop.request_stop(); tallyStop.request_stop(); }

    Position &position() { return positions[root]; }

    void cancelRefresh()
    {
        if (!refreshing) return;
        stop.request_stop();
        pending|=std::exchange(refreshing,0u);
    }

    void stopCounting(bool detach=false)
    {
        tallyStop.request_stop();
        counting=false;
        if (detach) {
            cancelRefresh();
            observation.request_stop();
            installing=false;
            notifier.reset();
            events.reset();
            pending=0;
            notified=false;
            delay.stop();
            burst.invalidate();
            lastCheck.invalidate();
            countMs=scanMs=0;
        }
    }

    void drainEvents(std::stop_token token)
    {
        notifier->setEnabled(false);
        auto read=[watch=events,token]{return watch->drain(token);};
        auto publish=[this,token](unsigned flags) {
            if (token.stop_requested()) return;
            notifier->setEnabled(true);
            if (flags) notified=true;
            if (flags&Events::Modules) emit ui.declarationsInvalidated(root);
            requestUpdate(flags);
        };
        if (!refspec::request(&ui,"refspec.events",jobs::Priority::Visible,std::move(read),publish,reader,observation)) {
            // Keep the descriptor disabled until there is capacity. Repeated
            // level-triggered wakes would otherwise spin the GUI thread.
            QTimer::singleShot(250,&ui,[this,token]{if (!token.stop_requested()) drainEvents(token);});
        }
    }

    void monitor()
    {
        if (!tallyVisible || events || installing || gitDir.isEmpty()) return;
        installing=true;
        observation=std::stop_source{};
        const auto token=observation.get_token();
        auto install=[plans=plans,path=bare?QString{}:root,git=gitDir,common=commonDir,token] {
            return refspec::backgroundLifetime<Events>(plans,path,git,common,token);
        };
        auto publish=[this,token](std::shared_ptr<Events> watch) {
            if (token.stop_requested()) return;
            installing=false;
            events=std::move(watch);
            if (events->descriptor()>=0) {
                notifier=std::make_unique<QSocketNotifier>(events->descriptor(),QSocketNotifier::Read);
                QObject::connect(notifier.get(),&QSocketNotifier::activated,&ui,[this,token] {drainEvents(token);});
            }
            resume();
        };
        if (!refspec::request(&ui,"refspec.monitor",jobs::Priority::Visible,std::move(install),publish,reader,observation)) {
            QTimer::singleShot(250,&ui,[this,token] {
                if (token.stop_requested()) return;
                installing=false;
                monitor();
            });
        }
    }

    void requestUpdate(unsigned flags)
    {
        if (!tallyVisible || gitDir.isEmpty()) return;
        if (bare) flags&=Events::Refs;
        if (!flags) return;
        pending|=flags;
        if (!burst.isValid()) burst.start();
        // Bound postponement under a continuous stream of saves.
        const int cost=ui.section()=="dashboard" ? countMs : qMax(scanMs,countMs);
        const int gap=qBound(250,cost*3,5000);
        delay.start(qBound(0,2*gap-int(burst.elapsed()),gap));
    }

    void scheduleCount() { requestUpdate(Totals); }

    void resume()
    {
        if (pending && !delay.isActive() && !(held && stale) && !browsing && !busy && !writing &&
            !counting && !refreshing && !installing) delay.start(0);
    }

    void reconcile()
    {
        burst.invalidate();
        if (!pending || !tallyVisible || installing || busy || writing || browsing || counting || refreshing) return;
        const bool affectsReview=(pending&Events::Refs) ||
            (ui.section()=="changes" && (pending&Events::Files)) ||
            (ui.section()=="stashes" && (pending&Events::Stash));
        if (held && affectsReview) {
            // A focus check alone is no evidence of an external edit.
            if (notified && !stale) { stale=true; emit ui.activityChanged(); }
            return;
        }
        notified=false;
        if (stale) { stale=false; emit ui.activityChanged(); }
        if (pending&Events::Refs) {
            // Discovery reissues visible section requests. A focus check has
            // no invalidation evidence of its own, so keep verified inputs.
            pending&=~(Events::Refs|Events::Modules);
            emit ui.referencesChanged();
            return; // Resume after discovery. A new HEAD may also replace this page.
        }
        if (pending&Events::Modules) {
            pending&=~Events::Modules;
            emit ui.modulesChanged();
            // A foreground Local Changes scan may already have consumed Files.
            if (!pending) return;
        }
        if (ui.section()=="changes" && (pending&Events::Files)) reload(true);
        else if (ui.section()=="stashes" && (pending&Events::Stash)) reload(true);
        else {
            pending=0;
            count();
        }
    }

    void publish(refspec::Tallies totals)
    {
        lastCheck.start();
        const bool changed=ui.changeCount()!=totals.changes || ui.stashCount()!=totals.stashes;
        position().changes=totals.changes;
        position().countedHead=head;
        stashCounts[commonDir]=totals.stashes;
        if (changed) emit ui.talliesChanged();
    }

    void count()
    {
        // Share the serial reader with foreground requests, but never change
        // the page, selection, busy indicator, draft or pending Git command.
        counting=true;
        tallyStop=std::stop_source{};
        const auto token=tallyStop.get_token();
        auto deliver=[this,token](const TallyResult &result) {
            if (token.stop_requested()) return;
            counting=false;
            countMs=result.statusMs;
            publish(result.totals);
            resume();
        };
        auto tally=[path=root,watch=events,token] {
            TallyResult result;
            if (token.stop_requested()) return result;
            try {
                // Back off based on actual status cost. Time queued behind
                // another read and one-time watch setup should not slow future updates.
                QElapsedTimer timer;
                timer.start();
                result.totals=refspec::totals(path,token,watch.get());
                result.statusMs=int(timer.elapsed());
            } catch (const std::exception &) {
                // Leave unavailable counters dark. The page owns visible errors.
            }
            return result;
        };
        if (!refspec::request(&ui,"refspec.tally",jobs::Priority::Idle,std::move(tally),deliver,reader,tallyStop)) {
            counting=false;
            scheduleCount();
        }
    }

    void restoreDraft()
    {
        const auto name=key(root,branch);
        draft=remember ? settings.value(name+"/message").toString() : QString{};
        recovered=!draft.isEmpty() && head!=settings.value(name+"/head").toString();
    }

    void saveDraft()
    {
        if (!remember || root.isEmpty() || recovered) return;
        const auto name = key(root,branch);
        if (settings.value(name+"/message").toString()==draft &&
            (draft.isEmpty() || settings.value(name+"/head").toString()==head)) return;
        if (draft.isEmpty()) settings.remove(name);
        else {
            settings.setValue(name+"/message",draft);
            settings.setValue(name+"/head",head);
        }
        // One generation spans all tabs. Acknowledging a previous branch
        // must never mark a more recent draft as durable.
        ++draftRevision;
        draftReceipt.start(300);
    }

    void reset()
    {
        cancelRefresh();
        stop.request_stop();
        scanning = busy = stale = false;
        afterScan.clear();
        afterTarget.clear();
        snapshot = {};
        prepared = {};
        preview = {};
        previewError.clear();
        saved = {};
        files.clear();
        selected = stash = -1;
        context.clear();
    }

    void read(Read read,std::function<void(QString)> failed={},bool scan=false,unsigned background=0,int fileRequest=-1)
    {
        cancelRefresh();
        refreshing=background;
        // An explicit preview or operation takes priority over a slow count.
        if (counting) {
            stopCounting();
            scheduleCount();
        }
        stop.request_stop();
        stop = std::stop_source{};
        const auto token = stop.get_token();
        pendingFile=fileRequest;
        scanning=scan && !background;
        busy=!background;
        if (!background) emit ui.activityChanged();
        auto publish=[this,token](Delivery deliver) {
            if (token.stop_requested()) return;
            scanning=busy=false;
            const auto quiet=std::exchange(refreshing,0u);
            const auto previousError=previewError;
            if (deliver) deliver();
            if (!quiet || stale || previousError!=previewError) emit ui.activityChanged();
            resume();
        };
        if (!failed) failed=[this](QString reason) { error=std::move(reason); };
        auto run=[read=std::move(read),failed,token]() -> Delivery {
            if (token.stop_requested()) return {};
            try {
                return read(token);
            } catch (const std::exception &e) {
                return [reason=QString::fromUtf8(e.what()),failed] { failed(reason); };
            }
        };
        const auto priority=background ? jobs::Priority::Idle : jobs::Priority::Foreground;
        if (!refspec::request(&ui,"refspec.review",priority,std::move(run),publish,
                              {.resource=reader.resource,.onFailure=[publish,failed] {
                                  publish([failed]{failed("Repository read interrupted.");});
                              }},stop)) {
            if (background) {
                refreshing=0;
                requestUpdate(background);
            } else {
                publish([failed] { failed("Busy. Retry the operation."); });
            }
        }
    }

    static QString display(const QString &text) { return refspec::safeOutput(text); }

    void record(const QString &action, const QString &path, const Result &result)
    {
        const auto label = action+" · "+QDir::toNativeSeparators(path);
        const bool failed=!result.error.isEmpty();
        const auto message=display(failed ? result.error : result.output);
        const auto line=QTime::currentTime().toString("hh:mm:ss.zzz")+"   "+label+
                        (failed ? "   ×  " : "   ✓  ")+message;
        log.prepend(line);
        if (failed) incidents[path]=QVariantMap{{"action",action},{"record",line},
            {"summary",action+" · "+message.section('\n',0,0).simplified().left(180)}};
        else if (incidents.value(path).toMap().value("action")==action) incidents.remove(path);
        if (log.size()>80) forget(log.takeLast());
    }

    void forget(const QString &line)
    {
        for (auto it=incidents.begin();it!=incidents.end();)
            if (it.value().toMap().value("record")==line) it=incidents.erase(it);
            else ++it;
    }

    using Write = std::function<QString(std::stop_token,refspec::Progress)>;
    void write(const QString &action,const QString &path,Write run,bool creation=false,QString committed={},QString remote={})
    {
        if (writing) return;
        stopCounting();
        owner = path;
        if (action!="gitSetting" && action!="shareIssue") {
            cancelRefresh();
            stop.request_stop();
            scanning=busy=false;
        }
        error.clear();
        notice.clear();
        writing = true;
        const bool network=action=="lfsReview" || action=="clone" || action=="remote" || action=="moduleSync" || action=="moduleUpdate" || action=="moduleAdd" || action=="submodules" ||
                           action=="fetch" || action=="pull" || action=="push" ||
                           action=="pushTag" || action=="pushRevision" || action=="fetchInto" || action=="remotePrune" || action=="deleteRemoteBranch";
        transferStop=std::stop_source{};
        const auto token=transferStop.get_token();
        if (network) transfer=action=="lfsReview" ? "Git LFS…" : action=="clone" ? "Cloning…" : action=="remote" ? "Adding remote…" : action.startsWith("module") || action=="submodules" ? "Updating submodules…" :
                              action=="remotePrune" ? "Pruning…" : action.startsWith("fetch") ? "Fetching…" : action=="pull" ? "Pulling…" : "Pushing…";
        const auto ownerBranch = branch;
        const auto original = draft;
        const auto resolution = resolutionKey();
        emit ui.activityChanged();
        auto *job = new QFutureWatcher<Result>(&ui);
        if (network) QObject::connect(job,&QFutureWatcher<Result>::progressTextChanged,&ui,[this,token](const QString &text) {
            if (!writing || token.stop_requested() || text.isEmpty() || text==transfer) return;
            transfer=display(text);
            emit ui.activityChanged();
        });
        QObject::connect(job,&QFutureWatcher<Result>::finished,&ui,[=,this] {
            const auto result = job->result();
            job->deleteLater();
            writing = false;
            scheduleCount();
            transfer.clear();
            owner.clear();
            record(action,path,result);
            if (action=="remote" && result.error.startsWith("Remote saved.")) {
                auto incident=incidents.value(path).toMap();
                incident["remote"]=remote;
                incidents[path]=incident;
            }
            if (action=="fetch" && result.error.isEmpty() && !remote.isEmpty() &&
                incidents.value(path).toMap()["remote"]==remote) incidents.remove(path);
            const bool ok = result.error.isEmpty();
            if (ok && (action=="resolve" || action=="mergetool")) resolutions.remove(resolution);
            if (ok && (action=="commit" || action=="amend")) {
                if (remember && !committed.trimmed().isEmpty()) {
                    const auto name="messages/"+projectKey(path);
                    auto recent=settings.value(name).toStringList();
                    recent.removeAll(committed);
                    recent.prepend(committed);
                    settings.setValue(name,recent.mid(0,15));
                }
                if (remember && settings.value(key(path,ownerBranch)+"/message").toString()==original)
                    settings.remove(key(path,ownerBranch));
                if (path==root && branch==ownerBranch && draft==original) ui.setDraft({});
            }
            // Repository refresh routes real merge/replay interruptions from Git.
            // A rejected plan must keep the selected commit and History visible.
            // Stash conflicts have no operation marker in the Git directory.
            const bool resolve = !ok && QStringList{"fromStash","apply","pop","patchReview"}.contains(action);
            const bool routed = resolve && path==root && ui.section()!="changes";
            if (routed) ui.show("changes");
            if (path==root || creation) {
                if (!ok) error = display(result.error);
                else notice = result.output.isEmpty() ? action+" completed" : display(result.output);
            }
            if (ok && path==root && QStringList{"switch","branch","detach","reset","hardReset","pull","fastForward"}.contains(action)) {
                const auto mode=prefs.value("modulePolicy").toString();
                inspectCheckout=mode=="Ask" || mode=="Update";
            }
            plans.invalidate(path);
            emit ui.declarationsInvalidated(path);
            emit ui.completed(action,ok);
            emit ui.activityChanged();
            if (action=="gitSetting" || action=="shareIssue") return;
            if (creation) {
                if (ok) emit ui.projectReady(path,projectGroup);
                else initializeAfterOpen.clear();
                return;
            }
            if (path!=root) {
                emit ui.changedHead(path);
                return;
            }
            if (QStringList{"stage","stageAll","unstage","unstageAll","discard","trash","ignoreReview","resolve","mergetool",
                            "drop","apply","pop","stash","stashPaths","clearStash","lfsReview","patchReview","chooseSide","restoreFile","stashFileApply","hideFile","showFile"}.contains(action)) {
                if (routed) return;
                if (ui.section()!="dashboard") reload();
                else if (action=="apply" || action=="pop") ui.show("changes");
            } else emit ui.changedHead(path);
        });
        // Keep Qt's throttled progress delivery. Only the shared command
        // lane runs the mutation, independently of replaceable reads.
        auto promise=std::make_shared<QPromise<Result>>();
        promise->start();
        job->setFuture(promise->future());
        auto command=[run=std::move(run),token,network,promise](std::stop_token) -> Delivery {
            refspec::Progress progress;
            int sequence=0;
            if (network) {
                promise->setProgressRange(0,1000000);
                progress=[&](const QString &text){ promise->setProgressValueAndText(++sequence,text); };
            }
            try { promise->addResult(Result{run(token,std::move(progress)),{}}); }
            catch (const std::exception &e) { promise->addResult(Result{{},QString::fromUtf8(e.what())}); }
            catch (...) { promise->addResult(Result{{},"Git operation interrupted. Check the repository."}); }
            promise->finish();
            return {};
        };
        if (!jobs::submit(&ui,"refspec.git",jobs::Lane::Write,jobs::Priority::Foreground,
                          std::move(command),{.resource="refspec.git"})) {
            promise->addResult(Result{{},"Busy. Retry the operation."});
            promise->finish();
        }
    }

    struct Page {
        QVariantList rows;
        refspec::Details details;
        refspec::Preview view;
        QString problem;
        int file=-1, stash=-1;
    };

    static bool sameReview(const refspec::Preview &a,const refspec::Preview &b)
    {
        // The omitted lines are part of the review, even when the visible
        // patch stayed the same. Use the pinned base without comparing blobs.
        if (a.editable || b.editable || a.wholeFile || b.wholeFile) return false;
        const auto &x=a.patch, &y=b.patch;
        return a.raw==b.raw && x.baseBlob==y.baseBlob && x.notice==y.notice && x.previewLimit==y.previewLimit &&
            x.snapshotLimited==y.snapshotLimited &&
            x.insertions==y.insertions && x.deletions==y.deletions &&
            x.media==y.media && x.rows==y.rows && x.split==y.split &&
            x.unifiedLayout==y.unifiedLayout && x.splitLayout==y.splitLayout;
    }

    static int selectedEntry(const QList<refspec::Entry> &rows,const Position &where)
    {
        // Conflicts lead the sorted list and replace the unstaged group.
        const bool resolving=!rows.isEmpty() && rows.first().conflict;
        int fallback=-1;
        for (int i=0;i<rows.size();++i) {
            const auto &f=rows.at(i);
            if (resolving && !f.conflict && !f.staged) continue;
            if (f.path==where.path) {
                if (f.staged==where.staged) return i;
                fallback=i;
            } else if (fallback<0 && f.conflict) fallback=i;
        }
        return qMax(0,fallback);
    }

    void rememberFile(int index)
    {
        if (index<0) return;
        if (stash>=0) position().stashPath=saved.paths.at(index).after;
        else {
            const auto &entry=snapshot.entries.at(index);
            position().path=entry.path;
            position().staged=entry.staged;
        }
    }

    void reload(bool quiet=false)
    {
        const auto page = ui.section();
        if (root.isEmpty() || page=="dashboard" || (writing && owner==root)) return;
        cancelRefresh();
        if (page=="changes") {
            stopCounting();
            pending&=~(Events::Files|Events::Stash|Totals);
        } else pending&=~Events::Stash;
        stale = false;
        const auto start = QDateTime::currentMSecsSinceEpoch();
        const auto background=quiet ? unsigned(page=="changes" ? Events::Files : Events::Stash) : 0u;
        const auto prefs=refspec::Preferences(ui.diffOptions());
        const bool reuse=quiet && selected>=0 && page=="changes" && error.isEmpty() &&
            !preview.editable && !preview.wholeFile &&
            (!preview.patch.rows.isEmpty() || preview.patch.media.value("type")=="paged");
        read([this,path=root,prefs,where=position(),page,start,quiet,observed=events,
              reuse,priorEntry=reuse ? snapshot.entries.at(selected) : refspec::Entry{},priorLocation=snapshot.location,
              priorRows=files,shown=preview](std::stop_token token) {
            const auto section=page=="changes" ? refspec::WorkPage::Changes : refspec::WorkPage::Stashes;
            auto data=refspec::workPage(path,section,token,observed.get());
            // Resolve the selected path against the new index on the worker.
            // Publish the list, selection and matching patch in one GUI delivery.
            Page next;
            next.rows=entries(data);
            try {
                if (page=="stashes" && !data.stashes.isEmpty()) {
                    next.stash=0;
                    for (int i=0;i<data.stashes.size();++i)
                        if (data.stashes.at(i).toMap()["id"]==where.stash) next.stash=i;
                    next.details=refspec::stashDetails(path,data.stashes.at(next.stash).toMap(),token);
                    next.rows=fileRows(next.details);
                    if (!next.rows.isEmpty()) {
                        next.file=0;
                        for (int i=0;i<next.details.paths.size();++i)
                            if (next.details.paths.at(i).after==where.stashPath) next.file=i;
                        next.view.patch=refspec::coloredCompare(path,next.details.paths.at(next.file),prefs,token);
                    }
                } else if (!data.entries.isEmpty()) {
                    next.file=selectedEntry(data.entries,where);
                    const auto &entry=data.entries.at(next.file);
                    // Reuse only the exact reviewed file, side and index generation.
                    if (reuse && priorLocation==data.location && priorEntry.path==entry.path &&
                        priorEntry.stamp==entry.stamp && priorEntry.staged==entry.staged &&
                        priorEntry.status==entry.status && !entry.conflict)
                        next.view=shown;
                    else next.view=refspec::preview(data,next.file,prefs,token);
                }
            } catch (const std::exception &e) {
                // A failed preview must not hide the other files or leave the old patch actionable.
                next.problem=QString::fromUtf8(e.what());
            }
            const bool rowsChanged=priorRows!=next.rows;
            const bool reviewChanged=!sameReview(shown,next.view);
            return [this,data=std::move(data),next=std::move(next),page,start,rowsChanged,reviewChanged,quiet]() mutable {
                scanMs=int(QDateTime::currentMSecsSinceEpoch()-start);
                if (data.location.head!=head || data.location.branch!=(branch.isEmpty()?QString{}:"refs/heads/"+branch)) {
                    emit ui.changedHead(root);
                    return;
                }
                const bool listChanged=rowsChanged || stash!=next.stash || snapshot.stashes!=data.stashes ||
                    snapshot.info.value("progress")!=data.info.value("progress") || ui.operation()!=data.location.operation;
                // A row insertion ahead of the same path changes the selection
                // index without replacing the review or resetting its viewport.
                const bool moved=selected!=next.file;
                const bool sameFile=selected>=0 && next.file>=0 && (page=="changes" ?
                    snapshot.entries.at(selected).path==data.entries.at(next.file).path &&
                    snapshot.entries.at(selected).staged==data.entries.at(next.file).staged :
                    saved.paths.at(selected).after==next.details.paths.at(next.file).after);
                const bool viewChanged=reviewChanged || stash!=next.stash ||
                    (moved ? !sameFile : files.value(selected)!=next.rows.value(next.file));
                if (quiet && viewChanged && next.file>=0 && selected>=0 &&
                    files.at(selected).toMap()["path"]==next.rows.at(next.file).toMap()["path"])
                    emit ui.refreshingPreview();
                snapshot=std::move(data);
                files=std::move(next.rows);
                saved=std::move(next.details);
                selected=next.file;
                stash=next.stash;
                preview=std::move(next.view);
                // The same delivery owns the path, patch and any read failure.
                // It must never acknowledge an independent command failure.
                previewError=std::move(next.problem);
                if (stash>=0) position().stash=snapshot.stashes.at(stash).toMap()["id"].toString();
                rememberFile(selected);
                if (page=="changes") {
                    publish(snapshot.tallies);
                } else if (snapshot.tallies.stashes<0) {
                    // A full page gives only a lower bound. Reuse a current exact
                    // tally or let the next status resolve a changed stash log.
                    if (ui.stashCount()<500 || quiet) scheduleCount();
                } else if (ui.stashCount()!=snapshot.tallies.stashes) {
                    stashCounts[commonDir]=snapshot.tallies.stashes;
                    emit ui.talliesChanged();
                }
                if (snapshot.location.operation.isEmpty()) recoveries.remove(root);
                else recoveries[root]=snapshot.location.operation;
                if (remember && page=="changes") {
                    const auto check="resolve/"+key(root,{});
                    if (std::ranges::any_of(snapshot.entries,&refspec::Entry::conflict)) settings.setValue(check,true);
                    else settings.remove(check);
                }
                if (listChanged) emit ui.filesChanged();
                if (viewChanged) emit ui.previewChanged();
                else if (moved) emit ui.fileChanged();
                if (!afterScan.isEmpty()) {
                    auto action=std::exchange(afterScan,{});
                    ui.prepare(action,std::exchange(afterTarget,{}));
                }
            };
        },[this,quiet](QString reason) {
            error=std::move(reason);
            if (quiet) { stale=true; return; }
            reset();
            emit ui.filesChanged();
            emit ui.previewChanged();
        },true,background);
    }
};

Workspace::Workspace() : d(std::make_unique<State>(*this))
{
    connect(this,&Workspace::previewChanged,this,&Workspace::fileChanged);
    // Let the new branch and any active changes preview finish loading first.
    connect(this,&Workspace::activityChanged,this,[this] {
        d->resume();
        if (!d->modulesDue || d->busy || d->writing) return;
        d->modulesDue=false;
        if (d->error.isEmpty()) prepare("moduleSync");
    });
}
Workspace::~Workspace() = default;
QString Workspace::root() const { return d->root; }
QString Workspace::section() const { return d->position().section; }
int Workspace::changeCount() const { return d->bare ? -1 : d->position().changes; }
int Workspace::stashCount() const { return d->bare ? -1 : d->stashCounts.value(d->commonDir,-1); }
bool Workspace::tallyVisible() const { return d->tallyVisible; }
void Workspace::setTallyVisible(bool visible)
{
    if (d->tallyVisible==visible) return;
    d->tallyVisible=visible;
    if (visible) {
        d->monitor();
        if (d->returning) d->requestUpdate(State::Events::All);
        else d->scheduleCount();
    } else {
        d->returning=true;
        d->stopCounting(true);
    }
}
bool Workspace::reviewHeld() const { return d->held; }
void Workspace::setReviewHeld(bool held)
{
    d->held=held;
    if (held) d->cancelRefresh();
    d->resume();
}
void Workspace::setBrowsing(bool active)
{
    d->browsing=active;
    if (!active) d->resume();
}
void Workspace::forgetReads(const QString &path) { d->plans.invalidate(path); }
void Workspace::recheckRefs() { d->requestUpdate(State::Events::Refs); }
bool Workspace::bare() const { return d->bare; }
bool Workspace::busy() const { return d->busy; }
bool Workspace::scanning() const { return d->scanning; }
bool Workspace::writing() const { return d->writing; }
QString Workspace::transfer() const { return d->transfer; }
void Workspace::stopTransfer()
{
    if (d->transfer.isEmpty() || !d->transferStop.request_stop()) return;
    d->transfer="Stopping…";
    emit activityChanged();
}
bool Workspace::stale() const { return d->stale; }
QString Workspace::previewError() const { return d->previewError; }
QString Workspace::error() const { return d->error.isEmpty() ? d->previewError : d->error; }
QString Workspace::notice() const { return d->notice; }
QVariantMap Workspace::incidents() const { return d->incidents; }
QVariantMap Workspace::recoveries() const { return d->recoveries; }
QStringList Workspace::log() const { return d->log; }
QVariantList Workspace::files() const { return d->files; }
QVariantList Workspace::stashes() const { return d->snapshot.stashes; }
int Workspace::stash() const { return d->stash; }
QString Workspace::sequenceProgress() const { return d->snapshot.info.value("progress").toString(); }
QString Workspace::operation() const { return d->recoveries.value(root()).toString(); }
int Workspace::file() const { return d->selected; }
int Workspace::pendingFile() const { return busy() ? d->pendingFile : -1; }
QVariant Workspace::comparison() const { return QVariant::fromValue(d->preview.patch); }
QVariantList Workspace::lines() const { return d->preview.patch.rows; }
QVariantMap Workspace::unifiedLayout() const { return d->preview.patch.unifiedLayout; }
QVariantMap Workspace::splitLayout() const { return d->preview.patch.splitLayout; }
QVariantList Workspace::split() const { return d->preview.patch.split; }
QVariantMap Workspace::media() const { return d->preview.patch.media; }
bool Workspace::snapshotLimited() const { return d->preview.patch.snapshotLimited; }
QString Workspace::previewLimit() const { return d->preview.patch.previewLimit; }
QString Workspace::summary() const
{
    const auto &p = d->preview.patch;
    if (p.rows.isEmpty()) return p.notice;
    return QString("+%1   −%2").arg(p.insertions).arg(p.deletions);
}
QVariantMap Workspace::conflict() const
{
    const auto &p=d->preview;
    return {{"editable",p.editable},{"ours",p.ours},{"theirs",p.theirs},{"base",p.base},{"result",p.result},
            {"oursId",p.oursId},{"theirsId",p.theirsId},
            {"oursPresent",p.oursPresent},{"theirsPresent",p.theirsPresent},{"wholeFile",p.wholeFile},
            {"edit",d->resolutions.value(d->resolutionKey(),p.result)}};
}
void Workspace::editResolution(const QString &text)
{
    const auto key = d->resolutionKey();
    if (key.isEmpty()) return;
    if (text==d->preview.result) d->resolutions.remove(key);
    else d->resolutions.insert(key,text);
}
QString Workspace::newActionId() const { return QUuid::createUuid().toString(); }

QStringList Workspace::editorModes(const QString &program) const
{
    const auto name=program.isEmpty() ? d->options.value("editors").toStringList().value(0) : program;
    return name.isEmpty() ? QStringList{"Default"} : refspec::editorModes(name);
}

QVariantList Workspace::terminalPresets() const
{
    return refspec::terminalPresets();
}

QStringList Workspace::messages() const
{
    return d->remember ? d->settings.value("messages/"+projectKey(root())).toStringList() : QStringList{};
}

void Workspace::clearMessages()
{
    if (d->remember) d->settings.remove("messages/"+projectKey(root()));
}

QString Workspace::draft() const { return d->draft; }
bool Workspace::recovered() const { return d->recovered; }
QVariantMap Workspace::context() const { return d->context; }
QVariantMap Workspace::prefs() const { return d->prefs; }
bool Workspace::locked(const QString &path) const { return d->writing && d->owner==path; }

void Workspace::remember(bool enabled)
{
    const bool restore=enabled && d->remember && !d->root.isEmpty() && reliquary::settingsLoaded();
    d->remember = enabled;
    d->applyPreferences();
    if (restore) {
        // The settings projection overlays edits from before initial load.
        d->restoreDraft();
        emit draftChanged();
    }
}

QVariantMap Workspace::options() const { return d->options; }

void Workspace::loadOptions()
{
    if (d->loadingOptions) return;
    d->loadingOptions = true;
    // Independent sources, each with its own output. Publish the complete
    // options map once, without a worker waiting for another worker.
    struct Sources { QVariantMap syntax; QStringList editors,fonts; };
    auto sources=std::make_shared<Sources>();
    if (!jobs::submitGraph(this,"refspec.options",jobs::Priority::Visible,{
        {"syntax",jobs::Lane::Io,{},[sources](std::stop_token) -> Delivery {
            sources->syntax=refspec::syntaxOptions();
            return {};
        }},
        {"editors",jobs::Lane::Io,{},[sources](std::stop_token) -> Delivery {
            sources->editors=refspec::editors();
            return {};
        }},
        {"fonts",jobs::Lane::Io,{},[sources](std::stop_token) -> Delivery {
            sources->fonts=QFontDatabase::families();
            return {};
        }},
        {"assemble",jobs::Lane::Cpu,{0,1,2},[this,sources](std::stop_token) {
            auto result=std::move(sources->syntax);
            result["editors"]=sources->editors;
            result["fonts"]=sources->fonts;
            QStringList locales;
            const auto supported=QLocale::matchingLocales(QLocale::AnyLanguage,QLocale::AnyScript,QLocale::AnyTerritory);
            for (const auto &locale : supported) locales<<locale.name();
            locales.removeDuplicates();
            locales.sort();
            result["locales"]=locales;
            return [this,result=std::move(result)] {
                d->loadingOptions=false;
                d->options=result;
                emit optionsChanged();
            };
        }}
    })) {
        d->loadingOptions=false;
        d->error="Busy. Reopen Settings to load options.";
        emit activityChanged();
    }
}

QVariantMap Workspace::preferenceSnapshot(const QString &path)
{
    return {{"path",path},{"defaults",d->readPreferences("preferences")},
            {"overrides",path.isEmpty()?QVariantMap{}:d->readPreferences(projectKey(path))}};
}

namespace {
bool executable(const QString &path)
{
    const QFileInfo file(path);
    return file.isAbsolute() && file.isFile() && file.isExecutable();
}

QString checkPrograms(const QVariantMap &defaults,const QVariantMap &overrides)
{
    for (const auto *values : {&defaults,&overrides}) {
        const auto merge=values->value("mergeProgram").toString();
        if (values->value("mergeMode")!="Git" && !merge.isEmpty() && !executable(merge))
            return "Choose an executable merge program by absolute path.";
        const auto git=values->value("gitProgram").toString();
        if (!git.isEmpty() && !executable(git)) return "Choose an executable Git file by absolute path.";
    }
    return {};
}
}

int Workspace::inspectPrograms(const QVariantMap &values)
{
    const int ticket=++d->request;
    auto read=[values] {
        const auto command=refspec::terminal(values.value("terminal").toString(),values.value("terminalArgs").toString());
        const auto git=values.value("gitProgram").toString();
        return QVariantMap{{"gitProgram",QStandardPaths::findExecutable(refspec::effectiveGit())},
                           {"gitMissing",!git.isEmpty() && !executable(git)},
                           {"editor",refspec::editorProgram(values.value("editor").toString())},
                           {"difftool",QStandardPaths::findExecutable(values.value("difftool").toString())},
                           {"mergeProgram",QStandardPaths::findExecutable(values.value("mergeProgram").toString())},
                           {"terminal",QVariantMap{{"program",command.program},{"arguments",command.arguments}}}};
    };
    if (!refspec::request(this,"refspec.tools",jobs::Priority::Visible,std::move(read),
            [this,ticket](const QVariantMap &data) {emit programsReady(ticket,data);})) return -1;
    return ticket;
}

bool Workspace::saveSettings(const QString &path,const QVariantMap &expected,
                             const QVariantMap &defaults,const QVariantMap &overrides)
{
    if (d->saving || preferenceSnapshot(path)!=expected) return false;
    // Explicit preferences require a conflict check and an acknowledged
    // sync. Serialize the entire transaction with draft and session writes.
    auto run=[this,path,expected,defaults,overrides,remember=d->remember](std::stop_token) -> Delivery {
        const auto validation=checkPrograms(defaults,overrides);
        if (!validation.isEmpty()) return [this,validation] {
            d->saving=false;
            emit settingsSaved(false,validation);
        };
        const auto project=projectKey(path);
        bool stale=false;
        QString problem;
        QVariantMap snapshot;
        if (remember) {
            QSettings disk;
            disk.sync();
            const auto current=[&](const QString &key) {
                return State::normalized(key,QJsonDocument::fromJson(disk.value(key).toByteArray()).toVariant().toMap());
            };
            stale=current("preferences")!=expected.value("defaults").toMap() ||
                  (!path.isEmpty() && current(project)!=expected.value("overrides").toMap());
            if (!stale && disk.status()==QSettings::NoError) {
                const auto save=[&](const QString &key,const QVariantMap &values) {
                    if (values.isEmpty()) disk.remove(key);
                    else disk.setValue(key,QJsonDocument::fromVariant(values).toJson(QJsonDocument::Compact));
                };
                save("preferences",defaults);
                if (!path.isEmpty()) save(project,overrides);
                disk.sync();
            }
            if (disk.status()!=QSettings::NoError) problem="Unable to save settings. Check the configuration folder.";
            else {
                snapshot["preferences"]=disk.value("preferences");
                if (!path.isEmpty()) snapshot[project]=disk.value(project);
            }
        }
        return [this,path,project,remember,stale,problem,snapshot,defaults,overrides] {
            d->saving=false;
            if (problem.isEmpty()) {
                if (remember) {
                    for (auto it=snapshot.cbegin();it!=snapshot.cend();++it) d->settings.adopt(it.key(),it.value());
                } else {
                    d->storePreferences("preferences",defaults);
                    if (!path.isEmpty()) d->storePreferences(project,overrides);
                }
                applySettings();
            }
            emit settingsSaved(stale,problem);
        };
    };
    d->saving=jobs::submit(this,"refspec.preferences",jobs::Lane::Settings,jobs::Priority::Control,
                           std::move(run),{.resource="settings",.onFailure=[this] {
                               d->saving=false;
                               emit settingsSaved(false,"Save interrupted. Check settings.");
                           }});
    return d->saving;
}

void Workspace::applySettings()
{
    const auto previous=refspec::Preferences(diffOptions());
    d->applyPreferences();
    if (previous!=refspec::Preferences(diffOptions()) && !writing()) {
        if (d->scanning) d->reload();
        else if (pendingFile()>=0) loadPreview(pendingFile(),false);
        else if (file()>=0) loadPreview(file(),true);
    }
}

QVariantMap Workspace::diffOptions() const
{
    auto result=d->prefs;
    result.insert(d->diff);
    return result;
}

void Workspace::setDiffOptions(const QVariantMap &values)
{
    if (writing() || d->scanning) return;
    const auto previous=d->diff;
    for (const auto &key : {"fullText","ignoreSpaces","ignoreCR","marks","colors","contextLines"})
        if (values.contains(key)) d->diff[key]=values.value(key);
    if (previous==d->diff) return;
    d->error.clear();
    d->notice.clear();
    emit diffOptionsChanged();
    if (d->preview.patch.media.value("type")=="paged" && pendingFile()<0 &&
        refspec::Preferences(previous).diff==refspec::Preferences(d->diff).diff) return;
    if (section()!="dashboard") {
        if (pendingFile()>=0) loadPreview(pendingFile(),false);
        else if (file()>=0) loadPreview(file(),true);
    }
}

QVariantMap Workspace::patchTarget() const
{
    if (busy() || file()<0 || section()!="changes" || d->preview.raw.isEmpty() ||
        refspec::Preferences(diffOptions()).diff.filtered()) return {};
    return {{"root",root()},{"file",d->files.value(file())},{"raw",d->preview.raw}};
}

void Workspace::exportPatch(const QVariantMap &expected,const QUrl &url,int hunk,const QVariantList &lines)
{
    if (expected.isEmpty() || expected!=patchTarget() || !url.isLocalFile()) {
        d->error="The comparison changed. Review the file again.";
        emit activityChanged();
        return;
    }
    auto exportFile=[this,path=root(),raw=d->preview.raw,url,hunk,lines](std::stop_token) -> Delivery {
        try {
            const auto patch=hunk<0 && lines.isEmpty() ? raw : refspec::copySelection(raw,hunk,lines);
            QSaveFile output(url.toLocalFile());
            if (!output.open(QIODevice::WriteOnly) || output.write(patch)!=patch.size() || !output.commit())
                throw std::runtime_error("Could not save the patch.");
            return {};
        } catch (const std::exception &e) {
            return [this,path,reason=QString::fromUtf8(e.what())] {
                d->record("export",path,{{},reason});
                if (path==root()) d->error=reason;
                emit activityChanged();
            };
        }
    };
    if (!jobs::submit(this,"refspec.export",jobs::Lane::Write,jobs::Priority::Foreground,
                      std::move(exportFile),{.resource="refspec.export",.bytes=d->preview.raw.size(),
                          .onFailure=[this] {
                              d->error="Export interrupted. Check the destination.";
                              emit activityChanged();
                          }})) {
        d->error="Busy. Retry saving the patch.";
        emit activityChanged();
    }
}

void Workspace::copyPatch(int hunk,const QVariantList &lines)
{
    if (d->preview.raw.isEmpty() || refspec::Preferences(diffOptions()).diff.filtered()) return;
    try {
        const auto &raw=d->preview.raw;
        const auto patch=hunk<0 && lines.isEmpty() ? raw : refspec::copySelection(raw,hunk,lines);
        if (!patch.isValidUtf8()) throw std::runtime_error("This patch cannot be copied as UTF-8 text.");
        QGuiApplication::clipboard()->setText(QString::fromUtf8(patch));
    } catch (const std::exception &e) {
        d->error=QString::fromUtf8(e.what());
        emit activityChanged();
    }
}

void Workspace::openDiff()
{
    if (file()<0 || file()>=d->files.size() || busy() || writing()) return;
    const auto name=d->files.at(file()).toMap().value("path").toString();
    if (section()=="stashes") {
        const auto &f=d->saved.paths.at(file());
        compareObjects(f.status=="A" ? QString{} : f.oldId,f.status=="D" ? QString{} : f.id,name);
    } else compareObjects({},{},name);
}

void Workspace::compareObjects(const QString &before,const QString &after,const QString &name)
{
    if (busy() || writing() || root().isEmpty()) return;
    const bool local=before.isEmpty() && after.isEmpty();
    if (local && (section()!="changes" || file()<0 || file()>=d->snapshot.entries.size())) return;
    d->error.clear();
    d->notice.clear();
    const auto program=d->prefs.value("difftool").toString();
    d->read([this,program,pattern=d->prefs.value("diffArgs").toString(),before,after,name,local,path=root(),state=d->snapshot,index=file()](std::stop_token token) {
        auto tool=program;
        if (tool.isEmpty()) {
            for (auto candidate : {"meld","kdiff3","kompare"}) {
                tool=QStandardPaths::findExecutable(candidate);
                if (!tool.isEmpty()) break;
            }
        }
        if (tool.isEmpty()) throw std::runtime_error("Choose a two-file diff program in Settings.");
        refspec::Change change;
        change.oldId=before;
        change.id=after;
        change.status=before.isEmpty() ? "A" : after.isEmpty() ? "D" : "M";
        const auto sides=local ? refspec::readSides(state,index,token) : refspec::readSides(path,change,token);
        auto files=refspec::backgroundLifetime<QTemporaryDir>();
        if (!files->isValid()) throw std::runtime_error("Cannot create comparison directory.");
        const auto snapshot=[&](const QString &prefix,const QByteArray &bytes) {
            QFile target(files->filePath(prefix+QFileInfo(name).fileName().right(120)));
            if (!target.open(QIODevice::WriteOnly|QIODevice::NewOnly) || target.write(bytes)!=bytes.size() ||
                !target.flush() || !target.setPermissions(QFile::ReadOwner))
                throw std::runtime_error("Cannot prepare comparison files.");
            return target.fileName();
        };
        const auto left=snapshot("before-",sides.left);
        const auto right=snapshot("after-",sides.right);
        QStringList args=pattern.isEmpty() ? QStringList{left,right} : QProcess::splitCommand(pattern);
        if (!pattern.isEmpty()) {
            for (auto &argument : args)
                argument.replace("{left}",left).replace("{right}",right);
        }
        return [this,files,tool,args] {
            // Closing Refspec must not kill a separate editor. Keep its inputs
            // available until the viewer exits or this application shuts down.
            auto *process=new QProcess;
            process->setWorkingDirectory(files->path());
            connect(qApp,&QCoreApplication::aboutToQuit,process,[owned=files]() mutable { owned.reset(); });
            connect(process,&QProcess::finished,process,&QObject::deleteLater);
            connect(process,&QProcess::errorOccurred,process,[process](QProcess::ProcessError error) {
                if (error==QProcess::FailedToStart) process->deleteLater();
            });
            connect(process,&QProcess::errorOccurred,this,[this](QProcess::ProcessError) {
                d->error="Cannot run the diff program. Check its executable in Settings.";
                emit activityChanged();
            });
            process->setStandardOutputFile(QProcess::nullDevice());
            process->setStandardErrorFile(QProcess::nullDevice());
            process->start(tool,args);
        };
    });
}

void Workspace::savePrefs(const QVariantMap &values)
{
    const auto before = preferenceSnapshot(root());
    auto defaults = before["defaults"].toMap();
    auto overrides = before["overrides"].toMap();
    for (auto it=values.begin();it!=values.end();++it)
        (overrides.contains(it.key()) ? overrides : defaults)[it.key()] = it.value();
    d->storePreferences("preferences",defaults);
    if (!root().isEmpty()) d->storePreferences(projectKey(root()),overrides);
    applySettings();
}

void Workspace::attach(const QString &path, const QString &branch, const QString &head, bool bare,
                       bool loaded, const QString &operation, const QString &gitDir, const QString &commonDir)
{
    const bool different = path!=root();
    d->cancelRefresh();
    d->stopCounting(different || gitDir!=d->gitDir || commonDir!=d->commonDir);
    const auto oldSection=section();
    const auto oldOperation=this->operation();
    const bool sameBranch=!different && branch==d->branch;
    const auto oldDraft=d->draft;
    const auto oldRecovered=d->recovered;
    const bool wasBare=d->bare;
    d->saveDraft();
    if (different) {
        d->inspectCheckout=d->modulesDue=false;
        d->error.clear();
        d->notice.clear();
    }
    const bool interrupted=!operation.isEmpty();
    if (loaded) {
        if (interrupted) d->recoveries[path]=operation;
        else d->recoveries.remove(path);
    }
    // Each checkout owns a separate event stream and private status cache.
    // A retired checkout may still be inside a filesystem call.
    d->reader.resource="refspec.worktree."+path;
    d->root = path;
    d->gitDir = loaded ? gitDir : QString{};
    d->commonDir = commonDir;
    d->applyPreferences(different);
    d->branch = branch;
    d->head = head;
    d->bare = bare;
    if (!path.isEmpty() && !bare && !d->positions.contains(path) && d->prefs.value("openChanges").toBool())
        d->position().section="changes";
    if (bare || path.isEmpty()) d->position().section = "dashboard";
    else if (loaded && (interrupted || (d->remember && d->settings.value("resolve/"+key(path,{})).toBool())))
        d->position().section = "changes";
    const bool newPage=different || !loaded || oldSection!=section() || wasBare!=bare;
    if (newPage) d->reset();
    else {
        // A refresh retains the current presentation until its replacement is ready.
        d->stop.request_stop();
        d->scanning=d->busy=false;
        d->prepared={};
        d->context.clear();
    }
    if (different && loaded && d->position().countedHead!=head) d->position().changes=-1;
    if (newPage) emit talliesChanged();
    if (d->remember || !sameBranch) d->restoreDraft();
    if (newPage) emit sectionChanged();
    if (newPage || oldDraft!=d->draft || oldRecovered!=d->recovered) emit draftChanged();
    if (newPage || oldOperation!=operation) emit filesChanged();
    if (newPage) emit previewChanged();
    emit activityChanged();
    if (loaded) {
        // The first window activation can arrive between discovery and the
        // initial status. Treat the freshly attached repository as checked.
        d->lastCheck.start();
        d->monitor();
        d->scheduleCount();
        if (!path.isEmpty() && path==d->initializeAfterOpen) {
            d->initializeAfterOpen.clear();
            prepare("cloneModules");
            return;
        }
        d->reload();
        if (d->inspectCheckout) {
            d->inspectCheckout=false;
            d->modulesDue=!bare && !interrupted;
            if (d->modulesDue && !d->busy) emit activityChanged();
        }
    }
}

bool Workspace::needsSave() const
{
    return d->saving || d->confirmedDraft!=d->draftRevision;
}

void Workspace::flushForClose(int ticket)
{
    if (d->saving) return; // settingsSaved resumes the close request
    if (!needsSave()) {
        QTimer::singleShot(0,this,[this,ticket] {emit closeReady(ticket,!needsSave());});
        return;
    }
    d->draftReceipt.stop();
    reliquary::saveSettings(this,[this,ticket,revision=d->draftRevision](bool saved) {
        if (saved) d->confirmedDraft=qMax(d->confirmedDraft,revision);
        if (!saved) {
            d->error="Unable to save the session. Check the configuration folder and retry closing.";
            emit activityChanged();
        }
        emit closeReady(ticket,saved && revision==d->draftRevision);
    });
}

void Workspace::setDraft(const QString &text)
{
    if (text==d->draft) return;
    d->draft = text;
    d->saveDraft();
    emit draftChanged();
}

void Workspace::acceptDraft()
{
    d->recovered = false;
    d->saveDraft();
    emit draftChanged();
}

void Workspace::show(const QString &page)
{
    if (page==section() || (page!="dashboard" && (root().isEmpty() || bare()))) return;
    if (page!="dashboard" && page!="changes" && page!="stashes") return;
    d->reset();
    d->error.clear();
    d->notice.clear();
    d->position().section = page;
    if (!d->events || changeCount()<0 || stashCount()<0) d->scheduleCount();
    emit sectionChanged();
    emit filesChanged();
    emit previewChanged();
    d->reload();
}

void Workspace::refresh()
{
    d->scheduleCount();
    d->error.clear();
    d->notice.clear();
    d->reload();
}

void Workspace::checkUpdates()
{
    // Focus also covers unsupported filesystems and directories beyond the watch budget.
    if (!d->lastCheck.isValid() || d->lastCheck.elapsed()>qMax(2000,8*d->countMs))
        d->requestUpdate(State::Events::All);
}

void Workspace::cancel()
{
    d->cancelRefresh();
    d->stop.request_stop();
    d->scanning=d->busy=false;
    d->afterScan.clear();
    d->afterTarget.clear();
    emit activityChanged();
}

void Workspace::forgetOperation(int index,const QString &expected)
{
    if (index<0 || d->log.value(index)!=expected || expected.isEmpty()) return;
    d->forget(d->log.takeAt(index));
    emit activityChanged();
}

void Workspace::clearNotice()
{
    d->incidents.remove(root());
    d->error.clear();
    d->previewError.clear();
    d->notice.clear();
    emit activityChanged();
}

void Workspace::choose(int index)
{
    loadPreview(index,false);
}

void Workspace::loadPreview(int index,bool restyle)
{
    if (d->scanning || locked(root()) || index<0 || index>=d->files.size()) return;
    // The file list follows the request immediately. Publish the caption,
    // patch and action target together only after this read wins its race.
    d->rememberFile(index);
    d->previewError.clear();
    const auto publish=[this,index](refspec::Preview preview) {
        d->selected=index;
        d->preview=std::move(preview);
        emit previewChanged();
    };
    const auto prefs=refspec::Preferences(diffOptions());
    const auto selectedStash=section()=="stashes";
    const auto failed=[this,publish](QString reason) {
        d->previewError=std::move(reason);
        publish({});
    };
    d->read([this,publish,failed,index,selectedStash,prefs,state=d->snapshot,saved=d->saved,
             result=restyle ? d->preview : refspec::Preview{}](std::stop_token token) mutable -> Delivery {
        try {
            if (!result.patch.restyle(prefs,token)) {
                if (selectedStash)
                    result.patch=refspec::coloredCompare(state.location.path,saved.paths.at(index),prefs,token);
                else result=refspec::preview(state,index,prefs,token);
            }
        } catch (const refspec::StalePreview &e) {
            // A selection can beat the watcher. Re-read the page once by
            // the remembered path and side, keeping held reviews intact.
            return [this,failed,reason=QString::fromUtf8(e.what())] {
                if (d->held) failed(reason);
                else d->reload();
            };
        }
        return [publish,result=std::move(result)]() mutable { publish(std::move(result)); };
    },failed,false,0,index);
}

void Workspace::chooseStash(int index)
{
    if (d->scanning || locked(root()) || index<0 || index>=stashes().size()) return;
    const auto stash = stashes().at(index).toMap();
    d->position().stash = stash["id"].toString();
    d->selected = -1;
    d->stash = index;
    d->files.clear();
    d->preview = {};
    d->previewError.clear();
    emit filesChanged();
    emit previewChanged();
    d->read([this,path=root(),stash](std::stop_token token) {
        auto details = refspec::stashDetails(path,stash,token);
        auto rows = fileRows(details);
        return [this,details=std::move(details),rows=std::move(rows)] {
            d->saved = details;
            d->files = rows;
            emit filesChanged();
            if (!rows.isEmpty()) choose(0);
        };
    },[this](QString reason) { d->previewError=std::move(reason); });
}

void Workspace::prepare(const QString &action,const QVariantMap &target)
{
    if (writing() || root().isEmpty() || action=="settings") return;
    // Commit and push can request the push form as the new HEAD arrives.
    // Let the current scan finish instead of cancelling its snapshot.
    if (d->scanning) {
        d->afterScan=action;
        d->afterTarget=target;
        return;
    }
    d->error.clear();
    d->notice.clear();
    d->read([this,path=root(),action,target](std::stop_token token) {
        refspec::Snapshot state;
        if (!path.isEmpty()) {
            auto page = action;
            if (action=="amend" || action=="commitOptions") page="commitInfo";
            state = refspec::scan(path,page,token,target);
        }
        auto info = state.info;
        if (action=="patchReview") info.remove("bytes");
        if (action=="runAction")
            info["executable"]=QStandardPaths::findExecutable(target.value("custom").toMap().value("program").toString());
        return [this,state=std::move(state),info=std::move(info),action] {
            if (state.location.head!=d->head ||
                state.location.branch!=(d->branch.isEmpty()?QString{}:"refs/heads/"+d->branch)) {
                d->error = "The active branch changed. Refresh before continuing.";
                return;
            }
            if (action=="cloneModules") {
                d->prepared=state;
                run("submodules");
                return;
            }
            if (action=="moduleSync" && info.value("paths").toStringList().isEmpty()) return;
            d->prepared = state;
            d->context = info;
            if (info.contains("action")) {
                auto defaults=d->readPreferences("sync/"+projectKey(root()));
                if (prefs().contains("pullMethod")) defaults["method"]=prefs()["pullMethod"];
                if (prefs().contains("noTags")) defaults["noTags"]=prefs()["noTags"];
                d->context["defaults"]=defaults;
            }
            emit contextChanged();
            if (action=="moduleSync") {
                const auto mode=prefs().value("modulePolicy").toString();
                if (mode=="Update") run(action,{{"option",prefs().value("nestedModules").toBool()}});
                if (mode!="Ask") return;
            }
            emit prepared(action);
        };
    });
}

void Workspace::run(const QString &verb, const QVariantMap &params)
{
    if (root().isEmpty() || writing() || d->scanning) return;
    const bool local = QStringList{"stage","unstage","stageAll","unstageAll","commit","amend","resolve",
                                    "discard","trash","apply","pop","drop","fromStash","clearStash","stashPaths",
                                    "mergetool","chooseSide",
                                    "continue","abort","skip"}.contains(verb);
    const bool reviewed=(verb=="amend" || verb=="commit") && params.value("reviewed").toBool();
    const auto state = local && !reviewed ? d->snapshot : d->prepared;
    if (reviewed && !state.info.contains("staged")) return;
    const int targetFile=params.value("file",file()).toInt();
    if (params.contains("expectedPath") && (targetFile!=(pendingFile()>=0 ? pendingFile() : file()) ||
        params.value("expectedPath")!=files().value(targetFile).toMap()["path"] ||
        params.value("expectedHead")!=state.location.head)) {
        d->error="The selected file changed. Review the current path first.";
        emit activityChanged();
        return;
    }
    if (state.location.path!=root() || (recovered() && (verb=="commit" || verb=="amend"))) {
        d->error = "Review the current worktree and recovered draft first.";
        emit activityChanged();
        return;
    }
    if (verb=="custom") {
        const auto definition=state.info["target"].toMap()["custom"].toMap();
        if (!definition.isEmpty() && (!prefs()["actions"].toList().contains(definition)
            || params.value("value")!=definition.value("program")
            || params.value("uid")!=definition.value("uid"))) {
            d->error="This action changed. Review the definition again.";
            emit activityChanged();
            return;
        }
    }
    refspec::Command cmd;
    cmd.verb = verb;
    cmd.options=params;
    cmd.value = params.value("value").toString();
    cmd.extra = params.value("extra").toString();
    cmd.message = params.value("message",(verb=="commit" || verb=="amend") ? draft() : QString{}).toString();
    cmd.allRemotes = params.value("allRemotes").toBool();
    cmd.option = params.value("option").toBool();
    if (verb=="fetch" || verb=="pull" || verb=="push" || verb=="pushTag" || verb=="pushRevision" || verb=="fetchInto") {
        auto &sync=cmd.sync;
        sync.source=params.value("source").toString();
        sync.method=params.value("method").toString();
        sync.changes=params.value("changes").toString();
        sync.force=params.value("force").toBool();
        sync.noTags=params.value("noTags").toBool();
        sync.allTags=params.value("allTags").toBool();
        sync.noVerify=params.value("noVerify").toBool();
        sync.checkModules=params.value("checkModules").toBool();
        sync.createBranch=params.value("createBranch").toBool();
        // Only an explicit submission changes repeatable choices. Never persist
        // force, tag publication, bypassing hooks or the handling of local edits.
        if (params.value("rememberChoices").toBool()) {
            const auto key="sync/"+projectKey(root());
            auto defaults=d->readPreferences(key);
            if (verb=="fetch") {
                defaults["noTags"]=sync.noTags;
                if (state.remotes.size()>1 && d->context["target"].toMap()["remote"].toString().isEmpty())
                    defaults["allRemotes"]=cmd.allRemotes;
            } else if (verb=="pull") defaults["method"]=sync.method;
            d->storePreferences(key,defaults);
        }
    }
    cmd.file = targetFile;
    cmd.stash = stash();
    cmd.hunk = params.value("hunk",-1).toInt();
    cmd.selection = params.value("lines").toList();
    cmd.paths = params.value("paths").toList();
    if (targetFile==file()) cmd.patch = d->preview.raw;
    cmd.diff = refspec::Preferences(diffOptions()).diff;
    cmd.arguments = params.value("arguments").toStringList();
    if (verb=="resolve" && !d->preview.editable) return;
    if (verb=="resolve" && d->preview.crlf) cmd.message.replace("\n","\r\n");
    if ((cmd.hunk>=0 || !cmd.selection.isEmpty()) && (busy() || cmd.file!=file())) return;
    d->write(verb,root(),[state,cmd](std::stop_token stop,refspec::Progress progress){
        return refspec::perform(state,cmd,stop,std::move(progress));
    },false,verb=="commit" || verb=="amend" ? cmd.message : QString{},verb=="remote" || verb=="fetch" ? cmd.value : QString{});
}

void Workspace::startProject(const QString &path,const QString &url,const QString &branch,int depth,
                             const QString &group,bool initialize)
{
    if (writing()) return;
    const auto absolute=QDir::cleanPath(path);
    d->projectGroup=group;
    d->initializeAfterOpen=initialize ? absolute : QString{};
    d->write(url.isEmpty() ? "init" : "clone",absolute,[=](std::stop_token stop,refspec::Progress report) {
        return refspec::create(path,url,branch,depth,stop,std::move(report));
    },true);
}

bool Workspace::validIssue(const QVariantMap &rule) const
{
    const auto pattern=rule.value("pattern").toString();
    const auto address=rule.value("url").toString();
    static const QRegularExpression unsupported(R"(\$\d|\{(?!id\}))");
    if (!address.contains("{id}") || address.contains(unsupported) ||
        pattern.isEmpty() || pattern.size()>256 || pattern.contains(QChar::Null)) return false;
    auto sample=address;
    const auto url=QUrl(sample.replace("{id}","123"),QUrl::StrictMode);
    const QRegularExpression regex(pattern);
    return regex.isValid() && regex.captureCount()>=1 && url.isValid() && url.scheme()=="https" &&
        !url.host().isEmpty() && url.userInfo().isEmpty() &&
        address.indexOf("{id}")>address.indexOf('/',8) && address.indexOf('/',8)>=0;
}

QVariantList Workspace::issueLinks(const QString &message) const
{
    return matchIssues(message,prefs().value("issues").toList());
}

QVariantList Workspace::matchIssues(const QString &message,const QVariantList &rules) const
{
    QVariantList links;
    const auto subject=message.left(2048);
    for (const auto &item : rules) {
        if (links.size()==15) break;
        const auto rule=item.toMap();
        if (!validIssue(rule)) continue;
        const QRegularExpression regex(rule.value("pattern").toString());
        auto matches=regex.globalMatch(subject);
        while (matches.hasNext() && links.size()<15) {
            const auto match=matches.next();
            if (match.captured(1).isEmpty()) continue;
            auto url=rule.value("url").toString();
            url.replace("{id}",QString::fromLatin1(QUrl::toPercentEncoding(match.captured(1))));
            links<<QVariantMap{{"label",rule.value("label").toString()+" · "+match.captured(1)},{"url",url}};
        }
    }
    return links;
}

bool Workspace::shareIssue(const QString &path,const QString &expected,const QVariantMap &rule,bool remove)
{
    if (writing() || path.isEmpty() || path!=root() || bare() || (!remove && !validIssue(rule))) return false;
    d->write("shareIssue",path,[=](std::stop_token,refspec::Progress) {
        refspec::shareIssue(path,expected,rule,remove);
        return QStringLiteral("Updated .issuetracker in the working tree.");
    });
    return true;
}

int Workspace::loadProfile(const QString &kind,const QString &file)
{
    const int ticket=++d->request;
    auto read=[kind,file]() -> QVariantMap {
        try { return kind=="issues" ? refspec::sharedIssues(file) : refspec::loadProfile(kind,file); }
        catch (const std::exception &e) { return {{"error",QString::fromUtf8(e.what())}}; }
    };
    const auto key=kind=="issues" ? "refspec.issues" : "refspec.profile";
    if (!refspec::request(this,key,jobs::Priority::Visible,std::move(read),
                          [this,ticket](const QVariantMap &data){emit profileReady(ticket,data);}))
        QTimer::singleShot(0,this,[this,ticket]{emit profileReady(ticket,{{"error","Busy. Retry loading the file."}});});
    return ticket;
}

void Workspace::visitThemes()
{
    if (!QDesktopServices::openUrl(QUrl("https://github.com/sourcegit-org/sourcegit-theme"))) {
        d->error="Could not open the theme collection.";
        emit activityChanged();
    }
}

int Workspace::readGitSettings(const QString &path,bool local)
{
    const auto id=++d->request;
    auto read=[path,local]() -> QVariantMap {
        try { return refspec::gitSettings(path,local); }
        catch (const std::exception &error) { return {{"error",QString::fromUtf8(error.what())}}; }
    };
    if (!refspec::request(this,"refspec.git-settings",jobs::Priority::Visible,std::move(read),
                          [this,id](const QVariantMap &data){emit gitSettingsReady(id,data,data.value("error").toString());}))
        QTimer::singleShot(0,this,[this,id]{emit gitSettingsReady(id,{},"Busy. Retry loading Git settings.");});
    return id;
}

void Workspace::writeGitSetting(const QString &path,bool local,const QVariantMap &expected,const QString &value,bool remove)
{
    d->write("gitSetting",path,[=](std::stop_token,refspec::Progress) {
        refspec::changeSetting(path,local,expected,value,remove);
        return QStringLiteral("Git setting saved.");
    });
}

// Read destinations independently from history and preview requests.
int Workspace::loadDestinations(bool includeRemotes,const QString &only)
{
    const auto ticket=++d->request;
    const auto path=root();
    if (path.isEmpty()) return ticket;
    const auto bases=prefs().value("webBases").toMap();
    const auto preferred=prefs().value("editor").toString();
    auto publish=[this,path](QVariantMap result) {
        if (path!=root()) return;
        QVariantList tools;
        for (const auto &value : result.value("editors").toList()) {
            auto item=value.toMap();
            if (!item.contains("image")) item["image"]=themeIcon(item.value("icon").toString());
            tools<<item;
        }
        result["editors"]=tools;
        emit destinationsReady(result);
    };
    auto read=[=] {
        QVariantMap result{{"ticket",ticket},{"only",only}};
        if (only.isEmpty()) result["editors"]=editorIcons(preferred,path);
        if (includeRemotes) {
            try { result.insert(refspec::webRemotes(path,bases)); }
            catch (const std::exception &) { result["failure"]="Unable to read remotes"; }
        }
        return result;
    };
    if (!refspec::request(this,"refspec.destinations",jobs::Priority::Foreground,std::move(read),publish))
        QTimer::singleShot(0,this,[=]{publish({{"ticket",ticket},{"only",only},{"failure","Busy. Retry opening the menu."}});});
    return ticket;
}

void Workspace::visitRemote(const QString &name,const QString &expected,const QString &source,const QString &base,const QString &local)
{
    const auto path=root();
    if (path.isEmpty() || expected.isEmpty()) return;
    const auto bases=prefs().value("webBases").toMap();
    auto publish=[=,this](const QString &target) {
        if (path!=root()) return;
        const auto url=QUrl::fromEncoded(target.toUtf8(),QUrl::StrictMode);
        if (url.isEmpty() || !url.isValid() || prefs().value("webBases").toMap()!=bases)
            d->error=source.isEmpty() ? "Remote changed. Reopen the menu to review its web address." :
                                       "The remote or branch changed. Refresh and review the comparison.";
        else if (!QDesktopServices::openUrl(url)) d->error="Cannot open the browser.";
        else d->error.clear();
        emit activityChanged();
    };
    auto read=[=] {
        try { return refspec::webDestination(path,bases,name,expected,source,base,local); }
        catch (const std::exception &) { return QString{}; }
    };
    if (!refspec::request(this,"refspec.visit",jobs::Priority::Foreground,std::move(read),publish)) {
        d->error="Busy. Retry opening this remote.";
        emit activityChanged();
    }
}

void Workspace::launch(const QString &tool, const QString &target,const QString &editor)
{
    if (root().isEmpty() && tool!="terminal") return;
    const auto path = target.isEmpty() ? root() : QDir(root()).filePath(target);
    bool started = false;
    if (tool=="folder") started = QDesktopServices::openUrl(QUrl::fromLocalFile(path));
    else if (tool=="issue") {
        const QUrl url(target,QUrl::StrictMode);
        if (url.isValid() && url.scheme()=="https" && !url.host().isEmpty() && url.userInfo().isEmpty())
            started=QDesktopServices::openUrl(url);
    } else if (tool=="terminal" || tool=="editor") {
        auto launch=[this,tool,editor,path,project=root(),prefs=d->prefs](std::stop_token) -> Delivery {
            bool ok=false;
            if (tool=="terminal") {
                const auto command=refspec::terminal(prefs.value(tool).toString(),prefs.value("terminalArgs").toString());
                const auto directory=project.isEmpty()?QDir::homePath():project;
                auto args=QProcess::splitCommand(command.arguments);
                for (auto &arg : args) arg.replace("{repo}",directory);
                if (!command.program.isEmpty()) ok=QProcess::startDetached(command.program,args,directory);
            } else {
                const auto program=refspec::editorProgram(editor.isEmpty()?prefs.value(tool).toString():editor);
                const auto args=refspec::editorArguments(program,prefs.value("editorMode").toString(),path);
                if (!program.isEmpty()) ok=QProcess::startDetached(program,args,project);
            }
            if (ok) return {};
            return [this,project] {
                if (project!=root()) return;
                d->error="Cannot launch the selected tool. Check the path in Settings.";
                emit activityChanged();
            };
        };
        started=jobs::submit(this,"refspec.launch",jobs::Lane::Write,jobs::Priority::Foreground,std::move(launch),
            {.onFailure=[this] {
                d->error="Could not confirm the tool launch.";
                emit activityChanged();
            }});
    }
    if (!started) {
        d->error = "Cannot launch the selected tool. Check the path in Settings.";
        emit activityChanged();
    }
}
