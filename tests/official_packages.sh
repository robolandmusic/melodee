#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# Part of a fork of Melodee: free software under the GNU General Public License, version 3 only (see LICENSE).
#
# Downloads the official packages tests/package_compare.py compares with (it checks their SHA-256 itself).
#   tests/official_packages.sh FOLDER
set -euo pipefail
mkdir -p "$1"
for v in 1.6.0 1.6.1; do
    curl -fsSL --retry 3 -o "$1/melodee-$v.fwsc" \
        "https://github.com/keremimo/melodee/releases/download/v$v/melodee-$v.fwsc"
done
