/* side-show: compiled copy of vendor/ld.h. */
/* SPDX-License-Identifier: Apache-2.0 – Copyright 2026 keste. VIBE FM SDK, see sdk/LICENSE and sdk/NOTICE. */
#ifndef LD_H
#define LD_H

#include "vibe.h"

/* The SDK supplies these in vibe_sdk.c; a freestanding firmware has no libc
   headers, so declare the few we use here. */
void *memset(void *d, int c, size_t n);
void *memcpy(void *d, const void *s, size_t n);
int   memcmp(const void *x, const void *y, size_t n);
size_t strlen(const char *s);
int   strcmp(const char *a, const char *b);
int   strncmp(const char *a, const char *b, size_t n);

#define LD_PADS        16
#define LD_KITS        16
#define LD_VOICES      32
#define LD_BEAT_NOTES  512
#define LD_BEAT_BUFS   2
#define LD_SAMPLE_MAX  192000   /* floats per kit slot: 2 s stereo at 48 kHz, 4 s mono at 48 kHz */
#define LD_MIDI_MAX    262144   /* a loaded .mid, up to 256 KB */
#define LD_QUEUE       128

/* A Standard MIDI File note, reduced to what a drum machine needs. */
typedef struct {
  uint16_t tick;                /* absolute tick from the track start */
  uint16_t len;                 /* note length in ticks */
  uint8_t  note;                /* GM drum note */
  uint8_t  vel;                 /* 1..127 */
} ld_note;

typedef struct {
  ld_note n[LD_BEAT_NOTES];
  int     count;
  int     tpq;                  /* ticks per quarter */
  int     total;                /* ticks until the loop wraps */
  float   bpm;                  /* first tempo meta event, or 0 */
  char    name[44];             /* file name, short enough for the display */
} ld_beat;

/* Kit slot names follow General MIDI percussion plus DrumGizmo-style aliases. */
extern const char *const LD_KIT_NAME[LD_KITS];
extern const uint8_t LD_KIT_NOTE[LD_KITS];

int  ld_kit_slot_for_note(int note);   /* GM note -> kit slot */
int  ld_kit_pad_note(int pad);         /* pad 0..15 -> a useful GM drum note */

#endif
