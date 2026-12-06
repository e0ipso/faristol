"""Check the speech in an Orca debug log against Faristol's screen-reader criteria.

Drives the search selection keys using live Orca speech and checks the recorded
speech and phases after the session.
"""

import re
import subprocess
import sys
import time
from datetime import datetime
from pathlib import Path

SPEECH = re.compile(r"^(\d\d:\d\d:\d\d\.\d{6}) - SPEECH OUTPUT: '(.*)'(?: \{.*)?$")

# The fixture refuses the wrong token and fails the body of Publishing checklist with HTTP 500.
CONNECTION_ERROR = "Joplin rejected the request. Check the authorization token and try again."
NOTE_ERROR = "Joplin returned HTTP 500. Check Joplin and try again."

# Orca can speak a status message after the script starts the next phase when the machine is busy.
# A status check also counts its text up to this many seconds after its phase ends (JOPL-0152).
LATE_SPEECH_SECONDS = 5.0

# Each fixture string the user must hear once while it is shown, as (check, phase, text).
STATUS_TEXT = [
    ("connection-error", "connection-error", CONNECTION_ERROR),
    ("progress", "progress", "Working…"),
    ("loading", "preview", "Loading note preview…"),
    ("preview-error", "preview", NOTE_ERROR),
    ("note-open-error", "note-open-error", NOTE_ERROR),
    ("error", "search-error", "Some note contents could not be loaded."),
]

# Down, Down, Up from the first of the three "gate" results.
SELECTION = [
    ("Gate a release", "FOSS Dev › Procedures", "2 of 3"),
    ("Release gates", "FOSS Dev", "3 of 3"),
    ("Gate a release", "FOSS Dev › Procedures", "2 of 3"),
]


def normalize(text):
    return " ".join(text.split())


def wait_for_speech(log, expected, timeout):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        offset = log.tell()
        line = log.readline()
        if not line.endswith("\n"):
            log.seek(offset)
            time.sleep(0.05)
            continue
        match = SPEECH.match(line)
        if match and normalize(match[2]) == expected:
            return match[1]
    return None


def drive_selection(log_path, timeout=10):
    with log_path.open(encoding="utf-8", errors="replace") as log:
        for step, (key, parts) in enumerate(zip(("Down", "Down", "Up"), SELECTION, strict=True), start=1):
            expected = ", ".join(parts)
            log.seek(0, 2)
            print(f"{datetime.now():%H:%M:%S.%f} - Search selection step {step}: sending {key}", flush=True)
            subprocess.run(["xte", f"key {key}"], check=True)
            spoken_at = wait_for_speech(log, expected, timeout)
            if spoken_at is None:
                sys.exit(f"Search selection step {step} ({key}): Orca did not speak {expected!r} within {timeout}s.")
            print(f"{spoken_at} - Search selection step {step}: Orca spoke {expected}", flush=True)


def read_speech(log_text):
    speech = []
    for line in log_text.splitlines():
        match = SPEECH.match(line)
        if match:
            speech.append((match[1], normalize(match[2])))
    return speech


def read_phases(path):
    rows = [line.split("\t") for line in path.read_text(encoding="utf-8").splitlines() if line]
    return {name: (start, rows[i + 1][0] if i + 1 < len(rows) else "99") for i, (start, name) in enumerate(rows)}


def seconds(time):
    hours, minutes, rest = time.split(":")
    return int(hours) * 3600 + int(minutes) * 60 + float(rest)


def spoken(speech, phases, phase):
    start, end = phases[phase]
    return [text for time, text in speech if start <= time < end]


def spoken_status(speech, phases, phase, text):
    """Return the lines with text spoken in phase or up to LATE_SPEECH_SECONDS after it.

    A line in a later phase whose own status check expects the same text belongs to that phase.
    """
    start, end = phases[phase]
    # The last phase runs until the session stops, so it has no late speech.
    late_end = None if end == "99" else seconds(end) + LATE_SPEECH_SECONDS
    claimed = [phases[other] for _, other, other_text in STATUS_TEXT if other != phase and other_text == text and other in phases]
    heard = []
    for time, line in speech:
        if text not in line or time < start:
            continue
        if time < end:
            heard.append(line)
        elif late_end is not None and seconds(time) < late_end and not any(s <= time < e for s, e in claimed):
            heard.append(line)
    return heard


def received(log_text, text):
    """Return the roles Orca reported for objects called text, in order of first report."""
    # Orca 49 and later add the object's address after the name: [status bar: 'Working…' (0x5d2e)].
    roles = re.findall(r"\[([a-z ]+): '" + re.escape(text) + r"'(?: \(0x[0-9a-f]+\))?\]", log_text)
    return list(dict.fromkeys(roles))


def check_status(log_text, speech, phases):
    results = []
    for name, phase, text in STATUS_TEXT:
        heard = spoken_status(speech, phases, phase, text)
        verdict = "pass" if len(heard) == 1 else "fail"
        roles = received(log_text, text)
        seen = f"Orca received events for it as: {', '.join(roles)}" if roles else "Orca received no event for it"
        results.append((f"status-{name}", verdict, f"{text} spoken {len(heard)} times; {seen}"))
    return results


def check_selection(speech, phases):
    heard = [line for line in spoken(speech, phases, "selection") if re.search(r", \d+ of \d+$", line)]
    expected = [", ".join(parts) for parts in SELECTION]
    verdict = "pass" if heard == expected else "fail"
    return [("search-selection", verdict, " | ".join(heard) or "nothing spoken")]


def check_headings(output, speech, phases):
    """Record what Orca+Z, H and Shift+H speak. The PRD does not require heading navigation, so it never fails."""
    headings = {row.split("\t")[2] for row in (output / "headings.tsv").read_text(encoding="utf-8").splitlines() if row}
    heard = spoken(speech, phases, "headings")
    reached = sorted({line for line in heard if line in headings or line.removesuffix(" heading") in headings})
    detail = (
        f"not required by the PRD; reached {len(reached)} headings; "
        f"headings on screen: {', '.join(sorted(headings))}; H and Shift+H spoke: {' | '.join(heard) or 'nothing'}"
    )
    flat = spoken(speech, phases, "flat-review")
    # Orca 49 and later speak the structural navigation mode for each Orca+Z (JOPL-0153).
    mode = [*spoken(speech, phases, "structural-mode"), *spoken(speech, phases, "structural-off")]
    return [
        ("structural-mode", "info", " | ".join(mode) or "nothing spoken"),
        ("heading-navigation", "not-required", detail),
        ("flat-review", "info", " | ".join(flat) or "nothing spoken"),
    ]


def main(argv):
    if len(argv) == 3 and argv[1] == "drive-selection":
        drive_selection(Path(argv[2]))
        return 0
    if len(argv) != 2:
        sys.exit(f"Usage: {argv[0]} OUTPUT_DIRECTORY")
    output = Path(argv[1])
    log_text = (output / "orca-debug.log").read_text(encoding="utf-8", errors="replace")
    speech = read_speech(log_text)
    phases = read_phases(output / "phases.tsv")
    with open(output / "speech.tsv", "w", encoding="utf-8") as file:
        for time, text in speech:
            file.write(f"{time}\t{text}\n")
    results = check_status(log_text, speech, phases) + check_selection(speech, phases) + check_headings(output, speech, phases)
    with open(output / "results.tsv", "w", encoding="utf-8") as file:
        file.write("check\tverdict\tevidence\n")
        for row in results:
            file.write("\t".join(row) + "\n")
            print("\t".join(row))
    return 1 if any(verdict == "fail" for _, verdict, _ in results) else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
