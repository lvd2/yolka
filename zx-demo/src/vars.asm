; variables, all 0 at the start

    ORG vars

; main
cur_effect  DB 0    ; 0..9, shown on the indicator
manual      DB 0    ; 1 = chosen with the buttons, no automatic switching
finale      DB 0    ; 1 = the last text of the show
done        DB 0    ; set by the text at its end
keys        DB 0    ; pressed now
key_press   DB 0    ; pressed in this frame
playing     DB 0    ; 1 = music is on
volume      DB 0    ; steps down from full volume

; cues for the effects, see beat.h
cues:
cue_playing DB 0    ; 0 before the song starts; everything else is 0 then
part        DB 0    ; part of the song, 1..9
beat_age    DB 0    ; frames
note_age    DB 0
; levels: 255 at the stroke, then fading to 0
bass        DB 0    ; beats 1 and 3
chord       DB 0    ; beats 2 and 4
pulse       DB 0    ; every beat
note        DB 0    ; melody notes
pitch       DB 0    ; last melody note, 0..14
sounding    DB 0    ; 1 while it lasts
; events, for one frame only
new_note    DB 0
bell        DB 0    ; 2 = on the beat, 1 = between
bar         DB 0
cues_end:

; music
regs        DS 14
pt3_speed   DB 0
pt3_tick    DB 0    ; frames since the row started
pt3_pos     DB 0    ; position in the song
pt3_row     DB 0    ;     and row; in this order
pt3_vars:
chan_a      CHAN
chan_b      CHAN
chan_c      CHAN
pt3_noise   DB 0
pt3_noise_add DB 0
env_period  DW 0
env_slide   DW 0
env_slstep  DW 0
env_sldelay DB 0
env_slcnt   DB 0
env_sum     DW 0
pt3_vars_end:
old_note    DB 0
old_slide   DW 0
    ALIGN 16
cmd_buf     DS 16

; text
text_cur    DB 0    ; which text
text_ptr    DW 0
text_len    DB 0
text_i      DB 0    ; letter that slides in
text_dx     DB 0    ; by how much it has moved, 0..ADVANCE-1
text_ticks  DB 0

; lights
    ALIGN 16
row_attr    DS NUM_ROWS

; snow
MAX_FLYING  EQU 8
    STRUCT FLAKE
LED     BYTE        ; where it is, 0 = not used
PREV    BYTE        ; where it came from, 0 = just appeared
T       BYTE        ; ticks spent here, up to STEP_TICKS
    ENDS
flakes      DS FLAKE*MAX_FLYING
snow_spawned DB 0
snow_melting DB 0
snow_wait   DB 0
glint       DB 0
glint_led   DB 0

; candles
NUM_CANDLES EQU 8
    STRUCT FLAME
LEVEL   BYTE
TARGET  BYTE
SPEED   BYTE        ; levels per frame
    ENDS
flames      DS FLAME*NUM_CANDLES

; tree: never reset, so that baubles don't jump
bauble_ph   DS 2*NUM_BAUBLES
star_ph     DB 0

; comet
comet_pos   DW 0    ; 1/256 LED
comet_dir   DB 0    ; 0: from LED1 to LED64, 1: back

; plasma: phases, 1/256 units; never reset either
plasma_x    DW 0
plasma_y    DW 0
plasma_xy   DW 0
plasma_rot  DW 0
plasma_ang  DW 0
plasma_hue  DW 0
plasma_note DB 0

; garland
NUM_WIRES   EQU 4
wires       DS NUM_WIRES    ; levels
    ALIGN 4
wire_attr   DS NUM_WIRES
garland_mode DB 0
garland_bars DB 0
garland_n   DB 0    ; eighths in this mode, even = on the beat
garland_t   DW 0    ; half-ticks in this mode
garland_on  DB 0

; fire
NUM_EMBERS  EQU 4
    STRUCT EMBER
LED     BYTE        ; where it is, 0 = not used
PREV    BYTE
T       BYTE        ; ticks spent here
LEVEL   BYTE
    ENDS
embers      DS EMBER*NUM_EMBERS
next_ember  DB 0
fire_half   DB 0    ; which half of the LEDs is done
    ALIGN 16
fire_cool   DS 16
fire_lift   DB 0

; fireworks
    ALIGN 16
path        DS NUM_ROWS     ; LEDs of the rocket's way, from the top down
path_len    DB 0
flight      DB 0            ; ticks since launch
    STRUCT BURST
LED     BYTE        ; centre, 0 = not used
AGE     BYTE        ; ticks
COLOR   BYTE
    ENDS
bursts      DS BURST*2
next_burst  DB 0
last_color  DB 0
crackle     DB 0
crackle_seed DB 0
    ALIGN 32
ring        DS 16           ; colours of a burst by the distance from its centre
ring_crackle DS 16          ; and of the crackling LEDs in it
vars_end:
    ASSERT $ < stack-128
