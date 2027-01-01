#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Builds the plug-in as it's published, into dist/: its program, the licenses and plugin.json, which lists them.
set -euo pipefail
cd "$(dirname "$0")/.."
CACHE="${XTREME360_CACHE:-$HOME/.cache/xtreme360}"
VERSION=$(sed -n 's/^project(xtreme360-browser VERSION \([0-9.]*\) .*/\1/p' CMakeLists.txt)
DEV="${DEV:-OFF}" tools/build.sh
rm -rf dist
mkdir dist
cp build-xbox/browser.xex assets/{cover,background}.png dist/
{
	cat THIRD_PARTY_NOTICES.md
	for license in "Xtreme360 Browser:LICENSE" "litehtml:third_party/litehtml/LICENSE" "Gumbo:third_party/litehtml/src/gumbo/LICENSE" \
		"curl:third_party/curl-xenon/COPYING" "Mbed TLS:third_party/mbedtls-xenon/LICENSE" "xsdk:third_party/xsdk/LICENSE" \
		"Dear ImGui:third_party/imgui-xenon/LICENSE.txt" "Noto Sans:assets/OFL.txt"; do
		printf '\n\n======== %s ========\n\n' "${license%%:*}"
		cat "${license#*:}"
	done
	printf '\n\n======== newlib ========\n\n'
	cat "$CACHE"/work/src/newlib-*/COPYING.NEWLIB
} > dist/LICENSES.txt
python3 - "$VERSION" <<'PY'
import hashlib, json, pathlib, sys
about = json.loads(pathlib.Path("plugin.json").read_text().replace("@VERSION@", sys.argv[1]))
about["files"] = [{"name": f.name, "size": f.stat().st_size, "sha256": hashlib.sha256(f.read_bytes()).hexdigest()}
	for f in sorted(pathlib.Path("dist").iterdir())]
pathlib.Path("dist/plugin.json").write_text(json.dumps(about, ensure_ascii=False, indent="\t") + "\n")
PY
cat dist/plugin.json
