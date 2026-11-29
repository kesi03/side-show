#!/usr/bin/env python3
"""Build the common side-show patch bank from the copied factory tables.

The JSON is a readable patch bank, not a firmware dump:

  image   -- one shared banner picture
  motors  -- motor ids and their original instrument names
  patches -- one entry per factory patch, with its original name, source
             project, real factory parameters and a small effect snapshot

Each patch has an `image` field so it can carry its own picture later. The
factory bank leaves it null and uses the shared banner at the top instead.

Outputs:
  patches/side-show-patches.json   human-readable bank
  firmware/side-show/patches.h     generated C table for the firmware
  firmware/side-show/banner.png    the image shown at the top of the Editor
"""
from pathlib import Path
import base64
import json
import re
import struct
import zlib

ROOT = Path(__file__).resolve().parents[1]
PROJ = ROOT.parent
V = ROOT / "firmware" / "side-show" / "vendor"
FW = ROOT / "firmware" / "side-show"
PATCH_DIR = ROOT / "patches"

MOTORS = ["dx7", "opl3", "b3", "mda-piano", "mda-elpiano", "bar-rock",
          "quartet", "sf2", "fizzy-orange", "little-drummer", "dx10",
          "mda-sub-bass", "mda-jx10"]

SOURCES = {
    "dx7": "funky-train",
    "opl3": "opl3",
    "b3": "b3",
    "mda-piano": "mda-vibe",
    "mda-elpiano": "mda-vibe",
    "bar-rock": "bar-rock",
    "quartet": "quartet",
    "sf2": "sound-font-player",
    "fizzy-orange": "fizzy-orange",
    "little-drummer": "little-drummer",
    "dx10": "mda-vibe",
    "mda-sub-bass": "mda-vibe",
    "mda-jx10": "mda-vibe",
}

GM16 = ["Piano 1", "Piano 2", "EPiano 1", "EPiano 2", "Clav", "Vibes",
        "Organ 1", "Organ 2", "Guitar", "Bass", "Strings", "Ensemble",
        "Brass", "Reed", "Flute", "Synth Lead"]
DRUMS = ["KICK", "KICK 2", "SNARE", "RIM", "CLAP", "HAT CLOSED", "HAT PEDAL",
         "HAT OPEN", "TOM LOW", "TOM MID", "TOM HI", "CRASH", "RIDE",
         "COWBELL", "SHAKER", "PERC"]

FX_IDS = {
    "chorus": "chorus", "drive": "drive", "delay_mix": "delay",
    "reverb_mix": "reverb", "wah_mode": "wah", "wah_mix": "wah",
    "wah_res": "wah", "dimension": "chorus", "phaser": "chorus",
    "rotary": "rotary", "rot_speed": "rotary", "rot_mix": "rotary",
    "vib_depth": "tune", "comp": "drive", "sat_type": "drive",
}


def read(path):
    p = Path(path)
    return p.read_text(encoding="utf-8", errors="replace") if p.exists() else ""


def num(s, default=0.0):
    try:
        return float(str(s).strip().rstrip("f"))
    except (TypeError, ValueError):
        return float(default)


def ff(v, default=0.0):
    return round(max(0.0, min(1.0, num(v, default))), 4)


def split_csv(s):
    """Split a C initialiser line on commas outside quoted names/braces."""
    out, buf, quote, depth = [], [], False, 0
    for ch in s:
        if ch == '"':
            quote = not quote
        if not quote:
            if ch in "{[(":
                depth += 1
            elif ch in "}])":
                depth -= 1
            elif ch == "," and depth == 0:
                out.append("".join(buf).strip())
                buf = []
                continue
        buf.append(ch)
    if buf:
        out.append("".join(buf).strip())
    return out


