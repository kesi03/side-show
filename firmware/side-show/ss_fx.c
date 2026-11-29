/* SIDE-SHOW effect rack dispatcher. Every rack copied from the source apps is
 * compiled in; the canonical sixteen slots map onto each rack's own controls.
 * Audio flow only. SPDX-License-Identifier: Apache-2.0
 */
#include "side_show.h"
#include "mda_fx.h"
#include "fx_barfly.h"
#include "fx_wah.h"
#include "fx_barrock.h"
#include "fx_sf2.h"

static float ss_fx_sr = 48000.0f;

void ss_fx_init(float sr)
{
  ss_fx_sr = sr;
  mda_fx_init(sr);
  bfx_init(sr);
  vf_fx_init(sr);
  br_fx_init(sr);
  sfx_init(sr);
}

static float amt(const int *v, int i)
{
  if (i < 0 || i >= SS_FX_PARAMS) return 0.0f;
  return (float)v[i] * 0.001f;
}

static void run_mda(float *l, float *r, int n, const int *v)
{
  mda_fx_ctrl c;
  c.reverb_mix = amt(v, SS_FXD_REVERB);
  c.sat_type = amt(v, SS_FXD_DRIVE) > 0.0f ? 2.0f : 0.0f;
  c.drive = amt(v, SS_FXD_DRIVE);
  c.rotary_on = amt(v, SS_FXD_ROTARY) > 0.0f ? 1.0f : 0.0f;
  c.rotary_speed = 1.0f + amt(v, SS_FXD_ROTARY) * 1.99f;
  c.rotary_depth = 0.6f;
  c.rotary_drive = 0.2f;
  c.rotary_balance = 0.5f;
  c.phaser_mix = amt(v, SS_FXD_PHASER);
  c.phaser_rate = 0.3f + 5.0f * amt(v, SS_FXD_PHASER);
  c.chorus_mix = amt(v, SS_FXD_CHORUS);
  c.chorus_rate = 0.5f + 4.0f * amt(v, SS_FXD_CHORUS);
  c.flanger_mix = amt(v, SS_FXD_FLANGER);
  c.trem_depth = amt(v, SS_FXD_TREM);
  c.pan_depth = amt(v, SS_FXD_PAN);
  c.ring_mix = amt(v, SS_FXD_RING);
  c.crush_mix = amt(v, SS_FXD_CRUSH);
  c.delay_type = amt(v, SS_FXD_DELAY) > 0.0f ? 1.0f : 0.0f;
  c.delay_mix = amt(v, SS_FXD_DELAY);
  c.delay_ms = 80.0f + 160.0f * amt(v, SS_FXD_DELAY);
  c.delay_fb = amt(v, SS_FXD_FEEDBACK);
  c.voc_mix = 0.0f; c.voc_in = 0.0f; c.voc_out = 0.5f;
  c.voc_hi_thru = 0.0f; c.voc_hi_band = 0.0f; c.voc_env = 0.5f;
  c.voc_q = 0.5f; c.voc_mid_freq = 0.5f; c.voc_quality = 0.0f;
  c.talk_mix = 0.0f; c.talk_wet = 0.5f; c.talk_dry = 0.5f;
  c.talk_swap = 0.0f; c.talk_quality = 0.5f;
  mda_fx_process(NULL, NULL, l, r, n, &c);
}

static void run_opl3(float *l, float *r, int n, const int *v)  /* copied OPL3 rack */
{
  int a[BFX_COUNT];
  int i;
  for (i = 0; i < BFX_COUNT; i++) a[i] = 0;
  a[BFX_DRIVE] = v[SS_FXD_DRIVE];
  a[BFX_SAT_TYPE] = v[SS_FXD_DRIVE] > 0 ? 2 : 0;
  a[BFX_PHASER_MIX] = v[SS_FXD_PHASER];
  a[BFX_CHORUS_MIX] = v[SS_FXD_CHORUS];
  a[BFX_FLANGER_MIX] = v[SS_FXD_FLANGER];
  a[BFX_TREM_DEPTH] = v[SS_FXD_TREM];
  a[BFX_PAN_DEPTH] = v[SS_FXD_PAN];
  a[BFX_ROTARY_ON] = v[SS_FXD_ROTARY] > 0 ? 1 : 0;
  a[BFX_ROTARY_SPEED] = 1000 + v[SS_FXD_ROTARY];
  a[BFX_DELAY_TYPE] = v[SS_FXD_DELAY] > 0 ? 1 : 0;
  a[BFX_DELAY_MIX] = v[SS_FXD_DELAY];
  a[BFX_DELAY_FB] = v[SS_FXD_FEEDBACK];
  a[BFX_REVERB_TYPE] = v[SS_FXD_REVERB] > 0 ? 1 : 0;
  a[BFX_REVERB_MIX] = v[SS_FXD_REVERB];
  a[BFX_WAH_MIX] = v[SS_FXD_WAH];
  a[BFX_RING_MIX] = v[SS_FXD_RING];
  a[BFX_CRUSH_MIX] = v[SS_FXD_CRUSH];
  a[BFX_EQ_BASS] = v[SS_FXD_LOW];
  a[BFX_EQ_MID] = v[SS_FXD_MID];
  a[BFX_EQ_TREBLE] = v[SS_FXD_HIGH];
  a[BFX_MASTER] = 900;
  bfx_process(l, r, n, a);
}

