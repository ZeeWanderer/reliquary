"""Exercise CLI and MCP against disposable Crosspoint profiles."""
from contextlib import contextmanager
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tests"))
from stdio import modules, rpc


device = "abcdef0123456789abcdef01"
library = "bb3c234d-1499-4748-985a-d47bb623203c"
entry = "bc412d6d-ce53-47a9-ab67-9f30bd8787dd"
game = "Game / Ω"
tools = {"list_profiles", "list_fields", "inspect_profile", "list_devices", "list_presets", "read_preset", "preview_changes"}
tools.update(("led_sdk_status", "keyboard_status", "power_status", "preview_power", "preview_preset",
              "preview_routing", "preview_profile", "preview_matches", "list_bindings", "preview_bindings", "list_backups", "preview_backup"))
private = "private-fixture-"


def assert_redacted(text):
    for token in (private, "b" * 32, "c" * 32):
        assert token not in text


def cli(*args, fail=False):
    result = subprocess.run([sys.argv[1], "--cli", *args], text=True, capture_output=True,
                            stdin=subprocess.DEVNULL, timeout=5)
    assert_redacted(result.stdout + result.stderr)
    if fail:
        assert result.returncode > 0 and result.stderr.strip() and not result.stdout
        return
    assert result.returncode == 0, result.stderr
    return json.loads(result.stdout)


@contextmanager
def server(*command):
    with subprocess.Popen(command, env=dict(os.environ, RELIQUARY_MCP_COMPAT="1"), text=True, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                          stderr=subprocess.PIPE) as p:
        try:
            init = rpc(p, "initialize", protocolVersion="2025-11-25")["result"]
            assert init["serverInfo"]["name"] == "crosspoint"
            rpc(p, "notifications/initialized")
            catalog = rpc(p, "tools/list")["result"]["tools"]
            editable = "--allow-edits" in command
            writes = {"apply_changes", "apply_power", "apply_preset", "apply_routing",
                      "apply_profile", "apply_matches", "apply_bindings", "apply_backup"}
            assert {tool["name"] for tool in catalog} == tools | (writes if editable else set())
            for tool in catalog:
                edit = tool["name"].startswith("apply_")
                assert tool["annotations"]["readOnlyHint"] != edit
                assert tool["annotations"]["destructiveHint"] == edit
            yield p
            assert modules(p) == ["Core"]
            maps = Path(f"/proc/{p.pid}/maps").read_text()
            assert not any(name in maps for name in ("libwayland-client", "libpipewire", "libopenal", "libvulkan"))
            assert not Path(f"/proc/{p.pid}/task/{p.pid}/children").read_text().strip()
        finally:
            p.stdin.close()
            try:
                assert p.wait(timeout=4) == 0
            except subprocess.TimeoutExpired:
                p.kill()
                raise
            assert_redacted(p.stderr.read())


def call(p, tool, fail=False, **args):
    result = rpc(p, "tools/call", name=tool, arguments=args)["result"]
    assert_redacted(json.dumps(result))
    text = result["content"][0]["text"]
    if fail:
        assert result["isError"] and text and "structuredContent" not in result
        return text
    assert not result.get("isError"), text
    assert json.loads(text) == result["structuredContent"]
    return result["structuredContent"]


def text_macro():
    text = dict(action="text", text=private + "macro", hold=0, pause=0)
    key = dict(action="key:B", hold=50, pause=50)
    return dict(type="macro", mode="repeat", name="Example", delay=0, press=[text, key], hold=[], release=[])


def fixture(root):
    (root / "profiles").mkdir(parents=True)
    index = dict(version=2, games={"Quiet": "", game: "123", "Legacy": ""},
                 variantOf={"Quiet": game, "Legacy": game}, selectedProfiles={game: "Quiet"},
                 disabledProfiles=["Legacy"], alternateIds={game: ["game-alt"]}, paused=[game],
                 last=game, pin="Quiet", follow=True, locks={device + "/lighting": "Desktop", device + "/buttons": "Desktop"},
                 macroLibraries={game: library}, keyboards={device: "lighting"}, deviceNames={device: "North"},
                 keyboardLinks={device: "LIGHTSPEED"},
                 visualizers={"c" * 24: True}, assignments={"d" * 24: True},
                 gameMode={device: True}, keyboardPower={device: {"idle": 2, "dark": 5}},
                 gameLighting={"730": False, "sdk": False}, ledGames={"123": True},
                 cs2={"port": 34567, "token": "b" * 32})
    (root / "profiles.json").write_text(json.dumps(index))
    (root / "designs.json").write_text(json.dumps({"Warm": {"k:W": "#123456"}}))
    (root / "game-mode.json").write_text(json.dumps({"Quiet": {"W": True, "PLAYPAUSE": True}}))
    (root / "equalizers.json").write_text(json.dumps({"Voices": {
        "eq80": -4, "eq240": -1, "eq750": 3, "eq2200": 2, "eq6600": 1}}))

    def save(name, fields):
        file = root / "profiles" / (hashlib.sha256(name.encode()).hexdigest() + ".json")
        edits = {device + "/" + key: value for key, value in fields.items()}
        file.write_text(json.dumps(dict(name=name, edits=edits)))
        return file

    macro = text_macro()
    (root / "macros").mkdir()
    definitions = root / "macros" / (library + ".json")
    definitions.write_text(json.dumps(dict(version=1, entries={entry: macro})))
    link = dict(type="macroLink", library=library, id=entry)
    target = "unknown:" + private
    save(game, {"k:W": "#aaaaaa", "assign:F1": macro, "assign:F2": target, "assign:F3": link,
                "assign:F4": "media:play", "g6": "media:next"})
    save("Defaults", {"k:W": "#ff0000", "k:F1": "#aabbcc", "block:A": True, "g6": "up"})
    desktop = save("Desktop", {"brightness": 100, "g:0": "#112233", "k:A": "#445566"})
    return desktop, definitions


def check(root):
    with server(sys.argv[1], "--mcp") as p:
        clean = call(p, "list_profiles")
        assert clean == cli("list_profiles") and clean["total"] == 2
        assert clean["gameLighting"]["sdk"] and not any(row["ledSdkAllowed"] for row in clean["profiles"])
        assert call(p, "list_presets") == cli("list_presets")
    cli(fail=True)
    cli("--read-only", fail=True)
    cli("--allow-edits", fail=True)
    cli("list_profiles", "--unknown", "1", fail=True)
    cli("list_profiles", "--limit", "0", fail=True)
    cli("inspect_profile", "--profile", "Desktop", "--device", device.upper(), fail=True)
    assert not root.exists()

    desktop, definitions = fixture(root)
    steamapps = Path.home() / ".steam/steam/steamapps"
    (steamapps / "common/Example").mkdir(parents=True)
    (steamapps / "appmanifest_123.acf").write_text(
        '"appid" "123" "name" "Example" "StateFlags" "4" "installdir" "Example"')
    prefix = steamapps / "compatdata/123/pfx"
    prefix.mkdir(parents=True)
    registry = ('WINE REGISTRY Version 2\n#arch=win64\n'
                r'[Software\\Classes\\CLSID\\{A6519E67-7632-4375-AFDF-CAA889744403}\\ServerBinary]' '\n'
                r'@="Z:\\private-fixture-test.dll"' '\n')
    (prefix / "system.reg").write_text(registry)
    before = {f: f.read_bytes() for f in root.rglob("*") if f.is_file()}
    with server(sys.argv[2]) as p:
        report = call(p, "led_sdk_status", profile=game)
        assert report == cli("led_sdk_status", "--profile", game)
        assert report == dict(state="checked", x86="unregistered", x64="external",
                              ledSdkAllowed=True, ledSdkEnabled=False, gameLighting=True, follow=True,
                              paused=True, disabled=False)
        assert call(p, "led_sdk_status", profile="Quiet") == report
        assert call(p, "led_sdk_status", profile="Legacy")["disabled"]
        for profile in ("Desktop", "Defaults", "unknown"):
            call(p, "led_sdk_status", profile=profile, fail=True)
        call(p, "led_sdk_status", profile=game, path=str(prefix), fail=True)
        assert (prefix / "system.reg").read_text() == registry
        catalog = call(p, "list_profiles")
        assert [row["name"] for row in catalog["profiles"]] == ["Defaults", "Desktop", game, "Legacy", "Quiet"]
        assert catalog["editing"] == game and catalog["pin"] == "Quiet" and catalog["follow"]
        assert catalog["gameLighting"] == {"enabled": True, "730": False, "570": True, "sdk": False}
        assert [row["ledSdkAllowed"] for row in catalog["profiles"]] == [False, False, True, True, True]
        assert catalog["savedCs2Link"] == "configured" and catalog["savedDota2Link"] == "none"
        sources = catalog["gameIntegrations"]
        assert sources["730"] == {"panel": "cs2", "name": "Counter-Strike 2", "link": "configured"}
        assert sources["570"] == {"panel": "dota2", "name": "Dota 2", "link": "none"}
        assert all(set(row) == {"panel", "name", "link"} for row in sources.values())
        page = call(p, "list_profiles", offset=2, limit=2)
        assert page == cli("list_profiles", "--offset", "2", "--limit", "2")
        assert page["total"] == 5 and page["offset"] == 2 and page["profiles"] == catalog["profiles"][2:4]
        variant = page["profiles"][1]
        assert variant["owner"] == game and variant["selected"] == "Quiet"
        assert variant["paused"] and variant["disabled"] and variant["ids"] == ["123", "game-alt"]
        devices = call(p, "list_devices")["devices"]
        kb = next(d for d in devices if d["id"] == device)
        assert kb["saved"] and not kb["detected"] and kb["name"] == "North"
        assert kb["locks"] == {"buttons": "Desktop", "lighting": "Desktop"}
        assert kb["presence"] == "saved" and "instance" not in kb
        assert kb["savedLink"] == "LIGHTSPEED" and "link" not in kb
        assert kb["savedAccess"] == dict(lighting=True, typing=False, assignments=False, gameMode=True, visualizer=False)
        for uid, permission in [("c" * 24, "visualizer"), ("d" * 24, "assignments")]:
            saved = next(d for d in devices if d["id"] == uid)
            assert saved["saved"] and not saved["detected"]
            assert {k for k, granted in saved["savedAccess"].items() if granted} == {permission}
        state = call(p, "keyboard_status", device=device)
        assert state == cli("keyboard_status", "--device", device)
        assert state == {"device": device, "savedAccess": {"lighting": True, "typing": False},
                         "live": {"owner": "unavailable"}}
        call(p, "keyboard_status", fail=True, device="bad")
        assert kb["power"]["configured"] and kb["power"]["settings"]["idle"] == 2
        assert kb["power"]["settings"]["dark"] == 5 and kb["power"]["settings"]["level"] == 25
        assert call(p, "list_presets")["presets"]["keySets"] == ["Warm"]
        warm = call(p, "read_preset", kind="keySets", name="Warm")
        assert warm["fields"] == {"k:W": "#123456"}
        assert cli("read_preset", "--kind", "keySets", "--name", "Warm") == warm
        with server(sys.argv[2], "--allow-edits") as editable:
            assert call(editable, "keyboard_status", device=device) == state
            assert call(editable, "led_sdk_status", profile=game) == report
        eq = call(p, "read_preset", kind="equalizers", name="Voices")["fields"]
        assert eq["eq750"] == 3
        blocks = call(p, "read_preset", kind="gameMode", name="Quiet")["fields"]
        assert blocks["block:W"] and not blocks["block:A"] and "block:LGUI" not in blocks
        assert blocks["block:PLAYPAUSE"] and not blocks["block:MUTE"] and "block:BRIGHTNESS" not in blocks
        changes = [change("Desktop", key, value) for key, value in (eq | blocks).items()]
        proposal = call(p, "preview_changes", device=device, changes=changes)
        assert {row["field"] for row in proposal["writes"]} == {*eq, "block:A", "block:W", "block:PLAYPAUSE"}
        call(p, "read_preset", kind="macros", name="Anything", fail=True)
        call(p, "read_preset", kind="keySets", name="Missing", fail=True)
        catalog = call(p, "list_fields", profile="Desktop")
        assert catalog == cli("list_fields", "--profile", "Desktop")
        groups = catalog["editable"]
        assert not ({"cs2", "dota2", "commands", "assignments", "buttons"} & groups.keys())
        assert "k:W" in groups["lighting"] and "sampler" not in groups["lighting"]
        assert set(groups["gameMode"]) == set(blocks)
        assert "waveDirection" in groups["lighting"]
        assert catalog["waveDirections"] == ["right", "down", "out", "in", "left", "up"]
        assert catalog["keyGroups"]["g:0"] == "Movement" and groups["rate"] == ["rate"]
        assert {"voiceGate", "voiceGateFloor", "voiceLowHz", "voiceLimiterBoost"} <= set(groups["voice"])
        assert {"voiceBypass", "voiceFxPrimaryCents", "voiceFxDelayTone", "voiceFxReverbLate"} <= set(groups["voice"])
        controls = call(p, "list_fields", profile="Desktop", panel="voice")
        assert controls == cli("list_fields", "--profile", "Desktop", "--panel", "voice")
        assert controls["editable"] == {"voice": groups["voice"]} and "keyGroups" not in controls
        parameters = {c["key"]: c for s in controls["stages"] for c in s["controls"]}
        assert {controls["bypass"], *parameters, *(s["key"] for s in controls["stages"])} == set(groups["voice"])
        assert parameters["voiceFxPrimaryMode"]["choices"][1] == "Pitch shift"
        assert parameters["voiceFxPrimaryCents"]["step"] == 50
        modes = call(p, "list_fields", profile="Desktop", panel="surround")
        assert modes == cli("list_fields", "--profile", "Desktop", "--panel", "surround")
        assert modes["listeningModes"] == catalog["listeningModes"] == {
            "surroundRoom": ["entertainment", "gaming", "sports"],
            "stereoStage": ["off", "front", "wide", "traditional"]}
        for field, choices in modes["listeningModes"].items():
            assert field in groups["surround"]
            for choice in choices:
                call(p, "preview_changes", device=device, changes=[change("Desktop", field, choice)])
            call(p, "preview_changes", device=device, changes=[change("Desktop", field, "unsupported")], fail=True)
        call(p, "list_fields", profile="Desktop", panel="unknown", fail=True)
        voice = [change("Desktop", "voiceGate", True), change("Desktop", "voiceGateFloor", -32)]
        plan = call(p, "preview_changes", device=device, changes=voice)
        assert {row["field"] for row in plan["writes"]} == {"voiceGate", "voiceGateFloor"}
        for field, bad in (("voiceGate", 1), ("voiceGateFloor", -61), ("voiceDeEssHz", 1001),
                           ("voiceFxPrimaryCents", 25), ("voiceFxChorusPitchRate", 205), ("voiceFxRingMode", 5)):
            call(p, "preview_changes", device=device, changes=[change("Desktop", field, bad)], fail=True)

        fields = ["k:W", "k:A", "k:F1", "brightness", "saturation", "assign:F1", "assign:F2", "assign:F4", "g6",
                  "sharedKeyShift", "sharedButtonShift"]
        args = dict(profile=game, device=device, fields=fields)
        flags = ["inspect_profile", "--profile", game, "--device", device]
        flags.extend(arg for field in fields for arg in ("--field", field))
        first = call(p, "inspect_profile", **args)
        assert first == cli(*flags) and first["profile"] == game and first["device"] == device
        values = first["fields"]
        assert set(values) == set(fields)
        for field in ("sharedKeyShift", "sharedButtonShift"):
            assert values[field]["value"] is False
            call(p, "preview_changes", device=device, changes=[change(game, field, True)], fail=True)
        assert values["sharedButtonShift"]["editOwner"] == "Desktop"
        assert values["saturation"]["value"] == 100 and values["saturation"]["editOwner"] == "Desktop"
        w = values["k:W"]
        assert w["value"] == "#112233" and w["source"] == "Desktop" and w["sourceField"] == "g:0"
        assert w["editOwner"] == "Desktop" and w["locked"] and w["hidden"] and w["local"] == "#aaaaaa"
        assert values["k:A"]["value"] == "#445566" and values["k:A"]["sourceField"] == "k:A"
        assert values["k:F1"]["source"] == "Defaults" and "local" not in values["k:F1"]
        explicit = call(p, "inspect_profile", profile="Desktop", device=device, fields=["brightness"])
        brightness = explicit["fields"]["brightness"]
        assert brightness["local"] == brightness["value"] == 100 and not brightness["builtIn"]
        macro = values["assign:F1"]["value"]
        assert macro == values["assign:F1"]["local"] and macro["steps"] == 2
        assert macro["usesText"] and not macro["usesLaunch"]
        assert values["assign:F2"]["value"] == values["assign:F2"]["local"] == dict(type="invalid")
        direct = values["assign:F4"]
        assert direct["value"] == direct["local"] == "media:play"
        for key, expected in {"g3": "mouse:middle", "g4": "mouse:back", "g5": "mouse:forward",
                              "g9": "off", "tiltLeft": "wheel:left", "tiltRight": "wheel:right",
                              "scrollUp": "native", "scrollDown": "native"}.items():
            row = call(p, "inspect_profile", profile=game, device=device, fields=[key])["fields"][key]
            assert row["locked"] and row["value"] == expected
        shifted = call(p, "inspect_profile", profile=game, device=device, fields=["layer:g8"])["fields"]["layer:g8"]
        assert shifted["locked"] and shifted["value"] == "base" and shifted["editOwner"] == "Desktop"
        button = values["g6"]
        assert button["hidden"] and button["locked"] and button["source"] == "Defaults"
        assert button["value"] == "up"
        assert button["local"] == "media:next"
        call(p, "inspect_profile", profile=game, device=device, fields=["other/device"], fail=True)
        assert before == {f: f.read_bytes() for f in root.rglob("*") if f.is_file()}

        revision = first["revision"]
        assert re.fullmatch("[0-9a-f]{64}", revision)
        assert cli(*flags, "--revision", revision) == first
        all_fields = call(p, "inspect_profile", profile=game, device=device, revision=revision)
        linked = all_fields["fields"]["assign:F3"]["value"]
        assert linked["type"] == "macroLink" and linked["library"] == library and linked["id"] == entry
        assert linked["resolved"] and linked["summary"] == values["assign:F1"]["value"]
        desktop.write_text(desktop.read_text().replace("#112233", "#112244"))
        error = call(p, "inspect_profile", revision=revision, fail=True, **args)
        assert "stale" in error.lower()
        cli(*flags, "--revision", revision, fail=True)
        fresh = call(p, "inspect_profile", **args)
        assert fresh["revision"] != revision and fresh["fields"]["k:W"]["value"] == "#112244"
        # Editing just a linked text block invalidates the snapshot even if
        # this projection omits the assignment and its summary is unchanged.
        switch = [dict(op="pin", profile=game)]
        review = call(p, "preview_routing", changes=switch)
        definitions.write_text(definitions.read_text().replace("fixture-macro", "fixture-other"))
        cli("apply_routing", "--changes", json.dumps(switch), "--revision", review["revision"], fail=True)
        call(p, "inspect_profile", revision=fresh["revision"], fail=True, **args)
        fresh = call(p, "inspect_profile", **args)
        definitions.write_text(definitions.read_text().replace("key:B", "key:C"))
        call(p, "inspect_profile", revision=fresh["revision"], fail=True, **args)

        desktop.write_text("{")
        call(p, "inspect_profile", fail=True, **args)
        cli(*flags, fail=True)
        assert cli("list_devices")["unreadableProfiles"] == ["Desktop"]
        (root / "designs.json").write_text("{")
        assert call(p, "list_presets")["unreadable"] == ["keySets"]
        (root / "profiles.json").write_text("{")
        call(p, "list_profiles", fail=True)
        cli("list_profiles", fail=True)


