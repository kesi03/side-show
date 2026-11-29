/* side-show: compiled copy of vendor/ld_kit.c. */
/* SPDX-License-Identifier: Apache-2.0 – Copyright 2026 keste. VIBE FM SDK, see sdk/LICENSE and sdk/NOTICE. */
/*
 * LITTLE DRUMMER kit: 16 General MIDI drum slots. Each slot plays a loaded WAV
 * (converted to float in the control flow), a hit from the embedded ShittyKit
 * subset, or a synthesised fallback. DrumGizmo is the model: one slot per
 * instrument, velocity-sensitive, with choke groups for the hats.
 */
#include "ld_kit.h"
#include "builtin_kit.h"
#include "vibe_dsp.h"

const char *const LD_KIT_NAME[LD_KITS] = {
  "KICK", "KICK 2", "SNARE", "RIM", "CLAP", "HAT CLOSED", "HAT PEDAL", "HAT OPEN",
  "TOM LOW", "TOM MID", "TOM HI", "CRASH", "RIDE", "COWBELL", "SHAKER", "PERC"
};

const uint8_t LD_KIT_NOTE[LD_KITS] = {
  36, 35, 38, 37, 39, 42, 44, 46, 45, 47, 50, 49, 51, 56, 54, 60
};

int ld_kit_slot_for_note(int note)
{
  switch (note) {
    case 35: return 1;
    case 36: return 0;
    case 37: case 38: return 2;
    case 39: case 40: return 4;
    case 41: case 43: return 5;
    case 42: return 5;
    case 44: return 6;
    case 46: return 7;
    case 45: return 8;
    case 47: return 9;
    case 48: return 11;
    case 49: return 11;
    case 50: return 10;
    case 51: case 52: case 53: return 12;
    case 54: case 55: return 14;
    case 56: case 57: return 13;
    default:
      if (note < 35 || note > 95) return 15;
      return (note - 58) % 16;
  }
}

int ld_kit_pad_note(int pad)
{
  /* A 4x4 pad grid: kicks and snares in the bottom two rows, cymbals above. */
  static const uint8_t PADNOTE[LD_PADS] = {
    49, 51, 46, 56, 42, 44, 39, 54, 50, 47, 45, 36, 38, 40, 35, 37
  };
  if (pad < 0 || pad >= LD_PADS) pad = 0;
  return PADNOTE[pad];
}

typedef struct {
  int on, slot, kind, age, use_sample;
  float phase, phase2, inc, env, dec, lp, hp, pan, gain;
  float pos, rate;
  vd_noise noise;
} voice;

static float sr;
static voice v[LD_VOICES];
static uint32_t age_now;

static float sample[LD_KITS][LD_SAMPLE_MAX];
static volatile int sample_len[LD_KITS], sample_rate[LD_KITS], sample_ch[LD_KITS];
static volatile int sample_valid[LD_KITS];
static volatile int clear_req[LD_KITS], clear_ack[LD_KITS];

void ld_kit_init(float init_rate)
{
  int i, j;
  sr = init_rate > 1000.0f ? init_rate : 48000.0f;
  memset(v, 0, sizeof v);
  for (i = 0; i < LD_KITS; i++) {
    __atomic_store_n(&sample_len[i], 0, __ATOMIC_RELEASE);
    __atomic_store_n(&sample_ch[i], 0, __ATOMIC_RELEASE);
    __atomic_store_n(&sample_valid[i], 0, __ATOMIC_RELEASE);
  }
  /* The embedded DrumGizmo hits are the factory kit.  This runs in init,
   * before the audio flow starts; media-loaded WAVs replace a slot later. */
  for (i = 0; i < LD_BUILTIN_COUNT && i < LD_KITS; i++) {
    const ld_builtin_sample_t *b = &LD_BUILTIN[i];
    int frames = b->frames > LD_SAMPLE_MAX ? LD_SAMPLE_MAX : b->frames;
    float *dst = sample[i];
    for (j = 0; j < frames; j++) dst[j] = (float)b->data[j] * (1.0f / 32768.0f);
    __atomic_store_n(&sample_len[i], frames, __ATOMIC_RELEASE);
    __atomic_store_n(&sample_rate[i], LD_BUILTIN_RATE, __ATOMIC_RELEASE);
    __atomic_store_n(&sample_ch[i], 1, __ATOMIC_RELEASE);
    __atomic_store_n(&sample_valid[i], 1, __ATOMIC_RELEASE);
  }
}

