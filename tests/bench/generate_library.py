"""Write a disposable, very large Joplin sync folder for the large library benchmark (JOPL-0207).

The same seed and scale always give the same bytes. The full scale is 100,000 notes in 5,000
notebooks up to 8 levels deep, 2 GB of Markdown with note sizes up to 5 MB, 20,000 resources,
tags, and some encrypted notes, encrypted notebooks and conflict copies. --scale makes a smaller
library with the same shape; the largest note stays 5 MB.

The output directory must be new or empty. The script writes only inside it:
    <output>/sync           the File system sync target that Faristol opens
    <output>/manifest.json  the counts, the queries and the IDs that the benchmark uses, among
                        them a resource that no note links

    python3 tests/bench/generate_library.py --scale 0.2 "$(mktemp -d)/library"
"""

import argparse
import hashlib
import json
import random
import struct
import sys
import zlib
from datetime import datetime, timedelta, timezone
from pathlib import Path

FULL_NOTES = 100_000
FULL_NOTEBOOKS = 5_000
FULL_BYTES = 2_000_000_000
FULL_RESOURCES = 20_000
FULL_TAGS = 500
MAX_DEPTH = 8
LARGEST_NOTE = 5 * 1024 * 1024
SMALLEST_NOTE = 64
# Share of notes that are encrypted, and share that are conflict copies.
ENCRYPTED_SHARE = 0.01
CONFLICT_SHARE = 0.005
# Share of the notes that the largest notebook holds. It has no sub-notebooks.
LARGEST_NOTEBOOK_SHARE = 0.02
EPOCH = datetime(2020, 1, 1, tzinfo=timezone.utc)

# Words for titles and bodies. QUERIES are among the most common, so every query has many hits.
WORDS = (
    "meeting project invoice recipe garden travel budget lighthouse harbour orchard library "
    "kitchen window market river bridge station letter summer winter autumn spring morning "
    "evening coffee bread butter lemon pepper ginger tomato cabin forest mountain valley "
    "island village museum concert ticket passport luggage review release planning backlog "
    "design sketch notebook pencil paper folder archive report summary agenda minutes action "
    "follow decision question answer reminder schedule calendar weekly monthly quarterly "
    "the and of to in for with on at from by about into over after before under between"
).split()
QUERIES = ["meeting", "invoice", "recipe", "travel", "lighthouse"]

# A 1 x 1 PNG: the blob of every generated resource. Built with zlib so the CRCs are right.
def _png_chunk(kind, data):
    return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))


PNG = (b"\x89PNG\r\n\x1a\n"
       + _png_chunk(b"IHDR", struct.pack(">IIBBBBB", 1, 1, 8, 6, 0, 0, 0))
       + _png_chunk(b"IDAT", zlib.compress(b"\x00\xff\xff\xff\xff"))
       + _png_chunk(b"IEND", b""))

NOTE_DEFAULTS = (
    ("is_conflict", "0"), ("latitude", "0.00000000"), ("longitude", "0.00000000"),
    ("altitude", "0.0000"), ("author", ""), ("source_url", ""), ("is_todo", "0"),
    ("todo_due", "0"), ("todo_completed", "0"), ("source", "joplin-desktop"),
    ("source_application", "net.cozic.joplin-desktop"), ("application_data", ""),
    ("order", "0"), ("user_created_time", ""), ("user_updated_time", ""),
    ("encryption_cipher_text", ""), ("encryption_applied", "0"), ("markup_language", "1"),
    ("is_shared", "0"), ("share_id", ""), ("conflict_original_id", ""), ("master_key_id", ""),
    ("user_data", ""), ("deleted_time", "0"),
)


def joplin_time(seconds):
    return (EPOCH + timedelta(seconds=seconds)).strftime("%Y-%m-%dT%H:%M:%S.000Z")


def item_id(rng):
    return "%032x" % rng.getrandbits(128)


def serialize(title, body, props):
    """An item file as Joplin's BaseItem.serialize writes it, with no final newline."""
    lines = []
    if title is not None:
        lines += [title, ""]
    if body:
        lines += [body, ""]
    lines += ["%s: %s" % (key, value) for key, value in props]
    return "\n".join(lines).encode("utf-8")


def scaled(full, scale, minimum=1):
    return max(minimum, round(full * scale))


