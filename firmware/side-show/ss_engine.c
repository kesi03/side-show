/* SIDE-SHOW motor registry.
 *
 * The patch bank carries the original factory parameters. This file maps them
 * onto the copied DSP snapshots and renders one motor at a time into a
 * channel's temporary stereo pair. Audio flow only below ss_motors_init().
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "side_show.h"
#include "mda_engine.h"
#include "mda_fx.h"
#include "bowed.h"
#include "harpsi.h"
#include "fm.h"
#include "sfz.h"
#include "ld_kit.h"
#include "patches.h"
#include "b3_compat.h"
#include "b3_global_definitions.h"
#include "b3_global_inst.h"
#include "b3_tonegen.h"
#include "b3_overdrive.h"
#include "b3_reverb.h"
#include "b3_whirl.h"
#include "b3_vibrato.h"

#define DX7_VOICES 24
#define DX7_OPS    6

static float pp(const ss_patch_def *p, int i, float fallback)
{
  return p && i >= 0 && i < p->np ? p->p[i] : fallback;
}

/* ------------------------------------------------------------------ DX7 / VA */
/* FM kind 0 is a clean-room six-operator voice driven by the funky-train
 * vibe_fm specs. Kind 1 is the virtual-analog section of the same bank. */
typedef struct {
  float phase[DX7_OPS], env[DX7_OPS];
  float freq[DX7_OPS], ca[DX7_OPS], cd[DX7_OPS], cr[DX7_OPS], level[DX7_OPS];
  float lp;
  int note, vel, on, va;
} dx7_voice;

static dx7_voice dx7v[DX7_VOICES];
static float dx7_sr = 48000.0f;
static int dx7_next;

static float env_time(float t, float lo, float hi)
{
  if (t < lo) t = lo;
  if (t > hi) t = hi;
  return t;
}

static void dx7_setup(dx7_voice *v, int note, int vel, int patch)
{
  const ss_patch_def *p = &SS_PATCHES[patch % SS_PATCH_COUNT];
  float f = vd_mtof(note) / dx7_sr;
  float ratio = pp(p, 0, 1.0f);
  float level = pp(p, 11, 1.0f);
  int i;
  if (ratio < 0.25f) ratio = 0.25f;
  if (ratio > 8.0f) ratio = 8.0f;
  for (i = 0; i < DX7_OPS; i++) {
    v->phase[i] = 0.0f;
    v->env[i] = 0.0f;
  }
  v->lp = 0.0f;
  v->note = note;
  v->vel = vel;
  v->on = 1;
  v->va = p->kind == 1 ? 1 : 0;

  if (v->va) {
    /* w1, w2, sub, detune, cutoff, res, fenv, fdec, fattack, amp A/D/S/R, level */
    float detune = pp(p, 3, 0.0f);
    float k = 1.0f + detune / 1200.0f;
    float at = env_time(pp(p, 9, 0.01f), 0.001f, 3.0f);
    float dt = env_time(pp(p, 10, 0.6f), 0.005f, 4.0f);
    float rt = env_time(pp(p, 12, 0.35f), 0.005f, 4.0f);
    for (i = 0; i < DX7_OPS; i++) v->level[i] = 0.0f;
    v->freq[0] = f;
    v->freq[1] = f * k;
    v->freq[2] = f * 0.5f;
    v->ca[0] = vd_coef(at, dx7_sr);
    v->cd[0] = vd_coef(dt, dx7_sr);
    v->cr[0] = vd_coef(rt, dx7_sr);
    v->level[3] = pp(p, 2, 0.0f);                 /* sub level */
    v->level[4] = pp(p, 4, 0.5f);                 /* cutoff */
    v->level[5] = pp(p, 6, 0.3f);                 /* filter envelope */
    v->cd[2] = vd_coef(env_time(pp(p, 7, 0.3f), 0.005f, 4.0f), dx7_sr);
    v->ca[2] = vd_coef(env_time(pp(p, 8, 0.01f), 0.001f, 3.0f), dx7_sr);
    v->level[0] = level;
    return;
  }

  {
    static const float MULT[DX7_OPS] = { 1.0f, 1.0f, 1.0f, 2.01f, 1.0f, 3.0f };
    /* Even operators are carriers, odd operators are their modulators. */
    for (i = 0; i < DX7_OPS; i++) {
      int carrier = (i % 2) == 0;
      int group = i / 2;
      float at, dt, rt;
      if (carrier) {
        at = env_time(pp(p, 7, 0.002f), 0.001f, 3.0f);
        dt = env_time(pp(p, 8, 0.16f), 0.005f, 6.0f);
        rt = env_time(pp(p, 10, 0.09f), 0.005f, 6.0f);
      } else {
        at = env_time(pp(p, 3, 0.001f), 0.001f, 3.0f);
        dt = env_time(pp(p, 4, 0.1f), 0.005f, 6.0f);
        rt = env_time(pp(p, 6, 0.06f), 0.005f, 6.0f);
      }
      v->freq[i] = f * ratio * MULT[i];
      v->ca[i] = vd_coef(at, dx7_sr);
      v->cd[i] = vd_coef(dt, dx7_sr);
      v->cr[i] = vd_coef(rt, dx7_sr);
      v->level[i] = level * (1.0f - 0.18f * group);
    }
  }
}

