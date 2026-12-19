// ProTracker 3 player, see pt3_player.h.

#include "pt3_player.h"

// tone periods of C1..B8, the module says which table to use
static const uint16_t tone_tables[4][96] =
{
	{ // 0: ProTracker
		3106,2931,2767,2611,2465,2327,2196,2073,1956,1847,1743,1645,
		1553,1466,1383,1306,1232,1163,1098,1036, 978, 923, 871, 823,
		 776, 733, 692, 653, 616, 582, 549, 518, 489, 462, 436, 411,
		 388, 366, 346, 326, 308, 291, 274, 259, 245, 231, 218, 206,
		 194, 183, 173, 163, 154, 145, 137, 130, 122, 115, 109, 103,
		  97,  92,  86,  82,  77,  73,  69,  65,  61,  58,  54,  51,
		  49,  46,  43,  41,  39,  36,  34,  32,  31,  29,  27,  26,
		  24,  23,  22,  20,  19,  18,  17,  16,  15,  14,  13,  12,
	},
	{ // 1: Sound Tracker
		3832,3600,3424,3200,3032,2856,2696,2544,2400,2272,2136,2016,
		1916,1800,1712,1600,1516,1428,1348,1272,1200,1136,1068,1021,
		 958, 900, 856, 800, 758, 714, 674, 636, 600, 568, 534, 504,
		 479, 450, 428, 400, 379, 357, 337, 318, 300, 284, 266, 252,
		 239, 225, 214, 200, 189, 178, 168, 159, 150, 142, 133, 126,
		 119, 112, 107, 100,  94,  89,  84,  79,  75,  71,  66,  63,
		  59,  56,  53,  50,  47,  44,  42,  39,  37,  35,  33,  31,
		  29,  28,  26,  25,  23,  22,  21,  19,  18,  17,  16,  15,
	},
	{ // 2: ASM; concert pitch if the AY clock is 1.75 MHz
		3344,3157,2980,2812,2655,2506,2365,2232,2107,1989,1877,1772,
		1672,1578,1490,1406,1327,1253,1182,1116,1053, 994, 939, 886,
		 836, 789, 745, 703, 664, 626, 591, 558, 527, 497, 469, 443,
		 418, 395, 372, 352, 332, 313, 296, 279, 263, 249, 235, 221,
		 209, 197, 186, 176, 166, 157, 148, 140, 132, 124, 117, 111,
		 105,  99,  93,  88,  83,  78,  74,  70,  66,  62,  59,  55,
		  52,  49,  47,  44,  41,  39,  37,  35,  33,  31,  29,  28,
		  26,  25,  23,  22,  21,  20,  18,  17,  16,  15,  14,  13,
	},
	{ // 3: RealSound
		3290,3106,2931,2767,2611,2465,2327,2196,2073,1956,1847,1743,
		1645,1553,1466,1383,1306,1232,1163,1098,1036, 978, 923, 871,
		 823, 776, 733, 692, 653, 616, 582, 549, 518, 489, 462, 436,
		 411, 388, 366, 346, 326, 308, 291, 274, 259, 245, 231, 218,
		 206, 194, 183, 173, 163, 154, 145, 137, 130, 122, 115, 109,
		 103,  97,  92,  86,  82,  77,  73,  69,  65,  61,  58,  54,
		  51,  49,  46,  43,  41,  39,  36,  34,  32,  31,  29,  27,
		  26,  24,  23,  22,  20,  19,  18,  17,  16,  15,  14,  13,
	},
};

// offsets in the module; all pointers in it are 16 bit, little endian,
// counted from its start
#define M_TONE_TABLE  (0x63)
#define M_SPEED       (0x64)
#define M_NUM_POS     (0x65)
#define M_LOOP_POS    (0x66)
#define M_PATTERNS    (0x67) // pointer to a table: 3 pointers per pattern
#define M_SAMPLES     (0x69) // 32 pointers
#define M_ORNAMENTS   (0xA9) // 16 pointers
#define M_POSITIONS   (0xC9) // pattern numbers, times 3

