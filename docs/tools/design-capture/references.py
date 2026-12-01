"""Render tracked design references beside a native capture matrix."""

import os
from pathlib import Path
import subprocess
import sys
import tempfile

DESIGN = Path(__file__).resolve().parents[2] / "design"

STATIC = {
    "shelf-light": "Library.png",
    "shelf-dark": "Library dark.png",
    "bravo": "Notebook hierarchy.png",
    "reader": "Notebook.png",
}

SEARCH = """
const queryField = document.querySelector('#query');
queryField.value = 'gate';
queryField.dispatchEvent(new Event('input'));
queryField.focus();
"""
SEARCH_PREVIEW = SEARCH + "document.querySelector('[data-id=video]').click();"

INTERACTIVE = [
    ("sidebar-bravo", "Sidebar mockup.html", 1240, ""),
    ("sidebar-procedures", "Sidebar mockup.html", 1240, "document.querySelector('.lists [data-book=proc]').click();"),
    ("search-wide", "Search mockup.html", 1240, SEARCH),
    ("search-720", "Search mockup.html", 720, SEARCH),
    ("search-narrow-results", "Search mockup.html", 540, SEARCH),
    ("search-narrow-preview", "Search mockup.html", 540, SEARCH_PREVIEW),
]


def render(output):
    if not (output / "native-states.tsv").is_file() or output.is_relative_to(DESIGN.parents[1]):
        raise SystemExit("Pass the matrix directory outside the checkout.")
    reference = output / "reference"
    reference.mkdir()
    with tempfile.TemporaryDirectory() as temporary, (reference / "states.tsv").open("w") as metadata:
        private = Path(temporary)
        profile = private / "firefox"
        profile.mkdir()
        (profile / "user.js").write_text(
            'user_pref("layout.css.devPixelsPerPx", "1.0");\n'
            'user_pref("layout.css.prefers-color-scheme.content-override", 1);\n'
            'user_pref("network.manage-offline-status", false);\n'
            'user_pref("browser.offline", true);\n',
            encoding="utf-8",
        )
        env = {
            "PATH": os.environ["PATH"], "HOME": temporary, "XDG_RUNTIME_DIR": temporary,
            "LANG": "C.UTF-8", "TZ": "UTC", "MOZ_NO_REMOTE": "1",
        }
        subprocess.run(["firefox", "--version"], env=env, check=True)
        print("image\tsource\tviewport_px\tscale\tframing", file=metadata)
        for label, source in STATIC.items():
            subprocess.run(
                ["convert", str(DESIGN / source), "-crop", "1240x812+0+28", "+repage", str(reference / f"{label}.png")],
                check=True,
            )
            print(f"{label}.png\t{source}\t1240x812\t1\t28 px title bar removed", file=metadata)

        for label, source, width, script in INTERACTIVE:
            html = (DESIGN / source).read_text(encoding="utf-8")
            target = private / f"{label}.html"
            script = f"<script>{script}</script>"
            target.write_text(html.replace("</html>", f"{script}</html>"), encoding="utf-8")
            subprocess.run(
                ["firefox", "--headless", "--profile", str(profile), "--screenshot",
                 str(reference / f"{label}.png"), "--window-size", f"{width},812", target.as_uri()],
                env=env,
                check=True,
            )
            print(f"{label}.png\t{source}\t{width}x812\t1\tpage viewport", file=metadata)


if __name__ == "__main__":
    if len(sys.argv) != 2:
        raise SystemExit(f"Usage: {sys.argv[0]} NATIVE_MATRIX_DIRECTORY")
    render(Path(sys.argv[1]).resolve())
