// Turns the state of the song into cues for the effects, see beat.h.

#include "beat.h"
#include "music.h"

#define LOW_NOTE   (43) // G4, lowest melody note, semitones from C1
#define NOTE_DECAY (12) // levels per frame (1/50 s)

beat_t beat;

void beat_update(void)
{
	static uint8_t bells, notes; // strokes and notes seen so far

	song_info_t si;
	music_get_info( &si );

	if( !si.playing )
	{
		beat = (beat_t){ 0 };
		return;
	}

	beat.playing = 1;
	beat.part    = si.part;

	beat.pulse = 255 - si.beat_age * (256/SONG_FR_BEAT);
	beat.bass  = (si.beat & 1) ? 0 : beat.pulse;
	beat.chord = (si.beat & 1) ? beat.pulse : 0;

	beat.sounding = (si.note != SONG_REST);
	beat.note     = 0;
	if( beat.sounding )
	{
		int p = si.note - LOW_NOTE;
		if( p < 0 )             p = 0;
		if( p > NUM_PITCHES-1 ) p = NUM_PITCHES-1;
		beat.pitch = p;

		if( si.note_age < 255/NOTE_DECAY )
			beat.note = 255 - si.note_age * NOTE_DECAY;
	}

	beat.new_note = (si.notes != notes);
	notes = si.notes;

	beat.bell = 0;
	if( si.bells != bells )
		beat.bell = si.beat_age < SONG_FR_BEAT/2 ? 2 : 1;
	bells = si.bells;

	beat.bar = (beat.bell == 2 && si.beat == 0);
}