static float va_wave(float phase, int wave)
{
  float s;
  phase -= (int)phase;
  if (phase < 0.0f) phase += 1.0f;
  if (wave == 1) return phase < 0.5f ? vd_sin(phase * 2.0f) : 0.0f;
  if (wave == 2) {
    s = 2.0f * phase - 1.0f;
    return s < 0.0f ? 1.0f + 2.0f * s : 1.0f - 2.0f * s;
  }
  if (wave == 3) return phase < 0.25f ? 1.0f : -1.0f;
  return vd_sin(phase);
}

static float dx7_op(dx7_voice *v, int i, float mod)
{
  float target = v->on ? 1.0f : 0.0f;
  float c = target > v->env[i] ? v->ca[i] :
            (v->on ? v->cd[i] : v->cr[i]);
  v->env[i] = target + (v->env[i] - target) * c;
  v->phase[i] += v->freq[i];
  if (v->phase[i] >= 1.0f) v->phase[i] -= 1.0f;
  return vd_sin(v->phase[i] + mod) * v->env[i] * v->level[i];
}

static void dx7_render(float *l, float *r, int n, int patch)
{
  const ss_patch_def *p = &SS_PATCHES[patch % SS_PATCH_COUNT];
  float index = pp(p, 1, 1.9f);
  int k, frame;
  if (index < 0.0f) index = 0.0f;
  if (index > 12.0f) index = 12.0f;
  for (frame = 0; frame < n; frame++) {
    float sl = 0.0f, sr = 0.0f;
    for (k = 0; k < DX7_VOICES; k++) {
      dx7_voice *v = &dx7v[k];
      float amp;
      int a;
      if (!v->on && v->env[0] < 0.0004f && v->env[2] < 0.0004f &&
          v->env[4] < 0.0004f && v->env[1] < 0.0004f) continue;
      amp = (float)v->vel * (1.0f / 127.0f);
      if (v->va) {
        float x, cut, w1 = pp(p, 0, 0.0f), w2 = pp(p, 1, 1.0f);
        v->env[0] = (v->on ? 1.0f : 0.0f) +
                    (v->env[0] - (v->on ? 1.0f : 0.0f)) *
                    (v->on ? v->ca[0] : v->cr[0]);
        for (a = 0; a < 3; a++) {
          v->phase[a] += v->freq[a];
          if (v->phase[a] >= 1.0f) v->phase[a] -= 1.0f;
        }
        x = va_wave(v->phase[0], (int)w1) + va_wave(v->phase[1], (int)w2);
        x += vd_sin(v->phase[2]) * v->level[3];
        cut = v->level[4] + v->level[5] * v->env[0] * 0.35f;
        if (cut < 0.02f) cut = 0.02f;
        if (cut > 0.98f) cut = 0.98f;
        v->lp += (x - v->lp) * vd_coef(0.0008f + 0.03f * (1.0f - cut), dx7_sr);
        sl += v->lp * v->env[0] * amp;
        sr += v->lp * v->env[0] * amp;
      } else {
        float m0, m2, m4, c0, c2, c4, out;
        m0 = dx7_op(v, 1, 0.0f) * index;
        m2 = dx7_op(v, 3, 0.0f) * index * 0.6f;
        m4 = dx7_op(v, 5, 0.0f) * index * 0.4f;
        c0 = dx7_op(v, 0, m0);
        c2 = dx7_op(v, 2, m2);
        c4 = dx7_op(v, 4, m4);
        out = (c0 + 0.45f * c2 + 0.2f * c4) * amp;
        sl += out;
        sr += out;
      }
    }
    l[frame] += sl * 0.13f;
    r[frame] += sr * 0.13f;
  }
}

