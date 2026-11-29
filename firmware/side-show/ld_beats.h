/* side-show: compiled copy of vendor/ld_beats.h. */
#ifndef LD_BEATS_H
#define LD_BEATS_H

#include "ld.h"

/* Parse a Standard MIDI File (format 0 or 1) into a loopable drum beat.
   Returns the number of notes, or -1 for an unsupported / broken file. */
int ld_midi_parse(const uint8_t *buf, int len, ld_beat *out);

/* Four built-in beats so the firmware plays immediately, with no media. */
void ld_beat_factory(int pattern, ld_beat *out);
const char *ld_beat_factory_name(int pattern);

#endif
