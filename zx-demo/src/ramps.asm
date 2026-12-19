; Looks of LEDs by level, one per 16 levels. They must not cross a page, and shades
; must be at its start.
;
; A LED is a round dot of ink; BRT and density (full, D75, D50 or D25) make 8 levels of
; brightness. Colours can't be mixed in a dot, as its paper is black, so hot things
; go through shades of red, yellow and white.

; shades of one colour, from dark to bright
    MACRO SHADES c
    DB OFF, OFF, D25|c, D25|c, BRT|D25|c, D50|c, D75|c, D75|c
    DB BRT|D50|c, c, c, BRT|D75|c, BRT|D75|c, BRT|c, BRT|c, BRT|c
    ENDM
shades:
    SHADES 0
    SHADES BLUE
    SHADES RED
    SHADES MAGENTA
    SHADES GREEN
    SHADES CYAN
    SHADES YELLOW
    SHADES WHITE

; snow over the blue sky; lying snow is at 150, up to 190 with the bass
SKY EQU D50|BLUE
ramp_snow:
    DB SKY, SKY, SKY, D75|BLUE
    DB BLUE, D50|CYAN, D75|CYAN, CYAN
    DB D75|WHITE, D75|WHITE, WHITE, BRT|D75|WHITE
    DB BRT|WHITE, BRT|WHITE, BRT|WHITE, BRT|WHITE

; a flame
ramp_flame:
    DB OFF, D25|RED, D50|RED, D75|RED
    DB RED, BRT|D75|RED, BRT|RED, BRT|D50|YELLOW
    DB YELLOW, YELLOW, BRT|D75|YELLOW, BRT|D75|YELLOW
    DB BRT|YELLOW, BRT|YELLOW, BRT|D75|WHITE, BRT|WHITE

; light of a flame on the green tree
ramp_glow:
    DB D50|GREEN, D50|GREEN, D75|GREEN, GREEN
    DB D50|YELLOW, D75|YELLOW, D75|YELLOW, YELLOW
    DB YELLOW, YELLOW, YELLOW, YELLOW
    DB YELLOW, YELLOW, YELLOW, YELLOW

; fire
ramp_fire:
    DB OFF, OFF, D25|RED, D50|RED
    DB D75|RED, RED, BRT|D75|RED, BRT|RED
    DB BRT|RED, BRT|D50|YELLOW, YELLOW, BRT|D75|YELLOW
    DB BRT|YELLOW, BRT|YELLOW, BRT|D75|WHITE, BRT|WHITE

; an ember over the fire
ramp_ember:
    DB D25|RED, D50|RED, D75|RED, RED
    DB BRT|D75|RED, BRT|RED, BRT|RED, BRT|D50|YELLOW
    DB YELLOW, BRT|D75|YELLOW, BRT|D75|YELLOW, BRT|YELLOW
    DB BRT|YELLOW, BRT|D75|WHITE, BRT|D75|WHITE, BRT|WHITE

; colours of the melody, the lowest note is red
pitch_ink:
    DB RED, RED, YELLOW, YELLOW, YELLOW
    DB GREEN, GREEN, GREEN, CYAN, CYAN
    DB CYAN, BLUE, BLUE, MAGENTA, MAGENTA

; colours of the fireworks; no blue, it is too dark
burst_color:
    DB RED, YELLOW, GREEN, CYAN, MAGENTA, CYAN, YELLOW, GREEN
