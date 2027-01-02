"""Build a local interaction review. Runs independently of the application and its tests."""

import argparse
import collections
import hashlib
import json
import re
import subprocess
import xml.parsers.expat
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
ARCH = ROOT / "architecture/refspec"
APP = ROOT / "apps/refspec/src"
TEMPLATE = Path(__file__).with_name("review.html")
STATES = {"Verified", "Different", "Partial", "Missing", "Unreviewed", "Deferred"}


def require(condition, detail):
    if not condition:
        raise ValueError(detail)


def declarations(revision):
    """Read the review model's restricted single-quoted metadata, rejecting lost rows."""
    text = "\n".join(path.read_text() for path in sorted((ARCH / "routes").glob("*.daedalus")))
    origin = f"https://github.com/sourcegit-org/sourcegit/blob/{revision}/"
    # Parse the restricted route declarations, independently of line wrapping.
    # A group has a nested component list. A route has one flat metadata block.
    declaration = re.compile(
        r"^[ \t]*extend (sourcegitRoutes|refspecRoutes)\s*\{"
        r"|^[ \t]*g(\d+) = component '([^']+)'"
        r"|^[ \t]*(\w+) = component '([^']+)'\s*\{\s*(?:#[\w-]+\s+)*"
        r"metadata\s*\{((?:'[^']*'|[^{}'])*)\}\s*\}", re.M)
    collated = {}
    groups = {}
    side = group = None
    seen = 0
    for match in declaration.finditer(text):
        root, number, title, key, label, data = match.groups()
        if root:
            side = "reference" if root == "sourcegitRoutes" else "desktop"
            group = None
            continue
        if number:
            group = number
            require(groups.setdefault(group, title) == title, match[0])
            continue
        require(side and group, key)
        seen += 1
        fields = dict(re.findall(r"(\w+)\s+'([^']*)'", data))
        fields.pop("architectureState", None)
        evidence = re.search(r"\bevidence\s+\[([^\]]*)\]", data)
        if evidence:
            fields["evidence"] = re.findall(r"'([^']+)'", evidence[1])
        if "origin" in fields:
            require(fields["origin"].startswith(origin), f"Check upstream revision for {key}")
            fields["origin"] = fields["origin"].removeprefix(origin)
        require(fields.pop("interaction") == key, key)
        item = collated.setdefault(key, dict(key=key, label=label, group=group))
        require(side not in item and group == item["group"] and label == item["label"], key)
        for attr in ("review", "finding", "origin", "inspected"):
            if attr in fields:
                item[attr] = fields.pop(attr)
        item[side] = fields
    require(seen == len(re.findall(r"\binteraction\s+'", text)) and seen > 0, "Unsupported route declaration")
    for item in collated.values():
        require(item.get("review") in STATES and item.get("finding"), item)
        pair = "reference" in item and "desktop" in item
        if item["review"] in {"Verified", "Partial", "Unreviewed"}:
            require(pair, item)
        if "reference" in item:
            require("origin" in item, f"Missing reference for {item['key']}")
        if item["review"] == "Verified":
            evidence = item["desktop"].get("evidence", [])
            for kind, folder, detail in (("source", "src", "entry point"), ("test", "tests", "executable check")):
                pattern = rf"{kind} \w+ apps/refspec/{folder}/[^ #]+#L\d+-L\d+@[0-9a-f]{{16}}"
                require(any(re.fullmatch(pattern, pin) for pin in evidence),
                        f"Verified interaction needs a pinned {detail} for {item['key']}")
        if item["review"] == "Missing":
            require("desktop" not in item, item)
        path = item.get("desktop", {}).get("implementation", item.get("inspected"))
        require(path and (ROOT / path).is_file(), path)
    return groups, collated


def pinned_sources(checkout, revision):
    """Read tracked bytes at the specified revision, including in a dirty checkout."""
    git = ["git", "-C", str(checkout)]
    raw = subprocess.check_output(git + ["ls-tree", "-r", "-z", revision, "--", "src"])
    entries = {}
    for entry in raw.split(b"\0"):
        if not entry:
            continue
        meta, name = entry.decode().split("\t", 1)
        if name.endswith((".cs", ".axaml")):
            entries[name] = meta.split()[2]
    raw = subprocess.check_output(git + ["cat-file", "--batch"], input="".join(
        oid + "\n" for oid in entries.values()).encode())
    files = {}
    start = 0
    for name, oid in entries.items():
        end = raw.index(b"\n", start)
        h, kind, size = raw[start:end].decode().split()
        require((h, kind) == (oid, "blob"), name)
        files[name] = raw[end + 1:end + 1 + int(size)]
        start = end + 2 + int(size)
    return files


