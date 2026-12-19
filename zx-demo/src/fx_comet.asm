; Effect 5, garland comet: a light with a tail runs along the LED chain and back;
; see comet.c.
;
; It surges on every beat. The head flashes white with every melody note and takes
; the colour of the note, so the tail shows the last notes.

COMET_MIN   EQU 56      ; speed, 1/256 LED per frame; as much as that is added
                        ; with the beat
TAIL        EQU 14      ; tail length, LEDs

comet_hue   EQU fx_a    ; pitch when the head was at every LED, in path order

comet_start:
    ld hl,-256
    ld (comet_pos),hl
    xor a
    ld (comet_dir),a
    ret

comet_step:
    ; speed = COMET_MIN + pulse * 17/32
    ld a,(pulse)
    ld l,a
    ld h,0
    ld e,l
    ld d,h
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,de
    add hl,hl
    add hl,hl
    add hl,hl
    ld l,h
    ld h,0
    ld de,COMET_MIN
    add hl,de
    ld de,(comet_pos)
    add hl,de
    ld a,h
    cp NUM_LED-1+TAIL
    jr c,.running
    cp 255
    jr z,.running
    ld hl,comet_dir
    ld a,(hl)
    xor 1
    ld (hl),a
    ld hl,-256
.running:
    ld (comet_pos),hl

    xor a
    push hl
    call fill_leds
    pop de                  ; D = LED of the head, E = how much of the next one

    ; LED the head is coming to
    ld a,(pitch)
    ld c,a
    ld h,high comet_hue
    ld a,d
    inc a
    cp NUM_LED
    jr nc,.no_next
    ld l,a
    ld (hl),c
    ld b,e                  ; level
    call .draw
.no_next:
    ld h,high comet_hue
    ld a,d
    cp NUM_LED
    jr nc,.no_head
    ld l,a
    ld a,(pitch)
    ld (hl),a
.no_head:

    ; head and tail: level = 255 - distance/TAIL, distance in 1/256 LED
    ld a,e
    rrca
    rrca
    rrca
    rrca
    and 15
    cpl                     ; 255 - E/16
    ld b,a
    ld e,0                  ; LEDs from the head
.tail:
    ld a,d
    sub e
    ret c                   ; before the beginning of the path
    cp NUM_LED
    jr nc,.skip
    ld l,a
    ld h,high comet_hue
    push bc
    ld a,e
    cp 2
    jr nc,.no_flash
    ld a,(note)
    cp 100
    jr c,.no_flash
    ; white
    ld b,BRT|WHITE
    cp 180
    jr nc,.white
    ld b,BRT|D75|WHITE
.white:
    ld a,l
    call .set
    jr .drawn
.no_flash:
    call .draw
.drawn:
    pop bc
.skip:
    ld a,b
    sub 18                  ; 256/TAIL
    ld b,a
    inc e
    ld a,e
    cp TAIL-1
    jr nz,.tail
    ret

; LED number L of the path gets level B; keeps DE
.draw:
    push de
    ld h,high comet_hue
    ld e,(hl)
    ld d,l
    ld a,b
    call pitch_shade
    ld b,a
    ld a,d
    pop de

; LED number A of the path gets colour B
.set:
    ld h,a
    ld a,(comet_dir)
    or a
    ld a,h
    jr z,.forward
    cpl
    add a,NUM_LED
.forward:
    inc a
    ld l,a
    ld h,high leds
    ld (hl),b
    ret
