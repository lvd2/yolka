// Fireworks: rockets climb from the bottom and burst into growing balls of
// light.
//
// Music: a rocket is launched with every bass note (beats 1 and 3) and bursts
// exactly on the next one; at the same moment the next rocket takes off. The
// higher the melody at launch, the higher the rocket flies. Sleigh bells make
// the bursts crackle.
//
// One run: RUN_BURSTS bursts, about 10 s.

#include "board.h"
#include "beat.h"

#define RUN_BURSTS   (16)
#define FLIGHT_TICKS (128) // 2 beats, ticks of 5 ms

#define NUM_BURSTS   (2)   // at a time; a burst must be over in 2 flights
#define BURST_TICKS  (230)
#define RADIUS       (4*256 + 128) // final radius of a burst, 1/256 LED pitch
#define FLASH_LEVEL  (90)  // the whole tree lights up with the burst
#define FLASH_DECAY  (4)   // levels per tick

#define ROW_HIGH     (2)   // rows where the rockets burst, for the highest
#define ROW_LOW      (9)   //      and the lowest note, give or take one

#define TAIL         (3)   // rocket tail, LEDs
#define CRACKLE_DECAY (9)  // levels per tick

#define NIGHT        (2)   // blue background

static const rgb_t col_rocket  = { 255, 150, 50 };
static const rgb_t col_crackle = { 200, 200, 200 };

static uint8_t path[NUM_ROWS]; // LEDs of the rocket's way, from the top down
static int path_len;           // 0 = no rocket in the air
static int flight;             // ticks since launch

static struct
{
	uint8_t led; // centre, 0 = not used
	int age;     // ticks
	rgb_t c;
}
burst[NUM_BURSTS];
static int next_burst;
static int bursts;       // in this run

static uint8_t crackle;       // level
static uint32_t crackle_seed; // which LEDs, changes with every stroke

// colour number: 0..NUM_HUES-1 fixed colour, COL_RANDOM random for every burst
#define COL_RANDOM (NUM_HUES)

static int col = COL_RANDOM;

static void start(void)
{
	for( int i=0 ; i < NUM_BURSTS ; i++ ) burst[i].led = 0;
	path_len = 0;
	bursts   = 0;
	crackle  = 0;
}

static int iabs(int x)
{
	return x < 0 ? -x : x;
}

// number of steps between two LEDs on the triangular lattice
static int distance(int a, int b)
{
	int dx = iabs( led_px[a-1] - led_px[b-1] );
	int dy = iabs( led_py[a-1] - led_py[b-1] );
	return dx > dy ? (dx + dy) / 2 : dy;
}

static void launch(void)
{
	// random LED in the right row or next to it
	int row = ROW_LOW - beat.pitch * (ROW_LOW-ROW_HIGH) / (NUM_PITCHES-1);
	int led = 1 + rnd() % NUM_LED;
	while( iabs( LED_ROW(led) - row ) > 1 )
		led = led % NUM_LED + 1;

	// way down from there, towards the middle of the bottom row
	path_len = 0;
	while( led )
	{
		path[path_len++] = led;

		int dl = led_nb[led-1][DIR_DL];
		int dr = led_nb[led-1][DIR_DR];
		int x  = led_px[led-1];
		int right = (x < 0) || (x == 0 && (rnd() & 1));
		led = right ? (dr ? dr : dl) : (dl ? dl : dr);
	}
	flight = 0;
}

static void explode(int led)
{
	burst[next_burst].led = led;
	burst[next_burst].age = 0;
	burst[next_burst].c   = hue_rgb( col == COL_RANDOM ? rnd() % HUE_MAX : HUE_NUM(col), 255 );
	next_burst = (next_burst+1) % NUM_BURSTS;
}

static void draw_rocket(void)
{
	// slows down on the way: left = 1 - (1-t)^2 ... of the path
	int rest = flight < FLIGHT_TICKS ? (FLIGHT_TICKS - flight) * 256 / FLIGHT_TICKS : 0;
	int pos  = (path_len-1) * 256 * rest / 256 * rest / 256; // 1/256 LED from the top

	for( int i=0 ; i < path_len ; i++ )
	{
		int behind = i*256 - pos; // distance behind the rocket
		int level;

		if( behind <= -256 || behind >= TAIL*256 )
			continue;
		if( behind < 0 ) level = 200 + behind*200/256;
		else             level = 200 - behind*200/(TAIL*256);

		light_led( path[i], col_rocket, level );
	}
}

static void draw_burst(int i)
{
	int age  = burst[i].age;
	int left = 256 - age*256/BURST_TICKS; // 256..0

	// grows fast, then slower
	int radius = RADIUS - (RADIUS * left / 256) * left / 256;
	int flash  = FLASH_LEVEL - age*FLASH_DECAY;

	for( int led=1 ; led <= NUM_LED ; led++ )
	{
		if( flash > 0 )
			light_led( led, burst[i].c, flash );

		int in = radius - distance( led, burst[i].led )*256; // depth inside the ball
		if( in <= -256 )
			continue;

		// brightest at the surface
		int level = in < 0 ? 255 + in : 255 - in/7;
		level = level * left >> 8;

		light_led( led, burst[i].c, level );
		if( ((led*37 + crackle_seed) & 3) == 0 )
			light_led( led, col_crackle, level * crackle >> 8 );
	}
}

static int step(void)
{
	int done = 0;

	flight++;
	for( int i=0 ; i < NUM_BURSTS ; i++ )
		if( burst[i].led && ++burst[i].age >= BURST_TICKS )
			burst[i].led = 0;

	crackle = crackle > CRACKLE_DECAY ? crackle - CRACKLE_DECAY : 0;
	if( beat.bell )
	{
		crackle      = 255;
		crackle_seed = rnd() >> 8;
	}

	if( beat.bell == 2 && beat.bass )
	{
		if( path_len )
		{
			explode( path[0] );
			if( ++bursts >= RUN_BURSTS )
			{
				bursts = 0;
				done   = 1;
			}
		}
		launch();
	}

	fill_color( 0, 0, NIGHT );

	if( path_len )
		draw_rocket();
	for( int i=0 ; i < NUM_BURSTS ; i++ )
		if( burst[i].led )
			draw_burst( i );

	return done;
}

static void color(int delta)
{
	col = wrap_color( col, delta, NUM_HUES+1 );
}

const effect_t effect_fireworks = { start, step, color };
