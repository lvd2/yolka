// Splash effect: concentric waves from the board centre (from splash_effect).
//
// LEDs are grouped into 9 concentric rings around LED23. The current ring
// is lit in the splash colour, the rings right inside and outside it are
// dimmer. Every 300 ms the ring moves one step outward; once it has left
// the board, a new splash starts. Colour is fixed, or (default) a random
// colour for every splash.
//
// One run: one splash.

#include "effects.h"

#define NUM_RINGS  (9)
#define RING_TICKS (60) // ticks (5 ms each) the splash stays on one ring
#define SPREAD     (1)  // rings before/after active one, lit dimmer
#define DIM_SHIFT  (3)  // neighbour ring = colour >> DIM_SHIFT (1/8)

// ring = round( distance_from_LED23 / 13 mm ), from PCB coordinates
static const uint8_t ring_start[NUM_RINGS+1] =
	{ 0, 1, 7, 19, 29, 37, 47, 57, 61, 64 };

static const uint8_t ring_leds[NUM_LED] =
{
	23,                                                 //  0
	22, 26, 19, 24, 20, 25,                             //  1
	29, 18, 21, 27, 15, 53, 28, 30, 16, 54, 14, 52,     //  2
	32, 36, 17, 55, 12, 50, 13, 51, 31, 37,             //  3
	35, 58, 33, 38, 56, 59, 11, 49,                     //  4
	10, 47, 34, 39, 57, 60,  9, 41,  7, 48,             //  5
	 8, 46,  1, 61,  2, 40,  3, 42,  6, 45,             //  6
	 4, 43, 62, 64,                                     //  7
	 5, 44, 63                                          //  8
};

static int ring;  // currently lit ring
static int ticks; // ticks spent on current ring
static uint8_t cr, cg, cb; // colour of current splash

// colour number: 0..NUM_HUES-1 fixed colour, COL_RANDOM random colour per splash
#define COL_RANDOM (NUM_HUES)

static int col = COL_RANDOM;

// pick colour for a new splash
static void new_color(void)
{
	if( col == COL_RANDOM )
		wheel_color( rnd() % HUE_MAX, &cr, &cg, &cb );
	else
		hue_color( col, &cr, &cg, &cb );
}

static void start(void)
{
	ring  = 0;
	ticks = 0;
	new_color();
}

static int step(void)
{
	int done = 0;

	// move outward; restart from the centre once the trailing dim ring
	// has left the board
	if( ++ticks >= RING_TICKS )
	{
		ticks = 0;
		if( ++ring >= NUM_RINGS+SPREAD )
		{
			ring = 0;
			new_color(); // new splash
			done = 1;
		}
	}

	fill_base();

	// current ring in splash colour, neighbour rings dimmer
	for( int r = ring-SPREAD ; r <= ring+SPREAD ; r++ )
	{
		if( r < 0 || r >= NUM_RINGS ) continue;

		int sh = (r == ring) ? 0 : DIM_SHIFT;

		for( int i=ring_start[r] ; i < ring_start[r+1] ; i++ )
			set_led( ring_leds[i], cr >> sh, cg >> sh, cb >> sh );
	}

	return done;
}

static void color(int delta)
{
	col = wrap_color( col, delta, NUM_HUES+1 );
	new_color(); // apply now
}

const effect_t effect_splash = { start, step, color };