def effective_settings(root):
    (root / "profiles.json").write_text(json.dumps({
        "version": 2, "games": {"Counter": "730", "Practice": ""}, "variantOf": {"Practice": "Counter"},
        "cs2": {"token": private + "game"}, "dota2": {"port": 1, "token": "c" * 32},
    }))
    unit = "000000000000000000000001"
    path = root / "profiles" / (hashlib.sha256(b"Practice").hexdigest() + ".json")
    edits = {"commandLighting": True, "cmdColor:Movement": "#00ff33", "pattern": "starlight",
             "skyColor": "#212441", "restColor": "#ffaaff", "typing": "echo", "rate": 500,
             "dpi": {"levels": [800, 1600, 3200], "defaultDpi": 1600, "shiftDpi": 800},
             "eq80": 5, "trimFR": 72, "k:E": "#331100", "starPeriod": 2300,
             "assign:F9": private + "invalid", "assign:F10": "launch:" + private + "broken", "k:F6": {"data": private + "unexpected"}}
    path.write_text(json.dumps(dict(name="Practice", edits={unit + "/" + k: v for k, v in edits.items()})))
    with server(sys.argv[2], "--read-only") as p:
        args = dict(profile="Practice", device=unit)
        links = call(p, "list_profiles")
        assert links["savedCs2Link"] == links["savedDota2Link"] == "invalid"
        assert all(links["gameIntegrations"][game]["link"] == "invalid" for game in ("730", "570"))
        saved = call(p, "inspect_profile", **args)
        for field in ("dpi", "eq80", "trimFR", "rate", "starPeriod"):
            assert saved["fields"][field]["value"] == edits[field]
        for field in ("k:F6", "assign:F9", "assign:F10"):
            assert saved["fields"][field]["value"]["type"] == "invalid"
        keys = call(p, "inspect_profile", **args, revision=saved["revision"],
                    fields=["k:W", "k:E", "k:F12", "cmd:Forward", "echoColor"])["fields"]
        assert keys["k:W"]["sourceField"] == "cmdColor:Movement" and keys["k:W"]["value"] == "#00ff33"
        assert keys["k:E"]["sourceField"] == "k:E" and keys["k:E"]["value"] == "#331100"
        assert keys["k:F12"]["sourceField"] == "skyColor" and keys["k:F12"]["value"] == "#212441"
        assert keys["cmd:Forward"]["value"] == "W" and keys["cmd:Forward"]["builtIn"]
        assert keys["echoColor"]["value"] == "#00ffff"
        catalog = call(p, "list_fields", profile="Practice")
        fields = catalog["editable"]
        assert "csHealthLimit" in fields["cs2"] and "cmd:Forward" in fields["commands"]
        assert "dota2" not in fields and catalog["commandCategories"]["cmd:Forward"] == "Movement"
        call(p, "inspect_profile", **args, fields=["unknown"], fail=True)
        call(p, "inspect_profile", **args, fields=["k:W", "k:W"], fail=True)
        call(p, "inspect_profile", **args, fields=["k:" + private + "bad"], fail=True)
        edits.update(pattern="keyboardRipple", rippleColor="#654321", ripplePeriod=27)
        path.write_text(json.dumps(dict(name="Practice", edits={unit + "/" + k: v for k, v in edits.items()})))
        keys = call(p, "inspect_profile", **args, fields=["k:F12", "ripplePeriod", "k:E"])["fields"]
        assert keys["k:F12"]["sourceField"] == "rippleColor" and keys["k:F12"]["value"] == "#654321"
        assert keys["ripplePeriod"]["value"] == 27 and keys["k:E"]["value"] == "#331100"


def change(profile, field, value=None, op="set"):
    item = dict(profile=profile, field=field, op=op)
    if value is not None:
        item["value"] = value
    return item


