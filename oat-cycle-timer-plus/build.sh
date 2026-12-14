#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Open Agriculture Technology Collective
# SPDX-License-Identifier: Apache-2.0
# Build OAT Tower Controller (both images) and assemble the web-installer payload (merged
# factory bin + manifests) into the OAT site assets, ready to rsync to the site.
#
# Prereq: PlatformIO core only (no Arduino IDE):
#     pipx install platformio        # or: pip install --user platformio
# No host toolchain? Use ./docker-build.sh instead, then re-run this for the
# asset steps (it skips the compile if out/ already holds the bins).
#
# Run from this directory:
#     ./build.sh
set -euo pipefail
cd "$(dirname "$0")"

ASSETS="${OAT_SITE_ASSETS:-out/site-assets}"
VERSION="$(grep -oE 'FW_SEMVER +"[^"]+"' oat_cycle_timer_plus.ino | grep -oE '[0-9]+\.[0-9]+\.[0-9]+' | head -1)"

echo "==> OAT Tower Controller v${VERSION}"
if [ -n "${SKIP_BUILD:-}" ] && compgen -G "out/firmware-*.bin" >/dev/null; then
  echo "    SKIP_BUILD set and out/ has bins — using them as-is"
else
  rm -f out/firmware-*.bin
  pio run                     # builds default_envs; merge_bin.py emits out/firmware-<mcu>.bin
fi

echo "==> Copying merged image + manifests to site assets: ${ASSETS}"
mkdir -p "${ASSETS}"
cp out/firmware-*.bin "${ASSETS}/"
python3 make_manifest.py "${VERSION}" "${ASSETS}"

echo "==> Publishing source downloads (.ino + full project .zip)"
cp oat_cycle_timer_plus.ino timer_page.h "${ASSETS}/"
python3 - "${ASSETS}" <<'PY'
import zipfile, sys, os, glob
dst = sys.argv[1]
src = ["oat_cycle_timer_plus.ino", "timer_page.h", "platformio.ini", "merge_bin.py",
       "make_manifest.py", "build.sh", "docker-build.sh", "README.md"]
# Ship the shared libs too, or the downloaded project can't resolve ../lib.
libs = ["../lib/oat_ods/oat_ods.h", "../lib/oat_ods/oat_measurands.h", "../lib/oat_ods/library.json",
        "../lib/oat_sign/oat_sign.h", "../lib/oat_sign/library.json",
        "../lib/oat_node_core/oat_node_core.h", "../lib/oat_node_core/oat_node_core.cpp", "../lib/oat_node_core/library.json",
        "../lib/oat_control/oat_plug.h", "../lib/oat_control/oat_plug.cpp", "../lib/oat_control/library.json",
        "../lib/oat_ble/oat_ble_scan.h", "../lib/oat_ble/library.json"]
with zipfile.ZipFile(os.path.join(dst, "oat-cycle-timer-plus-firmware.zip"), "w", zipfile.ZIP_DEFLATED) as z:
    for f in src:
        if os.path.exists(f): z.write(f, arcname="oat-cycle-timer-plus/" + f)
    for f in libs:
        if os.path.exists(f): z.write(f, arcname="lib/" + f.split("lib/", 1)[1])
    for f in ["../LICENSE", "../NOTICE"] + sorted(glob.glob("../LICENSES/*")):
        if os.path.exists(f): z.write(f, arcname=os.path.relpath(f, ".."))
    if os.path.exists("NOTICE"): z.write("NOTICE", arcname="oat-cycle-timer-plus/NOTICE")
print("  project zip: sketch + shared libs")
PY

echo "==> Done. Payload in ${ASSETS}:"
ls -la "${ASSETS}"
echo "Flash out/firmware-<mcu>.bin at offset 0 (esptool or ESP Web Tools)."
