// Plasma effect: smoothly flowing colour field over the whole board.
//
// Every LED gets a value that is the sum of 4 sine waves over its PCB
// position: a horizontal, a vertical, a diagonal and a slowly rotating one,
// each drifting with its own speed. The value picks the colour: either a
// position on the colour wheel (default, "rainbow", hues also drift slowly)
// or the brightness of one fixed colour.
//
// All 64 LEDs are lit at once, so brightness is capped at MAX_VAL.
//
// One run: RUN_TICKS ticks (10 s).

#include "effects.h"

#define RUN_TICKS (2000) // ticks (5 ms each) per run
#define MAX_VAL   (64)   // brightness cap of a colour component (of 255)

// wave numbers: phase units (256 = one period) per half LED pitch
#define K_X   (16) // horizontal wave, period = board width
#define K_Y   (10) // vertical wave
#define K_XY  (8)  // diagonal wave
#define K_ROT (14) // rotating wave

// speeds: 1/256 phase units per tick
#define V_X   (128)
#define V_Y   (93)
#define V_XY  (-75)
#define V_ROT (110)
#define V_ANG (13)  // rotation of the rotating wave (one turn in ~25 s)
#define V_HUE (1)   // hue drift in rainbow mode, HUE_MAX units per tick

// LED positions from PCB coordinates (set_coords.py), by LEDn-1:
// px -- x in half LED pitch, -8..8, left to right
// py -- row, 2 (LED63, top) .. 16 (bottom), rows are 0.866 pitch apart
static const int8_t px[NUM_LED] =
{
	  0,  -2,  -4,  -6,  -8,  -7,  -6,  -5,  -3,  -4,  -5,  -4,  -5,  -4,  -3,  -2,
	 -1,   0,  -1,  -2,  -3,  -1,   0,   1,   2,   1,   3,   2,   0,  -2,  -3,  -1,
	 -2,  -1,   0,   1,   3,   2,   1,   2,   3,   4,   6,   8,   7,   5,   4,   6,
	  5,   4,   5,   4,   3,   2,   1,   2,   1,   0,  -2,  -1,   0,  -1,   0,   1,
};

static const int8_t py[NUM_LED] =
{
	 16,  16,  16,  16,  16,  15,  14,  15,  15,  14,  13,  12,  11,  10,   9,   8,
	  7,   8,   9,  10,  11,  11,  10,   9,  10,  11,  11,  12,  12,  12,  13,  13,
	 14,  15,  14,  13,  13,  14,  15,  16,  15,  16,  16,  16,  15,  15,  14,  14,
	 13,  12,  11,  10,   9,   8,   7,   6,   5,   6,   6,   5,   4,   3,   2,   3,
};

// round( 127*sin(2*pi*i/256) )
static const int8_t sin_tab[256] =
{
	   0,    3,    6,    9,   12,   16,   19,   22,   25,   28,   31,   34,   37,   40,   43,   46,
	  49,   51,   54,   57,   60,   63,   65,   68,   71,   73,   76,   78,   81,   83,   85,   88,
	  90,   92,   94,   96,   98,  100,  102,  104,  106,  107,  109,  111,  112,  113,  115,  116,
	 117,  118,  120,  121,  122,  122,  123,  124,  125,  125,  126,  126,  126,  127,  127,  127,
	 127,  127,  127,  127,  126,  126,  126,  125,  125,  124,  123,  122,  122,  121,  120,  118,
	 117,  116,  115,  113,  112,  111,  109,  107,  106,  104,  102,  100,   98,   96,   94,   92,
	  90,   88,   85,   83,   81,   78,   76,   73,   71,   68,   65,   63,   60,   57,   54,   51,
	  49,   46,   43,   40,   37,   34,   31,   28,   25,   22,   19,   16,   12,    9,    6,    3,
	   0,   -3,   -6,   -9,  -12,  -16,  -19,  -22,  -25,  -28,  -31,  -34,  -37,  -40,  -43,  -46,
	 -49,  -51,  -54,  -57,  -60,  -63,  -65,  -68,  -71,  -73,  -76,  -78,  -81,  -83,  -85,  -88,
	 -90,  -92,  -94,  -96,  -98, -100, -102, -104, -106, -107, -109, -111, -112, -113, -115, -116,
	-117, -118, -120, -121, -122, -122, -123, -124, -125, -125, -126, -126, -126, -127, -127, -127,
	-127, -127, -127, -127, -126, -126, -126, -125, -125, -124, -123, -122, -122, -121, -120, -118,
	-117, -116, -115, -113, -112, -111, -109, -107, -106, -104, -102, -100,  -98,  -96,  -94,  -92,
	 -90,  -88,  -85,  -83,  -81,  -78,  -76,  -73,  -71,  -68,  -65,  -63,  -60,  -57,  -54,  -51,
	 -49,  -46,  -43,  -40,  -37,  -34,  -31,  -28,  -25,  -22,  -19,  -16,  -12,   -9,   -6,   -3,
};

