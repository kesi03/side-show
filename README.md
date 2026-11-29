# SIDE-SHOW

A first-pass VIBE FM firmware that puts eight playable channels, ten song
blocks, a shared 203-patch factory bank and five copied effect racks in one
app. Keys, pads, MIDI and the DAW all play immediately.

**UI name note:** the OPL3 motor is exported from the `bar-fly` repository and
its original `fm.c` recipe table, but it is presented everywhere in the app as
**OPL3** (`OPL3`, not `bar-fly`). `bar-fly` remains the upstream export source;
it is not the instrument name. Patches are also exported from `funky-train`
(unchanged original names such as `WRDUPBAS`) and the other copied projects.

## What is in it

- **8 channels**, each with its own motor, patch, level, pan, mute, solo, arm,
  octave and LIVE / RECORD / LOOP mode. A loop overlays its channel, so live
  notes still pass through.
- **10 blocks** (`INTRO`, `VERSE`, `CHORUS`, `SOLO`, `MIDDLE`, `BRIDGE`, `OUTRO`,
  `BREAK`, `BUILD`, `AMBIENCE`) with per-block bars, next block, loop and
  per-channel mode overrides.
- **203 factory patches** from the copied sources: 32 DX7, 24 OPL3, 26 B3,
  8 mda Piano, 8 mda ePiano, 32 DX10, 32 Bar Rock, 8 Quartet, 16 SF2,
  1 Fizzy Orange and 16 Little Drummer.
- **Shared patch bank** (`patches/side-show-patches.json`, format
  `side-show-patches/2`). It carries the original source, original patch name,
  real factory parameters and a small FX snapshot. The banner image is shared
  once; every patch has an `image` slot for its own base64 picture later.
  `firmware_params` is the flat form the generated C table uses.
- **SDK 16 Editor page** (`firmware/side-show/editor/index.html`) showing the
  same banner, `source · name` in the patch list and the selected patch's real
  parameters.
- **Five copied FX racks**: mda, OPL3 (the copied bar-fly rack), wah-wah,
  Bar Rock and SF2, plus a STACK mode.

Loading a patch also publishes every default instrument name for that motor to
the Editor.

## Motors: full ports vs first-pass adapters

| Motor | Status | Parameters come from |
| --- | --- | --- |
| `dx7` | clean-room 6-op FM + VA voice in `ss_engine.c` | `funky-train/patches/funk-masters-a.vforge.json` |
| `opl3` | full compiled OPL3/FM engine (`opl3.c`, `fm.c`, Nuked core) | `bar-fly` `fm.c` recipes; displayed as **OPL3** |
| `b3` | first-pass additive drawbar adapter; the full b3 engine is in `vendor/` for a later port | real drawbars/presets from `b3/firmware/b3/main.c` |
| `mda-piano` | full compiled mda Piano port | `mda-vibe` `presets_mda.h` |
| `mda-elpiano` | full compiled mda ePiano port | `mda-vibe` `presets_mda.h` |
| `bar-rock` | compiled harpsi engine | `bar-rock` `registrations.h` |
| `quartet` | compiled bowed-string waveguide | `quartet` `bowed.c` |
| `sf2` | first-pass additive adapter with GM16 names; `tsf` is in `vendor/` for a later port | `sound-font-player` GM programs |
| `fizzy-orange` | compiled SFZ package engine | `fizzy-orange` `sfz.c` |
| `little-drummer` | compiled 16-slot GM drum kit | `little-drummer` `ld_kit.c` |
| `dx10` | full compiled mda DX10 port | `mda-vibe` `presets_mda.h` |

`BT ROTARY` and `BT FUNK B3` keep their original funky-train source and names
but use the `b3` motor and the real b3 engine indices 24/25.

## Build, validate, render

From the `side-show` folder (Windows PowerShell):

```powershell
$env:PATH = "$PWD\tools;$env:PATH"
sh sdk/tools/build.sh ../firmware/side-show
```

The artifact is `sdk/build/side-show.wasm` (and `sdk/build/side-show.zip` for
the VST window), **not** `build/side-show.wasm`.

```powershell
# protocol / robustness check, from sdk/
$env:HOME = $env:USERPROFILE
node tools/vibe-check.mjs build/side-show.wasm --manifest ../firmware/side-show/firmware.json --seconds 5

# scripted audio + screenshots for every motor, record and loop overlay
node tools/wasmtest.mjs build/side-show.wasm ../firmware/side-show/wasmtest.json out/
```

`tools/diag2.mjs` is a quick audio/CPU smoke test:
`node tools/diag2.mjs sdk/build/side-show.wasm 6` from `side-show`.

## Regenerating generated files

Run from `side-show`:

```powershell
py -3 tools/make_patches.py    # bank JSON + firmware/side-show/patches.h + banner.png
py -3 tools/make_editor.py     # firmware/side-show/editor/index.html
py -3 tools/make_icon.py       # firmware/side-show/icon.png
py -3 tools/setup_sources.py   # only when refreshing the SDK/vendor copy
py -3 tools/prepare_compiled.py # only when refreshing compiled DSP copies
```

Then rebuild and rerun `vibe-check`. The patch generator deliberately reads the
original project tables instead of hard-coding values, so re-exporting from
`bar-fly` / `funky-train` is possible by replacing those source tables and
running the two generator commands.

## Licences

Side-show glue and the VIBE FM SDK are Apache-2.0. Copied DSP keeps its own
licence in `firmware/side-show/vendor/` (`LICENSE-*.txt`, `NOTICE-*.txt` and
per-file SPDX headers). See `THIRD_PARTY.md` for the summary.
