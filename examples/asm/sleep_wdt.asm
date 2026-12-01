; sleep_wdt.asm - WDT active par la configuration : GP0 passe a 1, puis le
; PIC s'endort ; le WDT (prediviseur 1:1, 18 ms) le reveille par un reset.
        list    p=10f200
        #include <p10f200.inc>
        __config _MCLRE_OFF & _CP_OFF & _WDT_ON

        org     0x00
start:  movlw   b'11011000'     ; T0CS = 0, PSA = 1 (WDT), PS = 000 : 18 ms
        option
        movlw   b'11111110'     ; GP0 en sortie
        tris    GPIO
        bsf     GPIO, GP0
        sleep
        end
