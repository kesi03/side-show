/* SIDE-SHOW -- shared definitions for the eight-channel performance firmware.
 *
 * SPDX-License-Identifier: Apache-2.0 (side-show glue); see vendor/ for the
 * licences of the copied motor and effect DSP.
 */
#ifndef SIDE_SHOW_H
#define SIDE_SHOW_H

#include "vibe.h"
#include "vibe_dsp.h"

#define SS_CHANNELS   8
#define SS_BLOCKS     10
#define SS_LOOP_TICKS 256              /* 16 bars of sixteenth notes */
#define SS_LOOP_EVENTS 256             /* note events per channel loop */
#define SS_CMD_RING   256
#define SS_FX_PARAMS  16
#define SS_B3_PARAMS  46

/* Motor order is permanent: patches.h and the Editor use these numbers. */
enum {
  SS_M_DX7 = 0, SS_M_OPL3, SS_M_B3, SS_M_MDA_PIANO, SS_M_MDA_ELPIANO,
  SS_M_BAR_ROCK, SS_M_QUARTET, SS_M_SF2, SS_M_FIZZY, SS_M_DRUMMER, SS_M_DX10,
  SS_M_MDA_SUB_BASS, SS_M_MDA_JX10, SS_M_COUNT
};

/* Effect racks copied from the upstream apps. */
enum {
  SS_FX_BYPASS = 0, SS_FX_MDA, SS_FX_OPL3, SS_FX_WAH, SS_FX_BARROCK,
  SS_FX_SF2, SS_FX_STACK, SS_FX_COUNT
};

/* Channel loop modes. A loop overlays the channel: live notes still pass. */
enum { SS_MODE_LIVE = 0, SS_MODE_RECORD, SS_MODE_LOOP, SS_MODE_COUNT };

/* The real B3 engine's 46 factory controls, in firmware/b3/main.c order. */
enum {
  SS_B3_U1 = 0, SS_B3_U2, SS_B3_U3, SS_B3_U4, SS_B3_U5,
  SS_B3_U6, SS_B3_U7, SS_B3_U8, SS_B3_U9,
  SS_B3_L1, SS_B3_L2, SS_B3_L3, SS_B3_L4, SS_B3_L5,
  SS_B3_L6, SS_B3_L7, SS_B3_L8, SS_B3_L9,
  SS_B3_P1, SS_B3_P2, SS_B3_P3, SS_B3_P4, SS_B3_P5,
  SS_B3_P6, SS_B3_P7, SS_B3_P8, SS_B3_P9,
  SS_B3_VIB, SS_B3_VIB_UPPER, SS_B3_VIB_LOWER,
  SS_B3_PERC, SS_B3_PERC_FAST, SS_B3_PERC_SOFT, SS_B3_PERC_FIRST,
  SS_B3_CLEAN, SS_B3_DRIVE, SS_B3_OUTPUT, SS_B3_REVERB,
  SS_B3_SWELL, SS_B3_MASTER, SS_B3_ROTARY, SS_B3_RHYTHM,
  SS_B3_BPM, SS_B3_SWING, SS_B3_DRUM_LEVEL, SS_B3_CHORD,
  SS_B3_COUNT = SS_B3_PARAMS
};

/* Commands from the control flow to the audio flow. One writer, one reader. */
enum {
  SS_CMD_NOTE = 1, SS_CMD_ALL_OFF, SS_CMD_CLEAR_LOOP, SS_CMD_INSTALL_LOOP,
  SS_CMD_BLOCK_SET, SS_CMD_PATCH, SS_CMD_SET_MOTOR, SS_CMD_REC_SET,
  SS_CMD_B3_PARAM, SS_CMD_B3_PATCH
};
typedef struct {
  uint8_t type, ch, note, vel;
  int a, b, c;
  float f;
} ss_cmd;

/* Canonical effect slots, all 0..1000. */
enum {
  SS_FXD_DRIVE = 0, SS_FXD_CHORUS, SS_FXD_PHASER, SS_FXD_FLANGER,
  SS_FXD_TREM, SS_FXD_PAN, SS_FXD_DELAY, SS_FXD_FEEDBACK, SS_FXD_REVERB,
  SS_FXD_WAH, SS_FXD_ROTARY, SS_FXD_CRUSH, SS_FXD_RING,
  SS_FXD_LOW, SS_FXD_MID, SS_FXD_HIGH, SS_FXD_MASTER
};

