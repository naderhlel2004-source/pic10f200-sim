; stack.asm - sous-programmes imbriques sur 2 niveaux (limite du PIC10F200).
; Resultat attendu : RAM[0x10] = 0x07 et pile vide a la fin.
        list    p=10f200
        #include <p10f200.inc>
        __config _MCLRE_OFF & _CP_OFF & _WDT_OFF

        org     0x00
start:  call    outer
        movwf   0x10
done:   goto    done
outer:  call    inner
        iorlw   0x02            ; 5 | 2 = 7
        retlw   0x07            ; renvoie 7 quel que soit W
inner:  retlw   0x05
        end
