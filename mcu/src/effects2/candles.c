// Candles: flames flicker on the branch tips of a dark green tree.
//
// Every flame drifts to a random brightness, then to the next one, and so
// on, independently of the others; sometimes it ducks as if in a draught.
// A weak flame is redder. The LEDs around a flame reflect some of its light.
//
// Music: every melody note makes a pair of flames leap up, on the bottom tier
// for low notes ... at the top for high ones. The reflections swell with the
// bass.
//
// One run: RUN_TICKS ticks (10 s).

#include "board.h"
#include "beat.h"

#define RUN_TICKS (2000) // ticks (5 ms each) per run
#define GREEN     LED_VAL(6) // the tree itself

#define FLAME_VAL (LED_MAX) // brightest colour component of a flame
#define LEVEL_MIN (130)  // usual flame levels
#define LEVEL_MAX (200)
#define LEVEL_LOW (90)  // ducked flame
#define LOW_ODDS  (12)   // one in this many moves is a duck

// tips of the 4 tiers from the top, left and right
#define NUM_TIERS (4)
static const uint8_t tip_led[2*NUM_TIERS] = { 62, 64, 59, 56, 13, 51, 5, 44 };
#define NUM_CANDLES (2*NUM_TIERS)

static struct
{
	uint8_t level;  // current level
	uint8_t target; // level it is moving to
	uint8_t speed;  // levels per tick
}
flame[NUM_CANDLES];

static int ticks; // ticks in current run

static void start(void)
{
	// light up from dark
	for( int i=0 ; i < NUM_CANDLES ; i++ )
	{
		flame[i].level  = 0;
		flame[i].target = LEVEL_MIN;
		flame[i].speed  = 1 + rnd() % 3;
	}
	ticks = 0;
}

static void flicker(int i)
{
	int d = flame[i].target - flame[i].level;
	int s = flame[i].speed;

	if( d > s )       flame[i].level += s;
	else if( d < -s ) flame[i].level -= s;
	else
	{
		flame[i].level  = flame[i].target;
		flame[i].target = ( rnd() % LOW_ODDS == 0 ) ? LEVEL_LOW
		                                            : LEVEL_MIN + rnd() % (LEVEL_MAX-LEVEL_MIN+1);
		flame[i].speed  = 1 + rnd() % 3;
	}
}

static int step(void)
{
	int done = 0;

	if( ++ticks >= RUN_TICKS )
	{
		ticks = 0;
		done  = 1;
	}

	// the flames leap up, then settle down to flicker as usual
	if( beat.new_note )
	{
		int tier = NUM_TIERS-1 - beat.pitch * NUM_TIERS / NUM_PITCHES;
		for( int i = 2*tier ; i < 2*tier+2 ; i++ )
		{
			flame[i].level  = 255;
			flame[i].target = LEVEL_MAX;
			flame[i].speed  = 2;
		}
	}

	fill_color( 0, GREEN, 0 );

	for( int i=0 ; i < NUM_CANDLES ; i++ )
	{
		flicker( i );

		int led   = tip_led[i];
		int level = flame[i].level;

		rgb_t c;
		c.r = FLAME_VAL;
		c.g = LED_VAL( 29 + level*29/100 ); // orange, redder when weak
		c.b = LED_VAL( 7 );

		set_led( led, 0, 0, 0 ); // green would spoil the colour of a weak flame
		light_led( led, c, level );
		for( int d=0 ; d < NUM_DIRS ; d++ )
			if( led_nb[led-1][d] )
				light_led( led_nb[led-1][d], c, level/3 + beat.bass/5 );
	}

	return done;
}

const effect_t effect_candles = { start, step };