def bindings(root):
    mouse = "1" * 24
    (root / "profiles").mkdir(parents=True)
    path = root / "profiles.json"
    index = dict(version=2, games={game: "123", "Quiet": "", "Legacy": "", "Other": "789"},
                 variantOf={"Quiet": game, "Legacy": game}, disabledProfiles=["Legacy"],
                 assignments={device: True}, macroLibraries={game: library})
    path.write_text(json.dumps(index))
    (root / "macros").mkdir()
    definitions = root / "macros" / (library + ".json")
    macro = text_macro()
    definitions.write_text(json.dumps(dict(version=1, entries={entry: macro})))
    link = dict(type="macroLink", library=library, id=entry)

    def file(name):
        return root / "profiles" / (hashlib.sha256(name.encode()).hexdigest() + ".json")

    def store(name, keys=None, buttons=None):
        edits = {device + "/" + k: v for k, v in (keys or {}).items()}
        edits.update({mouse + "/" + k: v for k, v in (buttons or {}).items()})
        file(name).write_text(json.dumps(dict(name=name, edits=edits)))

    def args(*changes, buttons=False):
        return dict(device=mouse if buttons else device, panel="buttons" if buttons else "assignments",
                    changes=list(changes))

    def flags(request):
        return [item for k, v in request.items() for item in ("--" + k, json.dumps(v) if k == "changes" else v)]

    def preview(request):
        result = call(p, "preview_bindings", **request)
        assert result == cli("preview_bindings", *flags(request))
        assert not result["saved"] and "undo" not in result
        return result

    def apply(request):
        plan = preview(request)
        data = dict(request, revision=plan["revision"])
        saved = call(p, "apply_bindings", **data)
        assert saved["saved"] and saved["writes"] == plan["writes"] and saved["impact"] == plan["impact"]
        assert json.loads(path.read_text()) == index
        call(p, "apply_bindings", **data, fail=True)
        return saved

    def undo(saved):
        assert cli("apply_bindings", *flags(saved["undo"]))["saved"]
        call(p, "apply_bindings", fail=True, **saved["undo"])

    primary = args(change("Desktop", "assign:F1", op="keep"))
    with server(sys.argv[2]) as p:
        keys = call(p, "list_bindings", panel="assignments")
        buttons = cli("list_bindings", "--panel", "buttons")
        assert keys["primary"]["assign:F12"] == "key:F12" and len(keys["shifted"]) == 12
        assert buttons["primary"]["g4"] == "mouse:back" and buttons["primary"]["g5"] == "mouse:forward"
        assert buttons["locations"]["g4"] == "Rear thumb" and buttons["locations"]["g5"] == "Front thumb"
        assert buttons["locations"]["g6"] == "Paddle" and "locations" not in keys
        assert buttons["primary"]["tiltLeft"] == "wheel:left" and buttons["primary"]["tiltRight"] == "wheel:right"
        assert buttons["primary"]["g3"] == "mouse:middle" and buttons["shifted"]["layer:tiltRight"] == "base"
        assert len(buttons["primary"]) == 11 and "native" not in buttons["shiftedActions"]
        assert buttons["wheelInputs"]["fields"] == ["scrollUp", "scrollDown"] and "wheelInputs" not in keys
        assert buttons["primary"]["scrollDown"] == "native" and buttons["shifted"]["layer:scrollUp"] == "base"
        assert "up" in buttons["primaryActions"] and "up" not in keys["primaryActions"]
        assert keys["actions"]["Media"]["media:play"] and keys["sharedShift"] == "sharedKeyShift"
        assert keys["actions"]["Shortcuts"]["Ctrl+Shift+key:Z"] == "Redo"
        assert keys["actions"]["Plasma"]["Super+key:L"] == "Lock screen"
        assert keys["actions"] == buttons["actions"] and "quickActions" not in keys
        assert set(buttons["quickActions"]) == set(buttons["primary"])
        assert buttons["quickActions"]["g4"][-1] == "mouse:back"
        assert buttons["quickActions"]["g5"][-1] == "mouse:forward"
        assert all({"shift", "goToShift"} <= set(buttons["quickActions"][field])
                   for field in buttons["primary"] if field not in buttons["wheelInputs"]["fields"])
        assert "shift" not in buttons["quickActions"]["scrollDown"]
        call(p, "list_bindings", panel="lighting", fail=True)
        plan = preview(primary)
        denied = rpc(p, "tools/call", name="apply_bindings", arguments=dict(primary, revision=plan["revision"]))
        assert denied["error"]["code"] == -32602
    with server(sys.argv[2], "--allow-edits") as p:
        assert call(p, "list_bindings", panel="assignments") == keys
        assert call(p, "list_bindings", panel="buttons") == buttons
        row, = plan["impact"]
        assert row["savedAccess"] and not row["customRowBefore"] and row["customRowAfter"]
        assert not file("Desktop").exists()
        saved = apply(primary)
        assert preview(primary)["writes"] == []
        undo(saved)
        shifted = args(change(game, "layer:F3", "Ctrl+key:C"), change(game, "assign:F1", "layer"),
                       change(game, "assign:F5", "battery"), change(game, "assign:F7", "wheel:down"))
        saved = apply(shifted)
        assert saved["impact"][0]["shiftedAfter"] == ["layer:F3"]
        assert saved["impact"][0]["selectorsAfter"] == ["assign:F1"]
        call(p, "preview_bindings", fail=True, **args(change(game, "assign:F2", "layer")))
        moved = apply(args(change(game, "assign:F2", "layer"), change(game, "assign:F1", op="clear")))
        undo(moved)
        undo(saved)
        dx = args(change("Defaults", "g4", "off"), change("Desktop", "sharedButtonShift", True),
                  change("Desktop", "layer:g4", "mouse:back"), change("Desktop", "tiltLeft", "media:next"),
                  change("Desktop", "g6", "goToShift"), buttons=True)
        saved = apply(dx)
        second = apply(args(change("Desktop", "assign:F1", "layer")))
        assert second["impact"][0]["receivers"] == [dict(device=mouse, fields=["layer:g4"])]
        undo(second)
        undo(saved)
        wheel = apply(args(change("Desktop", "g9", "layer"), change("Desktop", "layer:scrollUp", "media:louder"),
                           change("Desktop", "scrollDown", "Ctrl+key:C"), buttons=True))
        assert wheel["impact"][0]["shiftedAfter"] == ["layer:scrollUp"]
        undo(wheel)
        saved = apply(args(change("Desktop", "layer:g4", "media:mic"), buttons=True))
        undo(saved)
        for request in (args(change("Desktop", "g4", "off")), args(change("Desktop", "rate", 500), buttons=True),
                        args(change("Desktop", "scrollUp", "layer"), buttons=True),
                        args(change("Desktop", "scrollDown", "shift"), buttons=True),
                        args(change("Desktop", "scrollUp", "audio:input"), buttons=True),
                        args(change("Desktop", "g1", "off"), buttons=True),
                        args(change("Desktop", "g4", "native"), change("Desktop", "layer:g4", "media:mic"), buttons=True),
                        args(change(game, "assign:F1", "layer"), change(game, "layer:F1", "media:play")),
                        args(change("Desktop", "layer:F1", "layer")), args(change("Desktop", "sharedKeyShift", 1)),
                        args(change(game, "assign:F1", "profileCycle")),
                        args(change(game, "assign:F1", "profileCycle", "store_local")),
                        args(change("Other", "assign:F2", op="cycle")),
                        args(change("Desktop", "assign:F2", op="cycle")),
                        args(change(game, "layer:F2", op="cycle")),
                        args(change("Quiet", "layer:g9", op="cycle"), buttons=True),
                        dict(dx, device=device), dict(shifted, panel="lighting")):
            call(p, "preview_bindings", fail=True, **request)

        cycle = args(change("Quiet", "assign:F4", op="cycle"))
        saved = apply(cycle)
        assert saved["cycle"]["enabled"] == 2 and saved["cycle"]["changed"] == 3
        assert set(saved["cycle"]["members"]) == {game, "Quiet", "Legacy"}
        for name in saved["cycle"]["members"]:
            assert json.loads(file(name).read_text())["edits"][device + "/assign:F4"] == "profileCycle"
        undo(saved)
        store("Quiet", {"assign:F4": "layer"})
        call(p, "preview_bindings", fail=True, **cycle)
        store("Quiet")
        index["locks"] = {device + "/assignments": "Desktop"}
        path.write_text(json.dumps(index))
        call(p, "preview_bindings", fail=True, **cycle)
        saved = apply(args(change("Quiet", "assign:F8", "media:play")))
        assert saved["writes"][0]["owner"] == "Desktop"
        assert {item["profile"] for item in saved["impact"]} == {"Desktop", game, "Quiet", "Legacy", "Other"}
        hidden = apply(args(change("Quiet", "assign:F8", "off", "store_local")))
        assert hidden["impact"][0]["hidden"] and len(hidden["impact"]) == 1
        undo(hidden)
        undo(saved)
        del index["locks"]
        path.write_text(json.dumps(index))

        for protected in ("script", "launch:" + entry, macro, link):
            store(game, {"layer:F2": protected})
            for edit in (change(game, "assign:F1", "layer"), change("Defaults", "sharedKeyShift", True),
                         change(game, "layer:F2", op="clear"), change("Desktop", "assign:F3", protected)):
                call(p, "preview_bindings", fail=True, **args(edit))
            store(game, {"assign:F1": "layer", "assign:F2": protected, "layer:F2": "off"})
            call(p, "preview_bindings", fail=True, **args(change(game, "layer:F2", op="clear")))
            call(p, "preview_bindings", fail=True, **args(change(game, "assign:F2", op="cycle")))
            store(game, buttons={"g7": "layer", "g4": "native", "layer:g4": protected})
            call(p, "preview_bindings", fail=True, **args(change(game, "g4", "off"), buttons=True))
            store(game, buttons={"sharedButtonShift": True, "g4": "off", "layer:g4": protected})
            call(p, "preview_bindings", fail=True, **args(change(game, "assign:F1", "layer")))
            store(game, {"assign:F2": protected})
            preview(args(change(game, "assign:F3", "media:next")))

        original = definitions.read_bytes()
        plan = preview(primary)
        definitions.write_text(json.dumps(dict(version=1, entries={entry: dict(macro, name="Renamed")})))
        call(p, "apply_bindings", revision=plan["revision"], fail=True, **primary)
        definitions.write_bytes(original)
        call(p, "apply_bindings", revision=plan["revision"], fail=True, **shifted)
        assert json.loads(path.read_text()) == index


def typing_reactions(root):
    (root / "profiles").mkdir(parents=True)
    path = root / "profiles" / (hashlib.sha256(b"Desktop").hexdigest() + ".json")
    index = dict(version=2, games={"Play": "7"}, locks={device + "/lighting": "Desktop"})
    (root / "profiles.json").write_text(json.dumps(index))
    shared = dict(typing="ripple", fade=900, restColor="#ffaaff", echoColor="#112233", reverse=True)
    path.write_text(json.dumps(dict(version=2, name="Desktop",
                                    edits={device + "/" + k: v for k, v in shared.items()})))
    old = path.read_bytes()
    fields = ["typing", "k:F12", "restColor", "echoColor", "fade", "typingRippleRest",
              "typingRipplePress", "typingRippleFade", "waveDirection", "period"]
    args = dict(profile="Play", device=device, fields=fields)
    with server(sys.argv[2], "--allow-edits") as p:
        first = call(p, "inspect_profile", **args)["fields"]
        assert first["waveDirection"]["value"] == "right"
        for field, source in zip(fields[5:8], fields[2:5]):
            assert first[field]["value"] == shared[source] and first[field]["editOwner"] == "Desktop"
            assert first[field]["locked"]
        assert first["k:F12"]["sourceField"] == "typingRippleRest"
        assert path.read_bytes() == old
        for field, value in (("typingRippleFade", 10001), ("typingRippleRest", "none"),
                             ("period", 20001), ("starPeriod", 10001), ("ripplePeriod", 201)):
            call(p, "preview_changes", device=device, changes=[change("Play", field, value)], fail=True)
        changes = [change("Play", "typingRipplePress", op="clear"),
                   change("Desktop", "typingRippleRest", "#00FFFF", op="store_local"),
                   change("Defaults", "baseColor", "#445566"),
                   change("Play", "typingRippleFade", op="clear"),
                   change("Defaults", "typingRippleFade", 3200),
                   change("Play", "period", 20000)]
        proposal = call(p, "preview_changes", device=device, changes=changes)
        assert path.read_bytes() == old
        assert all(row["owner"] in ("Desktop", "Defaults") for row in proposal["writes"])
        applied = call(p, "apply_changes", device=device, changes=changes, revision=proposal["revision"])
        assert applied["saved"] and json.loads(path.read_bytes())["version"] == 3
    with server(sys.argv[2], "--allow-edits") as p:
        result = call(p, "inspect_profile", **args)["fields"]
        assert result["typingRipplePress"]["value"] == "#ff0000" and result["typingRipplePress"]["builtIn"]
        assert result["typingRippleFade"]["value"] == 3200 and result["typingRippleFade"]["source"] == "Defaults"
        assert result["period"]["value"] == 20000 and result["period"]["editOwner"] == "Desktop"
        assert result["k:F12"]["value"] == "#00FFFF" and result["k:F12"]["sourceField"] == "typingRippleRest"
        assert all(result[k] == first[k] for k in fields[2:5])
        assert call(p, "apply_changes", **applied["undo"])["saved"]
        assert call(p, "inspect_profile", **args)["fields"] == first
        assert json.loads((root / "profiles.json").read_bytes()) == index


def audio_colors(root):
    (root / "profiles").mkdir(parents=True)
    path = root / "profiles" / (hashlib.sha256(b"Desktop").hexdigest() + ".json")
    (root / "profiles.json").write_text(json.dumps(dict(version=2, games={})))
    path.write_text(json.dumps(dict(version=3, name="Desktop", edits={device + "/vizLow": "#123456"})))
    args = dict(profile="Desktop", device=device, fields=["vizLow", "vizFixed"])
    with server(sys.argv[2], "--allow-edits") as p:
        fields = call(p, "inspect_profile", **args)["fields"]
        assert fields["vizLow"]["value"] == fields["vizFixed"]["value"] == "#123456"
        changes = [change("Desktop", "vizFixed", op="clear"), change("Desktop", "vizLow", "#abc123")]
        proposal = call(p, "preview_changes", device=device, changes=changes)
        applied = call(p, "apply_changes", device=device, changes=changes, revision=proposal["revision"])
        assert applied["saved"] and json.loads(path.read_bytes())["version"] == 4
    with server(sys.argv[2], "--allow-edits") as p:
        fields = call(p, "inspect_profile", **args)["fields"]
        assert fields["vizFixed"]["value"] == "#00ffff" and fields["vizFixed"]["builtIn"]
        assert fields["vizLow"]["value"] == "#abc123"
        assert call(p, "apply_changes", **applied["undo"])["saved"]
        restored = call(p, "inspect_profile", **args)["fields"]
        assert restored["vizFixed"]["value"] == restored["vizLow"]["value"] == "#123456"


def lighting_sync(root):
    peer = "f" * 24
    (root / "profiles").mkdir(parents=True)
    path = root / "profiles" / (hashlib.sha256(b"Desktop").hexdigest() + ".json")
    index = dict(version=2, games={"Play": "7"}, locks={device + "/lighting": "Desktop"})
    (root / "profiles.json").write_text(json.dumps(index))
    edits = {unit + "/" + key: value for unit in (device, peer)
             for key, value in dict(pattern="cycle", reverse=False, period=3200, saturation=75, syncLighting=True).items()}
    edits[peer + "/typing"] = "echo"
    path.write_text(json.dumps(dict(name="Desktop", edits=edits)))
    with server(sys.argv[2], "--allow-edits") as p:
        state = call(p, "inspect_profile", device=device, profile="Play")
        assert state["lightingGroup"] == [device, peer]
        assert state["fields"]["period"]["value"] == 3200
        for item in (change("Play", "period", op="clear"), change("Play", "pattern", "fixed"),
                     change("Play", "syncLighting", True)):
            call(p, "preview_changes", device=device, changes=[item], fail=True)
        args = dict(device=device, changes=[change("Play", "saturation", 100), change("Play", "pattern", "wave"),
                                            change("Play", "brightness", 34)])
        call(p, "preview_changes", device=device, changes=[change("Play", "pattern", "wave"),
                                                          change("Play", "waveDirection", "up")], fail=True)
        plan = call(p, "preview_changes", **args)
        assert len(plan["writes"]) == 5 and any(row.get("device") == peer for row in plan["affected"])
        assert json.loads(path.read_text())["edits"] == edits
        saved = call(p, "apply_changes", revision=plan["revision"], **args)
        changed = json.loads(path.read_text())["edits"]
        assert changed[peer + "/pattern"] == "wave" and changed[peer + "/saturation"] == 100
        assert changed[device + "/brightness"] == 34 and peer + "/brightness" not in changed
        assert changed[peer + "/typing"] == "echo"
        assert changed[peer + "/waveDirection"] == "right"
        turn = dict(device=device, changes=[change("Play", "waveDirection", "out")])
        trial = call(p, "preview_changes", **turn)
        assert len(trial["writes"]) == 2
        moved = call(p, "apply_changes", revision=trial["revision"], **turn)
        active = json.loads(path.read_text())["edits"]
        for unit in (peer, device):
            assert active[unit + "/waveDirection"] == "out" and active[unit + "/reverse"] is False
        call(p, "preview_changes", device=device, changes=[change("Play", "waveDirection", op="clear")], fail=True)
        assert call(p, "apply_changes", **moved["undo"])["saved"]
        assert call(p, "apply_changes", **saved["undo"])["saved"]
        assert json.loads(path.read_text())["edits"] == {**edits, device + "/waveDirection": "right",
                                                        peer + "/waveDirection": "right"}
        assert json.loads((root / "profiles.json").read_text()) == index
        # A dormant direction on the peer must survive a preset switch.
        different = json.loads(path.read_text())
        different["edits"][peer + "/waveDirection"] = "down"
        path.write_text(json.dumps(different))
        call(p, "preview_changes", **args, fail=True)
        assert json.loads(path.read_text()) == different


