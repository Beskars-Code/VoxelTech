"""Draws the dither UI concept boards into Saved/Concepts/Dither/out/.

    python -I Tools/concepts/dither/render.py [--only 1_hud] [--blocktool <exe>] [--refresh]

Item icons and the player's picture come from blocktool (kept in Saved/Concepts/Dither/, made
again with --refresh), the backdrops from Saved/Screenshots/Cinematic/ and the minimap from
Saved/WorldView/Current/. A local server hands them, this folder and definitions/ to a headless
Edge (or Chrome), which draws the boards and sends the PNGs back. No window opens.
"""
import argparse
import http.server
import json
import pathlib
import re
import shutil
import subprocess
import sys
import tempfile
import threading
import urllib.parse

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parents[2]
ASSETS = ROOT / "Saved" / "Concepts" / "Dither"
OUT = ASSETS / "out"
BROWSERS = [
    r"C:\Program Files (x86)\Microsoft\Edge\Application\msedge.exe",
    r"C:\Program Files\Microsoft\Edge\Application\msedge.exe",
    r"C:\Program Files\Google\Chrome\Application\chrome.exe",
]


def run_blocktool(exe, words):
    command = [exe] if exe else ["cargo", "run", "-q", "--release", "--manifest-path", str(ROOT / "crates" / "Cargo.toml"), "-p", "blocktool", "--"]
    subprocess.run(command + ["--definitions", str(ROOT / "definitions")] + words, cwd=ROOT, check=True)


def prepare(exe, refresh):
    items = json.loads((HERE / "items.json").read_text(encoding="utf-8"))
    steps = [
        (ASSETS / "icons", ["item-icons", *items]),
        (ASSETS / "all_icons", ["item-icons"]),
        (ASSETS / "player", ["preview", "voxeltech:player"]),
    ]
    for folder, words in steps:
        if refresh or not folder.exists():
            shutil.rmtree(folder, ignore_errors=True)
            run_blocktool(exe, words + ["--out", str(folder)])


def serve(routes):
    """Serves each URL prefix from its folder, and saves what the page PUTs under out/."""

    class Handler(http.server.SimpleHTTPRequestHandler):
        def translate_path(self, path):
            path = urllib.parse.unquote(urllib.parse.urlsplit(path).path).lstrip("/")
            for prefix, folder in routes:
                if path.startswith(prefix):
                    target = (folder / path[len(prefix):]).resolve()
                    if target.is_relative_to(folder.resolve()):
                        return str(target)
            return str(HERE / "missing")

        def do_PUT(self):
            name = pathlib.PurePosixPath(urllib.parse.urlsplit(self.path).path).name
            OUT.mkdir(parents=True, exist_ok=True)
            (OUT / name).write_bytes(self.rfile.read(int(self.headers["Content-Length"])))
            self.send_response(204)
            self.end_headers()

        def log_message(self, *args):
            pass

    server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    return server


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--only", help="draw only the boards whose name starts with this (1_hud, 2_inventory, ...)")
    parser.add_argument("--blocktool", help="a built blocktool.exe, instead of cargo run")
    parser.add_argument("--refresh", action="store_true", help="render the item icons and the player again")
    parser.add_argument("--cinematic", type=pathlib.Path, default=ROOT / "Saved" / "Screenshots" / "Cinematic")
    parser.add_argument("--worldview", type=pathlib.Path, default=ROOT / "Saved" / "WorldView" / "Current")
    args = parser.parse_args()

    browser = next((path for path in BROWSERS if pathlib.Path(path).exists()), None)
    if not browser:
        sys.exit("No Edge or Chrome found.")
    prepare(args.blocktool, args.refresh)
    if not args.only:
        shutil.rmtree(OUT, ignore_errors=True)
    server = serve([("definitions/", ROOT / "definitions"), ("assets/", ASSETS), ("cinematic/", args.cinematic), ("worldview/", args.worldview), ("", HERE)])
    url = f"http://127.0.0.1:{server.server_address[1]}/page.html" + (f"?only={args.only}" if args.only else "")
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as profile:
        dom = subprocess.run(
            [browser, "--headless=new", "--disable-gpu", "--no-first-run", f"--user-data-dir={profile}", "--virtual-time-budget=180000", "--dump-dom", url],
            capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=600,
        ).stdout
    server.shutdown()
    title = re.search(r"<title>(.*?)</title>", dom)
    if not title or title.group(1) != "done":
        log = OUT / "log.txt"
        sys.exit(log.read_text(encoding="utf-8") if log.exists() else "The page did not finish.")
    for file in sorted(OUT.iterdir()):
        print(file.relative_to(ROOT))


main()
