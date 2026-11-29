/* SIDE-SHOW song blocks: intro / verse / chorus / solo / middle / bridge /
 * outro and friends. A block selects what each of the eight channels does; it
 * owns no DSP. The audio flow advances blocks at bar boundaries from the host
 * transport; the control flow edits the table and posts it atomically.
 * SPDX-License-Identifier: Apache-2.0
 */
#include "side_show.h"

const char *const SS_BLOCK_NAMES[SS_BLOCKS] = {
  "INTRO", "VERSE", "CHORUS", "SOLO", "MIDDLE", "BRIDGE",
  "OUTRO", "BREAK", "BUILD", "AMBIENCE"
};

volatile int ss_a_block_bars[SS_BLOCKS];
volatile int ss_a_block_next[SS_BLOCKS];
volatile int ss_a_block_loops[SS_BLOCKS];
volatile int ss_a_block_modes[SS_BLOCKS];

static int cur_block;
static int req_block;
static int bar_count;
static int last_tick;

void ss_blocks_init(void)
{
  int i;
  for (i = 0; i < SS_BLOCKS; i++) {
    ss_aset(&ss_a_block_bars[i], 4);
    ss_aset(&ss_a_block_next[i], (i + 1) % SS_BLOCKS);
    ss_aset(&ss_a_block_loops[i], 1);
    ss_aset(&ss_a_block_modes[i], 0);       /* inherit the channel's own mode */
  }
  cur_block = 0; req_block = 0; bar_count = 0; last_tick = 0;
  ss_aset(&ss_a_block_cur, 0);
}

void ss_blocks_set(int block, int field, int value)
{
  if (block < 0 || block >= SS_BLOCKS) return;
  switch (field) {
  case 0: ss_aset(&ss_a_block_bars[block], value); break;
  case 1: ss_aset(&ss_a_block_next[block], value); break;
  case 2: ss_aset(&ss_a_block_loops[block], value); break;
  case 3: ss_aset(&ss_a_block_modes[block], value); break;
  default: break;
  }
}

int ss_blocks_bar(int tick)
{
  return (tick / 16) - bar_count;
}

int ss_blocks_effective_mode(int ch, int fallback)
{
  int bits = ss_aget(&ss_a_block_modes[cur_block]);
  int m = (bits >> (ch * 2)) & 3;
  if (m == 1) return SS_MODE_LIVE;   /* mute: no loop, no recording */
  if (m == 2) return SS_MODE_LOOP;
  if (m == 3) return SS_MODE_RECORD;
  return fallback;
}

void ss_blocks_audio(int tick, int playing, int block_req)
{
  int bars, loops;
  if (block_req >= 0 && block_req < SS_BLOCKS && block_req != req_block) {
    req_block = block_req;
    cur_block = block_req;
    bar_count = tick / 16;
    ss_aset(&ss_a_block_cur, cur_block);
  }
  if (tick < last_tick) bar_count = tick / 16;   /* transport wrapped */
  last_tick = tick;
  bars = ss_aget(&ss_a_block_bars[cur_block]);
  loops = ss_aget(&ss_a_block_loops[cur_block]);
  if (bars < 1) bars = 1;
  if (loops < 1) loops = 1;
  if (playing && tick / 16 - bar_count >= bars * loops) {
    int next = ss_aget(&ss_a_block_next[cur_block]);
    if (next < 0 || next >= SS_BLOCKS) next = (cur_block + 1) % SS_BLOCKS;
    cur_block = next;
    req_block = next;
    bar_count = tick / 16;
    ss_aset(&ss_a_block_cur, next);
    ss_aset(&ss_a_block_req, next);
  }
}