def batch(root):
    desktop, definitions = fixture(root)
    extra = desktop.parent / ".extra"
    extra.write_bytes(b"other files must be retained")
    # Simulate an interrupted previous publication. A leftover hard link
    # must neither block future updates nor let edits change older files.
    previous = root / "old"
    previous.mkdir()
    (previous / "desktop").hardlink_to(desktop)
    (previous / "extra").hardlink_to(extra)
    original = {f: f.read_bytes() for f in root.rglob("*") if f.is_file()}
    index = root / "profiles.json"
    rate = change(game, "rate", 500)
    changes = [
        change(game, "typing", "echo"),
        change("Desktop", "k:D", "#AA55CC"),
        change(game, "k:W", op="clear_local"),
        rate, change("Quiet", "eq240", -3), change("Quiet", "trimFR", 75),
        change("Defaults", "brightness", 65), change("Quiet", "rate", op="keep"),
        change("Legacy", "dpi", dict(levels=[400, 800, 1600], defaultDpi=800, shiftDpi=400)),
    ]
    args = dict(device=device, changes=changes)
    flags = ["--device", device, "--changes", json.dumps(changes)]
    preview = cli("preview_changes", *flags)
    assert not preview["saved"] and "undo" not in preview
    assert len(preview["writes"]) == len(changes)
    assert {n for row in preview["affected"] for n in row["profiles"]} == {"Defaults", "Desktop", game, "Legacy", "Quiet"}
    rev = preview["revision"]
    with server(sys.argv[2], "--read-only") as p:
        assert call(p, "preview_changes", **args) == preview
        denied = rpc(p, "tools/call", name="apply_changes", arguments=dict(args, revision=rev))
        assert denied["error"]["code"] == -32602

    # A desktop edit session owns the same runtime lock. A dry run needs
    # neither the lock nor a running editor.
    lock = root.parent / "crosspoint-editor.lock"
    lock.write_text(str(os.getpid()) + "\n" + Path("/proc/self/exe").resolve().name + "\n")
    assert cli("preview_changes", *flags) == preview
    cli("apply_changes", *flags, "--revision", rev, fail=True)
    lock.unlink()
    assert original == {f: f.read_bytes() for f in root.rglob("*") if f.is_file()}

    with server(sys.argv[1], "--mcp", "--allow-edits") as p:
        bad = [
            change("Desktop", "ripplePeriod", 1), change("Desktop", "ripplePeriod", 201),
            change("Desktop", "waveDirection", "diagonal"), change("Desktop", "waveDirection", True),
            change("Desktop", "saturation", -1), change("Desktop", "saturation", 101),
            change("Desktop", "brightness", 100.2), change("Desktop", "brightness", "100"),
            change("Desktop", "pattern", {"type": "animation", "frames": []}),
            change("Desktop", "rate", 300), change("Desktop", "baseColor", "#abc"),
            change("Desktop", "dpi", dict(levels=[800, 400], defaultDpi=800, shiftDpi=400)),
            change("Desktop", "dpi", dict(levels=[400, 800], defaultDpi=800, shiftDpi=200)),
            change("Desktop", "eq80", -13), change("Desktop", "trimLFE", 101),
            change("Defaults", "rate", op="keep"), change("Desktop", "typing", "on"),
            change("Quiet", "foo", op="clear"), change("Desktop", "vizBogus", op="clear"),
            change("Unknown", "brightness", 90), change(game, "csT", "#123456"),
            change("Defaults", "keyboards", True), change(game, "assign:F1", op="clear"),
            change(game, "assign:F4", "launch:" + entry), change(game, "layer:F5", text_macro()),
            change(game, "g6", "script"), change(game, "g6", op="clear_local"),
            change(game, "layer:g8", "shift"), change(game, "g9", "native"), change(game, "tiltRight", "mouse:back"),
            change(game, "g6", "launch:Bad"), change(game, "sampler", op="clear"),
            change(game, "other/key", "test"), change(game, "block:Unknown", True),
            change("Desktop", "typing", "echo", op="keep"), change("Desktop", "typing"),
            change("Desktop", "typing", "echo", op="clear_local"),
        ]
        for invalid in bad:
            call(p, "preview_changes", device=device, changes=[rate, invalid], fail=True)
        call(p, "preview_changes", device=device, changes=[], fail=True)
        conflict = call(p, "preview_changes", device=device, changes=[
            change("Desktop", "typing", "echo"), change(game, "typing", "ripple")], fail=True)
        assert "duplicate" in conflict.lower()
        call(p, "apply_changes", fail=True, **args)
        call(p, "apply_changes", device=device, changes=[rate], revision=rev, fail=True)
        call(p, "apply_changes", device="1" * 24, changes=changes, revision=rev, fail=True)

        # A separate edit outside the selected fields invalidates the batch.
        desktop.write_text(desktop.read_text().replace("#112233", "#333399"))
        call(p, "apply_changes", revision=rev, fail=True, **args)
        desktop.write_bytes(original[desktop])
        # No fallback to individual writes when a safe exchange is impossible.
        link = desktop.parent / "redirect"
        link.symlink_to(definitions)
        call(p, "apply_changes", revision=rev, fail=True, **args)
        link.unlink()
        assert original == {f: f.read_bytes() for f in root.rglob("*") if f.is_file()}
        prior_inode = extra.stat().st_ino
        saved = call(p, "apply_changes", revision=rev, **args)
        assert saved["saved"] and saved["writes"] == preview["writes"]
        assert extra.stat().st_ino == prior_inode
        assert (previous / "desktop").read_bytes() == original[desktop]
        assert not list(root.glob(".profiles-*"))
        assert index.read_bytes() == original[index] and definitions.read_bytes() == original[definitions]
        call(p, "apply_changes", revision=rev, fail=True, **args)
        result = call(p, "inspect_profile", profile=game, device=device)["fields"]
        assert result["typing"]["source"] == "Desktop" and result["typing"]["value"] == "echo"
        assert result["k:D"]["value"] == "#aa55cc" and "local" not in result["k:W"]
        assert result["rate"]["value"] == 500 and result["assign:F3"]["value"]["resolved"]
        kept = call(p, "inspect_profile", profile="Quiet", device=device)["fields"]["rate"]
        assert kept["local"] == kept["value"] == 1000
        assert call(p, "preview_changes", **args)["writes"] == []
        # Saved Keep survives setting the same value. Returning to the
        # inherited rate from a different value removes the sparse edit.
        edits = [change("Quiet", "rate", 1000), change(game, "rate", 1000)]
        proposal = call(p, "preview_changes", device=device, changes=edits)
        assert proposal["writes"] == [dict(profile=game, owner=game, field="rate", before=500, after=None)]
        undo = saved["undo"]
        restored = cli("apply_changes", "--revision", undo["revision"], "--device", undo["device"],
                       "--changes", json.dumps(undo["changes"]))
        assert restored["saved"]
        call(p, "apply_changes", fail=True, **undo)
        for f, data in original.items():
            if f.suffix == ".json":
                assert json.loads(data) == json.loads(f.read_bytes())
            else:
                assert data == f.read_bytes()
        for f in desktop.parent.glob("*.json"):
            assert f in original or json.loads(f.read_bytes())["edits"] == {}


def parents(root):
    # A single request may change Defaults, a shared group and an individual
    # key. Only save the fields that differ from their final inherited value.
    root.mkdir()
    (root / "profiles.json").write_text(json.dumps(dict(version=2, games={"CS": "730"})))
    changes = [change("CS", "k:A", "#ffcc22"), change("CS", "g:0", "#ffcc22"),
               change("CS", "restColor", "#112233"), change("Defaults", "baseColor", "#112233"),
               change("CS", "commandLighting", True), change("CS", "csHealthLimit", 40)]
    with server(sys.argv[2], "--allow-edits") as p:
        args = dict(device=device, changes=changes)
        plan = call(p, "preview_changes", **args)
        reverse = call(p, "preview_changes", device=device, changes=list(reversed(changes)))
        assert plan["affected"] == reverse["affected"]
        assert {row["field"] for row in plan["writes"]} == {"g:0", "baseColor", "commandLighting", "csHealthLimit"}
        assert not (root / "profiles").exists()
        call(p, "apply_changes", revision=plan["revision"], **args)
        active = call(p, "inspect_profile", device=device, profile="CS", fields=["k:A", "k:E", "restColor"])
        assert active["fields"]["k:A"]["sourceField"] == "g:0"
        assert active["fields"]["k:E"]["sourceField"] == "cmdColor:Skills"
        assert active["fields"]["restColor"]["source"] == "Defaults"
        noop = call(p, "preview_changes", **args)
        assert not noop["writes"] and not noop["affected"]
        assert not call(p, "apply_changes", revision=noop["revision"], **args)["saved"]
        for field, value in (("cmd:forward", "Q"), ("cmd:Bad/Name", "E"), ("cmd:Map", "E+E"),
                             ("cmd:Map", "NotAKey"), ("cmd: Map", "W")):
            call(p, "preview_changes", device=device, changes=[change("CS", field, value)], fail=True)
        cmd = dict(device=device, changes=[change("CS", "cmd:Map", "F12")])
        proposal = call(p, "preview_changes", **cmd)
        assert "F12" in proposal["affected"][0]["keys"]
        commit = call(p, "apply_changes", revision=proposal["revision"], **cmd)
        colors = call(p, "inspect_profile", device=device, profile="CS", fields=["k:F12", "cmd:Map"])
        assert colors["fields"]["k:F12"]["sourceField"] == "cmdColor:Custom"
        assert call(p, "apply_changes", **commit["undo"])["saved"]
        call(p, "inspect_profile", device=device, profile="CS", fields=["cmd:Map"], fail=True)
        path = root / "profiles" / (hashlib.sha256(b"CS").hexdigest() + ".json")
        malformed = json.loads(path.read_text())
        malformed["edits"][device + "/cmd:Map"] = "E+E"
        path.write_text(json.dumps(malformed))
        call(p, "preview_changes", device=device, changes=[change("CS", "cmd:Map", op="clear")], fail=True)


def imported_commands(root):
    root.mkdir()
    action = "cmd@" + "1" * 32
    category = "@" + "2" * 32
    color = "cmdColor:" + category
    book = dict(version=1, title="Example", source="star", values={action: "Q", color: "#3399bb"},
                categories={action: category}, labels={action: "Fly / Land", color: "Engine / Flight"})
    data = json.dumps(book).encode()
    revision = hashlib.sha256(data).hexdigest()
    (root / "commands").mkdir()
    path = root / "commands" / (revision + ".json")
    path.write_bytes(data)
    index = dict(version=2, games={"Base": "111", "More": "", "Other": "112"},
                 variantOf={"More": "Base"}, commandSets={"111": revision})
    (root / "profiles.json").write_text(json.dumps(index))
    with server(sys.argv[2], "--allow-edits") as p:
        catalog = call(p, "list_fields", profile="More", panel="commands")
        assert catalog == cli("list_fields", "--profile", "More", "--panel", "commands")
        assert catalog["commandLabels"] == book["labels"] and catalog["commandCategories"] == book["categories"]
        args = dict(device=device, profile="More", fields=[action, "k:E"])
        initial = call(p, "inspect_profile", **args)["fields"]
        assert initial[action]["value"] == "Q" and initial[action]["label"] == "Fly / Land"
        edits = [change("More", action, "E"), change("More", color, "#FFCC33"), change("More", "commandLighting", True)]
        plan = call(p, "preview_changes", device=device, changes=edits)
        saved = call(p, "apply_changes", device=device, changes=edits, revision=plan["revision"])
        current = call(p, "inspect_profile", **args)["fields"]
        assert current["k:E"]["value"] == "#ffcc33" and current["k:E"]["sourceField"] == color
        assert call(p, "apply_changes", **saved["undo"])["saved"]
        assert call(p, "inspect_profile", **args)["fields"] == initial
        call(p, "preview_changes", device=device, changes=[change("Other", action, "E")], fail=True)
        call(p, "preview_changes", device=device, changes=[change("More", action, "Q+Q")], fail=True)
        path.write_bytes(data + b" ")
        call(p, "list_fields", profile="Base", panel="commands", fail=True)


