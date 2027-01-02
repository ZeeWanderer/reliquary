"""Black-box checks against the actual stdio executable, with no live providers."""
from contextlib import contextmanager
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile

# Exercise the stable JSON contract alongside the default agent suite in tests/.
os.environ["RELIQUARY_MCP_COMPAT"]="1"
binary = Path(sys.argv[1]).resolve()


class Client:
    def send(self, **kwargs):
        self.raw(json.dumps({"jsonrpc": "2.0", **kwargs}))

    def raw(self, line):
        self.process.stdin.write(line + "\n")
        self.process.stdin.flush()

    def read(self):
        line = self.process.stdout.readline()
        assert line, f"unexpected server exit {self.process.poll()}"
        return json.loads(line)

    def rpc(self, method, **params):
        self.send(id="tracker-test", method=method, params=params)
        response = self.read()
        assert response["id"] == "tracker-test" and response["jsonrpc"] == "2.0", response
        return response

    def call(self, name, error=False, **args):
        result = self.rpc("tools/call", name=name, arguments=args)["result"]
        assert bool(result.get("isError")) == error, result
        message = result["content"][0]["text"]
        if "structuredContent" in result:
            assert json.loads(message) == result["structuredContent"]
            return result["structuredContent"]
        assert error
        return message

    def one(self, key, *fields):
        return self.call("query_cards", ids=[key], fields=list(fields))["cards"][0]


@contextmanager
def connect(root, *options, provider=False):
    env = dict(os.environ, XDG_CONFIG_HOME=str(root.parent), QT_QPA_PLATFORM="unavailable")
    client = Client()
    command = [sys.argv[2], "--mcp-provider"] if provider else [binary, *options, root]
    client.process = subprocess.Popen(command, env=env,
                                      stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)
    try:
        assert client.rpc("tools/list")["error"]["code"] == -32002
        client.raw("!")
        assert client.read()["error"]["code"] == -32700
        version = "2025-11-25"
        init = client.rpc("initialize", protocolVersion=version, capabilities={},
                          clientInfo={"name": "test", "version": "1"})["result"]
        assert init["protocolVersion"] == version and "tools" in init["capabilities"]
        client.send(method="notifications/initialized")
        assert client.rpc("ping")["result"] == {}
        client.tools = {t["name"]: t for t in client.rpc("tools/list")["result"]["tools"]}
        yield client
    finally:
        client.process.stdin.close()
        assert client.process.wait(timeout=5) == 0


def ref(card):
    return {k: card[k] for k in ("id", "revision")}


def check_headless(client):
    # Check the running server, including transitive libraries and Qt plugins.
    maps = Path(f"/proc/{client.process.pid}/maps").read_text()
    for library in ("Gui", "Quick", "Qml", "OpenGL", "Svg", "Network"):
        assert f"/libQt6{library}" not in maps, f"MCP loaded Qt {library}"


def lifecycle(root):
    env = dict(os.environ, XDG_CONFIG_HOME=str(root.parent), QT_QPA_PLATFORM="unavailable")
    command = [binary, "--root", root]
    for options in (["--demo"], ["--capture", "bad"], ["--check"], ["--mcp"], [root], ["--root", root]):
        invalid = subprocess.run([*command, *options], input="", env=env, capture_output=True, text=True, timeout=5)
        assert invalid.returncode > 0 and not invalid.stdout, options
    # Existing registrations must reach the matching server without a display or a second process.
    for args in (["--mcp", root], ["--root", root, "--mcp", "--read-only"]):
        with subprocess.Popen([sys.argv[3], *args], env=env, stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True) as p:
            print('{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25"}}',
                  file=p.stdin, flush=True)
            assert json.loads(p.stdout.readline())["result"]["serverInfo"]["name"] == "tracker"
            assert Path(f"/proc/{p.pid}/exe").samefile(binary)
            p.stdin.close()
            assert p.wait(5) == 0
    for line in ("", '{"jsonrpc":'):
        result = subprocess.run(command, input=line, env=env, capture_output=True, text=True,
                                timeout=5, check=True)
        if line:
            assert json.loads(result.stdout)["error"]["code"] == -32700
        else:
            assert not result.stdout
    with connect(root, "--read-only") as reader:
        check_headless(reader)
        with connect(root) as writer:
            assert not writer.call("describe_catalogue")["readOnly"]
            check_headless(writer)
        # Closing one transport must leave the other's handshake and access mode intact.
        reader.raw('{"jsonrpc":"2.0","id":1,"method":"tools/call","params":{"name":"describe_catalogue"}}\n'
                   '{"jsonrpc":"2.0","id":2,"method":"ping"}')
        assert reader.read()["result"]["structuredContent"]["readOnly"]
        assert reader.read() == {"jsonrpc": "2.0", "id": 2, "result": {}}


