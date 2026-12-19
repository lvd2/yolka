; Effect 1, music lights: the tree plays along with the song, see lights.c.
;
;  bass          -- red pulse of the bottom tier, dimmer on the one above
;  chords        -- green pulse of the top, dimmer on the tier below
;  melody        -- a lit row, the higher the note the higher the row
;  sleigh bells  -- white sparkles

ROW_MID     EQU 5   ; rows 0..4: top, 5..9: middle tier
ROW_BOT     EQU 10  ; rows 10..14: bottom tier
MEL_HOLD    EQU 150 ; level of a note while it lasts
MEL_DECAY   EQU 8   ; levels per frame
SPARK_DECAY EQU 24

mel         EQU fx_a    ; melody level of every row
spark       EQU fx_b    ; sparkle level of every LED

lights_start:
    ld hl,mel
    xor a
    call fill_array
    ld hl,spark+1
    jp fill_array

lights_step:
    ld hl,mel
    ld bc,NUM_ROWS << 8 | MEL_DECAY
    call decay
    ld hl,spark+1
    ld bc,NUM_LED << 8 | SPARK_DECAY
    call decay

    ld a,(sounding)
    or a
    jr z,.no_note
    ld a,(pitch)
    ld l,a
    ld a,NUM_ROWS-1
    sub l
    ld l,a
    ld h,high mel
    ld a,(new_note)
    or a
    jr z,.hold
    ld (hl),255
.hold:
    ld a,(hl)
    cp MEL_HOLD
    jr nc,.no_note
    ld (hl),MEL_HOLD
.no_note:

    ; 2 sparkles per stroke, 4 on the beat
    ld a,(bell)
    add a,a
    jr z,.no_bells
    ld b,a
    ld h,high spark
.spark:
    call rnd_led
    ld l,a
    ld (hl),255
    djnz .spark
.no_bells:

    ; colours of the rows
    ld a,(chord)
    ld c,GREEN
    call shade
    ld d,a                  ; top
    ld a,(bass)
    ld c,RED
    call shade
    ld e,a                  ; bottom
    ; middle: half as bright; just one of them is on at a time
    ld a,(bass)
    or a
    jr nz,.mid
    ld c,GREEN
    ld a,(chord)
.mid:
    srl a
    call shade
    ld c,a
    ld hl,row_attr
    ld b,ROW_MID
    ld a,d
    call .fill
    ld b,ROW_BOT-ROW_MID
    ld a,c
    call .fill
    ld b,NUM_ROWS-ROW_BOT
    ld a,e
    call .fill

    ; melody over them
    ld hl,mel
    ld e,NUM_ROWS-1         ; pitch
.row:
    ld a,(hl)
    cp 32
    jr c,.dark
    push hl
    call pitch_shade
    pop hl
    push hl
    ld c,a
    ld a,low row_attr
    add a,l
    ld l,a
    ld h,high row_attr
    ld (hl),c
    pop hl
.dark:
    dec e
    inc l
    ld a,l
    cp NUM_ROWS
    jr nz,.row

    ; LEDs: colour of the row or a sparkle
    ld bc,leds+1
.led:
    ld h,high spark
    ld l,c
    ld a,(hl)
    cp 32
    jr c,.no_spark
    ld e,c
    ld c,WHITE
    call shade
    ld c,e
    jr .set
.no_spark:
    ld h,high t_row
    ld a,(hl)
    ld hl,row_attr
    add a,l
    ld l,a
    ld a,(hl)
.set:
    ld (bc),a
    inc c
    ld a,c
    cp NUM_LED+1
    jr nz,.led
    ret

.fill:
    ld (hl),a
    inc hl
    djnz .fill
    ret

; HL -> B levels, all get lower by C, down to 0
decay:
    ld a,(hl)
    sub c
    jr nc,.ok
    xor a
.ok:
    ld (hl),a
    inc hl
    djnz decay
    ret
