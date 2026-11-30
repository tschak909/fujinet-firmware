;=====================================================================
; FNBUS.INC -- FujiBus (FEP-004) requests over the pipe, 6502.
;
; A packet is {device, command, u16 length, checksum, descriptor} then
; params and payload, sent SLIP-framed. Replies are ACK ($06) or NAK
; ($15) with an optional payload.
;
;   fb_new   start a packet: A = device, X = command, Y = descriptor
;   fb_byte  append A; keeps X and Y    fb_str  append the string at (str_ptr)
;   fb_call  send it and wait for the reply. Carry set: no good reply.
;            Carry clear: Z on ACK, payload at RXBUF+6, fb_len its length.
; Descriptor bytes: 0 none, 1-4 that many u8 params, 5 one u16.
;=====================================================================

SLEND   = $C0
SLESC   = $DB
SLEEND  = $DC
SLEESC  = $DD
ACK     = $06
FBTRIES = 3
RXPAGES = 4                     ; RXBUF holds 1K

.segment "ZEROPAGE"
fb_ptr:  .res 2
fb_len:  .res 2
fb_ysave: .res 1

.segment "BSS"
TXBUF:  .res 256
RXBUF:  .res RXPAGES * 256
tx_len: .res 1
fb_try: .res 1
fb_sum: .res 1

.segment "CODE"

fb_new:
        sta TXBUF
        stx TXBUF+1
        sty TXBUF+5
        lda #0
        sta TXBUF+2
        sta TXBUF+3
        sta TXBUF+4
        lda #6
        sta tx_len
        rts

fb_byte:
        sty fb_ysave
        ldy tx_len
        sta TXBUF,y
        inc tx_len
        ldy fb_ysave
        rts

fb_str:
        ldy #0
@next:  lda (str_ptr),y
        beq @done
        jsr fb_byte
        iny
        bne @next
@done:  rts

; Fills in length and checksum, then sends TXBUF SLIP-framed.
fb_send:
        lda tx_len
        sta TXBUF+2
        lda #0
        sta TXBUF+3
        sta TXBUF+4
        ldy #0
@sum:   clc
        adc TXBUF,y
        adc #0                  ; the carry folded back in
        iny
        cpy tx_len
        bne @sum
        sta TXBUF+4
        lda #SLEND
        jsr pipe_put
        ldy #0
@byte:  lda TXBUF,y
        cmp #SLEND
        bne @esc
        lda #SLESC
        jsr pipe_put
        lda #SLEEND
        jmp @out
@esc:   cmp #SLESC
        bne @out
        jsr pipe_put
        lda #SLEESC
@out:   jsr pipe_put
        iny
        cpy tx_len
        bne @byte
        lda #SLEND
        jmp pipe_put

; One SLIP frame into RXBUF, fb_len long. Carry set on a timeout or an
; overlong frame.
fb_recv:
@hunt:  jsr pipe_get
        bcs @fail
        cmp #SLEND
        bne @hunt               ; noise before the frame
        lda #<RXBUF
        sta fb_ptr
        lda #>RXBUF
        sta fb_ptr+1
        lda #0
        sta fb_len
        sta fb_len+1
@next:  jsr pipe_get
        bcs @fail
        cmp #SLEND
        bne @data
        lda fb_len
        ora fb_len+1
        beq @next               ; back-to-back ENDs
        clc
        rts
@data:  cmp #SLESC
        bne @store
        jsr pipe_get
        bcs @fail
        cmp #SLEEND
        bne @isesc
        lda #SLEND
        bne @store
@isesc: lda #SLESC
@store: ldy #0
        sta (fb_ptr),y
        inc fb_ptr
        bne @count
        inc fb_ptr+1
@count: inc fb_len
        bne @room
        inc fb_len+1
@room:  lda fb_len+1
        cmp #RXPAGES
        bcc @next
@fail:  sec
        rts

; The reply in RXBUF: its length field, its device, its checksum.
fb_check:
        lda fb_len+1
        bne @long
        lda fb_len
        cmp #6
        bcc @bad
@long:  lda RXBUF+2
        cmp fb_len
        bne @bad
        lda RXBUF+3
        cmp fb_len+1
        bne @bad
        lda RXBUF
        cmp TXBUF
        bne @bad
        lda RXBUF+4
        sta fb_sum
        lda #0
        sta RXBUF+4
        lda #<RXBUF
        sta fb_ptr
        lda #>RXBUF
        sta fb_ptr+1
        ldx fb_len+1            ; whole pages, then the rest
        ldy #0
        lda #0
@page:  cpx #0
        beq @tail
@pbyte: clc
        adc (fb_ptr),y
        adc #0
        iny
        bne @pbyte
        inc fb_ptr+1
        dex
        jmp @page
@tail:  cpy fb_len
        beq @done
        clc
        adc (fb_ptr),y
        adc #0
        iny
        jmp @tail
@done:  cmp fb_sum
        bne @bad
        clc
        rts
@bad:   sec
        rts

fb_call:
        lda #FBTRIES
        sta fb_try
@try:   jsr fb_send
        jsr fb_recv
        bcs @again
        jsr fb_check
        bcc @good
@again: lda #CTL_FLUSH          ; resynchronize, then ask again
        sta PIPE_STATUS
        dec fb_try
        bne @try
        sec
        rts
@good:  sec                     ; the payload's length
        lda fb_len
        sbc #6
        sta fb_len
        lda fb_len+1
        sbc #0
        sta fb_len+1
        lda RXBUF+1
        cmp #ACK
        clc                     ; Z still from the compare
        rts
