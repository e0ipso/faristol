"""Read-only loopback fixture that makes Faristol show progress, loading and error text.

The /folders reply waits so the connection shows its progress bar. Search returns
results with excerpts, or fails for a dedicated query. Note detail replies wait so
Faristol shows preview and reader loading messages before the body arrives or fails.
"""

import json
import sys
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs, urlsplit

TOKEN = "faristol-orca"
FOLDERS_DELAY = 1.5
BODY_DELAY = 4.0
FAILING_NOTE = "checklist"

FOLDERS = [
    dict(id="work", parent_id="", title="Work"),
    dict(id="bravo", parent_id="work", title="Bravo"),
    dict(id="proc", parent_id="bravo", title="Procedures"),
    dict(id="foss", parent_id="", title="FOSS Dev"),
    dict(id="foss-proc", parent_id="foss", title="Procedures"),
    dict(id="release-gates", parent_id="foss", title="Release gates"),
]

ROWS = [
    ("gate", "proc", "Gate a video", "# Gate a video\n\n## Before recording\n\nCheck the light.\n\n## After recording\n\nUpload the file."),
    ("release", "foss-proc", "Gate a release", "Hold the release until the integration tests pass."),
    ("checklist", "proc", "Publishing checklist", "Confirm the video is ready before the premiere."),
    ("smoke", "release-gates", "Smoke tests", "Check the packaged application before a release."),
]

NOTES = {
    note_id: dict(
        id=note_id, parent_id=parent, title=title, body=body,
        updated_time=1716897780000 - i * 86400000, markup_language=1,
        encryption_applied=0, is_locked=0, is_todo=0, deleted_time=0, share_id="",
    )
    for i, (note_id, parent, title, body) in enumerate(ROWS)
}

# Faristol sends a prefix query for each word typed by check.sh. Intermediate
# queries may reach the fixture while the final query is still being typed.
SEARCH_RESULTS = {
    "gate*": ("gate", "release"),
    "checklist*": ("checklist",),
}


class OrcaFixture(BaseHTTPRequestHandler):
    def handle(self):
        try:
            super().handle()
        except (BrokenPipeError, ConnectionResetError):
            # Faristol can cancel an intermediate search before its reply arrives.
            pass

    def do_GET(self):
        parts = urlsplit(self.path)
        if parts.path == "/ping":
            self.reply(200, b"JoplinClipperServer", "text/plain")
            return
        params = parse_qs(parts.query)
        if params.get("token") != [TOKEN]:
            self.send_error(403)
            return
        if parts.path == "/folders":
            time.sleep(FOLDERS_DELAY)
            data = dict(items=FOLDERS, has_more=False)
        elif parts.path == "/notes":
            data = dict(items=list(NOTES.values()), has_more=False)
        elif parts.path == "/search" and params.get("type") == ["note"]:
            query = params.get("query", [""])[0]
            if query == "unavailable*":
                self.send_error(503)
                return
            data = dict(items=[NOTES[note_id] for note_id in SEARCH_RESULTS.get(query, ())], has_more=False)
        elif parts.path.startswith("/notes/") and parts.path[7:] in NOTES:
            note_id = parts.path[7:]
            time.sleep(BODY_DELAY)
            if note_id == FAILING_NOTE:
                self.send_error(500)
                return
            data = NOTES[note_id]
        else:
            self.send_error(404)
            return
        self.reply(200, json.dumps(data).encode("utf-8"), "application/json")

    def reply(self, status, body, content_type):
        self.send_response(status)
        self.send_header("Content-Type", content_type)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def log_message(self, fmt, *args):
        # Log the endpoint without its credentials.
        print(time.strftime("%H:%M:%S"), self.command, urlsplit(self.path).path, file=sys.stderr, flush=True)


if __name__ == "__main__":
    with ThreadingHTTPServer(("127.0.0.1", 0), OrcaFixture) as server:
        print(server.server_port, flush=True)
        server.serve_forever()
