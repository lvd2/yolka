// Text effect: shows a text letter by letter in italics, without music.
// There are two texts, see text_select(); SHOW_TEXTS in config.h leaves this
// effect out.
//
// The 7 bottom rows of the tree are 5 to 9 LEDs wide, just enough for one
// letter. It stands still for a while, as that is when it is easy to read,
// then quickly slides out to the left while the next one slides in. It moves by
// whole LEDs, so it stays sharp on the way.
//
// One run: the whole text (10 to 15 s); then the next text is taken.

#include "config.h"

#if SHOW_TEXTS

#include <string.h>
#include "board.h"

// by TEXT_DIHALT, TEXT_NEW_YEAR; the compiler turns Cyrillic letters into
// one byte each, see Makefile
static const char * const texts[NUM_TEXTS] =
{
	"DIHALT2027",
	"С НОВЫМ ГОДОМ!", // '!' is drawn as !!!
};

#define HOLD_TICKS (130) // ticks (5 ms each) a letter stands still
#define MOVE_TICKS (6)   // ticks per LED of sliding
#define ADVANCE    (9)   // LEDs between letters: only one is seen at rest

#define TEXT_VAL   (170) // brightest colour component

// Rows of the font are the bottom rows of the tree. Every row of LEDs is shifted
// by half an LED to the one above, and a column of the font goes down along this
// slant, so letters drawn upright here come out italic, with straight strokes.
//
// Column 0 is on the tree in the two top rows only, see T and 7. Column 5
// is missing in the top row only, so a letter may be 5 columns wide below it.
#define FONT_ROWS  (7)
#define FONT_COLS  (6)
#define FONT_TOP   (NUM_ROWS-FONT_ROWS)

typedef struct
{
	char    c;
	uint8_t rows[FONT_ROWS];
} glyph_t;

// only the characters of the texts; others are shown as spaces
static const glyph_t font[] =
{
	{ '0', { 0b001100,     //     # #
	         0b010010,     //   #     #
	         0b010010,     //   #     #
	         0b010010,     //   #     #
	         0b010010,     //   #     #
	         0b010010,     //   #     #
	         0b001100 } }, //     # #

	{ '2', { 0b001100,     //     # #
	         0b010010,     //   #     #
	         0b000010,     //         #
	         0b000110,     //       # #
	         0b011000,     //   # #
	         0b010000,     //   #
	         0b011110 } }, //   # # # #

	{ '7', { 0b111110,     // # # # # #
	         0b000010,     //         #
	         0b000010,     //         #
	         0b000010,     //         #
	         0b000010,     //         #
	         0b000010,     //         #
	         0b000010 } }, //         #

	{ 'A', { 0b001100,     //     # #
	         0b010010,     //   #     #
	         0b010010,     //   #     #
	         0b011110,     //   # # # #
	         0b010010,     //   #     #
	         0b010010,     //   #     #
	         0b010010 } }, //   #     #

	{ 'D', { 0b011100,     //   # # #
	         0b010010,     //   #     #
	         0b010010,     //   #     #
	         0b010010,     //   #     #
	         0b010010,     //   #     #
	         0b010010,     //   #     #
	         0b011100 } }, //   # # #

	{ 'H', { 0b010010,     //   #     #
	         0b010010,     //   #     #
	         0b010010,     //   #     #
	         0b011110,     //   # # # #
	         0b010010,     //   #     #
	         0b010010,     //   #     #
	         0b010010 } }, //   #     #

	{ 'I', { 0b011100,     //   # # #
	         0b001000,     //     #
	         0b001000,     //     #
	         0b001000,     //     #
	         0b001000,     //     #
	         0b001000,     //     #
	         0b011100 } }, //   # # #

	{ 'L', { 0b010000,     //   #
	         0b010000,     //   #
	         0b010000,     //   #
	         0b010000,     //   #
	         0b010000,     //   #
	         0b010000,     //   #
	         0b011110 } }, //   # # # #

	{ 'T', { 0b111110,     // # # # # #
	         0b001000,     //     #
	         0b001000,     //     #
	         0b001000,     //     #
	         0b001000,     //     #
	         0b001000,     //     #
	         0b001000 } }, //     #

	// all three of !!!
	{ '!', { 0b000000,     //
	         0b010101,     //   #   #   #
	         0b010101,     //   #   #   #
	         0b010101,     //   #   #   #
	         0b010101,     //   #   #   #
	         0b000000,     //
	         0b010101 } }, //   #   #   #

	{ 'В', { 0b011100,     //   # # #
	         0b010010,     //   #     #
	         0b010010,     //   #     #
	         0b011100,     //   # # #
	         0b010010,     //   #     #
	         0b010010,     //   #     #
	         0b011100 } }, //   # # #

	{ 'Г', { 0b011110,     //   # # # #
	         0b010000,     //   #
	         0b010000,     //   #
	         0b010000,     //   #
	         0b010000,     //   #
	         0b010000,     //   #
	         0b010000 } }, //   #

	{ 'Д', { 0b001110,     //     # # #
	         0b001010,     //     #   #
	         0b001010,     //     #   #
	         0b001010,     //     #   #
	         0b001010,     //     #   #
	         0b011111,     //   # # # # #
	         0b010001 } }, //   #       #

	{ 'М', { 0b000000,     //
	         0b010001,     //   #       #
	         0b011011,     //   # #   # #
	         0b010101,     //   #   #   #
	         0b010001,     //   #       #
	         0b010001,     //   #       #
	         0b010001 } }, //   #       #

	{ 'Н', { 0b010010,     //   #     #
	         0b010010,     //   #     #
	         0b010010,     //   #     #
	         0b011110,     //   # # # #
	         0b010010,     //   #     #
	         0b010010,     //   #     #
	         0b010010 } }, //   #     #

	{ 'О', { 0b001100,     //     # #
	         0b010010,     //   #     #
	         0b010010,     //   #     #
	         0b010010,     //   #     #
	         0b010010,     //   #     #
	         0b010010,     //   #     #
	         0b001100 } }, //     # #

	{ 'С', { 0b001100,     //     # #
	         0b010010,     //   #     #
	         0b010000,     //   #
	         0b010000,     //   #
	         0b010000,     //   #
	         0b010010,     //   #     #
	         0b001100 } }, //     # #

	{ 'Ы', { 0b010000,     //   #
	         0b010001,     //   #       #
	         0b010001,     //   #       #
	         0b011101,     //   # # #   #
	         0b010101,     //   #   #   #
	         0b010101,     //   #   #   #
	         0b011101 } }, //   # # #   #
};
#define NUM_GLYPHS ( (int)(sizeof(font)/sizeof(font[0])) )