def location(files, ref):
    name, span = ref.split("#L")
    lines = files[name].replace(b"\r\n", b"\n").split(b"\n")
    interval, _, pin = span.partition("@")
    nums = [int(i) for i in interval.split("-L")]
    require(1 <= nums[0] <= nums[-1] <= len(lines), ref)
    if pin:
        selected = b"\n".join(lines[nums[0] - 1:nums[-1]])
        require(hashlib.sha256(selected).hexdigest()[:16] == pin, f"Stale evidence {ref}")
    return name, nums[0]


def source_owners(text):
    owners = {"App": "27", "Styles": "27"}
    for group, names, extra in re.findall(
            r"inventory '(\d+)' templates '([^']+)'(?: controls '([^']+)')?", text):
        for name in (names + " " + extra).split():
            require(name not in owners, name)
            owners[name] = group
    return owners


def markup(name, data, group):
    """Expose controls with no explicit command as well as their enclosing conditions."""
    rows, stack = [], []
    parser = xml.parsers.expat.ParserCreate()
    controls = set(("Button TextBox ComboBox ToggleButton ToggleSwitch CheckBox RadioButton Slider "
                    "NumericUpDown MenuItem NativeMenuItem KeyBinding ListBox TreeView TabItem "
                    "DatePicker SplitButton ColorPicker PasswordBox").split())
    events = re.compile(r"Click|Tapped|Pressed|Released|Command$|Gesture|Changed$|Requested|Drop|KeyDown|KeyUp")
    guards = {"IsEnabled", "IsVisible", "IsReadOnly"}
    values = {"IsChecked", "Value", "Text", "SelectedItem", "SelectedIndex", "CommitMessage", "Color"}

    def start(tag, attrs):
        condition = [f"{k}={v}" for k, v in attrs.items() if k in guards]
        stack.append(condition)
        kind = tag.split(":")[-1]
        actions = [f"{k}={v}" for k, v in attrs.items() if events.search(k)]
        bindings = [v for k, v in attrs.items() if k in values and "Binding " in v]
        if kind not in controls and not actions and not any("TwoWay" in v for v in bindings):
            return
        if kind in {"MenuItem", "NativeMenuItem"} and attrs.get("Header") == "-":
            return
        label = next((attrs[k] for k in ("Header", "Content", "ToolTip.Tip", "x:Name",
                                          "Watermark", "Text") if k in attrs), "")
        rows.append(dict(group=group, label=label or kind, surface=kind,
                         source=f"{name}#L{parser.CurrentLineNumber}",
                         gesture=" · ".join(actions + bindings),
                         guard=" · ".join(v for s in stack for v in s)))

    parser.StartElementHandler = start
    parser.EndElementHandler = lambda _: stack.pop()
    parser.Parse(data)
    return rows


def link_candidates(sites, routes, desktop=False):
    """Cross-reference exact file/line spans. Neighbouring code is not a match."""
    by_file = collections.defaultdict(list)

    def span(ref):
        name, positions = ref.split("#L")
        lines = positions.split("@")[0].split("-L")
        return name, int(lines[0]), int(lines[-1])

    for key, route in routes.items():
        if desktop:
            refs = [pin.split()[-1] for pin in route.get("desktop", {}).get("evidence", [])
                    if pin.startswith("source ")]
        else:
            refs = [route["origin"]] if route.get("origin") else []
        for ref in refs:
            path, first, last = span(ref)
            by_file[path].append((first, last, key))
    for site in sites:
        path, line, end = span(site["source"])
        site["nearby"] = sorted({key for start, stop, key in by_file[path]
                                 if start <= end and line <= stop})


def desktop():
    """Collect QML and JS sites without consulting reference names or control counts."""
    found = []
    patterns = {
        "Handler": r"\bon(?:Clicked|Activated|Triggered|Accepted|Rejected|Dropped|Tapped|DoubleClicked|Pressed|Released|PositionChanged|TextEdited|Chosen|Requested|[A-Za-z]+Pressed)\s*:",
        "Binding": r"\b(?:Shortcut|Hotkey|AppKey|ProjectKey|TransferKey|TabKey|BackKey|DiffKey|CopyKey|SettingKey)\s*\{|\bQt\.Key_|\bStandardKey\.",
        "Menu": r"\b(?:Actions\.)?item\(|\b(?:control|option|prepare|admin|copy)\(\"",
        "Command": r'^\s*\["[\w-]+","',
        "Preference": r'\{key:"\w+",label:',
    }
    for path in sorted(APP.iterdir()):
        if path.suffix not in (".qml", ".js"):
            continue
        for n, line in enumerate(path.read_text().splitlines(), 1):
            if line.lstrip().startswith("//"):
                continue
            for kind, pattern in patterns.items():
                for hit in re.finditer(pattern, line):
                    found.append(dict(surface=kind, label=path.name, gesture=line.strip(),
                                      column=hit.start()+1, source=f"{path.relative_to(ROOT)}#L{n}"))
    return found


