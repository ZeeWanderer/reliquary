"""Move pinned Refspec excerpts without changing what the review verifies."""

import functools
import hashlib
import re
from pathlib import Path


def relocate(model, root):
    @functools.lru_cache(None)
    def lines(path):
        return (root / path).read_bytes().replace(b"\r\n", b"\n").split(b"\n")

    @functools.lru_cache(None)
    def moved(path, first, last, pin):
        data = lines(path)
        length = int(last) - int(first) + 1

        def matches(start):
            excerpt = b"\n".join(data[start:start + length])
            return hashlib.sha256(excerpt).hexdigest()[:16] == pin

        if 1 <= int(first) <= int(last) <= len(data) and matches(int(first) - 1):
            return f"{path}#L{first}-L{last}@{pin}"
        if length < 1:
            raise ValueError(f"Invalid range in {path}#L{first}-L{last}")
        hits = [i for i in range(len(data) - length + 1) if matches(i)]
        if len(hits) != 1:
            raise ValueError(f"Review {path}#L{first}-L{last}@{pin} manually ({len(hits)} matches)")
        return f"{path}#L{hits[0] + 1}-L{hits[0] + length}@{pin}"

    return re.sub(r"(apps/refspec/(?:src|tests)/[\w.-]+)#L(\d+)-L(\d+)@([0-9a-f]{16})",
                  lambda match: moved(*match.groups()), model)


if __name__ == "__main__":
    root = Path(__file__).resolve().parents[2]
    # Resolve all excerpts before changing any route file.
    updates = {}
    for path in sorted((root / "architecture/refspec/routes").glob("*.daedalus")):
        before = path.read_text()
        after = relocate(before, root)
        if before != after:
            updates[path] = after
    for path, text in updates.items():
        path.write_text(text)
