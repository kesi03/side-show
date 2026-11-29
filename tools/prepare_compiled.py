#!/usr/bin/env python3
"""Copy the vendored DSP files into firmware/side-show/ for compilation.

Two upstream racks both export fx_init/fx_process and the FX_* enum. They are
namespaced here (bfx_/BFX_ and sfx_/SFX_) so every rack can live in one firmware.
The originals stay untouched in vendor/.
"""
from pathlib import Path
import re
import shutil

FW = Path(__file__).resolve().parents[1] / "firmware" / "side-show"
V = FW / "vendor"

# File -> optional renaming of (old, new) identifiers.
COMPILED = {
    "mda_engine.h": None,
    "mda_math.h": None,
    "mda_piano.c": None,
    "mda_piano_data.c": None,
    "mda_epiano.c": None,
    "mda_epiano_data.c": None,
    "mda_dx.c": None,
    "mda_sub.c": None,
    "mda_jx10.c": None,
    "mda_fx.h": None,
    "mda_fx.c": None,
    "mda_vocoder.c": None,
    "mda_talkbox.c": None,
    "bowed.h": None,
    "bowed.c": None,
    "harpsi.h": None,
    "harpsi.c": None,
    "opl3.h": None,
    "opl3.c": None,
    "fm.h": None,
    "fm.c": None,
    "fx_wah.h": None,
    "fx_wah.c": None,
    "fx_barrock.h": None,
    "fx_barrock.c": None,
    "fx_barfly.h": [
        ("fx_init", "bfx_init"), ("fx_reset", "bfx_reset"),
        ("fx_process", "bfx_process"), ("fx_rotor_hz100", "bfx_rotor_hz100"),
    ] + [(f"FX_{n}", f"BFX_{n}") for n in (
        "SAT_TYPE", "DRIVE", "COMP_ON", "COMP_AMT", "EQ_BASS", "EQ_MID",
        "EQ_TREBLE", "TONE", "PHASER_MIX", "PHASER_RATE", "PHASER_DEPTH",
        "CHORUS_MIX", "CHORUS_RATE", "CHORUS_DEPTH", "TREM_DEPTH", "TREM_RATE",
        "TREM_SHAPE", "PAN_DEPTH", "PAN_RATE", "ROTARY_ON", "ROTARY_SPEED",
        "ROTARY_DEPTH", "ROTARY_DRIVE", "ROTARY_BALANCE", "DELAY_TYPE",
        "DELAY_MIX", "DELAY_MS", "DELAY_FB", "REVERB_TYPE", "REVERB_MIX",
        "REVERB_DECAY", "REVERB_DAMP", "FLANGER_MIX", "FLANGER_RATE",
        "FLANGER_DEPTH", "WAH_MIX", "WAH_DEPTH", "RING_MIX", "RING_FREQ",
        "RING_DEPTH", "CRUSH_MIX", "CRUSH_BITS", "CRUSH_RATE", "MASTER", "COUNT")],
    "fx_barfly.c": [
        ("fx_init", "bfx_init"), ("fx_reset", "bfx_reset"),
        ("fx_process", "bfx_process"), ("fx_rotor_hz100", "bfx_rotor_hz100"),
    ] + [(f"FX_{n}", f"BFX_{n}") for n in (
        "SAT_TYPE", "DRIVE", "COMP_ON", "COMP_AMT", "EQ_BASS", "EQ_MID",
        "EQ_TREBLE", "TONE", "PHASER_MIX", "PHASER_RATE", "PHASER_DEPTH",
        "CHORUS_MIX", "CHORUS_RATE", "CHORUS_DEPTH", "TREM_DEPTH", "TREM_RATE",
        "TREM_SHAPE", "PAN_DEPTH", "PAN_RATE", "ROTARY_ON", "ROTARY_SPEED",
        "ROTARY_DEPTH", "ROTARY_DRIVE", "ROTARY_BALANCE", "DELAY_TYPE",
        "DELAY_MIX", "DELAY_MS", "DELAY_FB", "REVERB_TYPE", "REVERB_MIX",
        "REVERB_DECAY", "REVERB_DAMP", "FLANGER_MIX", "FLANGER_RATE",
        "FLANGER_DEPTH", "WAH_MIX", "WAH_DEPTH", "RING_MIX", "RING_FREQ",
        "RING_DEPTH", "CRUSH_MIX", "CRUSH_BITS", "CRUSH_RATE", "MASTER", "COUNT")],
    "fx_sf2.h": [
        ("fx_init", "sfx_init"), ("fx_process", "sfx_process"),
    ] + [(f"FX_{n}", f"SFX_{n}") for n in (
        "DRIVE", "CHORUS", "DELAY", "FEEDBACK", "REVERB", "DECAY", "TREMOLO",
        "TONE", "COUNT")],
    "fx_sf2.c": [
        ("fx_init", "sfx_init"), ("fx_process", "sfx_process"),
    ] + [(f"FX_{n}", f"SFX_{n}") for n in (
        "DRIVE", "CHORUS", "DELAY", "FEEDBACK", "REVERB", "DECAY", "TREMOLO",
        "TONE", "COUNT")],
    "sfz.h": None,
    "sfz.c": None,
    "tsf_config.h": None,
    "tsf_port.h": None,
    "tsf_port.c": None,
    "tsf.h": None,
    "ld.h": None,
    "ld_kit.h": None,
    "ld_kit.c": None,
    "ld_beats.h": None,
    "ld_beats.c": None,
    "builtin_kit.h": None,
}

