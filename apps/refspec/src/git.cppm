module;
#include <QByteArray>
#include <QHash>
#include <QSet>
#include <QString>
#include <stdexcept>
#include <QVariant>
#include <stop_token>
#include <functional>
#include <memory>

export module refspec.git;
import reliquary.git.command;
namespace refspec { class PathCache; }

export namespace refspec {
// Reachability flows from each frozen tip to its parents in date order.
struct Reach {
    bool operator==(const Reach &) const = default;
    QHash<QString,int> tips;
    bool tracked = false;
};

using OwnershipError = reliquary::git::OwnershipError;

void trustDirectory(const QString &path,std::stop_token token);

struct ProjectLocation {
    bool operator==(const ProjectLocation &) const = default;
    QString path, gitDir, commonDir, ownerName;
    bool bare = false;
};

struct ProjectSummary {
    QString head, branch, divergence;
};

struct Repository : ProjectLocation {
    bool operator==(const Repository &) const = default;
    QString head, branch, operation;
    QVariantList refs;
    QStringList tips, remotes;
    QString divergence, upstream, tracking;
    Reach reach;
    bool truncated = false;
};

inline constexpr int batchSize = 128;
inline constexpr int graphColumns = 12;

// A column is only a position. The same path can move across columns
// and a later, unrelated tip can reuse a retired path's palette slot.
struct HistoryLane {
    QString next;
    int pathId, ink;
};

struct HistoryGraph {
    QList<HistoryLane> lanes;
    int nextId = 0;
};

struct HistoryBlock {
    QByteArray ids;
    HistoryGraph graph;
    QByteArray membership;
    QStringList paths;
};

struct Cursor {
    QString start;
    int skip = 0;
    bool merged = false;
    bool firstParent = false, topology = false;
    QString mode, query;
    QStringList tips;
    HistoryGraph graph;
    Reach reach;
};

struct Page {
    QVariantList rows;
    Cursor next;
};

struct Change {
    QByteArray before, after;
    QString oldMode, mode, oldId, id, status;
};

struct Details {
    QString message;
    QList<Change> paths;
    bool boundary = false;
};

struct DiffOptions {
    bool operator==(const DiffOptions &) const = default;
    int context = 3;
    bool full = false, spaces = false, cr = false;
    bool filtered() const { return spaces || cr; }
    QStringList arguments() const;
};

struct Preferences;

// The active patch owns only the bounded inputs already read for syntax.
// No path lookup or long-lived cache of working files is needed.
struct PatchSource {
    QByteArray left, right;
    QString before, after;
    DiffOptions options;
    bool context=false;
};

// An unfiltered Git gap has identical text on both sides. The old blob
// identifies that text even when syntax inputs were not requested.
struct ContextGap {
    int ordinal, pair, left, right, count;
    QString range, scope;
};

struct Patch {
    QString notice;
    QVariantList rows;
    int insertions = 0, deletions = 0;
    QVariantList split;
    QVariantMap media;
    PatchSource source;
    QVariantMap unifiedLayout, splitLayout;
    // A bounded comparison is a complete result with no actionable patch.
    QString previewLimit;
    bool snapshotLimited = false;
    QString baseRoot, baseBlob;
    QList<ContextGap> gaps;
    static Patch oversized() {
        return {.notice="Preview limited to files up to 1 MiB.",.previewLimit="Over 1 MiB",.snapshotLimited=true};
    }
    bool restyle(const Preferences &prefs,std::stop_token stop);
};

enum class Section { Worktrees, Submodules };
enum class Detail { Count, Rows };
struct SectionResult {
    int count = 0;
    bool truncated = false;
    QVariantList rows;
};

class Navigation {
public:
    Navigation();
    SectionResult read(const ProjectLocation &repo,Section section,Detail detail,std::stop_token stop) const;
    void invalidate(const QString &path) const;
private:
    std::shared_ptr<PathCache> declarations;
};

ProjectSummary projectSummary(const QString &directory,std::stop_token stop);
ProjectLocation locate(QString directory, std::stop_token stop, bool moduleHint=false);
Repository discover(QString directory, std::stop_token stop, bool moduleHint=false);
QPair<QStringList,QString> findRepositories(const QString &path,std::stop_token stop);
Page history(const QString &path, Cursor cursor, std::stop_token stop, const HistoryBlock &block={});
QList<HistoryBlock> historyIndex(const QString &path, const Cursor &cursor, std::stop_token stop);
Details inspect(const QString &path, const QString &commit, const QString &parent, std::stop_token stop);
Patch compare(const QString &path, const Change &file, std::stop_token stop, const DiffOptions &options={});
QString displayPath(const QByteArray &path);
void checkTagCommits(const QString &path,const QStringList &ids,std::stop_token token);
QVariantMap revisionRange(const QString &path,const QString &base,const QString &target,std::stop_token token);
QVariantList tree(const QString &path, const QString &id, const QString &folder, std::stop_token stop);
QString commitText(const QString &path,const QStringList &ids,const QString &field,std::stop_token stop);
void saveCommitPatches(const QString &path,const QStringList &ids,const QString &destination,std::stop_token stop);
void saveStashPatch(const QString &path,const QString &id,const QString &destination,std::stop_token stop);
void saveRevision(const QString &path,const QString &id,const QString &file,const QString &destination,
                  bool privateCopy,std::stop_token stop);
QVariantMap priorBlame(const QString &path,const QString &id,const QString &file,int line,std::stop_token token);
QString readRevision(const QString &path, const QString &id, const QString &file, bool blame, std::stop_token stop);

struct Location {
    QString path, head, branch, gitDir, operation;
    QByteArray index;
    bool operator==(const Location &) const = default;
};

struct Entry {
    QByteArray path, stamp;
    QString status;
    bool staged = false, conflict = false, partial = false;
};

QString effectiveGit();
QString safeOutput(const QString &text);

struct Tallies {
    int changes = -1, stashes = -1;
};

class WatchPlans {
public:
    WatchPlans();
    void invalidate(const QString &path) const;
private:
    friend class WorktreeEvents;
    std::shared_ptr<PathCache> plans;
};

class WorktreeEvents {
public:
    enum Change : unsigned { Files=1, Stash=2, Refs=4, Modules=8, All=Files|Stash|Refs|Modules };
    // An empty worktree denotes a bare repository.
    WorktreeEvents(const WatchPlans &plans,const QString &root,const QString &gitDir,const QString &commonDir,std::stop_token stop);
    ~WorktreeEvents();
    WorktreeEvents(const WorktreeEvents &) = delete;
    WorktreeEvents &operator=(const WorktreeEvents &) = delete;
    int descriptor() const { return fd; }
    unsigned drain(std::stop_token stop);
private:
    friend Tallies readStatus(const QString &,std::stop_token,QList<Entry> *,WorktreeEvents *);
    void trackParents(QByteArrayView path);
    void reconcileDirectories(std::stop_token stop);
    int fd=-1;
#ifdef Q_OS_MACOS
    struct Stream;
    std::unique_ptr<Stream> stream;
#else
    void watchRefs(std::stop_token stop);
    int local=-1, shared=-1, refs=-1, logs=-1, stashLog=-1, trees=-1, rootWatch=-1;
    QByteArray base;
    bool watchParent(const QByteArray &dir);
    WatchPlans cache;
    QString root, gitDir, common;
    QSet<int> refDirs;
    QSet<QByteArray> directories;
    QHash<int,QByteArray> watched;
    bool newDirectory=true, newIndex=true;
#endif
};

Tallies totals(const QString &root,std::stop_token stop,WorktreeEvents *watch);

struct Snapshot {
    Location location;
    Tallies tallies;
    QList<Entry> entries;
    QVariantList stashes;
    QStringList remotes;
    QByteArray remoteListing, fetchConfig;
    QHash<QString,QString> syncTips;
    QVariantMap info;
};

struct Preview {
    Patch patch;
    QByteArray raw;
    QString ours, theirs, base, result;
    QString oursId, theirsId;
    bool editable = false, oursPresent = false, theirsPresent = false, wholeFile = false;
    bool crlf = false;
};

struct SyncOptions {
    QString source, method, changes;
    bool force = false, noTags = false, allTags = false, noVerify = false, checkModules = false;
    bool createBranch = false;
};

struct Command {
    QString verb, value, extra, message;
    int file = -1, stash = -1, hunk = -1;
    QVariantList selection, paths;
    bool option = false, allRemotes = false;
    QVariantMap options;
    SyncOptions sync;
    DiffOptions diff;
    QByteArray patch;
    QStringList arguments;
};

struct Preferences {
    Preferences() = default;
    explicit Preferences(const QVariantMap &p) : syntax(p.value("syntax").toString()), theme(p.value("theme","Atom One Dark").toString()), colors(p.value("colors",true).toBool()),
        marks(p.value("marks").toBool()), tabWidth(qBound(1,p.value("tabWidth",4).toInt(),32)), diff{p.value("contextLines",3).toInt(),p.value("fullText").toBool(),
            p.value("ignoreSpaces").toBool(),p.value("ignoreCR").toBool()} {}
    QString syntax;
    QString theme = "Atom One Dark";
    bool colors = true;
    bool marks = false;
    int tabWidth = 4;
    DiffOptions diff;
    bool operator==(const Preferences &) const = default;
};

struct FoldState {
    struct Extent { int down=0, up=0; };
    QHash<int,Extent> open;
    QByteArray base;
    QList<int> ordinals, pairs;
    QHash<int,int> extraOrdinals, extraPairs;
    QVariantList lines, split;
    QVariantMap unifiedLayout, splitLayout;
};
void indexContext(Patch &patch);
FoldState revealContext(const Patch &patch,FoldState state,int ordinal,const QString &direction,
                        const Preferences &prefs,std::stop_token stop);

QVariantMap sharedIssues(const QString &path);
void shareIssue(const QString &path,const QString &expected,const QVariantMap &rule,bool remove);
QVariantMap loadProfile(const QString &kind,const QString &file);
QVariantMap webRemotes(const QString &path,const QVariantMap &bases);
QString webDestination(const QString &path,const QVariantMap &bases,const QString &name,const QString &expected,
                       const QString &source,const QString &base,const QString &local);
QVariantMap gitSettings(const QString &path,bool local);
void changeSetting(const QString &path,bool local,const QVariantMap &expected,const QString &value,bool remove);
enum class WorkPage { Changes, Stashes };
struct StalePreview : std::runtime_error {
    StalePreview() : std::runtime_error("File or index changed. Refresh to inspect the new contents.") {}
};
Snapshot workPage(const QString &path,WorkPage page,std::stop_token stop,WorktreeEvents *watch);
Snapshot scan(const QString &path, const QString &section, std::stop_token stop,const QVariantMap &target={});
Preview preview(const Snapshot &snapshot, int index, const Preferences &prefs, std::stop_token stop);
using Progress = std::function<void(const QString &)>;
QByteArray copySelection(const QByteArray &patch,int hunk,const QVariantList &lines);
QString perform(const Snapshot &snapshot, const Command &command,std::stop_token stop={},Progress progress={});
QString create(const QString &path, const QString &url, const QString &branch, int depth,std::stop_token stop,Progress progress);
Details workingChanges(const QString &root,const QString &id,std::stop_token stop);
Patch workingPatch(const ProjectLocation &repo,const QString &id,Change &change,const Preferences &prefs,std::stop_token stop);
Details stashDetails(const QString &path, const QVariantMap &stash, std::stop_token stop);
Patch coloredCompare(const QString &path, const Change &file, const Preferences &prefs, std::stop_token stop);
// Styling is computed on the reader worker. Keep KDE definitions and
// QTextDocument objects on their respective threads.
struct PageInk { int start,length; unsigned color; };
struct PageWindow {
    QVariantMap view;
    // TextEdit reports UTF-16 positions. Only non-identity blocks need a map.
    QList<QList<quint16>> byteOffsets;
    QList<QList<PageInk>> ink;
};
PageWindow readPage(const QVariantMap &media,int side,qint64 offset,int radius,
                    qint64 line,bool old,const QString &path,const Preferences &prefs,std::stop_token stop);
QVariantMap syntaxOptions();
struct ComparisonFiles { QByteArray left, right; };
QVariantMap mediaPreview(const ComparisonFiles &sides,bool added,bool removed);
QByteArray revisionPatch(const QString &root,const QString &base,const QString &id,const Change &change,std::stop_token stop);
ComparisonFiles readSides(const QString &root,const Change &change,std::stop_token stop);
ComparisonFiles readSides(const Snapshot &state,int index,std::stop_token stop);
}

