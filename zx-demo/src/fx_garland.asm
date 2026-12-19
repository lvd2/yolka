; Effect 7, classic garland: coloured bulbs on 4 wires, switched by an old-style
; controller with 8 modes; see garland.c.
;
; The controller is clocked by the song: by the sleigh bells (eighths) or by the
; beat. Modes change every 2 bars.

MODE_BARS   EQU 2
NUM_MODES   EQU 8
HEAT_UP     EQU 160     ; levels per frame
COOL_DOWN   EQU 36

wire_col:
    DB RED, YELLOW, GREEN, BLUE

garland_start:
    ld hl,wires
    ld b,garland_on-wires
    xor a
.clear:
    ld (hl),a
    inc hl
    djnz .clear
    ret

garland_step:
    ld hl,(garland_t)
    ld a,h
    or l
    ld c,a                  ; C = 0 in the first frame of the effect or a mode
    ld de,TICKS*2
    add hl,de
    ld (garland_t),hl

    ld a,(bell)
    or a
    jr z,.no_bell
    ld hl,garland_n
    inc (hl)
    cp 2
    jr nz,.in_step
    bit 0,(hl)
    jr z,.in_step
    inc (hl)                ; the effect started between beats
.in_step:
    ld e,15
    call rnd_mod
    inc a
    ld hl,garland_on
    xor (hl)                ; always changes
    ld (hl),a
.no_bell:

    ld a,(bar)
    or a
    jr z,.same_mode
    ld a,c
    or a
    jr nz,.next_bar
    ld (garland_n),a        ; the effect started together with this bar
    jr .same_mode
.next_bar:
    ld hl,garland_bars
    inc (hl)
    ld a,(hl)
    cp MODE_BARS
    jr c,.same_mode
    xor a
    ld (hl),a
    ld (garland_n),a
    ld h,a
    ld l,a
    ld (garland_t),hl
    ld hl,garland_mode
    ld a,(hl)
    inc a
    and NUM_MODES-1
    ld (hl),a
.same_mode:

    ld ix,wires
    ld b,0                  ; wire
.wire:
    ld hl,modes
    ld a,(garland_mode)
    add a,a
    ld e,a
    ld d,0
    add hl,de
    ld a,(hl)
    inc hl
    ld h,(hl)
    ld l,a
    ld a,(garland_n)
    ld c,a
    call jp_hl
    ; carry: A = level, otherwise NZ = heat up, Z = cool down
    jr c,.set
    ld a,(ix+0)
    jr z,.cool
    add a,HEAT_UP
    jr nc,.set
    ld a,255
    jr .set
.cool:
    sub COOL_DOWN
    jr nc,.set
    xor a
.set:
    ld (ix+0),a
    ; colour of the wire
    ld hl,wire_col
    ld e,b
    ld d,0
    add hl,de
    ld c,(hl)
    call shade
    ld c,a
    ld (ix+wire_attr-wires),c
    inc ix
    inc b
    ld a,b
    cp NUM_WIRES
    jr nz,.wire

    ; every 4th LED of the chain is on the same wire
    ld de,leds+1
.led:
    ld a,e
    and NUM_WIRES-1
    ld hl,wire_attr
    add a,l
    ld l,a
    ld a,(hl)
    ld (de),a
    inc e
    ld a,e
    cp NUM_LED+1
    jr nz,.led
    ret

jp_hl:
    jp (hl)

modes:
    DW mode_chase, mode_pairs, mode_waves, mode_build
    DW mode_back, mode_twinkle, mode_flash, mode_glow

; B = wire, C = eighths

mode_chase:                 ; one wire after another, by eighths
    ld a,c
    and 3
    sub b
    jr z,wire_on
wire_off:
    xor a
    ret
wire_on:
    or 1
    ret

mode_pairs:                 ; wires 1,3 and 2,4 in turn, by beats
    ld a,c
    rrca
    xor b
    cpl
    and 1
    ret

mode_waves:                 ; wires glow up and down one after another
    ld a,4
    sub b
    rrca                    ; * 128; bit 8 goes to C
    ld l,a
    and 0x80
    ld e,a
    ld a,l
    and 1
    ld d,a
    ld hl,(garland_t)
    add hl,de
    ld a,l
    bit 0,h
    scf
    ret z
    cpl
    ret

mode_build:                 ; one more wire on every beat
    ld a,c
    rrca
    and 3
    sub b
    jr nc,wire_on
    jr wire_off

mode_back:                  ; a dark wire runs backwards, by eighths
    ld a,c
    cpl
    and 3
    sub b
    jr nz,wire_on
    ret

mode_twinkle:               ; random wires, by eighths
    ld a,(garland_on)
    ld l,b
    inc l
.bit:
    rrca
    dec l
    jr nz,.bit
    jr c,wire_on
    jr wire_off

mode_flash:                 ; all together on every beat
    ld a,(pulse)
    scf
    ret

mode_glow:                  ; all on, brighter with every melody note
    ld a,(note)             ; 150 + note * 13/32
    rrca
    rrca
    and 63
    ld l,a                  ; 1/4
    rrca
    and 31
    ld h,a                  ; 1/8
    rrca
    rrca
    and 7                   ; 1/32
    add a,h
    add a,l
    add a,150
    scf
    ret
