#!/usr/bin/env python3
"""Create the side-show app skeleton and copy the SDK + upstream motor/FX sources.

Run once. Source files are copied verbatim with their SPDX headers intact; the
side-show firmware only compiles the files that are listed in COMPILED below.
Everything else is kept in vendor/ as the reference for later motor ports.
"""
from pathlib import Path
import shutil

ROOT = Path(__file__).resolve().parents[1]
PROJECTS = ROOT.parent
FW = ROOT / "firmware" / "side-show"
VENDOR = FW / "vendor"
SDK_SRC = PROJECTS / "b3" / "sdk"

# SDK pieces needed to build and validate a firmware (no emulator binary).
SDK_PARTS = ["sdk", "tools", "examples", "firmwares", "controllers"]
SDK_FILES = ["AGENTS.md", "LICENSE", "NOTICE", "README.md", "EDITOR-PAGE.md",
             "DEVICES.md", "CONTROLLERS.md", "MANUAL.md"]

# (upstream app, source path, destination name)
SOURCES = [
    # mda-vibe: piano, ePiano, DX10, sub, JX10 + full FX rack and processors
    ("mda-vibe", "mda_piano.c", "mda_piano.c"),
    ("mda-vibe", "mda_piano_data.c", "mda_piano_data.c"),
    ("mda-vibe", "mda_epiano.c", "mda_epiano.c"),
    ("mda-vibe", "mda_epiano_data.c", "mda_epiano_data.c"),
    ("mda-vibe", "mda_dx.c", "mda_dx.c"),
    ("mda-vibe", "mda_sub.c", "mda_sub.c"),
    ("mda-vibe", "mda_jx10.c", "mda_jx10.c"),
    ("mda-vibe", "mda_fx.c", "mda_fx.c"),
    ("mda-vibe", "mda_vocoder.c", "mda_vocoder.c"),
    ("mda-vibe", "mda_talkbox.c", "mda_talkbox.c"),
    ("mda-vibe", "mda_engine.h", "mda_engine.h"),
    ("mda-vibe", "mda_fx.h", "mda_fx.h"),
    ("mda-vibe", "mda_math.h", "mda_math.h"),
    ("mda-vibe", "presets.h", "presets_mda.h"),
    ("mda-vibe", "LICENSE-MDA.txt", "LICENSE-MDA.txt"),
    # quartet: bowed string waveguide + its built-in chorus/delay/echo/reverb
    ("quartet", "bowed.c", "bowed.c"),
    ("quartet", "bowed.h", "bowed.h"),
    ("quartet", "chords.h", "chords.h"),
    # bar-rock: Karplus-Strong harpsichord + colour rack
    ("bar-rock", "harpsi.c", "harpsi.c"),
    ("bar-rock", "harpsi.h", "harpsi.h"),
    ("bar-rock", "fx.c", "fx_barrock.c"),
    ("bar-rock", "fx.h", "fx_barrock.h"),
    ("bar-rock", "registrations.h", "registrations.h"),
    # bar-fly: Nuked OPL3 core, FM engine, full FX rack, drums
    ("bar-fly", "opl3.c", "opl3.c"),
    ("bar-fly", "opl3.h", "opl3.h"),
    ("bar-fly", "fm.c", "fm.c"),
    ("bar-fly", "fm.h", "fm.h"),
    ("bar-fly", "fx.c", "fx_barfly.c"),
    ("bar-fly", "fx.h", "fx_barfly.h"),
    ("bar-fly", "drums.c", "drums_barfly.c"),
    ("bar-fly", "drums.h", "drums_barfly.h"),
    ("bar-fly", "LICENSE-Nuked-OPL3.txt", "LICENSE-Nuked-OPL3.txt"),
    ("bar-fly", "NOTICE.txt", "NOTICE-barfly.txt"),
    # wah-wah: gate -> comp -> wah -> drive -> EQ -> mod -> delay -> reverb -> Leslie
    ("wah-wah", "fx.c", "fx_wah.c"),
    ("wah-wah", "fx.h", "fx_wah.h"),
    # sound-font-player: TinySoundFont port + master rack
    ("sound-font-player", "tsf_port.c", "tsf_port.c"),
    ("sound-font-player", "tsf_port.h", "tsf_port.h"),
    ("sound-font-player", "tsf_config.h", "tsf_config.h"),
    ("sound-font-player", "fx.c", "fx_sf2.c"),
    ("sound-font-player", "fx.h", "fx_sf2.h"),
    ("sound-font-player", "vendor/tsf.h", "tsf.h"),
    ("sound-font-player", "vendor/LICENSE.tsf", "LICENSE-tsf.txt"),
    # fizzy-orange: SFZ subset engine with its ADSR/pan/tune shaping
    ("fizzy-orange", "sfz.c", "sfz.c"),
    ("fizzy-orange", "sfz.h", "sfz.h"),
    # little-drummer: 16-slot kit + MIDI beat reader
    ("little-drummer", "kit.c", "ld_kit.c"),
    ("little-drummer", "kit.h", "ld_kit.h"),
    ("little-drummer", "beats.c", "ld_beats.c"),
    ("little-drummer", "beats.h", "ld_beats.h"),
    ("little-drummer", "ld.h", "ld.h"),
    ("little-drummer", "builtin_kit.h", "builtin_kit.h"),
    # b3 / OpenB3 (Beatrix) sources: kept complete, compiled later behind the
    # b3 motor adapter once its arena/init glue is separated from its main.c.
    ("b3", "b3_compat.c", "b3_compat.c"),
    ("b3", "b3_drums.c", "b3_drums.c"),
    ("b3", "eqcomp.c", "b3_eqcomp.c"),
    ("b3", "global_definitions.c", "b3_global_definitions.c"),
    ("b3", "overdrive.c", "b3_overdrive.c"),
    ("b3", "reverb.c", "b3_reverb.c"),
    ("b3", "tonegen.c", "b3_tonegen.c"),
    ("b3", "vibrato.c", "b3_vibrato.c"),
    ("b3", "whirl.c", "b3_whirl.c"),
    ("b3", "b3_compat.h", "b3_compat.h"),
    ("b3", "b3_drums.h", "b3_drums.h"),
    ("b3", "eqcomp.h", "b3_eqcomp.h"),
    ("b3", "global_definitions.h", "b3_global_definitions.h"),
    ("b3", "global_inst.h", "b3_global_inst.h"),
    ("b3", "main.h", "b3_main.h"),
    ("b3", "midi.h", "b3_midi.h"),
    ("b3", "overdrive.h", "b3_overdrive.h"),
    ("b3", "pgmParser.h", "b3_pgmParser.h"),
    ("b3", "program.h", "b3_program.h"),
    ("b3", "reverb.h", "b3_reverb.h"),
    ("b3", "state.h", "b3_state.h"),
    ("b3", "tonegen.h", "b3_tonegen.h"),
    ("b3", "vibrato.h", "b3_vibrato.h"),
    ("b3", "whirl.h", "b3_whirl.h"),
    ("b3", "cfgParser.h", "b3_cfgParser.h"),
    ("b3", "LICENSE", "LICENSE-b3.txt"),
    ("b3", "NOTICE.txt", "NOTICE-b3.txt"),
]

