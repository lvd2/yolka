// Star effect: NUM_STARS stars wandering over the board (from star_effect).
//
// LEDs form a triangular lattice, so an inner LED has 6 nearest neighbours.
// A star is one LED lit in the effect colour (red by default), with its
// 4 diagonal neighbours (an X shape) lit dimmer. Every 250 ms each star jumps
// to a random nearest neighbour, never straight back unless that is a dead
// end, and never onto another star's centre.
//
// One run: STAR_STEPS jumps.

#include "effects.h"

#define NUM_DIRS   (6)
#define STEP_TICKS (50)  // ticks (5 ms each) the star stays on one LED
#define DIM_SHIFT  (3)   // star rays = colour >> DIM_SHIFT (1/8)
#define NUM_STARS  (3)
#define STAR_STEPS (32)  // jumps per run (8 s)

// direction indices in nb[][]
enum { DIR_L, DIR_R, DIR_UL, DIR_UR, DIR_DL, DIR_DR };

// For every LED, its nearest neighbours by direction, taken from PCB
// coordinates; 0 = no neighbour.
static const uint8_t nb[NUM_LED][NUM_DIRS] =
{
	// L   R  UL  UR  DL  DR
	{  2, 40, 34, 39,  0,  0 }, // LED1
	{  3,  1,  9, 34,  0,  0 }, // LED2
	{  4,  2,  8,  9,  0,  0 }, // LED3
	{  5,  3,  6,  8,  0,  0 }, // LED4
	{  0,  4,  0,  6,  0,  0 }, // LED5
	{  0,  8,  0,  7,  5,  4 }, // LED6
	{  0, 10,  0, 11,  6,  8 }, // LED7
	{  6,  9,  7, 10,  4,  3 }, // LED8
	{  8, 34, 10, 33,  3,  2 }, // LED9
	{  7, 33, 11, 31,  8,  9 }, // LED10
	{  0, 31,  0, 12,  7, 10 }, // LED11
	{  0, 30, 13, 21, 11, 31 }, // LED12
	{  0, 21,  0, 14,  0, 12 }, // LED13
	{  0, 20,  0, 15, 13, 21 }, // LED14
	{  0, 19,  0, 16, 14, 20 }, // LED15
	{  0, 18,  0, 17, 15, 19 }, // LED16
	{  0, 55, 59, 58, 16, 18 }, // LED17
	{ 16, 54, 17, 55, 19, 24 }, // LED18
	{ 15, 24, 16, 18, 20, 23 }, // LED19
	{ 14, 23, 15, 19, 21, 22 }, // LED20
	{ 13, 22, 14, 20, 12, 30 }, // LED21
	{ 21, 26, 20, 23, 30, 29 }, // LED22
	{ 20, 25, 19, 24, 22, 26 }, // LED23
	{ 19, 53, 18, 54, 23, 25 }, // LED24
	{ 23, 52, 24, 53, 26, 27 }, // LED25
	{ 22, 27, 23, 25, 29, 28 }, // LED26
	{ 26, 51, 25, 52, 28, 50 }, // LED27
	{ 29, 50, 26, 27, 36, 37 }, // LED28
	{ 30, 28, 22, 26, 32, 36 }, // LED29
	{ 12, 29, 21, 22, 31, 32 }, // LED30
	{ 11, 32, 12, 30, 10, 33 }, // LED31
	{ 31, 36, 30, 29, 33, 35 }, // LED32
	{ 10, 35, 31, 32,  9, 34 }, // LED33
	{  9, 39, 33, 35,  2,  1 }, // LED34
	{ 33, 38, 32, 36, 34, 39 }, // LED35
	{ 32, 37, 29, 28, 35, 38 }, // LED36
	{ 36, 49, 28, 50, 38, 47 }, // LED37
	{ 35, 47, 36, 37, 39, 41 }, // LED38
	{ 34, 41, 35, 38,  1, 40 }, // LED39
	{  1, 42, 39, 41,  0,  0 }, // LED40
	{ 39, 46, 38, 47, 40, 42 }, // LED41
	{ 40, 43, 41, 46,  0,  0 }, // LED42
	{ 42, 44, 46, 45,  0,  0 }, // LED43
	{ 43,  0, 45,  0,  0,  0 }, // LED44
	{ 46,  0, 48,  0, 43, 44 }, // LED45
	{ 41, 45, 47, 48, 42, 43 }, // LED46
	{ 38, 48, 37, 49, 41, 46 }, // LED47
	{ 47,  0, 49,  0, 46, 45 }, // LED48
	{ 37,  0, 50,  0, 47, 48 }, // LED49
	{ 28,  0, 27, 51, 37, 49 }, // LED50
	{ 27,  0, 52,  0, 50,  0 }, // LED51
	{ 25,  0, 53,  0, 27, 51 }, // LED52
	{ 24,  0, 54,  0, 25, 52 }, // LED53
	{ 18,  0, 55,  0, 24, 53 }, // LED54
	{ 17,  0, 58, 56, 18, 54 }, // LED55
	{ 58,  0, 57,  0, 55,  0 }, // LED56
	{ 60,  0, 61,  0, 58, 56 }, // LED57
	{ 59, 56, 60, 57, 17, 55 }, // LED58
	{  0, 58,  0, 60,  0, 17 }, // LED59
	{  0, 57,  0, 61, 59, 58 }, // LED60
	{  0,  0, 62, 64, 60, 57 }, // LED61
	{  0, 64,  0, 63,  0, 61 }, // LED62
	{  0,  0,  0,  0, 62, 64 }, // LED63
	{ 62,  0, 63,  0, 61,  0 }, // LED64
};

