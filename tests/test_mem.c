#include <assert.h>
#include <stdio.h>
#include "p10_internal.h"

int main(void)
{
    p10sim_t *s = p10_create();
    uint64_t cyc = 0;
    assert(s != NULL);

    /* RAM generale : 0x10 a 0x1F */
    assert(p10_mem_write(s, 0x10, 0xAB) == P10_OK);
    assert(p10_mem_write(s, 0x1F, 0xCD) == P10_OK);
    assert(p10_mem_read(s, 0x10) == 0xAB);
    assert(p10_mem_read(s, 0x1F) == 0xCD);
    assert(s->ram[0] == 0xAB && s->ram[15] == 0xCD);

    /* Adresses non implementees : lues a 0, ecriture sans effet */
    assert(p10_mem_write(s, 0x0A, 0xFF) == P10_OK);
    assert(p10_mem_read(s, 0x0A) == 0x00);

    /* FSR : les bits 7:5 sont lus a 1 */
    assert(p10_mem_write(s, 0x04, 0x12) == P10_OK);
    assert(p10_mem_read(s, 0x04) == 0xF2);

    /* Adressage indirect : INDF -> case pointee par FSR (0x12 = ram[2]) */
    assert(p10_mem_write(s, 0x00, 0x77) == P10_OK);
    assert(s->ram[2] == 0x77);
    assert(p10_mem_read(s, 0x00) == 0x77);

    /* FSR = 0 : INDF lit 0, ecriture sans effet */
    assert(p10_mem_write(s, 0x04, 0x00) == P10_OK);
    assert(p10_mem_read(s, 0x00) == 0x00);
    assert(p10_mem_write(s, 0x00, 0x55) == P10_OK);
    assert(s->ram[0] == 0xAB);

    /* Ecrire PCL : pas encore gere */
    assert(p10_mem_write(s, 0x02, 0x00) == P10_ERR_STATE);

    /* Programme : MOVLW 0x5A ; MOVWF 0x10 */
    p10_destroy(s);
    s = p10_create();
    s->rom[0] = 0x0C5A;
    s->rom[1] = 0x0030;
    assert(p10_step(s, 3, &cyc) == P10_OK);   /* calibration, MOVLW, MOVWF */
    assert(cyc == 3);
    assert(s->w == 0x5A);
    assert(s->ram[0] == 0x5A);
    assert(s->pc == 0x002);

    /* MOVWF vers PCL : refuse, le PC ne bouge pas */
    s->rom[2] = 0x0022;
    assert(p10_step(s, 1, &cyc) == P10_ERR_STATE);
    assert(s->pc == 0x002);

    p10_destroy(s);
    printf("test_mem : OK\n");
    return 0;
}