/* ------------------------------------------------------------------- B3 */
/* The complete copied B3 DSP: tone generator -> preamp -> reverb -> Leslie.
 * Its internal blocks are 64 samples, so side-show keeps a small remainder
 * buffer when the host asks for a different frame count. */
#define SS_B3_BLOCK BUFFER_SIZE_SAMPLES
typedef struct {
  b_instance inst;
  int ready;
  float applied[SS_B3_PARAMS];
  float tone[SS_B3_BLOCK], pre[SS_B3_BLOCK], rev[SS_B3_BLOCK];
  float out_l[SS_B3_BLOCK], out_r[SS_B3_BLOCK];
  float tmp_l[SS_B3_BLOCK], tmp_r[SS_B3_BLOCK];
  int buf_off;
  int key[128];                 /* MIDI note -> upper-manual tonegen key */
} ss_b3_state;

static ss_b3_state b3e;

static int b3_vib_value(int choice)
{
  static const int map[7] = { 0, VIB1, CHO1, VIB2, CHO2, VIB3, CHO3 };
  if (choice < 0) choice = 0;
  if (choice > 6) choice = 6;
  return map[choice];
}

static int b3_rotary_value(int choice)
{
  static const int map[3] = { WHIRL_STOP, WHIRL_SLOW, WHIRL_FAST };
  if (choice < 0) choice = 0;
  if (choice > 2) choice = 2;
  return map[choice];
}

static int b3_note_key(int note)
{
  if (note < 36 || note > 96) return -1;
  return note - 36;
}

static unsigned int b3_bar(float v)
{
  int n = (int)(v + 0.5f);
  if (n < 0) n = 0;
  if (n > 8) n = 8;
  return (unsigned int)n;
}

void ss_b3_apply_all(void)
{
  float v[SS_B3_PARAMS], cur[SS_B3_PARAMS];
  unsigned int u[9], l[9], p[9];
  int i, j, changed = 0;
  if (!b3e.ready) return;
  for (i = 0; i < SS_B3_PARAMS; i++) {
    v[i] = ss_b3_q(ss_aget(&ss_a_b3[i]));
    cur[i] = b3e.applied[i];
    if (v[i] != cur[i]) changed = 1;
  }
  if (!changed) return;
  for (j = 0; j < 9; j++) {
    u[j] = b3_bar(v[SS_B3_U1 + j]);
    l[j] = b3_bar(v[SS_B3_L1 + j]);
    p[j] = b3_bar(v[SS_B3_P1 + j]);
  }
  setDrawBars(&b3e.inst, UPPER_MANUAL, u);
  setDrawBars(&b3e.inst, LOWER_MANUAL, l);
  setDrawBars(&b3e.inst, PEDAL_BOARD, p);
  setManualGain(b3e.inst.synth, UPPER_MANUAL, 1.0f);
  setManualGain(b3e.inst.synth, LOWER_MANUAL, 1.0f);
  setManualGain(b3e.inst.synth, PEDAL_BOARD, 1.0f);

  b3e.inst.synth->swellPedalGain =
    b3e.inst.synth->outputLevelTrim * vd_clamp(v[SS_B3_SWELL], 0.0f, 1.5f);
  setVibrato(b3e.inst.synth, b3_vib_value((int)(v[SS_B3_VIB] + 0.5f)));
  setVibratoUpper(b3e.inst.synth, v[SS_B3_VIB_UPPER] >= 0.5f ? 1 : 0);
  setVibratoLower(b3e.inst.synth, v[SS_B3_VIB_LOWER] >= 0.5f ? 1 : 0);
  setPercussionEnabled(b3e.inst.synth, v[SS_B3_PERC] >= 0.5f ? 1 : 0);
  setPercussionFast(b3e.inst.synth, v[SS_B3_PERC_FAST] >= 0.5f ? 1 : 0);
  setPercussionVolume(b3e.inst.synth, v[SS_B3_PERC_SOFT] >= 0.5f ? 1 : 0);
  setPercussionFirst(b3e.inst.synth, v[SS_B3_PERC_FIRST] >= 0.5f ? 1 : 0);
  setClean(b3e.inst.preamp, v[SS_B3_CLEAN] >= 0.5f ? 1 : 0);
  fsetInputGain(b3e.inst.preamp, 0.15f + 0.85f * vd_clamp(v[SS_B3_DRIVE], 0.0f, 1.0f));
  fsetOutputGain(b3e.inst.preamp, vd_clamp(v[SS_B3_OUTPUT], 0.0f, 1.0f));
  setReverbMix(b3e.inst.reverb, vd_clamp(v[SS_B3_REVERB], 0.0f, 1.0f));
  setRevSelect(b3e.inst.whirl, b3_rotary_value((int)(v[SS_B3_ROTARY] + 0.5f)));
  for (i = 0; i < SS_B3_PARAMS; i++) b3e.applied[i] = v[i];
}