def exercise(root, client, other):
    call = client.call
    assert set(client.tools) == {"describe_catalogue", "query_cards", "read_card_section",
                                 "compare_anilist", "create_card", "change_cards",
                                 "arrange_parts", "refresh_releases"}
    assert {k for k, v in client.tools.items() if v["annotations"]["openWorldHint"]} == {
        "compare_anilist", "refresh_releases"}
    assert call("describe_catalogue")["total"] == 0
    assert not (root/".gitignore").exists()
    client.raw("x" * 1050000)
    assert client.read()["error"]["code"] == -32600
    assert client.rpc("ping")["result"] == {}
    assert client.rpc("tools/call", name="unsupported")["error"]["code"] == -32602
    call("query_cards", error=True, limit=0)
    call("query_cards", error=True, fields=["password"])
    call("query_cards", error=True, ids=["../tracker.json"])
    novel = dict(title="Frost", kind="novel", progress="7.19", notes="n"*511+"🌙"+"!"*700,
                 links=["https://example.org/book"], aliases=["Ice", "Snow"])
    assert call("create_card", card=novel)["outcome"] == "preview"
    call("create_card", card=novel, apply="false", error=True)
    call("create_card", card={**novel, "links":["file:///home"]}, apply=True, error=True)
    assert not list((root/"cards").iterdir())
    first = call("create_card", card=novel, apply=True)
    assert first["outcome"] == "created"
    assert call("create_card", card=novel, apply=True)["candidates"][0]["id"] == first["id"]
    assert call("create_card", card={**novel, "title":"Variant"},apply=True)["outcome"] == "review"
    anime = dict(title="Stars", kind="anime", progress="S1E14",
                 parts=[dict(id=str(i), total=12) for i in range(1, 9)])
    second = call("create_card", card=anime, apply=True)
    third = call("create_card", card={"title":"TV", "kind":"series", "tmdb":"32"}, apply=True)
    assert "Settings" in call("refresh_releases", error=True, **ref(third))
    assert call("query_cards", query="tmdb:32")["matched"] == 1
    stats = other.call("describe_catalogue")
    assert stats["total"] == 3 and stats["review"] == 1
    page = call("query_cards", limit=1, fields=["title"])
    assert set(page["cards"][0]) == {"title","id","revision"}
    more = call("query_cards", limit=1, fields=["title"], cursor=page["cursor"])
    assert page["cards"][0] != more["cards"][0]
    call("query_cards", error=True, cursor=page["cursor"], kind="series")
    row = call("query_cards", query="snow", fields=["notes"])["cards"][0]
    rest = call("read_card_section", **ref(row), section="notes", offset=row["next"]["notes"])
    assert row["notes"] + rest["notes"] == novel["notes"]
    hit = call("query_cards", query="anilist:1", review=True, fields=["parts"])["cards"][0]
    assert hit["next"]["parts"] == 6
    assert len(call("read_card_section", **ref(hit), section="parts", offset=6)["parts"]) == 2
    assert call("query_cards", query="anilist:12")["matched"] == 0
    action = dict(**ref(first), advance="main", appendNote="read today", addAliases=["Cold"],
                  removeAliases=["Ice"], addLinks=["https://example.com/new"])
    assert call("change_cards", changes=[action])["results"][0]["position"] == "7.20"
    call("change_cards", error=True, apply=True, changes=[action,action])
    call("change_cards", error=True, apply=True, changes=[action,{**ref(second),"titel":"Typo"}])
    assert other.one(first["id"],"progress")["progress"] == "7.19"
    moved = other.call("change_cards", apply=True, changes=[action])["results"][0]
    assert moved["position"] == "7.20" and moved["revision"] != first["revision"]
    call("query_cards", error=True, limit=1, fields=["title"], cursor=page["cursor"])
    call("read_card_section", error=True, **ref(row), section="notes")
    batch = call("change_cards", changes=[action, dict(**ref(third),set={"archived":True})], apply=True)
    assert batch["failed"] == 1 and "Stale" in batch["results"][0]["error"]
    assert batch["results"][1]["outcome"] == "saved"
    archived = call("query_cards", archived=True)["cards"][0]
    assert archived["id"] == third["id"]
    assert call("query_cards")["matched"] == 2
    call("change_cards", changes=[dict(**ref(archived),set={"archived":False})], apply=True)
    saved = json.loads((root/"cards"/(first["id"]+".json")).read_text())
    assert saved["aliases"] == ["Snow","Cold"] and saved["links"][0] == novel["links"][0]
    assert saved["status"] == "active" and saved["notes"] == novel["notes"] + "\nread today"
    parts = [{"id":"1"},{"id":"2","role":"extra","watched":1},{"id":"3","role":"cour"}]
    args = dict(**ref(second),parts=parts,mapProgress=True)
    call("arrange_parts", error=True, **args)
    args["removeIds"] = [str(i) for i in range(4,9)]
    preview = call("arrange_parts", **args)
    assert [p["watched"] for p in preview["parts"]] == [12,1,2]
    assert other.one(second["id"],"trackParts")["trackParts"] is False
    mapped = call("arrange_parts", apply=True, **args)
    assert mapped["trackParts"] and mapped["position"] == "S1E14"
    call("change_cards", error=True, changes=[dict(**ref(mapped),set={"progress":"S3E2"})], apply=True)
    stepped = call("change_cards", changes=[dict(**ref(mapped),advance="main")], apply=True)["results"][0]
    assert stepped["position"] == "S1E15"
    rearranged = call("arrange_parts", **ref(stepped), parts=[{"id":"2"},{"id":"1"},{"id":"3"}], apply=True)
    assert [p["watched"] for p in rearranged["parts"]] == [1,12,3]
    assert other.one(second["id"],"position")["position"] == "S1E15"
    call("arrange_parts", error=True, **ref(rearranged), parts=[{"id":"1"},{"id":"1"},{"id":"2"},{"id":"3"}], apply=True)
    assert other.one(second["id"],"parts")["parts"][0]["role"] == "extra"
    assert other.one(second["id"],"progress")["progress"] == "S1E14"
    return ref(moved)


