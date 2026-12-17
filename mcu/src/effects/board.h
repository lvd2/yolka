#ifndef BOARD_H
#define BOARD_H

// LED positions and drawing helpers shared by the effects.

#include "effects.h"

// LED positions from PCB coordinates (set_coords.py), by LEDn-1:
// led_px -- x in half LED pitch, -8..8, left to right
// led_py -- row, 2 (LED63, top) .. 16 (bottom), rows are 0.866 pitch apart
extern const int8_t led_px[NUM_LED];
extern const int8_t led_py[NUM_LED];

#define NUM_ROWS (15)
#define LED_ROW(led) ( led_py[(led)-1] - 2 ) // 0 (top) .. NUM_ROWS-1 (bottom)

#define TOP_LED  (63)

// hue of a melody note: red for the lowest ... violet for the highest
#define PITCH_HUE(pitch) ( (uint32_t)(pitch) * 90 )

// nearest neighbours of every LED by direction, 0 = no neighbour
enum { DIR_L, DIR_R, DIR_UL, DIR_UR, DIR_DL, DIR_DR, NUM_DIRS };
extern const uint8_t led_nb[NUM_LED][NUM_DIRS]; // by LEDn-1

typedef struct { uint8_t r, g, b; } rgb_t;

// all LEDs the same colour
void fill_color(uint8_t r, uint8_t g, uint8_t b);

// add light of colour c on top of what the LED already shows; level is the
// perceived brightness (gamma corrected), 255 = exactly c
void light_led(int led, rgb_t c, uint8_t level);

// triangle wave: 0..255..0 over 512 units of phase
int tri(uint32_t ph);

// hue h (0..HUE_MAX-1) with the largest component equal to max
rgb_t hue_rgb(uint32_t h, uint8_t max);

// same for colour number 0..NUM_HUES-1
#define HUE_NUM(n) ( (uint32_t)(n) * (HUE_MAX/NUM_HUES) )

#endif