static int cur;          // text shown, TEXT_DIHALT or TEXT_NEW_YEAR
static const char * text; // texts[cur]
static int text_len;
static int pos;           // how far the text has moved, LEDs; letter i stands in
                          // the middle at (i+1)*ADVANCE, nothing is seen at 0
static int ticks;         // ticks left at this position

void text_select(int t)
{
	cur = t;
}

// colour number: 0..NUM_HUES-1 one colour, COL_MIX every letter has its own
#define COL_MIX (NUM_HUES)

static int col = COL_MIX;

static void start(void)
{
	text     = texts[cur];
	text_len = strlen( text );
	pos      = 0;
	ticks    = HOLD_TICKS;
}

// draw letter i of the text, shifted to the right by dx LEDs
static void draw_letter(int i, int dx)
{
	if( i < 0 || i >= text_len )
		return;

	const glyph_t * g = font;
	while( g->c != text[i] )
		if( ++g == font+NUM_GLYPHS )
			return; // not in the font: a space

	rgb_t c = hue_rgb( col == COL_MIX ? (uint32_t)(i * HUE_MAX / text_len) : HUE_NUM(col), TEXT_VAL );

	for( int led=1 ; led <= NUM_LED ; led++ )
	{
		int row = LED_ROW(led) - FONT_TOP;
		int x   = (led_px[led-1] + row + 4)/2 - dx; // column, 0 = left

		if( row >= 0 && x >= 0 && x < FONT_COLS && ( (g->rows[row] << x) & (1 << (FONT_COLS-1)) ) )
			set_led( led, c.r, c.g, c.b );
	}
}

static int step(void)
{
	int done = 0;

	if( --ticks <= 0 )
	{
		if( ++pos >= (text_len+1)*ADVANCE )
		{
			// the next text, so that the effect chosen with the buttons
			// shows them in turn
			text_select( (cur+1) % NUM_TEXTS );
			start();
			done = 1;
		}

		// stop at every letter, but not at a space
		int stop = !(pos % ADVANCE) && !( pos && text[pos/ADVANCE-1] == ' ' );
		ticks = stop ? HOLD_TICKS : MOVE_TICKS;
	}

	fill_color( 0, 0, 0 );

	int i  = pos / ADVANCE;
	int dx = pos % ADVANCE;
	draw_letter( i-1, -dx );
	draw_letter( i, ADVANCE-dx );

	return done;
}

static void color(int delta)
{
	col = wrap_color( col, delta, NUM_HUES+1 );
}

const effect_t effect_text = { start, step, color };

#endif
