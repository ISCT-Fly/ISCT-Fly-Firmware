#!/usr/bin/env python3
"""Put a firmware build where the web test bench looks for "the latest firmware".

    python tools/export_web_firmware.py [firmware.bin] [out_dir]

defaults: .pio/build/stlink/firmware.bin -> docs/firmware/
Writes out_dir/firmware.bin (raw image for 0x08000000, DFU suffix removed) and
out_dir/manifest.json, which the page reads to show the version and to verify the download.
The CI workflow (.github/workflows/pages.yml) runs this on every push to master; run it by hand
to try the page's "flash latest" button locally (docs/firmware/ is not committed).
"""
import datetime
import hashlib
import json
import pathlib
import re
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent


def git(*args):
    try:
        return subprocess.check_output(["git", *args], cwd=ROOT, stderr=subprocess.DEVNULL).decode().strip()
    except Exception:
        return ""


def main():
    src = pathlib.Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT / ".pio/build/stlink/firmware.bin"
    out = pathlib.Path(sys.argv[2]) if len(sys.argv) > 2 else ROOT / "docs/firmware"
    data = src.read_bytes()
    if len(data) > 16 and data[-8:-5] == b"UFD" and data[-5] == 16:
        data = data[:-16]  # DFU suffix added by the dfu environment

    app_h = (ROOT / "include/app.h").read_text()
    version = re.search(r'#define FW_VERSION\s+"([^"]+)"', app_h).group(1)
    name = re.search(r'#define FW_NAME\s+"([^"]+)"', app_h).group(1)

    # same rule as build_info.py, and the binary must really carry it
    sha = git("rev-parse", "--short=7", "HEAD") or "unknown"
    if sha != "unknown" and git("status", "--porcelain", "--untracked-files=no"):
        sha += "+"
    if sha.encode() + b"\0" not in data:
        sys.exit(f"{src} does not contain the commit id {sha!r}: rebuild it from this checkout first")

    out.mkdir(parents=True, exist_ok=True)
    (out / "firmware.bin").write_bytes(data)
    manifest = {
        "name": name,
        "version": version,
        "git": sha,
        "date": datetime.datetime.now(datetime.timezone.utc).replace(microsecond=0).isoformat(),
        "board": "FlapFC 30x30",
        "mcu": "STM32F446RET6",
        "file": "firmware.bin",
        "size": len(data),
        "sha256": hashlib.sha256(data).hexdigest(),
    }
    (out / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n")
    print(f"{out}/firmware.bin  v{version}  {sha}  {len(data)} bytes")


if __name__ == "__main__":
    main()
