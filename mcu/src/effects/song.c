// "Jingle Bells" (James Pierpont, 1857, public domain) for the AY-3-8910.
//
// A register dump would not fit into the flash, so the song is kept as notes
// and turned into AY registers on the fly, 50 times a second:
//
//  channel A (left)   -- chords on beats 2 and 4 (fast arpeggio),
//                        sleigh bells (noise) on every eighth
//  channel B (centre) -- melody
//  channel C (right)  -- bass on beats 1 and 3
//
// Form: 2 bars of intro, verse (16 bars), chorus (16 bars); about 43 s.

#include "song.h"

#define FR_EIGHTH (SONG_FR_BEAT/2) // frames per eighth note (187 quarters/min)
#define FR_BAR    (8*FR_EIGHTH)    // 4/4

// note number = semitones from C1
#define NOTE(oct,semi) ( 12*((oct)-1) + (semi) )
enum
{
	F2  = NOTE(2,5),  G2 = NOTE(2,7), A2 = NOTE(2,9),
	C3  = NOTE(3,0),  D3 = NOTE(3,2), B3 = NOTE(3,11),
	C4  = NOTE(4,0),  D4 = NOTE(4,2), E4 = NOTE(4,4), F4 = NOTE(4,5),
	Fs4 = NOTE(4,6),  G4 = NOTE(4,7), A4 = NOTE(4,9), B4 = NOTE(4,11),
	C5  = NOTE(5,0),  D5 = NOTE(5,2), E5 = NOTE(5,4), F5 = NOTE(5,5),
	G5  = NOTE(5,7),  A5 = NOTE(5,9),
	REST = SONG_REST
};

// tone periods of C1..B1, times 16: round( 16 * SONG_CLOCK / (16*f) )
static const uint16_t period16[12] =
{
	54227, 51184, 48311, 45599, 43040, 40624,
	38344, 36192, 34161, 32244, 30434, 28726
};

// melody: note, length in eighths
static const uint8_t melody[][2] =
{
	// intro
	{REST,16},
	// verse
	{G4,2}, {E5,2}, {D5,2}, {C5,2},          // Dashing through the
	{G4,6}, {G4,1}, {G4,1},                  // snow, in a
	{G4,2}, {E5,2}, {D5,2}, {C5,2},          // one-horse open
	{A4,8},                                  // sleigh,
	{A4,2}, {F5,2}, {E5,2}, {D5,2},          // o'er the fields we
	{B4,8},                                  // go,
	{G5,2}, {G5,2}, {F5,2}, {D5,2},          // laughing all the
	{E5,8},                                  // way.
	{G4,2}, {E5,2}, {D5,2}, {C5,2},          // Bells on bobtails
	{G4,8},                                  // ring,
	{G4,2}, {E5,2}, {D5,2}, {C5,2},          // making spirits
	{A4,6}, {A4,2},                          // bright, what
	{A4,2}, {F5,2}, {E5,2}, {D5,2},          // fun it is to
	{G5,2}, {G5,2}, {G5,3}, {G5,1},          // ride and sing a
	{A5,2}, {G5,2}, {F5,2}, {D5,2},          // sleighing song to-
	{C5,4}, {G5,4},                          // night. Oh!
	// chorus
	{E5,2}, {E5,2}, {E5,4},                  // Jingle bells,
	{E5,2}, {E5,2}, {E5,4},                  // jingle bells,
	{E5,2}, {G5,2}, {C5,3}, {D5,1},          // jingle all the
	{E5,8},                                  // way.
	{F5,2}, {F5,2}, {F5,3}, {F5,1},          // Oh what fun it
	{F5,2}, {E5,2}, {E5,2}, {E5,1}, {E5,1},  // is to ride in a
	{E5,2}, {D5,2}, {D5,2}, {E5,2},          // one-horse open
	{D5,4}, {G5,4},                          // sleigh. Hey!
	{E5,2}, {E5,2}, {E5,4},                  // Jingle bells,
	{E5,2}, {E5,2}, {E5,4},                  // jingle bells,
	{E5,2}, {G5,2}, {C5,3}, {D5,1},          // jingle all the
	{E5,8},                                  // way.
	{F5,2}, {F5,2}, {F5,3}, {F5,1},          // Oh what fun it
	{F5,2}, {E5,2}, {E5,2}, {E5,1}, {E5,1},  // is to ride in a
	{G5,2}, {G5,2}, {F5,2}, {D5,2},          // one-horse open
	{C5,8},                                  // sleigh.
};

