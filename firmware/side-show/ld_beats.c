/* side-show: compiled copy of vendor/ld_beats.c. */
/* SPDX-License-Identifier: Apache-2.0 – Copyright 2026 keste. VIBE FM SDK, see sdk/LICENSE and sdk/NOTICE. */
/* Standard MIDI File reader: drum notes only, merged and sorted, ready to loop. */
#include "ld_beats.h"

static int rd16(const uint8_t *p) { return (p[0] << 8) | p[1]; }
static uint32_t rd32(const uint8_t *p)
{
  return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

static int vlq(const uint8_t *p, int end, int *at)
{
  uint32_t v = 0;
  int i = *at;
  while (i < end) {
    uint8_t c = p[i++];
    v = (v << 7) | (c & 0x7f);
    if (!(c & 0x80)) { *at = i; return (int)(v > 0x7fffffffu ? 0x7fffffff : v); }
  }
  *at = i;
  return (int)v;
}

static void add(ld_beat *b, int tick, int note, int vel, int len)
{
  if (b->count >= LD_BEAT_NOTES) return;
  ld_note *n = &b->n[b->count++];
  n->tick = (uint16_t)(tick & 0xffff);
  n->note = (uint8_t)note;
  n->vel = (uint8_t)(vel < 1 ? 1 : vel > 127 ? 127 : vel);
  n->len = (uint16_t)(len < 1 ? 1 : len > 0xffff ? 0xffff : len);
}

static void sort_notes(ld_beat *b)
{
  int i, j;
  for (i = 1; i < b->count; i++) {
    ld_note x = b->n[i];
    j = i - 1;
    while (j >= 0 && b->n[j].tick > x.tick) { b->n[j + 1] = b->n[j]; j--; }
    b->n[j + 1] = x;
  }
}

int ld_midi_parse(const uint8_t *buf, int len, ld_beat *out)
{
  int pos, fmt, ntrk, div, tr, tempo_seen = 0, max_end = 0;
  if (!buf || !out || len < 14) return -1;
  if (buf[0] != 'M' || buf[1] != 'T' || buf[2] != 'h' || buf[3] != 'd') return -1;
  fmt = rd16(buf + 8); ntrk = rd16(buf + 10); div = rd16(buf + 12);
  if (div & 0x8000) return -1;                 /* SMPTE timecode: not a drum beat */
  if (ntrk < 1 || ntrk > 64) return -1;
  memset(out, 0, sizeof *out);
  out->tpq = div > 0 ? div : 96;
  out->total = out->tpq * 4;
  pos = 14;
  for (tr = 0; tr < ntrk && pos + 8 <= len; tr++) {
    uint16_t on_tick[128], on_vel[128];
    uint8_t on_flag[128];
    int clen, end, p, tick = 0, status = 0, type;
    if (buf[pos] != 'M' || buf[pos + 1] != 'T' || buf[pos + 2] != 'r' || buf[pos + 3] != 'k') break;
    clen = (int)rd32(buf + pos + 4);
    end = pos + 8 + clen;
    if (end > len) end = len;
    p = pos + 8;
    memset(on_tick, 0, sizeof on_tick);
    memset(on_vel, 0, sizeof on_vel);
    memset(on_flag, 0, sizeof on_flag);
    while (p < end) {
      uint8_t c;
      int delta, at = p, mlen;
      delta = vlq(buf, end, &at);
      tick += delta;
      if (at >= end) break;
      p = at;
      c = buf[p];
      if (c & 0x80) { status = c; p++; }
      if (!status || p > end) break;
      if (status == 0xff) {
        if (p >= end) break;
        type = buf[p++];
        at = p; mlen = vlq(buf, end, &at); p = at;
        if (p + mlen > end) break;
        if (type == 0x51 && mlen >= 3 && !tempo_seen) {
          uint32_t us = ((uint32_t)buf[p] << 16) | ((uint32_t)buf[p + 1] << 8) | buf[p + 2];
          if (us > 1000 && us < 20000000) {
            float bpm = 60000000.0f / (float)us;
            if (bpm >= 20.0f && bpm <= 400.0f) { out->bpm = bpm; tempo_seen = 1; }
          }
        }
        p += mlen;
        if (type == 0x2f) break;
      } else if (status == 0xf0 || status == 0xf7) {
        at = p; mlen = vlq(buf, end, &at); p = at;
        if (p + mlen > end) break;
        p += mlen;
      } else if ((status & 0xf0) == 0x90) {
        int note, vel;
        if (p + 2 > end) break;
        note = buf[p]; vel = buf[p + 1]; p += 2;
        if (note < 128 && vel > 0) {
          on_tick[note] = (uint16_t)tick; on_vel[note] = (uint8_t)vel; on_flag[note] = 1;
        } else if (note < 128 && on_flag[note]) {
          int lt = tick - on_tick[note];
          add(out, on_tick[note], note, on_vel[note], lt);
          on_flag[note] = 0;
        }
      } else if ((status & 0xf0) == 0x80) {
        int note;
        if (p + 2 > end) break;
        note = buf[p]; p += 2;
        if (note < 128 && on_flag[note]) {
          add(out, on_tick[note], note, on_vel[note], tick - on_tick[note]);
          on_flag[note] = 0;
        }
      } else if ((status & 0xf0) == 0xc0 || (status & 0xf0) == 0xd0) {
        if (p >= end) break;
        p++;
      } else {
        if (p + 2 > end) break;
        p += 2;
      }
    }
    for (type = 0; type < 128; type++) if (on_flag[type]) {
      add(out, on_tick[type], type, on_vel[type], out->tpq / 4);
      on_flag[type] = 0;
    }
    pos = end;
  }
  if (fmt > 2 || out->count < 1) return -1;
  sort_notes(out);
  for (pos = 0; pos < out->count; pos++) {
    int e = out->n[pos].tick + out->n[pos].len;
    if (e > max_end) max_end = e;
  }
  if (max_end > out->tpq * 256) max_end = out->tpq * 256;
  out->total = ((max_end + out->tpq - 1) / out->tpq) * out->tpq;
  if (out->total < out->tpq * 2) out->total = out->tpq * 4;
  return out->count;
}

static const char *const FACTORY_NAME[4] = { "FOUR FLOOR", "BACKBEAT", "BREAK", "SHUFFLE" };

const char *ld_beat_factory_name(int pattern)
{
  if (pattern < 0 || pattern > 3) pattern = 0;
  return FACTORY_NAME[pattern];
}

void ld_beat_factory(int pattern, ld_beat *out)
{
  int i;
  memset(out, 0, sizeof *out);
  out->tpq = 96;
  out->total = 96 * 4;
  out->bpm = 0.0f;
  if (pattern < 0 || pattern > 3) pattern = 0;
  for (i = 0; i < 16; i++) {
    int t = i * 6;
    int hat = (i & 1) ? 52 : 76;
    if (pattern == 2 && (i == 3 || i == 11)) continue;
    add(out, t, i % 4 == 2 ? 46 : 42, hat, 3);
  }
  if (pattern == 0) {
    for (i = 0; i < 4; i++) add(out, i * 24, 36, 116, 8);
    add(out, 24, 38, 112, 10); add(out, 72, 38, 118, 10);
  } else if (pattern == 1) {
    add(out, 0, 36, 118, 8); add(out, 36, 36, 96, 8); add(out, 60, 36, 104, 8);
    add(out, 24, 38, 120, 10); add(out, 72, 38, 120, 10);
    add(out, 88, 46, 92, 6);
  } else if (pattern == 2) {
    add(out, 0, 36, 120, 8); add(out, 42, 36, 98, 8); add(out, 54, 36, 86, 8);
    add(out, 24, 38, 122, 10); add(out, 66, 38, 118, 10); add(out, 76, 38, 80, 8);
  } else {
    add(out, 0, 36, 116, 8); add(out, 30, 36, 90, 8); add(out, 48, 36, 104, 8); add(out, 78, 36, 88, 8);
    add(out, 24, 38, 118, 10); add(out, 72, 38, 118, 10);
    for (i = 0; i < 8; i++) { int t = i * 12 + (i & 1 ? 3 : 0); add(out, t, 42, i & 1 ? 58 : 78, 3); }
  }
  sort_notes(out);
  out->count = out->count > LD_BEAT_NOTES ? LD_BEAT_NOTES : out->count;
}
