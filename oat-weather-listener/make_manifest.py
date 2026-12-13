#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Open Agriculture Technology Collective
# SPDX-License-Identifier: Apache-2.0
"""Assemble the ESP Web Tools manifest.json from whatever merged bins exist.

Usage:  python3 make_manifest.py <version> <dest_dir>

Data-driven: it lists one `builds[]` entry per firmware-<mcu>.bin present in
dest_dir, mapping the PlatformIO mcu name to the ESP Web Tools chipFamily. This
sketch builds one board today (classic ESP32); adding a chip = add an env in
platformio.ini, and this picks it up with no edits here.

An update keeps the board's settings (Mark, 2026-12-13, D#1039; this replaced D#248's
"a fresh flash wipes NVS on purpose"). Each image is installed as two parts around the
settings partition (keep_settings_parts). `new_install_prompt_erase` stays TRUE: the
installer offers Erase, unticked, for handing a board on or rescuing a broken flash, and
the site asks the grower to confirm before it wipes anything.
"""
import sys
import os
import json
import glob

FAMILY = {
    "esp32":   "ESP32",
    "esp32s2": "ESP32-S2",
    "esp32s3": "ESP32-S3",
    "esp32c2": "ESP32-C2",
    "esp32c3": "ESP32-C3",
    "esp32c5": "ESP32-C5",
    "esp32c6": "ESP32-C6",
}



def keep_settings_parts(merged):
    """The installer parts for one merged image: everything before the settings (NVS)
    partition, then everything after it, so a flash leaves the board's settings alone and
    an update keeps its Wi-Fi, endpoint and the rest (Mark, 2026-12-13, D#1039). Ticking
    Erase in the installer still wipes the whole board. The merged image stays beside the
    parts for esptool users, who flash it at 0x0 (and so start clean)."""
    import struct
    with open(merged, "rb") as fh:
        b = fh.read()
    nvs = None
    for i in range(0x8000, 0x8000 + 0xC00, 32):           # the partition table
        e = b[i:i + 32]
        if e[:2] != b"\xaa\x50":
            break
        if e[12:28].rstrip(b"\0") == b"nvs":
            nvs = struct.unpack("<II", e[4:12])
    name = os.path.basename(merged)
    if not nvs or len(b) <= nvs[0] + nvs[1]:
        print("  ! %s: no settings partition found: one part, so a flash wipes settings" % name)
        return [{"path": name, "offset": 0}]
    off, size = nvs
    stem, where = name[:-len(".bin")], os.path.dirname(merged)
    with open(os.path.join(where, stem + ".boot.bin"), "wb") as fh:
        fh.write(b[:off])
    with open(os.path.join(where, stem + ".app.bin"), "wb") as fh:
        fh.write(b[off + size:])
    return [{"path": stem + ".boot.bin", "offset": 0},
            {"path": stem + ".app.bin", "offset": off + size}]

def _write(path, obj):
    with open(path, "w") as fh:
        fh.write(json.dumps(obj, indent=2) + "\n")


def main():
    version = sys.argv[1] if len(sys.argv) > 1 else "0.0.0"
    dest = sys.argv[2] if len(sys.argv) > 2 else "."
    common = {
        "name": "OAT Radio Sensor Listener",
        "version": version,
        "funding_url": "https://openagriculturetechnology.com",
        "new_install_prompt_erase": True,
    }
    builds = []
    per_board = []
    # Env name -> chip family. An -fsk (or -fsk-bench) twin is the same board as the env
    # it is named for, so the suffix is stripped before the lookup.
    ENV_FAMILY = {"esp32": "ESP32", "esp32-s3": "ESP32-S3", "esp32-c3": "ESP32-C3", "esp32-c6": "ESP32-C6", "heltec-v2": "ESP32", "heltec-v3": "ESP32-S3", "ibc-v102": "ESP32", "ibc-v102-cc1101": "ESP32", "esp32-cc1101-ecowitt": "ESP32",
                  "esp32-cc1101-5n1": "ESP32", "esp32-cc1101-5n1-bench": "ESP32", "ibc-v102-bench": "ESP32"}

    def base_env(name):
        for suf in ("-fsk-bench", "-fsk"):
            if name.endswith(suf):
                return name[:-len(suf)]
        return name
    for path in sorted(glob.glob(os.path.join(dest, "firmware-*.bin"))):
        if path.endswith((".boot.bin", ".app.bin")):
            continue                                   # the parts keep_settings_parts wrote
        mcu = os.path.basename(path)[len("firmware-"):-len(".bin")]
        fam = ENV_FAMILY.get(base_env(mcu)) or FAMILY.get(mcu)
        if not fam:
            print("  ! no chipFamily mapping for mcu '%s' — skipped" % mcu)
            continue
        build = {"chipFamily": fam, "improv": False,
                 "parts": keep_settings_parts(path)}
        builds.append(build)
        per_board.append((mcu, build))
    # Combined manifest (auto-detect: flashes whichever supported chip is connected).
    # Two boards share each chip family here, so the combined manifest keeps only the
    # devkit builds; the Heltec images, the IBC images and Build 4 (a second classic-ESP32
    # image) are reached by their own per-board buttons.
    _write(os.path.join(dest, "manifest.json"), dict(common, builds=[b for m, b in per_board if not m.startswith(("heltec", "ibc")) and "-fsk" not in m and "-5n1" not in m]))
    print("manifest.json: %d chip families" % len(builds))
    # Per-board manifests (one chip each). The per-board install buttons point here,
    # so a button only ever flashes its own board and errors on a chip mismatch — the
    # "pick your board, we verify it matches" guardrail, not a silent auto-detect.
    for mcu, build in per_board:
        _write(os.path.join(dest, "manifest-%s.json" % mcu), dict(common, builds=[build]))
    print("manifest-<mcu>.json: %d per-board manifests written" % len(per_board))


if __name__ == "__main__":
    main()
