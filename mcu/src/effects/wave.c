// Wave effect over LED rows (from wave_effect).
//
// LEDs are grouped into 15 horizontal rows, from the top (LED63) to the
// bottom. The current row is lit in the effect colour (red by default), the
// rows right above and below it are dimmer. The band bounces between the top and bottom rows.
//
// One run: top -> bottom -> back to top.

#include "effects.h"

#define NUM_ROWS  (15)
#define ROW_TICKS (72)  // ticks (5 ms each) the wave stays on one row
#define SPREAD    (1)   // rows before/after active one, lit dimmer
#define DIM_SHIFT (3)   // neighbour rows = colour >> DIM_SHIFT (1/8)

// LED rows from top (LED63) to bottom, taken from PCB coordinates.
static const uint8_t row_start[NUM_ROWS+1] =
	{ 0, 1, 3, 4, 6, 9, 11, 14, 18, 23, 29, 34, 40, 47, 55, 64 };

static const uint8_t row_leds[NUM_LED] =
{
	63,                                 //  1
	62, 64,                             //  2
	61,                                 //  3
	60, 57,                             //  4
	59, 58, 56,                         //  5
	17, 55,                             //  6
	16, 18, 54,                         //  7
	15, 19, 24, 53,                     //  8
	14, 20, 23, 25, 52,                 //  9
	13, 21, 22, 26, 27, 51,             // 10
	12, 30, 29, 28, 50,                 // 11
	11, 31, 32, 36, 37, 49,             // 12
	 7, 10, 33, 35, 38, 47, 48,         // 13
	 6,  8,  9, 34, 39, 41, 46, 45,     // 14
	 5,  4,  3,  2,  1, 40, 42, 43, 44  // 15
};

static int row;   // currently lit row
static int dir;   // +1: top to bottom, -1: bottom to top
static int ticks; // ticks spent on current row
static int col;   // colour number (0 = red)

static void start(void)
{
	row   = 0;
	dir   = 1;
	ticks = 0;
}

static int step(void)
{
	int done = 0;

	if( ++ticks >= ROW_TICKS )
	{
		ticks = 0;

		// back at the top after a full bounce
		if( row == 0 && dir < 0 )
			done = 1;

		// bounce at the ends
		if( row+dir < 0 || row+dir >= NUM_ROWS )
			dir = -dir;
		row += dir;
	}

	fill_base();

	uint8_t cr, cg, cb;
	hue_color( col, &cr, &cg, &cb );

	// current row in effect colour, neighbour rows (up to SPREAD away) dimmer
	for( int r = row-SPREAD ; r <= row+SPREAD ; r++ )
	{
		if( r < 0 || r >= NUM_ROWS ) continue;

		int sh = (r == row) ? 0 : DIM_SHIFT;

		for( int i=row_start[r] ; i < row_start[r+1] ; i++ )
			set_led( row_leds[i], cr >> sh, cg >> sh, cb >> sh );
	}

	return done;
}

static void color(int delta)
{
	col = wrap_color( col, delta, NUM_HUES );
}

const effect_t effect_wave = { start, step, color };