namespace refspec {
void paintPage(PageWindow &page,const QString &text,bool diff,const QString &path,const Preferences &prefs,std::stop_token stop);
Tallies readStatus(const QString &root,std::stop_token stop,QList<Entry> *entries,WorktreeEvents *watch);
struct Runner;
QVariantMap reviewReplay(const Runner &git,const QString &verb,const QString &id);
QString replay(const Runner &git,const QVariantMap &review,const Command &cmd);
QVariantMap reviewLfs(const Runner &git,const QString &verb,const QVariantMap &target);
QString applyLfs(const Runner &git,const QVariantMap &review,const QVariantMap &target);
QVariantMap inspectTarget(const Runner &git,const QString &verb,const QVariantMap &target);
QVariantMap reviewIntegration(const Runner &git,const QString &verb,const QVariantMap &target);
QString integrateChanges(const Runner &git,const Snapshot &state,const Command &cmd);
QString manage(const Runner &git,const Snapshot &state,const Command &cmd);
Location identify(const Runner &git);
void readNetwork(Snapshot &snapshot,const Runner &git,const QString &action);
QString synchronize(const Snapshot &snapshot,const Command &command,const Runner &git);
void checkLocation(const Runner &git, const Location &seen);
QByteArray localDiff(const Runner &git, const Entry &entry,const DiffOptions &options);
inline constexpr qint64 diffInputBudget=32*1024*1024;
Patch pageBytes(const QByteArray &bytes,bool added,bool removed);
Patch pageLocal(const QString &root,const QByteArray &path,const QString &base,std::stop_token stop);
Patch pageObjects(const QString &root,const QString &before,const QString &after,std::stop_token stop);
struct LargePatch {};
Patch readDiff(const QString &root,const QStringList &args,std::stop_token stop,QByteArray &raw,bool worktree);
Patch parsePatch(const QByteArray &data, bool added, bool removed, std::stop_token stop);
void decorate(Patch &patch, const QByteArray &left, const QByteArray &right,
              const QString &before, const QString &after, const Preferences &prefs, std::stop_token stop);
}
