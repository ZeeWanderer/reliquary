"""Default tool contract, modern stdio and isolated publishing. No real catalogues or devices."""
from contextlib import contextmanager, closing
import base64
import hashlib
import json
import os
from pathlib import Path
import sqlite3
import subprocess
import sys
import tempfile
import time
import zipfile

from stdio import fixtures, modules, rpc

VERSION = "io.modelcontextprotocol/protocolVersion"
CAPS = "io.modelcontextprotocol/clientCapabilities"
META = {VERSION: "2026-07-28", CAPS: {}}


@contextmanager
def client(binary, *args, **env):
    with subprocess.Popen([binary, *args], text=True, env=dict(os.environ, **env),
                          stdin=subprocess.PIPE, stdout=subprocess.PIPE) as p:
        try:
            assert rpc(p, "server/discover", _meta={VERSION: "future"})["error"]["code"] == -32022
            assert rpc(p, "tools/list", _meta={VERSION: META[VERSION]})["error"]["code"] == -32602
            listing = rpc(p, "tools/list", _meta=META)["result"]
            assert listing["resultType"] == "complete" and listing["ttlMs"] == 0
            tools = {t["name"]: t for t in listing["tools"]}
            for tool in tools.values():
                props = tool["inputSchema"]["properties"]
                assert "offset" not in props and "page" not in props and "output" in props
            info = rpc(p, "server/discover", _meta=META)["result"]
            assert META[VERSION] in info["supportedVersions"] and info["cacheScope"] == "private"
            assert rpc(p, "tools/list")['error']['code'] == -32002
            assert rpc(p, "initialize", protocolVersion="2025-11-25")["result"]["protocolVersion"] == "2025-11-25"
            rpc(p, "notifications/initialized")
            assert "resultType" not in rpc(p, "ping")["result"]
            assert rpc(p, "ping", _meta=META)["result"]["resultType"] == "complete"
            assert rpc(p, "tools/call", name="not_a_tool", _meta=META)["error"]["code"] == -32602
            assert rpc(p, "tools/list", _meta={CAPS: {}})["error"]["code"] == -32602
            yield p, tools
            allowed = {"Core", "Sql", "Gui", "DBus"} if Path(binary).name=="library-mcp" else {"Core"}
            assert set(modules(p)) <= allowed, modules(p)
        finally:
            p.stdin.close()
            assert p.wait(timeout=5) == 0


def call(p, name, *, text=False, fail=False, **args):
    if not text:
        args["output"] = "json"
    reply = rpc(p, "tools/call", name=name, arguments=args, _meta=META)
    result = reply["result"]
    assert result["resultType"] == "complete"
    assert bool(result.get("isError")) == fail, (name, result)
    actual = result["content"][0]["text"]
    if text or fail:
        assert actual and not actual.startswith("{") and "structuredContent" not in result, result
        return actual
    assert json.loads(actual) == result["structuredContent"]
    return result["structuredContent"]


def cancel_publication(p, lock, tool, apply):
    # Hold a real publication lock. The reader must be able to cancel an
    # active call and a queued call while the application thread is waiting.
    lock.write_text(f"{os.getpid()}\n{Path('/proc/self/exe').resolve().name}\n")
    try:
        for n in [1,2]:
            print(json.dumps(dict(jsonrpc="2.0",id=n,method="tools/call",
                                  params=dict(name=tool,arguments=apply,_meta=META))),file=p.stdin,flush=True)
        time.sleep(.08)
        for n in [1,2]:
            rpc(p,"notifications/cancelled",requestId=n)
        time.sleep(.08)
    finally:
        lock.unlink()
    assert rpc(p,"ping",_meta=META)["result"]["resultType"]=="complete"