def banner_png(width=480, height=72):
    """A small deterministic 70s banner, drawn without third-party modules."""
    rows = bytearray()
    for y in range(height):
        rows.append(0)
        for x in range(width):
            t = x / max(1, width - 1)
            v = y / max(1, height - 1)
            r = int(26 + 190 * t + 28 * (1 - v))
            g = int(18 + 92 * (1 - t) + 46 * v)
            b = int(14 + 34 * v + 20 * (1 - t))
            for cx in (80, 240, 400):
                d = ((x - cx) ** 2 + ((y - height // 2) * 3) ** 2) ** 0.5
                if 14 < d < 20 or 27 < d < 31:
                    r, g, b = 246, 190, 78
            rows.extend((min(255, r), min(255, g), min(255, b)))

    def chunk(tag, data):
        return (struct.pack(">I", len(data)) + tag + data +
                struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF))

    return (b"\x89PNG\r\n\x1a\n" +
            chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)) +
            chunk(b"IDAT", zlib.compress(bytes(rows), 9)) +
            chunk(b"IEND", b""))


def mda_table(marker):
    text = read(V / "presets_mda.h")
    pos = text.find(marker)
    if pos < 0:
        return []
    body = text[pos:]
    body = body[:body.find("};")]
    out = []
    for m in re.finditer(r'\{\s*"((?:[^"\\]|\\.)*)"\s*,\s*\{([^}]*)\}\s*\}', body):
        name = m.group(1)
        vals = [num(x) for x in re.findall(r"-?\d+(?:\.\d+)?f?", m.group(2))]
        out.append((name, vals))
    return out


def registrations():
    text = read(V / "registrations.h")
    pos = text.find("static const br_registration BR_REGISTRATIONS")
    if pos < 0:
        return []
    body = text[pos:]
    body = body[:body.find("\n};")]
    out = []
    for line in body.splitlines():
        s = line.strip()
        if not s.startswith("{") or '"' not in s:
            continue
        parts = split_csv(s[1:s.rfind("}")])
        if len(parts) < 16:
            continue
        name = parts[0].strip('"')
        vals = [num(x) for x in parts[1:16]]
        out.append((name, vals))
    return out


B3_FIELDS = ("vib", "vib_u", "vib_l", "perc", "perc_fast", "perc_soft",
             "perc_first", "clean", "drive", "out", "reverb", "swell",
             "master", "rotary", "rhythm", "bpm", "swing", "drum_level",
             "chord")
B3_DEFAULTS = (0, 0, 0, 0, 0, 0, 0, 1, 0.35, 0.85, 0.12, 1.0, 1.0, 1,
               0, 112, 0.12, 0.55, 0)


def b3_flat(u, l, p, field_values):
    """The 46 raw values used by the side-show B3 engine and Editor."""
    rows = list(u) + list(l) + list(p)
    while len(rows) < 27:
        rows.append(0.0)
    return [round(x, 6) for x in rows[:27] + list(field_values)]


def b3_presets():
    """Read all 24 raw B3 factory setups in their original order."""
    text = read(PROJ / "b3" / "firmware" / "b3" / "main.c")
    pos = text.find("static const b3_preset PRESETS")
    if pos < 0:
        return []
    body = text[pos:]
    body = body[:body.find("\n};")]
    out = []
    for m in re.finditer(r'\{\s*"([^"]+)"\s*,(.*?)(?=\n\s*\{\s*"|\Z)', body, re.S):
        name, f = m.group(1), m.group(2)

        def arr(key):
            a = re.search(r"\." + key + r"\s*=\s*\{([^}]*)\}", f)
            vals = [num(x) for x in re.findall(r"-?\d+(?:\.\d+)?f?", a.group(1))] if a else []
            vals += [0.0] * (9 - len(vals))
            return vals[:9]

        def one(key, default=0.0):
            a = re.search(r"\." + key + r"\s*=\s*(-?[\d.]+)f?", f)
            return num(a.group(1), default) if a else default

        fields = [one(key, default) for key, default in zip(B3_FIELDS, B3_DEFAULTS)]
        out.append((name, b3_flat(arr("u"), arr("l"), arr("p"), fields)))
    return out