def dota_settings(root):
    root.mkdir()
    path = root / "profiles.json"
    index = dict(version=2, games={"Dota": "570", "Turbo": "", "CS": "730", "Other": "123"},
                 variantOf={"Turbo": "Dota"}, dota2={"port": 34568, "token": "c" * 32})
    path.write_text(json.dumps(index))
    with server(sys.argv[2], "--allow-edits") as p:
        links = call(p, "list_profiles")
        assert links == cli("list_profiles") and "34568" not in json.dumps(links)
        assert links["savedDota2Link"] == "configured" and links["savedCs2Link"] == "none"
        catalog = call(p, "list_fields", profile="Turbo")
        groups = catalog["editable"]
        assert "cs2" not in groups and "cmd:Forward" not in groups["commands"]
        assert {"dotaAbility4", "dotaItem6", "dotaCooldown", "dotaHealthLimit"} <= set(groups["dota2"])
        assert "dotaAbility5" not in groups["dota2"]
        categories = catalog["commandCategories"]
        assert categories["cmd:Ability 5"] == "Abilities" and categories["cmd:Item 6"] == "Items"
        assert set(categories) == {key for key in groups["commands"] if key.startswith("cmd:")}
        assert all("cmdColor:" + name in groups["commands"] for name in categories.values())
        assert cli("list_fields", "--profile", "Dota", "--panel", "commands")["commandCategories"] == categories
        panel = call(p, "list_fields", profile="Turbo", panel="dota2")
        assert panel["editable"] == {"dota2": groups["dota2"]} and "commandCategories" not in panel
        for profile, field in (("CS", "dotaItem1"), ("Turbo", "csT"), ("Other", "dotaHealthLimit"),
                               ("Defaults", "dotaAbility1"), ("Desktop", "dotaDire"), ("CS", "cmdColor:Items")):
            call(p, "inspect_profile", profile=profile, device=device, fields=[field], fail=True)
            call(p, "preview_changes", device=device, changes=[change(profile, field, op="clear")], fail=True)
        for field, value in (("dotaAbility1", "Q+W"), ("dotaItem2", "Unknown"), ("dotaAbility5", "F"),
                             ("dotaHealthLimit", 101), ("dotaShowMana", "yes"), ("dotaDire", "#fff"),
                             ("cmdColor:Movement", "#123456"), ("cmd:ability 1", "F1")):
            call(p, "preview_changes", device=device, changes=[change("Turbo", field, value)], fail=True)

        args = dict(profile="Turbo", device=device)
        keys = ["dotaAbility4", "dotaItem1", "dotaHealthLimit", "cmd:Ability 4", "cmd:Ultimate Ability"]
        initial = call(p, "inspect_profile", **args, fields=keys)["fields"]
        assert [initial[k]["value"] for k in keys] == ["R", "Z", 30, "D", "R"]
        assert all(item["builtIn"] for item in initial.values())
        edits = [change("Turbo", "commandLighting", True), change("Turbo", "cmdColor:Abilities", "#AABBCC"),
                 change("Turbo", "dotaAbility4", "F4"), change("Turbo", "dotaItem1", "Z"),
                 change("Turbo", "dotaHealthLimit", op="keep"), change("Turbo", "k:Q", "#aabbcc")]
        preview = call(p, "preview_changes", device=device, changes=edits)
        assert preview == cli("preview_changes", "--device", device, "--changes", json.dumps(edits))
        assert {row["field"] for row in preview["writes"]} == {
            "commandLighting", "cmdColor:Abilities", "dotaAbility4", "dotaHealthLimit"}
        assert {name for row in preview["affected"] for name in row["profiles"]} == {"Turbo"}
        saved = call(p, "apply_changes", device=device, changes=edits, revision=preview["revision"])
        active = call(p, "inspect_profile", **args, fields=keys + ["k:Q", "k:Z"])["fields"]
        assert active["dotaAbility4"]["value"] == "F4" and active["cmd:Ability 4"]["value"] == "D"
        assert active["dotaHealthLimit"]["local"] == 30 and "local" not in active["dotaItem1"]
        assert active["k:Q"]["sourceField"] == "cmdColor:Abilities" and active["k:Q"]["source"] == "Turbo"
        assert active["k:Q"]["value"] == "#aabbcc" and "local" not in active["k:Q"]
        assert active["k:Z"]["sourceField"] == "cmdColor:Items" and active["k:Z"]["builtIn"]
        assert call(p, "apply_changes", **saved["undo"])["saved"]
        assert call(p, "inspect_profile", **args, fields=keys)["fields"] == initial
        assert json.loads(path.read_text()) == index


def animations(root):
    root.mkdir()
    frame = dict(length=2, color="#123456", keys={"W": "#ff3300"}, curve="linear")
    pattern = dict(type="animation", direction="cycle", speed=90,
                   frames=[frame, dict(frame, keys={}, curve="hold")])
    source = root / "animations.json"
    source.write_text(json.dumps({"Pulse": pattern}))
    with server(sys.argv[2], "--allow-edits") as p:
        preset = call(p, "read_preset", kind="animations", name="Pulse")["fields"]
        assert preset == {"pattern": pattern}
        catalog = call(p, "list_presets")["presets"]
        expected = {"Contrastic": (3, 9000), "Lightning": (16, 21900), "Ocean Wave": (27, 19600),
                    "Red White and Blue": (3, 5500), "Verticool": (15, 12000)}
        assert catalog["builtInAnimations"] == list(expected)
        for name, (frames, length) in expected.items():
            template = call(p, "read_preset", kind="builtInAnimations", name=name)["fields"]
            sequence = template["pattern"]
            assert len(sequence["frames"]) == frames
            assert sequence["speed"] * sum(f["length"] for f in sequence["frames"]) == length
            call(p, "preview_preset", kind="animations", name=name, op="create", values=template)
        call(p, "preview_preset", fail=True, kind="builtInAnimations", name="Contrastic", op="delete")
        call(p, "read_preset", fail=True, kind="builtInAnimations", name="Pulse")
        args = dict(device=device, changes=[change("Defaults", "pattern", preset["pattern"])])
        preview = call(p, "preview_changes", **args)
        piped = subprocess.run([sys.argv[1], "--cli", "preview_changes", "--changes=-", "--device", device],
                               text=True, capture_output=True, input=" " * 140000 + json.dumps(args["changes"]), timeout=5)
        assert piped.returncode == 0 and json.loads(piped.stdout) == preview
        source.unlink()
        call(p, "apply_changes", revision=preview["revision"], **args)
        read = dict(profile="Desktop", device=device, fields=["pattern"])
        short = call(p, "inspect_profile", **read)
        assert short["fields"]["pattern"]["value"]["frames"] == 2
        full = call(p, "inspect_profile", frames=True, revision=short["revision"], **read)
        assert full == cli("inspect_profile", "--profile", "Desktop", "--device", device, "--field", "pattern", "--frames")
        assert full["fields"]["pattern"]["value"] == pattern
        frame["keys"]["W"] = "#abcdef"
        updated = call(p, "preview_changes", device=device, changes=[change("Defaults", "pattern", pattern)])
        assert updated["affected"] == [dict(profiles=["Defaults", "Desktop"], fields=["pattern"], keys=[])]
        frame["length"] = 0
        call(p, "preview_changes", device=device, changes=[change("Desktop", "pattern", pattern)], fail=True)


def presets(root):
    fixture(root)
    protected = {f: f.read_bytes() for f in root.rglob("*") if f.is_file()}
    name = "Low • light"
    create = dict(kind="keySets", name=name, op="create", values={"k:S": "#abcdef", "g:0": "#667788"})
    flags = ["--kind", "keySets", "--name", name, "--op", "create", "--values", json.dumps(create["values"])]
    with server(sys.argv[2]) as p:
        plan = call(p, "preview_preset", **create)
        assert plan == cli("preview_preset", *flags)
        assert plan["before"] is None and not plan["saved"] and plan["changed"]
        assert plan["after"] == dict(name=name, fields=create["values"])
        denied = rpc(p, "tools/call", name="apply_preset", arguments=dict(create, revision=plan["revision"]))
        assert denied["error"]["code"] == -32602
    with server(sys.argv[1], "--mcp", "--allow-edits") as p:
        def execute(**request):
            preview = call(p, "preview_preset", **request)
            saved = call(p, "apply_preset", revision=preview["revision"], **request)
            assert saved["saved"] and saved["after"] == preview["after"]
            return saved["undo"]

        for change in (dict(name="warm"), dict(name=" Warm"), dict(values={}), dict(values={"assign:W": "secret"}),
                       dict(op="rename", to="Test"), dict(op="delete"), dict(values={"g:4": "#333333"}),
                       dict(kind="macros"), dict(kind="sensitivity", values={"dpi": {"levels": [100]}}),
                       dict(kind="gameMode", values={"block:W": False, "block:fake": True}),
                       dict(kind="voiceEffects", values={"voiceBypass": False})):
            call(p, "preview_preset", **dict(create, **change), fail=True)
        call(p, "apply_preset", **dict(create, name="Other"), revision=plan["revision"], fail=True)
        saved = cli("apply_preset", *flags, "--revision", plan["revision"])
        assert saved["saved"]
        call(p, "apply_preset", **create, revision=plan["revision"], fail=True)
        duplicate = dict(kind="keySets", name=name, op="duplicate", to="Independent")
        dest = dict(kind="keySets", name=duplicate["to"])
        for change in (dict(name="Missing"), dict(to="WARM"), dict(to=name),
                       dict(values=create["values"]), dict(kind="macros")):
            call(p, "preview_preset", **dict(duplicate, **change), fail=True)
        call(p, "preview_preset", kind="keySets", op="duplicate", name=name, fail=True)
        copy = call(p, "preview_preset", **duplicate)
        assert copy == cli("preview_preset", "--kind", "keySets", "--op", "duplicate",
                           "--name", name, "--to", duplicate["to"])
        assert copy["before"] is None and copy["source"] == dict(kind="keySets", name=name)
        assert copy["after"] == dict(name=dest["name"], fields=create["values"])
        call(p, "read_preset", **dest, fail=True)
        call(p, "apply_preset", **dict(duplicate, to="Wrong"), revision=copy["revision"], fail=True)
        revert = execute(**duplicate)
        assert revert["op"] == "delete" and revert["name"] == dest["name"]
        assert call(p, "read_preset", **dest)["fields"] == create["values"]
        assert call(p, "apply_preset", **revert)["saved"]
        call(p, "read_preset", **dest, fail=True)
        keep = dict(create, op="replace")
        noop = call(p, "preview_preset", **keep)
        assert not noop["changed"] and not call(p, "apply_preset", **keep, revision=noop["revision"])["saved"]
        undo = execute(**dict(keep, values={"k:F1": "#112233"}))
        call(p, "apply_preset", **duplicate, revision=copy["revision"], fail=True)
        call(p, "apply_preset", **saved["undo"], fail=True)
        assert call(p, "apply_preset", **undo)["saved"]
        inverse = execute(kind="keySets", name=name, op="rename", to="Snow")
        assert call(p, "apply_preset", **inverse)["saved"]
        assert call(p, "apply_preset", **saved["undo"])["after"] is None
        for kind, preset in (("keySets", "Warm"), ("gameMode", "Quiet"), ("equalizers", "Voices")):
            target = dict(kind=kind, name=preset)
            original = call(p, "read_preset", **target)
            drop = execute(**target, op="duplicate", to="Copy")
            assert call(p, "read_preset", kind=kind, name="Copy")["fields"] == original["fields"]
            assert call(p, "apply_preset", **drop)["saved"]
            undo = execute(**target, op="delete")
            assert undo["values"] == original["fields"]
            assert call(p, "apply_preset", **undo)["saved"]
            assert call(p, "read_preset", **target) == original
        voice = call(p, "list_fields", profile="Defaults", panel="voice")["editable"]["voice"]
        fields = call(p, "inspect_profile", profile="Defaults", device=device, fields=voice)["fields"]
        frame = dict(length=3, color="#ff0000", keys={}, curve="hold")
        samples = {
            "voices": {k: fields[k]["value"] for k in voice if not k.startswith("voiceFx") and k != "voiceBypass"},
            "voiceEffects": {k: fields[k]["value"] for k in voice if k.startswith("voiceFx")},
            "animations": dict(pattern=dict(type="animation", direction="cycle", speed=100,
                                            frames=[frame, dict(frame, color="#000000")])),
            "sensitivity": dict(dpi=dict(levels=[400, 800], defaultDpi=800, shiftDpi=400)),
        }
        for kind, values in samples.items():
            undo = execute(kind=kind, name=name, op="create", values=values)
            assert call(p, "read_preset", kind=kind, name=name)["fields"] == values
            drop = execute(kind=kind, name=name, op="duplicate", to="Spare")
            assert call(p, "read_preset", kind=kind, name="Spare")["fields"] == values
            assert call(p, "apply_preset", **drop)["saved"]
            assert call(p, "apply_preset", **undo)["saved"]
        template = dict(kind="builtInAnimations", name="Contrastic")
        original = call(p, "read_preset", **template)
        call(p, "preview_preset", **template, op="rename", to="Reserved", fail=True)
        drop = execute(**template, op="duplicate", to="Custom")
        assert drop["kind"] == "animations"
        assert call(p, "read_preset", kind="animations", name="Custom")["fields"] == original["fields"]
        assert call(p, "apply_preset", **drop)["saved"]
        assert call(p, "read_preset", **template) == original
        for path, data in protected.items():
            if path.parent == root and path.name in ("designs.json", "game-mode.json", "equalizers.json"):
                assert json.loads(path.read_bytes()) == json.loads(data)
            else:
                assert path.read_bytes() == data


