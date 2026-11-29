/* SIDE-SHOW eight-channel loop recorder. Audio-flow state; control flow only
 * posts commands. A loop overlays its channel: live notes and looped notes are
 * both sent to that channel's motor. Recording adds events to the existing
 * loop instead of replacing it. SPDX-License-Identifier: Apache-2.0
 */
#include "side_show.h"

typedef struct { int16_t tick; uint8_t note, vel, type; } ss_ev;

static ss_ev loops[SS_CHANNELS][SS_LOOP_EVENTS];
static int loop_len[SS_CHANNELS];
static int loop_pos[SS_CHANNELS];
static int recording[SS_CHANNELS];
static int loop_on[SS_CHANNELS];
static int stages[2][SS_LOOP_EVENTS + 1];
static int stage_index;

void ss_rec_init(void)
{
  int i, j;
  for (i = 0; i < SS_CHANNELS; i++) {
    loop_len[i] = 0; loop_pos[i] = 0; recording[i] = 0; loop_on[i] = 0;
    for (j = 0; j < SS_LOOP_EVENTS; j++) {
      loops[i][j].tick = 0; loops[i][j].note = 0;
      loops[i][j].vel = 0; loops[i][j].type = 0;
    }
  }
}

static void add_event(int ch, int tick, int note, int vel, int on)
{
  int i;
  if (ch < 0 || ch >= SS_CHANNELS || loop_len[ch] >= SS_LOOP_EVENTS) return;
  /* One note on and its matching off may be written by the same tick. */
  for (i = 0; i < loop_len[ch]; i++) {
    if (loops[ch][i].tick == (int16_t)tick && loops[ch][i].note == (uint8_t)note &&
        loops[ch][i].type == (uint8_t)(on ? 1 : 2)) return;
  }
  loops[ch][loop_len[ch]].tick = (int16_t)(tick & 0xFFFF);
  loops[ch][loop_len[ch]].note = (uint8_t)note;
  loops[ch][loop_len[ch]].vel = (uint8_t)vel;
  loops[ch][loop_len[ch]].type = (uint8_t)(on ? 1 : 2);
  loop_len[ch]++;
}

void ss_rec_note(int ch, int tick, int note, int vel, int on)
{
  if (ch < 0 || ch >= SS_CHANNELS) return;
  if (recording[ch]) add_event(ch, tick, note, vel, on);
  if (on) loop_on[ch] = 1;
}

void ss_rec_process_command(const ss_cmd *c)
{
  int ch, i, n;
  if (!c) return;
  switch (c->type) {
  case SS_CMD_CLEAR_LOOP:
    ch = c->ch;
    if (ch >= 0 && ch < SS_CHANNELS) { loop_len[ch] = 0; loop_pos[ch] = 0; }
    break;
  case SS_CMD_INSTALL_LOOP:
    ch = c->ch;
    if (ch < 0 || ch >= SS_CHANNELS) break;
    n = c->a < 0 ? 0 : c->a;
    if (n > SS_LOOP_EVENTS) n = SS_LOOP_EVENTS;
    for (i = 0; i < n; i++) {
      int w = stages[c->b & 1][i + 1];
      loops[ch][i].tick = (int16_t)((w >> 16) & 0xFFFF);
      loops[ch][i].note = (uint8_t)((w >> 8) & 0xFF);
      loops[ch][i].vel = (uint8_t)(w & 0xFF);
      loops[ch][i].type = (uint8_t)((w >> 24) & 0xFF);
    }
    loop_len[ch] = n;
    loop_pos[ch] = 0;
    recording[ch] = 0;
    loop_on[ch] = 0;                 /* never auto-start a loaded loop */
    break;
  case SS_CMD_REC_SET:
    ch = c->ch;
    if (ch >= 0 && ch < SS_CHANNELS) {
      recording[ch] = c->a ? 1 : 0;
      loop_on[ch] = c->b ? 1 : 0;
    }
    break;
  case SS_CMD_ALL_OFF:
    for (i = 0; i < SS_CHANNELS; i++) recording[i] = 0;
    break;
  default: break;
  }
}

void ss_rec_advance(int tick, void (*note_fn)(int ch, int note, int vel, int on))
{
  int ch, i;
  for (ch = 0; ch < SS_CHANNELS; ch++) {
    if (!loop_on[ch] || loop_len[ch] == 0) continue;
    for (i = 0; i < loop_len[ch]; i++) {
      if (loops[ch][i].tick != (int16_t)(tick & 0xFFFF)) continue;
      note_fn(ch, loops[ch][i].note, loops[ch][i].vel,
              loops[ch][i].type == 1);
    }
    if (tick == 0) loop_pos[ch] = 0;
  }
}

void ss_rec_install(int ch, const int *packed, int len)
{
  ss_cmd c;
  int i, n = len < SS_LOOP_EVENTS ? len : SS_LOOP_EVENTS;
  int idx = stage_index++ & 1;
  for (i = 0; i < n; i++) stages[idx][i + 1] = packed[i];
  c.type = SS_CMD_INSTALL_LOOP; c.ch = (uint8_t)ch; c.note = 0; c.vel = 0;
  c.a = n; c.b = idx; c.c = 0;
  ss_cmd_push(&c);
}

void ss_rec_export(int ch, int *packed, int cap)
{
  int i, n = ss_rec_len(ch);
  if (n > cap) n = cap;
  for (i = 0; i < n; i++) {
    packed[i] = ((int)loops[ch][i].type << 24) |
                ((loops[ch][i].tick & 0xFFFF) << 16) |
                ((loops[ch][i].vel & 0xFF) << 8) |
                (loops[ch][i].note & 0xFF);
  }
}

void ss_rec_set(int ch, int record_on, int loop_on)
{
  ss_cmd c;
  c.type = SS_CMD_REC_SET; c.ch = (uint8_t)ch; c.note = 0; c.vel = 0;
  c.a = record_on; c.b = loop_on; c.c = 0;
  ss_cmd_push(&c);
}

int ss_rec_len(int ch)
{
  if (ch < 0 || ch >= SS_CHANNELS) return 0;
  return loop_len[ch];
}
