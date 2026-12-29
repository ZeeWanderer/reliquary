"""Exercise the real helper protocol with isolated synthetic sessions."""
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
from tempfile import TemporaryDirectory

def start(*args):
    handle = subprocess.Popen([sys.argv[1],"--demo",*args], stdin=subprocess.PIPE,
                              stdout=subprocess.PIPE, text=True)
    session = json.loads(handle.stdout.readline())
    assert session["connected"]
    friends = []
    while len(friends)<768:
        frame = json.loads(handle.stdout.readline())
        assert frame["total"]==768 and frame["offset"]==len(friends)
        assert 0<len(frame["friends"])<=64
        friends.extend(frame["friends"])
    assert len(friends)==768
    return handle,session

def step(handle,action,**args):
    print(json.dumps(dict(action=action,**args)),file=handle.stdin,flush=True)
    return json.loads(handle.stdout.readline())

def stop(handle):
    handle.stdin.close()
    assert handle.wait(3)==0

p,frame=start("--guests","12")
assert len(frame["players"])==12
game=frame["game"]
assert not frame["steamPanel"] and step(p, "panel", game=game)["message"]
sent=step(p,"invite",game=game,target="1")["players"][-1]
assert sent["pending"] and sent["submitted"] and sent["url"]
token=sent["token"]
joined=step(p,"join",target=token)["players"][-1]
assert not joined["pending"] and joined["mask"]==0
assert joined["token"]!=token and not joined["url"]
token=joined["token"]
for i in range(3):
    assert step(p,"input",target=token,device=i,enabled=True)["players"][-1]["mask"]==(2<<i)-1
assert step(p,"input",target=token,device=1,enabled=False)["players"][-1]["mask"]==5
assert len(step(p,"remove",target=token)["players"])==12
link=step(p,"link",game=game)
assert link["link"].startswith("https://play.invalid/") and len(link["players"])==12
arrived=step(p,"arrive")
assert len(arrived["players"])==13 and not arrived["link"] and not arrived["reserved"]
assert arrived["players"][-1]["mask"]==0 and not arrived["players"][-1]["pending"]
assert not step(p,"end")["players"]
stop(p)

p,frame=start("--guests","0","--desktop-demo")
assert frame["desktop"] and not frame["players"]
assert step(p,"link",game=frame["game"])["message"]
assert step(p,"link",game="wrong",desktop=True)["message"]
assert step(p,"link",game=frame["game"],desktop=True)["reserved"]
assert not step(p,"revoke")["reserved"]
stop(p)

# Exercise live-mode startup only against a disposable Steam directory.
with TemporaryDirectory() as home:
    root=Path(home)/".steam"
    image=root/"steam/linux64/steamclient.so"
    image.parent.mkdir(parents=True)
    # A stale PID belonging to an unrelated process must not authorize loading.
    (root/"steam.pid").write_text(str(os.getpid()))
    executable = Path(home)/"steam"
    executable.symlink_to(shutil.which("sleep"))
    with subprocess.Popen([executable, "10"]) as client:
        try:
            for reason in ("Start Steam", "Could not load Steam"):
                proc = subprocess.run([sys.argv[1]], env={**os.environ, "HOME":home},
                                      input="", capture_output=True, text=True, timeout=3)
                assert proc.returncode == 1
                frame = json.loads(proc.stdout.splitlines()[-1])
                assert reason in frame["message"] and not frame["connected"] and not frame["ready"]
                assert frame["retryable"] == (reason == "Start Steam")
                (root/"steam.pid").write_text(str(client.pid))
                image.write_bytes(b"unreviewed build")
        finally:
            client.terminate()
