#ifndef SONG_H
#define SONG_H

#include <stdint.h>

#define SONG_RATE_HZ (50)       // song_frame() calls per second
#define SONG_CLOCK   (1750000)  // AY clock the module is made for

#define SONG_FR_BEAT (16)       // frames per beat (quarter note)
#define SONG_REST    (255)      // "no note"
#define SONG_PARTS   (9)        // parts of the song, one per effect

// what is being played, for the lights; beats and bells go on all the time,
// even where the arrangement leaves some of them out
typedef struct
{
	uint8_t playing;  // 0 until the first frame of the song
	uint8_t part;     // 0..SONG_PARTS-1
	uint8_t note;     // melody note, semitones from C1, or SONG_REST; always
	                  // G4..A5, as if the song never left the key of C
	uint8_t note_age; // frames since the melody note started
	uint8_t beat;     // 0..3: 0 and 2 are for the bass, 1 and 3 for the chords
	uint8_t beat_age; // frames since the beat started, 0..SONG_FR_BEAT-1
	uint8_t notes;    // +1 at every melody note, wraps around
	uint8_t bells;    // +1 at every stroke of the sleigh bells (eighth), wraps around
} song_info_t;

// go to the beginning of the song; must not be interrupted by song_frame()
void song_start(void);

// compute AY registers R0..R13 for the next 1/50 s; 0xFF in regs[13]: don't
// write R13 (PT3_R13_KEEP); repeats endlessly, returns 1 in the first frame of
// the song
int song_frame(uint8_t regs[14]);

// what the last song_frame() call plays; must not be interrupted by it
void song_get_info(song_info_t * si);

#endif
