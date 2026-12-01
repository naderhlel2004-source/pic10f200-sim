; indf.asm - adressage indirect : remplit la RAM 0x10-0x1F avec 0x10 + i
; via INDF/FSR, puis recopie la somme de controle en 0x10.
        list    p=10f200
        #include <p10f200.inc>
        __config _MCLRE_OFF & _CP_OFF & _WDT_OFF

        org     0x00
start:  movlw   0x10
        movwf   FSR
fillm:   movf    FSR, w
        andlw   0x1F            ; FSR lit 1 sur les bits 7:5
        movwf   INDF
        incf    FSR, f
        movf    FSR, w
        andlw   0x1F
        btfss   STATUS, Z       ; FSR a bouclé a 0 apres 0x1F
        goto    fillm
done:   goto    done
        end
