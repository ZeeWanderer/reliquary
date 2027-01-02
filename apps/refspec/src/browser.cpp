#include "browser.h"
#include "pagereader.h"
#include "foldreader.h"
#include "repositories.h"
#include "workspace.h"
#include <QClipboard>
#include <QDir>
#include <QDesktopServices>
#include <QTemporaryDir>
#include <QFileInfo>
#include <QSaveFile>
#include <QFont>
#include <QQuickWindow>
#include <QtQml/qqml.h>
#include <QQuickStyle>
#include <QGuiApplication>
#include <QPointer>
#include <QTimer>
#include <functional>
#include <algorithm>
#include <stop_token>

import refspec.git;
import refspec.requests;
import reliquary.settings;

namespace jobs = reliquary::jobs;

namespace {
const QString allBranches = QStringLiteral("All branches");
const QString currentBranch = QStringLiteral("Current branch");

bool followsHead(const QString &reference)
{
    return reference==allBranches || reference==currentBranch;
}

const QString filtered = QStringLiteral("Selected refs");

struct ReturnPoint {
    QString reference, commit, base;
    QStringList filters;
    qreal offset=0;
    int index=-1, parent=0;
};

struct Tab {
    ReturnPoint prior;
    QStringList filters;
    refspec::Repository repo;
    QString scope = allBranches;
    QString reference = allBranches;
    QString mode, query;
    bool firstParent=false,topology=false;
    QVariantMap disclosures, sections, review;
    QSet<QString> staleSections;
    QByteArray before, after;
    std::shared_ptr<HistoryModel> history;
    int selected = -1;
    int parent = 0;
    int file = -1;
    QString base;
    QVariantMap endpoints,range;
    bool loaded = false;
};

QStringList starts(const refspec::Repository &repo,const QString &ref,const QStringList &filters={})
{
    if (ref==filtered) {
        QStringList included,excluded;
        for (const auto &name : filters) {
            const auto omit=name.startsWith('^');
            const auto id=starts(repo,omit?name.mid(1):name).value(0);
            if (id.isEmpty()) return {};
            if (omit) excluded << "^"+id;
            else included << id;
        }
        return (included.isEmpty()?repo.tips:included)+excluded;
    }
    if (ref==allBranches) return repo.tips;
    if (ref=="HEAD" || ref==currentBranch) {
        if (repo.head.isEmpty()) return {};
        QStringList tips{repo.head};
        if (ref==currentBranch && !repo.tracking.isEmpty() && repo.tracking!=repo.head)
            tips << repo.tracking;
        return tips;
    }
    for (const auto &value : repo.refs) {
        const auto row = value.toMap();
        if (row["kind"].toString()+"/"+row["name"].toString()==ref) return {row["id"].toString()};
    }
    return {};
}

QString focusKey(const QString &path)
{
    return "history/focus/"+QString::fromLatin1(path.toUtf8().toHex());
}

QString disclosureKey(const QString &path)
{
    return "navigation/"+QString::fromLatin1(path.toUtf8().toHex());
}

using Delivery = std::function<void()>;
using Read = std::function<Delivery(std::stop_token)>;
}

struct Browser::State {
    Browser &ui;
    Workspace workspace;
    Repositories repositories;
    refspec::Navigation navigation;
    bool remember = false;
    QSet<QString> closedDuringRestore;
    bool replacedDuringRestore = false;
    QList<Tab> tabs;
    QVariantMap owners;
    QStringList publishedTabs;
    int active = -1;
    Tab empty;
    QPointer<HistoryModel> visible;
    QMetaObject::Connection opening;
    refspec::Details details;
    QVariantList files;
    refspec::Patch patch;
    bool refreshDiff = false;
    QVariantMap revision, fixed;
    QList<QVariantMap> blameTrail;
    bool working=false;
    QList<std::shared_ptr<QTemporaryDir>> externalCopies;
    QString error,untrusted;
    QTimer delay;
    Read pending;
    std::stop_source stop;
    QStringList dropFailures;
    bool running = false, checking=false, exporting=false;
    int pendingFile = -1;
    bool attaching = false;
    struct SectionJob {
        std::stop_source stop;
        bool expanded=false;
    };
    QMap<QString,SectionJob> sectionJobs;
    void stopSections()
    {
        for (auto &job : sectionJobs) job.stop.request_stop();
        sectionJobs.clear();
    }

    Tab &tab() { return active<0 ? empty : tabs[active]; }

    explicit State(Browser &owner) : ui(owner)
    {
        QObject::connect(&workspace,&Workspace::sectionChanged,&ui,[this] {
            if (visible) visible->setActive(visible==ui.history() && workspace.section()=="dashboard");
            if (refreshDiff && workspace.section()=="dashboard" && ui.file()>=0) ui.compare(ui.file());
        });
        QObject::connect(&workspace,&Workspace::projectReady,&ui,[this](const QString &path,const QString &group) {
            if (!group.trimmed().isEmpty()) {
                repositories.opened(path,true);
                repositories.group(path,group);
            }
            ui.open(path);
        });
        QObject::connect(&ui,&Browser::activityChanged,&ui,[this] { workspace.setBrowsing(running || bool(pending)); });
        QObject::connect(&workspace,&Workspace::referencesChanged,&ui,[this] {
            if (active>=0) ui.load(tab().repo.path,true,true);
        });
        QObject::connect(&workspace,&Workspace::declarationsInvalidated,&ui,[this](const QString &path) {
            navigation.invalidate(path);
        });
        QObject::connect(&workspace,&Workspace::modulesChanged,&ui,[this] {
            if (active<0) return;
            const QString group="submodules";
            if (sectionJobs.contains(group)) sectionJobs.take(group).stop.request_stop();
            tab().staleSections.insert(group);
            emit ui.refreshSections();
        });
        QObject::connect(&workspace,&Workspace::changedHead,&ui,[this](const QString &path) {
            QString common;
            for (const auto &t : std::as_const(tabs)) if (t.repo.path==path) common=t.repo.commonDir;
            for (auto &t : tabs)
                if (t.repo.path==path || (!common.isEmpty() && t.repo.commonDir==common)) t.loaded=false;
            if (active>=0 && !tab().loaded) ui.refresh();
        });
        QObject::connect(&workspace,&Workspace::diffOptionsChanged,&ui,[this,options=refspec::Preferences(workspace.diffOptions()).diff]() mutable {
            const auto next=refspec::Preferences(workspace.diffOptions()).diff;
            const bool restyle=std::exchange(options,next)==next;
            if (attaching || active<0) return;
            if (restyle && ui.pendingFile()<0 && patch.media.value("type")=="paged") return;
            const int target=ui.pendingFile()>=0 ? ui.pendingFile() : ui.file();
            refreshDiff=target>=0;
            if (refreshDiff && workspace.section()=="dashboard") ui.compare(target);
        });
        QObject::connect(&ui,&Browser::projectChanged,&ui,[this] {
            const auto paths=ui.tabs();
            if (paths!=publishedTabs) {
                publishedTabs=paths;
                emit ui.tabsChanged();
            }
            // Keep presentation metadata only while its canonical path is open.
            if (!owners.isEmpty()) {
                QVariantMap open;
                for (const auto &t : std::as_const(tabs)) {
                    const auto name=owners.value(t.repo.path).toString();
                    if (!name.isEmpty()) open.insert(t.repo.path,name);
                }
                owners=std::move(open);
            }
            if (!remember) return;
            reliquary::Settings settings;
            settings.setValue("session/tabs",ui.tabs());
            settings.setValue("session/tabOwners",ui.tabOwners());
            settings.setValue("session/active",active);
        });
        delay.setSingleShot(true);
        QObject::connect(&delay,&QTimer::timeout,&ui,[this]{ start(); });
    }

