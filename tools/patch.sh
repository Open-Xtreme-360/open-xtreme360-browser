#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Applies our changes to what's in third_party/, each once. A patch's name starts with its folder's.
set -euo pipefail
cd "$(dirname "$0")/.."
for patch in third_party/patches/*.patch; do
	name=${patch##*/}
	folder=third_party/${name%%-*}
	git -C "$folder" apply --reverse --check "$PWD/$patch" 2>/dev/null || git -C "$folder" apply "$PWD/$patch"
done