def quartet_presets():
    text = read(V / "bowed.c")
    body = text[text.find("static const qt_preset PRESETS"):]
    body = body[:body.find("\n};")]
    pat = (r'\{\s*"([^"]+)"\s*,\s*([\d.]+)f?\s*,\s*([\d.]+)f?\s*,\s*'
           r'([\d.]+)f?\s*,\s*([\d.]+)f?\s*,\s*\{\s*([\d.]+)f?\s*,\s*([\d.]+)f?\s*\}\s*,\s*'
           r'\{\s*([\d.]+)f?\s*,\s*([\d.]+)f?\s*\}\s*,\s*([\d.]+)f?\s*,\s*(-?\d+)\s*,\s*'
           r'(-?[\d.]+)f?\s*,\s*(-?\d+)')
    out = []
    for m in re.finditer(pat, body):
        g = m.groups()
        out.append((g[0], [num(x) for x in g[1:]]))
    return out


def opl3_patches():
    """Original OPL3/FM recipes copied from the bar-fly upstream engine."""
    text = read(V / "fm.c")
    pos = text.find("static const fm_patch PATCHES[]")
    if pos < 0:
        return []
    body = text[pos:]
    body = body[:body.find("\n};")]
    out = []
    for m in re.finditer(r'\{\s*"([^"]+)"\s*,\s*(\d+)\s*,\s*\{(.*?)\}\s*,\s*&', body, re.S):
        name, nops, ops_body = m.group(1), int(m.group(2)), m.group(3)
        if name == "BAR FLY":             # the engine is OPL3, not its old host app
            name = "OPL3"
        ops = []
        for op in re.finditer(r"OPW?\(([^)]*)\)", ops_body):
            args = [int(x.strip()) for x in re.sub(r"/\*.*?\*/", "", op.group(1)).split(",")]
            while len(args) < 10:
                args.append(0)
            ops.append(args[:10])
        out.append((name, {"source": "opl3/fm.c", "nops": nops,
                           "operators": ops}))
    return out


def vforge():
    path = PROJ / "funky-train" / "patches" / "funk-masters-a.vforge.json"
    if not path.exists():
        return []
    return json.loads(path.read_text(encoding="utf-8")).get("patches", [])


def env_ms(values, fallback):
    a = list(values or fallback)
    while len(a) < 4:
        a.append(0)
    return [num(a[0]) / 1000.0, num(a[1]) / 1000.0,
            num(a[2]) / 100.0, num(a[3]) / 1000.0]