    void finish(Delivery result)
    {
        running = false;
        const bool external=std::exchange(checking,false);
        if (!stop.stop_requested()) {
            if (external && (workspace.reviewHeld() || workspace.busy() || workspace.writing() || !workspace.tallyVisible()))
                workspace.recheckRefs();
            else if (result) result();
        }
        start();
        if (!running && !pending && !tab().review.isEmpty())
            emit ui.restoreReview(std::exchange(tab().review,{}));
        emit ui.activityChanged();
    }

    ~State() { stopSections(); stop.request_stop(); }

    void cancel()
    {
        if (std::exchange(checking,false)) workspace.recheckRefs();
        stop.request_stop();
        // Retire the old worker independently. Its generation cannot publish
        // or clear the busy flag of the replacement.
        jobs::cancel(&ui,"refspec.browse");
        running=false;
        delay.stop();
        pending = {};
        pendingFile=-1;
        untrusted.clear();
        error.clear();
    }

    void schedule(Read read, int debounce=0, bool external=false, int fileRequest=-1)
    {
        // Passive discovery is scheduled only when idle. Preserve any
        // foreground diagnostic until the user initiates another operation.
        if (!external) cancel();
        checking=external;
        pendingFile=fileRequest;
        pending = std::move(read);
        if (debounce) delay.start(debounce);
        start();
        emit ui.activityChanged();
    }

    // File exports own a frozen selection and must survive a tab switch or
    // detached view. They do not occupy or cancel the active read request.
    void saveFile(Read write)
    {
        exporting=true;
        error.clear();
        auto run=[this,write=std::move(write)](std::stop_token token) {
            Delivery result;
            try { result=write(token); }
            catch (const std::exception &e) {
                result=[this,message=QString::fromUtf8(e.what())]{error=message;};
            }
            return [this,result=std::move(result)] {
                exporting=false;
                if (result) result();
                emit ui.activityChanged();
            };
        };
        if (!jobs::submit(&ui,"refspec.export",jobs::Lane::Write,jobs::Priority::Foreground,
                          std::move(run),{.resource="refspec.export",.onFailure=[this] {
                              exporting=false;
                              error="Export interrupted. Check the destination.";
                              emit ui.activityChanged();
                          }})) {
            exporting=false;
            error="Busy. Retry the export.";
        }
        emit ui.activityChanged();
    }

    void start()
    {
        if (running || !pending || delay.isActive()) return;
        running = true;
        stop = std::stop_source{};
        // The worker owns copies of its inputs. Only deliveries run against GUI state.
        auto run=[this,token=stop.get_token(),read=std::exchange(pending,{})]() -> Delivery {
            try {
                return read(token);
            } catch (const refspec::OwnershipError &e) {
                return [this,path=e.path,reason=QString::fromUtf8(e.what())] {
                    untrusted=path;
                    error=reason;
                    emit ui.ownershipReview(path);
                };
            } catch (const std::exception &e) {
                return [this,reason=QString::fromUtf8(e.what())] { error = reason; };
            }
        };
        const auto priority=checking ? jobs::Priority::Idle : jobs::Priority::Foreground;
        if (!refspec::request(&ui,"refspec.browse",priority,std::move(run),
                              [this](Delivery result){finish(std::move(result));},
                              {.onFailure=[this]{ finish([this]{ error="Could not read the repository."; }); }},stop)) {
            running=checking=false;
            error="Too many requests. Retry after the current operation.";
            emit ui.activityChanged();
        }
    }

    void attach(bool keepReview=false,bool sameWorktree=false)
    {
        stopSections();
        attaching = true;
        const auto &r = tab().repo;
        if (!sameWorktree) workspace.attach(r.path,r.branch,r.head,r.bare,tab().loaded,r.operation,r.gitDir,r.commonDir);
        attaching = false;
        emit ui.disclosuresChanged();
        emit ui.sectionsChanged();
        emit ui.projectChanged();
        if (keepReview) {
            activateHistory();
            emit ui.selectionChanged();
        } else showPage();
    }

    void activateHistory()
    {
        QObject::disconnect(opening);
        if (visible && visible!=ui.history()) visible->setActive(false);
        visible = ui.history();
        if (visible) visible->setActive(workspace.section()=="dashboard");
        emit ui.historyChanged();
    }

    void showPage()
    {
        auto &t=tab();
        details={};
        files.clear();
        patch={};
        activateHistory();
        // Keep the first page scrollable when many newer tips precede HEAD.
        // The background index locates it without another walk or blocking open.
        const bool locate=t.history && t.selected<0 && followsHead(t.scope) && !t.repo.head.isEmpty();
        const bool waiting=locate && t.history->awaitOpening(t.repo.head);
        if (waiting) {
            opening=QObject::connect(visible,&HistoryModel::extentChanged,&ui,[this] {
                auto &t=tab();
                if (!visible || visible!=t.history.get() || t.selected>=0 || t.history->awaitOpening(t.repo.head)) return;
                QObject::disconnect(opening);
                const int index=qMax(0,t.history->find(t.repo.head));
                if (running || pending) return;
                inspect(index,0,false,0);
                emit ui.revealRow(index);
            });
        } else if (locate) t.selected=t.history->find(t.repo.head);
        if (!t.history || !t.history->rowCount() || waiting) {
            emit ui.selectionChanged();
            emit ui.detailsChanged();
            emit ui.comparisonChanged();
            if (!t.review.isEmpty()) emit ui.restoreReview(std::exchange(t.review,{}));
        } else {
            inspect(qMax(t.selected,0),t.parent,!t.after.isEmpty(),0,t.base);
        }
    }