#define NUM_NOTES     (96)

// Samples and ornaments: loop position, length, then one line per frame.
// Ornament: 1 byte per line, semitones to add to the note.
// Sample: 4 bytes per line:
#define S0_ENV_OFF    (0x01) // ignore the envelope
#define S0_VALUE(b)   (((b) >> 1) & 31) // noise or, if that is off, envelope
                             //   period to add
#define S0_VOL_UP     (0x40) // direction of S0_VOL_SLIDE
#define S0_VOL_SLIDE  (0x80) // from now on 1 louder or quieter
#define S1_VOL(b)     ((b) & 15)
#define S1_TONE_OFF   (0x10)
#define S1_KEEP_VALUE (0x20) // S0_VALUE stays added
#define S1_KEEP_TONE  (0x40) // so does the tone offset (bytes 2 and 3)
#define S1_NOISE_OFF  (0x80)

typedef struct
{
	const uint8_t * next;     // next event in the pattern
	const uint8_t * sample;
	const uint8_t * ornament;
	uint8_t sample_pos, ornament_pos;
	uint8_t on;
	uint8_t note;
	uint8_t vol;
	uint8_t env;              // 1 = volume from the envelope generator
	uint8_t skip, rows_left;  // rows per event; rows until the next one

	int8_t  vol_slide, noise_slide, env_slide;
	int16_t tone_acc;         // sum of the tone offsets of the sample

	// glissando and portamento
	int16_t slide, slide_step, slide_end;
	uint8_t slide_delay, slide_count; // count: 0 = not sliding
	uint8_t slide_to;         // note to slide to
	uint8_t porta;            // 1 = stop at slide_to

	// tremolo: sound on and off
	uint8_t time_on, time_off, time_count;
} chan_t;

static const uint8_t * mod;
static const uint16_t * tones;
static chan_t chan[3];
static uint8_t speed;         // frames per row
static uint8_t noise;
static uint8_t noise_add;     // from the samples
static uint16_t env_period;
static int16_t env_slide, env_slide_step;
static uint8_t env_slide_delay, env_slide_count;

pt3_info_t pt3_info;

static int word(const uint8_t * p)
{
	return p[0] | (p[1] << 8);
}

static int sword(const uint8_t * p)
{
	return (int16_t)word( p );
}

static int clamp(int v, int min, int max)
{
	return v < min ? min : v > max ? max : v;
}

static void set_sample(chan_t * c, int n)
{
	c->sample = mod + word( mod + M_SAMPLES + 2*n );
}

static void set_ornament(chan_t * c, int n)
{
	c->ornament     = mod + word( mod + M_ORNAMENTS + 2*n );
	c->ornament_pos = 0;
}

static const uint8_t * set_envelope(chan_t * c, uint8_t * regs, int shape, const uint8_t * p)
{
	regs[13]   = shape;
	env_period = (p[0] << 8) | p[1]; // the only big endian one
	env_slide  = 0;
	env_slide_count = 0;
	c->env = 1;
	c->ornament_pos = 0;
	return p+2;
}

static void set_position(int pos)
{
	const uint8_t * p = mod + word( mod + M_PATTERNS ) + 2*mod[M_POSITIONS + pos];

	for( int i=0 ; i < 3 ; i++ )
		chan[i].next = mod + word( p + 2*i );

	noise = 0;
	pt3_info.pos = pos;
	pt3_info.row = 0;
}

