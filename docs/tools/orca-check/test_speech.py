"""Tests for the Orca speech driver and checker.

Run with: python3 -B -m unittest discover -s docs/tools/orca-check
"""

import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

import speech

PHASES = [
    ("12:00:00.000000", "connection-error"),
    ("12:00:10.000000", "progress"),
    ("12:00:12.000000", "gate-search"),
    ("12:00:30.000000", "selection"),
    ("12:00:40.000000", "preview"),
    ("12:00:50.000000", "note-open-error"),
    ("12:01:00.000000", "search-error"),
    ("12:01:10.000000", "end"),
]

# Each status text spoken once, early in its own phase.
ON_TIME = [
    ("12:00:01.000000", speech.CONNECTION_ERROR),
    ("12:00:10.500000", "Working…"),
    ("12:00:40.500000", "Loading note preview…"),
    ("12:00:41.000000", speech.NOTE_ERROR),
    ("12:00:51.000000", speech.NOTE_ERROR),
    ("12:01:01.000000", "Some note contents could not be loaded."),
]


def phases():
    return {name: (start, PHASES[i + 1][0] if i + 1 < len(PHASES) else "99") for i, (start, name) in enumerate(PHASES)}


def verdicts(lines):
    results = speech.check_status("", sorted(lines), phases())
    return {name: verdict for name, verdict, _ in results}


def without(text):
    return [line for line in ON_TIME if line[1] != text]


class StatusSpeechTest(unittest.TestCase):
    def test_speech_in_each_phase_passes(self):
        self.assertEqual(set(verdicts(ON_TIME).values()), {"pass"})

    def test_late_speech_within_the_bound_passes(self):
        # JOPL-0143 runs: Orca spoke Working… up to 2.8 seconds after the next phase started.
        lines = without("Working…") + [("12:00:14.800000", "Working…")]
        self.assertEqual(verdicts(lines)["status-progress"], "pass")

    def test_late_speech_after_the_bound_fails(self):
        late = f"12:00:{12 + speech.LATE_SPEECH_SECONDS + 0.1:09.6f}"
        lines = without("Working…") + [(late, "Working…")]
        self.assertEqual(verdicts(lines)["status-progress"], "fail")

    def test_two_occurrences_fail_when_the_second_is_late(self):
        lines = ON_TIME + [("12:00:12.500000", "Working…")]
        self.assertEqual(verdicts(lines)["status-progress"], "fail")

    def test_two_occurrences_in_the_phase_fail(self):
        lines = ON_TIME + [("12:00:11.000000", "Working…")]
        self.assertEqual(verdicts(lines)["status-progress"], "fail")

    def test_speech_before_the_phase_does_not_count(self):
        lines = without("Working…") + [("12:00:09.000000", "Working…")]
        self.assertEqual(verdicts(lines)["status-progress"], "fail")

    def test_text_of_the_next_phase_belongs_to_that_phase(self):
        # The preview and the opened note speak the same HTTP 500 message.
        result = verdicts(ON_TIME)
        self.assertEqual(result["status-preview-error"], "pass")
        self.assertEqual(result["status-note-open-error"], "pass")

    def test_late_search_error_after_end_passes(self):
        error = "Some note contents could not be loaded."
        lines = without(error) + [("12:01:12.000000", error)]
        self.assertEqual(verdicts(lines)["status-error"], "pass")


class ReceivedRolesTest(unittest.TestCase):
    def test_orca_46_event_format(self):
        log = "object:announcement for [status bar: 'Working…']  in Joplin Folio"
        self.assertEqual(speech.received(log, "Working…"), ["status bar"])

    def test_orca_49_event_format_with_address(self):
        # Orca 49.7 debug log, JOPL-0153 run.
        log = "object:announcement for [status bar: 'Loading note contents…' (0x75df2e3c3900)]  in Joplin Folio"
        self.assertEqual(speech.received(log, "Loading note contents…"), ["status bar"])


class SearchSelectionTest(unittest.TestCase):
    first = "Gate a release, FOSS Dev › Procedures, 2 of 3"
    middle = "Release gates, FOSS Dev, 3 of 3"

    def test_exact_sequence_passes(self):
        lines = [
            ("12:00:31.000000", self.first),
            ("12:00:32.000000", self.middle),
            ("12:00:33.000000", self.first),
        ]
        self.assertEqual(speech.check_selection(lines, phases())[0][1], "pass")

    def test_missing_middle_fails(self):
        lines = [("12:00:31.000000", self.first), ("12:00:33.000000", self.first)]
        self.assertEqual(speech.check_selection(lines, phases())[0][1], "fail")

    def test_driver_stops_at_missing_middle(self):
        with tempfile.TemporaryDirectory() as tmp:
            log_path = Path(tmp) / "orca-debug.log"
            log_path.write_text(f"12:00:29.000000 - SPEECH OUTPUT: '{self.middle}'\n", encoding="utf-8")
            spoken = iter([self.first, None])

            def send_key(command, check):
                text = next(spoken)
                if text is not None:
                    with log_path.open("a", encoding="utf-8") as log:
                        log.write(f"12:00:31.000000 - SPEECH OUTPUT: '{text}'\n")

            with patch.object(speech.subprocess, "run", side_effect=send_key) as run, patch("builtins.print"):
                with self.assertRaisesRegex(SystemExit, r"step 2 \(Down\).*Release gates"):
                    speech.drive_selection(log_path, timeout=0.1)
            self.assertEqual([call.args[0] for call in run.call_args_list], [["xte", "key Down"], ["xte", "key Down"]])


if __name__ == "__main__":
    unittest.main()
