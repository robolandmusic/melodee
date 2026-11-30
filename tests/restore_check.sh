#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# Part of a fork of Melodee: free software under the GNU General Public License, version 3 only (see LICENSE).
#
# Builds tests/restore_check.c from stock v1.6.1 and from this tree, and tries both on a made-up backup.
#   tests/restore_check.sh STOCK      STOCK: the commit of stock v1.6.1, already fetched
# Needs git, cc, x86_64-w64-mingw32-gcc and Python with tools/requirements-build.txt. Each tree makes its own tables,
# which must be the same. Everything goes to checker/: the
# Windows programs (win/), the made-up backup and both reports. Every check runs; the last line says how many failed.
# A real backup is private: it is checked on its owner's PC only, with the Windows programs, and never uploaded.
set -euo pipefail
stock=$1
root=$PWD
out=$root/checker
fails=0
bad() { echo "FAIL: $1"; fails=$((fails + 1)); }

rm -rf "$out"
mkdir -p "$out/win"

flags="-O1 -ffp-contract=off -w -Ibuild/gen -Ifirmware/src"
win="x86_64-w64-mingw32-gcc $flags -mno-ms-bitfields -static -Wl,--stack,16777216 -Itests/win32"
for t in stock fork; do
    commit=HEAD
    [ $t = fork ] || commit=$stock
    dir=build/check-$t
    git worktree add --force --detach "$dir" "$commit" > /dev/null
    # The host build's copies of four project slots: room for all 32, in these two copies of the sources alone.
    # The firmware has no such copies, and nothing else may change.
    sed -i -e 's/^project_store_t proj_slot\[4\];/project_store_t proj_slot[32];/' \
        -e 's/^static uint8_t proj_bank_slot\[4\]\[/static uint8_t proj_bank_slot[32][/' "$dir/firmware/src/project.c"
    [ "$(git -C "$dir" diff --numstat -- firmware | awk '{print $1, $2, $3}')" = "2 2 firmware/src/project.c" ] ||
        { echo "$t: project.c's host arrays are not as expected"; exit 1; }
    cp tests/restore_check.c "$dir/tests/"
    mkdir -p "$dir/tests/win32/sys"
    cp tests/win32/sys/wait.h "$dir/tests/win32/sys/"
    (cd "$dir"
     python3 -c "import sys; sys.path.insert(0, 'tools'); import build; build.generate()" > /dev/null
     python3 tools/gen_909_tables.py build/gen/x0x_drum_tables.h > /dev/null
     test -f build/gen/melodee_tables.h
     cc $flags -o "$out/$t" tests/restore_check.c -lm
     cc $flags -g -fno-omit-frame-pointer -fsanitize=address -o "$out/$t-asan" tests/restore_check.c -lm
     $win -o "$out/win/$t.exe" tests/restore_check.c -lm -lwinpthread)
done

diff -rq build/check-stock/build/gen build/check-fork/build/gen && echo "the generated tables are the same" ||
    bad "stock and the fork generate different tables"

cd "$out"
export ASAN_OPTIONS=detect_leaks=0             # (the objects read are kept to the end)
./stock --demo demo.bin
./stock-asan --demo demo-asan.bin || bad "stock: the made-up backup, with the address sanitizer"
for b in stock fork stock-asan fork-asan; do
    mkdir -p "out-$b"
    echo "== $b"
    ./$b demo.bin "out-$b" > "$b.txt" 2> "$b.err" || bad "$b: restore"
    for n in 0 1 2; do
        ./$b demo.bin "out-$b" audio $n >> "$b.txt" 2>> "$b.err" || bad "$b: audio $n"
    done
    cat "$b.txt"
    head -n 40 "$b.err"
done

for t in stock fork; do
    diff "$t.txt" "$t-asan.txt" || bad "$t: another result with the address sanitizer"
    grep -q '^= restore check: 5 of 5 objects restored, 2 of 2 projects loaded, the backup in memory intact: ok$' "$t.txt" ||
        bad "$t: not everything was restored"
    grep -q '^= 1 user presets$' "$t.txt" || bad "$t: not one user preset"
    [ "$(grep -c '^= audio [012], .*, playing)$' "$t.txt")" = 3 ] || bad "$t: not every state played"
    if grep -E '\(peak 0,|NOT |CHANGED|CANNOT|DAMAGED' "$t.txt"; then bad "$t: the lines above"; fi
done
echo "== lines that must be the same in stock and in the fork"
diff <(grep '^=' stock.txt) <(grep '^=' fork.txt) && echo "they are: $(grep -c '^=' fork.txt)" || bad "stock and fork differ"
echo "== the drums: a retired kit becomes SID KIT, a SID kit stays as it is (its preset renumbered)"
grep '^- project1 track 4: DRUM preset 0 KIT 4$' stock.txt || bad "stock: project 1"
grep '^- project1 track 4: DRUM preset 0 KIT 6$' fork.txt || bad "fork: project 1"
grep '^- project2 track 4: DRUM preset 2 KIT 6$' stock.txt || bad "stock: project 2"
grep '^- project2 track 4: DRUM preset 0 KIT 6$' fork.txt || bad "fork: project 2"
grep '^- user preset 1: DRUM KIT 4$' stock.txt || bad "stock: user preset 1"
grep '^- user preset 1: DRUM KIT 6$' fork.txt || bad "fork: user preset 1"
echo "== a damaged backup is refused"
python3 -c "d = bytearray(open('demo.bin', 'rb').read()); d[120] ^= 1; open('bad.bin', 'wb').write(d)"
if ./fork bad.bin out-fork; then bad "a damaged backup is accepted"; fi
(cd win && sha256sum fork.exe stock.exe | tee SHA256SUMS)
echo "restore checker: $fails check(s) failed"
[ $fails = 0 ]
