#!/usr/bin/env python3
"""Quartet's manual as a PDF: README.md without its parts for developers, printed by headless Chrome / Chromium.

    tools/manual.py --check                           the menu, the settings, the envelopes and the version are the app's
    tools/manual.py --out build/Quartet-Manual.pdf    the same, then the PDF (make manual)

With --shots (make test's build/shots) the pictures are this version's own pages. The PDF needs markdown-it-py
(pip install markdown-it-py) and Chrome or Chromium ($CHROME, else found); --shots needs Pillow."""
import argparse
import glob
import html
import os
import re
import shutil
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SHOT = {"front": "2-four", "edit": "3-deep", "sounds": "6-sounds", "scenes": "18-morph", "macros": "8-macros"}

CSS = """
@page { size: A4; margin: 17mm 17mm 19mm;
        @bottom-center { content: "Quartet " var(--v) "   \\B7   " counter(page); font: 8.5pt sans-serif; color: #777; } }
html { font: 10.3pt/1.5 "DejaVu Sans", "Liberation Sans", Arial, sans-serif; color: #1c1c1c; }
body { margin: 0; }
h1 { font-size: 24pt; line-height: 1.2; margin: 0 0 4px; }
h2 { font-size: 15.5pt; border-bottom: 2px solid #d9232e; padding-bottom: 3px; margin: 26px 0 10px; }
h1, h2 { break-after: avoid; }
p, li { orphans: 3; widows: 3; }
a { color: #a3161f; text-decoration: none; }
code { font: 9pt "DejaVu Sans Mono", monospace; background: #eeeeea; padding: 0 3px; border-radius: 2px; }
table { border-collapse: collapse; width: 100%; margin: 8px 0 14px; font-size: 9.2pt; }
th, td { border: 1px solid #d3d4ce; padding: 3.5px 7px; vertical-align: top; text-align: left; }
th { background: #2a2a2a; color: #fff; }
td:first-child { width: 20%; }
tr { break-inside: avoid; }
thead { display: table-header-group; }
img { display: block; width: 62%; margin: 10px auto 14px; border-radius: 4px; break-inside: avoid; }
blockquote { margin: 12px 0; padding: 2px 12px; border-left: 4px solid #d9232e; background: #f5f4ef; }
.version { color: #666; margin: 0 0 18px; }
"""


def die(msg):
    sys.exit("manual: " + msg)


def read(*path):
    with open(os.path.join(ROOT, *path), encoding="utf-8") as f:
        return f.read()


def strings(src, start):
    """the strings of a C table, from its name to its end"""
    m = re.search(re.escape(start) + r".*?\{(.*?)\};", src, re.S)
    return re.findall(r'"([^"]+)"', m.group(1)) if m else die(f"no {start} in the source")


def manual():
    """README.md for players: no 'To release' and no 'Building'"""
    text = read("README.md")
    text, n = re.subn(r"(?ms)^To release: .*?(?=^## )", "", text)
    text, m = re.subn(r"(?ms)^## Building\n.*\Z", "", text)
    text, k = re.subn(r"(?m)^This guide is also a PDF.*\n\n", "", text)
    if (n, m, k) != (1, 1, 1):
        die("README.md's parts that aren't for the PDF (This guide is also a PDF, To release, ## Building) weren't found")
    return text


def check(text):
    flat = re.sub(r"\s+", " ", text)
    app, par = read("src", "app.c"), read("src", "params.c")
    menu = re.search(r"\| MENU \| (.*?) \|", text) or die("no MENU in the controls")
    want = ", ".join(strings(app, "menu_name[NMENU]")).lower().replace("drone / synth", "drone or synth")
    if menu.group(1) != want:
        die(f"the menu is '{want}' in the app, the manual says '{menu.group(1)}'")
    for what, names in (("filter", strings(par, "FILTER[8]")), ("envelope", strings(par, "how[NPLAY]")),
                        ("glide's time", strings(read("src", "scenes.c"), "time_name[NTIME]")[-1:])):
        for n in names:
            if not re.search(r"(?<![A-Z])" + re.escape(n) + r"(?![A-Z])", flat, re.I if n == "DRONE" else 0):
                die(f"the {what} {n} isn't in the manual")
    for p in re.findall(r"!\[[^\]]*\]\(([^)]+)\)", text):
        if not os.path.exists(os.path.join(ROOT, p)) or os.path.basename(p)[:-4] not in SHOT:
            die(f"{p} isn't there, or isn't one of make test's pages")
    print("manual: the menu, the filters and the envelopes are the app's")


def find_chrome():
    cands = [os.environ.get("CHROME")] + [shutil.which(n) for n in
                                          ("google-chrome", "google-chrome-stable", "chromium", "chromium-browser")]
    cands += sorted(glob.glob("/opt/pw-browsers/chromium-*/chrome-linux*/chrome"))
    return next((c for c in cands if c and os.path.exists(c)), None)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--check", action="store_true", help="only the check, no PDF")
    ap.add_argument("--shots", help="make test's pictures, to use in place of docs/")
    ap.add_argument("--out", default=os.path.join(ROOT, "build", "Quartet-Manual.pdf"))
    a = ap.parse_args()
    text = manual()
    check(text)
    if a.check:
        return
    from markdown_it import MarkdownIt
    chrome = find_chrome() or die("no Chrome or Chromium found (set CHROME)")
    version = html.escape(re.search(r'#define QUARTET_VERSION "([^"]+)"', read("src", "update.h")).group(1))
    body = MarkdownIt("commonmark", {"html": False}).enable("table").render(text)
    body = body.replace("</h1>", f'</h1>\n<p class="version">The manual, for version {version}</p>', 1)
    page = (f'<!DOCTYPE html><html lang="en"><head><meta charset="utf-8"><title>Quartet {version}: the manual</title>'
            f'<style>:root {{ --v: "{version}"; }}{CSS}</style></head><body>{body}</body></html>')
    out = os.path.abspath(a.out)
    os.makedirs(os.path.dirname(out), exist_ok=True)
    if os.path.exists(out):
        os.remove(out)
    with tempfile.TemporaryDirectory() as work:
        shutil.copytree(os.path.join(ROOT, "docs"), os.path.join(work, "docs"))
        if a.shots:
            from PIL import Image
            for doc, shot in SHOT.items():
                Image.open(os.path.join(a.shots, shot + ".ppm")).save(os.path.join(work, "docs", doc + ".png"))
        with open(os.path.join(work, "manual.html"), "w", encoding="utf-8") as f:
            f.write(page)
        r = subprocess.run([chrome, "--headless", "--no-sandbox", "--disable-gpu", "--no-pdf-header-footer",
                            f"--print-to-pdf={out}", "file://" + os.path.join(work, "manual.html")],
                           capture_output=True, text=True, timeout=180)
    if r.returncode or not os.path.exists(out) or os.path.getsize(out) < 10000:
        die(f"printing failed ({r.returncode}):\n{r.stderr[-2000:]}")
    print(f"manual: {out} ({os.path.getsize(out) // 1024} KB)")


if __name__ == "__main__":
    main()
