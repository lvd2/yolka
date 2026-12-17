// Snowfall: flakes drift down the tree, pile up at the bottom, then melt.
//
// A flake appears at the edge of the tree, where there is nothing above it
// on at least one side, and steps down-left or down-right at random. It stays
// where it is once everything below it is snow or the end of the board. When
// all flakes have landed, the snow melts spot by spot.
//
// Music: a new flake appears on every beat and all flakes step down together
// with the sleigh bells (every eighth note). The bells also make the lying
// snow glint, and it glows a little brighter with the bass.
//
// One run: one snowfall, 13 to 15 s; its part of the song (31 s) has room for
// two.

#include "board.h"
#include "beat.h"

#define NUM_FLAKES (31)  // flakes per snowfall, fills about 3 bottom rows
#define MAX_FLYING (8)   // flakes in the air at a time
#define STEP_TICKS (32)  // ticks (5 ms each) per step = an eighth note
#define HOLD_TICKS (200) // ticks before the snow starts melting
#define MELT_TICKS (12)  // ticks between spots starting to melt

#define SKY_BLUE   (4)   // background
#define SNOW_VAL   (170) // brightest colour component of a flake
#define SNOW_LEVEL (150) // level of lying snow; 255 = flying flake

#define GLINT_DECAY (7)  // levels per tick
#define TRIES       (16) // to find a random place for a flake or a glint

static struct
{
	uint8_t led;  // where it is, 0 = not used
	uint8_t prev; // where it came from, 0 = just appeared
	uint8_t t;    // ticks spent here, up to STEP_TICKS
}
flake[MAX_FLYING];

static uint8_t snow[NUM_LED]; // level of lying snow, by LEDn-1
static int spawned; // flakes so far
static int wait;    // ticks until the end of hold / next spot
static int melting; // 1 = all flakes have landed

static uint8_t glint_led; // last glint of lying snow, 0 = none yet
static uint8_t glint;     // and its level

// colour number: 0..NUM_HUES-1 fixed colour, COL_WHITE white
#define COL_WHITE (NUM_HUES)

static int col = COL_WHITE;

static void start(void)
{
	for( int i=0 ; i < MAX_FLYING ; i++ ) flake[i].led = 0;
	for( int i=0 ; i < NUM_LED    ; i++ ) snow[i] = 0;
	spawned = 0;
	melting = 0;
	glint_led = 0;
	glint     = 0;
}

static int is_flake(int led)
{
	for( int i=0 ; i < MAX_FLYING ; i++ )
		if( flake[i].led == led )
			return 1;
	return 0;
}

// try to start a new flake, returns 0 if it was not possible this time
static int spawn(void)
{
	int led = 1 + rnd() % NUM_LED;
	const uint8_t * nb = led_nb[led-1];

	if( nb[DIR_UL] && nb[DIR_UR] )   return 0; // not at the edge
	if( !nb[DIR_DL] && !nb[DIR_DR] ) return 0; // bottom row
	if( snow[led-1] || is_flake( led ) ) return 0;

	for( int i=0 ; i < MAX_FLYING ; i++ )
		if( !flake[i].led )
		{
			flake[i].led  = led;
			flake[i].prev = 0;
			flake[i].t    = 0;
			return 1;
		}

	return 0;
}

static void move(int i)
{
	if( flake[i].t < STEP_TICKS )
		flake[i].t++;
	if( !beat.bell )
		return;

	int led = flake[i].led;
	uint8_t cand[2];
	int n = 0, blocked = 0;

	for( int d=DIR_DL ; d <= DIR_DR ; d++ )
	{
		int to = led_nb[led-1][d];
		if( !to || snow[to-1] )  continue;
		if( is_flake( to ) )     blocked = 1;
		else                     cand[n++] = to;
	}

	if( n )
	{
		flake[i].prev = led;
		flake[i].led  = cand[ rnd() % n ];
		flake[i].t    = 0;
	}
	else if( !blocked ) // otherwise wait for the other flake to go away
	{
		snow[led-1]  = 255;
		flake[i].led = 0;
	}
}

// returns 1 when all flakes have landed
static int fall(void)
{
	int flying = 0;

	for( int i=0 ; i < MAX_FLYING ; i++ )
		if( flake[i].led )
		{
			move( i );
			flying = 1;
		}

	if( spawned < NUM_FLAKES && beat.bell == 2 )
		for( int i=0 ; i < TRIES ; i++ )
			if( spawn() )
			{
				spawned++;
				break;
			}

	return spawned >= NUM_FLAKES && !flying;
}

// returns 1 when there is no snow left
static int melt(void)
{
	int left = 0;

	// next spot: first one not melting yet, from a random place on
	if( --wait <= 0 )
	{
		wait = MELT_TICKS;
		int k = rnd() % NUM_LED;
		for( int i=0 ; i < NUM_LED ; i++, k = (k+1) % NUM_LED )
			if( snow[k] == SNOW_LEVEL )
			{
				snow[k]--;
				break;
			}
	}

	for( int i=0 ; i < NUM_LED ; i++ )
	{
		if( snow[i] && snow[i] < SNOW_LEVEL )
			snow[i]--;
		if( snow[i] )
			left = 1;
	}

	return !left;
}

static int step(void)
{
	int done = 0;

	// fresh snow dims to the level of lying snow (well within HOLD_TICKS)
	for( int i=0 ; i < NUM_LED ; i++ )
		if( snow[i] > SNOW_LEVEL )
			snow[i]--;

	// glint of a random spot of lying snow
	glint = glint > GLINT_DECAY ? glint - GLINT_DECAY : 0;
	if( beat.bell )
		for( int i=0 ; i < TRIES ; i++ )
		{
			int led = 1 + rnd() % NUM_LED;
			if( snow[led-1] >= SNOW_LEVEL )
			{
				glint_led = led;
				glint     = 255;
				break;
			}
		}

	if( !melting )
	{
		if( fall() )
		{
			melting = 1;
			wait    = HOLD_TICKS;
		}
	}
	else if( melt() )
	{
		start();
		done = 1;
	}

	rgb_t c = { SNOW_VAL, SNOW_VAL, SNOW_VAL };
	if( col != COL_WHITE )
		c = hue_rgb( HUE_NUM(col), SNOW_VAL );

	fill_color( 0, 0, SKY_BLUE );

	for( int i=0 ; i < NUM_LED ; i++ )
	{
		int level = snow[i] + (snow[i] * beat.bass >> 10); // up to +25 %
		light_led( i+1, c, level > 255 ? 255 : level );
	}
	if( glint_led )
		light_led( glint_led, c, glint );

	// a flying flake fades over from the previous LED to the current one
	for( int i=0 ; i < MAX_FLYING ; i++ )
		if( flake[i].led )
		{
			int in = flake[i].t * 255 / STEP_TICKS;
			light_led( flake[i].led, c, in );
			if( flake[i].prev )
				light_led( flake[i].prev, c, 255 - in );
		}

	return done;
}

static void color(int delta)
{
	col = wrap_color( col, delta, NUM_HUES+1 );
}

const effect_t effect_snow = { start, step, color };