def read_export(path):
    if path is None:
        return []
    return [json.loads(line) for line in path.read_text().splitlines() if line.strip()]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("checkout", type=Path, help="Local SourceGit clone containing the pinned commit")
    parser.add_argument("--trace", type=Path, help="Daedalus trace_code interaction rows as NDJSON")
    parser.add_argument("--comparison", type=Path, help="Daedalus comparison rows as NDJSON")
    args = parser.parse_args()
    source = (ARCH / "reference/sourcegit.daedalus").read_text()
    revision = re.search(r"revision '([a-f0-9]{40})'", source)[1]
    files = pinned_sources(args.checkout, revision)
    owners = source_owners(source)
    groups, routes = declarations(revision)
    require(set(groups) == set(owners.values()), "Review groups differ from the reference")
    catalog = []
    views = set()
    for name, data in files.items():
        if not (name.startswith("src/Views/") or name in ("src/App.axaml", "src/Resources/Styles.axaml")):
            continue
        owner = Path(name).name.split(".")[0]
        require(owner in owners, f"Unowned view {name}")
        if name.endswith(".axaml"):
            if name.startswith("src/Views/"):
                views.add(name)
            catalog.extend(markup(name, data, owners[owner]))
    traces = read_export(args.trace)
    if args.trace:
        require(traces and len(traces) == len({json.dumps(r, sort_keys=True) for r in traces}),
                "Empty or repeated interaction export")
    for row in traces:
        path, _ = location(files, row["source"])
        row["group"] = owners[Path(path).name.split(".")[0]]
    for row in routes.values():
        if "origin" in row:
            location(files, row["origin"])
        for pin in row.get("desktop", {}).get("evidence", []):
            ref = pin.split()[-1]
            path = ref.split("#")[0]
            location({path: (ROOT / path).read_bytes()}, ref)

    comparison = read_export(args.comparison)
    if args.comparison:
        keys = set()
        facets = set()
        expected_pins = {(item["key"], pin.split()[-1]) for item in routes.values()
                         for pin in item.get("desktop", {}).get("evidence", [])}
        matched_pins = set()
        for row in comparison:
            item = routes[row["key"]]
            item.setdefault("comparison", []).append(row)
            if row["type"] == "route":
                require(row["key"] not in keys, "Duplicate route")
                keys.add(row["key"])
                status = "paired" if "desktop" in item else "missing"
                if "reference" not in item:
                    status = "added"
                require(status == row["status"], f"Stale route {row['key']}")
            if row["type"] == "facet":
                facet = row["facet"]
                facets.add((row["key"], facet))
                for model, side in (("reference", "before"), ("desktop", "after")):
                    value = item.get(model, {}).get(facet)
                    require(row.get(side, []) == ([value] if value else []), f"Stale facet {row}")
            if row["type"] == "evidence":
                require(row["status"] == "current", row)
                matched_pins.add((row["key"], row["source"]))
        expected_facets = {(key, facet) for key, item in routes.items()
                           for facet in ("surface", "gesture", "input", "target", "guard", "choice", "result", "recovery")
                           if any(facet in item.get(side, {}) for side in ("reference", "desktop"))}
        require(facets == expected_facets, "Incomplete facet comparison")
        require(matched_pins == expected_pins, "Missing or stale evidence comparison")
        require(keys == set(routes), "Incomplete Daedalus comparison")
    controls = desktop()
    link_candidates(catalog, routes)
    link_candidates(traces, routes)
    link_candidates(controls, routes, desktop=True)
    report = dict(revision=revision, groups=groups, templates=len(views),
                  review=list(routes.values()), markup=catalog, trace=traces, desktop=controls)
    out = ROOT / "build/refspec-review"
    out.mkdir(parents=True, exist_ok=True)
    raw = json.dumps(report, ensure_ascii=False, separators=(",", ":"))
    (out / "inventory.json").write_text(raw)
    (out / "index.html").write_text(TEMPLATE.read_text().replace("/*INVENTORY*/", raw.replace("<", r"\u003c")))
    print(f"{len(views)} templates, {len(catalog)} markup sites, {len(traces)} trace candidates, "
          f"{len(report['desktop'])} desktop sites")
    print(dict(collections.Counter(row["review"] for row in routes.values())))
    print(out / "index.html")


if __name__ == "__main__":
    main()