def profile_lifecycle(root):
    index = root / "profiles.json"

    def profile(name):
        return root / "profiles" / (hashlib.sha256(name.encode()).hexdigest() + ".json")

    def book(uid):
        return root / "macros" / (uid + ".json")

    def read(path):
        return json.loads(path.read_bytes())

    def write(path, **data):
        path.write_text(json.dumps(data))

    def flags(request):
        result = []
        for key, value in request.items():
            result.extend(("--" + key, json.dumps(value) if key == "ids" else value))
        return result

    create = dict(op="create", name=game, ids=["org.Game.desktop", "cs2"])
    with server(sys.argv[2]) as p:
        preview = call(p, "preview_profile", **create)
        assert preview == cli("preview_profile", *flags(create))
        assert preview["changed"] and not preview["saved"] and preview["name"] == game and preview["op"] == "create"
        after = preview["after"]
        assert after["name"] == after["owner"] == after["selected"] == game
        assert after["ids"] == ["730", "org.game"] and after["overrides"] == 0
        denied = rpc(p, "tools/call", name="apply_profile", arguments=dict(create, revision=preview["revision"]))
        assert "error" in denied or denied["result"]["isError"]
        assert not root.exists()
    with server(sys.argv[2], "--allow-edits") as p:
        def preview_for(request):
            plan = call(p, "preview_profile", **request)
            assert plan == cli("preview_profile", *flags(request))
            assert not plan["saved"] and plan["changed"]
            return plan

        def apply(request, plan):
            saved = call(p, "apply_profile", **request, revision=plan["revision"])
            assert saved["saved"]
            return saved["undo"]

        # The revision binds the exact request, even when IDs normalize to the same value.
        for changed in (dict(create, name="Another"), dict(create, ids=["org.game", "730"])):
            call(p, "apply_profile", **changed, revision=preview["revision"], fail=True)
        cli("preview_profile", "--op", "create", "--name", "Wrong", "--ids", "{}", fail=True)
        saved = cli("apply_profile", *flags(create), "--revision", preview["revision"])
        assert saved["saved"] and saved["undo"]["op"] == "undo"
        assert read(index)["games"] == {game: "730"} and read(index)["alternateIds"] == {game: ["org.game"]}
        assert read(profile(game))["edits"] == {}
        call(p, "preview_profile", op="undo", name=game, fail=True)
        call(p, "apply_profile", **create, revision=preview["revision"], fail=True)
        assert call(p, "apply_profile", **saved["undo"])["saved"]
        assert read(index)["games"] == {} and not profile(game).exists()
        call(p, "apply_profile", **saved["undo"], fail=True)
        # Reusing the same name and contents does not revive a previous undo.
        undo = apply(create, preview_for(create))
        call(p, "apply_profile", **saved["undo"], fail=True)
        assert call(p, "apply_profile", **undo)["saved"]

        # Two assignments share a single definition. Both are hidden by a
        # panel lock, so copying effective values would silently lose them.
        target = "62c57e64-0bce-45f3-88da-2060237218d9"
        occupied = "67126084-cf36-4326-b916-4511589fa2f4"
        initial = dict(version=2, games={game: "123", "Solo": "", "Studio": "456", "Mix": ""},
                       variantOf={"Solo": game, "Mix": "Studio"}, selectedProfiles={game: "Solo"},
                       alternateIds={game: ["launch"]}, paused=[game, "Studio"], pin="Solo", last=game,
                       locks={device + "/assignments": "Desktop", device + "/lighting": game},
                       macroLibraries={game: library, "Studio": target}, ledGames={"123": True},
                       backupIds={game: occupied}, scriptLinks={game: entry},
                       scriptAccess={game: {device: {"digest": private + "script"}}})
        write(index, **initial)
        (root / "profiles").mkdir(exist_ok=True)
        (root / "macros").mkdir(exist_ok=True)
        macro = dict(type="macro", name="Cue", mode="once", delay=50,
                     press=[dict(action="key:A", hold=50, pause=50)], hold=[], release=[])
        existing = dict(macro, name="CUE")
        write(book(library), version=1, entries={entry: macro})
        write(book(target), version=1, entries={occupied: existing})
        link = dict(type="macroLink", id=entry, library=library)
        first, second = device + "/assign:F1", device + "/assign:F2"
        edits = {first: link, second: link, device + "/k:W": "#abc123"}
        desktop = {device + "/brightness": 75}
        write(profile("Defaults"), name="Defaults", edits={device + "/k:S": "#113355"})
        write(profile("Desktop"), name="Desktop", edits=desktop)
        write(profile(game), name=game, edits=edits)
        copy = dict(op="duplicate", name="Practice", profile=game)
        rename = dict(op="rename", name="New", profile=game)
        for invalid in (dict(copy, profile="Defaults"), dict(copy, profile=game.lower()), dict(copy, name="solo"),
                        dict(copy, name="Desktop"), dict(copy, name="Defaults"), dict(op="duplicate", name="Test"),
                        dict(rename, profile="Desktop"), dict(rename, profile="Defaults"), dict(rename, ids=["789"]),
                        dict(rename, group="Solo"), dict(copy, group="Mix", ids=["789"]), dict(copy, group="Desktop"),
                        dict(copy, ids=["steam_app_123"]), dict(copy, ids=["launch"]), dict(create, name="Bad", profile=game)):
            call(p, "preview_profile", **invalid, fail=True)
        manual = dict(copy, profile="Desktop")
        plan = preview_for(manual)
        assert plan["after"]["ids"] == [] and plan["after"]["overrides"] == 1
        undo = apply(manual, plan)
        assert read(profile("Practice"))["edits"] == desktop and read(index)["games"]["Practice"] == ""
        assert cli("apply_profile", *flags(undo))["saved"]
        assert read(index) == initial and not profile("Practice").exists()

        # A forgotten grant must not become active under a reused name.
        for key in ("scriptLinks", "scriptAccess", "backupIds"):
            orphan = dict(initial, **{key: {**initial[key], "Practice": initial[key][game]}})
            write(index, **orphan)
            call(p, "preview_profile", **manual, fail=True)
            assert read(index) == orphan and not profile("Practice").exists()
        write(index, **initial)

        sibling = dict(copy, group="Solo")
        plan = preview_for(sibling)
        assert plan["after"]["owner"] == game and plan["after"]["selected"] == "Solo"
        assert plan["after"]["ids"] == ["123", "launch"] and plan["after"]["overrides"] == len(edits)
        write(profile(game), name=game, edits={first: link})
        call(p, "apply_profile", **sibling, revision=plan["revision"], fail=True)
        write(profile(game), name=game, edits=edits)
        write(book(library), version=1, entries={entry: dict(macro, delay=75)})
        call(p, "apply_profile", **sibling, revision=plan["revision"], fail=True)
        write(book(library), version=1, entries={entry: macro})
        write(profile("Practice"), name="Practice", edits=desktop)
        call(p, "preview_profile", **sibling, fail=True)
        call(p, "apply_profile", **sibling, revision=plan["revision"], fail=True)
        assert read(profile("Practice"))["edits"] == desktop and read(index) == initial
        profile("Practice").unlink()
        undo = apply(sibling, plan)
        assert read(profile("Practice"))["edits"] == edits
        assert read(index)["variantOf"]["Practice"] == game and read(index)["macroLibraries"] == initial["macroLibraries"]
        variant = dict(copy, name="Relay", profile="Practice", group=game)
        reverse = apply(variant, preview_for(variant))
        assert read(profile("Relay"))["edits"] == edits and read(index)["variantOf"]["Relay"] == game
        assert call(p, "apply_profile", **reverse)["saved"]
        assert call(p, "apply_profile", **undo)["saved"] and read(index) == initial

        # A different game receives one new definition for the two links.
        # An existing library keeps its original entry, including on undo.
        for destination in (dict(copy, ids=["789"]), dict(copy, group="Mix")):
            reuse = "group" in destination
            plan = preview_for(destination)
            if reuse:
                write(book(target), version=1, entries={occupied: dict(existing, name="Other")})
                call(p, "apply_profile", **destination, revision=plan["revision"], fail=True)
                write(book(target), version=1, entries={occupied: existing})
            undo = apply(destination, plan)
            state = read(index)
            for key in ("scriptLinks", "scriptAccess", "backupIds", "ledGames", "pin", "last", "locks"):
                assert state[key] == initial[key]
            owner = "Studio" if reuse else "Practice"
            destination_id = state["macroLibraries"][owner]
            if reuse:
                assert destination_id == target
            else:
                assert destination_id not in (target, library)
            values = read(profile("Practice"))["edits"]
            ref = values[first]
            assert ref == values[second] and ref["library"] == destination_id and ref["id"] != entry
            entries = read(book(destination_id))["entries"]
            expected = {occupied: existing} if reuse else {}
            expected[ref["id"]] = dict(macro, name="Cue 2" if reuse else "Cue")
            assert entries == expected
            write(book(destination_id), version=1, entries={**entries, ref["id"]: dict(expected[ref["id"]], delay=100)})
            call(p, "apply_profile", **undo, fail=True)
            assert profile("Practice").exists() and read(index) == state
            write(book(destination_id), version=1, entries=entries)
            # A busy library must leave the profile usable on failed undo.
            # A directory at the lock path causes a deterministic refusal.
            lock = book(destination_id).with_suffix(".json.lock")
            lock.mkdir()
            call(p, "apply_profile", **undo, fail=True)
            assert read(index) == state and read(profile("Practice"))["edits"] == values
            assert read(book(destination_id))["entries"] == entries
            lock.rmdir()
            assert call(p, "apply_profile", **undo)["saved"]
            assert read(index) == initial and not profile("Practice").exists()
            assert read(book(target))["entries"] == {occupied: existing}
            if not reuse:
                assert not book(destination_id).exists()
        assert read(book(library))["entries"] == {entry: macro}

        text = dict(macro, press=[dict(action="text", text=private + "text", hold=0, pause=0)])
        for protected in ("launch:" + entry, "script", text):
            write(profile(game), name=game, edits={first: protected})
            call(p, "preview_profile", **copy, fail=True)
        write(profile(game), name=game, edits=edits)
        write(book(library), version=1, entries={entry: text})
        call(p, "preview_profile", **sibling, fail=True)
        assert read(index) == initial and not profile("Practice").exists()

        # Rename keeps this profile's protected actions and existing identity.
        undo = apply(rename, preview_for(rename))
        state = read(index)
        assert undo["op"] == "rename" and not profile(game).exists() and read(profile("New"))["edits"] == edits
        for key in ("games", "selectedProfiles", "alternateIds", "macroLibraries", "backupIds", "scriptLinks", "scriptAccess"):
            assert game not in state[key] and state[key]["New"] == initial[key][game]
        assert state["paused"] == ["New", "Studio"] and state["variantOf"]["Solo"] == "New"
        assert state["last"] == state["locks"][device + "/lighting"] == "New" and state["pin"] == "Solo"
        assert call(p, "apply_profile", **undo)["saved"] and read(index) == initial
        assert read(profile(game))["edits"] == edits and not profile("New").exists()
        # Empty variants can exist solely in the index.
        move = dict(rename, profile="Solo")
        undo = apply(move, preview_for(move))
        state = read(index)
        assert state["pin"] == state["selectedProfiles"][game] == "New"
        assert state["variantOf"]["New"] == game and not profile("New").exists()
        assert call(p, "apply_profile", **undo)["saved"] and read(index) == initial
        assert not profile("Solo").exists()