static void run_wah(float *l, float *r, int n, const int *v)
{
  vf_fx_params p;
  vf_coeff c;
  int in[SS_LOOP_TICKS];
  int i;
  for (i = 0; i < n && i < SS_LOOP_TICKS; i++) in[i] = (int)(l[i] * 1000.0f);
  p.wah_mode = v[SS_FXD_WAH] > 0 ? 2 : 0;
  p.wah_speed = 2000; p.wah_depth = 700; p.wah_res = 5000;
  p.wah_low = 300; p.wah_high = 2600; p.wah_attack = 200; p.wah_release = 300;
  p.wah_mix = v[SS_FXD_WAH];
  p.les_on = v[SS_FXD_ROTARY] > 0 ? 1 : 0;
  p.les_speed = 1000 + v[SS_FXD_ROTARY];
  p.les_ramp = 400; p.les_balance = 500; p.les_depth = 700; p.les_drive = 200;
  p.drive = v[SS_FXD_DRIVE]; p.gate = 0; p.comp = 0;
  p.eq_bass = v[SS_FXD_LOW] - 500; p.eq_mid = v[SS_FXD_MID] - 500;
  p.eq_treble = v[SS_FXD_HIGH] - 500;
  p.mod_type = v[SS_FXD_PHASER] > 0 ? 3 : (v[SS_FXD_CHORUS] > 0 ? 1 : 0);
  p.mod_rate = 1200; p.mod_depth = 600; p.mod_mix = v[SS_FXD_PHASER] + v[SS_FXD_CHORUS];
  p.delay_mix = v[SS_FXD_DELAY]; p.delay_ms = 180; p.delay_fb = v[SS_FXD_FEEDBACK];
  p.reverb_mix = v[SS_FXD_REVERB]; p.reverb_room = 600; p.master = 900;
  p.wah_voicing = 0; p.wah_shape = 0; p.wah_sens = 700;
  p.wah_hold = 100; p.wah_drive = 200;
  vf_fx_prepare(&p);
  vf_fx_copy(&c);
  {
    float mono[SS_LOOP_TICKS];
    for (i = 0; i < n && i < SS_LOOP_TICKS; i++) mono[i] = (float)in[i] * 0.001f;
    vf_fx_process(mono, l, r, n, &c);
  }
}

static void run_barrock(float *l, float *r, int n, const int *v)
{
  br_fx_ctrl c;
  c.sat_type = v[SS_FXD_DRIVE] > 0 ? 2.0f : 0.0f;
  c.drive = amt(v, SS_FXD_DRIVE);
  c.rotary_on = v[SS_FXD_ROTARY] > 0 ? 1.0f : 0.0f;
  c.rotary_speed = 1.0f + 1.99f * amt(v, SS_FXD_ROTARY);
  c.rotary_depth = 0.7f; c.rotary_drive = 0.2f; c.rotary_balance = 0.5f;
  c.phaser_mix = amt(v, SS_FXD_PHASER); c.phaser_rate = 1.5f;
  c.chorus_mix = amt(v, SS_FXD_CHORUS); c.chorus_rate = 1.1f;
  c.flanger_mix = amt(v, SS_FXD_FLANGER);
  c.trem_depth = amt(v, SS_FXD_TREM); c.pan_depth = amt(v, SS_FXD_PAN);
  c.ring_mix = amt(v, SS_FXD_RING); c.crush_mix = amt(v, SS_FXD_CRUSH);
  c.delay_type = v[SS_FXD_DELAY] > 0 ? 1.0f : 0.0f;
  c.delay_mix = amt(v, SS_FXD_DELAY); c.delay_ms = 160.0f;
  c.delay_fb = amt(v, SS_FXD_FEEDBACK);
  br_fx_process(l, r, n, &c);
}

static void run_sf2(float *l, float *r, int n, const int *v)
{
  int a[SFX_COUNT];
  a[SFX_DRIVE] = v[SS_FXD_DRIVE];
  a[SFX_CHORUS] = v[SS_FXD_CHORUS];
  a[SFX_DELAY] = v[SS_FXD_DELAY];
  a[SFX_FEEDBACK] = v[SS_FXD_FEEDBACK];
  a[SFX_REVERB] = v[SS_FXD_REVERB];
  a[SFX_DECAY] = 600;
  a[SFX_TREMOLO] = v[SS_FXD_TREM];
  a[SFX_TONE] = v[SS_FXD_HIGH];
  sfx_process(l, r, n, a);
}

void ss_fx_process(float *l, float *r, int n, int rack, const int *v)
{
  int i;
  float master = 0.35f + 0.65f * amt(v, SS_FXD_MASTER);
  switch (rack) {
  case SS_FX_MDA: run_mda(l, r, n, v); break;
  case SS_FX_OPL3: run_opl3(l, r, n, v); break;
  case SS_FX_WAH: run_wah(l, r, n, v); break;
  case SS_FX_BARROCK: run_barrock(l, r, n, v); break;
  case SS_FX_SF2: run_sf2(l, r, n, v); break;
  case SS_FX_STACK:
    run_mda(l, r, n, v);
    run_wah(l, r, n, v);
    break;
  default: break;
  }
  for (i = 0; i < n; i++) {
    l[i] = vd_clamp(l[i] * master, -0.98f, 0.98f);
    r[i] = vd_clamp(r[i] * master, -0.98f, 0.98f);
    /* DC blocker, shared by every rack. */
    if (i > 0) {
      static float px_l, px_r, py_l, py_r;
      float yl = l[i] - px_l + 0.997f * py_l;
      float yr = r[i] - px_r + 0.997f * py_r;
      px_l = l[i]; px_r = r[i]; py_l = yl; py_r = yr;
      l[i] = yl; r[i] = yr;
    }
  }
  (void)ss_fx_sr;
}
