// Decorated tree: green tree with twinkling baubles and a golden star.
//
// Baubles hang on every third LED of each row, shifted from row to row so
// that no two of them are adjacent: these are the LEDs with x divisible by 3
// (see led_px). Every bauble glows up and down at its own speed. The star is
// the top LED, it shimmers.
//
// Music: half of the baubles light up with the bass (beats 1 and 3), the other
// half with the chords (beats 2 and 4). The star flashes white with every
// melody note.
//
// One run: RUN_TICKS ticks (10 s).

#include "board.h"
#include "beat.h"

#define RUN_TICKS  (2000) // ticks (5 ms each) per run

#define GREEN      (14)   // the tree itself
#define GREEN_VAR  (5)    // LEDs differ by up to this much

#define BAUBLE_VAL (150)  // brightest colour component of a bauble
#define BAUBLE_MIN (70)   // own glow of a bauble, lowest
#define BAUBLE_MAX (170)  //     and highest level; up to 255 with the music

static const rgb_t col_star  = { 255, 130,  10 };
static const rgb_t col_flash = { 255, 255, 200 };

// bauble colours
static const rgb_t palette[] =
{
	{ BAUBLE_VAL,   0,   0 }, // red
	{ BAUBLE_VAL,  75,   0 }, // gold
	{   0,  30, BAUBLE_VAL }, // blue
	{ BAUBLE_VAL,   0,  90 }, // pink
};
#define NUM_PALETTE ( (int)(sizeof(palette)/sizeof(palette[0])) )

static uint32_t t;    // time, never reset, so that baubles don't jump
static int ticks;     // ticks in current run

// colour number of the baubles: 0..NUM_HUES-1 fixed colour,
// COL_MIXED different colours
#define COL_MIXED (NUM_HUES)

static int col = COL_MIXED;

static void start(void)
{
	ticks = 0;
}

static int step(void)
{
	int done = 0;

	if( ++ticks >= RUN_TICKS )
	{
		ticks = 0;
		done  = 1;
	}
	t++;

	int n = 0; // bauble number
	for( int led=1 ; led <= NUM_LED ; led++ )
	{
		set_led( led, 0, GREEN - (led*7) % (GREEN_VAR+1), 0 );

		if( led == TOP_LED || led_px[led-1] % 3 )
			continue;

		// one twinkle takes 1.3 to 2.6 s, baubles start at different points
		uint32_t ph = ( t * (4 + n % 5) >> 2 ) + n*197;
		int level = BAUBLE_MIN + ( tri(ph) * (BAUBLE_MAX-BAUBLE_MIN) >> 8 );

		// nearest baubles (2 rows up/down, or 3 half pitches aside and a row
		// up/down) always get different colours
		int p = ( led_py[led-1]/2 + (led_px[led-1]+6)/3*2 ) % NUM_PALETTE;

		// red and blue ones play with the bass, gold and pink with the chords
		int hit = (p & 1) ? beat.chord : beat.bass;
		if( level < hit ) level = hit;

		set_led( led, 0, 0, 0 );
		light_led( led, col == COL_MIXED ? palette[p]
		                                 : hue_rgb( HUE_NUM(col), BAUBLE_VAL ), level );
		n++;
	}

	// star: slow shimmer plus the melody
	set_led( TOP_LED, 0, 0, 0 );
	light_led( TOP_LED, col_star, 190 + (tri(t*2) >> 2) );
	light_led( TOP_LED, col_flash, beat.note );

	return done;
}

static void color(int delta)
{
	col = wrap_color( col, delta, NUM_HUES+1 );
}

const effect_t effect_tree = { start, step, color };
