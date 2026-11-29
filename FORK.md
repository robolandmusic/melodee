# A personal FM-1 fork of Melodee

This is a personal fork of [Melodee](https://github.com/keremimo/melodee) for the M-VAVE FM-1, based on the
**v1.6.1** source. Melodee is by Kerem Kilic (Ellic Studio) and is a modified version of Felucca by
Leo Kuroshita (@kurogedelic), Hügelton Instruments. This fork is not affiliated with or endorsed by either.
Licence: GPL-3.0-only, as upstream (see `LICENSE` and `LICENSING.md`).

Installing any firmware is at your own risk. Test at home, never first at a gig, and keep a backup.

## Status

**Nothing here has run on a real FM-1 yet.** The PC this was written on has no compiler, so every change is checked
by the `Fork build` workflow on GitHub (`.github/workflows/fork-build.yml`): it builds the package with the real
toolchain and runs Melodee's host and web tests, which simulate the device. A package from a run whose tests failed
is not safe to install, and a passing run still needs a careful first try on the hardware.

| Part of the plan | State |
|---|---|
| Build pipeline: unmodified v1.6.1 builds and passes all tests on the fork | Verified on GitHub 2026-11-29 |
| Songs: timing fix, 99 repeats, Repeats control | Built, all host tests pass (2026-11-29); not yet on hardware |
| Remove Bluetooth MIDI, smart chords (AUTO/AUTO2), Sound designer | Written 2026-11-29; see the latest workflow run |
| Drums: SID KIT only, other kits load as SID KIT | Not started |
| JUNO engine (ID 22) from the Felucca DCO engine | Not started |
| Web editor: JUNO pages, backup switching | Not started (repeat cap and chord list only) |
| Backup compatibility check against a v1.6.0 backup | Not started |

## Changes from Melodee v1.6.1

Modified 2026-11-29:

- **Song timing fix** (backport of upstream commit `a75f0b24`): a track-1 block grown over several sections with
  KNOB 4 now lasts one loop of its pattern per section, not one bar. Four bars over two sections play eight bars.
  Files: `firmware/src/song_chain.c`, `ui_patterns.c`, `ui_song.c`, `ui_song_punch.c`, `tests/song_mode_test.c`,
  `tests/song_punch_test.c`, `docs/design/README.md`, `web/EDITOR_PROTOCOL.md`.
- **Section repeats up to 99** (stock: 16), `CHAIN_REPEAT_MAX` in `firmware/src/core.h`. The count is still one byte
  in every saved record, so no storage layout changes. Files: `song_chain.c`, `pattern_store.c`, `editor.c`,
  `seq.c` (the jam log counts to 99 too), `web/editor.html`, `web/test_web.mjs`, `tests/editor_test.c`.
- **Repeats on the device**: a `Repeats` row on both SONG sheets (OCT+ tapped on a cell, or held). KNOB 1 turns it,
  OCT+ adds one. Files: `firmware/src/ui_song.c`, `ui_popup.c`, `tests/song_mode_test.c`.
- **Build**: `.github/workflows/fork-build.yml` builds the package and runs the host and web tests. It publishes
  nothing. Upstream's `nightly.yml` and `release.yml` are unchanged and do not run on this fork's branches.
- **Bluetooth MIDI removed**: `MELODEE_BLE` defaults to 0 in `firmware/src/melodee.c` (upstream's own switch for a
  build without it). The Bluetooth sources stay in the tree, unbuilt. A settings record saved by a build with
  Bluetooth ends in a 212-byte trailer (pairing keys, radio calibration); this fork keeps it byte for byte and writes
  it back with every settings save, so nothing is lost on a return to stock (`firmware/src/project.c` `ble_kept`,
  `editor_backup.c`, `tests/storage_safety_test.c`). CLOCK and MIDI INPUT lose their BLE choice.
- **Smart chords removed**: CHRD's AUTO and AUTO2 are retired. Their stored values (10, 11) stay reserved and play
  as CHRD OFF; the plain chord modes and STRUM are unchanged. Files: `firmware/src/chord.c`, `params.c`,
  `ui_graph.c`, `web/editor.html`, `web/test_web.mjs`; deleted `chord_auto.c`, `chord_melody.c` and their tests.
- **Sound designer removed**: its row on the sound sheets and its menu item are gone and `designer_on()` is always
  false, so its code is not linked. Files: `firmware/src/ui.c`, `ui_popup.c`, `ui_menu.c`, `tests/ui_render.c`,
  `tests/run_tests.sh`; deleted `tests/designer_test.c`. `ui_designer.c` stays in the tree, unused.

## Compatibility notes

- A song that uses more than 16 repeats in any section will **not load on stock Melodee**, and the stock web editor
  refuses to read it. Keep such songs on this fork, or lower the counts before switching back.
- Engine IDs, stored layouts and the flash layout are meant to stay identical to stock so that backups restore.
  Never reuse an engine ID.

## Building

Push to the `fork` branch (or a `fork-*` branch) of the GitHub fork, or run the `Fork build` workflow by hand. The
package is the `melodee-fork-<run>` artifact (`build/melodee.fwsc`). See `BUILDING.md` for local builds on Linux or
macOS; Windows is not supported by the toolchain.