void ld_kit_sample_begin(int slot)
{
  if (slot < 0 || slot >= LD_KITS) return;
  __atomic_store_n(&sample_valid[slot], 0, __ATOMIC_RELEASE);
  __atomic_fetch_add(&clear_req[slot], 1, __ATOMIC_RELEASE);
}

int ld_kit_sample_can_write(int slot)
{
  if (slot < 0 || slot >= LD_KITS) return 0;
  return __atomic_load_n(&clear_req[slot], __ATOMIC_ACQUIRE) ==
         __atomic_load_n(&clear_ack[slot], __ATOMIC_ACQUIRE);
}

float *ld_kit_sample_buf(int slot)
{
  if (slot < 0 || slot >= LD_KITS) return 0;
  return sample[slot];
}

void ld_kit_sample_commit(int slot, int frames, int rate, int channels)
{
  if (slot < 0 || slot >= LD_KITS) return;
  if (frames < 1) { ld_kit_sample_abort(slot); return; }
  if (channels < 1) channels = 1;
  if (channels > 2) channels = 2;
  if (rate < 1000) rate = (int)sr;
  __atomic_store_n(&sample_len[slot], frames, __ATOMIC_RELEASE);
  __atomic_store_n(&sample_rate[slot], rate, __ATOMIC_RELEASE);
  __atomic_store_n(&sample_ch[slot], channels, __ATOMIC_RELEASE);
  __atomic_store_n(&sample_valid[slot], 1, __ATOMIC_RELEASE);
}

void ld_kit_sample_abort(int slot)
{
  if (slot < 0 || slot >= LD_KITS) return;
  __atomic_store_n(&sample_len[slot], 0, __ATOMIC_RELEASE);
  __atomic_store_n(&sample_valid[slot], 0, __ATOMIC_RELEASE);
}

int ld_kit_sample_frames(int slot)
{
  if (slot < 0 || slot >= LD_KITS) return 0;
  return __atomic_load_n(&sample_len[slot], __ATOMIC_ACQUIRE);
}

void ld_kit_trigger(int note, int vel, float pan)
{
  int i, best = 0, kind;
  float vv, dec;
  if (vel < 1) return;
  if (vel > 127) vel = 127;
  kind = ld_kit_slot_for_note(note);
  for (i = 0; i < LD_VOICES; i++) if (!v[i].on) { best = i; break; }
  if (i == LD_VOICES) {
    int j, oldest = v[0].age;
    for (j = 1; j < LD_VOICES; j++) if (v[j].age < oldest) { oldest = v[j].age; best = j; }
  }
  voice *x = &v[best];
  x->on = 1; x->slot = kind; x->kind = kind; x->age = ++age_now;
  x->phase = 0.0f; x->phase2 = 0.25f; x->lp = 0.0f; x->hp = 0.0f;
  x->pos = 0.0f;
  x->noise.s = 0x9E3779B9u ^ ((uint32_t)note * 2654435761u) ^ age_now;
  vv = 0.28f + 0.72f * ((float)vel / 127.0f);
  x->gain = vv;
  x->pan = vd_clamp(pan, -1.0f, 1.0f);
  switch (kind) {
    case 0: case 1: dec = vd_coef(kind ? 0.16f : 0.30f, sr); break;
    case 5: dec = vd_coef(0.035f, sr); break;
    case 6: dec = vd_coef(0.055f, sr); break;
    case 7: dec = vd_coef(0.26f, sr); break;
    case 11: case 12: dec = vd_coef(kind == 11 ? 0.85f : 0.48f, sr); break;
    case 14: dec = vd_coef(0.055f, sr); break;
    case 3: dec = vd_coef(0.045f, sr); break;
    default: dec = vd_coef(kind >= 8 && kind <= 10 ? 0.22f : 0.14f, sr); break;
  }
  x->dec = dec;
  x->env = 1.0f;
  x->use_sample = 0;
  if (__atomic_load_n(&sample_valid[kind], __ATOMIC_ACQUIRE)) {
    int frames = __atomic_load_n(&sample_len[kind], __ATOMIC_ACQUIRE);
    int rate = __atomic_load_n(&sample_rate[kind], __ATOMIC_ACQUIRE);
    int ch = __atomic_load_n(&sample_ch[kind], __ATOMIC_ACQUIRE);
    if (frames > 0 && ch > 0) {
      x->use_sample = 1;
      x->rate = (float)rate / sr;
    }
  }
  /* Choke: a new closed hat cuts the other hats, as in a DrumGizmo midimap. */
  if (kind >= 5 && kind <= 7) {
    int k;
    for (k = 0; k < LD_VOICES; k++)
      if (k != best && v[k].on && v[k].kind >= 5 && v[k].kind <= 7) v[k].env *= 0.22f;
  }
}