def book(path):
    with zipfile.ZipFile(path, "w") as f:
        f.writestr("mimetype", "application/epub+zip")
        f.writestr("META-INF/container.xml", '<container><rootfiles><rootfile full-path="book.opf"/></rootfiles></container>')
        f.writestr("book.opf", """<package xmlns="http://www.idpf.org/2007/opf" version="2.0">
          <metadata xmlns:dc="http://purl.org/dc/elements/1.1/">
          <dc:title>The Glass Archive</dc:title><dc:creator>June West</dc:creator></metadata>
          <manifest><item id="a" href="a.xhtml" media-type="application/xhtml+xml"/></manifest>
          <spine><itemref idref="a"/></spine></package>""")
        f.writestr("a.xhtml", '<html xmlns="http://www.w3.org/1999/xhtml"><head><title>Start</title></head>'
                   '<body><h1>Chapter one</h1><p>Once upon a time.</p></body></html>')


def library(binary, root, inbox):
    with client(binary, root) as (_, tools):
        assert "import_book" not in tools
    env = {"LIBRARY_INTAKE": str(inbox)}
    source = inbox / "one.epub"
    book(source)
    original = source.read_bytes()
    (inbox / "link.epub").symlink_to(source)
    os.mkfifo(inbox / "pipe.epub")
    request = dict(source=source.name,series="Collected Glass",sequence="2.5")
    with client(binary, root, "--read-only", **env) as (p, tools):
        assert "preview_token" not in tools["import_book"]["inputSchema"]["properties"]
        call(p, "import_book", **request, preview_token="a"*64, generation=0, fail=True)
        for path in ["../one.epub", "link.epub", "pipe.epub", str(source)]:
            call(p, "import_book", source=path, fail=True)
        assert "preview_token" not in call(p, "import_book", **request)
    with client(binary, root, **env) as (p, _):
        first = call(p, "search_library", limit=1)
        preview = call(p, "import_book", **request)
        assert preview["embedded_author"] == "June West" and preview["title_source"]=="embedded"
        assert preview["sequence"]=="2.5" and preview["title"]=="The Glass Archive"
        (inbox/"broken.epub").write_bytes(b"not a package")
        (inbox/"invalid.pdf").write_bytes(b"not a document")
        for source_name in ("broken.epub","invalid.pdf","missing.epub","unsupported.txt"):
            call(p, "import_book", source=source_name,fail=True)
        apply = dict(request, generation=preview["generation"], preview_token=preview["preview_token"])
        source.write_bytes(original+b"x")
        call(p, "import_book", **apply, fail=True)
        source.write_bytes(original)
        call(p, "import_book", **dict(apply, title="Other"), fail=True)
        cancel_publication(p,root/".publish.lock","import_book",apply)
        with closing(sqlite3.connect(root/"catalog.sqlite")) as db:
            assert not db.execute("SELECT 1 FROM import_receipt").fetchone()
        assert not list(root.glob(".import-*"))
        created = call(p, "import_book", **apply)
        (inbox/"duplicate.epub").write_bytes(original)
        duplicate = call(p,"import_book",source="duplicate.epub")
        assert "preview_token" not in duplicate and duplicate["same_content"][0]["file_id"]==created["file_id"]
        assert created["outcome"] == "imported" and source.read_bytes() == original
        call(p, "search_library", limit=1, cursor=first["cursor"], fail=True)
    with client(binary, root, **env) as (p, _):
        assert call(p, "import_book", **apply)["file_id"] == created["file_id"]
        for q in ["West archive", "archive glass", "Glas Archive", created["edition_id"], created["file_id"]]:
            assert "The Glass Archive" in call(p, "search_library", query=q, text=True)
        args = dict(work_id=created["work_id"], include_progress=True)
        details = call(p, "inspect_book", **args)
        assert details["reading_file"]["file_id"] == created["file_id"], details
        assert details["series"]=="Collected Glass" and details["sequence"]=="2.5"
        assert details["reading_progress"]["state"] == "no saved position", details
        call(p, "inspect_book", **args, file_id="unrelated", fail=True)
        with closing(sqlite3.connect(root/"catalog.sqlite")) as db:
            db.executemany("INSERT INTO progress(file_id,source,locator,observed_at) VALUES (?,?,?,?)",
                           [(created["file_id"], "library", "invalid", "2025-03-01T00:00:00Z"),
                            (created["file_id"], "viewer", "text-v2:1:0:0:0:1:Chapter", "2025-02-01T00:00:00Z")])
            db.commit()
        before = (root/"catalog.sqlite").read_bytes()
        progress = call(p, "inspect_book", **args)["reading_progress"]
        assert progress["state"]=="verified" and progress["source"]=="viewer" and "fallback" in progress, progress
        assert before == (root/"catalog.sqlite").read_bytes()
        assert progress["section"]==1 and progress["sections"]==1 and progress["heading"]
        with closing(sqlite3.connect(root/"catalog.sqlite")) as db:
            db.execute("DELETE FROM progress WHERE source='viewer'")
            db.commit()
            assert call(p,"inspect_book",**args)["reading_progress"]["state"]=="unresolved mark"
            db.execute("UPDATE progress SET locator='epubcfi(/6/2!/4/4/1:1)'")
            db.commit()
        cfi=call(p,"inspect_book",**args)["reading_progress"]
        assert cfi["state"]=="verified", cfi
        # A backup at a different path can have the same library id.
        from shutil import copytree
        restored = copytree(root,root.parent/"restored")
        with client(binary,restored) as (other,_):
            assert call(other,"inspect_book",**args)["reading_progress"]==cfi
            cursor=call(p,"search_library",limit=1)["cursor"]
            call(other,"search_library",limit=1,cursor=cursor,fail=True)
        png = base64.b64decode("iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mNk+A8AAQUBAScY42YAAAAASUVORK5CYII=")
        key = hashlib.sha256(png).hexdigest()
        candidate = root/"cache"/"cover-candidates"/key
        candidate.parent.mkdir(parents=True)
        candidate.write_bytes(png)
        assert "Reusable" in call(p, "preview_cover", candidate_sha256=key)["staging"]
        candidate.unlink()
        edit = dict(work_id=created["work_id"], library_id=details["library_id"],
                    expected_revision=details["revision"], patch={"cover":key})
    with client(binary, root) as (p, _):
        preview = call(p,"update_metadata",**edit)
    with client(binary, root) as (p, _):
        edit.update(preview_token=preview["preview_token"],request_id="cache-review")
        saved = call(p,"update_metadata",**edit)
    cache = list(Path(os.environ["XDG_CACHE_HOME"]).glob("library/library/cover-previews/*/*.art"))
    assert len(cache)==1
    cache[0].unlink()
    with client(binary, root) as (p, _):
        assert call(p,"update_metadata",**edit)==saved

    # Replaying an attachment must describe the selected work, even when
    # the incoming file has different embedded metadata or the work changed.
    with client(binary, root, **env) as (p, _):
        request = dict(source="duplicate.epub", edition_id=created["edition_id"], allow_duplicate=True)
        plan = call(p, "import_book", **request)
        request.update(generation=plan["generation"], preview_token=plan["preview_token"])
        attachment = call(p, "import_book", **request)
        assert attachment["series"] == "Collected Glass" and attachment["sequence"] == "2.5"
    with client(binary, root, **env) as (p, _):
        replay = call(p, "import_book", **request)
        assert replay["outcome"]=="already imported"
        for key in ("work_id","edition_id","file_id","revision","title","author","series","sequence","title_source"):
            assert replay.get(key) == attachment[key], key
        change = dict(work_id=replay["work_id"],library_id=replay["library_id"],
                      expected_revision=replay["revision"],patch={"title":"A corrected title"})
        preview = call(p,"update_metadata",**change)
        call(p,"update_metadata",**change,preview_token=preview["preview_token"],request_id="correct-title")
        corrected = call(p,"import_book",**request)
        assert corrected["title"]=="A corrected title" and corrected["revision"]>replay["revision"]
        assert corrected["embedded_title"]=="The Glass Archive"