void ss_b3_apply_one(int idx, float value)
{
  (void)value;
  if (idx >= 0 && idx < SS_B3_PARAMS) b3e.applied[idx] = -1.0e30f;
  ss_b3_apply_all();
}

static void b3_note_on(int note, int vel)
{
  int key = b3_note_key(note);
  if (!b3e.ready || key < 0) return;
  if (note >= 0 && note < 128) b3e.key[note] = key;
  oscKeyOn(b3e.inst.synth, (unsigned char)key, (unsigned char)key);
  if (vel < 1) oscKeyOff(b3e.inst.synth, (unsigned char)key, (unsigned char)key);
}

static void b3_note_off(int note)
{
  int key;
  if (!b3e.ready || note < 0 || note >= 128) return;
  key = b3e.key[note];
  b3e.key[note] = -1;
  if (key >= 0) oscKeyOff(b3e.inst.synth, (unsigned char)key, (unsigned char)key);
}

static void b3_all_off(void)
{
  int i;
  if (!b3e.ready) return;
  for (i = 0; i < 128; i++) {
    if (b3e.key[i] >= 0)
      oscKeyOff(b3e.inst.synth, (unsigned char)b3e.key[i], (unsigned char)b3e.key[i]);
    b3e.key[i] = -1;
  }
}

static void b3_render_block(void)
{
  oscGenerateFragment(b3e.inst.synth, b3e.tone, SS_B3_BLOCK);
  preamp(b3e.inst.preamp, b3e.tone, b3e.pre, SS_B3_BLOCK);
  reverb(b3e.inst.reverb, b3e.pre, b3e.rev, SS_B3_BLOCK);
  whirlProc3(b3e.inst.whirl, b3e.rev,
             b3e.out_l, b3e.out_r, b3e.tmp_l, b3e.tmp_r, SS_B3_BLOCK);
}

static void b3_render(float *l, float *r, int n)
{
  float master;
  int done = 0, i_loop;
  if (!b3e.ready) return;
  ss_b3_apply_all();
  master = vd_clamp(ss_b3_q(ss_aget(&ss_a_b3[SS_B3_MASTER])), 0.0f, 2.0f);
  while (done < n) {
    int take;
    if (b3e.buf_off >= SS_B3_BLOCK) {
      b3_render_block();
      b3e.buf_off = 0;
    }
    take = SS_B3_BLOCK - b3e.buf_off;
    if (take > n - done) take = n - done;
    for (i_loop = 0; i_loop < take; i_loop++) {
      l[done + i_loop] += b3e.out_l[b3e.buf_off + i_loop] * master;
      r[done + i_loop] += b3e.out_r[b3e.buf_off + i_loop] * master;
    }
    b3e.buf_off += take;
    done += take;
  }
}

static void b3_init(float sr)
{
  int i;
  memset(&b3e, 0, sizeof b3e);
  SampleRateD = sr > 1000.0f ? (double)sr : 48000.0;
  b3e.inst.reverb = allocReverb();
  b3e.inst.whirl = allocWhirl();
  b3e.inst.synth = allocTonegen();
  b3e.inst.preamp = allocPreamp();
  if (!b3e.inst.synth || !b3e.inst.preamp ||
      !b3e.inst.reverb || !b3e.inst.whirl) return;
  initToneGenerator(b3e.inst.synth, 0);
  initVibrato(b3e.inst.synth, 0);
  initPreamp(b3e.inst.preamp, 0);
  initReverb(b3e.inst.reverb, 0, SampleRateD);
  initWhirl(b3e.inst.whirl, 0, SampleRateD);
  setDrawBars(&b3e.inst, UPPER_MANUAL, defaultPresetUpperManual);
  setDrawBars(&b3e.inst, LOWER_MANUAL, defaultPresetLowerManual);
  setDrawBars(&b3e.inst, PEDAL_BOARD, defaultPresetPedalBoard);
  for (i = 0; i < 128; i++) b3e.key[i] = -1;
  for (i = 0; i < SS_B3_PARAMS; i++) b3e.applied[i] = -1.0e30f;
  b3e.buf_off = SS_B3_BLOCK;
  b3e.ready = 1;
  ss_b3_apply_all();
}