with tempfile.TemporaryDirectory() as base:
    root = Path(base)/"catalogue"
    assert subprocess.run([binary, root], stdin=subprocess.DEVNULL, stderr=subprocess.PIPE).returncode
    assert not root.exists()
    (root/"cards").mkdir(parents=True)
    (root/"tracker.json").write_text('{"version":1}')
    lifecycle(root)
    with connect(root) as primary, connect(root,"--root") as secondary:
        target = exercise(root,primary,secondary)
    with connect(root,"--read-only") as reader:
        assert reader.call("describe_catalogue")["readOnly"]
        assert all(t["annotations"]["readOnlyHint"] for t in reader.tools.values())
        assert reader.rpc("tools/call", name="change_cards", arguments={
            "changes":[dict(**target,advance="main")],"apply":True})["error"]["code"] == -32602
        assert reader.one(target["id"],"progress")["progress"] == "7.20"
        (root/"cards"/"bad.json").write_text("broken")
        assert reader.call("describe_catalogue")["skipped"] == 1
    with connect(root, provider=True) as fixture:
        maps = Path(f"/proc/{fixture.process.pid}/maps")
        module = "/" + Path(sys.argv[4]).name
        assert module not in maps.read_text()
        show = fixture.call("create_card", card={"kind":"series","title":"Show","tmdb":"32"}, apply=True)
        preview = fixture.call("refresh_releases", **ref(show))
        assert module in maps.read_text()
        assert preview["latest"] == "S2E4" and preview["outcome"] == "preview"
        assert fixture.one(show["id"],"latest")["latest"] == ""
        fixture.call("refresh_releases", **ref(show), apply=True)
        assert fixture.one(show["id"],"latest")["latest"] == "S2E4"
        address = "https://m.imdb.com/title/tt1234567/?ref_=example"
        pilot = fixture.call("create_card", card={"kind":"series","title":"Pilot","imdb":address,"progress":"S01E02"}, apply=True)
        assert fixture.one(pilot["id"],"imdb")["imdb"] == "tt1234567"
        assert fixture.call("query_cards", query=address)["matched"] == 1
        assert fixture.call("refresh_releases", **ref(pilot))["latest"] == "S02E04"
        assert not fixture.one(pilot["id"],"tmdb").get("tmdb")
        fixture.call("refresh_releases", **ref(pilot), apply=True)
        assert fixture.one(pilot["id"],"tmdb")["tmdb"] == "32"
        anime = fixture.call("create_card", card={"kind":"anime","title":"Sample",
                             "parts":[{"id":"https://anilist.co/anime/1/Sample"}]}, apply=True)
        account = fixture.call("compare_anilist", username="reader", media="anime")
        offer = account["differences"][0]
        assert offer["anilistId"] == "1" and offer["cardId"] == anime["id"]
        assert offer["remote"] == 4 and offer["revision"] == anime["revision"]
        assert fixture.one(anime["id"],"position")["position"] == ""
        series = fixture.call("create_card", card={"kind":"anime","title":"The Signal","progress":"S1E9",
                              "parts":[{"id":"810"},{"id":"811"}]}, apply=True)
        stamp = fixture.one(series["id"],"updated")["updated"]
        refresh = fixture.call("refresh_releases", **ref(series))
        assert refresh["latest"] == "S2E3" and refresh["position"] == "S1E9"
        saved = fixture.call("refresh_releases", **ref(series), apply=True)
        assert fixture.call("refresh_releases", **ref(saved))["outcome"] == "unchanged"
        layout = dict(**ref(saved), parts=[{"id":"810"},{"id":"811","role":"cour"}], preserveRecency=True)
        fixture.call("arrange_parts", **layout, mapProgress=True, error=True)
        fixture.call("arrange_parts", **ref(saved), parts=[{"id":"810","watched":1},{"id":"811"}],
                     preserveRecency=True, error=True)
        assert fixture.call("arrange_parts", **layout)["latest"] == "S1E14"
        assert fixture.one(series["id"],"latest")["latest"] == "S2E3"
        approved = fixture.call("arrange_parts", **layout, apply=True)
        assert approved["latest"] == "S1E14" and approved["partsReviewed"] and not approved["trackParts"]
        state = fixture.one(series["id"],"updated","position","latest","fresh","review")
        assert state["updated"] == stamp and state["position"] == "S1E9" and not state["review"]
        assert state["fresh"] and state["latest"] == "S1E14"
        assert "sample-key" not in json.dumps([preview,account,fixture.tools])
    assert sorted(f.name for f in root.iterdir()) == ["cards", "tracker.json"]
print("MCP catalogue, paging, revisions, edits, part mapping and read-only checks passed")