def fixed_pages(binary, root, inbox):
    # A real two-page PDF with an edition-bound Reader locator.
    data=bytearray(b"%PDF-1.4\n")
    offsets=[]
    for item in (b"/Type/Catalog /Pages 2 0 R", b"/Type/Pages /Count 2 /Kids[3 0 R 4 0 R]",
                 b"/Type/Page /Parent 2 0 R /MediaBox[0 0 100 100]", b"/Type/Page /Parent 2 0 R /MediaBox[0 0 100 100]"):
        offsets.append(len(data))
        data.extend(f"{len(offsets)} 0 obj\n<<".encode()+item+b">>\nendobj\n")
    xref=len(data)
    data.extend(b"xref\n0 5\n0000000000 65535 f \n")
    for offset in offsets:
        data.extend(f"{offset:010d} 00000 n \n".encode())
    data.extend(f"trailer\n<</Size 5 /Root 1 0 R>>\nstartxref\n{xref}\n%%EOF\n".encode())
    (inbox/"sample.pdf").write_bytes(data)
    with client(binary,root,LIBRARY_INTAKE=str(inbox)) as (p,_):
        preview=call(p,"import_book",source="sample.pdf")
        result=call(p,"import_book",source="sample.pdf",preview_token=preview["preview_token"],generation=preview["generation"])
        args=dict(work_id=result["work_id"],include_progress=True)
        with closing(sqlite3.connect(root/"catalog.sqlite")) as db:
            db.execute("INSERT INTO progress(file_id,source,locator,observed_at) VALUES (?,'library',?,'2026-01-10')",
                       (result["file_id"],"page-v1:"+hashlib.sha256(data).hexdigest()+":1"))
            db.commit()
            mark=call(p,"inspect_book",**args)["reading_progress"]
            assert mark["page"]==1 and mark["pages"]==2 and mark["page_fraction"]==0.5, mark
            db.execute("UPDATE progress SET locator='page-v1:other:1' WHERE file_id=?",(result["file_id"],))
            db.commit()
            assert call(p,"inspect_book",**args)["reading_progress"]["state"]=="unresolved mark"
            path=db.execute("SELECT path FROM book_file WHERE id=?",(result["file_id"],)).fetchone()[0]
            (root/path).unlink()
            assert call(p,"inspect_book",**args)["reading_progress"]["state"]=="file unavailable"


