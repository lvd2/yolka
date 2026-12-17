// Fire: flames rise from the bottom of the tree.
//
// Every LED has a heat value. The bottom row is the fuel, it burns hotter in some
// places than in others, and these places change; every other LED takes the
// heat from the two LEDs below it, mostly from a random one of them, and loses
// a random part. Heat turns into colour:
// dark red, orange, yellow, and almost white at the hottest.
//
// Music: the flames leap up on every beat, higher with the bass than with the
// chords. Every melody note throws up an ember, low notes on the left ... high
// notes on the right.
//
// One run: RUN_TICKS ticks (10 s).

#include "board.h"
#include "beat.h"

#define RUN_TICKS   (2000) // ticks (5 ms each) per run
#define RISE_TICKS  (7)    // ticks for the heat to rise by one row

#define FUEL_MIN    (90)   // heat of the bottom row: FUEL_MIN..FUEL_MIN+FUEL_VAR-1,
#define FUEL_VAR    (135)  // a bit more on the beat
#define FUEL_ODDS   (5)    // it changes once in this many rows on average
#define COOL_MAX    (46)   // heat lost per row is random, less than COOL_MAX
#define COOL_BEAT   (34)   //     and less than COOL_MAX-COOL_BEAT on the beat

#define NUM_EMBERS  (4)
#define EMBER_TICKS (9)    // ticks an ember takes per row
#define EMBER_DIM   (14)   // levels it loses per row

static uint8_t heat[NUM_LED];  // by LEDn-1
static uint8_t fuel[NUM_LED];  // the same for the bottom row, without the beat
static uint8_t shown[NUM_LED]; // follows heat smoothly
static int ticks;              // ticks in current run
static int wait;               // ticks until the heat rises

static struct
{
	uint8_t led;   // where it is, 0 = not used
	uint8_t prev;  // where it came from
	uint8_t t;     // ticks spent here
	uint8_t level;
}
ember[NUM_EMBERS];
static int next_ember;

// colour number: 0..NUM_HUES-1 fire of one colour, COL_FIRE natural
#define COL_FIRE (NUM_HUES)

static int col = COL_FIRE;

static void start(void)
{
	for( int i=0 ; i < NUM_LED    ; i++ ) heat[i] = fuel[i] = shown[i] = 0;
	for( int i=0 ; i < NUM_EMBERS ; i++ ) ember[i].led = 0;
	ticks = 0;
	wait  = 1;
}

// heat goes up by one row
static void rise(int lift)
{
	static uint8_t from[NUM_LED];

	for( int i=0 ; i < NUM_LED ; i++ ) from[i] = heat[i];

	int cool = COOL_MAX - (lift * COOL_BEAT >> 8);

	for( int i=0 ; i < NUM_LED ; i++ )
	{
		int dl = led_nb[i][DIR_DL];
		int dr = led_nb[i][DIR_DR];

		if( !dl && !dr )
		{
			if( !fuel[i] || rnd() % FUEL_ODDS == 0 )
				fuel[i] = FUEL_MIN + rnd() % FUEL_VAR;
			heat[i] = fuel[i] + (lift >> 4);
			continue;
		}

		// at the edges of the tiers there may be only one LED below
		if( !dl ) dl = dr;
		if( !dr ) dr = dl;

		uint32_t r = rnd();
		int a = from[dl-1], b = from[dr-1];
		int h = (r & 1) ? (7*a + b) / 8 : (a + 7*b) / 8;
		h -= (r >> 8) % cool;
		heat[i] = h > 0 ? h : 0;
	}
}

// new ember at the bottom, pitch 0..NUM_PITCHES-1 from left to right
static void throw_ember(int pitch)
{
	int x = (pitch * 16 + (NUM_PITCHES-1)/2) / (NUM_PITCHES-1) - 8;

	for( int i=0 ; i < NUM_LED ; i++ )
		if( !led_nb[i][DIR_DL] && !led_nb[i][DIR_DR] && (led_px[i] == x || led_px[i] == x+1) )
		{
			ember[next_ember].led   = i+1;
			ember[next_ember].prev  = 0;
			ember[next_ember].t     = 0;
			ember[next_ember].level = 255;
			next_ember = (next_ember+1) % NUM_EMBERS;
			return;
		}
}

static void move_ember(int i)
{
	if( ++ember[i].t < EMBER_TICKS )
		return;

	// up-left or up-right at random, if there is a choice
	const uint8_t * nb = led_nb[ ember[i].led-1 ];
	int to = (rnd() & 1) ? nb[DIR_UL] : nb[DIR_UR];
	if( !to ) to = nb[DIR_UL] ? nb[DIR_UL] : nb[DIR_UR];

	ember[i].prev  = ember[i].led;
	ember[i].led   = to; // 0 at the top: gone
	ember[i].t     = 0;
	ember[i].level -= EMBER_DIM;
}

static rgb_t fire_color(int h)
{
	rgb_t c;
	c.r = 200;
	c.g = h < 90  ? 0 : (h - 90)  * 100 / 165; // red -> yellow
	c.b = h < 215 ? 0 : (h - 215) / 2;         // -> white
	return c;
}

static int step(void)
{
	int done = 0;

	if( ++ticks >= RUN_TICKS )
	{
		ticks = 0;
		done  = 1;
	}

	int lift = beat.bass > beat.chord/2 ? beat.bass : beat.chord/2;

	if( --wait <= 0 )
	{
		wait = RISE_TICKS;
		rise( lift );
	}

	if( beat.new_note )
		throw_ember( beat.pitch );

	rgb_t fixed = hue_rgb( HUE_NUM(col % NUM_HUES), 200 );
	static const rgb_t white = { 90, 90, 90 };
	static const rgb_t spark = { 255, 150, 40 };

	fill_color( 0, 0, 0 );

	for( int i=0 ; i < NUM_LED ; i++ )
	{
		shown[i] += (heat[i] - shown[i]) / 4;

		// brighter on the beat at once, the leap itself takes time to rise
		int h = shown[i] + (shown[i] * lift >> 10);
		if( h > 255 ) h = 255;

		light_led( i+1, col == COL_FIRE ? fire_color( h ) : fixed, h );
		if( col != COL_FIRE && h > 200 )
			light_led( i+1, white, (h - 200) * 4 );
	}

	for( int i=0 ; i < NUM_EMBERS ; i++ )
	{
		if( !ember[i].led ) continue;
		move_ember( i );
		if( !ember[i].led ) continue;

		rgb_t c = col == COL_FIRE ? spark : fixed;
		int in = ember[i].level * ember[i].t / EMBER_TICKS;
		light_led( ember[i].led, c, in );
		if( ember[i].prev )
			light_led( ember[i].prev, c, ember[i].level - in );
	}

	return done;
}

static void color(int delta)
{
	col = wrap_color( col, delta, NUM_HUES+1 );
}

const effect_t effect_fire = { start, step, color };