static float synth_tick(voice *x, float dt)
{
  float t = 1.0f - x->env, s = 0.0f, n = vd_noise_next(&x->noise), hp;
  switch (x->kind) {
    case 0: case 1: {
      float f = (x->kind ? 74.0f : 48.0f) + (x->kind ? 95.0f : 135.0f) * x->env;
      x->inc = f / sr;
      x->phase += x->inc; if (x->phase >= 1.0f) x->phase -= 1.0f;
      s = vd_sin(x->phase) * 0.92f;
      if (t < 0.004f) s += n * (1.0f - t * 250.0f) * 0.30f;
      break;
    }
    case 2: case 3: { /* snare / rimshot */
      float f = x->kind == 2 ? 185.0f : 380.0f;
      x->inc = f / sr;
      x->phase += x->inc; if (x->phase >= 1.0f) x->phase -= 1.0f;
      x->lp += (n - x->lp) * 0.62f;
      hp = n - x->lp;
      s = vd_sin(x->phase) * 0.38f + hp * 0.62f;
      if (x->kind == 3) s *= x->env;
      break;
    }
    case 4: { /* clap: three short bursts and a tail */
      float g = (t < 0.009f || (t > 0.012f && t < 0.020f) || (t > 0.023f && t < 0.029f)) ? 1.0f : 0.30f;
      x->lp += (n - x->lp) * 0.55f;
      s = (n - x->lp) * g;
      break;
    }
    case 5: case 6: case 7: { /* hats */
      x->lp += (n - x->lp) * 0.42f;
      s = (n - x->lp) * 0.62f;
      x->phase += 0.037f; if (x->phase >= 1.0f) x->phase -= 1.0f;
      s += vd_sin(x->phase) * 0.09f;
      break;
    }
    case 8: case 9: case 10: { /* toms */
      float f = (x->kind == 8 ? 82.0f : x->kind == 9 ? 118.0f : 165.0f) * (0.62f + 0.55f * x->env);
      x->inc = f / sr;
      x->phase += x->inc; if (x->phase >= 1.0f) x->phase -= 1.0f;
      s = vd_sin(x->phase) + n * 0.07f;
      break;
    }
    case 11: case 12: { /* cymbals */
      x->lp += (n - x->lp) * 0.28f;
      x->phase += 0.021f; if (x->phase >= 1.0f) x->phase -= 1.0f;
      x->phase2 += 0.0337f; if (x->phase2 >= 1.0f) x->phase2 -= 1.0f;
      s = (n - x->lp) * 0.52f + vd_sin(x->phase) * 0.13f + vd_sin(x->phase2) * 0.09f;
      break;
    }
    case 13: { /* cowbell */
      float f = 540.0f / sr;
      x->phase += f; if (x->phase >= 1.0f) x->phase -= 1.0f;
      x->phase2 += f * 1.51f; if (x->phase2 >= 1.0f) x->phase2 -= 1.0f;
      s = (vd_square(x->phase, dt) + vd_square(x->phase2, dt)) * 0.25f;
      break;
    }
    case 14: { /* shaker */
      x->lp += (n - x->lp) * 0.76f;
      s = (n - x->lp) * 0.40f;
      break;
    }
    default: {
      float f = 330.0f * (0.7f + 0.6f * x->env);
      x->inc = f / sr;
      x->phase += x->inc; if (x->phase >= 1.0f) x->phase -= 1.0f;
      x->lp += (n - x->lp) * 0.50f;
      s = vd_sin(x->phase) * 0.55f + (n - x->lp) * 0.25f;
      break;
    }
  }
  return s * x->env;
}

