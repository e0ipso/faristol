"""Read-only loopback fixture for the tracked search mockup."""

import json
import sys
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import parse_qs, urlsplit

TOKEN = "folio-capture"
ATTACHMENTS = Path(__file__).resolve().parents[3] / "tests" / "data" / "attachments"

# The same resources and IDs that src/Sample.js links (JOPL-0126).
RESOURCES = {
    item["id"]: dict(
        item, size=(ATTACHMENTS / item["filename"]).stat().st_size,
        created_time=1716897780000, updated_time=1716897780000,
        encryption_applied=0, encryption_blob_encrypted=0,
    )
    for item in json.loads((ATTACHMENTS / "attachments.json").read_text(encoding="utf-8"))
}
IMAGE, VIDEO, PDF, DOCUMENT = (
    next(key for key, item in RESOURCES.items() if item["mime"] == mime)
    for mime in ("image/png", "video/webm", "application/pdf", "application/vnd.oasis.opendocument.text")
)

FOLDERS = [
    dict(id="work", parent_id="", title="Work", icon={"emoji": "🦐"}),
    dict(id="bravo", parent_id="work", title="Bravo"),
    dict(id="proc", parent_id="bravo", title="Procedures"),
    dict(id="foss", parent_id="", title="FOSS Dev"),
    dict(id="foss-proc", parent_id="foss", title="Procedures"),
    dict(id="release-gates", parent_id="foss", title="Release gates"),
]

ROWS = [
    ("gate", "proc", "Gate a video", Path(__file__).with_name("gate-a-video.md").read_text(encoding="utf-8").rstrip()),
    ("release", "foss-proc", "Gate a release", "Hold the release until the integration tests pass and a maintainer signs off.\n\nRecord the decision in the release notes."),
    ("checklist", "proc", "Publishing checklist", "Confirm the video gate is active before scheduling the premiere.\n\nCheck playback with a subscriber account."),
    ("smoke", "release-gates", "Smoke tests", "Check the packaged application before publishing a release."),
    ("whiteboard", "work", "Whiteboard photo", f"![Desk layout sketch](:/{IMAGE})\n\nThe sketch from the planning session."),
    ("tour", "work", "Desktop tour recording", f"Watch [desktop-tour.webm](:/{VIDEO}) before changing the panel layout."),
    ("warranty", "work", "Warranty papers", f"Keep these together:\n\n- [warranty.pdf](:/{PDF})\n- [inventory.odt](:/{DOCUMENT})"),
]

NOTES = {
    note_id: dict(
        id=note_id, parent_id=parent, title=title, body=body,
        updated_time=1716897780000 - i * 86400000, markup_language=1,
        encryption_applied=0, is_locked=0, is_todo=0, deleted_time=0, share_id="",
    )
    for i, (note_id, parent, title, body) in enumerate(ROWS)
}


class CaptureFixture(BaseHTTPRequestHandler):
    def do_GET(self):
        parts = urlsplit(self.path)
        if parts.path == "/ping":
            self.send_response(200)
            self.end_headers()
            self.wfile.write(b"JoplinClipperServer")
            return
        if parse_qs(parts.query).get("token") != [TOKEN]:
            self.send_error(403)
            return
        if parts.path == "/folders":
            data = dict(items=FOLDERS, has_more=False)
        elif parts.path == "/notes":
            data = dict(items=list(NOTES.values()), has_more=False)
        elif parts.path.startswith("/notes/") and parts.path[7:] in NOTES:
            data = NOTES[parts.path[7:]]
        elif parts.path.startswith("/resources/"):
            self.send_resource(parts.path[11:].split("/"), parse_qs(parts.query).get("fields", [""])[0])
            return
        else:
            self.send_error(404)
            return
        self.send_response(200)
        self.send_header("Content-Type", "application/json")
        self.end_headers()
        self.wfile.write(json.dumps(data).encode("utf-8"))

    def send_resource(self, parts, fields):
        """Serve resource metadata, or the file bytes for /resources/<id>/file."""
        resource = RESOURCES.get(parts[0])
        if resource is None or parts[1:] not in ([], ["file"]):
            self.send_error(404)
            return
        if parts[1:] == ["file"]:
            data, kind = (ATTACHMENTS / resource["filename"]).read_bytes(), resource["mime"]
        else:
            names = [name for name in fields.split(",") if name] or list(resource)
            data, kind = json.dumps({name: resource.get(name) for name in names}).encode("utf-8"), "application/json"
        self.send_response(200)
        self.send_header("Content-Type", kind)
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def log_message(self, fmt, *args):
        # Log the endpoint without its credentials.
        print(self.command, urlsplit(self.path).path, file=sys.stderr, flush=True)


if __name__ == "__main__":
    with ThreadingHTTPServer(("127.0.0.1", 0), CaptureFixture) as server:
        print(server.server_port, flush=True)
        server.serve_forever()