class Library:
    def __init__(self, seed, scale):
        self.rng = random.Random(seed)
        self.seed = seed
        self.scale = scale
        self.notes = scaled(FULL_NOTES, scale, 10)
        self.notebooks = min(scaled(FULL_NOTEBOOKS, scale, 2), self.notes)
        self.total_bytes = max(scaled(FULL_BYTES, scale), LARGEST_NOTE + self.notes * SMALLEST_NOTE)
        self.resources = scaled(FULL_RESOURCES, scale)
        self.tags = scaled(FULL_TAGS, scale)
        self.paragraphs = [self.paragraph() for _ in range(2048)]

    def words(self, count):
        return " ".join(self.rng.choice(WORDS) for _ in range(count))

    def paragraph(self):
        kind = self.rng.random()
        if kind < 0.1:
            return "## " + self.words(4).capitalize()
        if kind < 0.25:
            return "\n".join("- " + self.words(self.rng.randint(3, 9)) for _ in range(self.rng.randint(2, 6)))
        if kind < 0.3:
            return "```\n" + "\n".join(self.words(5) for _ in range(3)) + "\n```"
        return self.words(self.rng.randint(20, 120)).capitalize() + "."

    def body(self, size, links):
        """Markdown of exactly `size` UTF-8 bytes (every word is ASCII)."""
        parts = ["# " + self.words(3).capitalize()]
        parts += ["![image](:/%s)" % link for link in links]
        length = sum(len(part) + 2 for part in parts)
        while length < size:
            part = self.paragraphs[self.rng.randrange(len(self.paragraphs))]
            parts.append(part)
            length += len(part) + 2
        return "\n\n".join(parts)[:size].rstrip() or "x"

    def note_sizes(self):
        """A long tail of sizes that adds up to total_bytes, with one note of exactly 5 MB."""
        raw = [self.rng.paretovariate(1.2) for _ in range(self.notes - 1)]
        budget = self.total_bytes - LARGEST_NOTE
        sizes = raw
        for _ in range(8):
            factor = budget / sum(sizes)
            sizes = [min(LARGEST_NOTE, max(SMALLEST_NOTE, int(size * factor))) for size in sizes]
        # Spread the rounding error over the smaller notes, so the total is exact.
        error = budget - sum(sizes)
        index = 0
        while error:
            step = 1 if error > 0 else -1
            if SMALLEST_NOTE <= sizes[index] + step <= LARGEST_NOTE - 1:
                sizes[index] += step
                error -= step
            index = (index + 1) % len(sizes)
        return [LARGEST_NOTE] + sizes

    def notebook_tree(self):
        """(id, parent_id, depth) rows; each notebook's parent is an earlier, shallower one."""
        rows = []
        for index in range(self.notebooks):
            candidates = [row for row in rows[-200:] if row[2] < MAX_DEPTH]
            if index == 0 or self.rng.random() < 0.15 or not candidates:
                rows.append((item_id(self.rng), "", 1))
            else:
                parent = self.rng.choice(candidates)
                rows.append((item_id(self.rng), parent[0], parent[2] + 1))
        # One chain reaches the maximum depth.
        for depth in range(2, min(MAX_DEPTH, self.notebooks) + 1):
            row = rows[depth - 1]
            rows[depth - 1] = (row[0], rows[depth - 2][0], depth)
        return rows

    def write(self, output):
        sync = output / "sync"
        for directory in (sync, sync / ".sync", sync / "locks", sync / "temp", sync / ".resource"):
            directory.mkdir()
        (sync / ".sync" / "version.txt").write_bytes(b"3")
        (sync / "info.json").write_bytes(json.dumps(
            {"version": 3, "e2ee": {"value": False, "updatedTime": 0}, "appMinVersion": "3.7.0"},
            sort_keys=True).encode())

        books = self.notebook_tree()
        parents = {row[1] for row in books}
        leaves = [row for row in books if row[0] not in parents]
        largest_book = leaves[len(leaves) // 2]
        encrypted_books = {row[0] for row in self.rng.sample(leaves, max(1, len(leaves) // 200))}
        encrypted_books.discard(largest_book[0])
        for number, (book_id, parent, depth) in enumerate(books):
            created = joplin_time(number)
            props = [("id", book_id), ("created_time", created), ("updated_time", created),
                     ("user_created_time", created), ("user_updated_time", created),
                     ("encryption_cipher_text", ""), ("encryption_applied", "0"), ("parent_id", parent),
                     ("is_shared", "0"), ("share_id", ""), ("master_key_id", ""), ("icon", ""),
                     ("user_data", ""), ("deleted_time", "0"), ("type_", "2")]
            if book_id in encrypted_books:
                self.write_encrypted(sync, book_id, parent, created, 2)
            else:
                (sync / (book_id + ".md")).write_bytes(serialize("Shelf %d · depth %d" % (number, depth), "", props))

        resource_ids = [item_id(self.rng) for _ in range(self.resources)]
        for number, resource in enumerate(resource_ids):
            created = joplin_time(number)
            props = [("id", resource), ("mime", "image/png"), ("filename", ""), ("created_time", created),
                     ("updated_time", created), ("user_created_time", created), ("user_updated_time", created),
                     ("file_extension", "png"), ("encryption_cipher_text", ""), ("encryption_applied", "0"),
                     ("encryption_blob_encrypted", "0"), ("size", str(len(PNG))), ("is_shared", "0"),
                     ("share_id", ""), ("master_key_id", ""), ("user_data", ""), ("blob_updated_time", created),
                     ("ocr_text", ""), ("ocr_details", ""), ("ocr_status", "0"), ("ocr_error", ""), ("type_", "4")]
            (sync / (resource + ".md")).write_bytes(serialize("image-%d.png" % number, "", props))
            (sync / ".resource" / resource).write_bytes(PNG)

        open_books = [row[0] for row in leaves if row[0] not in encrypted_books and row != largest_book]
        in_largest = max(1, int(self.notes * LARGEST_NOTEBOOK_SHARE))
        sizes = self.note_sizes()
        note_ids = []
        linked = set()
        largest_note = None
        bytes_written = 0
        for number, size in enumerate(sizes):
            note = item_id(self.rng)
            parent = largest_book[0] if number < in_largest else self.rng.choice(open_books)
            if number == 0:
                largest_note = {"id": note, "parent_id": parent, "bytes": size}
            # Notes that are not the newest stay in time order, newest last.
            updated = joplin_time(10_000_000 + number * 60)
            kind = self.rng.random()
            if number and kind < ENCRYPTED_SHARE:
                self.write_encrypted(sync, note, parent, updated, 1)
                continue
            links = [self.rng.choice(resource_ids) for _ in range(self.rng.randint(1, 3))] if self.rng.random() < 0.2 else []
            title = self.words(self.rng.randint(2, 6)).capitalize()
            body = self.body(size, links)
            linked.update(links)
            conflict = number and kind < ENCRYPTED_SHARE + CONFLICT_SHARE
            props = [("id", note), ("parent_id", parent), ("created_time", updated), ("updated_time", updated)]
            props += [(key, "1" if key == "is_conflict" and conflict else value) for key, value in NOTE_DEFAULTS]
            props.append(("type_", "1"))
            (sync / (note + ".md")).write_bytes(serialize(title, body, props))
            note_ids.append(note)
            bytes_written += len(body)

        tag_ids = [item_id(self.rng) for _ in range(self.tags)]
        for number, tag in enumerate(tag_ids):
            created = joplin_time(number)
            props = [("id", tag), ("created_time", created), ("updated_time", created),
                     ("user_created_time", created), ("user_updated_time", created),
                     ("encryption_cipher_text", ""), ("encryption_applied", "0"), ("is_shared", "0"),
                     ("parent_id", ""), ("user_data", ""), ("type_", "5")]
            (sync / (tag + ".md")).write_bytes(serialize(self.words(1) + "-%d" % number, "", props))
        links = 0
        for number, note in enumerate(note_ids):
            if self.rng.random() >= 0.5:
                continue
            link = item_id(self.rng)
            created = joplin_time(number)
            props = [("id", link), ("note_id", note), ("tag_id", self.rng.choice(tag_ids)),
                     ("created_time", created), ("updated_time", created), ("user_created_time", created),
                     ("user_updated_time", created), ("encryption_cipher_text", ""), ("encryption_applied", "0"),
                     ("is_shared", "0"), ("type_", "6")]
            (sync / (link + ".md")).write_bytes(serialize(None, "", props))
            links += 1

        return {
            "seed": self.seed, "scale": self.scale, "syncFolder": "sync",
            "notes": self.notes, "notebooks": self.notebooks, "maxDepth": max(row[2] for row in books),
            "markdownBytes": bytes_written, "resources": self.resources, "tags": self.tags, "noteTags": links,
            "encryptedNotebooks": len(encrypted_books), "largestNote": largest_note,
            "largestNotebook": {"id": largest_book[0], "notes": in_largest}, "queries": QUERIES,
            "unlinkedResource": next((resource for resource in resource_ids if resource not in linked), None),
        }

    def write_encrypted(self, sync, item, parent, updated, kind):
        cipher = hashlib.sha256(item.encode()).hexdigest() * 8
        props = [("id", item), ("parent_id", parent), ("updated_time", updated), ("deleted_time", "0"),
                 ("encryption_cipher_text", cipher), ("encryption_applied", "1"), ("type_", str(kind))]
        (sync / (item + ".md")).write_bytes(serialize(None, "", props))


def main(argv):
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("output", type=Path, help="a new or empty directory")
    parser.add_argument("--seed", type=int, default=207)
    parser.add_argument("--scale", type=float, default=1.0, help="1.0 is 100,000 notes and 2 GB")
    args = parser.parse_args(argv)
    if not 0 < args.scale <= 1:
        parser.error("--scale must be above 0 and at most 1")
    output = args.output.resolve()
    if output.exists() and (not output.is_dir() or any(output.iterdir())):
        parser.error("%s must be a new or empty directory" % output)
    profiles = [Path.home() / ".config" / name for name in ("joplin-desktop", "joplin", "Joplin")]
    if any(output == profile or profile in output.parents for profile in profiles):
        parser.error("refusing to write inside a Joplin profile: %s" % output)
    output.mkdir(parents=True, exist_ok=True)
    manifest = Library(args.seed, args.scale).write(output)
    (output / "manifest.json").write_text(json.dumps(manifest, indent=2, sort_keys=True) + "\n")
    print(json.dumps({key: manifest[key] for key in ("notes", "notebooks", "markdownBytes", "resources")}))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
