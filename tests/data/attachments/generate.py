"""Regenerate the fixture attachments in this directory.

The PDF and the OpenDocument text are written here byte for byte. The PNG
needs ImageMagick and the WebM needs FFmpeg with libvpx. Run it from any
directory: python3 tests/data/attachments/generate.py
"""

import subprocess
import zipfile
from pathlib import Path

HERE = Path(__file__).resolve().parent


def write_png(path):
    subprocess.run([
        "magick", "-size", "96x64", "xc:#f7f7f2",
        "-fill", "none", "-stroke", "#3daee9", "-strokewidth", "3",
        "-draw", "rectangle 10,10 50,40",
        "-stroke", "#da4453", "-draw", "line 58,50 86,14",
        "-depth", "8", "-strip", "-define", "png:exclude-chunks=date,time", str(path),
    ], check=True)


def write_webm(path):
    subprocess.run([
        "ffmpeg", "-loglevel", "error", "-y",
        "-f", "lavfi", "-i", "testsrc=size=64x36:rate=5:duration=1",
        "-c:v", "libvpx", "-b:v", "40k", "-an",
        "-fflags", "+bitexact", "-flags:v", "+bitexact", "-map_metadata", "-1",
        str(path),
    ], check=True)


def write_pdf(path):
    text = b"BT /F1 18 Tf 24 60 Td (Faristol fixture: warranty) Tj ET"
    objects = [
        b"<< /Type /Catalog /Pages 2 0 R >>",
        b"<< /Type /Pages /Kids [3 0 R] /Count 1 >>",
        b"<< /Type /Page /Parent 2 0 R /MediaBox [0 0 320 120] "
        b"/Resources << /Font << /F1 4 0 R >> >> /Contents 5 0 R >>",
        b"<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>",
        b"<< /Length %d >>\nstream\n%s\nendstream" % (len(text), text),
    ]
    out = bytearray(b"%PDF-1.4\n")
    offsets = []
    for number, body in enumerate(objects, 1):
        offsets.append(len(out))
        out += b"%d 0 obj\n%s\nendobj\n" % (number, body)
    xref = len(out)
    out += b"xref\n0 %d\n0000000000 65535 f \n" % (len(objects) + 1)
    out += b"".join(b"%010d 00000 n \n" % offset for offset in offsets)
    out += b"trailer\n<< /Size %d /Root 1 0 R >>\nstartxref\n%d\n%%%%EOF\n" % (len(objects) + 1, xref)
    path.write_bytes(bytes(out))


def write_odt(path):
    manifest = (
        '<?xml version="1.0" encoding="UTF-8"?>\n'
        '<manifest:manifest xmlns:manifest="urn:oasis:names:tc:opendocument:xmlns:manifest:1.0" manifest:version="1.2">\n'
        ' <manifest:file-entry manifest:full-path="/" manifest:media-type="application/vnd.oasis.opendocument.text"/>\n'
        ' <manifest:file-entry manifest:full-path="content.xml" manifest:media-type="text/xml"/>\n'
        '</manifest:manifest>\n'
    )
    content = (
        '<?xml version="1.0" encoding="UTF-8"?>\n'
        '<office:document-content xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0" '
        'xmlns:text="urn:oasis:names:tc:opendocument:xmlns:text:1.0" office:version="1.2">\n'
        ' <office:body><office:text>\n'
        '  <text:p>Faristol fixture: home inventory.</text:p>\n'
        ' </office:text></office:body>\n'
        '</office:document-content>\n'
    )
    # The mimetype entry comes first and is stored uncompressed, as OpenDocument requires.
    stamp = (2024, 5, 28, 12, 0, 0)
    with zipfile.ZipFile(path, "w") as archive:
        for name, data, method in (
            ("mimetype", "application/vnd.oasis.opendocument.text", zipfile.ZIP_STORED),
            ("META-INF/manifest.xml", manifest, zipfile.ZIP_DEFLATED),
            ("content.xml", content, zipfile.ZIP_DEFLATED),
        ):
            info = zipfile.ZipInfo(name, stamp)
            info.compress_type = method
            archive.writestr(info, data)


if __name__ == "__main__":
    write_png(HERE / "whiteboard.png")
    write_webm(HERE / "desktop-tour.webm")
    write_pdf(HERE / "warranty.pdf")
    write_odt(HERE / "inventory.odt")