# Renamed files must have their #include lines pointed at the new name.
INCLUDES = {
    "fx_barfly.c": {'"fx.h"': '"fx_barfly.h"'},
    "fx_barfly.h": {},
    "fx_barrock.c": {'"fx.h"': '"fx_barrock.h"'},
    "fx_barrock.h": {},
    "fx_sf2.c": {'"fx.h"': '"fx_sf2.h"'},
    "fx_sf2.h": {},
    "fx_wah.c": {'"fx.h"': '"fx_wah.h"'},
    "fx_wah.h": {},
    "ld_kit.c": {'"kit.h"': '"ld_kit.h"'},
    "ld_kit.h": {'"kit.h"': '"ld_kit.h"'},
    "ld_beats.c": {'"beats.h"': '"ld_beats.h"'},
    "ld_beats.h": {'"beats.h"': '"ld_beats.h"'},
}

# The real Beatrix / setBfree B3 engine is compiled. Its freestanding glue owns
# a static arena and SDK-backed maths; every libc-style symbol is namespaced so
# it can live beside the SDK and the other motors in one wasm.
B3_FILES = [
    "b3_compat.h", "b3_cfgParser.h", "b3_midi.h", "b3_main.h",
    "b3_global_definitions.h", "b3_global_inst.h", "b3_tonegen.h",
    "b3_vibrato.h", "b3_eqcomp.h", "b3_overdrive.h", "b3_reverb.h",
    "b3_whirl.h", "b3_compat.c", "b3_global_definitions.c", "b3_eqcomp.c",
    "b3_overdrive.c", "b3_reverb.c", "b3_vibrato.c", "b3_whirl.c",
    "b3_tonegen.c",
]

B3_RENAMES = [
    ("FILE", "B3_FILE"), ("stdin", "b3_stdin"), ("stdout", "b3_stdout"),
    ("stderr", "b3_stderr"), ("malloc", "b3_malloc"), ("calloc", "b3_calloc"),
    ("realloc", "b3_realloc"), ("free", "b3_free"), ("exit", "b3_exit"),
    ("abort", "b3_abort"), ("rand", "b3_rand"), ("strpbrk", "b3_strpbrk"),
    ("strcasecmp", "b3_strcasecmp"), ("strncasecmp", "b3_strncasecmp"),
    ("fopen", "b3_fopen"), ("fclose", "b3_fclose"), ("fprintf", "b3_fprintf"),
    ("printf", "b3_printf"), ("sprintf", "b3_sprintf"), ("snprintf", "b3_snprintf"),
    ("sscanf", "b3_sscanf"), ("fflush", "b3_fflush"), ("perror", "b3_perror"),
    ("remainderf", "b3_remainderf"), ("remainder", "b3_remainder"),
    ("roundf", "b3_roundf"), ("round", "b3_round"), ("rintf", "b3_rintf"),
    ("rint", "b3_rint"), ("truncf", "b3_truncf"), ("trunc", "b3_trunc"),
    ("ceilf", "b3_ceilf"), ("ceil", "b3_ceil"), ("floorf", "b3_floorf"),
    ("floor", "b3_floor"), ("fabsf", "b3_fabsf"), ("fabs", "b3_fabs"),
    ("fmodf", "b3_fmodf"), ("fmod", "b3_fmod"), ("sqrtf", "b3_sqrtf"),
    ("sqrt", "b3_sqrt"), ("powf", "b3_powf"), ("pow", "b3_pow"),
    ("log10f", "b3_log10f"), ("log10", "b3_log10"),
    ("log2f", "b3_log2f"), ("log2", "b3_log2"), ("logf", "b3_logf"),
    ("log", "b3_log"), ("exp2f", "b3_exp2f"), ("exp2", "b3_exp2"),
    ("expf", "b3_expf"), ("exp", "b3_exp"), ("tan", "b3_tan"),
    ("cosf", "b3_cosf"), ("cos", "b3_cos"), ("sinf", "b3_sinf"),
    ("sin", "b3_sin"),
]

