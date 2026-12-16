#ifndef SONG_H
#define SONG_H

#include <stdint.h>

#define SONG_RATE_HZ (50)       // song_frame() calls per second
#define SONG_CLOCK   (1773400)  // AY clock the note periods are made for

// go to the beginning of the song
void song_start(void);

// compute AY registers R0..R13 for the next 1/50 s (R13 is never used);
// returns 1 when this was the last frame, the song then starts over
int song_frame(uint8_t regs[14]);

#endif