// next event of a channel; returns 1 if a note starts
static int next_event(chan_t * c, uint8_t * regs)
{
	const uint8_t * p = c->next;

	uint8_t cmd[8]; // commands; their parameters follow the note, last one first
	int num_cmd = 0;
	int hit = 0;

	int old_note  = c->note;
	int old_slide = c->slide;

	for(;;)
	{
		int b = *p++;

		if( b >= 0xF0 )                     // ornament and sample, no envelope
		{
			set_ornament( c, b - 0xF0 );
			set_sample( c, *p++ / 2 );
			c->env = 0;
		}
		else if( b > 0xD0 )                 // sample
			set_sample( c, b - 0xD0 );
		else if( b == 0xD0 )                // end of the event, no note
			break;
		else if( b > 0xC0 )                 // volume
			c->vol = b - 0xC0;
		else if( b == 0xC0 || (b >= 0x50 && b <= 0xAF) ) // silence or note
		{
			c->on = (b != 0xC0);
			if( c->on )
				c->note = b - 0x50;
			hit = c->on;

			c->sample_pos = c->ornament_pos = 0;
			c->vol_slide  = c->noise_slide = c->env_slide = 0;
			c->tone_acc   = 0;
			c->slide      = 0;
			c->slide_count = c->time_count = 0;
			break;
		}
		else if( b > 0xB1 )                 // envelope
			p = set_envelope( c, regs, b - 0xB1, p );
		else if( b == 0xB1 )                // rows per event
			c->skip = *p++;
		else if( b == 0xB0 )                // no envelope
		{
			c->env = 0;
			c->ornament_pos = 0;
		}
		else if( b >= 0x40 )                // ornament
			set_ornament( c, b - 0x40 );
		else if( b >= 0x20 )                // noise
			noise = b - 0x20;
		else if( b >= 0x10 )                // envelope or none, and sample
		{
			c->env = 0;
			c->ornament_pos = 0;
			if( b > 0x10 )
				p = set_envelope( c, regs, b - 0x10, p );
			set_sample( c, *p++ / 2 );
		}
		else if( b && num_cmd < (int)sizeof(cmd) )
			cmd[num_cmd++] = b;
	}

	while( num_cmd )
	{
		switch( cmd[--num_cmd] )
		{
			case 1: // glissando
				c->slide_delay = p[0];
				c->slide_count = p[0];
				c->slide_step  = sword( p+1 );
				c->porta       = 0;
				c->time_count  = 0;
				p += 3;
				// version 3.7
				if( !c->slide_count && mod[13] >= '7' && mod[13] <= '9' )
					c->slide_count = 1;
				break;

			case 2: // portamento
				c->slide_delay = p[0];
				c->slide_count = p[0];
				c->slide_step  = sword( p+3 );
				c->porta       = 1;
				c->time_count  = 0;
				p += 5;

				c->slide_end = tones[c->note] - tones[old_note];
				c->slide_to  = c->note;
				c->note      = old_note;
				if( mod[13] < '0' || mod[13] > '5' ) // version 3.6, Vortex Tracker
					c->slide = old_slide;

				if( c->slide_step < 0 )
					c->slide_step = -c->slide_step;
				if( c->slide_end < c->slide )
					c->slide_step = -c->slide_step;
				break;

			case 3: // position in sample
				c->sample_pos = *p++;
				break;

			case 4: // position in ornament
				c->ornament_pos = *p++;
				break;

			case 5: // tremolo
				c->time_on    = p[0];
				c->time_off   = p[1];
				c->time_count = c->time_on;
				c->slide_count = 0;
				c->slide       = 0;
				p += 2;
				break;

			case 8: // envelope slide
				env_slide_delay = p[0];
				env_slide_count = p[0];
				env_slide_step  = sword( p+1 );
				p += 3;
				break;

			case 9: // speed
				speed = *p++;
				break;
		}
	}

	c->next      = p;
	c->rows_left = c->skip;
	return hit;
}