// chords
enum { CH_C, CH_F, CH_DM, CH_G, CH_G7, CH_D7 };

static const struct
{
	uint8_t bass[2]; // for beats 1 and 3
	uint8_t arp[3];
}
chords[] =
{
	[CH_C]  = { {C3,G2}, {C4,E4, G4} },
	[CH_F]  = { {F2,C3}, {C4,F4, A4} },
	[CH_DM] = { {D3,A2}, {D4,F4, A4} },
	[CH_G]  = { {G2,D3}, {B3,D4, G4} },
	[CH_G7] = { {G2,D3}, {B3,D4, F4} },
	[CH_D7] = { {D3,A2}, {C4,D4,Fs4} },
};

// one chord per bar
static const uint8_t harmony[] =
{
	CH_C, CH_G7,                                            // intro
	CH_C, CH_C, CH_C, CH_F,  CH_DM, CH_G, CH_G7, CH_C,      // verse
	CH_C, CH_C, CH_C, CH_F,  CH_DM, CH_G, CH_G7, CH_C,
	CH_C, CH_C, CH_C, CH_C,  CH_F,  CH_C, CH_D7, CH_G7,     // chorus
	CH_C, CH_C, CH_C, CH_C,  CH_F,  CH_C, CH_G7, CH_C,
};
#define NUM_BARS ( (int)sizeof(harmony) )

static int pos;      // frame in song
static int mel_idx;  // current note in melody[]
static int mel_age;  // frames since it started

static song_info_t info; // what the last frame plays

static void set_tone(uint8_t * regs, int ch, int note)
{
	int sh = 4 + note/12;
	uint32_t p = (period16[note%12] + (1U << (sh-1))) >> sh;

	regs[2*ch]   = p & 255;
	regs[2*ch+1] = p >> 8;
}

void song_get_info(song_info_t * si)
{
	*si = info;
}

void song_start(void)
{
	pos     = 0;
	mel_idx = 0;
	mel_age = 0;
}

int song_frame(uint8_t regs[14])
{
	int bar  = pos / FR_BAR;
	int fr   = pos % FR_BAR;          // frame in bar
	int beat = fr / (2*FR_EIGHTH);    // 0..3
	int age  = fr % (2*FR_EIGHTH);    // frame in beat
	int bell = fr % FR_EIGHTH;        // frame in eighth

	for( int i=0 ; i < 14 ; i++ )
		regs[i] = 0;

	regs[7] = 0x38; // tone on, noise off in all channels

	// melody: loud attack, then sustain; a short dip before the next note
	// separates repeated notes
	int note = melody[mel_idx][0];
	int len  = melody[mel_idx][1] * FR_EIGHTH;

	info.playing  = 1;
	info.note     = note;
	info.note_age = mel_age;
	info.beat     = beat;
	info.beat_age = age;
	if( note != REST && !mel_age ) info.notes++;
	if( !bell ) info.bells++;

	if( note != REST )
	{
		int vol = 15 - mel_age/2;
		if( vol < 12 ) vol = 12;
		if( mel_age == len-1 ) vol = 7;

		set_tone( regs, 1, note );
		regs[9] = vol;
	}
	if( ++mel_age >= len )
	{
		mel_age = 0;
		mel_idx++;
	}

	// bass, decaying
	set_tone( regs, 2, chords[harmony[bar]].bass[beat/2] );
	if( !(beat & 1) )
		regs[10] = 13 - age/3;

	// channel A: 2 frames of sleigh bells, otherwise chord or silence
	if( bell < 2 )
	{
		regs[6] = 1;    // highest noise
		regs[7] = 0x31; // A: noise on, tone off
		regs[8] = ( age < FR_EIGHTH ? 11 : 9 ) - 3*bell;
	}
	else if( beat & 1 )
	{
		set_tone( regs, 0, chords[harmony[bar]].arp[age%3] );
		regs[8] = 12 - age/3;
	}

	if( ++pos >= NUM_BARS*FR_BAR )
	{
		song_start();
		return 1;
	}
	return 0;
}
