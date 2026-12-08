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
| Remove Bluetooth MIDI, smart chords (AUTO/AUTO2), Sound designer | Built, all host tests pass (2026-11-30); not yet on hardware |
| Drums: SID KIT only, other kits load as SID KIT | Built, all host tests pass (2026-11-30); not yet on hardware |
| JUNO engine (ID 22): voice, 70 presets, RANGE / VCA page | Built, all host tests pass (2026-11-30); not yet on hardware, its cost not measured |
| JUNO chorus (I, II, I+II), stored with each sound | Built, all host tests pass (2026-11-30); not yet on hardware, its cost not measured |
| Web editor: JUNO (RANGE, VCA and CHORUS controls), library fix | All web tests pass (2026-11-30), with the simulated device only |
| Version name `v1.6.1-rob1`; the package compared with official 1.6.0 and 1.6.1 | All tests pass (2026-11-30): the boot sector is the same as in both, the update loader is 1.6.1's; not yet on hardware |
| `v1.6.1-rob2`: the editor's PROJECT command loads, saves and queries all 32 projects | Not yet built |
| Web editor: switching between backups | Not started |
| Backup compatibility check against a v1.6.0 backup | A real v1.6.0 backup, checked on its owner's PC (2026-11-30): what it compares is the same as on stock but for the retired kits; not yet on hardware |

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

Modified 2026-11-30:

- **SID KIT is the only drum kit**: every DRUM sound plays on the SID kit. A sound saved with 808, 909, CR78 or FM
  becomes SID KIT when a project, template, user preset or song/pattern preset is loaded: TONE, DIGI and RES take
  SID KIT's values, TUNE, DECY, SNAP, ACC and each drum's own settings stay. The retired KIT values (4, 5, 7, 8) stay
  valid in saved data. Grid hits, accents and chance are unchanged. Presets: SID KIT and SID DIGI. The other kits'
  sources stay in the tree (the SID kit shares the 808's helpers) but their code is no longer linked. Files:
  `firmware/src/eng_drum.c`, `engines.c`, `project.c`, `upreset.c`, `song_sound.c`, `browse.c`, `web/editor.html`,
  `web/test_web.mjs`; tests adapted, `tests/drum_test.c` and `tests/drum_kits_test.c` deleted.
- **SID kit click fixed**: when its voice was taken for another part, Melodee's SID kit played one more block at full
  level and stopped. It now fades over that block, as the 808 did (`eng_drum.c` `drum_amp`, `tests/audio_test.c`).
- **Reference values changed on purpose** (`tests/golden.txt`): the four removed kits' renders are gone, SID KIT and
  SID DIGI are renumbered with the same hashes as in Melodee (their sound is unchanged), and the two renders that use
  the default kit (`drums/808_kit`, `song/4track_mix`) are the SID kit's. The frozen save-format hash in
  `tests/recorded_note_wire_test.c` is **not** changed.

- **JUNO engine** (number 22, listed last): a Juno-106 voice ported from the Felucca fork's DCO engine, with its 70
  factory presets, value for value. DCO (WAVE, PW, SUB, NOIS), VCF (CUT, RES, KEY, HPF), and a JUNO page with RANGE
  (16', 8', 4') and VCA (ENV, GATE). Four voices a track, three points of the voice budget each, rendered on both
  cores. RANGE and VCA use two stored values of the retired DIGITAL engine (the retired PHASE reads them too, but
  neither is in a release build), so no layout changes. The voice cost is the Felucca fork's estimate, **not measured on Melodee**. Files: `firmware/src/eng_juno.c`,
  `dco_dsp.c`, `dco_tables.h`, `juno_presets.h` (new), `core.h`, `engines.c`, `params.c`, `voice.c`, `ui.c`,
  `browse.c`, `upreset.c`, `ui_menu.c`, `web/editor.html`; tests `tests/juno_test.c` (new),
  `tests/engine_retirement_test.c`, `web/test_web.mjs`. Credits are in `LICENSING.md` and on the ABOUT page.

- **JUNO chorus** (CHORUS on the JUNO page: OFF, I, II, I+II): the Juno-106's BBD chorus, one for each JUNO track and
  stored with its sound, as a Juno-106 patch stores it. The 70 presets have their patches' own settings (32 off, 24 I,
  14 II; I+II is there to pick). I and II are stereo, I+II is mono. Rates, depths and the dry/wet mix are fm-106's;
  the fixed-point code is adapted from the Felucca fork, whose swing is half of what its comments say (corrected
  here). It follows the track's level, pan, mute and sends; a track's USB stem has its mono sum. It uses a third
  stored value of the retired DIGITAL engine, so no layout changes. OFF changes no sample. About 1.2 KB of working
  memory a JUNO track; its CPU cost is **not measured**. Files: `firmware/src/juno_chorus.c` (new), `eng_juno.c`,
  `juno_presets.h`, `core.h`, `params.c`, `engines.c`, `voice.c`, `mix.c`, `ui.c`, `ui_draw.c` (the knob shows
  CHOR: CHORUS is too wide), `ui_menu.c` (II keeps its capitals, not "Ii"), `tests/juno_test.c`,
  `tests/engine_retirement_test.c`, `tests/ui_render.c`, `LICENSING.md`. `tests/golden.txt`: the 38 presets with
  chorus changed on purpose; every other render, the 32 presets without it included, is the same.
- **JUNO engine switch**: while JUNO's notes fade out under a newly picked engine (2.9 ms), they now keep JUNO's
  RANGE and VCA instead of reading the new engine's values. The chorus fades with them (`eng_juno.c` `juno_latch`).

- **Web editor, JUNO**: a JUNO group with RANGE, VCA and CHORUS, shown for JUNO tracks. The editor re-reads their names
  and ranges when the engine changes (a device without JUNO gets no extra requests). **Library fix**: those three
  settings have names of their own only while a JUNO track is selected. The library names every value by its label
  when the editor connects, so connecting on a JUNO track would have renamed them, and JUNO sounds could lose their
  RANGE and VCA in the saved library and in exported files. The library now always uses the stock names (in this
  fork since JUNO was added; stock Melodee never had the problem). Files: `web/editor.html`, `web/test_web.mjs`,
  `tests/descdump.c`.
- **Restore checker** (`tests/restore_check.c`, `restore_check.sh`, `tests/win32/`, `fork-build.yml`): restores a backup into simulated
  flash as the editor does. Built from stock v1.6.1 and from this fork, it compares what each then holds (every
  object, project, user preset) and how each project sounds with its drums muted. The workflow tries it on a made-up
  backup and keeps the Windows builds. A real backup is checked on its owner's PC only and never uploaded.

- **Version name**: `v1.6.1-rob1` at power-on, in ABOUT and in the editor, so that the fork cannot be taken for official
  1.6.1. The package identity stays `FM-1_900`, as for any Melodee build that is not a release. `tools/build.py` reads
  the name from `firmware/src/melodee.c`: the CPU measuring tools refuse a device whose name is not the build's. The
  UI test draws ABOUT with the real name. Files: `firmware/src/melodee.c`, `tools/build.py`, `tests/run_tests.sh`,
  `tests/ui_render.c`.
- **Package comparison** (`tests/package_compare.py`, `official_packages.sh`, `fork-build.yml`): every build is compared
  with the official 1.6.0 and 1.6.1 packages: the boot sector (the loader skips it only if it is the same), the boot
  marker, the configuration sector, the update loader, and that the app expects exactly the factory data its package
  carries. The restore checker now generates each source's tables itself and requires them to be the same.

Modified 2026-12-08:

- **PROJECT reaches all 32 projects** (stock: the first four, and no reply for the others). The editor's `PROJECT`
  command (9) loads, saves and queries slots 0..31, with the same reply. This lets a remote such as a set-list
  player load projects 5 to 32. Host test builds keep their four project slots in RAM, so there it still stops at
  four. Files: `firmware/src/editor.c`, `tests/editor_test.c`, `web/EDITOR_PROTOCOL.md`.
- **Version name** `v1.6.1-rob2` (`firmware/src/melodee.c`).

## Compatibility notes

- Stock Melodee refuses a project with a JUNO track, and does not recognise a JUNO user preset.
- JUNO's factory presets cannot be marked as favourites (there is no stored space for them); JUNO user presets can.
- The whole SID kit plays on **one** voice (the 808 and 909 used up to eight), so taking that voice for another track
  stops all of its drums until the next hit, not one drum.
- A project saved on this fork after its drums became SID KIT stays SID KIT on stock Melodee; its old kit is not
  remembered. Keep the original backup.

- A song that uses more than 16 repeats in any section will **not load on stock Melodee**, and the stock web editor
  refuses to read it. Keep such songs on this fork, or lower the counts before switching back.
- Engine IDs, stored layouts and the flash layout are meant to stay identical to stock so that backups restore.
  Never reuse an engine ID.

## Building

Push to the `fork` branch (or a `fork-*` branch) of the GitHub fork, or run the `Fork build` workflow by hand. The
package is the `melodee-fork-<run>` artifact (`build/melodee.fwsc`). See `BUILDING.md` for local builds on Linux or
macOS; Windows is not supported by the toolchain.