// next frame of a channel; returns what it adds to the envelope period
static int play_channel(chan_t * c, uint8_t * regs, int ch)
{
	int env_add = 0;

	if( c->on )
	{
		const uint8_t * s = c->sample + 2 + 4*c->sample_pos;

		// tone
		int tone = c->tone_acc + sword( s+2 );
		if( s[1] & S1_KEEP_TONE )
			c->tone_acc = tone;

		int note = c->note + (int8_t)c->ornament[2 + c->ornament_pos];
		tone += c->slide + tones[ clamp( note, 0, NUM_NOTES-1 ) ];
		regs[2*ch]   = tone & 255;
		regs[2*ch+1] = (tone >> 8) & 15;

		if( c->slide_count && !--c->slide_count )
		{
			c->slide += c->slide_step;
			c->slide_count = c->slide_delay;

			if( c->porta && (c->slide_step < 0 ? c->slide <= c->slide_end
			                                   : c->slide >= c->slide_end) )
			{
				c->note  = c->slide_to;
				c->slide = 0;
				c->slide_count = 0;
			}
		}

		// volume
		if( s[0] & S0_VOL_SLIDE )
			c->vol_slide = clamp( c->vol_slide + ((s[0] & S0_VOL_UP) ? 1 : -1), -15, 15 );

		int vol = clamp( S1_VOL(s[1]) + c->vol_slide, 0, 15 );
		vol = (2*vol*c->vol + 15) / 30;
		if( c->env && !(s[0] & S0_ENV_OFF) )
			vol |= 0x10;
		regs[8+ch] = vol;

		// noise or envelope
		int value = S0_VALUE(s[0]);
		if( s[1] & S1_NOISE_OFF )
		{
			if( value & 16 )
				value -= 32;
			env_add = (int8_t)(value + c->env_slide);
			if( s[1] & S1_KEEP_VALUE )
				c->env_slide = env_add;
			regs[7] |= 0x08 << ch;
		}
		else
		{
			noise_add = value + c->noise_slide;
			if( s[1] & S1_KEEP_VALUE )
				c->noise_slide = noise_add;
		}
		if( s[1] & S1_TONE_OFF )
			regs[7] |= 0x01 << ch;

		if( ++c->sample_pos >= c->sample[1] )
			c->sample_pos = c->sample[0];
		if( ++c->ornament_pos >= c->ornament[1] )
			c->ornament_pos = c->ornament[0];
	}

	if( c->time_count && !--c->time_count )
	{
		c->on = !c->on;
		c->time_count = c->on ? c->time_on : c->time_off;
	}

	return env_add;
}

void pt3_start(const uint8_t * module)
{
	mod   = module;
	tones = tone_tables[ mod[M_TONE_TABLE] & 3 ];
	speed = mod[M_SPEED];
	env_slide_count = 0;

	for( int i=0 ; i < 3 ; i++ )
	{
		chan[i] = (chan_t){ .vol = 15, .skip = 1, .rows_left = 1 };
		set_sample( &chan[i], 1 );
		set_ornament( &chan[i], 0 );
	}

	set_position( 0 );
	pt3_info.row  = 255; // the first frame moves on to row 0
	pt3_info.tick = speed-1;
}

void pt3_frame(uint8_t regs[14])
{
	for( int i=0 ; i < 13 ; i++ )
		regs[i] = 0;
	regs[13] = PT3_R13_KEEP;

	for( int i=0 ; i < 3 ; i++ )
		pt3_info.ch[i].hit = 0;

	if( ++pt3_info.tick >= speed )
	{
		pt3_info.tick = 0;
		pt3_info.row++;

		for( int i=0 ; i < 3 ; i++ )
		{
			chan_t * c = &chan[i];
			if( --c->rows_left )
				continue;

			// the first channel ends the pattern
			if( i == 0 && *c->next == 0 )
			{
				int pos = pt3_info.pos + 1;
				set_position( pos < mod[M_NUM_POS] ? pos : mod[M_LOOP_POS] );
			}
			pt3_info.ch[i].hit = next_event( c, regs );
		}
	}

	int env = env_period + env_slide;
	for( int i=0 ; i < 3 ; i++ )
	{
		pt3_info.ch[i].on   = chan[i].on || chan[i].time_count; // even in the gaps of a tremolo
		pt3_info.ch[i].note = chan[i].note;
		env += play_channel( &chan[i], regs, i );
	}

	regs[6]  = (noise + noise_add) & 31;
	regs[11] = env & 255;
	regs[12] = (env >> 8) & 255;

	if( env_slide_count && !--env_slide_count )
	{
		env_slide_count = env_slide_delay;
		env_slide += env_slide_step;
	}
}