def backups(root):
    index = root / "profiles.json"
    folder = root / "backups"
    book = root / "macros" / (library + ".json")
    book.parent.mkdir(parents=True)
    (root / "profiles").mkdir()

    def profile(name):
        return root / "profiles" / (hashlib.sha256(name.encode()).hexdigest() + ".json")

    def read(path):
        return json.loads(path.read_bytes())

    def flags(request):
        result = []
        for key, value in request.items():
            result.extend(("--" + key, json.dumps(value) if key == "links" else value))
        return result

    def definition(value):
        book.write_text(json.dumps(dict(version=1, entries={entry: value})))

    def save(name, edits):
        profile(name).write_text(json.dumps(dict(name=name, edits=edits)))

    initial = dict(version=2, games={game: "123", "Solo": ""}, variantOf={"Solo": game},
                   pin="Solo", selectedProfiles={game: "Solo"}, macroLibraries={game: library},
                   locks={device + "/assignments": "Desktop"})
    index.write_text(json.dumps(initial))
    key, color = device + "/assign:F1", device + "/k:W"
    macro = dict(type="macro", name=private + "cue", mode="once", delay=50,
                 press=[dict(action="key:A", hold=50, pause=50)], hold=[], release=[])
    definition(macro)
    link = dict(type="macroLink", library=library, id=entry)
    original = {key: link, color: "#123456"}
    frozen = {key: macro, color: "#123456"}
    save(game, original)
    create = dict(op="create", profile=game, description="Before tuning")
    with server(sys.argv[2]) as p:
        empty = call(p, "list_backups")
        assert empty == cli("list_backups") and empty["total"] == 0 and not empty["backups"]
        plan = call(p, "preview_backup", **create)
        assert plan == cli("preview_backup", *flags(create))
        assert plan["changed"] and not plan["saved"] and plan["op"] == "create"
        denied = rpc(p, "tools/call", name="apply_backup", arguments=dict(create, revision=plan["revision"]))
        assert "error" in denied or denied["result"]["isError"]
        assert not folder.exists() and read(index) == initial

    with server(sys.argv[2], "--allow-edits") as p:
        def review(request):
            preview = call(p, "preview_backup", **request)
            assert preview["op"] == request["op"] and preview["changed"] and not preview["saved"]
            return dict(request, revision=preview["revision"])

        def apply(request):
            saved = call(p, "apply_backup", **review(request))
            assert saved["saved"]
            return saved

        cli("preview_backup", *flags(dict(create, description="x" * 101)), fail=True)
        for invalid in (dict(create, profile="Missing"),
                        dict(op="restore", profile=game), dict(op="copy", name="Other"), dict(op="delete")):
            call(p, "preview_backup", **invalid, fail=True)
        request = dict(create, revision=plan["revision"])
        lock = root.parent / "crosspoint-editor.lock"
        lock.write_text(str(os.getpid()) + "\n" + Path("/proc/self/exe").resolve().name + "\n")
        call(p, "apply_backup", **request, fail=True)
        lock.unlink()
        call(p, "apply_backup", **dict(request, description="Different"), fail=True)
        definition(dict(macro, delay=75))
        call(p, "apply_backup", **request, fail=True)
        assert not folder.exists() and read(index) == initial
        definition(macro)

        # Freeze the actual definition, even for an assignment behind a
        # panel lock. Neither the private name nor the steps may reach MCP.
        saved = cli("apply_backup", *flags(request))
        assert saved["saved"] and saved["undoTool"] == "apply_backup" and saved["undo"]["op"] == "delete"
        ref = {key: saved[key] for key in ("backup", "version")}
        source = folder / (ref["backup"] + ".json")
        raw = source.read_bytes()
        assert hashlib.sha256(raw).hexdigest() == ref["version"]
        document = read(source)
        assert document["edits"] == frozen and read(profile(game))["edits"] == original
        assert read(index) == dict(initial, backupIds={game: document["identity"]})
        rows = call(p, "list_backups", profile=game)
        assert rows == cli("list_backups", "--profile", game) and rows["total"] == 1
        row, = rows["backups"]
        assert row["id"] == ref["backup"] and row["version"] == ref["version"] and row["valid"]
        assert row["profile"] == row["owner"] == game and row["count"] == 2
        assert row["created"] == document["created"] and row["description"] == create["description"]
        assert call(p, "list_backups", profile="Solo")["total"] == 0
        # Even deleting the owner's last backup leaves its identity intact.
        desktop = apply(dict(op="create", profile="Desktop"))
        identities = read(index)["backupIds"]
        assert identities["Desktop"] != identities[game]
        assert call(p, "apply_backup", **desktop["undo"])["saved"]
        assert read(index)["backupIds"] == identities and call(p, "list_backups")["total"] == 1

        # Only an original owner can restore in place. Copies have their
        # own identity and use the normal profile Undo without activation.
        call(p, "preview_backup", op="restore", profile="Solo", **ref, fail=True)
        call(p, "preview_backup", op="copy", name="Desktop", **ref, fail=True)
        for option in ({}, {"group": game}):
            before = read(index)
            copied = apply(dict(op="copy", name="Recovered", **option, **ref))
            assert copied["undoTool"] == "apply_profile"
            assert read(profile("Recovered"))["edits"] == frozen
            state = read(index)
            assert state["pin"] == "Solo" and state["backupIds"] == before["backupIds"]
            assert state["variantOf"].get("Recovered") == option.get("group")
            assert call(p, "apply_profile", **copied["undo"])["saved"]
            assert read(index) == before and not profile("Recovered").exists()

        # The stored label survives a rename. The current owner follows
        # the identity, and restoring a snapshot never edits its library.
        rename = dict(op="rename", name="New", profile=game)
        revision = call(p, "preview_profile", **rename)["revision"]
        assert call(p, "apply_profile", **rename, revision=revision)["saved"]
        row, = call(p, "list_backups", profile="New")["backups"]
        assert row["profile"] == game and row["owner"] == "New"
        live = dict(macro, delay=75)
        definition(live)
        current = {key: link, color: "#abcdef"}
        save("New", current)
        restore = dict(op="restore", profile="New", **ref)
        request = review(restore)
        save("New", {color: "#ddeecc"})
        call(p, "apply_backup", **request, fail=True)
        save("New", current)
        source.write_bytes(raw + b" ")
        call(p, "apply_backup", **request, fail=True)
        call(p, "preview_backup", op="delete", **ref, fail=True)
        source.write_bytes(raw)
        assert read(profile("New"))["edits"] == current and len(list(folder.glob("*.json"))) == 1
        # A rejected directory exchange must retire only its staged recovery
        # copy, leaving the original backup, profile and library untouched.
        obstacle = root / "profiles" / "redirected"
        obstacle.symlink_to(book)
        call(p, "apply_backup", **request, fail=True)
        assert list(folder.glob("*.json")) == [source] and source.read_bytes() == raw
        assert read(profile("New"))["edits"] == current and read(book)["entries"] == {entry: live}
        obstacle.unlink()
        restored = apply(restore)
        assert restored["undoTool"] == "apply_backup" and restored["undo"]["op"] == "undo"
        assert restored["undo"]["links"] and read(profile("New"))["edits"] == frozen
        assert read(book)["entries"] == {entry: live}
        safety, = [f for f in folder.glob("*.json") if f != source]
        assert read(safety)["edits"] == {key: live, color: "#abcdef"}
        assert restored["undo"]["links"] == [dict(field=key, id=entry)]
        call(p, "apply_backup", **dict(restored["undo"], links=[dict(field=key, id=library)]), fail=True)
        definition(macro)
        call(p, "apply_backup", **restored["undo"], fail=True)
        assert read(profile("New"))["edits"] == frozen
        definition(live)
        assert cli("apply_backup", *flags(restored["undo"]))["saved"]
        assert read(profile("New"))["edits"] == current
        call(p, "apply_backup", **restored["undo"], fail=True)

        # Creating a local archive can preserve protected assignments,
        # but automation cannot activate them or disclose their bodies.
        protected = dict(macro, press=[dict(action="text", text=private + "secret", hold=0, pause=0)])
        definition(protected)
        protected_copy = apply(dict(op="create", profile="New"))
        secret = {key: protected_copy[key] for key in ("backup", "version")}
        assert read(folder / (secret["backup"] + ".json"))["edits"][key] == protected
        call(p, "preview_backup", op="restore", profile="New", **ref, fail=True)
        definition(live)
        call(p, "preview_backup", op="restore", profile="New", **secret, fail=True)
        call(p, "preview_backup", op="copy", name="Unsafe", **secret, fail=True)
        page = call(p, "list_backups", offset=1, limit=1)
        assert page == cli("list_backups", "--offset", "1", "--limit", "1")
        assert page["total"] >= 3 and len(page["backups"]) == 1
        assert call(p, "apply_backup", **protected_copy["undo"])["saved"]
        assert not (folder / (secret["backup"] + ".json")).exists()

        # Damaged archives remain identifiable without leaking bytes.
        # Even permanent deletion is bound to the exact version reviewed.
        alias = folder / (library + ".json")
        alias.symlink_to(source)
        assert all(r["id"] != library for r in call(p, "list_backups")["backups"])
        call(p, "preview_backup", op="delete", backup=library, version=ref["version"], fail=True)
        alias.unlink()
        source.write_text(private + "not JSON")
        row, = [r for r in call(p, "list_backups")["backups"] if r["id"] == ref["backup"]]
        assert not row["valid"] and row["version"] == hashlib.sha256(source.read_bytes()).hexdigest()
        damaged = dict(ref, version=row["version"])
        call(p, "preview_backup", op="copy", name="Broken", **damaged, fail=True)
        remove = review(dict(op="delete", **damaged))
        source.write_bytes(raw)
        call(p, "apply_backup", **remove, fail=True)
        before = read(index)
        deleted = apply(dict(op="delete", **ref))
        assert "undo" not in deleted and not source.exists() and read(index) == before
        assert safety.exists() and read(profile("New"))["edits"] == current


def matches(root):
    _, macros = fixture(root)
    path = root / "profiles.json"
    edits = root / "profiles" / (hashlib.sha256(game.encode()).hexdigest() + ".json")
    initial = json.loads(path.read_bytes())
    initial["games"].update(Other="456", Manual="")
    initial["alternateIds"]["Other"] = ["steam_app_777"]
    initial["ledGames"]["912"] = True
    initial["locks"][device + "/assignments"] = "Desktop"
    initial["scriptAccess"] = {game: {device: {"digest": private + "grant"}}}
    action, category = "cmd@" + "1" * 32, "@" + "2" * 32
    color = "cmdColor:" + category
    book = dict(version=1, title="Example", source="star", values={action: "Q", color: "#3399bb"},
                categories={action: category}, labels={action: "Fly", color: "Flight"})
    data = json.dumps(book).encode()
    revision = hashlib.sha256(data).hexdigest()
    (root / "commands").mkdir()
    (root / "commands" / (revision + ".json")).write_bytes(data)
    initial["commandSets"] = {"456": revision}
    other = root / "profiles" / (hashlib.sha256(b"Other").hexdigest() + ".json")
    other.write_text(json.dumps(dict(name="Other", edits={device + "/" + action: "E"})))
    path.write_text(json.dumps(initial))

    def unrelated():
        return {f: f.read_bytes() for f in root.rglob("*") if f.is_file() and f != path}

    def flags(args):
        return [item for key, value in args.items()
                for item in ("--" + key, json.dumps(value) if key == "ids" else value)]

    original = unrelated()
    sibling = dict(profile="Quiet", ids=["STEAM_APP_123", "Org.Example.Desktop"], state="enabled")
    with server(sys.argv[2]) as p:
        plan = call(p, "preview_matches", **sibling)
        assert plan == cli("preview_matches", *flags(sibling))
        assert plan["changed"] and not plan["saved"] and "undo" not in plan
        assert set(plan["profiles"]) == {game, "Quiet", "Legacy"}
        for side in (plan["before"], plan["after"]):
            assert side["owner"] == side["editing"] == game
            assert side["selected"] == side["pin"] == side["onFocus"] == "Quiet"
        assert plan["before"]["ids"] == ["123", "game-alt"] and plan["before"]["paused"]
        assert plan["after"]["ids"] == ["123", "org.example"] and not plan["after"]["paused"]
        request = dict(sibling, revision=plan["revision"])
        denied = rpc(p, "tools/call", name="apply_matches", arguments=request)
        assert "error" in denied or denied["result"]["isError"]
        assert json.loads(path.read_bytes()) == initial and unrelated() == original

    cli("preview_matches", "--profile", game, "--ids", "{}", fail=True)
    cli("apply_matches", *flags(sibling), fail=True)
    with server(sys.argv[2], "--allow-edits") as p:
        def apply(args):
            preview = call(p, "preview_matches", **args)
            assert preview == cli("preview_matches", *flags(args))
            assert preview["changed"] and not preview["saved"]
            saved = call(p, "apply_matches", **args, revision=preview["revision"])
            assert saved["saved"] and saved["owner"] in {"running", "offline", "unavailable", "unsupported", "conflict"}
            assert saved["after"] == preview["after"] and saved["undo"]["op"] == "undo"
            return saved

        for bad in ({}, dict(profile=game), dict(ids=["123"]), dict(profile="Defaults", state="paused"),
                    dict(profile="Desktop", ids=[]), dict(profile="Unknown", ids=["789"]),
                    dict(profile="Other", ids="456"), dict(profile="Other", ids=[456]),
                    dict(profile="Other", ids=["/tmp/game"]), dict(profile="Other", state=True),
                    dict(profile="Other", ids=["456", "org.reliquary.Crosspoint.desktop"]),
                    dict(profile="Other", state="off"), dict(profile="Other", ids=["123"]),
                    dict(profile="Other", ids=["game-alt"]), dict(profile="Other", ids=["789", "steam_app_789"]),
                    dict(profile="Other", ids=["CS2", "Dota2"]), dict(profile="Other", state="paused", pin="Other"),
                    dict(profile="Quiet", op="undo", state="enabled")):
            call(p, "preview_matches", **bad, fail=True)

        # The review covers dormant assignments and their definitions, even
        # though changing matches only writes the profile index.
        for file, old, new in ((edits, "#aaaaaa", "#bbbbbb"), (macros, "Example", "Revised")):
            assert old.encode() in original[file]
            file.write_bytes(original[file].replace(old.encode(), new.encode()))
            call(p, "apply_matches", **request, fail=True)
            file.write_bytes(original[file])
        call(p, "apply_matches", **dict(request, state="paused"), fail=True)
        lock = root.parent / "crosspoint-editor.lock"
        lock.write_text(str(os.getpid()) + "\n" + Path("/proc/self/exe").resolve().name + "\n")
        call(p, "apply_matches", **request, fail=True)
        lock.unlink()
        assert json.loads(path.read_bytes()) == initial

        # The SDK grant and saved game connection stay attached to the
        # original primary. Neither can be adopted through a new primary.
        for name, ids in ((game, []), ("Quiet", ["789"]), ("Other", ["912"]), ("Other", ["cs2"])):
            call(p, "preview_matches", profile=name, ids=ids, fail=True)
        for primary in ("912", "cs2"):
            call(p, "preview_profile", op="create", name="Fresh", ids=[primary], fail=True)
        saved = cli("apply_matches", *flags(request))
        assert saved["saved"] and saved["undo"]["op"] == "undo"
        changed = json.loads(path.read_bytes())
        assert changed["alternateIds"][game] == ["org.example"] and not changed.get("paused")
        assert dict(changed, alternateIds=initial["alternateIds"], paused=initial["paused"]) == initial
        call(p, "apply_matches", **request, fail=True)
        assert call(p, "apply_matches", **saved["undo"])["saved"]
        assert json.loads(path.read_bytes()) == initial
        call(p, "apply_matches", **saved["undo"], fail=True)

        # The command palette follows the primary. Undo restores the old
        # alias verbatim, including a prefix that would normalize twice.
        fields = dict(profile="Other", panel="commands")
        assert call(p, "list_fields", **fields)["commandLabels"] == book["labels"]
        mixed = dict(profile="Other", ids=["Org.Client.desktop", "DOTA2", "steam_app_789"])
        saved = apply(mixed)
        assert saved["after"]["ids"] == ["570", "org.client", "789"]
        current = call(p, "list_fields", **fields)
        assert "cmd:Ability 4" in current["editable"]["commands"] and action not in current["editable"]["commands"]
        assert saved["undo"]["ids"] == ["456", "steam_app_777"]
        call(p, "apply_matches", **dict(saved["undo"], ids=["456"]), fail=True)
        assert cli("apply_matches", *flags(saved["undo"]))["saved"]
        assert json.loads(path.read_bytes()) == initial
        assert call(p, "list_fields", **fields)["commandLabels"] == book["labels"]

        # Manual selection and pausing both fall back to Desktop when
        # unpinned, but only a manual profile drops its application IDs.
        unpinned = initial.copy()
        del unpinned["pin"]
        path.write_text(json.dumps(unpinned))
        saved = apply(dict(profile="Quiet", state="enabled"))
        assert saved["before"]["onFocus"] == "Desktop" and saved["after"]["onFocus"] == "Quiet"
        assert saved["after"]["ids"] == ["123", "game-alt"]
        assert call(p, "apply_matches", **saved["undo"])["saved"]
        assert json.loads(path.read_bytes()) == unpinned
        for change in (dict(ids=[]), dict(state="paused")):
            saved = apply(dict(profile="Other", **change))
            assert saved["before"]["onFocus"] == "Other" and saved["after"]["onFocus"] == "Desktop"
            assert saved["after"]["ids"] == ([] if "ids" in change else ["456", "steam_app_777"])
            assert saved["after"]["paused"] == ("state" in change)
            assert call(p, "apply_matches", **saved["undo"])["saved"]
            assert json.loads(path.read_bytes()) == unpinned
        saved = apply(dict(profile="Manual", ids=["steam_app_789"]))
        assert saved["after"]["onFocus"] == "Manual" and saved["undo"]["ids"] == []
        assert call(p, "apply_matches", **saved["undo"])["saved"]
        assert json.loads(path.read_bytes()) == unpinned

        linked = dict(unpinned, games=dict(unpinned["games"], Other="730"))
        path.write_text(json.dumps(linked))
        call(p, "preview_matches", profile="Other", ids=["789"], fail=True)
        for change in (dict(ids=["cs2", "launcher"]), dict(state="paused")):
            saved = apply(dict(profile="Other", **change))
            assert json.loads(path.read_bytes())["cs2"] == linked["cs2"]
            assert call(p, "apply_matches", **saved["undo"])["saved"]
            assert json.loads(path.read_bytes()) == linked
        noop = dict(profile="Other", state="enabled")
        plan = call(p, "preview_matches", **noop)
        inode = path.stat().st_ino
        assert not plan["changed"] and not call(p, "apply_matches", **noop, revision=plan["revision"])["saved"]
        assert path.stat().st_ino == inode
        assert unrelated() == original

        # Undo of a resume can append the paused name at a new position.
        # The preceding undo should still recognize the same set.
        for damaged in ([game, game], ["Manual"]):
            path.write_text(json.dumps(dict(initial, paused=damaged)))
            call(p, "preview_matches", profile=game, state="enabled", fail=True)
        paused = dict(initial, paused=[game, "Other"])
        path.write_text(json.dumps(paused))
        first = apply(dict(profile="Manual", ids=["800"]))
        second = apply(dict(profile=game, state="enabled"))
        assert call(p, "apply_matches", **second["undo"])["saved"]
        assert call(p, "apply_matches", **first["undo"])["saved"]
        restored = json.loads(path.read_bytes())
        assert set(restored["paused"]) == set(paused["paused"])
        assert dict(restored, paused=paused["paused"]) == paused
        assert unrelated() == original


