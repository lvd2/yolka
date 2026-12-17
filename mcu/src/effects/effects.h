#ifndef EFFECTS_H
#define EFFECTS_H

#include <stdint.h>

#define NUM_LED  (64)
#define BASE_VAL (1)  // brightness of idle LEDs

// LED colours, GRB order, 3 bytes per LED in chain order
extern volatile uint8_t rgb[3*NUM_LED];

// xorshift32 PRNG
uint32_t rnd(void);

// all LEDs white at BASE_VAL
void fill_base(void);

// set LED by reference designator (LEDn, 1..NUM_LED)
void set_led(int led, uint8_t r, uint8_t g, uint8_t b);

// colour wheel: hue h (0..HUE_MAX-1) -> fully saturated r,g,b (max component
// 255); 0 = red, then orange, yellow, ... magenta, rose
#define HUE_MAX (6*256)
void wheel_color(uint32_t h, uint8_t * r, uint8_t * g, uint8_t * b);

// effect interface:
//  start() -- reset effect state
//  step()  -- called every tick (5 ms), renders rgb[];
//             returns 1 when one run of the effect has completed (this ends
//             the text only, other effects are switched by the song)
typedef struct
{
	void (*start)(void);
	int  (*step)(void);
} effect_t;

extern const effect_t effect_text;

// texts of effect_text
enum { TEXT_DIHALT, TEXT_NEW_YEAR, NUM_TEXTS };

// the text the next start() of effect_text shows; after a run of one text
// the effect takes the next one by itself
void text_select(int t);

extern const effect_t effect_lights;
extern const effect_t effect_tree;
extern const effect_t effect_candles;
extern const effect_t effect_snow;
extern const effect_t effect_comet;
extern const effect_t effect_plasma;
extern const effect_t effect_garland;
extern const effect_t effect_fire;
extern const effect_t effect_fireworks;

#endif
