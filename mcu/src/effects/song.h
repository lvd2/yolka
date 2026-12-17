#ifndef SONG_H
#define SONG_H

#include <stdint.h>

#define SONG_RATE_HZ (50)       // song_frame() calls per second
#define SONG_CLOCK   (1773400)  // AY clock the note periods are made for

#define SONG_FR_BEAT (16)       // frames per beat (quarter note)
#define SONG_REST    (255)      // "no note"

// what is being played, for the lights
typedef struct
{
	uint8_t playing;  // 0 until the first frame of the song
	uint8_t note;     // melody note, semitones from C1, or SONG_REST
	uint8_t note_age; // frames since the melody note started
	uint8_t beat;     // 0..3: bass plays on 0 and 2, chords on 1 and 3
	uint8_t beat_age; // frames since the beat started, 0..SONG_FR_BEAT-1
	uint8_t notes;    // +1 at every melody note, wraps around
	uint8_t bells;    // +1 at every stroke of the sleigh bells, wraps around
} song_info_t;

// go to the beginning of the song
void song_start(void);

// compute AY registers R0..R13 for the next 1/50 s (R13 is never used);
// returns 1 when this was the last frame, the song then starts over
int song_frame(uint8_t regs[14]);

// what the last song_frame() call plays; must not be interrupted by it
void song_get_info(song_info_t * si);

#endif