/* ------------------------------------------------------- additive organ (SF2) */
/* sound-font-player keeps its GM names and program numbering. The copied SF2
 * loader is large; this small voice keeps every factory patch audible. */
#define ORGAN_VOICES 24
typedef struct { int note, vel, on; float phase, env; } organ_voice;
static organ_voice org[ORGAN_VOICES];
static float organ_sr = 48000.0f;
static int org_next;

static void organ_note_on(int note, int vel)
{
  organ_voice *v = &org[org_next++ % ORGAN_VOICES];
  v->note = note; v->vel = vel; v->on = 1; v->phase = 0.0f; v->env = 0.0f;
}

static void organ_note_off(int note)
{
  int i;
  for (i = 0; i < ORGAN_VOICES; i++) if (org[i].on && org[i].note == note) org[i].on = 0;
}

static void organ_render(float *l, float *r, int n, int patch)
{
  static const float DRAW[9] = { 1.0f, 0.62f, 0.48f, 0.7f, 0.4f, 0.33f, 0.26f, 0.18f, 0.12f };
  const ss_patch_def *p = &SS_PATCHES[patch % SS_PATCH_COUNT];
  float draw[9];
  int k, j, frame;
  for (j = 0; j < 9; j++) draw[j] = pp(p, j, DRAW[j]);
  for (frame = 0; frame < n; frame++) {
    float out = 0.0f;
    for (k = 0; k < ORGAN_VOICES; k++) {
      organ_voice *v = &org[k];
      float target = v->on ? 1.0f : 0.0f;
      float c = vd_coef(v->on ? 0.008f : 0.11f, organ_sr);
      v->env = target + (v->env - target) * c;
      if (v->env < 0.0004f) continue;
      v->phase += vd_mtof(v->note) / organ_sr;
      if (v->phase >= 1.0f) v->phase -= 1.0f;
      for (j = 0; j < 9; j++) {
        float ph = v->phase * (float)(j + 1);
        ph -= (int)ph;
        out += vd_sin(ph) * draw[j];
      }
      out *= v->env * ((float)v->vel / 127.0f);
    }
    l[frame] += out * 0.022f;
    r[frame] += out * 0.022f;
  }
}

/* bar-fly's fm.c asks its host for control atoms; side-show publishes them
 * from its own parameters so the real OPL3/FM motor runs unmodified. */
int barfly_ctrl_atom(int id)
{
  static const int PATCH_VAL[FM_C_COUNT] = {
    1200, 1000, 60, 800, 0, 100, 700, 1000, 1000, 1000, 250, 900, 100, 3000
  };
  if (id < 0 || id >= FM_C_COUNT) return 0;
  return PATCH_VAL[id];
}

void ss_motors_init(float sr)
{
  dx7_sr = sr;
  organ_sr = sr;
  mda_piano_init(sr);
  mda_epiano_init(sr);
  mda_dx_init(sr);
  mda_sub_init(sr);
  mda_jx10_init(sr);
  b3_init(sr);
  br_harpsi_init(sr);
  qt_bowed_init(sr);
  fm_init(sr);
  fo_init(sr);
  fo_audio_reset(sr);
  ld_kit_init(sr);
}

void ss_motors_note_on(int motor, int note, int vel, int patch)
{
  int v = vel < 1 ? 1 : vel;
  switch (motor) {
  case SS_M_DX7: dx7_setup(&dx7v[dx7_next++ % DX7_VOICES], note, v, patch); break;
  case SS_M_OPL3:
    fm_set_patch(SS_PATCHES[patch % SS_PATCH_COUNT].engine %
                 (fm_patch_count() > 0 ? fm_patch_count() : 1));
    fm_note_on(note, v);
    break;
  case SS_M_B3: b3_note_on(note, v); break;
  case SS_M_SF2: organ_note_on(note, v); break;
  case SS_M_MDA_PIANO: mda_piano_note_on(note, v); break;
  case SS_M_MDA_ELPIANO: mda_epiano_note_on(note, v); break;
  case SS_M_DX10: mda_dx_note_on(note, v); break;
  case SS_M_MDA_SUB_BASS: mda_dx_note_on(note - 12, v); break;
  case SS_M_MDA_JX10: mda_jx10_note_on(note, v); break;
  case SS_M_BAR_ROCK: br_harpsi_note_on(note, v); break;
  case SS_M_QUARTET: qt_bowed_note_on(note, note, v, note % QT_CHAIRS); break;
  case SS_M_FIZZY: fo_queue(FO_MSG_ON, note, v); break;
  case SS_M_DRUMMER: ld_kit_trigger(note, v, 0.0f); break;
  default: break;
  }
}

