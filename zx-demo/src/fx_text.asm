; Effect 0, text: shows a text letter by letter, without music; see text.c.
;
; A letter stands still for a while, then slides out to the left while the next
; one slides in.

HOLD_TICKS EQU 130  ; ticks a letter stands still
MOVE_TICKS EQU 6    ; ticks per LED of sliding
ADVANCE    EQU 9    ; LEDs between letters: only one is seen at rest
FONT_COLS  EQU 6

text_start:
    ld a,(text_cur)
    or a
    ld hl,text0
    jr z,.first
    ld hl,text1
.first:
    ld a,(hl)
    ld (text_len),a
    inc hl
    ld (text_ptr),hl
    xor a
    ld (text_i),a
    ld (text_dx),a
    ld a,HOLD_TICKS
    ld (text_ticks),a
    ret

text_step:
    ld hl,text_ticks
    ld a,(hl)
    sub TICKS
    ld (hl),a
    jr z,.move
    jr nc,.draw
.move:
    ld hl,text_dx
    inc (hl)
    ld a,(hl)
    cp ADVANCE
    jr nz,.moving
    ld (hl),0
    ld hl,text_i
    inc (hl)
    ld a,(text_len)
    cp (hl)
    jr nc,.stop
    ; the end; the next text, so that the effect chosen with the buttons shows
    ; them in turn
    ld a,(text_cur)
    xor 1
    ld (text_cur),a
    ld a,1
    ld (done),a
    call text_start
    jr .draw
.stop:
    ; stop at every letter, but not at a space; letter text_i-1 is seen now
    ld a,(hl)
    dec a
    call text_letter
    inc a
    ld a,HOLD_TICKS
    jr nz,.wait
.moving:
    ld a,MOVE_TICKS
.wait:
    ld hl,text_ticks
    add a,(hl)              ; what is left of the last tick, 0 or less
    ld (hl),a

.draw:
    xor a
    call fill_leds
    ld a,(text_i)
    push af
    dec a
    ld hl,text_dx
    ld c,(hl)               ; shifted to the left
    call text_draw
    pop af
    ld hl,text_dx
    ld c,(hl)
    push af
    ld a,c
    sub ADVANCE
    ld c,a
    pop af

; draw letter A of the text, shifted to the left by C LEDs
text_draw:
    ld hl,text_len
    cp (hl)
    ret nc
    call text_letter
    cp 255
    ret z
    ld b,(hl)               ; colour
    ; 7 bytes per letter
    ld l,a
    ld h,0
    ld d,h
    ld e,l
    add hl,hl
    add hl,hl
    add hl,hl
    or a
    sbc hl,de
    ld de,font
    add hl,de
    ex de,hl                ; DE -> rows of the font
    ld ixl,b
    ld ixh,7
    ld hl,text_leds
.row:
    ld b,(hl)
    inc hl
.led:
    push bc
    ld b,(hl)               ; LED
    inc hl
    ld a,(hl)               ; its column
    inc hl
    add a,c
    cp FONT_COLS
    jr nc,.next
    ; bit FONT_COLS-1 is column 0
    ld c,b
    ld b,a
    inc b
    ld a,(de)
    rla
    rla
.bit:
    rla
    djnz .bit
    jr nc,.next
    ld b,high leds
    ld a,ixl
    ld (bc),a
.next:
    pop bc
    djnz .led
    inc de
    dec ixh
    jr nz,.row
    ret

; A = letter number -> A = its number in the font, 255 = space, HL -> colour
text_letter:
    ld l,a
    ld h,0
    add hl,hl
    ld de,(text_ptr)
    add hl,de
    ld a,(hl)
    inc hl
    ret
