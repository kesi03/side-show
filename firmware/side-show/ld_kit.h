/* side-show: compiled copy of vendor/ld_kit.h. */
#ifndef LD_KIT_H
#define LD_KIT_H

#include "ld.h"

typedef struct {
  float gain;        /* kit gain */
  float tone;        /* 0 dull .. 1 bright */
  float decay;       /* 0 tight .. 1 long */
  float humanize;    /* small timing / level variation, deterministic */
} ld_kit_ctrl;

void  ld_kit_init(float sr);
void  ld_kit_trigger(int note, int vel, float pan);   /* audio flow only */
void  ld_kit_render(float *l, float *r, int n, const ld_kit_ctrl *c); /* audio flow only */

/* Control flow: load a WAV into a kit slot. The audio flow stops that slot first. */
void  ld_kit_sample_begin(int slot);
int   ld_kit_sample_can_write(int slot);
float *ld_kit_sample_buf(int slot);
void  ld_kit_sample_commit(int slot, int frames, int rate, int channels);
void  ld_kit_sample_abort(int slot);
int   ld_kit_sample_frames(int slot);

#endif
