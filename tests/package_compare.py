#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Part of a fork of Melodee: free software under the GNU General Public License, version 3 only (see LICENSE).
"""Compare an update package with the official Melodee packages it may replace or be replaced by.

  package_compare.py PACKAGE.fwsc --identity FM-1_900 --version v1.6.1-rob1 OFFICIAL.fwsc [OFFICIAL.fwsc ...]

PACKAGE and every OFFICIAL are read and validated as the recovery tool does (tools/fm1_recover.py Package: the
headers, every file's CRC, the chip key, the app's header); an OFFICIAL must also be one of the pinned releases
below. "FAIL" lines make the exit status 1, "info" lines do not. It reads files only: nothing is installed.

What matters for an install over USB (firmware/loader/ldr_core.c):
  - sector 0x4000 (the directory and the boot stub) is written only when it differs from the flash, and is the one
    sector without a working rescue while it is written: the same bytes as the installed release mean it is skipped;
  - the body is started only if the marker's length and CRC fit it (docs/BOOT-SAFETY.md);
  - 0x92000..0x92FFF holds the SDK's configuration files;
  - the loader is the package's own ota.bin, and writes the factory data from the package's res.bin: the app must
    expect exactly that data (res_want). The loader also holds firmware/src/usb.c, which 1.6.1 changed, so 1.6.0's
    differs from 1.6.1's. This fork changed none of its sources, so its loader must be that of its base, 1.6.1.
"""
import argparse
import struct
import sys
import zlib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from fm1_install import logical_image  # noqa: E402
from fm1pkg_make import (  # noqa: E402
    APP_CRC_FIXED, APP_SLOT, BODY_MAX, MARK_FORMAT, MARK_MAGIC, MARK_OFF, RES_TYPE, STUB_LEN, crc16, enc, has_stub, sfc,
    stub_version)
from fm1_recover import APP_HI, APP_LO, Package  # noqa: E402

# the releases' .fwsc files as GitHub lists them (2026-11-30)
OFFICIAL = {
    "f51bfc75654129874ea5b7d033335127c7112d7d8a3df056806fef38774eaf44": "1.6.0",
    "8555dc54670a9e39b352e228cf5fb5ecc877fc2b702f19631f155dd85e58ba66": "1.6.1",
}
BASE = "1.6.1"                                                  # the release this fork's sources come from
OTA_TYPE, FLASH_TYPE = 100, 0
SECTOR = 0x1000
CONFIG_SEC = 0x92000
BODY_LO, MARK_SEC = 0x5000, 0x91000
RES_MAGIC, RES_HEAD, RES_ROOM = 0x3153524D, 32, 21 * SECTOR     # firmware/src/res.c, the loader's LDR_RES_LO..HI
RES_WANT = struct.pack("<I", 0x544E5752)                        # res.c res_want[0]

failed = 0


def check(ok, what):
    global failed
    failed += not ok
    print(f"{'ok  ' if ok else 'FAIL'}  {what}")
    return ok


def info(what):
    print(f"info  {what}")


class Image:
    def __init__(self, path):
        package = Package(path)
        self.name, self.product, self.digest = Path(path).name, package.product, package.digest
        self.flash, self.key = package.flash, package.key
        self.files = {}
        image = logical_image(Path(path).read_bytes())
        header = bytearray(image[:64])
        enc(header, 0, 64)
        for i in range(struct.unpack_from("<H", header, 8)[0]):
            entry = bytearray(image[64 + i * 80:144 + i * 80])
            enc(entry, 0, 80)
            kind, off, size = struct.unpack_from("<H", entry)[0], *struct.unpack_from("<II", entry, 8)
            if kind in self.files:
                raise SystemExit(f"{self.name}: two files of type {kind}")
            self.files[kind] = image[off:off + size]
        area = bytearray(self.flash[APP_LO:APP_LO + 0x120 + APP_SLOT])
        sfc(area, 0, len(area), 0, self.key)
        self.app = bytes(area[0x120:])
        self.mark = struct.unpack_from("<5I", self.app, MARK_OFF)

    def sector(self, at):
        return self.flash[at:at + SECTOR]

    def body(self):
        return self.app[STUB_LEN:STUB_LEN + self.mark[2]]


