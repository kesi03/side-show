# Third-party sources

Side-show copies source and patch tables from these projects. The original
files and their headers stay under `firmware/side-show/vendor/`; the build uses
the namespaced copies in `firmware/side-show/`.

| Upstream | Used for | Licence / notice |
| --- | --- | --- |
| VIBE FM SDK (`b3/sdk`) | protocol, tools, DSP and graphics helpers | Apache-2.0, `sdk/LICENSE`, `sdk/NOTICE` |
| `funky-train` | DX7/VA patch specs and the `BT ROTARY` / `BT FUNK B3` organ specs | project headers in the source repo; patch data exported into the bank |
| `bar-fly` | OPL3 engine (`opl3.c`, `fm.c`), OPL3 FX rack and drums | `vendor/NOTICE-barfly.txt`; Nuked OPL3 core in `vendor/LICENSE-Nuked-OPL3.txt`; displayed to the user as **OPL3** |
| `mda-vibe` | mda Piano, ePiano, DX10, sub, vocoder/talkbox and FX | original mda DSP MIT, port/rack Apache-2.0, `vendor/LICENSE-MDA.txt` |
| `b3` / openB3 | real drawbar presets and names; full engine copied as a reference for a later port | AGPL-3.0-or-later in `vendor/b3_*`, `vendor/LICENSE-b3.txt`, `vendor/NOTICE-b3.txt`; **not compiled into the current wasm** |
| `bar-rock` | harpsi/registration engine and registration values | `vendor/registrations.h` and `vendor/harpsi.*` (Apache-2.0) |
| `quartet` | bowed-string waveguide and preset values | `vendor/bowed.*` (Apache-2.0) |
| `fizzy-orange` | SFZ package engine and demo instrument | `vendor/sfz.*` (upstream headers) |
| `sound-font-player` | GM16 names and SF2 FX rack | `vendor/tsf*`, `vendor/fx_sf2.*` (Apache-2.0) |
| `little-drummer` | 16 GM drum slots and kit/beats | `vendor/ld*`, `vendor/builtin_kit.h` (Apache-2.0) |

The b3 and SF2 motors are currently functional drawbar adapters, not full
ports, so the large AGPL b3 engine and the `tsf` source stay in `vendor/` only.
The side-show glue itself is Apache-2.0, as declared in
`firmware/side-show/firmware.json`.
