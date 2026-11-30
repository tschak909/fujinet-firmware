;=====================================================================
; BOOT.S -- track 0 of the card's disks: CONFIG's and the test disks.
; The ROM's D loads it to $0E00, which a 4K C1P has, and jumps here; it
; reads the program from track 1 on through the 610 and runs it. Each
; track holds one OS-65D sector of up to 8 pages, so osiemu boots the
; same disk. mk65d.py fills in the "FN65" block.
;=====================================================================

FLOPIN  = $C000                 ; PIA port A
FLOPOT  = $C002                 ; PIA port B
ACIA    = $C010
ACIADAT = $C011
KEYIN   = $FD00                 ; the ROM's key input: A = the key
PIPE_STATUS = $C201
CTL_RAM_ON  = $47               ; CONTROL: all three RAM blocks on
MSGLINE = $D205                 ; row 16, column 5

.segment "ZEROPAGE"
dest:   .res 2
left:   .res 1
count:  .res 1
msg:    .res 2
cursor: .res 1

.segment "CODE"

start:  jmp boot

        .byte "FN65"
loadat: .word $2000             ; where the program goes
entry:  .word $2000
pages:  .byte 1                 ; its length in pages
needs:  .byte 0                 ; 1: it needs the card's RAM at $2000

boot:   cld
        ldx #$FF
        txs
        lda #0
        sta cursor
        lda needs
        beq load
        jsr ramchk
        lda loadat+1            ; below $2000 it's the 600 board's own
        cmp #$20
        bcs load
        sta msg+1
        lda #0
        sta msg
        tay
        lda #$55
        sta (msg),y
        cmp (msg),y
        beq load
        lda #<need8k
        ldy #>need8k
        jsr say
@stop:  jmp @stop
load:   lda #<loading
        ldy #>loading
        jsr say
        lda loadat
        sta dest
        lda loadat+1
        sta dest+1
        lda pages
        sta left
        lda #$7F                ; head down, stepping toward track 0
        sta FLOPOT
        ldx #32
        jsr delay

track:  lda #$7B                ; step in: direction, then the pulse
        sta FLOPOT
        lda #$73
        sta FLOPOT
        lda #$7B
        sta FLOPOT
        ldx #10
        jsr delay
@hole:  lda FLOPIN              ; the index, then its end
        bmi @hole
@after: lda FLOPIN
        bpl @after
        lda #$03
        sta ACIA
        lda #$58
        sta ACIA
@mark:  jsr getb                ; 43 57 track 58
        cmp #$43
        bne @mark
        jsr getb
        cmp #$57
        bne @mark
        jsr getb
        jsr getb
@sector: jsr getb               ; 76 number pages
        cmp #$76
        bne @sector
        jsr getb
        jsr getb
        sta count
        ldy #0
@page:  jsr getb
        sta (dest),y
        iny
        bne @page
        inc dest+1
        dec left
        beq done
        dec count
        bne @page
        lda #'.'
        jsr show
        jmp track

done:   lda #$FF                ; head up
        sta FLOPOT
        jmp (entry)

getb:   lda ACIA
        lsr a
        bcc getb
        lda ACIADAT
        rts

; X times about 1.3 ms at 1 MHz.
delay:  ldy #$F8
@inner: dey
        bne @inner
        dex
        bne delay
        rts

; RAM at $2000, $4000 and $6000, or the card's turned on, or a stop.
ramchk: jsr ramthere
        bcc @good
        lda PIPE_STATUS
        and #$7E
        cmp #$2C
        bne @none
        lda #<askram
        ldy #>askram
        jsr say
@key:   jsr KEYIN
        and #$DF                ; either case
        cmp #'R'
        bne @key
        lda #CTL_RAM_ON
        sta PIPE_STATUS
        jsr ramthere
        bcc @good
@none:  lda #<noram
        ldy #>noram
        jsr say
@stop:  jmp @stop
@good:  rts

; Carry clear when each 8K block from $2000 holds what's written.
ramthere:
        ldx #$20
@block: stx msg+1
        lda #0
        sta msg
        ldy #0
        lda #$55
        sta (msg),y
        cmp (msg),y
        bne @gone
        lda #$AA
        sta (msg),y
        cmp (msg),y
        bne @gone
        txa
        clc
        adc #$20
        tax
        cpx #$80
        bne @block
        clc
        rts
@gone:  sec
        rts

; The 0-ended string at A/Y on the message line.
say:    sta msg
        sty msg+1
        ldy #0
        sty cursor
@next:  lda (msg),y
        beq @done
        jsr show
        ldy cursor
        jmp @next
@done:  rts

show:   ldy cursor
        sta MSGLINE,y
        inc cursor
        rts

loading: .byte "LOADING ", 0
askram:  .byte "R: CARD RAM ON  ", 0
noram:   .byte "NEEDS RAM AT $2000", 0
need8k:  .byte "NEEDS AN 8K C1P", 0
