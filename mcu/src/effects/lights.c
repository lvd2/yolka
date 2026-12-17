// Music lights: the tree plays along with the song (see song.c).
//
//  bass (beats 1 and 3)   -- red pulse of the bottom tier, dimmer on the
//                            tier above it
//  chords (beats 2 and 4) -- green pulse of the top of the tree, dimmer on
//                            the tier below it
//  melody                 -- a lit row, the higher the note the higher the
//                            row; notes fade out slowly
//  sleigh bells           -- white sparkles at random places
//
// The song doesn't depend on the effects, so the lights join in wherever it
// is at the moment.
//
// One run: RUN_TICKS ticks (10 s).

#include "board.h"
#include "beat.h"

#define RUN_TICKS (2000) // ticks (5 ms each) per run

// rows of the tiers
#define ROW_MID (5)  // rows 0..4:   top of the tree, 5..9: middle tier
#define ROW_BOT (10) // rows 10..14: bottom tier

#if NUM_PITCHES != NUM_ROWS
#error "the melody must have one row per note"
#endif

#define MEL_HOLD    (150) // level of a note while it lasts
#define MEL_DECAY   (2)   // levels per tick
#define SPARK_DECAY (6)
#define SPARKS      (2)   // sparkles per bell stroke, twice as many on the beat

static const rgb_t col_bass  = { 70,  0,  0 };
static const rgb_t col_chord = {  0, 60,  0 };
static const rgb_t col_spark = { 120, 120, 120 };

static uint8_t mel[NUM_ROWS];  // melody level of every row
static uint8_t spark[NUM_LED]; // sparkle level of every LED
static int ticks;              // ticks in current run

// colour number of the melody: 0..NUM_HUES-1 fixed colour,
// COL_PITCH colour depends on the note
#define COL_PITCH (NUM_HUES)

static int col = COL_PITCH;

static void start(void)
{
	for( int i=0 ; i < NUM_ROWS ; i++ ) mel[i]   = 0;
	for( int i=0 ; i < NUM_LED  ; i++ ) spark[i] = 0;
	ticks = 0;
}

static void decay(uint8_t * lev, int num, int by)
{
	for( int i=0 ; i < num ; i++ )
		lev[i] = lev[i] > by ? lev[i] - by : 0;
}

static int step(void)
{
	int done = 0;

	if( ++ticks >= RUN_TICKS )
	{
		ticks = 0;
		done  = 1;
	}

	decay( mel,   NUM_ROWS, MEL_DECAY );
	decay( spark, NUM_LED,  SPARK_DECAY );

	if( beat.sounding )
	{
		int row = NUM_ROWS-1 - beat.pitch;

		if( beat.new_note )            mel[row] = 255;
		else if( mel[row] < MEL_HOLD ) mel[row] = MEL_HOLD;
	}

	for( int n = beat.bell*SPARKS ; n > 0 ; n-- )
		spark[ rnd() % NUM_LED ] = 255;

	fill_base();

	for( int led=1 ; led <= NUM_LED ; led++ )
	{
		int row = LED_ROW( led );

		if( row < ROW_MID )
			light_led( led, col_chord, beat.chord );
		else if( row < ROW_BOT )
		{
			light_led( led, col_chord, beat.chord/2 );
			light_led( led, col_bass,  beat.bass/2 );
		}
		else
			light_led( led, col_bass, beat.bass );

		if( mel[row] )
		{
			uint32_t h = (col == COL_PITCH) ? PITCH_HUE( NUM_ROWS-1-row )
			                                : HUE_NUM( col );
			light_led( led, hue_rgb( h, 160 ), mel[row] );
		}

		light_led( led, col_spark, spark[led-1] );
	}

	return done;
}

static void color(int delta)
{
	col = wrap_color( col, delta, NUM_HUES+1 );
}

const effect_t effect_lights = { start, step, color };