def routing(root):
    mouse, keyboard, audio, unknown = (c * 24 for c in "1234")
    index = dict(version=2, games={"Race": "123", "Quiet": "", "Legacy": "", "Other": "456"},
                 variantOf={"Quiet": "Race", "Legacy": "Race"}, selectedProfiles={"Race": "Quiet"},
                 disabledProfiles=["Legacy"], pin="Quiet", follow=True, last="Other",
                 alternateIds={"Race": ["alt"]}, paused=["Other"], macroLibraries={"Race": library},
                 locks={keyboard + "/assignments": "Desktop"}, keyboards={keyboard: "typing"},
                 scriptAccess={"Race": {keyboard: {"digest": private + "script"}}},
                 cs2={"port": 34567, "token": "b" * 32})
    path = root / "profiles.json"
    with server(sys.argv[2]) as p:
        request = [dict(op="pin", profile="Desktop")]
        preview = call(p, "preview_routing", changes=request)
        assert not root.exists()
        denied = rpc(p, "tools/call", name="apply_routing",
                     arguments=dict(changes=request, revision=preview["revision"]))
        assert "error" in denied or denied["result"]["isError"]
        assert not root.exists()
    with server(sys.argv[2], "--allow-edits") as p:
        def apply(changes):
            preview = call(p, "preview_routing", changes=changes)
            return call(p, "apply_routing", changes=changes, revision=preview["revision"])

        def reject(*changes):
            call(p, "preview_routing", changes=changes, fail=True)

        saved = apply(request)
        assert saved["after"]["pin"] == "Desktop" and saved["saved"]
        assert call(p, "apply_routing", **saved["undo"])["saved"]
        assert json.loads(path.read_text()) == dict(version=2, games={})
        path.write_text(json.dumps(index))
        (root / "profiles").mkdir()
        file = root / "profiles" / (hashlib.sha256(b"Quiet").hexdigest() + ".json")
        edits = {mouse + "/dpi": dict(levels=[800, 1600], defaultDpi=1600, shiftDpi=800),
                 keyboard + "/typingRippleFade": 500, audio + "/eq80": -4}
        original = json.dumps(dict(name="Quiet", version=3, edits=edits))
        file.write_text(original)
        disable = dict(op="disable", profile="Quiet")
        share = [dict(op="lock", device=unit, panel=panel, profile="Race") for unit, panel in
                 ((keyboard, "lighting"), (mouse, "sensitivity"), (audio, "eq"))]
        changes = [disable, *share]
        flags = ("--changes", json.dumps(changes))
        preview = cli("preview_routing", *flags)
        assert preview == call(p, "preview_routing", changes=changes)
        assert preview["editing"] == "Other" and preview["before"]["pin"] == "Quiet"
        assert preview["after"]["pin"] == "" and preview["after"]["follow"]
        assert preview["profilesWithScriptAccess"] == ["Race"]
        assert set(preview["affected"]) == {"Desktop", "Race", "Quiet", "Legacy", "Other"}
        assert len(preview["panels"]) == 3
        assert all(row["localOverrides"] == {"Quiet": 1} for row in preview["panels"])
        assert {row["owner"]: row["onFocus"] for row in preview["after"]["games"]} == {
            "Race": "Race", "Other": "Desktop"}
        assert not preview["saved"] and "undo" not in preview
        rev = preview["revision"]
        file.write_text(original.replace("-4", "-3"))
        call(p, "apply_routing", changes=changes, revision=rev, fail=True)
        file.write_text(original)
        call(p, "apply_routing", changes=changes[::-1], revision=rev, fail=True)
        reject()
        for bad in (dict(op="pin"), dict(op="unpin", profile="Quiet"), dict(op="pin", profile="Defaults"),
                    dict(op="disable", profile="Race"), dict(op="use", profile="Legacy"),
                    dict(op="pin", profile="Legacy"), dict(op="default", profile="Legacy"),
                    dict(op="unpin", extra=True), dict(op="use", profile="Race", device=keyboard),
                    dict(share[0], panel="assignments"), dict(share[1], panel="buttons"),
                    dict(share[0], device=audio), dict(share[0], profile="Defaults"),
                    dict(share[0], op="unlock"), dict(op="unlock", device=mouse, panel="rate")):
            reject(bad)
        reject(disable, dict(op="use", profile="Quiet"))
        reject(dict(share[0], device=unknown), dict(share[1], device=unknown))
        assert json.loads(path.read_text()) == index
        saved = cli("apply_routing", *flags, "--revision", rev)
        assert saved["saved"] and saved["after"] == preview["after"]
        call(p, "apply_routing", changes=changes, revision=rev, fail=True)
        rows = {row["id"]: row["locks"] for row in call(p, "list_devices")["devices"]}
        assert rows[keyboard] == {"lighting": "Race", "assignments": "Desktop"}
        assert rows[mouse] == {"sensitivity": "Race"} and rows[audio] == {"eq": "Race"}
        stamp = path.stat().st_ino
        assert not apply(share)["saved"] and path.stat().st_ino == stamp
        reject(dict(share[0], profile="Desktop"))
        replacement = apply([dict(op="unlock", panel="lighting", device=keyboard), dict(share[0], profile="Desktop")])
        call(p, "apply_routing", **saved["undo"], fail=True)
        assert call(p, "apply_routing", **replacement["undo"])["saved"]
        assert call(p, "apply_routing", **saved["undo"])["saved"]
        assert json.loads(path.read_text()) == index and file.read_text() == original

        # The fallback role takes the application IDs and macro library.
        # Selection, editor, grants and local edits stay with their names.
        transfer = apply([dict(op="enable", profile="Legacy"), dict(op="use", profile="Legacy"),
                          dict(op="default", profile="Quiet")])
        moved = json.loads(path.read_text())
        assert moved["last"] == "Other" and moved["pin"] == "Quiet" and moved["games"]["Quiet"] == "123"
        assert moved["variantOf"] == {"Race": "Quiet", "Legacy": "Quiet"}
        assert moved["selectedProfiles"] == {"Quiet": "Legacy"} and "disabledProfiles" not in moved
        assert moved["alternateIds"] == {"Quiet": ["alt"]} and moved["macroLibraries"] == {"Quiet": library}
        assert moved["scriptAccess"] == index["scriptAccess"] and moved["keyboards"] == index["keyboards"]
        assert call(p, "apply_routing", **transfer["undo"])["saved"]
        assert json.loads(path.read_text()) == index
        extra = apply([dict(share[0], device=unknown)])
        reject(dict(share[1], device=unknown))
        assert call(p, "apply_routing", **extra["undo"])["saved"]

        for bad in (dict(index, pin="Missing"), dict(index, locks={mouse + "/lighting": "Quiet"}),
                    dict(index, alternateIds={"Race": ["456"]}), dict(index, paused="Race"),
                    dict(index, macroLibraries={"Quiet": library})):
            path.write_text(json.dumps(bad))
            reject(dict(op="unlock", device=mouse, panel="lighting") if bad["locks"] != index["locks"] else disable)
            assert json.loads(path.read_text()) == bad


def power(root):
    fixture(root)
    path = root / "profiles.json"
    original = json.loads(path.read_text())
    other = "f" * 24
    original["keyboardPower"][other] = {"low": "off"}
    path.write_text(json.dumps(original))
    unrelated = {f: f.read_bytes() for f in root.rglob("*") if f.is_file() and f != path}
    args = dict(device=device, settings={"dark": 10, "color": "#AAbbee", "effect": "fixed", "low": "pulse"})
    flags = ["--device", device, "--settings", json.dumps(args["settings"])]
    preview = cli("preview_power", *flags)
    assert preview["scope"] == "allProfiles" and preview["savedLightingAccess"]
    assert preview["changed"] and not preview["saved"] and "undo" not in preview
    assert preview["before"]["settings"]["dark"] == 5
    assert preview["after"]["settings"] == dict(idle=2, dark=10, level=25, color="#aabbee", effect="fixed", low="pulse")
    rev = preview["revision"]
    cli("preview_power", "--device", device, "--settings", "[]", fail=True)
    with server(sys.argv[2]) as p:
        assert call(p, "preview_power", **args) == preview
        state = call(p, "power_status", device=device)
        assert cli("power_status", "--device", device) == state
        assert state["plan"] == preview["before"] and state["live"] == {"owner": "unavailable"}
        assert rpc(p, "tools/call", name="apply_power", arguments=dict(args, revision=rev))["error"]["code"] == -32602
    with server(sys.argv[2], "--allow-edits") as p:
        assert call(p, "power_status", device=device) == state
        for bad in ({}, {"typing": True}, {"idle": 5}, {"dark": 3}, {"level": 0}, {"level": 1.5},
                    {"effect": "off"}, {"color": "purple"}, {"low": "hold"}, {"dark": True}):
            call(p, "preview_power", fail=True, device=device, settings=bad)
        call(p, "apply_power", fail=True, revision=rev, replace=True, **args)
        call(p, "apply_power", fail=True, revision=rev, device=other, settings=args["settings"])
        call(p, "apply_power", fail=True, revision=rev, device=device, settings={"dark": 60})
        path.write_text(json.dumps(dict(original, pin="Desktop")))
        call(p, "apply_power", fail=True, revision=rev, **args)
        path.write_text(json.dumps(original))
        saved = cli("apply_power", *flags, "--revision", rev)
        assert saved["saved"] and saved["after"] == preview["after"]
        updated = json.loads(path.read_text())
        assert updated["keyboardPower"][device]["low"] == "pulse"
        assert updated["keyboardPower"][other] == original["keyboardPower"][other]
        assert dict(updated, keyboardPower=original["keyboardPower"]) == original
        assert all(f.read_bytes() == v for f, v in unrelated.items())
        noop = call(p, "preview_power", **args)
        before = path.stat().st_ino
        assert not noop["changed"] and not call(p, "apply_power", revision=noop["revision"], **args)["saved"]
        assert before == path.stat().st_ino
        assert call(p, "apply_power", **saved["undo"])["saved"]
        assert json.loads(path.read_text()) == original
        call(p, "apply_power", fail=True, **saved["undo"])
        reset = dict(device=other, settings={}, replace=True)
        plan = cli("preview_power", "--device", other, "--settings", "{}", "--replace")
        assert not plan["savedLightingAccess"] and not plan["after"]["configured"]
        cleared = call(p, "apply_power", revision=plan["revision"], **reset)
        assert other not in json.loads(path.read_text())["keyboardPower"]
        assert call(p, "apply_power", **cleared["undo"])["saved"]
        assert json.loads(path.read_text()) == original
        for plans in ([], {device: {"level": -1}}, {device: "bad"}, {device: None}, {device: {"future": True}}):
            damaged = dict(original, keyboardPower=plans)
            path.write_text(json.dumps(damaged))
            rows = {row["id"]: row for row in call(p, "list_devices")["devices"]}
            assert rows[device]["power"] == {"invalid": True}
            call(p, "power_status", device=device, fail=True)
            call(p, "preview_power", fail=True, **args)
            assert json.loads(path.read_text()) == damaged
        for invalid in ({"version": 1, "profiles": {}}, {"profiles": {}}):
            path.write_text(json.dumps(dict(original, **invalid)))
            call(p, "preview_power", fail=True, **args)
        path.unlink()
        preview = call(p, "preview_power", **args)
        empty = call(p, "apply_power", revision=preview["revision"], **args)
        assert not empty["savedLightingAccess"]
        assert call(p, "apply_power", **empty["undo"])["saved"]
        assert json.loads(path.read_text()) == dict(version=2, games={})


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(dir=os.environ.get("TMPDIR") or Path.cwd()) as tmp:
        for name in ("HOME", "TMPDIR", "XDG_CONFIG_HOME", "XDG_CACHE_HOME", "XDG_RUNTIME_DIR", "XDG_DATA_HOME"):
            os.environ[name] = tmp
        os.environ.update(QT_QPA_PLATFORM="unavailable", DBUS_SESSION_BUS_ADDRESS="unix:path=" + tmp + "/no-bus")
        groups = {
            "inspection": (bindings, batch, imported_commands),
            "inspection_profiles": (profile_lifecycle, backups, matches, routing, parents),
            "inspection_devices": (lighting_sync, typing_reactions, audio_colors, dota_settings, animations, power, presets),
        }
        selected = sys.argv[3:] or groups
        if "inspection" in selected:
            check(Path(tmp) / "crosspoint")
            effective_settings(Path(tmp) / "crosspoint")
        for test in (case for name in selected for case in groups[name]):
            base = Path(tmp) / test.__name__
            base.mkdir(mode=0o700)
            os.environ.update(XDG_CONFIG_HOME=str(base), XDG_RUNTIME_DIR=str(base))
            test(base / "crosspoint")
