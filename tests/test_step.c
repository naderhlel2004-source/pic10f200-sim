#include <assert.h>
#include <stdio.h>
#include "p10_internal.h"

int main(void)
{
    p10sim_t *s = p10_create();
    uint64_t cyc = 0;
    assert(s != NULL);

    /* Premier pas : l'instruction de calibration a 0xFF */
    assert(p10_step(s, 1, &cyc) == P10_OK);
    assert(cyc == 1);
    assert(s->pc == 0x000);        /* le PC a replie a 0 */
    assert(s->w == 0xFE);          /* calibration : MOVLW 0xFE */

    /* Programme : MOVLW 0x3F ; NOP */
    s->rom[0] = 0x0C3F;
    s->rom[1] = 0x0000;

    assert(p10_step(s, 1, &cyc) == P10_OK);
    assert(s->w == 0x3F);
    assert(s->pc == 0x001);

    assert(p10_step(s, 1, &cyc) == P10_OK);
    assert(s->w == 0x3F);          /* NOP ne change rien */
    assert(s->pc == 0x002);
    assert(s->cycles == 3);

    /* Cas d'erreur */
    assert(p10_step(NULL, 1, &cyc) == P10_ERR_ARG);

    /* Instruction pas encore geree (SLEEP) : rien ne change */
    s->rom[2] = 0x0003;
    assert(p10_step(s, 1, &cyc) == P10_ERR_STATE);
    assert(s->pc == 0x002);

    p10_destroy(s);
    printf("test_step : OK\n");
    return 0;
}