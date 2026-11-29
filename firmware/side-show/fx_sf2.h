/* side-show: compiled copy of vendor/fx_sf2.h. */
/* SPDX-License-Identifier: Apache-2.0
 *
 * Master effects chain for SF2 PLAYER. All state is owned by the audio flow;
 * the control flow only publishes 0..1000 amounts through atomic parameters.
 */
#ifndef SF2_FX_H
#define SF2_FX_H

#include "vibe.h"

enum {
  SFX_DRIVE = 0,
  SFX_CHORUS,
  SFX_DELAY,
  SFX_FEEDBACK,
  SFX_REVERB,
  SFX_DECAY,
  SFX_TREMOLO,
  SFX_TONE,
  SFX_COUNT
};

/* Called once from vibe_on_init with the host sample rate. */
void sfx_init(float sample_rate);

/* In-place stereo processing. amounts[] is indexed by FX_* and holds 0..1000. */
void sfx_process(float *l, float *r, int frames, const int *amounts);

#endif