void ld_kit_render(float *l, float *r, int n, const ld_kit_ctrl *c)
{
  float gain = c->gain, tone = vd_clamp(c->tone, 0.0f, 1.0f);
  float bright = 0.10f + 0.80f * tone;
  float dt = 1.0f / sr;
  int i, j, s;
  for (s = 0; s < LD_KITS; s++) {
    int req = __atomic_load_n(&clear_req[s], __ATOMIC_ACQUIRE);
    if (req != __atomic_load_n(&clear_ack[s], __ATOMIC_ACQUIRE)) {
      for (i = 0; i < LD_VOICES; i++) if (v[i].on && v[i].slot == s) v[i].on = 0;
      __atomic_store_n(&clear_ack[s], req, __ATOMIC_RELEASE);
    }
  }
  for (j = 0; j < n; j++) l[j] = r[j] = 0.0f;
  for (i = 0; i < LD_VOICES; i++) {
    voice *x = &v[i];
    float gl, gr, pan;
    if (!x->on) continue;
    pan = x->pan;
    gl = 0.7071f * (1.0f - pan * 0.65f);
    gr = 0.7071f * (1.0f + pan * 0.65f);
    if (x->use_sample) {
      int frames = __atomic_load_n(&sample_len[x->kind], __ATOMIC_ACQUIRE);
      int ch = __atomic_load_n(&sample_ch[x->kind], __ATOMIC_ACQUIRE);
      if (!frames || !__atomic_load_n(&sample_valid[x->kind], __ATOMIC_ACQUIRE)) { x->on = 0; continue; }
      for (j = 0; j < n; j++) {
        int idx;
        float a, b, f, vv;
        x->env *= x->dec;
        if (x->env < 0.0006f) { x->on = 0; break; }
        idx = (int)x->pos;
        if (idx < 0 || idx >= frames - 1) { x->on = 0; break; }
        f = x->pos - (float)idx;
        if (ch == 1) {
          a = sample[x->kind][idx]; b = sample[x->kind][idx + 1];
          vv = (a + (b - a) * f) * x->env * x->gain * gain;
          l[j] += vv * gl; r[j] += vv * gr;
        } else {
          float a0 = sample[x->kind][idx * 2], a1 = sample[x->kind][idx * 2 + 1];
          float b0 = sample[x->kind][idx * 2 + 2], b1 = sample[x->kind][idx * 2 + 3];
          vv = x->env * x->gain * gain;
          l[j] += (a0 + (b0 - a0) * f) * vv * gl;
          r[j] += (a1 + (b1 - a1) * f) * vv * gr;
        }
        x->pos += x->rate;
      }
    } else {
      for (j = 0; j < n; j++) {
        float sv;
        x->env *= x->dec;
        if (x->env < 0.0006f) { x->on = 0; break; }
        sv = synth_tick(x, dt) * x->gain * gain * (0.55f + 0.45f * bright);
        l[j] += sv * gl; r[j] += sv * gr;
      }
    }
  }
  for (j = 0; j < n; j++) {
    l[j] = vd_tanh(l[j] * 0.92f) * 0.88f;
    r[j] = vd_tanh(r[j] * 0.92f) * 0.88f;
  }
  (void)c->decay; /* decay is baked into each slot's envelope; kept for later per-slot control */
  (void)c->humanize;
}