# One tile per motor, shown above that motor's controls in the Editor. The
# mda motors share the mda-vibe artwork, just as they share the mda DSP rack.
MOTOR_ICONS = {
    "dx7": ("funky-train", "funky-train", "icon.png"),
    "opl3": ("bar-fly", "bar-fly", "icon.png"),
    "b3": ("b3", "b3", "icon.png"),
    "mda-piano": ("mda-vibe", "mda-vibe", "icon.png"),
    "mda-elpiano": ("mda-vibe", "mda-vibe", "icon.png"),
    "mda-sub-bass": ("mda-vibe", "mda-vibe", "icon.png"),
    "mda-jx10": ("mda-vibe", "mda-vibe", "icon.png"),
    "bar-rock": ("bar-rock", "bar-rock", "icon.png"),
    "quartet": ("quartet", "quartet", "icon.png"),
    "sf2": ("sound-font-player", "sf2-player", "icon.png"),
    "fizzy-orange": ("fizzy-orange", "fizzy-orange", "icon.png"),
    "little-drummer": ("little-drummer", "little-drummer", "icon.png"),
    "dx10": ("mda-vibe", "mda-vibe", "icon.png"),
}


def main():
    (FW / "editor").mkdir(parents=True, exist_ok=True)
    VENDOR.mkdir(parents=True, exist_ok=True)
    (ROOT / "patches").mkdir(parents=True, exist_ok=True)
    (ROOT / "scripts").mkdir(parents=True, exist_ok=True)

    for part in SDK_PARTS:
        src = SDK_SRC / part
        if src.exists():
            shutil.copytree(src, ROOT / "sdk" / part, dirs_exist_ok=True)
    for name in SDK_FILES:
        src = SDK_SRC / name
        if src.exists():
            shutil.copy2(src, ROOT / "sdk" / name)

    copied = []
    for app, rel, dest in SOURCES:
        src = PROJECTS / app / "firmware" / (app if app != "sound-font-player" else "sf2-player") / rel
        if not src.exists():
            print("MISSING", src)
            continue
        dst = VENDOR / dest
        dst.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(src, dst)
        copied.append(dest)
    icons = VENDOR / "motor-icons"
    icons.mkdir(parents=True, exist_ok=True)
    for motor, (app, folder, rel) in MOTOR_ICONS.items():
        src = PROJECTS / app / "firmware" / folder / rel
        if not src.exists():
            print("MISSING", src)
            continue
        shutil.copy2(src, icons / (motor + ".png"))
    print(f"copied {len(copied)} source files into {VENDOR}")
    print("sdk copied into", ROOT / "sdk")


if __name__ == "__main__":
    main()