B3_INCLUDES = {
    '"cfgParser.h"': '"b3_cfgParser.h"', '"midi.h"': '"b3_midi.h"',
    '"main.h"': '"b3_main.h"', '"global_definitions.h"': '"b3_global_definitions.h"',
    '"global_inst.h"': '"b3_global_inst.h"', '"tonegen.h"': '"b3_tonegen.h"',
    '"vibrato.h"': '"b3_vibrato.h"', '"eqcomp.h"': '"b3_eqcomp.h"',
    '"overdrive.h"': '"b3_overdrive.h"', '"reverb.h"': '"b3_reverb.h"',
    '"whirl.h"': '"b3_whirl.h"',
}
for _b3_name in B3_FILES:
    INCLUDES[_b3_name] = B3_INCLUDES
COMPILED.update({_b3_name: B3_RENAMES for _b3_name in B3_FILES})

# The original drum machine and configuration parser are not used by side-show.
NOT_COMPILED = ["b3_drums.c"]


def rename(text: str, pairs) -> str:
    if not pairs:
        return text
    # longest first so FX_MASTER is not partially rewritten by FX_M... rules
    for old, new in sorted(pairs, key=lambda p: -len(p[0])):
        text = re.sub(r"\b" + re.escape(old) + r"\b", new, text)
    return text


def prepare_b3(text: str, name: str) -> str:
    """Drop freestanding-host libc headers and add the shared shim."""
    lines = []
    for line in text.splitlines(True):
        stripped = line.lstrip()
        if stripped.strip() in ("#include <stddef.h>", "#include <stdint.h>"):
            lines.append(line)
            continue
        if stripped.startswith("#include <"):
            continue
        if "_strnicmp" in line or "_stricmp" in line:
            continue
        lines.append(line)
    text = "".join(lines)
    if name == "b3_compat.h":
        text = ("/* Engine debug asserts are compiled out in the firmware. */\n"
                "#ifndef assert\n#define assert(x) ((void)0)\n#endif\n"
                "#ifndef isnan\n#define isnan(x) ((x) != (x))\n#endif\n") + text
    if name == "b3_tonegen.c":
        text = text.replace("int                 nofOscillators;",
                            "int                 nofOscillators = 0;")
    if name != "b3_compat.h":
        text = '#include "b3_compat.h"\n' + text
    return text


def main():
    for name, pairs in COMPILED.items():
        src = V / name
        if not src.exists():
            print("MISSING", src)
            continue
        text = src.read_text(encoding="utf-8", errors="replace")
        if name in B3_FILES:
            text = prepare_b3(text, name)
        for old, new in INCLUDES.get(name, {}).items():
            text = text.replace(old, new)
        text = rename(text, pairs)
        # Keep the source of truth readable: mark generated copies.
        text = "/* side-show: compiled copy of vendor/" + name + ". */\n" + text
        (FW / name).write_text(text, encoding="utf-8", newline="\n")
    for name in NOT_COMPILED:
        dst = FW / name
        if dst.exists():
            dst.unlink()
    print("prepared", len(COMPILED), "compiled files;", len(NOT_COMPILED), "left in vendor/")


if __name__ == "__main__":
    main()
