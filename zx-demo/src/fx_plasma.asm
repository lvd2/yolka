; Effect 6, plasma: smoothly flowing colour field, the sum of 4 sine waves: a
; horizontal, a vertical, a diagonal and a slowly rotating one; see plasma.c.
;
; It flows faster and gets brighter on the beat, the melody shifts its colours.
;
; Phases are in 1/256 of a period. The phase of every wave is a sum of a part that
; depends on the column only and one that depends on the row only, so they are
; computed for 17 columns and 15 rows, and not for every LED.

NUM_COLS    EQU 17
V_ANG       EQU 52      ; rotation per frame, 1/256 units
V_HUE       EQU 170     ; drift of the colours
NOTE_SLEW   EQU 4       ; the shift by the melody changes by this much per frame

; by column in fx_a, by row in fx_b
wave_1      EQU 0       ; horizontal or vertical wave, its value
wave_xy     EQU 32      ; phase of the diagonal one
wave_rot    EQU 64      ; phase of the rotating one

plasma_start:
    ret

plasma_step:
    ; HL = speed: 1/2 of the average between the beats, 3/2 on the beat
    ld a,(pulse)
    ld l,a
    ld h,0
    ld de,128
    add hl,de
    ld b,h
    ld c,l                  ; BC = push
    add hl,hl
    ld de,(plasma_x)
    add hl,de
    ld (plasma_x),hl        ; += push * 2
    ld h,b
    ld l,c
    srl h
    rr l
    add hl,bc
    ld d,h
    ld e,l                  ; DE = push * 3/2
    ld hl,(plasma_y)
    add hl,de
    ld (plasma_y),hl
    ld h,b
    ld l,c
    srl h
    rr l
    srl h
    rr l
    ex de,hl
    add hl,de
    ex de,hl                ; DE = push * 7/4
    ld hl,(plasma_rot)
    add hl,de
    ld (plasma_rot),hl
    ld h,b
    ld l,c
    srl h
    rr l
    srl h
    rr l
    srl h
    rr l
    add hl,bc
    ex de,hl                ; DE = push * 9/8
    ld hl,(plasma_xy)
    or a
    sbc hl,de
    ld (plasma_xy),hl
    ld hl,(plasma_ang)
    ld de,V_ANG
    add hl,de
    ld (plasma_ang),hl
    ld hl,(plasma_hue)
    ld de,V_HUE
    add hl,de
    ld (plasma_hue),hl

    ; shift by the melody, 7/256 of the colour wheel per semitone
    ld a,(pitch)
    ld b,a
    add a,a
    add a,a
    add a,a
    sub b
    ld b,a
    ld hl,plasma_note
    ld a,(hl)
    sub b
    jr c,.up
    cp NOTE_SLEW
    jr c,.shifted
    ld a,(hl)
    sub NOTE_SLEW
    jr .shift
.up:
    cp -NOTE_SLEW+1
    jr nc,.shifted
    ld a,(hl)
    add a,NOTE_SLEW
.shift:
    ld (hl),a
.shifted:

    ; horizontal wave: 16 units per column
    ld a,(plasma_x+1)
    ld c,a
    ld de,fx_a+wave_1
    ld b,NUM_COLS
    ld h,high sin_tab
.col_1:
    ld l,c
    ld a,(hl)
    ld (de),a
    inc e
    ld a,c
    add a,16
    ld c,a
    djnz .col_1
    ; vertical: 17.5 units per row
    ld bc,(plasma_y)
    ld de,fx_b+wave_1
.row_1:
    ld h,high sin_tab
    ld l,b
    ld a,(hl)
    ld (de),a
    ld hl,17*256+128
    add hl,bc
    ld b,h
    ld c,l
    inc e
    ld a,e
    cp NUM_ROWS
    jr nz,.row_1
    ; diagonal: 8 units per column, 14 per row
    ld hl,fx_a+wave_xy
    ld a,(plasma_xy+1)
    ld bc,NUM_COLS << 8 | 8
    call .add_up
    ld hl,fx_b+wave_xy
    xor a
    ld bc,NUM_ROWS << 8 | 14
    call .add_up

    ; rotating wave: 28*cos per column and 49*sin per row, 1/256 units, with
    ; sin and cos -127..127; sin_tab has 0..63 instead: s = v*4 - 126
    ld a,(plasma_ang+1)
    ld h,high sin_tab
    ld l,a
    ld c,(hl)               ; sin
    add a,64
    ld l,a
    ld h,(hl)               ; cos
    ld e,28*4
    call mul
    ld de,-126*28
    add hl,de
    ex de,hl                ; DE = step per column
    push bc
    ; the middle column has x = 0
    ld h,d
    ld l,e
    add hl,hl
    add hl,hl
    add hl,hl
    ld a,l
    cpl
    ld l,a
    ld a,h
    cpl
    ld h,a
    inc hl
    ld bc,(plasma_rot)
    add hl,bc
    ld bc,fx_a+wave_rot
    ld a,wave_rot+NUM_COLS
    call .add_up_16
    pop bc
    ld h,c
    ld e,49*4
    call mul
    ld de,-126*49
    add hl,de
    ex de,hl                ; DE = step per row
    ld hl,0
    ld bc,fx_b+wave_rot
    ld a,wave_rot+NUM_ROWS
    call .add_up_16

    ; brightness: with the bass, half as much with the chords
    ld a,(chord)
    srl a
    ld b,a
    ld a,(bass)
    cp b
    jr nc,.lift
    ld a,b
.lift:
    cp 100
    ld a,0
    jr c,.not_bright
    ld a,BRT
.not_bright:
    ld ixl,a

    ld a,(plasma_note)
    ld hl,plasma_hue+1
    add a,(hl)
    ld ixh,a

    exx
    ld h,high sin_tab
    ld d,high hue_tab
    exx
    ld hl,t_col+1
    ld d,high fx_a
    ld b,high fx_b
.led:
    ld e,(hl)
    inc h                   ; t_row
    ld c,(hl)
    push hl
    ld a,(bc)
    ld l,a
    ld a,(de)
    add a,l
    ld l,a                  ; horizontal + vertical
    set 5,e
    set 5,c
    ld a,(bc)
    ld h,a
    ld a,(de)
    add a,h
    exx
    ld l,a
    ld a,(hl)
    exx
    add a,l
    ld l,a                  ; + diagonal
    ld a,e
    add a,wave_rot-wave_xy
    ld e,a
    ld a,c
    add a,wave_rot-wave_xy
    ld c,a
    ld a,(bc)
    ld h,a
    ld a,(de)
    add a,h
    exx
    ld l,a
    ld a,(hl)
    exx
    add a,l                 ; + rotating = 0..252
    ; value -> almost one turn of the colour wheel
    add a,ixh
    exx
    ld e,a
    ld a,(de)
    exx
    or ixl
    pop hl
    ld h,high leds
    ld (hl),a
    ld h,high t_col
    inc l
    ld a,l
    cp NUM_LED+1
    jr nz,.led
    ret

; HL -> B values: A, A+C, A+2*C ...
.add_up:
    ld (hl),a
    inc l
    add a,c
    djnz .add_up
    ret

; BC -> high bytes of HL, HL+DE, HL+2*DE ... up to address A
.add_up_16:
    ld (.end+1),a
.next:
    ld a,h
    ld (bc),a
    add hl,de
    inc c
    ld a,c
.end:
    cp 0
    jr nz,.next
    ret