    void inspect(int index, int parent, bool restoreFile=false, int debounce=65, QString base={})
    {
        auto &t = tab();
        if (!t.history) return;
        const auto row = t.history->row(index);
        const auto id = row.value("id").toString();
        const auto parents = row.value("parents").toStringList();
        if (id.isEmpty() || parent<0 || (parent && parent>=parents.size())) return;
        QObject::disconnect(opening);
        t.selected = index;
        t.parent = parent;
        t.base = base;
        if (base.isEmpty() || t.range["base"]!=base || t.range["target"]!=id) t.range.clear();
        if (base.isEmpty() || t.endpoints["base"].toMap()["id"]!=base || t.endpoints["target"].toMap()["id"]!=id)
            t.endpoints.clear();
        emit ui.rangeChanged();
        t.history->pin(index,base);
        t.file = -1;
        if (!restoreFile) { t.before.clear(); t.after.clear(); }
        details = {};
        files.clear();
        patch = {};
        emit ui.selectionChanged();
        emit ui.detailsChanged();
        emit ui.comparisonChanged();
        schedule([this,path=t.repo.path,id,base=base.isEmpty()?parents.value(parent):base,restoreFile](std::stop_token token) {
            auto result = refspec::inspect(path,id,base,token);
            QVariantList rows;
            for (const auto &change : result.paths) {
                auto label = refspec::displayPath(change.after);
                if (change.before!=change.after) label.prepend(refspec::displayPath(change.before)+" → ");
                rows << QVariantMap{{"path",label},{"status",change.status},
                                     {"previous",change.before.isValidUtf8() ? QString::fromUtf8(change.before) : QString{}},
                                     {"name",change.after.isValidUtf8() ? QString::fromUtf8(change.after) : QString{}}};
            }
            return [this,result=std::move(result),rows=std::move(rows),restoreFile] {
                details = result;
                files = rows;
                emit ui.detailsChanged();
                if (restoreFile) {
                    auto &t = tab();
                    for (int i=0;i<details.paths.size();++i) {
                        const auto &change = details.paths.at(i);
                        if (t.before==change.before && t.after==change.after) { ui.compare(i); return; }
                    }
                    t.before.clear();
                    t.after.clear();
                }
                if (!files.isEmpty() && workspace.prefs().value("openFirstChange").toBool()) ui.compare(0);
            };
        },debounce);
    }

    enum class Selection { Locate, KeepIfVisible };

    void navigate(QString reference,QString mode={},QString query={},QString target={},QString base={},
                  Selection selection=Selection::Locate,int options=-1,QStringList filters={},ReturnPoint restore={})
    {
        if (reference==filtered && filters.isEmpty()) filters=tab().filters;
        auto tips = mode=="follow" ? QStringList{reference} : starts(tab().repo,reference,filters);
        // An annotated tag can outlive the branch which contained its commit.
        if (reference==allBranches && !base.isEmpty() && !target.isEmpty() &&
            tab().endpoints.value("base").toMap()["id"]==base && tab().endpoints.value("target").toMap()["id"]==target)
            tips << base << target;
        const auto reach = followsHead(reference) ? tab().repo.reach : refspec::Reach{};
        const bool first=options<0 ? tab().firstParent : options&1;
        const bool topo=options<0 ? tab().topology : options&2;
        const bool tag=reference.startsWith("tags/") && mode!="follow";
        schedule([this,path=tab().repo.path,reference,tips,mode,query,target,base,reach,selection,first,topo,filters,restore,tag](std::stop_token token) {
            if (tag) refspec::checkTagCommits(path,tips,token);
            auto result = HistoryModel::read(path,tips,mode,query,token,{target,base},reach.tips,reach.tracked,first,topo);
            return [this,reference,mode,query,target,base,selection,first,topo,filters,restore,result=std::move(result)] {
                auto model=std::make_shared<HistoryModel>(result);
                auto &t = tab();
                int index=model->find(target);
                const bool missing = (!target.isEmpty() && index<0) || (!base.isEmpty() && model->find(base)<0);
                if (selection==Selection::Locate && missing) {
                    error="Revision outside the available history.";
                    return;
                }
                if (!mode.isEmpty() && t.mode.isEmpty()) {
                    t.prior={t.reference,ui.commit()["id"].toString(),t.base,t.filters,
                             t.history?t.history->rowOffset():0,t.selected,t.parent};
                } else if (mode.isEmpty()) t.prior={};
                t.filters=filters;
                t.firstParent=first;
                t.topology=topo;
                const bool keep = selection==Selection::KeepIfVisible && !missing && index>=0;
                if (keep) emit ui.leavingReview();
                else {
                    t.review.clear();
                    t.before.clear();
                    t.after.clear();
                    t.parent = 0;
                }
                if (remember && mode.isEmpty() && (reference==currentBranch)!=ui.branchFocused())
                    reliquary::Settings().setValue(focusKey(t.repo.path),reference==currentBranch);
                t.reference = reference;
                t.mode = mode;
                t.query = query;
                t.scope = mode.isEmpty() ? reference : mode+" · "+query;
                if (index<0 && followsHead(t.scope)) index=model->find(t.repo.head);
                t.history = std::move(model);
                t.selected = index;
                if (!restore.reference.isEmpty() && index>=0 && !missing) {
                    t.parent=restore.parent;
                    t.history->restoreRowOffset(restore.offset+(index-restore.index));
                } else if (index>0) t.history->restoreRowOffset(index-3);
                t.file = -1;
                t.base = missing ? QString{} : base;
                showPage();
            };
        });
    }
};

void Browser::configureUi()
{
    qmlRegisterType<FoldReader>("Refspec.Preview",1,0,"FoldReader");
    qmlRegisterType<PageReader>("Refspec.Preview",1,0,"PageReader");
    QCoreApplication::setApplicationVersion(REFSPEC_VERSION);
    QQuickStyle::setStyle("Basic");
    QQuickWindow::setTextRenderType(QQuickWindow::NativeTextRendering);
    // Translucent panels can cross screens with different subpixel layouts.
    auto font=QGuiApplication::font();
    font.setStyleStrategy(QFont::NoSubpixelAntialias);
    QGuiApplication::setFont(font);
}

