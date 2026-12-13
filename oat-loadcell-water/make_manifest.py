#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Open Agriculture Technology Collective
# SPDX-License-Identifier: Apache-2.0
"""Assemble the ESP Web Tools manifest.json from whatever merged bins exist.

Usage:  python3 make_manifest.py <version> <dest_dir>

Data-driven: it lists one `builds[]` entry per firmware-<mcu>.bin present in
dest_dir, mapping the PlatformIO mcu name to the ESP Web Tools chipFamily. Add a
chip = add an env in platformio.ini; this picks it up with no edits here.

`new_install_prompt_erase` is FALSE on purpose: a reflash must preserve the
node's NVS config (the firmware's stated promise). A clean wipe stays an
advanced, opt-in action — never the default a grower walks into.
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

def main():
    version = sys.argv[1] if len(sys.argv) > 1 else "0.0.0"
    dest = sys.argv[2] if len(sys.argv) > 2 else "."
    builds = []
    for path in sorted(glob.glob(os.path.join(dest, "firmware-*.bin"))):
        if path.endswith((".boot.bin", ".app.bin")):
            continue                                   # the parts keep_settings_parts wrote
        mcu = os.path.basename(path)[len("firmware-"):-len(".bin")]
        fam = FAMILY.get(mcu)
        if not fam:
            print("  ! no chipFamily mapping for mcu '%s' — skipped" % mcu)
            continue
        builds.append({
            "chipFamily": fam,
            "improv": False,
            "parts": keep_settings_parts(path),
        })
    manifest = {
        "name": "OAT Load-Cell Water",
        "version": version,
        "funding_url": "https://openagriculturetechnology.com",
        "new_install_prompt_erase": False,
        "builds": builds,
    }
    out = os.path.join(dest, "manifest.json")
    with open(out, "w") as fh:
        fh.write(json.dumps(manifest, indent=2) + "\n")
    print("manifest.json: %d chip families -> %s" % (len(builds), out))


if __name__ == "__main__":
    main()
