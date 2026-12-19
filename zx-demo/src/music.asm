; Music, and cues for the lights taken from it: song.c, beat.c and music.c of the
; firmware in one.

FR_BEAT    EQU 16   ; frames per beat
NUM_PARTS  EQU 9    ; parts of the song, one per effect
LOW_NOTE   EQU 43   ; G4, lowest melody note, semitones from C1
NUM_PITCHES EQU 15  ; melody range, G4..A5
NUM_VOLUMES EQU 11  ; volume steps of 3 dB, the last one is silence

; where the parts start: position in the module; how much higher than C it is,
; in semitones; the last part first
parts:
    DB 37,4
    DB 32,2
    DB 28,0
    DB 24,0
    DB 20,0
    DB 16,0
    DB 11,0
    DB 5,0
    DB 0,0

music_start:
    call pt3_start
    ld a,1
    ld (playing),a
    ; until the first frame there are no cues
no_cues:
    ld hl,cues
    ld de,cues+1
    ld bc,cues_end-cues-1
    ld (hl),0
    ldir
    ret

music_stop:
    xor a
    ld (playing),a
    ld hl,regs
    ld de,regs+1
    ld bc,12
    ld (hl),a
    ldir
    dec a
    ld (regs+13),a
    ret

; once a frame: AY registers of the next frame and the cues for it
music_tick:
    ld a,(playing)
    or a
    jr z,no_cues

    call pt3_frame

    ; events last for one frame
    xor a
    ld (new_note),a
    ld (bell),a
    ld (bar),a

    ; E = 0 if a row starts
    ld a,(pt3_tick)
    ld e,a
    ; the song is over when it is back at the beginning
    ld hl,(pt3_pos)         ; L = position, H = row
    or h
    or l
    jr nz,.going_on
    ld a,(cue_playing)
    or a
    jr z,.going_on
    call music_stop
    jr no_cues
.going_on:
    ld a,1
    ld (cue_playing),a

    ; part of the song
    ld b,NUM_PARTS
    ld a,l
    ld hl,parts
.part:
    cp (hl)
    inc hl
    jr nc,.found
    inc hl
    djnz .part
.found:
    ld c,(hl)               ; C = key
    ld a,b
    ld (part),a             ; 1..NUM_PARTS

    ; beat: it starts every 4 rows
    ld a,(pt3_row)
    ld d,a
    and 3
    or e
    ld hl,beat_age
    inc (hl)
    or a
    jr nz,.same_beat
    ld (hl),a
.same_beat:
    ld a,(hl)
    rlca
    rlca
    rlca
    rlca
    cpl
    ld (pulse),a
    ld b,a
    ; beats 1 and 3 are for the bass, 2 and 4 for the chords
    xor a
    bit 2,d
    jr nz,.chords
    ld (chord),a
    ld a,b
    ld (bass),a
    jr .bells
.chords:
    ld (bass),a
    ld a,b
    ld (chord),a

    ; sleigh bells: every other row; 2 = on the beat, 1 = between
.bells:
    ld a,d
    and 1
    or e
    jr nz,.melody
    ld a,(hl)
    cp FR_BEAT/2
    ld a,1
    jr nc,.bell
    inc a
.bell:
    ld (bell),a
    dec a
    jr z,.melody
    ld a,d                  ; a bar is 16 rows
    and 12
    jr nz,.melody
    inc a
    ld (bar),a

.melody:
    ld hl,note_age
    ld a,(chan_b+CHAN.HIT)
    ld (new_note),a
    or a
    jr z,.no_hit
    ld (hl),0
    ld (sounding),a
    ld a,(chan_b+CHAN.NOTE)
    sub c
    sub LOW_NOTE
    jr nc,.not_low
    xor a
.not_low:
    cp NUM_PITCHES
    jr c,.not_high
    ld a,NUM_PITCHES-1
.not_high:
    ld (pitch),a
    jr .level
.no_hit:
    inc (hl)
    jr nz,.age_ok
    dec (hl)
.age_ok:
    ld a,(chan_b+CHAN.SOUND)
    or a
    jr nz,.level
    ld (sounding),a

    ; notes fade by 12 levels a frame
.level:
    ld b,0
    ld a,(sounding)
    or a
    jr z,.silent
    ld a,(hl)
    cp 21
    jr nc,.silent
    add a,a
    add a,a
    ld b,a
    add a,a
    add a,b
    cpl
    ld b,a
.silent:
    ld a,b
    ld (note),a

; turn the volume down by (volume) steps of 3 dB, which is one level of the chip
set_volume:
    ld a,(volume)
    or a
    ret z
    ld d,a
    ld ix,regs
    ld b,3
    ld c,%00001001          ; mixer bits of the channel
    ld hl,regs+8
.chan:
    ld a,(hl)
    bit 4,a
    jr z,.fixed
    ; the envelope is always at full volume; play the same note as a tone then
    push hl
    ld hl,(regs+11)
    add hl,hl
    add hl,hl
    add hl,hl
    add hl,hl               ; one envelope cycle = 256 clocks, one of a tone = 16
    ld (ix+0),l
    ld a,h
    and 15
    ld (ix+1),a
    pop hl
    ld a,c
    cpl
    or 0x38                 ; tone on
    ld e,a
    ld a,(regs+7)
    and e
    ld (regs+7),a
    ld a,15
.fixed:
    sub d
    jr nc,.louder
    xor a
.louder:
    ld e,a
    ld a,d
    cp NUM_VOLUMES-1
    ld a,e
    jr nz,.not_silent
    xor a
.not_silent:
    ld (hl),a
    inc hl
    inc ix
    inc ix
    sla c
    djnz .chan
    ret

ay_out:
    ld hl,regs
    ld c,0xFD
    xor a
.reg:
    ld b,0xFF
    out (c),a
    ld b,0xC0               ; OUTI decrements B first
    outi
    inc a
    cp 13
    jr nz,.reg
    ; any write to R13 restarts the envelope
    ld e,(hl)
    inc e
    ret z
    dec e
    ld b,0xFF
    out (c),a
    ld b,0xBF
    out (c),e
    ret