Browser::Browser() : state(std::make_unique<State>(*this)) {}
Browser::~Browser() = default;
QObject *Browser::workspace() const { return &state->workspace; }
QObject *Browser::repositories() const { return &state->repositories; }
void Browser::remember(bool enabled,bool activateLast)
{
    state->workspace.remember(enabled);
    if (enabled && !reliquary::settingsLoaded()) {
        // Drafts can already be edited. Keep session tab persistence off
        // until we know what else was open.
        reliquary::settingsReady(this,[this,activateLast] {
            remember(true,activateLast && !busy() && tabs().isEmpty());
        });
        return;
    }
    state->remember = enabled;
    if (!enabled) return;
    state->repositories.restore();
    reliquary::Settings settings;
    auto owners=settings.value("session/tabOwners").toMap();
    owners.insert(state->owners);
    state->owners=std::move(owners);
    const auto opened=tabs();
    const auto closed=std::exchange(state->closedDuringRestore,{});
    const bool replaced=std::exchange(state->replacedDuringRestore,false);
    if (!replaced) {
        for (const auto &path : settings.value("session/tabs").toStringList()) {
            if (opened.contains(path) || closed.contains(path)) continue;
            Tab t;
            t.repo.path = path;
            state->tabs.append(t);
        }
    }
    if (!opened.isEmpty() || replaced || !closed.isEmpty()) emit projectChanged();
    else if (activateLast && !state->tabs.isEmpty())
        activate(qBound(0,settings.value("session/active").toInt(),int(state->tabs.size())-1));
}
QVariantMap Browser::unifiedLayout() const { return state->patch.unifiedLayout; }
QVariantMap Browser::splitLayout() const { return state->patch.splitLayout; }
QVariantList Browser::split() const { return state->patch.split; }
bool Browser::firstParent() const { return state->tab().firstParent; }
bool Browser::topology() const { return state->tab().topology; }
void Browser::historyOptions(bool first,bool topo)
{
    if (current()<0) return;
    const auto &t=state->tab();
    state->navigate(t.reference,t.mode,t.query,commit()["id"].toString(),t.base,
                    State::Selection::KeepIfVisible,int(first)+2*int(topo));
}

QString Browser::comparisonBase() const { return state->tab().base; }
QVariantMap Browser::endpoints() const { return state->tab().endpoints; }
QVariantMap Browser::range() const { return state->tab().range; }

void Browser::compareRefs(const QVariantMap &base,const QVariantMap &target)
{
    const auto from=base["id"].toString(),to=target["id"].toString();
    const auto eligible=[this](const QString &oid) {
        if (history()->position(oid)>=0 || head()==oid) return true;
        return std::ranges::any_of(state->tab().repo.refs,[&](const QVariant &v) {
            const auto row=v.toMap();
            return row["id"]==oid;
        });
    };
    if (from.isEmpty() || to.isEmpty() || from==to || !history() || !eligible(from) || !eligible(to)) return;
    auto compare=[this,base,target,from,to] {
        state->tab().endpoints={{"base",base},{"target",target}};
        reveal(to,from);
    };
    // A ref outside the loaded graph can point to a blob. Leave the current
    // comparison intact until both requested endpoints are usable.
    QStringList unknown;
    for (const auto &id : {from,to}) if (history()->position(id)<0 && head()!=id) unknown<<id;
    if (unknown.isEmpty()) compare();
    else state->schedule([path=state->tab().repo.path,unknown,compare](std::stop_token token) {
        refspec::checkTagCommits(path,unknown,token);
        return compare;
    });
}

void Browser::readRange()
{
    const auto from=comparisonBase(),to=commit()["id"].toString();
    if (from.isEmpty() || to.isEmpty()) return;
    state->schedule([this,path=state->tab().repo.path,from,to](std::stop_token token) {
        auto result=refspec::revisionRange(path,from,to,token);
        return [this,result=std::move(result)] {
            state->tab().range=result;
            emit rangeChanged();
        };
    });
}

void Browser::swapComparison()
{
    const auto &t = state->tab();
    if (t.base.isEmpty()) return;
    const auto index = t.history->find(t.base);
    if (index>=0) {
        if (!t.endpoints.isEmpty()) {
            auto &pair=state->tab().endpoints;
            const auto old=pair.value("base");
            pair["base"]=pair.value("target");
            pair["target"]=old;
        }
        state->inspect(index,0,false,0,commit()["id"].toString());
    }
}

QStringList Browser::filters() const { return state->tab().filters; }

void Browser::filterRef(const QString &ref,int sign)
{
    const auto &t=state->tab();
    if (!t.history || (!ref.isEmpty() && (ref==filtered || starts(t.repo,ref).isEmpty()))) return;
    auto list=t.filters;
    if (ref.isEmpty()) list.clear();
    else {
        list.removeAll(ref);
        list.removeAll("^"+ref);
        if (sign) list << (sign>0?ref:"^"+ref);
    }
    state->navigate(list.isEmpty()?allBranches:filtered,{},{},commit()["id"].toString(),{},
                    State::Selection::KeepIfVisible,-1,list);
}

void Browser::followFile(const QString &path,bool fromHead)
{
    const auto id=fromHead ? head() : commit()["id"].toString();
    if (history() && !path.isEmpty() && !id.isEmpty()) state->navigate(id,"follow",path);
}

void Browser::search(const QString &mode,const QString &query,const QString &scope)
{
    const auto &t = state->tab();
    if (!t.history || query.isEmpty() ||
        (mode!="author" && mode!="content" && mode!="message" && mode!="path" && mode!="id")) return;
    state->navigate(scope=="HEAD" ? scope : scope=="All refs" ? allBranches : t.reference,mode,query);
}

QVariantMap Browser::revision() const { return state->revision; }
void Browser::clearSearch()
{
    if (!history()) return;
    const auto &point=state->tab().prior;
    if (point.reference.isEmpty()) state->navigate(reference());
    else state->navigate(point.reference,{},{},point.commit,point.base,State::Selection::KeepIfVisible,-1,
                         point.filters,point);
}

void Browser::explore(const QString &folder)
{
    if (selected()<0 && state->fixed.isEmpty()) return;
    const auto id = commit()["id"].toString();
    state->schedule([this,path=state->tab().repo.path,id,folder](std::stop_token token) {
        auto items = refspec::tree(path,id,folder,token);
        return [this,folder,items=std::move(items)] {
            state->blameTrail.clear();
            state->revision = {{"folder",folder},{"items",items}};
            emit revisionChanged();
        };
    });
}

void Browser::readFile(const QString &file,bool blame)
{
    if ((selected()<0 && state->fixed.isEmpty()) || file.isEmpty()) return;
    const auto id = commit()["id"].toString();
    const auto folder=file.contains('/') ? file.section('/',0,-2) : QString{};
    const bool load=!state->revision.contains("items") || state->revision["folder"]!=folder;
    state->schedule([this,path=state->tab().repo.path,id,file,blame,folder,load](std::stop_token token) {
        auto data = refspec::readRevision(path,id,file,blame,token);
        auto items=load ? refspec::tree(path,id,folder,token) : QVariantList{};
        return [this,id,file,blame,data=std::move(data),items=std::move(items),folder,load] {
            if (load) {
                state->revision["items"]=items;
                state->revision["folder"]=folder;
            }
            state->blameTrail.clear();
            state->revision.insert("id",id);
            state->revision.remove("line");
            state->revision.insert("back",false);
            state->revision.insert("file",file);
            state->revision.insert("blame",blame);
            state->revision.insert("content",data);
            emit revisionChanged();
        };
    });
}

void Browser::copyCommits(const QStringList &ids,const QString &field)
{
    const auto root=state->workspace.root();
    if (root.isEmpty()) return;
    state->schedule([this,root,ids,field](std::stop_token token) {
        auto text=refspec::commitText(root,ids,field,token);
        return [this,text=std::move(text)] { copyText(text); };
    });
}