// LEDs the stars start at (reference designators)
static const uint8_t start_led[NUM_STARS] = { 58, 29, 8 };

static int star[NUM_STARS]; // LED at star centre
static int prev[NUM_STARS]; // LED the star came from (0 = none)
static int ticks; // ticks spent on current LED
static int steps; // jumps done in this run
static int col;   // colour number (0 = red)

static void start(void)
{
	for( int s=0 ; s < NUM_STARS ; s++ )
	{
		star[s] = start_led[s];
		prev[s] = 0;
	}
	ticks = 0;
	steps = 0;
}

static int step(void)
{
	int done = 0;
	int i, s;

	// jump each star to a random neighbour, not back unless it is the only
	// way, and not onto another star
	if( ++ticks >= STEP_TICKS )
	{
		ticks = 0;

		for( s=0 ; s < NUM_STARS ; s++ )
		{
			uint8_t cand[NUM_DIRS];
			int n = 0;
			for( i=0 ; i < NUM_DIRS ; i++ )
			{
				uint8_t c = nb[star[s]-1][i];
				if( !c || c == prev[s] )
					continue;

				int busy = 0;
				for( int o=0 ; o < NUM_STARS ; o++ )
					if( o != s && star[o] == c )
						busy = 1;
				if( !busy )
					cand[n++] = c;
			}

			int next = n ? cand[ rnd() % n ] : prev[s]; // n==0: dead end, go back
			if( !next )
				next = star[s]; // nowhere to go at all: stay
			prev[s] = star[s];
			star[s] = next;
		}

		if( ++steps >= STAR_STEPS )
		{
			steps = 0;
			done  = 1;
		}
	}

	fill_base();

	uint8_t cr, cg, cb;
	hue_color( col, &cr, &cg, &cb );

	// diagonal neighbours dimmer, then centres in effect colour on top
	for( s=0 ; s < NUM_STARS ; s++ )
		for( i=DIR_UL ; i <= DIR_DR ; i++ )
			if( nb[star[s]-1][i] )
				set_led( nb[star[s]-1][i], cr >> DIM_SHIFT, cg >> DIM_SHIFT, cb >> DIM_SHIFT );
	for( s=0 ; s < NUM_STARS ; s++ )
		set_led( star[s], cr, cg, cb );

	return done;
}

static void color(int delta)
{
	col = wrap_color( col, delta, NUM_HUES );
}

const effect_t effect_star = { start, step, color };
