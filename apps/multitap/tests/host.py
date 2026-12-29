"""Replay Steam-side transitions against the production host and a test adapter."""
import json
import os
from pathlib import Path
import re
import subprocess
import sys
from tempfile import TemporaryDirectory


def run(folder, loss):
    with subprocess.Popen([sys.argv[1]], cwd=folder, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                          env={**os.environ, 'MULTITAP_DIAGNOSTICS':'1',
                               'MULTITAP_TEST_START': 'overlay' if loss == 'end' else ''}, text=True) as helper:
        def stage(label):
            path = Path(folder)/"next"
            path.write_text(label)
            path.replace(Path(folder)/"scenario")

        def request(action, **fields):
            print(json.dumps(dict(action=action, game="43", **fields)), file=helper.stdin, flush=True)

        events, masks = [], []
        def until(check):
            for line in helper.stdout:
                data = json.loads(line)
                if "diagnostic" in data:
                    assert set(data)=={"diagnostic","detail","time"}
                    assert re.fullmatch(r"\d\d:\d\d:\d\d\.\d{3}",data["time"])
                    assert not any(s in line for s in ("https", "Pip", "Robin", "s.team"))
                    events.append(data["diagnostic"])
                    if data["diagnostic"]=="settings-observed":
                        masks.append(data["detail"])
                if check(data):
                    return data
            raise AssertionError("Helper stopped unexpectedly")

        def roster(check):
            return until(lambda f: "players" in f and check(f["players"]))

        roster(lambda players: not players)
        assert "game-group-requested" not in events
        request("invite",target="1")
        pending=roster(lambda players: players and players[0]["submitted"])["players"][0]
        assert pending["pending"] and pending["url"]
        if loss=="end":
            assert events.index("game-group-requested") < events.index("group-request-declined")
            assert events.index("group-request-declined") < events.index("overlay-requested") < events.index("group-ready") < events.index("invite-created")
        else:
            assert events.index("game-group-requested") < events.index("group-ready") < events.index("invite-created")
            assert "overlay-requested" not in events
        assert events.index("stream-reserved") < events.index("chat-submitted")
        if loss in ("end","exit-game"):
            stage("direct")
            joined=roster(lambda p: p and not p[0]["pending"] and not p[0]["awaiting"])
            seat=joined["players"][0]
            assert seat["token"]!=pending["token"] and seat["mask"]==seat["unknown"]==0
            assert "join-matched" in events and "friend-connected" in events
            assert masks==[6,4,0]
            if loss=="end":
                request("end")
            else:
                for device, expected in ((1,2),(2,6),(0,7),(0,6),(1,4),(2,0)):
                    request("input",target=seat["token"],device=device,enabled=bool(expected & (1<<device)))
                    frame=roster(lambda p: p and not p[0]["awaiting"])
                    assert frame["players"][0]["mask"]==expected
                assert masks==[6,4,0,2,6,7,6,4,0]
                stage("exit-game")
            cleared=roster(lambda p: not p)
            assert cleared["ready"]==(loss=="end")
            cause="end-requested" if loss=="end" else "game-stopped"
            assert events.index(cause)<events.index("roster-cleared")
            helper.stdin.close()
            assert helper.wait(3)==0
            return
        stage("foreign")
        request("link")
        frame=until(lambda f: f.get("link"))
        assert frame["players"]==[pending] and events.count("chat-submitted")==1
        stage("join")
        def connected(players):
            return len(players)==1 and not players[0]["pending"] and not players[0]["awaiting"]
        seat=roster(connected)["players"][0]
        assert seat["name"]=="Pip" and not seat["url"] and not seat["mask"] and not seat["unknown"]
        assert seat["token"]!=pending["token"] and "unused-invite-retired" in events
        if loss=="gone":
            stage("late")
            request("input",target=pending["token"],device=0,enabled=True)
            request("input",target=seat["token"],device=1,enabled=True)
            sending=roster(lambda p: p and p[0]["awaiting"]==2)["players"][0]
            assert sending["mask"]==0
            assert roster(connected)["players"][0]["mask"]==2
            assert events.count("request-on")==1
            stage("revoke")
            assert roster(connected)["players"][0]["mask"]==0
            request("input",target=seat["token"],device=2,enabled=True)
            timed=roster(lambda p: p and p[0]["unknown"]==4)
            assert timed["message"] and timed["players"][0]["requested"]==4
            assert not timed["players"][0]["mask"]
        stage(loss)
        empty=roster(lambda players: not players)
        assert not empty["reserved"] and not empty["link"]
        assert "roster-cleared" in events
        if loss=="offline":
            assert not empty["connected"]
        if loss=="gone":
            request("invite",target="2")
            declined=until(lambda f: f.get("message"))
            assert declined["players"][0]["url"] and not declined["players"][0]["submitted"]
            assert declined["players"][0]["pending"] and events.count("chat-rejected")==1
            assert events.count("game-group-requested")==1 and "group-reused" in events
        helper.stdin.close()
        assert helper.wait(3)==0


