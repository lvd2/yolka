#ifndef PT3_PLAYER_H
#define PT3_PLAYER_H

#include <stdint.h>

// Player for ProTracker 3 modules (.pt3), the format of the ZX Spectrum scene.
// They can be made and edited with Vortex Tracker II.
//
// Made for ProTracker 3.5 and later and for Vortex Tracker; older modules will
// play as well, but with slightly different volumes and tuning. Turbo Sound
// modules (two chips) play only their first half.

#define PT3_R13_KEEP (0xFF) // in regs[13]: don't write R13, as any write
                            // restarts the envelope

// what is being played
typedef struct
{
	uint8_t pos;     // position in the song
	uint8_t row;     // row in the pattern
	uint8_t tick;    // frames since the row started
	struct
	{
		uint8_t on;   // 1 = a note is being played
		uint8_t note; // semitones from C1
		uint8_t hit;  // 1 = the note has started in this frame
	}
	ch[3];
} pt3_info_t;

extern pt3_info_t pt3_info;

// go to the beginning of the module, which must stay in memory
void pt3_start(const uint8_t * module);

// compute AY registers R0..R13 for the next 1/50 s; repeats endlessly
void pt3_frame(uint8_t regs[14]);

#endif