def vforge_params(patch):
    v = patch.get("vibe_fm") or {}
    kind = v.get("kind", "fm")
    fx = {}
    for key, amount in v.get("fx") or []:
        slot = FX_IDS.get(key)
        if slot and slot not in ("tune",):
            fx[slot] = ff(amount, fx.get(slot, 0.0))
    common = {"kind": kind, "level": ff(v.get("level", 1.0), 1.0),
              "octave": int(v.get("octave", 0)), "fx": fx}
    if kind == "fm":
        me = env_ms(v.get("m"), [1, 100, 0, 50])
        ce = env_ms(v.get("c"), [2, 160, 0, 90])
        p = [num(v.get("ratio", 1)), num(v.get("index", 1.5)),
             ff(v.get("fb", 0.02))] + me + ce + [ff(v.get("level", 1.0), 1.0)]
        common.update({"ratio": num(v.get("ratio", 1)),
                       "index": num(v.get("index", 1.5)),
                       "feedback": ff(v.get("fb", 0.02)),
                       "operator_levels": patch.get("levels", []),
                       "ratios": patch.get("ratios", []),
                       "algorithm": patch.get("algorithm"),
                       "character": patch.get("character", ""),
                       "mod_env": me, "carrier_env": ce})
        return common, p
    if kind == "va":
        ae = env_ms(v.get("amp"), [10, 600, 82, 350])
        p = [num(v.get("w1", 0)), num(v.get("w2", 1)), num(v.get("sub", 0)),
             num(v.get("detune", 0)), ff(v.get("cutoff", 0.5), 0.5),
             ff(v.get("res", 0.2)), ff(v.get("fenv", 0.3)),
             num(v.get("fdec", 300)) / 1000.0,
             num(v.get("fattack", 10)) / 1000.0] + ae + [ff(v.get("level", 1.0), 1.0)]
        common.update({"wave1": int(v.get("w1", 0)), "wave2": int(v.get("w2", 1)),
                       "sub": num(v.get("sub", 0)), "detune": num(v.get("detune", 0)),
                       "cutoff": ff(v.get("cutoff", 0.5), 0.5),
                       "res": ff(v.get("res", 0.2)), "fenv": ff(v.get("fenv", 0.3)),
                       "fdec": num(v.get("fdec", 300)) / 1000.0,
                       "fattack": num(v.get("fattack", 10)) / 1000.0,
                       "amp_env": ae})
        return common, p
    # organ: used for the funky-train bonus B3 patches
    draw = [ff(x) for x in (v.get("draw") or [])]
    ae = env_ms(v.get("amp"), [8, 120, 95, 180])
    p = draw[:9] + [0.0] * (9 - len(draw[:9])) + ae + [ff(v.get("level", 0.7), 0.7)]
    common.update({"draw": draw, "amp_env": ae,
                   "character": patch.get("character", "")})
    return common, p


def canonical_values(fx, level=0.8, octave=0):
    """[drive, chorus, reverb, delay, wah, rotary, level, tune]."""
    return [ff(fx.get("drive", 0.0)), ff(fx.get("chorus", 0.0)),
            ff(fx.get("reverb", 0.0)), ff(fx.get("delay", 0.0)),
            ff(fx.get("wah", 0.0)), ff(fx.get("rotary", 0.0)),
            ff(level, 0.8), round(max(0.0, min(1.0, (int(octave) + 2) / 4.0)), 4)]


def slug(s, i):
    s = re.sub(r"[^A-Za-z0-9]+", "-", s).strip("-").upper() or "PATCH"
    return f"{s}-{i:03d}"


def add_patch(bank, motor, engine, name, params, p, fx=None, level=0.8,
              octave=0, kind=3, source=None):
    source = source or SOURCES[motor]
    fx = fx or {}
    bank["patches"].append({
        "id": f"{source}:{slug(name, engine)}",
        "source": source,
        "name": name,
        "motor": motor,
        "engine": engine,
        "image": None,
        "kind": kind,
        "octave": int(octave),
        "params": params,
        "fx": fx,
        "values": canonical_values(fx, level, octave),
        "firmware_params": [round(x, 6) for x in p[:64]],
    })


