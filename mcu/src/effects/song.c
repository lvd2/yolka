// Plays xmas_song.pt3, and tells the lights what is being played.
//
// The music is all in the module: "Jingle Bells" (James Pierpont, 1857, public
// domain). To change it, open it in Vortex Tracker II.
//
//  channel A (left)   -- accompaniment, sleigh bells
//  channel B (centre) -- melody; the lights follow its notes, so an echo or a
//                        retriggered note belongs elsewhere
//  channel C (right)  -- bass and chords, drums
//
// A row is a sixteenth, a pattern 4 bars: 64 rows, 4 frames each. In the swing
// part the rows are 5, 5, 3 and 3 frames long, so a beat always takes 16 frames.

#include "pt3_player.h"
#include "song.h"

__asm__(
	".section .rodata.song_pt3,\"a\"\n"
	"song_pt3: .incbin \"xmas_song.pt3\"\n"
	".balign 4\n"
	".previous\n"
);
extern const uint8_t song_pt3[];

// where the parts of the song start
static const struct
{
	uint8_t pos; // position in the module
	uint8_t key; // how much higher than C it is, in semitones
}
parts[SONG_PARTS] =
{
	{  0, 0 }, // intro; verse
	{  5, 0 }, // chorus
	{ 11, 0 }, // interlude; verse with variations
	{ 16, 0 }, // chorus in swing
	{ 20, 0 }, // chorus in C minor, music box
	{ 24, 0 }, // solo in C minor
	{ 28, 0 }, // verse with a counter-melody
	{ 32, 2 }, // bridge; chorus in D major
	{ 37, 4 }, // chorus in E major; ending
};

static song_info_t info; // what the last frame plays

void song_start(void)
{
	pt3_start( song_pt3 );
	info.playing = 0; // until the first frame
}

void song_get_info(song_info_t * si)
{
	*si = info;
}

int song_frame(uint8_t regs[14])
{
	pt3_frame( regs );

	int row_starts = !pt3_info.tick;

	int part = SONG_PARTS-1;
	while( pt3_info.pos < parts[part].pos )
		part--;

	info.playing = 1;
	info.part    = part;

	if( row_starts && !(pt3_info.row & 3) )
		info.beat_age = 0;
	else
		info.beat_age++;
	info.beat = (pt3_info.row / 4) & 3;

	if( row_starts && !(pt3_info.row & 1) )
		info.bells++;

	if( pt3_info.ch[1].hit )
	{
		info.notes++;
		info.note_age = 0;
	}
	else if( info.note_age < 255 )
		info.note_age++;

	if( pt3_info.ch[1].hit )
		info.note = pt3_info.ch[1].note - parts[part].key;
	else if( !pt3_info.ch[1].on )
		info.note = SONG_REST;

	return row_starts && !pt3_info.pos && !pt3_info.row;
}
