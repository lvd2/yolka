/* Author: Peter Sovietov */

#ifndef AYUMI_H
#define AYUMI_H

/* ESP32 change: the sample type is selectable. The ESP32 FPU is single
 * precision only, and double arithmetic runs in software (about 10-20x
 * slower), so the ESP32 build defines AYUMI_USE_FLOAT and compiles this
 * component with -fsingle-precision-constant (see CMakeLists.txt), which
 * keeps the filter coefficients in float too. Without AYUMI_USE_FLOAT the
 * code is the original double-precision ayumi. */
#ifdef AYUMI_USE_FLOAT
typedef float ayumi_real;
#else
typedef double ayumi_real;
#endif

enum {
  TONE_CHANNELS = 3,
  DECIMATE_FACTOR = 8,
  FIR_SIZE = 192,
  DC_FILTER_SIZE = 1024
};

struct tone_channel {
  int tone_period;
  int tone_counter;
  int tone;
  int t_off;
  int n_off;
  int e_on;
  int volume;
  ayumi_real pan_left;
  ayumi_real pan_right;
};

struct interpolator {
  ayumi_real c[4];
  ayumi_real y[4];
};

struct dc_filter {
  ayumi_real sum;
  ayumi_real delay[DC_FILTER_SIZE];
};

struct ayumi {
  struct tone_channel channels[TONE_CHANNELS];
  int noise_period;
  int noise_counter;
  int noise;
  int envelope_counter;
  int envelope_period;
  int envelope_shape;
  int envelope_segment;
  int envelope;
  const ayumi_real* dac_table;
  ayumi_real step;
  ayumi_real x;
  struct interpolator interpolator_left;
  struct interpolator interpolator_right;
  ayumi_real fir_left[FIR_SIZE * 2];
  ayumi_real fir_right[FIR_SIZE * 2];
  int fir_index;
  struct dc_filter dc_left;
  struct dc_filter dc_right;
  int dc_index;
  ayumi_real left;
  ayumi_real right;
};

/* ESP32 change: clock_rate stays double so the step is computed at full
 * precision before it is stored as ayumi_real. */
int ayumi_configure(struct ayumi* ay, int is_ym, double clock_rate, int sr);
void ayumi_set_pan(struct ayumi* ay, int index, ayumi_real pan, int is_eqp);
void ayumi_set_tone(struct ayumi* ay, int index, int period);
void ayumi_set_noise(struct ayumi* ay, int period);
void ayumi_set_mixer(struct ayumi* ay, int index, int t_off, int n_off, int e_on);
void ayumi_set_volume(struct ayumi* ay, int index, int volume);
void ayumi_set_envelope(struct ayumi* ay, int period);
void ayumi_set_envelope_shape(struct ayumi* ay, int shape);
void ayumi_process(struct ayumi* ay);
void ayumi_remove_dc(struct ayumi* ay);

#endif