def build_bank():
    bank = {
        "format": "side-show-patches/2",
        "version": "2.0.0",
        "name": "SIDE-SHOW factory bank",
        "description": ("Original factory names and parameters from every copied motor. "
                        "The banner is shared; a patch may add its own base64 image later."),
        "motors": [],
        "patches": [],
    }

    ft = vforge()
    dx_names, b3_bonus = [], []
    for p in ft:
        kind = (p.get("vibe_fm") or {}).get("kind", "fm")
        if kind == "organ":
            b3_bonus.append(p)
        else:
            dx_names.append(p["name"])
    for i, p in enumerate(ft):
        if (p.get("vibe_fm") or {}).get("kind") == "organ":
            continue
        params, flat = vforge_params(p)
        kind = 1 if params["kind"] == "va" else 0
        add_patch(bank, "dx7", i, p["name"], params, flat, params.get("fx", {}),
                  params.get("level", 1.0), params.get("octave", 0), kind)

    opl3 = opl3_patches()
    for i, (name, params) in enumerate(opl3):
        flat = [params["nops"]]
        for op in params["operators"]:
            flat.extend(op)
        add_patch(bank, "opl3", i, name, params, flat)

    def b3_info(vals, source):
        return {
            "source": source,
            "drawbars": {"upper": vals[0:9], "lower": vals[9:18],
                         "pedal": vals[18:27]},
            "vibrato": vals[27], "vibrato_upper": vals[28],
            "vibrato_lower": vals[29], "percussion": vals[30],
            "perc_fast": vals[31], "perc_soft": vals[32],
            "perc_first": vals[33], "clean": vals[34], "drive": vals[35],
            "output": vals[36], "reverb": vals[37], "swell": vals[38],
            "master": vals[39], "rotary": vals[40], "rhythm": vals[41],
            "bpm": vals[42], "swing": vals[43], "drum_level": vals[44],
            "chord": vals[45],
        }

    bp = b3_presets()
    b3_params = []
    for name, vals in bp:
        b3_params.append((name, vals, b3_info(vals, "b3/main.c")))
    for p in b3_bonus:
        params, flat = vforge_params(p)
        draw = [round(8.0 * x) for x in (params.get("draw") or [])[:9]]
        draw += [0] * (9 - len(draw))
        lower = [8, 8, 8, 8, 0, 0, 0, 0, 8]
        pedal = [8, 0, 0, 0, 0, 0, 0, 0, 0]
        fast = p["name"] == "BT ROTARY"
        fields = [0, 1, 0, 0, 1, 0, 0, 1,
                  ff((params.get("fx") or {}).get("drive", 0.2)), 0.90,
                  0.12, 1.0, 0.90, 2 if fast else 1, 0, 112, 0.12, 0.55, 2]
        vals = b3_flat(draw, lower, pedal, fields)
        params = dict(params)
        params.update(b3_info(vals, "funky-train/vibe_fm"))
        b3_params.append((p["name"], vals, params))
    b3_names = [x[0] for x in b3_params]
    for i, (name, vals, params) in enumerate(b3_params):
        # B3 master is applied by the real B3 engine after the effects, so the
        # channel fader stays at unity and only tone/effect snapshots are copied.
        fx = {"drive": ff(vals[35]), "reverb": ff(vals[37]),
              "rotary": ff(vals[40] / 2.0)}
        add_patch(bank, "b3", i, name, params, vals, fx, 1.0, 0, 2,
                  source="funky-train" if i >= len(bp) else None)

    for i, (name, vals) in enumerate(mda_table("MDA_PIANO_PRESETS[")):
        params = {"source": "mda-vibe/presets_mda.h", "controls": vals}
        add_patch(bank, "mda-piano", i, name, params, vals, {}, vals[8], 0, 3)
    for i, (name, vals) in enumerate(mda_table("MDA_EPIANO_PRESETS[")):
        params = {"source": "mda-vibe/presets_mda.h", "controls": vals}
        add_patch(bank, "mda-elpiano", i, name, params, vals, {}, vals[7], 0, 3)
    for i, (name, vals) in enumerate(mda_table("MDA_DX_PRESETS[")):
        params = {"source": "mda-vibe/presets_mda.h", "controls": vals}
        add_patch(bank, "dx10", i, name, params, vals, {}, 0.8, 0, 0)

    regs = registrations()
    reg_names = [r[0] for r in regs]
    for i, (name, vals) in enumerate(regs):
        # detune, bright, damping, body, volume, reverb, choir_a, choir_b,
        # sat_type, drive, phaser, chorus, flanger, rotary, crush
        params = {"source": "bar-rock/registrations.h", "bank":
                  "CLEAN" if i < 16 else "FX",
                  "detune": vals[0], "brightness": vals[1], "damping": vals[2],
                  "body": vals[3], "volume": vals[4], "reverb": vals[5],
                  "choir_a": vals[6], "choir_b": vals[7], "sat_type": vals[8],
                  "drive": vals[9], "phaser_mix": vals[10],
                  "chorus_mix": vals[11], "flanger_mix": vals[12],
                  "rotary_speed": vals[13], "crush_mix": vals[14]}
        fx = {"drive": ff(vals[9]), "chorus": ff(max(vals[11], vals[12])),
              "reverb": ff(vals[5]), "rotary": ff(vals[13] / 2.0)}
        add_patch(bank, "bar-rock", i, name, params, vals, fx, ff(vals[4], 0.8), 0, 3)

    qt = quartet_presets()
    qt_names = [q[0] for q in qt]
    for i, (name, vals) in enumerate(qt):
        params = {"source": "quartet/bowed.c", "pressure": vals[0],
                  "beta": vals[1], "bow": vals[2], "loop_pole": vals[3],
                  "body_f": [vals[4], vals[5]], "body_r": [vals[6], vals[7]],
                  "gain": vals[8], "strings": int(vals[9]),
                  "detune": vals[10], "octave": int(vals[11])}
        fx = {"reverb": 0.18, "chorus": 0.12 if int(vals[9]) > 1 else 0.0}
        add_patch(bank, "quartet", i, name, params, vals, fx,
                  ff(vals[8], 0.8), int(vals[11]), 3)

    for i, name in enumerate(GM16):
        add_patch(bank, "sf2", i, name,
                  {"source": "sound-font-player", "gm_program": i},
                  [], {}, 0.8, 0, 3)
    for i, name in enumerate(["FIZZY DEMO"]):
        add_patch(bank, "fizzy-orange", i, name,
                  {"source": "fizzy-orange/sfz.c", "package": "FIZZY ORANGE",
                   "instrument": "FIZZY DEMO", "sample": "DEMO SINE"},
                  [], {}, 0.8, 0, 3)
    for i, name in enumerate(DRUMS):
        add_patch(bank, "little-drummer", i, name,
                  {"source": "little-drummer/ld_kit.c", "gm_note":
                   [36, 35, 38, 37, 39, 42, 44, 46, 45, 47, 50, 49, 51, 56, 54, 60][i]},
                  [], {}, 0.8, 0, 3)

    sub_names = []
    for i in range(8):
        sub = [float(i & 3),
               round(0.35 + 0.06 * (i % 8), 6),
               round(0.30 + 0.05 * (i % 8), 6),
               round(0.55 + 0.04 * (i % 8), 6),
               round(0.35 + 0.05 * (i % 5), 6),
               round(0.40 + 0.04 * (i % 6), 6)]
        dx = [0.0, 0.45, 0.30, round(0.28 + 0.06 * (i % 5), 6), 0.0,
              0.230, 0.800, 0.050, 0.800, 0.900, 0.0, 0.500, 0.500,
              0.400, 0.0, 0.414]
        vals = sub + dx
        name = "SUB " + str(i + 1)
        sub_names.append(name)
        params = {"source": "mda-vibe/main.c", "engine": "SUB BASS",
                  "sub_controls": {"type": sub[0], "level": sub[1],
                                   "tune": sub[2], "dry": sub[3],
                                   "thresh": sub[4], "release": sub[5]},
                  "dx_controls": dx}
        add_patch(bank, "mda-sub-bass", i, name, params, vals, {}, 0.8, 0, 3)

    jx10 = mda_table("MDA_JX10_PRESETS[")[:64]
    for i, (name, vals) in enumerate(jx10):
        params = {"source": "mda-vibe/presets_mda.h", "engine": "JX10",
                  "controls": vals}
        add_patch(bank, "mda-jx10", i, name, params, vals, {}, 0.8, 0, 3)

    instruments = {
        "dx7": dx_names,
        "opl3": [n for n, _ in opl3],
        "b3": b3_names,
        "mda-piano": [n for n, _ in mda_table("MDA_PIANO_PRESETS[")],
        "mda-elpiano": [n for n, _ in mda_table("MDA_EPIANO_PRESETS[")],
        "bar-rock": reg_names,
        "quartet": qt_names,
        "sf2": GM16,
        "fizzy-orange": ["FIZZY DEMO"],
        "little-drummer": DRUMS,
        "dx10": [n for n, _ in mda_table("MDA_DX_PRESETS[")],
        "mda-sub-bass": sub_names,
        "mda-jx10": [n for n, _ in jx10],
    }
    bank["motors"] = [{"id": m, "source": SOURCES[m],
                       "instruments": instruments.get(m, [])} for m in MOTORS]
    return bank, instruments


