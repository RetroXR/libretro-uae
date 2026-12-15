# AGENTS.md — RetroXR's fork of libretro-uae (PUAE)

The branch `retroxr` is libretro/libretro-uae plus what RetroXR's Amiga needs.
Everything else is upstream: keep the fork's changes few, opt-in where a
behaviour changes, and rebase them onto upstream rather than merging.

## What the fork carries

### Per-drive disk control on a MultiDrive list (`puae_floppy_multidrive_dc`)

Core option `puae_floppy_multidrive_dc`: `disabled` (default: upstream,
unchanged) or `drive per index`. With it on, while the content is a MultiDrive
list (`(MD)` in its path, or `puae_floppy_multidrive` enabled), the disk control
image index IS the drive. Entry N of the list is DFN: (N < 4). A frontend needs
no new API:

| call | per drive |
|---|---|
| `set_eject_state(true/false)` on entry N | takes DFN:'s disk out / puts entry N in DFN:; no other drive moves |
| `set_image_index(N)` | selects DFN:; `get_eject_state` then reports DFN:'s tray |
| `replace_image_index(N, path)` | puts `path` in DFN: at once, unless DFN: is the SELECTED drive with its tray open, which waits for the insert (upstream's replace-while-ejected) |
| `replace_image_index(N, NULL or "")` | empties DFN: and KEEPS the entry, so no later entry changes drive |
| `add_image_index` + `replace_image_index(count, path)` | the new entry takes the drive of its own number if it is free (one disk booted with an external drive attached: that drive's disk arrives as entry 1, DF1:) |

Upstream's behaviour it replaces: every op acted on DF0:, and
`dc_replace_file` emptied all four drives (`changed_prefs.floppyslots[0..3]`)
on any replace, so the drives were mechanically empty at the next vsync. That
also emptied an A500's own DF0: when a disk was added for DF1:.

- The entry-to-drive map is the one the MultiDrive load uses (entry 0 in DF0:,
  then each further floppy entry that is not the save disk), recorded at load
  (`dc_map_drives`, `libretro/libretro-core.c`) and after a list replace
  (`libretro/libretro-dc.c`). An entry with no drive (past DF3:, not a floppy)
  keeps upstream behaviour.
- An image inserted in one drive leaves any other drive holding it (upstream
  does this for DF0:). A drive filled after load is enabled as 3.5" DD.
- Upstream's NULL-safe dupecheck in `dc_replace_file` (4a243ee, "Fix NULL
  strcmp in dc_replace_file dupecheck") is kept. Per drive, a duplicate entry
  is kept instead of removed: removing it would move every later entry onto
  another drive.
- Every per-drive operation logs at **WARN**, naming the drive (RetroXR's
  libretro-godot drops lower levels).

### capsimg on Android from the system directory

`sources/src/caps/caps.c` `load_capslib`: Android now tries
`<system dir>/capsimg.so` first, as every other platform does. Android mounts
shared storage noexec, so when that dlopen fails the library is copied beside
the core's own loaded `.so` (`dladdr`; the frontend loaded the core from
storage that maps code), written under a temp name and renamed over (another
instance may have the old copy mapped), and the copy is loaded. Only then
RetroArch's `/data/user/0/com.retroarch*/cores` and a bare name, as upstream.
Compile- and link-checked with NDK r27d; **not yet run on a device**.

## Building

Windows, locally (WinLibs mingw on PATH, Git Bash):

    mingw32-make platform=win CC=gcc CXX=g++ -j14

About 45 s from nothing on a 16-thread machine; output `puae_libretro.dll`, objects in `build/`.
No `libwinpthread` dependency. `CFLAGS=-DRETROXR_TEST_HOOKS` (from the
environment: the makefile appends to it) adds the test hook below; the makefile
does not track CFLAGS, so `touch libretro/libretro-core.c` when switching.

Android, locally: `cd jni && ndk-build APP_ABI=arm64-v8a -j16`. On a Windows
host also pass `APP_SHORT_COMMANDS=true` (the link line is otherwise too long:
`make (e=87)`). Output `libs/arm64-v8a/libretro.so`.

## Tests

`retroxr/tests/run_dc_tests.sh <core built with RETROXR_TEST_HOOKS> <Kickstart 1.3 ROM>`
builds a headless libretro harness (`dcharness.c`, Windows or POSIX), makes
three blank DOS ADFs and an `(MD)` list, and runs each scenario in its own
process with the option on and off. After each step it runs 160 frames (a
reinsert lands two emulated seconds later) and prints each drive through
`retro_retroxr_test_drive()`: the image `currprefs` holds, the one
`changed_prefs` asks for, and whether a disk is mechanically in the drive. The
"on" legs assert the final drives; the "off" legs show upstream and fail only
on a crash. Running the "on" expectations against the option off fails 7 of 8,
so the checks can tell the two apart (the plain-list swap is identical by
design). `replace0_direct` is the case 4a243ee fixed (replace slot 0 of two).

## Releasing

`.github/workflows/retroxr-release.yml` (from beetle-vb-libretro's): a tag
`retroxr-puae-libretro-v<N>` builds Windows (mingw cross), Android arm64,
Linux x86_64 (ubuntu-22.04) and macOS arm64/x86_64 and publishes
`puae_libretro.dll.zip`, `puae_libretro_android.so.zip`, `puae_libretro.so.zip`,
`puae_libretro_{arm64,x86_64}.dylib.zip`. `workflow_dispatch` with an empty
`tag` builds without publishing. It needs only the default `GITHUB_TOKEN`
(contents: write), but Actions start DISABLED on a GitHub fork. RetroXR names
the release in `CoreSources` (`puae`).

## Phase 2 (not started): the Amiga 1000's real boot

RetroXR pins its A1000 to `A500OG` today, since PUAE's libretro layer has no
A1000 model. The real machine boots from a 64K bootstrap ROM that reads a
Kickstart DISK into its 256K write-control store (WCS), write-protects it and
then asks for Workbench or a game disk. The emulator under PUAE already has
this, from WinUAE:

- `sources/src/rommgr.c`: ROM id 24, "A1000 bootstrap ROM" (65536 bytes);
- `sources/src/memory.c`: `a1000_bootrom`, `a1000_handle_kickstart`,
  `a1000_reset` (the WCS);
- `sources/src/cfgfile.c`: `bip_a1000` (`CP_A1000`, A1000 Agnus/Denise,
  `cs_a1000ram`).

What it would take:

1. A `puae_model` preset `A1000` in `libretro/libretro-core.c` that configures
   through `bip_a1000`, with the 512K of Chip RAM of an A1000 with its front
   expansion.
2. A firmware row for the bootstrap ROM (`A1000 bootstrap ROM.rom` in
   ~/retrobios/bios/Commodore/Amiga/). `kick31034.A1000` in PUAE's
   `uae_kickstarts` table is the Kickstart 1.1 ROM IMAGE (262144 bytes), not
   the bootstrap.
3. A Kickstart disk (1.1/1.2/1.3 for the A1000) as an ADF in DF0: at power-on,
   and the game disk swapped into DF0: once the WCS is loaded (disk control on
   entry 0), which is a boot sequence on RetroXR's side.

## Known upstream quirk, left alone

The MultiDrive load's runtime branch (`libretro_runloop_active`, a hard reset)
writes `changed_prefs.floppyslots[i]` with the LIST index `i` where it means
the drive `floppy`; the two differ only when a save disk or a non-floppy entry
is skipped.