for loss in ("end","exit-game","gone","stop","new-group","offline"):
    with TemporaryDirectory() as folder:
        run(folder,loss)


def partial(folder, missing):
    env = {**os.environ, "MULTITAP_TEST_MISSING": missing, "MULTITAP_DIAGNOSTICS": "0"}
    with subprocess.Popen([sys.argv[1]], cwd=folder, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                          env=env, text=True) as helper:
        def frame(key="players"):
            # Heartbeats and directory updates can arrive between any two
            # roster transitions, including the join and its permission reply.
            for line in helper.stdout:
                data = json.loads(line)
                if key in data:
                    return data
                assert data == {"heartbeat": True} or "friends" in data, data
            raise AssertionError(f"Helper stopped before sending {key}")

        def send(action, **fields):
            print(json.dumps(dict(action=action, game="43", **fields)), file=helper.stdin, flush=True)

        status = frame()
        assert len(frame("friends")["friends"]) == 2
        assert status["connected"] and status["ready"] == (missing != "sessions")
        issue, = status["apiIssues"]
        assert set(issue) == {"feature", "api", "reason"}
        assert issue["api"] == ("StopStreamingSession" if missing == "sessions" else "SetPerUserMouseInputEnabled")
        send("invite", target="1")
        pending = frame()
        assert pending["apiIssues"] == [issue]
        if missing == "sessions":
            assert not pending["sessions"] and pending["message"] and not pending["players"]
        else:
            while not pending["players"][0]["submitted"]:
                pending = frame()
            assert pending["devices"] == 3
            (Path(folder) / "scenario").write_text("direct")
            joined = frame()
            while joined["players"][0]["pending"] or joined["players"][0]["awaiting"]:
                joined = frame()
            seat = joined["players"][0]
            # Steam started with the mouse on. Never imply it was revoked.
            assert seat["mask"] == 4
            send("input", target=seat["token"], device=2, enabled=False)
            refused = frame()
            assert refused["message"] and refused["players"][0]["mask"] == 4
            send("input", target=seat["token"], device=0, enabled=True)
            assert frame()["players"][0]["awaiting"] == 1
            assert frame()["players"][0]["mask"] == 5
            send("end")
            assert not frame()["players"]
        helper.stdin.close()
        assert helper.wait(3) == 0


for feature in ("sessions", "mouse"):
    with TemporaryDirectory() as folder:
        partial(folder, feature)
        check = subprocess.run([sys.argv[1], "--check"], cwd=folder, env={**os.environ, "MULTITAP_TEST_MISSING":feature},
                               capture_output=True, text=True, check=True)
        assert ("StopStreamingSession" if feature == "sessions" else "SetPerUserMouseInputEnabled") in check.stdout


# Steam can accept the pipe and then lose sign-in during shutdown.
with TemporaryDirectory() as folder:
    env = {**os.environ, "MULTITAP_TEST_MISSING": "signin", "MULTITAP_DIAGNOSTICS": "0"}
    with subprocess.Popen([sys.argv[1]], cwd=folder, env=env, stdin=subprocess.PIPE,
                          stdout=subprocess.PIPE, text=True) as helper:
        first = json.loads(helper.stdout.readline())
        assert first["retryable"] and not first["connected"] and not first["players"]
        assert helper.wait(3) == 0