void Browser::savePatches(const QString &root,const QStringList &ids,const QUrl &url)
{
    if (root!=state->workspace.root() || root.isEmpty() || busy() || !url.isLocalFile()) {
        state->error="Review the selected commits and destination again.";
        emit activityChanged();
        return;
    }
    state->saveFile([root,ids,url](std::stop_token token) {
        refspec::saveCommitPatches(root,ids,url.toLocalFile(),token);
        return [] {};
    });
}

void Browser::saveStash(const QString &root,const QString &id,const QUrl &url)
{
    if (root!=state->workspace.root() || root.isEmpty() || busy() || !url.isLocalFile()) {
        state->error="Review the stash and destination again.";
        emit activityChanged();
        return;
    }
    state->saveFile([root,id,url](std::stop_token token) {
        refspec::saveStashPatch(root,id,url.toLocalFile(),token);
        return [] {};
    });
}

void Browser::saveRevision(const QString &root,const QString &id,const QString &file,const QUrl &url,bool external)
{
    if (root!=state->workspace.root() || root.isEmpty() || (external ? file.isEmpty() : !url.isLocalFile()) || busy()) {
        state->error="Check the selected repository and destination and retry.";
        emit activityChanged();
        return;
    }
    state->saveFile([this,root,id,file,url,external](std::stop_token token) {
        auto destination=url.toLocalFile();
        std::shared_ptr<QTemporaryDir> temporary;
        if (external) {
            temporary=refspec::backgroundLifetime<QTemporaryDir>();
            const auto name=QFileInfo(file).fileName();
            if (!temporary->isValid() || name.isEmpty() || name=="." || name==".." ||
                name.endsWith(".desktop",Qt::CaseInsensitive))
                throw std::runtime_error("Cannot open this file as a temporary document.");
            destination=temporary->filePath(name);
        }
        refspec::saveRevision(root,id,file,destination,external,token);
        return [this,temporary,destination] {
            if (!temporary) return;
            if (QDesktopServices::openUrl(QUrl::fromLocalFile(destination))) state->externalCopies.append(temporary);
            else state->error="No application opened the temporary copy.";
        };
    });
}

void Browser::followBlame(int line,bool back)
{
    if (busy() || line<1 || !state->revision.value("blame").toBool()) return;
    auto current=state->revision;
    current["line"]=line;
    if (back) {
        if (state->blameTrail.isEmpty()) return;
        state->revision=state->blameTrail.takeLast();
        state->error.clear();
        emit revisionChanged();
        emit activityChanged();
        return;
    }
    state->schedule([this,current,path=state->tab().repo.path,line](std::stop_token token) {
        auto prior=refspec::priorBlame(path,current["id"].toString(),current["file"].toString(),line,token);
        return [this,current,prior] {
            if (state->revision.isEmpty()) return;
            if (state->blameTrail.size()>=16) state->blameTrail.removeFirst();
            state->blameTrail.append(current);
            state->revision.insert(prior);
            state->revision["back"]=true;
            emit revisionChanged();
        };
    });
}

void Browser::dismissRevision()
{
    state->blameTrail.clear();
    state->revision.clear();
    emit revisionChanged();
}

void Browser::compareTo(const QString &id)
{
    if (selected()<0) return;
    if (!id.isEmpty() && history()->find(id)<0) return;
    state->inspect(selected(),0,false,0,id);
}
void Browser::moveTab(int from,int to)
{
    if (from<0 || to<0 || from>=tabs().size() || to>=tabs().size()) return;
    const auto active = state->tab().repo.path;
    state->tabs.move(from,to);
    state->active = tabs().indexOf(active);
    emit projectChanged();
}
QStringList Browser::tabs() const
{
    QStringList paths;
    for (const auto &t : state->tabs) paths << t.repo.path;
    return paths;
}
QVariantMap Browser::tabOwners() const { return state->owners; }
int Browser::current() const { return state->active; }
QString Browser::headBranch() const { return state->tab().repo.branch; }
QString Browser::branch() const
{
    auto &repo = state->tab().repo;
    return (repo.bare ? "Bare · " : "") + (repo.branch.isEmpty() ? "Detached" : repo.branch);
}
QString Browser::tracking() const { return state->tab().repo.tracking; }
QString Browser::upstream() const { return state->tab().repo.upstream; }
QString Browser::divergence() const { return state->tab().repo.divergence; }
QString Browser::reference() const { return state->tab().reference; }
bool Browser::branchFocused() const { return reference()==currentBranch; }

void Browser::focusBranch(bool enabled)
{
    const auto &t = state->tab();
    if (!t.history || enabled==branchFocused() || (enabled && t.repo.head.isEmpty())) return;
    state->navigate(enabled ? currentBranch : allBranches,t.mode,t.query,commit()["id"].toString(),
                    t.base,State::Selection::KeepIfVisible);
}
QStringList Browser::remotes() const { return state->tab().repo.remotes; }
QVariantMap Browser::disclosures() const { return state->tab().disclosures; }
QVariantMap Browser::sections() const
{
    auto result = state->tab().sections;
    for (auto it=state->sectionJobs.cbegin(); it!=state->sectionJobs.cend(); ++it) {
        if (!it->expanded) continue;
        auto section=result.value(it.key()).toMap();
        if (section.contains("rows")) continue;
        section["loading"]=true;
        result[it.key()]=section;
    }
    return result;
}

void Browser::disclose(const QString &group,bool expanded)
{
    auto &t = state->tab();
    if (!t.loaded) return;
    t.disclosures[group] = expanded;
    if (state->remember) reliquary::Settings().setValue(disclosureKey(t.repo.path),t.disclosures);
    emit disclosuresChanged();
}

void Browser::requestSection(const QString &group,bool visible,bool expanded)
{
    auto &t = state->tab();
    if (group!="worktrees" && group!="submodules") return;
    auto &jobs=state->sectionJobs;
    if (const auto job=jobs.find(group); job!=jobs.end()) {
        if (visible && expanded==job->expanded) return;
        const bool loading=job->expanded;
        job->stop.request_stop();
        jobs.erase(job);
        if (loading) emit sectionsChanged();
    }
    if (!visible || !t.loaded) return;
    const auto cached=t.sections.value(group).toMap();
    if (!t.staleSections.contains(group) && !cached.isEmpty() &&
        (!expanded || !cached.value("summary").toBool())) return;
    auto &request=jobs[group];
    request.expanded=expanded;
    const auto token=request.stop.get_token();
    const bool loading=expanded && !cached.contains("rows");
    auto publish=[this,token,group,loading,expanded](QVariantMap result) {
        if (token.stop_requested()) return;
        state->sectionJobs.remove(group);
        auto &t=state->tab();
        t.staleSections.remove(group);
        if (!expanded) result.insert("summary",true);
        if (loading || t.sections.value(group)!=result) {
            t.sections[group]=std::move(result);
            emit sectionsChanged();
        }
    };
    const auto section=group=="worktrees" ? refspec::Section::Worktrees : refspec::Section::Submodules;
    const refspec::ProjectLocation location=t.repo;
    auto read=[reader=state->navigation,location,section,expanded,token] {
        try {
            const auto data=reader.read(location,section,expanded ? refspec::Detail::Rows : refspec::Detail::Count,token);
            QVariantMap result{{"truncated",data.truncated}};
            if (expanded) result["rows"]=data.rows;
            else result["count"]=data.count;
            return result;
        }
        catch (const std::exception &e) { return QVariantMap{{"error",QString::fromUtf8(e.what())}}; }
    };
    const auto priority=expanded ? jobs::Priority::Visible : jobs::Priority::Prefetch;
    if (!refspec::request(this,"refspec.section."+group,priority,std::move(read),publish,{},request.stop)) {
        publish({{"error","Busy. Reopen this section to retry."}});
    } else if (loading) emit sectionsChanged();
}