def own(p, identity, version):
    """what the package must have by itself"""
    print(f"== {p.name}: {p.digest}")
    check(p.product == identity, f"identity {p.product} (want {identity})")
    check(set(p.files) == {FLASH_TYPE, OTA_TYPE, RES_TYPE} and len(p.flash) == APP_HI,
          f"files flash.bin (up to {len(p.flash):#x}: nothing of the user's data), ota.bin, res.bin "
          f"(types {sorted(p.files)})")
    check(has_stub(p.app), f"a boot stub, version {stub_version(p.app)}")
    check(crc16(p.app) == APP_CRC_FIXED, "the app's CRC-16 is every stub package's, so its directory stays the same")
    magic, form, length, crc, own_crc = p.mark
    ok = (magic == MARK_MAGIC and form == MARK_FORMAT and 0 < length <= BODY_MAX and
          own_crc == zlib.crc32(p.app[MARK_OFF:MARK_OFF + 16]) and crc == zlib.crc32(p.body()))
    check(ok, f"the boot marker fits the body: {length} B, {BODY_MAX - length} B of room left")
    check(f"MELODEE {version}".encode() + b"\0" in p.body(), f"the app calls itself MELODEE {version}")
    res = p.files.get(RES_TYPE, b"")
    if check(len(res) >= RES_HEAD and not len(res) % SECTOR and len(res) <= RES_ROOM,
             f"factory data: {len(res)} B in whole sectors, of {RES_ROOM} B of room"):
        magic, length, crc = struct.unpack_from("<3I", res)
        payload = res[RES_HEAD:RES_HEAD + length]
        check(magic == RES_MAGIC and struct.unpack_from("<I", res, 28)[0] == zlib.crc32(res[:28]) and
              len(payload) == length and crc == zlib.crc32(payload) and not res[RES_HEAD + length:].strip(b"\xff"),
              f"factory data: its header, length ({length} B) and CRC ({crc:08x}) are right, padded with blanks")
        check(RES_WANT + struct.pack("<2I", length, crc) in p.body(), "the app expects exactly this factory data")


def against(p, o):
    """p over o, or o over p: what the update loader would do to the boot area, and what differs"""
    print(f"== against official {OFFICIAL[o.digest]} ({o.name}, {o.product})")
    check(p.key == o.key, "the same chip key")
    check(p.sector(APP_LO) == o.sector(APP_LO),
          "sector 0x4000 (the directory and the boot stub) is byte for byte the same: the loader skips it")
    check(p.sector(CONFIG_SEC) == o.sector(CONFIG_SEC), "sector 0x92000 (the configuration files) is the same")
    same = p.files[OTA_TYPE] == o.files[OTA_TYPE]
    if OFFICIAL[o.digest] == BASE:
        check(same, f"the update loader (ota.bin, {len(p.files[OTA_TYPE])} B) is byte for byte that of {BASE}, the base")
    else:
        info(f"the update loader: {'the same' if same else 'different'} "
             f"({len(p.files[OTA_TYPE])} B, official {len(o.files[OTA_TYPE])} B)")
    info(f"the flash head 0x0..0x3FFF, which the loader never writes: "
         f"{'the same' if p.flash[:APP_LO] == o.flash[:APP_LO] else 'DIFFERENT'}")
    n = sum(p.sector(s) != o.sector(s) for s in range(BODY_LO, MARK_SEC, SECTOR))
    info(f"the app's sectors 0x5000..0x90FFF: {n} of {(MARK_SEC - BODY_LO) // SECTOR} differ; the body is "
         f"{p.mark[2]} B, official {o.mark[2]} B")
    a, b = p.files[RES_TYPE], o.files[RES_TYPE]
    info(f"factory data: {'the same' if a == b else 'different, so the loader writes the one in the package'} "
         f"({struct.unpack_from('<I', a, 4)[0]} B, official {struct.unpack_from('<I', b, 4)[0]} B)")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("package", type=Path)
    ap.add_argument("official", type=Path, nargs="+")
    ap.add_argument("--identity", required=True)
    ap.add_argument("--version", required=True)
    a = ap.parse_args()
    p = Image(a.package)
    own(p, a.identity, a.version)
    for path in a.official:
        o = Image(path)
        if check(o.digest in OFFICIAL, f"{o.name} is a pinned official release ({o.digest})"):
            against(p, o)
    print(f"package comparison: {failed} check(s) failed")
    return failed != 0


if __name__ == "__main__":
    sys.exit(main())