void ss_motors_note_off(int motor, int note)
{
  switch (motor) {
  case SS_M_DX7: {
    int i;
    for (i = 0; i < DX7_VOICES; i++) if (dx7v[i].on && dx7v[i].note == note) dx7v[i].on = 0;
    break;
  }
  case SS_M_OPL3: fm_note_off(note); break;
  case SS_M_B3: b3_note_off(note); break;
  case SS_M_SF2: organ_note_off(note); break;
  case SS_M_MDA_PIANO: mda_piano_note_off(note); break;
  case SS_M_MDA_ELPIANO: mda_epiano_note_off(note); break;
  case SS_M_DX10: mda_dx_note_off(note); break;
  case SS_M_MDA_SUB_BASS: mda_dx_note_off(note - 12); break;
  case SS_M_MDA_JX10: mda_jx10_note_off(note); break;
  case SS_M_BAR_ROCK: br_harpsi_note_off(note); break;
  case SS_M_QUARTET: qt_bowed_note_off(note); break;
  case SS_M_FIZZY: fo_queue(FO_MSG_OFF, note, 0); break;
  default: break;
  }
}

void ss_motors_all_off(void)
{
  int i;
  for (i = 0; i < DX7_VOICES; i++) dx7v[i].on = 0;
  for (i = 0; i < ORGAN_VOICES; i++) org[i].on = 0;
  fm_all_off();
  b3_all_off();
  mda_piano_all_off();
  mda_epiano_all_off();
  mda_dx_all_off();
  mda_sub_all_off();
  mda_jx10_all_off();
  br_harpsi_all_off();
  qt_bowed_all_off();
  fo_queue(FO_MSG_ALL_OFF, 0, 0);
}

