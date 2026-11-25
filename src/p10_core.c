#include <stdlib.h>
#include <string.h>
#include "p10_internal.h"

p10_status_t p10_reset(p10sim_t *s)
{
    if (s == NULL) {
        return P10_ERR_ARG;
    }
    /* Valeurs de reset : annexe B du cahier des charges.
       Les valeurs "inconnues" (x) sont mises a 0 pour que
       la simulation soit deterministe (exigence NF02). */
    memset(s->ram, 0, sizeof s->ram);
    s->pc         = 0xFF;   /* l'execution demarre a 0xFF */
    s->w          = 0x00;
    s->status     = 0x18;   /* TO = 1, PD = 1 */
    s->fsr        = 0xE0;   /* bits 7:5 lus a 1 */
    s->tmr0       = 0x00;
    s->osccal     = 0xFE;
    s->option     = 0xFF;
    s->tris       = 0x0F;
    s->gpio_latch = 0x00;
    s->gpio_pins  = 0x00;
    memset(s->stack, 0, sizeof s->stack);
    s->stack_count = 0;
    s->cycles      = 0;
    return P10_OK;
}

p10sim_t *p10_create(void)
{
    p10sim_t *s = calloc(1, sizeof *s);
    if (s == NULL) {
        return NULL;
    }
    for (int i = 0; i < P10_ROM_WORDS; i++) {
        s->rom[i] = 0x0FFF;  /* memoire flash vierge */
    }
     s->rom[0xFF] = 0x0CFE;  /* calibration : MOVLW 0xFE (valeur simulee par defaut) */
    p10_reset(s);
    return s;
}

void p10_destroy(p10sim_t *s)
{
    free(s);
}