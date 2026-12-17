// Garland comet: a light with a fading tail runs along the LED chain.
//
// Every LED of the chain is next to the following one on the board, so the
// comet winds through the whole tree: from the middle of the bottom row
// (LED1) to LED64 near the top, then the same way back.
//
// Music: the comet surges forward on every beat. Its head flashes white with
// every melody note and takes the colour of the note, so the tail shows the
// last notes played.
//
// One run: there and back, about 6 s.

#include "board.h"
#include "beat.h"

// speed, 1/256 LED per tick (5 ms); on average 32 = 25 LEDs per second
#define SPEED_MIN (14)
#define SPEED_VAR (34)  // added right on the beat, then less and less
#define TAIL      (14)  // tail length, LEDs
#define COMET_VAL (255) // brightest colour component

#define HEAD_LEN  (2)   // LEDs of the head that flash white

// the comet is gone when the end of its tail leaves the chain
#define PATH_END ( (NUM_LED-1 + TAIL) * 256 )

static int pos; // head, 1/256 LED from the beginning of the path
static int dir; // 0: from LED1 to LED64, 1: back
static uint16_t hue[NUM_LED]; // colour the head had at every LED, in path order

// colour number: 0..NUM_HUES-1 fixed colour, COL_PITCH by melody note
#define COL_PITCH (NUM_HUES)

static int col = COL_PITCH;

static void start(void)
{
	pos = -256;
	dir = 0;
}

static int step(void)
{
	int done = 0;

	pos += SPEED_MIN + (beat.pulse * SPEED_VAR >> 8);
	if( pos >= PATH_END )
	{
		pos  = -256;
		dir  = !dir;
		done = !dir;
	}

	static const rgb_t white = { 150, 150, 150 };

	fill_base();

	for( int i=0 ; i < NUM_LED ; i++ )
	{
		int behind = pos - i*256; // distance behind the head
		int level;

		if( behind <= -256 || behind >= TAIL*256 )
			continue;
		if( behind < 0 )
			level = 255 + behind; // head is coming
		else
			level = 255 - behind / TAIL;

		if( behind < 256 ) // the head is here
			hue[i] = PITCH_HUE( beat.pitch );

		int led = dir ? NUM_LED-i : i+1;

		light_led( led, hue_rgb( col == COL_PITCH ? hue[i] : HUE_NUM( col ), COMET_VAL ), level );
		if( behind < HEAD_LEN*256 )
			light_led( led, white, level * beat.note >> 8 );
	}

	return done;
}

static void color(int delta)
{
	col = wrap_color( col, delta, NUM_HUES+1 );
}

const effect_t effect_comet = { start, step, color };