void ss_motors_render(int motor, float *l, float *r, int n, int patch)
{
  static float tmp_l[VIBE_MAX_BLOCK], tmp_r[VIBE_MAX_BLOCK];
  const ss_patch_def *p = &SS_PATCHES[patch % SS_PATCH_COUNT];
  mda_piano_ctrl pc;
  mda_epiano_ctrl ec;
  mda_dx_ctrl dc;
  mda_sub_ctrl sc;
  mda_jx10_ctrl jc;
  br_harpsi_ctrl hc;
  qt_ctrl qc;
  fm_ctrl fc;
  fo_ctrl_t oc;
  ld_kit_ctrl kc;
  const qt_preset *qp;
  int i_loop;
  switch (motor) {
  case SS_M_DX7: dx7_render(l, r, n, patch); break;
  case SS_M_OPL3:
    fc.index = 1200; fc.decay = 1000; fc.feedback = 60; fc.harmonic = 800;
    fc.detune = 0; fc.sub = 100; fc.brightness = 700; fc.attack = 1000;
    fc.release = 1000; fc.velocity = 1000; fc.spread = 250; fc.volume = 900;
    fc.vib_depth = 100; fc.vib_rate = 3000;
    fm_render(l, r, n, &fc);
    break;
  case SS_M_B3: b3_render(l, r, n); break;
  case SS_M_SF2: organ_render(l, r, n, patch); break;
  case SS_M_MDA_PIANO:
    pc.decay = pp(p, 0, 0.5f); pc.release = pp(p, 1, 0.5f);
    pc.hardness = pp(p, 2, 0.5f); pc.vel_hard = pp(p, 3, 0.5f);
    pc.muffle = pp(p, 4, 0.5f); pc.vel_muffle = pp(p, 5, 0.5f);
    pc.vel_curve = pp(p, 6, 0.5f); pc.stereo = pp(p, 7, 0.5f);
    pc.poly = pp(p, 8, 0.6f); pc.fine = pp(p, 9, 0.5f);
    pc.random = pp(p, 10, 0.2f); pc.stretch = pp(p, 11, 0.4f);
    mda_piano_render(l, r, n, &pc);
    break;
  case SS_M_MDA_ELPIANO:
    ec.decay = pp(p, 0, 0.5f); ec.release = pp(p, 1, 0.5f);
    ec.hardness = pp(p, 2, 0.5f); ec.treble = pp(p, 3, 0.5f);
    ec.modulation = pp(p, 4, 0.5f); ec.lfo_rate = pp(p, 5, 0.65f);
    ec.vel_sens = pp(p, 6, 0.25f); ec.stereo = pp(p, 7, 0.5f);
    ec.poly = pp(p, 8, 0.6f); ec.fine = pp(p, 9, 0.5f);
    ec.random = pp(p, 10, 0.2f); ec.drive = pp(p, 11, 0.0f);
    mda_epiano_render(l, r, n, &ec);
    break;
  case SS_M_DX10:
    dc.att = pp(p, 0, 0.0f); dc.dec = pp(p, 1, 0.5f);
    dc.rel = pp(p, 2, 0.44f); dc.ratio_coarse = pp(p, 3, 0.842f);
    dc.ratio_fine = pp(p, 4, 0.329f); dc.mod_att = pp(p, 5, 0.23f);
    dc.mod_dec = pp(p, 6, 0.8f); dc.mod_sus = pp(p, 7, 0.05f);
    dc.mod_rel = pp(p, 8, 0.8f); dc.vel_sens = pp(p, 9, 0.9f);
    dc.vibrato = pp(p, 10, 0.0f); dc.octave = pp(p, 11, 0.5f);
    dc.fine = pp(p, 12, 0.5f); dc.richness = pp(p, 13, 0.447f);
    dc.through = pp(p, 14, 0.0f); dc.lfo_rate = pp(p, 15, 0.414f);
    mda_dx_render(l, r, n, &dc);
    break;
  case SS_M_MDA_SUB_BASS:
    /* SUB BASS is the mda DX10 voice one octave down through mda subSynth.
     * The copied subSynth expects its four modes as 0..1; the factory patch
     * keeps the original raw 0..3, so divide by the DSP's 3.5 mapping. */
    dc.att = pp(p, 6, 0.0f); dc.dec = pp(p, 7, 0.45f);
    dc.rel = pp(p, 8, 0.30f); dc.ratio_coarse = pp(p, 9, 0.28f);
    dc.ratio_fine = pp(p, 10, 0.0f); dc.mod_att = pp(p, 11, 0.23f);
    dc.mod_dec = pp(p, 12, 0.80f); dc.mod_sus = pp(p, 13, 0.05f);
    dc.mod_rel = pp(p, 14, 0.80f); dc.vel_sens = pp(p, 15, 0.90f);
    dc.vibrato = pp(p, 16, 0.0f); dc.octave = pp(p, 17, 0.5f);
    dc.fine = pp(p, 18, 0.5f); dc.richness = pp(p, 19, 0.40f);
    dc.through = pp(p, 20, 0.0f); dc.lfo_rate = pp(p, 21, 0.414f);
    mda_dx_render(tmp_l, tmp_r, n, &dc);
    sc.type = pp(p, 0, 0.0f) / 3.5f;
    sc.level = pp(p, 1, 0.5f); sc.tune = pp(p, 2, 0.5f);
    sc.dry = pp(p, 3, 0.7f); sc.thresh = pp(p, 4, 0.5f);
    sc.release = pp(p, 5, 0.5f);
    mda_sub_render(tmp_l, tmp_r, n, &sc);
    for (i_loop = 0; i_loop < n; i_loop++) {
      l[i_loop] += tmp_l[i_loop];
      r[i_loop] += tmp_r[i_loop];
    }
    break;
  case SS_M_MDA_JX10:
    jc.osc_mix = pp(p, 0, 0.5f); jc.osc_tune = pp(p, 1, 0.5f);
    jc.osc_fine = pp(p, 2, 0.5f); jc.glide = pp(p, 3, 0.5f);
    jc.glide_rate = pp(p, 4, 0.5f); jc.glide_bend = pp(p, 5, 0.5f);
    jc.vcf_freq = pp(p, 6, 0.5f); jc.vcf_reso = pp(p, 7, 0.5f);
    jc.vcf_env = pp(p, 8, 0.5f); jc.vcf_lfo = pp(p, 9, 0.5f);
    jc.vcf_vel = pp(p, 10, 0.5f); jc.vcf_att = pp(p, 11, 0.5f);
    jc.vcf_dec = pp(p, 12, 0.5f); jc.vcf_sus = pp(p, 13, 0.5f);
    jc.vcf_rel = pp(p, 14, 0.5f); jc.env_att = pp(p, 15, 0.5f);
    jc.env_dec = pp(p, 16, 0.5f); jc.env_sus = pp(p, 17, 0.5f);
    jc.env_rel = pp(p, 18, 0.5f); jc.lfo_rate = pp(p, 19, 0.5f);
    jc.vibrato = pp(p, 20, 0.5f); jc.noise = pp(p, 21, 0.5f);
    jc.octave = pp(p, 22, 0.5f); jc.tuning = pp(p, 23, 0.5f);
    mda_jx10_render(tmp_l, tmp_r, n, &jc);
    for (i_loop = 0; i_loop < n; i_loop++) {
      l[i_loop] += tmp_l[i_loop];
      r[i_loop] += tmp_r[i_loop];
    }
    break;
  case SS_M_BAR_ROCK:
    hc.detune = pp(p, 0, 6.0f); hc.brightness = pp(p, 1, 0.82f);
    hc.damping = pp(p, 2, 0.85f); hc.body = pp(p, 3, 0.6f);
    hc.volume = pp(p, 4, 1.0f); hc.reverb = pp(p, 5, 0.28f);
    hc.choir_a = pp(p, 6, 1.0f); hc.choir_b = pp(p, 7, 1.0f);
    br_harpsi_render(l, r, n, &hc);
    break;
  case SS_M_QUARTET:
    qp = qt_preset_at(p->engine);
    qc.volume = 0.7f; qc.pressure = qp->pressure; qc.position = 0.5f;
    qc.speed = 0.5f; qc.rosin = 0.25f; qc.vib_rate = 5.0f;
    qc.vib_depth = 0.2f; qc.body = 0.5f; qc.bridge = 0.4f;
    qc.room = 0.18f; qc.rv_decay = 0.5f; qc.rv_damp = 0.4f;
    qc.chorus_mix = 0.12f; qc.chorus_rate = 1.2f; qc.chorus_depth = 0.4f;
    qc.delay_mix = 0.0f; qc.delay_time = 0.25f; qc.delay_fb = 0.2f;
    qc.echo_mix = 0.0f; qc.echo_time = 0.33f; qc.echo_fb = 0.2f;
    qc.detune = qp->detune; qc.unison = (float)qp->strings;
    qc.attack = 0.04f; qc.release = 0.3f;
    qc.level[0] = 1.0f; qc.level[1] = 0.8f; qc.level[2] = 0.7f; qc.level[3] = 0.6f;
    qc.preset[0] = p->engine % QT_PRESET_COUNT;
    qc.preset[1] = p->engine % QT_PRESET_COUNT;
    qc.preset[2] = p->engine % QT_PRESET_COUNT;
    qc.preset[3] = p->engine % QT_PRESET_COUNT;
    qc.style[0] = 0; qc.style[1] = 0; qc.style[2] = 0; qc.style[3] = 0;
    qt_bowed_ctrl(&qc);
    qt_bowed_render(l, r, n);
    break;
  case SS_M_FIZZY:
    oc.volume = p->v[6]; oc.attack = 0.2f + 1.8f * p->v[0];
    oc.release = 0.2f + 1.8f * p->v[3]; oc.sustain = 0.6f;
    oc.velocity = 1.0f; oc.tune = 0.0f; oc.spread = 0.25f;
    oc.octave = p->octave; oc.transpose = 0;
    oc.instr = p->engine % FO_MAX_INSTR;
    fo_render(l, r, n, &oc);
    break;
  case SS_M_DRUMMER:
    kc.gain = p->v[6]; kc.tone = 0.6f; kc.decay = 0.4f; kc.humanize = 0.1f;
    ld_kit_render(l, r, n, &kc);
    break;
  default: break;
  }
}

void ss_motors_ctrl(int motor, int patch, const int *fx, int master)
{
  (void)fx; (void)master;
  if (motor == SS_M_B3) ss_b3_apply_all();
  if (motor == SS_M_OPL3)
    fm_set_patch(SS_PATCHES[patch % SS_PATCH_COUNT].engine %
                 (fm_patch_count() > 0 ? fm_patch_count() : 1));
}
