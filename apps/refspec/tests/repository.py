"""Exercise real Git and Qt without touching the working checkout or the user's display."""
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile


def run(*args, **kwargs):
    return subprocess.run(args, check=True, stdout=subprocess.PIPE, **kwargs).stdout


def git(*args, **kwargs):
    return run("git", *args, **kwargs)


def fixture():
    git("init", "-q", "-b", "master")
    data = bytearray()
    for i in range(1643):
        name = f"Revision {i}"
        data.extend(f"commit refs/heads/master\ncommitter Test <test@example.invalid> {1600000000+i} +0000\n"
                    f"data {len(name)}\n{name}\nM 100644 inline sample\ndata 2\nx\n\n".encode())
    git("fast-import", "--quiet", input=data)
    git("reset", "--hard", "-q")
    git("switch", "-qc", "side")
    Path("side").write_bytes(b"branch")
    git("add", "side")
    git("commit", "-qm", "Side")
    git("switch", "-q", "master")
    git("commit", "-q", "--allow-empty", "-m", "Main")
    git("merge", "--no-ff", "-qm", "Join", "side")
    git("tag", "-a", "v1", "-m", "release")
    Path("sample").write_bytes(b"before\nlast\n")
    Path("old").write_bytes(b"same")
    git("add", ".")
    git("commit", "-qm", "Base")
    Path("sample").write_bytes(b"after\nlast")
    Path("old").rename("new")
    Path("-strange\nname").write_bytes(b"<b>plain</b>")
    Path("image").write_bytes(b"a\0b")
    Path("large").write_bytes(b"x" * (1024 * 1024 + 1))
    # APFS requires valid UTF-8 file names.
    Path("unicode-♪" if sys.platform == "darwin" else os.fsdecode(b"bad\xff")).write_bytes(b"file")
    Path("side").unlink()
    git("add", "-A")
    git("commit", "-qm", "Review", "-m", "Details")
    Path("sample").write_bytes(b"dirty working tree\n")
    git("worktree", "add", "-q", "--detach", "../linked", "v1")
    git("init", "-q", "--bare", "../bare")
    git("init", "-q", "-b", "new", "../empty")
    git("clone", "-q", "--depth=1", Path.cwd().as_uri(), "../shallow")
    Path("../alias").symlink_to(Path.cwd())
    Path("../missing").mkdir()
    # A remote-only tip, a shared tip, a symbolic remote HEAD and a tag on a merge.
    base = git("rev-parse", "HEAD~100").strip().decode()
    remote = git("commit-tree", "HEAD^{tree}", "-p", base, "-m", "On server only",
                 env=dict(os.environ, GIT_COMMITTER_DATE="1600001600 +0000")).strip().decode()
    git("update-ref", "refs/remotes/up/topic/remote", remote)
    git("update-ref", "refs/remotes/up/main", "HEAD")
    git("symbolic-ref", "refs/remotes/up/HEAD", "refs/remotes/up/main")
    git("update-ref", "refs/remotes/other/mirror", remote)
    git("worktree", "lock", "../linked")
    git("worktree", "add", "-q", "--detach", "../prunable", "HEAD")
    Path("../prunable").rename("../.moved")
    git("init", "-q", "components/ready")
    Path(".gitmodules").write_text('[submodule "ready"]\n path = components/ready\n'
                                     '[submodule "pending"]\n path = components/pending\n'
                                     '[submodule "bad"]\n path = ../outside\n')
    # The only remote-only tip here sorts past the sidebar's display budget.
    git("clone", "-q", "--bare", ".", "../.many")
    head = git("rev-parse","HEAD").strip().decode()
    refs = "".join(f"create refs/remotes/one/r{i:04d} {head}\n" for i in range(4096))
    git("-C", "../.many", "update-ref", "--stdin", input=(refs+f"create refs/remotes/two/topic {remote}\n").encode())
    # HEAD is several batches behind its upstream, including across a merge.
    git("clone", "-q", "--bare", ".", "../.behind")
    git("-C", "../.behind", "config", "remote.up.fetch", "+refs/heads/*:refs/remotes/up/*")
    git("-C", "../.behind", "config", "branch.master.remote", "up")
    git("-C", "../.behind", "config", "branch.master.merge", "refs/heads/master")
    git("-C", "../.behind", "update-ref", "refs/remotes/up/master", head)
    git("-C", "../.behind", "update-ref", "refs/heads/master", "HEAD~370")
    Path("../expected").write_bytes(git("rev-list", "--date-order", "HEAD", "--branches", "--remotes"))


with tempfile.TemporaryDirectory() as temp:
    if sys.platform == "darwin":
        temp = str(Path(temp).resolve())
        os.environ["CFFIXED_USER_HOME"] = temp
    root = Path(temp)
    repo = root / "project"
    repo.mkdir()
    os.chdir(repo)
    for key in list(os.environ):
        if key.startswith("GIT_"):
            del os.environ[key]
    os.environ.update(HOME=temp, XDG_CONFIG_HOME=temp, XDG_DATA_HOME=temp, XDG_CACHE_HOME=temp,
                      QT_QPA_PLATFORM="offscreen", QT_QUICK_BACKEND="software", GIT_CONFIG_NOSYSTEM="1",
                      GIT_CEILING_DIRECTORIES=temp, GIT_AUTHOR_NAME="Test", GIT_COMMITTER_NAME="Test",
                      GIT_AUTHOR_EMAIL="test@example.invalid", GIT_COMMITTER_EMAIL="test@example.invalid")
    fixture()
    index = Path(".git/index")
    before = (index.read_bytes(), index.stat().st_mtime_ns)
    trace = root / "trace"
    os.environ.update(GIT_TRACE2_EVENT=str(trace), GIT_DIR=str(root/"missing"), GIT_INDEX_FILE="/dev/null")
    run(sys.argv[1], sys.argv[2])
    run(sys.argv[3], "--capture", str(root / "window.png"), str(repo), timeout=30)
    assert (root / "window.png").stat().st_size > 1000
    assert before == (index.read_bytes(), index.stat().st_mtime_ns)
    assert Path("sample").read_bytes() == b"dirty working tree\n"
    commands = set()
    readers = set()
    for line in trace.read_bytes().splitlines():
        event = json.loads(line)
        if event.get("event") == "cmd_name":
            commands.add(event["name"])
        if event.get("event") == "start":
            args = event["argv"]
            if "status" in args:
                assert {"--show-stash", "--porcelain=v2", "-z"} <= set(args), args
                readers.add(event["sid"])
            elif "ls-files" in args and "--cached" in args:
                readers.add(event["sid"])
        assert event.get("key") != "write/cache_nr", event
        if event.get("key") in ("read/cache_nr", "preload/sum_lstat"):
            assert event["sid"] in readers, event
    assert {"log", "diff-tree", "cat-file", "diff"} <= commands, commands
    assert "status" in commands and not commands.intersection({"update-index", "fetch", "checkout"}), commands