void Browser::saveReview(const QVariantMap &position)
{
    if (current()>=0 && state->tab().review.isEmpty()) state->tab().review=position;
}

void Browser::visitProject(const QString &path)
{
    const auto i = tabs().indexOf(path);
    if (i>=0) activate(i);
    else if (!path.isEmpty()) open(path);
}

QString Browser::head() const { return state->tab().repo.head; }
QVariantList Browser::refs() const { return state->tab().repo.refs; }
bool Browser::refsTruncated() const { return state->tab().repo.truncated; }
QString Browser::scope() const { return state->tab().scope; }
HistoryModel *Browser::history() const { return state->tab().history.get(); }
QVariantMap Browser::commit() const { return !state->fixed.isEmpty() ? state->fixed : history() ? history()->row(selected()) : QVariantMap{}; }
QVariantList Browser::comparisonChoices() const { return history() ? history()->cached() : QVariantList{}; }
int Browser::selected() const { return state->tab().selected; }
int Browser::parentIndex() const { return state->tab().parent; }
QString Browser::message() const { return state->details.message; }
bool Browser::boundary() const { return state->details.boundary; }
QVariantList Browser::files() const { return state->files; }
int Browser::file() const { return state->tab().file; }
int Browser::pendingFile() const { return busy() ? state->pendingFile : -1; }
QVariant Browser::comparison() const { return QVariant::fromValue(state->patch); }
QVariantList Browser::lines() const { return state->patch.rows; }
QVariantMap Browser::media() const { return state->patch.media; }
bool Browser::snapshotLimited() const { return state->patch.snapshotLimited; }
QString Browser::previewLimit() const { return state->patch.previewLimit; }
QString Browser::summary() const
{
    const auto &p = state->patch;
    if (p.rows.isEmpty()) return p.notice;
    return QString("+%1   −%2").arg(p.insertions).arg(p.deletions);
}
QString Browser::error() const { return state->error; }
// User commands may preempt background discovery even during a file dialog.
bool Browser::busy() const { return state->exporting || (!state->checking && (state->running || bool(state->pending))); }

QStringList Browser::dropFailures() const { return state->dropFailures; }

void Browser::dismissDropFailures()
{
    state->dropFailures.clear();
    emit activityChanged();
}

void Browser::openFolders(const QList<QUrl> &urls)
{
    if (urls.isEmpty() || state->workspace.writing()) return;
    state->schedule([this,urls](std::stop_token token) {
        QStringList roots, failures;
        QVariantMap owners;
        for (const auto &url : urls) {
            if (token.stop_requested()) return Delivery{};
            if (!url.isLocalFile()) {
                failures << url.fileName()+" · Only local files and folders can be opened.";
                continue;
            }
            const auto path=url.toLocalFile();
            try {
                const auto repo=refspec::locate(path,token);
                if (!roots.contains(repo.path)) roots << repo.path;
                if (!repo.ownerName.isEmpty()) owners.insert(repo.path,repo.ownerName);
            } catch (const std::exception &e) {
                failures << path+" · "+QString::fromUtf8(e.what());
            }
        }
        return Delivery([this,roots,failures,owners] {
            state->dropFailures=failures;
            state->owners.insert(owners);
            if (!roots.isEmpty()) openProjects(roots);
            emit activityChanged();
        });
    });
}

void Browser::openFolder(const QUrl &url)
{
    if (url.isLocalFile()) open(url.toLocalFile());
}

void Browser::trust(const QString &path)
{
    if (path.isEmpty() || path!=state->untrusted) return;
    state->schedule([this,path](std::stop_token token) {
        refspec::trustDirectory(path,token);
        return [this,path] { open(path); };
    });
}

void Browser::open(const QString &path)
{
    load(path,false);
}

