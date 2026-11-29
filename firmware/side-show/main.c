/* SIDE-SHOW -- eight-channel performance firmware for VIBE FM.
 *
 * Keys, pads, MIDI and the DAW all play at once. Eight channels each own a
 * motor, a factory patch, a level/pan and a live / record / loop mode. Ten song
 * blocks overlay the channels. Five copied effect racks share sixteen slots.
 *
 * Two flows: the control flow (vibe_on_init / event / draw) owns all host calls
 * and publishes <= 32-bit values; the audio flow owns every DSP state and only
 * reads snapshots and a single-writer command ring.
 *
 * SPDX-License-Identifier: Apache-2.0 (side-show glue); see vendor/ for the
 * licences of the copied motor and effect DSP.
 */
#include "vibe.h"
#include "vibe_dsp.h"
#include "vibe_gfx.h"
#include "side_show.h"
#include "patches.h"

/* The SDK provides these in vibe_sdk.c; it does not ship libc headers. */
extern int strlen(const char *s);
extern int strcmp(const char *a, const char *b);
extern int strtol(const char *s, char **end, int base);

VIBE_PARALLEL_AUDIO

/* ---- cross-flow snapshots (control writes, audio reads) -------------------- */
volatile int ss_a_motor[SS_CHANNELS];
volatile int ss_a_patch[SS_CHANNELS];
volatile int ss_a_mode[SS_CHANNELS];
volatile int ss_a_level[SS_CHANNELS];
volatile int ss_a_pan[SS_CHANNELS];
volatile int ss_a_flags[SS_CHANNELS];
volatile int ss_a_oct[SS_CHANNELS];
volatile int ss_a_b3[SS_B3_PARAMS];
volatile int ss_a_fx[SS_FX_PARAMS];
volatile int ss_a_rack;
volatile int ss_a_master;
volatile int ss_a_tempo;
volatile int ss_a_run;
volatile int ss_a_block_req;
volatile int ss_a_block_cur;
volatile int ss_a_tick;
volatile int ss_a_status_dirty;

int ss_aget(const volatile int *p) { return __atomic_load_n(p, __ATOMIC_ACQUIRE); }
void ss_aset(volatile int *p, int v) { __atomic_store_n(p, v, __ATOMIC_RELEASE); }
int ss_scaled(float v)
{
  float x = v * 1000.0f + (v >= 0.0f ? 0.5f : -0.5f);
  if (x > 100000.0f) x = 100000.0f;
  if (x < -100000.0f) x = -100000.0f;
  return (int)x;
}
float ss_q(int v) { return (float)v * 0.001f; }
int ss_b3_scaled(float v)
{
  float x = v * 1000.0f + (v >= 0.0f ? 0.5f : -0.5f);
  if (x > 400000.0f) x = 400000.0f;
  if (x < -400000.0f) x = -400000.0f;
  return (int)x;
}
float ss_b3_q(int v) { return (float)v * 0.001f; }

/* ---- command ring: control writes, audio reads ----------------------------- */
static ss_cmd cmdq[SS_CMD_RING];
static volatile uint32_t cmd_w, cmd_r;

void ss_cmd_push(const ss_cmd *c)
{
  uint32_t w = cmd_w;
  if (!c || w - cmd_r >= SS_CMD_RING) return;
  cmdq[w % SS_CMD_RING] = *c;
  VIBE_RELEASE();
  cmd_w = w + 1;
}

/* ---- parameters ----------------------------------------------------------- */
static const char *const MOTOR_CHOICES[SS_M_COUNT] = {
  "DX7", "OPL3", "B3", "mda Piano", "mda ePiano", "Bar Rock", "Quartet",
  "SF2", "Fizzy Orange", "Little Drummer", "DX10", "mda SubBass", "mda JX10"
};
static const char *const RACK_CHOICES[SS_FX_COUNT] = {
  "BYPASS", "mda", "OPL3", "wah-wah", "bar-rock", "SF2", "STACK"
};
static const char *const MODE_CHOICES[SS_MODE_COUNT] = { "LIVE", "RECORD", "LOOP" };
static const char *const B3_OFF_ON[2] = { "OFF", "ON" };
static const char *const B3_VIB[7] = {
  "OFF", "VIB1", "CHO1", "VIB2", "CHO2", "VIB3", "CHO3"
};
static const char *const B3_ROTARY[3] = { "STOP", "SLOW", "FAST" };
static const char *const B3_RHYTHM[8] = {
  "JAZZ RIDE", "SHUFFLE", "BOSSA", "FUNK", "GOSPEL", "ROCK", "LATIN", "BALLAD"
};
static const char *const B3_CHORD[8] = {
  "MAJ", "MIN", "7TH", "M7", "MAJ7", "SUS4", "DIM", "6/9"
};
static const char *const BLOCK_CHOICES[SS_BLOCKS] = {
  "INTRO", "VERSE", "CHORUS", "SOLO", "MIDDLE", "BRIDGE", "OUTRO", "BREAK",
  "BUILD", "AMBIENCE"
};
static const char *const CH_CHOICES[SS_CHANNELS] = {
  "1", "2", "3", "4", "5", "6", "7", "8"
};
static const char *const FX_IDS[SS_FX_PARAMS] = {
  "fx_drive", "fx_chorus", "fx_phaser", "fx_flanger", "fx_trem", "fx_pan",
  "fx_delay", "fx_feedback", "fx_reverb", "fx_wah", "fx_rotary", "fx_crush",
  "fx_ring", "fx_low", "fx_mid", "fx_high"
};
static const char *const FX_NAMES[SS_FX_PARAMS] = {
  "DRIVE", "CHORUS", "PHASER", "FLANGER", "TREM", "PAN", "DELAY", "FEEDBACK",
  "REVERB", "WAH", "ROTARY", "CRUSH", "RING", "LOW", "MID", "HIGH"
};
static const int FX_DEFS[SS_FX_PARAMS] = {
  120, 220, 0, 0, 0, 0, 140, 180, 280, 0, 0, 0, 0, 500, 500, 500
};

#define P(id_, name_, min_, max_, def_, unit_, steps_, choices_) \
  = { id_, name_, min_, max_, def_, unit_, steps_, choices_ }
#define BP(idx_, id_, name_, lo_, hi_, def_, steps_, choices_) \
  [P_B3(idx_)] P(id_, name_, lo_, hi_, def_, "", steps_, choices_)

/* The same 46 controls, names and ranges as firmware/b3/main.c. They are
 * always published so an Editor or a DAW card can show the B3 voice in full. */
#define B3_PARAM_LIST \
  BP(SS_B3_U1,       "b3_u16",     "B3 U 16'",     0, 8, 8,    0, 0), \
  BP(SS_B3_U2,       "b3_u5_13",   "B3 U 5 1/3'",  0, 8, 8,    0, 0), \
  BP(SS_B3_U3,       "b3_u8",      "B3 U 8'",      0, 8, 6,    0, 0), \
  BP(SS_B3_U4,       "b3_u4",      "B3 U 4'",      0, 8, 0,    0, 0), \
  BP(SS_B3_U5,       "b3_u2_23",   "B3 U 2 2/3'",  0, 8, 0,    0, 0), \
  BP(SS_B3_U6,       "b3_u2",      "B3 U 2'",      0, 8, 0,    0, 0), \
  BP(SS_B3_U7,       "b3_u1_35",   "B3 U 1 3/5'",  0, 8, 0,    0, 0), \
  BP(SS_B3_U8,       "b3_u1_13",   "B3 U 1 1/3'",  0, 8, 0,    0, 0), \
  BP(SS_B3_U9,       "b3_u1",      "B3 U 1'",      0, 8, 0,    0, 0), \
  BP(SS_B3_L1,       "b3_l16",     "B3 L 16'",     0, 8, 8,    0, 0), \
  BP(SS_B3_L2,       "b3_l5_13",   "B3 L 5 1/3'",  0, 8, 8,    0, 0), \
  BP(SS_B3_L3,       "b3_l8",      "B3 L 8'",      0, 8, 8,    0, 0), \
  BP(SS_B3_L4,       "b3_l4",      "B3 L 4'",      0, 8, 8,    0, 0), \
  BP(SS_B3_L5,       "b3_l2_23",   "B3 L 2 2/3'",  0, 8, 0,    0, 0), \
  BP(SS_B3_L6,       "b3_l2",      "B3 L 2'",      0, 8, 0,    0, 0), \
  BP(SS_B3_L7,       "b3_l1_35",   "B3 L 1 3/5'",  0, 8, 0,    0, 0), \
  BP(SS_B3_L8,       "b3_l1_13",   "B3 L 1 1/3'",  0, 8, 0,    0, 0), \
  BP(SS_B3_L9,       "b3_l1",      "B3 L 1'",      0, 8, 8,    0, 0), \
  BP(SS_B3_P1,       "b3_p32",     "B3 P 32'",     0, 8, 8,    0, 0), \
  BP(SS_B3_P2,       "b3_p16",     "B3 P 16'",     0, 8, 0,    0, 0), \
  BP(SS_B3_P3,       "b3_p8",      "B3 P 8'",      0, 8, 0,    0, 0), \
  BP(SS_B3_P4,       "b3_p4",      "B3 P 4'",      0, 8, 0,    0, 0), \
  BP(SS_B3_P5,       "b3_p2_23",   "B3 P 2 2/3'",  0, 8, 0,    0, 0), \
  BP(SS_B3_P6,       "b3_p2",      "B3 P 2'",      0, 8, 0,    0, 0), \
  BP(SS_B3_P7,       "b3_p1_35",   "B3 P 1 3/5'",  0, 8, 0,    0, 0), \
  BP(SS_B3_P8,       "b3_p1_13",   "B3 P 1 1/3'",  0, 8, 0,    0, 0), \
  BP(SS_B3_P9,       "b3_p1",      "B3 P 1'",      0, 8, 0,    0, 0), \
  BP(SS_B3_VIB,      "b3_vibrato", "B3 Vibrato",   0, 6, 0,    7, B3_VIB), \
  BP(SS_B3_VIB_UPPER,"b3_vib_upper","B3 Vib upper",0, 1, 1,    2, B3_OFF_ON), \
  BP(SS_B3_VIB_LOWER,"b3_vib_lower","B3 Vib lower",0, 1, 0,    2, B3_OFF_ON), \
  BP(SS_B3_PERC,     "b3_percussion","B3 Percussion",0,1,0,    2, B3_OFF_ON), \
  BP(SS_B3_PERC_FAST,"b3_perc_fast","B3 Perc fast", 0, 1, 1,   2, B3_OFF_ON), \
  BP(SS_B3_PERC_SOFT,"b3_perc_soft","B3 Perc soft", 0, 1, 0,   2, B3_OFF_ON), \
  BP(SS_B3_PERC_FIRST,"b3_perc_first","B3 Perc first",0,1,0,   2, B3_OFF_ON), \
  BP(SS_B3_CLEAN,    "b3_clean",   "B3 Clean preamp",0,1,1,    2, B3_OFF_ON), \
  BP(SS_B3_DRIVE,    "b3_drive",   "B3 Drive",      0, 1, 0.35f, 0, 0), \
  BP(SS_B3_OUTPUT,   "b3_output",  "B3 Output",     0, 1, 0.85f, 0, 0), \
  BP(SS_B3_REVERB,   "b3_reverb",  "B3 Reverb",     0, 1, 0.12f, 0, 0), \
  BP(SS_B3_SWELL,    "b3_swell",   "B3 Swell",      0, 1.5f, 1.0f, 0, 0), \
  BP(SS_B3_MASTER,   "b3_master",  "B3 Master",     0, 2, 1.0f,  0, 0), \
  BP(SS_B3_ROTARY,   "b3_rotary",  "B3 Rotary",     0, 2, 1,    3, B3_ROTARY), \
  BP(SS_B3_RHYTHM,   "b3_rhythm",  "B3 Rhythm",     0, 7, 0,    8, B3_RHYTHM), \
  BP(SS_B3_BPM,      "b3_bpm",     "B3 Tempo",      20, 400, 112, 0, 0), \
  BP(SS_B3_SWING,    "b3_swing",   "B3 Swing",      0, 0.75f, 0.12f, 0, 0), \
  BP(SS_B3_DRUM_LEVEL,"b3_drum_level","B3 Drum level",0,1,0.55f,0,0), \
  BP(SS_B3_CHORD,    "b3_chord",   "B3 Chord",      0, 7, 0,    8, B3_CHORD)