/* ---- parameter indices ---------------------------------------------------- */
enum {
  P_MOTOR = 0, P_PATCH, P_FX_RACK, P_TEMPO, P_RUN, P_BLOCK, P_BLOCK_BARS,
  P_BLOCK_AUTO, P_REC_QUANT, P_LOOP_BARS, P_MASTER, P_MIX_SELECT,
  P_FX0, P_FX_LAST = P_FX0 + SS_FX_PARAMS - 1,
  P_CH_FIRST
};
/* Per channel: motor, patch, mode, level, pan, mute, solo, arm, octave. */
#define SS_CH_PARAMS 9
#define P_CH(N) (P_CH_FIRST + (N) * SS_CH_PARAMS)
#define P_CH_MOTOR(N)  (P_CH(N) + 0)
#define P_CH_PATCH(N)  (P_CH(N) + 1)
#define P_CH_MODE(N)   (P_CH(N) + 2)
#define P_CH_LEVEL(N)  (P_CH(N) + 3)
#define P_CH_PAN(N)    (P_CH(N) + 4)
#define P_CH_MUTE(N)   (P_CH(N) + 5)
#define P_CH_SOLO(N)   (P_CH(N) + 6)
#define P_CH_ARM(N)    (P_CH(N) + 7)
#define P_CH_OCT(N)    (P_CH(N) + 8)
#define P_B3_FIRST (P_CH_FIRST + SS_CHANNELS * SS_CH_PARAMS)
#define P_B3(N)    (P_B3_FIRST + (N))
#define P_COUNT (P_B3_FIRST + SS_B3_PARAMS)

/* ---- cross-flow state ----------------------------------------------------- */
extern volatile int ss_a_motor[SS_CHANNELS];
extern volatile int ss_a_patch[SS_CHANNELS];
extern volatile int ss_a_mode[SS_CHANNELS];
extern volatile int ss_a_level[SS_CHANNELS];
extern volatile int ss_a_pan[SS_CHANNELS];
extern volatile int ss_a_flags[SS_CHANNELS];   /* bit 0 mute, 1 solo, 2 arm */
extern volatile int ss_a_oct[SS_CHANNELS];
extern volatile int ss_a_b3[SS_B3_PARAMS]; /* B3 controls, x1000 */
extern volatile int ss_a_fx[SS_FX_PARAMS];
extern volatile int ss_a_rack;
extern volatile int ss_a_master;
extern volatile int ss_a_tempo;
extern volatile int ss_a_run;
extern volatile int ss_a_block_req;
extern volatile int ss_a_block_cur;
extern volatile int ss_a_tick;
extern volatile int ss_a_status_dirty;

int  ss_aget(const volatile int *p);
void ss_aset(volatile int *p, int v);
int  ss_scaled(float v);
float ss_q(int v);
int  ss_b3_scaled(float v);          /* B3 values can reach 400 bpm */
float ss_b3_q(int v);

/* ---- control flow --------------------------------------------------------- */
void ss_store_state(void);
void ss_load_state(void);
void ss_store_loops(void);
void ss_load_loops(void);
void ss_apply_patch(int index, int ch);
void ss_set_param(int index, float value);
void ss_status(char *buf, int cap);
void ss_editor_send_status(void);
void ss_handle_editor(const uint8_t *b, int n);

/* ---- audio flow ----------------------------------------------------------- */
void ss_cmd_push(const ss_cmd *c);
void ss_audio_init(float sr);
void ss_audio_tick(float *l, float *r, int frames, const float *in);

/* ---- motors --------------------------------------------------------------- */
void ss_motors_init(float sr);
void ss_motors_note_on(int motor, int note, int vel, int patch);
void ss_motors_note_off(int motor, int note);
void ss_motors_all_off(void);
void ss_motors_render(int motor, float *l, float *r, int n, int patch);
void ss_motors_ctrl(int motor, int patch, const int *fx, int master);
void ss_b3_apply_all(void);     /* audio flow: read the published B3 snapshot */
void ss_b3_apply_one(int idx, float value);

/* ---- effects -------------------------------------------------------------- */
void ss_fx_init(float sr);
void ss_fx_process(float *l, float *r, int n, int rack, const int *v);

/* ---- recorder / blocks ---------------------------------------------------- */
void ss_rec_init(void);
void ss_rec_process_command(const ss_cmd *c);
void ss_rec_note(int ch, int tick, int note, int vel, int on);
void ss_rec_advance(int tick, void (*note_fn)(int ch, int note, int vel, int on));
void ss_rec_install(int ch, const int *packed, int len);
void ss_rec_export(int ch, int *packed, int cap);
void ss_rec_set(int ch, int record_on, int loop_on);
int  ss_rec_len(int ch);

void ss_blocks_init(void);
void ss_blocks_audio(int tick, int playing, int block_req);
int  ss_blocks_bar(int tick);
int  ss_blocks_effective_mode(int ch, int fallback);
void ss_blocks_set(int block, int field, int value);
extern const char *const SS_BLOCK_NAMES[SS_BLOCKS];
extern volatile int ss_a_block_bars[SS_BLOCKS];
extern volatile int ss_a_block_next[SS_BLOCKS];
extern volatile int ss_a_block_loops[SS_BLOCKS];
extern volatile int ss_a_block_modes[SS_BLOCKS];   /* 2 bits per channel */

#endif /* SIDE_SHOW_H */
