;=====================================================================
; C1PCON.INC -- screen output for the C1P card's clients, straight into
; video RAM: the 24x24 window of the 32x32 layout, wrapping to its top.
;
;   con_init   clear the screen, 32x32 layout
;   con_putc   print A ($0D: new line); keeps X and Y
;   con_print  print the 0-ended string after the JSR
;   con_hex    print A in hex
;   con_nstr   print up to X bytes at (str_ptr), stopping at a 0
;   halt       stop here, scanning the keyboard as the ROM would (MAME's
;              RESET acts only then); the rig reads the screen
;=====================================================================

SCREEN  = $D000
WINDOW  = $D085                 ; row 4, column 5
VIDCTL  = $D800                 ; 0: 24x24 in a 32x32 layout
CON_COLS = 24
CON_ROWS = 24

.segment "ZEROPAGE"
con_line: .res 2
con_col:  .res 1
con_row:  .res 1
con_ysave: .res 1
str_ptr:  .res 2

.segment "CODE"

con_init:
        lda #0
        sta VIDCTL
        lda #<SCREEN
        sta str_ptr
        lda #>SCREEN
        sta str_ptr+1
        ldx #4
        ldy #0
        lda #' '
@clear: sta (str_ptr),y
        iny
        bne @clear
        inc str_ptr+1
        dex
        bne @clear
        lda #<WINDOW
        sta con_line
        lda #>WINDOW
        sta con_line+1
        lda #0
        sta con_col
        sta con_row
        rts

con_putc:
        cmp #$0D
        beq con_newline
        sty con_ysave
        ldy con_col
        sta (con_line),y
        iny
        sty con_col
        cpy #CON_COLS
        ldy con_ysave           ; leaves the carry from the compare
        bcs con_newline
        rts

con_newline:
        pha
        sty con_ysave
        lda #0
        sta con_col
        inc con_row
        lda con_row
        cmp #CON_ROWS
        bcc @down
        lda #0
        sta con_row
        lda #<WINDOW
        sta con_line
        lda #>WINDOW
        sta con_line+1
        jmp @blank
@down:  clc
        lda con_line
        adc #32
        sta con_line
        bcc @blank
        inc con_line+1
@blank: ldy #CON_COLS - 1
        lda #' '
@fill:  sta (con_line),y
        dey
        bpl @fill
        ldy con_ysave
        pla
        rts

con_print:
        pla
        sta str_ptr
        pla
        sta str_ptr+1
@next:  inc str_ptr
        bne @read
        inc str_ptr+1
@read:  ldy #0
        lda (str_ptr),y
        beq @done
        jsr con_putc
        jmp @next
@done:  lda str_ptr+1
        pha
        lda str_ptr
        pha
        rts

con_hex:
        pha
        lsr a
        lsr a
        lsr a
        lsr a
        jsr @digit
        pla
        and #$0F
@digit: cmp #10
        bcc @low
        adc #6
@low:   adc #'0'
        jmp con_putc

con_nstr:
        ldy #0
@next:  lda (str_ptr),y
        beq @done
        jsr con_putc
        iny
        dex
        bne @next
@done:  rts

KEYBOARD = $DF00

halt:   lda KEYBOARD
        jmp halt