static const vibe_param PARAMS[P_COUNT] = {
  [P_MOTOR]     P("motor", "Motor", 0, SS_M_COUNT - 1, 0, "", SS_M_COUNT, MOTOR_CHOICES),
  [P_PATCH]     P("patch", "Patch", 0, SS_PATCH_COUNT - 1, 0, "", 0, 0),
  [P_FX_RACK]   P("fx_rack", "Effect rack", 0, SS_FX_COUNT - 1, 0, "", SS_FX_COUNT, RACK_CHOICES),
  [P_TEMPO]     P("tempo", "Tempo", 20, 400, 120, "bpm", 0, 0),
  [P_RUN]       P("run", "Run", 0, 1, 0, "", 2, 0),
  [P_BLOCK]     P("block", "Block", 0, SS_BLOCKS - 1, 0, "", SS_BLOCKS, BLOCK_CHOICES),
  [P_BLOCK_BARS] P("block_bars", "Block bars", 1, 16, 4, "bars", 0, 0),
  [P_BLOCK_AUTO] P("block_auto", "Auto advance", 0, 1, 1, "", 2, 0),
  [P_REC_QUANT] P("rec_quant", "Record quantise", 1, 4, 4, "steps", 0, 0),
  [P_LOOP_BARS] P("loop_bars", "Loop bars", 1, 16, 4, "bars", 0, 0),
  [P_MASTER]    P("master", "Master", 0, 1, 0.8f, "", 0, 0),
  [P_MIX_SELECT] P("mix_select", "Selected channel", 1, SS_CHANNELS, 1, "", SS_CHANNELS, CH_CHOICES),
  [P_FX0 + 0]  P(FX_IDS[0],  FX_NAMES[0],  0, 1000, FX_DEFS[0],  "", 0, 0),
  [P_FX0 + 1]  P(FX_IDS[1],  FX_NAMES[1],  0, 1000, FX_DEFS[1],  "", 0, 0),
  [P_FX0 + 2]  P(FX_IDS[2],  FX_NAMES[2],  0, 1000, FX_DEFS[2],  "", 0, 0),
  [P_FX0 + 3]  P(FX_IDS[3],  FX_NAMES[3],  0, 1000, FX_DEFS[3],  "", 0, 0),
  [P_FX0 + 4]  P(FX_IDS[4],  FX_NAMES[4],  0, 1000, FX_DEFS[4],  "", 0, 0),
  [P_FX0 + 5]  P(FX_IDS[5],  FX_NAMES[5],  0, 1000, FX_DEFS[5],  "", 0, 0),
  [P_FX0 + 6]  P(FX_IDS[6],  FX_NAMES[6],  0, 1000, FX_DEFS[6],  "", 0, 0),
  [P_FX0 + 7]  P(FX_IDS[7],  FX_NAMES[7],  0, 1000, FX_DEFS[7],  "", 0, 0),
  [P_FX0 + 8]  P(FX_IDS[8],  FX_NAMES[8],  0, 1000, FX_DEFS[8],  "", 0, 0),
  [P_FX0 + 9]  P(FX_IDS[9],  FX_NAMES[9],  0, 1000, FX_DEFS[9],  "", 0, 0),
  [P_FX0 + 10] P(FX_IDS[10], FX_NAMES[10], 0, 1000, FX_DEFS[10], "", 0, 0),
  [P_FX0 + 11] P(FX_IDS[11], FX_NAMES[11], 0, 1000, FX_DEFS[11], "", 0, 0),
  [P_FX0 + 12] P(FX_IDS[12], FX_NAMES[12], 0, 1000, FX_DEFS[12], "", 0, 0),
  [P_FX0 + 13] P(FX_IDS[13], FX_NAMES[13], 0, 1000, FX_DEFS[13], "", 0, 0),
  [P_FX0 + 14] P(FX_IDS[14], FX_NAMES[14], 0, 1000, FX_DEFS[14], "", 0, 0),
  [P_FX0 + 15] P("fx_master", "FX master", 0, 1000, 900, "", 0, 0),
#define CH_PARAMS(N) \
  [P_CH_MOTOR(N)] P("ch_" #N "_motor", "CH" #N " motor", 0, SS_M_COUNT - 1, 0, "", SS_M_COUNT, MOTOR_CHOICES), \
  [P_CH_PATCH(N)] P("ch_" #N "_patch", "CH" #N " patch", 0, SS_PATCH_COUNT - 1, 0, "", 0, 0), \
  [P_CH_MODE(N)]  P("ch_" #N "_mode", "CH" #N " mode", 0, SS_MODE_COUNT - 1, 0, "", SS_MODE_COUNT, MODE_CHOICES), \
  [P_CH_LEVEL(N)] P("mix_" #N "_level", "CH" #N " level", 0, 1, 0.8f, "", 0, 0), \
  [P_CH_PAN(N)]   P("mix_" #N "_pan", "CH" #N " pan", -1, 1, 0, "", 0, 0), \
  [P_CH_MUTE(N)]  P("mix_" #N "_mute", "CH" #N " mute", 0, 1, 0, "", 2, 0), \
  [P_CH_SOLO(N)]  P("mix_" #N "_solo", "CH" #N " solo", 0, 1, 0, "", 2, 0), \
  [P_CH_ARM(N)]   P("mix_" #N "_arm", "CH" #N " arm", 0, 1, 0, "", 2, 0), \
  [P_CH_OCT(N)]   P("ch_" #N "_oct", "CH" #N " octave", -2, 2, 0, "", 5, 0)
  CH_PARAMS(0), CH_PARAMS(1), CH_PARAMS(2), CH_PARAMS(3),
  CH_PARAMS(4), CH_PARAMS(5), CH_PARAMS(6), CH_PARAMS(7),
#undef CH_PARAMS
  B3_PARAM_LIST
};

#define G_SOUND    "A · SOUND"
#define G_B3       "A · B3"
#define G_CHANNELS "A · CHANNELS"
#define G_EFFECTS  "A · EFFECTS"
#define G_SONG     "B · SONG"
#define CH_GROUPS(N) \
  [P_CH_MOTOR(N)] = G_CHANNELS, [P_CH_PATCH(N)] = G_CHANNELS, \
  [P_CH_MODE(N)] = G_CHANNELS, [P_CH_LEVEL(N)] = G_CHANNELS, \
  [P_CH_PAN(N)] = G_CHANNELS, [P_CH_MUTE(N)] = G_CHANNELS, \
  [P_CH_SOLO(N)] = G_CHANNELS, [P_CH_ARM(N)] = G_CHANNELS, \
  [P_CH_OCT(N)] = G_CHANNELS
#define B3_GROUPS \
  [P_B3(SS_B3_U1)] = G_B3, [P_B3(SS_B3_U2)] = G_B3, \
  [P_B3(SS_B3_U3)] = G_B3, [P_B3(SS_B3_U4)] = G_B3, \
  [P_B3(SS_B3_U5)] = G_B3, [P_B3(SS_B3_U6)] = G_B3, \
  [P_B3(SS_B3_U7)] = G_B3, [P_B3(SS_B3_U8)] = G_B3, \
  [P_B3(SS_B3_U9)] = G_B3, [P_B3(SS_B3_L1)] = G_B3, \
  [P_B3(SS_B3_L2)] = G_B3, [P_B3(SS_B3_L3)] = G_B3, \
  [P_B3(SS_B3_L4)] = G_B3, [P_B3(SS_B3_L5)] = G_B3, \
  [P_B3(SS_B3_L6)] = G_B3, [P_B3(SS_B3_L7)] = G_B3, \
  [P_B3(SS_B3_L8)] = G_B3, [P_B3(SS_B3_L9)] = G_B3, \
  [P_B3(SS_B3_P1)] = G_B3, [P_B3(SS_B3_P2)] = G_B3, \
  [P_B3(SS_B3_P3)] = G_B3, [P_B3(SS_B3_P4)] = G_B3, \
  [P_B3(SS_B3_P5)] = G_B3, [P_B3(SS_B3_P6)] = G_B3, \
  [P_B3(SS_B3_P7)] = G_B3, [P_B3(SS_B3_P8)] = G_B3, \
  [P_B3(SS_B3_P9)] = G_B3, [P_B3(SS_B3_VIB)] = G_B3, \
  [P_B3(SS_B3_VIB_UPPER)] = G_B3, [P_B3(SS_B3_VIB_LOWER)] = G_B3, \
  [P_B3(SS_B3_PERC)] = G_B3, [P_B3(SS_B3_PERC_FAST)] = G_B3, \
  [P_B3(SS_B3_PERC_SOFT)] = G_B3, [P_B3(SS_B3_PERC_FIRST)] = G_B3, \
  [P_B3(SS_B3_CLEAN)] = G_B3, [P_B3(SS_B3_DRIVE)] = G_B3, \
  [P_B3(SS_B3_OUTPUT)] = G_B3, [P_B3(SS_B3_REVERB)] = G_B3, \
  [P_B3(SS_B3_SWELL)] = G_B3, [P_B3(SS_B3_MASTER)] = G_B3, \
  [P_B3(SS_B3_ROTARY)] = G_B3, [P_B3(SS_B3_RHYTHM)] = G_B3, \
  [P_B3(SS_B3_BPM)] = G_B3, [P_B3(SS_B3_SWING)] = G_B3, \
  [P_B3(SS_B3_DRUM_LEVEL)] = G_B3, [P_B3(SS_B3_CHORD)] = G_B3

static const char *const GROUPS[P_COUNT] = {
  [P_MOTOR] = G_SOUND, [P_PATCH] = G_SOUND, [P_FX_RACK] = G_SOUND,
  [P_MASTER] = G_SOUND, [P_MIX_SELECT] = G_SOUND,
  [P_FX0 + 0] = G_EFFECTS, [P_FX0 + 1] = G_EFFECTS, [P_FX0 + 2] = G_EFFECTS,
  [P_FX0 + 3] = G_EFFECTS, [P_FX0 + 4] = G_EFFECTS, [P_FX0 + 5] = G_EFFECTS,
  [P_FX0 + 6] = G_EFFECTS, [P_FX0 + 7] = G_EFFECTS, [P_FX0 + 8] = G_EFFECTS,
  [P_FX0 + 9] = G_EFFECTS, [P_FX0 + 10] = G_EFFECTS, [P_FX0 + 11] = G_EFFECTS,
  [P_FX0 + 12] = G_EFFECTS, [P_FX0 + 13] = G_EFFECTS, [P_FX0 + 14] = G_EFFECTS,
  [P_FX0 + 15] = G_EFFECTS,
  [P_TEMPO] = G_SONG, [P_RUN] = G_SONG, [P_BLOCK] = G_SONG,
  [P_BLOCK_BARS] = G_SONG, [P_BLOCK_AUTO] = G_SONG,
  [P_REC_QUANT] = G_SONG, [P_LOOP_BARS] = G_SONG,
  CH_GROUPS(0), CH_GROUPS(1), CH_GROUPS(2), CH_GROUPS(3),
  CH_GROUPS(4), CH_GROUPS(5), CH_GROUPS(6), CH_GROUPS(7),
#undef CH_GROUPS
  B3_GROUPS
};

static const vibe_card CARDS[] = {
  { "SOUND", 6, "Motor and factory patch · one per channel" },
  { "B3", 12, "Original B3 drawbars, vibrato, percussion, preamp, Leslie and tone controls" },
  { "CHANNELS", 12, "Eight mixers: level, pan, mute, solo, arm, record / loop" },
  { "EFFECTS", 6, "Sixteen shared slots · five copied racks" },
  { "SONG", 6, "Tempo, blocks, recording quantise and loop length" },
};

/* ---- control-side state ---------------------------------------------------- */
static float sr = 48000.0f;
static int selected, cur_page, cur_patch, cur_block_sel, block_auto = 1;
static int rec_quant = 4, loop_bars = 4, help;
static int rec_state[SS_CHANNELS], loop_state[SS_CHANNELS];
static char patch_name[40] = "mda Piano";

static void strapp(char *b, int cap, int *n, const char *s)
{
  while (s && *s && *n < cap - 1) b[(*n)++] = *s++;
  b[*n] = 0;
}
static void itapp(char *b, int cap, int *n, int v)
{
  char t[16];
  vg_itoa(v, t);
  strapp(b, cap, n, t);
}

/* one pending Editor message, flushed from vibe_on_draw (never from audio) */
static char ed_out[4000];
static int ed_len;
static void ed_post(const char *s, int n)
{
  if (n <= 0 || n >= (int)sizeof ed_out) return;
  for (int i = 0; i < n; i++) ed_out[i] = s[i];
  ed_len = n;
}
static void ed_flush(void)
{
  if (ed_len && vibe_editor_post((const uint8_t *)ed_out, ed_len) == 0) ed_len = 0;
}

void ss_status(char *buf, int cap)
{
  int n = 0;
  int m = ss_aget(&ss_a_motor[selected]);
  int b = ss_aget(&ss_a_block_cur);
  if (cap < 8) return;
  strapp(buf, cap, &n, "SIDE-SHOW|");
  strapp(buf, cap, &n, MOTOR_CHOICES[m >= 0 && m < SS_M_COUNT ? m : 0]);
  strapp(buf, cap, &n, "|");
  strapp(buf, cap, &n, patch_name);
  strapp(buf, cap, &n, "|");
  strapp(buf, cap, &n, BLOCK_CHOICES[b >= 0 && b < SS_BLOCKS ? b : 0]);
  strapp(buf, cap, &n, "|CH");
  itapp(buf, cap, &n, selected + 1);
  strapp(buf, cap, &n, "|");
  strapp(buf, cap, &n, MODE_CHOICES[ss_aget(&ss_a_mode[selected]) % SS_MODE_COUNT]);
  strapp(buf, cap, &n, "|T");
  itapp(buf, cap, &n, ss_aget(&ss_a_tick));
  strapp(buf, cap, &n, "|");
  strapp(buf, cap, &n, RACK_CHOICES[ss_aget(&ss_a_rack) % SS_FX_COUNT]);
  strapp(buf, cap, &n, "|INST:");
  itapp(buf, cap, &n, SS_MOTORS[m >= 0 && m < SS_M_COUNT ? m : 0].ninst);
  strapp(buf, cap, &n, "|M");
  itapp(buf, cap, &n, m >= 0 && m < SS_M_COUNT ? m : 0);
  strapp(buf, cap, &n, "|PATCH");
  itapp(buf, cap, &n, cur_patch >= 0 && cur_patch < SS_PATCH_COUNT ? cur_patch : 0);
}
void ss_editor_send_status(void)
{
  char b[192];
  ss_status(b, (int)sizeof b);
  ed_post(b, (int)strlen(b));
}

static void send_instruments(int motor)
{
  char b[3900];
  int n = 0, i, count;
  if (motor < 0 || motor >= SS_M_COUNT) return;
  count = SS_MOTORS[motor].ninst;
  strapp(b, (int)sizeof b, &n, "INST|");
  itapp(b, (int)sizeof b, &n, motor);
  strapp(b, (int)sizeof b, &n, "|");
  strapp(b, (int)sizeof b, &n, MOTOR_CHOICES[motor]);
  for (i = 0; i < count && n < 3800; i++) {
    strapp(b, (int)sizeof b, &n, "\n");
    strapp(b, (int)sizeof b, &n, SS_MOTORS[motor].inst[i]);
  }
  ed_post(b, n);
}

static void sync_rec_modes(void)
{
  int ch;
  for (ch = 0; ch < SS_CHANNELS; ch++) {
    int mode = ss_aget(&ss_a_mode[ch]);
    int rec = mode == SS_MODE_RECORD ? 1 : 0;
    int loop = mode == SS_MODE_LOOP ? 1 : 0;
    if (rec != rec_state[ch] || loop != loop_state[ch]) {
      ss_rec_set(ch, rec, loop);
      rec_state[ch] = rec;
      loop_state[ch] = loop;
    }
  }
}

static void publish_b3_patch(const ss_patch_def *p)
{
  ss_cmd c;
  int i;
  for (i = 0; i < SS_B3_PARAMS; i++) {
    float v = i < p->np ? p->p[i] : PARAMS[P_B3(i)].def;
    ss_aset(&ss_a_b3[i], ss_b3_scaled(v));
    vibe_param_set(P_B3(i), v);
  }
  c.type = SS_CMD_B3_PATCH; c.ch = 0; c.note = 0; c.vel = 0;
  c.a = 0; c.b = 0; c.c = 0; c.f = 0.0f;
  ss_cmd_push(&c);
}

void ss_apply_patch(int index, int ch)
{
  const ss_patch_def *p;
  ss_cmd c;
  int i, motor, oct;
  if (index < 0 || index >= SS_PATCH_COUNT) return;
  if (ch < 0 || ch >= SS_CHANNELS) ch = selected;
  p = &SS_PATCHES[index];
  motor = p->motor;
  cur_patch = index;
  for (i = 0; i < (int)sizeof patch_name - 1 && p->name[i]; i++) patch_name[i] = p->name[i];
  patch_name[i] = 0;
  ss_aset(&ss_a_patch[ch], index);
  ss_aset(&ss_a_motor[ch], motor);
  ss_aset(&ss_a_fx[SS_FXD_DRIVE], ss_scaled(p->v[0]));
  ss_aset(&ss_a_fx[SS_FXD_CHORUS], ss_scaled(p->v[1]));
  ss_aset(&ss_a_fx[SS_FXD_REVERB], ss_scaled(p->v[2]));
  ss_aset(&ss_a_fx[SS_FXD_DELAY], ss_scaled(p->v[3]));
  ss_aset(&ss_a_fx[SS_FXD_WAH], ss_scaled(p->v[4]));
  ss_aset(&ss_a_fx[SS_FXD_ROTARY], ss_scaled(p->v[5]));
  ss_aset(&ss_a_level[ch], ss_scaled(p->v[6]));
  oct = (int)((p->v[7] - 0.5f) * 4.0f);
  if (oct < -2) oct = -2;
  if (oct > 2) oct = 2;
  ss_aset(&ss_a_oct[ch], oct);
  vibe_param_set(P_PATCH, (float)index);
  vibe_param_set(P_CH_PATCH(ch), (float)index);
  vibe_param_set(P_CH_MOTOR(ch), (float)motor);
  vibe_param_set(P_CH_LEVEL(ch), p->v[6]);
  vibe_param_set(P_CH_OCT(ch), (float)oct);
  for (i = 0; i < 6; i++) vibe_param_set(P_FX0 + i, ss_q(ss_aget(&ss_a_fx[i])));
  c.type = SS_CMD_PATCH; c.ch = (uint8_t)ch; c.note = 0; c.vel = 0;
  c.a = index; c.b = motor; c.c = 0; c.f = 0.0f;
  ss_cmd_push(&c);
  if (motor == SS_M_B3) publish_b3_patch(p);
  send_instruments(motor);          /* loading a patch shows every default instrument */
  ss_a_status_dirty++;
}

/* apply a parameter; tell = 1 when the firmware itself moved it */
static void apply_param(int i, float v, int tell)
{
  int iv, ch, f, m;
  if (i < 0 || i >= P_COUNT) return;
  if (tell) vibe_param_set(i, v);
  iv = (int)(v + (v >= 0.0f ? 0.5f : -0.5f));
  if (i >= P_FX0 && i <= P_FX_LAST) {
    ss_aset(&ss_a_fx[i - P_FX0], ss_scaled(v));
  } else if (i == P_MASTER) {
    ss_aset(&ss_a_master, ss_scaled(v));
    ss_aset(&ss_a_fx[SS_FXD_MASTER], ss_scaled(v));
  } else if (i == P_MOTOR) {
    ss_aset(&ss_a_motor[selected], iv);
    vibe_param_set(P_CH_MOTOR(selected), (float)iv);
  } else if (i == P_FX_RACK) {
    ss_aset(&ss_a_rack, iv);
  } else if (i == P_TEMPO) {
    ss_aset(&ss_a_tempo, iv);
    vibe_tempo_set(v);
  } else if (i == P_RUN) {
    ss_aset(&ss_a_run, iv);
    vibe_transport_out(iv);
  } else if (i == P_BLOCK) {
    ss_cmd c;
    cur_block_sel = iv;
    c.type = SS_CMD_BLOCK_SET; c.ch = 0; c.note = 0; c.vel = 0;
    c.a = iv; c.b = 0; c.c = 0;
    ss_cmd_push(&c);
  } else if (i == P_BLOCK_BARS) {
    ss_blocks_set(ss_aget(&ss_a_block_cur), 0, iv);
  } else if (i == P_BLOCK_AUTO) {
    block_auto = iv;
    ss_blocks_set(ss_aget(&ss_a_block_cur), 2, iv);
  } else if (i == P_REC_QUANT) {
    rec_quant = iv;
  } else if (i == P_LOOP_BARS) {
    loop_bars = iv;
  } else if (i == P_MIX_SELECT) {
    selected = iv - 1;
    if (selected < 0) selected = 0;
    if (selected >= SS_CHANNELS) selected = SS_CHANNELS - 1;
  } else if (i == P_PATCH) {
    ss_apply_patch(iv, selected);
  } else if (i >= P_B3_FIRST && i < P_COUNT) {
    ss_cmd c;
    int b3 = i - P_B3_FIRST;
    float bv = v;
    if (b3 >= 0 && b3 < SS_B3_PARAMS) {
      if (PARAMS[i].steps > 1) {
        int k = (int)(bv + 0.5f);
        if (k < 0) k = 0;
        if (k >= PARAMS[i].steps) k = PARAMS[i].steps - 1;
        bv = (float)k;
      }
      if (bv < PARAMS[i].min) bv = PARAMS[i].min;
      if (bv > PARAMS[i].max) bv = PARAMS[i].max;
      ss_aset(&ss_a_b3[b3], ss_b3_scaled(bv));
      c.type = SS_CMD_B3_PARAM; c.ch = 0; c.note = 0; c.vel = 0;
      c.a = b3; c.b = 0; c.c = 0; c.f = bv;
      ss_cmd_push(&c);
    }
  } else if (i >= P_CH_FIRST && i < P_COUNT) {
    f = (i - P_CH_FIRST) % SS_CH_PARAMS;
    ch = (i - P_CH_FIRST) / SS_CH_PARAMS;
    if (ch < 0 || ch >= SS_CHANNELS) return;
    switch (f) {
    case 0: ss_aset(&ss_a_motor[ch], iv); break;
    case 1: ss_apply_patch(iv, ch); break;
    case 2:
      ss_aset(&ss_a_mode[ch], iv);
      sync_rec_modes();
      break;
    case 3: ss_aset(&ss_a_level[ch], ss_scaled(v)); break;
    case 4: ss_aset(&ss_a_pan[ch], ss_scaled(v)); break;
    case 5: m = ss_aget(&ss_a_flags[ch]); ss_aset(&ss_a_flags[ch], iv ? (m | 1) : (m & ~1)); break;
    case 6: m = ss_aget(&ss_a_flags[ch]); ss_aset(&ss_a_flags[ch], iv ? (m | 2) : (m & ~2)); break;
    case 7: m = ss_aget(&ss_a_flags[ch]); ss_aset(&ss_a_flags[ch], iv ? (m | 4) : (m & ~4)); break;
    case 8: ss_aset(&ss_a_oct[ch], iv); break;
    default: break;
    }
  }
  ss_a_status_dirty++;
}
void ss_set_param(int index, float value) { apply_param(index, value, 1); }

/* ---- state files ---------------------------------------------------------- */
typedef struct {
  int version, patch[SS_CHANNELS], motor[SS_CHANNELS], mode[SS_CHANNELS];
  int level[SS_CHANNELS], pan[SS_CHANNELS], flags[SS_CHANNELS], oct[SS_CHANNELS];
  int fx[SS_FX_PARAMS], rack, master, tempo, run, block, select;
  int b3[SS_B3_PARAMS];
} ss_state;

void ss_store_state(void)
{
  ss_state s;
  int i;
  for (i = 0; i < (int)sizeof s; i++) ((uint8_t *)&s)[i] = 0;
  s.version = 2;
  s.rack = ss_aget(&ss_a_rack);
  s.master = ss_aget(&ss_a_master);
  s.tempo = ss_aget(&ss_a_tempo);
  s.run = ss_aget(&ss_a_run);
  s.block = ss_aget(&ss_a_block_cur);
  s.select = selected;
  for (i = 0; i < SS_CHANNELS; i++) {
    s.patch[i] = ss_aget(&ss_a_patch[i]);
    s.motor[i] = ss_aget(&ss_a_motor[i]);
    s.mode[i] = ss_aget(&ss_a_mode[i]);
    s.level[i] = ss_aget(&ss_a_level[i]);
    s.pan[i] = ss_aget(&ss_a_pan[i]);
    s.flags[i] = ss_aget(&ss_a_flags[i]);
    s.oct[i] = ss_aget(&ss_a_oct[i]);
  }
  for (i = 0; i < SS_FX_PARAMS; i++) s.fx[i] = ss_aget(&ss_a_fx[i]);
  for (i = 0; i < SS_B3_PARAMS; i++) s.b3[i] = ss_aget(&ss_a_b3[i]);
  vibe_store_write("state.bin", &s, (int)sizeof s);
}
void ss_load_state(void)
{
  ss_state s;
  int i;
  if (vibe_store_read("state.bin", &s, (int)sizeof s) != (int)sizeof s || s.version != 2) return;
  for (i = 0; i < SS_CHANNELS; i++) {
    ss_aset(&ss_a_patch[i], s.patch[i]);
    ss_aset(&ss_a_motor[i], s.motor[i]);
    ss_aset(&ss_a_mode[i], s.mode[i]);
    ss_aset(&ss_a_level[i], s.level[i]);
    ss_aset(&ss_a_pan[i], s.pan[i]);
    ss_aset(&ss_a_flags[i], s.flags[i]);
    ss_aset(&ss_a_oct[i], s.oct[i]);
  }
  for (i = 0; i < SS_FX_PARAMS; i++) ss_aset(&ss_a_fx[i], s.fx[i]);
  for (i = 0; i < SS_B3_PARAMS; i++) ss_aset(&ss_a_b3[i], s.b3[i]);
  ss_aset(&ss_a_rack, s.rack);
  ss_aset(&ss_a_master, s.master);
  ss_aset(&ss_a_tempo, s.tempo);
  ss_aset(&ss_a_run, s.run);
  ss_aset(&ss_a_block_req, s.block);
  selected = s.select >= 0 && s.select < SS_CHANNELS ? s.select : 0;
  cur_patch = s.patch[selected];
  if (cur_patch >= 0 && cur_patch < SS_PATCH_COUNT) {
    int k, motor = SS_PATCHES[cur_patch].motor;
    for (k = 0; k < 39 && SS_PATCHES[cur_patch].name[k]; k++) patch_name[k] = SS_PATCHES[cur_patch].name[k];
    patch_name[k] = 0;
    (void)motor;
  }
  for (i = 0; i < P_COUNT; i++) {
    float v = vibe_param_get(i);
    if (i >= P_B3_FIRST && i < P_COUNT) {
      v = ss_b3_q(ss_aget(&ss_a_b3[i - P_B3_FIRST]));
    } else if (i >= P_CH_FIRST && i < P_B3_FIRST) {
      int ch = (i - P_CH_FIRST) / SS_CH_PARAMS, f = (i - P_CH_FIRST) % SS_CH_PARAMS;
      if (f == 0) v = (float)ss_aget(&ss_a_motor[ch]);
      else if (f == 1) v = (float)ss_aget(&ss_a_patch[ch]);
      else if (f == 2) v = (float)ss_aget(&ss_a_mode[ch]);
      else if (f == 3) v = ss_q(ss_aget(&ss_a_level[ch]));
      else if (f == 4) v = ss_q(ss_aget(&ss_a_pan[ch]));
      else if (f == 8) v = (float)ss_aget(&ss_a_oct[ch]);
      else v = (float)(ss_aget(&ss_a_flags[ch]) & (1 << (f - 5)));
    } else if (i >= P_FX0 && i <= P_FX_LAST) v = ss_q(ss_aget(&ss_a_fx[i - P_FX0]));
    else if (i == P_MOTOR) v = (float)ss_aget(&ss_a_motor[selected]);
    else if (i == P_PATCH) v = (float)cur_patch;
    else if (i == P_FX_RACK) v = (float)ss_aget(&ss_a_rack);
    else if (i == P_MASTER) v = ss_q(ss_aget(&ss_a_master));
    else if (i == P_RUN) v = (float)ss_aget(&ss_a_run);
    else if (i == P_BLOCK) v = (float)ss_aget(&ss_a_block_req);
    else if (i == P_MIX_SELECT) v = (float)(selected + 1);
    vibe_param_set(i, v);
  }
}

void ss_store_loops(void)
{
  static int packed[SS_LOOP_EVENTS];
  char name[16];
  int ch;
  for (ch = 0; ch < SS_CHANNELS; ch++) {
    int len = ss_rec_len(ch);
    name[0] = 'l'; name[1] = 'o'; name[2] = 'o'; name[3] = 'p';
    name[4] = (char)('0' + ch); name[5] = '.'; name[6] = 'b'; name[7] = 'i';
    name[8] = 'n'; name[9] = 0;
    if (len <= 0) { vibe_store_delete(name); continue; }
    ss_rec_export(ch, packed, SS_LOOP_EVENTS);
    vibe_store_write(name, packed, len * (int)sizeof(int));
  }
}

void ss_load_loops(void)
{
  static int packed[SS_LOOP_EVENTS];
  char name[16];
  int ch;
  for (ch = 0; ch < SS_CHANNELS; ch++) {
    int size, len;
    name[0] = 'l'; name[1] = 'o'; name[2] = 'o'; name[3] = 'p';
    name[4] = (char)('0' + ch); name[5] = '.'; name[6] = 'b'; name[7] = 'i';
    name[8] = 'n'; name[9] = 0;
    size = vibe_store_size(name);
    if (size < (int)sizeof(int)) continue;
    len = size / (int)sizeof(int);
    if (len > SS_LOOP_EVENTS) len = SS_LOOP_EVENTS;
    if (vibe_store_read(name, packed, len * (int)sizeof(int)) != len * (int)sizeof(int)) continue;
    ss_rec_install(ch, packed, len);
  }
}

/* ---- Editor text protocol -------------------------------------------------- */
static char *next_tok(char **p)
{
  char *s;
  while (**p == ' ' || **p == '\n' || **p == '\r') (*p)++;
  if (!**p) return 0;
  s = *p;
  while (**p && **p != ' ' && **p != '\n' && **p != '\r') (*p)++;
  if (**p) *(*p)++ = 0;
  return s;
}
static int tok_int(char **p, int def)
{
  char *s = next_tok(p);
  return s ? (int)strtol(s, 0, 10) : def;
}

void ss_handle_editor(const uint8_t *b, int n)
{
  char buf[256];
  int k = n < (int)sizeof buf - 1 ? n : (int)sizeof buf - 1;
  char *p = buf, *cmd;
  for (int i = 0; i < k; i++) buf[i] = (char)b[i];
  buf[k] = 0;
  cmd = next_tok(&p);
  if (!cmd) return;
  if (!strcmp(cmd, "STATUS")) { ss_editor_send_status(); return; }
  if (!strcmp(cmd, "INST")) { send_instruments(tok_int(&p, ss_aget(&ss_a_motor[selected]))); return; }
  if (!strcmp(cmd, "PATCH")) {
    int v = tok_int(&p, cur_patch);
    int ch = tok_int(&p, selected);
    ss_apply_patch(v, ch);
    ss_editor_send_status();
    return;
  }
  if (!strcmp(cmd, "PATCHNEXT")) { ss_apply_patch((cur_patch + 1) % SS_PATCH_COUNT, selected); return; }
  if (!strcmp(cmd, "PATCHPREV")) { ss_apply_patch((cur_patch + SS_PATCH_COUNT - 1) % SS_PATCH_COUNT, selected); return; }
  if (!strcmp(cmd, "MOTOR")) {
    int v = tok_int(&p, 0);
    if (v >= 0 && v < SS_M_COUNT) {
      ss_set_param(P_CH_MOTOR(selected), (float)v);
      ss_set_param(P_MOTOR, (float)v);
    }
    return;
  }
  if (!strcmp(cmd, "RACK")) { ss_set_param(P_FX_RACK, (float)tok_int(&p, 0)); return; }
  if (!strcmp(cmd, "B3")) {
    int idx = tok_int(&p, 0);
    int milli = tok_int(&p, 0);
    if (idx >= 0 && idx < SS_B3_PARAMS) ss_set_param(P_B3(idx), ss_b3_q(milli));
    return;
  }
  if (!strcmp(cmd, "FX")) { ss_set_param(P_FX0 + tok_int(&p, 0), (float)tok_int(&p, 0)); return; }
  if (!strcmp(cmd, "CH")) {
    int ch = tok_int(&p, selected);
    int f = tok_int(&p, 0);
    int v = tok_int(&p, 0);
    if (ch >= 0 && ch < SS_CHANNELS && f >= 0 && f < SS_CH_PARAMS)
      ss_set_param(P_CH(ch) + f, (float)v);
    return;
  }
  if (!strcmp(cmd, "SELECT")) { ss_set_param(P_MIX_SELECT, (float)(tok_int(&p, 0) + 1)); return; }
  if (!strcmp(cmd, "BLOCK")) { ss_set_param(P_BLOCK, (float)tok_int(&p, 0)); return; }
  if (!strcmp(cmd, "BSET")) {
    int b = tok_int(&p, 0), field = tok_int(&p, 0), v = tok_int(&p, 4);
    ss_blocks_set(b, field, v);
    return;
  }
  if (!strcmp(cmd, "REC") || !strcmp(cmd, "LOOP")) {
    int ch = tok_int(&p, selected), on = tok_int(&p, 1);
    int f = !strcmp(cmd, "REC") ? P_CH_MODE(ch) : P_CH_MODE(ch);
    ss_set_param(f, (float)(!strcmp(cmd, "REC") ? (on ? SS_MODE_RECORD : SS_MODE_LIVE)
                                              : (on ? SS_MODE_LOOP : SS_MODE_LIVE)));
    return;
  }
  if (!strcmp(cmd, "CLEAR")) {
    ss_cmd c;
    c.type = SS_CMD_CLEAR_LOOP; c.ch = (uint8_t)tok_int(&p, selected);
    c.note = 0; c.vel = 0; c.a = 0; c.b = 0; c.c = 0;
    ss_cmd_push(&c);
    return;
  }
  if (!strcmp(cmd, "ALL_OFF")) {
    ss_cmd c;
    c.type = SS_CMD_ALL_OFF; c.ch = 0; c.note = 0; c.vel = 0; c.a = 0; c.b = 0; c.c = 0;
    ss_cmd_push(&c);
    return;
  }
  if (!strcmp(cmd, "SAVE")) { ss_store_state(); ss_store_loops(); ss_editor_send_status(); return; }
  if (!strcmp(cmd, "RUN")) { ss_set_param(P_RUN, (float)tok_int(&p, 1)); return; }
}

/* ---- audio flow ----------------------------------------------------------- */
static float mix_l[SS_CHANNELS][VIBE_MAX_BLOCK];
static float mix_r[SS_CHANNELS][VIBE_MAX_BLOCK];
static float tmp_l[VIBE_MAX_BLOCK], tmp_r[VIBE_MAX_BLOCK];
static float out_l[VIBE_MAX_BLOCK], out_r[VIBE_MAX_BLOCK];

static void loop_note(int ch, int note, int vel, int on)
{
  int m = ss_aget(&ss_a_motor[ch]);
  int patch = ss_aget(&ss_a_patch[ch]);
  if (on) ss_motors_note_on(m, note, vel, patch);
  else ss_motors_note_off(m, note);
}

void ss_audio_init(float sample_rate)
{
  sr = sample_rate > 1000.0f ? sample_rate : 48000.0f;
  ss_rec_init();
  ss_blocks_init();
  ss_motors_init(sr);
  ss_fx_init(sr);
}

void ss_audio_tick(float *l, float *r, int frames, const float *in)
{
  const vibe_transport_info *tp;
  uint32_t w, k;
  int tick, playing, req = -1;
  int fx[SS_FX_PARAMS], cmd_fx[SS_FX_PARAMS], rack, master, i, m, ch, na;
  int active[SS_CHANNELS], any_solo = 0;
  (void)in;
  for (i = 0; i < SS_FX_PARAMS; i++) cmd_fx[i] = ss_aget(&ss_a_fx[i]);

  /* commands first (block changes and note staging) */
  w = cmd_w;
  VIBE_ACQUIRE();
  for (k = cmd_r; k != w; k++) {
    const ss_cmd *c = &cmdq[k % SS_CMD_RING];
    switch (c->type) {
    case SS_CMD_NOTE: {
      int note = c->note + ss_aget(&ss_a_oct[c->ch]);
      int on = c->a ? 1 : 0;
      if (on) ss_motors_note_on(ss_aget(&ss_a_motor[c->ch]), note, c->vel,
                                 ss_aget(&ss_a_patch[c->ch]));
      else ss_motors_note_off(ss_aget(&ss_a_motor[c->ch]), note);
      for (i = 0; i < SS_CHANNELS; i++) {
        int mode = ss_blocks_effective_mode(i, ss_aget(&ss_a_mode[i]));
        if (mode == SS_MODE_RECORD) ss_rec_note(i, ss_aget(&ss_a_tick), c->note, c->vel, on);
      }
      break;
    }
    case SS_CMD_ALL_OFF: ss_motors_all_off(); break;
    case SS_CMD_BLOCK_SET: req = c->a; break;
    case SS_CMD_PATCH: ss_motors_ctrl(c->b, c->a, cmd_fx, ss_aget(&ss_a_master)); break;
    case SS_CMD_SET_MOTOR: break;
    case SS_CMD_B3_PARAM: ss_b3_apply_one(c->a, c->f); break;
    case SS_CMD_B3_PATCH: ss_b3_apply_all(); break;
    case SS_CMD_REC_SET: case SS_CMD_CLEAR_LOOP: case SS_CMD_INSTALL_LOOP:
    default: ss_rec_process_command(c); break;
    }
  }
  VIBE_RELEASE();
  cmd_r = w;

  tp = vibe_transport();
  playing = ss_aget(&ss_a_run);
  if (tp->has && tp->playing) {
    playing = 1;
    tick = (int)(tp->beat * 4.0) & 0xFF;            /* sixteenth notes */
  } else {
    uint64_t fr = vibe_frames();
    double bpm = (double)ss_aget(&ss_a_tempo);
    if (bpm < 20.0) bpm = 120.0;
    tick = (int)((double)fr * bpm / 60.0 * 4.0 / sr) & 0xFF;
  }
  ss_aset(&ss_a_tick, tick);
  ss_blocks_audio(tick, playing, req);
  if (playing) ss_rec_advance(tick, loop_note);

  for (i = 0; i < SS_FX_PARAMS; i++) fx[i] = ss_aget(&ss_a_fx[i]);
  rack = ss_aget(&ss_a_rack);
  master = ss_aget(&ss_a_master);
  for (ch = 0; ch < SS_CHANNELS; ch++)
    for (i = 0; i < frames; i++) { mix_l[ch][i] = 0.0f; mix_r[ch][i] = 0.0f; }

  for (ch = 0; ch < SS_CHANNELS; ch++) {
    int fl = ss_aget(&ss_a_flags[ch]);
    if (fl & 2) any_solo = 1;
  }
  for (m = 0; m < SS_M_COUNT; m++) {
    int patch = -1;
    na = 0;
    for (ch = 0; ch < SS_CHANNELS; ch++) {
      int fl = ss_aget(&ss_a_flags[ch]);
      if (ss_aget(&ss_a_motor[ch]) != m) continue;
      if ((fl & 1) || (any_solo && !(fl & 2))) continue;
      active[na++] = ch;
      if (patch < 0) patch = ss_aget(&ss_a_patch[ch]);
    }
    if (!na) continue;
    if (patch < 0) patch = 0;
    for (i = 0; i < frames; i++) { tmp_l[i] = 0.0f; tmp_r[i] = 0.0f; }
    ss_motors_ctrl(m, patch, fx, master);
    ss_motors_render(m, tmp_l, tmp_r, frames, patch);
    for (k = 0; k < (uint32_t)na; k++) {
      int c = active[k];
      float lv = ss_q(ss_aget(&ss_a_level[c]));
      float pan = ss_q(ss_aget(&ss_a_pan[c]));
      float gl = lv * vd_sqrt(0.5f * (1.0f - pan));
      float gr = lv * vd_sqrt(0.5f * (1.0f + pan));
      for (i = 0; i < frames; i++) {
        mix_l[c][i] += tmp_l[i] * gl;
        mix_r[c][i] += tmp_r[i] * gr;
      }
    }
  }
  for (i = 0; i < frames; i++) { out_l[i] = 0.0f; out_r[i] = 0.0f; }
  for (ch = 0; ch < SS_CHANNELS; ch++) {
    int fl = ss_aget(&ss_a_flags[ch]);
    if ((fl & 1) || (any_solo && !(fl & 2))) continue;
    for (i = 0; i < frames; i++) { out_l[i] += mix_l[ch][i]; out_r[i] += mix_r[ch][i]; }
  }
  ss_fx_process(out_l, out_r, frames, rack, fx);
  for (i = 0; i < frames; i++) {
    l[i] = vd_clamp(out_l[i], -1.0f, 1.0f);
    r[i] = vd_clamp(out_r[i], -1.0f, 1.0f);
  }
}

/* ---- display -------------------------------------------------------------- */
static const char *const HELP[] = {
  "KEYS / MIDI / DAW", "play the selected channel", "PADS", "drum kit (GM notes)",
  "ENCODERS 1-4", "four values of this page", "ENCODER A", "selected channel",
  "ENCODER B", "motor of selected channel", "DATA / ENTER", "FOCUS: walk + edit",
  "F1-F6", "this page's actions", "K1-K6", "SOUND ENV LFO ARP FX SEQ",
  "REC / PLAY / STOP", "record / run / stop the song", "HOME", "this overview"
};
static const char *const PAGES[SS_CHANNELS] = {
  "SOUND", "ENV", "LFO", "ARP", "FX", "SEQ", "SONG", "MIX"
};
static const int PAGE_FX[6][4] = {
  { SS_FXD_DRIVE, SS_FXD_CHORUS, SS_FXD_REVERB, SS_FXD_DELAY },
  { SS_FXD_DRIVE, SS_FXD_CHORUS, SS_FXD_REVERB, SS_FXD_DELAY },
  { SS_FXD_PHASER, SS_FXD_FLANGER, SS_FXD_TREM, SS_FXD_PAN },
  { SS_FXD_DELAY, SS_FXD_FEEDBACK, SS_FXD_REVERB, SS_FXD_MASTER },
  { SS_FXD_LOW, SS_FXD_MID, SS_FXD_HIGH, SS_FXD_ROTARY },
  { SS_FXD_WAH, SS_FXD_ROTARY, SS_FXD_CRUSH, SS_FXD_RING }
};

static void draw_page(int page)
{
  char t[48];
  int n = 0, i, x, y;
  vg_clear(0x0B0D12);
  vg_rect(0, 0, 480, 4, 0xE8A23C);
  vg_text("SIDE-SHOW", 12, 10, VG_BIG, 0xF3E9D2, 0);
  strapp(t, (int)sizeof t, &n, patch_name);
  vg_text(t, 468, 14, VG_MED, 0xE8A23C, VG_RIGHT);
  vg_text(PAGES[page], 12, 40, VG_MED, 0xE8A23C, 0);

  if (page == 0) {
    int m = ss_aget(&ss_a_motor[selected]);
    n = 0;
    strapp(t, (int)sizeof t, &n, "MOTOR ");
    strapp(t, (int)sizeof t, &n, MOTOR_CHOICES[m >= 0 && m < SS_M_COUNT ? m : 0]);
    vg_text(t, 12, 68, VG_BIG, 0xF3E9D2, 0);
    if (m == SS_M_B3) {
      static const char *const B3_LABEL[4] = { "SWELL", "MASTER", "DRIVE", "ROTARY" };
      static const int B3_SLOT[4] = {
        SS_B3_SWELL, SS_B3_MASTER, SS_B3_DRIVE, SS_B3_ROTARY
      };
      for (i = 0; i < 4; i++) {
        int x = 12 + i * 116;
        int v = ss_aget(&ss_a_b3[B3_SLOT[i]]);
        n = 0;
        strapp(t, (int)sizeof t, &n, B3_LABEL[i]);
        if (B3_SLOT[i] == SS_B3_ROTARY)
          strapp(t, (int)sizeof t, &n, B3_ROTARY[v % 3]);
        else {
          strapp(t, (int)sizeof t, &n, " ");
          itapp(t, (int)sizeof t, &n, v / 100);
        }
        vg_text(t, x, 100, VG_MED, 0xE8A23C, 0);
      }
    } else {
      n = 0;
      strapp(t, (int)sizeof t, &n, "RACK ");
      strapp(t, (int)sizeof t, &n, RACK_CHOICES[ss_aget(&ss_a_rack) % SS_FX_COUNT]);
      vg_text(t, 12, 100, VG_MED, 0xB8BCC6, 0);
    }
    for (i = 0; i < 8; i++) {
      int x = 12 + (i % 4) * 114, row = i / 4;
      int lv = ss_aget(&ss_a_level[i]);
      int md = ss_aget(&ss_a_mode[i]);
      vg_round(x, 136 + row * 66, 106, 58, 5,
               i == selected ? 0x2A2010 : 0x16191F);
      n = 0;
      strapp(t, (int)sizeof t, &n, "CH");
      itapp(t, (int)sizeof t, &n, i + 1);
      vg_text(t, x + 8, 140 + row * 66, VG_SMALL,
              i == selected ? 0xE8A23C : 0x9AA1AF, 0);
      n = 0;
      strapp(t, (int)sizeof t, &n, MODE_CHOICES[md % SS_MODE_COUNT]);
      vg_text(t, x + 8, 160 + row * 66, VG_MED, 0xF3E9D2, 0);
      vg_rect(x + 8, 182 + row * 66, 88, 5, 0x2A2D35);
      vg_rect(x + 8, 182 + row * 66, 88 * lv / 1000, 5, 0xE8A23C);
    }
  } else if (page == 5 || page == 7) {
    for (i = 0; i < 8; i++) {
      int fl = ss_aget(&ss_a_flags[i]);
      int y2 = 66 + i * 25;
      n = 0;
      strapp(t, (int)sizeof t, &n, "CH");
      itapp(t, (int)sizeof t, &n, i + 1);
      strapp(t, (int)sizeof t, &n, i == selected ? " <" : "  ");
      strapp(t, (int)sizeof t, &n, MODE_CHOICES[ss_aget(&ss_a_mode[i]) % SS_MODE_COUNT]);
      strapp(t, (int)sizeof t, &n, (fl & 1) ? " MUTE" : "");
      strapp(t, (int)sizeof t, &n, (fl & 2) ? " SOLO" : "");
      strapp(t, (int)sizeof t, &n, (fl & 4) ? " ARM" : "");
      vg_text(t, 14, y2, VG_SMALL, i == selected ? 0xE8A23C : 0xC7CDD8, 0);
      n = 0;
      strapp(t, (int)sizeof t, &n, "L");
      itapp(t, (int)sizeof t, &n, ss_aget(&ss_a_level[i]) / 10);
      vg_text(t, 320, y2, VG_SMALL, 0x9AA1AF, 0);
      n = 0;
      strapp(t, (int)sizeof t, &n, "EV ");
      itapp(t, (int)sizeof t, &n, ss_rec_len(i));
      vg_text(t, 420, y2, VG_SMALL, 0x9AA1AF, 0);
    }
  } else if (page == 3 || page == 6) {
    for (i = 0; i < SS_BLOCKS; i++) {
      int x = 12 + (i % 2) * 230, row = i / 2;
      int cur = ss_aget(&ss_a_block_cur);
      vg_round(x, 66 + row * 22, 220, 19, 3,
               i == cur ? 0x3A2B0F : 0x16191F);
      n = 0;
      strapp(t, (int)sizeof t, &n, BLOCK_CHOICES[i]);
      strapp(t, (int)sizeof t, &n, "  ");
      itapp(t, (int)sizeof t, &n, ss_aget(&ss_a_block_bars[i]));
      strapp(t, (int)sizeof t, &n, " bars");
      vg_text(t, x + 6, 68 + row * 22, VG_SMALL,
              i == cur ? 0xE8A23C : 0xC7CDD8, 0);
    }
  } else {
    int slot[4];
    for (i = 0; i < 4; i++) slot[i] = PAGE_FX[page < 6 ? page : 4][i];
    for (i = 0; i < 4; i++) {
      x = 12 + i * 116;
      n = 0;
      strapp(t, (int)sizeof t, &n, FX_NAMES[slot[i]]);
      vg_text(t, x, 68, VG_SMALL, 0x9AA1AF, 0);
      n = 0;
      itapp(t, (int)sizeof t, &n, ss_aget(&ss_a_fx[slot[i]]));
      vg_text(t, x, 88, VG_BIG, 0xF3E9D2, 0);
      vg_rect(x, 120, 106, 6, 0x2A2D35);
      vg_rect(x, 120, 106 * ss_aget(&ss_a_fx[slot[i]]) / 1000, 6, 0xE8A23C);
    }
    for (i = 0; i < 12; i++) {
      x = 12 + (i % 4) * 116;
      y = 146 + (i / 4) * 30;
      n = 0;
      strapp(t, (int)sizeof t, &n, FX_NAMES[i]);
      vg_text(t, x, y, VG_SMALL, 0xC7CDD8, 0);
      n = 0;
      itapp(t, (int)sizeof t, &n, ss_aget(&ss_a_fx[i]));
      vg_text(t, x + 106, y, VG_SMALL, 0xE8A23C, VG_RIGHT);
    }
  }
  n = 0;
  strapp(t, (int)sizeof t, &n, "BLK ");
  strapp(t, (int)sizeof t, &n, BLOCK_CHOICES[ss_aget(&ss_a_block_cur) % SS_BLOCKS]);
  strapp(t, (int)sizeof t, &n, "  TICK ");
  itapp(t, (int)sizeof t, &n, ss_aget(&ss_a_tick));
  vg_text(t, 12, 262, VG_SMALL, 0x9AA1AF, 0);

  /* six soft keys, captions on the display */
  for (i = 0; i < 6; i++) {
    int x = 4 + i * 79;
    vg_round(x, 286, 75, 28, 4, 0x1B1E25);
    vg_text(PAGES[i], x + 37, 291, VG_SMALL, 0xE8A23C, VG_CENTER);
  }
  vf_begin();
  for (i = 0; i < 4; i++) vf_encoder((enum vibe_encoder)(VE_1 + i), 12 + i * 116, 36, 106, 28);
  for (i = 0; i < 6; i++) vf_key((enum vibe_button)(VB_F1 + i), 4 + i * 79, 286, 75, 28);
  vf_end(0xE8A23C);
}

void vibe_on_draw(uint16_t *fb)
{
  (void)fb;
  ed_flush();
  if (help) { vg_controls("SIDE-SHOW · EIGHT CHANNELS", HELP, sizeof HELP / sizeof HELP[0] / 2); return; }
  draw_page(cur_page < 0 ? 0 : cur_page);
  vibe_link_page("SIDE-SHOW");
  {
    char a[16], b[16];
    vg_itoa(selected + 1, a);
    vg_itoa(ss_aget(&ss_a_patch[selected]), b);
    vibe_link_encoder(VE_A, "CHANNEL", a);
    vibe_link_encoder(VE_B, "PATCH", b);
  }
  if (ss_a_status_dirty) { ss_editor_send_status(); ss_a_status_dirty = 0; }
}

/* ---- buttons / encoders ---------------------------------------------------- */
static void action(int key)
{
  ss_cmd c;
  switch (key) {
  case 0: ss_apply_patch((cur_patch + SS_PATCH_COUNT - 1) % SS_PATCH_COUNT, selected); break;
  case 1: ss_apply_patch((cur_patch + 1) % SS_PATCH_COUNT, selected); break;
  case 2:
    ss_set_param(P_CH_MOTOR(selected),
                 (float)((ss_aget(&ss_a_motor[selected]) + 1) % SS_M_COUNT));
    break;
  case 3: ss_set_param(P_FX_RACK, (float)((ss_aget(&ss_a_rack) + 1) % SS_FX_COUNT)); break;
  case 4: ss_store_state(); ss_store_loops(); break;
  case 5:
    c.type = SS_CMD_ALL_OFF; c.ch = 0; c.note = 0; c.vel = 0;
    c.a = 0; c.b = 0; c.c = 0;
    ss_cmd_push(&c);
    break;
  default: break;
  }
}
static void page_action(int page, int f)
{
  int mode;
  ss_cmd c;
  if (page == 5 || page == 7) {
    switch (f) {
    case 0: ss_set_param(P_MIX_SELECT, (float)((selected + 1) % SS_CHANNELS + 1)); break;
    case 1:
      mode = ss_aget(&ss_a_mode[selected]);
      ss_set_param(P_CH_MODE(selected), (float)(mode == SS_MODE_RECORD ? SS_MODE_LIVE : SS_MODE_RECORD));
      break;
    case 2:
      mode = ss_aget(&ss_a_mode[selected]);
      ss_set_param(P_CH_MODE(selected), (float)(mode == SS_MODE_LOOP ? SS_MODE_LIVE : SS_MODE_LOOP));
      break;
    case 3:
      c.type = SS_CMD_CLEAR_LOOP; c.ch = (uint8_t)selected; c.note = 0; c.vel = 0;
      c.a = 0; c.b = 0; c.c = 0;
      ss_cmd_push(&c);
      break;
    case 4: ss_set_param(P_RUN, ss_aget(&ss_a_run) ? 0.0f : 1.0f); break;
    case 5: ss_store_state(); ss_store_loops(); break;
    default: break;
    }
    return;
  }
  if (page == 3 || page == 6) {
    if (f < SS_BLOCKS) ss_set_param(P_BLOCK, (float)f);
    return;
  }
  action(f);
}

static void queue_note(int note, int down, float vel)
{
  ss_cmd c;
  if (note < 0) note = 0;
  if (note > 127) note = 127;
  c.type = SS_CMD_NOTE; c.ch = (uint8_t)selected;
  c.note = (uint8_t)note;
  c.vel = (uint8_t)(down ? (vel > 0.0f ? vel * 127.0f : 100.0f) : 0.0f);
  c.a = down ? 1 : 0; c.b = 0; c.c = 0;
  ss_cmd_push(&c);
}

void vibe_on_event(const vibe_event *e)
{
  int id, r = vf_event(e, &id);
  if (r != VF_NO) return;
  if (e->type == VIBE_EV_BUTTON && e->down) {
    if (e->id == VB_HOME) { help = 1; return; }
    if (e->id == VB_RETURN) {
      if (help) { help = 0; return; }
      cur_page = 0; return;
    }
    if (help) return;
    if (e->id >= VB_F1 && e->id <= VB_F6) { page_action(cur_page, e->id - VB_F1); return; }
    if (e->id >= VB_K1 && e->id <= VB_K6) { cur_page = e->id - VB_K1; return; }
    if (e->id == VB_REC) { page_action(5, 1); return; }
    if (e->id == VB_PLAY) { ss_set_param(P_RUN, 1.0f); return; }
    if (e->id == VB_STOP) { ss_set_param(P_RUN, 0.0f); return; }
    if (e->id == VB_MENU) { cur_page = (cur_page + 1) % 8; return; }
    if (e->id == VB_DATA_PUSH) { action(1); return; }
    if (e->id == VB_LEFT) { action(0); return; }
    if (e->id == VB_RIGHT) { action(1); return; }
    if (e->id == VB_OCT_DOWN) {
      int o = ss_aget(&ss_a_oct[selected]) - 1;
      if (o < -2) o = -2;
      ss_set_param(P_CH_OCT(selected), (float)o);
      return;
    }
    if (e->id == VB_OCT_UP) {
      int o = ss_aget(&ss_a_oct[selected]) + 1;
      if (o > 2) o = 2;
      ss_set_param(P_CH_OCT(selected), (float)o);
      return;
    }
    return;
  }
  if (e->type == VIBE_EV_NOTE) {
    queue_note(e->id, e->down ? 1 : 0, e->value);
    return;
  }
  if (e->type == VIBE_EV_PAD) {
    queue_note(36 + e->id, e->down ? 1 : 0, e->value);
    return;
  }
  if (e->type == VIBE_EV_PARAM) { apply_param(e->id, e->value, 0); return; }
  if (e->type == VIBE_EV_TRANSPORT) {
    if (e->id == VIBE_TRANSPORT_PLAY) ss_aset(&ss_a_run, e->down ? 1 : 0);
    if (e->id == VIBE_TRANSPORT_TEMPO && e->value > 0.0f)
      apply_param(P_TEMPO, e->value, 1);
    return;
  }
  if (e->type == VIBE_EV_EDITOR_DATA) {
    ss_handle_editor(vibe_editor_data(), (int)e->value);
    return;
  }
  if (e->type == VIBE_EV_SAVE) {
    ss_store_state();
    ss_store_loops();
    return;
  }
  if (e->type == VIBE_EV_ENCODER) {
    int p;
    if (e->id == VE_A) { ss_set_param(P_MIX_SELECT, (float)((selected + (e->value > 0 ? 1 : -1) + SS_CHANNELS) % SS_CHANNELS + 1)); return; }
    if (e->id == VE_B) {
      ss_set_param(P_CH_MOTOR(selected),
                   (float)((ss_aget(&ss_a_motor[selected]) + (e->value > 0 ? 1 : SS_M_COUNT - 1)) % SS_M_COUNT));
      return;
    }
    if (e->id == VE_DATA) { action(e->value > 0 ? 1 : 0); return; }
    if (e->id > VE_4) return;
    if (cur_page == 0) {
      if (ss_aget(&ss_a_motor[selected]) == SS_M_B3) {
        int idx;
        if (e->id == VE_1) idx = SS_B3_SWELL;
        else if (e->id == VE_2) idx = SS_B3_MASTER;
        else if (e->id == VE_3) idx = SS_B3_DRIVE;
        else if (e->id == VE_4) idx = SS_B3_ROTARY;
        else return;
        if (idx == SS_B3_ROTARY) {
          int r = (int)vibe_param_get(P_B3(idx)) + (e->value > 0 ? 1 : -1);
          if (r < 0) r = 2;
          if (r > 2) r = 0;
          ss_set_param(P_B3(idx), (float)r);
        } else {
          ss_set_param(P_B3(idx), vibe_param_get(P_B3(idx)) + e->value * 0.01f);
        }
        return;
      }
      if (e->id == VE_1) ss_set_param(P_CH_LEVEL(selected), vibe_param_get(P_CH_LEVEL(selected)) + e->value * 0.01f);
      if (e->id == VE_2) ss_set_param(P_CH_PAN(selected), vibe_param_get(P_CH_PAN(selected)) + e->value * 0.02f);
      if (e->id == VE_3) ss_set_param(P_MASTER, vibe_param_get(P_MASTER) + e->value * 0.01f);
      if (e->id == VE_4) action(e->value > 0 ? 1 : 0);
      return;
    }
    if (cur_page == 3 || cur_page == 6) {
      p = P_BLOCK_BARS + (e->id == VE_1 ? 0 : e->id == VE_2 ? 1 : 0);
      if (e->id == VE_1) ss_set_param(P_BLOCK_BARS, vibe_param_get(P_BLOCK_BARS) + e->value);
      if (e->id == VE_2) ss_set_param(P_TEMPO, vibe_param_get(P_TEMPO) + e->value * 2.0f);
      if (e->id == VE_3) ss_set_param(P_REC_QUANT, vibe_param_get(P_REC_QUANT) + (e->value > 0 ? 1 : -1));
      if (e->id == VE_4) ss_set_param(P_LOOP_BARS, vibe_param_get(P_LOOP_BARS) + (e->value > 0 ? 1 : -1));
      (void)p;
      return;
    }
    if (cur_page == 5 || cur_page == 7) {
      if (e->id == VE_1) ss_set_param(P_CH_LEVEL(selected), vibe_param_get(P_CH_LEVEL(selected)) + e->value * 0.01f);
      if (e->id == VE_2) ss_set_param(P_CH_PAN(selected), vibe_param_get(P_CH_PAN(selected)) + e->value * 0.02f);
      if (e->id == VE_3) ss_set_param(P_CH_MODE(selected), (float)((ss_aget(&ss_a_mode[selected]) + (e->value > 0 ? 1 : SS_MODE_COUNT - 1)) % SS_MODE_COUNT));
      if (e->id == VE_4) {
        int on = (ss_aget(&ss_a_flags[selected]) & 4) ? 0 : 1;
        ss_set_param(P_CH_ARM(selected), (float)on);
      }
      return;
    }
    p = P_FX0 + PAGE_FX[cur_page < 6 ? cur_page : 4][e->id - VE_1];
    ss_set_param(p, vibe_param_get(p) + e->value * 20.0f);
  }
}

/* ---- init ------------------------------------------------------------------ */
void vibe_on_init(float sample_rate)
{
  int i;
  sr = sample_rate > 1000.0f ? sample_rate : 48000.0f;
  vibe_notes(VIBE_NOTES);
  vibe_params(PARAMS, P_COUNT);
  vibe_param_groups(GROUPS);
  vibe_editor_cards(CARDS, sizeof CARDS / sizeof CARDS[0]);
  vibe_editor_accent(0xE8A23C);
  vibe_editor_tab_color("A", 0xE8A23C);
  vibe_editor_tab_color("B", 0x57B6A3);
  vibe_editor_control(P_MOTOR, VIBE_CTL_MENU);
  vibe_editor_control(P_FX_RACK, VIBE_CTL_MENU);
  vibe_editor_control(P_BLOCK, VIBE_CTL_MENU);
  vibe_editor_control(P_MIX_SELECT, VIBE_CTL_MENU);
  for (i = 0; i < SS_CHANNELS; i++) {
    vibe_editor_control(P_CH_MODE(i), VIBE_CTL_MENU);
    vibe_editor_control(P_CH_MUTE(i), VIBE_CTL_TOGGLE);
    vibe_editor_control(P_CH_SOLO(i), VIBE_CTL_TOGGLE);
    vibe_editor_control(P_CH_ARM(i), VIBE_CTL_TOGGLE);
    vibe_editor_control(P_CH_PAN(i), VIBE_CTL_BIPOLAR);
  }
  vibe_editor_control(P_B3(SS_B3_VIB), VIBE_CTL_MENU);
  vibe_editor_control(P_B3(SS_B3_VIB_UPPER), VIBE_CTL_MENU);
  vibe_editor_control(P_B3(SS_B3_VIB_LOWER), VIBE_CTL_MENU);
  vibe_editor_control(P_B3(SS_B3_PERC), VIBE_CTL_MENU);
  vibe_editor_control(P_B3(SS_B3_PERC_FAST), VIBE_CTL_MENU);
  vibe_editor_control(P_B3(SS_B3_PERC_SOFT), VIBE_CTL_MENU);
  vibe_editor_control(P_B3(SS_B3_PERC_FIRST), VIBE_CTL_MENU);
  vibe_editor_control(P_B3(SS_B3_CLEAN), VIBE_CTL_MENU);
  vibe_editor_control(P_B3(SS_B3_ROTARY), VIBE_CTL_MENU);
  vibe_editor_control(P_B3(SS_B3_RHYTHM), VIBE_CTL_MENU);
  vibe_editor_control(P_B3(SS_B3_CHORD), VIBE_CTL_MENU);
  vf_clicks(1);

  for (i = 0; i < SS_CHANNELS; i++) {
    ss_aset(&ss_a_mode[i], SS_MODE_LIVE);
    ss_aset(&ss_a_level[i], 800);
    ss_aset(&ss_a_pan[i], 0);
  }
  for (i = 0; i < P_COUNT; i++) {
    if (i == P_PATCH) continue;
    apply_param(i, PARAMS[i].def, 0);
  }
  ss_audio_init(sr);
  ss_apply_patch(PARAMS[P_PATCH].def, 0);
  ss_load_state();
  ss_load_loops();
  sync_rec_modes();

  vibe_label(VB_K1, "SOUND");
  vibe_label(VB_K2, "ENV");
  vibe_label(VB_K3, "LFO");
  vibe_label(VB_K4, "ARP");
  vibe_label(VB_K5, "FX");
  vibe_label(VB_K6, "SEQ");
  vibe_label(VB_REC, "REC");
  vibe_label(VB_PLAY, "PLAY");
  vibe_label(VB_STOP, "STOP");
  vibe_log("side-show ready: 8 channels, 13 motors, 275 patches");
}

void vibe_on_audio(const float *in, float *out_l, float *out_r, int frames)
{
  if (frames <= 0) return;
  if (frames > VIBE_MAX_BLOCK) frames = VIBE_MAX_BLOCK;
  ss_audio_tick(out_l, out_r, frames, in);
}