def tracker(binary, root):
    entry = sorted((root/"cards").glob("*.json"))[0]
    card = json.loads(entry.read_text())
    card.update(title="The Glass Archive", author="June West", aliases=["Nightshade"], notes="a"*511+"🐱"+"声"*13000)
    entry.write_text(json.dumps(card))
    with client(binary, root) as (p, _):
        for q in ["West archive", "archive glass", "Glas Archive", "nightshade", "archive june"]:
            assert "The Glass Archive" in call(p,"query_cards",text=True,query=q)
        first = call(p,"query_cards",limit=1)
        cursor = first["cursor"]
        call(p,"query_cards",limit=1,kind="series",cursor=cursor,fail=True)
        assert call(p,"query_cards",limit=1,cursor=cursor)["cards"][0]["id"] != first["cards"][0]["id"]
        other = entry.parent/"broken.json"
        other.write_text("invalid")
        record = call(p,"query_cards",ids=[card["id"]],fields=["notes"])
        assert "skipped" not in record
        row = record["cards"][0]
        args = dict(id=row["id"],revision=row["revision"],cursor=row["next"]["notes"])
        section = dict(args, section="notes")
        notes = call(p,"read_card_section",**section)["notes"]
        assert notes.startswith("🐱")
        # Field pagination and the byte budget on a text reply are independent.
        message = ""
        read = section.copy()
        for _ in range(4):
            part = call(p,"read_card_section",text=True,**read)
            assert len(part.encode()) <= 12000
            chunk, more, key = part.partition("\nContinues. Repeat the same read with result_cursor=")
            message += chunk
            if not more:
                break
            read["result_cursor"] = key
        assert "result_cursor" in read and notes in message and not more
        call(p,"read_card_section",fail=True,**read)
        call(p,"read_card_section",text=True,fail=True,**dict(read,result_cursor="stale"))
        call(p,"read_card_section",section="parts",fail=True,**args)
        entry.write_text(json.dumps(dict(card,notes="new")))
        call(p,"read_card_section",section="notes",fail=True,**args)
        other.unlink()
        # Alternating names at the same size and mtime must invalidate a warm search.
        warm=call(p,"query_cards",query="Glass archive")
        assert warm["cards"]
        before=entry.stat()
        old=entry.read_text()
        entry.write_text(old.replace("Glass","Paper"))
        os.utime(entry,ns=(before.st_atime_ns,before.st_mtime_ns))
        assert not call(p,"query_cards",query="Glass archive")["cards"]
        entry.write_text(old)
        target = {"title":"Moon","kind":"novel"}
        plan = call(p,"create_card",card=target)
        create = dict(card=target,request_id=plan["request_id"],apply=True)
        cancel_publication(p,root/".write.lock","create_card",create)
        assert not (root/"cards"/(plan["request_id"]+".json")).exists()
        written = call(p,"create_card",**create)
        assert written["outcome"]=="created"
        path = root/"cards"/(written["id"]+".json")
        original = path.read_bytes()
        edit = dict(id=written["id"], revision=written["revision"], appendNote="Cancelled")
        cancel_publication(p,root/".write.lock","change_cards",dict(changes=[edit],apply=True))
        assert path.read_bytes()==original
        assert call(p,"create_card",card=target,request_id=plan["request_id"],apply=True)["id"]==written["id"]
        call(p,"create_card",card=dict(target,title="Sun"),request_id=plan["request_id"],apply=True,fail=True)
        layout=dict(id=written["id"],revision=written["revision"],parts=[{"id":"42"}])
        preview=call(p,"arrange_parts",**layout)
        call(p,"arrange_parts",apply=True,fail=True,**layout)
        layout.update(preview_token=preview["preview_token"],apply=True)
        call(p,"arrange_parts",fail=True,**dict(layout,parts=[{"id":"43"}]))
        assert call(p,"arrange_parts",**layout)["outcome"]=="saved"


