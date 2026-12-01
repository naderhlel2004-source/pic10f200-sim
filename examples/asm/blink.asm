; blink.asm - fait clignoter GP0 avec une boucle de temporisation exacte.
; Duree d'une temporisation D = 35 cycles (CALL 2 + MOVLW 1 + MOVWF 1
; + 9 x (DECFSZ 1 + GOTO 2) + DECFSZ saut 2 + RETLW 2).
; Etat haut = D + BCF = 36 cycles ; etat bas = D + GOTO 2 + BSF 1 = 38 cycles.
        list    p=10f200
        #include <p10f200.inc>
        __config _MCLRE_OFF & _CP_OFF & _WDT_OFF

        cblock  0x10
            cnt
        endc

        org     0x00
start:  movlw   b'11011111'     ; T0CS = 0 : GP2 utilisable en sortie
        option
        movlw   b'11111110'     ; GP0 en sortie
        tris    GPIO
loop:   bsf     GPIO, GP0
        call    delay
        bcf     GPIO, GP0
        call    delay
        goto    loop

delay:  movlw   .10
        movwf   cnt
dl:     decfsz  cnt, f
        goto    dl
        retlw   0
        end
