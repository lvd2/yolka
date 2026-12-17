// Classic garland: coloured bulbs on 4 wires, switched by an old-style
// controller with 8 modes.
//
// The garland is the LED chain, which winds through the whole tree; every
// 4th bulb is on the same wire. Bulbs take a moment to light up and longer to
// go out, like real filament lamps.
//
// Music: the controller is clocked by the song instead of a timer, by the
// sleigh bells (every eighth note) or by the beat. Modes change at the start
// of every second bar.
//
// One run: 4 modes, about 10 s.

#include "board.h"
#include "beat.h"

#define NUM_WIRES  (4)
#define MODE_BARS  (2)   // bars per mode
#define RUN_MODES  (4)   // modes per run

#define BULB_VAL   (130) // brightest colour component; all may be lit at once
#define GREEN      (3)   // the tree itself

#define HEAT_UP    (40)  // levels per tick (5 ms)
#define COOL_DOWN  (9)

enum
{
	MODE_CHASE,   // one wire after another, by eighths
	MODE_PAIRS,   // wires 1,3 and 2,4 in turn, by beats
	MODE_WAVES,   // wires glow up and down one after another, by beats
	MODE_BUILD,   // one more wire on every beat, then all over again
	MODE_BACK,    // a dark wire runs backwards, by eighths
	MODE_TWINKLE, // random wires, by eighths
	MODE_FLASH,   // all together on every beat
	MODE_GLOW,    // all on, brighter with every melody note
	NUM_MODES
};

static const rgb_t wire_col[NUM_WIRES] =
{
	{ BULB_VAL,   0,   0 }, // red
	{ BULB_VAL,  70,   0 }, // yellow
	{   0, BULB_VAL,   0 }, // green
	{   0,  15, BULB_VAL }, // blue
};

static uint8_t level[NUM_WIRES];
static int mode;
static int bars;    // bars in this mode
static int modes;   // modes completed in this run
static uint32_t n;  // eighths in this mode, even = on the beat
static uint32_t t;  // ticks in this mode
static uint32_t on; // MODE_TWINKLE: bit mask of wires

// colour number: 0..NUM_HUES-1 fixed colour, COL_WIRES one colour per wire
#define COL_WIRES (NUM_HUES)

static int col = COL_WIRES;

static void start(void)
{
	for( int w=0 ; w < NUM_WIRES ; w++ ) level[w] = 0;
	mode  = 0;
	bars  = 0;
	modes = 0;
	n     = 0;
	t     = 0;
}

static int is_on(int w)
{
	switch( mode )
	{
		case MODE_CHASE:   return w == (int)(n % NUM_WIRES);
		case MODE_PAIRS:   return (w & 1) == (int)(n/2 & 1);
		case MODE_BUILD:   return w <= (int)(n/2 % NUM_WIRES);
		case MODE_BACK:    return w != NUM_WIRES-1 - (int)(n % NUM_WIRES);
		default:           return on >> w & 1; // MODE_TWINKLE
	}
}

static int step(void)
{
	int done = 0;

	t++;
	if( beat.bell )
	{
		n++;
		if( beat.bell == 2 && (n & 1) ) n++; // effect started between beats

		on ^= 1 + rnd() % ((1U << NUM_WIRES) - 1); // always changes
	}

	if( beat.bar && t == 1 )
		n = 0; // effect started together with this bar
	else if( beat.bar && ++bars >= MODE_BARS )
	{
		bars = 0;
		n    = 0;
		t    = 0;
		mode = (mode+1) % NUM_MODES;
		if( ++modes >= RUN_MODES )
		{
			modes = 0;
			done  = 1;
		}
	}

	for( int w=0 ; w < NUM_WIRES ; w++ )
	{
		if( mode == MODE_WAVES )
			level[w] = tri( 2*t + (NUM_WIRES-w)*128 ); // a bar per turn
		else if( mode == MODE_FLASH )
			level[w] = beat.pulse;
		else if( mode == MODE_GLOW )
			level[w] = 150 + (beat.note * 105 >> 8);
		else if( is_on( w ) )
			level[w] = level[w] < 255-HEAT_UP ? level[w] + HEAT_UP : 255;
		else
			level[w] = level[w] > COOL_DOWN ? level[w] - COOL_DOWN : 0;
	}

	fill_color( 0, GREEN, 0 );

	rgb_t fixed = hue_rgb( HUE_NUM(col % NUM_HUES), BULB_VAL );

	for( int led=1 ; led <= NUM_LED ; led++ )
	{
		int w = led % NUM_WIRES;
		light_led( led, col == COL_WIRES ? wire_col[w] : fixed, level[w] );
	}

	return done;
}

static void color(int delta)
{
	col = wrap_color( col, delta, NUM_HUES+1 );
}

const effect_t effect_garland = { start, step, color };