def crosspoint(binary):
    with client(binary, "--read-only") as (p, tools):
        assert not any(tool.startswith("apply_") for tool in tools)
        assert "Desktop" in call(p,"list_profiles",text=True,query="desktop")
        before = call(p,"list_profiles",limit=1)
        assert "offset" not in before and "cursor" in before
        call(p,"list_profiles",query="desktop",limit=1,cursor=before["cursor"],fail=True)
        assert call(p,"list_profiles",limit=1,cursor=before["cursor"])["profiles"][0]["name"]=="Desktop"
        assert "brightness" in call(p,"list_fields",text=True,profile="Desktop",query="brightness")
    with client(binary,"--allow-edits") as (_,tools):
        assert "apply_changes" in tools


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as folder:
        root=Path(folder)
        for key in ("HOME","XDG_CONFIG_HOME","XDG_CACHE_HOME","XDG_DATA_HOME","XDG_STATE_HOME","XDG_RUNTIME_DIR"):
            os.environ[key]=folder
        os.environ.update(QT_QPA_PLATFORM="unavailable",DBUS_SESSION_BUS_ADDRESS="unix:path="+folder+"/missing")
        for key in ("RELIQUARY_MCP_COMPAT","LIBRARY_INTAKE"):
            os.environ.pop(key,None)
        books,cards=fixtures(root,23)
        inbox=root/"inbox"
        inbox.mkdir()
        library(sys.argv[1],books,inbox)
        fixed_pages(sys.argv[1],books,inbox)
        tracker(sys.argv[2],cards)
        crosspoint(sys.argv[3])
