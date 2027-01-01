#ifndef BEAT_H
#define BEAT_H

// The song turned into cues for the effects, the same for all of them.

#include <stdint.h>

#define NUM_PITCHES (15) // melody range, G4..A5 in semitones

typedef struct
{
	uint8_t playing;  // 0 before the song starts; everything else is 0 then
	uint8_t part;     // part of the song, 0..SONG_PARTS-1; one per effect

	// levels: 255 at the stroke, then fading to 0
	uint8_t bass;     // beats 1 and 3
	uint8_t chord;    // beats 2 and 4
	uint8_t pulse;    // every beat: bass or chord, whichever plays
	uint8_t note;     // melody notes

	uint8_t pitch;    // last melody note, 0 (lowest) .. NUM_PITCHES-1
	uint8_t sounding; // 1 while a melody note lasts, 0 in a rest

	// events: not 0 for one tick only
	uint8_t new_note; // 1 = a melody note starts
	uint8_t bell;     // sleigh bells (every eighth): 2 = on the beat, 1 = between
	uint8_t bar;      // 1 = a bar (4 beats) starts
} beat_t;

// updated before every step() of an effect
extern beat_t beat;

// call once per tick from the main loop
void beat_update(void);

#endif