def cstr(s):
    return json.dumps(str(s), ensure_ascii=True)


def write_header(bank, instruments, image, png):
    lines = [
        "/* Generated by tools/make_patches.py -- do not edit by hand.",
        " * Original factory names and parameters; see patches/side-show-patches.json. */",
        "#ifndef SS_PATCHES_H", "#define SS_PATCHES_H", "",
        f'#define SS_PATCH_IMAGE_MIME "{image["mime"]}"',
        f'#define SS_PATCH_IMAGE_B64 "{image["base64"]}"', "",
        "#define SS_MOTOR_COUNT " + str(len(MOTORS)),
        "#define SS_INSTR_MAX 64",
        "#define SS_PARAM_MAX 64",
        "#define SS_PATCH_COUNT " + str(len(bank["patches"])), "",
        ("typedef struct { const char *name; const char *source; "
         "const char *inst[SS_INSTR_MAX]; int ninst; } ss_motor_def;"),
        ("typedef struct { const char *id; const char *source; const char *name; "
         "int motor; int engine; int kind; int octave; const char *image; "
         "float v[8]; float p[SS_PARAM_MAX]; int np; } ss_patch_def;"), "",
        "static const ss_motor_def SS_MOTORS[SS_MOTOR_COUNT] = {",
    ]
    for m in MOTORS:
        names = instruments[m][:64]
        lines.append("  { " + cstr(m) + ", " + cstr(SOURCES[m]) + ", { " +
                     ", ".join(cstr(n) for n in names) + " }, " + str(len(names)) + " },")
    lines += ["};", "", "static const ss_patch_def SS_PATCHES[SS_PATCH_COUNT] = {"]
    midx = {m: i for i, m in enumerate(MOTORS)}
    for patch in bank["patches"]:
        vals = ", ".join(f"{x:.4f}f" for x in patch["values"])
        params = patch["firmware_params"]
        pvals = ", ".join(f"{x:.6f}f" for x in params)
        lines.append("  /* " + patch["source"] + " / " + patch["name"] + " */")
        lines.append("  { " + cstr(patch["id"]) + ", " + cstr(patch["source"]) + ", " +
                     cstr(patch["name"]) + ", " + str(midx[patch["motor"]]) + ", " +
                     str(patch["engine"]) + ", " + str(patch["kind"]) + ", " +
                     str(patch["octave"]) + ", 0, { " + vals + " }, { " +
                     pvals + " }, " + str(len(params)) + " },")
    lines += ["};", "", "#endif", ""]
    (FW / "patches.h").write_text("\n".join(lines), encoding="utf-8", newline="\n")


def main():
    PATCH_DIR.mkdir(parents=True, exist_ok=True)
    png = banner_png()
    (FW / "banner.png").write_bytes(png)
    image = {"mime": "image/png", "base64": base64.b64encode(png).decode("ascii")}
    bank, instruments = build_bank()
    bank["image"] = image
    (PATCH_DIR / "side-show-patches.json").write_text(
        json.dumps(bank, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    write_header(bank, instruments, image, png)
    kb = (PATCH_DIR / "side-show-patches.json").stat().st_size // 1024
    print(f"wrote {len(bank['patches'])} patches, {len(MOTORS)} motors, "
          f"bank {kb} KB, banner {len(png)} bytes")


if __name__ == "__main__":
    main()
