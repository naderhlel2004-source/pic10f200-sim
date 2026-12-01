; timer_poll.asm - attend que TMR0 atteigne 0x80 (prediviseur 1:2), puis
; met GP0 a 1. Teste TMR0, le prediviseur et la lecture de TMR0.
        list    p=10f200
        #include <p10f200.inc>
        __config _MCLRE_OFF & _CP_OFF & _WDT_OFF

        org     0x00
start:  movlw   b'11000000'     ; T0CS = 0, PSA = 0, PS = 000 (1:2)
        option
        movlw   b'11111110'     ; GP0 en sortie
        tris    GPIO
        clrf    TMR0
wait:   btfss   TMR0, 7
        goto    wait
        bsf     GPIO, GP0
done:   goto    done
        end