void Browser::load(const QString &path,bool preserve,bool external)
{
    const auto &old = state->tab();
    Tab pending;
    if (preserve) {
        pending.prior=old.prior;
        pending.filters=old.filters;
        pending.reference = old.reference;
        pending.firstParent=old.firstParent;
        pending.topology=old.topology;
        pending.mode = old.mode;
        pending.query = old.query;
        pending.parent = old.parent;
        pending.base = old.base;
        pending.endpoints=old.endpoints;
        pending.before = old.before;
        pending.after = old.after;
    }
    // Explicit refresh remains authoritative even when the tips are unchanged.
    const bool settled=preserve && old.history && !busy() && error().isEmpty() && state->visible==history();
    const bool automatic=settled && !old.loaded && old.history->problem().isEmpty() &&
        !state->refreshDiff && !state->details.boundary && state->patch.media.value("type")!="gitlink";
    const auto oid = preserve ? commit()["id"].toString() : QString{};
    const auto offset = history() ? history()->rowOffset() : 0;
    const bool cold = !reliquary::settingsLoaded();
    const bool restoreFocus = (state->remember || cold) && (!preserve || !old.history);
    const bool focused=restoreFocus && !cold && reliquary::Settings().value(focusKey(path)).toBool();
    // Old-form submodules have a real .git directory. Git's superproject
    // query reads the enclosing index, so only request it with evidence.
    const bool moduleHint=state->owners.contains(path) || std::ranges::any_of(
        old.sections.value("submodules").toMap().value("rows").toList(),
        [&path](const QVariant &row){ return row.toMap().value("path")==path; });
    state->schedule([this,path,t=std::move(pending),oid,offset,restoreFocus,focused,cold,moduleHint,settled,automatic,external,
                     previousRepo=old.repo,previous=selected()](std::stop_token token) mutable -> Delivery {
        t.repo = refspec::discover(path,token,moduleHint);
        t.loaded = true;
        const bool sameWorktree=external && t.repo.head==previousRepo.head && t.repo.branch==previousRepo.branch &&
            t.repo.operation==previousRepo.operation && t.repo.gitDir==previousRepo.gitDir &&
            t.repo.commonDir==previousRepo.commonDir && t.repo.bare==previousRepo.bare;
        if ((automatic || external) && t.repo==previousRepo) {
            return [this,external] {
                auto &t=state->tab();
                t.loaded=true;
                state->stopSections();
                for (const auto &name:t.sections.keys()) t.staleSections.insert(name);
                emit refreshSections();
                const auto &r=t.repo;
                if (!external) state->workspace.attach(r.path,r.branch,r.head,r.bare,true,r.operation,r.gitDir,r.commonDir);
            };
        }
        const bool deferred=restoreFocus && (cold || path!=t.repo.path);
        if (focused && !deferred) t.reference=currentBranch;
        auto tips = t.mode=="follow" ? QStringList{t.reference} : starts(t.repo,t.reference,t.filters);
        if (tips.isEmpty() && t.reference!="HEAD") {
            t.reference = allBranches;
            t.filters.clear();
            tips = t.repo.tips;
        }
        if (!t.endpoints.isEmpty() && !oid.isEmpty() && !t.base.isEmpty()) tips << oid << t.base;
        t.scope = t.mode.isEmpty() ? t.reference : t.mode+" · "+t.query;
        const auto reach=followsHead(t.scope) ? t.repo.reach : refspec::Reach{};
        auto seed = HistoryModel::read(t.repo.path,tips,t.mode,t.query,token,{oid,t.base},reach.tips,reach.tracked,t.firstParent,t.topology);
        return [this,t=std::move(t),seed=std::move(seed),oid,offset,previous,settled,sameWorktree,
                deferred]() mutable {
            t.history = std::make_shared<HistoryModel>(seed);
            t.selected = t.history->find(oid);
            if (t.selected<0 || (!t.base.isEmpty() && t.history->find(t.base)<0)) {
                t.parent = 0;
                t.base.clear();
                t.before.clear();
                t.after.clear();
            }
            const bool restored=t.selected>=0;
            if (restored) t.history->restoreRowOffset(offset+(t.selected-previous));
            else if (followsHead(t.scope)) {
                t.selected=t.history->find(t.repo.head);
                if (t.selected>0) t.history->restoreRowOffset(t.selected-3);
            }
            if (state->remember) t.disclosures = reliquary::Settings().value(disclosureKey(t.repo.path)).toMap();
            auto index = tabs().indexOf(t.repo.path);
            const bool same=index>=0 && index==current();
            const auto &prior=state->tab();
            const bool keep=same && settled && restored && t.base==prior.base && t.parent==prior.parent &&
                t.history->row(t.selected).value("parents")==commit().value("parents") && !state->details.boundary &&
                !state->refreshDiff && state->patch.media.value("type")!="gitlink";
            if (keep) {
                t.file=prior.file;
                t.range=prior.range;
            } else {
                emit leavingReview();
                if (same && restored) t.review=prior.review;
            }
            if (same) {
                t.sections=prior.sections;
                for (const auto &name:t.sections.keys()) t.staleSections.insert(name);
            }
            // Keep the old list model alive through the QML model handoff.
            const auto previousHistory=prior.history;
            if (t.repo.ownerName.isEmpty()) state->owners.remove(t.repo.path);
            else state->owners.insert(t.repo.path,t.repo.ownerName);
            state->repositories.opened(t.repo.path,index<0);
            if (index<0) {
                index = state->tabs.size();
                state->tabs.append(t);
            } else {
                if (!state->remember) t.disclosures = state->tabs.at(index).disclosures;
                state->tabs[index] = t;
            }
            state->active = index;
            state->attach(keep,sameWorktree);
            if (deferred) {
                // Never open a second QSettings file on the Git worker.
                // A later navigation wins over the old startup preference.
                reliquary::settingsReady(this,[this,token=state->stop.get_token(),path=state->tab().repo.path] {
                    if (token.stop_requested() || !state->remember || path!=state->tab().repo.path) return;
                    auto &tab=state->tab();
                    auto saved=reliquary::Settings().value(disclosureKey(tab.repo.path)).toMap();
                    saved.insert(tab.disclosures);
                    tab.disclosures=std::move(saved);
                    emit disclosuresChanged();
                    if (!token.stop_requested() && reliquary::Settings().value(focusKey(state->tab().repo.path)).toBool())
                        focusBranch(true);
                });
            }
        };
    },0,external);
}

bool Browser::openProjects(const QStringList &paths,int active)
{
    if (paths.isEmpty() || active>=paths.size() || state->workspace.writing()) return false;
    for (const auto &path : paths)
        if (!QDir::isAbsolutePath(path)) return false;
    const auto selected=paths.at(qMax(0,active));
    const bool replace=active>=0;
    if (replace) {
        if (!reliquary::settingsLoaded()) state->replacedDuringRestore=true;
        emit leavingReview();
        state->cancel();
        state->active=-1;
        state->tabs.clear();
    }
    // Saved entries are already repository roots. Open only the focused model.
    auto known=tabs();
    for (const auto &path : paths) {
        if (known.contains(path)) continue;
        Tab tab;
        tab.repo.path=path;
        state->tabs.append(tab);
        known.append(path);
    }
    const int index=known.indexOf(selected);
    if (index==current() && state->tab().loaded) emit projectChanged();
    else activate(index);
    return true;
}

void Browser::activate(int tab)
{
    if (tab<0 || tab>=state->tabs.size() || (tab==current() && state->tab().loaded)) return;
    emit leavingReview();
    state->cancel();
    state->active = tab;
    state->attach();
    if (!state->tab().loaded) refresh();
    else state->workspace.recheckRefs();
    emit activityChanged();
}

void Browser::closeTab(int tab)
{
    if (tab<0 || tab>=state->tabs.size()) return;
    if (state->workspace.locked(state->tabs.at(tab).repo.path)) return;
    const bool visible = tab==current();
    const auto root=state->tabs.at(tab).repo.path;
    if (!reliquary::settingsLoaded()) state->closedDuringRestore.insert(root);
    state->navigation.invalidate(root);
    state->workspace.forgetReads(root);
    state->tabs.removeAt(tab);
    if (tab<current()) --state->active;
    if (visible) {
        state->cancel();
        state->active = qMin(tab,int(state->tabs.size())-1);
    }
    if (visible) {
        state->attach();
        if (current()>=0 && !state->tab().loaded) refresh();
        else if (current()>=0) state->workspace.recheckRefs();
        emit activityChanged();
    } else emit projectChanged();
}

void Browser::refresh()
{
    if (current()<0) return;
    const auto root=state->tab().repo.path;
    state->navigation.invalidate(root);
    state->workspace.forgetReads(root);
    load(root,true);
}

void Browser::browse(int ref)
{
    if (current()<0 || ref < -2 || ref>=refs().size()) return;
    const auto row = refs().value(ref).toMap();
    const QString name = ref==-2 ? allBranches : ref==-1 ? "HEAD" :
                         row.value("kind").toString()+"/"+row.value("name").toString();
    state->navigate(name);
}

