module;
#include <QByteArray>
#include <QString>
#include <functional>
#include <stop_token>

export module reliquary.git.queries;

export namespace reliquary::git {
struct Target {
    QString directory;
    QString program = "git";
    std::stop_token stop{};
};

struct Checkout {
    QString root, gitDir, commonDir;
    bool bare = false;
};
Checkout locate(const Target &target);
// Exact-root consumers must never select an enclosing repository.
bool ownsWorktree(const Target &target);

struct Status {
    int changes = 0, stashes = 0;
    QString branch, head;
    int ahead = 0, behind = 0;
    bool tracking = false;
};
struct StatusEntry {
    // Borrowed bytes are valid only during this visit.
    QByteArrayView record, path;
    char index, worktree;
    bool untracked, conflict;
};
enum class Paths { None, New, All };
struct StatusRequest {
    Paths paths = Paths::None;
    bool branch = false;
    bool stashes = false;
    bool inspectSubmodules = false;
};
Status status(const Target &target, StatusRequest request,
              const std::function<void(StatusEntry)> &visit = {});
}