// phase in 1/256 phase units (8.8 fixed point) -> -127..127
static int sin8(uint32_t ph)
{
	return sin_tab[ (ph >> 8) & 255 ];
}

static int cos8(uint32_t ph)
{
	return sin8( ph + (64 << 8) );
}

static uint32_t t_x, t_y, t_xy, t_rot, ang; // wave phases, 8.8 fixed point
static uint32_t hue_off;                     // rainbow hue drift
static int ticks;                            // ticks in current run

// colour number: 0..NUM_HUES-1 fixed colour, COL_RAINBOW whole colour wheel
#define COL_RAINBOW (NUM_HUES)

static int col = COL_RAINBOW;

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

	t_x   += (uint32_t)V_X;
	t_y   += (uint32_t)V_Y;
	t_xy  += (uint32_t)V_XY;
	t_rot += (uint32_t)V_ROT;
	ang   += (uint32_t)V_ANG;
	hue_off += V_HUE;
	if( hue_off >= HUE_MAX ) hue_off -= HUE_MAX;

	int ca = cos8( ang );
	int sa = sin8( ang );

	uint8_t cr = 0, cg = 0, cb = 0;
	if( col != COL_RAINBOW )
		hue_color( col, &cr, &cg, &cb );

	for( int i=0 ; i < NUM_LED ; i++ )
	{
		// position in 1/4 half LED pitch, true aspect (row = 1.75 half pitch)
		int x = px[i] * 4;
		int y = py[i] * 7;

		// position along the rotating wave direction, same units
		int u = (x*ca + y*sa) >> 7;

		// phase units per 1/4 half pitch in 8.8 = K * 256/4
		int s = sin8( (uint32_t)(x * K_X * 64)       + t_x   )
		      + sin8( (uint32_t)(y * K_Y * 64)       + t_y   )
		      + sin8( (uint32_t)((x+y) * K_XY * 64)  + t_xy  )
		      + sin8( (uint32_t)(u * K_ROT * 64)     + t_rot );

		uint32_t v = (uint32_t)(s + 4*127) >> 2; // 0..254

		uint8_t r, g, b;
		if( col == COL_RAINBOW )
		{
			// value -> almost one turn of the colour wheel
			uint32_t h = hue_off + v*6;
			if( h >= HUE_MAX ) h -= HUE_MAX;
			wheel_color( h, &r, &g, &b );
			r = (r * MAX_VAL) >> 8;
			g = (g * MAX_VAL) >> 8;
			b = (b * MAX_VAL) >> 8;
		}
		else
		{
			// value -> brightness, squared for deeper troughs
			uint32_t br = (v * v * MAX_VAL) >> 16;
			r = (cr * br) >> 8;
			g = (cg * br) >> 8;
			b = (cb * br) >> 8;
		}

		set_led( i+1, r, g, b );
	}

	return done;
}

static void color(int delta)
{
	col = wrap_color( col, delta, NUM_HUES+1 );
}

const effect_t effect_plasma = { start, step, color };
