/* side-show: compiled copy of vendor/fx_barfly.h. */
/* bar-fly post-FX rack. All amounts are x1000 ints published by main.c.
 *
 * Chain: saturation -> compressor -> 3-band EQ -> auto-wah -> ring modulator
 *        -> phaser -> stereo chorus -> flanger -> tremolo / auto-pan -> Leslie
 *        -> stereo/tape delay -> room / hall / plate / spring reverb
 *        -> bitcrusher -> tone -> limiter -> master
 *
 * Audio flow only. No heap, no libc, no host calls. The Leslie is a clean-room
 * dual-rotor model: separate horn/drum motors, geometric Doppler and mic mix.
 */
#ifndef BAR_FLY_FX_H
#define BAR_FLY_FX_H

#include "vibe.h"

enum {
  BFX_SAT_TYPE = 0, BFX_DRIVE,
  BFX_COMP_ON, BFX_COMP_AMT,
  BFX_EQ_BASS, BFX_EQ_MID, BFX_EQ_TREBLE, BFX_TONE,
  BFX_PHASER_MIX, BFX_PHASER_RATE, BFX_PHASER_DEPTH,
  BFX_CHORUS_MIX, BFX_CHORUS_RATE, BFX_CHORUS_DEPTH,
  BFX_TREM_DEPTH, BFX_TREM_RATE, BFX_TREM_SHAPE,
  BFX_PAN_DEPTH, BFX_PAN_RATE,
  BFX_ROTARY_ON, BFX_ROTARY_SPEED, BFX_ROTARY_DEPTH, BFX_ROTARY_DRIVE,
  BFX_ROTARY_BALANCE,
  BFX_DELAY_TYPE, BFX_DELAY_MIX, BFX_DELAY_MS, BFX_DELAY_FB,
  BFX_REVERB_TYPE, BFX_REVERB_MIX, BFX_REVERB_DECAY, BFX_REVERB_DAMP,
  BFX_FLANGER_MIX, BFX_FLANGER_RATE, BFX_FLANGER_DEPTH,
  BFX_WAH_MIX, BFX_WAH_DEPTH,
  BFX_RING_MIX, BFX_RING_FREQ, BFX_RING_DEPTH,
  BFX_CRUSH_MIX, BFX_CRUSH_BITS, BFX_CRUSH_RATE,
  BFX_MASTER,
  BFX_COUNT
};

/* 0 off, 1 solid state, 2 tube. Delay: 0 off, 1 ping-pong, 2 tape.
 * Reverb: 0 off, 1 room, 2 hall, 3 plate, 4 spring.
 * Rotary speed: 0 stop, 1 slow, 2 fast. Trem shape: 0 sine, 1 tri, 2 square. */
void bfx_init(float sample_rate);
void bfx_reset(void);
void bfx_process(float *l, float *r, int n, const int *amounts);
int  bfx_rotor_hz100(void);

#endif
