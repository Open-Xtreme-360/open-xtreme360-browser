#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Builds the browser for this PC and runs its tests.
set -euo pipefail
cd "$(dirname "$0")/.."
cmake -S . -B build-host -DCMAKE_BUILD_TYPE=Debug >/dev/null
cmake --build build-host -j --target test_browser
ctest --test-dir build-host --output-on-failure -j
