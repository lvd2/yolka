# PC tests for the portable device code:
#   engine_test  - bytes -> parser -> ay_cmd -> ring -> ay_engine (scheduling, RESET, CONFIG, PING)
#   render_test  - ayumi float build + ay_synth + quantizer (pitch, masks, R13, peak, noise shaping)
#   device_sim   - firmware protocol + audio path fed from stdin, writes a WAV;
#                  py_compat_test.py pipes tools/ay_host.py output through it
#   make check   - run all checks, incl. float-vs-double ayumi comparison
#   make wav     - render test_song.wav exactly as the DAC would receive it
CC      ?= gcc
CFLAGS  ?= -std=gnu11 -Wall -Wextra -O2 -g
SRC     := render_test.c ../main/ay_synth.c ../components/ayumi/ayumi.c
INC     := -I../main -I../components/ayumi
OUT     := $(or $(TMPDIR),/tmp)

render_test: $(SRC) ../main/ay_synth.h ../main/quantize.h ../components/ayumi/ayumi.h
	$(CC) $(CFLAGS) $(INC) -DAYUMI_USE_FLOAT -fsingle-precision-constant -o $@ $(SRC) -lm

render_test_double: $(SRC)
	$(CC) $(CFLAGS) $(INC) -o $@ $(SRC) -lm

ENGINE_SRC := engine_test.c ../main/ay_engine.c ../main/ay_cmd.c ../main/ay_shared.c ../main/ay_synth.c \
              ../components/ayumi/ayumi.c ../components/ay_proto/ay_proto.c
engine_test: $(ENGINE_SRC) $(wildcard ../main/*.h) sdkconfig.h
	$(CC) $(CFLAGS) -fsanitize=address,undefined -I. $(INC) -I../components/ay_proto/include \
	    -DAYUMI_USE_FLOAT -fsingle-precision-constant -o $@ $(ENGINE_SRC) -lm

SIM_SRC := device_sim.c ../main/ay_engine.c ../main/ay_cmd.c ../main/ay_shared.c ../main/ay_synth.c \
           ../components/ayumi/ayumi.c ../components/ay_proto/ay_proto.c
device_sim: $(SIM_SRC) $(wildcard ../main/*.h) sdkconfig_sim/sdkconfig.h
	$(CC) $(CFLAGS) -Isdkconfig_sim $(INC) -I../components/ay_proto/include \
	    -DAYUMI_USE_FLOAT -fsingle-precision-constant -o $@ $(SIM_SRC) -lm

.PHONY: check wav clean
check: render_test render_test_double engine_test device_sim
	./engine_test
	python3 py_compat_test.py
	./render_test check
	./render_test dump $(OUT)/ay_float.f32
	./render_test_double dump $(OUT)/ay_double.f32
	./render_test snr $(OUT)/ay_float.f32 $(OUT)/ay_double.f32
	rm -f $(OUT)/ay_float.f32 $(OUT)/ay_double.f32

wav: render_test
	./render_test wav test_song.wav

clean:
	rm -f render_test render_test_double engine_test device_sim test_song.wav
