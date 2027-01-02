"""Opt-in measurements of local MCP reads on disposable catalogues, from the repository root."""
import argparse
from contextlib import closing
import json
from pathlib import Path
import sqlite3
from statistics import median
from tempfile import TemporaryDirectory
from time import perf_counter
import uuid

from stdio import fixtures, rpc, session


def exercise(root, count, measure):
    library, tracker = fixtures(root, count)
    author = "Zoë West"
    title = "The Glass Archive"
    card_id = str(uuid.UUID(int=count))
    card_path = tracker / "cards" / (card_id + ".json")
    card_path.write_text(json.dumps(dict(json.loads(card_path.read_text()), title=title,
                                         author=author, aliases=["Стеклянный архив"])))
    work = str(count-1)
    with closing(sqlite3.connect(library/"catalog.sqlite")) as db:
        db.execute("UPDATE work SET title=?,author=? WHERE id=?", (title, author, work))
        db.commit()

    for name, directory, tool, exact in (
            ("library",library,"search_library",dict(query=work)),
            ("tracker",tracker,"query_cards",dict(ids=[card_id]))):
        with session([Path("bin") / (name+"-mcp"), "--read-only", directory]) as process:
            rpc(process,"initialize",protocolVersion="2025-11-25")
            rpc(process,"notifications/initialized")
            listing = rpc(process,"tools/list")["result"]["tools"]
            print(name,count,"discovery",measure(json.dumps(listing,separators=(",",":"))))
            def read(**args):
                started = perf_counter()
                reply = rpc(process,"tools/call",name=tool,arguments=args)["result"]
                assert not reply.get("isError"), reply
                return reply["content"][0]["text"], (perf_counter()-started)*1000

            for label, args in (("exact",exact), ("mixed",dict(query="West archive"))):
                text, cold = read(**args)
                assert title in text, text
                samples = [read(**args)[1] for _ in range(5)]
                print(label, "first %.1f ms, warm median %.1f ms, max %.1f ms" %
                      (cold,median(samples),max(samples)))
            for query in ["Zoe glass","Archive glass","Glas archive","Стеклянный архив"]:
                if query.startswith("С") and name=="library":
                    continue
                assert title in read(query=query)[0], query
            assert title not in read(query="orbit nebula")[0]
            for args in (exact, {"limit":5}, {"query":"archive"}):
                text, _ = read(**args)
                machine, _ = read(**args,output="json")
                print("text",measure(text),"JSON text",measure(machine))


if __name__=="__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("counts",nargs="*",type=int,default=[100,10000])
    parser.add_argument("--tokens", action="store_true",help="Use tiktoken o200k_base in place of UTF-8 byte counts")
    options=parser.parse_args()
    measure=lambda text: len(text.encode())
    if options.tokens:
        import tiktoken
        encoding=tiktoken.get_encoding("o200k_base")
        measure=lambda text: len(encoding.encode_ordinary(text))
    for count in options.counts:
        with TemporaryDirectory(dir="build") as home:
            exercise(Path(home).absolute(),count,measure)