void Browser::select(int index,int parent)
{
    state->tab().review.clear();
    state->inspect(index,parent);
}

Browser *Browser::inspector(const QVariantMap &record,bool working)
{
    if (current()<0 || !history() || history()->position(record.value("id").toString())<0) return nullptr;
    const auto id=record["id"].toString();
    const auto index=record["id"]==commit()["id"] ? parentIndex() : 0;
    const auto parent=record["parents"].toStringList().value(index);
    auto *view=new Browser;
    auto &s=*view->state;
    s.fixed=record;
    s.working=working;
    s.tabs.append(state->tab());
    s.active=0;
    s.tab().history.reset();
    s.tab().file=-1;
    s.tab().base.clear();
    s.tab().parent=index;
    const auto path=s.tab().repo.path;
    s.workspace.attach(path,headBranch(),head(),true,false,{},{},{});
    s.workspace.setDiffOptions(state->workspace.diffOptions());
    s.schedule([view,path,id,parent,working](std::stop_token token) {
        auto details=working ? refspec::workingChanges(path,id,token) : refspec::inspect(path,id,parent,token);
        return [view,details=std::move(details)] {
            auto &s=*view->state;
            s.details=details;
            for (const auto &change : details.paths)
                s.files.append(QVariantMap{{"path",refspec::displayPath(change.after)},{"status",change.status}});
            emit view->detailsChanged();
            if (!s.files.isEmpty()) view->compare(0);
        };
    });
    return view;
}

void Browser::compare(int index)
{
    if (index<0 || index>=state->details.paths.size()) return;
    const bool same=file()==index;
    // The tab remembers the requested path even if switching away cancels
    // this read. Only completed reads replace the displayed file and patch.
    state->tab().before=state->details.paths.at(index).before;
    state->tab().after=state->details.paths.at(index).after;
    const auto publish=[this,index](refspec::Patch patch,const QString &status={}) {
        state->tab().file=index;
        state->patch=std::move(patch);
        if (state->working && !status.isEmpty() && state->details.paths.at(index).status!=status) {
            state->details.paths[index].status=status;
            auto row=state->files.at(index).toMap();
            row["status"]=status;
            state->files[index]=row;
            emit detailsChanged();
        }
        emit comparisonChanged();
    };
    const bool restyle=std::exchange(state->refreshDiff,false) && same;
    const auto prefs = refspec::Preferences(state->workspace.diffOptions());
    state->schedule([this,publish,repo=refspec::ProjectLocation(state->tab().repo),change=state->details.paths.at(index),prefs,
                     result=restyle ? state->patch : refspec::Patch{},
                     working=state->working,id=state->fixed.value("id").toString()](std::stop_token token) mutable -> Delivery {
        try {
            if (!result.restyle(prefs,token))
                result=working ? refspec::workingPatch(repo,id,change,prefs,token) : refspec::coloredCompare(repo.path,change,prefs,token);
        } catch (const std::exception &e) {
            return [this,publish,message=QString::fromUtf8(e.what())] {
                state->error=message;
                publish({});
            };
        }
        return [publish,result=std::move(result),status=change.status]() mutable { publish(std::move(result),status); };
    },0,false,index);
}

QVariantMap Browser::patchTarget() const
{
    if (current()<0 || file()<0 || file()>=state->details.paths.size()) return {};
    const auto &change=state->details.paths[file()];
    const auto base=comparisonBase().isEmpty() ? commit()["parents"].toStringList().value(parentIndex()) : comparisonBase();
    return {{"root",state->tab().repo.path},{"id",commit()["id"]},{"base",base},
            {"before",change.before},{"after",change.after}};
}

void Browser::copyPatch()
{
    const auto expected=patchTarget();
    if (busy() || expected.isEmpty()) return;
    const auto change=state->details.paths.at(file());
    state->schedule([expected,change](std::stop_token token) {
        const auto patch=refspec::revisionPatch(expected["root"].toString(),expected["base"].toString(),
                                                 expected["id"].toString(),change,token);
        if (!patch.isValidUtf8()) throw std::runtime_error("Use Save file patch for non-UTF-8 contents.");
        return [patch]{QGuiApplication::clipboard()->setText(QString::fromUtf8(patch));};
    });
}

void Browser::exportPatch(const QVariantMap &expected,const QUrl &url)
{
    if (busy() || expected.isEmpty() || expected!=patchTarget() || !url.isLocalFile()) {
        state->error="The comparison changed or the destination is unavailable. Review the file again.";
        emit activityChanged();
        return;
    }
    const auto change=state->details.paths.at(file());
    state->saveFile([expected,change,url](std::stop_token token) {
        const auto patch=refspec::revisionPatch(expected["root"].toString(),expected["base"].toString(),
                                                 expected["id"].toString(),change,token);
        QSaveFile output(url.toLocalFile());
        if (!output.open(QIODevice::WriteOnly) || output.write(patch)!=patch.size() ||
            token.stop_requested() || !output.commit()) throw std::runtime_error("Could not save the patch.");
        return [] {};
    });
}

void Browser::openDiff()
{
    const int i=file();
    if (i<0 || i>=state->details.paths.size() || busy()) return;
    const auto &f=state->details.paths.at(i);
    state->workspace.compareObjects(f.status=="A" ? QString{} : f.oldId,
                                    f.status=="D" ? QString{} : f.id,refspec::displayPath(f.after));
}

void Browser::back()
{
    if (file()<0 && pendingFile()<0) return;
    state->cancel();
    state->tab().file = -1;
    state->tab().before.clear();
    state->tab().after.clear();
    state->patch = {};
    emit comparisonChanged();
    emit activityChanged();
}

void Browser::reveal(const QString &id,const QString &base)
{
    if (!history() || id.isEmpty() || id==base) return;
    const auto &t=state->tab();
    const auto index=history()->find(id);
    if (index>=0 && (base.isEmpty() || history()->find(base)>=0) && followsHead(t.scope)) {
        state->inspect(index,0,false,0,base);
        emit revealRow(index);
        return;
    }
    // A locator can leave a search without widening its underlying branch scope.
    // Explicit jumps to other tips from the reference tree may need the full graph.
    const auto inFocus = [&](const QString &oid) {
        return oid.isEmpty() || oid==t.repo.head || oid==t.repo.tracking ||
               history()->position(oid)>=0 || commit()["parents"].toStringList().contains(oid);
    };
    const bool scoped = branchFocused() && inFocus(id) && inFocus(base);
    state->navigate(scoped ? currentBranch : allBranches,{},{},id,base);
}

void Browser::copyText(const QString &text)
{
    QGuiApplication::clipboard()->setText(text);
}

void Browser::copyId()
{
    if (selected()>=0)
        copyText(commit()["id"].toString());
}
